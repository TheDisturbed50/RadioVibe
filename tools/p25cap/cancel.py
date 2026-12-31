#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""Predictors that put a P25 receive tap's raw signal ahead of itself, to cancel it at the speaker.

    cancel.py [--header boards/ha2/p25_cancel.h] FIT.wav [TEST.wav ...]

The raw signal reaches the speaker amplifier with the decoded voice, and the MCU can only add its opposite late: after
the ADC's window, up to a carrier period of waiting and half of one at the output. The signal is band limited, so its
next tens of microseconds follow from its past. One set of taps for each delay the analog path may add. Prints how much
of each recording (FIT.wav's taps on all of them) a perfect level would take off. Needs numpy"""
import argparse

import numpy as np

from fit import load

TICK, NT, SP = 64000, 8, 2		# one prediction a carrier period; taps, and ticks from one to the next
OWN_US = 31.0				# half the window of three readings, a carrier period, half of one
EXTRA_US = (0, 10, 20, 30, 45, 60, 80, 100)
NOISE = 120.0				# the readings' own, rms, of a signal of 4465
OVER = 6				# the simulation's rate, of TICK


def upsample(x):
    n, m = len(x), len(x) * TICK * OVER // 24000
    s = np.fft.rfft(x)
    y = np.zeros(m // 2 + 1, complex)
    y[:len(s)] = s
    return np.fft.irfft(y, m) * m / n


def rows(u, delay_us):
    t = np.arange(OVER * SP * NT, len(u) - 2 * OVER * 16, OVER)
    return np.stack([u[t - k * SP * OVER] for k in range(NT)], 1), u[t + int(round(delay_us * 1e-6 * TICK * OVER))]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("recs", nargs="+")
    ap.add_argument("--header")
    a = ap.parse_args()
    up = [upsample(load(p)[200:]) for p in a.recs]
    table = []
    for extra in EXTRA_US:
        m, y = rows(up[0], OWN_US + extra)
        w = np.linalg.solve(m.T @ m + len(y) * NOISE ** 2 * np.eye(NT), m.T @ y)
        q = np.round(w * 4096).astype(int)
        if np.abs(q).max() > 32767:
            raise SystemExit("the taps are out of range")
        got = []
        for u in up:
            m, y = rows(u, OWN_US + extra)
            left = np.var(y - m @ (q / 4096)) + NOISE ** 2 * np.sum((q / 4096) ** 2)
            got.append(10 * np.log10(np.var(y) / left))
        print("%3d us more: %s dB" % (extra, " ".join("%.1f" % g for g in got)))
        table.append(q)
    if a.header:
        with open(a.header, "w") as f:
            f.write("// SPDX-License-Identifier: MIT\n// Copyright (c) 2026 The RadioVibe Authors\n"
                    "// Made by tools/p25cap/cancel.py: taps (Q12, newest first) that predict the raw P25 signal, for each delay in us\n"
                    "// the analog path may add to the MCU's own\n")
            f.write("#define P25_CANCEL_HZ\t%d\n#define P25_CANCEL_TAPS\t%d\n#define P25_CANCEL_STEP\t%d\n" % (TICK, NT, SP))
            f.write("static const uint8_t p25_cancel_us[%d] = { %s };\n" % (len(EXTRA_US), ", ".join(map(str, EXTRA_US))))
            f.write("static const int16_t p25_cancel_taps[%d][%d] = {\n" % (len(EXTRA_US), NT))
            for q in table:
                f.write("\t{ %s },\n" % ", ".join(map(str, q)))
            f.write("};\n")


if __name__ == "__main__":
    main()
