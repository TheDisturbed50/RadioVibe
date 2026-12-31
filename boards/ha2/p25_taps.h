// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Made by tools/p25cap/fit.py: the equalizer of this board's P25 receive tap (core/air/air_dfe.h), fitted on
// 6 recordings
#define P25_TAPS_UNIT	4461.0f
static const int16_t p25_fwd[42] = {
	0, -5281, 63, -890, -2706, -2738, -3270, -4843, -6615, -6427, -5730,
	-5249, -5053, -4539, -3401, -3935, -3432, -2174, -540, 1036, 4259, 7671,
	9164, 8504, 7648, 6926, 5663, 4088, 3140, 2779, 2679, 2698, 2756,
	1096, -19, -516, 461, 751, 461, 507, 1286, -1903,
};
static const float p25_back[12] = {
	-1.05564f, -0.26687f, 0.17272f, 0.43823f, 0.00367f, -0.07932f,
	-0.09290f, 0.00889f, -0.00754f, 0.01082f, 0.00616f, 0.00618f,
};
