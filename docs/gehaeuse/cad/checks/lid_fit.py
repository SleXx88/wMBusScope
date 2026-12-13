"""Does the lid still fit and latch when it sits off-centre?  The lid is shifted by its full play
(FIT_SLIDE) along the lid plane, in X, in Y and diagonally (shorter: the round
corners meet first), on every base frame: 1) the plate must not hit the base, only the latch
hooks may touch, 2) every hook must hold after at most
MAX_PLAY of lift.

Run: cad run checks/lid_fit.py
"""
import sys
from math import radians, sqrt, tan
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "src"))

import build123d as bd  # noqa: E402
import params as P  # noqa: E402
from enclosure import base_b, latch_frames, lid_mono  # noqa: E402
from enclosure_top import base_b_top  # noqa: E402
from enclosure_wall import WALLF, base_b_wall, lid_wall_mono  # noqa: E402
from enclosure import DESK  # noqa: E402

MAX_PLAY = 0.05                               # mm the lid may lift before all four hooks hold


def contacts(b, l, f):
    inter = b & l
    sols = [s for s in (inter.solids() if inter is not None else []) if s.volume > 1e-4]
    held, stray = set(), []
    for q in sols:
        c = q.center()
        hit = [i for i, (x, y, s) in enumerate(latch_frames(f)) if abs(c.X - x) < 4.5 and abs(c.Y - y) < 1.5
               and q.bounding_box().size.Z < 2.5]
        held.update(hit)
        if not hit:
            stray.append((round(c.X, 1), round(c.Y, 1), round(c.Z, 1), round(q.volume, 3)))
    return held, stray, sum(q.volume for q in sols)


bad = 0
s0 = P.FIT_SLIDE - 0.01                       # just short of touching the opening
d0 = s0 / sqrt(2)
SHIFTS = ((0, 0), (s0, 0), (-s0, 0), (0, s0), (0, -s0), (d0, d0), (d0, -d0), (-d0, d0), (-d0, -d0))
for name, base, lid, f, tilt in (("V1", base_b, lid_mono, DESK, P.TILT_DEG), ("V2", base_b_top, lid_mono, DESK, P.TILT_DEG),
                           ("V3", base_b_wall, lid_wall_mono, WALLF, P.WALL_TILT_DEG)):
    b, l = base().shape, lid().shape
    for dx, dy in SHIFTS:
        seat = bd.Pos(dx, dy, dy * tan(radians(tilt))) * l
        held, stray, vol = contacts(b, seat, f)
        play = 0.0
        while len(held) < 4 and play < MAX_PLAY:       # free lift until the last hook holds
            play += 0.01
            held |= contacts(b, bd.Pos(0, 0, play) * seat, f)[0]
        ok = not stray and len(held) == 4
        bad += not ok
        print(f"[{'OK' if ok else 'FAIL'}]  {name} lid shifted {dx:+.2f}/{dy:+.2f}: {len(held)} of 4 hooks hold, "
              f"play up {play:.2f} mm, stray {stray}, hook overlap {vol:.2f} mm^3")
print("RESULT:", "OK" if not bad else f"{bad} FAILED")
