#!/usr/bin/env python3
"""Build the LittleFS image content (data/www) from web/ and docs/openapi.yaml.

* Every asset is stored gzip-compressed only (ESPAsyncWebServer serves
  <file>.gz transparently with Content-Encoding: gzip).
* docs/openapi.yaml is converted to openapi.json and checked for consistency
  with the route table in src/api/http_api.cpp (every route documented and
  vice versa).

Usage:  python tools/build_web.py           (then: pio run -t uploadfs)
"""
from __future__ import annotations

import gzip
import hashlib
import json
import pathlib
import re
import shutil
import sys

# Smallest LittleFS partition of all boards: 128 KB (min_spiffs.csv, T3 V1.x).
FS_BYTES = 0x20000
FS_BLOCK = 4096
# Blocks LittleFS needs beyond the file data (copy-on-write of a directory
# commit while writing); found with mklittlefs: an estimate of 30 is the most
# that still fits into 32 blocks.
FS_RESERVED = 2
# Warn when fewer blocks than this stay free (room for the next text changes).
FS_SPARE_WARN = 2

ROOT = pathlib.Path(__file__).resolve().parent.parent
WEB = ROOT / "web"
OUT = ROOT / "data" / "www"


def check_routes(spec: dict) -> list[str]:
    src = (ROOT / "src" / "api" / "http_api.cpp").read_text(encoding="utf-8")
    routes = set()
    for m, p in re.findall(r'\{HTTP_(GET|POST|PUT|DELETE), "([^"]+)", "[^"]+"\}', src):
        routes.add((m.lower(), p))
    routes.add(("get", "/openapi.json"))
    documented = set()
    for path, item in spec.get("paths", {}).items():
        for method in ("get", "post", "put", "delete"):
            if method in item:
                documented.add((method, path))
    problems = []
    for r in sorted(routes - documented):
        problems.append(f"route not documented in openapi.yaml: {r[0].upper()} {r[1]}")
    for r in sorted(documented - routes):
        problems.append(f"documented but not implemented: {r[0].upper()} {r[1]}")
    return problems


def strip_comment_lines(js: str) -> str:
    """Drop lines that hold only a // comment (saves ~1.3 KB gzip).

    Only whole lines are removed, never the rest of a code line, so strings
    and regular expressions stay intact. app.js has no template literal line
    that starts with //.
    """
    return "\n".join(l for l in js.split("\n") if not re.match(r"\s*//", l))


def ctz(n: int) -> int:
    return (n & -n).bit_length() - 1


def lfs_blocks(size: int) -> int:
    """Blocks of a LittleFS file (CTZ skip list: block i > 0 starts with
    ctz(i) + 1 pointers of 4 bytes). Files up to 256 bytes are inlined."""
    if size <= 256:
        return 0
    blocks, cap = 0, 0
    while cap < size:
        cap += FS_BLOCK if blocks == 0 else FS_BLOCK - 4 * (ctz(blocks) + 1)
        blocks += 1
    return blocks


def main() -> int:
    try:
        import yaml
    except ImportError:
        print("PyYAML missing: python -m pip install pyyaml", file=sys.stderr)
        return 2
    spec = yaml.safe_load((ROOT / "docs" / "openapi.yaml").read_text(encoding="utf-8"))
    problems = check_routes(spec)
    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    total = 0
    blocks = 2 * 2  # directory pairs: root (with superblock) and a/
    files = {p.name: p.read_bytes() for p in WEB.iterdir() if p.is_file()}
    files["openapi.json"] = json.dumps(spec, separators=(",", ":")).encode()
    # Versioned asset names (a/app.<hash>.js): the firmware serves /a/ with
    # "Cache-Control: immutable", index.html stays no-cache and references the
    # current names. A reload then needs no request for the large app.js.
    (OUT / "a").mkdir()
    html = files.pop("index.html").decode("utf-8")
    # The stylesheet is inlined (0.9.15): on boards without PSRAM every file
    # transfer of the web server holds ~9.6 KB of heap, app.js and app.css in
    # parallel came close to running out of memory. index.html then is the only
    # transfer before app.js.
    css = files.pop("app.css").decode("utf-8")
    link = '<link rel="stylesheet" href="app.css" onerror="msRetry()">'
    if html.count(link) != 1 or "</style" in css:
        print(f"index.html: expected exactly one {link}", file=sys.stderr)
        return 1
    html = html.replace(link, "<style>" + css + "</style>")
    for name in ("app.js",):
        data = strip_comment_lines(files.pop(name).decode("utf-8")).encode("utf-8")
        stem, ext = name.rsplit(".", 1)
        versioned = f"a/{stem}.{hashlib.sha256(data).hexdigest()[:10]}.{ext}"
        attr = "src" if ext == "js" else "href"
        old = f'{attr}="{name}"'
        if html.count(old) != 1:
            print(f"index.html: expected exactly one {old}", file=sys.stderr)
            return 1
        html = html.replace(old, f'{attr}="{versioned}"')
        files[versioned] = data
    files["index.html"] = html.encode("utf-8")
    for name, data in sorted(files.items()):
        gz = gzip.compress(data, compresslevel=9, mtime=0)  # reproducible
        (OUT / (name + ".gz")).write_bytes(gz)
        total += len(gz)
        blocks += lfs_blocks(len(gz))
        print(f"{name:26s} {len(data):7d} -> {len(gz):6d} bytes")
    print(f"total {total} bytes in {OUT.relative_to(ROOT)}")
    usable = FS_BYTES // FS_BLOCK - FS_RESERVED
    print(f"LittleFS estimate: {blocks} of {usable} usable blocks (smallest partition, 128 KB)")
    if blocks > usable:
        print("web files do not fit into the 128 KB file system of the T3: "
              "make them smaller", file=sys.stderr)
        return 1
    if usable - blocks < FS_SPARE_WARN:
        print(f"warning: only {usable - blocks} block(s) of 4 KB left in the "
              "128 KB file system", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
