// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The spectrum analyzer's sweep bookkeeping (core/radio/spectrum.h): bin frequencies, readings in order, the peak hold
#include <stdio.h>
#include "radio/spectrum.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

int main(void)
{
	static spectrum_t s;
	const spectrum_cfg_t c = { 146520000u, 25000u, 80u };
	spectrum_reset(&s, &c);
	// The center at bin bins / 2, a step a bin
	CHECK(spectrum_bin_hz(&s.cfg, 40) == 146520000u);
	CHECK(spectrum_bin_hz(&s.cfg, 0) == 146520000u - 40u * 25000u);
	CHECK(spectrum_bin_hz(&s.cfg, 79) == 146520000u + 39u * 25000u);
	// A span reaching below 0 Hz starts at 0
	const spectrum_cfg_t low = { 100000u, 25000u, 80u };
	CHECK(spectrum_bin_hz(&low, 0) == 0u);
	// The bins clamped to 2..SPECTRUM_BINS_MAX
	const spectrum_cfg_t wide = { 146520000u, 25000u, 250u }, one = { 146520000u, 25000u, 1u };
	spectrum_reset(&s, &wide);
	CHECK(s.cfg.bins == SPECTRUM_BINS_MAX);
	spectrum_reset(&s, &one);
	CHECK(s.cfg.bins == 2u);

	// Readings fill the bins in order; the last of a sweep says so and starts over
	spectrum_reset(&s, &c);
	CHECK(s.dbm[0] == SPECTRUM_FLOOR_DBM && s.peak[79] == SPECTRUM_FLOOR_DBM);
	bool ended = false;
	for (unsigned i = 0; i < 80u; i++)
		ended = spectrum_put(&s, i == 10u ? -60 : -120);
	CHECK(ended && s.sweeps == 1u && s.next == 0u);
	CHECK(s.dbm[10] == -60 && s.peak[10] == -60 && s.dbm[11] == -120);
	CHECK(spectrum_strongest(&s) == 10u);
	// Readings past an int8_t are clamped
	spectrum_put(&s, -200);
	CHECK(s.dbm[0] == SPECTRUM_FLOOR_DBM);
	spectrum_reset(&s, &c);

	// The peak falls 1 dB a sweep and follows a stronger reading at once
	for (unsigned i = 0; i < 80u; i++)
		spectrum_put(&s, i == 10u ? -60 : -120);
	for (int sweep = 0; sweep < 5; sweep++)
		for (unsigned i = 0; i < 80u; i++)
			spectrum_put(&s, -120);
	CHECK(s.dbm[10] == -120 && s.peak[10] == -65);
	for (unsigned i = 0; i < 80u; i++)
		spectrum_put(&s, i == 10u ? -50 : -120);
	CHECK(s.peak[10] == -50);
	// A peak never falls below the reading
	for (int sweep = 0; sweep < 200; sweep++)
		for (unsigned i = 0; i < 80u; i++)
			spectrum_put(&s, -120);
	CHECK(s.peak[10] == -120);

	printf("# spectrumTest: %d checks, %s\n", checks, failures ? "FAILED" : "PASSED");
	return failures != 0;
}
