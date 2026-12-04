#!/usr/bin/env python3
"""Reproducible network load test against a wMBusScope device.

Generates HTTP polling load and WebSocket clients (optionally one that never
reads) while recording the device's reception counters before and after.
Answers: does network load cause additional internal radio losses?

    python tools/load_test.py --host 192.168.1.50 --duration 600 --pollers 2 --ws 3 --slow 1
"""
from __future__ import annotations

import argparse
import json
import os
import sys
import threading
import time
import urllib.error
import urllib.request

sys.path.insert(0, os.path.dirname(__file__))
from wmbusscope import load_token  # noqa: E402
import ws_probe  # noqa: E402


def get(host, token, path, timeout=5):
    req = urllib.request.Request(f"http://{host}/api/v1{path}")
    req.add_header("Authorization", "Bearer " + token)
    t0 = time.perf_counter()
    with urllib.request.urlopen(req, timeout=timeout) as r:
        body = json.loads(r.read())
    return body, (time.perf_counter() - t0) * 1000


def pct(v, p):
    if not v:
        return None
    v = sorted(v)
    return round(v[min(len(v) - 1, int(p / 100 * len(v)))], 1)


def poller(host, token, until, interval, res):
    paths = ["/status", "/telegrams?after_seq=0&limit=8", "/meters", "/statistics", "/network"]
    i = 0
    while time.time() < until:
        p = paths[i % len(paths)]
        i += 1
        try:
            _, ms = get(host, token, p)
            res["ok"] += 1
            res["lat"].append(ms)
        except urllib.error.HTTPError as e:
            res["http_" + str(e.code)] = res.get("http_" + str(e.code), 0) + 1
        except Exception as e:  # noqa: BLE001
            res["fail"] += 1
            res["last_error"] = str(e)[:80]
        time.sleep(interval)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", required=True)
    ap.add_argument("--duration", type=float, default=600)
    ap.add_argument("--pollers", type=int, default=2)
    ap.add_argument("--interval", type=float, default=0.25, help="pause per poller between requests (s)")
    ap.add_argument("--ws", type=int, default=3)
    ap.add_argument("--slow", type=int, default=1)
    ap.add_argument("--output")
    a = ap.parse_args()
    token = load_token()
    if not token:
        sys.exit("no token: run wmbusscope.py auth fetch")

    before, _ = get(a.host, token, "/statistics")
    diag0, _ = get(a.host, token, "/diagnostics")
    t_start = time.time()
    until = t_start + a.duration
    pres = [{"ok": 0, "fail": 0, "lat": []} for _ in range(a.pollers)]
    wres = [None] * a.ws
    threads = [threading.Thread(target=poller, args=(a.host, token, until, a.interval, pres[i])) for i in range(a.pollers)]
    threads += [threading.Thread(target=ws_probe.client, args=(a.host, token, a.duration, i < a.slow, wres, i))
                for i in range(a.ws)]
    for t in threads:
        t.start()
        time.sleep(0.2)
    for t in threads:
        t.join()
    time.sleep(1)
    after, _ = get(a.host, token, "/statistics")
    diag1, _ = get(a.host, token, "/diagnostics")
    c0, c1 = before["counters"], after["counters"]
    keys = ["frames_complete", "crc_ok", "crc_fail", "header_invalid", "decode_errors", "fifo_overruns", "queue_drops",
            "rx_timeouts", "reinits", "radio_errors", "own_frames", "own_crc_fail", "ring_overwrites"]
    lat = [x for p in pres for x in p["lat"]]
    dur = time.time() - t_start
    summary = {
        "measured_duration_s": round(dur, 1),
        "config": {"pollers": a.pollers, "interval_s": a.interval, "ws_clients": a.ws, "ws_slow_clients": a.slow},
        "radio_counter_delta": {k: c1[k] - c0[k] for k in keys},
        "crc_ok_ratio": round((c1["crc_ok"] - c0["crc_ok"]) / max(1, (c1["crc_ok"] - c0["crc_ok"]) + (c1["crc_fail"] - c0["crc_fail"])), 3),
        "radio_max_since_boot": {k: c1[k] for k in ("latency_max_us", "frame_read_max_us", "rx_gap_max_us", "queue_max_depth")},
        "http": {"requests_ok": sum(p["ok"] for p in pres), "failed": sum(p["fail"] for p in pres),
                 "http_errors": {k: v for p in pres for k, v in p.items() if k.startswith("http_")},
                 "req_per_s": round(sum(p["ok"] for p in pres) / dur, 1),
                 "latency_ms": {"p50": pct(lat, 50), "p95": pct(lat, 95), "p99": pct(lat, 99), "max": round(max(lat), 1) if lat else None}},
        "websocket": wres,
        "device_api_counters": {"before": diag0["api"], "after": diag1["api"]},
        "heap_min_free": diag1["system"]["memory"]["heap_min_free"],
        "task_stack_free_bytes": diag1["task_stack_free_bytes"],
        "scan_state": after["scan"]["state"],
    }
    js = json.dumps(summary, indent=1)
    print(js)
    if a.output:
        with open(a.output, "w", encoding="utf-8") as fh:
            fh.write(js)


if __name__ == "__main__":
    main()
