"""Real SMA jacks and antennas (src/rf_parts.py) in all six variants.

Per variant: jack and antenna parts vs every other part (exact booleans), the mated antenna nut vs
the panel nut, distance to the desk / wall, gap between the two antennas.

Run: cad run checks/antennas.py
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "src"))

from cad.build123d import leaves, overlap_volume  # noqa: E402

from assembly import assembly_a, assembly_b  # noqa: E402
from assembly_top import assembly_a_top, assembly_b_top  # noqa: E402
from assembly_wall import assembly_a_wall, assembly_b_wall  # noqa: E402

TOL = 1e-3
fails = []


def report(ok, text):
    print(("[OK]   " if ok else "[FAIL] ") + text)
    if not ok:
        fails.append(text)


def apart(a, b):
    return any((a.max.X < b.min.X, b.max.X < a.min.X, a.max.Y < b.min.Y, b.max.Y < a.min.Y,
                a.max.Z < b.min.Z, b.max.Z < a.min.Z))


for m, support in ((assembly_a, "desk"), (assembly_b, "desk"), (assembly_a_top, "desk"), (assembly_b_top, "desk"),
                   (assembly_a_wall, "wall"), (assembly_b_wall, "wall")):
    print(m.__name__, flush=True)
    parts = [(pa, p, p.bounding_box()) for pa, p in leaves(m().shape, paths=True) if p.solids()]
    rf = [q for q in parts if q[0][1] in ("sma", "antennas")]
    bad = []
    for i, (pa, a, ba) in enumerate(rf):
        for pb, b, bb in rf[i + 1:] + [q for q in parts if q[0][1] not in ("sma", "antennas")]:
            if not apart(ba, bb):
                v = overlap_volume(a, b)
                if v > TOL:
                    bad.append((pa[-1], "/".join(pb[1:]), round(v, 3)))
    report(not bad, f"{len(rf)} RF parts vs {len(parts)} parts: overlaps {bad[:6]}")
    ant = [q for q in rf if q[0][1] == "antennas"]
    nuts = [p for pa, p, _ in rf if pa[-1].startswith("sma_nut")]
    cpl = [p for pa, p, _ in ant if pa[-1].endswith("_nut")]
    d = min(a.distance_to(b) for a in nuts for b in cpl)
    report(d > 0.5, f"coupling nut to panel nut: {d:.2f} mm")
    low = min(bb.min.Z for *_, bb in ant)
    report(low > 0.5, f"antenna to the {support}: {low:.2f} mm")
    base = next(p for pa, p, _ in parts if pa[1].startswith("base"))
    d = min(a.distance_to(base) for _, a, _ in ant)
    report(d > 0.5, f"antennas to the base: {d:.2f} mm")
    # lid: gap of the bounding boxes (a lower bound; exact distances to the logo faces take minutes)
    gaps = [max(a.min.X - b.max.X, b.min.X - a.max.X, a.min.Y - b.max.Y, b.min.Y - a.max.Y,
                a.min.Z - b.max.Z, b.min.Z - a.max.Z)
            for *_, a in ant for pa, _, b in parts if pa[1] == "lid"]
    report(min(gaps) > 0.5, f"antennas to the lid: at least {min(gaps):.2f} mm")
    names = sorted({pa[2] for pa, *_ in ant})
    if len(names) == 2:
        d = min(a.distance_to(b) for pa, a, _ in ant if pa[2] == names[0] for pb, b, _ in ant if pb[2] == names[1])
        report(d > 2, f"gap between the antennas: {d:.1f} mm")

print("\nRESULT:", "OK" if not fails else f"{len(fails)} FAILED")
