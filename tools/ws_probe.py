#!/usr/bin/env python3
"""Minimal WebSocket probe for /ws/live (stdlib only, no extra packages).

Fetches a single-use ticket with the locally stored API token, connects,
and counts received event types for a bounded time. Optionally opens several
clients, one of which never reads (slow client), to exercise backpressure.

    python tools/ws_probe.py --host 192.168.1.50 --duration 30 [--clients 3 --slow 1]
"""
from __future__ import annotations

import argparse
import base64
import json
import os
import socket
import struct
import sys
import threading
import time
import urllib.request

sys.path.insert(0, os.path.dirname(__file__))
from wmbusscope import load_token  # noqa: E402


def ticket(host: str, token: str) -> str:
    req = urllib.request.Request(f"http://{host}/api/v1/ws/ticket", data=b"{}", method="POST")
    req.add_header("Authorization", "Bearer " + token)
    req.add_header("Content-Type", "application/json")
    with urllib.request.urlopen(req, timeout=5) as r:
        return json.loads(r.read())["ticket"]


def connect(host: str, tkt: str):
    s = socket.create_connection((host, 80), timeout=10)
    key = base64.b64encode(os.urandom(16)).decode()
    s.sendall((f"GET /ws/live?ticket={tkt} HTTP/1.1\r\nHost: {host}\r\nUpgrade: websocket\r\n"
               f"Connection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
    head = b""
    while b"\r\n\r\n" not in head:
        chunk = s.recv(1024)
        if not chunk:
            raise RuntimeError("closed during handshake")
        head += chunk
    status = head.split(b"\r\n", 1)[0].decode()
    if " 101 " not in status:
        raise RuntimeError("handshake failed: " + status)
    return s, head.split(b"\r\n\r\n", 1)[1]


def frames(s: socket.socket, buf: bytes, until: float):
    s.settimeout(1.0)
    while time.time() < until:
        while len(buf) >= 2:
            b1, b2 = buf[0], buf[1]
            ln = b2 & 0x7F
            off = 2
            if ln == 126:
                if len(buf) < 4:
                    break
                ln = struct.unpack(">H", buf[2:4])[0]
                off = 4
            elif ln == 127:
                if len(buf) < 10:
                    break
                ln = struct.unpack(">Q", buf[2:10])[0]
                off = 10
            if len(buf) < off + ln:
                break
            payload, buf = buf[off:off + ln], buf[off + ln:]
            yield b1 & 0x0F, payload
        try:
            chunk = s.recv(4096)
            if not chunk:
                return
            buf += chunk
        except socket.timeout:
            continue


def client(host, token, duration, slow, out, idx):
    res = {"types": {}, "errors": None, "max_seq_gap": 0}
    try:
        s, rest = connect(host, ticket(host, token))
        if slow:
            time.sleep(duration)  # never read: server-side queue must not block anything
            res["types"] = {"(slow client, not reading)": 0}
        else:
            last = None
            for op, p in frames(s, rest, time.time() + duration):
                if op == 1:
                    ev = json.loads(p)
                    res["types"][ev["type"]] = res["types"].get(ev["type"], 0) + 1
                    if last is not None and "seq" in ev:
                        res["max_seq_gap"] = max(res["max_seq_gap"], ev["seq"] - last - 1)
                    last = ev.get("seq", last)
                elif op == 9:
                    res["types"]["ping"] = res["types"].get("ping", 0) + 1
        s.close()
    except Exception as e:  # noqa: BLE001
        res["errors"] = str(e)
    out[idx] = res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", required=True)
    ap.add_argument("--duration", type=float, default=30)
    ap.add_argument("--clients", type=int, default=1)
    ap.add_argument("--slow", type=int, default=0, help="number of clients that never read")
    a = ap.parse_args()
    token = load_token()
    if not token:
        sys.exit("no token: run wmbusscope.py auth fetch")
    out = [None] * a.clients
    th = [threading.Thread(target=client, args=(a.host, token, a.duration, i < a.slow, out, i)) for i in range(a.clients)]
    for t in th:
        t.start()
        time.sleep(0.3)
    for t in th:
        t.join()
    print(json.dumps(out, indent=1))


if __name__ == "__main__":
    main()
