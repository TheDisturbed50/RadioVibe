#!/usr/bin/env python3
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
