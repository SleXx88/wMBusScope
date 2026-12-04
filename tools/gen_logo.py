"""Builds the wMBusScope logo (icon and wordmark) as SVG from the user's template (04.12.2026),
in the purple of the web UI with a white outer rim for dark backgrounds (D35)."""
import os, sys
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
import matplotlib
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "docs", "logo")
P = "#7c3aed"   # accent purple of the web UI (--accent)
RIM = 12        # white outer rim: keeps the silhouette visible on dark backgrounds (purple vs #0b0b0f only 3.4:1)
W = "#fff"

ICON = f'''<g stroke-linecap="round" stroke-linejoin="round">
<g fill="{W}" stroke="{W}"><path d="M412 492H686L776 582V853L686 943H412L322 853V582Z" stroke-width="{148 + 2 * RIM}"/><rect x="{122 - RIM}" y="{654 - RIM}" width="{850 + 2 * RIM}" height="{204 + 2 * RIM}" rx="{36 + RIM}" stroke="none"/><circle cx="706" cy="950" r="{186 + RIM}" stroke="none"/><path d="M800 1040L885 1122" stroke-width="{100 + 2 * RIM}"/><path d="M730 375A80 80 0 0 1 810 455M730 273A182 182 0 0 1 912 455M730 165A290 290 0 0 1 1020 455" fill="none" stroke-width="{58 + 2 * RIM}"/></g>
<path d="M412 492H686L776 582V853L686 943H412L322 853V582Z" fill="{P}" stroke="{P}" stroke-width="148"/>
<rect x="122" y="654" width="850" height="204" rx="36" fill="{P}"/>
<rect x="172" y="702" width="76" height="108" fill="{W}"/><rect x="850" y="702" width="76" height="108" fill="{W}"/>
<path d="M412 492H686L776 582V853L686 943H412L322 853V582Z" fill="{W}" stroke="{W}" stroke-width="24"/>
<path d="M370 588L444 526H651L727 588Z" fill="{P}" stroke="{P}" stroke-width="8"/>
<rect x="367" y="632" width="363" height="116" rx="14" fill="{P}"/>
<g fill="{W}"><rect x="405" y="661" width="46" height="56" rx="6"/><rect x="487" y="661" width="46" height="56" rx="6"/><rect x="568" y="661" width="46" height="56" rx="6"/><rect x="649" y="661" width="46" height="56" rx="6"/></g>
<circle cx="478" cy="856" r="45" fill="{P}"/>
<circle cx="706" cy="950" r="186" fill="{P}"/><path d="M800 1040L885 1122" stroke="{P}" stroke-width="100"/>
<circle cx="706" cy="950" r="155" fill="{W}"/><path d="M812 1052L885 1122" stroke="{W}" stroke-width="40"/>
<circle cx="706" cy="950" r="124" fill="{P}"/>
<g fill="{W}"><rect x="624" y="955" width="38" height="55" rx="4"/><rect x="682" y="920" width="38" height="90" rx="4"/><rect x="740" y="878" width="39" height="132" rx="4"/></g>
<path d="M730 375A80 80 0 0 1 810 455M730 273A182 182 0 0 1 912 455M730 165A290 290 0 0 1 1020 455" fill="none" stroke="{P}" stroke-width="58"/>
</g>'''

def svg(viewbox, body, w=None, h=None):
    size = f' width="{w}" height="{h}"' if w else ''
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{viewbox}"{size}>{body}</svg>'

icon = svg("50 118 1070 1070", ICON.replace("\n", ""))

# Wordmark: DejaVu Sans Bold (Bitstream Vera / DejaVu licence, free use) converted to paths.
font = TTFont(os.path.join(matplotlib.get_data_path(), "fonts", "ttf", "DejaVuSans-Bold.ttf"))
gs, cmap, hmtx = font.getGlyphSet(), font.getBestCmap(), font["hmtx"]
upm = font["head"].unitsPerEm
cap = getattr(font["OS/2"], "sCapHeight", 0) or 1493
CAP = 300                       # cap height in logo units (icon is ~1040 high)
s = CAP / cap
x0, base = 1110, 690 + CAP / 2  # text left edge, baseline (cap centred on the meter body)
track = -0.01 * upm
pen = SVGPathPen(gs)
x = 0
for ch in "wMBusScope":
    g = cmap[ord(ch)]
    gs[g].draw(TransformPen(pen, (s, 0, 0, -s, x0 + x * s, base)))
    x += hmtx[g][0] + track
text_w = x * s
d = pen.getCommands()
right = x0 + text_w + 30
for name, col in (("wmbusscope-text.svg", "#fff"), ("wmbusscope-text-dark.svg", "#1c1528")):
    open(os.path.join(OUT, name), "w", encoding="utf-8", newline="\n").write(
        svg(f"100 110 {right - 100:.0f} 1090", ICON.replace("\n", "") + f'<path d="{d}" fill="{col}"/>') + "\n")
open(os.path.join(OUT, "wmbusscope.svg"), "w", encoding="utf-8", newline="\n").write(icon + "\n")
print("text width", round(text_w), "viewbox width", round(right - 100))
