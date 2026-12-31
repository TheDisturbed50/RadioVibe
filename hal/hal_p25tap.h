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
// The raw signal's opposite in the voice's output (cancel): what to change, and what is in force
enum { HAL_P25TAP_CANCEL_ASK, HAL_P25TAP_CANCEL_TOGGLE, HAL_P25TAP_CANCEL_LESS, HAL_P25TAP_CANCEL_MORE, HAL_P25TAP_CANCEL_EARLIER,
       HAL_P25TAP_CANCEL_LATER, HAL_P25TAP_CANCEL_FLIP, HAL_P25TAP_CANCEL_LISTEN, HAL_P25TAP_CANCEL_OPS };
typedef struct {
	bool on;
	bool flip;		// the other polarity
	bool listen;		// the amplifier on without voice too, to hear what is left
	int8_t db;		// its level against the signal at the MCU's input
	uint8_t us;		// the delay it makes up for beyond the MCU's own
} hal_p25tap_cancel_t;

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
	// The signal's level at the MCU: 0 as the taps were fitted, 1 and up lower, so less of it is heard under the voice;
	// negative asks. Returns the one in force. And the input's own noise, measured by open without a signal, in the
	// samples' units (rms)
	uint8_t (*set_level)(int8_t level);
	uint16_t (*noise)(void);
	// The voice's gain, Q8 (256: as decoded), through a peak limiter
	uint16_t voice_gain_q8;
	// Decoded voice: the speaker on or off, whether it takes another block now (its queue holds 4: a radio poll and
	// what may hold it up), a block
	void (*speaker)(bool on);
	bool (*spk_ready)(void);
	void (*spk_write)(const int16_t pcm[HAL_P25TAP_BLOCK]);
	// NULL: the board can't, or its speaker doesn't carry the raw signal
	hal_p25tap_cancel_t (*cancel)(uint8_t op);
} hal_p25tap_t;

#endif
