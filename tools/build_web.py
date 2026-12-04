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
        data = files.pop(name)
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
        print(f"{name:26s} {len(data):7d} -> {len(gz):6d} bytes")
    print(f"total {total} bytes in {OUT.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
