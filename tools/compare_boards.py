#!/usr/bin/env python3
"""Compare the reception of several wMBusScope boards running side by side.

Reads /statistics and the device list of every board over HTTP before and
after a measuring window and prints, per board, the valid frames (CRC ok),
CRC errors, false starts (header_invalid), own telegrams and losses, the RSSI
of the own meters (from /meters) and the median RSSI offset between boards
over the devices both received in the window.

Privacy: identifiers of foreign devices stay inside this process; only counts
and medians are printed. HTTP only, so boards with a CP210x/CH340 bridge are
not reset by opening their serial port.

Example:
  python tools/compare_boards.py --board T3=192.168.1.50 --board V4.3=192.168.1.51 \\
      --board V4.2=192.168.1.52 --minutes 10
"""
import argparse
import json
import statistics
import sys
import time
import urllib.request

COUNTERS = ("frames_complete", "crc_ok", "crc_fail", "header_invalid", "own_frames")
LOSSES = ("fifo_overruns", "rx_timeouts", "queue_drops", "reinits", "radio_errors")
# header_invalid by cause (firmware >= 0.9.11; absent counters count as 0)
HI_CAUSES = ("hi_c_prefix_near", "hi_c_prefix_far", "hi_c_length", "hi_t_sym1", "hi_t_sym2plus", "hi_t_length")
FIXED = ("c_prefix_fixed", "c_prefix_fixed_crc_ok")  # firmware >= 0.9.12


def get(host, path, timeout):
    with urllib.request.urlopen(f"http://{host}/api/v1{path}", timeout=timeout) as r:
        return json.load(r)


def devices(host, timeout):
    out, offset = {}, 0
    while True:
        d = get(host, f"/devices?limit=50&offset={offset}", timeout)
        for x in d.get("devices", []):
            out[(x.get("manufacturer"), x.get("id"))] = x
        offset += len(d.get("devices", []))
        if not d.get("devices") or offset >= d.get("total", 0):
            return out, d.get("capacity"), d.get("total")


def stats(host, timeout):
    s = get(host, "/statistics", timeout)
    c = dict(s["counters"])
    h = s.get("rssi_at_sync") or {}
    for key in ("header_invalid", "complete"):
        for i, v in enumerate(h.get(key) or []):
            c[f"rssi_{key}_{i}"] = v
    return c


def snapshot(boards, timeout):
    return {name: (stats(host, timeout), devices(host, timeout)) for name, host in boards}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--board", action="append", required=True, metavar="NAME=HOST", help="board name and IP/hostname")
    ap.add_argument("--minutes", type=float, default=10.0)
    ap.add_argument("--timeout", type=float, default=20.0)
    ap.add_argument("--json", action="store_true", help="machine-readable output")
    a = ap.parse_args()
    boards = [tuple(b.split("=", 1)) for b in a.board]
    if any(len(b) != 2 for b in boards):
        ap.error("--board needs NAME=HOST")

    t0 = time.time()
    s0 = snapshot(boards, a.timeout)
    time.sleep(a.minutes * 60)
    s1 = snapshot(boards, a.timeout)
    mins = (time.time() - t0) / 60

    result = {"minutes": round(mins, 1), "boards": {}, "rssi_offsets": []}
    seen = {}
    for name, host in boards:
        c0, (d0, _, _) = s0[name]
        c1, (d1, cap, total) = s1[name]
        delta = {k: c1.get(k, 0) - c0.get(k, 0) for k in set(COUNTERS + LOSSES + HI_CAUSES) | set(c1)
                 if isinstance(c1.get(k, 0), int)}
        rssi_hist = {key: [delta.get(f"rssi_{key}_{i}", 0) for i in range(10)] for key in ("header_invalid", "complete")}
        seen[name] = {k: v for k, v in d1.items() if v.get("count", 0) > d0.get(k, {}).get("count", 0)}
        own = []
        meters = get(host, "/meters", a.timeout)
        for m in meters.get("meters", meters):
            hist = [v for v in (m.get("rssi_history_dbm") or []) if v is not None]
            own.append({"id": m["id"], "count": m.get("count"), "rssi_median_dbm": statistics.median(hist) if hist else None,
                        "interval_median_ms": (m.get("interval_ms") or {}).get("median")})
        result["boards"][name] = {
            "valid": delta["crc_ok"], "valid_per_min": round(delta["crc_ok"] / mins, 1), "frames": delta["frames_complete"],
            "crc_fail": delta["crc_fail"], "header_invalid": delta["header_invalid"], "own_frames": delta["own_frames"],
            "losses": sum(delta[k] for k in LOSSES), "devices_in_window": len(seen[name]),
            "device_list_full": bool(cap and total is not None and total >= cap), "own_meters": own,
            "header_invalid_causes": {k: delta[k] for k in HI_CAUSES} if "hi_t_sym2plus" in c1 else None,
            "c_prefix_fixed": {k: delta[k] for k in FIXED} if "c_prefix_fixed" in c1 else None,
            "rssi_at_sync": rssi_hist if "rssi_complete_0" in c1 else None}
    names = [n for n, _ in boards]
    for i, a_name in enumerate(names):
        for b_name in names[i + 1:]:
            common = seen[a_name].keys() & seen[b_name].keys()
            dl = sorted(seen[a_name][k]["rssi_dbm"] - seen[b_name][k]["rssi_dbm"] for k in common
                        if seen[a_name][k].get("rssi_dbm") is not None and seen[b_name][k].get("rssi_dbm") is not None)
            entry = {"a": a_name, "b": b_name, "n": len(dl)}
            if len(dl) >= 4:
                q = statistics.quantiles(dl, n=4)
                entry.update(median_db=round(statistics.median(dl), 1), iqr_db=[round(q[0], 1), round(q[2], 1)])
            result["rssi_offsets"].append(entry)

    if a.json:
        json.dump(result, sys.stdout, indent=2)
        print()
        return 0
    print(f"Dauer {result['minutes']} min")
    ref = result["boards"][names[0]]["valid"] or 1
    for name in names:
        b = result["boards"][name]
        print(f"{name}: gültig {b['valid']} ({b['valid_per_min']}/min, {100 * b['valid'] / ref:.0f} % von {names[0]}), "
              f"CRC-Fehler {b['crc_fail']}, header_invalid {b['header_invalid']}, eigene {b['own_frames']}, "
              f"Verluste {b['losses']}, Geräte im Fenster {b['devices_in_window']}"
              + (" (Geräteliste voll, Anzahl nicht vergleichbar)" if b["device_list_full"] else ""))
        if b["header_invalid_causes"]:
            print("   header_invalid nach Ursache: " + ", ".join(f"{k[3:]} {v}" for k, v in b["header_invalid_causes"].items()))
        if b["c_prefix_fixed"]:
            f = b["c_prefix_fixed"]
            print(f"   C-Kopf mit 1 Bitfehler übernommen: {f['c_prefix_fixed']}, davon CRC gültig {f['c_prefix_fixed_crc_ok']}")
        if b["rssi_at_sync"]:
            lab = ["<-110"] + [f"{-120 + 10 * i}" for i in range(1, 10)]
            for key, name in (("header_invalid", "Fehlstarts"), ("complete", "vollständig")):
                print(f"   RSSI {name}: " + " ".join(f"{l}:{v}" for l, v in zip(lab, b["rssi_at_sync"][key]) if v))
        for m in b["own_meters"]:
            r = m["rssi_median_dbm"]
            print(f"   eigener Zähler {m['id']}: RSSI-Median {r if r is not None else '–'} dBm, "
                  f"Intervall-Median {m['interval_median_ms']} ms")
    for e in result["rssi_offsets"]:
        if "median_db" in e:
            print(f"RSSI {e['a']} − {e['b']}: Median {e['median_db']:+.1f} dB (n={e['n']}, IQR {e['iqr_db'][0]:+.1f}..{e['iqr_db'][1]:+.1f})")
        else:
            print(f"RSSI {e['a']} − {e['b']}: zu wenig gemeinsame Geräte (n={e['n']})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
