"""Pack the ZIP for the wMBusScope repository -> release/gehaeuse-github.zip
and the MakerWorld upload package -> release/gehaeuse-makerworld.zip

Layout inside: EINBAU.md (notes for the maintainer) and docs/gehaeuse/ (copy into the repo root).
Left out on purpose: Heltec's board model and every STEP that contains it, data sheets, backups.

Run: uv run --no-project tools/make_release.py
"""
import re
import shutil
import sys
import zipfile
from pathlib import Path
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parent.parent
REL = ROOT / "release"
STAGE = REL / "stage"
G = STAGE / "docs" / "gehaeuse"
ZIP = REL / "gehaeuse-github.zip"
# project file name -> name in the packages (V1 desk / rear, V2 desk / top, V3 wall; A / B = 1 / 2 antennas)
NAMES = {
    "makerworld_separate_plates": "alle-versionen",
    "print_project_A": "V1A-komplett", "print_project_B": "V1B-komplett",
    "print_project_A_top": "V2A-komplett", "print_project_B_top": "V2B-komplett",
    "print_project_A_wall": "V3A-komplett", "print_project_B_wall": "V3B-komplett",
    "base_a_1sma": "V1A-unterteil", "base_b_2sma": "V1B-unterteil",
    "base_a_top_1sma": "V2A-unterteil", "base_b_top_2sma": "V2B-unterteil",
    "base_a_wall_1sma": "V3A-unterteil", "base_b_wall_2sma": "V3B-unterteil",
    "lid_mono": "V1-V2-deckel", "lid_wall_mono": "V3-deckel",
    "lid_base_color": "V1-V2-deckel-creme", "lid_wall_base_color": "V3-deckel-creme",
    "lid_accent_color": "V1-V2-deckel-schwarz", "lid_wall_accent_color": "V3-deckel-schwarz",
    "lid_2color": "V1-V2-deckel-zweifarbig", "lid_wall_2color": "V3-deckel-zweifarbig",
    "wall_template": "V3-bohrlehre", "heltec_v4_simple_reference": "platine-vereinfacht",
    "coupon_usb_end": "test-usb", "coupon_pcb_snap": "test-platine",
    "coupon_lid_latch": "test-deckel", "coupon_buttons": "test-tasten",
    "case-overview": "uebersicht", "case-sma-jacks": "antennenbuchsen",
    "case-v1-desk-front": "V1-vorne", "case-v1-desk-rear": "V1-hinten",
    "case-v2-desk-top-antenna": "V2-vorne", "case-v2-closeup": "V2-nah",
    "case-v3-wall": "V3-wand", "case-v3-closeup": "V3-nah",
}
SKIP_3MF = {"makerworld_complete_plates"}


def new(f):
    """Package name; a 3MF that holds only the lid needs no "zweifarbig"."""
    name = NAMES[f.stem]
    return (name.replace("-zweifarbig", "") if f.suffix == ".3mf" else name) + f.suffix


def put(src, dst):
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, dst)


def main():
    if STAGE.exists():
        shutil.rmtree(STAGE)
    put(ROOT / "repo_docs" / "EINBAU.md", STAGE / "EINBAU.md")
    put(ROOT / "repo_docs" / "README.md", G / "README.md")
    put(ROOT / "repo_docs" / "CAD_README.md", G / "cad" / "README.md")
    for f in (ROOT / "renders" / "web").glob("*.jpg"):
        put(f, G / "bilder" / new(f))
    for f in (ROOT / "3MF").glob("*.3mf"):
        if f.stem not in SKIP_3MF:
            put(f, G / "3mf" / new(f))
    for f in (ROOT / "STL").glob("*.stl"):
        put(f, G / "stl" / new(f))
    for f in (ROOT / "STL" / "coupons").glob("*.stl"):
        put(f, G / "stl" / "teststuecke" / new(f))
    for f in (ROOT / "STEP").glob("*.step"):
        if not f.name.startswith("assembly_"):            # assemblies contain Heltec's model
            put(f, G / "step" / new(f))
    for name in ("VALIDATION.md", "SOURCES.md"):
        put(ROOT / name, G / "cad" / name)
    for d in ("src", "checks", "tools"):
        for f in (ROOT / d).glob("*.py"):
            put(f, G / "cad" / d / f.name)
    for name in ("wmbusscope.svg", "wmbusscope-text.svg"):
        put(ROOT / "assets/logo/original" / name, G / "cad/assets/logo/original" / name)
    for f in (ROOT / "assets/logo/print").iterdir():
        if f.suffix in (".svg", ".json", ".txt"):
            put(f, G / "cad/assets/logo/print" / f.name)

    bad = []
    files = sorted(f for f in STAGE.rglob("*") if f.is_file())
    for md in G.rglob("*.md"):                            # every relative link must resolve
        for link in re.findall(r"\]\(([^)#]+)(?:#[^)]*)?\)", md.read_text(encoding="utf-8")):
            if "://" not in link and not (md.parent / unquote(link)).exists() \
                    and (md.parent / link).resolve() != (STAGE / "docs" / "README.md").resolve():
                bad.append(f"{md.relative_to(STAGE)}: {link}")
    for f in files:                                       # no private paths or names
        blobs = [f.read_bytes()]
        if f.suffix == ".3mf":
            z = zipfile.ZipFile(f)
            blobs = [z.read(n) for n in z.namelist()]
        if any(re.search(rb"[A-Z]:[\\/]Users|[A-Z]:[\\/]VSCode", b) for b in blobs):
            bad.append(f"private path in {f.relative_to(STAGE)}")
    if bad:
        sys.exit("NOT PACKED\n" + "\n".join(bad))
    with zipfile.ZipFile(ZIP, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for f in files:
            z.write(f, f.relative_to(STAGE).as_posix())
    assert zipfile.ZipFile(ZIP).testzip() is None
    raw = {}
    for f in files:
        k = "/".join(f.relative_to(STAGE).parts[:3]) if f.is_relative_to(G) and len(f.relative_to(G).parts) > 1 else f.name
        n, s = raw.get(k, (0, 0))
        raw[k] = (n + 1, s + f.stat().st_size)
    for k, (n, s) in raw.items():
        print(f"{k:28s} {n:3d} files {s / 1e6:7.2f} MB")
    print(f"{ZIP.relative_to(ROOT)}: {len(files)} files, {ZIP.stat().st_size / 1e6:.1f} MB")


def makerworld():
    out = REL / "gehaeuse-makerworld.zip"
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        z.write(ROOT / "repo_docs" / "MAKERWORLD.md", "ANLEITUNG.md")
        for k, name in (("separate", "empfohlen"), ("complete", "komplett")):
            z.write(ROOT / "3MF" / f"makerworld_{k}_plates.3mf", f"makerworld-{name}.3mf")
        for f in sorted((ROOT / "renders" / "web").glob("*.jpg")):
            z.write(f, f"bilder/{new(f)}")
    assert zipfile.ZipFile(out).testzip() is None
    print(f"{out.relative_to(ROOT)}: {out.stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
    makerworld()
