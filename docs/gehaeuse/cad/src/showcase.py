"""All desk variants side by side, for viewing only (not exported).

Front row:  variant 1 (antenna 90 deg at the rear wall)  - A (LoRa only), B (LoRa + Wi-Fi)
Middle row: variant 2 (antennas on top, raised deck)     - A, B
Front-most:  variant 3 (wall, no tilt, keyholes)            - A, B, stood up as on the wall
"""
import build123d as bd
from cad import model

from assembly import assembly_a, assembly_b
from assembly_top import assembly_a_top, assembly_b_top
from assembly_wall import assembly_a_wall, assembly_b_wall

DX, DY = 95.0, 100.0


@model
def all_variants():
    grid = [
        (assembly_a, "v1_A_lora_90deg", 0, 0),
        (assembly_b, "v1_B_lora_wifi_90deg", 1, 0),
        (assembly_a_top, "v2_A_lora_top", 0, 1),
        (assembly_b_top, "v2_B_lora_wifi_top", 1, 1),
        (assembly_a_wall, "v3_A_lora_wall", 0, -1),
        (assembly_b_wall, "v3_B_lora_wifi_wall", 1, -1),
    ]
    out = []
    for m, label, ix, iy in grid:
        shape = m().shape
        if label.startswith("v3"):
            shape = bd.Rot(90, 0, 0) * shape        # as on the wall: lid to the front, antennas up
        c = bd.Pos(ix * DX, iy * DY, 0) * shape
        c.label = label
        out.append(c)
    return bd.Compound(children=out, label="all_variants")


if __name__ == "__main__":
    all_variants()
