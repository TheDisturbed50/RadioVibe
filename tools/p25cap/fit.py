#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""Fit the equalizer of a P25 receive tap (core/air/air_dfe.h) on recordings of a P25 control channel.

    fit.py [--taps boards/ha2/p25_taps.h] [--path tests/host/p25MonitorPath.h] REC.wav ...

Each recording is 16-bit mono at 24 kHz as ha2_update.py --p25-capture saves it, at least 0.8 s of a strong control
channel (its TSDUs open with a sync every 360 symbols). The feed-forward and feedback taps are a joint least squares fit
of the decisions, started from the syncs alone and repeated; every recording is also scored with taps fitted without it.
--taps writes the board's header, --path the receive path as a filter, for the host test. Needs numpy"""
import argparse
import os

import numpy as np

FS, SPS, NF, NB, TSDU = 24000, 5, 41, 12, 360
LEVEL = {1: 3.0, 0: 1.0, 2: -1.0, 3: -3.0}
SYNC = np.array([LEVEL[(0x5575F5FF77FF >> (2 * i)) & 3] for i in range(23, -1, -1)])
OFFSETS = np.arange(-2.5, 1.6, 0.25)


def load(path):
    x = np.frombuffer(open(path, "rb").read()[44:], "<i2").astype(float)
    x -= np.median(x)
    x[:8] = 0
    return x


def c4fm(sym):
    up = np.zeros(len(sym) * SPS)
    up[::SPS] = sym
    t = np.arange(-6 * SPS, 6 * SPS + 1) / SPS
    p = np.sinc(t) * np.cos(np.pi * 0.2 * t) / (1 - (0.4 * t) ** 2 + 1e-12)
    return np.convolve(up, p)[6 * SPS:6 * SPS + len(up)]


def sync_grid(x):
    """The first sync's place and polarity and the clocks' ratio: the correlation with a sync's upper band, folded at
    the TSDU's length"""
    def band(y):
        n = 2 * len(y)
        s = np.fft.rfft(y, n)
        f = np.fft.rfftfreq(n, 1 / FS)
        s[(f < 500) | (f > 3000)] = 0
        return np.fft.irfft(s, n)[:len(y)]

    pad = np.zeros(60)
    ref = band(np.r_[pad, c4fm(SYNC), pad])
    c = np.correlate(band(x), ref, "valid")
    step = TSDU * SPS
    fold = sum(c[i * step:(i + 1) * step] for i in range(len(c) // step))
    k = int(np.abs(fold).argmax())
    pol = np.sign(fold[k])
    at = [k + i * step + int((pol * c[max(0, k + i * step - 3):k + i * step + 4]).argmax()) - min(3, k + i * step)
          for i in range(len(c) // step)]
    slope = np.polyfit(np.arange(len(at)) * step, at, 1)[0]
    return k + 60, pol, slope


class Rec:
    def __init__(self, path):
        self.name = os.path.basename(path)
        self.x = load(path)
        self.c0, self.pol, self.slope = sync_grid(self.x)
        self.k0 = -((self.c0 - 60) // SPS)
        self.known = {}
        for f in range(0, len(self.x) // (TSDU * SPS) + 1):
            for i in range(24):
                self.known[f * TSDU + i - self.k0] = SYNC[i]

    def rows(self, unit, off):
        x = self.x * self.pol / unit
        k = np.arange(self.k0, (len(x) - self.c0) // SPS - 6)
        c = self.c0 + off + k * SPS * self.slope
        i = np.floor(c).astype(int)
        h = NF // 2
        ok = (i - h - 1 >= 0) & (i + h + 2 < len(x))
        idx = np.clip(i[:, None] + np.arange(-h, NF - h), 0, len(x) - 2)
        fr = (c - i)[:, None]
        return x[idx] * (1 - fr) + x[idx + 1] * fr, ok, c


def decide(rows, ok, w, b, known=None):
    hist, d, y = np.zeros(len(b)), np.zeros(len(rows)), rows @ w
    for j in range(len(rows)):
        y[j] -= b @ hist
        q = (3.0 if y[j] > 2 else 1.0 if y[j] > 0 else -1.0 if y[j] > -2 else -3.0) if ok[j] else 0.0
        d[j] = known.get(j, q) if known else q
        hist = np.r_[d[j], hist[:-1]]
    return d, y


def solve(sets):
    a, t, n = np.zeros((NF + NB, NF + NB)), np.zeros(NF + NB), 0
    for d, x, ok in sets:
        h = np.zeros((len(d), NB))
        for i in range(NB):
            h[i + 1:, i] = d[:len(d) - i - 1]
        u = ok.copy()
        u[:NB] = False
        m = np.hstack([x, -h])[u]
        a += m.T @ m
        t += m.T @ d[u]
        n += int(u.sum())
    z = np.linalg.solve(a + 1e-3 * n * np.eye(NF + NB), t)
    return z[:NF], z[NF:]


def best(r, unit, w, b):
    """The timing where the free running decisions read the syncs best: (sync symbols right, -mean square error, ...)"""
    out = []
    for off in OFFSETS:
        x, ok, c = r.rows(unit, off)
        d, y = decide(x, ok, w, b)
        ks = [k for k in r.known if k < len(d) and ok[k]]
        out.append((sum(d[k] == r.known[k] for k in ks) / len(ks), -np.mean((d - y)[ok] ** 2), off, d, x, ok, c))
    return max(out, key=lambda z: z[:2])


def start(r, unit):
    """Taps from one recording: the syncs' symbols whose past is known, then its own decisions"""
    top = None
    for off in (-2, -1, 0, 1):
        x, ok, _ = r.rows(unit, off)
        js = [j for j in r.known if j < len(x) and ok[j] and all(j - q in r.known for q in range(1, 9))]
        h = np.array([[r.known[j - q] for q in range(1, 9)] for j in js])
        a, t = np.hstack([x[js], -h]), np.array([r.known[j] for j in js])
        z = np.linalg.solve(a.T @ a + 0.02 * len(t) * np.eye(a.shape[1]), a.T @ t)
        w, b = z[:NF], np.r_[z[NF:], np.zeros(NB - 8)]
        for _ in range(12):
            d, y = decide(x, ok, w, b, r.known)
            w, b = solve([(d, x, ok)])
        err = np.mean((d - y)[ok] ** 2)
        if top is None or err < top[0]:
            top = (err, w, b)
    return top[1:]


def fit(recs, unit):
    w, b = max((start(r, unit) for r in recs), key=lambda t: sum(best(r, unit, *t)[0] for r in recs))
    for _ in range(4):
        got = [best(r, unit, w, b) for r in recs]
        w, b = solve([(g[3], g[4], g[5]) for g in got if g[0] > 0.9])
    return w, b


def path_filter(recs, unit, w, b, before=2, after=9):
    n = (before + after) * SPS
    a, t = np.zeros((n, n)), np.zeros(n)
    for r in recs:
        _, _, _, d, _, _, c = best(r, unit, w, b)
        ns = (len(d) - 40) * SPS
        tt = c[0] + np.arange(ns) * r.slope
        y = np.interp(tt, np.arange(len(r.x)), r.x * r.pol / unit)
        m = np.zeros((ns, n))
        for s in range(ns):
            for lag in range(s % SPS, n, SPS):
                k = (s - lag) // SPS + before
                if 0 <= k < len(d):
                    m[s, lag] = d[k]
        a += m[200:-200].T @ m[200:-200]
        t += m[200:-200].T @ y[200:-200]
    return np.linalg.solve(a + 1e-6 * np.trace(a) / n * np.eye(n), t)


def table(v, n):
    return "\n".join("\t" + " ".join(s + "," for s in v[i:i + n]) for i in range(0, len(v), n))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("recs", nargs="+")
    ap.add_argument("--taps", help="write the board's taps header")
    ap.add_argument("--path", help="write the host test's receive path")
    a = ap.parse_args()
    recs = [Rec(p) for p in a.recs]
    unit = round(float(np.mean([r.x.std() for r in recs])))
    if len(recs) > 1:
        for r in recs:
            g = best(r, unit, *fit([q for q in recs if q is not r], unit))
            print("%-40s fitted without it: sync symbols %.1f%%, error %.3f" % (r.name, 100 * g[0], -g[1]))
    w, b = fit(recs, unit)
    q = np.round(np.r_[0, w] * 8192).astype(int)
    if np.abs(q).sum() >= 32 * 8192 or np.abs(q).max() > 32767:
        raise SystemExit("the taps are out of range: weak or wrong recordings")
    head = "// SPDX-License-Identifier: MIT\n// Copyright (c) 2026 The RadioVibe Authors\n"
    if a.taps:
        with open(a.taps, "w") as f:
            f.write(head + "// Made by tools/p25cap/fit.py: the equalizer of this board's P25 receive tap (core/air/air_dfe.h), "
                    "fitted on\n// %d recordings\n" % len(recs))
            f.write("#define P25_TAPS_UNIT\t%d.0f\nstatic const int16_t p25_fwd[%d] = {\n%s\n};\n" % (unit, len(q), table([str(v) for v in q], 11)))
            f.write("static const float p25_back[%d] = {\n%s\n};\n" % (NB, table(["%.5ff" % v for v in b], 6)))
    if a.path:
        h = np.round(path_filter(recs, unit, w, b) * 1000).astype(int)
        with open(a.path, "w") as f:
            f.write(head + "// Made by tools/p25cap/fit.py from the same recordings as boards/ha2/p25_taps.h: the receive path as a filter "
                    "(what a\n// symbol of level 1 gives, x 1000 of P25_TAPS_UNIT, from 10 samples before its center, at five samples a "
                    "symbol). It\n// loses the low end, so no linear filter reads the signal behind it\n")
            f.write("static const int16_t path_h[%d] = {\n%s\n};\n" % (len(h), table([str(v) for v in h], 11)))


if __name__ == "__main__":
    main()
