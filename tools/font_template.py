#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""font_template: the designer sheet the codeplug editor offers for a font of one's own, filled with the radio's
standard font (Spleen, BSD-2-Clause, LICENSES/BSD-2-Clause.txt). Needs Pillow. The layout is site/static/js/codeplug/font.js's.

    python3 tools/font_template.py        # writes site/static/img/font-template.png
"""
import os
import re

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SIZES = [(5, 8), (6, 12), (8, 16), (12, 24)]
COLS, LINES, GAP, GLYPHS = 16, 7, 4, 99


def glyphs(w, h):
    text = open(os.path.join(ROOT, "core/ui/fonts/spleen_%dx%d.inc" % (w, h))).read()

    def array(name):
        body = re.search(r"_%s\[[^\]]*\] = \{(.*?)\};" % name, text, re.S).group(1)
        return [int(v, 0) for v in re.findall(r"0x[0-9A-Fa-f]+|\d+", re.sub(r"//.*|/\*.*?\*/", "", body))]

    bits, index = array("bits"), array("index")
    missing = int(re.search(r"_MISSING\s+(\w+)", text).group(1).rstrip("uU"), 0)
    for n in range(GLYPHS):
        if n >= 95 and missing >> (n - 95) & 1:
            yield n, 0, []
            continue
        top, rows = bits[index[n]], bits[index[n] + 1]
        bpr = (w + 7) // 8
        data = bits[index[n] + 2:index[n] + 2 + rows * bpr]
        yield n, top, [data[k * bpr:(k + 1) * bpr] for k in range(rows)]


def main():
    width = max(COLS * (w + 1) + 1 for w, _ in SIZES)
    height = sum(LINES * (h + 1) + 1 for _, h in SIZES) + GAP * (len(SIZES) - 1)
    im = Image.new("RGB", (width, height), (128, 128, 128))
    y0 = 0
    for w, h in SIZES:
        for y in range(LINES * (h + 1) + 1):
            for x in range(COLS * (w + 1) + 1):
                grid = x % (w + 1) == 0 or y % (h + 1) == 0
                im.putpixel((x, y0 + y), (255, 0, 255) if grid else (255, 255, 255))
        for n, top, rows in glyphs(w, h):
            cx, cy = n % COLS * (w + 1) + 1, y0 + n // COLS * (h + 1) + 1
            for k, row in enumerate(rows):
                for x in range(w):
                    if row[x // 8] >> (7 - x % 8) & 1:
                        im.putpixel((cx + x, cy + top + k), (0, 0, 0))
        y0 += LINES * (h + 1) + 1 + GAP
    out = os.path.join(ROOT, "site/static/img/font-template.png")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    im.save(out)
    print(out, im.size)


if __name__ == "__main__":
    main()
