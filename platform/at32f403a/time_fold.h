// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The AT32F403A clocks' arithmetic (time.c): the DWT cycle counter's progress folded into running microsecond and
// millisecond counts with 32-bit divides only. A 64-bit count divided on each read is a libgcc call
// (__aeabi_uldivmod, about 2 us at 120 MHz), and hal_micros runs in the DMR burst interrupt. Pure, so the host tests
// run it.
#ifndef AT32A_TIME_FOLD_H
#define AT32A_TIME_FOLD_H

#include <stdint.h>

typedef struct {
	uint32_t last;		// the cycle counter at the last fold
	uint32_t cyc;		// cycles not yet a whole microsecond
	uint32_t us;		// microseconds (wraps after 71 minutes, as hal_micros)
	uint32_t us_ms;		// microseconds not yet a whole millisecond
	uint32_t ms;		// milliseconds (wraps after 49 days, as hal_millis)
} time_fold_t;

static inline void time_fold_init(time_fold_t *t, uint32_t now)
{
	*t = (time_fold_t){ .last = now };
}

// The counter read now, at per_us cycles a microsecond. Called at least once per counter wrap (35 s at 120 MHz)
static inline void time_fold(time_fold_t *t, uint32_t now, uint32_t per_us)
{
	uint32_t d = now - t->last;
	t->last = now;
	// cyc < per_us before, so the sum fits unless d is near a whole wrap, which the tick's fold rules out
	uint32_t c = t->cyc + d;
	uint32_t du = c / per_us;
	t->cyc = c - du * per_us;
	t->us += du;
	uint32_t u = t->us_ms + du;
	uint32_t dm = u / 1000u;
	t->us_ms = u - dm * 1000u;
	t->ms += dm;
}

// A sleep the cycle counter missed (time.c, hal_idle_wait): the tick timer counted down from v0 to v1 across it,
// taken modulo its period (the sleep is always under one), at scale core cycles a timer count (1 or 8), while the
// cycle counter advanced counted. The cycles to add to the fold; 0 when the counter kept them all
static inline uint32_t time_fold_missed(uint32_t v0, uint32_t v1, uint32_t period, uint32_t scale, uint32_t counted)
{
	uint32_t ticks = v0 >= v1 ? v0 - v1 : v0 + period - v1;
	uint32_t slept = ticks * scale;
	return slept > counted ? slept - counted : 0u;
}

#endif
