"""Builds the project website (GitHub Pages) into dist/site/: pages, device pages, installer, online update.

Texts come from README.md and docs/, devices from docs/compat/catalog.json, firmware and version from the
files of one release. website/site.toml only lists the pages with their titles and descriptions.
How it works and what to maintain: docs/dev/WEBSITE.md

    python -m pip install -r website/requirements.txt
    python tools/make_site.py [--files dist/<version>] [--out dist/site] [--serve 8000]
    python tools/check_site.py dist/site
"""
import argparse, collections, datetime, functools, hashlib, html, http.server, json, os, pathlib, posixpath, re
import shutil, subprocess, sys, tomllib, urllib.parse

from markdown_it import MarkdownIt
from PIL import Image

import gen_device_list as devices
import make_installer
from make_release import version

ROOT = pathlib.Path(__file__).resolve().parent.parent
WEB = ROOT / "website"
NAV = ["funktionen/", "zaehler/", "hardware/", "home-assistant/", "gehaeuse/", "faq/"]
FOOTER = [
    ("Loslegen", ["installation/", "einrichtung/", "hardware/", "hardware/eigenbau/", "gehaeuse/", "faq/"]),
    ("Zähler", ["zaehler/", "zaehler/wasserzaehler/", "zaehler/waermemengenzaehler/", "zaehler/heizkostenverteiler/",
                "zaehler/einrichten/", "wireless-mbus/"]),
    ("Auswerten und anbinden", ["funktionen/", "verbrauch-und-kosten/", "home-assistant/", "mqtt/", "modbus-tcp/",
                                "email-berichte/", "schnittstellen/", "sicherung/"]),
]
MAKER = {"Qundis": "QUNDIS", "Ista": "ista"}  # spelling on the website
TYPES = {0x02: "Strom", 0x03: "Gas", 0x04: "Wärme", 0x06: "Warmwasser", 0x07: "Wasser", 0x08: "Heizkostenverteiler",
         0x0A: "Kälte (Rücklauf)", 0x0B: "Kälte (Vorlauf)", 0x0C: "Wärme (Vorlauf)", 0x0D: "Wärme und Kälte",
         0x15: "Heißwasser", 0x16: "Kaltwasser", 0x17: "Warm- und Kaltwasser", 0x18: "Druck", 0x1A: "Rauchwarnmelder",
         0x1B: "Raumsensor", 0x37: "Funkaufsatz am Zähler"}
LEVEL = {6: "mit echtem Gerät geprüft", 5: "mit Testtelegrammen geprüft", 4: "Decoder ungeprüft", 3: "nur erkannt"}
DRIVER = {"oms": "allgemeiner Decoder nach OMS (EN 13757-3)", "qds_walkby": "eigener Decoder für QUNDIS",
          "techem_mkradio3": "eigener Decoder für Techem", "techem_mkradio4": "eigener Decoder für Techem",
          "techem_fhkv3": "eigener Decoder für Techem", "ei_smoke": "eigener Decoder für Ei Electronics",
          "diehl_izar": "eigener Decoder für Diehl IZAR"}
SINGULAR = {"Wärme und Kältezähler": "Wärmezähler", "Sensoren und Sonstiges": "Sensor"}
MARKS = {"✅": ("yes", "ja", "✓"), "❌": ("no", "nein", "✕"), "⚠️": ("part", "eingeschränkt", "⚠"),
         "🌐": ("part", "über den Browser", "🌐")}
ALERTS = {"NOTE": ("Hinweis", ""), "TIP": ("Tipp", ""), "IMPORTANT": ("Wichtig", " warn"),
          "WARNING": ("Achtung", " warn"), "CAUTION": ("Achtung", " warn")}
esc = functools.partial(html.escape, quote=True)
md = MarkdownIt("commonmark", {"html": True}).enable(["table", "strikethrough"])


def fail(msg):
    sys.exit(f"make_site: {msg}")


def slug_github(text, seen):
    s = re.sub(r"[^\w\- ]", "", text.strip().lower()).replace(" ", "-")
    n = seen.get(s)
    seen[s] = 0 if n is None else n + 1
    return s if n is None else f"{s}-{n + 1}"


def slug_path(text):
    for a, b in (("ä", "ae"), ("ö", "oe"), ("ü", "ue"), ("ß", "ss"), ("+", " ")):
        text = text.lower().replace(a, b)
    return re.sub(r"[^a-z0-9]+", "-", text).strip("-")


def plain(markup):
    return re.sub(r"\s+", " ", html.unescape(re.sub(r"<[^>]+>", "", markup))).strip()


# ---- Markdown sources -------------------------------------------------------------------------------

def sections(text):
    """[(title or None, markdown)] split at headings of level 2, without the H1 and the back link."""
    text = re.sub(r"\A#\s.*\n", "", text.lstrip())
    text = re.sub(r"(?m)^\[← .*\]\(.*\)\n", "", text, count=1)
    out, title, buf, code = [], None, [], False
    for line in text.split("\n"):
        code ^= line.startswith("```")
        if line.startswith("## ") and not code:
            out.append((title, "\n".join(buf)))
            title, buf = line[3:].strip(), []
        buf.append(line)
    return out + [(title, "\n".join(buf))]


def pick(src):
    text = (ROOT / src["file"]).read_text(encoding="utf-8")
    secs = sections(text)
    if "sections" in src:
        have = {t for t, _ in secs}
        if missing := [s for s in src["sections"] if s not in have]:
            fail(f"{src['file']}: section {missing} not found")
        secs = [next(s for s in secs if s[0] == t) for t in src["sections"]]
    return [s for s in secs if s[0] not in src.get("skip", [])]


def alerts(text):
    """GitHub alerts (> [!NOTE]) to boxes."""
    def box(m):
        title, cls = ALERTS[m[1]]
        body = re.sub(r"(?m)^> ?", "", m[2])
        return f'<div class="hint{cls}" role="note">\n<p class="hint-title">{title}</p>\n\n{body}\n\n</div>\n'
    return re.sub(r"(?m)^> \[!(\w+)\]\n((?:>.*(?:\n|\Z))+)", box, text)


# ---- Site -------------------------------------------------------------------------------------------

class Site:
    def __init__(self, out):
        self.out = out
        self.cfg = tomllib.loads((WEB / "site.toml").read_text(encoding="utf-8"))
        self.base, self.repo = self.cfg["base_url"], self.cfg["repo_url"]
        self.pages = {}     # path -> dict(label, title, parent)
        self.doc_page = {}  # repository file -> page that shows it
        self.anchor = {}    # (file, anchor) -> (page, anchor on the page)
        self.images = {}    # (repository file, width) -> name
        self.sitemap = []
        self.css = hashlib.sha256((WEB / "site.css").read_bytes()).hexdigest()[:8]
        self.js = hashlib.sha256((WEB / "site.js").read_bytes()).hexdigest()[:8]

    # -- helpers

    def rel(self, page, target):
        """Relative link, so that the site also runs on localhost."""
        depth = page.count("/")
        return "../" * depth + target or "./"

    @functools.lru_cache(maxsize=None)
    def modified(self, *files):
        """Date of the last commit that touched the sources (needs the full history in CI)."""
        r = subprocess.run(["git", "log", "-1", "--format=%cs", "--", *files], cwd=ROOT, capture_output=True, text=True)
        return r.stdout.strip() if r.returncode == 0 else ""

    def image(self, page, file, alt, sizes, widths=(480, 800, 1366), eager=False, cls=""):
        src = ROOT / file
        if not src.exists():
            fail(f"{page}: image {file} missing")
        with Image.open(src) as im:
            w0, h0 = im.size
            use = sorted({min(w, w0) for w in widths})
            for w in use:
                if (file, w) not in self.images:
                    name = f"bilder/{slug_path(pathlib.Path(file).stem)}-{w}.webp"
                    if name in self.images.values():
                        fail(f"two images named {name}")
                    self.images[file, w] = name
                    (self.out / "bilder").mkdir(exist_ok=True)
                    im.convert("RGB").resize((w, round(h0 * w / w0)), Image.LANCZOS).save(
                        self.out / name, "WEBP", quality=82, method=6)
        names = [(self.rel(page, self.images[file, w]), w) for w in use]
        extra = ' fetchpriority="high"' if eager else ' loading="lazy" decoding="async"'
        return (f'<img src="{names[-1][0]}" srcset="{", ".join(f"{n} {w}w" for n, w in names)}" sizes="{sizes}" '
                f'width="{use[-1]}" height="{round(h0 * use[-1] / w0)}" alt="{esc(alt)}"'
                f'{f" class={chr(34)}{cls}{chr(34)}" if cls else ""}{extra}>')

    def link(self, page, href, file):
        """Link of a source file -> link on the website, or to GitHub if the site has no such page."""
        if href.startswith(self.base):
            href = "/" + href[len(self.base):]
        if href.startswith("/"):
            path, _, frag = href[1:].partition("#")
            if path and path not in self.pages:
                fail(f"{page}: link to unknown page {href}")
            return self.rel(page, path) + (f"#{frag}" if frag else "")
        if re.match(r"[a-z]+:", href):
            return href
        path, _, frag = href.partition("#")
        frag = urllib.parse.unquote(frag)
        target = posixpath.normpath(posixpath.join(posixpath.dirname(file), path)) if path else file
        if frag and (target, frag) in self.anchor:
            to, frag = self.anchor[target, frag]
            return f"#{frag}" if to == page else f"{self.rel(page, to)}#{frag}"
        if target in self.doc_page:
            return self.rel(page, self.doc_page[target])
        if not (ROOT / target).exists():
            fail(f"{file}: link to missing file {href}")
        kind = "tree" if (ROOT / target).is_dir() else "blob"
        return f"{self.repo}/{kind}/main/{target}" + (f"#{frag}" if frag else "")

    def render(self, page, text, file, ids=None):
        """Markdown -> HTML with anchors, links, responsive images and accessible tables."""
        tokens = md.parse(alerts(text))
        seen = ids if ids is not None else {}
        for i, t in enumerate(tokens):
            if t.type == "heading_open":
                t.attrSet("id", slug_github(plain(md.renderer.render(tokens[i + 1:i + 2], md.options, {})), seen))
        out = md.renderer.render(tokens, md.options, {})

        def img(m):
            a = dict(re.findall(r'([\w-]+)="([^"]*)"', m[0]))
            src = posixpath.normpath(posixpath.join(posixpath.dirname(file), urllib.parse.unquote(a["src"])))
            if src.endswith(".svg"):  # inline, so that site.js can stop the animation and jump to a step
                return re.sub(r"<!--.*?-->\n?", "", (ROOT / src).read_text(encoding="utf-8"), flags=re.S).strip()
            w =int(a["width"]) if a.get("width", "").isdigit() else 0
            widths, sizes = ((w, 2 * w), f"{w}px") if w else ((480, 800, 1366), "(max-width: 840px) 92vw, 800px")
            tag = self.image(page, src, html.unescape(a.get("alt", "")), sizes, widths)
            return tag.replace("<img ", f'<img style="width:{w}px" ', 1) if w else tag
        out = re.sub(r"<img [^>]*>", img, out)
        out = re.sub(r'<a href="([^"]*)"', lambda m: f'<a href="{esc(self.link(page, html.unescape(m[1]), file))}"', out)
        out = re.sub(r' style="text-align:(\w)\w*"', r' class="\1"', out).replace(' class="l"', "")
        out = re.sub(r"<thead>\s*<tr>(?:\s*<th[^>]*></th>)+\s*</tr>\s*</thead>", "", out)
        # animated graphic with its numbered steps next to it
        out = re.sub(r"<p>(<svg .*?</svg>)</p>\s*(<ol>.*?</ol>)", r'<div class="flow">\n<figure>\1</figure>\n\2\n</div>',
                     out, flags=re.S)
        return marks(tables(out))

    # -- output

    def footer(self, page):
        cols = []
        for title, paths in FOOTER:
            items = "".join(f'<li><a href="{self.rel(page, p)}">{esc(self.pages[p]["label"])}</a></li>' for p in paths)
            cols.append(f"<div><h2>{title}</h2><ul>{items}</ul></div>")
        cols.append(f'<div><h2>Projekt</h2><ul><li><a href="{self.repo}">GitHub</a></li>'
                    f'<li><a href="{self.repo}/blob/main/CHANGELOG.md">Änderungen</a></li>'
                    f'<li><a href="{self.repo}/issues">Fehler melden</a></li>'
                    f'<li><a href="{self.repo}/blob/main/LICENSE">Lizenz GPL-3.0-or-later</a></li>'
                    f'<li><a href="{self.cfg["support_url"]}">Buy Me a Coffee</a></li></ul></div>')
        return ('<nav class="groups" aria-label="Alle Seiten">' + "".join(cols) + "</nav>"
                f'<p class="small">wMBusScope {esc(self.version)}. Diese Website setzt keine Cookies und bindet nichts von '
                'anderen Servern ein. Sie liegt bei GitHub Pages, GitHub sieht beim Aufruf deine IP-Adresse.</p>'
                '<p class="small">Herstellernamen dienen nur der Zuordnung der Geräte. wMBusScope steht in keiner '
                "Verbindung zu den genannten Herstellern oder Messdiensten.</p>")

    def crumbs(self, page):
        trail, p = [], page
        while p:
            trail.insert(0, p)
            p = self.pages[p].get("parent", "")
        return trail

    def write(self, page, title, description, content, *, files=(), graph=(), image=None, article=False, head="",
              index=True):
        url = self.base + page
        image = image or "website/og.png"
        if image == "website/og.png":
            og, size = "og.png", (1200, 630)
        else:
            with Image.open(ROOT / image) as im:
                size = im.size
            og = "bilder/" + slug_path(pathlib.Path(image).stem) + "-og.png"
            if not (self.out / og).exists():
                (self.out / "bilder").mkdir(exist_ok=True)
                shutil.copy(ROOT / image, self.out / og)
        modified = self.modified(*files) if files else ""
        site = {"@type": "WebSite", "@id": self.base + "#website", "url": self.base, "name": "wMBusScope",
                "inLanguage": "de"}
        node = {"@type": "TechArticle" if article else "WebPage", "@id": url + "#seite", "url": url,
                "name": title, "description": description, "inLanguage": "de", "isPartOf": {"@id": site["@id"]}}
        if article:
            node |= {"headline": plain(re.search(r"<h1>(.*?)</h1>", content)[1]), "image": self.base + og,
                     "author": {"@type": "Person", "name": self.cfg["author"], "url": self.repo.rsplit("/", 1)[0]}}
        if modified:
            node["dateModified"] = modified
        data = [site, node, *graph]
        trail = self.crumbs(page) if page in self.pages else []
        crumbs = ""
        if trail:
            data.append({"@type": "BreadcrumbList", "itemListElement": [
                {"@type": "ListItem", "position": i + 1, "name": n, "item": self.base + p}
                for i, (n, p) in enumerate([("Startseite", "")] + [(self.pages[p]["label"], p) for p in trail])]})
            items = [f'<li><a href="{self.rel(page, "")}">Startseite</a></li>']
            items += [f'<li><a href="{self.rel(page, p)}">{esc(self.pages[p]["label"])}</a></li>' for p in trail[:-1]]
            items.append(f'<li aria-current="page">{esc(self.pages[trail[-1]]["label"])}</li>')
            crumbs = f'<div class="wrap"><nav class="crumbs" aria-label="Brotkrumen"><ol>{"".join(items)}</ol></nav></div>\n'
        tags = [f'<link rel="canonical" href="{url}">' if index else '<meta name="robots" content="noindex">',
                '<meta property="og:site_name" content="wMBusScope">', '<meta property="og:locale" content="de_DE">',
                f'<meta property="og:type" content="{"article" if article else "website"}">',
                f'<meta property="og:title" content="{esc(title)}">',
                f'<meta property="og:description" content="{esc(description)}">',
                f'<meta property="og:url" content="{url}">', f'<meta property="og:image" content="{self.base}{og}">',
                f'<meta property="og:image:width" content="{size[0]}">',
                f'<meta property="og:image:height" content="{size[1]}">',
                '<meta name="twitter:card" content="summary_large_image">']
        if not page and index and self.cfg["google_site_verification"]:
            tags.append(f'<meta name="google-site-verification" content="{esc(self.cfg["google_site_verification"])}">')
        if index:
            ld = json.dumps({"@context": "https://schema.org", "@graph": data}, ensure_ascii=False).replace("</", "<\\/")
            tags.append(f'<script type="application/ld+json">{ld}</script>')
            self.sitemap.append((url, modified))
        if head:
            tags.append(head)
        nav = []
        for p in NAV:
            here = ' aria-current="page"' if p == page else ' aria-current="true"' if page.startswith(p) else ""
            nav.append(f'      <a href="{self.rel(page, p)}"{here}>{esc(self.pages[p]["label"])}</a>')
        nav.append(f'      <a href="{self.repo}">GitHub</a>')
        here = ' aria-current="page"' if page == "installation/" else ""
        nav.append(f'      <a class="cta" href="{self.rel(page, "installation/")}"{here}>Installieren</a>')
        root = self.rel(page, "") if page else ""
        values = {"TITLE": esc(title), "DESCRIPTION": esc(description), "HEAD": "\n".join(tags), "NAV": "\n".join(nav),
                  "ROOT": root, "HOME": root or "./", "CSS_HASH": self.css, "JS_HASH": self.js,
                  "FOOTER": self.footer(page), "CONTENT": crumbs + content}
        text = (WEB / "page.html").read_text(encoding="utf-8")
        for k, v in values.items():
            text = text.replace("{{" + k + "}}", v)
        if not index:  # 404 page: served for any address, so nothing may be relative
            text = re.sub(r'(href|src|srcset)="(?!https?:|#|data:|/)(\./)?', rf'\1="{self.base}', text)
        name = self.out / page / "index.html" if index else self.out / "404.html"
        name.parent.mkdir(parents=True, exist_ok=True)
        name.write_text(text, encoding="utf-8", newline="\n")


def tables(text):
    """Scrollable and reachable with the keyboard; the first column of data tables stays plain cells."""
    return text.replace("<table>", '<div class="table" role="region" aria-label="Tabelle" tabindex="0"><table>') \
               .replace("</table>", "</table></div>").replace("<th>", '<th scope="col">') \
               .replace('<th class="', '<th scope="col" class="')


def marks(text):
    for ch, (cls, label, show) in MARKS.items():
        text = text.replace(ch, f'<span class="{cls}" role="img" aria-label="{label}">{show}</span>')
    return text


def toc(content):
    heads = re.findall(r'<h2 id="([^"]+)">(.*?)</h2>', content, re.S)
    if len(heads) < 3:
        return ""
    items = "".join(f'<li><a href="#{i}">{esc(re.sub(r" \(neu in .*\)$", "", plain(t)))}</a></li>' for i, t in heads)
    return f'<details class="toc"><summary>Auf dieser Seite</summary><ul>{items}</ul></details>\n'


def layout(h1, content, with_toc=True, wide=False):
    t = toc(content) if with_toc else ""
    cls = "cols has-toc" if t else "cols wide" if wide else "cols"
    return (f'<article class="wrap page">\n<h1>{esc(h1)}</h1>\n<div class="{cls}">\n{t}<div class="text">\n{content}\n'
            "</div></div></article>")


# ---- Pages from the documentation -------------------------------------------------------------------

def gallery(site, page, file, title):
    """docs/bilder.md: rows of images and rows of captions."""
    text = (ROOT / file).read_text(encoding="utf-8")
    figs, pending = [], []
    for line in text.split("\n"):
        if not line.startswith("|") or set(line) <= set("|- "):
            continue
        cells = [c.strip() for c in line.strip("|").split("|")]
        found = [re.match(r"!\[(.*?)\]\((.*?)\)", c) for c in cells]
        if any(found):
            pending = found
        else:
            figs += [(m[2], m[1], cap or m[1]) for m, cap in zip(pending, cells) if m]
    phone = [(m[1], m[2], m[2]) for m in re.finditer(r'<img src="([^"]+)"[^>]*alt="([^"]+)"', text)]
    if len(figs) < 10 or not phone:
        fail(f"{file}: layout not understood ({len(figs)} images, {len(phone)} phone)")
    out = [f'<h2 id="bilder">{title}</h2>']
    for cls, items, sizes, widths in (("gallery", figs, "(max-width: 720px) 92vw, 380px", (480, 800, 1366)),
                                      ("gallery phone", phone, "(max-width: 480px) 92vw, 240px", (260, 520, 780))):
        out.append(f'<div class="{cls}">')
        for src, alt, cap in items:
            name = posixpath.join(posixpath.dirname(file), src)
            tag = site.image(page, name, alt, sizes, widths)
            big = site.rel(page, site.images[name, max(w for f, w in site.images if f == name)])
            out.append(f'<figure><a href="{big}">{tag}</a><figcaption>{esc(cap)}</figcaption></figure>')
        out.append("</div>")
    return "\n".join(out)


def register_docs(site):
    """First pass: which page shows which file and heading."""
    for p in site.cfg["page"]:
        site.pages[p["path"]] = {"label": p["label"], "parent": p.get("parent", "")}
        seen = {}
        for src in p["source"]:
            if src.get("main"):
                site.doc_page[src["file"]] = p["path"]
            if "gallery" in src:
                continue
            for _, text in pick(src):
                toks = md.parse(alerts(text))
                for i, t in enumerate(toks):
                    if t.type == "heading_open":
                        title = plain(md.renderer.render(toks[i + 1:i + 2], md.options, {}))
                        site.anchor.setdefault((src["file"], slug_github(title, {})), (p["path"], slug_github(title, seen)))
    site.doc_page |= {"README.md": "", "docs/GERAETE.md": "zaehler/"}
    site.anchor["README.md", "unterstützte-zähler"] = ("zaehler/", "liste")


def doc_pages(site, installer):
    for p in site.cfg["page"]:
        path, ids, parts = p["path"], {}, []
        if p.get("intro"):
            parts.append(site.render(path, p["intro"], "README.md").replace("<p>", '<p class="lead">', 1))
        if p.get("kind") == "installer":
            text = (WEB / "installer.html").read_text(encoding="utf-8")
            for k, v in (installer | {"ROOT": site.rel(path, "")}).items():
                text = text.replace("{{" + k + "}}", v)
            parts.append(tables(re.sub(r"<!--.*?-->\s*", "", text, flags=re.S)))
        for src in p["source"]:
            if "gallery" in src:
                parts.append(gallery(site, path, src["file"], src["gallery"]))
            else:
                parts += [site.render(path, t, src["file"], ids) for _, t in pick(src)]
        content = "\n".join(parts)
        graph, head = [], ""
        if p.get("kind") == "faq":
            qa = re.findall(r"<h3 id=[^>]*>(.*?)</h3>(.*?)(?=<h[23] |\Z)", content, re.S)
            graph.append({"@type": "FAQPage", "@id": site.base + path + "#faq", "inLanguage": "de", "mainEntity": [
                {"@type": "Question", "name": plain(q), "acceptedAnswer": {"@type": "Answer", "text": plain(a)}}
                for q, a in qa]})
        if p.get("kind") == "installer":
            head = f'<script type="module" src="{site.rel(path, installer["TOOLS"])}/install-button.js"></script>'
        files = [s["file"] for s in p["source"]] + (["website/installer.html"] if head else [])
        image = "docs/gehaeuse/bilder/uebersicht.jpg" if p.get("kind") == "case" else p.get("image")
        site.write(path, p["title"], p["description"], layout(p["h1"], content, wide=path == "funktionen/"),
                   files=tuple(files), graph=graph, image=image, article=p.get("kind") != "installer", head=head)


# ---- Devices ----------------------------------------------------------------------------------------

class Device:
    GENERIC = re.compile(r"(Wasserzähler|Wärmezähler|Gaszähler|Stromzähler|Heizkostenverteiler|Rauchwarnmelder|"
                         r"Impulszähler|Repeater|Drucksensor|Temperatur-/Feuchtesensor|Tür-/Fensterkontakt)$")

    def __init__(self, f, names):
        self.f, self.id, self.level = f, f["id"], f["level"]
        self.r = f["reftest"] or {}
        maker = devices.manufacturer(f, names)
        self.maker = MAKER.get(maker, maker)
        self.device = devices.device_name(f, maker)
        self.name = re.sub(r"\s*\([^)]*\)$", "", f["model"])
        self.group = devices.GROUPS[devices.group_of(f)][0]
        self.kind = devices.CLASS_DE.get(f["class"], "Gerät")
        self.notes = devices.notes(f)
        # Own page only with a real model name and a decoder. Everything else would be an empty page and stays
        # an entry in the lists.
        self.own = bool(f["model_name_curated"] and self.level >= 4 and not self.GENERIC.search(self.name)
                        and self.name != self.maker)
        self.path = f"zaehler/{slug_path(self.name)}/" if self.own else ""

    def status(self):
        return f'<span class="lv lv{self.level}">{LEVEL[self.level]}</span>'


def device_table(site, page, items, show_kind=False, show_maker=True, ident=""):
    maker_page = {d.maker: p for p, d in site.makers.items()}
    head = (["Hersteller"] if show_maker else []) + ["Gerät"] + (["Art"] if show_kind else []) + ["Prüfstand", "Hinweis"]
    rows = []
    for d in items:
        name = esc(d.device)
        if d.own:
            name = f'<a href="{site.rel(page, d.path)}">{name}</a>'
        maker = esc(d.maker)
        if d.maker in maker_page and maker_page[d.maker] != page:
            maker = f'<a href="{site.rel(page, maker_page[d.maker])}">{maker}</a>'
        cells = ([maker] if show_maker else []) + [name] + ([esc(d.kind)] if show_kind else []) + [d.status(), esc(d.notes)]
        rows.append('<tr role="row">' + "".join(f'<td role="cell" data-label="{h}">{c}</td>' if c else '<td role="cell"></td>'
                                                for h, c in zip(head, cells)) + "</tr>")
    return (f'<div class="table devices"><table role="table"{ident}><thead role="rowgroup"><tr role="row">'
            + "".join(f'<th scope="col" role="columnheader">{h}</th>' for h in head) +
            f'</tr></thead><tbody role="rowgroup">{"".join(rows)}</tbody></table></div>')


def legend(site, page, items):
    lv = collections.Counter(d.level for d in items)
    text = {6: "Empfangen und mit der Anzeige am Gerät verglichen.",
            5: "Alle vollständigen Testtelegramme aus dem Projekt wmbusmeters ergeben denselben Wert. Mit einem echten "
               "Gerät noch nicht geprüft.",
            4: "Es gibt einen Decoder, aber keine Vergleichswerte.",
            3: "Hersteller und Modell werden angezeigt, die Werte nicht oder nicht zuverlässig."}
    rows = "".join(f'<dt><span class="lv lv{i}">{LEVEL[i]}</span> ({lv[i]})</dt><dd>{text[i]}</dd>'
                   for i in (6, 5, 4, 3) if lv[i])
    return f'<h2 id="pruefstand">Was der Prüfstand bedeutet</h2>\n<dl class="facts">{rows}</dl>'


def register_devices(site):
    cat = json.loads((ROOT / "docs" / "compat" / "catalog.json").read_text(encoding="utf-8"))
    site.flag = {m["code"]: m["name"] for m in cat["manufacturers"]}
    site.devices = sorted((Device(f, site.flag) for f in cat["families"]),
                          key=lambda d: (d.maker.lower(), -d.level, d.device.lower()))
    site.pages["zaehler/"] = {"label": "Zähler"}
    site.classes = {c["name"]: c for c in site.cfg["class"]}
    if missing := {g for g, _ in devices.GROUPS} ^ set(site.classes):
        fail(f"site.toml: classes do not match gen_device_list.GROUPS: {missing}")
    for c in site.classes.values():
        c["page"] = f"zaehler/{c['path']}/"
        site.pages[c["page"]] = {"label": c.get("label", c["name"]), "parent": "zaehler/"}
    by_maker = collections.defaultdict(list)
    for d in site.devices:
        by_maker[d.maker].append(d)
        if d.own:
            if d.path in site.pages:
                fail(f"two pages {d.path}")
            site.pages[d.path] = {"label": d.name, "parent": site.classes[d.group]["page"]}
    # Manufacturer pages from two families on, otherwise the page would repeat the one device.
    site.makers = {}
    for maker, items in by_maker.items():
        if len(items) >= 2 and any(d.f["model_name_curated"] for d in items):
            path = f"zaehler/hersteller/{slug_path(maker)}/"
            site.makers[path] = items[0]
            site.pages[path] = {"label": maker, "parent": "zaehler/"}
    site.by_maker = by_maker
    if unknown := set(site.cfg["family"]) - {d.id for d in site.devices if d.own}:
        fail(f"site.toml [family]: no page for {unknown}")


def device_pages(site):
    files = ("docs/compat/catalog.json", "tools/gen_device_list.py")
    total, decoded = len(site.devices), sum(d.level >= 4 for d in site.devices)
    tested = [d for d in site.devices if d.level == 6]
    page, c = "zaehler/", site.cfg["meters"]
    chips = "".join(f'<li><a href="{site.rel(page, x["page"])}">{esc(x.get("label", x["name"]))} '
                    f'({sum(d.group == x["name"] for d in site.devices)})</a></li>' for x in site.classes.values())
    makers = "".join(f'<li><a href="{site.rel(page, p)}">{esc(d.maker)}</a></li>' for p, d in site.makers.items())
    only = (f"Mit einem echten Gerät geprüft ist bisher nur der {tested[0].name}." if len(tested) == 1 else
            f"Mit echten Geräten geprüft sind {len(tested)} davon.")
    body = f"""<p class="lead">wMBusScope erkennt {total} Gerätefamilien mit Wireless M-Bus und hat für {decoded} davon einen Decoder. {esc(only)} Bei den übrigen steht dabei, worauf sich die Angabe stützt.</p>
<p>Steht dein Zähler nicht in der Liste, lohnt sich ein Versuch trotzdem: Sendet er Standardtelegramme nach OMS, kommen die Werte meist auch so heraus. Wie du ihn findest und einen Schlüssel einträgst, steht unter <a href="{site.rel(page, 'zaehler/einrichten/')}">Zähler einrichten</a>.</p>
<h2 id="arten">Nach Geräteart</h2>
<ul class="chips">{chips}</ul>
<h2 id="hersteller">Nach Hersteller</h2>
<ul class="chips">{makers}</ul>
<h2 id="liste">Alle Geräte</h2>
<div id="suchfeld" hidden><label for="suche">Hersteller oder Modell suchen</label>
<input class="search" id="suche" type="search" autocomplete="off" placeholder="zum Beispiel Techem MK Radio">
<p class="small" id="treffer" role="status"></p></div>
{device_table(site, page, site.devices, show_kind=True, ident=' id="geraete"')}
{legend(site, page, site.devices)}
<p>Grundlage sind die Testtelegramme des Projekts <a href="https://github.com/wmbusmeters/wmbusmeters">wmbusmeters</a>. Kennungen und Einzelergebnisse stehen in der <a href="{site.repo}/blob/main/docs/COMPATIBILITY.md">Kompatibilitätsliste</a> auf GitHub.</p>"""
    site.write(page, c["title"], c["description"].format(total=total), layout(c["h1"], body, with_toc=False, wide=True),
               files=files)

    for c in site.classes.values():
        page = c["page"]
        items = sorted((d for d in site.devices if d.group == c["name"]), key=lambda d: (-d.level, d.maker.lower()))
        n = len(items)
        ok = sum(d.level >= 4 for d in items)
        others = "".join(f'<li><a href="{site.rel(page, x["page"])}">{esc(x.get("label", x["name"]))}</a></li>'
                         for x in site.classes.values() if x is not c)
        body = (site.render(page, c["intro"], "README.md").replace("<p>", '<p class="lead">', 1) +
                f'<h2 id="liste">Erkannte Geräte</h2>\n<p>{n} Gerätefamilien, {"alle" if ok == n else f"{ok} davon"} mit '
                f'Decoder. Verschlüsselte Geräte brauchen den <a href="{site.rel(page, "zaehler/einrichten/")}'
                f'#verschlüsselte-zähler">Schlüssel vom Messdienst</a>.</p>\n{device_table(site, page, items)}\n'
                f'{legend(site, page, items)}\n<h2 id="weitere">Andere Gerätearten</h2>\n<ul class="chips">{others}</ul>')
        site.write(page, c["title"].format(total=n), c["description"], layout(c["h1"], body, with_toc=False, wide=True),
                   files=files + ("website/site.toml",))

    for page, first in site.makers.items():
        maker, items = first.maker, site.by_maker[first.maker]
        ok = sum(d.level >= 4 for d in items)
        kinds = list(dict.fromkeys(site.classes[d.group].get("label", d.group) for d in items))
        kinds_text = ", ".join(kinds[:-1]) + (" und " if len(kinds) > 1 else "") + kinds[-1]
        codes = sorted({m["m"] for d in items for m in d.f["mvts"]})
        named = [d.name.removeprefix(maker + " ") for d in items if d.own]
        best = max(d.level for d in items)
        state = {6: "Ein Modell ist mit einem echten Gerät geprüft, die übrigen mit Testtelegrammen oder noch gar nicht.",
                 5: "Geprüft ist mit Testtelegrammen, nicht mit echten Geräten.",
                 4: "Geprüft ist davon noch nichts, es fehlen Vergleichswerte."}.get(best, "")
        counts = ("beide" if len(items) == 2 else "alle") if ok == len(items) else {0: "keine davon", 1: "eine davon"}.get(ok, ok)
        body = (f'<p class="lead">wMBusScope kennt {len(items)} Gerätefamilien von {esc(maker)} und hat für '
                f'{counts} einen Decoder. '
                f'{state}</p>\n'
                f'{device_table(site, page, items, show_kind=True, show_maker=False)}\n'
                '<p>Ob dein Gerät dabei ist, zeigt am sichersten ein <a href="'
                f'{site.rel(page, "zaehler/einrichten/")}">Suchlauf</a> direkt daneben. Sendet es verschlüsselt, '
                'brauchst du den Schlüssel vom Messdienst oder Vermieter.</p>\n'
                f'<h2 id="kennungen">Kennungen im Funktelegramm</h2>\n<p>Jedes Telegramm enthält eine Herstellerkennung aus '
                'drei Buchstaben. Bei diesen Geräten sind es:</p>\n<ul>' +
                "".join(f"<li><code>{esc(k)}</code> ({esc(site.flag.get(k, 'nicht im Verzeichnis'))})</li>" for k in codes) +
                f'</ul>\n{legend(site, page, items)}')
        sample = ", ".join(named[:3])
        desc = (f"{kinds_text} von {maker} mit Wireless M-Bus per ESP32 auslesen"
                f"{': ' + sample if sample else ''}. {len(items)} Gerätefamilien mit Prüfstand.")
        if len(desc) > 160:
            desc = f"Geräte von {maker} per ESP32 auslesen{': ' + sample if sample else ''}. {len(items)} Familien mit Prüfstand."
        site.write(page, f"Zähler von {maker} mit dem ESP32 auslesen | wMBusScope", desc,
                   layout(f"Zähler von {maker} auslesen", body, with_toc=False), files=files)

    for d in site.devices:
        if d.own:
            device_page(site, d, files)


def device_page(site, d, files):
    page, r = d.path, d.r
    kind = SINGULAR.get(d.group, d.group) if d.kind == "Wärme und Kältezähler" else d.kind
    intro = {
        6: "wMBusScope liest dieses Gerät aus. Empfang und Werte sind an einem echten Gerät geprüft.",
        5: "wMBusScope hat einen Decoder für dieses Gerät, geprüft mit öffentlichen Testtelegrammen. Ein Test mit einem "
           "echten Gerät steht noch aus.",
        4: "wMBusScope erkennt dieses Gerät und hat einen Decoder dafür. Die Werte sind noch nicht geprüft, weil "
           "Vergleichswerte fehlen.",
    }[d.level]
    if d.id in devices.MODE7:
        crypt = ("Kommt mit Verschlüsselung nach Modus 7 vor. Seit 1.3.0 entschlüsselt wMBusScope sie mit dem Schlüssel "
                 "vom Messdienst, das ist aber noch Beta.")
    elif d.f["driver"] == "diehl_izar":
        crypt = "Daten verschleiert, kein Schlüssel nötig. Werte nur für eigene, eingetragene Zähler."
    elif r.get("skipped_encrypted") or r.get("decrypted"):
        crypt = "Kommt verschlüsselt vor. Dann brauchst du den Schlüssel vom Messdienst oder Vermieter."
    elif r.get("vectors"):
        crypt = "Die Testtelegramme sind unverschlüsselt. Ob dein Gerät verschlüsselt sendet, zeigt der Suchlauf."
    else:
        crypt = "Nicht bekannt. Ob dein Gerät verschlüsselt sendet, zeigt der Suchlauf."
    maker = esc(d.maker)
    mp = next((p for p, x in site.makers.items() if x.maker == d.maker), None)
    if mp:
        maker = f'<a href="{site.rel(page, mp)}">{maker}</a>'
    cls = site.classes[d.group]
    facts = [("Hersteller", maker), ("Geräteart", f'<a href="{site.rel(page, cls["page"])}">{esc(kind)}</a>'),
             ("Prüfstand", d.status()), ("Decoder", esc(DRIVER.get(d.f["driver"], ""))), ("Verschlüsselung", crypt),
             ("Name in wmbusmeters", f"<code>{esc(d.id)}</code>")]
    parts = [f'<p class="lead">{intro}</p>',
             '<dl class="facts">' + "".join(f"<dt>{a}</dt><dd>{b}</dd>" for a, b in facts) + "</dl>"]
    if d.id in site.cfg["family"]:
        parts.append(site.render(page, site.cfg["family"][d.id], "README.md"))

    n, cmp, ok = r.get("vectors", 0), r.get("compared", 0), r.get("passed", 0)
    test = []
    if n:
        test.append(f"Das Projekt wmbusmeters hat für diese Familie {'ein Testtelegramm' if n == 1 else f'{n} Testtelegramme'} "
                    "veröffentlicht.")
        if cmp == 1 and n == 1:
            test.append("Der Hauptwert stimmt überein." if ok else "Der Hauptwert stimmt nicht überein.")
        elif cmp:
            test.append(f"Bei {'einem' if cmp == 1 else cmp} davon gibt es einen Hauptwert zum Vergleichen, "
                        f"{'er stimmt' if cmp == ok == 1 else 'alle stimmen' if cmp == ok else f'{ok} stimmen'} überein.")
        elif d.level == 5:
            test.append("Einen Zählerstand zum Vergleichen gibt es bei dieser Geräteart nicht, die Datensätze werden gelesen.")
        else:
            test.append("Ein Hauptwert zum Vergleichen ist nicht dabei.")
        if r.get("compact"):
            test.append(f"{r['compact']} davon {'nutzt' if r['compact'] == 1 else 'nutzen'} eine Kurzform, die wMBusScope "
                        "noch nicht liest. Die Werte kommen aus den vollständigen Telegrammen.")
        if r.get("wired"):
            test.append("Die Testdaten stammen nur vom Kabel-M-Bus." if r["wired"] == n else
                        "Ein Teil der Testdaten stammt vom Kabel-M-Bus.")
        if r.get("inner"):
            test.append("Auch hinter einem Funkaufsatz wird das Gerät erkannt.")
    if test:
        parts.append(f'<h2 id="geprueft">Was geprüft ist</h2>\n<p>{" ".join(test)}</p>')

    by = collections.defaultdict(list)
    for m in d.f["mvts"]:
        by[m["m"], m["type"]].append(m["version"])  # None = any version
    rows = "".join(
        f"<tr><td><code>{esc(code)}</code></td><td>{esc(site.flag.get(code, '–'))}</td><td>{esc(TYPES.get(t, '–'))} "
        f"(<code>{t:02X}</code>)</td><td>{', '.join('jede' if v is None else f'<code>{v:02X}</code>' for v in sorted(vs, key=lambda v: -1 if v is None else v))}</td></tr>"
        for (code, t), vs in sorted(by.items()))
    if rows:
        parts.append('<h2 id="kennungen">Woran wMBusScope das Gerät erkennt</h2>\n<p>Hersteller, Gerätetyp und Version stehen '
                     "unverschlüsselt im Kopf jedes Telegramms. Diese Kombinationen gehören zu dieser Familie, Typ und "
                     "Version sind hexadezimal:</p>\n" +
                     tables("<table><thead><tr><th>Kennung</th><th>Eingetragen auf</th><th>Gerätetyp</th><th>Version</th>"
                            f"</tr></thead><tbody>{rows}</tbody></table>"))
    u = functools.partial(site.rel, page)
    parts.append(f'<h2 id="auslesen">So liest du das Gerät aus</h2>\n<p>Firmware auf ein <a href="{u("hardware/")}">Board mit '
                 f'868 MHz</a> <a href="{u("installation/")}">spielen</a>, einen '
                 f'<a href="{u("zaehler/einrichten/")}">Suchlauf</a> neben dem Gerät starten und es als eigenes übernehmen. '
                 f'Danach gehen die Werte auf Wunsch an <a href="{u("home-assistant/")}">Home Assistant</a>, '
                 f'<a href="{u("mqtt/")}">MQTT</a> oder <a href="{u("modbus-tcp/")}">Modbus TCP</a>.</p>')
    if d.level < 6:
        parts.append(f'<p>Du hast dieses Gerät? Eine <a href="{site.repo}/issues">Rückmeldung</a>, ob der angezeigte Wert zur '
                     "Anzeige am Gerät passt, hilft allen anderen. Bitte ohne Zählernummer und Schlüssel.</p>")
    same = [x for x in site.by_maker[d.maker] if x.own and x is not d]
    if same:
        parts.append(f'<h2 id="weitere">Mehr von {esc(d.maker)}</h2>\n<ul class="chips">' +
                     "".join(f'<li><a href="{u(x.path)}">{esc(x.name)}</a></li>' for x in same) + "</ul>")
    title = next(t for t in (f"{d.name} auslesen: {kind} mit ESP32 | wMBusScope", f"{d.name} auslesen mit ESP32 | wMBusScope",
                             f"{d.name} auslesen mit ESP32", f"{d.name} auslesen") if len(t) <= 62)
    state = {6: "Mit echtem Gerät geprüft.", 5: "Decoder mit Testtelegrammen geprüft.", 4: "Decoder vorhanden, noch ungeprüft."}
    site.write(page, title, f"{d.name} ({kind}) per Wireless M-Bus mit dem ESP32 auslesen, für Home Assistant und MQTT. "
               f"{state[d.level]}", layout(f"{d.name} mit dem ESP32 auslesen", "\n".join(parts), with_toc=False),
               files=files, article=True)


# ---- Start page, sitemap ----------------------------------------------------------------------------

def readme(title, file="README.md"):
    return re.sub(r"\A## .*\n", "", pick({"file": file, "sections": [title]})[0][1])


def home(site):
    c, page = site.cfg["home"], ""
    total, decoded = len(site.devices), sum(d.level >= 4 for d in site.devices)
    u = functools.partial(site.rel, page)
    links = [("zaehler/", "Unterstützte Zähler", f"{total} Gerätefamilien von Wasser bis Wärme, jede mit ihrem Prüfstand"),
             ("hardware/", "Boards", "Heltec V4, LILYGO T3 und andere mit SX1276 oder SX1262, dazu der Vergleich"),
             ("hardware/eigenbau/", "Eigenbau", "normaler ESP32 mit Funkmodul, auch mit CC1101"),
             ("home-assistant/", "Home Assistant", "Zähler erscheinen von selbst, passend für das Energie-Dashboard"),
             ("mqtt/", "MQTT", "Topics für Stand, Empfang, Kosten und Rohtelegramme"),
             ("modbus-tcp/", "Modbus TCP", "fester Registerplan für SPS und Gebäudeleittechnik"),
             ("verbrauch-und-kosten/", "Verbrauch und Kosten", "je Tag, Monat und Jahr, mit Prognose für die Abrechnung"),
             ("gehaeuse/", "Gehäuse", "für das Heltec V4, zum Selberdrucken für Tisch oder Wand"),
             ("faq/", "Häufige Fragen", "Verschlüsselung, Reichweite, Smart Meter, Rechtslage")]
    rows = "".join(f'<li><a href="{u(p)}"><b>{t}</b><span>{d}</span></a></li>' for p, t, d in links)
    shot = site.image(page, "docs/screenshots/dashboard.png", "Dashboard von wMBusScope mit Zählerstand, Empfang und Verlauf",
                      "(max-width: 940px) 92vw, 570px", eager=True, cls="shot")
    case = site.image(page, "docs/gehaeuse/bilder/uebersicht.jpg", "Die drei Gehäusevarianten für das Heltec V4",
                      "(max-width: 840px) 92vw, 520px", cls="shot")
    steps = site.render(page, readme("Installation"), "README.md")
    content = f"""<div class="hero"><div class="wrap"><div>
<h1>Funkzähler selbst auslesen, mit einem ESP32</h1>
<p class="lead">wMBusScope empfängt die Funktelegramme deiner Wasserzähler, Wärmemengenzähler und Heizkostenverteiler (Wireless M-Bus, 868 MHz) und zeigt Stand, Verbrauch und Kosten im Browser. Auf Wunsch gehen die Werte an Home Assistant, MQTT oder Modbus TCP.</p>
<div class="btns"><a class="btn primary" href="{u('installation/')}">Im Browser installieren</a><a class="btn" href="{u('zaehler/')}">Ist mein Zähler dabei?</a></div>
<p class="small">Version {esc(site.version)}, quelloffen und kostenlos. Keine Cloud, kein Konto, keine App.</p>
</div>{shot}</div></div>
<div class="wrap band">
<div class="two">
<section><h2>Warum den Wasserzähler selbst auslesen?</h2>
{site.render(page, readme("Warum den Wasserzähler selbst auslesen?"), "README.md")}</section>
<section><h2>Loslegen</h2>
{steps}</section>
</div>
<section><h2>So funktioniert Wireless M-Bus</h2>
{site.render(page, readme("Der Weg vom Zähler ins Netz", "docs/wireless-mbus.md"), "docs/wireless-mbus.md")}
<p>Was genau im Telegramm steht und was C1, T1 und S1 bedeuten: <a href="{u('wireless-mbus/')}">Wireless M-Bus erklärt</a></p></section>
<section><h2>Mehr erfahren</h2>
<ul class="links">{rows}</ul></section>
<div class="two">
<section><h2>Was schon geprüft ist</h2>
<p>Für {decoded} der {total} erkannten Gerätefamilien gibt es einen Decoder. Im Alltag geprüft ist bisher ein Zähler, der QUNDIS Q water 5.5 des Entwicklers. Viele andere sind nur mit öffentlichen Testtelegrammen geprüft. Die Liste nennt für jedes Gerät den Stand, bei den Boards ist es genauso.</p>
<p><a href="{u('zaehler/')}">Zur Geräteliste</a></p></section>
<section><h2>Gehäuse zum Drucken</h2>
<a href="{u('gehaeuse/')}">{case}</a>
<p class="small">Gerenderte CAD-Modelle, keine Fotos.</p></section>
</div>
<section><h2>Datenschutz</h2>
{site.render(page, readme("Datenschutz"), "README.md")}</section>
</div>"""
    app = {"@type": "SoftwareApplication", "@id": site.base + "#software", "name": "wMBusScope", "url": site.base,
           "description": c["description"], "applicationCategory": "UtilitiesApplication",
           "operatingSystem": "ESP32, ESP32-S3", "softwareVersion": site.version, "inLanguage": "de",
           "downloadUrl": f"{site.repo}/releases", "installUrl": site.base + "installation/",
           "license": "https://www.gnu.org/licenses/gpl-3.0.html", "isAccessibleForFree": True,
           "offers": {"@type": "Offer", "price": "0", "priceCurrency": "EUR"},
           "screenshot": site.base + site.images["docs/screenshots/dashboard.png", 1366],
           "author": {"@type": "Person", "name": site.cfg["author"], "url": site.repo.rsplit("/", 1)[0]},
           "sameAs": site.repo}
    code = {"@type": "SoftwareSourceCode", "name": "wMBusScope", "codeRepository": site.repo,
            "programmingLanguage": "C++", "license": app["license"], "targetProduct": {"@id": app["@id"]}}
    site.write(page, c["title"], c["description"], content, graph=[app, code],
               files=("README.md", "docs/compat/catalog.json", "docs/wireless-mbus.md", "docs/grafiken/wireless-mbus.svg"))


def finish(site):
    content = layout("Seite nicht gefunden", '<p class="lead">Diese Adresse gibt es nicht oder nicht mehr.</p>'
                     '<p>Weiter geht es auf der <a href="./">Startseite</a>, bei der <a href="installation/">Installation</a> '
                     'oder in der <a href="zaehler/">Zählerliste</a>.</p>', with_toc=False)
    site.write("", "Seite nicht gefunden | wMBusScope", "Diese Seite gibt es nicht.", content, index=False)
    urls = "".join(f"<url><loc>{esc(u)}</loc>{f'<lastmod>{m}</lastmod>' if m else ''}</url>\n" for u, m in site.sitemap)
    (site.out / "sitemap.xml").write_text(
        '<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n'
        f"{urls}</urlset>\n", encoding="utf-8", newline="\n")
    for src, dst in ((WEB / "site.css", "site.css"), (WEB / "site.js", "site.js"), (WEB / "og.png", "og.png"),
                     (ROOT / "docs/logo/wmbusscope.svg", "icon.svg"),
                     (ROOT / "docs/logo/apple-touch-icon.png", "apple-touch-icon.png")):
        shutil.copy(src, site.out / dst)
    if (WEB / "static").is_dir():  # e.g. the verification file of the Google Search Console
        shutil.copytree(WEB / "static", site.out, dirs_exist_ok=True, ignore=shutil.ignore_patterns("README.md"))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--files", help="folder with the release files (default dist/<version>)")
    ap.add_argument("--out", default=str(ROOT / "dist" / "site"))
    ap.add_argument("--serve", type=int, metavar="PORT", help="serve the site on localhost afterwards")
    a = ap.parse_args()
    out = pathlib.Path(a.out).resolve()
    if out.exists() and any(out.iterdir()) and not (out / "update.json").exists():
        fail(f"{out} is not empty and no website")
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    installer = make_installer.build(a.files or str(ROOT / "dist" / version()), str(out))
    site = Site(out)
    site.version = installer["VERSION"]
    register_docs(site)
    register_devices(site)
    home(site)
    doc_pages(site, installer)
    device_pages(site)
    finish(site)
    size = sum(f.stat().st_size for f in out.rglob("*") if f.is_file())
    print(f"{out}: {site.version}, {len(site.sitemap)} pages, {sum(d.own for d in site.devices)} devices, "
          f"{len(site.makers)} manufacturers, {size / 1e6:.1f} MB")
    if a.serve:
        handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(out))
        print(f"http://localhost:{a.serve}/  (end with Ctrl+C)")
        http.server.ThreadingHTTPServer(("127.0.0.1", a.serve), handler).serve_forever()


if __name__ == "__main__":
    main()
