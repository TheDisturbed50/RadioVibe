// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// A decision-feedback receiver (docs/spec/p25-monitor.md 2): discriminator samples from a tap whose path loses the low
// end of a 4-level signal (an audio high-pass of several orders) to the air interface's symbol chunks, as the soft modem
// (air_softmodem.h) does for a flat one. No linear filter brings the lost lows back, but they are the high-pass's tail of
// symbols already decided: a short forward filter makes the channel causal and the past decisions take the tail off.
//
// The path is the board's, the same on every signal, so the taps are the board's too, fitted on the bench from
// recordings (tools/p25cap/fit.py): nothing has to train on the air, and one sync pattern fills the decision history.
// The sync search runs on the forward filter's output against what the pattern looks like there, its tail included.
//
// One profile with one sync pattern of 24 symbols, five samples a symbol. No RTOS or board call
#ifndef RFOUNDRY_AIR_DFE_H
#define RFOUNDRY_AIR_DFE_H

#include <stdbool.h>
#include <stdint.h>

#include "../../hal/hal_air.h"

#define AIR_DFE_SPS		5
#define AIR_DFE_FWD_MAX		48
#define AIR_DFE_BACK_MAX	16
#define AIR_DFE_CHUNK		24
#define AIR_DFE_LINE		128	// forward filter outputs kept (a power of two): a sync pattern and the search's look back
#define AIR_DFE_FWD_Q		13	// the forward taps' scale
#define AIR_DFE_KEYS		3
#define AIR_DFE_PATHS		4	// decision paths followed at once
#define AIR_DFE_WAIT		16	// symbols a decision waits for the ones after it. This and the feedback fit a path's 32

typedef struct air_dfe_taps {
	uint8_t nf, nb;			// taps; the forward filter's middle one (nf / 2) is the symbol's center. nf even
	// Per sample, oldest first: symbol levels (+-1, +-3) per 1 / unit of a sample's count, x 1 << AIR_DFE_FWD_Q. The
	// magnitudes sum to under 32 << AIR_DFE_FWD_Q, so the filter's sum fits 32 bits (the samples lose two bits first)
	const int16_t *fwd;
	float unit;
	const float *back;		// per past symbol, the newest first
} air_dfe_taps_t;

typedef void (*air_dfe_out_t)(const air_chunk_t *c, void *ctx);

typedef struct {
	uint32_t syncs;			// patterns found
	uint32_t relocks;		// ... of those, off the timing in hand
	float err;			// the decisions' mean square error in symbol levels (0.08 clean, 1/3 and up is noise)
	float gain;			// the signal's level against the taps' (1: the deviation they were fitted at)
} air_dfe_view_t;

typedef struct {
	const air_dfe_taps_t *t;
	air_dfe_out_t out;
	void *ctx;
	float dc;			// the input's rest level (the path passes nothing down there)
	uint16_t dc_n;
	int16_t x[2 * AIR_DFE_FWD_MAX] __attribute__((aligned(4)));	// input, a doubled ring so the filter reads it in one run
	float z[AIR_DFE_LINE];		// forward filter outputs, a ring by sample number
	// The taps, copied: a board may run its constants from slow flash, and these are read a million times a second
	int16_t fwd[AIR_DFE_FWD_MAX] __attribute__((aligned(4)));
	float back[AIR_DFE_BACK_MAX];
	// The paths, the best first: their last 32 symbols as dibits (the newest in bits 1-0), and their squared error
	float level4[4];		// a dibit's level
	uint64_t path[AIR_DFE_PATHS];
	float metric[AIR_DFE_PATHS];
	uint8_t npath;
	uint8_t nwait, wait_at;		// symbols not sent yet, a ring from wait_at
	float wait_y[AIR_DFE_WAIT + 1];	// ... their outputs before the feedback
	uint32_t wait_n[AIR_DFE_WAIT + 1];
	float pat[AIR_SYNC_SYMS_MAX];	// the pattern as the forward filter gives it, from pat_from on
	float pat_pow;
	float key_min[AIR_DFE_KEYS];	// the pattern's largest values: what an output must reach there, to be fitted at all
	uint8_t key[AIR_DFE_KEYS];	// ... and the symbols they are at
	int8_t sync[AIR_SYNC_SYMS_MAX];	// its levels
	uint8_t sync_id, pat_from, xi;
	bool locked, force;		// force: the next symbol is a pattern's last one
	uint8_t cand_age;		// samples since the search's best fit, 0 none
	float due_f;			// the next symbol's center: sample due_n and this much
	uint32_t due_n, n;		// n: samples in
	uint32_t search_n;		// no search before this sample: the line still has outputs from before a gap
	uint64_t sync_reg;		// the pattern as dibits, the newest in bits 1-0
	float cand_m, cand_prev, cand_next, last_m, cand_g;
	uint32_t cand_n;
	float power, level;		// the input's mean square and rms against the taps' unit
	float slope2;			// the outputs' mean square step, for the timing loop
	uint32_t t0_us, t0_n;		// sample t0_n came at t0_us
	uint16_t since;			// symbols since a sync (saturates)
	uint8_t nout, flags;
	int16_t sync_at;
	uint32_t out_us;
	uint8_t hard[AIR_DFE_CHUNK / 4];
	int8_t soft[AIR_DFE_CHUNK];
	air_dfe_view_t view;
} air_dfe_t;

// Start (or start over) for profile p. False: not a profile this receiver takes
bool air_dfe_open(air_dfe_t *m, const air_dfe_taps_t *t, const air_profile_t *p, air_dfe_out_t out, void *ctx);
// n samples at 5 times the symbol rate, the first at t_us on the provider's clock. gap: samples were lost before them
void air_dfe_rx(air_dfe_t *m, const int16_t *s, uint16_t n, uint32_t t_us, bool gap);

#endif
