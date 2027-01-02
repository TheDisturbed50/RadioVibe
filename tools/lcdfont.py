#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""lcdfont: draw the LCD font (Settings > Display > Font), dot-matrix letters and 7-segment digits, as the C data of
core/ui/fonts/lcd.inc, in the cells of the Spleen 6x12, 8x16 and 12x24 fonts it stands in for.

    python3 tools/lcdfont.py > core/ui/fonts/lcd.inc

The 5x7 letters are the classic character-LCD shapes, as in Adafruit GFX's glcdfont.c (BSD-2-Clause, Copyright (c)
2012 Adafruit Industries; LICENSES/BSD-2-Clause.txt); g, j, p, q and y have their own rows below the baseline."""

# ASCII 0x20..0x7E, 5 columns each, bit 0 the top row
G=("0000000000 00005F0000 0007000700 147F147F14 242A7F2A12 2313086462 3649552250 0005030000 001C224100 0041221C00 "
"14083E0814 08083E0808 0050300000 0808080808 0060600000 2010080402 3E5149453E 00427F4000 4261514946 2141454B31 "
"1814127F10 2745454539 3C4A494930 0171090503 3649494936 064949291E 0036360000 0056360000 0814224100 1414141414 "
"0041221408 0201510906 324979413E 7E1111117E 7F49494936 3E41414122 7F4141221C 7F49494941 7F09090901 3E4149497A "
"7F0808087F 00417F4100 2040413F01 7F08142241 7F40404040 7F020C027F 7F0408107F 3E4141413E 7F09090906 3E4151215E "
"7F09192946 4649494931 01017F0101 3F4040403F 1F2040201F 3F4038403F 6314081463 0708700807 6151494543 007F414100 "
"0204081020 0041417F00 0402010204 4040404040 0001020400 2054545478 7F48444438 3844444420 384444487F 3854545418 "
"087E090102 0C5252523E 7F08040478 00447D4000 2040443D00 7F10284400 00417F4000 7C04180478 7C08040478 3844444438 "
"7C14141408 081414187C 7C08040408 4854545420 043F444020 3C4040207C 1C2040201C 3C4030403C 4428102844 0C5050503C "
"4464544C44 0008364100 00007F0000 0041360800 1008081008").split()
assert len(G) == 95
# letters with tails: 5 x 9 rows, the last two below the baseline
TAILS = {
    "g": ["00000", "00000", "01111", "10001", "10001", "10001", "01111", "00001", "01110"],
    "j": ["00010", "00000", "00110", "00010", "00010", "00010", "00010", "10010", "01100"],
    "p": ["00000", "00000", "11110", "10001", "10001", "10001", "11110", "10000", "10000"],
    "q": ["00000", "00000", "01111", "10001", "10001", "10001", "01111", "00001", "00001"],
    "y": ["00000", "00000", "10001", "10001", "10001", "10001", "01111", "00001", "01110"],
}
SEG = {"0": "abcdef", "1": "bc", "2": "abged", "3": "abgcd", "4": "fgbc", "5": "afgcd", "6": "afgedc", "7": "abc",
       "8": "abcdefg", "9": "abcdfg"}
# per cell size: column widths, row heights (9 rows), gaps, top and left of the letters; the digits' width, height,
# stroke, top and left
CELLS = {
    (6, 12): ([1] * 5, [1, 1, 1, 1, 1, 1, 1, 1, 1], 0, 0, 2, 0, None),
    (8, 16): (None, None, 0, 0, 0, 0, (6, 14, 2, 0, 0)),    # letters: medium()
    (12, 24): ([2] * 5, [3, 3, 3, 3, 3, 3, 3, 2, 2], 0, 1, 0, 1, (10, 20, 2, 1, 1)),
}


def rows_of(ch):
    if ch in TAILS:
        return [[int(v) for v in r] for r in TAILS[ch]]
    b = bytes.fromhex(G[ord(ch) - 32])
    return [[(b[x] >> y) & 1 for x in range(5)] for y in range(7)] + [[0] * 5, [0] * 5]


# The 8x16 size (channel names and frequencies in dual watch) has 2 px strokes throughout, as its digits do: each dot is
# 2 x 2, overlapping the next. M, W, m and w are 7 wide, or those strokes close them up
_M = ["1100011"] * 2 + ["1110111"] * 2 + ["1111111"] * 2 + ["1101011"] * 2 + ["1100011"] * 6
_m = ["1110110"] * 2 + ["1111111"] * 2 + ["1101011"] * 6
WIDE = {"M": (0, _M), "W": (0, _M[::-1]), "m": (4, _m),
        "w": (4, ["1100011"] * 4 + ["1101011"] * 2 + ["1111111"] * 2 + ["0110110"] * 2)}


def medium(ch, w, h):
    cell = [[0] * w for _ in range(h)]
    if ch in WIDE:
        top, art = WIDE[ch]
        for y, row in enumerate(art, top):
            for x, v in enumerate(row):
                cell[y][x] = int(v)
        return cell
    for r, row in enumerate(rows_of(ch)):
        for y in ((r * 2, r * 2 + 1) if r < 7 else (14 + r - 7,)):   # the two rows of a tail are 1 px each
            for x in range(5):
                if row[x]:
                    cell[y][x] = cell[y][x + 1] = 1
    return cell


def letter(ch, w, h):
    if (w, h) == (8, 16):
        return medium(ch, w, h)
    cols, rows, gapx, gapy, top, left, _ = CELLS[w, h]
    cell = [[0] * w for _ in range(h)]
    y = top
    for r, rh in zip(rows_of(ch), rows):
        x = left
        for on, cw in zip(r, cols):
            if on:
                for yy in range(y, min(h, y + max(1, rh - gapy))):
                    for xx in range(x, x + cw - gapx):
                        cell[yy][xx] = 1
            x += cw
        y += rh
    return cell


def digit(ch, w, h):
    dw, dh, t, top, left = CELLS[w, h][6]
    cell = [[0] * w for _ in range(h)]
    m = (dh - t) // 2
    box = {"a": (1, 0, dw - 1, t), "g": (1, m, dw - 1, m + t), "d": (1, dh - t, dw - 1, dh),
           "f": (0, 1, t, m + t // 2), "b": (dw - t, 1, dw, m + t // 2),
           "e": (0, m + (t + 1) // 2, t, dh - 1), "c": (dw - t, m + (t + 1) // 2, dw, dh - 1)}
    if ch == "1":   # centered, or "1W" reads as "IW"
        x0 = (dw - t) // 2
        box["b"] = (x0, 1, x0 + t, m + t // 2)
        box["c"] = (x0, m + (t + 1) // 2, x0 + t, dh - 1)
    for s in SEG[ch]:
        x0, y0, x1, y1 = box[s]
        for y in range(y0, y1):
            for x in range(x0, x1):
                cell[top + y][left + x] = 1
    return cell


def main():
    print("// SPDX-License-Identifier: MIT")
    print("// Copyright (c) 2026 The RadioVibe Authors")
    print("// Generated by tools/lcdfont.py. Do not edit. Glyphs 0x20..0x7E, as font.h stores them")
    print("// Letter shapes as in Adafruit GFX glcdfont.c, BSD-2-Clause, Copyright (c) 2012 Adafruit Industries")
    for w, h in CELLS:
        bpr = (w + 7) // 8
        bits, index = [], []
        for code in range(32, 127):
            ch = chr(code)
            cell = digit(ch, w, h) if ch in SEG and CELLS[w, h][6] else letter(ch, w, h)
            ink = [y for y in range(h) if any(cell[y])]
            top, n = (ink[0], ink[-1] - ink[0] + 1) if ink else (0, 0)
            index.append(len(bits))
            bits += [top, n]
            for y in range(top, top + n):
                v = 0
                for x in range(w):
                    v |= cell[y][x] << (bpr * 8 - 1 - x)
                bits += list(v.to_bytes(bpr, "big"))
        for name, data, kind in (("bits", bits, "uint8_t"), ("index", index, "uint16_t")):
            print("static const %s lcd_%dx%d_%s[] = {" % (kind, w, h, name))
            for i in range(0, len(data), 24):
                print("\t" + " ".join("%d," % v for v in data[i:i + 24]))
            print("};")


if __name__ == "__main__":
    main()
