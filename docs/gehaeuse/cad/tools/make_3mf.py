"""Build the 3MF print files with Bambu Studio's own command line, so Bambu Studio opens them
exactly as its own projects (a hand-written core-spec 3MF with components loaded as "0 objects").

  3MF/lid_2color.3mf        object "lid_2color" = parts lid_base_color (filament 1) +
                            lid_accent_color (filament 2), registered as exported
  3MF/print_project_A.3mf   base A + two-colour lid, arranged on one plate
  3MF/print_project_B.3mf   base B + two-colour lid
  3MF/print_project_A_top.3mf / _B_top.3mf   desk variant 2 (antennas on the rear deck)
  3MF/lid_wall_2color.3mf, print_project_A_wall.3mf / _B_wall.3mf   wall variant 3
                            (base + its own two-colour lid + drilling template)

Needs Bambu Studio (tested 2.05.00.66) at the default path.  Profiles: Bambu Lab X1 Carbon
0.4 nozzle, 0.20mm Standard, Bambu ASA, Textured PEI - flattened from the installed system
profiles into tmp/bambu_profiles/ (change PRINTER/PROCESS/FILAMENT for another printer).

Run after src/exports.py:   uv run --no-project tools/make_3mf.py [--slice] [--support-check]
(--slice also slices each file and prints time, support use and filament.)
"""
import json
import re
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STL, OUT = ROOT / "STL", ROOT / "3MF"
WORK = ROOT / "tmp" / "bambu_profiles"
EXE = Path(r"C:\Program Files\Bambu Studio\bambu-studio.exe")
PROFILES = Path(r"C:\Program Files\Bambu Studio\resources\profiles\BBL")
PRINTER = "Bambu Lab X1 Carbon 0.4 nozzle"
PROCESS = "0.20mm Standard @BBL X1C"
FILAMENT = "Bambu ASA @BBL X1C"
BED = "Textured PEI Plate"
# filament 1 = cream-white (lid body), filament 2 = black (lid logo/labels and the whole base)
BASE, ACCENT = "#EFE6D2", "#1B1B1D"
PROCESS_OVERRIDES = {
    "enable_support": "0", "wall_generator": "arachne", "wall_loops": "4",
    "sparse_infill_density": "25%", "sparse_infill_pattern": "gyroid",
    "brim_type": "outer_only", "brim_width": "3", "enable_prime_tower": "1",
    "elefant_foot_compensation": "0.15",
    "flush_volumes_matrix": ["0", "280", "600", "0"], "flush_volumes_vector": ["140"] * 4,
    "flush_multiplier": ["1"], "filament_colour": [BASE, ACCENT],
}


def flatten(extra=None):
    index = {}
    for kind in ("machine", "process", "filament"):
        for f in (PROFILES / kind).rglob("*.json"):
            try:
                d = json.loads(f.read_text(encoding="utf-8"))
            except (ValueError, UnicodeDecodeError):
                continue
            if "name" in d:
                index[(kind, d["name"])] = d

    def flat(kind, name):
        d = dict(index[(kind, name)])
        if d.get("inherits"):
            base = flat(kind, d["inherits"])
            base.update(d)
            d = base
        d.pop("inherits", None)
        return d

    WORK.mkdir(parents=True, exist_ok=True)
    for kind, name, fn in (("machine", PRINTER, "machine.json"), ("process", PROCESS, "process.json"),
                           ("filament", FILAMENT, "filament.json")):
        d = flat(kind, name)
        d["from"] = "system"
        d["curr_bed_type"] = d["default_bed_type"] = BED
        if kind != "machine":
            d["compatible_printers"] = [PRINTER]
            d["compatible_printers_condition"] = ""
        if kind == "process":
            d.update(PROCESS_OVERRIDES)
            d.update(extra or {})
        (WORK / fn).write_text(json.dumps(d, indent=1), encoding="utf-8")


def bambu(*args, inputs):
    f = WORK / "filament.json"
    cmd = [str(EXE), "--curr-bed-type", BED,
           "--load-settings", f"{WORK / 'machine.json'};{WORK / 'process.json'}",
           "--load-filaments", f"{f};{f}", "--outputdir", str(WORK), *args, *map(str, inputs)]
    print("   bambu", *args, *(Path(i).name for i in inputs), flush=True)
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
    except subprocess.TimeoutExpired:
        raise SystemExit(f"bambu-studio timed out (900 s): {' '.join(args)}")
    if r.returncode != 0:
        raise SystemExit(f"bambu-studio failed ({r.returncode}): {' '.join(args)}")


def finish(src: Path, dst: Path):
    """accent part -> filament 2, colours, object name."""
    zin = zipfile.ZipFile(src)
    dst.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as zout:
        for item in zin.infolist():
            data = zin.read(item.filename)
            if item.filename == "Metadata/model_settings.config":
                s = data.decode()
                s = re.sub(r"<part .*?</part>", lambda m: re.sub(
                    r'(<metadata key="extruder" value=")\d+(")', r"\g<1>2\2", m.group(0))
                    if "accent" in m.group(0) else m.group(0), s, flags=re.S)
                # the base (black) prints with filament 2 as a whole object
                s = re.sub(r"<object .*?</object>", lambda m: re.sub(
                    r'(<metadata key="extruder" value=")\d+(")', r"\g<1>2\2", m.group(0))
                    if 'value="base_' in m.group(0) else m.group(0), s, flags=re.S)
                s = s.replace('<metadata key="name" value="Assembly"/>',
                              '<metadata key="name" value="lid_2color"/>')
                data = s.encode()
            elif item.filename == "Metadata/project_settings.config":
                cfg = json.loads(data)
                cfg["filament_colour"] = [BASE, ACCENT]
                data = json.dumps(cfg, indent=4).encode()
            zout.writestr(item, data)
    print("wrote", dst.relative_to(ROOT))


def slice_info(path: Path):
    bambu("--slice", "0", "--export-3mf", "check.3mf", inputs=[path])
    info = zipfile.ZipFile(WORK / "check.3mf").read("Metadata/slice_info.config").decode()
    mins = int(re.search(r'prediction" value="(\d+)', info).group(1)) // 60
    sup = re.search(r'support_used" value="(\w+)', info).group(1)
    fil = re.findall(r'<filament id="(\d)".*?used_g="([\d.]+)"', info)
    print(f"   sliced {path.name}: {mins} min, support {sup}, filament g {fil}")


def support_check():
    """Slice every printable part with automatic support switched ON: shows whether the
    slicer itself finds anything that needs support in the delivered orientation."""
    flatten({"enable_support": "1", "support_type": "normal(auto)", "support_threshold_angle": "30"})
    names = sys.argv[sys.argv.index("--only") + 1].split(",") if "--only" in sys.argv else \
        ["lid_mono.stl", "lid_base_color.stl", "base_a_1sma.stl", "base_b_2sma.stl"]
    for name in names:
        bambu("--slice", "0", "--export-3mf", "check.3mf", inputs=[STL / name])
        info = zipfile.ZipFile(WORK / "check.3mf").read("Metadata/slice_info.config").decode()
        sup = re.search(r'support_used" value="(\w+)', info).group(1)
        g = re.findall(r'used_g="([\d.]+)"', info)
        print(flush=True); print(f"   auto support ON  {name}: support generated: {sup}, filament g {g}")
    flatten()


def main():
    if not EXE.exists():
        raise SystemExit(f"Bambu Studio not found at {EXE}")
    flatten()
    bambu("--assemble", "--export-3mf", "lid_assembled.3mf",
          inputs=[STL / "lid_base_color.stl", STL / "lid_accent_color.stl"])
    finish(WORK / "lid_assembled.3mf", OUT / "lid_2color.3mf")
    for v, stl in (("A", "base_a_1sma.stl"), ("B", "base_b_2sma.stl"),
                   ("A_top", "base_a_top_1sma.stl"), ("B_top", "base_b_top_2sma.stl")):
        bambu("--arrange", "1", "--export-3mf", f"proj_{v}.3mf",
              inputs=[OUT / "lid_2color.3mf", STL / stl])
        finish(WORK / f"proj_{v}.3mf", OUT / f"print_project_{v}.3mf")
    # wall variant 3: own lid (latch arms square to the plate) + the drilling template
    bambu("--assemble", "--export-3mf", "lid_wall_assembled.3mf",
          inputs=[STL / "lid_wall_base_color.stl", STL / "lid_wall_accent_color.stl"])
    finish(WORK / "lid_wall_assembled.3mf", OUT / "lid_wall_2color.3mf")
    for v, stl in (("A_wall", "base_a_wall_1sma.stl"), ("B_wall", "base_b_wall_2sma.stl")):
        bambu("--arrange", "1", "--export-3mf", f"proj_{v}.3mf",
              inputs=[OUT / "lid_wall_2color.3mf", STL / stl, STL / "wall_template.stl"])
        finish(WORK / f"proj_{v}.3mf", OUT / f"print_project_{v}.3mf")
    if "--support-check" in sys.argv:
        support_check()
    if "--slice" in sys.argv:
        for name in ("lid_2color.3mf", "print_project_A.3mf", "print_project_B.3mf"):
            slice_info(OUT / name)


if __name__ == "__main__":
    main()
