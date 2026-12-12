"""Collision and clearance check of the assembled enclosure (variant B, the superset of A).

Pairs checked with exact B-rep booleans:
  base / lid   vs every part of the Heltec V4 (vendor STEP incl. bracket, OLED, FPC antenna)
  base         vs lid           (expected: only the intended latch preload)
  usb plug     vs base, lid
  sma jacks    vs base, lid, board
  inlay        vs lid base body (must be 0: separate colour volumes)
Plus minimum distances for the functional gaps.

Run: cad run checks/collisions.py    (writes tmp/collisions.json)
"""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "src"))

import build123d as bd  # noqa: E402
from cad.build123d import leaves, overlap_volume  # noqa: E402

import params as P  # noqa: E402
from assembly import assembly_b  # noqa: E402

TOL = 1e-3   # mm^3

tree = assembly_b().shape
parts = [(path, p) for path, p in leaves(tree, paths=True) if p.solids()]   # skip surface-only vendor bits


def pick(pred):
    return [(path, p) for path, p in parts if pred(path)]


base = pick(lambda p: p[1].startswith("base"))
lid = pick(lambda p: p[1] == "lid")
board = pick(lambda p: p[1] == "heltec_v4")
plug = pick(lambda p: p[1] == "usb_plug")
sma = pick(lambda p: p[1] == "sma")
print(f"parts: base {len(base)}, lid {len(lid)}, board {len(board)}, plug {len(plug)}, sma {len(sma)}")

results = {"overlaps": [], "clearances": {}}


def check(group_a, group_b, label, expect_zero=True):
    bad = []
    for pa, a in group_a:
        bba = a.bounding_box()
        for pb, b in group_b:
            bbb = b.bounding_box()
            if (bba.max.X < bbb.min.X or bbb.max.X < bba.min.X or bba.max.Y < bbb.min.Y
                    or bbb.max.Y < bba.min.Y or bba.max.Z < bbb.min.Z or bbb.max.Z < bba.min.Z):
                continue
            v = overlap_volume(a, b)
            if v > TOL:
                bad.append(("/".join(pa[1:]), "/".join(pb[1:]), round(v, 4)))
    print(f"[{'OK' if not bad else ('INFO' if not expect_zero else 'FAIL')}] {label}: {len(bad)} overlapping pairs")
    for row in bad[:20]:
        print("      ", row)
    results["overlaps"].append({"check": label, "pairs": bad, "expect_zero": expect_zero})
    return bad


check(base, board, "base vs board")
check(lid, board, "lid vs board")
check(base, lid, "base vs lid (latch preload expected)", expect_zero=False)
check(plug, base + lid, "USB-C plug vs enclosure")
check(sma, base + lid, "SMA jacks vs enclosure (nut/washer contact faces allowed, no volume)")
check(sma, board, "SMA jacks vs board")
check(lid[:1], lid[1:], "lid inlay vs lid base body")


# ---- functional gaps ----------------------------------------------------------------------
def dist(a, b):
    return a.distance_to(b)


def find(group, name):
    m = [p for path, p in group if path[-1] == name]
    return m[0] if m else None


bracket = find(board, "display_bracket")
fpc = find(board, "fpc_antenna_2g4")
lid_body = lid[0][1]
base_body = base[0][1]
vendor = [(path, p) for path, p in board if "heltec_v4" in path and path[-1] not in ("display_bracket", "oled", "fpc_antenna_2g4")]

results["clearances"]["lid_to_bracket_mm"] = round(dist(lid_body, bracket), 3)
results["clearances"]["lid_to_fpc_antenna_mm"] = round(dist(lid_body, fpc), 3)
plug_s = plug[0][1]
results["clearances"]["plug_to_base_mm"] = round(dist(plug_s, base_body), 3)
for k, v in results["clearances"].items():
    print(f"  {k}: {v}")

out = ROOT / "tmp" / "collisions.json"
out.parent.mkdir(exist_ok=True)
out.write_text(json.dumps(results, indent=1), encoding="utf-8")
print("wrote", out)
