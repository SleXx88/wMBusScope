#!/usr/bin/env python3
"""Convert the output of the on-board reference test (test/test_catalog,
`pio test -v -f test_catalog`) into tools/catalog/reftest_results.json,
which tools/gen_catalog.py uses for support level 5 and the
compatibility table.

Usage: pio test -v -e t3_v1_6_sx1276 -f test_catalog > reftest.log
       python tools/reftest_results.py reftest.log
"""
import json
import pathlib
import re
import sys
from datetime import date

ROOT = pathlib.Path(__file__).resolve().parent.parent


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    log = pathlib.Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace")
    out = {}
    for line in log.splitlines():
        m = re.match(r"^REF (\S+) (.*)$", line.strip())
        if not m:
            continue
        kv = dict(x.split("=", 1) for x in m.group(2).split())
        out[m.group(1)] = {k: int(v) for k, v in kv.items()}
    total = re.search(r"REF_TOTAL (.*)", log)
    if not out or not total:
        print("no REF lines found", file=sys.stderr)
        return 1
    meta = dict(x.split("=", 1) for x in total.group(1).split())
    out["_meta"] = {"date": date.today().isoformat(), **{k: int(v) for k, v in meta.items()},
                    "passed_all": "test_reference_vectors:PASS" in log}
    dst = ROOT / "tools" / "catalog" / "reftest_results.json"
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_text(json.dumps(out, indent=1, sort_keys=True) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(out) - 1} families -> {dst}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
