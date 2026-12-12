"""Writes every deliverable file.  Run:  cad run src/exports.py  then  uv run tools/make_3mf.py

STL  (print orientation, mm):  base_a_1sma, base_b_2sma, lid_mono, lid_base_color, lid_accent_color
Wall variant 3: base_*_wall, lid_wall_*, wall_template (STL + STEP), assembly_*_wall (STEP).
STEP (assembly frame, mm):     base_a_1sma, base_b_2sma, lid_2color, lid_mono, assembly_b,
                                heltec_v4_simple (reference board)
"""
from pathlib import Path

import build123d as bd
from cad import model

from assembly import assembly_a, assembly_b
from enclosure import base_a, base_b, lid, lid_mono
from heltec_board import heltec_v4_simple
from print_layout import base_a_print, base_b_print, lid_mono_print, lid_print

ROOT = Path(__file__).resolve().parent.parent
TOL = dict(tolerance=0.01, angle=5)


class model_io:
    """model(...).export(path, **mesh) on the handle a model call returns."""
    @staticmethod
    def export(m, path, **kw):
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        m().export(str(path), **kw)
        print("wrote", Path(path).relative_to(ROOT))


@model
def lid_base_color_print():
    return [c for c in lid_print().shape.children if c.label == "lid_base_color"][0]


def _child(m, label):
    return [c for c in m().shape.children if c.label == label][0]


@model
def lid_wall_base_color_print():
    from print_layout import lid_wall_print
    return _child(lid_wall_print, "lid_base_color")


@model
def lid_wall_accent_color_print():
    from print_layout import lid_wall_print
    return _child(lid_wall_print, "lid_accent_color")


@model
def lid_accent_color_print():
    return [c for c in lid_print().shape.children if c.label == "lid_accent_color"][0]


if __name__ == "__main__":
    s, st = ROOT / "STL", ROOT / "STEP"
    model_io.export(base_a_print, s / "base_a_1sma.stl", **TOL)
    model_io.export(base_b_print, s / "base_b_2sma.stl", **TOL)
    model_io.export(lid_mono_print, s / "lid_mono.stl", **TOL)
    model_io.export(lid_base_color_print, s / "lid_base_color.stl", **TOL)
    model_io.export(lid_accent_color_print, s / "lid_accent_color.stl", **TOL)
    model_io.export(base_a_print, st / "base_a_1sma.step")  # single parts: print orientation
    model_io.export(base_b_print, st / "base_b_2sma.step")
    model_io.export(lid_print, st / "lid_2color.step")
    model_io.export(lid_mono_print, st / "lid_mono.step")
    model_io.export(assembly_b, st / "assembly_b.step")
    model_io.export(assembly_a, st / "assembly_a.step")
    model_io.export(heltec_v4_simple, st / "heltec_v4_simple_reference.step")
    # desk variant 2: antennas vertical on the rear deck (base stands as built = print orientation)
    from assembly_top import assembly_a_top, assembly_b_top
    from enclosure_top import base_a_top, base_b_top
    model_io.export(base_a_top, s / "base_a_top_1sma.stl", **TOL)
    model_io.export(base_b_top, s / "base_b_top_2sma.stl", **TOL)
    model_io.export(base_a_top, st / "base_a_top_1sma.step")
    model_io.export(base_b_top, st / "base_b_top_2sma.step")
    model_io.export(assembly_b_top, st / "assembly_b_top.step")
    model_io.export(assembly_a_top, st / "assembly_a_top.step")
    # wall variant 3: no tilt, keyholes, antennas on the top face (base stands as built)
    from assembly_wall import assembly_a_wall, assembly_b_wall
    from enclosure_wall import base_a_wall, base_b_wall, wall_template
    from print_layout import lid_wall_mono_print, lid_wall_print
    model_io.export(base_a_wall, s / "base_a_wall_1sma.stl", **TOL)
    model_io.export(base_b_wall, s / "base_b_wall_2sma.stl", **TOL)
    model_io.export(lid_wall_mono_print, s / "lid_wall_mono.stl", **TOL)
    model_io.export(lid_wall_base_color_print, s / "lid_wall_base_color.stl", **TOL)
    model_io.export(lid_wall_accent_color_print, s / "lid_wall_accent_color.stl", **TOL)
    model_io.export(wall_template, s / "wall_template.stl", **TOL)
    model_io.export(base_a_wall, st / "base_a_wall_1sma.step")
    model_io.export(base_b_wall, st / "base_b_wall_2sma.step")
    model_io.export(lid_wall_print, st / "lid_wall_2color.step")
    model_io.export(lid_wall_mono_print, st / "lid_wall_mono.step")
    model_io.export(wall_template, st / "wall_template.step")
    model_io.export(assembly_b_wall, st / "assembly_b_wall.step")
    model_io.export(assembly_a_wall, st / "assembly_a_wall.step")
    from coupons import coupon_buttons, coupon_lid_latch, coupon_pcb_snap, coupon_usb_end
    c = ROOT / "STL" / "coupons"
    for m, n in ((coupon_usb_end, "coupon_usb_end"), (coupon_pcb_snap, "coupon_pcb_snap"),
                 (coupon_lid_latch, "coupon_lid_latch"), (coupon_buttons, "coupon_buttons")):
        model_io.export(m, c / f"{n}.stl", **TOL)
