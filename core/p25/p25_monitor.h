// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The P25 monitor (CONFIG_P25_MONITOR, docs/spec/p25-monitor.md): P25 Phase 1 received on the channel's frequency by a
// radio with no digital modem. Samples from board.p25tap go through the decision-feedback receiver (air/air_dfe.h), the
// framer and the call layer; clear voice through the full-rate decoder to the speaker. A frequency that turns out to be
// a trunked system's control channel starts the follower (p25_follow.h), listen only: the system's clear calls are
// followed and the receiver comes back after each. An encrypted call is shown as that and skipped, never decoded.
// It never transmits. Radio task only; no RTOS call
#ifndef RFOUNDRY_P25_MONITOR_H
#define RFOUNDRY_P25_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

#include "../../hal/hal_p25tap.h"

enum {
	P25_MON_OFF,
	P25_MON_SEARCH,		// no P25 signal
	P25_MON_CONTROL,	// a trunked system's control channel
	P25_MON_VOICE,		// a clear call plays, or is stored to be played after its end
	P25_MON_ENCRYPTED,	// a call that is encrypted: silent
	P25_MON_WAIT,		// on a voice channel: no call yet, or one not yet known to be clear
	P25_MON_REPLAY,		// the stored voice plays, nothing is received
};

typedef struct {
	uint8_t state;		// P25_MON_*
	bool trunked;		// a control channel was found: calls are followed
	bool held;		// only talk group tg is followed (p25_monitor_hold)
	uint32_t hz;		// tuned now
	int16_t rssi_dbm;
	uint16_t nac;		// 0xFFFF until heard
	uint32_t wacn;		// 0xFFFFFFFF until heard
	uint16_t sysid;		// 0xFFFF until heard
	uint8_t rfss, site;	// 0xFF until heard
	// The call now, or the last one
	bool have_call, unit_call, emergency, call_enc;
	uint16_t tg;
	uint32_t src;
	uint8_t load;		// percent of the processor's time, over the last second
	uint8_t quality;	// percent of the last units decoded without an error the codes could not correct
	uint16_t calls, skipped;	// calls played, encrypted grants not followed
	// For the debug link
	uint32_t syncs, relocks, units, blocks, blocks_bad, voice, voice_bad, lost;
	uint16_t err_q8, gain_q8;	// air_dfe_view_t err and gain x 256, of the signal now or the last one
	uint8_t level;			// hal_p25tap_t set_level
	uint16_t noise;			// hal_p25tap_t noise
	bool can_after, after;		// voice can be, and is, played after its call (p25_monitor_after)
	uint8_t tone;			// p25_monitor_tone: 0 as decoded .. 3 brightest
	uint8_t loud;			// p25_monitor_loud: 1..3, 0 the board has the voice as decoded
	bool host;			// the voice goes to a host (p25_monitor_host)
	uint8_t stored_s;		// seconds of voice waiting, or kept from the last call
	uint32_t work_us, span_us;	// time spent receiving, and the signal it covered
} p25_mon_view_t;

// Start on hz. False: the board refused
bool p25_monitor_start(const hal_p25tap_t *tap, uint32_t hz, uint32_t now_ms);
void p25_monitor_stop(void);
bool p25_monitor_on(void);
// Every radio poll (25 ms): the samples in, the voice out, the follower's timers
void p25_monitor_poll(uint32_t now_ms, uint32_t (*now_us)(void));
// Follow only the talk group of the call now (or the last one), or every one again
void p25_monitor_hold(void);
// The signal's level at the MCU (hal_p25tap_t set_level)
void p25_monitor_level(uint8_t level);
// Voice played after its call with the receiver's output muted, or live over the raw signal: the other one. On at start
// where the board can (hal_p25tap_t store)
void p25_monitor_after(void);
// The next of the voice's tones. Kept while the radio is on
void p25_monitor_tone(void);
// The next of the voice's three loudness steps. Kept while the radio is on
void p25_monitor_loud(void);
// The voice to a host instead of the speaker, as it is received (NULL: to the speaker again). The speaker carries the raw
// signal and the host doesn't, so the host's voice is live and clean and nothing is missed for it. out gets 20 ms at 8 kHz
// every 20 ms, silence between the calls; voice: a call is on
typedef void (*p25_monitor_host_t)(const int16_t pcm[HAL_P25TAP_BLOCK], bool voice);
void p25_monitor_host(p25_monitor_host_t out);
// Play what is stored now, again if it was played; or stop playing
void p25_monitor_replay(void);
void p25_monitor_view(p25_mon_view_t *out);

#endif
