#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""radiovibe_web: build RadioVibe's web tools for the HA2, a folder to run on the user's own computer.

Four pages over the programming cable (Web Serial, Chrome or Edge), and the manual:
  index.html           Firmware: a live update of a radio running RadioVibe (the AT32F403A loader, no key
                       combination), or the vendor bootloader's update mode (PTT + PF1 at power-on)
  codeplug/index.html  Codeplug: RadioFoundry's Codeplug Editor (channels, zones, contacts, APRS, settings), read from
                       and written to the radio, or to a file
  tools/satellite/index.html  Satellites: RadioFoundry's TLE loader: today's AMSAT bulletin (fetched by the launcher,
                       /api/amsat-tle; on GitHub Pages the copy .github/workflows/amsat-tle.yml keeps in
                       data/amsat-tle.txt) or a file, the satellites picked, their orbits and frequencies sent to the radio
  debug/index.html     Debug: a report (as ha2_update.py --report-only), the radio's screen and keys, a receiver
                       monitor and a console, over the debug link (site/radiovibe/debug.html, debuglink.js)
  manual/index.html    Manual: docs/radiovibe/manual/ as web pages (tools/radiovibe_manual.py). Any browser

Codeplug and Satellites come from RadioFoundry's web site (site/), built here and cut down to the HA2: its scripts, its data and the
editor's page, with RadioVibe's header and colors (site/radiovibe/). Web Serial needs a page served from localhost or
https, so the folder carries its own small server: "Start RadioVibe Web.py" serves it on http://127.0.0.1 and opens
the browser.

    python3 tools/radiovibe_web.py --out build/radiovibe-web
    python3 tools/radiovibe_web.py --out build/radiovibe-web --zip build/radiovibe-web.zip
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import sys
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SKIN = os.path.join(ROOT, "site", "radiovibe")
RADIO = "ha2"
REPO = "TheDisturbed50/RadioVibe"
PAGES_URL = "https://thedisturbed50.github.io/RadioVibe/"
# the releases the site carries: the newest only (all of them stay in releases/<radio>/ in the repository)
SITE_RELEASES = 1


def footer(up, credit):
    """Every page's footer: the repository, the README's Contributing section and its Ko-fi button"""
    return ('<footer class="rv-footer wrap small muted">'
            '<p><a href="https://github.com/%s">RadioVibe on GitHub</a> &middot; '
            '<a href="https://github.com/%s#contributing">Contributing</a> &middot; '
            'based on RadioFoundry\'s %s (MIT).</p>'
            '<p><a href="https://ko-fi.com/thedisturbed50" target="_blank" rel="noopener">'
            '<img src="%sradiovibe/buy-me-a-coffee.svg" height="40" alt="Buy me a coffee"></a></p></footer>' % (REPO, REPO, credit, up))

LAUNCHER = '''#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""Start RadioVibe Web: serve this folder on http://127.0.0.1 (Web Serial works there) and open the browser. Keep this
window open while you use the pages; close it to stop. Needs Python 3, nothing else."""
import functools
import http.server
import os
import socket
import sys
import urllib.request
import webbrowser

HERE = os.path.dirname(os.path.abspath(__file__))
PORTS = [8137, 8138, 8139, 0]           # the same address each time when it is free, so the browser keeps its port grant


class Quiet(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map, ".js": "text/javascript",
                      ".mjs": "text/javascript", ".json": "application/json", ".svg": "image/svg+xml"}

    def end_headers(self):
        self.send_header("Cache-Control", "no-cache")       # a new bundle is used as soon as it is unpacked
        super().end_headers()

    def do_GET(self):
        # The Satellites page's AMSAT button: today's TLE bulletin, fetched here (the page can't reach amsat.org itself)
        if self.path.partition("?")[0] != "/api/amsat-tle":
            return super().do_GET()
        try:
            request = urllib.request.Request("https://www.amsat.org/tle/daily-bulletin.txt",
                                             headers={"Accept": "text/plain", "User-Agent": "RadioVibe Web TLE loader"})
            with urllib.request.urlopen(request, timeout=20) as response:
                body = response.read(1000001)
            if len(body) > 1000000:
                return self.send_error(502, "AMSAT bulletin exceeds the size limit")
        except Exception:
            return self.send_error(502, "AMSAT bulletin is unavailable (no internet connection?)")
        self.send_response(200)
        self.send_header("Content-Type", "text/plain; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *a):
        pass


def main():
    handler = functools.partial(Quiet, directory=HERE)
    for port in PORTS:
        try:
            server = http.server.ThreadingHTTPServer(("127.0.0.1", port), handler)
            break
        except OSError:
            continue
    url = "http://127.0.0.1:%d/index.html" % server.server_address[1]
    print("RadioVibe Web: %s" % url)
    print("Open it in Chrome or Edge. Keep this window open while you use it; press Ctrl+C or close it to stop.")
    try:
        webbrowser.open(url)
    except Exception:
        pass
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    sys.exit(main())
'''


def build_site(out):
    """RadioFoundry's site, built into out (site/build.py)"""
    sys.path.insert(0, os.path.join(ROOT, "site"))
    from rfoundrysite.build import Site
    Site(out, "https://github.com/%s" % REPO, "main").build()


PAGES = {"codeplug": ("../", "Channels, zones, APRS and settings for the Ailunce HA2, read from and written to the radio or a file."),
         "satellite": ("../../", "Satellite tracking for the Ailunce HA2: pick the FM satellites to follow and send their orbits "
                                 "(TLEs) and frequencies to the radio. Then on the radio: Tools > Satellite.")}


def header(mark, current):
    """RadioVibe's header for a page from the site, as the firmware page's first window: the title bar with the theme
    switch, then the mark, the name, a line and the pages"""
    up, line = PAGES[current]
    def link(href, text, page):
        return '<a href="%s"%s>%s</a>' % (up + href, ' aria-current="page"' if page == current else "", text)
    themes = "".join('<option value="%s">%s</option>' % (v, t) for v, t in THEMES)
    return ('<div class="win rv-top"><div class="bar"><span>RadioVibe - HA2</span>'
            '<label class="rv-theme" for="rv-theme">Theme: <select id="rv-theme">%s</select></label></div>'
            '<div class="body"><a class="rv-brand" href="%sindex.html">%s<b><span class="w1">Radio</span><span class="w2">Vibe</span></b></a>'
            '<p>%s</p><nav class="rv-nav" aria-label="Pages">%s%s%s%s%s</nav></div></div>'
            % (themes, up, mark, line, link("index.html", "Firmware", "firmware"), link("codeplug/index.html", "Codeplug", "codeplug"),
               link("tools/satellite/index.html", "Satellites", "satellite"), link("debug/index.html", "Debug", "debug"),
               link("manual/index.html", "Manual", "manual")))


THEMES = (("vapor", "Vapor Chrome"), ("desktop95", "Desktop 95"), ("xp", "Desktop XP"), ("obsidian", "Obsidian"),
          ("pager", "Pixel Pager"), ("nightdrive", "Night Drive"), ("hifi", "Hi-Fi Stack"))
THEME_SCRIPT = ('<script>try{var t=localStorage.getItem("radiovibe-theme");document.documentElement.dataset.theme='
                '["vapor","desktop95","xp","obsidian","pager","nightdrive","hifi"].indexOf(t)>=0?t:"vapor"}catch(e){document.documentElement.dataset.theme="vapor"}</script>')
THEME_SWITCH = '''<script>
(function(){var sel=document.getElementById("rv-theme");sel.value=document.documentElement.dataset.theme;
sel.addEventListener("change",function(){document.documentElement.dataset.theme=sel.value;
try{localStorage.setItem("radiovibe-theme",sel.value)}catch(x){}});})();
</script>'''


def rename(text):
    """RadioFoundry's name, where it means the firmware on the radio, as RadioVibe"""
    text = text.replace("RadioFoundry", "RadioVibe")
    # RadioFoundry's installer is RadioVibe Web's Firmware page
    text = text.replace("The installer updates it", "The Firmware page updates the radio")
    text = text.replace("install RadioVibe first with the installer", "install RadioVibe first from the Firmware page")
    return text.replace("Install it with the installer, choosing \u201cAnother open firmware\u201d as the current firmware.",
                        "Install RadioVibe from the Firmware page, using the Update mode tab.")


def skin_page(html, mark, current, title, credit):
    """A page of the site with RadioVibe's header, colors and theme, and nothing that leads elsewhere"""
    # the page's text (its i18n table) and its link preview name RadioVibe and this site
    html = re.sub(r'(<script type="application/json" id="i18n">)(.*?)(</script>)',
                  lambda m: m.group(1) + rename(m.group(2)) + m.group(3), html, count=1, flags=re.S)
    path = {"codeplug": "codeplug/", "satellite": "tools/satellite/"}[current]
    html = re.sub(r'<meta property="og:url" content="[^"]*">', '<meta property="og:url" content="%s%s">' % (PAGES_URL, path), html)
    html = re.sub(r'<meta property="og:image(?::[a-z]+)?" content="[^"]*">\s*', "", html)
    html = re.sub(r'<meta name="twitter:card"[^>]*>\s*', "", html)
    html = re.sub(r'(<meta property="og:(?:site_name|title)" content="[^"]*)RadioFoundry', r"\1RadioVibe", html)
    html = re.sub(r"<title>.*?</title>", "<title>RadioVibe - %s (HA2)</title>" % title, html, count=1, flags=re.S)
    html = re.sub(r'<script>try\{var t=localStorage\.getItem\("rfoundry-theme"\).*?</script>', THEME_SCRIPT, html, count=1, flags=re.S)
    html = re.sub(r"<header class=\"site-header\">.*?</header>", "", html, count=1, flags=re.S)
    html = html.replace('<main id="main">', '<main id="main">\n' + header(mark, current), 1)
    if current == "codeplug":
        # the editor in a window, as the firmware page's sections
        html = re.sub(r'(<div id="editor".*?</div>)', r'<div class="win rv-editor-win"><div class="bar"><span>CODEPLUG EDITOR</span></div>'
                      r'<div class="body">\1</div></div>', html, count=1, flags=re.S)
    else:
        # the site's page heading (and its link to the site's Tools page) is the header's line here; the loader in a window
        html = re.sub(r'<section class="wrap section page-head">.*?</section>\s*', "", html, count=1, flags=re.S)
        html = re.sub(r'(<section class="wrap section satellite-tle".*?</section>)',
                      r'<div class="win rv-editor-win"><div class="bar"><span>SATELLITE TLES</span></div><div class="body">\1</div></div>',
                      html, count=1, flags=re.S)
    html = re.sub(r"<footer class=\"site-footer\">.*?</footer>", lambda m: footer(PAGES[current][0], credit),
                  html, count=1, flags=re.S)
    html = re.sub(r'<link rel="alternate"[^>]*>\s*', "", html)
    # RadioVibe's mark as the page icon
    up_ = PAGES[current][0]
    html = re.sub(r'<link rel="(?:icon|apple-touch-icon)"[^>]*>\s*', "", html)
    html = html.replace("</title>", '</title>\n<link rel="icon" href="%sradiovibe/favicon.svg" type="image/svg+xml">'
                        '\n<link rel="icon" href="%sradiovibe/favicon-32.png" type="image/png" sizes="32x32">'
                        '\n<link rel="apple-touch-icon" href="%sradiovibe/apple-touch-icon.png">' % (up_, up_, up_), 1)
    fonts = ('<link href="https://fonts.googleapis.com/css2?family=Press+Start+2P&family=VT323&family=IBM+Plex+Mono:wght@400;500;600&family=Silkscreen:wght@400;700'
             '&family=Audiowide&family=Doto:wght@700;900&family=PT+Sans:wght@400;700&display=swap" rel="stylesheet">')
    up = PAGES[current][0]
    html = re.sub(r'(<link rel="stylesheet" href="(?:\.\./)+static/css/site\.css[^"]*">)',
                  lambda m: m.group(1) + "\n" + fonts + '\n<link rel="stylesheet" href="%sradiovibe/editor-skin.css">' % up, html, count=1)
    return html.replace("</body>", THEME_SWITCH + "\n</body>", 1)


def own_page(html, index, line, page, credit):
    """One of RadioVibe's own pages in the firmware page's fonts and icons, header and footer"""
    def one(pattern):
        found = re.findall(pattern, index, re.S)
        if len(found) != 1:
            raise SystemExit("radiovibe_web: %r found %d times in the firmware page, not once" % (pattern, len(found)))
        return found[0]
    head = one(r'<link href="https://fonts.*?</script>')
    top = one(r'<main>\n(.*?</nav>\s*</div>\s*</div>)')
    foot = one(r'<footer class="rv-footer">.*?</footer>').replace("RadioFoundry's flasher (MIT)", credit)
    top = re.sub(r'(<p style="[^"]*">).*?</p>', lambda m: m.group(1) + line + "</p>", top, count=1, flags=re.S)
    here = 'href="%s/index.html"' % page
    top = top.replace(' aria-current="page"', "").replace(here, here + ' aria-current="page"')
    for mark, part in (("<!--head-->", head), ("<!--header-->", top), ("<!--footer-->", foot)):
        html = html.replace(mark, re.sub(r'(href|src)="(?!https?:|#)', r'\1="../', part), 1)
    return html


def debug_page(index):
    """The Debug page (site/radiovibe/debug.html)"""
    return own_page(open(os.path.join(SKIN, "debug.html"), encoding="utf-8").read(), index,
                    "Reports, the screen, a receiver monitor and a console for the Ailunce HA2, over its programming "
                    "cable, to find out what a radio is doing.", "debug", "RadioFoundry's debug link (MIT)")


def manual(index, out):
    """The manual's pages (docs/radiovibe/manual/) and pictures. A manual behind the radio's settings stops the build"""
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import radiovibe_manual
    bad = radiovibe_manual.problems()
    if bad:
        raise SystemExit("radiovibe_web: the manual is out of step:\n  " + "\n  ".join(bad))
    shell = open(os.path.join(SKIN, "manual.html"), encoding="utf-8").read()
    os.makedirs(out)
    shutil.copytree(os.path.join(radiovibe_manual.SRC, "images"), os.path.join(out, "images"))
    for name, title, body in radiovibe_manual.pages():
        html = own_page(shell, index, "How to install and use RadioVibe on the Ailunce HA2.", "manual", "RadioFoundry (MIT)")
        title = title if title.startswith("RadioVibe Manual") else title + " - RadioVibe Manual"
        html = html.replace("<!--title-->", title.replace("&", "&amp;")).replace("<!--body-->", body)
        open(os.path.join(out, name), "w", encoding="utf-8").write(html)


# The HA2's keys on Default: SK1 monitors (held), SK2 steps the zone back and its long press switches dual watch, TK
# cycles the power level (its long press would be voice prompts, not in this build). The Home keys do their own job:
# Up/Down as Up/Down on Home says (the channel by default), Exit back, Menu opens the menu, * quick settings (held * also
# unlocks the keys), # the context menu
KEY_DEFAULTS = {
    "SK1": {"press": "Monitor", "hold": "Monitor"},
    "SK2": {"press": "Prev zone", "hold": "Dual watch on/off"},
    "TK": {"press": "Power level", "hold": "Nothing"},
    "Up": {"press": "Channel up (Up/Down on Home)", "hold": "Channel up, repeating"},
    "Down": {"press": "Channel down (Up/Down on Home)", "hold": "Channel down, repeating"},
    "Exit": {"press": "Back", "hold": "Back"},
    "Menu": {"press": "Menu", "hold": "Menu"},
    "*": {"press": "Quick settings", "hold": "Quick settings (unlocks the keys when locked)"},
    "#": {"press": "Context menu", "hold": "Context menu"},
}


# The quick menu's tiles 1..9 on Default: boards/ha2/board.c quick_tiles (5, 6, 9) over the built-in FM layout
QUICK_DEFAULTS = ["Power", "Squelch", "Tone", "Copy to VFO (blank in the VFO)", "Bluetooth", "GPS", "Dual watch",
                  "Width", "Battery saver"]


def build_features():
    image = os.path.join(ROOT, "build", RADIO, "rfoundry_%s.bin" % RADIO)
    if not os.path.exists(image):
        raise SystemExit("radiovibe_web: build the firmware first (make BOARD=%s): its feature list goes in the page" % RADIO)
    data = open(image, "rb").read()
    found = re.findall(rb"[A-Z0-9_,]{20,}HOSTLINK", data)
    if len(found) != 1:
        raise SystemExit("radiovibe_web: no single feature list in %s" % image)
    return found[0].decode("ascii").strip(",")


def patch(out, rel, old, new):
    """One change to a file of the site; fails when the site no longer has the text"""
    p = os.path.join(out, rel)
    text = open(p, encoding="utf-8").read()
    if text.count(old) != 1:
        raise SystemExit("radiovibe_web: %s: %r found %d times, not once" % (rel, old, text.count(old)))
    open(p, "w", encoding="utf-8").write(text.replace(old, new))


def releases(out):
    """The newest releases (tools/radiovibe_release.py) on the site: their images and notes in firmware/, the list in
    data/releases.json (RadioFoundry's format, which the codeplug editor's update offer reads, plus RadioVibe's fields)"""
    src = os.path.join(ROOT, "releases", RADIO)
    idx = json.load(open(os.path.join(src, "releases.json"), encoding="utf-8")) if os.path.exists(os.path.join(src, "releases.json")) else {"releases": []}
    rels = sorted(idx["releases"], key=lambda r: r["bringup"], reverse=True)[:SITE_RELEASES]
    os.makedirs(os.path.join(out, "firmware"), exist_ok=True)
    for r in rels:
        data = open(os.path.join(src, r["file"]), "rb").read()
        if hashlib.sha256(data).hexdigest() != r["sha256"]:
            raise SystemExit("radiovibe_web: %s does not match releases.json" % r["file"])
        shutil.copy(os.path.join(src, r["file"]), os.path.join(out, "firmware", r["file"]))
        if r.get("notes"):
            shutil.copy(os.path.join(src, r["notes"]), os.path.join(out, "firmware", r["notes"]))
    json.dump({"format": "radiovibe-releases/1", "releases": sorted(rels, key=lambda r: r["bringup"])},
              open(os.path.join(out, "data", "releases.json"), "w", encoding="utf-8"), indent=1)


def bundle(site, out):
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(out)
    # the site's scripts, styles and fonts; not its screenshots and pictures of other radios
    shutil.copytree(os.path.join(site, "static"), os.path.join(out, "static"),
                    ignore=lambda d, names: [n for n in names if (os.path.basename(d) == "img" and n in ("screens", "social.png"))
                                             or (os.path.basename(d) == "radios" and not n.startswith(RADIO))])
    shutil.copytree(os.path.join(site, "data"), os.path.join(out, "data"))
    # RadioFoundry's installer page (and its build and flash-report service) is not part of RadioVibe Web: the firmware
    # page uses only the flasher's link and loader modules
    os.remove(os.path.join(out, "static", "js", "flasher", "app.js"))
    # the HA2 alone: the editor and the flasher's data name only it
    p = os.path.join(out, "data", "radios.json")
    radios = json.load(open(p, encoding="utf-8"))
    radios["radios"] = [r for r in radios["radios"] if r["id"] == RADIO]
    radios["planned"] = []
    if not radios["radios"]:
        raise SystemExit("radiovibe_web: the site lists no %s" % RADIO)
    # The HA2 build's own feature words (build_info.c's list, as the radio's probe gives it): the editor shapes itself
    # to them before a radio is connected, so a fresh page shows the HA2's tabs and settings, not every radio's
    radios["radios"][0]["features"] = build_features()
    # its Settings rows the codeplug can hold (tools/settings_keys.py): the editor's "More radio settings" before a
    # radio has listed its own
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import settings_keys
    radios["radios"][0]["settings"] = settings_keys.manifest(RADIO)
    # the radio's Settings groups and their rows in menu order: the editor lays its settings out as the radio does
    radios["radios"][0]["settings_layout"] = settings_keys.layout(RADIO)
    # what each assignable key does on Default (boards/ha2/board.c keymap and ui_app.c's handling of its actions),
    # for the editor's Keys rows: a key's press, then its long press
    radios["radios"][0]["key_defaults"] = KEY_DEFAULTS
    # what each quick menu tile is on Default (boards/ha2/board.c quick_tiles over core/ui/ui_screens.c's FM layout)
    radios["radios"][0]["quick_defaults"] = QUICK_DEFAULTS
    json.dump(radios, open(p, "w", encoding="utf-8"))
    # the flash data: the loader's entry for the HA2 alone (the firmware page reads f4stub.boards.ha2)
    p = os.path.join(out, "data", "flash-boards.json")
    fb = json.load(open(p, encoding="utf-8"))
    fb = {"format": fb.get("format"), "f4stub": {**fb["f4stub"], "boards": {RADIO: fb["f4stub"]["boards"][RADIO]}}}
    json.dump(fb, open(p, "w", encoding="utf-8"))
    p = os.path.join(out, "data", "site.json")
    meta = json.load(open(p, encoding="utf-8"))
    meta.setdefault("reports", {})["sentry_dsn"] = ""   # nothing leaves the page
    # RadioVibe's repository (the report dialog's issue link), and none of RadioFoundry's community links
    meta.update(repo="https://github.com/%s" % REPO, community="", discord="")
    json.dump(meta, open(p, "w", encoding="utf-8"))
    releases(out)
    # the editor's update offer opens RadioVibe's firmware page and names the release as the firmware page does
    patch(out, "static/js/editor/app.js", "`${HOME}flash/index.html#update`", "`${HOME}index.html#update`")
    patch(out, "static/js/editor/app.js", "version: rel.version, running", "version: rel.title || rel.version, running")
    patch(out, "static/js/support.js", '"RadioFoundry support info"', '"RadioVibe support info"')
    patch(out, "static/js/support.js", '"not a RadioFoundry release image', '"not a RadioVibe release image')
    # RadioVibe's own pages and assets
    os.makedirs(os.path.join(out, "radiovibe"))
    for f in ("radiovibe.css", "editor-skin.css", "firmware.js", "ymodem.js", "debug.js", "debuglink.js", "favicon.svg", "favicon-32.png", "apple-touch-icon.png", "buy-me-a-coffee.svg"):
        shutil.copy(os.path.join(SKIN, f), os.path.join(out, "radiovibe", f))
    # the ready-made boot pictures, the splash in each RadioVibe theme (tests/host/uiSim --geom 160x128 --script
    # "theme:<theme> splash:art"): kept in the editor, offered on the Radio tab, written to the radio when chosen
    shutil.copytree(os.path.join(SKIN, "boot"), os.path.join(out, "radiovibe", "boot"))
    presets = [{"id": i, "name": n, "src": "radiovibe/boot/%s.png" % i}
               for i, n in (("vapor", "Vapor Chrome"), ("desktop95", "Desktop 95"), ("xp", "Desktop XP"),
                            ("obsidian", "Obsidian"), ("pager", "Pixel Pager"), ("nightdrive", "Night Drive"), ("hifi", "Hi-Fi Stack"))]
    json.dump(presets, open(os.path.join(out, "data", "boot-presets.json"), "w", encoding="utf-8"))
    index = open(os.path.join(SKIN, "index.html"), encoding="utf-8").read()
    shutil.copy(os.path.join(SKIN, "index.html"), os.path.join(out, "index.html"))
    mark = re.search(r'<svg class="mark".*?</svg>', index, re.S).group(0)
    os.makedirs(os.path.join(out, "codeplug"))
    html = open(os.path.join(site, "codeplug", "index.html"), encoding="utf-8").read()
    open(os.path.join(out, "codeplug", "index.html"), "w", encoding="utf-8").write(skin_page(html, mark, "codeplug", "Codeplug", "Codeplug Editor"))
    os.makedirs(os.path.join(out, "tools", "satellite"))
    html = open(os.path.join(site, "tools", "satellite", "index.html"), encoding="utf-8").read()
    open(os.path.join(out, "tools", "satellite", "index.html"), "w", encoding="utf-8").write(
        skin_page(html, mark, "satellite", "Satellites", "Satellite TLE page"))
    os.makedirs(os.path.join(out, "debug"))
    open(os.path.join(out, "debug", "index.html"), "w", encoding="utf-8").write(debug_page(index))
    manual(index, os.path.join(out, "manual"))
    open(os.path.join(out, "Start RadioVibe Web.py"), "w", encoding="utf-8", newline="\n").write(LAUNCHER)
    open(os.path.join(out, "README.txt"), "w", encoding="utf-8").write(
        "RadioVibe Web for the Ailunce HA2\n\n"
        "Double-click \"Start RadioVibe Web.py\" (or run: python \"Start RadioVibe Web.py\"). It opens\n"
        "http://127.0.0.1:8137/index.html in your browser; use Chrome or Edge (Web Serial). Keep its window open\n"
        "while you use the pages.\n\n"
        "  Firmware  write a RadioVibe image: live over the programming cable, or through update mode\n"
        "  Codeplug  read, edit and write the radio's channels, zones, contacts, APRS and settings, or a file\n"
        "  Satellites  send the orbits (TLEs) and frequencies of the FM satellites you pick to the radio; the AMSAT\n"
        "              button needs an internet connection\n"
        "  Debug     read a report, the screen, the receiver and the state of a running radio\n"
        "  Manual    how to install and use RadioVibe; also works without a radio\n")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "radiovibe-web"))
    ap.add_argument("--site", help="a site already built (site/build.py --out DIR): skips the build")
    ap.add_argument("--zip", help="also pack the folder into this zip")
    a = ap.parse_args(argv)
    if a.site:
        bundle(a.site, a.out)
    else:
        with tempfile.TemporaryDirectory(prefix="radiovibe-site-") as d:
            build_site(d)
            bundle(d, a.out)
    if a.zip:
        with zipfile.ZipFile(a.zip, "w", zipfile.ZIP_DEFLATED) as z:
            for dp, _, files in os.walk(a.out):
                for f in files:
                    full = os.path.join(dp, f)
                    z.write(full, os.path.join("RadioVibe Web", os.path.relpath(full, a.out)))
    print("radiovibe_web: %s" % a.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
