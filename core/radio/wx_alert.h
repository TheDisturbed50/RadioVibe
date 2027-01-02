// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The weather alert tone (CONFIG_WX_ALERT, docs/spec/radio-features.md, weather alert tone): the 1050 Hz tone a US
// NOAA Weather Radio station sends before an alert (8 to 10 s), heard on the VFO. While the VFO's squelch is open the
// board's receive audio path (hal_afsk_t rx_*, as APRS receive uses it) feeds a Goertzel filter; a second of the tone
// counts as an alert, once until the tone has been gone a while.
#ifndef RADIO_WX_ALERT_H
#define RADIO_WX_ALERT_H

#include <stdint.h>
#include <stdbool.h>

#define WX_ALERT_HZ		1050u
#define WX_ALERT_BLOCK_MS	20u	// the filter's block
#define WX_ALERT_ON_MS		1000u	// the tone this long (gaps of WX_ALERT_GAP_MS forgiven) is an alert
#define WX_ALERT_GAP_MS		40u
#define WX_ALERT_REARM_MS	5000u	// the tone gone this long before it can count again

// The detector on its own (pure: the host tests run it), fed blocks of samples
typedef struct {
	uint32_t rate;		// samples a second
	uint16_t block;		// samples a block
	float coeff;		// Goertzel 2 cos(2 pi f / rate)
	float s1, s2, energy;
	uint16_t n;		// samples in the block so far
	uint32_t on_ms;		// the tone heard this long, gaps included
	uint32_t gap_ms;	// the gap under way
	uint32_t off_ms;	// the tone gone this long (re-arm)
	bool fired;		// an alert counted: not again until WX_ALERT_REARM_MS without the tone
} wx_tone_t;

void wx_tone_init(wx_tone_t *d, uint32_t rate);
// n samples; true when they complete an alert (once)
bool wx_tone_feed(wx_tone_t *d, const int16_t *pcm, uint16_t n);
// Whether a block held the tone: its share of the block's energy, and a level above the receiver's hiss
bool wx_tone_block(float tone, float energy, uint16_t n);

// The radio core's side (radio task, every poll): listening is true while the VFO receives FM with the squelch open
// (and APRS receive doesn't hold the audio path). Returns true once per alert heard
bool wx_alert_poll(bool listening, uint32_t now_ms);
// The audio path let go now (before the radio tunes away or APRS takes it)
void wx_alert_release(void);
// The monitor has the receive audio path now (the receive audio stream then reads along, rxaudio.h)
bool wx_alert_reading(void);

#endif
