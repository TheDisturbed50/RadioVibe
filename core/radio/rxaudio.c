// SPDX-License-Identifier: MIT
// Copyright (c) 2027 The RadioVibe Authors
// Receive audio over the debug link (rxaudio.h). One writer, the radio task, fills blocks at head; one reader, the
// debug link's task, takes them from tail. Full, a new block is dropped (and counted), never one the reader may be
// copying. A start asks the writer to begin again, so only the writer ever moves head
#include <string.h>
#include "config.h"
#include "board.h"
#include "hal_time.h"
#include "radio/rxaudio.h"

#if CONFIG_RX_AUDIO

// IMA ADPCM (the Interactive Multimedia Association's 1992 recommendation): the step sizes and the index moves
static const uint16_t steps[89] = {
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
	118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
	1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
	6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
	32767 };
static const int8_t moves[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

static void step_after(uint8_t code, int32_t *pred, uint8_t *index)
{
	int32_t st = steps[*index], diff = st >> 3;
	if (code & 4u)
		diff += st;
	if (code & 2u)
		diff += st >> 1;
	if (code & 1u)
		diff += st >> 2;
	*pred += (code & 8u) ? -diff : diff;
	*pred = *pred > 32767 ? 32767 : *pred < -32768 ? -32768 : *pred;
	int i = *index + moves[code & 7u];
	*index = (uint8_t)(i < 0 ? 0 : i > 88 ? 88 : i);
}

uint8_t rxaudio_encode(int16_t s, int32_t *pred, uint8_t *index)
{
	int32_t diff = s - *pred, st = steps[*index];
	uint8_t code = 0;
	if (diff < 0) {
		code = 8u;
		diff = -diff;
	}
	if (diff >= st) {
		code |= 4u;
		diff -= st;
	}
	st >>= 1;
	if (diff >= st) {
		code |= 2u;
		diff -= st;
	}
	st >>= 1;
	if (diff >= st)
		code |= 1u;
	step_after(code, pred, index);	// the decoder's prediction, so the two never drift apart
	return code;
}

int16_t rxaudio_decode(uint8_t code, int32_t *pred, uint8_t *index)
{
	step_after(code & 15u, pred, index);
	return (int16_t)*pred;
}

static uint8_t ring[RXAUDIO_BLOCKS][RXAUDIO_BLOCK_BYTES];
static volatile uint8_t head, tail;	// blocks: head the one being filled, tail the oldest not yet read
static volatile bool want, restart;
static volatile uint32_t last_read_ms, lost, fed_ms;
static volatile bool fed;
static bool owned, open_now;
static uint16_t fill;			// samples in ring[head]
static int32_t pred;
static uint8_t idx;

void rxaudio_start(uint32_t now_ms)
{
	last_read_ms = now_ms;
	restart = true;			// the writer begins again (rxaudio_poll); reads wait for it
	want = true;
}

void rxaudio_stop(void)
{
	want = false;
}

bool rxaudio_on(void)
{
	return want;
}

uint32_t rxaudio_lost(void)
{
	return lost;
}

bool rxaudio_feeding(void)
{
	return want && fed && (uint32_t)(hal_millis() - fed_ms) < 1000u;
}

uint16_t rxaudio_read(uint8_t *out, uint16_t max, uint32_t now_ms)
{
	last_read_ms = now_ms;
	uint16_t n = 0;
	if (!want || restart)
		return 0;
	while (tail != head && n + RXAUDIO_BLOCK_BYTES <= max) {
		memcpy(out + n, ring[tail], RXAUDIO_BLOCK_BYTES);
		n += RXAUDIO_BLOCK_BYTES;
		tail = (uint8_t)((tail + 1u) % RXAUDIO_BLOCKS);
	}
	return n;
}

void rxaudio_squelch(bool open)
{
	open_now = open;
}

static void block_begin(void)
{
	uint8_t *b = ring[head];
	b[0] = (uint8_t)(pred & 0xFF);
	b[1] = (uint8_t)((pred >> 8) & 0xFF);
	b[2] = idx;
	b[3] = 0;		// RXAUDIO_F_OPEN as its samples come in with the squelch open
	memset(b + RXAUDIO_HEAD, 0, RXAUDIO_BLOCK_SAMPLES / 2u);
	fill = 0;
}

void rxaudio_tap(const int16_t *pcm, uint16_t n)
{
	if (!want || restart)
		return;
	for (uint16_t i = 0; i < n; i++) {
		uint8_t *b = ring[head];
		uint8_t code = rxaudio_encode(pcm[i], &pred, &idx);
		b[RXAUDIO_HEAD + fill / 2u] |= (uint8_t)((fill & 1u) ? code << 4 : code);
		if (open_now)
			b[3] |= RXAUDIO_F_OPEN;
		if (++fill < RXAUDIO_BLOCK_SAMPLES)
			continue;
		uint8_t next = (uint8_t)((head + 1u) % RXAUDIO_BLOCKS);
		if (next == tail) {
			lost++;			// full: this block goes, the reader's stay whole
		} else {
			head = next;
		}
		block_begin();
	}
	if (n != 0u) {
		fed_ms = hal_millis();
		fed = true;
	}
}

void rxaudio_release(void)
{
	if (owned && board.afsk != NULL && board.afsk->rx_stop != NULL)
		board.afsk->rx_stop();
	owned = false;
}

void rxaudio_poll(bool others, uint32_t now_ms)
{
	const hal_afsk_t *h = board.afsk;
	if (want && (uint32_t)(now_ms - last_read_ms) > RXAUDIO_IDLE_MS)
		want = false;			// the host stopped reading: its page closed, or the cable came out
	if (restart) {
		head = tail = 0;
		pred = 0;
		idx = 0;
		lost = 0;
		fed = false;
		block_begin();
		restart = false;
	}
	bool mine = want && !others && h != NULL && h->rx_start != NULL && h->rx_read != NULL;
	if (!mine) {
		// APRS or the weather monitor took the path (they start it themselves), or the host is done: let go, and
		// stop the path only when nobody else has it
		if (owned && !others && h != NULL && h->rx_stop != NULL)
			h->rx_stop();
		owned = false;
		return;
	}
	if (!owned) {
		owned = h->rx_start();
		if (!owned)
			return;
	}
	int16_t buf[64];
	uint16_t k;
	uint32_t budget = (h->rx_rate_hz != 0u ? h->rx_rate_hz : 8000u) / 4u;	// at most a quarter second, as APRS
	while (budget != 0u && (k = h->rx_read(buf, (uint16_t)(budget < 64u ? budget : 64u))) != 0u) {
		rxaudio_tap(buf, k);
		budget = k < budget ? budget - k : 0u;
	}
}

#endif
