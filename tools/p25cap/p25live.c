// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// A recording of a P25 control channel (16-bit mono, 24 kHz) through the firmware's receiver: air_dfe.c, the framer and the
// P25 units, each block with its CRC. p25live REC.wav [noise rms, of 4465] [1: list the units]. A build with -DSYMBOLS
// writes each symbol for refit.py instead. Build: README.md
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "air/air_dfe.h"
#include "air/air_framer.h"
#include "p25/p25.h"
#include "p25/p25_tsbk.h"
#include "../../boards/ha2/p25_taps.h"
#ifdef SYMBOLS
#define AIR_DFE_TRACE(t, level, y)	printf("%.3f %.0f %.4f\n", (double)(t), (double)(level), (double)(y))
#include "../../core/air/air_dfe.c"
#endif

static air_framer_t fr;
static uint8_t hard[P25_UNIT_BYTES_MAX];
static p25_rx_t rx;
static int units, good, bad, list;

static void on_chunk(const air_chunk_t *c, void *ctx) { (void)ctx; air_framer_rx(&fr, c); }

static void on_unit(const p25_rx_unit_t *u, void *ctx)
{
	(void)ctx;
	units++;
	if (list)
		printf("%8.1f ms NAC %03X DUID %X NID errors %d\n", u->t_us / 1000.0, u->nac, u->duid, u->nid_errs);
	for (uint8_t k = 0; u->duid == P25_DUID_TSDU && k < P25_TSDU_BLOCKS_MAX && u->nsyms >= p25_block_end_sym(k); k++) {
		uint8_t b[P25_TSBK_BYTES];
		bool ok = p25_block_get(u->air, k, b) >= 0;

		good += ok;
		bad += !ok;
		if (list)
			printf("            block %u opcode %02X %s\n", k, b[0] & 0x3F, ok ? "ok" : "BAD");
		if (b[0] & P25_TSBK_LB)
			break;
	}
}

static void on_lost(void *ctx) { (void)ctx; }

static double gauss(void)
{
	double u = (rand() + 1.0) / (RAND_MAX + 2.0), v = (rand() + 1.0) / (RAND_MAX + 2.0);

	return sqrt(-2 * log(u)) * cos(6.283185307 * v);
}

int main(int argc, char **argv)
{
	static int16_t x[24000 * 60];
	static air_dfe_t m;
	const air_dfe_taps_t t = { .nf = sizeof(p25_fwd) / sizeof(p25_fwd[0]), .nb = sizeof(p25_back) / sizeof(p25_back[0]),
				   .fwd = p25_fwd, .unit = P25_TAPS_UNIT, .back = p25_back };
	FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
	double noise = argc > 2 ? atof(argv[2]) : 0, last = 0;

	if (f == NULL || fseek(f, 44, SEEK_SET) != 0) {
		fprintf(stderr, "usage: p25live REC.wav [noise] [1]\n");
		return 2;
	}
	list = argc > 3;
	int n = (int)fread(x, 2, sizeof(x) / 2, f);
	fclose(f);
	for (int i = 0; i < n; i++) {	// a discriminator's noise rises with frequency
		double w = gauss(), v = x[i] + noise * 0.7071 * (w - last);

		last = w;
		x[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
	}
	p25_rx_init(&rx, P25_NAC_ANY, on_unit, on_lost, NULL);
	rx.trunk = true;
	air_framer_init(&fr, &p25_air_mode, &rx, hard, NULL, P25_UNIT_SYMS_MAX);
	if (!air_dfe_open(&m, &t, &p25_air_mode.profile, on_chunk, NULL))
		return 1;
	for (int i = 0; i < n; i += 120)
		air_dfe_rx(&m, x + i, (uint16_t)(n - i < 120 ? n - i : 120), (uint32_t)((uint64_t)i * 1000000u / 24000u), i == 0);
#ifndef SYMBOLS
	printf("units %d, blocks good %d bad %d, syncs %u (%u off time), error %.3f, level %.2f\n", units, good, bad,
	       (unsigned)m.view.syncs, (unsigned)m.view.relocks, (double)m.view.err, (double)m.view.gain);
#endif
	return 0;
}
