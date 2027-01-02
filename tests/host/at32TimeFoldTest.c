// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The AT32F403A clocks' sleep correction (platform/at32f403a/time_fold.h time_fold_missed): a cycle counter that
// stops while the core sleeps, against a tick timer that doesn't, gives the clock back every cycle of the sleep
#include <stdint.h>
#include <stdio.h>
#include "../../platform/at32f403a/time_fold.h"

static int failures;

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

#define PER_US	120u
#define PERIOD	120000u	// the 1 ms tick at 120 MHz

// One sleep of sleep_cycles starting with the tick timer at v0; the counter runs only run_cycles of it (the
// instructions around the WFI). The fold must come out exactly sleep_cycles ahead
static void sleep_once(time_fold_t *t, uint64_t *truth, uint32_t *counter, uint32_t v0, uint32_t sleep_cycles,
		       uint32_t run_cycles, uint32_t scale)
{
	uint32_t period = PERIOD / scale;
	uint32_t ticks = sleep_cycles / scale;
	uint32_t v1 = v0 >= ticks ? v0 - ticks : v0 + period - ticks;
	*counter += run_cycles;
	t->last -= time_fold_missed(v0, v1, period, scale, run_cycles);
	time_fold(t, *counter, PER_US);
	*truth += ticks * scale;
}

int main(void)
{
	// A stopped counter: the missing cycles come back, across the timer's reload too
	for (uint32_t scale = 1; scale <= 8; scale += 7) {
		time_fold_t t;
		uint32_t counter = 5u;
		time_fold_init(&t, counter);
		uint64_t truth = 0;
		for (uint32_t i = 0; i < 200000u; i++) {
			uint32_t v0 = (i * 7919u) % (PERIOD / scale);
			uint32_t sleep = (i * 104729u) % (PERIOD - 16u) + 16u;
			sleep -= sleep % scale;
			sleep_once(&t, &truth, &counter, v0, sleep, 12u < sleep ? 12u : sleep, scale);
		}
		CHECK(t.ms == (uint32_t)(truth / (PER_US * 1000u)));
		CHECK(t.us == (uint32_t)(truth / PER_US));
	}
	// A counter that kept running (no cycles missed): nothing added
	CHECK(time_fold_missed(1000u, 400u, PERIOD, 1u, 600u) == 0u);
	CHECK(time_fold_missed(1000u, 400u, PERIOD, 1u, 700u) == 0u);
	// Across the reload: down from 100 to the period's end, then from the top to 119900
	CHECK(time_fold_missed(100u, 119900u, PERIOD, 1u, 0u) == 200u);
	CHECK(time_fold_missed(100u, 14900u, PERIOD / 8u, 8u, 0u) == 1600u);
	// A pending tick: no time at all
	CHECK(time_fold_missed(5000u, 5000u, PERIOD, 1u, 0u) == 0u);
	if (failures) {
		printf("# FAILED %d\n", failures);
		return 1;
	}
	printf("# PASSED at32TimeFoldTest\n");
	return 0;
}
