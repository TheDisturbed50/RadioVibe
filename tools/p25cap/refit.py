#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""Fit the taps of a P25 receive tap on several transmitters at once, from recordings the receiver reads already.

    refit.py --symbols ./p25syms [--noise 250] [--taps boards/ha2/p25_taps.h] REC.wav ...

fit.py needs a control channel and starts from nothing; this takes any P25 signal, voice too, and the symbols the
receiver's present taps decide (p25live.c built with -DSYMBOLS), leaving out the bursts where they are wrong. Each
transmitter keeps a level of its own, as the receiver follows it. --noise is added to each recording (rms, of the
signal's unit 4465): taps fitted on clean recordings alone read a noisier input, or a lower signal, worse. Recordings
of one transmitter share the weight: name them TRANSMITTER=REC.wav. Needs numpy"""
import argparse
import re
import subprocess

import numpy as np

from fit import NB, NF, load, table

UNIT, LAG, DRAWS = 4465.0, 13.0, 4


def rows(path, syms, noise, rng):
    x = load(path)
    x = (x + rng.normal(0, noise, len(x))) / UNIT
    c, d = syms[:, 0] - LAG, syms[:, 1]
    i = np.floor(c).astype(int)
    h = NF // 2
    ok = (i - h - 1 >= 0) & (i + h + 2 < len(x))
    ok[:200] = False					# the first sync's search
    ok &= np.convolve((d - syms[:, 2]) ** 2, np.ones(24) / 24, "same") < 0.35
    idx = np.clip(i[:, None] + np.arange(-h, NF - h), 0, len(x) - 2)
    fr = (c - i)[:, None]
    past = np.zeros((len(d), NB))
    for k in range(NB):
        past[k + 1:, k] = d[:len(d) - k - 1]
    return (x[idx] * (1 - fr) + x[idx + 1] * fr)[ok], past[ok], d[ok]


def solve(sets, weight):
    """Taps for all and a level for each, in turn"""
    g = np.ones(len(sets))
    for _ in range(15):
        a, t = 1e-3 * np.eye(NF + NB), np.zeros(NF + NB)
        for (r, h, d), k, w in zip(sets, g, weight):
            m = np.hstack([r * k, -h])
            a += w * (m.T @ m) / len(d)
            t += w * (m.T @ d) / len(d)
        z = np.linalg.solve(a, t)
        y = [r @ z[:NF] for r, _, _ in sets]
        g = np.array([((d + h @ z[NF:]) @ v) / (v @ v) for (_, h, d), v in zip(sets, y)])
        g /= g[0]
    return z, g, [np.mean((d + h @ z[NF:] - k * v) ** 2) for (_, h, d), v, k in zip(sets, y, g)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("recs", nargs="+", help="[TRANSMITTER=]REC.wav; the first one's level is the taps' 1.0")
    ap.add_argument("--symbols", required=True, help="p25live.c built with -DSYMBOLS")
    ap.add_argument("--noise", type=float, default=250)
    ap.add_argument("--taps", help="write the board's taps header")
    a = ap.parse_args()
    rng = np.random.default_rng(4)
    recs = [(r.split("=", 1) if re.match(r"\w+=", r) else (r, r)) for r in a.recs]
    names = [n for n, _ in recs]
    sets, weight = [], []
    for name, path in recs:
        out = subprocess.run([a.symbols, path], capture_output=True, text=True, check=True).stdout
        syms = np.array([[float(v) for v in ln.split()] for ln in out.splitlines()])
        for _ in range(DRAWS):
            sets.append(rows(path, syms, a.noise, rng))
            weight.append(1 / (names.count(name) * DRAWS * len(set(names))))
    z, g, err = solve(sets, weight)
    for i, (name, path) in enumerate(recs):
        print("%-50s level %.2f, error %.3f" % (path[-50:], 1 / g[i * DRAWS], np.mean(err[i * DRAWS:(i + 1) * DRAWS])))
    q = np.round(np.r_[0, z[:NF]] * 8192).astype(int)
    if np.abs(q).sum() >= 32 * 8192 or np.abs(q).max() > 32767:
        raise SystemExit("the taps are out of range: weak or wrong recordings")
    if a.taps:
        with open(a.taps, "w") as f:
            f.write("// SPDX-License-Identifier: MIT\n// Copyright (c) 2026 The RadioVibe Authors\n"
                    "// Made by tools/p25cap/refit.py: the equalizer of this board's P25 receive tap (core/air/air_dfe.h), fitted "
                    "on\n// %d recordings of %d transmitters\n" % (len(recs), len(set(names))))
            f.write("#define P25_TAPS_UNIT\t%.0f.0f\nstatic const int16_t p25_fwd[%d] = {\n%s\n};\n"
                    % (UNIT, len(q), table([str(v) for v in q], 11)))
            f.write("static const float p25_back[%d] = {\n%s\n};\n" % (NB, table(["%.5ff" % v for v in z[NF:]], 6)))


if __name__ == "__main__":
    main()
