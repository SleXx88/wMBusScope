#!/usr/bin/env python3
"""wMBusScope command line tool (formerly tools/wmbusradar.py, tools/meterscope.py).

Talks to a wMBusScope device over USB serial (newline-delimited JSON) or
over HTTP (/api/v1, bearer token).

Exit codes:
  0  success
  1  device answered with an error
  2  usage error
  3  transport error / timeout / port busy
  4  feature not available yet (in firmware or in this tool)

Secrets (API token, WLAN passwords, AES keys) are never accepted as command
line arguments. The API token is read from the environment variable
WMBUSSCOPE_TOKEN (old names WMBUSRADAR_TOKEN and MESCOPE_TOKEN still work) or
from tools/wmbusscope.local.json (gitignored; an existing wmbusradar.local.json
or meterscope.local.json is still used).
"""
from __future__ import annotations

import argparse
import getpass
import json
import os
import pathlib
import socket
import struct
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid

EXIT_OK, EXIT_DEVICE, EXIT_USAGE, EXIT_TRANSPORT, EXIT_NA = 0, 1, 2, 3, 4

# USB-UART bridges used on LILYGO boards (CP210x, CH340/CH9102) and native USB.
KNOWN_USB_VIDS = {0x10C4: "Silicon Labs CP210x", 0x1A86: "WCH CH340/CH9102", 0x303A: "Espressif native USB"}


_TOOLS = pathlib.Path(__file__).resolve().parent
# gitignored; files from before the renames (D34, D37) are kept and used if present
LOCAL_CONFIG = _TOOLS / "wmbusscope.local.json"
for _old in ("wmbusradar.local.json", "meterscope.local.json"):
    if not LOCAL_CONFIG.exists() and (_TOOLS / _old).exists():
        LOCAL_CONFIG = _TOOLS / _old


class TransportError(Exception):
    pass


def load_token() -> str | None:
    tok = (os.environ.get("WMBUSSCOPE_TOKEN") or os.environ.get("WMBUSRADAR_TOKEN")
           or os.environ.get("MESCOPE_TOKEN"))
    if tok:
        return tok.strip()
    try:
        return json.loads(LOCAL_CONFIG.read_text(encoding="utf-8")).get("token")
    except (OSError, ValueError):
        return None


def save_local(**kv):
    data = {}
    try:
        data = json.loads(LOCAL_CONFIG.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        pass
    data.update(kv)
    LOCAL_CONFIG.write_text(json.dumps(data, indent=2), encoding="utf-8")
    try:
        os.chmod(LOCAL_CONFIG, 0o600)
    except OSError:
        pass


# Command -> (HTTP method, path template). {x} placeholders are filled from args.
HTTP_ROUTES = {
    "ping": ("GET", "/health"), "system": ("GET", "/system"), "status": ("GET", "/status"),
    "health": ("GET", "/health"), "capabilities": ("GET", "/capabilities"),
    "diagnostics": ("GET", "/diagnostics"), "selftest": ("POST", "/diagnostics/selftest"),
    "stats": ("GET", "/statistics"), "scan_start": ("POST", "/scan/start"), "scan_stop": ("POST", "/scan/stop"),
    "scan_status": ("GET", "/scan/status"), "radio": ("GET", "/radio"), "radio_profiles": ("GET", "/radio/profiles"),
    "radio_set": ("PUT", "/radio"), "radio_defaults": ("POST", "/radio/defaults"), "radio_save": ("POST", "/radio/save"),
    "meters_list": ("GET", "/meters"), "meters_add": ("POST", "/meters"), "meters_rename": ("PUT", "/meters/{id}"),
    "meters_remove": ("DELETE", "/meters/{id}"), "telegrams": ("GET", "/telegrams"),
    "telegram_get": ("GET", "/telegrams/{seq}"), "logs": ("GET", "/logs"), "network": ("GET", "/network"),
    "network_set": ("PUT", "/network"), "network_scan": ("POST", "/network/scan"),
    "network_confirm": ("POST", "/network/confirm"), "network_rollback": ("POST", "/network/rollback"),
    "network_reset": ("POST", "/network/reset"),
    "network_roaming_set": ("PUT", "/network/roaming"), "network_roaming_check": ("POST", "/network/roaming/check"), "job": ("GET", "/jobs/{id}"), "storage": ("GET", "/storage"),
    "restart": ("POST", "/system/restart"), "ota_status": ("GET", "/system/update"),
    "ota_check": ("POST", "/system/update/check"), "ota_install": ("POST", "/system/update/install"),
    "ota_online_set": ("PUT", "/system/update/online"), "devices": ("GET", "/devices"), "devices_clear": ("DELETE", "/devices"),
    "discovery_set": ("PUT", "/discovery"), "access": ("GET", "/access"), "access_set": ("PUT", "/access"),
    "mqtt": ("GET", "/mqtt"), "mqtt_set": ("PUT", "/mqtt"), "mqtt_test": ("POST", "/mqtt/test"),
    "modbus": ("GET", "/modbus"), "modbus_set": ("PUT", "/modbus"),
    "display": ("GET", "/display"), "display_set": ("PUT", "/display"),
    "display_action": ("POST", "/display/action"), "display_scan": ("POST", "/display/scan"),
    "hardware": ("GET", "/hardware"), "hardware_set": ("PUT", "/hardware"),
    "hardware_test": ("POST", "/hardware/test"), "hardware_discard": ("POST", "/hardware/discard"),
    "hardware_reset": ("POST", "/hardware/reset"), "hardware_sd_set": ("PUT", "/hardware/sd"),
    "storage_set": ("PUT", "/storage"), "storage_action": ("POST", "/storage/action"),
    "storage_format": ("POST", "/storage/format"), "storage_files": ("GET", "/storage/files"),
    "history": ("GET", "/history"), "mail": ("GET", "/mail"), "mail_set": ("PUT", "/mail"),
    "mail_test": ("POST", "/mail/test"), "mail_send": ("POST", "/mail/send"),
    "meter_key_set": ("PUT", "/meters/{id}/key"), "meter_key_clear": ("DELETE", "/meters/{id}/key"),
    "meter_point": ("GET", "/meters/{id}/point"), "meter_change": ("POST", "/meters/{id}/change"),
    "meter_change_edit": ("PUT", "/meters/{id}/change"), "meter_change_undo": ("DELETE", "/meters/{id}/change"),
    "meter_ref_add": ("POST", "/meters/{id}/references"), "meter_ref_remove": ("DELETE", "/meters/{id}/references"),
    "backup": ("GET", "/backup"), "backup_discard": ("DELETE", "/backup/upload"),
    "catalog": ("GET", "/catalog"), "catalog_manufacturers": ("GET", "/catalog/manufacturers"),
    "catalog_families": ("GET", "/catalog/families"), "catalog_lookup": ("GET", "/catalog/lookup"),
}


class HttpClient:
    """Same request() interface as SerialClient, over /api/v1."""

    def __init__(self, host: str, timeout: float = 5.0):
        if not host:
            raise TransportError("HTTP transport needs --host <ip or hostname>")
        self.base = (host if host.startswith("http") else "http://" + host).rstrip("/") + "/api/v1"
        self.timeout = timeout
        self.token = load_token()  # optional in "open" access mode

    def close(self):
        pass

    def request(self, cmd: str, args: dict | None = None) -> dict:
        if cmd not in HTTP_ROUTES:
            return {"ok": False, "error": {"code": "usb_only", "message": f"'{cmd}' is only available via USB"}}
        method, path = HTTP_ROUTES[cmd]
        args = dict(args or {})
        for key in ("id", "seq"):
            if "{" + key + "}" in path:
                path = path.replace("{" + key + "}", urllib.parse.quote(str(args.pop(key, "")), safe=""))
        data = None
        if method == "GET" and args:
            path += "?" + urllib.parse.urlencode(args)
        elif method != "GET":
            data = json.dumps(args).encode()
        req = urllib.request.Request(self.base + path, data=data, method=method)
        if self.token:
            req.add_header("Authorization", "Bearer " + self.token)
        if data is not None:
            req.add_header("Content-Type", "application/json")
        try:
            with urllib.request.urlopen(req, timeout=self.timeout) as r:
                body = json.loads(r.read() or b"{}")
                return {"ok": True, "data": body, "http_status": r.status}
        except urllib.error.HTTPError as e:
            try:
                body = json.loads(e.read() or b"{}")
            except ValueError:
                body = {}
            return {"ok": False, "error": body.get("error", {"code": f"http_{e.code}"}), "http_status": e.code}
        except (urllib.error.URLError, TimeoutError, OSError) as e:
            raise TransportError(f"HTTP request failed: {e}") from e


def _require_serial():
    try:
        import serial  # noqa: F401
        import serial.tools.list_ports  # noqa: F401
    except ImportError as exc:  # pragma: no cover
        raise TransportError("pyserial not installed: python -m pip install pyserial") from exc


def list_ports() -> list[dict]:
    _require_serial()
    from serial.tools import list_ports as lp

    out = []
    for p in lp.comports():
        vid = p.vid
        out.append({
            "port": p.device,
            "description": p.description,
            "vid": f"0x{vid:04X}" if vid is not None else None,
            "pid": f"0x{p.pid:04X}" if p.pid is not None else None,
            "serial_number": p.serial_number,
            "usb_bridge": KNOWN_USB_VIDS.get(vid) if vid is not None else None,
            "candidate": vid in KNOWN_USB_VIDS if vid is not None else False,
        })
    return out


class SerialClient:
    """Exclusive serial connection. Fails if another program (e.g. the
    PlatformIO monitor) holds the port."""

    def __init__(self, port: str, baud: int = 115200, timeout: float = 3.0, reset: bool = False):
        _require_serial()
        import serial

        self.timeout = timeout
        try:
            # Opening the port must not reset the ESP32 (unless asked to).
            # Auto-reset circuit: EN goes low only while RTS is asserted and
            # DTR is not. Windows applies the states given here at open, so
            # both deasserted works. Linux/macOS assert DTR and RTS together
            # on open (neutral); deasserting them afterwards drops DTR first
            # and resets the board (checked 2026-12-06, TTGO LoRa32 V2.0,
            # CP2104), so there they are left as the driver set them.
            s = serial.Serial()
            s.port = port
            s.baudrate = baud
            s.timeout = 0.1
            s.exclusive = True
            if os.name == "nt":
                s.dtr = False
                s.rts = False
            s.open()
        except Exception as exc:
            raise TransportError(f"cannot open {port}: {exc}") from exc
        self.ser = s
        if reset:
            self.ser.dtr = False  # IO0 high: normal boot, not download mode
            self.ser.rts = True   # EN low
            time.sleep(0.1)
            self.ser.rts = False
            # Wait for boot; output stays in the OS buffer and is not lost.
            time.sleep(1.2)
        else:
            self.ser.reset_input_buffer()

    def close(self):
        self.ser.close()

    def read_lines(self, duration: float):
        """Yield protocol objects (dicts) for `duration` seconds; non-JSON
        lines are yielded as {"t": "nonprotocol", "line": ...}."""
        end = time.monotonic() + duration
        buf = b""
        while time.monotonic() < end:
            chunk = self.ser.read(256)
            if not chunk:
                continue
            buf += chunk
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                text = line.decode("utf-8", errors="replace").strip()
                if not text:
                    continue
                if text.startswith("{"):
                    try:
                        yield json.loads(text)
                        continue
                    except json.JSONDecodeError:
                        pass
                yield {"t": "nonprotocol", "line": text[:200]}

    # Opening the port resets boards with a USB-UART bridge on Linux (the
    # driver asserts DTR/RTS on open, before pyserial can clear them); the
    # board then needs a moment to boot. Before the first request, ping until
    # the firmware answers instead of guessing whether a reset happened.
    BOOT_WAIT_S = 10.0
    PING_EVERY_S = 0.5

    def _send(self, cmd: str, args: dict | None = None) -> str:
        rid = uuid.uuid4().hex[:12]
        req = {"id": rid, "cmd": cmd}
        if args:
            req["args"] = args
        self.ser.write((json.dumps(req, separators=(",", ":")) + "\n").encode())
        self.ser.flush()
        return rid

    def _await(self, rids: set, duration: float) -> dict | None:
        for obj in self.read_lines(duration):
            if obj.get("t") == "resp" and obj.get("id") in rids:
                return obj
        return None

    def _sync(self) -> None:
        deadline = time.monotonic() + max(self.timeout, self.BOOT_WAIT_S)
        rids = set()
        while time.monotonic() < deadline:
            rids.add(self._send("ping"))
            if self._await(rids, self.PING_EVERY_S) is not None:
                self._synced = True
                return
        raise TransportError(f"no answer from the firmware within {max(self.timeout, self.BOOT_WAIT_S):.0f}s "
                             "(wrong port, other firmware, or board not booting)")

    def request(self, cmd: str, args: dict | None = None) -> dict:
        if not getattr(self, "_synced", False):
            self._sync()
        rid = self._send(cmd, args)
        resp = self._await({rid}, self.timeout)
        if resp is not None:
            return resp
        raise TransportError(f"timeout after {self.timeout}s waiting for response to '{cmd}'")


def emit(obj, as_json: bool):
    if as_json:
        print(json.dumps(obj, indent=2, ensure_ascii=False))
    else:
        _pretty(obj)


def _pretty(obj, indent=0):
    pad = "  " * indent
    if isinstance(obj, dict):
        for k, v in obj.items():
            if isinstance(v, (dict, list)):
                print(f"{pad}{k}:")
                _pretty(v, indent + 1)
            else:
                print(f"{pad}{k}: {v}")
    elif isinstance(obj, list):
        for v in obj:
            if isinstance(v, (dict, list)):
                _pretty(v, indent + 1)
                print(f"{pad}--")
            else:
                print(f"{pad}- {v}")
    else:
        print(f"{pad}{obj}")


def pick_port(args) -> str:
    if args.port:
        return args.port
    cands = [p for p in list_ports() if p["candidate"]]
    if len(cands) == 1:
        return cands[0]["port"]
    if not cands:
        raise TransportError("no USB serial candidate found; connect the board or pass --port COMx")
    raise TransportError("multiple candidates: " + ", ".join(p["port"] for p in cands) + " – pass --port")


def make_client(args):
    if args.transport == "http" or (args.host and not args.port):
        return HttpClient(args.host, timeout=max(args.timeout, 5.0))
    return SerialClient(pick_port(args), timeout=args.timeout, reset=args.reset)


def device_call(args, cmd: str, cargs: dict | None = None) -> int:
    client = make_client(args)
    try:
        resp = client.request(cmd, cargs)
    finally:
        client.close()
    if resp.get("ok"):
        emit(resp.get("data", {}), args.json)
        return EXIT_OK
    emit({"error": resp.get("error")}, args.json)
    return EXIT_DEVICE


def cmd_ports(args) -> int:
    emit(list_ports(), args.json)
    return EXIT_OK


def cmd_monitor(args) -> int:
    """Print protocol lines for a bounded time (default 10 s)."""
    client = SerialClient(pick_port(args), timeout=args.timeout, reset=args.reset)
    try:
        for obj in client.read_lines(args.duration):
            print(json.dumps(obj, ensure_ascii=False), flush=True)
    finally:
        client.close()
    return EXIT_OK


def _median(v):
    v = sorted(v)
    n = len(v)
    if not n:
        return None
    return v[n // 2] if n % 2 else (v[n // 2 - 1] + v[n // 2]) / 2


def cmd_capture(args) -> int:
    """Poll own telegrams + statistics into a JSONL file for a bounded time.

    Runs independently of Claude; prints one short summary line per minute.
    Only whitelisted (own) telegrams exist on the device, so nothing foreign
    is ever written."""
    client = make_client(args)
    port = getattr(client, "ser", None) and client.ser.port or args.host
    out = open(args.output, "a", encoding="utf-8")
    t_start = time.time()
    last_seq = 0
    n_tel = 0
    snap = None
    next_stats = 0.0
    next_summary = time.time() + 60

    def write(obj):
        obj.setdefault("pc_time", round(time.time(), 3))
        out.write(json.dumps(obj, ensure_ascii=False) + "\n")
        out.flush()

    def stats_snapshot(kind):
        try:
            resp = client.request("stats")
        except TransportError as exc:
            write({"type": "error", "data": str(exc)})
            return None
        if resp.get("ok"):
            write({"type": kind, "data": resp["data"]})
            return resp["data"]
        return None

    try:
        st = client.request("status").get("data", {})
        boot_id = st.get("boot_id")
        write({"type": "capture_start", "port": port, "duration_s": args.duration, "status": st,
               "radio": client.request("radio").get("data"), "meters": client.request("meters_list").get("data")})
        if not args.include_buffer:  # start after what is already buffered
            last_seq = client.request("stats")["data"]["ring"]["newest_seq"]
        while time.time() - t_start < args.duration:
            now = time.time()
            if now >= next_stats:
                snap = stats_snapshot("stats") or snap
                next_stats = now + args.stats_interval
            try:
                while True:
                    resp = client.request("telegrams", {"after_seq": last_seq, "limit": 8})
                    if not resp.get("ok"):
                        write({"type": "error", "data": resp.get("error")})
                        break
                    d = resp["data"]
                    if d.get("newest_seq", 0) < last_seq:  # sequence restarted -> reboot
                        write({"type": "device_reboot_suspected", "last_seq": last_seq,
                               "newest_seq": d.get("newest_seq")})
                        last_seq = 0
                        continue
                    if d.get("gap"):
                        write({"type": "gap", "after_seq": last_seq, "oldest_seq": d.get("oldest_seq")})
                    items = d.get("items", [])
                    for it in items:
                        if it.get("boot_id") != boot_id:
                            write({"type": "device_reboot", "old_boot_id": boot_id, "new_boot_id": it.get("boot_id")})
                            boot_id = it.get("boot_id")
                        write({"type": "telegram", "data": it})
                        last_seq = it["seq"]
                        n_tel += 1
                    if len(items) < 8:
                        break
            except TransportError as exc:  # keep running; device may be rebooting
                write({"type": "error", "data": str(exc)})
            if time.time() >= next_summary:
                next_summary += 60
                c = (snap or {}).get("counters", {})
                print(f"[{int(time.time() - t_start):5d}s] own={n_tel} frames={c.get('frames_complete')} "
                      f"crc_ok={c.get('crc_ok')} crc_fail={c.get('crc_fail')} overruns={c.get('fifo_overruns')} "
                      f"drops={c.get('queue_drops')}", flush=True)
            time.sleep(args.poll_interval)
        stats_snapshot("capture_end")
    except KeyboardInterrupt:
        stats_snapshot("capture_end")
    finally:
        out.close()
        client.close()
    print(json.dumps({"captured_own_telegrams": n_tel, "duration_s": round(time.time() - t_start, 1),
                      "output": args.output}))
    return EXIT_OK


def analyze_file(path: str) -> dict:
    tels, stats = [], []
    with open(path, encoding="utf-8") as fh:
        for line in fh:
            line = line.strip()
            if not line:
                continue
            o = json.loads(line)
            t = o.get("type")
            if t == "telegram":
                tels.append(o)
            elif t in ("stats", "capture_end"):
                stats.append(o)
    res = {"file": path, "own_telegrams": len(tels)}
    if len(stats) >= 2:
        first, last = stats[0], stats[-1]
        c0, c1 = first["data"]["counters"], last["data"]["counters"]
        delta = {k: c1[k] - c0.get(k, 0) for k in c1 if not k.endswith("_us") and k != "queue_max_depth"}
        res["measured_duration_s"] = round(last["pc_time"] - first["pc_time"], 1)
        res["counter_delta"] = delta
        res["max_values_since_boot"] = {k: c1[k] for k in c1 if k.endswith("_us") or k == "queue_max_depth"}
        tot = delta.get("crc_ok", 0) + delta.get("crc_fail", 0)
        res["crc_ok_ratio_all_frames"] = round(delta["crc_ok"] / tot, 3) if tot else None
        res["scan_state_end"] = last["data"]["scan"]["state"]
        res["scan_gaps_end"] = last["data"]["scan"]["gaps"]
    per = {}
    keys = (("modes", "mode"), ("crc", "crc_status"), ("ci", "ci"), ("tpl_ci", "tpl_ci"),
            ("security_mode", "security_mode"), ("encrypted_blocks", "encrypted_blocks"),
            ("decode_status", "decode_status"), ("frame_format", "frame_format"), ("manufacturer", "manufacturer"),
            ("version", "version"), ("device_type", "device_type"), ("length", "length"), ("c_field", "c_field"))
    for o in tels:
        d = o["data"]
        m = per.setdefault(d["meter_id"], {"uptime": [], "rssi": [], **{k: {} for k, _ in keys}})
        m["uptime"].append(d["uptime_ms"])
        m["rssi"].append(d["rssi_dbm"])
        for k, f in keys:
            key = str(d.get(f))
            m[k][key] = m[k].get(key, 0) + 1
    meters = {}
    for mid, m in per.items():
        iv = [b - a for a, b in zip(m["uptime"], m["uptime"][1:]) if b > a]
        e = {k: v for k, v in m.items() if k not in ("uptime", "rssi")}
        e["count"] = len(m["uptime"])
        e["rssi_dbm"] = {"min": min(m["rssi"]), "max": max(m["rssi"]), "median": _median(m["rssi"])}
        e["interval_s"] = ({"min": round(min(iv) / 1000, 1), "max": round(max(iv) / 1000, 1),
                            "median": round(_median(iv) / 1000, 1), "samples": len(iv)} if iv else None)
        meters[mid] = e
    res["meters"] = meters
    return res


def cmd_auth(args) -> int:
    """USB only. 'fetch' stores the token locally WITHOUT printing it."""
    if args.transport == "http" or args.host:
        emit({"error": {"code": "usb_only", "message": "secrets are only available via USB"}}, args.json)
        return EXIT_USAGE
    cmd = {"fetch": "auth_show", "show": "auth_show", "rotate-token": "auth_rotate_token",
           "rotate-ap-password": "auth_rotate_ap_password"}[args.action]
    client = SerialClient(pick_port(args), timeout=args.timeout)
    try:
        resp = client.request(cmd)
    finally:
        client.close()
    if not resp.get("ok"):
        emit({"error": resp.get("error")}, args.json)
        return EXIT_DEVICE
    d = resp["data"]
    if args.action == "show":
        # Explicitly requested by the user: print the secrets to the terminal.
        print(f"API token:            {d['api_token']}")
        print(f"Generated AP password: {d['ap_password_generated']}")
        return EXIT_OK
    if args.action in ("fetch", "rotate-token"):
        save_local(token=d["api_token"])
    emit({"stored_token_in": str(LOCAL_CONFIG), "action": args.action}, args.json)
    return EXIT_OK


def _mqtt_args(args) -> dict:
    a = {}
    if args.enable:
        a["enabled"] = True
    if args.disable:
        a["enabled"] = False
    for opt, key in (("broker", "host"), ("user", "username"), ("client_id", "client_id"),
                     ("prefix", "topic_prefix"), ("discovery_prefix", "discovery_prefix")):
        v = getattr(args, opt)
        if v is not None:
            a[key] = v
    if args.mqtt_port is not None:
        a["port"] = args.mqtt_port
    if args.discovery is not None:
        a["discovery"] = args.discovery == "on"
    if args.raw is not None:
        a["raw_telegrams"] = args.raw == "on"
    if args.clear_password:
        a["password_clear"] = True
    if args.ask_password:
        pw = getpass.getpass("MQTT password (input hidden, empty = unchanged): ")
        if pw:
            a["password"] = pw
    return a


def cmd_display(args) -> int:
    """Display status, settings (JSON object as in PUT /display), remote control."""
    if args.action == "status":
        return device_call(args, "display")
    if args.action == "set":
        try:
            body = json.loads(args.value or "")
        except ValueError:
            print('set expects a JSON object, e.g. \'{"power":"timeout","timeout_s":60}\'', file=sys.stderr)
            return EXIT_USAGE
        if not isinstance(body, dict) or not body:
            print("set expects a non-empty JSON object", file=sys.stderr)
            return EXIT_USAGE
        return device_call(args, "display_set", body)
    if args.action in ("next", "prev", "wake", "off", "test"):
        return device_call(args, "display_action", {"action": args.action})
    # scan
    client = make_client(args)
    try:
        body = json.loads(args.value) if args.value else {}
        r = client.request("display_scan", body)
        if not r.get("ok"):
            emit({"error": r.get("error")}, args.json)
            return EXIT_DEVICE
        jid = r["data"]["job_id"]
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            time.sleep(0.5)
            j = client.request("job", {"id": jid})
            if j.get("ok") and j["data"].get("state") == "done":
                emit(j["data"], args.json)
                return EXIT_OK
        emit({"error": {"code": "timeout", "message": "scan job did not finish"}}, args.json)
        return EXIT_DEVICE
    finally:
        client.close()


def _poll_job(client, jid: int, seconds: float, as_json: bool) -> int:
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        time.sleep(1.0)
        j = client.request("job", {"id": jid})
        if j.get("ok") and j["data"].get("state") == "done":
            emit(j["data"], as_json)
            res = j["data"].get("result") or {}
            return EXIT_OK if res.get("ok", True) else EXIT_DEVICE
    emit({"error": {"code": "timeout", "message": "job did not finish"}}, as_json)
    return EXIT_DEVICE


def _start_job(args, cmd: str, body: dict, seconds: float) -> int:
    client = make_client(args)
    try:
        r = client.request(cmd, body)
        if not r.get("ok"):
            emit({"error": r.get("error")}, args.json)
            return EXIT_DEVICE
        return _poll_job(client, r["data"]["job_id"], seconds, args.json)
    finally:
        client.close()


def _json_arg(value: str | None, example: str):
    try:
        body = json.loads(value or "")
    except ValueError:
        print(f"expects a JSON object, e.g. '{example}'", file=sys.stderr)
        return None
    if not isinstance(body, dict) or not body:
        print("expects a non-empty JSON object", file=sys.stderr)
        return None
    return body


HW_PINS = ("sck", "miso", "mosi", "cs", "rst", "irq", "busy", "tcxo_en", "rxen", "txen")


def cmd_hardware(args) -> int:
    """Self-built hardware: radio chip and pins, SD card pins. All but show and discard restart the device."""
    if args.action == "show":
        return device_call(args, "hardware")
    if args.action in ("test", "discard"):
        return device_call(args, "hardware_" + args.action)
    if args.action == "reset":
        if not args.yes:
            print("reset forgets the radio chip and all its pins; repeat with --yes", file=sys.stderr)
            return EXIT_USAGE
        return device_call(args, "hardware_reset")
    body = {k: getattr(args, k) for k in HW_PINS if getattr(args, k) is not None}
    if args.action == "sd-off":
        return device_call(args, "hardware_sd_set", dict.fromkeys(("sck", "miso", "mosi", "cs"), -1))
    if args.action == "sd-set":
        if not body:
            print("sd-set expects the pins, e.g. --sck 14 --miso 33 --mosi 13 --cs 32", file=sys.stderr)
            return EXIT_USAGE
        return device_call(args, "hardware_sd_set", body)
    if args.chip:
        body["chip"] = args.chip
    if args.tcxo_v is not None:
        body["tcxo_v"] = args.tcxo_v
    if args.dio2_rf_switch:
        body["dio2_rf_switch"] = args.dio2_rf_switch == "on"
    if not body:
        print("set expects at least one value, e.g. --chip SX1276 --sck 18 --miso 19 --mosi 23 --cs 5 --rst 14 --irq 26",
              file=sys.stderr)
        return EXIT_USAGE
    return device_call(args, "hardware_set", body)


def cmd_sd(args) -> int:
    """SD card: status, settings, mount/eject, format, file list, download."""
    a = args.action
    if a == "status":
        return device_call(args, "storage")
    if a == "set":
        body = _json_arg(args.value, '{"logging":true,"raw_hex":true,"retention_months":24}')
        return EXIT_USAGE if body is None else device_call(args, "storage_set", body)
    if a in ("mount", "eject", "flush"):
        return device_call(args, "storage_action", {"action": a})
    if a == "files":
        return device_call(args, "storage_files", {"dir": args.value or "/meterscope"})
    if a == "format":
        if not args.yes:
            ans = input("Format the SD card? EVERYTHING on it is deleted. Type FORMAT: ")
            if ans.strip() != "FORMAT":
                print("aborted")
                return EXIT_USAGE
        return _start_job(args, "storage_format", {"confirm": "FORMAT"}, 240)
    # download (HTTP only, streamed to a file)
    if not args.value or not args.output:
        print("download needs a path below /meterscope and --output FILE", file=sys.stderr)
        return EXIT_USAGE
    if not args.host:
        print("download needs --host (HTTP)", file=sys.stderr)
        return EXIT_USAGE
    base = (args.host if args.host.startswith("http") else "http://" + args.host).rstrip("/")
    req = urllib.request.Request(base + "/api/v1/storage/download?" + urllib.parse.urlencode({"path": args.value}))
    tok = load_token()
    if tok:
        req.add_header("Authorization", "Bearer " + tok)
    try:
        with urllib.request.urlopen(req, timeout=max(args.timeout, 30)) as r, open(args.output, "wb") as f:
            n = 0
            while True:
                chunk = r.read(8192)
                if not chunk:
                    break
                f.write(chunk)
                n += len(chunk)
    except (urllib.error.URLError, OSError) as e:
        emit({"error": {"code": "download_failed", "message": str(e)}}, args.json)
        return EXIT_DEVICE
    emit({"saved": args.output, "bytes": n}, args.json)
    return EXIT_OK


def update_online(args) -> int:
    """Online update (D59): --check, --online or --set '<json>'."""
    if args.set:
        try:
            cargs = json.loads(args.set)
        except ValueError as e:
            emit({"error": {"code": "usage", "message": f"--set needs JSON: {e}"}}, args.json)
            return EXIT_USAGE
        return device_call(args, "ota_online_set", cargs)
    client = make_client(args)
    try:
        before = client.request("system").get("data", {})
        resp = client.request("ota_install" if args.online else "ota_check")
        if not resp.get("ok"):
            emit({"error": resp.get("error")}, args.json)
            return EXIT_DEVICE
        t0 = time.monotonic()
        st = {}
        while time.monotonic() - t0 < 240:
            time.sleep(1)
            try:
                r = client.request("ota_status")
            except TransportError:
                break  # device restarts
            st = r.get("data", {})
            if st.get("state") == "restarting":
                break
            if st.get("online", {}).get("state") == "idle" and st.get("state") not in ("receiving", "verifying"):
                emit(st.get("online"), args.json)
                err = st["online"].get("error")
                return EXIT_DEVICE if err and (args.online or err.get("during") == "check") else EXIT_OK
    finally:
        client.close()
    if not args.online:
        emit({"error": {"code": "timeout", "message": "no result within 4 minutes"}}, args.json)
        return EXIT_TRANSPORT
    new_version = (st.get("online", {}).get("latest") or {}).get("version")
    if args.no_wait:
        emit({"result": "restarting", "version": new_version}, args.json)
        return EXIT_OK
    time.sleep(4)
    deadline = time.monotonic() + 120
    while time.monotonic() < deadline:
        try:
            c = make_client(args)
            try:
                s = c.request("system")
            finally:
                c.close()
            d = s.get("data", {})
            if s.get("ok") and d.get("boot_id") and d.get("boot_id") != before.get("boot_id"):
                ok = d.get("firmware") == new_version
                emit({"result": "ok" if ok else "rolled_back", "running": d.get("firmware"), "expected": new_version,
                      "total_s": round(time.monotonic() - t0, 1)}, args.json)
                return EXIT_OK if ok else EXIT_DEVICE
        except TransportError:
            pass
        time.sleep(2)
    emit({"error": {"code": "timeout", "message": "device did not come back within 2 minutes"}}, args.json)
    return EXIT_TRANSPORT


def cmd_update(args) -> int:
    """Firmware update over the network (D58/D59): status, a firmware file, or online."""
    if args.check or args.online or args.set:
        if args.file:
            print("--file cannot be combined with --check/--online/--set", file=sys.stderr)
            return EXIT_USAGE
        return update_online(args)
    if not args.file:
        return device_call(args, "ota_status")
    if not args.host:
        print("update needs --host (HTTP)", file=sys.stderr)
        return EXIT_USAGE
    try:
        data = open(args.file, "rb").read()
    except OSError as e:
        emit({"error": {"code": "file", "message": str(e)}}, args.json)
        return EXIT_USAGE
    i = data.find(b"WMBSIMG1")
    if data[:1] != b"\xe9" or i < 0:
        emit({"error": {"code": "invalid_image", "message": "not a wMBusScope firmware file (use ...-firmware.bin)"}}, args.json)
        return EXIT_USAGE
    new_version = data[i + 44:i + 76].split(b"\0")[0].decode(errors="replace")
    base = (args.host if args.host.startswith("http") else "http://" + args.host).rstrip("/") + "/api/v1"
    client = HttpClient(args.host, timeout=max(args.timeout, 5))
    before = client.request("system").get("data", {})
    req = urllib.request.Request(base + "/system/update", data=data, method="POST")
    req.add_header("Content-Type", "application/octet-stream")
    tok = load_token()
    if tok:
        req.add_header("Authorization", "Bearer " + tok)
    t0 = time.monotonic()
    try:
        with urllib.request.urlopen(req, timeout=180) as r:
            body = json.loads(r.read() or b"{}")
    except urllib.error.HTTPError as e:
        try:
            err = json.loads(e.read() or b"{}").get("error", {})
        except ValueError:
            err = {"code": f"http_{e.code}"}
        emit({"error": err}, args.json)
        return EXIT_DEVICE
    except (urllib.error.URLError, OSError) as e:
        emit({"error": {"code": "upload_failed", "message": str(e)}}, args.json)
        return EXIT_TRANSPORT
    upload_s = round(time.monotonic() - t0, 1)
    if args.no_wait:
        emit({"uploaded": len(data), "upload_s": upload_s, "status": body}, args.json)
        return EXIT_OK
    # Wait for the new boot.
    time.sleep(4)
    deadline = time.monotonic() + 120
    while time.monotonic() < deadline:
        try:
            s = HttpClient(args.host, timeout=3).request("system")
            d = s.get("data", {})
            if s.get("ok") and d.get("boot_id") and d.get("boot_id") != before.get("boot_id"):
                ok = d.get("firmware") == new_version
                emit({"result": "ok" if ok else "rolled_back", "running": d.get("firmware"), "expected": new_version,
                      "bytes": len(data), "upload_s": upload_s, "total_s": round(time.monotonic() - t0, 1)}, args.json)
                return EXIT_OK if ok else EXIT_DEVICE
        except TransportError:
            pass
        time.sleep(2)
    emit({"error": {"code": "timeout", "message": "device did not come back within 2 minutes"}}, args.json)
    return EXIT_TRANSPORT


# ---- configuration backup (D65) ----------------------------------------------------------
BACKUP_SECTIONS = ["meters", "costs", "network", "mqtt", "mail", "modbus", "display", "radio", "system", "hardware",
                   "history"]
BACKUP_PASS_ENV = "WMBUSSCOPE_BACKUP_PASSPHRASE"


def _backup_passphrase(confirm: bool) -> str:
    """Never from the command line: environment variable or hidden prompt."""
    pw = os.environ.get(BACKUP_PASS_ENV)
    if pw:
        return pw
    pw = getpass.getpass("Backup passphrase (8-64 characters, not shown): ")
    if confirm and getpass.getpass("Repeat passphrase: ") != pw:
        raise ValueError("the passphrases differ")
    return pw


def _http_raw(host: str, method: str, path: str, data: bytes | None = None, ctype: str | None = None,
              timeout: float = 60) -> tuple[int, bytes, dict]:
    base = (host if host.startswith("http") else "http://" + host).rstrip("/") + "/api/v1"
    req = urllib.request.Request(base + path, data=data, method=method)
    tok = load_token()
    if tok:
        req.add_header("Authorization", "Bearer " + tok)
    if ctype:
        req.add_header("Content-Type", ctype)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.status, r.read(), dict(r.headers)
    except urllib.error.HTTPError as e:
        return e.code, e.read(), dict(e.headers)


def _backup_job(client, body_cmd: tuple[str, str], body: dict, host: str) -> dict:
    """Starts an export/inspect/restore job and waits for its result."""
    st, raw, _ = _http_raw(host, body_cmd[0], body_cmd[1], json.dumps(body).encode(), "application/json")
    try:
        j = json.loads(raw or b"{}")
    except ValueError:
        j = {}
    if st != 202:
        return {"ok": False, "code": j.get("error", {}).get("code", f"http_{st}"),
                "message": j.get("error", {}).get("message")}
    jid = j["job_id"]
    for _ in range(900):
        time.sleep(1)
        r = client.request("job", {"id": jid})
        if r.get("ok") and r["data"].get("state") == "done":
            res = r["data"].get("result", {})
            res["job_id"] = jid
            return res
    return {"ok": False, "code": "timeout", "message": "job did not finish within 15 minutes"}


def backup_decrypt(data: bytes, passphrase: str) -> bytes:
    """Decrypts a .jsonl.enc file locally (needs the 'cryptography' package)."""
    import hashlib
    import hmac
    import struct
    try:
        from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
    except ImportError as exc:
        raise ValueError("decrypt needs: python -m pip install cryptography") from exc
    if data[:8] != b"WMBSENC1" or len(data) < 48 + 32 or data[8] != 1:
        raise ValueError("not an encrypted wMBusScope backup")
    iters = struct.unpack("<I", data[12:16])[0]
    salt, nonce = data[16:32], data[32:48]
    k = hashlib.pbkdf2_hmac("sha256", passphrase.encode(), salt, iters, 64)
    tag = hmac.new(k[32:], data[:-32], hashlib.sha256).digest()
    if not hmac.compare_digest(tag, data[-32:]):
        raise ValueError("wrong passphrase or damaged file")
    return Cipher(algorithms.AES(k[:32]), modes.CTR(nonce)).decryptor().update(data[48:-32])


def cmd_backup(args) -> int:
    a = args.action
    if a == "decrypt":
        if not args.file or not args.output:
            print("decrypt needs FILE and --output", file=sys.stderr)
            return EXIT_USAGE
        try:
            plain = backup_decrypt(open(args.file, "rb").read(), _backup_passphrase(False))
        except (OSError, ValueError) as e:
            emit({"error": {"code": "decrypt", "message": str(e)}}, args.json)
            return EXIT_DEVICE
        with open(args.output, "wb") as f:
            f.write(plain)
        emit({"output": args.output, "bytes": len(plain),
              "note": "the file contains AES keys and passwords in plain text: keep it safe and delete it after use"},
             args.json)
        return EXIT_OK
    if a == "status":
        return device_call(args, "backup")
    if a == "discard":
        return device_call(args, "backup_discard")
    if not args.host:
        print("backup %s needs --host (HTTP)" % a, file=sys.stderr)
        return EXIT_USAGE
    client = HttpClient(args.host, timeout=max(args.timeout, 5))
    if a == "export":
        body = {"history": bool(args.history)}
        if args.encrypt:
            try:
                body["passphrase"] = _backup_passphrase(True)
            except ValueError as e:
                emit({"error": {"code": "passphrase", "message": str(e)}}, args.json)
                return EXIT_USAGE
        res = _backup_job(client, ("POST", "/backup/export"), body, args.host)
        if not res.get("ok"):
            emit({"error": {"code": res.get("code"), "message": res.get("message")}}, args.json)
            return EXIT_DEVICE
        st, data, _ = _http_raw(args.host, "GET", "/backup/download?id=%d" % res["job_id"], timeout=120)
        if st != 200:
            emit({"error": {"code": f"http_{st}", "message": "download failed"}}, args.json)
            return EXIT_DEVICE
        out = args.output or res.get("filename") or "wmbusscope-backup.jsonl"
        with open(out, "wb") as f:
            f.write(data)
        res.pop("job_id", None)
        res["output"] = out
        emit(res, args.json)
        return EXIT_OK
    if a in ("inspect", "restore"):
        if not args.file:
            print("%s needs the backup FILE" % a, file=sys.stderr)
            return EXIT_USAGE
        try:
            data = open(args.file, "rb").read()
        except OSError as e:
            emit({"error": {"code": "file", "message": str(e)}}, args.json)
            return EXIT_USAGE
        st, raw, _ = _http_raw(args.host, "POST", "/backup/upload", data, "application/octet-stream", timeout=300)
        up = json.loads(raw or b"{}") if raw[:1] == b"{" else {}
        if st != 200:
            emit({"error": up.get("error", {"code": f"http_{st}"})}, args.json)
            return EXIT_DEVICE
        body = {}
        if up.get("encrypted"):
            body["passphrase"] = _backup_passphrase(False)
        if a == "restore":
            secs = [x.strip() for x in (args.sections or "").split(",") if x.strip()]
            bad = [x for x in secs if x not in BACKUP_SECTIONS]
            if not secs or bad:
                print("--sections: comma separated list of " + ",".join(BACKUP_SECTIONS), file=sys.stderr)
                return EXIT_USAGE
            if not args.yes:
                ans = input("Restore %s on %s? Current values of these areas are replaced. [y/N] "
                            % (",".join(secs), args.host))
                if ans.strip().lower() not in ("y", "yes", "j", "ja"):
                    return EXIT_USAGE
            body.update({"sections": secs, "confirm": "RESTORE"})
            res = _backup_job(client, ("POST", "/backup/restore"), body, args.host)
        else:
            res = _backup_job(client, ("POST", "/backup/inspect"), body, args.host)
        res.pop("job_id", None)
        emit(res, args.json)
        return EXIT_OK if res.get("ok") else EXIT_DEVICE
    return EXIT_USAGE


def cmd_mail(args) -> int:
    """E-mail reports: status, settings (JSON; password only interactively),
    test mail, report preview."""
    a = args.action
    if a == "status":
        return device_call(args, "mail")
    body = {}
    if args.value and a in ("set", "test"):
        body = _json_arg(args.value, '{"enabled":true,"host":"smtp.example.com","port":587}')
        if body is None:
            return EXIT_USAGE
    if "password" in body:
        print("the password is never passed as an argument: use --password-prompt", file=sys.stderr)
        return EXIT_USAGE
    if args.password_prompt:
        import getpass
        body["password"] = getpass.getpass("SMTP password (not shown): ")
    if a == "set":
        if not body:
            print("nothing to change", file=sys.stderr)
            return EXIT_USAGE
        return device_call(args, "mail_set", body)
    if a == "test":
        return _start_job(args, "mail_test", body, 90)
    if args.value not in ("daily", "weekly", "monthly"):
        print("send needs daily|weekly|monthly", file=sys.stderr)
        return EXIT_USAGE
    return _start_job(args, "mail_send", {"report": args.value}, 90)


def cmd_mqtt(args) -> int:
    """MQTT status, configuration and connection test. The password is only
    read interactively (never as an argument) and never printed."""
    if args.action == "status":
        return device_call(args, "mqtt")
    a = _mqtt_args(args)
    if args.action == "set":
        if not a:
            print("nothing to change (see --help)", file=sys.stderr)
            return EXIT_USAGE
        return device_call(args, "mqtt_set", a)
    # test: start job and poll it
    client = make_client(args)
    try:
        r = client.request("mqtt_test", a)
        if not r.get("ok"):
            emit({"error": r.get("error")}, args.json)
            return EXIT_DEVICE
        jid = r["data"]["job_id"]
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            time.sleep(1.0)
            j = client.request("job", {"id": jid})
            if j.get("ok") and j["data"].get("state") == "done":
                emit(j["data"], args.json)
                return EXIT_OK if j["data"]["result"]["ok"] else EXIT_DEVICE
        emit({"error": {"code": "timeout", "message": "test job did not finish"}}, args.json)
        return EXIT_DEVICE
    finally:
        client.close()


MODBUS_EXCEPTIONS = {1: "illegal function", 2: "illegal data address", 3: "illegal data value"}


def modbus_read(host: str, port: int, address: int, count: int, unit: int = 1, function: int = 4,
                timeout: float = 5.0) -> list[int]:
    """Plain Modbus TCP read (function 03/04), no extra package needed."""
    pdu = struct.pack(">BHH", function, address, count)
    tid = int(time.monotonic() * 1000) & 0xFFFF
    adu = struct.pack(">HHHB", tid, 0, len(pdu) + 1, unit) + pdu
    try:
        return _modbus_exchange(host, port, adu, tid, timeout)
    except OSError as exc:  # refused, reset (address not allowed), timeout
        raise TransportError(f"Modbus TCP {host}:{port}: {exc}") from exc


def _modbus_exchange(host: str, port: int, adu: bytes, tid: int, timeout: float) -> list[int]:
    with socket.create_connection((host, port), timeout=timeout) as s:
        s.sendall(adu)
        head = b""
        while len(head) < 7:
            chunk = s.recv(7 - len(head))
            if not chunk:
                raise TransportError("connection closed by the device")
            head += chunk
        rtid, proto, length, _ = struct.unpack(">HHHB", head)
        body = b""
        while len(body) < length - 1:
            chunk = s.recv(length - 1 - len(body))
            if not chunk:
                raise TransportError("connection closed by the device")
            body += chunk
    if rtid != tid or proto != 0:
        raise TransportError("unexpected Modbus response header")
    if body[0] & 0x80:
        code = body[1]
        raise TransportError(f"Modbus exception {code}: {MODBUS_EXCEPTIONS.get(code, 'unknown')}")
    n = body[1] // 2
    return list(struct.unpack(">" + "H" * n, body[2:2 + 2 * n]))


def _modbus_decode(regs: list[int], fields: list[dict], low_first: bool) -> dict:
    out = {}
    for f in fields:
        o = f["offset"]
        if o >= len(regs):
            continue
        t = f["type"]
        if t.endswith("32"):
            if o + 1 >= len(regs):
                continue
            hi, lo = (regs[o + 1], regs[o]) if low_first else (regs[o], regs[o + 1])
            raw = struct.pack(">HH", hi, lo)
            v = {"float32": ">f", "int32": ">i", "uint32": ">I"}[t]
            val = struct.unpack(v, raw)[0]
            if t == "float32":
                val = None if val != val else round(val, 6)
            elif t == "uint32" and val == 0xFFFFFFFF:
                val = None
        else:
            val = regs[o]
            if t == "int16":
                val = val - 0x10000 if val & 0x8000 else val
                if val == -32768:
                    val = None
        if f["key"] == "status":
            val = f"0x{val:04X}"
        out[f["key"]] = val
    return out


def cmd_modbus(args) -> int:
    """Modbus TCP server (D68): status, settings, test read over Modbus TCP."""
    if args.action == "status":
        return device_call(args, "modbus")
    if args.action == "set":
        if not args.value:
            print("set needs a JSON object, e.g. '{\"enabled\": true}'", file=sys.stderr)
            return EXIT_USAGE
        return device_call(args, "modbus_set", json.loads(args.value))
    # read: over Modbus TCP itself
    if not args.host:
        print("read needs --host (the device's IP address or hostname)", file=sys.stderr)
        return EXIT_USAGE
    layout = None
    word_low = args.word_order == "low_first"
    if args.slot or args.system:
        info = HttpClient(args.host, timeout=max(args.timeout, 5.0))
        try:
            r = info.request("modbus")
        finally:
            info.close()
        if not r.get("ok"):
            emit({"error": r.get("error")}, args.json)
            return EXIT_DEVICE
        layout = r["data"]["layout"]
        if args.word_order is None:
            word_low = r["data"].get("word_order") == "low_first"
    if args.slot:
        address, count, fields = (args.slot - 1) * layout["slot_stride"], 36, layout["point"]
    elif args.system:
        address, count, fields = layout["system_base"], 18, layout["system"]
    else:
        address = args.start - 30001 if args.start >= 30001 else args.start
        count, fields = args.count, None
    regs = modbus_read(args.host, args.mb_port, address, count, unit=args.unit,
                       function=3 if args.holding else 4, timeout=max(args.timeout, 5.0))
    res = {"register": 30001 + address if not args.holding else 40001 + address, "count": count, "raw": regs}
    if fields:
        res["values"] = _modbus_decode(regs, fields, word_low)
        res["word_order"] = "low_first" if word_low else "high_first"
    emit(res, args.json)
    return EXIT_OK


def cmd_network(args) -> int:
    a = args.action
    if a == "status":
        return device_call(args, "network")
    if a == "confirm":
        return device_call(args, "network_confirm")
    if a == "roaming":
        # Move to a stronger access point of the same network (mesh, D60)
        if args.roam == "check":
            return device_call(args, "network_roaming_check")
        if args.roam in ("on", "off"):
            return device_call(args, "network_roaming_set", {"enabled": args.roam == "on"})
        print("network roaming needs --roam on|off|check", file=sys.stderr)
        return EXIT_USAGE
    if a == "rollback":
        return device_call(args, "network_rollback")
    if a == "reset":
        if not args.yes:
            ans = input("Reset network settings to the setup AP? Meters and radio settings are kept. Type RESET: ")
            if ans.strip() != "RESET":
                print("aborted")
                return EXIT_USAGE
        return device_call(args, "network_reset", {"confirm": "RESET"})
    if a == "scan":
        client = make_client(args)
        try:
            r = client.request("network_scan")
            if not r.get("ok"):
                emit({"error": r.get("error")}, args.json)
                return EXIT_DEVICE
            job = r["data"]["job_id"]
            for _ in range(20):
                time.sleep(1)
                s = client.request("job", {"id": job})
                if s.get("ok") and s["data"].get("state") != "running":
                    emit(s["data"], args.json)
                    return EXIT_OK if s["data"].get("state") == "done" else EXIT_DEVICE
        finally:
            client.close()
        emit({"error": {"code": "timeout", "message": "scan did not finish"}}, args.json)
        return EXIT_TRANSPORT
    # set
    body: dict = {}
    sta: dict = {}
    if args.ssid is not None:
        sta["ssid"] = args.ssid
        sta["enabled"] = True
    if args.sta_off:
        sta["enabled"] = False
    if args.ask_password:
        pw = getpass.getpass("WLAN password (input hidden, empty = unchanged): ")
        if pw:
            sta["password"] = pw
    if args.dhcp:
        sta["dhcp"] = True
    if args.static:
        sta["dhcp"] = False
        for k in ("ip", "mask", "gateway", "dns1", "dns2"):
            v = getattr(args, k)
            if v is not None:
                sta[k] = v
    if sta:
        body["sta"] = sta
    if args.hostname:
        body["hostname"] = args.hostname
    if args.ap_mode:
        body["ap"] = {"mode": args.ap_mode}
    if args.confirm_timeout:
        body["confirm_timeout_s"] = args.confirm_timeout
    if not body:
        emit({"error": {"code": "usage", "message": "nothing to change"}}, args.json)
        return EXIT_USAGE
    return device_call(args, "network_set", body)


def cmd_analyze(args) -> int:
    emit(analyze_file(args.file), args.json)
    return EXIT_OK


def main(argv=None) -> int:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass
    # Common options are accepted before and after the sub command.
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--port", default=argparse.SUPPRESS, help="serial port, e.g. COM7")
    common.add_argument("--host", default=argparse.SUPPRESS, help="device IP/hostname for HTTP transport")
    common.add_argument("--transport", choices=["usb", "http"], default=argparse.SUPPRESS)
    common.add_argument("--timeout", type=float, default=argparse.SUPPRESS, help="response timeout in seconds")
    common.add_argument("--json", action="store_true", default=argparse.SUPPRESS, help="JSON output")
    common.add_argument("--reset", action="store_true", default=argparse.SUPPRESS,
                        help="reset the board via RTS after opening the port")
    ap = argparse.ArgumentParser(prog="wmbusscope", parents=[common],
                                 description="wMBusScope device tool (USB serial / HTTP)")
    sub = ap.add_subparsers(dest="command", required=True)

    def add(name, help_):
        return sub.add_parser(name, parents=[common], help=help_)

    add("ports", "list serial ports and likely wMBusScope candidates")
    add("ping", "check that the firmware answers")
    add("system", "MCU, board profile, firmware, memory")
    add("status", "application, radio and system state")
    add("diagnostics", "hardware self test results, counters, task stacks")
    add("stats", "reception counters and ring buffer state")
    m = add("monitor", "print protocol lines for a bounded time")
    m.add_argument("--duration", type=float, default=10.0)

    sc = add("scan", "start/stop/status of reception")
    sc.add_argument("action", choices=["start", "stop", "status"])

    r = add("radio", "radio profiles and configuration")
    r.add_argument("action", choices=["get", "profiles", "set", "save", "defaults", "regs"])
    r.add_argument("--profile")
    r.add_argument("--autostart", choices=["on", "off"])

    mt = add("meters", "whitelist of own meters")
    mt.add_argument("action", choices=["list", "add", "remove", "rename", "key-set", "key-clear", "point", "change",
                                       "change-edit", "change-undo", "ref-add", "ref-remove"],
                    help="key-set asks for the AES key interactively (never as an argument). Measuring point "
                         "(meter change): point, change --date --old-end --new-start [--new-id], change-edit, "
                         "change-undo, ref-add --date --value [--meter], ref-remove --index")
    mt.add_argument("id", nargs="?")
    mt.add_argument("--manufacturer")
    mt.add_argument("--name")
    mt.add_argument("--new-id", help="change: number of the new meter (omit for a correction of the same meter)")
    mt.add_argument("--date", help="change/ref-add: YYYY-MM-DD")
    mt.add_argument("--old-end", help="change: end reading of the old meter, e.g. 128.450")
    mt.add_argument("--new-start", help="change: start reading of the new meter, e.g. 0.000")
    mt.add_argument("--value", help="ref-add: reading on the display")
    mt.add_argument("--meter", help="ref-add: meter of that reading (default: current)")
    mt.add_argument("--index", type=int, help="ref-remove: number of the reading (see point)")

    tg = add("telegrams", "own telegrams from the ring buffer")
    tg.add_argument("--after", type=int, default=0)
    tg.add_argument("--limit", type=int, default=4)
    tg.add_argument("--meter")
    tg.add_argument("--seq", type=int, help="one telegram with its decoded value list")

    ct = add("catalog", "device catalog: manufacturers, device families, support levels")
    ct.add_argument("action", nargs="?", default="summary", choices=["summary", "manufacturers", "families", "lookup"])
    ct.add_argument("--q", help="search text")
    ct.add_argument("--class", dest="cls", help="device class (families)")
    ct.add_argument("--min-level", type=int, help="minimum support level (families)")
    ct.add_argument("--manufacturer", help="3-letter code (families, lookup)")
    ct.add_argument("--version", help="hex (lookup)")
    ct.add_argument("--type", dest="dtype", help="hex device type (lookup)")
    ct.add_argument("--offset", type=int, default=0)
    ct.add_argument("--limit", type=int)

    cp = add("capture", "record own telegrams and statistics into a JSONL file")
    cp.add_argument("--duration", type=float, required=True, help="seconds")
    cp.add_argument("--output", required=True)
    cp.add_argument("--poll-interval", type=float, default=5.0)
    cp.add_argument("--stats-interval", type=float, default=60.0)
    cp.add_argument("--include-buffer", action="store_true", help="also write telegrams already buffered")

    an = add("analyze", "summarise a capture file")
    an.add_argument("file")

    add("health", "health state with warnings")
    add("capabilities", "supported modes and interfaces")
    add("selftest", "non-destructive self test")
    add("storage", "storage status")
    add("restart", "controlled restart")
    lg = add("logs", "redacted system log")
    lg.add_argument("--limit", type=int, default=24)
    lg.add_argument("--after", type=int, default=0)

    dv = add("devices", "all devices in range (header data, RAM only)")
    dv.add_argument("--medium", help="filter by medium name, e.g. water, cold_water")
    dv.add_argument("--clear", action="store_true", help="clear the list (frees its memory outside a search)")
    dv.add_argument("--scan", type=int, metavar="MIN", help="start a device search for MIN minutes (1..240, D69)")
    dv.add_argument("--stop", action="store_true", help="stop recording (search or continuous), keep the list")
    dv.add_argument("--continuous", choices=["on", "off"], help="record permanently (expert setting, persisted)")
    ac = add("access", "show or set access mode (open|token)")
    ac.add_argument("mode", nargs="?", choices=["open", "token"])

    au = add("auth", "USB only: fetch/show/rotate API token and AP password")
    au.add_argument("action", choices=["fetch", "show", "rotate-token", "rotate-ap-password"])

    dp = add("display", "OLED display: status, set '<json>', next/prev/wake/off/test, scan ['{\"sda\":21,\"scl\":22}']")
    dp.add_argument("action", choices=["status", "set", "next", "prev", "wake", "off", "test", "scan"])
    dp.add_argument("value", nargs="?", help="JSON object for set / scan")

    hw = add("hardware", "self-built hardware: show, set (radio chip and GPIOs), test, discard (failed attempt), reset, "
                         "sd-set (--sck --miso --mosi --cs of an SD card), sd-off")
    hw.add_argument("action", choices=["show", "set", "test", "discard", "reset", "sd-set", "sd-off"])
    hw.add_argument("--chip", choices=["SX1276", "SX1262", "CC1101"], type=str.upper)
    for pin, text in (("sck", "SPI clock"), ("miso", "SPI MISO"), ("mosi", "SPI MOSI"), ("cs", "chip select (NSS)"),
                      ("rst", "radio reset (not CC1101)"), ("irq", "DIO1, CC1101: GDO0 or GDO2"), ("busy", "SX1262: BUSY"),
                      ("tcxo_en", "SX1276: TCXO supply"), ("rxen", "antenna switch RXEN"),
                      ("txen", "antenna switch TXEN")):
        hw.add_argument("--" + pin.replace("_", "-"), dest=pin, type=int, metavar="GPIO", help=text + ", -1 = not connected")
    hw.add_argument("--tcxo-v", dest="tcxo_v", type=float, help="SX1262: TCXO voltage on DIO3, 0 = crystal")
    hw.add_argument("--dio2-rf-switch", dest="dio2_rf_switch", choices=["on", "off"], help="SX1262: DIO2 drives the antenna switch")
    hw.add_argument("--yes", action="store_true", help="confirm reset")

    sd = add("sd", "SD card: status, set '<json>', mount, eject, format, files [dir], download <path> --output FILE")
    sd.add_argument("action", choices=["status", "set", "mount", "eject", "flush", "format", "files", "download"])
    sd.add_argument("value", nargs="?", help="JSON for set, directory for files, path for download")
    sd.add_argument("--output", help="target file for download")
    sd.add_argument("--yes", action="store_true", help="format without the interactive question")

    up = add("update", "firmware update: status, --file ...-firmware.bin --host IP, or online: --check / --online / --set JSON")
    up.add_argument("--file", help="firmware file (wmbusscope-<version>-<board>-firmware.bin)")
    up.add_argument("--check", action="store_true", help="online: look for a new version now")
    up.add_argument("--online", action="store_true", help="online: download and install the newest version")
    up.add_argument("--set", metavar="JSON", help="""online settings, e.g. '{"check":true,"beta":true,"auto_install":false,"auto_hour":3}'""")
    up.add_argument("--no-wait", action="store_true", help="do not wait for the restart")

    bk = add("backup", "configuration backup: status, export, inspect FILE, restore FILE --sections ..., decrypt FILE")
    bk.add_argument("action", choices=["status", "export", "inspect", "restore", "decrypt", "discard"])
    bk.add_argument("file", nargs="?", help="backup file for inspect/restore/decrypt")
    bk.add_argument("--output", help="target file for export/decrypt")
    bk.add_argument("--history", action="store_true", help="export: include the daily consumption history")
    bk.add_argument("--encrypt", action="store_true",
                    help="export: encrypted, with AES keys and passwords (passphrase from %s or prompt)" % BACKUP_PASS_ENV)
    bk.add_argument("--sections", help="restore: " + ",".join(BACKUP_SECTIONS))
    bk.add_argument("--yes", action="store_true", help="restore without the interactive question")

    hi = add("history", "consumption history of an own meter from the SD card")
    hi.add_argument("meter_id")
    hi.add_argument("--month", action="store_true", help="per month instead of per day")
    hi.add_argument("--count", type=int, default=0, help="days (1..100) or months (1..36)")

    ml = add("mail", "e-mail reports: status, set '<json>', test ['<json>'], send daily|weekly|monthly")
    ml.add_argument("action", choices=["status", "set", "test", "send"])
    ml.add_argument("value", nargs="?", help="JSON for set/test, report type for send")
    ml.add_argument("--password-prompt", action="store_true", help="ask for the SMTP password interactively")

    mq = add("mqtt", "MQTT / Home Assistant: status, set, test")
    mq.add_argument("action", choices=["status", "set", "test"])
    eg = mq.add_mutually_exclusive_group()
    eg.add_argument("--enable", action="store_true")
    eg.add_argument("--disable", action="store_true")
    mq.add_argument("--broker", help="broker hostname or IPv4")
    mq.add_argument("--mqtt-port", type=int, help="broker port (default 1883)")
    mq.add_argument("--user", help="broker user name")
    mq.add_argument("--ask-password", action="store_true", help="prompt for the broker password (never as argument)")
    mq.add_argument("--clear-password", action="store_true")
    mq.add_argument("--client-id")
    mq.add_argument("--prefix", help="topic prefix (default wmbusscope)")
    mq.add_argument("--discovery", choices=["on", "off"], help="Home Assistant discovery")
    mq.add_argument("--discovery-prefix", help="default homeassistant")
    mq.add_argument("--raw", choices=["on", "off"], help="forward own raw telegrams")

    mb = add("modbus", "Modbus TCP server: status, set '<json>', read (test read over Modbus TCP, needs --host)")
    mb.add_argument("action", choices=["status", "set", "read"])
    mb.add_argument("value", nargs="?", help="JSON for set, e.g. '{\"enabled\": true, \"allow\": \"192.168.1.20\"}'")
    mb.add_argument("--slot", type=int, help="read: block of measuring point n (decoded)")
    mb.add_argument("--system", action="store_true", help="read: system block (decoded)")
    mb.add_argument("--start", type=int, default=30001, help="read: first register (30001.. or 0-based address)")
    mb.add_argument("--count", type=int, default=14, help="read: number of registers (1..125)")
    mb.add_argument("--unit", type=int, default=1, help="read: unit id")
    mb.add_argument("--holding", action="store_true", help="read: function 03 instead of 04")
    mb.add_argument("--mb-port", type=int, default=502, help="read: Modbus TCP port (default 502)")
    mb.add_argument("--word-order", choices=["high_first", "low_first"],
                    help="read: decoding of 32-bit values (default: as set on the device)")

    nw = add("network", "network status and transactional configuration")
    nw.add_argument("action", choices=["status", "scan", "set", "confirm", "rollback", "reset", "roaming"])
    nw.add_argument("--roam", choices=["on", "off", "check"], help="with action roaming: switch moving to a stronger access point on/off, or search now")
    nw.add_argument("--ssid")
    nw.add_argument("--ask-password", action="store_true", help="prompt for the WLAN password (never as argument)")
    nw.add_argument("--sta-off", action="store_true")
    g = nw.add_mutually_exclusive_group()
    g.add_argument("--dhcp", action="store_true")
    g.add_argument("--static", action="store_true")
    for k in ("ip", "mask", "gateway", "dns1", "dns2"):
        nw.add_argument("--" + k)
    nw.add_argument("--hostname")
    nw.add_argument("--ap-mode", choices=["fallback", "always", "off"])
    nw.add_argument("--confirm-timeout", type=int)
    nw.add_argument("--yes", action="store_true", help="skip interactive confirmation for reset")

    args = ap.parse_args(argv)
    for name, default in (("port", None), ("host", None), ("transport", "usb"), ("timeout", 3.0),
                          ("json", False), ("reset", False)):
        if not hasattr(args, name):
            setattr(args, name, default)
    try:
        c = args.command
        if c == "ports":
            return cmd_ports(args)
        if c == "monitor":
            return cmd_monitor(args)
        if c == "capture":
            return cmd_capture(args)
        if c == "analyze":
            return cmd_analyze(args)
        if c == "scan":
            return device_call(args, {"start": "scan_start", "stop": "scan_stop", "status": "scan_status"}[args.action])
        if c == "radio":
            if args.action == "set":
                if not args.profile:
                    ap.error("radio set requires --profile")
                return device_call(args, "radio_set", {"profile": args.profile})
            if args.action == "save":
                a = {} if args.autostart is None else {"autostart": args.autostart == "on"}
                return device_call(args, "radio_save", a)
            return device_call(args, {"get": "radio", "profiles": "radio_profiles", "defaults": "radio_defaults",
                                      "regs": "radio_regs"}[args.action])
        if c == "meters":
            if args.action == "list":
                return device_call(args, "meters_list")
            if not args.id:
                ap.error(f"meters {args.action} requires an id")
            if args.action == "key-clear":
                return device_call(args, "meter_key_clear", {"id": args.id})
            if args.action == "point":
                return device_call(args, "meter_point", {"id": args.id})
            if args.action == "change-undo":
                return device_call(args, "meter_change_undo", {"id": args.id})
            if args.action in ("change", "change-edit"):
                if not (args.date and args.old_end is not None and args.new_start is not None):
                    ap.error(f"meters {args.action} requires --date, --old-end and --new-start")
                a = {"id": args.id, "date": args.date, "old_end": args.old_end.replace(",", "."),
                     "new_start": args.new_start.replace(",", ".")}
                if args.action == "change":
                    if args.new_id:
                        a["new_id"] = args.new_id
                    if args.manufacturer:
                        a["manufacturer"] = args.manufacturer
                    return device_call(args, "meter_change", a)
                return device_call(args, "meter_change_edit", a)
            if args.action == "ref-add":
                if not (args.date and args.value is not None):
                    ap.error("meters ref-add requires --date and --value")
                a = {"id": args.id, "date": args.date, "value": args.value.replace(",", ".")}
                if args.meter:
                    a["meter_id"] = args.meter
                return device_call(args, "meter_ref_add", a)
            if args.action == "ref-remove":
                if args.index is None:
                    ap.error("meters ref-remove requires --index")
                return device_call(args, "meter_ref_remove", {"id": args.id, "index": args.index})
            if args.action == "key-set":
                # The key is read interactively: never on the command line, never echoed.
                key = getpass.getpass("AES-128 key for meter %s (32 hex digits, not shown): " % args.id)
                key = "".join(ch for ch in key if ch not in " :-")
                if len(key) != 32 or any(ch not in "0123456789abcdefABCDEF" for ch in key):
                    emit({"error": {"code": "invalid_argument", "message": "key must be 32 hex digits"}}, args.json)
                    return EXIT_USAGE
                return device_call(args, "meter_key_set", {"id": args.id, "key": key})
            a = {"id": args.id}
            if args.manufacturer:
                a["manufacturer"] = args.manufacturer
            if args.name is not None:
                a["name"] = args.name
            return device_call(args, "meters_" + args.action, a)
        if c == "auth":
            return cmd_auth(args)
        if c == "display":
            return cmd_display(args)
        if c == "hardware":
            return cmd_hardware(args)
        if c == "mqtt":
            return cmd_mqtt(args)
        if c == "modbus":
            return cmd_modbus(args)
        if c == "sd":
            return cmd_sd(args)
        if c == "mail":
            return cmd_mail(args)
        if c == "update":
            return cmd_update(args)
        if c == "backup":
            return cmd_backup(args)
        if c == "history":
            a = {"meter_id": args.meter_id, "resolution": "month" if args.month else "day"}
            if args.count:
                a["count"] = args.count
            return device_call(args, "history", a)
        if c == "access":
            return device_call(args, "access_set", {"mode": args.mode}) if args.mode else device_call(args, "access")
        if c == "devices":
            if args.clear:
                return device_call(args, "devices_clear")
            if args.scan is not None:
                return device_call(args, "discovery_set", {"mode": "scan", "minutes": args.scan})
            if args.stop:
                return device_call(args, "discovery_set", {"mode": "off"})
            if args.continuous:
                return device_call(args, "discovery_set", {"mode": "continuous" if args.continuous == "on" else "off"})
            client = make_client(args)
            try:
                devs, off, meta = [], 0, {}
                for _ in range(130):
                    r = client.request("devices", {"offset": off, "limit": 50})
                    if not r.get("ok"):
                        emit({"error": r.get("error")}, args.json)
                        return EXIT_DEVICE
                    meta = r["data"]
                    devs += meta["devices"]
                    off += len(meta["devices"])
                    if not meta["devices"] or off >= meta["total"]:
                        break
            finally:
                client.close()
            if args.medium:
                devs = [d for d in devs if d["device_type_name"] == args.medium]
            if args.json:
                emit({k: meta.get(k) for k in ("mode", "recording", "scan_remaining_s", "enabled")} |
                     {"total": meta.get("total"), "devices": devs}, True)
            else:
                state = meta.get("mode", "off")
                if state == "scan" and meta.get("recording"):
                    state = f"Suchlauf läuft, noch {meta.get('scan_remaining_s', 0) // 60} min"
                print(f"Geräteliste: {state}, {meta.get('total', 0)} Geräte")
                print(f"{'ID':9} {'HERST':5} {'MEDIUM':20} {'VER':>3} {'MODE':4} {'ENC':6} {'RSSI':>6} {'ANZ':>5} {'ZULETZT':>8} EIGEN")
                for d in sorted(devs, key=lambda x: x["rssi_dbm"], reverse=True):
                    enc = "?" if d["encrypted"] is None else ("ja" if d["encrypted"] else "nein")
                    print(f"{d['id']:9} {str(d['manufacturer']):5} {d['device_type_name'][:20]:20} {d['version']:>3} {d['mode']:4} "
                          f"{enc:6} {d['rssi_dbm']:>6} {d['count']:>5} {d['last_seen_ms_ago'] // 1000:>7}s {'ja' if d['own'] else ''}")
            return EXIT_OK
        if c == "network":
            return cmd_network(args)
        if c == "logs":
            return device_call(args, "logs", {"after_seq": args.after, "limit": args.limit})
        if c == "catalog":
            if args.action == "summary":
                return device_call(args, "catalog")
            if args.action == "lookup":
                if not (args.manufacturer and args.version and args.dtype):
                    ap.error("catalog lookup requires --manufacturer, --version and --type")
                return device_call(args, "catalog_lookup",
                                   {"manufacturer": args.manufacturer, "version": args.version, "type": args.dtype})
            a = {"offset": args.offset}
            if args.limit:
                a["limit"] = args.limit
            if args.q:
                a["q"] = args.q
            if args.action == "families":
                if args.cls:
                    a["class"] = args.cls
                if args.min_level is not None:
                    a["min_level"] = args.min_level
                if args.manufacturer:
                    a["manufacturer"] = args.manufacturer
            return device_call(args, "catalog_" + args.action, a)
        if c == "telegrams":
            if args.seq is not None:
                return device_call(args, "telegram_get", {"seq": args.seq})
            a = {"after_seq": args.after, "limit": args.limit}
            if args.meter:
                a["meter_id"] = args.meter
            return device_call(args, "telegrams", a)
        return device_call(args, c)  # ping, system, status, diagnostics, stats
    except TransportError as exc:
        emit({"error": {"code": "transport", "message": str(exc)}}, args.json)
        return EXIT_TRANSPORT
    except KeyboardInterrupt:
        return EXIT_TRANSPORT


if __name__ == "__main__":
    sys.exit(main())
