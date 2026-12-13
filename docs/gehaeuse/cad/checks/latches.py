"""Room behind the four lid latch arms: smallest distance to the board mounts, the SMA bosses, the SMA
jacks and the board, with every arm moved inwards by its full snap-in deflection (overlap + 0.2 mm
for the play of the lid).  Desk frame (variants 1 and 2) and wall frame (variant 3).

Run: cad run checks/latches.py
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "src"))

import build123d as bd  # noqa: E402
import params as P  # noqa: E402
from assembly import board_world, smas  # noqa: E402
from enclosure import (DESK, board_holders, latch_frames, latch_free_len, latch_geometry,  # noqa: E402
                       sma_features)
from enclosure_wall import WALLF  # noqa: E402

defl = P.LATCH_CATCH - (P.LATCH_GAP - P.LATCH_HOOK) + 0.2
bad = 0
for name, f in (("desk", DESK), ("wall", WALLF)):
    xs = (P.SMA_X_LORA, P.SMA_X_WIFI)
    things = {"board mounts": f.W(bd.Compound(children=board_holders())).solids(),
              "SMA bosses": [s for a in sma_features(xs, f)[0] for s in a.solids()],
              "SMA jacks": [s for j in smas(xs, f) for s in j.solids()],
              "board": board_world(f).solids()}
    for xc, yface, s in latch_frames(f):
        arm = bd.Pos(0, s * defl, 0) * latch_geometry(xc, yface, s, latch_free_len(s), f)[0]
        for label, solids in things.items():
            d = min(arm.distance_to(q) for q in solids)
            ok = d > 0.3
            bad += not ok
            print(f"[{'OK' if ok else 'FAIL'}]  {name} arm x {xc:5.2f} {'front' if s > 0 else 'rear '}: {label} {d:.2f} mm")
print("RESULT:", "OK" if not bad else f"{bad} FAILED")
