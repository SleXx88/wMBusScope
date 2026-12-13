"""Checks of desk variant 2 (antennas vertical on the rear deck), variant B (superset of A).

1. collisions: base / lid / SMA jacks / USB plug vs the vendor board and each other
2. lid lowered onto the base: only the latch arms touch
3. SMA jack pushed up from below through the floor hole: free path over its full length
4. tip-over estimate with antennas fitted (masses partly estimated)
5. pigtail route length U.FL -> passage in the partition -> jack (estimate)

Run: cad run checks/top_variant.py
"""
import sys
from math import atan, degrees, dist
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "src"))

import build123d as bd  # noqa: E402
from cad.build123d import leaves, overlap_volume  # noqa: E402

import params as P  # noqa: E402
from assembly_top import assembly_b_top, smas_top  # noqa: E402
from enclosure import YF_W, YR_W, w_of_b, lid_mono  # noqa: E402
from enclosure_top import YD_IN, YP1, Y_SMA, Z_DECK, Z_PLATE, base_b_top  # noqa: E402

TOL = 1e-3
fails = []


def report(ok, text):
    print(("[OK]   " if ok else "[FAIL] ") + text)
    if not ok:
        fails.append(text)


tree = assembly_b_top().shape
parts = [(path, p) for path, p in leaves(tree, paths=True) if p.solids()]
grp = lambda name: [(pa, p) for pa, p in parts if pa[1] == name or pa[1].startswith(name)]
base, lidp, board, sma, plug = grp("base"), grp("lid"), grp("heltec_v4"), grp("sma"), grp("usb_plug")
print(f"parts: base {len(base)}, lid {len(lidp)}, board {len(board)}, sma {len(sma)}, plug {len(plug)}")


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
for ga, gb, label in ((base, board, "base vs board"), (lidp, board, "lid vs board"),
                      (sma, base, "SMA jacks vs base (contact faces allowed)"), (sma, board, "SMA jacks vs board"),
                      (sma, lidp, "SMA jacks vs lid"), (plug, base, "USB plug vs base")):
    bad = overlaps(ga, gb)
    report(not bad, f"{label}: {bad[:4]}")
bad = overlaps(base, lidp)
# four hooks, each pressed into its 45 deg catch by the preload over the flank overlap
want = 4 * P.LATCH_W * (P.LATCH_CATCH - P.LATCH_GAP + P.LATCH_HOOK) * (P.LATCH_PRELOAD + P.LATCH_LID_RAISE)
got = sum(v for *_, v in bad)
report(abs(got - want) < 0.1, f"base vs lid: only the latch preload {got:.2f} mm^3 (expected {want:.2f})")

print("2. lid lowered onto the base")
b = base_b_top().shape
lid = lid_mono().shape
latch_x = set(P.LATCH_FRONT_X) | set(P.LATCH_REAR_X)
for dz in (2.0, 1.0, 0.5, 0.0):
    inter = b & (bd.Pos(0, 0, dz) * lid)
    sols = [s for s in (inter.solids() if inter is not None else []) if s.volume > 1e-4]
    locs = sorted({round(s.center().X, 0) for s in sols})
    stray = [x for x in locs if min(abs(x - lx) for lx in latch_x) > 4.5]
    report(not stray, f"dz {dz}: contacts at x {locs}, stray {stray}")

print("3. SMA jack pushed up from below (no nut)")
travel = Z_PLATE + P.SMA_THREAD_L + 1.0           # thread tip from the seat to below the desk
for x in (P.SMA_X_LORA, P.SMA_X_WIFI):
    jack = [p for p in smas_top([x], with_nut=False) if p.label == "sma_jack"][0]
    worst = 0.0
    n = 24
    for i in range(n + 1):
        d = travel * i / n
        worst = max(worst, overlap_volume(b, bd.Pos(0, 0, -d) * jack))
    report(worst < TOL, f"SMA x {x}: free vertical path over {travel:.1f} mm (max overlap {worst:.4f} mm^3)")

print("4. tip-over estimate (horizontal push at the antenna tip)")
rho = 1.07e-3                                       # g/mm^3 ASA
items = [(b.volume * rho, b.center()), (lid.volume * rho, lid.center())]
bw = w_of_b(0.0, -0.8)
items.append((12.0, bd.Vector(22.0, bw[0], bw[1])))  # [EST] Heltec V4 incl. OLED, centre of the PCB
for x in (P.SMA_X_LORA, P.SMA_X_WIFI):
    items.append((5.0, bd.Vector(x, Y_SMA, Z_DECK)))                     # [EST] jack + nut
    items.append((P.ANT_MASS_G, bd.Vector(x, Y_SMA, Z_DECK + P.ANT_LEN / 2)))
m = sum(w for w, _ in items)
cg = sum((c * w for w, c in items), bd.Vector()) / m
print(f"   mass {m:.0f} g (base {items[0][0]:.0f}, lid {items[1][0]:.0f}, board 12, 2 x (jack 5 + antenna {P.ANT_MASS_G:.0f}))")
print(f"   centre of gravity x {cg.X:.1f} y {cg.Y:.1f} z {cg.Z:.1f}")
x0, x1 = P.X_IN0 - P.WALL, P.X_IN1 + P.WALL
y0, y1 = YF_W - P.WALL, YD_IN + P.WALL
h_tip = Z_DECK + P.ANT_LEN
for name, arm in (("backwards", y1 - cg.Y), ("forwards", cg.Y - y0), ("sideways", min(cg.X - x0, x1 - cg.X))):
    f = m * 9.81e-3 * arm / h_tip
    print(f"   {name:9s}: lever {arm:5.1f} mm, tips at {f:.2f} N on the antenna tip "
          f"({f / 9.81e-3:.0f} g), static tilt limit {degrees(atan(arm / cg.Z)):.0f} deg")

print("5. pigtail route (U.FL -> partition passage near the floor -> bottom of the jack)")
for name, (xa, xb, ya, yb, z), x, side in (("LoRa", P.LORA_IPEX, P.SMA_X_LORA, 1),
                                         ("Wi-Fi", P.WIFI_IPEX, P.SMA_X_WIFI, -1)):
    yu, zu = w_of_b((ya + yb) / 2, z + side * P.UFL_MATED_H)
    pts = [((xa + xb) / 2, yu, zu), (x, YR_W - 3.0, P.FLOOR_T + 4.0), (x, YP1 + 2.0, P.FLOOR_T + 4.0),
           (x, Y_SMA, Z_PLATE - P.SMA_BODY_L)]
    L = sum(dist(a, c) for a, c in zip(pts, pts[1:]))
    print(f"   {name}: route ~{L:.0f} mm -> pigtail >= {L * 1.25:.0f} mm (100 mm pigtails fit)")

print("\nRESULT:", "OK" if not fails else f"{len(fails)} FAILED")
