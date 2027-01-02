// SPDX-License-Identifier: MIT
// Copyright (c) 2027 The RadioVibe Authors
// Receive audio over the debug link (CONFIG_RX_AUDIO, docs/spec/debuglink.md 3.33): the FM audio the board samples for
// APRS (hal_afsk_t rx_*), IMA ADPCM coded in blocks for the host to play. The host starts it (DL_CMD_RXAUDIO) and reads
// the blocks; it stops by itself once the host stops reading. The radio task feeds it: from APRS's or the weather alert
// monitor's reads when either has the audio path, else from its own
#ifndef RADIO_RXAUDIO_H
#define RADIO_RXAUDIO_H

#include <stdbool.h>
#include <stdint.h>

// A block: the coder's state at its start (predictor i16 LE, step index u8), a flag byte (RXAUDIO_F_*), then
// RXAUDIO_BLOCK_SAMPLES samples at 4 bits, the first in each byte's low nibble
#define RXAUDIO_BLOCK_SAMPLES	504u
#define RXAUDIO_HEAD		4u
#define RXAUDIO_BLOCK_BYTES	(RXAUDIO_HEAD + RXAUDIO_BLOCK_SAMPLES / 2u)
#define RXAUDIO_BLOCKS		10u	// about half a second at 9.6 kHz: the host reads three a time, every 100 ms or so
#define RXAUDIO_F_OPEN		0x01u	// the squelch was open for some of the block
#define RXAUDIO_IDLE_MS		3000u	// no read this long: the host has gone, the stream stops

// Host side (the debug link's task)
void rxaudio_start(uint32_t now_ms);
void rxaudio_stop(void);
bool rxaudio_on(void);
// Whole blocks, oldest first, into out (at most max bytes); the byte count. A read keeps the stream going
uint16_t rxaudio_read(uint8_t *out, uint16_t max, uint32_t now_ms);
uint32_t rxaudio_lost(void);	// blocks dropped since the start: the host read too slowly
bool rxaudio_feeding(void);	// audio arrived in the last second

// Radio task: the squelch now (before the polls that read the audio), audio read by APRS or the weather monitor, then
// the poll that reads it itself when neither did (others: one of them has the path)
void rxaudio_squelch(bool open);
void rxaudio_tap(const int16_t *pcm, uint16_t n);
void rxaudio_poll(bool others, uint32_t now_ms);
// The audio path let go now, before something else takes it. The stream stays on: it waits for who feeds it next
void rxaudio_release(void);

// The coder alone (tests): one sample, state in *pred and *index, the 4-bit code returned; and back
uint8_t rxaudio_encode(int16_t s, int32_t *pred, uint8_t *index);
int16_t rxaudio_decode(uint8_t code, int32_t *pred, uint8_t *index);

#endif
