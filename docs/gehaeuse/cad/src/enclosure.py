"""wMBusScope desk enclosure for the Heltec WiFi LoRa 32 V4.

Two printed parts: a base (variant A: one SMA, variant B: two SMA) and a flush, inset lid plate
that carries the display window, the FN/RST spring tongues, the status-LED window and the
two-colour logo.  All numbers live in params.py.

Check: cad model dfm "$ID" --process printing --technology fdm --material asa --layer-height 0.2
"""
import json
from math import cos, radians, sin, tan
from pathlib import Path

import build123d as bd
from cad import model

import params as P

HERE = Path(__file__).resolve().parent
LOGO_JSON = HERE / ".." / "assets" / "logo" / "print" / "logo_inlay.json"

ZL = P.TOP_Z - P.LID_T            # lid plate underside in B


# ------------------------------------------------------------------------------------------
# frames and helpers
# ------------------------------------------------------------------------------------------
class Frame:
    """Board frame -> world:  W = Pos(0, 0, lift) * Rot(X = tilt) * B.

    DESK (tilt TILT_DEG) is the desk enclosure; the wall variant uses tilt 0 (enclosure_wall.py).
    Every tilt-dependent function below takes the frame as `f` (default DESK)."""

    def __init__(self, tilt_deg, latch_rear_x=None, sma_boss_d=None):
        self.tilt_deg = tilt_deg
        self.latch_rear_x = P.LATCH_REAR_X if latch_rear_x is None else latch_rear_x
        self.sma_boss_d = P.SMA_BOSS_D if sma_boss_d is None else sma_boss_d
        self.th = radians(tilt_deg)
        self.lift = P.board_lift(tilt_deg)
        self.yf = self.w_of_b(P.Y_IN_FRONT, P.TOP_Z)[0]
        self.yr = self.w_of_b(P.Y_IN_REAR, P.TOP_Z)[0]

    def W(self, shape):
        """Board frame -> world."""
        return bd.Pos(0, 0, self.lift) * (bd.Rot(self.tilt_deg, 0, 0) * shape)

    def bz_world(self, y_w, z_w):
        """World (y, z) -> board-frame z."""
        return -y_w * sin(self.th) + (z_w - self.lift) * cos(self.th)

    def zw_on_bplane(self, y_w, z_b):
        """World z of the board-frame plane z = z_b at world y."""
        return self.lift + (z_b + y_w * sin(self.th)) / cos(self.th)

    def w_of_b(self, y_b, z_b):
        y, z = P.b2w(y_b, z_b, self.tilt_deg)
        return y, z + self.lift

    def n_top(self):
        return bd.Vector(0, -sin(self.th), cos(self.th))


DESK = Frame(P.TILT_DEG)
TH, LIFT = DESK.th, DESK.lift
W, bz_world, zw_on_bplane, w_of_b = DESK.W, DESK.bz_world, DESK.zw_on_bplane, DESK.w_of_b


def box(x0, x1, y0, y1, z0, z1):
    return bd.Pos((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2) * bd.Box(x1 - x0, y1 - y0, z1 - z0)


def prism(pts, origin, x_dir, z_dir, length):
    """Polygon pts (u, v) in the plane (origin, x_dir, z_dir), extruded `length` along z_dir."""
    plane = bd.Plane(origin=origin, x_dir=x_dir, z_dir=z_dir)
    face = bd.Location(plane) * bd.make_face(bd.Polyline(*pts, close=True))
    return bd.extrude(face, length, dir=z_dir)


def section_yz(pts, x0, x1):
    """(y, z) polygon extruded along +X from x0 to x1."""
    return prism(pts, (x0, 0, 0), (0, 1, 0), (1, 0, 0), x1 - x0)


def section_xz(pts, y0, y1):
    """(x, z) polygon extruded along Y from y0 to y1."""
    return prism(pts, (0, y1, 0), (1, 0, 0), (0, -1, 0), y1 - y0)


# world footprint of the inner walls (vertical walls meet the top plane at the B extents)
YF_W, YR_W = DESK.yf, DESK.yr
R_IN = P.R_CORNER - P.WALL


def footprint(offset=0.0, f=DESK):
    w = P.X_IN1 - P.X_IN0 + 2 * offset
    d = f.yr - f.yf + 2 * offset
    return bd.Pos((P.X_IN0 + P.X_IN1) / 2, (f.yf + f.yr) / 2) * bd.RectangleRounded(w, d, max(R_IN + offset, 0.3))


def footprint_prism(offset, z0, z1, f=DESK):
    return bd.Pos(0, 0, z0) * bd.extrude(footprint(offset, f), z1 - z0)


def below_bplane(z_b, z_floor=-50.0, f=DESK):
    """World half-space below the board-frame plane z = z_b (a big slab)."""
    return f.W(box(-200, 200, -200, 200, z_b - 300, z_b))


def slab_b(z0, z1, f=DESK):
    return f.W(box(-200, 200, -200, 200, z0, z1))


# ------------------------------------------------------------------------------------------
# base
# ------------------------------------------------------------------------------------------
def base_shell(f=DESK):
    outer = footprint_prism(P.WALL, 0.0, 80.0, f) & below_bplane(P.TOP_Z, f=f)
    n_top = f.n_top()
    top = [f for f in outer.faces() if f.normal_at().dot(n_top) > 0.999]
    outer = outer.fillet(P.R_TOP_EDGE, top[0].edges())
    bottom = outer.faces().sort_by(bd.Axis.Z)[0]
    outer = outer.chamfer(P.CH_BOTTOM, None, bottom.edges())
    cavity = footprint_prism(0.0, P.FLOOR_T, 120.0, f)
    return outer - cavity


def ledges(keepouts_x_front, keepouts_x_rear, f=DESK):
    """Lid rest ledges along the straight inner walls, 45 deg underside (support-free)."""
    w, t = P.LEDGE_W, 0.6            # tip >= 3 layers
    parts = []
    xa, xb = P.X_IN0 + R_IN + 0.5, P.X_IN1 - R_IN - 0.5

    def runs(x0, x1, keep):
        cuts = sorted((c - P.LATCH_W / 2 - 1.2, c + P.LATCH_W / 2 + 1.2) for c in keep)
        out, cur = [], x0
        for a, b in cuts:
            if a > cur:
                out.append((cur, a))
            cur = max(cur, b)
        if cur < x1:
            out.append((cur, x1))
        return out

    # front wall (inward +Y) and rear wall (inward -Y): sections in world (y, z)
    for yface, s, keep in ((f.yf, 1, keepouts_x_front), (f.yr, -1, keepouts_x_rear)):
        y_in = yface + s * w
        y_wall = yface - s * 0.6
        z_in = f.zw_on_bplane(y_in, ZL)
        z_wall = f.zw_on_bplane(y_wall, ZL)
        pts = [(y_wall, z_wall), (y_in, z_in), (y_in, z_in - t), (y_wall, z_in - t - (w + 0.6))]
        if s < 0:
            pts = pts[::-1]
        for a, b in runs(xa, xb, keep):
            parts.append(section_yz(pts, a, b))
    # side walls: in the board frame (the side walls are X = const in both frames)
    ya_b = (P.Y_IN_FRONT + R_IN + 0.5)
    yb_b = (P.Y_IN_REAR - R_IN - 0.5)
    for xface, s in ((P.X_IN0, 1), (P.X_IN1, -1)):
        x_in, x_wall = xface + s * w, xface - s * 0.6
        pts = [(x_wall, ZL), (x_in, ZL), (x_in, ZL - t), (x_wall, ZL - t - (w + 0.6))]
        if s < 0:
            pts = pts[::-1]
        if s > 0:   # left wall: skip the USB-C opening
            gap = P.USB_OPEN_W / 2 + 1.0
            segs = [(ya_b, -gap), (gap, yb_b)]
        else:
            segs = [(ya_b, yb_b)]
        for a, b in segs:
            parts.append(f.W(section_xz(pts, a, b)))
    return parts


def board_holders():
    """PCB retention in the board frame: rigid front hooks, elastic rear snap arms, X stops."""
    h, t, z_pcb_b = P.PCB_HALF_W, P.PCB_T, -P.PCB_T
    deep = -40.0
    parts = []
    # --- front: rigid hooks with support pads -------------------------------------------
    yp1 = -(h + P.FIT_PCB)
    yp0 = yp1 - P.POST_T
    ytip = -h + P.HOOK_OVERLAP
    zh0 = P.FIT_PCB_Z
    zh1 = zh0 + P.HOOK_T
    prof = [(yp0, deep), (-h + P.PAD_W, deep), (-h + P.PAD_W, z_pcb_b), (yp1, z_pcb_b),
            (yp1, zh0), (ytip - 0.3, zh0), (ytip, zh0 + 0.3), (ytip, zh1 - 0.3),
            (ytip - 0.3, zh1), (yp0, zh1)]
    for xc in P.HOOK_X:
        parts.append(section_yz(prof, xc - P.HOOK_W / 2, xc + P.HOOK_W / 2))
    # --- rear: elastic snap arms ------------------------------------------------------------
    ya = h + P.FIT_PCB
    yb = ya + P.SNAP_T
    yt = h - P.SNAP_OVERLAP
    z0 = P.FIT_PCB_Z
    ztop = z0 + P.SNAP_HOOK_H
    zr = z0 + 0.2 + (ya - yt) / tan(radians(P.SNAP_LEAD_DEG))
    arm = [(ya, -P.SNAP_L - 0.5), (yb, -P.SNAP_L - 0.5), (yb, max(ztop, zr)), (ya, max(ztop, zr)),
           (yt, z0 + 0.2), (yt, z0), (ya, z0)]
    for xc in P.SNAP_X:
        x0, x1 = xc - P.SNAP_W / 2, xc + P.SNAP_W / 2
        parts.append(section_yz(arm, x0, x1))
        # pedestal below the free length (root fillet by a 45 deg shoulder on the back side)
        # runs out to the rear wall (no thin slot to fuse or trap stringing), 45 deg shoulder
        # behind the arm root, free deflection space above it
        ped = [(h - P.PAD_W, deep), (h + 15.0, deep), (h + 15.0, -P.SNAP_L - 1.2),
               (yb + 1.2, -P.SNAP_L - 1.2), (yb, -P.SNAP_L), (ya, -P.SNAP_L), (h - P.PAD_W, -P.SNAP_L)]
        parts.append(section_yz(ped, x0 - 0.5, x1 + 0.5))
        # back rib on the large face of the arm (the side away from the board): a triangle
        # from SNAP_RIB_H up the arm down to the pedestal.  It moves the bending zone off the
        # pedestal corner; above it the arm keeps its full free length (SNAP_L - SNAP_RIB_H).
        rib = [(yb - 0.2, -P.SNAP_L + P.SNAP_RIB_H), (yb - 0.2, -P.SNAP_L - 1.2),
               (yb + P.SNAP_RIB_D, -P.SNAP_L - 1.2)]
        parts.append(section_yz(rib, xc - P.SNAP_RIB_T / 2, xc + P.SNAP_RIB_T / 2))
        # support pad under the PCB edge strip, separated from the arm by a slot
        parts.append(box(x0, x1, h - P.PAD_W, ya - P.SLOT_MIN, deep, z_pcb_b))
    # --- USB end: X stops + pads (pull-out load of the USB cable) -----------------------------
    for s in (1, -1):
        stop = box(P.X_IN0 - 0.5, P.PCB_X0 - P.FIT_PCB, 6.9, 10.3, deep, 0.8)
        # stays SLOT_MIN clear of the rear snap arm (x 0.5..6.5)
        pad = box(P.X_IN0 - 0.5, 3.0, 9.3, h + P.FIT_PCB - P.SLOT_MIN, deep, z_pcb_b)
        parts += [bd.mirror(p, bd.Plane.XZ) if s < 0 else p for p in (stop, pad)]
    # --- shoulder stop at the nose step X 46.61 (plug-in load of the USB cable) -------------
    # The board steps from 25.4 to 17.8 mm width at X = PCB_XSTEP: the stops bear on that step,
    # both sides, outside the nose.  The nose itself stays free underneath and in front, so the
    # LoRa pigtail can bend from the SMA jack up past the nose tip to the U.FL on top.
    # Front side only: on the rear side a column would block the LoRa SMA jack, which is
    # pushed through the rear wall from inside.  Plug-in moment 20 N x 11 mm goes into the
    # hooks / snap arms as a ~6 N lateral couple.
    x_s = P.PCB_XSTEP + P.FIT_PCB
    for s in (-1,):
        y0, y1 = P.PCB_NOSE_HALF_W + P.SHOULDER_Y_CLEAR, P.PCB_HALF_W + 1.0
        upper = box(x_s, x_s + P.SHOULDER_STOP_T, y0, y1, deep, 0.6)
        # deep foot under the board edge strip (below the bottom components), carries the
        # bending of the upper stop into the floor
        z_foot = -(P.PCB_T + P.BOTTOM_DEPTH + 0.4)
        foot = box(x_s - P.SHOULDER_FOOT_L, x_s + P.SHOULDER_STOP_T, P.PCB_HALF_W - 2.5, y1, deep, z_foot)
        pad = box(x_s - P.SHOULDER_FOOT_L, x_s, P.PCB_HALF_W - 2.5, h - 0.3, z_foot, z_pcb_b)  # merges with the stop: no slit
        parts += [bd.mirror(q, bd.Plane.XZ) if s < 0 else q for q in (upper, foot, pad)]
    return parts


def latch_frames(f=DESK):
    """(x centre, wall y, inward sign) of every lid latch."""
    out = [(x, f.yf, 1) for x in P.LATCH_FRONT_X]
    out += [(x, f.yr, -1) for x in f.latch_rear_x]
    return out


def latch_geometry(xc, yface, s, free_len, f=DESK):
    """Lid arm (part of the lid) and its catch (part of the base), in world coordinates."""
    g, t0, t1, hk, c = P.LATCH_GAP, P.LATCH_T_TIP, P.LATCH_T_ROOT, P.LATCH_HOOK, P.LATCH_CATCH
    # plate underside at the arm (lowest over the arm footprint)
    z_plate = lambda u: f.zw_on_bplane(yface + s * u, ZL)
    z_root = min(z_plate(u) for u in (g, g + P.LATCH_ROOT_REF))
    z_c = z_root - free_len                     # reference of the catch (base)
    z_r = z_c + P.LATCH_LID_RAISE               # top of the hook's retention flank (lid)
    lead = hk / tan(radians(P.LATCH_LEAD_DEG))
    z_b0 = z_r - hk - 0.1 - lead
    # tapered arm: inner face leans from LATCH_T_TIP at the hook to LATCH_T_ROOT at the plate,
    # 45 deg flare at the root, top edge 0.3 mm inside the sloped plate
    fl = P.LATCH_FLARE
    u_in = lambda z: g + t1 - (t1 - t0) * (z_root - z) / free_len
    arm = [(g + t0, z_b0), (g + t0, z_r), (u_in(z_root - 1.0), z_plate(g + t1) - fl),
           (g + t1 + fl, z_plate(g + t1 + fl) + 0.3), (g, z_plate(g) + 0.3), (g, z_r), (g - hk, z_r - hk),
           (g - hk, z_r - hk - 0.1), (g, z_b0)]
    z_c0 = z_c - g - P.LATCH_PRELOAD
    clead = (c + 0.6) / tan(radians(P.LATCH_LEAD_DEG))
    catch = [(-0.6, z_c0 - 0.6), (c, z_c0 + c), (c, z_c0 + c + 0.1), (-0.6, z_c0 + c + 0.1 + clead)]
    x0 = xc - P.LATCH_W / 2
    if s > 0:
        mk = lambda pts, w0, w: prism(pts, (w0, yface, 0), (0, 1, 0), (1, 0, 0), w)
    else:
        mk = lambda pts, w0, w: prism(pts, (w0 + w, yface, 0), (0, -1, 0), (-1, 0, 0), w)
    arm_s = mk(arm, x0, P.LATCH_W)
    # back rib on the inner (large) face: long shallow triangle, depth 0 at LATCH_RIB_H, so the
    # stiffness changes gradually (a short steep rib broke the arm at its end, see VALIDATION.md)
    z_e = z_root - P.LATCH_RIB_H
    ur = g + t1 + P.LATCH_RIB_D
    rib = [(u_in(z_e), z_e), (ur, z_plate(ur) + 0.3), (g + 0.5, z_plate(g + 0.5) + 0.3), (g + 0.5, z_e)]
    arm_s = arm_s + mk(rib, xc - P.LATCH_RIB_T / 2, P.LATCH_RIB_T)
    catch_s = mk(catch, x0 - 1.0, P.LATCH_W + 2.0)
    return arm_s, catch_s, z_root, z_r


def latch_free_len(s):
    return P.LATCH_L_FRONT if s > 0 else P.LATCH_L_REAR


def usb_cut():
    """USB-C opening in the left wall: rounded rectangle (fits square-ish and round overmoulds),
    chamfered outer edge, board frame."""
    w, e, r = P.USB_OPEN_W, P.USB_OPEN_EDGE, P.USB_OPEN_R
    hh = P.USB_OPEN_Z_TOP - P.USB_OPEN_Z_BOT
    zc = (P.USB_OPEN_Z_TOP + P.USB_OPEN_Z_BOT) / 2
    xo = P.X_IN0 - P.WALL
    yz = lambda x: bd.Plane(origin=(x, 0, zc), x_dir=(0, 1, 0), z_dir=(1, 0, 0))
    rr = lambda a, b, rad: bd.RectangleRounded(a, b, rad).face()
    through = bd.extrude(bd.Location(yz(xo - 1)) * rr(w, hh, r), P.WALL + 2)
    outer = bd.Location(yz(xo - 0.01)) * rr(w + 2 * e, hh + 2 * e, r + e)
    inner = bd.Location(yz(xo + e)) * rr(w, hh, r)
    return through + bd.loft([outer, inner])


def sma_features(xs, f=DESK):
    """SMA holes, inner bosses and hex pockets in the rear wall (world)."""
    adds, cuts = [], []
    boss_len = P.SMA_PANEL_T + P.SMA_HEX_DEPTH - P.WALL
    for x in xs:
        axis = bd.Plane(origin=(x, f.yr, P.SMA_Z), x_dir=(1, 0, 0), z_dir=(0, -1, 0))
        boss = bd.Location(axis) * bd.Cylinder(f.sma_boss_d / 2, boss_len + 0.5,
                                               align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN))
        adds.append(bd.Pos(0, 0.5, 0) * boss)
        # boss carried down to the floor: no 0.5 mm sliver under it, stiffer panel
        r = f.sma_boss_d / 2
        adds.append(box(x - r, x + r, f.yr - boss_len, f.yr + 0.5, P.FLOOR_T - 0.5, P.SMA_Z))
        hole_ax = bd.Plane(origin=(x, f.yr + P.WALL + 1, P.SMA_Z), x_dir=(1, 0, 0), z_dir=(0, -1, 0))
        cuts.append(bd.Location(hole_ax) * bd.Cylinder(P.SMA_HOLE_D / 2, P.WALL + boss_len + 3,
                                                       align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)))
        hex_ax = bd.Plane(origin=(x, f.yr - boss_len, P.SMA_Z), x_dir=(1, 0, 0), z_dir=(0, 1, 0))
        hexp = bd.Location(hex_ax) * bd.Pos(0, 0, -1) * bd.extrude(
            bd.RegularPolygon(P.SMA_HEX_AF / 2 / cos(radians(30)), 6, major_radius=True), P.SMA_HEX_DEPTH + 1)
        cuts.append(hexp)
    return adds, cuts


def push_hole_xy(f=DESK):
    y, _ = f.w_of_b(-21.0, P.TOP_Z)
    return 30.0, y


def base_body(sma_xs, f=DESK):
    body = base_shell(f)
    inner_grow = footprint_prism(0.5, P.FLOOR_T - 0.4, 100.0, f)
    holders = f.W(bd.Compound(children=board_holders())).solids()
    adds = [s & inner_grow for s in holders]
    adds += ledges(P.LATCH_FRONT_X, f.latch_rear_x, f)
    catches = []
    for xc, yface, s in latch_frames(f):
        _, catch, _, _ = latch_geometry(xc, yface, s, latch_free_len(s), f)
        catches.append(catch)
    adds += catches
    sma_add, sma_cut = sma_features(sma_xs, f)
    adds += sma_add
    body = body + adds
    # cuts
    cuts = [f.W(usb_cut())] + sma_cut
    px, py = push_hole_xy(f)
    cuts.append(bd.Pos(px, py, -1) * bd.Cylinder(P.PUSH_HOLE_D / 2, P.FLOOR_T + 2,
                                                 align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)))
    # feet recesses
    fx = (P.X_IN0 + 4.0, P.X_IN1 - 4.0)
    fy = (f.yf + 4.0, f.yr - 4.0)
    for x in fx if P.FOOT_DEPTH > 0 else ():
        for y in fy:
            cuts.append(bd.Pos(x, y, -1) * bd.Cylinder(P.FOOT_D / 2, P.FOOT_DEPTH + 1,
                                                       align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)))
    body = body - cuts
    return body


# ------------------------------------------------------------------------------------------
# lid
# ------------------------------------------------------------------------------------------
def tongue_rect(s):
    """Tongue footprint (x0, x1, y_root, y_tip) for side s (+1 FN, -1 RST)."""
    y_tip = s * (P.BTN_Y - P.TONGUE_TIP_BEYOND)
    y_root = y_tip + s * P.TONGUE_L
    return P.BTN_X - P.TONGUE_W / 2, P.BTN_X + P.TONGUE_W / 2, y_root, y_tip


def lid_cuts_b():
    """Through and pocket cuts of the lid in the board frame."""
    cuts = []
    # display window with a small top chamfer
    c = P.WIN_CHAMFER
    L, Wd = P.WINDOW_L + 2 * P.WIN_MARGIN, P.WINDOW_W + 2 * P.WIN_MARGIN
    rr = lambda l, w, z, r: bd.Pos(P.WINDOW_CX, P.WINDOW_CY, z) * bd.RectangleRounded(l, w, r)
    cuts.append(bd.Pos(P.WINDOW_CX, P.WINDOW_CY, ZL - 1) * bd.extrude(bd.RectangleRounded(L, Wd, P.WIN_R), P.LID_T + 2))
    cuts.append(bd.loft([rr(L + 2 * c, Wd + 2 * c, P.TOP_Z + 0.01, P.WIN_R + c), rr(L, Wd, P.TOP_Z - c, P.WIN_R)]))
    # bracket recess (with extra room on the FPC-antenna sides)
    rc, fc = P.RECESS_CLEAR, P.FPC_ANT_CLEAR
    cuts.append(box(P.BRACKET_X0 - rc - fc, P.BRACKET_X1 + rc, -P.BRACKET_HALF_W - rc,
                    P.BRACKET_HALF_W + rc + fc, ZL - 1, P.BRACKET_H + P.RECESS_Z_CLEAR))
    # spring tongues: round head on a narrow stem, slot around both, slot-end reliefs,
    # thinning from below
    for s in (1, -1):
        x0, x1, yr, yt = tongue_rect(s)
        sw, rh, hw = P.SLOT_W, P.BTN_HEAD_D / 2, P.TONGUE_W / 2
        yc_btn = s * P.BTN_Y
        cyl = lambda y, r, z0, z1: bd.Pos(P.BTN_X, y, z0) * bd.Cylinder(
            r, z1 - z0, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN))
        stem = lambda w, y_end, z0, z1: box(P.BTN_X - w, P.BTN_X + w, *sorted((yc_btn, y_end)), z0, z1)
        z0, z1 = ZL - 1, P.TOP_Z + 1
        outer = cyl(yc_btn, rh + sw, z0, z1) + stem(hw + sw, yr, z0, z1)
        inner = cyl(yc_btn, rh, z0 - 1, z1 + 1) + stem(hw, yr + s * 2.0, z0 - 1, z1 + 1)
        cuts.append(outer - inner)
        for xr in (P.BTN_X - hw - sw / 2, P.BTN_X + hw + sw / 2):
            cuts.append(bd.Pos(xr, yr, ZL - 1) * bd.Cylinder(P.SLOT_END_D / 2, P.LID_T + 2,
                                                            align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)))
        # thinning pocket: head + stem + slots, continued past the root with a round end
        zt = P.TOP_Z - P.TONGUE_T
        rp = hw + sw
        yc = yr + s * P.THIN_BEYOND_ROOT - s * rp
        cuts.append(cyl(yc_btn, rh + sw, z0, zt) + stem(rp, yc, z0, zt) + cyl(yc, rp, z0, zt))
    # status LED window
    x, y = P.LED_STATUS
    cuts.append(bd.Pos(x, y, P.LED_TOP) * bd.Cylinder(P.LED_HOLE_D / 2, 10,
                                                     align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)))
    return cuts


def lid_adds_b():
    """Plungers and the LED light shield (board frame)."""
    adds = []
    z_tongue_bot = P.TOP_Z - P.TONGUE_T
    for s in (1, -1):
        x0, x1, yr, yt = tongue_rect(s)
        # plunger with a conical root and a chamfered tip
        z_tip = P.BTN_TOP + P.BTN_PRETRAVEL
        pl = bd.Pos(P.BTN_X, s * P.BTN_Y, z_tip) * bd.Cylinder(
            P.PLUNGER_D / 2, z_tongue_bot - z_tip + 0.3, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN))
        pl = pl.chamfer(0.3, None, pl.edges().sort_by(bd.Axis.Z)[0:1])
        root = bd.Pos(P.BTN_X, s * P.BTN_Y, z_tongue_bot - 0.6) * bd.Cone(
            P.PLUNGER_D / 2, P.PLUNGER_D / 2 + 0.6, 0.6 + 0.1, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN))
        adds.append(pl + root)
        # no over-travel stop: the switch itself bottoms out (0.55 mm), the stem stays elastic
    # LED light shield
    x, y = P.LED_STATUS
    z0 = P.LED_TOP + P.LED_TUBE_GAP
    tube = bd.Pos(x, y, z0) * (bd.Cylinder(P.LED_TUBE_OD / 2, ZL - z0 + 0.3, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN))
                               - bd.Cylinder(P.LED_HOLE_D / 2, 20, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)))
    adds.append(tube)
    return adds


def polys_to_faces(polys, cx, cy):
    faces = []
    for p in polys:
        outer = bd.Wire.make_polygon([(cx + x, cy + y) for x, y in p["outer"]], close=True)
        holes = [bd.Wire.make_polygon([(cx + x, cy + y) for x, y in h], close=True) for h in p["holes"]]
        f = bd.Face(outer, holes)
        faces.append(f)
    return faces


def inlay_tools_b(depth):
    """Logo, wordmark and the FN dot as solids from TOP_Z - depth to TOP_Z + 1 (board frame)."""
    data = json.loads(LOGO_JSON.read_text(encoding="utf-8"))
    assert abs(data["icon"]["size_mm"] - P.LOGO_ICON_SIZE) < 1e-6, "re-run tools/logo_prepare.py"
    faces = polys_to_faces(data["icon"]["polygons"], *P.LOGO_ICON_C)
    faces += polys_to_faces(data["wordmark"]["polygons"], *P.LOGO_WORD_C)
    tools = [bd.Pos(0, 0, P.TOP_Z - depth) * bd.extrude(f, depth + 1) for f in faces]
    assert abs(data["wordmark"]["height_mm"] - P.LOGO_WORD_H) < 1e-6, "re-run tools/logo_prepare.py"
    # FN button (+Y): contrast dot in the centre of the round head
    tools.append(bd.Pos(P.BTN_X, P.BTN_Y, P.TOP_Z - depth) * bd.Cylinder(
        P.FN_DOT_D / 2, depth + 1, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)))
    return tools


def lid_plate(f=DESK):
    plate = footprint_prism(-P.FIT_SLIDE, -10.0, 120.0, f) & slab_b(ZL, P.TOP_Z, f)
    n_top = f.n_top()
    top = [f for f in plate.faces() if f.normal_at().dot(n_top) > 0.999][0]
    plate = plate.chamfer(0.3, None, top.edges())
    return plate


def lid_solid(f=DESK):
    plate = lid_plate(f)
    plate = plate - [f.W(c) for c in lid_cuts_b()]
    arms = []
    for xc, yface, s in latch_frames(f):
        arm, _, _, _ = latch_geometry(xc, yface, s, latch_free_len(s), f)
        arms.append(arm)
    plate = plate + [f.W(a) for a in lid_adds_b()] + arms
    return plate


def inlay_union(depth, f=DESK):
    """All inlay tools fused into one solid: cutting with a loose Compound of overlapping
    solids silently removed nothing (found by checks/collisions.py)."""
    sols = [s for t in inlay_tools_b(depth) for s in t.solids()]
    fused = sols[0].fuse(*sols[1:]).clean()
    return f.W(fused)


# ------------------------------------------------------------------------------------------
# models
# ------------------------------------------------------------------------------------------
def labelled(shape, label, color):
    shape.label, shape.color = label, color
    return shape


def lid_two_color(f):
    body = lid_solid(f)
    tools = inlay_union(P.INLAY_DEPTH, f)
    inlay = body & tools
    body = body - tools
    return bd.Compound(children=[labelled(body, "lid_base_color", P.COLOR_LID),
                                 labelled(inlay, "lid_accent_color", P.COLOR_ACCENT)], label="lid")


def lid_mono_solid(f):
    return labelled(lid_solid(f) - inlay_union(P.MONO_ENGRAVE, f), "lid_mono", P.COLOR_LID)


@model
def base_a():
    """Variant A: one SMA (LoRa 868 MHz)."""
    return labelled(base_body([P.SMA_X_LORA]), "base_a", P.COLOR_BASE)


@model
def base_b():
    """Variant B: two SMA (LoRa 868 MHz + external 2.4 GHz)."""
    return labelled(base_body([P.SMA_X_LORA, P.SMA_X_WIFI]), "base_b", P.COLOR_BASE)


@model
def lid():
    """Two-colour lid: base-colour body and the flush contrast-colour inlay, one coordinate system."""
    return lid_two_color(DESK)


@model
def lid_mono():
    """Single-colour lid: logo, wordmark and FN dot engraved MONO_ENGRAVE deep."""
    return lid_mono_solid(DESK)


if __name__ == "__main__":
    base_a()
    base_b()
    lid()
    lid_mono()
