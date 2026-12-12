"""Test coupons: slices of the real parts (same geometry, same tolerances), printed before the
full enclosure to verify the fits on your printer and your ASA.  Each takes 10-25 min.

coupon_usb_end    base, X < 8: left wall with the USB-C opening, USB-end X stops, first PCB
                  snap arm.  Test: board end snaps in, USB-C cable plugs fully, no wobble.
coupon_pcb_snap   base, X 25..44: rear snap arm (X 31) and front hook (X 38) across the full
                  depth.  Test: tilt-in under the hook, snap engagement, release by hand.
coupon_lid_latch  base + lid, X 10..30 front strip: one front latch arm and its catch with the
                  rest ledge.  Test: click force, no rattle, opening by pushing the arm.
coupon_buttons    lid, X < 11: both spring tongues with plungers, stops and the LED tube.
                  Test: travel, stop, return; place it on the board to feel FN/RST click.
All in print orientation.
"""
import build123d as bd
from cad import model

import params as P
from enclosure import YF_W, base_b, lid_mono, lid_solid
from print_layout import lid_to_print

BIG = 200.0


def clip(shape, x0, x1, y0=-BIG, y1=BIG):
    return shape & bd.Pos((x0 + x1) / 2, (y0 + y1) / 2, 0) * bd.Box(x1 - x0, y1 - y0, BIG)


def lab(s, name):
    s.label, s.color = name, P.COLOR_BASE
    return s


@model
def coupon_usb_end():
    return lab(clip(base_b().shape, -20, 8.0), "coupon_usb_end")


@model
def coupon_pcb_snap():
    return lab(clip(base_b().shape, 25.0, 44.0), "coupon_pcb_snap")


@model
def coupon_lid_latch():
    y1 = YF_W + 9.0
    b = lab(clip(base_b().shape, 10.0, 30.0, -BIG, y1), "coupon_latch_base")
    lid_part = clip(lid_solid(), 10.0, 30.0, -BIG, y1 - 1.5)   # no engraving: no slivers at the cut
    lid_part = lab(bd.Pos(0, -35, 0) * lid_to_print(lid_part), "coupon_latch_lid")
    return bd.Compound(children=[b, lid_part], label="coupon_lid_latch")


@model
def coupon_buttons():
    return lab(lid_to_print(clip(lid_mono().shape, -20, 11.0)), "coupon_buttons")


if __name__ == "__main__":
    coupon_usb_end()
    coupon_pcb_snap()
    coupon_lid_latch()
    coupon_buttons()
