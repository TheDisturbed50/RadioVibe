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
#include "dsp/miclimit.h"
#include "imbe/imbeVoice.h"
#include "mbe/imbe.h"

#define READ_SAMPLES	120u	// 5 ms, on the radio task's stack
#define READS_MAX	24u	// a poll: 120 ms at most, more than the board's ring holds
#define BLOCKS_MAX	4u	// voice blocks a poll fills at most
#define VOICE_PRIME	9u	// frames queued before a call plays: one LDU
// What a poll may take: it runs in the radio task, above the screen and the idle task that feeds the watchdog. Samples not
// read by the first and voice blocks not started by the second wait for the next poll. With the board's ring
// about to overrun, the samples waiting are dropped and the receiver finds the next sync
#define RX_WORK_US	12000u
#define VOICE_WORK_US	16000u
// Voice played after its call: the frames, each with its error count, wait in the board's store. They play once no call
// has come for a while, or at the first pause once the store is nearly full. With the receiver's output muted nothing can
// be decoded, so new calls are looked for besides: on a conventional channel by the signal strength, on a trunked system by
// a look at the control channel in the voice's pauses. A new call stops the playing, is stored behind the rest, and the
// playing goes on after it
#define STORE_FRAME	(P25_IMBE_BYTES + 1u)
#define STORE_IDLE_MS	1000u
#define STORE_PAUSE	12u	// silent frames between two calls
#define REPLAY_AHEAD	16u	// frames given to the decoder ahead of the one it plays
#define REPLAY_BACK	15u	// frames heard again when the playing goes on
#define SIGNAL_DB	10	// this much over the level the playing started at is a new signal
#define PEEK_MS		1000u	// the least time between two looks at the control channel ...
#define PEEK_LATE_MS	5000u	// ... and the longest, pause or not
#define PEEK_BLOCKS	6u	// blocks a look takes: two units, 150 ms
#define PEEK_MAX_MS	350u
#define PEEK_PAUSE	3u	// silent voice blocks that make a pause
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
	bool after, storing;	// voice is stored to be played after its call; this call's is
	bool replay, played;	// the store plays now; it did
	uint32_t store_n, fed, pulled;	// frames stored, given to the decoder, played
	uint32_t at;		// the frame the playing goes on from
	bool peek;		// the playing rests for a look at the control channel
	uint32_t peek_ms, peek_blocks;	// when the last look began, and the blocks decoded before it
	int16_t replay_rssi;	// the signal when the playing started
	uint8_t strong;		// polls in a row with a stronger one
	uint8_t hush;		// silent blocks in a row, against ...
	uint32_t loud;		// ... the voice's level, slowly falling
	int16_t tone_last[2];	// voice_tone's
	miclimit_t lim;		// voice_loud's
	p25_monitor_host_t host;	// has the voice, and the speaker none
	uint32_t host_ms;	// when its next block is due
	uint32_t idle_ms;	// when the last stored call ended
} mon_t;

static mon_t m;
static bool on;

// The voice's treble: x + k (x - the mean of its neighbors), the whole scaled so loud speech stays under full scale. A
// speaker output that draws a straight line between 8 kHz samples loses 2 dB at 2 kHz, 4 at 3 and more above. Tone 1 makes up
// for that, 2 and 3 lift 2 to 3 kHz over the low end by about 4 and 6 dB, for a small speaker: 3 sounded best on one
#define TONES	4u
static const uint16_t tone_k[TONES] = { 0, 102, 230, 410 }, tone_gain[TONES] = { 256, 213, 177, 142 };	// Q8
static uint8_t tone = 3;

static void voice_tone(int16_t pcm[HAL_P25TAP_BLOCK], int16_t last[2])
{
	if (tone == 0)
		return;
	for (unsigned i = 0; i < HAL_P25TAP_BLOCK; i++) {	// a sample late: it needs the next one
		int32_t x = pcm[i], y = last[0] + ((int32_t)tone_k[tone] * (2 * last[0] - last[1] - x)) / 512;

		last[1] = last[0];
		last[0] = (int16_t)x;
		y = y * tone_gain[tone] / 256;
		pcm[i] = (int16_t)(y > 32767 ? 32767 : y < -32768 ? -32768 : y);
	}
}

// The voice's loudness: the board's gain through a limiter that follows its peaks every 5 ms, then a soft clip (1.5 u -
// 0.5 u^3) that lifts what is under them. Drive 0 is the limiter alone. Each step is 2 to 4 dB over the one before
#define LOUD_STEPS	3u
#define LOUD_BLOCK	40u
#define LOUD_TOP	31000
static const uint16_t loud_drive[LOUD_STEPS] = { 0, 256, 384 };	// Q8
static uint8_t loud = 1;

static void voice_loud(int16_t pcm[HAL_P25TAP_BLOCK], miclimit_t *lim, uint16_t gain_q8)
{
	uint32_t gain = (uint32_t)gain_q8 * 256u / tone_gain[tone];	// what the tone took off comes back here
	int32_t drive = loud_drive[loud];

	if (gain_q8 <= MICLIMIT_UNITY)
		return;
	for (unsigned i = 0; i < HAL_P25TAP_BLOCK; i += LOUD_BLOCK)
		miclimit_block(lim, (uint16_t)(gain > 0xFFFFu ? 0xFFFFu : gain), pcm + i, pcm + i, LOUD_BLOCK);
	if (drive == 0)
		return;
	for (unsigned i = 0; i < HAL_P25TAP_BLOCK; i++) {
		int32_t u = pcm[i] * drive / 256;

		u = u > MICLIMIT_CEILING ? MICLIMIT_CEILING : u < -MICLIMIT_CEILING ? -MICLIMIT_CEILING : u;
		u = u * 32768 / MICLIMIT_CEILING;
		u = (3 * u - (u * u / 32768) * u / 32768) / 2;		// at most 32768
		pcm[i] = (int16_t)(u * LOUD_TOP / 32768);
	}
}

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
		if (!m.replay)
			m.v.calls++;
	} else {
		imbeVoiceRxEnd();
	}
}

static uint32_t store_room(uint8_t **mem)	// frames the store holds; 0: it is gone, and what was in it
{
	uint32_t len = 0;

	*mem = m.tap->store != NULL ? m.tap->store(&len) : NULL;
	if (*mem == NULL)
		m.store_n = 0;
	return *mem != NULL ? len / STORE_FRAME : 0;
}

static bool store_voice(const uint8_t *imbe, uint8_t errs)
{
	uint8_t *mem;
	uint32_t room = store_room(&mem);

	if (room == 0)
		return false;
	if (!m.storing && m.at != 0) {	// what was heard already makes room
		m.store_n = m.at < m.store_n ? m.store_n - m.at : 0;
		memmove(mem, mem + m.at * STORE_FRAME, m.store_n * STORE_FRAME);
		m.at = 0;
	}
	m.played = false;
	if (!m.storing) {
		m.storing = true;
		m.v.calls++;
		for (uint8_t i = 0; m.store_n != 0 && i < STORE_PAUSE && m.store_n < room; i++, m.store_n++) {
			memcpy(mem + m.store_n * STORE_FRAME, imbe_silence, P25_IMBE_BYTES);
			mem[m.store_n * STORE_FRAME + P25_IMBE_BYTES] = 0;
		}
	}
	if (m.store_n < room) {		// a longer call loses its end
		memcpy(mem + m.store_n * STORE_FRAME, imbe, P25_IMBE_BYTES);
		mem[m.store_n++ * STORE_FRAME + P25_IMBE_BYTES] = errs;
	}
	return true;
}

static void voice_in(const uint8_t *imbe, uint8_t errs)
{
	if (m.after && m.host == NULL && !m.playing && store_voice(imbe, errs))
		return;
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
	if (m.storing)
		m.idle_ms = m.now_ms;
	m.storing = false;
	if (!m.replay)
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
	m.after = tap->store != NULL;
	p25_call_rx_init(&m.call, P25_NAC_ANY, &sink, NULL);
	m.call.rx.trunk = true;
	air_framer_init(&m.fr, &p25_air_mode, &m.call.rx, m.hard, NULL, P25_UNIT_SYMS_MAX);
	if (!air_dfe_open(&m.dfe, tap->taps, &p25_air_mode.profile, on_chunk, NULL)) {
		tap->close();
		return false;
	}
	imbeVoiceInit(NULL);	// no PCM stream: the poll pulls the blocks
	imbeVoiceBegin(&m.voice, VOICE_PRIME, 1);
	imbeVoiceSetSpkGainQ8(MICLIMIT_UNITY);	// voice_loud has the gain, after the tone
	miclimit_reset(&m.lim, m.tap->voice_gain_q8);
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
		m.pulled++;
		if (m.replay) {
			uint32_t sum = 0;

			for (unsigned i = 0; i < HAL_P25TAP_BLOCK; i++)
				sum += (uint32_t)(pcm[i] < 0 ? -pcm[i] : pcm[i]);
			m.loud = sum > m.loud ? sum : m.loud - m.loud / 128u;
			m.hush = sum < m.loud / 12u ? (uint8_t)(m.hush < 255u ? m.hush + 1u : 255u) : 0;
		}
		voice_tone(pcm, m.tone_last);
		voice_loud(pcm, &m.lim, m.tap->voice_gain_q8);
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

// A block each 20 ms of the clock, voice or silence. The host's own speaker needs neither the tone nor the soft clip
static void host_out(void)
{
	if (m.now_ms - m.host_ms > 250u)		// the radio was busy elsewhere: don't send it all at once
		m.host_ms = m.now_ms - 20u;
	for (unsigned k = 0; k < BLOCKS_MAX && m.now_ms - m.host_ms >= 20u && !over(VOICE_WORK_US); k++) {
		int16_t pcm[HAL_P25TAP_BLOCK] = { 0 };
		bool voice = m.playing || m.quiet < 15u;	// what is queued at a call's end still plays

		m.host_ms += 20u;
		if (voice) {
			bool any = false;

			imbeVoiceAudioBlock(NULL, pcm, NULL);
			if (m.tap->voice_gain_q8 > MICLIMIT_UNITY)
				for (unsigned i = 0; i < HAL_P25TAP_BLOCK; i += LOUD_BLOCK)
					miclimit_block(&m.lim, m.tap->voice_gain_q8, pcm + i, pcm + i, LOUD_BLOCK);
			for (unsigned i = 0; i < HAL_P25TAP_BLOCK; i++)
				any |= pcm[i] != 0;
			m.quiet = any || m.playing ? 0 : (uint8_t)(m.quiet + 1u);
		}
		m.host(pcm, voice);
	}
}

static void replay_start(void)
{
	air_framer_rx_end(&m.fr);
	m.replay = true;
	m.peek = false;
	m.fed = m.pulled = m.at;
	m.hush = m.strong = 0;
	m.loud = 0;
	m.peek_ms = m.now_ms;
	m.replay_rssi = m.v.rssi_dbm;
	m.tap->raw_mute(true);
	play(true);
}

static void speaker_off(void)
{
	if (m.speaker) {
		m.speaker = false;
		m.tap->speaker(false);
	}
}

static void receive_again(void)
{
	m.tap->raw_mute(false);
	m.gap = true;
	if (m.v.trunked)		// on this channel from now: the time spent playing is not its silence
		p25_follow_retuned(&m.follow, m.now_ms);
}

static void replay_end(void)
{
	play(false);
	speaker_off();
	if (!m.peek)
		receive_again();
	m.replay = m.peek = false;
	m.played = true;
	m.at = m.store_n;
}

// A new call: the rest is played after it
static void replay_break(void)
{
	play(false);
	speaker_off();
	if (!m.peek)
		receive_again();
	m.replay = m.peek = false;
	m.at = m.pulled < m.store_n ? m.pulled : m.store_n;
	m.at = m.at > REPLAY_BACK ? m.at - REPLAY_BACK : 0;
	m.idle_ms = m.now_ms;
}

static void peek_start(void)
{
	speaker_off();
	receive_again();
	m.peek = true;
	m.peek_ms = m.now_ms;
	m.peek_blocks = m.v.blocks;
}

static void peek_poll(void)
{
	if (m.voice_chan || m.in_call) {
		replay_break();
	} else if (m.v.blocks - m.peek_blocks >= PEEK_BLOCKS || m.now_ms - m.peek_ms >= PEEK_MAX_MS) {
		m.tap->raw_mute(true);
		m.peek = false;
		m.hush = 0;
	}
}

// Something on the channel while the stored voice plays: true when the playing stops or rests for it
static bool replay_listen(void)
{
	uint32_t since = m.now_ms - m.peek_ms;

	if (m.v.trunked) {
		if (!m.playing || (since < PEEK_LATE_MS && (since < PEEK_MS || m.hush < PEEK_PAUSE)))
			return false;
		peek_start();
		return true;
	}
	m.v.rssi_dbm = m.tap->rssi_dbm();
	m.strong = m.v.rssi_dbm >= m.replay_rssi + SIGNAL_DB ? (uint8_t)(m.strong + 1u) : 0;
	if (m.strong < 3u)
		return false;
	replay_break();
	return true;
}

// The stored voice to the decoder while it plays. The samples coming in are silence: dropped
static void replay_poll(void)
{
	int16_t drop[READ_SAMPLES];
	uint8_t *mem;
	bool lost;

	for (unsigned k = 0; k < 64u && m.tap->read(drop, READ_SAMPLES, &lost) == READ_SAMPLES; k++)
		;
	if (store_room(&mem) == 0) {
		replay_end();
		return;
	}
	if (replay_listen())
		return;
	while (m.fed < m.store_n && m.fed - m.pulled < REPLAY_AHEAD) {
		const uint8_t *f = mem + m.fed++ * STORE_FRAME;

		imbeVoiceRxFrame(f, f[P25_IMBE_BYTES]);
	}
	voice_out();
	if (m.fed == m.store_n)
		play(false);		// what is queued still plays
	if (!m.playing && !m.speaker)
		replay_end();
}

static bool replay_due(void)
{
	uint8_t *mem;
	uint32_t room;

	if (m.host != NULL || m.store_n == 0 || m.played || m.in_call || m.storing || m.playing || m.speaker)
		return false;
	room = store_room(&mem);
	if (room == 0)
		return false;
	return m.store_n > room - room / 8u || (!m.voice_chan && m.now_ms - m.idle_ms >= STORE_IDLE_MS);
}

static void work_done(uint32_t now_ms)
{
	if (m.clock != NULL)
		m.v.work_us += m.clock() - m.t0;
	if (now_ms - m.load_ms >= 1000u) {
		m.v.load = (uint8_t)((m.v.work_us - m.load_us) / 10u / (now_ms - m.load_ms));
		m.load_us = m.v.work_us;
		m.load_ms = now_ms;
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
	if (!m.replay && replay_due())
		replay_start();
	if (m.replay && !m.peek) {
		replay_poll();
		work_done(now_ms);
		return;
	}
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
	if (m.peek)
		peek_poll();
	else if (m.host != NULL)
		host_out();
	else
		voice_out();
	work_done(now_ms);
	m.v.rssi_dbm = m.tap->rssi_dbm();
}

void p25_monitor_level(uint8_t level)
{
	if (on) {
		m.tap->set_level((int8_t)level);
		m.gap = true;		// the receiver takes the new level with the next sync
	}
}

void p25_monitor_after(void)
{
	if (!on || m.tap->store == NULL)
		return;
	if (m.replay)
		replay_end();
	m.after = !m.after;
	m.storing = false;
	m.store_n = m.at = 0;
}

void p25_monitor_host(p25_monitor_host_t out)
{
	if (!on || out == m.host)
		return;
	if (m.replay)
		replay_end();
	speaker_off();
	if (out == NULL && m.after)
		play(false);		// the rest of this call is stored
	m.storing = false;
	m.host = out;
	m.host_ms = m.now_ms;
	m.quiet = 15u;
}

void p25_monitor_tone(void)
{
	tone = (uint8_t)((tone + 1u) % TONES);
}

void p25_monitor_loud(void)
{
	loud = (uint8_t)((loud + 1u) % LOUD_STEPS);
}

void p25_monitor_replay(void)
{
	if (!on || m.tap->store == NULL || m.host != NULL)
		return;
	if (m.replay)
		replay_end();
	else if (m.store_n != 0 && !m.in_call && !m.playing && !m.speaker) {
		m.at = 0;
		replay_start();
	}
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
	out->can_after = m.tap->store != NULL;
	out->after = m.after;
	out->host = m.host != NULL;
	out->tone = tone;
	out->loud = m.tap->voice_gain_q8 > MICLIMIT_UNITY ? (uint8_t)(loud + 1u) : 0;
	out->stored_s = (uint8_t)(m.store_n / 50u);
	if (m.replay)
		out->state = P25_MON_REPLAY;
	else if (m.playing || m.storing)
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
