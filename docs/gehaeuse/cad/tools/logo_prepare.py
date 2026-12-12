# /// script
# requires-python = ">=3.11"
# dependencies = ["pymupdf>=1.24", "opencv-python-headless>=4.9", "numpy>=1.26"]
# ///
"""Prepare the wMBusScope logo for a flush two-colour FDM inlay.

Reads the original SVGs in assets/logo/original/ (never modified) and writes:

  assets/logo/print/wmbusscope_icon_print.svg      print-optimised icon (vector, edited source)
  assets/logo/print/wmbusscope_wordmark_print.svg  the original "wMBusScope" lettering only
  assets/logo/print/logo_inlay.json                inlay polygons in millimetres (read by the CAD model)
  assets/logo/print/preview_*.png                  raster previews of what will be printed
  assets/logo/print/logo_report.txt                minimum-feature check at the final print size

Two-colour mapping: purple (#7c3aed) of the original becomes the contrast filament (inlay);
white details and the transparent background become the dark base colour of the lid.  The
white "sticker" halo of the original exists only to separate the logo from arbitrary
backgrounds; on the dark lid it merges with the base and is therefore dropped.

Print optimisation (all values in SVG viewBox units, see ICON_EDITS): the bar chart inside the
magnifier is re-spaced so that no purple web or dark gap falls below the minimum feature size
at the chosen icon size.  Everything else keeps the original geometry.

Run:  uv run tools/logo_prepare.py
"""
from __future__ import annotations

import json
import re
from pathlib import Path

import cv2
import fitz  # pymupdf
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "assets" / "logo" / "original"
OUT = ROOT / "assets" / "logo" / "print"

# ---- print sizes (must match src/params.py LOGO_* values) --------------------------------
ICON_SIZE_MM = 16.0          # icon square edge (viewBox 1070 units)
WORDMARK_HEIGHT_MM = 5.5     # full glyph bounding-box height (ascender to descender) of "wMBusScope" lettering
MIN_FEATURE_MM = 0.42        # design minimum line / gap (0.4 nozzle); separators drawn at 0.48
CHECK_MM = 0.40              # check threshold (features exactly at the design minimum must pass)
PX_PER_MM = 80               # raster resolution for vectorisation (0.0125 mm / px)
SIMPLIFY_MM = 0.012          # polygon simplification tolerance

PURPLE = "#7c3aed"
DIAG: dict[str, list] = {}

# Print edits, in viewBox units.  At 15 mm icon size one unit is 0.014 mm, so the 0.42 mm
# minimum feature is 30 units.  "White" (#fff) in the SVG = dark base colour on the lid.
#
# 1. Magnifier moved down 12 units (centre 706,950 -> 706,962) so a 30-unit separation to the
#    counter window remains; the separations the original drew as 12-unit white halos (0.17 mm,
#    unprintable) are redrawn as 30-unit dark "separators" directly before the lens, the handle
#    and the radio arcs.
# 2. Counter window 116 -> 101 high; digit cells 46x56 -> 44x41 with >= 30-unit purple webs.
# 3. Bar chart: bars 32 wide with 30-unit webs (original 38/20), bottoms at 1014 so the corners
#    keep >= 30 units of purple to the inner lens edge.
# 4. Handle 100 -> 108 wide so the white highlight (40) keeps 34-unit purple edges.
# 5. Dial dot moved from (478,856) to (466,850) to clear the lens separator.
LENS_Y = 962
ICON_EDITS = [
    # counter window and digit cells
    ('<rect x="367" y="632" width="363" height="116" rx="14" fill="#7c3aed"/>',
     '<rect x="367" y="632" width="363" height="101" rx="14" fill="#7c3aed"/>'),
    ('<rect x="405" y="661" width="46" height="56" rx="6"/><rect x="487" y="661" width="46" '
     'height="56" rx="6"/><rect x="568" y="661" width="46" height="56" rx="6"/><rect x="649" '
     'y="661" width="46" height="56" rx="6"/>',
     '<rect x="404" y="662" width="44" height="41" rx="6"/><rect x="485" y="662" width="44" '
     'height="41" rx="6"/><rect x="567" y="662" width="44" height="41" rx="6"/><rect x="648" '
     'y="662" width="44" height="41" rx="6"/>'),
    # dial dot
    ('<circle cx="478" cy="856" r="45" fill="#7c3aed"/>',
     '<circle cx="466" cy="850" r="45" fill="#7c3aed"/>'),
    # lens: separator, outer disc, handle (separator + purple), rings
    ('<circle cx="706" cy="950" r="186" fill="#7c3aed"/><path d="M800 1040L885 1122" '
     'stroke="#7c3aed" stroke-width="100"/>',
     f'<circle cx="706" cy="{LENS_Y}" r="220" fill="#fff"/>'
     f'<path d="M800 {1040+12}L885 {1122+12}" stroke="#fff" stroke-width="176"/>'
     f'<circle cx="706" cy="{LENS_Y}" r="186" fill="#7c3aed"/>'
     f'<path d="M800 {1040+12}L885 {1122+12}" stroke="#7c3aed" stroke-width="108"/>'),
    ('<circle cx="706" cy="950" r="155" fill="#fff"/><path d="M812 1052L885 1122" '
     'stroke="#fff" stroke-width="40"/><circle cx="706" cy="950" r="124" fill="#7c3aed"/>',
     f'<circle cx="706" cy="{LENS_Y}" r="155" fill="#fff"/>'
     f'<path d="M812 {1052+12}L885 {1122+12}" stroke="#fff" stroke-width="40"/>'
     f'<circle cx="706" cy="{LENS_Y}" r="124" fill="#7c3aed"/>'),
    # bar chart
    ('<rect x="624" y="955" width="38" height="55" rx="4"/>',
     '<rect x="628" y="967" width="32" height="47" rx="4"/>'),
    ('<rect x="682" y="920" width="38" height="90" rx="4"/>',
     '<rect x="690" y="932" width="32" height="82" rx="4"/>'),
    ('<rect x="740" y="878" width="39" height="132" rx="4"/>',
     '<rect x="752" y="910" width="32" height="104" rx="4"/>'),
    # radio arcs: dark separator drawn first
    ('<path d="M730 375A80 80 0 0 1 810 455M730 273A182 182 0 0 1 912 455M730 165A290 290 0 0 '
     '1 1020 455" fill="none" stroke="#7c3aed" stroke-width="58"/>',
     '<path d="M730 375A80 80 0 0 1 810 455M730 273A182 182 0 0 1 912 455M730 165A290 290 0 0 '
     '1 1020 455" fill="none" stroke="#fff" stroke-width="126"/>'
     '<path d="M730 375A80 80 0 0 1 810 455M730 273A182 182 0 0 1 912 455M730 165A290 290 0 0 '
     '1 1020 455" fill="none" stroke="#7c3aed" stroke-width="58"/>'),
]


def imwrite(path: Path, img: np.ndarray) -> None:
    """cv2.imwrite cannot write to non-ASCII paths on Windows (the project folder has one)."""
    ok, buf = cv2.imencode(".png", img)
    assert ok
    Path(path).write_bytes(buf.tobytes())


def strip_halo(svg: str) -> str:
    """Remove the first white halo group (<g fill="#fff" stroke="#fff">...</g>)."""
    start = svg.index('<g fill="#fff" stroke="#fff">')
    depth, i = 0, start
    while True:
        o = svg.find("<g", i)
        c = svg.find("</g>", i)
        if o != -1 and o < c:
            depth += 1
            i = o + 2
        else:
            depth -= 1
            i = c + 4
            if depth == 0:
                break
    return svg[:start] + svg[i:]


def icon_print_svg() -> str:
    svg = (SRC / "wmbusscope.svg").read_text(encoding="utf-8")
    svg = strip_halo(svg)
    for old, new in ICON_EDITS:
        assert old in svg, old
        svg = svg.replace(old, new)
    header = ("<!-- wMBusScope icon, print-optimised for a flush 2-colour FDM inlay at "
              f"{ICON_SIZE_MM} mm. Derived from docs/logo/wmbusscope.svg (GPL-3.0-or-later, "
              "SleXx88/wMBusScope). Changes: white halo removed (merges with the dark lid), "
              "lens/handle/arc separations widened to 0.42 mm, counter cells and bar chart re-spaced; see tools/logo_prepare.py ICON_EDITS. -->\n")
    return header + svg


def wordmark_svg() -> tuple[str, tuple[float, float, float, float]]:
    src = (SRC / "wmbusscope-text.svg").read_text(encoding="utf-8")
    m = re.search(r'</g>(<path d="[^"]+" fill="#fff"/>)</svg>', src)
    assert m, "wordmark path not found"
    path = m.group(1).replace('fill="#fff"', f'fill="{PURPLE}"')
    bbox = path_bbox(re.search(r'd="([^"]+)"', path).group(1))
    pad = 10
    vb = f"{bbox[0]-pad} {bbox[1]-pad} {bbox[2]-bbox[0]+2*pad} {bbox[3]-bbox[1]+2*pad}"
    svg = (f'<!-- "wMBusScope" lettering from docs/logo/wmbusscope-text.svg (outlined glyphs, '
           f'unchanged geometry), recoloured to the inlay colour. -->\n'
           f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{vb}">{path}</svg>')
    return svg, bbox


def path_bbox(d: str) -> tuple[float, float, float, float]:
    """Bounding box of an absolute M/L/H/V/Q/Z path (control points included: conservative)."""
    toks = re.findall(r"[A-Za-z]|-?\d+\.?\d*", d)
    xs, ys, cmd, x, y, i = [], [], None, 0.0, 0.0, 0
    while i < len(toks):
        t = toks[i]
        if t.isalpha():
            cmd, i = t, i + 1
            continue
        if cmd in ("M", "L"):
            x, y, i = float(toks[i]), float(toks[i + 1]), i + 2
        elif cmd == "H":
            x, i = float(t), i + 1
        elif cmd == "V":
            y, i = float(t), i + 1
        elif cmd == "Q":
            xs.append(float(toks[i])); ys.append(float(toks[i + 1]))
            x, y, i = float(toks[i + 2]), float(toks[i + 3]), i + 4
        else:
            raise ValueError(f"unsupported path command {cmd}")
        xs.append(x); ys.append(y)
    return min(xs), min(ys), max(xs), max(ys)


def render_mask(svg: str, mm_per_unit: float, vb_w: float, vb_h: float) -> np.ndarray:
    doc = fitz.open(stream=svg.encode("utf-8"), filetype="svg")
    page = doc[0]
    target_px = vb_w * mm_per_unit * PX_PER_MM
    zoom = target_px / page.rect.width
    pix = page.get_pixmap(matrix=fitz.Matrix(zoom, zoom), alpha=True)
    img = np.frombuffer(pix.samples, dtype=np.uint8).reshape(pix.height, pix.width, pix.n)
    r, g, b, a = (img[..., i].astype(int) for i in range(4))
    # purple-ish where alpha is high and blue dominates red/green clearly (white has r=g=b)
    purple = (a > 127) & (b - g > 60)
    return purple.astype(np.uint8)


def min_feature_report(mask: np.ndarray, name: str) -> list[str]:
    """Residue of a morphological opening (purple) / closing (dark gaps) with a disk of the
    minimum feature size: components above a small area are features thinner than the minimum."""
    d = int(round(CHECK_MM * PX_PER_MM))
    k = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (d, d))
    lines = []
    corner_area_px = (d / 2) ** 2 * (1 - np.pi / 4) * 4   # residue of a sharp corner, generous
    for kind, residue in (
        ("purple lines", mask - cv2.morphologyEx(mask, cv2.MORPH_OPEN, k)),
        ("dark gaps", cv2.morphologyEx(mask, cv2.MORPH_CLOSE, k) - mask),
    ):
        n, lab, stats, _ = cv2.connectedComponentsWithStats(residue.astype(np.uint8), 8)
        big = [s for s in stats[1:] if s[cv2.CC_STAT_AREA] > corner_area_px]
        area_mm2 = sum(s[cv2.CC_STAT_AREA] for s in big) / PX_PER_MM**2
        DIAG.setdefault(name, []).append(residue)
        lines.append(f"{name}: {kind} thinner than {CHECK_MM} mm: {len(big)} regions, "
                     f"{area_mm2:.3f} mm^2 in total")
    return lines


def cleanup(mask: np.ndarray) -> np.ndarray:
    """Remove anti-aliasing slivers (features < 0.2 mm) without touching real geometry."""
    d = max(3, int(round(0.2 * PX_PER_MM)) | 1)
    k = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (d, d))
    mask = cv2.morphologyEx(mask, cv2.MORPH_OPEN, k)
    return cv2.morphologyEx(mask, cv2.MORPH_CLOSE, k)


def vectorise(mask: np.ndarray, origin_px: tuple[float, float]) -> list[dict]:
    """Polygons with holes in mm; +y up; origin at origin_px."""
    contours, hier = cv2.findContours(mask, cv2.RETR_CCOMP, cv2.CHAIN_APPROX_NONE)
    eps = SIMPLIFY_MM * PX_PER_MM
    ox, oy = origin_px

    def to_mm(c):
        c = cv2.approxPolyDP(c, eps, True).reshape(-1, 2).astype(float)
        return [[(x - ox) / PX_PER_MM, -(y - oy) / PX_PER_MM] for x, y in c]

    polys = []
    if hier is None:
        return polys
    hier = hier[0]
    for i, c in enumerate(contours):
        if hier[i][3] != -1:
            continue  # a hole; collected by its parent
        if cv2.contourArea(c) < (0.15 * PX_PER_MM) ** 2:
            continue
        holes = []
        j = hier[i][2]
        while j != -1:
            if cv2.contourArea(contours[j]) >= (0.15 * PX_PER_MM) ** 2:
                holes.append(to_mm(contours[j]))
            j = hier[j][0]
        polys.append({"outer": to_mm(c), "holes": holes})
    return polys


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    report = [f"min feature target {MIN_FEATURE_MM} mm, raster {PX_PER_MM} px/mm"]

    # ---- icon ----
    isvg = icon_print_svg()
    (OUT / "wmbusscope_icon_print.svg").write_text(isvg, encoding="utf-8")
    vb = [float(v) for v in re.search(r'viewBox="([^"]+)"', isvg).group(1).split()]
    mpu = ICON_SIZE_MM / vb[2]
    # original (for comparison of the feature check)
    orig = (SRC / "wmbusscope.svg").read_text(encoding="utf-8")
    report += min_feature_report(render_mask(strip_halo(orig), mpu, vb[2], vb[3]), "icon original")
    imask = render_mask(isvg, mpu, vb[2], vb[3])
    report += min_feature_report(imask, "icon print")
    imask = cleanup(imask)
    h, w = imask.shape
    icon_polys = vectorise(imask, (w / 2, h / 2))
    imwrite(OUT / "preview_icon.png", np.where(imask[..., None] > 0, (237, 58, 124), (40, 34, 34)).astype(np.uint8))

    # ---- wordmark ----
    wsvg, bbox = wordmark_svg()
    (OUT / "wmbusscope_wordmark_print.svg").write_text(wsvg, encoding="utf-8")
    vbw = [float(v) for v in re.search(r'viewBox="([^"]+)"', wsvg).group(1).split()]
    glyph_h = bbox[3] - bbox[1]
    wmpu = WORDMARK_HEIGHT_MM / glyph_h
    wmask = render_mask(wsvg, wmpu, vbw[2], vbw[3])
    report += min_feature_report(wmask, "wordmark")
    wmask = cleanup(wmask)
    h2, w2 = wmask.shape
    word_polys = vectorise(wmask, (w2 / 2, h2 / 2))
    imwrite(OUT / "preview_wordmark.png", np.where(wmask[..., None] > 0, (237, 58, 124), (40, 34, 34)).astype(np.uint8))
    word_w = (bbox[2] - bbox[0]) * wmpu

    data = {
        "units": "mm",
        "note": "inlay polygons, +y up, each set centred on its own bounding box",
        "min_feature_mm": MIN_FEATURE_MM,
        "icon": {"size_mm": ICON_SIZE_MM, "polygons": icon_polys},
        "wordmark": {"height_mm": WORDMARK_HEIGHT_MM, "width_mm": round(word_w, 3),
                     "polygons": word_polys},
    }
    (OUT / "logo_inlay.json").write_text(json.dumps(data, indent=0), encoding="utf-8")
    report.append(f"icon: {len(icon_polys)} polygons; wordmark: {len(word_polys)} polygons, "
                  f"{word_w:.2f} x {WORDMARK_HEIGHT_MM} mm")
    for name, (thin, gaps) in DIAG.items():
        if name not in ("icon print", "wordmark"):
            continue
        base = imask if name == "icon print" else wmask
        img = np.where(base[..., None] > 0, (180, 120, 150), (60, 60, 60)).astype(np.uint8)
        img[thin > 0] = (0, 0, 255)
        img[gaps > 0] = (255, 200, 0)
        imwrite(OUT / f"diag_{name.replace(' ', '_')}.png", img)
    (OUT / "logo_report.txt").write_text("\n".join(report) + "\n", encoding="utf-8")
    print("\n".join(report))


if __name__ == "__main__":
    main()
