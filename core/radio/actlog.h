// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The activity log (CONFIG_ACTIVITY_LOG, docs/spec/radio-features.md 3.13): the signals received and the
// transmissions made since power-on, newest first. Kept in RAM.
#ifndef RADIO_ACTLOG_H
#define RADIO_ACTLOG_H

#include <stdint.h>
#include <stdbool.h>

#define ACTLOG_MAX	50u
#define ACTLOG_JOIN_MS	3000u	// a gap this short on the same frequency is the same entry (squelch flutter)

typedef struct {
	uint32_t hz;
	uint32_t start_ms, end_ms;
	int16_t peak_dbm;	// the strongest reading while receiving
	bool tx;
} actlog_rec_t;

typedef struct {
	actlog_rec_t r[ACTLOG_MAX];
	uint8_t head, count;	// head: the newest
	bool open;		// the newest is still going
} actlog_t;

// Entry i, 0 the newest
static inline const actlog_rec_t *actlog_get(const actlog_t *a, unsigned i)
{
	return i < a->count ? &a->r[(a->head + i) % ACTLOG_MAX] : 0;
}

// What the radio is doing now: busy while receiving a signal or transmitting. True when a new entry was added
static inline bool actlog_feed(actlog_t *a, bool busy, bool tx, uint32_t hz, int16_t dbm, uint32_t now_ms)
{
	if (!busy) {
		a->open = false;
		return false;
	}
	actlog_rec_t *n = &a->r[a->head];
	bool same = a->count > 0u && n->hz == hz && n->tx == tx;
	if (same && (a->open || now_ms - n->end_ms < ACTLOG_JOIN_MS)) {
		n->end_ms = now_ms;
		if (!tx && dbm > n->peak_dbm)
			n->peak_dbm = dbm;
		a->open = true;
		return false;
	}
	a->head = (uint8_t)((a->head + ACTLOG_MAX - 1u) % ACTLOG_MAX);
	if (a->count < ACTLOG_MAX)
		a->count++;
	a->r[a->head] = (actlog_rec_t){ hz, now_ms, now_ms, tx ? 0 : dbm, tx };
	a->open = true;
	return true;
}

#endif
