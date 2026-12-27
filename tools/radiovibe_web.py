#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""radiovibe_web: build RadioVibe's web tools for the HA2, a folder to run on the user's own computer.

Two pages over the programming cable (Web Serial, Chrome or Edge):
  index.html           Firmware: a live update of a radio running RadioVibe (the AT32F403A loader, no key
                       combination), or the vendor bootloader's update mode (PTT + PF1 at power-on)
  codeplug/index.html  Codeplug: RadioFoundry's Codeplug Editor (channels, zones, contacts, APRS, settings), read from
                       and written to the radio, or to a file

Both come from RadioFoundry's web site (site/), built here and cut down to the HA2: its scripts, its data and the
editor's page, with RadioVibe's header and colors (site/radiovibe/). Web Serial needs a page served from localhost or
https, so the folder carries its own small server: "Start RadioVibe Web.py" serves it on http://127.0.0.1 and opens
the browser.

    python3 tools/radiovibe_web.py --out build/radiovibe-web
    python3 tools/radiovibe_web.py --out build/radiovibe-web --zip build/radiovibe-web.zip
"""
import argparse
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
import webbrowser

HERE = os.path.dirname(os.path.abspath(__file__))
PORTS = [8137, 8138, 8139, 0]           # the same address each time when it is free, so the browser keeps its port grant


class Quiet(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map, ".js": "text/javascript",
                      ".mjs": "text/javascript", ".json": "application/json", ".svg": "image/svg+xml"}

    def end_headers(self):
        self.send_header("Cache-Control", "no-cache")       # a new bundle is used as soon as it is unpacked
        super().end_headers()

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
    Site(out, "https://github.com/radiofoundry/radiofoundry", "main").build()


def header(mark, current):
    """RadioVibe's header for the editor page, as the firmware page's first window: the title bar with the theme switch,
    then the mark, the name, a line and the two pages"""
    def link(href, text, page):
        return '<a href="%s"%s>%s</a>' % (href, ' aria-current="page"' if page == current else "", text)
    themes = "".join('<input type="radio" name="rv-theme" id="rv-th-%s" value="%s"><label for="rv-th-%s">%s</label>' % (v, v, v, t)
                     for v, t in (("vapor", "Vapor"), ("desktop95", "Desktop 95"), ("xp", "Desktop XP"), ("pager", "Pager")))
    return ('<div class="win rv-top"><div class="bar"><span>RadioVibe - HA2</span>'
            '<fieldset class="rv-theme"><legend>Theme</legend>%s</fieldset></div>'
            '<div class="body"><a class="rv-brand" href="../index.html">%s<b><span class="w1">Radio</span><span class="w2">Vibe</span></b></a>'
            '<p>Channels, zones, APRS and settings for the Ailunce HA2, read from and written to the radio or a file.</p>'
            '<nav class="rv-nav" aria-label="Pages">%s%s</nav></div></div>'
            % (themes, mark, link("../index.html", "Firmware", "firmware"), link("index.html", "Codeplug", "codeplug")))


THEME_SCRIPT = ('<script>try{var t=localStorage.getItem("radiovibe-theme");document.documentElement.dataset.theme='
                '["vapor","desktop95","xp","pager"].indexOf(t)>=0?t:"vapor"}catch(e){document.documentElement.dataset.theme="vapor"}</script>')
THEME_SWITCH = '''<script>
(function(){var cur=document.documentElement.dataset.theme;
for(var r of document.querySelectorAll('input[name="rv-theme"]')){if(r.value===cur)r.checked=true;
r.addEventListener("change",function(e){document.documentElement.dataset.theme=e.target.value;
try{localStorage.setItem("radiovibe-theme",e.target.value)}catch(x){}});}})();
</script>'''


def editor_page(html, mark):
    """The site's Codeplug Editor page with RadioVibe's header, colors and theme, and nothing that leads elsewhere"""
    html = re.sub(r"<title>.*?</title>", "<title>RadioVibe - Codeplug (HA2)</title>", html, count=1, flags=re.S)
    html = re.sub(r'<script>try\{var t=localStorage\.getItem\("rfoundry-theme"\).*?</script>', THEME_SCRIPT, html, count=1, flags=re.S)
    html = re.sub(r"<header class=\"site-header\">.*?</header>", "", html, count=1, flags=re.S)
    html = html.replace('<main id="main">', '<main id="main">\n' + header(mark, "codeplug"), 1)
    # the editor in a window, as the firmware page's sections
    html = re.sub(r'(<div id="editor".*?</div>)', r'<div class="win rv-editor-win"><div class="bar"><span>CODEPLUG EDITOR</span></div>'
                  r'<div class="body">\1</div></div>', html, count=1, flags=re.S)
    html = re.sub(r"<footer class=\"site-footer\">.*?</footer>",
                  '<footer class="rv-footer wrap small muted"><p>RadioVibe, based on RadioFoundry\'s Codeplug Editor (MIT).</p></footer>',
                  html, count=1, flags=re.S)
    html = re.sub(r'<link rel="alternate"[^>]*>\s*', "", html)
    fonts = ('<link href="https://fonts.googleapis.com/css2?family=Press+Start+2P&family=VT323&family=IBM+Plex+Mono:wght@400;500;600&family=Silkscreen:wght@400;700'
             '&family=Audiowide&family=PT+Sans:wght@400;700&display=swap" rel="stylesheet">')
    html = re.sub(r'(<link rel="stylesheet" href="\.\./static/css/site\.css[^"]*">)',
                  lambda m: m.group(1) + "\n" + fonts + '\n<link rel="stylesheet" href="../radiovibe/editor-skin.css">', html, count=1)
    return html.replace("</body>", THEME_SWITCH + "\n</body>", 1)


def bundle(site, out):
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(out)
    # the site's scripts, styles and fonts; not its screenshots and pictures of other radios
    shutil.copytree(os.path.join(site, "static"), os.path.join(out, "static"),
                    ignore=lambda d, names: [n for n in names if (os.path.basename(d) == "img" and n in ("screens", "social.png"))
                                             or (os.path.basename(d) == "radios" and not n.startswith(RADIO))])
    shutil.copytree(os.path.join(site, "data"), os.path.join(out, "data"))
    # the HA2 alone: the editor and the flasher's data name only it
    p = os.path.join(out, "data", "radios.json")
    radios = json.load(open(p, encoding="utf-8"))
    radios["radios"] = [r for r in radios["radios"] if r["id"] == RADIO]
    radios["planned"] = []
    if not radios["radios"]:
        raise SystemExit("radiovibe_web: the site lists no %s" % RADIO)
    json.dump(radios, open(p, "w", encoding="utf-8"))
    # the flash data: the loader's entry for the HA2 alone (the firmware page reads f4stub.boards.ha2)
    p = os.path.join(out, "data", "flash-boards.json")
    fb = json.load(open(p, encoding="utf-8"))
    fb = {"format": fb.get("format"), "f4stub": {**fb["f4stub"], "boards": {RADIO: fb["f4stub"]["boards"][RADIO]}}}
    json.dump(fb, open(p, "w", encoding="utf-8"))
    p = os.path.join(out, "data", "site.json")
    meta = json.load(open(p, encoding="utf-8"))
    meta.setdefault("reports", {})["sentry_dsn"] = ""   # nothing leaves the page
    json.dump(meta, open(p, "w", encoding="utf-8"))
    # RadioVibe's own pages and assets
    os.makedirs(os.path.join(out, "radiovibe"))
    for f in ("radiovibe.css", "editor-skin.css", "firmware.js", "ymodem.js"):
        shutil.copy(os.path.join(SKIN, f), os.path.join(out, "radiovibe", f))
    # the ready-made boot pictures, the splash in each RadioVibe theme (tests/host/uiSim --geom 160x128 --script
    # "theme:<theme> splash:art"): kept in the editor, offered on the Radio tab, written to the radio when chosen
    shutil.copytree(os.path.join(SKIN, "boot"), os.path.join(out, "radiovibe", "boot"))
    presets = [{"id": i, "name": n, "src": "radiovibe/boot/%s.png" % i}
               for i, n in (("vapor", "Vapor Chrome"), ("desktop95", "Desktop 95"), ("xp", "Desktop XP"),
                            ("pager", "Pixel Pager"))]
    json.dump(presets, open(os.path.join(out, "data", "boot-presets.json"), "w", encoding="utf-8"))
    index = open(os.path.join(SKIN, "index.html"), encoding="utf-8").read()
    shutil.copy(os.path.join(SKIN, "index.html"), os.path.join(out, "index.html"))
    mark = re.search(r'<svg class="mark".*?</svg>', index, re.S).group(0)
    os.makedirs(os.path.join(out, "codeplug"))
    html = open(os.path.join(site, "codeplug", "index.html"), encoding="utf-8").read()
    open(os.path.join(out, "codeplug", "index.html"), "w", encoding="utf-8").write(editor_page(html, mark))
    open(os.path.join(out, "Start RadioVibe Web.py"), "w", encoding="utf-8", newline="\n").write(LAUNCHER)
    open(os.path.join(out, "README.txt"), "w", encoding="utf-8").write(
        "RadioVibe Web for the Ailunce HA2\n\n"
        "Double-click \"Start RadioVibe Web.py\" (or run: python \"Start RadioVibe Web.py\"). It opens\n"
        "http://127.0.0.1:8137/index.html in your browser; use Chrome or Edge (Web Serial). Keep its window open\n"
        "while you use the pages.\n\n"
        "  Firmware  write a RadioVibe image: live over the programming cable, or through update mode\n"
        "  Codeplug  read, edit and write the radio's channels, zones, contacts, APRS and settings, or a file\n")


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
