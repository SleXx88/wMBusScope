"""Bambu Studio projects with named plates for every version, for MakerWorld:

  3MF/makerworld_separate_plates.3mf   6 base plates (black only) + 2 lid plates (two colours)
  3MF/makerworld_complete_plates.3mf   6 plates, base and lid together (filament change on every
                                       layer the black base and the cream lid share: slow)

Filament 1 is black here and 2 is cream (the other way round than in print_project_*): Bambu
Studio's command line lists filament 1 for a plate that uses only filament 2 (wrong colour).

Run after src/exports.py:   uv run --no-project tools/make_makerworld.py [--slice]
"""
import json
import re
import sys
import zipfile

import make_3mf as m

TITLE = "wMBusScope case for Heltec WiFi LoRa 32 V4"
# plate name, base, lid, wall template
PLATES = [
    ("V1-A Desk, rear antenna (868 MHz)", "base_a_1sma", "lid", False),
    ("V1-B Desk, rear antennas (868 MHz + WiFi)", "base_b_2sma", "lid", False),
    ("V2-A Desk, top antenna (868 MHz)", "base_a_top_1sma", "lid", False),
    ("V2-B Desk, top antennas (868 MHz + WiFi)", "base_b_top_2sma", "lid", False),
    ("V3-A Wall, top antenna (868 MHz)", "base_a_wall_1sma", "lid_wall", True),
    ("V3-B Wall, top antennas (868 MHz + WiFi)", "base_b_wall_2sma", "lid_wall", True),
]


BLACK, CREAM = 1, 2


def part(stl, filament, group):
    return {"path": str(m.STL / f"{stl}.stl"), "count": 1, "filaments": [filament],
            "assemble_index": [group]}


def lid_parts(lid):
    return [part(f"{lid}_base_color", CREAM, 2), part(f"{lid}_accent_color", BLACK, 2)]


def complete():
    for name, base, lid, template in PLATES:
        yield name, [part(base, BLACK, 1), *lid_parts(lid)] + ([part("wall_template", BLACK, 3)] if template else [])


def separate():
    for name, base, _, template in PLATES:
        yield "Base " + name, [part(base, BLACK, 1)] + ([part("wall_template", BLACK, 3)] if template else [])
    yield "Lid for V1 and V2", lid_parts("lid")
    yield "Lid for V3", lid_parts("lid_wall")


def finish(src, dst):
    names = {}
    with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as zout:
        for item in zin.infolist():
            data = zin.read(item.filename)
            if item.filename == "Metadata/model_settings.config":
                def name(mt):                             # "assemble_1" -> name of its first part
                    first = re.search(r'<part .*?key="name" value="(.*?)_1"', mt[0], re.S)[1]
                    label = {"lid_base_color": "lid", "lid_wall_base_color": "lid_wall"}.get(first, first)
                    names[label] = names.get(label, 0) + 1
                    # Bambu Studio ignores the filament of an object's only part: set it on the object
                    fil = re.search(r'key="extruder" value="(\d+)"', mt[0])[1]
                    return re.sub(r'value="assemble_\d+"/>', f'value="{label}"/>\n    '
                                  f'<metadata key="extruder" value="{fil}"/>', mt[0], count=1)
                data = re.sub(r"<object .*?</object>", name, data.decode(), flags=re.S).encode()
            elif item.filename == "Metadata/project_settings.config":
                cfg = json.loads(data)
                cfg["filament_colour"] = [m.ACCENT, m.BASE]
                assert cfg["flush_volumes_matrix"] == ["0", "600", "280", "0"], "flush volumes"
                data = json.dumps(cfg, indent=4).encode()
            elif item.filename == "3D/3dmodel.model":
                data = data.decode().replace('<metadata name="Title"></metadata>',
                                             f'<metadata name="Title">{TITLE}</metadata>').encode()
            zout.writestr(item, data)
    print("wrote", dst.relative_to(m.ROOT), names)


def build(layout, out):
    plates = [{"plate_name": n, "need_arrange": True, "objects": o} for n, o in layout]
    listing = m.WORK / "assemble.json"
    listing.write_text(json.dumps({"plates": plates}), encoding="utf-8")
    m.bambu("--load-assemble-list", str(listing), "--export-3mf", "makerworld.3mf", inputs=[])
    finish(m.WORK / "makerworld.3mf", out)
    if "--slice" not in sys.argv:
        return
    check = f"check_{out.name}"
    m.bambu("--slice", "0", "--export-3mf", check, inputs=[out])
    info = zipfile.ZipFile(m.WORK / check).read("Metadata/slice_info.config").decode()
    sliced = re.findall(r"<plate>.*?</plate>", info, re.S)
    assert len(sliced) == len(plates), f"{len(sliced)} plates sliced"
    for i, (plate, p) in enumerate(zip(plates, sliced), 1):
        want = {str(f) for o in plate["objects"] for f in o["filaments"]}
        got = re.findall(r'<filament id="(\d)"[^>]*color="([^"]+)"', p)
        assert {f for f, _ in got} == want and all(c == {"1": m.ACCENT, "2": m.BASE}[f] for f, c in got), \
            f"{plate['plate_name']}: filament list {got}"
        code = zipfile.ZipFile(m.WORK / check).read(f"Metadata/plate_{i}.gcode").decode()
        changes = max(len(re.findall(r"^M620 S\d+A", code, re.M)) - 1, 0)
        mins = int(re.search(r'prediction" value="(\d+)', p)[1]) // 60
        sup = re.search(r'support_used" value="(\w+)', p)[1]
        grams = re.findall(r'<filament id="(\d)".*?used_g="([\d.]+)"', p)
        objs = re.findall(r'<object [^>]*name="([^"]+)"', p)
        print(f"   {plate['plate_name']}: {mins} min, support {sup}, g {grams}, {changes} changes, {objs}")


def main():
    m.flatten({"flush_volumes_matrix": ["0", "600", "280", "0"],      # black -> cream needs more
               "filament_colour": [m.ACCENT, m.BASE]})
    build(separate(), m.OUT / "makerworld_separate_plates.3mf")
    build(complete(), m.OUT / "makerworld_complete_plates.3mf")


if __name__ == "__main__":
    main()
