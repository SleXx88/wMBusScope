# /// script
# dependencies = ["pillow"]
# ///
"""Small JPEG selection of renders/photo for the wMBusScope repository -> renders/web/.

Run: uv run tools/web_images.py
"""
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
SRC, OUT = ROOT / "renders" / "photo", ROOT / "renders" / "web"
# source render -> (file name in the repository, width in px)
PICKS = {
    "lineup": ("case-overview", 1600),
    "v1_b_front": ("case-v1-desk-front", 900),
    "v1_b_rear": ("case-v1-desk-rear", 900),
    "v2_b_front": ("case-v2-desk-top-antenna", 900),
    "v3_b_front": ("case-v3-wall", 900),
    "v2_b_case": ("case-v2-closeup", 1600),
    "v3_b_case": ("case-v3-closeup", 1600),
    "jack_v1": ("case-sma-jacks", 1600),
}

OUT.mkdir(exist_ok=True)
total = 0
for src, (name, width) in PICKS.items():
    im = Image.open(SRC / f"{src}.png").convert("RGB")
    im = im.resize((width, round(im.height * width / im.width)), Image.LANCZOS)
    path = OUT / f"{name}.jpg"
    im.save(path, quality=88, optimize=True, progressive=True, subsampling=0)
    total += path.stat().st_size
    print(f"{path.name:32s} {im.width} x {im.height}  {path.stat().st_size / 1024:.0f} KB")
print(f"total {total / 1024:.0f} KB")
