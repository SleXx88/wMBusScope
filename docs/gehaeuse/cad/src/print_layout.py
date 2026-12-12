"""Parts in their print orientation (Z up, standing on the bed at Z = 0).

base : as built - it stands on its bottom.
lid  : turned over, the visible top face on the bed (flat, flush inlays in the first 3 layers,
       best surface; the snap arms, plungers and stop ledges point up).
"""
import build123d as bd
from cad import model

import params as P
from enclosure import DESK, base_a, base_b, lid, lid_mono


def lid_to_print(shape, f=DESK):
    """World -> print: undo the tilt (top plane horizontal), flip, set on the bed."""
    s = bd.Rot(-f.tilt_deg, 0, 0) * (bd.Pos(0, 0, -f.lift) * shape)   # back to the board frame
    s = bd.Rot(180, 0, 0) * s                                          # top face down
    s = bd.Pos(0, 0, P.TOP_Z) * s                                      # board z = TOP_Z -> bed
    return s


def placed(shape, label, color):
    shape.label, shape.color = label, color
    return shape


@model
def lid_print():
    tree = lid().shape
    kids = [placed(lid_to_print(c), c.label, c.color) for c in tree.children]
    return bd.Compound(children=kids, label="lid_print")


@model
def lid_mono_print():
    return placed(lid_to_print(lid_mono().shape), "lid_mono", P.COLOR_LID)


@model
def base_a_print():
    return placed(base_a().shape, "base_a", P.COLOR_BASE)


@model
def base_b_print():
    return placed(base_b().shape, "base_b", P.COLOR_BASE)


# wall variant 3 (enclosure_wall.py): base as built, lid flipped like the desk lid
def _wall():
    import enclosure_wall as EW
    return EW


@model
def lid_wall_print():
    EW = _wall()
    tree = EW.lid_wall().shape
    kids = [placed(lid_to_print(c, EW.WALLF), c.label, c.color) for c in tree.children]
    return bd.Compound(children=kids, label="lid_wall_print")


@model
def lid_wall_mono_print():
    EW = _wall()
    return placed(lid_to_print(EW.lid_wall_mono().shape, EW.WALLF), "lid_wall_mono", P.COLOR_LID)


if __name__ == "__main__":
    lid_print()
    lid_mono_print()
    base_a_print()
    base_b_print()
    lid_wall_print()
    lid_wall_mono_print()
