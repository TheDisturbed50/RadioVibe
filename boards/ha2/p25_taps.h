// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Made by tools/p25cap/refit.py: the equalizer of this board's P25 receive tap (core/air/air_dfe.h), fitted on
// 4 recordings of 2 transmitters
#define P25_TAPS_UNIT	4465.0f
static const int16_t p25_fwd[42] = {
	0, -2180, -1178, -2030, -1899, -2298, -2114, -2900, -3685, -3710, -4174,
	-2767, -500, 2559, 5288, 7028, 6845, 6068, 4773, 4080, 2865, 1544,
	890, 375, 921, 521, 112, -486, -860, -740, -179, -634, -975,
	-1052, -443, -793, -545, -926, -987, 175, 1256, -2319,
};
static const float p25_back[12] = {
	-1.35461f, 0.15610f, 0.37316f, 0.06652f, -0.10414f, -0.01164f,
	-0.01313f, 0.00245f, 0.00206f, 0.00193f, 0.00062f, -0.00045f,
};
