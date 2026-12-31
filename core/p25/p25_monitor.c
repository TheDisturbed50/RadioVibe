// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The P25 monitor (p25_monitor.h)
#include "config.h"
#if CONFIG_P25_MONITOR
#include "p25_monitor.h"

#include <string.h>

#include "p25.h"
#include "p25_follow.h"
#include "p25_tsbk.h"
#include "air/air_dfe.h"
#include "air/air_framer.h"
#include "imbe/imbeVoice.h"

#define READ_SAMPLES	120u	// 5 ms, on the radio task's stack
#define READS_MAX	24u	// a poll: 120 ms at most, more than the board's ring holds
#define BLOCKS_MAX	4u	// voice blocks a poll fills at most
#define VOICE_PRIME	9u	// frames queued before a call plays: one LDU
// What a poll may take: it runs in the radio task, above the screen and the idle task that feeds the watchdog. Samples not
// read by the first and voice blocks not started by the second wait for the next poll. With the board's ring
// about to overrun, the samples waiting are dropped and the receiver finds the next sync
#define RX_WORK_US	12000u
#define VOICE_WORK_US	16000u
#define QUIET_MS	1500u	// nothing decoded this long: no signal

typedef struct {
	const hal_p25tap_t *tap;
	air_dfe_t dfe;
	air_framer_t fr;
	p25_call_rx_t call;
	uint8_t hard[P25_UNIT_BYTES_MAX];
	p25_follow_t follow;
	p25_follow_cfg_t fcfg;
	p25_follow_cc_t cc;
	imbe_voice_mem_t voice;
	p25_mon_view_t v;
	uint32_t now_ms, heard_ms, enc_ms;
	uint32_t want_hz;	// the follower asked for this frequency, 0 none
	// Voice of a call entered late, whose algorithm isn't known yet: kept until an LDU2 says the call is clear
	uint8_t wait[P25_VOICE_FRAMES][P25_IMBE_BYTES + 1];
	uint8_t nwait;
	uint32_t (*clock)(void);	// microseconds, NULL none; t0: this poll's start
	uint32_t t0;
	uint32_t load_ms, load_us;	// the last second's start, for view.load
	uint8_t quiet;		// silent voice blocks in a row after a call
	bool known;		// the call's algorithm was heard
	bool in_call, voice_chan;	// a call is on the air here; the follower is on a voice channel
	bool playing, speaker, gap, start_follow;
} mon_t;

static mon_t m;
static bool on;

static void good(bool ok)	// a unit or block decoded or not, into the quality shown
{
	m.v.quality = (uint8_t)((m.v.quality * 15u + (ok ? 100u : 0u) + 8u) / 16u);
	if (ok)
		m.heard_ms = m.now_ms;
}

static void play(bool start)
{
	if (start == m.playing)
		return;
	m.playing = start;
	if (start) {
		imbeVoiceRxStart();
		m.v.calls++;
	} else {
		imbeVoiceRxEnd();
	}
}

static void voice_in(const uint8_t *imbe, uint8_t errs)
{
	play(true);
	imbeVoiceRxFrame(imbe, errs);
}

static void call_fields(const p25_call_t *c, void *ctx)
{
	(void)ctx;
	m.v.have_call = true;
	m.v.nac = c->nac;
	if (c->have_lc || c->lc.tgid != 0) {
		m.v.unit_call = c->lc.lcf == P25_LCF_UNIT;
		m.v.tg = c->lc.tgid;
	}
	if (c->have_lc) {
		m.v.src = c->lc.src;
		m.v.emergency = c->lc.emergency;
	}
	m.v.call_enc = c->have_alg && c->algid != P25_ALGID_CLEAR;
	if (m.v.call_enc) {
		m.enc_ms = m.now_ms;
		m.nwait = 0;
		play(false);
	} else if (c->have_alg) {
		for (uint8_t i = 0; i < m.nwait; i++)
			voice_in(m.wait[i], m.wait[i][P25_IMBE_BYTES]);
		m.nwait = 0;
	}
	m.known = c->have_alg;
	if (m.v.trunked)
		p25_follow_call(&m.follow, c, m.now_ms);
}

static void call_start(const p25_call_t *c, void *ctx)
{
	m.v.src = 0;
	m.v.emergency = false;
	m.v.tg = 0;
	m.nwait = 0;
	m.in_call = true;
	call_fields(c, ctx);
}

static void call_voice(const uint8_t imbe[P25_IMBE_BYTES], uint8_t errs, void *ctx)
{
	(void)ctx;
	m.v.voice++;
	if (P25_VOICE_ERRS_BAD(errs))
		m.v.voice_bad++;
	good(!P25_VOICE_ERRS_BAD(errs));
	if (m.known) {
		voice_in(imbe, errs);
		return;
	}
	// Entered without the header: nothing is played before the call is known to be clear. An LDU2 whose encryption sync
	// is lost leaves its own voice waiting, in place of the LDU's before it
	if (m.nwait == P25_VOICE_FRAMES)
		m.nwait = 0;
	memcpy(m.wait[m.nwait], imbe, P25_IMBE_BYTES);
	m.wait[m.nwait++][P25_IMBE_BYTES] = errs;
}

static void call_end(void *ctx)
{
	(void)ctx;
	m.nwait = 0;
	m.known = m.in_call = false;
	play(false);
}

// Every unit: the signaling to the follower, which starts with the first block of a control channel
static void any_unit(const p25_rx_unit_t *u, void *ctx)
{
	(void)ctx;
	m.v.units++;
	m.v.nac = u->nac;
	if (u->duid == P25_DUID_TSDU) {
		const p25_rx_t *rx = &m.call.rx;	// its head read the blocks already
		bool ok = rx->blk_ok != 0;

		for (uint8_t k = 0; k < rx->blk_n; k++) {
			bool crc = (rx->blk_ok >> k & 1u) != 0;

			good(crc);
			m.v.blocks += crc;
			m.v.blocks_bad += !crc;
			if (crc && m.v.trunked)
				p25_follow_tsbk(&m.follow, rx->blk[k], u->nac, m.now_ms);
		}
		if (ok && !m.v.trunked)
			m.start_follow = true;	// not from inside the framer: the start retunes
		return;
	}
	good(true);
	if (m.v.trunked)
		p25_follow_unit(&m.follow, u, m.now_ms);
}

static const p25_call_sink_t sink = {
	.start = call_start, .update = call_fields, .voice = call_voice, .end = call_end, .unit = any_unit,
};

static void on_chunk(const air_chunk_t *c, void *ctx)
{
	(void)ctx;
	air_framer_rx(&m.fr, c);
}

static void on_tune(uint32_t hz, uint8_t what, uint32_t id, void *ctx)
{
	m.voice_chan = what != P25_FOLLOW_TUNE_CONTROL;
	(void)id;
	(void)ctx;
	m.want_hz = hz;		// done after the samples in hand (retune)
}

static const p25_follow_hooks_t hooks = { .tune = on_tune };

static void retune(void)
{
	uint32_t hz = m.want_hz;

	if (hz == 0)
		return;
	m.want_hz = 0;
	if (hz != m.v.hz) {
		int16_t drop[READ_SAMPLES];
		bool lost;

		air_framer_rx_end(&m.fr);
		m.tap->tune(hz);
		m.v.hz = hz;
		while (m.tap->read(drop, READ_SAMPLES, &lost) == READ_SAMPLES)
			;
		m.gap = true;
	}
	p25_follow_retuned(&m.follow, m.now_ms);
}

static void follow_start(void)
{
	m.cc = (p25_follow_cc_t){ .hz = m.v.hz, .site = 0xFF };
	m.fcfg = (p25_follow_cfg_t){
		.wacn = P25_FOLLOW_WACN_ANY, .sysid = P25_FOLLOW_SYSID_ANY, .nac = P25_NAC_ANY,
		.flags = P25_FOLLOW_SKIP_ENC | P25_FOLLOW_ALL_GROUPS | P25_FOLLOW_NO_UNIT, .ncc = 1, .cc = &m.cc,
	};
	m.start_follow = false;
	m.v.trunked = true;
	p25_follow_begin(&m.follow, &m.fcfg, &hooks, NULL, m.now_ms);
	retune();
}

bool p25_monitor_on(void)
{
	return on;
}

bool p25_monitor_start(const hal_p25tap_t *tap, uint32_t hz, uint32_t now_ms)
{
	if (on)
		return true;
	if (tap == NULL || !tap->open())
		return false;
	memset(&m, 0, sizeof(m));
	m.tap = tap;
	m.v.hz = hz;
	m.v.nac = 0xFFFF;
	m.v.wacn = 0xFFFFFFFFu;
	m.v.sysid = 0xFFFF;
	m.v.rfss = m.v.site = 0xFF;
	m.now_ms = now_ms;
	m.heard_ms = m.enc_ms = now_ms - 60000u;
	m.gap = true;
	p25_call_rx_init(&m.call, P25_NAC_ANY, &sink, NULL);
	m.call.rx.trunk = true;
	air_framer_init(&m.fr, &p25_air_mode, &m.call.rx, m.hard, NULL, P25_UNIT_SYMS_MAX);
	if (!air_dfe_open(&m.dfe, tap->taps, &p25_air_mode.profile, on_chunk, NULL)) {
		tap->close();
		return false;
	}
	imbeVoiceInit(NULL);	// no PCM stream: the poll pulls the blocks
	imbeVoiceBegin(&m.voice, VOICE_PRIME, 1);
	imbeVoiceSetSpkGainQ8(m.tap->voice_gain_q8);
	on = true;
	return true;
}

void p25_monitor_stop(void)
{
	if (!on)
		return;
	on = false;
	if (m.v.trunked)
		p25_follow_end(&m.follow);
	if (m.speaker)
		m.tap->speaker(false);
	imbeVoiceEnd();
	m.tap->close();
}

static bool over(uint32_t limit_us)
{
	return m.clock != NULL && m.clock() - m.t0 >= limit_us;
}

static void voice_out(void)
{
	for (unsigned k = 0; k < BLOCKS_MAX && (m.playing || m.speaker); k++) {
		int16_t pcm[HAL_P25TAP_BLOCK];

		if (!m.speaker) {
			m.speaker = true;
			m.quiet = 0;
			m.tap->speaker(true);
			// The speaker's queue full of silence first: from here it takes a block each 20 ms, and the LDU queued
			// lasts until the next one is in
			memset(pcm, 0, sizeof(pcm));
			while (m.tap->spk_ready())
				m.tap->spk_write(pcm);
		}
		if (!m.tap->spk_ready() || over(VOICE_WORK_US))
			return;
		imbeVoiceAudioBlock(NULL, pcm, NULL);
		m.tap->spk_write(pcm);
		// The queue still plays after a call's end: the speaker closes once its blocks have been silent a while
		bool any = false;
		for (unsigned i = 0; i < HAL_P25TAP_BLOCK; i++)
			any |= pcm[i] != 0;
		m.quiet = any || m.playing ? 0 : (uint8_t)(m.quiet + 1u);
		if (m.quiet >= 15u) {
			m.speaker = false;
			m.tap->speaker(false);
		}
	}
}

void p25_monitor_poll(uint32_t now_ms, uint32_t (*now_us)(void))
{
	int16_t buf[READ_SAMPLES];

	if (!on)
		return;
	m.now_ms = now_ms;
	m.clock = now_us;
	m.t0 = now_us != NULL ? now_us() : 0;
	for (unsigned k = 0; k < READS_MAX; k++) {
		bool lost = false;
		uint16_t n = m.tap->read(buf, READ_SAMPLES, &lost);

		if (n == 0)
			break;
		if (lost)
			m.v.lost++;
		air_dfe_rx(&m.dfe, buf, n, now_ms * 1000u, lost || m.gap);
		m.gap = false;
		m.v.span_us += (uint32_t)n * 125u / 3u;		// 24 kHz
		if (m.start_follow)
			follow_start();
		if (m.want_hz != 0) {
			retune();
			break;
		}
		if (over(RX_WORK_US))
			break;
	}
	if (m.dfe.locked && m.dfe.since < 900u) {	// with a signal; without one the last signal's stay
		m.v.err_q8 = (uint16_t)(m.dfe.view.err * 256.0f);
		m.v.gain_q8 = (uint16_t)(m.dfe.view.gain * 256.0f);
	}
	if (m.tap->waiting() > m.tap->drop_over) {
		bool lost;

		for (unsigned k = 0; k < 64u && m.tap->read(buf, READ_SAMPLES, &lost) != 0; k++)
			;
		m.gap = true;
		m.v.lost++;
	}
	if (m.v.trunked) {
		p25_follow_tick(&m.follow, now_ms);
		retune();
	}
	voice_out();
	if (now_us != NULL)
		m.v.work_us += now_us() - m.t0;
	if (now_ms - m.load_ms >= 1000u) {
		m.v.load = (uint8_t)((m.v.work_us - m.load_us) / 10u / (now_ms - m.load_ms));
		m.load_us = m.v.work_us;
		m.load_ms = now_ms;
	}
	m.v.rssi_dbm = m.tap->rssi_dbm();
}

void p25_monitor_level(uint8_t level)
{
	if (on) {
		m.tap->set_level((int8_t)level);
		m.gap = true;		// the receiver takes the new level with the next sync
	}
}

void p25_monitor_cancel(uint8_t op)
{
	if (on && m.tap->cancel != NULL && op < HAL_P25TAP_CANCEL_OPS)
		m.tap->cancel(op);
}

void p25_monitor_hold(void)
{
	if (!on || !m.v.trunked)
		return;
	m.v.held = !m.v.held && m.v.have_call && m.v.tg != 0;
	m.fcfg.talk_group = m.v.held ? m.v.tg : 0;
	m.fcfg.flags = (uint8_t)(m.v.held ? m.fcfg.flags & ~P25_FOLLOW_ALL_GROUPS : m.fcfg.flags | P25_FOLLOW_ALL_GROUPS);
}

void p25_monitor_view(p25_mon_view_t *out)
{
	if (!on) {
		memset(out, 0, sizeof(*out));
		return;
	}
	*out = m.v;
	if (m.v.trunked) {
		p25_follow_view_t f;

		p25_follow_view(&m.follow, &f);
		out->wacn = f.wacn;
		out->sysid = f.sysid;
		out->rfss = f.rfss;
		out->site = f.site;
		out->skipped = f.enc_skip;
	}
	out->syncs = m.dfe.view.syncs;
	out->relocks = m.dfe.view.relocks;
	out->level = m.tap->set_level(-1);
	out->noise = m.tap->noise();
	out->can_cancel = m.tap->cancel != NULL;
	if (out->can_cancel)
		out->cancel = m.tap->cancel(HAL_P25TAP_CANCEL_ASK);
	if (m.playing)
		out->state = P25_MON_VOICE;
	else if (m.now_ms - m.enc_ms < 1000u)
		out->state = P25_MON_ENCRYPTED;
	else if (m.in_call || m.voice_chan)
		out->state = P25_MON_WAIT;
	else if (m.now_ms - m.heard_ms > QUIET_MS)
		out->state = P25_MON_SEARCH;
	else
		out->state = m.v.trunked ? P25_MON_CONTROL : P25_MON_SEARCH;
}
#endif
