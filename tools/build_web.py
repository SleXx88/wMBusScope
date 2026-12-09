#!/usr/bin/env python3
"""Build the web interface from web/ and docs/openapi.yaml.

Since 1.0.0-beta.7 the web interface is part of the firmware (D58): the
PlatformIO extra script tools/pio_web_embed.py calls assets() and compiles the
result into the image, so one file updates firmware and web interface
together, also over the network.

Two variants: the boards with fixed pins, and self-built hardware, which also
contains the setup pages web/hardware.js (radio module, part of the app) and
web/setup.html (open setup WLAN).

* Every asset is stored gzip-compressed only and served with
  Content-Encoding: gzip.
* docs/openapi.yaml is converted to openapi.json and checked for consistency
  with the route table in src/api/http_api.cpp (every route documented and
  vice versa).

Usage:  python tools/build_web.py     (checks and sizes; the build embeds it)
"""
from __future__ import annotations

import gzip
import hashlib
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
WEB = ROOT / "web"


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



def load_spec() -> dict:
    import yaml  # PyYAML, part of the PlatformIO Python environment
    return yaml.safe_load((ROOT / "docs" / "openapi.yaml").read_text(encoding="utf-8"))


def assets(spec: dict, hardware: bool) -> dict[str, bytes]:
    """Served path (without leading /) -> gzip-compressed content."""
    files = {p.name: p.read_bytes() for p in WEB.iterdir() if p.is_file()}
    files["openapi.json"] = json.dumps(spec, separators=(",", ":")).encode()
    page = files.pop("hardware.js")
    if hardware:
        files["app.js"] += b"\n" + page
    else:
        del files["setup.html"]
    # Versioned asset names (a/app.<hash>.js): the firmware serves /a/ with
    # "Cache-Control: immutable", index.html stays no-cache and references the
    # current names. A reload then needs no request for the large app.js.
    html = files.pop("index.html").decode("utf-8")
    # The stylesheet is inlined (0.9.15): index.html then is the only transfer
    # before app.js.
    css = files.pop("app.css").decode("utf-8")
    link = '<link rel="stylesheet" href="app.css" onerror="msRetry()">'
    if html.count(link) != 1 or "</style" in css:
        raise ValueError(f"index.html: expected exactly one {link}")
    html = html.replace(link, "<style>" + css + "</style>")
    for name in ("app.js",):
        data = strip_comment_lines(files.pop(name).decode("utf-8")).encode("utf-8")
        stem, ext = name.rsplit(".", 1)
        versioned = f"a/{stem}.{hashlib.sha256(data).hexdigest()[:10]}.{ext}"
        attr = "src" if ext == "js" else "href"
        old = f'{attr}="{name}"'
        if html.count(old) != 1:
            raise ValueError(f"index.html: expected exactly one {old}")
        html = html.replace(old, f'{attr}="{versioned}"')
        files[versioned] = data
    files["index.html"] = html.encode("utf-8")
    return {name: gzip.compress(data, compresslevel=9, mtime=0)  # reproducible
            for name, data in sorted(files.items())}


def main() -> int:
    try:
        spec = load_spec()
    except ImportError:
        print("PyYAML missing: python -m pip install pyyaml", file=sys.stderr)
        return 2
    problems = check_routes(spec)
    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1
    for label, hardware in (("boards", False), ("self-built", True)):
        files = assets(spec, hardware)
        for name, gz in files.items():
            print(f"{name:26s} {len(gz):6d} bytes gzip")
        print(f"{label}: {sum(len(g) for g in files.values())} bytes in the firmware\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
