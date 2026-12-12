"""Wall variant 3 assembled: base with keyholes, its lid, the Heltec V4, SMA jacks in the top
face and a USB-C plug.  assembly_b_wall_mounted shows it as it hangs: on a wall section with the
two screws, board +Y up."""
import build123d as bd
from cad import model

import params as P
from assembly import board_world, jack_place, smas
from enclosure_wall import WALLF, base_a_wall, base_b_wall, lid_wall
from heltec_board import usbc_plug
from rf_parts import antennas_on

CMIN = (bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)


def screws(at_rest=True):
    """4 mm wood screws as set with the template (box frame: wall at z = 0, box on z > 0)."""
    out = []
    y = P.KEY_Y_REST if at_rest else P.KEY_Y_ENTRY
    for x in P.KEY_X:
        shank = bd.Pos(x, y, -25) * bd.Cylinder(P.SCREW_D / 2, 25 + P.WALL_GAUGE_T, align=CMIN)
        head = bd.Pos(x, y, P.WALL_GAUGE_T) * bd.Cylinder(P.SCREW_HEAD_D / 2, P.SCREW_HEAD_H, align=CMIN)
        s = shank + head
        s.label, s.color = f"screw_{x:.0f}", "#9a9a9a"
        out.append(s)
    return out


def build(base_model, sma_xs, explode=0.0):
    lid_c = bd.Pos(0, 0, explode) * lid_wall().shape
    lid_c.label = "lid"
    board = bd.Pos(0, 0, explode * 0.45) * board_world(WALLF)
    board.label = "heltec_v4"
    plug = WALLF.W(usbc_plug())
    plug.label, plug.color = "usb_plug", "#303030"
    return bd.Compound(children=[base_model().shape, lid_c, board,
                                 bd.Compound(children=smas(sma_xs, WALLF), label="sma"), plug,
                                 antennas_on(sma_xs, jack_place(WALLF))], label="assembly")   # straight = up on the wall


@model
def assembly_b_wall():
    return build(base_b_wall, [P.SMA_X_LORA, P.SMA_X_WIFI])


@model
def assembly_a_wall():
    return build(base_a_wall, [P.SMA_X_LORA])


@model
def assembly_b_wall_mounted():
    """As it hangs: wall in the world XZ plane (y = 0 .. 8 behind it), board +Y = world +Z."""
    asm = assembly_b_wall().shape
    hang = lambda s: bd.Rot(90, 0, 0) * s          # box +Z (lid) -> world -Y, box +Y -> world +Z
    wall = bd.Pos(28.05, 4.0, 0) * bd.Box(110, 8, 110)
    wall.label, wall.color = "wall", "#c8c8c0"
    parts = [hang(c) for c in asm.children]
    for c, o in zip(parts, asm.children):
        c.label = o.label
    return bd.Compound(children=parts + [hang(bd.Compound(children=screws(), label="screws")), wall],
                       label="wall_mounted")


if __name__ == "__main__":
    assembly_b_wall()
    assembly_a_wall()
    assembly_b_wall_mounted()
