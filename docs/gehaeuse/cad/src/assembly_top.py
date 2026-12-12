"""Desk variant 2 assembled: base with the antenna deck, the unchanged lid, the Heltec V4,
vertical SMA jacks on the deck and a USB-C plug."""
import build123d as bd
from cad import model

import params as P
from assembly import board_world
from enclosure import W, lid
from enclosure_top import Y_SMA, Z_PLATE, base_a_top, base_b_top
from heltec_board import usbc_plug
from rf_parts import antennas_on, sma_jack


def jack_place(x):
    return bd.Pos(x, Y_SMA, Z_PLATE) * bd.Rot(90, 0, 0)            # jack axis +Y -> +Z (up)


def smas_top(xs, with_nut=True):
    out = []
    for x in xs:
        for part in sma_jack(with_nut):
            p = jack_place(x) * part
            p.label, p.color = part.label, part.color
            out.append(p)
    return out


def build(base_model, sma_xs, explode=0.0):
    base = base_model().shape
    lid_c = bd.Pos(0, 0, explode) * lid().shape
    lid_c.label = "lid"
    board = bd.Pos(0, 0, explode * 0.45) * board_world()
    board.label = "heltec_v4"
    plug = W(usbc_plug())
    plug.label, plug.color = "usb_plug", "#303030"
    smas = bd.Compound(children=smas_top(sma_xs), label="sma")
    smas = bd.Pos(0, 0, explode * 1.4) * smas
    smas.label = "sma"
    ant = bd.Pos(0, 0, explode * 2.2) * antennas_on(sma_xs, jack_place)      # straight up
    ant.label = "antennas"
    return bd.Compound(children=[base, lid_c, board, smas, plug, ant], label="assembly")


@model
def assembly_b_top():
    return build(base_b_top, [P.SMA_X_LORA, P.SMA_X_WIFI])


@model
def assembly_a_top():
    return build(base_a_top, [P.SMA_X_LORA])


if __name__ == "__main__":
    assembly_b_top()
    assembly_a_top()
