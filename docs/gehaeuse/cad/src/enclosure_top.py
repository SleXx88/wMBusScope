"""Desk variant 2: antennas vertical on a raised deck behind the lid.

Same lid, board mounts, USB-C opening and latches as the 90-degree variant (enclosure.py); only
the rear changes:

  * the footprint grows to the rear by WALL + DECK_IN,
  * the old rear wall stays as a partition (rear lid catches and ledge unchanged) with two
    pointed (45 deg, support-free) pigtail passages near the floor,
  * the deck behind it has a flat top at the height of the lid's rear edge; its plate is
    SMA_PANEL_T thick with an 8.4 AF anti-rotation hex pocket underneath each jack,
  * a 45 deg gable under the plate (corbels from both walls meet in the middle: no bridge),
    cut away around each jack seat as a 45 deg cone,
  * a floor hole under each jack: the jack is pushed up from below, the nut goes on top.

Check: cad model dfm <base_b_top id> --process printing --technology fdm --material abs --layer-height 0.2
"""
import build123d as bd
from cad import model

import params as P
from enclosure import (W, YF_W, YR_W, R_IN, box, below_bplane, zw_on_bplane, section_xz,
                       section_yz, footprint_prism, board_holders, ledges, latch_frames,
                       latch_geometry, latch_free_len, usb_cut, push_hole_xy, labelled)

Z_DECK = zw_on_bplane(YR_W, P.TOP_Z)          # deck top = lid top plane at the rear lid edge
YP1 = YR_W + P.WALL                            # partition rear face
YD_IN = YP1 + P.DECK_IN                        # new rear inner wall
Y_SMA = (YP1 + YD_IN) / 2                      # jack axis (world y)
Z_PLATE = Z_DECK - P.SMA_PANEL_T               # plate underside = jack flange face
XC = (P.X_IN0 + P.X_IN1) / 2


def rrect(x0, x1, y0, y1, r):
    return bd.Pos((x0 + x1) / 2, (y0 + y1) / 2) * bd.RectangleRounded(x1 - x0, y1 - y0, r)


def shell_top():
    o = P.WALL
    outer = bd.extrude(rrect(P.X_IN0 - o, P.X_IN1 + o, YF_W - o, YD_IN + o, R_IN + o), 80.0)
    limit = (below_bplane(P.TOP_Z) & box(-200, 200, -200, YR_W, -50, 200)) + \
        box(-200, 200, YR_W, 200, -50, Z_DECK)
    outer = outer & limit
    tops = [f for f in outer.faces() if f.normal_at().Z > 0.5]
    seen, edges = set(), []
    for f in tops:
        for e in f.edges():
            k = tuple(round(v, 3) for v in e.center())
            if k not in seen:
                seen.add(k)
                edges.append(e)
    outer = outer.fillet(P.R_TOP_EDGE, edges)
    bottom = outer.faces().sort_by(bd.Axis.Z)[0]
    outer = outer.chamfer(P.CH_BOTTOM, None, bottom.edges())
    lid_cavity = footprint_prism(0.0, P.FLOOR_T, 120.0)
    deck_cavity = bd.Pos(0, 0, P.FLOOR_T) * bd.extrude(
        rrect(P.X_IN0, P.X_IN1, YP1, YD_IN, R_IN), Z_PLATE - P.FLOOR_T)
    return outer - lid_cavity - deck_cavity


def corbels(xs):
    """45 deg corbels under the deck plate along the partition and the rear wall, cut away
    around each jack seat."""
    c = P.DECK_CORBEL
    parts = []
    for y_wall, s in ((YP1, 1), (YD_IN, -1)):
        pts = [(y_wall - s * 0.5, Z_PLATE + 0.5), (y_wall + s * c, Z_PLATE + 0.5),
               (y_wall + s * c, Z_PLATE), (y_wall - s * 0.5, Z_PLATE - c - 0.5)]
        if s < 0:
            pts = pts[::-1]
        parts.append(section_yz(pts, P.X_IN0 - 0.5, P.X_IN1 + 0.5))   # into the side walls: no flat end
    body = parts[0] + parts[1]
    h = c + 1.0
    for x in xs:
        r = P.DECK_SEAT_D / 2
        cone = bd.Cone(r + h, r, h, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN))
        body = body - bd.Pos(x, Y_SMA, Z_PLATE - h) * cone
        body = body - bd.Pos(x, Y_SMA, Z_PLATE - 0.01) * bd.Cylinder(
            r, 1.0, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN))
    return body


def passages(xs):
    """Pointed pigtail passages through the partition (45 deg roof: support-free)."""
    out = []
    for x in xs:
        hw, z0, zs = P.DECK_OPEN_HW, P.FLOOR_T, P.DECK_OPEN_ZS
        pts = [(x - hw, z0), (x + hw, z0), (x + hw, zs), (x, zs + hw), (x - hw, zs)]
        out.append(section_xz(pts, YR_W - 1.0, YP1 + 1.0))
    return out


def sma_top_cuts(xs):
    cuts = []
    for x in xs:
        cuts.append(bd.Pos(x, Y_SMA, Z_PLATE - 1) * bd.Cylinder(
            P.SMA_HOLE_D / 2, P.SMA_PANEL_T + 2, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)))
        hexp = bd.extrude(bd.RegularPolygon(P.SMA_HEX_AF / 2 / 0.8660254, 6, major_radius=True),
                          P.SMA_HEX_DEPTH + 1)
        cuts.append(bd.Pos(x, Y_SMA, Z_PLATE - 1) * hexp)
        cuts.append(bd.Pos(x, Y_SMA, -1) * bd.Cylinder(
            P.DECK_FLOOR_HOLE_D / 2, P.FLOOR_T + 2, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)))
    return cuts


def base_top_body(sma_xs):
    all_xs = [P.SMA_X_LORA, P.SMA_X_WIFI]         # passages and corbel seats for both positions
    body = shell_top()
    inner_grow = footprint_prism(0.5, P.FLOOR_T - 0.4, 100.0)
    holders = W(bd.Compound(children=board_holders())).solids()
    adds = [s & inner_grow for s in holders]
    adds += ledges(P.LATCH_FRONT_X, P.LATCH_REAR_X)
    for xc, yface, s in latch_frames():
        adds.append(latch_geometry(xc, yface, s, latch_free_len(s))[1])
    adds.append(corbels(all_xs))
    body = body + adds
    cuts = [W(usb_cut())] + passages(all_xs) + sma_top_cuts(sma_xs)
    px, py = push_hole_xy()
    cuts.append(bd.Pos(px, py, -1) * bd.Cylinder(P.PUSH_HOLE_D / 2, P.FLOOR_T + 2,
                                                 align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)))
    return body - cuts


@model
def base_a_top():
    """Desk variant 2, A: one vertical SMA (LoRa 868 MHz) on the rear deck."""
    return labelled(base_top_body([P.SMA_X_LORA]), "base_a_top", P.COLOR_BASE)


@model
def base_b_top():
    """Desk variant 2, B: two vertical SMA (LoRa 868 MHz + 2.4 GHz) on the rear deck."""
    return labelled(base_top_body([P.SMA_X_LORA, P.SMA_X_WIFI]), "base_b_top", P.COLOR_BASE)


if __name__ == "__main__":
    base_b_top()
    base_a_top()
