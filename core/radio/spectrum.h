// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The spectrum analyzer's sweep (CONFIG_SPECTRUM, docs/spec/radio-features.md 3.12): the bins of one span around a
// center frequency, the signal last read in each and a peak hold that falls back 1 dB a sweep. No hardware here: the
// radio core (radio_sm.c) reads each bin with the board's sweep_rssi and puts the readings in order.
#ifndef RADIO_SPECTRUM_H
#define RADIO_SPECTRUM_H

#include <stdint.h>
#include <stdbool.h>

#define SPECTRUM_BINS_MAX	160	// one per column of the widest panel the sweep is drawn on
#define SPECTRUM_FLOOR_DBM	(-128)	// a reading below is kept as this (int8_t)

typedef struct {
	uint32_t center_hz;
	uint32_t step_hz;	// between bins
	uint8_t bins;		// 2..SPECTRUM_BINS_MAX
} spectrum_cfg_t;

typedef struct {
	spectrum_cfg_t cfg;
	int8_t dbm[SPECTRUM_BINS_MAX];	// each bin's last reading
	int8_t peak[SPECTRUM_BINS_MAX];	// the highest reading, falling 1 dB a sweep
	uint8_t next;			// the bin read next
	uint16_t sweeps;		// whole sweeps done since the start (wraps)
	bool on;
} spectrum_t;

// The frequency of bin i: the center in the middle (bin bins / 2), the span below it starting at bin 0
static inline uint32_t spectrum_bin_hz(const spectrum_cfg_t *c, unsigned i)
{
	uint32_t below = c->step_hz * (c->bins / 2u);
	uint32_t start = c->center_hz > below ? c->center_hz - below : 0u;
	return start + c->step_hz * i;
}

// A start over on cfg: every bin at the floor, the peaks too, from bin 0
static inline void spectrum_reset(spectrum_t *s, const spectrum_cfg_t *cfg)
{
	s->cfg = *cfg;
	if (s->cfg.bins > SPECTRUM_BINS_MAX)
		s->cfg.bins = SPECTRUM_BINS_MAX;
	if (s->cfg.bins < 2u)
		s->cfg.bins = 2u;
	for (unsigned i = 0; i < SPECTRUM_BINS_MAX; i++)
		s->dbm[i] = s->peak[i] = (int8_t)SPECTRUM_FLOOR_DBM;
	s->next = 0;
	s->sweeps = 0;
}

// The reading of the next bin; true when it ended a sweep
static inline bool spectrum_put(spectrum_t *s, int16_t dbm)
{
	if (dbm < SPECTRUM_FLOOR_DBM)
		dbm = SPECTRUM_FLOOR_DBM;
	if (dbm > 127)
		dbm = 127;
	unsigned i = s->next;
	s->dbm[i] = (int8_t)dbm;
	int p = s->sweeps == 0u ? SPECTRUM_FLOOR_DBM : s->peak[i] - 1;	// 1 dB lower each sweep
	s->peak[i] = (int8_t)(dbm > p ? dbm : p);
	if (++s->next < s->cfg.bins)
		return false;
	s->next = 0;
	s->sweeps++;
	return true;
}

// The strongest bin of the last readings
static inline unsigned spectrum_strongest(const spectrum_t *s)
{
	unsigned best = 0;
	for (unsigned i = 1; i < s->cfg.bins; i++)
		if (s->dbm[i] > s->dbm[best])
			best = i;
	return best;
}

#endif
