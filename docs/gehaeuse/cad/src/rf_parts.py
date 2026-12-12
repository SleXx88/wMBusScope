"""SMA bulkhead jack and the two antennas, modelled after data sheet drawings of real parts.

  jack       TE/Linx CSH-SGFB-100-UFFR  (SMA female bulkhead, U.FL pigtail)
  868 MHz    Taoglas TI.85.2113         (hinged SMA male dipole, 198 mm, dia 13)
  2.4 GHz    Pulse/Larsen W1027         (hinged dipole, 136.8 mm, dia 10; order the SMA male version,
                                         the default is RP-SMA)

Own geometry built from the published dimensions, not the makers' CAD files.  [DWG] = dimension in
the drawing, [SCL] = scaled off the drawing (about +-0.3 mm), [ASM] = assumed.  Threads are
concentric rings instead of a helix.

Frames: jack     axis +Y = outwards, origin on the inner panel face (= seat of the hex flange)
        antenna  connector axis +Z, origin on the open face of the coupling nut; bend = 90 folds
                 the radome towards -Y
"""
from math import cos, radians, sin

import build123d as bd
from cad import model

import params as P

CMIN = (bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)
GOLD, BRASS_IN, PTFE = "#d9b44a", "#caa23c", "#f2f0ea"
ANT_BLACK, KNURL_BLACK, CABLE = "#17181a", "#232427", "#6b4423"

# --- jack [DWG] CSH-SGFB
HEX_AF, FLANGE_T = 8.0, 2.6
FLAT_AF = 5.9                          # D-flat: 5.9 across the threaded part
THREAD_D, PITCH = 6.35, 25.4 / 36      # 1/4"-36 UNS
COLLAR_D, COLLAR_T = 5.5, 0.65         # [SCL]
PILOT_D, PILOT_L = 5.5, 0.8            # [SCL] unthreaded tip
WASHER_D, WASHER_T = 10.3, 0.7         # [SCL] internal-tooth lock washer incl. the tooth twist
NUT_T = 1.6                            # [SCL]
# interface (IEC 61169-15 / Radiall SMA table)
BORE_D, BORE_DEPTH, PTFE_D = 4.62, 1.93, 4.1
MATE_OVERLAP = 4.9                     # [ASM] coupling nut reaches this far over the jack tip
# antenna seat: distance panel (inner face) -> nut face of the mated antenna
ANT_SEAT = P.SMA_THREAD_L - MATE_OVERLAP


def cyl(d, h, z=0.0):
    return bd.Pos(0, 0, z) * bd.Cylinder(d / 2, h, align=CMIN)


def tag(shape, label, color):
    shape.label, shape.color = label, color
    return shape


def revolved(pts):
    """Solid of revolution about Z from an (r, z) outline closed along the axis."""
    face = bd.make_face(bd.Polyline(*[(r, 0, z) for r, z in pts], close=True))
    return bd.revolve(face, bd.Axis.Z)


def chamfered_hex(af, t, both=True):
    """Hexagon nut body from z = 0 with the usual 30 deg corner chamfers."""
    r_out, r_in = af / 2 / cos(radians(30)), af / 2 * 0.985
    c = (r_out - r_in) * 0.577
    prism = bd.extrude(bd.RegularPolygon(r_out, 6), t)
    z0 = c if both else 0.0
    start = [(0, 0), (r_in, 0)] if both else [(0, 0)]
    return prism & revolved(start + [(r_out + 0.01, z0), (r_out + 0.01, t - c), (r_in, t), (0, t)])


def thread_rod(z0, z1):
    """1/4-36 external thread as concentric 60 deg rings."""
    ro, ri = THREAD_D / 2, THREAD_D / 2 - 0.43
    pts, z = [(0, z0), (ri, z0)], z0
    while z + PITCH <= z1 + 1e-6:
        pts += [(ri, z + 0.10 * PITCH), (ro, z + 0.44 * PITCH), (ro, z + 0.56 * PITCH), (ri, z + 0.90 * PITCH)]
        z += PITCH
    return revolved(pts + [(ri, z1), (0, z1)])


def jack_body():
    """Gold body along +Z, flange seat at z = 0."""
    L = P.SMA_THREAD_L
    body = cyl(5.45, L - PILOT_L) + thread_rod(0.3, L - PILOT_L)
    body = body - bd.Pos(FLAT_AF - THREAD_D / 2 + 5, 0, (L - PILOT_L) / 2) * bd.Box(10, 20, L)      # D-flat
    body = body + cyl(PILOT_D - 0.2, PILOT_L, L - PILOT_L)
    body = body + bd.Pos(0, 0, -FLANGE_T) * chamfered_hex(HEX_AF, FLANGE_T)
    body = body + cyl(COLLAR_D, COLLAR_T, -FLANGE_T - COLLAR_T)
    return body - cyl(BORE_D, BORE_DEPTH + 1, L - BORE_DEPTH) - cyl(PTFE_D, L, 1.0)


def lock_washer():
    ring = cyl(WASHER_D, 0.3, (WASHER_T - 0.3) / 2) - cyl(8.3, 2, -0.5)
    tooth = bd.Pos(3.85, 0, WASHER_T / 2) * bd.Rot(25, 0, 0) * bd.Box(0.9, 1.05, 0.26)
    out = ring
    for i in range(12):
        out = out + bd.Rot(0, 0, 30 * i) * tooth
    return out


def sma_jack(with_nut=True):
    """Parts of the bulkhead jack, axis +Y."""
    L = P.SMA_THREAD_L
    top = L - BORE_DEPTH
    ptfe = cyl(PTFE_D, top - 1.0, 1.0) - cyl(1.27, L, 1.0)
    contact = cyl(1.27, top - 1.0, 1.0) - cyl(0.94, 4, top - 2.5)
    back = -FLANGE_T - COLLAR_T
    sleeve = revolved([(0, back), (1.55, back), (1.55, back - 3.0), (0.87, back - 3.8),
                       (0.87, -P.SMA_BODY_L), (0, -P.SMA_BODY_L)])          # heat shrink over the crimp
    parts = [tag(jack_body(), "sma_jack", GOLD), tag(ptfe, "sma_ptfe", PTFE),
             tag(contact, "sma_contact", BRASS_IN), tag(sleeve, "sma_heatshrink", "#1c1c1e")]
    if with_nut:
        z = P.SMA_PANEL_T
        nut = bd.Pos(0, 0, z + WASHER_T) * (chamfered_hex(HEX_AF, NUT_T) - cyl(THREAD_D + 0.05, 5, -1))
        parts += [tag(bd.Pos(0, 0, z) * lock_washer(), "sma_washer", GOLD), tag(nut, "sma_nut", GOLD)]
    out = []
    for p in parts:
        q = bd.Rot(-90, 0, 0) * p
        out.append(tag(q, p.label, p.color))
    return out


# --- antennas ---------------------------------------------------------------------------------
# heights from the open nut face, straight position
TAOGLAS = dict(name="ant_868", d=13.0, d_nut=13.0, total=198.0, cap=157.0,          # [DWG] d, total, cap
               pivot=26.9, nut_h=7.8, lower=18.4, yoke0=19.4,                       # [SCL]
               slot_w=9.4, slot_back=3.9, slot_top=8.9, knuckle_w=9.0, knuckle_r=3.6, teeth=44)
PULSE = dict(name="ant_2g4", d=10.0, d_nut=10.0, total=136.8, cap=136.8 - 32.6,     # [DWG] 8.8 + 11.8 + 12.0
             pivot=25.9, nut_h=8.8, lower=20.4, yoke0=20.7,                         # [DWG] 136.8 - 110.9
             slot_w=6.4, slot_back=3.2, slot_top=5.4, knuckle_w=6.0, knuckle_r=2.9, teeth=36)


def knurled_nut(a):
    """Coupling nut: straight knurl, smooth chamfered rims, threaded bore, open at z = 0."""
    r, h, n = a["d_nut"] / 2, a["nut_h"] - 0.5, a["teeth"]
    pts = []
    for i in range(n):
        for k, rr in ((0.0, r), (0.30, r), (0.5, r - 0.45), (0.80, r - 0.45)):
            t = radians(360 * (i + k) / n)
            pts.append((rr * cos(t), rr * sin(t)))
    star = bd.extrude(bd.make_face(bd.Polyline(*pts, close=True)), h)
    c = 0.7
    nut = star & revolved([(0, 0), (r - c, 0), (r, c), (r, h - c), (r - c, h), (0, h)])
    return nut - cyl(THREAD_D + 0.1, MATE_OVERLAP - 0.8 + 1.0, -1.0) - cyl(PILOT_D + 0.1, MATE_OVERLAP + 0.02)


def male_core():
    """Inside of the plug: outer conductor seated in the jack bore, PTFE and centre pin."""
    z = MATE_OVERLAP
    shell = cyl(4.58, BORE_DEPTH - 0.03, z - BORE_DEPTH + 0.05) - cyl(4.12, 9, 0)
    return tag(shell, "plug_shell", GOLD), tag(cyl(0.91, BORE_DEPTH + 1.9, z - BORE_DEPTH - 1.95), "plug_pin", BRASS_IN)


def lower_base(a):
    """Swivel sleeve with the hinge knuckle (stays with the connector)."""
    r, zl, zp = a["d"] / 2, a["lower"], a["pivot"]
    n = a["nut_h"]
    sleeve = cyl(a["d"] - 0.8, 1.0, n - 0.5) + revolved(
        [(0, n + 0.5), (r - 0.3, n + 0.5), (r, n + 0.8), (r, zl - 0.6), (r - 0.6, zl), (0, zl)])
    w, rk = a["knuckle_w"], a["knuckle_r"]
    neck = bd.Pos(0, 0, (zl - 1 + zp) / 2) * bd.Box(w, 2 * rk, zp - zl + 1)
    eye = bd.Pos(0, 0, zp) * bd.Rot(0, 90, 0) * bd.Cylinder(rk, w)
    gap = bd.Pos(0, 0, zp + 1.5) * bd.Box(w * 0.30, 3 * rk, 2 * (zp - zl) + 2)     # cable slot
    return sleeve + (neck + eye - gap)


def yoke(a):
    """Fork above the hinge, open towards -Y and downwards (straight frame)."""
    r, zp, z0, z1 = a["d"] / 2, a["pivot"], a["yoke0"], a["total"] - a["cap"]
    body = revolved([(0, z0), (r - 2.2, z0), (r - 0.65, z0 + 0.65), (r, z0 + 2.2), (r, z1 - 0.3), (r - 0.3, z1), (0, z1)])
    w, sb = a["slot_w"], a["slot_back"]
    top = zp + a["slot_top"] - w / 2
    depth = r + 1 + sb
    yc = sb - depth / 2
    slot = bd.Pos(0, yc, (z0 - 1 + top) / 2) * bd.Box(w, depth, top - z0 + 1)
    arch = bd.Pos(0, yc, top) * bd.Rot(90, 0, 0) * bd.Cylinder(w / 2, depth)
    return body - slot - arch


def radome_868(a):
    """Tapered blade-like cap: round at the foot, oval at the tip, cut obliquely."""
    z0, h, r = a["total"] - a["cap"], a["cap"] + 0.63, a["d"] / 2   # + tip fillet
    cap = bd.loft([bd.Pos(0, 0, 0) * bd.Circle(r - 0.12), bd.Pos(0, 0, h) * bd.Ellipse(3.6, 5.0)])
    # oblique, slightly domed tip: high at +Y (back), low at -Y (connector side when folded)
    arc = bd.ThreePointArc((0, 5.2, h), (0, 1.2, h - 2.6), (0, -5.6, h - 9.5))
    edge = bd.Polyline((0, -5.6, h - 9.5), (0, -9, h - 9.5), (0, -9, h + 5), (0, 5.2, h + 5), (0, 5.2, h))
    face = bd.make_face(bd.Wire([arc] + list(edge.edges())))
    cap = cap - bd.extrude(face, 10, both=True)
    try:
        cap = cap.fillet(0.7, cap.edges().filter_by(lambda e: e.center().Z > h - 12))
    except Exception:
        print("ant_868: tip fillet skipped")
    return bd.Pos(0, 0, z0) * cap


def radome_2g4(a):
    """Round cap: dia 10 foot, slender taper to dia 6 with a domed tip cap."""
    z0, zt, r = a["total"] - a["cap"], a["total"], a["d"] / 2
    zc, rt = zt - 11.0, 3.0                                          # [SCL] joint of the tip cap
    side = bd.Spline((r - 0.12, 0, 76.0), (4.2, 0, 98.0), (3.4, 0, zc - 0.3), tangents=[(0, 0, 1), (-0.02, 0, 1)])
    prof = bd.Wire([bd.Line((0, 0, z0), (r - 0.12, 0, z0)), bd.Line((r - 0.12, 0, z0), (r - 0.12, 0, 76.0)), side,
                    bd.Line((3.4, 0, zc - 0.3), (rt - 0.1, 0, zc - 0.3)), bd.Line((rt - 0.1, 0, zc - 0.3), (rt - 0.1, 0, zc)),
                    bd.Line((rt - 0.1, 0, zc), (3.25, 0, zc)), bd.Line((3.25, 0, zc), (rt, 0, zt - rt)),
                    bd.ThreePointArc((rt, 0, zt - rt), (rt * 0.70711, 0, zt - rt + rt * 0.70711), (0, 0, zt)),
                    bd.Line((0, 0, zt), (0, 0, z0))])
    return bd.revolve(bd.make_face(prof), bd.Axis.Z)


def antenna(a, bend=0.0):
    """Antenna as a list of parts; bend 0 = straight, 90 = folded towards -Y."""
    zp, r, n = a["pivot"], a["d"] / 2, a["name"]
    fixed = [tag(knurled_nut(a), n + "_nut", KNURL_BLACK), tag(lower_base(a), n + "_swivel", ANT_BLACK), *male_core(),
             tag(cyl(min(1.8, a["knuckle_w"] * 0.29), zp - a["lower"], a["lower"] + 0.52), n + "_cable", CABLE)]
    pins = None
    for s in (1, -1):
        p = bd.Pos(s * (r - 0.3), 0, zp) * bd.Rot(0, 90, 0) * bd.Cylinder(1.1, 0.7)
        pins = p if pins is None else pins + p
    cap = radome_868(a) if n == "ant_868" else radome_2g4(a)
    fork = yoke(a) + pins
    move = bd.Pos(0, 0, zp) * bd.Rot(bend, 0, 0) * bd.Pos(0, 0, -zp)
    return fixed + [tag(move * fork, n + "_yoke", ANT_BLACK), tag(move * cap, n + "_radome", ANT_BLACK)]


def antennas_on(xs, place, bend=0.0):
    """Mated antennas for the jacks at xs.  place(x) maps the jack frame (axis +Y) to the world."""
    out = []
    for x in xs:
        a = TAOGLAS if x == P.SMA_X_LORA else PULSE
        kids = []
        for p in antenna(a, bend):
            q = place(x) * bd.Rot(-90, 0, 0) * bd.Pos(0, 0, ANT_SEAT) * p
            kids.append(tag(q, p.label, p.color))
        out.append(bd.Compound(children=kids, label=a["name"]))
    return bd.Compound(children=out, label="antennas")


@model
def rf_jack():
    return bd.Compound(children=sma_jack(), label="rf_jack")


@model
def rf_antennas():
    """Both antennas, straight and folded."""
    out = []
    for i, (a, bend) in enumerate(((TAOGLAS, 0), (TAOGLAS, 90), (PULSE, 0), (PULSE, 90))):
        kids = []
        for p in antenna(a, bend):
            kids.append(tag(bd.Pos(35 * i, 0, 0) * p, p.label, p.color))
        out.append(bd.Compound(children=kids, label=f"{a['name']}_{bend}"))
    return bd.Compound(children=out, label="rf_antennas")


if __name__ == "__main__":
    for part, want in ((antenna(TAOGLAS), 198.0), (antenna(PULSE), 136.8)):
        h = max(p.bounding_box().max.Z for p in part)
        assert abs(h - want) < 0.3, (h, want)
    rf_jack()
    rf_antennas()
