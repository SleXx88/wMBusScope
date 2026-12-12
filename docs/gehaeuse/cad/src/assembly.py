"""Assembled enclosure with the Heltec V4, SMA jacks and a USB-C plug, plus an exploded view.

The board is Heltec's own V4.3.1 STEP (header pins removed: the headers ship loose and are not
soldered for this enclosure) with the display bracket, OLED and FPC antenna added.
"""
import build123d as bd
from cad import model
from cad.build123d import leaves

import params as P
from enclosure import DESK, base_a, base_b, lid
from heltec_board import heltec_v4_full, usbc_plug
from rf_parts import antennas_on, sma_jack


def board_world(f=DESK):
    """Vendor board without the loose 2.54 mm headers (the only parts reaching below
    -5.2 mm; the deepest soldered part, the GNSS connector, ends at -5.16 mm)."""
    tree = heltec_v4_full().shape
    keep = [p for p in leaves(tree) if p.bounding_box().min.Z > -5.5]
    return f.W(bd.Compound(children=keep, label="heltec_v4"))


def jack_place(f=DESK):
    """x -> location of the jack frame (axis +Y, origin on the inner panel face) in the rear wall."""
    return lambda x: bd.Pos(x, f.yr + P.WALL - P.SMA_PANEL_T, P.SMA_Z)


def smas(xs, f=DESK):
    out = []
    for x in xs:
        for part in sma_jack():
            p = jack_place(f)(x) * part
            p.label, p.color = part.label, part.color
            out.append(p)
    return out


def build(base_model, sma_xs, explode=0.0, plug=True):
    base = base_model().shape
    lid_c = lid().shape
    lid_c = bd.Pos(0, 0, explode) * lid_c
    lid_c.label = "lid"
    board = board_world()
    board = bd.Pos(0, 0, explode * 0.45) * board
    board.label = "heltec_v4"
    parts = [base, lid_c, board, bd.Compound(children=smas(sma_xs), label="sma")]
    ant = bd.Pos(0, explode * 1.2, 0) * antennas_on(sma_xs, jack_place(), bend=90)     # folded up
    ant.label = "antennas"
    parts.append(ant)
    if plug:
        pl = DESK.W(usbc_plug())
        pl = bd.Pos(-explode * 0.6, 0, 0) * pl
        pl.label, pl.color = "usb_plug", "#303030"
        parts.append(pl)
    return bd.Compound(children=parts, label="assembly")


@model
def assembly_b():
    return build(base_b, [P.SMA_X_LORA, P.SMA_X_WIFI])


@model
def assembly_a():
    return build(base_a, [P.SMA_X_LORA])


@model
def assembly_b_exploded():
    return build(base_b, [P.SMA_X_LORA, P.SMA_X_WIFI], explode=30.0)


if __name__ == "__main__":
    assembly_b()
    assembly_a()
    assembly_b_exploded()
