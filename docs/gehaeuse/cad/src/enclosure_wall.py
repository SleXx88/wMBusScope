"""Wall variant 3: the enclosure without the reading tilt, for wall mounting.

The box is built from the same code as the desk enclosure (enclosure.py) with the frame tilt set
to 0: identical board mounts, lid latches, button tongues, LED window, USB-C opening and SMA
bosses in the rear wall.  On the wall the board +Y points up: the rear wall with the SMA jacks
is the top face, hinged antennas, set straight, point up, the lid looks straight into the room and the
USB-C socket is on the left side.

Wall mounting:
  * two keyholes in the floor, 40 mm apart: set the screws with the template, push the box onto
    the heads and slide it down 8 mm; lift it 8 mm to take it off again,
  * wall_template: drilling template and screw-depth gauge in one (printed flat).  Hold it
    level, mark through the slot ends, drill, set the screws through the slots until the heads
    touch the template, pull the template off upwards.

Differences to the desk box: the lid's latch arms stand square to the plate, and without the
tilt the rear latches sit level with the SMA bosses, so the bosses are smaller (WALL_SMA_BOSS_D)
and the rear latches closer together (WALL_LATCH_REAR_X).  The lid is not interchangeable.

Check: cad model dfm <base_b_wall id> --process printing --technology fdm --material abs --layer-height 0.2
"""
import build123d as bd
from cad import model

import params as P
from enclosure import Frame, base_body, box, footprint, labelled, lid_mono_solid, lid_two_color

WALLF = Frame(P.WALL_TILT_DEG, latch_rear_x=P.WALL_LATCH_REAR_X, sma_boss_d=P.WALL_SMA_BOSS_D)
XC = (P.X_IN0 + P.X_IN1) / 2
CMIN = (bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN)


def keyhole_cuts():
    cuts = []
    for x in P.KEY_X:
        cyl = lambda y, d: bd.Pos(x, y, -1) * bd.Cylinder(d / 2, P.FLOOR_T + 2, align=CMIN)
        cuts += [cyl(P.KEY_Y_ENTRY, P.KEY_HEAD_D), cyl(P.KEY_Y_REST, P.KEY_SLOT_W),
                 box(x - P.KEY_SLOT_W / 2, x + P.KEY_SLOT_W / 2, P.KEY_Y_ENTRY, P.KEY_Y_REST, -1, P.FLOOR_T + 1)]
    return cuts


def base_wall(sma_xs):
    return base_body(sma_xs, WALLF) - keyhole_cuts()


@model
def base_a_wall():
    """Wall variant A: one SMA (LoRa 868 MHz) on the top face."""
    return labelled(base_wall([P.SMA_X_LORA]), "base_a_wall", P.COLOR_BASE)


@model
def base_b_wall():
    """Wall variant B: two SMA (LoRa + 2.4 GHz) on the top face."""
    return labelled(base_wall([P.SMA_X_LORA, P.SMA_X_WIFI]), "base_b_wall", P.COLOR_BASE)


@model
def lid_wall():
    """Two-colour lid of the wall variant (latch arms square to the plate)."""
    return lid_two_color(WALLF)


@model
def lid_wall_mono():
    return lid_mono_solid(WALLF)


@model
def wall_template():
    """Drilling template + screw-depth gauge: the box outline, WALL_GAUGE_T thick, with a slot
    from the bottom edge up to each screw position (slot end = drill mark) and a V-notch on the
    top edge at the box centre.  It hangs on the screws by its slot ends while they are set."""
    t = P.WALL_GAUGE_T
    plate = bd.extrude(footprint(P.WALL, WALLF), t)
    y_bot = WALLF.yf - P.WALL - 1
    cuts = []
    for x in P.KEY_X:
        cuts.append(bd.Pos(x, P.KEY_Y_REST, -1) * bd.Cylinder(P.KEY_SLOT_W / 2, t + 2, align=CMIN))
        cuts.append(box(x - P.KEY_SLOT_W / 2, x + P.KEY_SLOT_W / 2, y_bot, P.KEY_Y_REST, -1, t + 1))
        # entry-flare at the open end: the slot finds the shank easily
        cuts.append(bd.Pos(x, y_bot + 1, -1) * bd.extrude(
            bd.RegularPolygon(P.KEY_SLOT_W * 0.85, 4), t + 2))
    y_top = WALLF.yr + P.WALL
    cuts.append(bd.Pos(XC, y_top, -1) * bd.extrude(bd.RegularPolygon(2.0, 4), t + 2))  # 'up' / centre mark
    plate = plate - cuts
    plate = plate.chamfer(0.4, None, plate.faces().sort_by(bd.Axis.Z)[-1].outer_wire().edges())
    return labelled(plate, "wall_template", "#d9a521")


if __name__ == "__main__":
    base_a_wall()
    base_b_wall()
    lid_wall()
    lid_wall_mono()
    wall_template()
