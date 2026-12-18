#!/usr/bin/env python3
"""Generate the readable device list docs/GERAETE.md and the short summary
block in README.md from docs/compat/catalog.json.

The catalog itself is produced by tools/gen_catalog.py, which calls this
script at the end. It can also be run on its own after editing the texts
below:  python tools/gen_device_list.py
"""
from __future__ import annotations

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
CATALOG = ROOT / "docs" / "compat" / "catalog.json"
OUT = ROOT / "docs" / "GERAETE.md"
README = ROOT / "README.md"
MARK_START = "<!-- geraeteliste:start -->"
MARK_END = "<!-- geraeteliste:end -->"

# Groups in display order: (title, device classes)
GROUPS = [
    ("Wasserzähler", {"water", "cold_water", "warm_water", "hot_water"}),
    ("Wärme und Kältezähler", {"heat", "cooling", "heat_cooling"}),
    ("Heizkostenverteiler", {"heat_cost_allocator"}),
    ("Rauchwarnmelder", {"smoke_detector"}),
    ("Stromzähler", {"electricity"}),
    ("Gaszähler", {"gas"}),
    ("Sensoren und Sonstiges", None),  # everything else
]
CLASS_DE = {
    "water": "Wasserzähler", "heat": "Wärmezähler", "heat_cooling": "Wärme und Kältezähler",
    "heat_cost_allocator": "Heizkostenverteiler", "smoke_detector": "Rauchwarnmelder",
    "electricity": "Stromzähler", "gas": "Gaszähler", "room_sensor": "Temperatur und Feuchtesensor",
    "door_window": "Tür und Fensterkontakt", "pulse_counter": "Impulszähler", "pressure": "Drucksensor",
    "voltage_sensor": "Spannungssensor", "repeater": "Repeater",
}
# Families whose telegrams use OMS security mode 7 (stage 3 check, D46, plus
# Techem FHKV data IV from issue #8). Decrypted as beta since 1.3.0 (D73).
MODE7 = {"hagersmoke", "xeeny", "elster", "pipersberggas", "fhkvdataiv"}


# Manufacturer names for families without a curated name, where the DLMS
# FLAG register entry is too long for a table.
MAKER_SHORT = {"NZR": "NZR", "WZG": "Neumann Wasserzähler Glaubitz", "DWZ": "Lorenz (DWZ)"}
PLAIN_CLASS = {"Wasserzähler", "Wärmezähler", "Gaszähler", "Stromzähler", "Heizkostenverteiler"}


def manufacturer(f: dict, names: dict[str, str]) -> str:
    if f["manufacturer"]:
        return f["manufacturer"]
    code = f["mvts"][0]["m"] if f["mvts"] else ""
    if code in MAKER_SHORT:
        return MAKER_SHORT[code]
    return names.get(code, code).split(",")[0].strip()


def device_name(f: dict, maker: str) -> str:
    """Model text without the manufacturer prefix and the class in brackets."""
    unknown = ", Modell nicht näher bekannt"
    if not f["model_name_curated"]:
        return CLASS_DE.get(f["class"], "Gerät") + unknown
    m = f["model"]
    for prefix in sorted({maker, maker.split()[0]}, key=len, reverse=True):
        rest = m[len(prefix) + 1:]
        # keep names like "Sontex 868" or "BFW 240 Radio" whole
        if m.lower().startswith(prefix.lower() + " ") and rest and not rest[0].isdigit():
            m = rest
            break
    m = re.sub(r"\s*\((Wasserzähler|Wärmezähler|Gaszähler|Stromzähler|Heizkostenverteiler|Rauchwarnmelder|"
               r"Raumsensor|Wärme-/Kältezähler|Gas)\)$", "", m)
    if m.startswith("(") and m.endswith(")"):
        m = m[1:-1]
    if m in PLAIN_CLASS:
        m += unknown
    return m


def status(f: dict) -> str:
    r = f["reftest"] or {}
    lvl = f["level"]
    if lvl >= 6:
        return "**mit echtem Gerät geprüft**"
    if lvl == 5:
        return "mit Testtelegrammen geprüft"
    if lvl == 4:
        return "Decoder vorhanden, ungeprüft"
    if f["driver"] == "none":
        return "nur erkannt, Format herstellereigen"
    return "erkannt, Werte noch unzuverlässig"


def notes(f: dict) -> str:
    r = f["reftest"] or {}
    n = []
    if f["driver"] == "diehl_izar":
        n.append("Werte nur für eigene, eingetragene Zähler")
    if f["id"] in MODE7:
        n.append("Verschlüsselung Modus 7 (Beta), Schlüssel nötig")
    elif r.get("skipped_encrypted") or r.get("decrypted"):
        n.append("teils verschlüsselt, dann Schlüssel nötig")
    if r.get("compact"):
        n.append("Kurzform der Telegramme noch nicht lesbar")
    if r.get("inner"):
        n.append("auch hinter Funkaufsatz")
    if f["level"] == 4 and r.get("vectors") and r.get("vectors") == r.get("wired"):
        n.append("Testdaten nur vom Kabel M-Bus")
    if f["level"] == 3 and f["driver"] != "none" and r.get("compared"):
        n.append(f"{r.get('passed', 0)} von {r['compared']} Testwerten stimmen")
    return ", ".join(n)


def group_of(f: dict) -> int:
    for i, (_, classes) in enumerate(GROUPS):
        if classes is None or f["class"] in classes:
            return i
    return len(GROUPS) - 1


def main() -> int:
    cat = json.loads(CATALOG.read_text(encoding="utf-8"))
    names = {m["code"]: m["name"] for m in cat["manufacturers"]}
    fams = cat["families"]
    rev = cat["source"].get("wmbusmeters_commit", "")[:10]
    by_group: list[list[dict]] = [[] for _ in GROUPS]
    for f in fams:
        by_group[group_of(f)].append(f)

    lv = {i: sum(1 for f in fams if f["level"] == i) for i in range(3, 7)}
    total = len(fams)
    decoded = sum(1 for f in fams if f["level"] >= 4)

    md = [
        "# Geräteliste",
        "",
        "Automatisch erzeugt von `tools/gen_device_list.py` aus [`compat/catalog.json`](compat/catalog.json). "
        "Bitte nicht von Hand ändern.",
        "",
        f"wMBusScope kennt {total} Gerätefamilien von Wasser, Wärme und Stromzählern, Heizkostenverteilern, "
        f"Rauchwarnmeldern und Sensoren. Für {decoded} davon gibt es einen Decoder, bei den übrigen erkennt es "
        "zumindest Hersteller und Modell.",
        "",
        "**Wichtig:** Mit einem echten Gerät geprüft ist bisher nur der QUNDIS Q water 5.5 des Entwicklers. "
        f"Alle anderen Einträge beruhen auf öffentlichen Testtelegrammen aus dem Projekt wmbusmeters (Stand `{rev}`) "
        "oder auf dem allgemeinen OMS Decoder. Sie sollten funktionieren, sind aber im Funkbetrieb nicht "
        "nachgewiesen. Jede Rückmeldung zu einem eigenen Gerät hilft.",
        "",
        "## So liest du die Liste",
        "",
        "| Stand | Bedeutung | Familien |",
        "|---|---|---|",
        f"| mit echtem Gerät geprüft | Empfangen und mit der Anzeige am Gerät verglichen | {lv[6]} |",
        f"| mit Testtelegrammen geprüft | Alle vollständigen Testtelegramme liefern denselben Wert wie wmbusmeters | {lv[5]} |",
        f"| Decoder vorhanden, ungeprüft | Werte werden gelesen, es gab aber keine Vergleichswerte | {lv[4]} |",
        f"| nur erkannt | Hersteller und Modell werden angezeigt, die Werte nicht oder nicht zuverlässig | {lv[3]} |",
        "",
        "Unabhängig von dieser Liste zeigt wMBusScope bei jedem Gerät den Hersteller an, sofern die Kennung "
        "bekannt ist, und bei Standardtelegrammen nach OMS auch die Werte. Ein Gerät, das hier fehlt, kann also "
        "trotzdem funktionieren.",
        "",
        "Verschlüsselte Geräte lassen sich nur mit dem eigenen Schlüssel lesen, den der Messdienst oder Vermieter "
        "herausgibt. Die Spalte Familie nennt den Namen, unter dem das Gerät auch in wmbusmeters geführt wird. "
        "Technische Einzelheiten wie Kennungen und Testergebnisse stehen in [COMPATIBILITY.md](COMPATIBILITY.md).",
        "",
    ]
    md.append("Übersicht: " + " · ".join(
        f"[{title}](#{title.lower().replace(' ', '-')}) ({len(by_group[i])})"
        for i, (title, _) in enumerate(GROUPS) if by_group[i]))
    md.append("")

    for i, (title, _) in enumerate(GROUPS):
        items = sorted(by_group[i], key=lambda f: (-f["level"], manufacturer(f, names).lower(), f["model"].lower()))
        if not items:
            continue
        md += [f"## {title}", "", "| Hersteller | Gerät | Stand | Hinweis | Familie |", "|---|---|---|---|---|"]
        for f in items:
            maker = manufacturer(f, names)
            md.append(f"| {maker} | {device_name(f, maker)} | {status(f)} | {notes(f)} | `{f['id']}` |")
        md.append("")

    md += [
        "## Dein Gerät fehlt oder läuft anders",
        "",
        "Dann freue ich mich über ein [Issue](https://github.com/SleXx88/wMBusScope/issues) mit Hersteller und Modell "
        "vom Typenschild, der Zeile „Modell-Erkennung“ und einem Telegramm aus der Detailansicht der Live-Telegramme. "
        "Bitte nur Telegramme der eigenen Zähler schicken und den Schlüssel nie mitsenden. Wer bestätigen kann, dass "
        "der angezeigte Wert zur Anzeige am Gerät passt, hilft genauso: Dann wandert das Gerät in die Stufe "
        "„mit echtem Gerät geprüft“.",
        "",
    ]
    OUT.write_text("\n".join(md), encoding="utf-8", newline="\n")

    # ---- short block in README ------------------------------------------
    rows = ["| Geräteart | Familien | davon mit Decoder | Beispiele |", "|---|---|---|---|"]
    examples = {
        "Wasserzähler": "QUNDIS Q water 5.5, Techem MK Radio 3 und 4, Diehl Hydrus, Sensus iPERL, Axioma Q400",
        "Wärme und Kältezähler": "QUNDIS Q heat 5.5, Kamstrup Multical, Diehl Sharky, Landis+Gyr Ultraheat, Zenner C5-ISF",
        "Heizkostenverteiler": "QUNDIS Q caloric, Techem FHKV data III und IV, Engelmann HCA e2, Sontex 868",
        "Rauchwarnmelder": "Ei Electronics Ei6500, QUNDIS Q smoke, Hager, Lansen",
        "Stromzähler": "EMH eHZ-P, Apator Amiplus, Kamstrup Omnipower, ABB B23",
        "Gaszähler": "Elster BK-G, Itron Cyble, Diehl Aerius, GWF",
        "Sensoren und Sonstiges": "Elvaco und Lansen Raumsensoren, Impulszähler, Tür und Fensterkontakte",
    }
    for i, (title, _) in enumerate(GROUPS):
        g = by_group[i]
        if g:
            rows.append(f"| {title} | {len(g)} | {sum(1 for f in g if f['level'] >= 4)} | {examples.get(title, '')} |")
    block = [
        MARK_START,
        f"wMBusScope erkennt {total} Gerätefamilien und hat für {decoded} davon einen Decoder. "
        f"Mit einem echten Gerät geprüft ist bisher nur der QUNDIS Q water 5.5. {lv[5]} weitere Familien "
        "liefern bei den öffentlichen Testtelegrammen von wmbusmeters dieselben Werte, der Rest ist im "
        "Funkbetrieb ungetestet.",
        "",
        *rows,
        "",
        "Die vollständige Liste mit dem Prüfstand jedes Geräts steht in [docs/GERAETE.md](docs/GERAETE.md).",
        MARK_END,
    ]
    text = README.read_text(encoding="utf-8")
    if MARK_START in text and MARK_END in text:
        a = text.index(MARK_START)
        b = text.index(MARK_END) + len(MARK_END)
        text = text[:a] + "\n".join(block) + text[b:]
        README.write_text(text, encoding="utf-8", newline="\n")
    else:
        print("README: Markierung fehlt, Block nicht geschrieben", file=sys.stderr)
    print(f"families={total} decoded={decoded} levels={lv}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
