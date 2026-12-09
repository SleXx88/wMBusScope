"""Builds the installer web page (ESP Web Tools) into dist/installer/ from finished release files.

Needs only the files of one release (tools/make_release.py or the assets on GitHub), no PlatformIO.
The complete image is split into bootloader, partition table, boot selection and firmware: written
separately they leave the settings (NVS at 0x9000) untouched, so an update keeps them.

    python tools/make_installer.py [--files dist/<version>] [--out dist/installer]
    python tools/make_installer.py --serve 8000      build, then http://localhost:8000/ for a test
"""
import argparse, base64, functools, hashlib, html, http.server, io, json, os, re, shutil, struct, sys, tarfile
import urllib.request

from make_release import BOARDS, ROOT, version

# Repository of the releases (link in update.json); GitHub Actions sets GITHUB_REPOSITORY.
REPO = os.environ.get("GITHUB_REPOSITORY", "SleXx88/wMBusScope")
# Name in the manifests. Must be the firmware name the device reports over Improv
# (src/api/improv_serial.cpp), otherwise ESP Web Tools treats an update as a new installation.
NAME = "wMBusScope"
TOOLS_VERSION = "10.5.2"
TOOLS_URL = f"https://registry.npmjs.org/esp-web-tools/-/esp-web-tools-{TOOLS_VERSION}.tgz"
TOOLS_SHA512 = "i5qsHv1bnrb/9gmKEN7qIaDTMOMy6OctrgFVXStrU2s79erY2Z7IKydveNk0eDhQTarfwyR4eXspOUIF6kYawg=="
CHIPS = {0: ("ESP32", 0x1000), 9: ("ESP32-S3", 0x0)}  # image chip id -> family, bootloader offset
NVS, NVS_END, APP = 0x9000, 0xE000, 0x10000


def web_tools(out):
    """Pinned ESP Web Tools package, served from the own page instead of a CDN."""
    cache = os.path.join(ROOT, "dist", "cache", f"esp-web-tools-{TOOLS_VERSION}.tgz")
    if os.path.exists(cache):
        data = open(cache, "rb").read()
    else:
        data = urllib.request.urlopen(TOOLS_URL, timeout=60).read()
    if base64.b64encode(hashlib.sha512(data).digest()).decode() != TOOLS_SHA512:
        sys.exit("ESP Web Tools: checksum does not match")
    if not os.path.exists(cache):
        os.makedirs(os.path.dirname(cache), exist_ok=True)
        open(cache, "wb").write(data)
    folder = f"esp-web-tools-{TOOLS_VERSION}"
    os.makedirs(os.path.join(out, folder))
    with tarfile.open(fileobj=io.BytesIO(data)) as t:
        for m in t.getmembers():
            if m.isfile() and (m.name.startswith("package/dist/web/") or m.name == "package/LICENSE"):
                open(os.path.join(out, folder, os.path.basename(m.name)), "wb").write(t.extractfile(m).read())
    return folder


def partitions(table):
    for i in range(0, len(table), 32):
        magic, ptype, sub, off, size, name = struct.unpack_from("<HBBII16s", table, i)
        if magic != 0x50AA:
            return
        yield name.rstrip(b"\0").decode(), ptype, sub, off, size


def trim(data):
    """Without the 0xFF filling at the end (erased flash reads 0xFF), length a multiple of 16."""
    n = len(data.rstrip(b"\xff"))
    return data[:(n + 15) // 16 * 16]


def split(base, files):
    """Family and parts [(suffix, offset, data)] of one board."""
    full = open(os.path.join(files, base + "-komplett.bin"), "rb").read()
    fw = open(os.path.join(files, base + "-firmware.bin"), "rb").read()
    for chip, (family, boot) in CHIPS.items():
        if full[boot] == 0xE9 and struct.unpack_from("<H", full, boot + 12)[0] == chip:
            break
    else:
        sys.exit(f"{base}: unknown chip")
    table = full[0x8000:0x8C00]
    parts = {name: (ptype, sub, off, size) for name, ptype, sub, off, size in partitions(table)}
    if parts["nvs"][2] != NVS or NVS + parts["nvs"][3] != NVS_END or parts["app0"][2] != APP:
        sys.exit(f"{base}: unexpected partition table {parts}")
    if full[APP:APP + len(fw)] != fw or full[NVS:NVS_END].strip(b"\xff"):
        sys.exit(f"{base}: complete image and firmware do not belong together")
    return family, [("bootloader", boot, trim(full[boot:0x8000])), ("partitions", 0x8000, trim(table)),
                    ("boot", NVS_END, full[NVS_END:APP]), ("firmware", APP, fw)]


def check_sums(files):
    for line in open(os.path.join(files, "SHA256SUMS.txt")):
        digest, name = line.split()
        if hashlib.sha256(open(os.path.join(files, name), "rb").read()).hexdigest() != digest:
            sys.exit(f"{name}: checksum does not match")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--files", help="folder with the release files (default dist/<version>)")
    ap.add_argument("--out", default=os.path.join(ROOT, "dist", "installer"))
    ap.add_argument("--serve", type=int, metavar="PORT", help="serve the page on localhost afterwards")
    a = ap.parse_args()
    files = a.files or os.path.join(ROOT, "dist", version())
    vers = {m.group(1) for m in (re.match(r"wmbusscope-(.+?)-(?:" + "|".join(re.escape(b[0]) for b in BOARDS.values()) +
                                          r")-komplett\.bin$", f) for f in os.listdir(files)) if m}
    if len(vers) != 1:
        sys.exit(f"{files}: expected the files of one version, found {sorted(vers)}")
    ver = vers.pop()
    check_sums(files)
    shutil.rmtree(a.out, ignore_errors=True)
    os.makedirs(a.out)
    tools = web_tools(a.out)
    groups = {}  # page entry -> [description, status, builds]; both self-built images share one entry
    updates = {}  # env (= board id in the image descriptor) -> firmware file for the online update
    for env, (name, desc, status) in BOARDS.items():
        base = f"wmbusscope-{ver}-{name}"
        if not os.path.exists(os.path.join(files, base + "-komplett.bin")):
            print(f"not in {files}: {name}")
            continue
        family, parts = split(base, files)
        build = {"chipFamily": family, "parts": []}
        for suffix, off, data in parts:
            open(os.path.join(a.out, f"{base}-{suffix}.bin"), "wb").write(data)
            build["parts"].append({"path": f"{base}-{suffix}.bin", "offset": off})
            if suffix == "firmware":
                updates[env] = {"file": f"{base}-{suffix}.bin", "size": len(data),
                                "sha256": hashlib.sha256(data).hexdigest()}
        key = "eigenbau" if env.startswith("custom_") else name
        g = groups.setdefault(key, ["Selbstgebautes Gerät (ESP32 oder ESP32-S3 mit Funkmodul)" if key == "eigenbau"
                                    else desc, status, []])
        g[2].append(build)
    options = []
    for key in sorted(groups, key=lambda k: k != "eigenbau"):  # stable: the boards keep their order
        desc, status, builds = groups[key]
        # wait time: on the first start the device looks for radio and display before it answers
        json.dump({"name": NAME, "version": ver, "new_install_prompt_erase": True, "new_install_improv_wait_time": 15,
                   "builds": builds}, open(os.path.join(a.out, f"manifest-{key}.json"), "w", newline="\n"), indent=1)
        options.append(f'    <option value="{key}" data-status="{html.escape(status)}">{html.escape(desc)}</option>')
    # Read by the devices for the online update (D59). Field names are the firmware's contract.
    json.dump({"schema": 1, "name": NAME, "version": ver, "prerelease": "-" in ver,
               "release_url": f"https://github.com/{REPO}/releases/tag/v{ver}", "boards": updates},
              open(os.path.join(a.out, "update.json"), "w", newline="\n"), indent=1)
    page = open(os.path.join(ROOT, "installer", "index.html"), encoding="utf-8").read()
    for k, v in {"VERSION": ver, "TOOLS_VERSION": TOOLS_VERSION, "TOOLS": tools, "OPTIONS": "\n".join(options)}.items():
        page = page.replace("{{" + k + "}}", v)
    if re.search(r"{{[A-Z_]+}}", page):
        sys.exit("index.html: placeholder left")
    open(os.path.join(a.out, "index.html"), "w", encoding="utf-8", newline="\n").write(page)
    logo = os.path.join(ROOT, "docs", "logo")
    for src, dst in (("wmbusscope-text.svg", "logo-dunkel.svg"), ("wmbusscope-text-dark.svg", "logo-hell.svg"),
                     ("favicon.ico", "favicon.ico")):
        shutil.copy(os.path.join(logo, src), os.path.join(a.out, dst))
    size = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(a.out) for f in fs)
    print(f"{a.out}: {ver}, {len(groups)} entries, {size / 1e6:.1f} MB")
    if a.serve:
        handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=a.out)
        print(f"http://localhost:{a.serve}/  (end with Ctrl+C)")
        http.server.ThreadingHTTPServer(("127.0.0.1", a.serve), handler).serve_forever()


if __name__ == "__main__":
    main()
