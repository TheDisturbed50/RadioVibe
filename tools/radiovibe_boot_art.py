#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""radiovibe_boot_art: draw the Desktop 95, Desktop XP, Obsidian, Terminal and Pixel Pager boot pictures the codeplug editor offers (160 x 128).

Vapor Chrome's is the radio's own splash (tests/host/uiSim --geom 160x128 --script "theme:vapor splash:art"). The
other two are drawn here in their themes' own manner: Desktop 95 as a beveled window on the teal desktop with a
chunky pixel wordmark, Desktop XP as the mark in a sun over a blue sky and a green hill with a glossy wordmark, Pixel
Pager as an amber dot-matrix screen; each the mark and the name alone, as Vapor's. Both use the RadioVibe mark
(the sun, the grid floor and the radio's traced outline, as core/ui/ui_screens.c draws it), restyled. Fonts: Press
Start 2P and Silkscreen (SIL OFL), drawn without smoothing, and PT Sans Bold (SIL OFL) for Desktop XP, smoothed; from
the Google Fonts repository (ofl/ptsans/PT_Sans-Web-Bold.ttf saved as PTSans-Bold.ttf).

    python3 tools/radiovibe_boot_art.py --fonts DIR --out site/radiovibe/boot
"""
import argparse
import os

from PIL import Image, ImageDraw, ImageFont

W, H = 160, 128
# The handheld's outline on the mark's 1024 grid (core/ui/ui_screens.c radio_outline) and its screen
RADIO = [(611, 104), (572, 104), (572, 267), (565, 380), (560, 381), (558, 389), (554, 388), (551, 382), (542, 380),
         (548, 375), (546, 326), (521, 321), (496, 323), (491, 327), (490, 377), (475, 376), (475, 348), (469, 343),
         (424, 343), (417, 348), (416, 375), (407, 376), (405, 390), (398, 398), (393, 399), (393, 477), (399, 486),
         (399, 496), (407, 511), (405, 640), (410, 647), (406, 663), (410, 689), (406, 706), (412, 730), (407, 762),
         (407, 838), (409, 855), (414, 865), (425, 875), (436, 879), (601, 879), (614, 874), (623, 866), (630, 847),
         (630, 749), (626, 737), (626, 711), (629, 692), (636, 685), (645, 683), (646, 662), (645, 655), (637, 655),
         (640, 535), (629, 525), (627, 506), (645, 475), (645, 400), (638, 398), (634, 391), (627, 391), (625, 382),
         (619, 380), (611, 257)]
SCREEN = (449, 601, 589, 716)


def mark(img, x0, y0, size, pal, stripes=True):
    """The mark in a size x size box at x0, y0. pal: sun bands (top, middle, low), floor, grid, radio, radio screen"""
    s = size / 1024.0
    big = Image.new("RGBA", (size * 4, size * 4), (0, 0, 0, 0))	# drawn at 4x, then reduced without smoothing
    d = ImageDraw.Draw(big)
    k = 4 * s
    P = lambda x, y: (x * k, y * k)
    cx, cy, r = 512, 452, 400
    sun = Image.new("L", big.size, 0)
    ImageDraw.Draw(sun).ellipse([P(cx - r, cy - r), P(cx + r, cy + r)], fill=255)
    bands = Image.new("RGBA", big.size, (0, 0, 0, 0))
    bd = ImageDraw.Draw(bands)
    bd.rectangle([P(0, 0), P(1024, 260)], fill=pal["sun"][0])
    bd.rectangle([P(0, 260), P(1024, 470)], fill=pal["sun"][1])
    for a, b in ((470, 520), (548, 590), (626, 652)) if stripes else ((470, 652),):
        bd.rectangle([P(0, a), P(1024, b)], fill=pal["sun"][2])
    big.paste(bands, (0, 0), sun)
    d.polygon([P(112, 724), P(912, 724), P(992, 1000), P(32, 1000)], fill=pal["floor"])
    d.rectangle([P(32, 700), P(992, 724)], fill=pal["grid"])
    w = max(1, int(24 * k))
    for x in (512, 682, 342, 872, 152):
        d.line([P(512, 712), P(x, 1000)], fill=pal["grid"], width=w)
    for y, a, b in ((760, 80, 944), (830, 60, 964), (930, 40, 984)):
        d.line([P(a, y), P(b, y)], fill=pal["grid"], width=w)
    d.polygon([P(x, y) for x, y in RADIO], fill=pal["radio"])
    d.rectangle([P(SCREEN[0], SCREEN[1]), P(SCREEN[2], SCREEN[3])], fill=pal["screen"])
    small = big.resize((size, size), Image.NEAREST)
    img.paste(small, (x0, y0), small)


def text(d, xy, s, font, fill, anchor="la"):
    d.fontmode = "1"
    d.text(xy, s, font=font, fill=fill, anchor=anchor)


def bevel(d, box, light, dark, face=None):
    x0, y0, x1, y1 = box
    if face is not None:
        d.rectangle(box, fill=face)
    d.line([(x0, y1), (x0, y0), (x1, y0)], fill=light)
    d.line([(x0, y1), (x1, y1), (x1, y0)], fill=dark)


def desktop95(fonts):
    img = Image.new("RGB", (W, H), (0, 128, 128))
    d = ImageDraw.Draw(img)
    big = ImageFont.truetype(os.path.join(fonts, "PressStart2P-Regular.ttf"), 8)
    small = ImageFont.truetype(os.path.join(fonts, "Silkscreen-Regular.ttf"), 8)
    # the window: a raised gray frame, a navy title bar with its close box
    win = (10, 8, 149, 119)
    d.rectangle(win, fill=(192, 192, 192))
    bevel(d, win, (255, 255, 255), (0, 0, 0))
    bevel(d, (win[0] + 1, win[1] + 1, win[2] - 1, win[3] - 1), (223, 223, 223), (128, 128, 128))
    d.rectangle((13, 11, 146, 21), fill=(0, 0, 128))
    text(d, (16, 12), "RadioVibe 95", small, (255, 255, 255))
    bevel(d, (137, 12, 145, 20), (255, 255, 255), (0, 0, 0), (192, 192, 192))
    d.line([(139, 14), (143, 18)], fill=(0, 0, 0))
    d.line([(143, 14), (139, 18)], fill=(0, 0, 0))
    # the mark in a sunken well: flat colors, the 16-color desktop's
    well = (54, 30, 105, 81)
    bevel(d, well, (128, 128, 128), (255, 255, 255), (0, 128, 128))
    mark(img, 55, 31, 50, {"sun": [(255, 255, 0), (255, 128, 0), (255, 0, 255)], "floor": (0, 0, 128),
                           "grid": (0, 255, 255), "radio": (0, 0, 0), "screen": (128, 128, 128)})
    # the wordmark, chunky and black
    text(d, (80, 94), "RadioVibe", big, (0, 0, 0), "ma")
    text(d, (81, 94), "RadioVibe", big, (0, 0, 0), "ma")	# a pixel wider: bold, as the title fonts were
    return img


def xp(fonts):
    img = Image.new("RGB", (W, H))
    d = ImageDraw.Draw(img)
    # the sky, lighter at the top, and a rolling green hill with a lit crest
    for y in range(H):
        t = y / (H - 1)
        d.line([(0, y), (W, y)], fill=(int(98 - 40 * t), int(160 - 44 * t), int(244 - 14 * t)))
    d.ellipse((-70, 92, 230, 260), fill=(122, 184, 72))
    d.ellipse((-70, 96, 230, 264), fill=(78, 154, 44))
    # the mark in a white-ringed disc
    d.ellipse((47, 5, 112, 70), fill=(255, 255, 255))
    d.ellipse((49, 7, 110, 68), fill=(36, 90, 200))
    disc = Image.new("L", (W, H), 0)
    ImageDraw.Draw(disc).ellipse((50, 8, 109, 67), fill=255)
    m = Image.new("RGB", (W, H), (36, 90, 200))
    mark(m, 47, 7, 66, {"sun": [(255, 214, 64), (255, 128, 64), (255, 61, 154)], "floor": (20, 60, 150),
                        "grid": (120, 200, 255), "radio": (16, 6, 28), "screen": (70, 24, 110)})
    img.paste(m, (0, 0), disc)
    # the wordmark: bold white with a blue drop shadow, "Vibe" in the green of the era's start key
    f = ImageFont.truetype(os.path.join(fonts, "PTSans-Bold.ttf"), 25)
    for dx, dy in ((2, 2), (1, 1)):
        d.text((80 + dx, 74 + dy), "RadioVibe", font=f, fill=(10, 44, 128), anchor="ma")
    wr = d.textlength("Radio", font=f)
    x0 = 80 - d.textlength("RadioVibe", font=f) / 2
    d.text((x0, 74), "Radio", font=f, fill=(255, 255, 255))
    d.text((x0 + wr, 74), "Vibe", font=f, fill=(170, 240, 130))
    return img


def obsidian(fonts):
    img = Image.new("RGB", (W, H), (4, 2, 8))
    d = ImageDraw.Draw(img)
    # a violet glow rising from below the mark, on black
    for r in range(70, 0, -2):
        t = r / 70
        c = (int(4 + 34 * (1 - t) ** 2), int(2 + 10 * (1 - t) ** 2), int(8 + 64 * (1 - t) ** 2))
        d.ellipse((80 - r * 1.4, 40 - r, 80 + r * 1.4, 40 + r), fill=c)
    # the mark in a glossy violet-ringed disc: a bright rim, a darker band, the lit top edge
    d.ellipse((47, 5, 112, 70), fill=(150, 96, 232))
    d.ellipse((49, 7, 110, 68), fill=(40, 14, 84))
    disc = Image.new("L", (W, H), 0)
    ImageDraw.Draw(disc).ellipse((50, 8, 109, 67), fill=255)
    m = Image.new("RGB", (W, H), (26, 8, 54))
    mark(m, 47, 7, 66, {"sun": [(255, 140, 230), (200, 70, 220), (120, 40, 210)], "floor": (24, 8, 48),
                        "grid": (176, 120, 255), "radio": (6, 3, 12), "screen": (92, 36, 168)})
    img.paste(m, (0, 0), disc)
    gloss = Image.new("L", (W, H), 0)
    ImageDraw.Draw(gloss).ellipse((56, 10, 103, 34), fill=60)
    gloss = Image.composite(gloss, Image.new("L", (W, H), 0), disc)
    img.paste((255, 255, 255), (0, 0), gloss)
    # the wordmark: white with a violet glow under it, "Vibe" in the magenta of the theme's key
    f = ImageFont.truetype(os.path.join(fonts, "PTSans-Bold.ttf"), 25)
    for dx, dy in ((2, 2), (1, 1)):
        d.text((80 + dx, 74 + dy), "RadioVibe", font=f, fill=(60, 20, 120), anchor="ma")
    wr = d.textlength("Radio", font=f)
    x0 = 80 - d.textlength("RadioVibe", font=f) / 2
    d.text((x0, 74), "Radio", font=f, fill=(240, 232, 255))
    d.text((x0 + wr, 74), "Vibe", font=f, fill=(216, 96, 204))
    # a thin glossy rule under the name
    d.line([(36, 106), (124, 106)], fill=(60, 20, 116))
    d.line([(52, 106), (108, 106)], fill=(150, 96, 232))
    return img


def pager(fonts):
    amber, dim, dark, bg = (255, 176, 0), (122, 84, 0), (42, 29, 0), (10, 7, 0)
    img = Image.new("RGB", (W, H), bg)
    d = ImageDraw.Draw(img)
    big = ImageFont.truetype(os.path.join(fonts, "PressStart2P-Regular.ttf"), 8)
    small = ImageFont.truetype(os.path.join(fonts, "Silkscreen-Regular.ttf"), 8)
    # the mark in amber alone: the sun's bands in amber, the radio cut out of it, as large as Vapor's
    mark(img, 40, 4, 80, {"sun": [amber, amber, amber], "floor": dark, "grid": amber, "radio": bg, "screen": dim})
    # the wordmark, a glow under it, and a rule
    text(d, (81, 95), "RADIOVIBE", big, dim, "ma")
    text(d, (80, 94), "RADIOVIBE", big, amber, "ma")
    d.line([(44, 107), (116, 107)], fill=dim)
    # the dot-matrix look: every other row of pixels a shade darker
    px = img.load()
    for y in range(1, H, 2):
        for x in range(W):
            r, g, b = px[x, y]
            px[x, y] = (r * 3 // 4, g * 3 // 4, b * 3 // 4)
    return img


def terminal(fonts):
    """An old IBM monochrome monitor: the mark and the name in green phosphor on black, a block cursor after the name
    and scan lines, as the radio's Terminal theme draws its background"""
    green, dim, dark, bg = (48, 255, 96), (24, 120, 48), (0, 48, 16), (0, 22, 6)
    img = Image.new("RGB", (W, H), bg)
    d = ImageDraw.Draw(img)
    vt = ImageFont.truetype(os.path.join(fonts, "VT323-Regular.ttf"), 26)
    small = ImageFont.truetype(os.path.join(fonts, "VT323-Regular.ttf"), 16)
    mark(img, 44, 4, 72, {"sun": [green, green, green], "floor": dark, "grid": green, "radio": bg, "screen": dim})
    # a DOS prompt, the name, then a block cursor: the three centered together
    wp, wn = d.textlength("C:\\>", font=small), d.textlength("RadioVibe", font=vt)
    x = round(80 - (wp + 3 + wn + 3 + 7) / 2)
    text(d, (x, 84), "C:\\>", small, dim, "la")
    text(d, (x + wp + 3, 76), "RadioVibe", vt, green, "la")
    cx = x + wp + 3 + wn + 3
    d.rectangle([(cx, 82), (cx + 6, 96)], fill=green)	# the block cursor
    d.line([(30, 106), (130, 106)], fill=dim)
    # the scan lines: every second row darker, the phosphor's glow kept on the lit pixels
    px = img.load()
    for y in range(1, H, 2):
        for x in range(W):
            r, g, b = px[x, y]
            px[x, y] = (0, 6, 2) if (r, g, b) == bg else (r * 3 // 4, g * 3 // 4, b * 3 // 4)
    return img


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--fonts", required=True, help="a folder with PressStart2P-Regular.ttf, Silkscreen-Regular.ttf, VT323-Regular.ttf and PTSans-Bold.ttf")
    ap.add_argument("--out", default="site/radiovibe/boot")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    desktop95(a.fonts).save(os.path.join(a.out, "desktop95.png"))
    xp(a.fonts).save(os.path.join(a.out, "xp.png"))
    obsidian(a.fonts).save(os.path.join(a.out, "obsidian.png"))
    pager(a.fonts).save(os.path.join(a.out, "pager.png"))
    # Terminal was retired in bringup 83: terminal() stays for reference, no picture
    print("radiovibe_boot_art: %s" % a.out)


if __name__ == "__main__":
    main()
