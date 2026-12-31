// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The receive-only P25 monitor's way into a radio with no digital modem (core/p25/p25_monitor.h, docs/spec/p25-monitor.md):
// the discriminator as the MCU samples it, the equalizer taps for that path, and the decoded voice on the speaker.
// Everything runs in the radio task. The board keeps raw receive off the speaker from open to close
#ifndef HAL_P25TAP_H
#define HAL_P25TAP_H

#include <stdbool.h>
#include <stdint.h>

#define HAL_P25TAP_BLOCK	160u	// samples of a voice block: 20 ms at 8 kHz

struct air_dfe_taps;
typedef struct {
	const struct air_dfe_taps *taps;	// fitted on this board's recordings (tools/p25cap)
	// Take the receiver (on the channel's frequency) for the monitor, and give it back: the core tunes the channel
	// again after close. False from open: the audio input or the receiver is taken
	bool (*open)(void);
	void (*close)(void);
	void (*tune)(uint32_t hz);
	// Up to max samples at 24 kHz since the last call, signed, the taps' scale. *lost: samples were dropped before
	// them (the ring holds 80 ms or more)
	uint16_t (*read)(int16_t *buf, uint16_t max, bool *lost);
	// Samples waiting to be read, and how many mean the reader can't keep up (the ring is about to overrun)
	uint16_t (*waiting)(void);
	uint16_t drop_over;
	int16_t (*rssi_dbm)(void);
	// The signal's level at the MCU: 0 as the taps were fitted, the others the board's to choose: higher over the
	// input's noise, or lower, so less of it is heard under live voice;
	// negative asks. Returns the one in force. And the input's own noise, measured by open without a signal, in the
	// samples' units (rms)
	uint8_t (*set_level)(int8_t level);
	uint16_t (*noise)(void);
	// The voice's gain, Q8, through a peak limiter and the loudness steps' soft clipping. 256: as decoded, neither
	uint16_t voice_gain_q8;
	// Decoded voice: the speaker on or off, whether it takes another block now (its queue holds 4: a radio poll and
	// what may hold it up), a block
	void (*speaker)(bool on);
	bool (*spk_ready)(void);
	void (*spk_write)(const int16_t pcm[HAL_P25TAP_BLOCK]);
	// For voice played after its call, where the raw signal is heard under live voice. store: the memory the call waits
	// in and its size, NULL while something else has it (what was in it is lost); NULL: the board can't. raw_mute: the
	// receiver's output off, so the speaker has the voice alone and read gets no signal
	uint8_t *(*store)(uint32_t *len);
	void (*raw_mute)(bool on);
} hal_p25tap_t;

#endif
