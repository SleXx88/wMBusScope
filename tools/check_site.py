"""Checks the finished website before it goes online (GitHub Actions runs it, a problem stops the deployment).

    python tools/check_site.py dist/site [--external]
"""
import collections, hashlib, html, html.parser, json, pathlib, re, sys, tomllib
import urllib.error, urllib.parse, urllib.request
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parent.parent
BASE = tomllib.loads((ROOT / "website" / "site.toml").read_text(encoding="utf-8"))["base_url"]
MAX_INFO = 8 * 1024  # kMaxInfoBytes in src/core/ota_online.cpp
VOID = {"area", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr"}


class Page(html.parser.HTMLParser):
    def __init__(self, text):
        super().__init__()
        self.ids, self.links, self.res, self.imgs, self.heads, self.meta = [], [], [], [], [], {}
        self.title, self.canonical, self.ld, self.errors, self.lang = "", "", [], [], ""
        self.stack, self.data, self.robots = [], "", ""
        self.names = []
        self.feed(text)
        if self.stack:
            self.errors.append(f"not closed: {[t for t, _ in self.stack]}")

    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        if tag not in VOID:
            self.stack.append((tag, a))
        if "id" in a:
            self.ids.append(a["id"])
        if tag == "html":
            self.lang = a.get("lang")
        elif tag == "a":
            self.links.append(a.get("href", ""))
            self.names.append([a.get("href"), a.get("aria-label", "")])
        elif tag == "img":
            self.imgs.append(a)
            self.res += [a.get("src", "")] + [x.split()[0] for x in a.get("srcset", "").split(",") if x.strip()]
            for t, _ in self.stack[::-1]:
                if t == "a" and self.names:
                    self.names[-1][1] += a.get("alt", "")
        elif tag == "source":
            self.res.append(a.get("srcset", ""))
        elif tag == "script" and a.get("src"):
            self.res.append(a["src"])
        elif tag == "link":
            if a.get("rel") == "canonical":
                self.canonical = a["href"]
            else:
                self.res.append(a["href"])
        elif tag == "meta":
            self.meta[a.get("name") or a.get("property")] = a.get("content")
        if tag in ("title", "h1", "h2", "h3", "h4", "script"):
            self.data = ""

    def handle_data(self, d):
        self.data += d
        if any(t == "a" for t, _ in self.stack) and self.names:
            self.names[-1][1] += d

    def handle_endtag(self, tag):
        if tag in VOID:
            return
        if not self.stack or self.stack[-1][0] != tag:
            self.errors.append(f"</{tag}> does not match {self.stack[-1][0] if self.stack else 'nothing'}")
            while self.stack and self.stack[-1][0] != tag:
                self.stack.pop()
        if not self.stack:
            return
        _, a = self.stack.pop()
        if tag == "title":
            self.title = self.data.strip()
        elif tag in ("h1", "h2", "h3", "h4"):
            self.heads.append((int(tag[1]), self.data.strip()))
        elif tag == "script" and a.get("type") == "application/ld+json":
            try:
                self.ld.append(json.loads(self.data))
            except ValueError as e:
                self.errors.append(f"JSON-LD: {e}")


def main():
    site = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "dist" / "site").resolve()
    bad, warn = [], []
    pages = {}
    for f in sorted(site.rglob("*.html")):
        if not re.match(r"(google[0-9a-f]+|404)\.html$", f.name):
            pages[f.parent.relative_to(site).as_posix().replace(".", "", 1) if f.parent == site else
                  f.parent.relative_to(site).as_posix() + "/"] = Page(f.read_text(encoding="utf-8"))
    titles, descs = collections.defaultdict(list), collections.defaultdict(list)
    inbound = collections.Counter()
    external = set()
    for path, p in pages.items():
        e = lambda msg, path=path: bad.append(f"/{path}: {msg}")
        raw = (site / path / "index.html").read_text(encoding="utf-8")
        for msg in p.errors:
            e(msg)
        if m := re.search(r"\{\{[A-Z_]+\}\}", raw):
            e(f"placeholder {m[0]}")
        if p.lang != "de":
            e("lang is not de")
        desc = p.meta.get("description") or ""
        titles[p.title].append(path)
        descs[desc].append(path)
        if not 15 <= len(p.title) <= 65:
            e(f"title has {len(p.title)} characters: {p.title}")
        if not 70 <= len(desc) <= 165:
            e(f"description has {len(desc)} characters: {desc}")
        if p.canonical != BASE + path or p.meta.get("og:url") != BASE + path:
            e(f"canonical {p.canonical}")
        for k in ("og:title", "og:description", "og:image", "viewport"):
            if not p.meta.get(k):
                e(f"{k} missing")
        img = p.meta.get("og:image", "")
        if not img.startswith(BASE) or not (site / img[len(BASE):]).exists():
            e(f"og:image {img}")
        if [h for h, _ in p.heads].count(1) != 1 or p.heads[0][0] != 1:
            e("needs one h1, as the first heading")
        for (a, _), (b, t) in zip(p.heads, p.heads[1:]):
            if b > a + 1:
                e(f"heading level skipped before „{t}“")
        for d in [i for i, n in collections.Counter(p.ids).items() if n > 1]:
            e(f"id {d} twice")
        if not p.ld:
            e("no JSON-LD")
        for a in p.imgs:
            if not a.get("alt") or not a.get("width") or not a.get("height"):
                e(f"image without alt, width or height: {a.get('src')}")
        for href, name in p.names:
            if not name.strip():
                e(f"link without text: {href}")
        for r in p.res:
            if re.match(r"(https?:)?//", r):
                e(f"loads from another server: {r}")
            elif not (site / path / urllib.parse.unquote(r.split("?")[0])).exists():
                e(f"file missing: {r}")
        for href in p.links:
            if re.match(r"[a-z]+:", href):
                external.add(href)
                continue
            ref, _, frag = href.partition("#")
            target = (site / path / ref).resolve() if ref else site / path
            if target.is_file():
                continue
            if site not in (target, *target.parents) or not (target / "index.html").exists():
                e(f"broken link {href}")
                continue
            to = target.relative_to(site).as_posix() + "/" if target != site else ""
            if ref and not ref.endswith("/"):
                e(f"link causes a redirect: {href}")
            if to != path:
                inbound[to] += 1
            if frag and urllib.parse.unquote(frag) not in pages[to].ids:
                e(f"broken anchor {href}")
    for what, d in (("title", titles), ("description", descs)):
        bad += [f"same {what} on {v}: {k}" for k, v in d.items() if len(v) > 1]
    bad += [f"/{p}: no link leads here" for p in pages if p and not inbound[p]]

    ns = {"s": "http://www.sitemaps.org/schemas/sitemap/0.9"}
    locs = [x.text for x in ET.parse(site / "sitemap.xml").getroot().findall("s:url/s:loc", ns)]
    if sorted(locs) != sorted(BASE + p for p in pages):
        bad.append("sitemap.xml does not match the pages")
    if not (site / "404.html").exists():
        bad.append("404.html missing")

    # Installer and online update: what devices in the field and ESP Web Tools rely on
    info = site / "update.json"
    u = json.loads(info.read_text(encoding="utf-8"))
    if info.stat().st_size > MAX_INFO:
        bad.append("update.json is too large for the firmware")
    if u.get("schema") != 1 or u.get("name") != "wMBusScope" or not u.get("version") or len(u.get("boards", {})) < 10:
        bad.append("update.json: unexpected content")
    for env, b in u["boards"].items():
        f = site / b["file"]
        if not f.exists() or f.stat().st_size != b["size"] or hashlib.sha256(f.read_bytes()).hexdigest() != b["sha256"]:
            bad.append(f"update.json: {env} does not match {b['file']}")
    text = (site / "installation" / "index.html").read_text(encoding="utf-8")
    boards = re.findall(r'<option value="([^"]+)"', text)
    manifests = {m.stem[len("manifest-"):] for m in site.glob("manifest-*.json")}
    if set(boards) != manifests or len(boards) < 10:
        bad.append(f"installer: list {sorted(set(boards) ^ manifests)} does not match the manifests")
    if "'../manifest-'" not in text or not re.search(r'src="\.\./esp-web-tools-[\d.]+/install-button\.js"', text):
        bad.append("installer: script or manifest address changed")
    for b in manifests:
        m = json.loads((site / f"manifest-{b}.json").read_text(encoding="utf-8"))
        if m["version"] != u["version"]:
            bad.append(f"manifest-{b}: other version")
        for part in (x for build in m["builds"] for x in build["parts"]):
            if not (site / part["path"]).exists():
                bad.append(f"manifest-{b}: {part['path']} missing")

    for b in bad:
        print("ERROR", b)
    print(f"{len(pages)} pages, {len(external)} external links, {len(manifests)} manifests, version {u['version']}: "
          f"{len(bad)} errors")
    if "--external" in sys.argv:
        for url in sorted(external):
            # files of this repository are checked by make_site.py, new ones are online only after the push
            if re.match(r"https://github\.com/SleXx88/wMBusScope/(blob|tree|raw)/main/", url):
                continue
            try:
                req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0 (link check)"})
                code = urllib.request.urlopen(req, timeout=30).status
            except urllib.error.HTTPError as ex:
                code = ex.code
            except OSError as ex:
                code = ex
            print(f"{code} {url}")
            if code in (404, 410):
                bad.append(url)
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
