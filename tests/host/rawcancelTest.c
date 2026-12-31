// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// core/dsp/rawcancel.h with a board's taps (tools/p25cap/cancel.py): a signal in the raw P25 signal's band, off the input's
// middle, is known ahead by the delay the taps are for, and its opposite takes most of it off
#include <math.h>
#include <stdio.h>
#include "../../core/dsp/rawcancel.h"
#include "../../boards/ha2/p25_cancel.h"

static int checks, failures;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static double at(double t)	// seconds
{
	static const double hz[] = { 830, 1190, 1510, 1790, 2060, 2390 }, a[] = { 0.3, 0.7, 1.1, 1.3, 1.1, 0.5 };
	double v = 0;

	for (int i = 0; i < 6; i++)
		v += a[i] * sin(2 * M_PI * hz[i] * t + i * i);
	return v * 2800;
}

// What is left, in dB, of the signal delay_us ahead with taps d's prediction taken off
static double left(int d, double delay_us)
{
	rawcancel_t c;
	double all = 0, rest = 0;

	rawcancel_start(&c, 5300);
	for (int n = 0; n < 64000; n++) {
		double t = n / (double)P25_CANCEL_HZ, v = at(t + delay_us * 1e-6);
		int32_t y = rawcancel_step(&c, (int16_t)(at(t) + 5300), p25_cancel_taps[d]);

		if (n < 16000)
			continue;
		all += v * v;
		rest += (v - y) * (v - y);
	}
	return 10 * log10(rest / all);
}

int main(void)
{
	for (int d = 0; d < 8; d++) {
		double own = left(d, 31.0 + p25_cancel_us[d]);

		CHECK(own < (d < 4 ? -14 : d < 6 ? -10 : -6), "%u us more: %.1f dB left", p25_cancel_us[d], own);
		printf("  %3u us more: %.1f dB left\n", p25_cancel_us[d], own);
	}
	CHECK(left(0, 31.0 + 100) > -6, "taps for another delay should not cancel");
	// A loud signal saturates in the line, never wraps
	rawcancel_t c;
	int32_t worst = 0;
	rawcancel_start(&c, 0);
	for (int n = 0; n < 6400; n++) {
		int32_t y = rawcancel_step(&c, (n / 20) & 1 ? 32767 : -32768, p25_cancel_taps[7]);
		worst = y > worst ? y : -y > worst ? -y : worst;
	}
	CHECK(worst < 16384 * 11, "worst %d", (int)worst);
	printf("rawcancelTest: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
