// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// A band limited signal a few tens of microseconds ahead of its samples, by a short predictor. For a board whose receiver
// feeds the speaker amplifier the raw signal beside the MCU's own output: the MCU adds the opposite of what is about to
// come out (hal/hal_p25tap.h cancel). One step a sample, in an interrupt: no divisions, no calls
#ifndef RAWCANCEL_H
#define RAWCANCEL_H

#include <stdint.h>
#include <string.h>

#define RAWCANCEL_TAPS	8u
#define RAWCANCEL_STEP	2u		// samples from one tap to the next
#define RAWCANCEL_LINE	(RAWCANCEL_TAPS * RAWCANCEL_STEP)

typedef struct {
	int32_t rest;			// the input's rest level, Q8
	int16_t line[2u * RAWCANCEL_LINE];	// the samples about it, newest at .at, twice so a read needs no wrap
	uint8_t at;
} rawcancel_t;

static inline void rawcancel_start(rawcancel_t *c, int16_t x)
{
	memset(c, 0, sizeof(*c));
	c->rest = (int32_t)x * 256;
}

// x: the newest sample. taps: Q12, newest first. Returns the signal ahead, about the rest level
static inline int32_t rawcancel_step(rawcancel_t *c, int16_t x, const int16_t taps[RAWCANCEL_TAPS])
{
	int32_t y = 0, d;
	const int16_t *l;

	c->rest += ((int32_t)x * 256 - c->rest) / 4096;
	d = x - c->rest / 256;
	d = d > 16383 ? 16383 : d < -16384 ? -16384 : d;	// eight products of these and Q12 taps fit
	c->at = (uint8_t)((c->at == 0u ? RAWCANCEL_LINE : c->at) - 1u);
	c->line[c->at] = c->line[c->at + RAWCANCEL_LINE] = (int16_t)d;
	l = c->line + c->at;
	for (uint8_t k = 0; k < RAWCANCEL_TAPS; k++)
		y += taps[k] * l[k * RAWCANCEL_STEP];
	return y / 4096;
}

#endif
