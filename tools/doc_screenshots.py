"""Screenshots of the web UI for the documentation, with personal data masked.

Before each screenshot the page text is rewritten in the browser: meter and device IDs
(8 digits), MAC and IP addresses (except the setup address 192.168.4.1), e-mail addresses,
long HEX strings (raw telegrams), the home WLAN name, host names, boot ID and MQTT client
IDs of the device are replaced. On the device list the value column of other people's
devices is blanked as well. Check every picture by eye before publishing it anyway.

    python tools/doc_screenshots.py --host 192.168.1.50 [--out docs/screenshots] [--light]

Needs Playwright (pip install playwright) and an installed Chrome or Edge.
"""
import argparse, json, os, sys, time, urllib.request

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")

# (file name, route, wait seconds, viewport[, element id]) – viewport None = desktop; with an element id the page
# is scrolled so that this element is at the top. "funkmodul" exists only in the firmware for self-built devices.
SHOTS = [
    ("dashboard", "dashboard", 6, None),
    ("eigene-zaehler", "meters", 5, None),
    ("verlauf", "history", 6, None),
    ("kosten", "costs", 12, None),
    ("firmware-update", "update", 5, None),
    ("geraete-in-reichweite", "devices", 8, None),  # start a device search first (D69)
    ("live-telegramme", "telegrams", 6, None),
    ("analyse", "stats", 6, None),
    ("funk", "radio", 4, None),
    ("netzwerk", "network", 4, None),
    ("mqtt", "mqtt", 4, None),
    ("modbus", "modbus", 4, None),
    ("display", "display", 4, None),
    ("system", "system", 5, None),
    ("kompatibilitaet", "compat", 4, None),
    ("hilfe-profil", "help", 4, None, "h-profile"),
    ("funkmodul", "hardware", 5, None),
    ("handy-dashboard", "dashboard", 6, (390, 844)),
    ("handy-zaehler", "meters", 5, (390, 844)),
    ("handy-kosten", "costs", 12, (390, 844)),
]
DESKTOP = (1366, 900)
# keys whose string values are personal or device specific
SENSITIVE_KEYS = {"ssid", "hostname", "mac", "mac_sta", "boot_id", "client_id_effective", "node_id",
                  "broker", "user", "username", "from", "to", "recipients", "server", "smtp_host"}
# meter names chosen by the user may contain names of people: replaced in this order
NEUTRAL_NAMES = ["Kaltwasser Küche", "Kaltwasser Bad", "Warmwasser Küche", "Warmwasser Bad", "Gartenwasser",
                 "Heizung Wohnzimmer", "Heizung Schlafzimmer", "Zähler 8"]
# columns blanked completely (header text)
HIDE_COLUMNS = ["Wert (letzter)"]

MASK_JS = r"""
({names, lits, hideCols}) => {
  const pats = [
    [/wMBusScope-[0-9A-F]{4}\b/g, () => 'wMBusScope-XXXX'],
    [/\b\d{8}\b/g, () => 'XXXXXXXX'],
    [/\b(?:[0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}\b/g, () => 'xx:xx:xx:xx:xx:xx'],
    [/\b[0-9a-f]{12}\b/g, () => 'xxxxxxxxxxxx'],
    [/\/[0-9a-f]{6}(?=\/|\b)/g, () => '/xxxxxx'],  // MQTT base topic: prefix/<last 3 MAC bytes>/...
    [/\b(?:\d{1,3}\.){3}\d{1,3}\b/g, (m) => m === '192.168.4.1' || m.startsWith('255.') || m === '0.0.0.0' ? m
      : m.startsWith('192.168.') ? '192.168.x.x' : 'x.x.x.x'],
    [/[\w.+-]+@[\w-]+\.[\w.-]+/g, () => 'name@example.org'],
    [/\b(?:[0-9A-Fa-f]{2} ){6,}[0-9A-Fa-f]{2}\b/g, () => '·· ·· ·· ··'],
    [/\b[0-9A-Fa-f]{20,}\b/g, () => '········'],
  ];
  const fix = (s) => {
    if (!s) return s;
    for (const [a, b] of names) s = s.split(a).join(b);
    for (const l of lits) s = s.split(l).join('xxxx');
    for (const [r, f] of pats) s = s.replace(r, f);
    return s;
  };
  const run = () => {
  const w = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
  for (let n = w.nextNode(); n; n = w.nextNode()) { const v = fix(n.nodeValue); if (v !== n.nodeValue) n.nodeValue = v; }
  for (const el of document.querySelectorAll('input, textarea')) {
    if (el.type !== 'password' && el.value) el.value = fix(el.value);
    if (el.placeholder) el.placeholder = fix(el.placeholder);
  }
  for (const el of document.querySelectorAll('[title]')) el.title = fix(el.title);
  document.title = fix(document.title);
  for (const t of document.querySelectorAll('table')) {
    const ths = [...t.querySelectorAll('thead th')].map((th) => th.textContent.trim());
    const idx = ths.map((h, i) => hideCols.includes(h) ? i : -1).filter((i) => i >= 0);
    for (const tr of t.querySelectorAll('tbody tr'))
      for (const i of idx) if (tr.children[i] && tr.children[i].textContent !== '···') tr.children[i].textContent = '···';
  }
  };
  run();
  // live updates (WebSocket) re-render parts of the page: mask again before the next paint
  new MutationObserver(run).observe(document.body, {subtree: true, childList: true, characterData: true});
}
"""


def get(host, path):
    try:
        with urllib.request.urlopen(f"http://{host}/api/v1{path}", timeout=10) as r:
            return json.load(r)
    except Exception:
        return {}


def collect(o, out):
    if isinstance(o, dict):
        for k, v in o.items():
            if isinstance(v, str) and k in SENSITIVE_KEYS and len(v) >= 4:
                out.add(v)
            else:
                collect(v, out)
    elif isinstance(o, list):
        for v in o:
            collect(v, out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--host", required=True)
    ap.add_argument("--out", default=os.path.join(ROOT, "docs", "screenshots"))
    ap.add_argument("--light", action="store_true", help="light colour scheme instead of dark")
    ap.add_argument("--only", nargs="*", help="file names to take (default: all)")
    a = ap.parse_args()
    from playwright.sync_api import sync_playwright

    lits = set()
    for p in ("/system", "/network", "/mqtt", "/mail", "/status"):
        collect(get(a.host, p), lits)
    lits = sorted((l for l in lits if not l.startswith("wMBusScope-")), key=len, reverse=True)
    own = [m.get("name") for m in get(a.host, "/meters").get("meters", []) if m.get("name")]
    names = sorted(zip(own, NEUTRAL_NAMES), key=lambda p: len(p[0]), reverse=True)
    os.makedirs(a.out, exist_ok=True)
    with sync_playwright() as pw:
        browser = None
        for ch in ("chrome", "msedge"):
            try:
                browser = pw.chromium.launch(channel=ch, headless=True)
                break
            except Exception:
                continue
        if not browser:
            sys.exit("no Chrome/Edge for Playwright found")
        for name, route, wait, vp, *anchor in SHOTS:
            if a.only and name not in a.only:
                continue
            w, h = vp or DESKTOP
            ctx = browser.new_context(viewport={"width": w, "height": h}, device_scale_factor=2 if vp else 1,
                                      color_scheme="light" if a.light else "dark", is_mobile=bool(vp), has_touch=bool(vp))
            page = ctx.new_page()
            page.goto(f"http://{a.host}/#/{route}", wait_until="load")
            time.sleep(wait)
            if anchor:
                page.evaluate("(id) => { const e = document.getElementById(id); window.scrollTo(0, e.getBoundingClientRect().top + window.scrollY - 12); }", anchor[0])
                time.sleep(1)
            page.evaluate(MASK_JS, {"names": names, "lits": lits, "hideCols": HIDE_COLUMNS})
            path = os.path.join(a.out, name + ".png")
            page.screenshot(path=path)
            ctx.close()
            print(path)
            time.sleep(1)  # give the device a breather between page loads
        browser.close()


if __name__ == "__main__":
    main()
