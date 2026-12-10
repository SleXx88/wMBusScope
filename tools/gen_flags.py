#!/usr/bin/env python3
"""Generate the manufacturer status flag tables (bit -> name) of wMBusScope
from the driver descriptions of a wmbusmeters checkout.

Inputs (read only, nothing is executed):
  * <dir>/*.xmq   wmbusmeters drivers/src (one file per driver). Only facts are
    taken over: detection triples (manufacturer, version, type), which data
    record carries the flags (DIF/VIF key or VIF range), the bit masks and the
    flag names. No code or text of wmbusmeters (GPL-3.0) is copied
    (docs/dev/DECISIONS.md D21, D43).

Outputs:
  * lib/wmbus/src/wmbus_flags_data.inc     flash tables for the firmware
  * test/test_catalog/flag_vectors.h       reference telegrams with the flag
                                           names wmbusmeters prints

A flag counts as a battery warning when its name contains "BATT".
Fields that need features the firmware does not implement (combinable VIFE,
calculated values, several lookups on one bit range with templates of
templates) are skipped and listed in the summary.

Usage: python tools/gen_flags.py --xmq PATH/drivers/src --commit SHA
"""
from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
# Drivers with an own decoder in wMBusScope that names these flags already.
OWN = {"ei6500"}
FLAG_VIF_RANGES = {"ErrorFlags": 1, "DigitalInput": 2, "DigitalOutput": 3}


# ---- minimal xmq reader ----------------------------------------------------
def tokens(s: str):
    i, n = 0, len(s)
    while i < n:
        c = s[i]
        if c.isspace():
            i += 1
        elif s.startswith("//", i):
            j = s.find("\n", i)
            i = n if j < 0 else j
        elif s.startswith("/*", i):
            j = s.find("*/", i)
            i = n if j < 0 else j + 2
        elif c in "{}=":
            yield c
            i += 1
        elif c in "'\"":
            j = s.find(c, i + 1)
            if j < 0:
                j = n
            yield ("str", s[i + 1:j])
            i = j + 1
        else:
            j = i
            while j < n and not s[j].isspace() and s[j] not in "{}=":
                j += 1
            yield s[i:j]
            i = j


def parse(s: str):
    toks = list(tokens(s))
    pos = 0

    def val(t):
        return t[1] if isinstance(t, tuple) else t

    def block():
        nonlocal pos
        out = []
        while pos < len(toks):
            t = toks[pos]
            if t == "}":
                pos += 1
                return out
            key = val(t)
            pos += 1
            if pos < len(toks) and toks[pos] == "=":
                pos += 1
                v = val(toks[pos]) if pos < len(toks) else ""
                pos += 1
                out.append((key, v))
            elif pos < len(toks) and toks[pos] == "{":
                pos += 1
                out.append((key, block()))
            else:
                out.append((key, None))
        return out

    return block()


def get(node, key, default=None):
    for k, v in node:
        if k == key:
            return v
    return default


def all_of(node, key):
    return [v for k, v in node if k == key]


def num(s: str) -> int:
    s = s.strip()
    return int(s, 16) if s.lower().startswith("0x") else int(s)


# ---- extraction ------------------------------------------------------------
def lookups_of(field, templates):
    lks = all_of(field, "lookup")
    tname = get(field, "template")
    if not lks and tname and tname in templates:
        lks = all_of(templates[tname], "lookup")
    return lks


def convert_lookup(lk):
    mtype = get(lk, "map_type", "BitToString")
    if mtype not in ("BitToString", "IndexToString"):
        return None, f"map_type {mtype}"
    mask = num(get(lk, "mask_bits", "0xffffffff"))
    maps = []
    for m in all_of(lk, "map"):
        name = get(m, "name", "")
        test = (get(m, "test", "Set") or "Set").lower()
        if get(m, "bit") is not None:
            value = 1 << num(get(m, "bit"))
        else:
            value = num(get(m, "value", "0"))
        maps.append({"name": name, "value": value, "not_set": test == "notset"})
    return {"index": mtype == "IndexToString", "mask": mask & 0xFFFFFFFF,
            "default": get(lk, "default_message", "OK"), "maps": maps}, None


def convert_match(match):
    if match is None:
        return None, "no match block"
    keys = {k for k, _ in match}
    unsupported = keys - {"difvifkey", "vif_range", "measurement_type", "storage_nr"}
    if unsupported:
        return None, "match " + ",".join(sorted(unsupported))
    mt = get(match, "measurement_type", "Instantaneous")
    if mt not in ("Instantaneous", "Any"):
        return None, f"measurement_type {mt}"
    if get(match, "difvifkey"):
        key = get(match, "difvifkey").strip()
        if not re.fullmatch(r"([0-9A-Fa-f]{2}){2,8}", key):
            return None, f"difvifkey {key}"
        return {"kind": 0, "key": bytes.fromhex(key), "storage": 0xFF}, None
    vr = get(match, "vif_range")
    if vr not in FLAG_VIF_RANGES:
        return None, f"vif_range {vr}"
    st = get(match, "storage_nr")
    if st is not None and not re.fullmatch(r"\d+", st.strip()):
        return None, f"storage_nr {st}"
    return {"kind": FLAG_VIF_RANGES[vr], "key": b"", "storage": int(st) if st else 0}, None


def load(xmq_dir: pathlib.Path):
    drivers, skipped, vectors = [], [], []
    for f in sorted(xmq_dir.glob("*.xmq")):
        tree = parse(f.read_text(encoding="utf-8", errors="replace"))
        drv = get(tree, "driver")
        if not drv:
            continue
        name = get(drv, "name", f.stem)
        if name in OWN:
            continue
        mvts = []
        for mvt in all_of(get(drv, "detect", []) or [], "mvt"):
            parts = [p.strip() for p in mvt.split(",")]
            if len(parts) != 3:
                continue
            m = parts[0].upper()
            code = ((ord(m[0]) - 64) << 10) | ((ord(m[1]) - 64) << 5) | (ord(m[2]) - 64)
            ver_any = parts[1] == "*"
            mvts.append((code, 0 if ver_any else int(parts[1], 16), int(parts[2], 16), ver_any))
        fields_node = get(drv, "fields", []) or []
        templates = {get(t, "name"): t for t in all_of(fields_node, "template_field")}
        rules, pct = [], False
        for fld in all_of(fields_node, "field"):
            fname = get(fld, "name", "")
            m = get(fld, "match")
            if get(fld, "display_unit") == "pct" and m and (get(m, "difvifkey") or "").upper().endswith("FD74"):
                pct = True
            lks = lookups_of(fld, templates)
            if not lks:
                continue
            match, why = convert_match(m)
            if not match:
                skipped.append(f"{name}.{fname}: {why}")
                continue
            conv = []
            for lk in lks:
                c, why = convert_lookup(lk)
                if c is None:
                    skipped.append(f"{name}.{fname}: {why}")
                    continue
                conv.append(c)
            if conv:
                rules.append({"field": fname, **match, "lookups": conv})
        if (rules or pct) and mvts:
            drivers.append({"name": name, "mvts": mvts, "rules": rules, "pct": pct})
        # reference telegrams: expected text of every flag field
        if rules:
            for t in all_of(get(drv, "tests", []) or [], "test"):
                tel = (get(t, "telegram") or "").replace("_", "").replace("|", "").strip()
                args = (get(t, "args") or "").split()
                key = args[3] if len(args) >= 4 else "NOKEY"
                try:
                    js = json.loads(get(t, "json") or "{}")
                except json.JSONDecodeError:
                    continue
                if not re.fullmatch(r"[0-9A-Fa-f]+", tel) or key.upper() != "NOKEY":
                    continue
                for r in rules:
                    if r["field"] in js and isinstance(js[r["field"]], str):
                        vectors.append((name, tel.upper(), r["field"], js[r["field"]]))
    return drivers, skipped, vectors


def c_str(s: str) -> str:
    return json.dumps(s, ensure_ascii=True)


def emit(drivers, commit, out: pathlib.Path):
    maps, lookups, rules, drv_rows, mvt_rows = [], [], [], [], []
    for di, d in enumerate(drivers):
        first_rule = len(rules)
        for r in d["rules"]:
            first_lk = len(lookups)
            batt = False
            for lk in r["lookups"]:
                first_map = len(maps)
                for m in lk["maps"]:
                    b = "BATT" in m["name"].upper()
                    batt |= b
                    maps.append((m["value"], m["name"], m["not_set"], b))
                lookups.append((lk["mask"], lk["index"], lk["default"], first_map, len(lk["maps"])))
            rules.append((r["field"], r["kind"], r["key"], r["storage"], first_lk, len(r["lookups"]), batt))
        drv_rows.append((d["name"], first_rule, len(d["rules"]), d["pct"]))
        for code, ver, typ, ver_any in d["mvts"]:
            mvt_rows.append((code, typ, ver, ver_any, di))
    mvt_rows.sort()
    L = [f"// GENERATED by tools/gen_flags.py - do not edit.",
         f"// Flag names and bit masks: wmbusmeters drivers/src/*.xmq @ {commit[:10]} (facts only, D21/D43).",
         f"constexpr size_t kFlagMapCount = {len(maps)};",
         "const FlagMap kFlagMaps[kFlagMapCount] = {"]
    L += [f"    {{0x{v:08X}u, {c_str(n)}, {int(ns)}, {int(b)}}}," for v, n, ns, b in maps]
    L += ["};", f"constexpr size_t kFlagLookupCount = {len(lookups)};", "const FlagLookup kFlagLookups[kFlagLookupCount] = {"]
    L += [f"    {{0x{mk:08X}u, {int(ix)}, {c_str(df)}, {fm}, {nm}}}," for mk, ix, df, fm, nm in lookups]
    L += ["};", f"constexpr size_t kFlagRuleCount = {len(rules)};", "const FlagRule kFlagRules[kFlagRuleCount] = {"]
    for fld, kind, key, st, fl, nl, b in rules:
        kb = ", ".join(f"0x{x:02X}" for x in key) or "0"
        L.append(f"    {{{c_str(fld)}, {kind}, {len(key)}, {{{kb}}}, {st}, {fl}, {nl}, {int(b)}}},")
    L += ["};", f"constexpr size_t kFlagDriverCount = {len(drv_rows)};", "const FlagDriver kFlagDrivers[kFlagDriverCount] = {"]
    L += [f"    {{{c_str(n)}, {fr}, {nr}, {int(p)}}}," for n, fr, nr, p in drv_rows]
    L += ["};", f"constexpr size_t kFlagMvtCount = {len(mvt_rows)};", "// sorted by manufacturer, type, version",
          "const FlagMvt kFlagMvts[kFlagMvtCount] = {"]
    L += [f"    {{0x{c:04X}, 0x{t:02X}, 0x{v:02X}, {int(a)}, {di}}}," for c, t, v, a, di in mvt_rows]
    L += ["};", ""]
    out.write_text("\n".join(L), encoding="utf-8", newline="\n")
    return len(maps), len(lookups), len(rules)


def emit_vectors(vectors, commit, out: pathlib.Path):
    L = ["// GENERATED by tools/gen_flags.py - do not edit.",
         f"// Public test telegrams of wmbusmeters @ {commit[:10]} (drivers/src/*.xmq) and the text",
         "// wmbusmeters prints for their flag fields (compared word by word, TPL status words ignored).",
         "struct FlagVector { const char* driver; const char* hex; const char* field; const char* expect; };",
         "static const FlagVector kFlagVectors[] = {"]
    L += [f"    {{{c_str(d)}, {c_str(h)}, {c_str(f)}, {c_str(e)}}}," for d, h, f, e in vectors]
    L += ["};", ""]
    out.write_text("\n".join(L), encoding="utf-8", newline="\n")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--xmq", required=True, type=pathlib.Path)
    ap.add_argument("--commit", required=True)
    a = ap.parse_args()
    drivers, skipped, vectors = load(a.xmq)
    nm, nl, nr = emit(drivers, a.commit, ROOT / "lib" / "wmbus" / "src" / "wmbus_flags_data.inc")
    emit_vectors(vectors, a.commit, ROOT / "test" / "test_catalog" / "flag_vectors.h")
    batt = sum(1 for d in drivers if any("BATT" in m["name"].upper() for r in d["rules"] for lk in r["lookups"] for m in lk["maps"]))
    print(f"{len(drivers)} drivers, {nr} rules, {nl} lookups, {nm} flag names, {batt} drivers with battery flags,"
          f" {sum(d['pct'] for d in drivers)} with battery percent, {len(vectors)} test vectors")
    for s in skipped:
        print("  skipped", s)


if __name__ == "__main__":
    sys.exit(main())
