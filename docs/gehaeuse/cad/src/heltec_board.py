"""Heltec WiFi LoRa 32 V4 reference models, in the board frame (see params.py).

heltec_v4_simple : simplified, dimensionally faithful board (PCB outline, display bracket, OLED,
                   USB-C, buttons, LEDs, IPEX, bottom-side envelope) - every number from params.
heltec_v4_full   : Heltec's own V4.3.1 STEP (all components, exact) plus the display bracket,
                   OLED glass and 2.4 GHz FPC antenna, which the vendor STEP does not contain.
                   Used for every collision check.
sma_jack / usbc_plug : counterpart parts for the clearance checks.
"""
from pathlib import Path

import build123d as bd
from cad import model, xbf

import params as P

HERE = Path(__file__).resolve().parent
VENDOR_XBF = HERE / ".." / "vendor" / "HTIT-WB32LAF_V4.3.1.xbf"


def pcb_outline_pts():
    """PCB outline, counter-clockwise, from the vendor STEP top face."""
    x0, x1, xs = P.PCB_X0, P.PCB_X1, P.PCB_XSTEP
    h, hn, ht, c = P.PCB_HALF_W, P.PCB_NOSE_HALF_W, P.PCB_TIP_HALF_W, P.PCB_USB_CHAMFER
    return [
        (x0, -(h - c)), (x0 + c, -h), (xs, -h), (xs, -hn), (x1, -ht), (x1, ht), (xs, hn),
        (xs, h), (x0 + c, h), (x0, h - c), (x0, 5.271), (0.0, 4.0), (0.0, -4.0), (x0, -5.271),
    ]


def box(x0, x1, y0, y1, z0, z1):
    return bd.Pos((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2) * bd.Box(x1 - x0, y1 - y0, z1 - z0)


def bracket_and_oled():
    """Heltec's plastic display bracket with its window, the OLED glass, and the FPC antenna."""
    b = box(P.BRACKET_X0, P.BRACKET_X1, -P.BRACKET_HALF_W, P.BRACKET_HALF_W, 0.0, P.BRACKET_H)
    win = box(P.WINDOW_CX - P.WINDOW_L / 2, P.WINDOW_CX + P.WINDOW_L / 2,
              P.WINDOW_CY - P.WINDOW_W / 2, P.WINDOW_CY + P.WINDOW_W / 2,
              P.BRACKET_H - P.GLASS_DEPTH, P.BRACKET_H + 1)
    bracket = b - win
    bracket.label, bracket.color = "display_bracket", "#e8e8e6"
    glass = box(P.WINDOW_CX - P.WINDOW_L / 2 - 0.5, P.WINDOW_CX + P.WINDOW_L / 2 + 0.5,
                P.WINDOW_CY - P.WINDOW_W / 2 - 0.5, P.WINDOW_CY + P.WINDOW_W / 2 + 0.5,
                P.BRACKET_H - P.GLASS_DEPTH - 0.7, P.BRACKET_H - P.GLASS_DEPTH)
    glass.label, glass.color = "oled", "#101418"
    # 2.4 GHz FPC antenna: 0.2 mm film on the USB-end wall and the +Y wall of the bracket
    fpc = (box(P.BRACKET_X0 - 0.2, P.BRACKET_X0, -6, P.BRACKET_HALF_W, 1.0, 4.5)
           + box(P.BRACKET_X0, 30.0, P.BRACKET_HALF_W, P.BRACKET_HALF_W + 0.2, 1.0, 4.5))
    fpc.label, fpc.color = "fpc_antenna_2g4", "#c8862a"
    return [bracket, glass, fpc]


@model
def heltec_v4_simple():
    pcb = bd.extrude(bd.Polygon(*pcb_outline_pts(), align=None), P.PCB_T, dir=(0, 0, -1))
    pcb.label, pcb.color = "pcb", "#1a1a1a"
    usb = box(P.USB_X0, P.USB_X1, -P.USB_HALF_W, P.USB_HALF_W, P.USB_Z0, P.USB_Z1)
    usb.label, usb.color = "usb_c", "#c0c0c0"
    parts = [pcb, usb]
    for name, s in (("button_prg", 1), ("button_rst", -1)):
        hx, hy = P.BTN_HALF
        b = box(P.BTN_X - hx, P.BTN_X + hx, s * P.BTN_Y - hy, s * P.BTN_Y + hy, 0, P.BTN_TOP - 0.6)
        b += bd.Pos(P.BTN_X, s * P.BTN_Y, P.BTN_TOP - 0.6) * bd.Cylinder(0.8, 0.6, align=(bd.Align.CENTER, bd.Align.CENTER, bd.Align.MIN))
        b.label, b.color = name, "#e0e0e0"
        parts.append(b)
    for name, (x, y), col in (("led_status", P.LED_STATUS, "#ffffff"), ("led_charge", P.LED_CHARGE, "#ff8a00")):
        led = box(x - 0.6, x + 0.6, y - 0.4, y + 0.4, 0, P.LED_TOP)
        led.label, led.color = name, col
        parts.append(led)
    x0, x1, y0, y1, zt = P.LORA_IPEX
    lora = box(x0, x1, y0, y1, 0, zt)
    lora.label, lora.color = "ipex_lora", "#d4af37"
    x0, x1, y0, y1, zb = P.WIFI_IPEX
    wifi = box(x0, x1, y0, y1, zb, -P.PCB_T)
    wifi.label, wifi.color = "ipex_wifi", "#d4af37"
    under = box(-0.3, 46.0, -P.BOTTOM_KEEP_HALF_W, P.BOTTOM_KEEP_HALF_W,
                -P.PCB_T - P.BOTTOM_DEPTH, -P.PCB_T)
    under.label, under.color = "bottom_envelope", "#555a60"
    parts += [lora, wifi, under] + bracket_and_oled()
    return bd.Compound(children=parts, label="heltec_v4_simple")


@model
def heltec_v4_full():
    vendor = xbf.read(VENDOR_XBF)
    vendor.label = "heltec_v4_3_1_vendor"
    return bd.Compound(children=[vendor] + bracket_and_oled(), label="heltec_v4_full")


def usbc_plug(overmold_w=12.4, overmold_h=5.6):
    """USB-C plug fully inserted, in the board frame: metal shell into the receptacle, overmould
    in front of the receptacle face.  Overmould 12.4 x 5.6 [ASM]: since the
    first test print the opening ends just below the PCB, so overmoulds up to ~6.0 mm thick fit."""
    shell = box(P.USB_X0, P.USB_X0 + 6.6, -4.15, 4.15, P.USB_ZC - 1.25, P.USB_ZC + 1.25)
    om = box(P.USB_X0 - 22.0, P.USB_X0 - 0.05, -overmold_w / 2, overmold_w / 2,
             P.USB_ZC - overmold_h / 2, P.USB_ZC + overmold_h / 2)
    om = om.fillet(1.5, om.edges().filter_by(bd.Axis.X))
    om.label, om.color = "usb_plug_overmold", "#303030"
    return om


if __name__ == "__main__":
    heltec_v4_simple()
    heltec_v4_full()
