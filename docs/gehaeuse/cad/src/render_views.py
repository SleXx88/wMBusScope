"""Section and detail views for the documentation: the real assembly clipped to a box, every part
keeping its label and colour.  Snapshot each with `cad model snapshot <id> renders/x.png`.
"""
import build123d as bd
from cad import model
from cad.build123d import leaves

import params as P
from assembly import assembly_b, smas
from enclosure import W, YF_W, YR_W, base_b, lid
from heltec_board import heltec_v4_simple, usbc_plug

BIG = 400.0


def section_assembly():
    """Assembly with the simplified board (pcb, switches, LEDs, USB, bracket, OLED, FPC):
    the vendor STEP has bodies that do not mesh once cut."""
    board = [W(c) for c in heltec_v4_simple().shape.children]
    for b, c in zip(board, heltec_v4_simple().shape.children):
        b.label, b.color = c.label, c.color
    plug = W(usbc_plug())
    plug.label, plug.color = "usb_plug", "#303030"
    return bd.Compound(children=[base_b().shape, lid().shape, bd.Compound(children=board, label="board"),
                                 bd.Compound(children=smas([P.SMA_X_LORA, P.SMA_X_WIFI]), label="sma"), plug])


def clipped(tree, x0, x1, y0=-BIG, y1=BIG, z0=-BIG, z1=BIG, label="view"):
    tool = bd.Pos((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2) * bd.Box(x1 - x0, y1 - y0, z1 - z0)
    kids = []
    for path, p in leaves(tree, paths=True):
        if not p.solids():
            continue
        try:
            c = p & tool
            ok = c is not None and bool(c.solids()) and c.is_valid
        except Exception:      # a few vendor STEP bodies do not survive the cut
            ok = False
        if not ok:
            continue
        c.label, c.color = path[-1], p.color
        kids.append(c)
    return bd.Compound(children=kids, label=label)


@model
def section_buttons():
    """Cut through both buttons (X = switch axis): tongue, plunger, switch, stop."""
    return clipped(section_assembly(), -10, P.BTN_X, -14, 14, label="section_buttons")


@model
def section_display():
    """Cut through the display centre: lid frame, bracket recess, OLED, PCB, holders."""
    return clipped(section_assembly(), -10, 30.0, label="section_display")


@model
def detail_pcb_snap():
    """Rear PCB snap arm (X = 31) and front hook, cut at the arm centre."""
    return clipped(section_assembly(), 20, P.SNAP_X[1], label="detail_pcb_snap")


@model
def detail_lid_latch():
    """Front lid latch (X = 16), cut at the arm centre, front strip only."""
    return clipped(section_assembly(), 0, P.LATCH_FRONT_X[0], -BIG, YF_W + 10, label="detail_lid_latch")


@model
def two_color_preview():
    """Lid alone, both colour volumes."""
    return lid().shape


@model
def assembled_open():
    """Base with board and SMA jacks, lid removed."""
    tree = assembly_b().shape
    kids = [c for c in tree.children if c.label not in ("lid", "antennas")]
    return bd.Compound(children=kids, label="assembled_open")


if __name__ == "__main__":
    section_buttons()
    section_display()
    detail_pcb_snap()
    detail_lid_latch()
    two_color_preview()
    assembled_open()
