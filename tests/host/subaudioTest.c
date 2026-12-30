// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Sub-audio math shared by the RF drivers: the DCS Golay word
#include <stdio.h>
#include <stdbool.h>
#include "rf/subaudio/subaudio.h"

static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static int popcount23(uint32_t x)
{
	int n = 0;
	for (; x; x &= x - 1)
		n++;
	return n;
}

static uint32_t rot23(uint32_t x, int k)
{
	return ((x << k) | (x >> (23 - k))) & 0x7FFFFFu;
}

// DCS words: the datasheet value, the Golay(23,12) distance, and the known normal / inverted equivalences
static void test_dcs_word(void)
{
	// Datasheet example (AT1846S and FD6818): DCS 023 -> 0x763813
	CHECK(subaudio_dcs_word(023) == 0x763813);
	for (uint16_t code = 0; code < 0x200; code++) {
		uint32_t w = subaudio_dcs_word(code);
		CHECK((w & 0xFFFu) == (0x800u | code));
		CHECK(w < (1u << 23));
	}

	// Each word is a Golay codeword: any two differ in at least 7 bits
	int min_d = 23;
	for (uint16_t a = 0; a < 0x200; a++) {
		uint32_t wa = subaudio_dcs_word(a);
		for (uint16_t b = a + 1; b < 0x200; b++) {
			int d = popcount23(wa ^ subaudio_dcs_word(b));
			if (d < min_d)
				min_d = d;
		}
	}
	CHECK(min_d >= 7);

	// A receiver sees the inverted word as some rotation of another code's word: D023N = D047I and so on
	static const uint16_t pairs[][2] = { { 023, 047 }, { 025, 0244 }, { 026, 0464 }, { 0114, 0712 } };
	for (unsigned i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++) {
		uint32_t inv = subaudio_dcs_word(pairs[i][0]) ^ 0x7FFFFFu;
		uint32_t other = subaudio_dcs_word(pairs[i][1]);
		bool found = false;
		for (int k = 0; k < 23; k++)
			found |= rot23(inv, k) == other;
		CHECK(found);
	}

	// Register split for a few codes (independently computed)
	CHECK(subaudio_dcs_word(025) == 0x6B7815);
	CHECK(subaudio_dcs_word(0754) == 0x20F9EC);
}

// The tone monitor's reading of a received word: the code at any rotation the receiver started at, the inverted twin
// from the complement, nothing from a word that is no code's
static void test_dcs_decode(void)
{
	static const uint16_t std[] = {
		0023, 0025, 0026, 0031, 0032, 0036, 0043, 0047, 0051, 0053, 0054, 0065, 0071, 0072, 0073, 0074,
		0114, 0115, 0116, 0122, 0125, 0131, 0132, 0134, 0143, 0145, 0152, 0155, 0156, 0162, 0165, 0172,
		0174, 0205, 0212, 0223, 0225, 0226, 0243, 0244, 0245, 0246, 0251, 0252, 0255, 0261, 0263, 0265,
		0266, 0271, 0274, 0306, 0311, 0315, 0325, 0331, 0332, 0343, 0346, 0351, 0356, 0364, 0365, 0371,
		0411, 0412, 0413, 0423, 0431, 0432, 0445, 0446, 0452, 0454, 0455, 0462, 0464, 0465, 0466, 0503,
		0506, 0516, 0523, 0526, 0532, 0546, 0565, 0606, 0612, 0624, 0627, 0631, 0632, 0654, 0662, 0664,
		0703, 0712, 0723, 0731, 0732, 0734, 0743, 0754,
	};
#define N_STD ((unsigned)(sizeof std / sizeof std[0]))
	int wrong = 0;
	for (unsigned i = 0; i < N_STD; i++) {
		uint32_t w = subaudio_dcs_word(std[i]);
		for (int k = 0; k < 23; k++) {
			uint16_t code = 0xFFFF;
			if (!subaudio_dcs_decode(rot23(w, k), std, N_STD, &code) || code != std[i])
				wrong++;
		}
	}
	CHECK(wrong == 0);
	uint16_t code = 0;
	CHECK(subaudio_dcs_decode(subaudio_dcs_word(023) ^ 0x7FFFFFu, std, N_STD, &code) && code == 047);	// D023 inverted = D047
	CHECK(subaudio_dcs_decode(rot23(subaudio_dcs_word(0114) ^ 0x7FFFFFu, 9), std, N_STD, &code) && code == 0712);
	CHECK(!subaudio_dcs_decode(0x000000u, std, N_STD, &code));
	CHECK(!subaudio_dcs_decode(0x123456u, std, N_STD, &code));
}

int main(void)
{
	test_dcs_word();
	test_dcs_decode();
	if (failures) {
		printf("# FAILED %d\n", failures);
		return 1;
	}
	printf("# PASSED subaudioTest\n");
	return 0;
}
