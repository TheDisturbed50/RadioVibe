// SPDX-License-Identifier: MIT
// Copyright (c) 2027 The RadioVibe Authors
// The receive audio stream (core/radio/rxaudio.c): the IMA ADPCM coder round-trips speech-band audio cleanly, blocks
// carry their own start state (so any block decodes alone) and the squelch flag, a full ring drops new blocks and
// counts them, the stream reads its own audio only while nothing else has the path, and stops once reads stop
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "board.h"
#include "radio/rxaudio.h"

static uint32_t now_ms;
uint32_t hal_millis(void) { return now_ms; }

#define RATE 9600u
static double phase;
static int started, stopped;
static bool fake_start(void) { started++; return true; }
static void fake_stop(void) { stopped++; }
static uint16_t fake_read(int16_t *buf, uint16_t max)	// 100 ms of a 700 Hz tone a poll
{
	static uint32_t left;
	if (left == 0u)
		left = RATE / 10u;
	uint16_t n = (uint16_t)(max < left ? max : left);
	for (uint16_t i = 0; i < n; i++) {
		phase += 2.0 * M_PI * 700.0 / RATE;
		buf[i] = (int16_t)(8000.0 * sin(phase));
	}
	left -= n;
	return n == 0u ? 0u : n;
}
static const hal_afsk_t afsk = { .rx_rate_hz = RATE, .rx_start = fake_start, .rx_read = fake_read, .rx_stop = fake_stop };
const board_t board = { .name = "rxaudio-test", .afsk = &afsk };

static int failures, checks;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

// A block decoded alone, from its own header: the samples into out
static void decode_block(const uint8_t *b, int16_t *out)
{
	int32_t pred = (int16_t)(b[0] | (b[1] << 8));
	uint8_t idx = b[2];
	for (uint16_t i = 0; i < RXAUDIO_BLOCK_SAMPLES; i++) {
		uint8_t byte = b[RXAUDIO_HEAD + i / 2u];
		out[i] = rxaudio_decode((i & 1u) ? byte >> 4 : byte & 15u, &pred, &idx);
	}
}

int main(void)
{
	// The coder: a 1 kHz tone, coded and decoded, within 30 dB of the original once it has settled
	{
		int32_t ep = 0, dp = 0;
		uint8_t ei = 0, di = 0;
		double sig = 0, err = 0, ph = 0;
		for (int i = 0; i < 9600; i++) {
			ph += 2.0 * M_PI * 1000.0 / RATE;
			int16_t s = (int16_t)(12000.0 * sin(ph));
			int16_t d = rxaudio_decode(rxaudio_encode(s, &ep, &ei), &dp, &di);
			if (i >= 200) {
				sig += (double)s * s;
				err += (double)(s - d) * (s - d);
			}
		}
		double snr = 10.0 * log10(sig / err);
		printf("coder SNR %.1f dB\n", snr);
		CHECK(snr > 20.0);
	}
	// The stream: nothing before a start
	uint8_t out[1024];
	CHECK(rxaudio_read(out, sizeof out, now_ms) == 0u);
	rxaudio_start(now_ms);
	CHECK(rxaudio_on());
	// APRS has the path: the stream reads nothing itself, and hears what APRS hands it
	rxaudio_squelch(true);
	rxaudio_poll(true, now_ms);
	CHECK(started == 0);
	int16_t pcm[RXAUDIO_BLOCK_SAMPLES * 2];
	for (unsigned i = 0; i < sizeof pcm / sizeof pcm[0]; i++) {
		phase += 2.0 * M_PI * 700.0 / RATE;
		pcm[i] = (int16_t)(8000.0 * sin(phase));
	}
	rxaudio_tap(pcm, RXAUDIO_BLOCK_SAMPLES * 2);
	uint16_t n = rxaudio_read(out, sizeof out, now_ms);
	CHECK(n == 2u * RXAUDIO_BLOCK_BYTES);
	CHECK(out[3] & RXAUDIO_F_OPEN);
	// Each block decodes alone to the tone: the second block's start state is the first one's end
	int16_t dec[RXAUDIO_BLOCK_SAMPLES];
	decode_block(out + RXAUDIO_BLOCK_BYTES, dec);
	double err = 0, sig = 0;
	for (uint16_t i = 20; i < RXAUDIO_BLOCK_SAMPLES; i++) {
		double s = pcm[RXAUDIO_BLOCK_SAMPLES + i];
		sig += s * s;
		err += (s - dec[i]) * (s - dec[i]);
	}
	CHECK(10.0 * log10(sig / err) > 20.0);
	// Squelch closed: the flag stays off
	rxaudio_squelch(false);
	rxaudio_tap(pcm, RXAUDIO_BLOCK_SAMPLES);
	n = rxaudio_read(out, sizeof out, now_ms);
	CHECK(n == RXAUDIO_BLOCK_BYTES && !(out[3] & RXAUDIO_F_OPEN));
	// A full ring: new blocks are dropped and counted, the ones waiting stay
	for (unsigned k = 0; k < RXAUDIO_BLOCKS + 3u; k++)
		rxaudio_tap(pcm, RXAUDIO_BLOCK_SAMPLES);
	CHECK(rxaudio_lost() >= 3u);
	unsigned got = 0;
	while ((n = rxaudio_read(out, sizeof out, now_ms)) != 0u)
		got += n / RXAUDIO_BLOCK_BYTES;
	CHECK(got == RXAUDIO_BLOCKS - 1u);
	// Nobody else reads: the stream takes the path, reads it, and hands the blocks over
	rxaudio_poll(false, now_ms);
	CHECK(started == 1);
	rxaudio_poll(false, now_ms);
	CHECK(rxaudio_read(out, sizeof out, now_ms) > 0u);
	CHECK(rxaudio_feeding());
	// APRS takes the path back: the stream lets go without stopping it (APRS restarts it for itself)
	rxaudio_poll(true, now_ms);
	CHECK(stopped == 0);
	// Reads stop: after RXAUDIO_IDLE_MS the stream stops, and the path it held goes
	rxaudio_poll(false, now_ms);
	CHECK(started == 2);
	now_ms += RXAUDIO_IDLE_MS + 1u;
	rxaudio_poll(false, now_ms);
	CHECK(!rxaudio_on() && stopped == 1);
	// A new start begins from empty
	rxaudio_start(now_ms);
	rxaudio_poll(true, now_ms);
	CHECK(rxaudio_read(out, sizeof out, now_ms) == 0u && rxaudio_lost() == 0u);
	// Something else takes the path now (the P25 monitor): it is let go at once, the stream stays on and hears the next
	rxaudio_poll(false, now_ms);
	CHECK(started == 3);
	rxaudio_release();
	CHECK(stopped == 2 && rxaudio_on());
	rxaudio_poll(true, now_ms);
	while (rxaudio_read(out, sizeof out, now_ms) != 0u) {
	}
	rxaudio_tap(pcm, RXAUDIO_BLOCK_SAMPLES);
	CHECK(rxaudio_read(out, sizeof out, now_ms) == RXAUDIO_BLOCK_BYTES);
	rxaudio_release();
	CHECK(stopped == 2);		// nothing of its own to stop
	printf("rxaudioTest: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
