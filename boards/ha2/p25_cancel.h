// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Made by tools/p25cap/cancel.py: taps (Q12, newest first) that predict the raw P25 signal, for each delay in us
// the analog path may add to the MCU's own
#define P25_CANCEL_HZ	64000
#define P25_CANCEL_TAPS	8
#define P25_CANCEL_STEP	2
static const uint8_t p25_cancel_us[8] = { 0, 10, 20, 30, 45, 60, 80, 100 };
static const int16_t p25_cancel_taps[8][8] = {
	{ 7428, -2711, -1651, -71, 512, 280, 153, -311 },
	{ 8615, -3979, -2119, 33, 719, 288, 333, -507 },
	{ 9715, -5248, -2573, 187, 883, 283, 609, -775 },
	{ 10469, -6191, -2883, 325, 962, 287, 874, -1024 },
	{ 11745, -8011, -3367, 593, 999, 356, 1520, -1640 },
	{ 12634, -9623, -3643, 751, 932, 523, 2269, -2389 },
	{ 13080, -11171, -3794, 728, 816, 829, 3365, -3549 },
	{ 12737, -11826, -3850, 599, 714, 1101, 4357, -4651 },
};
