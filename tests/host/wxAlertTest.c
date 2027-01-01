// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The weather alert tone detector (core/radio/wx_alert.c): a second of 1050 Hz is an alert, once; other tones, speech
// and hiss aren't; a short gap is forgiven; after the tone has been gone a while a new one counts again
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "board.h"
#include "radio/wx_alert.h"

const board_t board = { .name = "wx-test" };
uint32_t hal_millis(void) { return 0; }

static int failures, checks;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define RATE 9600u
static double phase;

// ms of a tone at hz and amplitude amp (0: silence) plus noise of amplitude noise; how many alerts it made
static int play(wx_tone_t *d, double hz, double amp, double noise, uint32_t ms)
{
	int alerts = 0;
	int16_t buf[96];
	uint32_t n = RATE * ms / 1000u;
	while (n > 0) {
		uint16_t k = (uint16_t)(n < 96u ? n : 96u);
		for (uint16_t i = 0; i < k; i++) {
			phase += 2.0 * M_PI * hz / RATE;
			double x = amp * sin(phase) + noise * ((double)rand() / RAND_MAX * 2.0 - 1.0);
			buf[i] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
		}
		alerts += wx_tone_feed(d, buf, k) ? 1 : 0;
		n -= k;
	}
	return alerts;
}

// Speech-like: a few tones at once, changing every 60 ms
static int babble(wx_tone_t *d, uint32_t ms)
{
	int alerts = 0;
	for (uint32_t t = 0; t < ms; t += 60u) {
		double f = 300.0 + (double)(rand() % 2500);
		alerts += play(d, f, 3000, 2000, 60);
	}
	return alerts;
}

int main(void)
{
	wx_tone_t d;
	wx_tone_init(&d, RATE);
	CHECK(play(&d, 1050, 4000, 300, 900) == 0);	// under a second: not yet
	CHECK(play(&d, 1050, 4000, 300, 300) == 1);	// a second: the alert
	CHECK(play(&d, 1050, 4000, 300, 8000) == 0);	// the rest of the same tone: once
	CHECK(play(&d, 0, 0, 100, 1000) == 0);
	CHECK(play(&d, 1050, 4000, 300, 2000) == 0);	// back within WX_ALERT_REARM_MS: the same alert
	CHECK(play(&d, 0, 0, 100, 6000) == 0);		// gone long enough: armed again
	CHECK(play(&d, 1050, 4000, 300, 1200) == 1);

	wx_tone_init(&d, RATE);
	CHECK(play(&d, 1000, 4000, 300, 3000) == 0);	// near, not it
	CHECK(play(&d, 1200, 4000, 300, 3000) == 0);	// APRS mark
	CHECK(play(&d, 1750, 4000, 300, 3000) == 0);	// a tone burst
	CHECK(babble(&d, 10000) == 0);
	CHECK(play(&d, 0, 0, 3000, 5000) == 0);	// an open squelch's hiss
	CHECK(play(&d, 1050, 100, 50, 3000) == 0);	// too quiet to be a received tone

	// A short gap in the tone (a fade) is forgiven
	wx_tone_init(&d, RATE);
	int a = play(&d, 1050, 4000, 300, 600);
	a += play(&d, 0, 0, 100, 40);
	a += play(&d, 1050, 4000, 300, 600);
	CHECK(a == 1);
	// Strong noise over the tone (a weak station) still counts
	wx_tone_init(&d, RATE);
	CHECK(play(&d, 1050, 4000, 2500, 2000) == 1);

	printf("# wxAlertTest: %d checks, %s\n", checks, failures ? "FAILED" : "PASSED");
	return failures ? 1 : 0;
}
