// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Tools > Fox hunt (CONFIG_FOXHUNT, docs/spec/radio-features.md 3.14): direction finding on the current frequency.
// The signal now in large figures, the strongest so far, and the last 32 seconds as a graph. 1 / 3 set the receive
// attenuator where the board has one (a strong signal close by otherwise reads the same in every direction), 0 starts
// the peak and the graph over. Leaving the screen puts the receiver's gain back.
#include "config.h"
#if CONFIG_FOXHUNT
#include <string.h>
#include "ui_nav.h"
#include "fmt.h"
#include "i18n.h"

#define SAMPLE_MS	200u
#define SAMPLES		160
#define TOP_DBM		(-40)
#define FLOOR_DBM	(-130)
#define ATTEN_STEPS	3u	// hal_radio_t rx_atten: off, about 20 dB, about 40 dB

static int16_t hist[SAMPLES];
static uint16_t n_samples, head;	// head: the next one written
static int16_t peak;
static uint8_t atten;
static uint32_t sampled_ms;

static void restart(void)
{
	n_samples = head = 0;
	peak = FLOOR_DBM;
	ui_dirty();
}

// From the UI task's tick while the screen is up: true when a sample was taken
bool ui_foxhunt_due(uint32_t now)
{
	if (now - sampled_ms < SAMPLE_MS || ui_view()->state == RS_TX)
		return false;
	sampled_ms = now;
	int16_t dbm = ui_view()->rssi_dbm;
	hist[head] = dbm;
	head = (uint16_t)((head + 1u) % SAMPLES);
	if (n_samples < SAMPLES)
		n_samples++;
	if (dbm > peak)
		peak = dbm;
	return true;
}

static int level_px(int dbm, int max)
{
	if (dbm <= FLOOR_DBM)
		return 0;
	int h = (dbm - FLOOR_DBM) * max / (TOP_DBM - FLOOR_DBM);
	return h > max ? max : h;
}

static void foxhunt_draw(void)
{
	const ui_layout_t *L = &ui_layout;
	const font_t *big = L->large, *sm = L->small, *t = L->tiny;
	int w = gfx_width();
	char buf[32];
	sbuf_t b;
	gfx_clear(ui_col.bg);
	int y = ui_draw_top(ui_view(), &ui_st, TR(TITLE_FOXHUNT, "Fox hunt"), NULL) + 1;
	sb_init(&b, buf, sizeof buf);
	sb_freq(&b, ui_view()->ch.rx_hz);
	gfx_text(sm, 0, y, buf, ui_col.dim);
	if (ui_svc_features() & UI_FEAT_ATTEN) {
		sb_init(&b, buf, sizeof buf);
		sb_str(&b, TR(FOXHUNT_ATTEN, "Att "));
		sb_u32(&b, atten * 20u, 1);
		sb_str(&b, " dB");
		gfx_text(sm, w - gfx_text_width(sm, buf), y, buf, atten ? ui_col.warn : ui_col.dim);
	}
	y += sm->h + 1;
	int16_t now = n_samples ? hist[(head + SAMPLES - 1u) % SAMPLES] : FLOOR_DBM;
	sb_init(&b, buf, sizeof buf);
	sb_i32(&b, now);
	gfx_text(big, 0, y, buf, ui_col.rx);
	sb_init(&b, buf, sizeof buf);
	sb_str(&b, TR(FOXHUNT_PEAK, "Peak "));
	sb_i32(&b, peak);
	gfx_text(sm, w - gfx_text_width(sm, buf), y + big->h - sm->h, buf, ui_col.warn);
	y += big->h + 1;
	// A bar for the signal now, the peak marked on it
	gfx_fill(0, y, level_px(now, w), 5, ui_col.rx);
	gfx_fill(level_px(peak, w - 2), y - 1, 2, 7, ui_col.warn);
	y += 8;
	// The history, newest at the right
	int base = L->hint_y - 2;
	int hmax = base - y;
	int cols = w < SAMPLES ? w : SAMPLES;
	for (int i = 0; i < cols && i < n_samples && hmax > 0; i++) {
		int h = level_px(hist[(head + SAMPLES - 1u - (unsigned)i) % SAMPLES], hmax);
		if (h > 0)
			gfx_fill(cols - 1 - i, base - h, 1, h, ui_col.fg);
	}
	gfx_hline(0, base, w, ui_col.line);
	(void)t;
	ui_draw_bottom(&ui_st, (ui_svc_features() & UI_FEAT_ATTEN) ?
		TR(FOXHUNT_HINT, "1/3 att  0 reset") : TR(FOXHUNT_HINT_NO_ATT, "0 reset  Back"));
	ui_draw_banner(&ui_st);
}

static bool foxhunt_key(const input_event_t *ev)
{
	if (ev->gesture != GESTURE_PRESS)
		return false;
	switch (ev->action) {
	case ACT_DIGIT_0:
		restart();
		return true;
	case ACT_DIGIT_1:
	case ACT_DIGIT_3: {
		if (!(ui_svc_features() & UI_FEAT_ATTEN))
			return true;
		int a = (int)atten + (ev->action == ACT_DIGIT_3 ? 1 : -1);
		if (a < 0 || a >= (int)ATTEN_STEPS)
			return true;
		atten = (uint8_t)a;
		ui_svc_rx_atten(atten);
		restart();	// readings across steps don't compare
		return true;
	}
	default:
		return false;
	}
}

static void foxhunt_enter(void)
{
	atten = 0;
	sampled_ms = 0;
	restart();
}

static void foxhunt_leave(void)
{
	if (atten != 0u)
		ui_svc_rx_atten(0);
	atten = 0;
}

const ui_scr_def_t ui_foxhunt_screen = {
	.name = "foxhunt", .flags = SF_FIELD, .key = foxhunt_key, .draw = foxhunt_draw, .enter = foxhunt_enter,
	.leave = foxhunt_leave,
};
#endif
