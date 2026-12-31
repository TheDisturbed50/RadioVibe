// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The decision-feedback receiver (air_dfe.h)
#include "air_dfe.h"

#include <string.h>
#if defined(__ARM_FEATURE_DSP) && __ARM_FEATURE_DSP
#include <arm_acle.h>
#endif

#include "air_syms.h"

#define SEARCH_FROM	8		// the pattern's symbols before this one still carry the tail of what came ahead of it
// Mean square error of a pattern's fit, in symbol levels. A strong signal's patterns read 0.04 to 0.6 (the higher ones
// between two samples), and nothing else in the same recordings reads under 5
#define FIT_MAX		2.0f		// the worst taken ...
#define FIT_OFF_TIME	0.8f		// ... off the timing in hand, while that one is good
#define GAIN_MIN	0.5f		// the levels a pattern may have against the input's own, followed over about 20 ms
#define GAIN_MAX	2.0f
#define LEVEL_MIN	0.1f		// a level under this is no signal
#define ERR_GOOD	0.30f		// view.err under this: the timing in hand is good
#define KEY_SHARE	0.25f		// the least share of a key value an output has where the pattern is
#define CAND_WAIT	3u		// samples a best fit waits for a better one
#define DUE_WAIT	4u		// a symbol is decided this long after its center: a pattern's fit is through by then
// The timing follows the decisions slowly, and slower yet while they are poor (view.err over TIME_ERR): wrong decisions
// walk it off, and all is lost from there to the next sync. Clocks a few ppm apart need under 0.3 samples between syncs
#define TIME_MU		0.01f
#define TIME_ERR	0.15f
#define DC_SETTLE	256u		// samples the input's rest level settles in; then it is followed at about 4 Hz
#define SAMPLE_US(n)	((uint32_t)(((uint64_t)(n) * 1000000u) / (AIR_DFE_SPS * 4800u)))

// The forward filter: n (even) taps on n samples, both word aligned or not (a Cortex-M4 loads either)
__attribute__((hot)) static inline int32_t dot(const int16_t *w, const int16_t *x, uint8_t n)
{
	int32_t acc = 0;

#if defined(__ARM_FEATURE_DSP) && __ARM_FEATURE_DSP
	for (n /= 2u; n != 0; n--) {
		uint32_t a, b;

		memcpy(&a, w, 4);
		memcpy(&b, x, 4);
		acc = __smlad((int32_t)a, (int32_t)b, acc);
		w += 2;
		x += 2;
	}
#else
	while (n--)
		acc += *w++ * *x++;
#endif
	return acc;
}

static inline float zat(const air_dfe_t *m, uint32_t n)
{
	return m->z[n & (AIR_DFE_LINE - 1u)];
}

bool air_dfe_open(air_dfe_t *m, const air_dfe_taps_t *t, const air_profile_t *p, air_dfe_out_t out, void *ctx)
{
	if (t == NULL || p == NULL || p->sym_rate != 4800 || p->levels != 4 || p->nsyncs != 1 ||
	    p->sync[0].nsyms != AIR_SYNC_SYMS_MAX || t->nf > AIR_DFE_FWD_MAX || (t->nf & 1u) || t->nb > AIR_DFE_BACK_MAX)
		return false;
	memset(m, 0, sizeof(*m));
	m->t = t;
	m->out = out;
	m->ctx = ctx;
	memcpy(m->fwd, t->fwd, t->nf * sizeof(m->fwd[0]));
	memcpy(m->back, t->back, t->nb * sizeof(m->back[0]));
	m->sync_id = p->sync[0].id;
	for (uint8_t i = 0; i < AIR_SYNC_SYMS_MAX; i++) {
		m->sync[i] = air_sym_level(air_sym_get(p->sync[0].syms, i));
		m->sync_reg = m->sync_reg << 2 | air_sym_get(p->sync[0].syms, i);
	}
	for (uint8_t i = SEARCH_FROM; i < AIR_SYNC_SYMS_MAX; i++) {
		float v = m->sync[i];

		for (uint8_t q = 0; q < t->nb && q < i; q++)
			v += t->back[q] * m->sync[i - 1 - q];
		m->pat[i] = v;
		m->pat_pow += v * v;
	}
	for (uint8_t k = 0; k < AIR_DFE_KEYS; k++) {
		float top = 0;

		for (uint8_t i = SEARCH_FROM; i < AIR_SYNC_SYMS_MAX; i++) {
			float a = m->pat[i] < 0 ? -m->pat[i] : m->pat[i];

			if (a > top && !(k > 0 && i == m->key[0]) && !(k > 1 && i == m->key[1])) {
				top = a;
				m->key[k] = i;
			}
		}
		m->key_min[k] = m->pat[m->key[k]] * KEY_SHARE;
	}
	for (uint8_t i = 0; i < 4; i++)
		m->level4[i] = air_sym_level(i);
	m->npath = 1;
	m->power = m->level = 1.0f;
	m->view.gain = 1.0f;
	m->view.err = 1.0f;
	m->slope2 = 1.0f;
	m->cand_m = m->last_m = 1e9f;
	m->sync_at = -1;
	m->due_n = m->search_n = AIR_DFE_LINE;
	m->flags = AIR_CHUNK_GAP;
	return true;
}

__attribute__((hot)) static void flush(air_dfe_t *m)
{
	air_chunk_t c = { .t_us = m->out_us, .nsyms = m->nout, .sync_at = m->sync_at, .sync_id = m->sync_id,
			  .flags = (uint8_t)(m->flags | (m->locked ? 0 : AIR_CHUNK_FREE_RUN)), .hard = m->hard, .soft = m->soft };

	if (m->nout == 0)
		return;
	m->out(&c, m->ctx);
	m->nout = 0;
	m->flags = 0;
	m->sync_at = -1;
}

// The time sample n's forward filter output is centered at
static uint32_t time_of(const air_dfe_t *m, uint32_t n)
{
	int32_t d = (int32_t)(n - m->t0_n);

	return d >= 0 ? m->t0_us + SAMPLE_US(d) : m->t0_us - SAMPLE_US(-d);
}

__attribute__((hot)) static void emit(air_dfe_t *m, float level, float y, uint32_t n)
{
	int32_t s = (int32_t)(y * (AIR_SOFT_OUTER / 3.0f));

	uint8_t dibit = level > 2.0f ? 1 : level > 0.0f ? 0 : level > -2.0f ? 2 : 3;

	if (m->nout == 0)
		m->out_us = time_of(m, n);
	air_sym_put(m->hard, m->nout, dibit);
	m->soft[m->nout++] = (int8_t)(s > 127 ? 127 : s < -127 ? -127 : s);
	if (m->nout == AIR_DFE_CHUNK)
		flush(m);
}

// The tail of path's symbols from the from-th newest back
__attribute__((hot)) static inline float tail(const air_dfe_t *m, uint64_t path, uint8_t from)
{
	const uint8_t nb = m->t->nb;
	float v = 0;

	path >>= 2u * from;
	for (uint8_t i = 0; i < nb; i++, path >>= 2)
		v += m->back[i] * m->level4[path & 3u];
	return v;
}

// Send the waiting symbols but the newest keep, as the best path has them. Paths that had another symbol there end
__attribute__((hot)) static void drain(air_dfe_t *m, uint8_t keep)
{
	while (m->nwait > keep) {
		uint8_t back = (uint8_t)(m->nwait - 1u), k = 0;
		uint8_t dibit = (uint8_t)(m->path[0] >> 2u * back & 3u);

		emit(m, m->level4[dibit], m->wait_y[m->wait_at] - tail(m, m->path[0], (uint8_t)(back + 1u)), m->wait_n[m->wait_at]);
		m->wait_at = m->wait_at == AIR_DFE_WAIT ? 0 : (uint8_t)(m->wait_at + 1u);
		m->nwait = back;
		for (uint8_t i = 0; i < m->npath; i++)
			if ((m->path[i] >> 2u * back & 3u) == dibit) {
				m->path[k] = m->path[i];
				m->metric[k++] = m->metric[i];
			}
		m->npath = k;
	}
}

static void history(air_dfe_t *m)		// one path: the pattern
{
	m->path[0] = m->sync_reg;
	m->metric[0] = 0;
	m->npath = 1;
}

// Each path with each symbol it may take now (only: a dibit, 4 any): the best AIR_DFE_PATHS go on, one for each past the
// feedback can tell apart. A wrong decision spoils the ones after it, so its path falls behind the right one's
__attribute__((hot)) static void extend(air_dfe_t *m, float y, uint8_t only)
{
	uint64_t path[4 * AIR_DFE_PATHS];
	float metric[4 * AIR_DFE_PATHS];
	const uint64_t seen = (1ull << 2u * m->t->nb) - 1u;
	uint8_t n = 0, k = 0;
	float least;

	for (uint8_t i = 0; i < m->npath; i++) {
		float v = y - tail(m, m->path[i], 0);

		for (uint8_t d = 0; d < 4; d++) {
			float r = v - m->level4[d];

			if (only < 4 && d != only)
				continue;
			path[n] = m->path[i] << 2 | d;
			metric[n++] = m->metric[i] + r * r;
		}
	}
	while (k < AIR_DFE_PATHS && n != 0) {
		uint8_t b = 0;
		bool same = false;

		for (uint8_t i = 1; i < n; i++)
			if (metric[i] < metric[b])
				b = i;
		for (uint8_t i = 0; i < k; i++)
			same |= ((m->path[i] ^ path[b]) & seen) == 0;
		if (!same) {
			m->path[k] = path[b];
			m->metric[k++] = metric[b];
		}
		n--;
		path[b] = path[n];
		metric[b] = metric[n];
	}
	m->npath = k;
	least = m->metric[0];
	for (uint8_t i = 0; i < k; i++)
		m->metric[i] -= least;
}

// How well the pattern fits with its last symbol at output n: the mean square error in symbol levels, and the level
__attribute__((hot)) static float fit(const air_dfe_t *m, uint32_t n, float *gain)
{
	float zp = 0, zz = 0;

	for (uint8_t k = 0; k < AIR_DFE_KEYS; k++) {	// nearly every place that is not the pattern ends here
		float z = zat(m, n - (uint32_t)(AIR_SYNC_SYMS_MAX - 1 - m->key[k]) * AIR_DFE_SPS);

		float least = m->key_min[k] * m->level;

		if (least > 0 ? z < least : z > least)
			return 1e9f;
	}
	for (uint8_t i = SEARCH_FROM; i < AIR_SYNC_SYMS_MAX; i++) {
		float z = zat(m, n - (uint32_t)(AIR_SYNC_SYMS_MAX - 1 - i) * AIR_DFE_SPS);

		zp += z * m->pat[i];
		zz += z * z;
	}
	*gain = zp / m->pat_pow;
	if (*gain < GAIN_MIN * m->level || *gain > GAIN_MAX * m->level)
		return 1e9f;
	return (zz - zp * *gain) / (*gain * *gain * (AIR_SYNC_SYMS_MAX - SEARCH_FROM));
}

// Whether the pattern's symbols ahead of its last one went out as what they are, or nearly
static bool sent_ok(const air_dfe_t *m)
{
	uint64_t x = (m->path[0] ^ m->sync_reg >> 2) & ((1ull << 2 * (AIR_SYNC_SYMS_MAX - 1)) - 1u);
	uint8_t errs = 0;

	for (x = (x | x >> 1) & 0x5555555555555555ull; x != 0; x &= x - 1u)
		errs++;
	return errs <= 2;
}

__attribute__((hot)) static void sync_found(air_dfe_t *m)
{
	// The fit is a parabola around its best sample
	float den = m->cand_prev - 2.0f * m->cand_m + m->cand_next, f = 0;
	float d;

	if (m->cand_prev < 1e8f && m->cand_next < 1e8f && den > 1e-6f)
		f = 0.5f * (m->cand_prev - m->cand_next) / den;
	if (f < -0.5f || f > 0.5f)
		f = 0;
	d = (float)(int32_t)(m->cand_n - m->due_n) + f - m->due_f;
	if (m->locked && d > -1.3f && d < 1.3f && sent_ok(m)) {
		m->force = true;		// on time: the symbol due is the pattern's last
		m->due_f += 0.5f * d;
		m->view.gain += 0.25f * (m->cand_g - m->view.gain);
	} else {
		if (m->locked && m->view.err < ERR_GOOD && m->cand_m > FIT_OFF_TIME)
			return;
		drain(m, 0);
		flush(m);
		m->flags = AIR_CHUNK_GAP;
		m->locked = true;
		m->view.relocks++;
		m->view.gain = m->cand_g;
		m->view.err = m->cand_m;
		m->sync_at = 0;
		for (uint8_t i = 0; i < AIR_SYNC_SYMS_MAX; i++)
			emit(m, m->sync[i], m->sync[i], m->cand_n - (uint32_t)(AIR_SYNC_SYMS_MAX - 1 - i) * AIR_DFE_SPS);
		history(m);
		m->due_n = m->cand_n + AIR_DFE_SPS;
		m->due_f = f;
		m->force = false;
	}
	m->since = 0;
	m->view.syncs++;
}

__attribute__((hot)) static void symbol(air_dfe_t *m)
{
	uint32_t n = m->due_n;
	float a = zat(m, n), step, y, q, e;
	uint8_t at;

	if (m->due_f >= 0.0f) {
		step = zat(m, n + 1u) - a;
	} else {
		step = a - zat(m, n - 1u);
	}
	y = (a + m->due_f * step) / m->view.gain;
	extend(m, y, m->force ? (uint8_t)(m->sync_reg & 3u) : 4);
	at = (uint8_t)(m->wait_at + m->nwait++);
	at = at > AIR_DFE_WAIT ? (uint8_t)(at - AIR_DFE_WAIT - 1u) : at;
	m->wait_y[at] = y;
	m->wait_n[at] = n;
	// The timing and the view take the best path's decision as it is now
	q = m->level4[m->path[0] & 3u];
	e = y - tail(m, m->path[0], 1) - q;
#ifdef AIR_DFE_TRACE	// tools/p25cap/p25live.c: each symbol's time in samples, decision and level
	AIR_DFE_TRACE((float)n + m->due_f, q, q + e);
#endif
	if (m->force) {			// a pattern's last symbol: the past is known
		drain(m, 0);
		history(m);
		m->force = false;
	} else {
		drain(m, AIR_DFE_WAIT);
	}
	if (e > 2.0f)
		e = 2.0f;
	if (e < -2.0f)
		e = -2.0f;
	m->view.err += 0.02f * (e * e - m->view.err);
	step /= m->view.gain;
	m->slope2 += 0.02f * (step * step - m->slope2);
	float mu = TIME_MU;

	if (m->view.err > TIME_ERR)
		mu *= TIME_ERR * TIME_ERR / (m->view.err * m->view.err);
	m->due_f -= mu * e * step / (m->slope2 + 0.1f);
	m->due_n += AIR_DFE_SPS;
	while (m->due_f > 0.5f) {
		m->due_f -= 1.0f;
		m->due_n++;
	}
	while (m->due_f < -0.5f) {
		m->due_f += 1.0f;
		m->due_n--;
	}
	if (m->since < 0xFFFFu)
		m->since++;
	// Two of the longest units without a pattern: the timing in hand is worth nothing
	if (m->since > 2u * 864u + 24u)
		m->locked = false;
}

__attribute__((hot)) static void search(air_dfe_t *m)
{
	uint32_t n = m->n;
	float g, f = fit(m, n, &g);

	if (m->cand_age == 1u)
		m->cand_next = f;
	if (f < FIT_MAX && (m->cand_age == 0u || f < m->cand_m)) {
		m->cand_prev = m->last_m;
		m->cand_m = f;
		m->cand_g = g;
		m->cand_n = n;
		m->cand_age = 1;
	} else if (m->cand_age != 0u && ++m->cand_age > CAND_WAIT) {
		m->cand_age = 0;
		sync_found(m);
	}
	m->last_m = f;
}

// The input's rms against what the taps are fitted for (1), followed over 20 ms: the sync search takes levels around it,
// so the board's level needn't be exact
__attribute__((hot)) static void input_level(air_dfe_t *m, const int16_t *s, uint16_t n)
{
	float p = 0, k = (float)n * (1.0f / 480.0f);

	if (n == 0)
		return;
	for (uint16_t i = 0; i < n; i++) {
		float v = s[i] - m->dc;

		p += v * v;
	}
	p /= (float)n * m->t->unit * m->t->unit;
	m->power += (p - m->power) * (k > 1.0f ? 1.0f : k);
	m->level = __builtin_sqrtf(m->power);
	if (m->level < LEVEL_MIN)
		m->level = LEVEL_MIN;
}

__attribute__((hot)) void air_dfe_rx(air_dfe_t *m, const int16_t *s, uint16_t ns, uint32_t t_us, bool gap)
{
	const air_dfe_taps_t *t = m->t;
	const uint8_t nf = t->nf;
	const float scale = 4.0f / (t->unit * (float)(1 << AIR_DFE_FWD_Q));

	if (gap) {
		drain(m, 0);
		flush(m);
		m->flags = AIR_CHUNK_GAP;
		m->locked = false;
		m->cand_age = 0;
		m->search_n = m->n + AIR_DFE_LINE;
	}
	// The filter's output for the newest input is centered nf - 1 - nf / 2 samples back
	m->t0_n = m->n;
	m->t0_us = t_us - SAMPLE_US(nf - 1u - nf / 2u);
	input_level(m, s, ns);
	while (ns--) {
		float in = *s++;

		if (m->dc_n < DC_SETTLE)
			m->dc_n++;
		m->dc += (in - m->dc) * (m->dc_n < DC_SETTLE ? 1.0f / (float)m->dc_n : 1.0f / 1024.0f);
		in = (in - m->dc) * 0.25f;	// two bits off, so the sum below fits
		m->x[m->xi] = m->x[m->xi + nf] = (int16_t)(in > 8191.0f ? 8191.0f : in < -8191.0f ? -8191.0f : in);
		m->xi = (uint8_t)(m->xi + 1u == nf ? 0 : m->xi + 1u);
		m->z[m->n & (AIR_DFE_LINE - 1u)] = (float)dot(m->fwd, m->x + m->xi, nf) * scale;
		if ((int32_t)(m->n - m->search_n) >= 0)
			search(m);
		while ((int32_t)(m->n - m->due_n) >= (int32_t)DUE_WAIT)
			symbol(m);
		m->n++;
	}
	flush(m);
}
