"""Pack the ZIP for the wMBusScope repository -> release/wmbusscope-gehaeuse-heltec-v4.zip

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
ZIP = REL / "wmbusscope-gehaeuse-heltec-v4.zip"
TMF = {"print_project_A": "gehaeuse_V1_A", "print_project_B": "gehaeuse_V1_B",
       "print_project_A_top": "gehaeuse_V2_A", "print_project_B_top": "gehaeuse_V2_B",
       "print_project_A_wall": "gehaeuse_V3_A", "print_project_B_wall": "gehaeuse_V3_B",
       "lid_2color": "deckel_V1_V2", "lid_wall_2color": "deckel_V3"}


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
        put(f, G / "bilder" / f.name)
    for a, b in TMF.items():
        put(ROOT / "3MF" / f"{a}.3mf", G / "3mf" / f"{b}.3mf")
    for f in (ROOT / "STL").glob("*.stl"):
        put(f, G / "stl" / f.name)
    for f in (ROOT / "STL" / "coupons").glob("*.stl"):
        put(f, G / "stl" / "teststuecke" / f.name)
    for f in (ROOT / "STEP").glob("*.step"):
        if not f.name.startswith("assembly_"):            # assemblies contain Heltec's model
            put(f, G / "step" / f.name)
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


if __name__ == "__main__":
    main()
