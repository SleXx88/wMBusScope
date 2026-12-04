#!/usr/bin/env python3
"""Capture the next crash (panic/assert/WDT) over USB and decode the backtrace.

    python tools/crash_capture.py --port COM7 [--restart] [--duration 120]

Reads the serial port until a "Backtrace:" line appears (or the time runs
out) and runs addr2line against the current build of the firmware.
"""
from __future__ import annotations

import argparse
import os
import pathlib
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
import wmbusscope as m  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
ADDR2LINE = pathlib.Path.home() / ".platformio/packages/toolchain-xtensa-esp32/bin/xtensa-esp32-elf-addr2line.exe"
INTERESTING = re.compile(r"Guru|assert|abort|Backtrace|panic|Prohibited|Exception|EXCVADDR|PC\s*:|stack|Core\s+\d|wdt|WDT")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)
    ap.add_argument("--env", default="t3_v1_6_sx1276")
    ap.add_argument("--duration", type=float, default=120)
    ap.add_argument("--restart", action="store_true", help="send a controlled restart first")
    a = ap.parse_args()
    c = m.SerialClient(a.port, timeout=4)
    if a.restart:
        c.request("restart")
    lines = []
    for obj in c.read_lines(a.duration):
        if obj.get("t") == "nonprotocol":
            line = obj["line"]
            if INTERESTING.search(line):
                lines.append(line[:400])
            if "Backtrace" in line:
                break
        elif obj.get("t") == "log" and "reset=" in obj.get("msg", ""):
            lines.append("LOG " + obj["msg"])
    c.close()
    print("\n".join(lines) if lines else "no crash observed")
    bt = re.findall(r"0x4[0-9a-f]{7}:0x3[0-9a-f]{7}", "\n".join(lines))
    if bt:
        elf = ROOT / ".pio" / "build" / a.env / "firmware.elf"
        out = subprocess.run([str(ADDR2LINE), "-pfiaC", "-e", str(elf)] + bt[:20], capture_output=True, text=True).stdout
        print("--- decoded")
        for line in out.splitlines():
            line = re.sub(r" at /home.*?esp-idf/", " at IDF:", line)
            line = line.replace(str(ROOT) + os.sep, "").replace(str(ROOT).replace("\\", "/") + "/", "")
            print(line[:220])
    return 0


if __name__ == "__main__":
    sys.exit(main())
