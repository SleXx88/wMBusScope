"""Checks of wall variant 3 (no tilt, keyholes), variant B (superset of A).

1. collisions: base / lid / SMA jacks / USB plug vs the vendor board and each other
2. plungers and LED tube: same free play as the desk lid
3. lid lowered onto the base: only the latch arms touch
4. SMA jacks pushed through the top wall from inside: free path
5. keyholes: screw head (set with the template) enters the hole and slides to the slot end
   without touching anything; at the slot end it is held (the box cannot come off the wall);
   head clearance to board, pigtail area and holders
6. template: slot ends exactly at the keyhole rest positions, thickness = head air

Run: cad run checks/wall_variant.py
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "src"))

import build123d as bd  # noqa: E402
from cad.build123d import leaves, overlap_volume  # noqa: E402

import params as P  # noqa: E402
from assembly_wall import assembly_b_wall, screws  # noqa: E402
from enclosure import box  # noqa: E402
from enclosure_wall import WALLF, base_b_wall, lid_wall_mono, wall_template  # noqa: E402
from rf_parts import sma_jack  # noqa: E402

TOL = 1e-3
fails = []


def report(ok, text):
    print(("[OK]   " if ok else "[FAIL] ") + text)
    if not ok:
        fails.append(text)


tree = assembly_b_wall().shape
parts = [(path, p) for path, p in leaves(tree, paths=True) if p.solids()]
grp = lambda name: [(pa, p) for pa, p in parts if pa[1] == name or pa[1].startswith(name)]
base_l, lid_l, board, sma, plug = grp("base"), grp("lid"), grp("heltec_v4"), grp("sma"), grp("usb_plug")
print(f"parts: base {len(base_l)}, lid {len(lid_l)}, board {len(board)}, sma {len(sma)}, plug {len(plug)}")


def overlaps(ga, gb):
    bad = []
    for pa, a in ga:
        ba = a.bounding_box()
        for pb, b in gb:
            bb = b.bounding_box()
            if (ba.max.X < bb.min.X or bb.max.X < ba.min.X or ba.max.Y < bb.min.Y or bb.max.Y < ba.min.Y
                    or ba.max.Z < bb.min.Z or bb.max.Z < ba.min.Z):
                continue
            v = overlap_volume(a, b)
            if v > TOL:
                bad.append(("/".join(pa[1:]), "/".join(pb[1:]), round(v, 4)))
    return bad


print("1. collisions")
for ga, gb, label in ((base_l, board, "base vs board"), (lid_l, board, "lid vs board"),
                      (sma, base_l, "SMA jacks vs base (contact faces allowed)"), (sma, board, "SMA jacks vs board"),
                      (sma, lid_l, "SMA jacks vs lid"), (plug, base_l, "USB plug vs base")):
    bad = overlaps(ga, gb)
    report(not bad, f"{label}: {bad[:4]}")
bad = overlaps(base_l, lid_l)
# four hooks, each pressed into its 45 deg catch by the preload over the flank overlap
want = 4 * P.LATCH_W * (P.LATCH_CATCH - P.LATCH_GAP + P.LATCH_HOOK) * (P.LATCH_PRELOAD + P.LATCH_LID_RAISE)
got = sum(v for *_, v in bad)
report(abs(got - want) < 0.1, f"base vs lid: only the latch preload {got:.2f} mm^3 (expected {want:.2f})")

b = base_b_wall().shape
lid = lid_wall_mono().shape
W = WALLF.W

print("2. plungers / LED")
for name, s in (("FN", 1), ("RST", -1)):
    act = W(box(P.BTN_X - 0.6, P.BTN_X + 0.6, s * P.BTN_Y - 0.6, s * P.BTN_Y + 0.6, P.BTN_TOP - 0.3, P.BTN_TOP))
    d = lid.distance_to(act)
    report(abs(d - P.BTN_PRETRAVEL) < 0.06, f"{name} plunger -> switch {d:.3f} mm (target {P.BTN_PRETRAVEL})")
x, y = P.LED_STATUS
d = lid.distance_to(W(box(x - 0.4, x + 0.4, y - 0.8, y + 0.8, 0, P.LED_TOP)))
report(0.15 < d < 0.6, f"LED3 tube gap {d:.3f} mm")

print("3. lid lowered onto the base")
latch_x = set(P.LATCH_FRONT_X) | set(WALLF.latch_rear_x)
for dz in (2.0, 1.0, 0.5, 0.0):
    inter = b & (bd.Pos(0, 0, dz) * lid)
    sols = [s for s in (inter.solids() if inter is not None else []) if s.volume > 1e-4]
    locs = sorted({round(s.center().X, 0) for s in sols})
    stray = [x for x in locs if min(abs(x - lx) for lx in latch_x) > 4.5]
    report(not stray, f"dz {dz}: contacts at x {locs}, stray {stray}")

print("4. SMA jacks pushed out through the top wall from inside (no nut)")
jack = [p for p in sma_jack(False) if p.label == "sma_jack"][0]
full = P.SMA_THREAD_L + 1.0
for x in (P.SMA_X_LORA, P.SMA_X_WIFI):
    worst = max(overlap_volume(b, bd.Pos(x, WALLF.yr + P.WALL - P.SMA_PANEL_T - full * i / 12, P.SMA_Z) * jack)
                for i in range(13))
    report(worst < TOL, f"SMA x {x}: free path over {full:.1f} mm (max overlap {worst:.4f} mm^3)")

print("5. keyholes (box frame: wall at z = 0, +y = up)")
sc = screws()
# a) approach: box pushed onto the heads at the entry hole (screw moves +z relative to the box)
for x, s in zip(P.KEY_X, sc):
    s_entry = bd.Pos(0, P.KEY_Y_ENTRY - P.KEY_Y_REST, 0) * s
    worst = 0.0
    for i in range(13):
        dz = -(P.WALL_GAUGE_T + P.SCREW_HEAD_H + 0.5) * (1 - i / 12)
        worst = max(worst, overlap_volume(b, bd.Pos(0, 0, dz) * s_entry))
    report(worst < TOL, f"x {x}: head enters the hole freely (max overlap {worst:.4f})")
    # b) slide down (screw moves +y relative to the box) to the slot end
    worst = max(overlap_volume(b, bd.Pos(0, (P.KEY_Y_ENTRY - P.KEY_Y_REST) * (1 - i / 12), 0) * s) for i in range(13))
    report(worst < TOL, f"x {x}: slides {P.KEY_Y_REST - P.KEY_Y_ENTRY:.0f} mm to the slot end freely (max {worst:.4f})")
    # c) held at the slot end: pulling the box 0.6 mm off the wall makes the lip hit the head
    held = overlap_volume(b, bd.Pos(0, 0, -(P.WALL_GAUGE_T - P.FLOOR_T) - 0.1) * s)
    report(held > 0.5, f"x {x}: head over the lip at rest - box pulled off the wall hits the head ({held:.1f} mm^3)")
    lip = (P.SCREW_HEAD_D - P.KEY_SLOT_W) / 2
    report(lip >= 1.0, f"x {x}: head overlaps the slot edge by {lip:.1f} mm per side")
    # d) the slot end carries the box: the shank reaches it within the slot play
    play = (P.KEY_SLOT_W - P.SCREW_D) / 2
    free = overlap_volume(b, bd.Pos(0, play - 0.05, 0) * s)
    over = overlap_volume(b, bd.Pos(0, play + 0.1, 0) * s)
    report(free < TOL and over > TOL, f"x {x}: slot end carries the box (shank touches after {play:.2f} mm)")
heads = [bd.Pos(x, P.KEY_Y_REST, P.WALL_GAUGE_T) * bd.Cylinder(P.SCREW_HEAD_D / 2, P.SCREW_HEAD_H,
         align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)) for x in P.KEY_X]
heads_entry = [bd.Pos(0, P.KEY_Y_ENTRY - P.KEY_Y_REST, 0) * h for h in heads]
for label, grp_ in (("board", board), ("SMA jacks", sma), ("USB plug", plug)):
    d = min(h.distance_to(p) for h in heads + heads_entry for _, p in grp_)
    report(d > 1.0, f"screw heads (rest + entry) to {label}: {d:.2f} mm")
inner = b & box(-10, 70, -40, 50, P.FLOOR_T + 0.01, 30)
d = min(h.distance_to(inner) for h in heads + heads_entry)
report(d > 0.3, f"screw heads to the inner features of the base (holders, walls): {d:.2f} mm")

print("6. template")
t = wall_template().shape
bt = t.bounding_box()
report(abs(bt.max.Z - P.WALL_GAUGE_T) < 1e-6, f"template thickness {bt.max.Z:.2f} = head air {P.WALL_GAUGE_T:.2f} "
       f"(floor {P.FLOOR_T}, {P.WALL_GAUGE_T - P.FLOOR_T:.1f} mm play)")
fb = b.bounding_box()
report(abs(bt.min.X - fb.min.X) < 0.01 and abs(bt.max.Y - fb.max.Y) < 0.01, "template outline = box outline")
for x in P.KEY_X:
    shank = bd.Pos(x, P.KEY_Y_REST, -1) * bd.Cylinder(P.SCREW_D / 2, 5, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN))
    up = bd.Pos(0, 0.6, 0) * shank
    report(overlap_volume(t, shank) < TOL and overlap_volume(t, up) > TOL,
           f"x {x}: template slot end sits on the screw at the keyhole rest position")

print("\nRESULT:", "OK" if not fails else f"{len(fails)} FAILED")
