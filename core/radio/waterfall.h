// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The spectrum analyzer's waterfall (CONFIG_SPECTRUM): the last sweeps as rows of levels, newest first, 4 bits a bin.
#ifndef RADIO_WATERFALL_H
#define RADIO_WATERFALL_H

#include <stdint.h>
#include <string.h>
#include "radio/spectrum.h"

#define WATERFALL_ROWS	64
#define WATERFALL_BYTES	((SPECTRUM_BINS_MAX + 1) / 2)

typedef struct {
	uint8_t px[WATERFALL_ROWS][WATERFALL_BYTES];
	uint8_t newest, count;
} waterfall_t;

// A reading's level: 0 noise (not drawn) .. 4 strong
static inline uint8_t waterfall_level(int dbm)
{
	return dbm < -115 ? 0u : dbm < -105 ? 1u : dbm < -90 ? 2u : dbm < -70 ? 3u : 4u;
}

static inline void waterfall_clear(waterfall_t *w)
{
	w->newest = 0;
	w->count = 0;
}

static inline void waterfall_push(waterfall_t *w, const int8_t *dbm, unsigned bins)
{
	w->newest = (uint8_t)((w->newest + WATERFALL_ROWS - 1u) % WATERFALL_ROWS);
	memset(w->px[w->newest], 0, WATERFALL_BYTES);
	for (unsigned i = 0; i < bins && i < SPECTRUM_BINS_MAX; i++)
		w->px[w->newest][i / 2u] |= (uint8_t)(waterfall_level(dbm[i]) << (i % 2u * 4u));
	if (w->count < WATERFALL_ROWS)
		w->count++;
}

// The level of bin i, age sweeps ago (0 the newest; age < count)
static inline uint8_t waterfall_at(const waterfall_t *w, unsigned age, unsigned i)
{
	return (uint8_t)((w->px[(w->newest + age) % WATERFALL_ROWS][i / 2u] >> (i % 2u * 4u)) & 0xFu);
}

#endif
