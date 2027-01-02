// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The P25 monitor (core/p25/p25_monitor.c) and its decision-feedback receiver (core/air/air_dfe.c): a trunked system
// and a conventional channel, modulated through a real radio's receive path (p25MonitorPath.h), into the monitor as the
// radio task runs it: 25 ms polls, retunes where it asks, and the voice compared with the reference decoder's.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "air/air_dfe.h"
#include "air/air_syms.h"
#include "imbe/imbeVoice.h"
#include "p25/p25.h"
#include "p25/p25_monitor.h"
#include "p25/p25_tsbk.h"
#include "p25MonitorPath.h"
#include "../../boards/ha2/p25_taps.h"	// the taps the radio runs

static int failures, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define NAC		0x143
#define BASE_HZ		154000000u
#define CH(n)		(uint16_t)(1u << 12 | (n))
#define HZ(n)		(BASE_HZ + (n) * 12500u)
#define CC		52	// 154.650 MHz
#define NSYM		(4800 * 40)
#define ENC_ALG		0x84

// ── The air: a symbol stream per channel, 0 = no carrier ──
typedef struct { uint32_t hz; int8_t sym[NSYM]; } chan_t;
static chan_t chans[4];
static uint32_t now_n;			// samples since the start
static double noise;			// rms, of P25_TAPS_UNIT
static uint32_t burst_every;		// samples from one noise burst to the next, 0: none
static uint32_t tuned;
static uint32_t rng_state = 0x5EED25;

static double gauss(void)
{
	double u, v;

	rng_state = rng_state * 1664525u + 1013904223u;
	u = (rng_state >> 8) / 16777217.0 + 1e-9;
	rng_state = rng_state * 1664525u + 1013904223u;
	v = (rng_state >> 8) / 16777217.0;
	return sqrt(-2 * log(u)) * cos(2 * M_PI * v);
}

static double sample(uint32_t n)
{
	static double last;
	const int nh = (int)(sizeof(path_h) / sizeof(path_h[0]));
	double v = 0, w = gauss();
	const chan_t *c = NULL;

	for (int i = 0; i < 4; i++)
		if (chans[i].hz == tuned)
			c = &chans[i];
	// The discriminator's noise rises with frequency; with no carrier it is loud
	double nz = noise;
	if (c == NULL || n / 5 >= NSYM || c->sym[n / 5] == 0)
		nz = 1.5;
	else {
		if (burst_every != 0 && n % burst_every < 1200)	// 50 ms
			nz = 0.6;
		for (int lag = (int)(n % 5); lag < nh + 5; lag += 5) {
			int k = (int)(n / 5) + 2 - lag / 5;

			if (lag < nh && k >= 0 && k < NSYM)
				v += path_h[lag] / 1000.0 * c->sym[k];
		}
	}
	v += nz * (w - last) * 0.7071;
	last = w;
	return v * P25_TAPS_UNIT + 5300;	// the input's rest level is off the middle
}

static uint32_t put_unit(chan_t *c, uint32_t at, const uint8_t *unit, uint16_t first, uint16_t n)
{
	for (uint16_t i = 0; i < n && at < NSYM; i++)
		c->sym[at++] = air_sym_level(air_sym_get(unit, (uint16_t)(first + i)));
	return at;
}

static uint32_t put_tsdu(uint32_t at, const p25_tsbk_t *a, const p25_tsbk_t *b, const p25_tsbk_t *d)
{
	const p25_tsbk_t *m[3] = { a, b, d };
	uint8_t unit[P25_UNIT_BYTES_MAX] = { 0 };

	p25_unit_begin(unit, p25_blocks_syms(3), NAC, P25_DUID_TSDU, P25_SS_IDLE);
	for (uint8_t k = 0; k < 3; k++) {
		uint8_t blk[P25_TSBK_BYTES];
		p25_tsbk_t t = *m[k];

		t.last = k == 2;
		p25_tsbk_make(&t, blk);
		p25_block_put(unit, k, blk);
	}
	return put_unit(&chans[0], at, unit, 0, p25_blocks_syms(3));
}

// ── Voice: the test set's frames, and what they decode to ──
static uint8_t frames[104][P25_IMBE_BYTES];
static int16_t want[104][160];
static imbe_voice_mem_t ref_mem;

static void voice_load(void)
{
	FILE *f = fopen("../data/voice/test_transmission.imbe", "rb");
	imbe_mem_t d = { .s = &ref_mem.st, .p = &ref_mem.pr, .mbe = { .s = &ref_mem.ms, .prev = &ref_mem.prev,
			 .cur = &ref_mem.cur, .buf = ref_mem.buf } };

	if (f == NULL || fread(frames, P25_IMBE_BYTES, 104, f) != 104) {
		printf("no test voice\n");
		exit(1);
	}
	fclose(f);
	imbe_dec_init(&d);
	for (int i = 0; i < 104; i++)
		imbe_dec_frame(&d, frames[i], 0, want[i]);
}

static uint32_t put_call(chan_t *c, uint32_t at, uint16_t tg, uint32_t src, int n)
{
	p25_call_tx_t t;
	p25_lc_t lc = { .lcf = P25_LCF_GROUP, .tgid = tg, .src = src };
	int k = 0;

	p25_call_tx_begin(&t, NAC, &lc, P25_SS_IDLE);
	while (!p25_call_tx_done(&t)) {
		uint16_t first, m = p25_call_tx_ready(&t, &first);

		if (m != 0) {
			at = put_unit(c, at, t.unit, first, m);
			p25_call_tx_sent(&t, m);
		} else if (k < n && p25_call_tx_wants_voice(&t)) {
			p25_call_tx_voice(&t, frames[k++]);
			if (k == n)
				p25_call_tx_end(&t, frames[0]);
		} else {
			break;
		}
	}
	return at;
}

// An encrypted call: its header and LDU2s name the algorithm. The voice in it is clear here, so a monitor that played
// it anyway would be heard
static uint32_t put_enc_call(chan_t *c, uint32_t at, uint16_t tg, int pairs)
{
	uint8_t unit[P25_UNIT_BYTES_MAX], hdr[P25_HDR_BYTES] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 0, ENC_ALG, 0x12, 0x34, tg >> 8, tg & 255 };
	uint8_t es[P25_ES_BYTES] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, ENC_ALG, 0x12, 0x34 }, lcb[P25_LC_BYTES], lsd[2] = { 0, 0 };
	p25_lc_t lc = { .lcf = P25_LCF_GROUP, .tgid = tg, .src = 777 };

	memset(unit, 0, sizeof unit);
	p25_unit_begin(unit, p25_unit_syms(P25_DUID_HDU), NAC, P25_DUID_HDU, P25_SS_IDLE);
	p25_hdu_put(unit, hdr);
	at = put_unit(c, at, unit, 0, p25_unit_syms(P25_DUID_HDU));
	p25_lc_build(&lc, lcb);
	for (int i = 0; i < pairs * 2; i++) {
		uint8_t duid = i & 1 ? P25_DUID_LDU2 : P25_DUID_LDU1;

		memset(unit, 0, sizeof unit);
		p25_unit_begin(unit, P25_LDU_SYMS, NAC, duid, P25_SS_IDLE);
		if (i & 1)
			p25_ldu_es_put(unit, es);
		else
			p25_ldu_lc_put(unit, lcb);
		p25_ldu_lsd_put(unit, lsd);
		for (uint8_t v = 0; v < 9; v++)
			p25_ldu_voice_put(unit, v, frames[(i * 9 + v) % 104]);
		at = put_unit(c, at, unit, 0, P25_LDU_SYMS);
	}
	memset(unit, 0, sizeof unit);
	p25_unit_begin(unit, p25_unit_syms(P25_DUID_TDU), NAC, P25_DUID_TDU, P25_SS_IDLE);
	return put_unit(c, at, unit, 0, p25_unit_syms(P25_DUID_TDU));
}

// ── The radio ──
static uint32_t read_n;
static bool opened, spk;
static int opens, spk_ons;
static uint32_t spk_queue;		// samples the speaker still has, at 8 kHz
static uint32_t spk_dry;
static bool store_taken, muted, heard_raw;	// voice was written with the receiver's output on
static int16_t heard[8000 * 40];
static uint32_t nheard;

static bool t_open(void) { opened = true; opens++; read_n = now_n; return true; }
static void t_close(void) { opened = false; }
static void t_tune(uint32_t hz) { tuned = hz; }
static uint16_t t_read(int16_t *buf, uint16_t max, bool *lost)
{
	uint16_t n = 0;

	*lost = false;
	while (n < max && read_n < now_n) {
		double v = sample(read_n++);

		if (muted)
			v = 5300;
		buf[n++] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
	}
	return n;
}
static uint16_t t_waiting(void) { return (uint16_t)(now_n - read_n); }
static uint8_t t_level(int8_t l) { (void)l; return 0; }
static uint16_t t_noise(void) { return 48; }
static int16_t t_rssi(void)		// the receiver's output muted or not
{
	for (int i = 0; i < 4; i++)
		if (chans[i].hz == tuned && now_n / 5 < NSYM && chans[i].sym[now_n / 5] != 0)
			return -80;
	return -110;
}
static void t_speaker(bool on) { spk = on; spk_ons += on; spk_queue = 0; }
static bool t_ready(void) { return spk && spk_queue <= 480; }
static void t_write(const int16_t *pcm)
{
	heard_raw |= !muted;
	if (nheard + 160 <= sizeof(heard) / sizeof(heard[0])) {
		memcpy(heard + nheard, pcm, 320);
		nheard += 160;
	}
	spk_queue += 160;
}

static const air_dfe_taps_t taps = {
	.nf = sizeof(p25_fwd) / sizeof(p25_fwd[0]), .nb = sizeof(p25_back) / sizeof(p25_back[0]),
	.fwd = p25_fwd, .unit = P25_TAPS_UNIT, .back = p25_back,
};
static uint8_t store[12 * 800];
static uint32_t store_len = 12 * 230;	// 4.6 s of voice
static uint8_t *t_store(uint32_t *len) { *len = store_len; return store_taken ? NULL : store; }
static void t_mute(bool on) { muted = on; }
static hal_p25tap_t tap = { .taps = &taps, .open = t_open, .close = t_close, .tune = t_tune, .read = t_read, .waiting = t_waiting, .set_level = t_level, .noise = t_noise,
	.drop_over = 3072, .voice_gain_q8 = 256,
	.rssi_dbm = t_rssi, .speaker = t_speaker, .spk_ready = t_ready, .spk_write = t_write };

static void run_to(uint32_t ms)
{
	while (now_n < ms * 24) {
		now_n += 600;		// a radio poll: 25 ms
		if (spk) {
			spk_dry += spk_queue < 200;
			spk_queue -= spk_queue < 200 ? spk_queue : 200;
		}
		p25_monitor_poll(now_n / 24, NULL);
	}
}

// How many of the reference's blocks 0..n-1 were played, in order and bit for bit
static int matched(int n)
{
	uint32_t at = 0;
	int k = 0;

	for (; at + 160 <= nheard && k < n; at += 160)
		if (memcmp(heard + at, want[k], 320) == 0)
			k++;
	return k;
}

static double heard_rms(uint32_t from)
{
	double s = 0;

	for (uint32_t i = from; i < nheard; i++)
		s += (double)heard[i] * heard[i];
	return nheard > from ? sqrt(s / (nheard - from)) : 0;
}

static void air_reset(double nz)
{
	memset(chans, 0, sizeof chans);
	now_n = nheard = spk_dry = 0;
	opens = spk_ons = 0;
	store_taken = muted = heard_raw = false;
	noise = nz;
}

#define SYMS(ms) ((uint32_t)(ms) * 24 / 5)

// 3 s: a clear call on TG 100 (granted 150 ms ahead). 8 s: a call granted as encrypted. 12 s: one whose grant doesn't
// say so but whose header does. 16 s: a clear call on TG 200
static void trunked(double nz, bool strict)
{
	const p25_tsbk_t net = { .opcode = P25_OP_NET_STS_BCST, .kind = P25_TSBK_NET,
				 .u.net = { .wacn = 0xBEE00, .sysid = 0x142, .ch = CH(CC), .ssc = 0x70 } };
	const p25_tsbk_t rfss = { .opcode = P25_OP_RFSS_STS_BCST, .kind = P25_TSBK_RFSS,
				  .u.site = { .sysid = 0x142, .rfss = 1, .site = 29, .ch = CH(CC), .ssc = 0x70 } };
	const p25_tsbk_t iden = { .opcode = P25_OP_IDEN_UP_VU, .kind = P25_TSBK_IDEN,
				  .u.iden = { .id = 1, .form = P25_OP_IDEN_UP_VU, .slots = 1, .base = BASE_HZ / 5, .spacing = 100 } };
	const struct { uint32_t ms, end; uint16_t ch, tg; uint8_t svc; } g[] = {
		{ 2850, 3000, 60, 100, 0 }, { 7850, 9500, 61, 300, P25_SVC_PROTECTED }, { 11850, 12000, 61, 301, 0 },
		{ 15850, 16000, 60, 200, 0 } };
	p25_mon_view_t v;

	air_reset(nz);
	chans[0].hz = HZ(CC);
	chans[1].hz = HZ(60);
	chans[2].hz = HZ(61);
	for (uint32_t at = 0; at + 400 < SYMS(24000);) {
		p25_tsbk_t third = iden;

		for (unsigned i = 0; i < sizeof(g) / sizeof(g[0]); i++)
			if (at >= SYMS(g[i].ms) - 360 && at < SYMS(g[i].end))
				third = (p25_tsbk_t){ .opcode = P25_OP_GRP_V_GRANT, .kind = P25_TSBK_GRANT,
						      .u.grant = { .has_svc = true, .svc = g[i].svc, .ch = CH(g[i].ch), .tg = g[i].tg, .src = 4242 } };
		at = put_tsdu(at, &net, &rfss, &third);
	}
	put_call(&chans[1], SYMS(3050), 100, 1234567, 99);
	put_enc_call(&chans[2], SYMS(12050), 301, 4);
	put_call(&chans[1], SYMS(16050), 200, 7654321, 99);

	tuned = HZ(CC);
	CHECK(p25_monitor_start(&tap, HZ(CC), 0), "start refused");
	run_to(2000);
	p25_monitor_view(&v);
	CHECK(v.state == P25_MON_CONTROL && v.trunked && v.nac == NAC && v.wacn == 0xBEE00 && v.sysid == 0x142 && v.site == 29,
	      "control channel: state %u nac %03X wacn %05X sys %03X site %u", v.state, v.nac, (unsigned)v.wacn, v.sysid, v.site);
	CHECK(v.quality >= (strict ? 90 : 80), "quality %u", v.quality);
	run_to(4000);
	p25_monitor_view(&v);
	CHECK((v.state == P25_MON_VOICE || (!strict && v.state == P25_MON_WAIT)) && v.tg == 100 && v.src == 1234567 && v.hz == HZ(60), "call: state %u tg %u src %u hz %u",
	      v.state, v.tg, (unsigned)v.src, (unsigned)v.hz);
	run_to(6500);
	p25_monitor_view(&v);
	CHECK(v.state == P25_MON_CONTROL && v.hz == HZ(CC) && !spk, "back: state %u hz %u speaker %d", v.state, (unsigned)v.hz, spk);
	int k = matched(99);
	printf("  noise %.2f: first call %d of 99 frames bit exact, speaker dry %u times, voice bad %u of %u\n", nz, k,
	       (unsigned)spk_dry, (unsigned)v.voice_bad, (unsigned)v.voice);
	if (strict)
		CHECK(k == 99 && spk_dry == 0, "voice: %d frames, dry %u", k, (unsigned)spk_dry);
	else
		CHECK(v.voice >= 90 && v.voice_bad * 6 < v.voice, "voice %u bad %u", (unsigned)v.voice, (unsigned)v.voice_bad);
	uint32_t after = nheard;
	if (!strict) {		// this run holds talk group 100: the clear call on 200 is not followed
		p25_monitor_hold();
		p25_monitor_view(&v);
		CHECK(v.held, "not held");
	}
	run_to(9000);
	p25_monitor_view(&v);
	CHECK(v.hz == HZ(CC) && (!strict || (v.skipped > 0 && v.tg == 100)), "encrypted grant: hz %u skipped %u tg %u", (unsigned)v.hz,
	      v.skipped, v.tg);
	run_to(12200);
	p25_monitor_view(&v);
	CHECK(!strict || v.state == P25_MON_ENCRYPTED, "encrypted header: state %u hz %u", v.state, (unsigned)v.hz);
	run_to(15000);
	CHECK(heard_rms(after) == 0, "an encrypted call was played: rms %.0f", heard_rms(after));
	run_to(17000);
	p25_monitor_view(&v);
	if (strict)
		CHECK(v.state == P25_MON_VOICE && v.tg == 200 && v.src == 7654321, "second call: state %u tg %u", v.state, v.tg);
	else
		CHECK(v.state == P25_MON_CONTROL && v.hz == HZ(CC), "held, and followed another: state %u tg %u", v.state, v.tg);
	p25_monitor_stop();
	CHECK(!opened && !spk && !p25_monitor_on(), "stop left something on");
	p25_monitor_view(&v);
	CHECK(v.state == P25_MON_OFF, "view after stop");
}

// A conventional channel: silence, then a call entered from its start, a second one held on by the same signal
static void conventional(void)
{
	p25_mon_view_t v;

	air_reset(0.1);
	chans[1].hz = HZ(60);
	put_call(&chans[1], SYMS(1000), 9, 55, 99);
	tuned = HZ(60);
	p25_monitor_start(&tap, HZ(60), 0);
	run_to(900);
	p25_monitor_view(&v);
	CHECK(v.state == P25_MON_SEARCH && v.syncs == 0, "noise: state %u, %u syncs", v.state, (unsigned)v.syncs);
	run_to(2000);
	p25_monitor_view(&v);
	CHECK(v.state == P25_MON_VOICE && !v.trunked && v.tg == 9 && v.src == 55, "conventional: state %u tg %u", v.state, v.tg);
	run_to(5000);
	CHECK(matched(99) == 99, "conventional voice: %d frames", matched(99));
	CHECK(!spk && spk_ons == 1, "speaker after the call");
	p25_monitor_stop();
}

// Two encrypted calls at once on a busy system: their channels granted once, then named in update after update, which say
// nothing about encryption. One more whose grant claims a clear call. After one look at each the receiver stays
static void encrypted_updates(void)
{
	const p25_tsbk_t net = { .opcode = P25_OP_NET_STS_BCST, .kind = P25_TSBK_NET,
				 .u.net = { .wacn = 0xBEE00, .sysid = 0x142, .ch = CH(CC), .ssc = 0x70 } };
	const p25_tsbk_t iden = { .opcode = P25_OP_IDEN_UP_VU, .kind = P25_TSBK_IDEN,
				  .u.iden = { .id = 1, .form = P25_OP_IDEN_UP_VU, .slots = 1, .base = BASE_HZ / 5, .spacing = 100 } };
	p25_mon_view_t v;
	unsigned away = 0, k = 0;

	air_reset(0.05);
	chans[0].hz = HZ(CC);
	chans[1].hz = HZ(60);
	chans[2].hz = HZ(61);
	chans[3].hz = HZ(62);
	for (uint32_t at = 0; at + 400 < SYMS(24000); k++) {
		const p25_tsbk_t updt = { .opcode = P25_OP_GRP_V_UPDT, .kind = P25_TSBK_GRANT,
					  .u.grant = { .ch = CH(60), .tg = 400, .ch2 = CH(61), .tg2 = 401 } };
		const p25_tsbk_t liar = { .opcode = P25_OP_GRP_V_GRANT, .kind = P25_TSBK_GRANT,
					  .u.grant = { .has_svc = true, .svc = 0, .ch = CH(62), .tg = 402, .src = 9 } };

		at = put_tsdu(at, &net, k % 4 == 0 ? &iden : &net, at < SYMS(1500) ? &net : k % 3 == 0 ? &liar : &updt);
	}
	for (int c = 1; c < 4; c++)
		put_enc_call(&chans[c], SYMS(1000), (uint16_t)(399 + c), 60);
	tuned = HZ(CC);
	p25_monitor_start(&tap, HZ(CC), 0);
	run_to(8000);
	while (now_n < 20000 * 24) {
		run_to(now_n / 24 + 25);
		p25_monitor_view(&v);
		away += v.hz != HZ(CC);
	}
	CHECK(away == 0, "off the control channel in %u of 480 polls", away);
	CHECK(v.skipped > 0 && nheard == 0, "skipped %u, %u samples played", v.skipped, (unsigned)nheard);
	p25_monitor_stop();
}

// A processor too slow for it: every look at the clock finds 7 ms gone. A poll must still end in time (the first radio
// build didn't: the radio task never slept and the watchdog restarted the radio), and the receiver work again after
static uint32_t slow_t, slow_step;
static uint32_t slow_us(void) { return slow_t += slow_step; }
static void overload(void)
{
	p25_mon_view_t v;
	uint32_t worst = 0;

	air_reset(0.05);
	chans[1].hz = HZ(60);
	put_call(&chans[1], SYMS(4000), 9, 55, 99);
	tuned = HZ(60);
	p25_monitor_start(&tap, HZ(60), 0);
	slow_step = 7000;
	while (now_n < 3000 * 24) {
		uint32_t t = slow_t;

		now_n += 600;
		p25_monitor_poll(now_n / 24, slow_us);
		if (slow_t - t > worst)
			worst = slow_t - t;
	}
	CHECK(worst <= 42000, "a poll looked at the clock for %u us", (unsigned)worst);
	CHECK(now_n - read_n < 4096, "%u samples waiting: the ring overran", (unsigned)(now_n - read_n));
	p25_monitor_view(&v);
	CHECK(v.lost > 0, "nothing dropped");
	slow_step = 0;
	run_to(5000);
	p25_monitor_view(&v);
	CHECK(v.state == P25_MON_VOICE && v.tg == 9, "after the overload: state %u tg %u", v.state, v.tg);
	run_to(8000);
	CHECK(matched(99) == 99, "voice after the overload: %d", matched(99));
	p25_monitor_stop();
}

// Noise alone, a long time: nothing is taken for P25
// Noise bursts through a call: a frame a burst hits is lost, the ones after it are not. The timing must hold through the
// wrong decisions; walked off by them, it loses the frames up to the next sync
static void bursts(void)
{
	p25_mon_view_t v;

	air_reset(0.1);
	chans[1].hz = HZ(60);
	put_call(&chans[1], SYMS(1000), 9, 55, 99);
	tuned = HZ(60);
	burst_every = 24000 * 23 / 100;		// against the LDU's 180 ms, so they fall all over it
	p25_monitor_start(&tap, HZ(60), 0);
	run_to(5000);
	p25_monitor_view(&v);
	burst_every = 0;
	printf("  noise bursts: %u of %u frames bad\n", (unsigned)v.voice_bad, (unsigned)v.voice);
	CHECK(v.voice >= 88 && v.voice_bad <= 2, "bursts: %u of %u frames bad", (unsigned)v.voice_bad, (unsigned)v.voice);
	p25_monitor_stop();
}
// Voice played after its call: silent while the call is on, then all of it with the receiver's output muted. Two calls close
// together play as one, an encrypted one never, and a store something else has taken leaves the voice live
static void after_call(void)
{
	p25_mon_view_t v;
	uint32_t n;

	tap.store = t_store;
	tap.raw_mute = t_mute;
	air_reset(0.1);
	chans[1].hz = HZ(60);
	n = put_call(&chans[1], SYMS(500), 9, 55, 99);
	put_call(&chans[1], n + SYMS(900), 9, 56, 99);
	put_enc_call(&chans[1], SYMS(18000), 9, 4);
	put_call(&chans[1], SYMS(24000), 9, 57, 99);
	tuned = HZ(60);
	p25_monitor_start(&tap, HZ(60), 0);
	run_to(1500);
	p25_monitor_view(&v);
	CHECK(v.state == P25_MON_VOICE && v.after && !spk && nheard == 0, "during the call: state %u, %u samples out", v.state, (unsigned)nheard);
	run_to(n * 5 / 24 + 2500);		// in the second one
	CHECK(spk_ons == 0, "played between two calls");
	run_to(17500);
	p25_monitor_view(&v);
	CHECK(matched(99) == 99 && !heard_raw, "first call: %d frames, raw %d", matched(99), heard_raw);
	CHECK(nheard >= 160u * (99 + 99 + 12) && spk_ons == 1 && !spk && !muted && v.calls == 2, "both calls: %u blocks, speaker on %d times, %u calls",
	      (unsigned)nheard / 160u, spk_ons, v.calls);
	CHECK(v.state == P25_MON_SEARCH && v.stored_s == 4, "after playing: state %u, %u s kept", v.state, v.stored_s);
	n = nheard;
	run_to(23000);
	CHECK(nheard == n, "an encrypted call was played");
	p25_monitor_replay();
	run_to(23200);
	p25_monitor_view(&v);
	CHECK(v.state == P25_MON_REPLAY && muted, "played again: state %u", v.state);
	p25_monitor_replay();
	run_to(23300);
	CHECK(!muted && !spk, "stopped by the key");
	n = nheard;
	store_taken = true;
	run_to(27000);
	CHECK(nheard > n + 160 * 90 && heard_raw, "the store taken: %u blocks live", (unsigned)(nheard - n) / 160u);
	p25_monitor_stop();
	tap.store = NULL;
	tap.raw_mute = NULL;
}
// A call that comes while the one before it plays: the playing stops, the new one is stored, both are heard
static void interrupted(bool trunk)
{
	const p25_tsbk_t net = { .opcode = P25_OP_NET_STS_BCST, .kind = P25_TSBK_NET,
				 .u.net = { .wacn = 0xBEE00, .sysid = 0x142, .ch = CH(CC), .ssc = 0x70 } };
	const p25_tsbk_t iden = { .opcode = P25_OP_IDEN_UP_VU, .kind = P25_TSBK_IDEN,
				  .u.iden = { .id = 1, .form = P25_OP_IDEN_UP_VU, .slots = 1, .base = BASE_HZ / 5, .spacing = 100 } };
	p25_mon_view_t v;
	uint32_t n, second;

	store_len = sizeof store;
	tap.store = t_store;
	tap.raw_mute = t_mute;
	air_reset(0.1);
	chans[1].hz = HZ(60);
	n = put_call(&chans[1], SYMS(3050), 100, 55, 99);
	second = n + SYMS(2200);
	put_call(&chans[1], second, 200, 56, 104);
	if (trunk) {
		chans[0].hz = HZ(CC);
		for (uint32_t at = 0; at + 400 < SYMS(30000);) {
			bool a = at >= SYMS(2850) && at < SYMS(3100), b = at >= second - SYMS(200) && at < second + SYMS(2000);
			p25_tsbk_t third = iden;

			if (a || b)
				third = (p25_tsbk_t){ .opcode = P25_OP_GRP_V_GRANT, .kind = P25_TSBK_GRANT,
						      .u.grant = { .has_svc = true, .ch = CH(60), .tg = a ? 100 : 200, .src = 4242 } };
			at = put_tsdu(at, &net, &iden, &third);
		}
	}
	tuned = trunk ? HZ(CC) : HZ(60);
	p25_monitor_start(&tap, tuned, 0);
	run_to(second * 5 / 24 - 100);
	p25_monitor_view(&v);
	CHECK(v.state == P25_MON_REPLAY && v.calls == 1 && nheard > 0, "the first call plays: state %u, %u calls", v.state, v.calls);
	run_to(28000);
	p25_monitor_view(&v);
	printf("  %s, a call while the last one plays: %u of 104 frames of it stored, %u blocks played\n", trunk ? "trunked" : "conventional",
	       (unsigned)v.voice - 99u, (unsigned)nheard / 160u);
	CHECK(v.calls == 2 && v.voice >= 99u + (trunk ? 50u : 85u) && v.voice_bad <= 2, "the new call: %u calls, %u frames, %u bad", v.calls,
	      (unsigned)v.voice, (unsigned)v.voice_bad);
	CHECK(nheard / 160u >= v.voice && !heard_raw && !muted && !spk, "both heard: %u blocks, raw %d", (unsigned)nheard / 160u, heard_raw);
	p25_monitor_stop();
	tap.store = NULL;
	tap.raw_mute = NULL;
	store_len = 12 * 230;
}

// The voice to a host: live, all of it bit exact, calls one after the other, the board's speaker never on. An encrypted call
// is silence. The host gone, the voice is stored again
static uint32_t host_blocks, host_open;
static void to_host(const int16_t pcm[160], bool voice)
{
	host_blocks++;
	host_open += voice;
	if (!voice)
		for (int i = 0; i < 160; i++)
			CHECK(pcm[i] == 0, "sound without a call");
	if (voice && nheard + 160 <= sizeof heard / sizeof heard[0]) {
		memcpy(heard + nheard, pcm, 320);
		nheard += 160;
	}
}
static void hosted(void)
{
	p25_mon_view_t v;
	uint32_t n;

	tap.store = t_store;
	tap.raw_mute = t_mute;
	air_reset(0.1);
	chans[1].hz = HZ(60);
	n = put_call(&chans[1], SYMS(500), 9, 55, 99);
	put_call(&chans[1], n + SYMS(300), 9, 56, 99);
	put_enc_call(&chans[1], SYMS(9000), 9, 4);
	put_call(&chans[1], SYMS(13000), 9, 57, 99);
	tuned = HZ(60);
	p25_monitor_start(&tap, HZ(60), 0);
	p25_monitor_host(to_host);
	run_to(1500);
	p25_monitor_view(&v);
	CHECK(v.host && host_open > 20, "the voice is late: %u blocks after 1 s of a call", (unsigned)host_open);
	run_to(8500);
	p25_monitor_view(&v);
	CHECK(matched(99) == 99 && v.calls == 2 && v.voice == 198 && nheard >= 160u * 198, "to the host: %d frames, %u calls, %u heard",
	      matched(99), v.calls, (unsigned)nheard / 160u);
	n = nheard;
	run_to(12500);
	CHECK(nheard == n && spk_ons == 0 && !muted, "an encrypted call, or the speaker on");
	CHECK(host_blocks >= 615 && host_blocks <= 626, "%u blocks in 12.5 s", (unsigned)host_blocks);
	p25_monitor_host(NULL);
	run_to(14500);
	p25_monitor_view(&v);
	CHECK(!v.host && v.stored_s > 0 && spk_ons == 0, "the host gone: %u s stored", v.stored_s);
	p25_monitor_stop();
	tap.store = NULL;
	tap.raw_mute = NULL;
}

// The brighter tones play the same voice, with more of its treble against the low end each time and nothing clipped
static void tones(void)
{
	double before = 0;

	for (int k = 0; k < 4; k++) {
		double low = 0, high = 0;
		int full = 0;

		air_reset(0.02);
		chans[1].hz = HZ(60);
		put_call(&chans[1], SYMS(500), 9, 55, 99);
		tuned = HZ(60);
		p25_monitor_start(&tap, HZ(60), 0);
		run_to(4500);
		p25_monitor_stop();
		for (uint32_t i = 1; i < nheard; i++) {
			double s = heard[i] + heard[i - 1], d = heard[i] - heard[i - 1];

			low += s * s;
			high += d * d;
			full += heard[i] == 32767 || heard[i] == -32768;
		}
		CHECK(nheard > 160 * 99 && high / low > before * 1.2 && full == 0, "tone %d: treble %.4f after %.4f, %d clipped", k, high / low, before, full);
		before = high / low;
		p25_monitor_tone();
	}
}
// A board's gain: every step louder than the one before and all far over the voice as decoded, never at full scale
static void loudness(void)
{
	double decoded = 0, before = 0;

	for (int k = -1; k < 3; k++) {	// -1: no gain; then from step 2 around
		double rms;
		int top = 0;

		tap.voice_gain_q8 = k < 0 ? 256 : 4057;
		air_reset(0.02);
		chans[1].hz = HZ(60);
		put_call(&chans[1], SYMS(500), 9, 55, 99);
		tuned = HZ(60);
		p25_monitor_start(&tap, HZ(60), 0);
		run_to(4500);
		p25_monitor_stop();
		rms = heard_rms(0);
		for (uint32_t i = 0; i < nheard; i++)
			top = abs(heard[i]) > top ? abs(heard[i]) : top;
		if (k < 0) {
			decoded = rms;
			continue;
		}
		printf("  loudness %d: %.1f dB over the voice as decoded, peak %d\n", (k + 1) % 3 + 1, 20 * log10(rms / decoded), top);
		CHECK(rms > decoded * 2 && top <= 31000, "loudness: rms %.0f of %.0f, peak %d", rms, decoded, top);
		CHECK(k == 0 || (k == 1 ? rms > before * 1.1 : rms < before / 1.2), "steps: %.0f after %.0f", rms, before);
		before = rms;
		p25_monitor_loud();
	}
	tap.voice_gain_q8 = 256;
}
static void quiet(void)
{
	p25_mon_view_t v;

	air_reset(0);
	tuned = 1;
	p25_monitor_start(&tap, 1, 0);
	run_to(120000);
	p25_monitor_view(&v);
	CHECK(v.units == 0 && v.calls == 0 && nheard == 0, "noise gave %u units", (unsigned)v.units);
	printf("  two minutes of noise: %u false syncs, %u units\n", (unsigned)v.syncs, (unsigned)v.units);
	p25_monitor_stop();
}

int main(void)
{
	voice_load();
	p25_monitor_tone();		// from tone 3 to 0, as decoded: the frames compare bit for bit
	trunked(0.02, true);
	trunked(0.25, false);
	conventional();
	encrypted_updates();
	overload();
	bursts();
	after_call();
	interrupted(false);
	interrupted(true);
	hosted();
	tones();
	loudness();
	quiet();
	printf("p25MonitorTest: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
