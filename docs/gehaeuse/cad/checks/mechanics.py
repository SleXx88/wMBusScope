"""Hand calculations for every spring and load path of the enclosure (beam theory).

Material: FDM-printed ASA.  Typical data sheet values for printed test bars (verify against the
filament you use) - conservative choices in brackets:
  E (XY) 1.8..2.2 GPa                              [1.8 GPa]
  tensile strength XY 35..45 MPa, Z 20..30 MPa     [XY 35, Z 20]
  allowable strain for a snap fit that is assembled a few times:
    stress along the layers (XY)          2.0 %
    stress across the layers (Z)          1.2 %   (layer-adhesion limited)
  for springs operated thousands of times (button tongues): 1.0 % (XY)

Formulas (rectangular cantilever, load at the free end):
  strain at the root   eps = 1.5 * t * d / L^2
  tip force            P   = 3 E I d / L^3,  I = w t^3 / 12
  mating force         F   = P (mu + tan a) / (1 - mu tan a)   (a: flank angle to the motion
                       direction; 90 deg = self-locking)
  friction mu = 0.3 (ASA on ASA / on FR4)

Run: uv run --no-project checks/mechanics.py   (prints a markdown table; pure Python)
"""
import sys
from math import radians, tan
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "src"))
import params as P  # noqa: E402

E = 1800.0          # N/mm^2
MU = 0.3
ALLOW = {"Z": 1.2, "XY": 2.0, "XY-cyclic": 1.0}


def beam(t, w, L, d):
    I = w * t**3 / 12
    eps = 1.5 * t * d / L**2 * 100
    Pf = 3 * E * I * d / L**3
    return eps, Pf


def ribbed(t0, t1, w, L, rib_h, rib_d, rib_w, d, n=1000):
    """Tapered arm (t0 at the hook, t1 at the root) with a back rib running out at rib_h:
    Euler-Bernoulli with the composite section, integrated along the arm.  Stiffer than the FEM
    (no plate flex, no shear lag): forces come out 20..45 % high, see VALIDATION.md."""
    ds, c, k = L / n, 0.0, 0.0
    for i in range(n):
        s = (i + 0.5) * ds                              # distance from the hook
        t = t0 + (t1 - t0) * s / L
        rd = max(0.0, rib_d * (1 - (L - s) / rib_h))
        a1, a2 = w * t, rib_w * rd
        yc = (a1 * t / 2 + a2 * (t + rd / 2)) / (a1 + a2)
        I = w * t**3 / 12 + a1 * (yc - t / 2)**2 + rib_w * rd**3 / 12 + a2 * (t + rd / 2 - yc)**2
        c += s * s / (E * I) * ds
        k = max(k, s / (E * I) * max(yc, t + rd - yc))
    Pf = d / c
    return k * Pf * 100, Pf


def mating(Pf, angle_from_motion_deg):
    a = radians(angle_from_motion_deg)
    if MU * tan(a) >= 1:
        return float("inf")
    return Pf * (MU + tan(a)) / (1 - MU * tan(a))


rows = []


def add(name, t, w, L, d, layer, n, ins_deg=None, ret_deg=None, note="", res=None):
    eps, Pf = res or beam(t, w, L, d)
    ins = mating(Pf, ins_deg) if ins_deg is not None else None
    ret = mating(Pf, ret_deg) if ret_deg is not None else None
    ok = eps <= ALLOW[layer]
    rows.append((name, t, w, L, d, eps, ALLOW[layer], layer, Pf, ins, ret, n, ok, note))


# 1. board snap arms (base, printed upright: arm axis ~ print Z, 15 deg lean)
add("Board snap arm (rear, above the back rib)", P.SNAP_T, P.SNAP_W, P.SNAP_L - P.SNAP_RIB_H, P.SNAP_OVERLAP + P.FIT_PCB, "Z", len(P.SNAP_X),
    ins_deg=P.SNAP_LEAD_DEG, ret_deg=None, note="90 deg latch: released by hand (lid off)")
# 2. lid latches (lid printed top-down: arm axis = print Z)
ov = P.LATCH_CATCH - (P.LATCH_GAP - P.LATCH_HOOK)
for side, L, xs in (("front", P.LATCH_L_FRONT, P.LATCH_FRONT_X), ("rear", P.LATCH_L_REAR, P.LATCH_REAR_X)):
    res = ribbed(P.LATCH_T_TIP, P.LATCH_T_ROOT, P.LATCH_W, L, P.LATCH_RIB_H, P.LATCH_RIB_D, P.LATCH_RIB_T, ov)
    add(f"Lid latch arm, {side} (tapered, with rib)", f"{P.LATCH_T_TIP}-{P.LATCH_T_ROOT}", P.LATCH_W, L, ov, "Z",
        len(xs), ins_deg=P.LATCH_LEAD_DEG, ret_deg=P.LATCH_RET_DEG, note="reversible (45 deg)", res=res)
# 3. button tongues (lid plane = print XY): deflection at the hard stop
add("Button stem at switch bottom-out", P.TONGUE_T, P.TONGUE_W, P.TONGUE_L, P.BTN_PRETRAVEL + P.BTN_TRAVEL, "XY-cyclic", 2,
    note="load ~ at the tip")

print("| Spring | t | w | L | defl. | strain % | allow % | stress dir. | tip force N | insert N (each) | release N (each) | n | OK |")
print("|---|---|---|---|---|---|---|---|---|---|---|---|---|")
for (name, t, w, L, d, eps, al, layer, Pf, ins, ret, n, ok, note) in rows:
    f = lambda v: "-" if v is None else f"{v:.1f}"
    print(f"| {name} | {t} | {w} | {L} | {d:.2f} | {eps:.2f} | {al} | {layer} | {Pf:.2f} | {f(ins)} | {f(ret)} | {n} | {'yes' if ok else 'NO'} |")

# derived totals
lat = [r for r in rows if r[0].startswith("Lid latch")]
tot_ins = sum(r[9] * r[11] for r in lat)
tot_ret = sum(r[10] * r[11] for r in lat)
print(f"\nLid: total insertion ~{tot_ins:.0f} N, total release (pulling / pushing out) ~{tot_ret:.0f} N")

# button force: tongue spring at actuation + switch operating force
act = P.BTN_PRETRAVEL + P.BTN_TRAVEL
_, Pact = beam(P.TONGUE_T, P.TONGUE_W, P.TONGUE_L, act)
SW = 1.6   # N, 160 gf: typical for 3.3 x 4.2 SMD tact switches [ASM]
print(f"Button: tongue {Pact:.2f} N at {act:.2f} mm + switch ~{SW} N -> finger force ~{Pact + SW:.1f} N; "
      f"no separate stop: the switch bottoms out after {act:.2f} mm, the stem stays elastic")

# USB-C: insertion up to 20 N (USB-C spec max), taken by ONE shoulder stop at the nose step (front side;
# the rear side is the SMA insertion path) - the moment goes into the hooks / snap arms
F = 20.0
contact = P.PCB_HALF_W - P.PCB_NOSE_HALF_W - P.SHOULDER_Y_CLEAR - 0.3   # per side, minus edge break
area = contact * P.PCB_T
print(f"USB-C plug-in {F:.0f} N -> front shoulder stop at the nose step, PCB edge bearing {F/area:.1f} MPa "
      f"on {area:.1f} mm^2 (FR4/ASA OK)")
# stop: backed by the support pad up to the PCB underside, free above it (PCB_T + 0.6),
# load at PCB mid-thickness -> lever PCB_T / 2
b, h_, lever = P.PCB_HALF_W + 1.0 - P.PCB_NOSE_HALF_W - P.SHOULDER_Y_CLEAR, P.SHOULDER_STOP_T, P.PCB_T / 2
sig = F * lever / (b * h_**2 / 6)
print(f"Shoulder stop bending: {sig:.1f} MPa (allow ~{20/2:.0f} MPa across layers, factor 2)")

# SMA nut: clamp force from tightening torque
for T in (0.3, 0.45):
    Fc = T * 1000 / (0.2 * 6.35)
    A = 3.1416 / 4 * (10.0**2 - P.SMA_HOLE_D**2)
    print(f"SMA nut {T} Nm -> clamp {Fc:.0f} N, washer bearing {Fc/A:.1f} MPa (ASA compressive > 50 MPa)")
thread_left = P.SMA_THREAD_L - P.SMA_PANEL_T - 0.7 - 1.6
print(f"SMA thread left for the antenna: {thread_left:.1f} mm (panel {P.SMA_PANEL_T}, washer 0.7, nut 1.6)")

# other filaments: root stress of the most strained arm against the printed bending strength across
# the layers.  Bending modulus / strength (Z), tensile strength (Z) and HDT at 0.45 MPa from Bambu's
# data sheets; "generic PLA" is a third-party sheet with a stiffer, more brittle PLA (worst case).
MATERIALS = {"ASA": (1650, 40, 31, 100), "PETG Basic": (1740, 56, 35, 71), "PETG HF": (1810, 48, 23, 69),
             "PLA Basic": (2370, 59, 31, 57), "generic PLA": (3285, 53, 32, 54)}
worst = max(r[5] for r in rows if r[7] == "Z")
print(f"\nFilaments, arm strain {worst:.2f} %:")
print("| Filament | root stress MPa | bending strength Z | reserve | lid release N | HDT C |\n|---|---|---|---|---|---|")
for name, (eb, sb, st, hdt) in MATERIALS.items():
    s = eb * worst / 100
    print(f"| {name} | {s:.0f} | {sb} | {sb / s:.1f} | {tot_ret * eb / E:.0f} | {hdt} |")
