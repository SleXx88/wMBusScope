#!/usr/bin/env python3
"""Generate the wMBusScope device catalog (manufacturers, device families,
detection triples, support levels) from a local wmbusmeters checkout.

Inputs (read only, nothing is executed):
  * <wmbusmeters>/src/manufacturers.h      DLMS/FLAG manufacturer list (CC0)
  * <wmbusmeters>/drivers/src/*.xmq        detection triples (mfct, version,
    type), meter type and test telegrams of each driver family. Only these
    facts are taken over; no driver code or text (GPL-3.0) is copied.
  * tools/catalog/reftest_results.json     optional: result of the on-board
    reference test (test/test_catalog), sets support level 5.

Outputs:
  * lib/wmbus/src/wmbus_catalog_data.inc   flash tables for the firmware
  * test/test_catalog/ref_vectors.h        reference telegrams for the test
  * docs/compat/catalog.json               machine readable catalog
  * docs/COMPATIBILITY.md                  human readable summary
  * docs/GERAETE.md, README.md block       via tools/gen_device_list.py

Usage: python tools/gen_catalog.py --wmbusmeters PATH
"""
from __future__ import annotations

import argparse
import json
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

# ---------------------------------------------------------------------------
# Device classes (must match wmbus::DeviceClass in wmbus_catalog.h)
CLASSES = [
    "unknown", "water", "cold_water", "warm_water", "hot_water", "heat", "cooling", "heat_cooling",
    "heat_cost_allocator", "electricity", "gas", "oil", "steam", "compressed_air", "pressure",
    "smoke_detector", "gas_detector", "room_sensor", "door_window", "pulse_counter", "voltage_sensor",
    "ad_converter", "breaker", "valve", "display", "repeater", "radio_converter", "comm_controller",
    "system_component", "waste_water", "garbage", "other",
]
METER_TYPE_CLASS = {
    "WaterMeter": "water", "HeatMeter": "heat", "HeatCostAllocationMeter": "heat_cost_allocator",
    "ElectricityMeter": "electricity", "TempHygroMeter": "room_sensor", "SmokeDetector": "smoke_detector",
    "GasMeter": "gas", "PulseCounter": "pulse_counter", "HeatCoolingMeter": "heat_cooling",
    "PressureSensor": "pressure", "DoorWindowDetector": "door_window", "Repeater": "repeater",
    "VoltageSensor": "voltage_sensor",
}

# Decoders implemented in wMBusScope (must match wmbus::Driver). "oms" is the
# generic EN 13757-3 record decoder used for every standard telegram.
DRIVERS = [
    ("none", "kein Decoder"),
    ("oms", "OMS/EN 13757-3 generisch"),
    ("qds_walkby", "QUNDIS Q-Kurztelegramm (0D FF 5F)"),
    ("techem_mkradio3", "Techem MK Radio 3 (CI A2)"),
    ("techem_mkradio4", "Techem MK Radio 4 (CI A2)"),
    ("techem_fhkv3", "Techem FHKV data III (CI A0/A2)"),
    ("ei_smoke", "Ei Electronics Rauchwarnmelder (OMS-Felder)"),
    ("diehl_izar", "Diehl IZAR PRIOS (nur eigene Zähler)"),
]
DRIVER_IDX = {d[0]: i for i, d in enumerate(DRIVERS)}

# Families whose manufacturer specific part wMBusScope decodes itself.
SPECIFIC = {
    "qwaterv2": "qds_walkby",
    "qheatv2": "qds_walkby",
    "qcaloric": "qds_walkby",
    "mkradio3": "techem_mkradio3",
    "mkradio4": "techem_mkradio4",
    "fhkvdataiii": "techem_fhkv3",
    "ei6500": "ei_smoke",
    "izarv2": "diehl_izar",  # PRIOS, own meters only (D61)
}
# Families with explicit decoder unit tests on reference telegrams (named
# values, not only the primary value): test/test_catalog.
EXPLICIT_TESTS = {"ei6500": "test_ei6500_named_values", "mkradio3": "test_techem_mkradio3", "izarv2": "test_diehl_izar"}
# Families verified on real hardware with the owner's display (level 6).
VERIFIED_REAL = {"qwaterv2": "QUNDIS Q water 5.5, eigener Zähler des Entwicklers (Display-Abgleich, docs/dev/ANALYSIS.md)"}

# Human readable model names. Where the exact product is not certain the
# family is named after the manufacturer and device class only.
MODEL_NAMES = {
    "abbb23": "ABB B23 (Stromzähler)", "aerius": "Diehl Aerius (Gaszähler)", "amiplus": "Apator Amiplus (Stromzähler)",
    "apator08": "Apator 08 (Wasserzähler)", "apator162": "Apator AT-WMBUS-16-2", "apator172": "Apator AT-WMBUS-17-2",
    "apatoreitn": "Apator E-ITN 30 (Heizkostenverteiler)", "apatoreitn40": "Apator E-ITN 40 (Heizkostenverteiler)",
    "apatorna1": "Apator NA-1 (Wasserzähler-Funkmodul)", "aptmbusna": "Apator APT-MBUS-NA", "aquastream": "Integra Aquastream",
    "bfw240radio": "BFW 240 Radio (Heizkostenverteiler)", "c5isf": "Zenner C5-ISF (Wärme-/Kältezähler)",
    "cma10w": "Elvaco CMa10w (Raumsensor)", "cma12w": "Elvaco CMa12w (Raumsensor)", "compact5": "Techem Compact V (Wärmezähler)",
    "cyblegas": "Itron Cyble (Gas)", "develco": "Develco EMI (Stromzähler)", "ebzwmbe": "eBZ DD3 wMB-E (Stromzähler)",
    "ehzp": "EMH eHZ-P (Stromzähler)", "ei6500": "Ei Electronics Ei6500-OMS (Rauchwarnmelder)", "elf": "Apator Elf (Wärmezähler)",
    "elf2": "Apator Elf 2 (Wärmezähler)", "elster": "Elster BK-G (Gaszähler)", "elvsense": "Elvaco ElvSense (Raumsensor)",
    "em24": "Carlo Gavazzi EM24 (Stromzähler)", "emerlin868": "Elster Merlin 868 (Wasserzähler-Funkmodul)",
    "enercal": "GWF Enercal (Wärmezähler)", "engelmann_faw": "Engelmann FAW (Wasserzähler)",
    "esyswm": "EasyMeter ESYS-WM (Stromzähler-Funkmodul)", "eurisii": "Innotas Euris II (Heizkostenverteiler)",
    "ev200": "Elster EV200 (Wasserzähler-Funkmodul)", "evo868": "Maddalena EVO 868 (Wasserzähler-Funkmodul)",
    "fhkvdataiii": "Techem FHKV data III (Heizkostenverteiler)", "fhkvdataiv": "Techem FHKV data IV (Heizkostenverteiler)",
    "gwfgas": "GWF Gaszähler", "gwfwater": "GWF Wasserzähler", "hagersmoke": "Hager Rauchwarnmelder",
    "hcae2": "Engelmann HCA e2 (Heizkostenverteiler)", "hydrocalm3": "BMeters Hydrocal-M3 (Wärmezähler)",
    "hydrocalm4": "BMeters Hydrocal-M4 (Wärme-/Kältezähler)", "hydroclimav2": "BMeters Hydroclima (Heizkostenverteiler)",
    "hydroclimav34": "BMeters Hydroclima V3/V4 (Heizkostenverteiler)", "hydrodigit": "BMeters Hydrodigit (Wasserzähler)",
    "hydrus": "Diehl Hydrus (Ultraschall-Wasserzähler)", "iem3000": "Schneider Electric iEM3000 (Stromzähler)",
    "iometer": "IOmeter (Stromzähler-Lesekopf)", "iperl": "Sensus iPERL (Wasserzähler)", "istaheat": "ista Wärmezähler",
    "istawater": "ista Wasserzähler", "itron": "Itron Wasserzähler", "itronhca": "Itron Heizkostenverteiler",
    "itronheat": "Itron Wärmezähler", "iwmtx5": "BMeters IWM-TX5 (Wasserzähler-Funkmodul)",
    "izarv2": "Diehl/Sappel IZAR RC (Wasserzähler-Funkmodul, PRIOS)", "kamheat": "Kamstrup Multical (Wärmezähler)",
    "kampress": "Kamstrup Drucksensor", "kamwater": "Kamstrup Multical 21 / flowIQ (Wasserzähler)",
    "lansendw": "Lansen Tür-/Fensterkontakt", "lansenpu": "Lansen Impulszähler", "lansenrp": "Lansen Repeater",
    "lansensm": "Lansen Rauchwarnmelder", "lansenth": "Lansen Temperatur-/Feuchtesensor",
    "lse_07_17": "QUNDIS/Landis+Gyr (LSE) Wasserzähler", "lse_08": "QUNDIS/Landis+Gyr (LSE) Heizkostenverteiler",
    "maddalena": "Maddalena Wasserzähler", "metronahca": "Brunata-Metrona Heizkostenverteiler",
    "microclima": "Maddalena Microclima (Wärmezähler)", "minomess": "Zenner/Minol Minomess (Wasserzähler)",
    "mkradio3": "Techem MK Radio 3 (Wasserzähler-Funkmodul)", "mkradio3a": "Techem MK Radio 3a (Wasserzähler-Funkmodul)",
    "mkradio4": "Techem MK Radio 4 (Wasserzähler-Funkmodul)", "mkradio4a": "Techem MK Radio 4a (Wasserzähler-Funkmodul)",
    "munia": "Weptech Munia (Temperatur-/Feuchtesensor)", "omnipower": "Kamstrup Omnipower (Stromzähler)",
    "op041a": "Apator OP-041-A (Wasserzähler)", "padpulsm2": "Relay PadPuls M2 (Impulszähler)",
    "pollucomf": "Sensus PolluCom F (Wärmezähler)", "q400": "Axioma Q400 (Wasserzähler)",
    "qcaloric": "QUNDIS Q caloric (Heizkostenverteiler)", "qheat_55_us": "Landis+Gyr/QUNDIS Q heat 5.5 US (Wärmezähler)",
    "qheatv2": "QUNDIS Q heat 5.5 (Wärmezähler)", "qsmoke": "QUNDIS Q smoke (Rauchwarnmelder)",
    "qualcosonic": "Axioma Qalcosonic (Wärme-/Kältezähler)", "qwaterv2": "QUNDIS Q water 5.5 (Wasserzähler)",
    "relhca": "Relay Heizkostenverteiler", "rfmamb": "BMeters RFM-AMB (Raumsensor)", "rfmtx1": "BMeters RFM-TX1 (Wasserzähler-Funkmodul)",
    "sensostar": "Engelmann SensoStar (Wärmezähler)", "sharky": "Diehl Sharky 775 (Wärmezähler)",
    "sharky774": "Diehl Sharky 774 (Wärmezähler)", "sontex868": "Sontex 868 (Heizkostenverteiler)",
    "sontexwater": "Sontex Wasserzähler", "supercal": "Sontex Supercal (Wärmezähler)", "supercom587": "Sontex Supercom 587 (Funkmodul)",
    "telmetricsmart": "Brunata-Metrona Telmetric (Heizkostenverteiler)", "topaseskr": "Integra/Amtec Topas ES KR (Wasserzähler)",
    "topaseskr2": "Integra Topas ES KR (Wasserzähler)", "tsd2": "Techem TSD2 (Rauchwarnmelder)",
    "ultraheat": "Landis+Gyr Ultraheat (Wärmezähler)", "ultrimisv2": "Apator Ultrimis (Wasserzähler)",
    "unismart": "Apator Metrix Unismart (Gaszähler)", "vario411": "Techem Vario 4 Typ 4.1.1 (Wärmezähler)",
    "vario451": "Techem Vario 4 Typ 4.5.1 (Wärmezähler)", "vario451mid": "Techem Vario 4 Typ 4.5.1 MID (Wärmezähler)",
    "waterstarm": "DWZ/Engelmann Waterstar M (Wasserzähler)", "weh_07": "Wehrle Wasserzähler",
    "zenner0b": "Zenner Wasserzähler (Typ 0B)",
}

# Techem uses manufacturer specific medium codes (per wmbusmeters).
TCH_MEDIA = {0x62: "warm_water", 0x72: "cold_water", 0x80: "heat_cost_allocator", 0xC3: "heat", 0x43: "heat",
             0xF0: "smoke_detector"}


def sh(cmd, cwd):
    try:
        return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, check=True).stdout.strip()
    except Exception:  # noqa: BLE001
        return "unknown"


def load_manufacturers(wm: pathlib.Path):
    s = (wm / "src" / "manufacturers.h").read_text(encoding="utf-8")
    out = {}
    for code, name in re.findall(r'X\((\w{3}),MANFCODE\([^)]*\),"([^"]*)"\)', s):
        m = ((ord(code[0]) - 64) << 10) | ((ord(code[1]) - 64) << 5) | (ord(code[2]) - 64)
        out[m] = (code, name)
    return out


# Codes whose holder changed since wmbusmeters named them (DLMS FLAG directory,
# checked 2026-12-05): older devices still send these codes.
MFR_RENAMED = {
    "LUG": "Landis+Gyr (heute EYKON Solutions), Germany",
    "LGB": "Landis+Gyr (heute EYKON), United Kingdom",
    "LGZ": "Landis+Gyr (heute EYKON), Switzerland",
}
FLAG_SUPPLEMENT = ROOT / "tools" / "catalog" / "flag_supplement.json"


def ascii_name(s: str) -> str:
    """Company name as plain ASCII like the wmbusmeters list (repairs UTF-8
    that the directory delivers as Latin-1 mojibake)."""
    import unicodedata
    try:
        s = s.encode("latin-1").decode("utf-8")
    except (UnicodeEncodeError, UnicodeDecodeError):
        pass
    s = unicodedata.normalize("NFKD", s).replace("ß", "ss").replace("ı", "i")
    s = "".join(c for c in s if not unicodedata.combining(c))
    s = s.encode("ascii", "ignore").decode()
    return re.sub(r"\s+", " ", s.replace("(", " (").replace("( ", "(")).strip(" ,")


def flag_supplement(flag_list: pathlib.Path | None, known: set[str]) -> dict[str, str]:
    """FLAG ids missing in the wmbusmeters list. With --flag-list (JSON of
    https://www.dlms.com/srv/FlagIdLoader.php) the supplement is rebuilt and
    stored, otherwise the stored one is used."""
    if flag_list is None:
        return json.loads(FLAG_SUPPLEMENT.read_text(encoding="utf-8"))["ids"] if FLAG_SUPPLEMENT.exists() else {}
    items = json.loads(flag_list.read_text(encoding="utf-8"))["Items"]
    out = {}
    for it in sorted(items, key=lambda i: i["FlagID"]):
        code = it["FlagID"].strip().upper()
        if not re.fullmatch(r"[A-Z]{3}", code) or code in known or code in out:
            continue
        name = ascii_name(it["Company"])
        country = ascii_name(it.get("Country") or "")
        out[code] = f"{name}, {country}" if country else name
    FLAG_SUPPLEMENT.write_text(json.dumps({
        "source": "DLMS UA FLAG ID directory, https://www.dlms.com/flag-id-directory/",
        "note": "FLAG ids missing in the wmbusmeters list; facts only (code, company, country).",
        "ids": out}, ensure_ascii=False, indent=1) + "\n", encoding="utf-8", newline="\n")
    return out


def mcode(three):
    return ((ord(three[0]) - 64) << 10) | ((ord(three[1]) - 64) << 5) | (ord(three[2]) - 64)


def load_families(wm: pathlib.Path):
    fams = {}
    for f in sorted((wm / "drivers" / "src").glob("*.xmq")):
        t = f.read_text(encoding="utf-8")
        name = re.search(r"\bname\s*=\s*(\S+)", t).group(1)
        mt = re.search(r"meter_type\s*=\s*(\S+)", t)
        mf = re.search(r"manufacturer\s*=\s*('[^']*'|\S+)", t)
        mvts = []
        for a in re.findall(r"mvt\s*=\s*(\S+)", t):
            m, v, ty = a.split(",")
            mvts.append((m, None if v == "*" else int(v, 16), int(ty, 16)))
        tests = []
        for blk in re.findall(r"test\s*\{(.*?)\n\s*\}", t, re.S):
            a = re.search(r"args\s*=\s*'([^']*)'", blk)
            tel = re.search(r"telegram\s*=\s*(\S+)", blk)
            js = re.search(r"json\s*=\s*'(.*?)'\s*\n", blk, re.S)
            if not (a and tel):
                continue
            args = a.group(1).split()
            tests.append({
                "driver": args[1] if len(args) > 1 else name,
                "id": args[2] if len(args) > 2 else "",
                "key": args[3] if len(args) > 3 and re.fullmatch(r"[0-9A-Fa-f]{32}", args[3]) else "",
                "telegram": tel.group(1),
                "json": js.group(1) if js else "",
            })
        fams[name] = {
            "id": name,
            "meter_type": mt.group(1) if mt else "",
            "manufacturer": (mf.group(1).strip("'") if mf else ""),
            "mvts": mvts,
            "proprietary": "ixml" in t,
            "deprecated": "deprecated_by" in t[:800],
            "tests": tests,
        }
    return fams


def expected_primary(js: str):
    """Primary value as printed by wmbusmeters, mapped onto wMBusScope's
    primary quantity: (quantity, value) or None."""
    try:
        d = json.loads(js)
    except Exception:  # noqa: BLE001
        return None
    for k, q in (("total_m3", "volume"), ("total_energy_consumption_kwh", "energy"), ("total_kwh", "energy"),
                 ("current_consumption_hca", "hca"), ("current_hca", "hca")):
        v = d.get(k)
        if isinstance(v, (int, float)):
            return q, v
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--wmbusmeters", required=True, type=pathlib.Path)
    ap.add_argument("--flag-list", type=pathlib.Path, default=None,
                    help="JSON export of the DLMS FLAG directory (rebuilds tools/catalog/flag_supplement.json)")
    a = ap.parse_args()
    wm = a.wmbusmeters
    rev = sh(["git", "rev-parse", "HEAD"], wm)
    mfr = load_manufacturers(wm)
    for m, (code, _) in list(mfr.items()):
        if code in MFR_RENAMED:
            mfr[m] = (code, MFR_RENAMED[code])
    supplement = flag_supplement(a.flag_list, {c for c, _ in mfr.values()})
    for code, name in supplement.items():
        mfr[mcode(code)] = (code, name)
    fams = load_families(wm)
    results_path = ROOT / "tools" / "catalog" / "reftest_results.json"
    results = json.loads(results_path.read_text(encoding="utf-8")) if results_path.exists() else {}

    # ---- families ---------------------------------------------------------
    fam_list = []
    for name in sorted(fams):
        f = fams[name]
        if not f["mvts"]:
            continue  # deprecated alias without own detection
        cls = METER_TYPE_CLASS.get(f["meter_type"], "unknown")
        r = results.get(name)
        if name in SPECIFIC:
            driver = SPECIFIC[name]
        elif not f["proprietary"]:
            driver = "oms"
        elif r and r.get("compared", 0) > 0 and r.get("passed") == r.get("compared"):
            # wmbusmeters reads some fields from a manufacturer block, but the
            # generic decoder reproduces every comparable main value.
            driver = "oms"
        else:
            driver = "none"  # manufacturer specific layout not implemented
        level = 3 if driver == "none" else 4
        if r and driver != "none":
            cmp_, ps = r.get("compared", 0), r.get("passed", 0)
            if (cmp_ > 0 and ps == cmp_) or name in EXPLICIT_TESTS:
                level = 5
            elif cmp_ > 0 and ps < cmp_ and driver == "oms":
                # the generic decoder does not reproduce the reference values
                # of this family: not counted as "decoder implemented"
                level = 3
        if name in VERIFIED_REAL:
            level = 6
        fam_list.append({
            "id": name,
            "model": MODEL_NAMES.get(name, f"{f['manufacturer'] or '?'} ({f['meter_type']})"),
            "model_name_curated": name in MODEL_NAMES,
            "manufacturer": f["manufacturer"],
            "class": cls,
            "driver": driver,
            "level": level,
            "proprietary_payload": f["proprietary"],
            "reference_tests": len(f["tests"]),
            "reftest": r or None,
            "verified_real": VERIFIED_REAL.get(name),
            "mvts": [{"m": m, "version": v, "type": t} for m, v, t in f["mvts"]],
            "reference": f"wmbusmeters drivers/src/{name}.xmq @ {rev[:10]}",
        })
    fam_idx = {f["id"]: i for i, f in enumerate(fam_list)}

    models = []
    for f in fam_list:
        for mv in f["mvts"]:
            models.append((mcode(mv["m"]), 0 if mv["version"] is None else mv["version"], mv["type"],
                           1 if mv["version"] is None else 0, fam_idx[f["id"]]))
    models.sort()
    # duplicates (same triple in two families) are kept; lookup reports the first
    # and flags the ambiguity.

    # ---- C++ tables -------------------------------------------------------
    codes = sorted(mfr)
    inc = []
    inc.append("// GENERATED by tools/gen_catalog.py - do not edit.")
    inc.append(f"// Manufacturer list: wmbusmeters src/manufacturers.h (CC0, DLMS FLAG ids) @ {rev[:10]},")
    inc.append(f"// plus {len(supplement)} newer ids of the DLMS FLAG directory (tools/catalog/flag_supplement.json).")
    inc.append("// Detection triples: wmbusmeters drivers/src/*.xmq (facts only, see docs/dev/DECISIONS.md D21).")
    inc.append(f"constexpr size_t kMfrCount = {len(codes)};")
    inc.append("const uint16_t kMfrCode[kMfrCount] = {")
    for i in range(0, len(codes), 12):
        inc.append("    " + ", ".join(f"0x{c:04X}" for c in codes[i:i + 12]) + ",")
    inc.append("};")
    inc.append("const char* const kMfrName[kMfrCount] = {")
    for c in codes:
        inc.append("    " + json.dumps(mfr[c][1]) + ",")
    inc.append("};")
    inc.append(f"constexpr size_t kFamilyCount = {len(fam_list)};")
    inc.append("const FamilyRow kFamilies[kFamilyCount] = {")
    for f in fam_list:
        inc.append("    {%s, %s, %s, %d, %d, %d, %d}," % (
            json.dumps(f["id"]), json.dumps(f["model"]), json.dumps(f["manufacturer"]), CLASSES.index(f["class"]),
            DRIVER_IDX[f["driver"]], f["level"], min(f["reference_tests"], 255)))
    inc.append("};")
    inc.append(f"constexpr size_t kModelCount = {len(models)};")
    inc.append("const ModelRow kModels[kModelCount] = {")
    for m, v, t, wild, fi in models:
        inc.append(f"    {{0x{m:04X}, 0x{v:02X}, 0x{t:02X}, {wild}, {fi}}},")
    inc.append("};")
    out_inc = ROOT / "lib" / "wmbus" / "src" / "wmbus_catalog_data.inc"
    out_inc.write_text("\n".join(inc) + "\n", encoding="utf-8", newline="\n")

    # ---- reference vectors for the on-board test --------------------------
    vec = ["// GENERATED by tools/gen_catalog.py - do not edit.",
           f"// Public decoder test telegrams of the wmbusmeters project @ {rev[:10]}",
           "// (drivers/src/*.xmq, test sections) with the values wmbusmeters prints.",
           "// Keys are the published TEST keys of those telegrams.",
           "struct RefVector { const char* family; const char* hex; const char* key; uint8_t q; const char* expect; };",
           "// q: 0 = no primary value to compare, 1 = volume m3, 2 = energy kWh, 3 = HCA units",
           "static const RefVector kRefVectors[] = {"]
    qmap = {"volume": 1, "energy": 2, "hca": 3}
    n_vec = 0
    for f in fam_list:
        for t in fams[f["id"]]["tests"]:
            hexs = t["telegram"].replace("_", "")
            if not re.fullmatch(r"[0-9A-Fa-f]+", hexs) or len(hexs) < 22 or len(hexs) % 2:
                continue
            e = expected_primary(t["json"])
            q, ev = (qmap[e[0]], repr(e[1])) if e else (0, "")
            vec.append("    {%s, %s, %s, %d, %s}," % (json.dumps(f["id"]), json.dumps(hexs.upper()),
                                                    json.dumps(t["key"].upper()), q, json.dumps(ev)))
            n_vec += 1
    vec.append("};")
    tdir = ROOT / "test" / "test_catalog"
    tdir.mkdir(parents=True, exist_ok=True)
    (tdir / "ref_vectors.h").write_text("\n".join(vec) + "\n", encoding="utf-8", newline="\n")

    # ---- catalog.json + COMPATIBILITY.md ----------------------------------
    cat = {
        "schema_version": 1,
        "source": {"wmbusmeters_commit": rev, "manufacturer_list_license": "CC0 (wmbusmeters src/manufacturers.h)",
                   "manufacturer_supplement": f"{len(supplement)} ids of the DLMS FLAG directory"},
        "support_levels": {
            "1": "Hersteller bekannt", "2": "Gerätetyp erkannt", "3": "Gerätemodell identifiziert",
            "4": "Decoder implementiert", "5": "Decoder mit Referenztelegrammen getestet",
            "6": "Decoder mit realer Hardware verifiziert"},
        "classes": CLASSES,
        "drivers": [{"id": d, "name": n} for d, n in DRIVERS],
        "families": fam_list,
        "manufacturers": [{"code": mfr[c][0], "m_field": f"0x{c:04X}", "name": mfr[c][1]} for c in codes],
    }
    cdir = ROOT / "docs" / "compat"
    cdir.mkdir(parents=True, exist_ok=True)
    (cdir / "catalog.json").write_text(json.dumps(cat, ensure_ascii=False, indent=1) + "\n", encoding="utf-8",
                                       newline="\n")

    lv = {i: sum(1 for f in fam_list if f["level"] == i) for i in range(1, 7)}
    md = ["# Kompatibilität", "",
          "Automatisch erzeugt von `tools/gen_catalog.py` – nicht von Hand ändern. Maschinenlesbar: "
          "[`docs/compat/catalog.json`](compat/catalog.json), im Gerät: `GET /api/v1/catalog/...`. "
          "Eine lesbare Liste nach Geräteart steht in [GERAETE.md](GERAETE.md).", "",
          f"Quelle der Erkennungsdaten: wmbusmeters `{rev[:10]}` (nur Fakten: Herstellerkennung, Version, Gerätetyp; "
          "siehe [D21](dev/DECISIONS.md)). Herstellerliste: {} Einträge (DLMS-FLAG-Kennungen aus wmbusmeters, CC0, ergänzt um {} neuere Kennungen aus dem DLMS-FLAG-Verzeichnis).".format(len(codes), len(supplement)), "",
          "## Unterstützungsstufen", "",
          "| Stufe | Bedeutung | Gerätefamilien |", "|---|---|---|"]
    for i, t in cat["support_levels"].items():
        md.append(f"| {i} | {t} | {lv.get(int(i), 0) if int(i) >= 3 else '–'} |")
    md += ["", "Stufe 1 und 2 gelten für jedes empfangene Gerät mit bekannter Herstellerkennung bzw. "
           "bekanntem Medium; sie hängen nicht von einer Gerätefamilie ab.", "",
           "Stufe 5 heißt: Alle vollständigen Referenztelegramme der Familie liefern denselben Hauptwert wie "
           "wmbusmeters. Kompakttelegramme (CI 79/7B) wertet wMBusScope noch nicht aus, sie stehen in der "
           "Spalte Referenztest getrennt. Sitzt ein Zähler hinter einem Funkaufsatz (Gerätetyp 37), wird er wie bei "
           "wmbusmeters über die Kennung im langen Transportkopf erkannt.", "",
           "## Gerätefamilien", "",
           "| Familie | Modell | Klasse | Kennungen (Hersteller, Version, Typ) | Decoder | Stufe | Referenztest |",
           "|---|---|---|---|---|---|---|"]
    for f in fam_list:
        mv = ", ".join(f"{x['m']} {('*' if x['version'] is None else '%02X' % x['version'])} {x['type']:02X}"
                       for x in f["mvts"][:6]) + (" …" if len(f["mvts"]) > 6 else "")
        r = f["reftest"]
        if not f["reference_tests"]:
            rt = "–"
        elif not r:
            rt = f"{f['reference_tests']} Telegramme (Test nicht gelaufen)"
        else:
            parts = []
            if r.get("compared"):
                parts.append(f"{r['passed']}/{r['compared']} Hauptwerte = wmbusmeters")
            if r.get("skipped_encrypted"):
                parts.append(f"{r['skipped_encrypted']} verschlüsselt ohne Schlüssel")
            if r.get("decrypted"):
                parts.append(f"{r['decrypted']} mit Testschlüssel entschlüsselt")
            if r.get("compact"):
                parts.append(f"{r['compact']} Kompakttelegramme nicht ausgewertet")
            if r.get("inner"):
                parts.append(f"{r['inner']} über Funkaufsatz erkannt")
            if f["id"] in EXPLICIT_TESTS:
                parts.append("Einzelwerte geprüft")
            rt = "; ".join(parts) or f"{r['vectors']} Telegramme, kein Vergleichswert"
        md.append(f"| `{f['id']}` | {f['model']} | {f['class']} | {mv} | {f['driver']} | {f['level']} | {rt} |")
    (ROOT / "docs" / "COMPATIBILITY.md").write_text("\n".join(md) + "\n", encoding="utf-8", newline="\n")
    print(f"manufacturers={len(codes)} families={len(fam_list)} models={len(models)} vectors={n_vec} rev={rev[:10]}")
    # readable device list (docs/GERAETE.md) and the summary block in README.md
    subprocess.run([sys.executable, str(ROOT / "tools" / "gen_device_list.py")], check=True)


if __name__ == "__main__":
    sys.exit(main())
