// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The activity log (core/radio/actlog.h) and the waterfall's rows (core/radio/waterfall.h)
#include <stdio.h>
#include "radio/actlog.h"
#include "radio/waterfall.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

int main(void)
{
	static actlog_t a;
	CHECK(actlog_get(&a, 0) == 0);
	CHECK(!actlog_feed(&a, false, false, 146520000u, -100, 0u) && a.count == 0u);
	CHECK(actlog_feed(&a, true, false, 146520000u, -90, 1000u) && a.count == 1u);
	CHECK(!actlog_feed(&a, true, false, 146520000u, -70, 2000u));
	CHECK(!actlog_feed(&a, true, false, 146520000u, -80, 3000u));
	CHECK(actlog_get(&a, 0)->peak_dbm == -70 && actlog_get(&a, 0)->end_ms == 3000u);
	// A short gap on the same frequency is the same entry, a long one a new entry
	CHECK(!actlog_feed(&a, false, false, 146520000u, -120, 3100u));
	CHECK(!actlog_feed(&a, true, false, 146520000u, -80, 4000u) && a.count == 1u);
	actlog_feed(&a, false, false, 146520000u, -120, 4100u);
	CHECK(actlog_feed(&a, true, false, 146520000u, -80, 4000u + ACTLOG_JOIN_MS) && a.count == 2u);
	// Transmitting is its own entry, without a level; newest first
	CHECK(actlog_feed(&a, true, true, 146520000u, -50, 8000u) && a.count == 3u);
	CHECK(actlog_get(&a, 0)->tx && actlog_get(&a, 0)->peak_dbm == 0 && !actlog_get(&a, 1)->tx);
	// Full: the oldest goes
	for (uint32_t i = 0; i < ACTLOG_MAX + 5u; i++)
		actlog_feed(&a, true, false, 440000000u + i * 25000u, -90, 10000u + i * 100u);
	CHECK(a.count == ACTLOG_MAX);
	CHECK(actlog_get(&a, 0)->hz == 440000000u + (ACTLOG_MAX + 4u) * 25000u);
	CHECK(actlog_get(&a, ACTLOG_MAX - 1u)->hz == 440000000u + 5u * 25000u);
	CHECK(actlog_get(&a, ACTLOG_MAX) == 0);

	static waterfall_t w;
	int8_t dbm[SPECTRUM_BINS_MAX];
	for (unsigned i = 0; i < SPECTRUM_BINS_MAX; i++)
		dbm[i] = -128;
	dbm[0] = -60;
	dbm[1] = -100;
	dbm[SPECTRUM_BINS_MAX - 1] = -110;
	waterfall_push(&w, dbm, SPECTRUM_BINS_MAX);
	CHECK(w.count == 1u && waterfall_at(&w, 0, 0) == 4u && waterfall_at(&w, 0, 1) == 2u);
	CHECK(waterfall_at(&w, 0, 2) == 0u && waterfall_at(&w, 0, SPECTRUM_BINS_MAX - 1) == 1u);
	dbm[0] = -128;
	waterfall_push(&w, dbm, SPECTRUM_BINS_MAX);
	CHECK(waterfall_at(&w, 0, 0) == 0u && waterfall_at(&w, 1, 0) == 4u);
	for (unsigned i = 0; i < WATERFALL_ROWS + 3u; i++)
		waterfall_push(&w, dbm, SPECTRUM_BINS_MAX);
	CHECK(w.count == WATERFALL_ROWS);
	waterfall_clear(&w);
	CHECK(w.count == 0u);

	printf("# actlogTest %s (%d checks, %d failures)\n", failures ? "FAILED" : "PASSED", checks, failures);
	return failures != 0;
}
