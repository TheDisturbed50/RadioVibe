// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Made by tools/p25cap/fit.py from the same recordings as boards/ha2/p25_taps.h: the receive path as a filter (what a
// symbol of level 1 gives, x 1000 of P25_TAPS_UNIT, from 10 samples before its center, at five samples a symbol). It
// loses the low end, so no linear filter reads the signal behind it
static const int16_t path_h[55] = {
	101, 68, -5, -97, -178, -221, -202, -114, 28, 188, 317,
	380, 349, 228, 52, -129, -273, -346, -335, -250, -128, 5,
	108, 159, 155, 115, 52, -8, -44, -51, -35, -7, 21,
	38, 40, 25, 7, -9, -18, -18, -11, -2, 4, 6,
	5, 0, -2, -2, 1, 3, 4, 2, -1, -5, -8,
};
