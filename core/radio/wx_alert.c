// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The weather alert tone (wx_alert.h)
#include "config.h"
#if CONFIG_WX_ALERT
#include <math.h>
#include <string.h>
#include "board.h"
#include "hal_time.h"
#include "radio/wx_alert.h"
#include "radio/rxaudio.h"

// A block holds the tone when the 1050 Hz bin has most of its energy: a pure tone gives 1, speech and music well under
// a third. The level floor keeps a quiet hiss out
#define TONE_SHARE	0.6f
#define LEVEL_MIN	200.0f	// mean absolute sample, about: the tone reaches thousands on the radio's receive path

bool wx_tone_block(float tone, float energy, uint16_t n)
{
	if (n == 0u || energy <= 0.0f)
		return false;
	// A sine of amplitude A: energy n A^2 / 2, Goertzel power n^2 A^2 / 4, so tone / (energy n / 2) is its share
	float share = tone / (energy * (float)n * 0.5f);
	float level2 = energy / (float)n;	// A^2 / 2
	return share >= TONE_SHARE && level2 >= LEVEL_MIN * LEVEL_MIN;
}

void wx_tone_init(wx_tone_t *d, uint32_t rate)
{
	memset(d, 0, sizeof *d);
	d->rate = rate != 0u ? rate : 8000u;
	d->block = (uint16_t)(d->rate * WX_ALERT_BLOCK_MS / 1000u);
	d->coeff = 2.0f * cosf(2.0f * 3.14159265f * (float)WX_ALERT_HZ / (float)d->rate);
	d->off_ms = WX_ALERT_REARM_MS;	// armed
}

bool wx_tone_feed(wx_tone_t *d, const int16_t *pcm, uint16_t n)
{
	bool alert = false;
	for (uint16_t i = 0; i < n; i++) {
		float x = (float)pcm[i];
		float s0 = x + d->coeff * d->s1 - d->s2;
		d->s2 = d->s1;
		d->s1 = s0;
		d->energy += x * x;
		if (++d->n < d->block)
			continue;
		float power = d->s1 * d->s1 + d->s2 * d->s2 - d->coeff * d->s1 * d->s2;
		bool tone = wx_tone_block(power, d->energy, d->n);
		d->s1 = d->s2 = d->energy = 0.0f;
		d->n = 0;
		if (tone) {
			d->on_ms += WX_ALERT_BLOCK_MS + (d->gap_ms <= WX_ALERT_GAP_MS ? d->gap_ms : 0u);	// a fade counts
			d->gap_ms = 0;
			d->off_ms = 0;
		} else {
			d->gap_ms += WX_ALERT_BLOCK_MS;
			if (d->gap_ms > WX_ALERT_GAP_MS) {
				d->on_ms = 0;
				d->off_ms += WX_ALERT_BLOCK_MS;
				if (d->off_ms >= WX_ALERT_REARM_MS)
					d->fired = false;
			}
		}
		if (!d->fired && d->on_ms >= WX_ALERT_ON_MS) {
			d->fired = true;
			alert = true;
		}
	}
	return alert;
}

static wx_tone_t det;
static bool running;
static uint32_t stopped_ms;	// when the path was last let go

void wx_alert_release(void)
{
	if (running && board.afsk != NULL && board.afsk->rx_stop != NULL)
		board.afsk->rx_stop();
	if (running)
		stopped_ms = hal_millis();
	running = false;
}

bool wx_alert_reading(void)
{
	return running;
}

bool wx_alert_poll(bool listening, uint32_t now_ms)
{
	const hal_afsk_t *h = board.afsk;
	if (h == NULL || h->rx_start == NULL || h->rx_read == NULL)
		return false;
	if (!listening) {
		wx_alert_release();
		return false;
	}
	if (!running) {
		// The same alert's tone across a squelch flutter counts once; after WX_ALERT_REARM_MS closed, a new one counts
		bool fired = det.fired && now_ms - stopped_ms < WX_ALERT_REARM_MS;
		wx_tone_init(&det, h->rx_rate_hz);
		det.fired = fired;
		running = h->rx_start();
		if (!running)
			return false;
	}
	bool alert = false;
	int16_t buf[64];
	uint16_t k;
	uint32_t budget = det.rate / 4u;	// at most a quarter second a poll, as APRS receive
	while (budget != 0u && (k = h->rx_read(buf, (uint16_t)(budget < 64u ? budget : 64u))) != 0u) {
		alert = wx_tone_feed(&det, buf, k) || alert;
#if CONFIG_RX_AUDIO
		rxaudio_tap(buf, k);	// the host's receive audio hears what the monitor hears
#endif
		budget = k < budget ? budget - k : 0u;
	}
	return alert;
}
#endif
