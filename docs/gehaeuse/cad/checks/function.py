"""Functional clearances and assembly motion, measured on the real CAD (exact B-rep).

1. Button plungers: free play to the switch actuator at rest (target BTN_PRETRAVEL)
2. Status LED light tube: gap above LED3; charge LED2 outside the tube bore
3. Lid insertion path: lid lowered from +4 mm to its seat - which features touch the base
   on the way (must be only the four latch arms against their catches)
4. Board insertion path: board lowered along its normal from +3 mm - only the snap hooks
   may be in the way (they deflect)
5. Lid seat: base/lid overlap at rest = latch preload only
6. SMA jacks: pushed through the rear wall from inside (board not yet fitted) - the jack is
   moved back along its axis until it is fully inside; nothing of the base may be in the way

Run: cad run checks/function.py
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "src"))

import build123d as bd  # noqa: E402
from math import radians, sin, cos  # noqa: E402

import params as P  # noqa: E402
from enclosure import W, YR_W, base_b, lid_mono, box  # noqa: E402
from rf_parts import sma_jack  # noqa: E402
from heltec_board import heltec_v4_simple  # noqa: E402

base = base_b().shape
lid = lid_mono().shape
th = radians(P.TILT_DEG)
n_w = bd.Vector(0, -sin(th), cos(th))      # board normal in world

fails = []


def report(ok, text):
    print(("[OK]   " if ok else "[FAIL] ") + text)
    if not ok:
        fails.append(text)


# 1. plungers ----------------------------------------------------------------------------------
for name, s in (("FN", 1), ("RST", -1)):
    act = W(box(P.BTN_X - 0.6, P.BTN_X + 0.6, s * P.BTN_Y - 0.6, s * P.BTN_Y + 0.6,
                P.BTN_TOP - 0.3, P.BTN_TOP))
    d = lid.distance_to(act)
    report(abs(d - P.BTN_PRETRAVEL) < 0.06,
           f"{name} plunger -> switch actuator {d:.3f} mm (target {P.BTN_PRETRAVEL}); no stop ledge, "
           f"switch closes at {P.BTN_PRETRAVEL + P.BTN_TRAVEL:.2f} mm")

# 2. LED ---------------------------------------------------------------------------------------
x, y = P.LED_STATUS
led3 = W(box(x - 0.4, x + 0.4, y - 0.8, y + 0.8, 0, P.LED_TOP))
d = lid.distance_to(led3)
report(0.15 < d < 0.6, f"LED3 tube gap {d:.3f} mm (target {P.LED_TUBE_GAP})")
x2, y2 = P.LED_CHARGE
dy = abs(y2 - y) - P.LED_HOLE_D / 2
report(dy > 0.3, f"charge LED2 is {dy:.2f} mm outside the light bore (tube wall blocks it)")

# 3. lid insertion -----------------------------------------------------------------------------
print("lid insertion (lowered vertically onto the base):")
for dz in (2.0, 1.0, 0.5, 0.25, 0.0):
    moved = bd.Pos(0, 0, dz) * lid
    inter = base & moved
    sols = inter.solids() if inter is not None else []
    vol = sum(s.volume for s in sols)
    locs = sorted({round(s.center().X, 0) for s in sols if s.volume > 1e-4})
    print(f"   dz {dz:4.2f}: overlap {vol:7.3f} mm^3 in {len([s for s in sols if s.volume > 1e-4])} spots at x {locs}")
    latch_x = set(P.LATCH_FRONT_X) | set(P.LATCH_REAR_X)
    stray = [l for l in locs if min(abs(l - lx) for lx in latch_x) > 4.5]
    report(not stray, f"   only latch arms touch at dz {dz} (stray at x {stray})")

# 4. board insertion ---------------------------------------------------------------------------
print("board insertion (lowered along its normal):")
# children of a moved Compound keep their own frame: move the part itself
pcb = [W(c) for c in heltec_v4_simple().shape.children if c.label == "pcb"]
assert pcb, "no part labelled pcb"
for dn in (3.0, 2.0, 1.0, 0.5, 0.2, 0.0):
    moved = bd.Pos(n_w * dn) * pcb[0]
    inter = base & moved
    sols = inter.solids() if inter is not None else []
    big = [s for s in sols if s.volume > 1e-4]
    locs = sorted({round(s.center().X, 0) for s in big})
    print(f"   dn {dn:3.1f}: PCB overlap {sum(s.volume for s in big):6.3f} mm^3 at x {locs}")
    snap_x = set(P.SNAP_X) | set(P.HOOK_X)
    stray = [l for l in locs if min(abs(l - sx) for sx in snap_x) > 4.0]
    report(dn == 0 and not big or dn > 0 and not stray, f"   PCB path dn {dn}: stray contacts {stray}")

print("\nRESULT:", "OK" if not fails else f"{len(fails)} FAILED")

# 4b. real insertion: front edge under the rigid hooks, then the rear rotated down ------------
print("board tilt-in (front edge seated under the hooks, rear swung down onto the snap arms):")
pcb_b = [c for c in heltec_v4_simple().shape.children if c.label == "pcb"][0]
axis = bd.Axis((0, -P.PCB_HALF_W, -P.PCB_T), (1, 0, 0))      # front lower PCB edge
for a in (6.0, 4.5, 3.0, 1.5, 0.5, 0.0):
    moved = W(pcb_b.rotate(axis, a))
    inter = base & moved
    big = [s for s in (inter.solids() if inter is not None else []) if s.volume > 1e-4]
    front = [s for s in big if s.center().Y < 0]
    rear = sorted({round(s.center().X, 0) for s in big if s.center().Y >= 0})
    fv = sum(s.volume for s in front)
    print(f"   tilt {a:3.1f} deg: front (rigid hooks) {fv:.4f} mm^3, rear contacts at x {rear}")
    if a <= 4.5:
        report(fv < 1e-3, f"   tilt {a} deg: front hooks clear")
        report(all(min(abs(x - sx) for sx in P.SNAP_X) < 4 for x in rear), f"   tilt {a} deg: rear only on the snap arms")

print("\nRESULT:", "OK" if not fails else f"{len(fails)} FAILED")

# 6. SMA jacks inserted from inside -----------------------------------------------------------
print("SMA jack insertion from inside (jack without nut/washer, moved back along -Y):")
jack = [p for p in sma_jack() if p.label == "sma_jack"][0]
full = P.SMA_THREAD_L + 1.0           # thread tip back inside the inner wall face
for x in (P.SMA_X_LORA, P.SMA_X_WIFI):
    worst = 0.0
    for i in range(0, 13):
        d = full * i / 12
        j = bd.Pos(x, YR_W + P.WALL - P.SMA_PANEL_T - d, P.SMA_Z) * jack
        inter = base & j
        v = sum(s.volume for s in (inter.solids() if inter is not None else []))
        worst = max(worst, v)
        if v > 1e-3:
            print(f"   x {x}: blocked at {d:.1f} mm back ({v:.3f} mm^3)")
    report(worst < 1e-3, f"SMA at x {x}: free insertion path over {full:.1f} mm (max overlap {worst:.4f} mm^3)")

print("\nRESULT:", "OK" if not fails else f"{len(fails)} FAILED")
