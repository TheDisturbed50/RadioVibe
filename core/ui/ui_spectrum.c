// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Tools > Spectrum (CONFIG_SPECTRUM, docs/spec/radio-features.md 3.12): the signal strength across a span around the
// channel's frequency as bars, with a peak hold and a marker. The knob (or 4 / 6) moves the marker, Up / Down move the
// span, 1 / 3 change the step, 7 / 9 the bar width, 5 puts the marker on the strongest signal, 0 turns the peak hold
// on or off, 8 switches between the bars and the waterfall (radio/waterfall.h), and Menu tunes the VFO to the marker. The sweep runs while the screen is open (radio/spectrum.h): the
// receiver leaves the channel, and Back gives it back.
#include "config.h"
#if CONFIG_SPECTRUM
#include <string.h>
#include "ui_nav.h"
#include "fmt.h"
#include "i18n.h"
#include "radio/waterfall.h"

static const uint32_t steps_hz[] = { 6250u, 8330u, 12500u, 25000u, 50000u, 100000u, 200000u, 500000u };
#define STEPS		(sizeof steps_hz / sizeof steps_hz[0])
#define STEP_DEFAULT	3u	// 25 kHz
static const uint8_t bar_px[] = { 1, 2, 4 };
#define BARS		(sizeof bar_px / sizeof bar_px[0])
#define BAR_DEFAULT	1u	// 2 px
#define TOP_DBM		(-40)	// a full bar
#define FLOOR_DBM	(-130)	// an empty one
#define REDRAW_MS	150u

static uint32_t center_hz;
static uint8_t step_i = STEP_DEFAULT, bar_i = BAR_DEFAULT;
static uint8_t marker;
static bool peak_on = true;
static bool fall_on;		// the waterfall in place of the bars
static waterfall_t fall;
static uint16_t fall_sweep;	// the sweep last added to it
static spectrum_t spec;		// the sweep as last read: too big for the UI task's stack
static uint32_t asked_ms;	// when the sweep was last asked for (ui_spectrum_due starts it again after PTT)
static uint32_t now_ms;

// A step as the menus write one: "6.25 kHz", "12.5 kHz", "25 kHz"
static void sb_step(sbuf_t *b, uint32_t hz)
{
	uint32_t c = (hz + 5u) / 10u;	// hundredths of a kHz
	sb_u32(b, c / 100u, 1);
	if (c % 100u) {
		sb_chr(b, '.');
		sb_chr(b, (char)('0' + c / 10u % 10u));
		if (c % 10u)
			sb_chr(b, (char)('0' + c % 10u));
	}
	sb_str(b, " kHz");
}

static uint8_t bins(void)
{
	unsigned n = (unsigned)gfx_width() / bar_px[bar_i];
	return (uint8_t)(n > SPECTRUM_BINS_MAX ? SPECTRUM_BINS_MAX : n);
}

static void cfg_now(spectrum_cfg_t *c)
{
	c->center_hz = center_hz;
	c->step_hz = steps_hz[step_i];
	c->bins = bins();
}

// A new span or step: the sweep starts over on it, the marker kept on the same frequency where it still fits
static void restart(uint32_t marker_hz)
{
	spectrum_cfg_t c;
	cfg_now(&c);
	uint32_t lo = spectrum_bin_hz(&c, 0);
	int32_t m = marker_hz >= lo ? (int32_t)((marker_hz - lo + c.step_hz / 2u) / c.step_hz) : 0;
	marker = (uint8_t)(m < 0 ? 0 : m >= c.bins ? c.bins - 1 : m);
	ui_svc_spectrum(&c);
	asked_ms = now_ms;
	memset(&spec, 0, sizeof spec);
	waterfall_clear(&fall);
	fall_sweep = 0;
	ui_dirty();
}

static uint32_t marker_hz(void)
{
	spectrum_cfg_t c;
	cfg_now(&c);
	return spectrum_bin_hz(&c, marker);
}

static int bar_h(int dbm, int hmax)
{
	if (dbm <= FLOOR_DBM)
		return 0;
	int h = (dbm - FLOOR_DBM) * hmax / (TOP_DBM - FLOOR_DBM);
	return h > hmax ? hmax : h;
}

static void spectrum_draw(void)
{
	const ui_layout_t *L = &ui_layout;
	const font_t *sm = L->small, *t = L->tiny;
	int w = gfx_width();
	char buf[32];
	sbuf_t b;
	gfx_clear(ui_col.bg);
	int y = ui_draw_top(ui_view(), &ui_st, TR(TITLE_SPECTRUM, "Spectrum"), NULL) + 1;
	ui_svc_spectrum_get(&spec);
	bool have = spec.on && spec.cfg.bins == bins() && spec.cfg.center_hz == center_hz &&
		    spec.cfg.step_hz == steps_hz[step_i];
	// The marker's frequency and its last reading, the step at the right
	sb_init(&b, buf, sizeof buf);
	sb_freq(&b, marker_hz());
	int x = gfx_text(sm, 0, y, buf, ui_col.fg);
	if (have && spec.sweeps > 0u) {
		sb_init(&b, buf, sizeof buf);
		sb_i32(&b, spec.dbm[marker]);
		sb_str(&b, " dBm");
		gfx_text(sm, x + sm->w, y, buf, spec.dbm[marker] > -100 ? ui_col.rx : ui_col.dim);
	}
	sb_init(&b, buf, sizeof buf);
	sb_step(&b, steps_hz[step_i]);
	gfx_text(t, w - gfx_text_width(t, buf), y + sm->h - t->h, buf, ui_col.dim);
	y += sm->h + 1;
	// The bars, the frequencies of the span's ends and middle under them
	int base = L->hint_y - 2 - t->h;
	int hmax = base - y;
	if (hmax < 8) {
		ui_draw_bottom(&ui_st, TR(SPECTRUM_HINT, "Menu tune  Back"));
		return;
	}
	int px = bar_px[bar_i];
	// dB lines every 20 dB, dim, so a level reads against them
	for (int d = TOP_DBM; d > FLOOR_DBM; d -= 20)
		for (int gx = 0; gx < w; gx += 4)
			gfx_fill(gx, base - bar_h(d, hmax), 1, 1, ui_col.line);
	if (fall_on && have && spec.sweeps > 0u) {
		// The newest sweep at the top, a row of pixels (or more, where there is room) a sweep
		int rh = hmax >= WATERFALL_ROWS * 2 ? 2 : 1;
		color_t shade[] = { ui_col.bg, ui_col.dim, ui_col.rx, ui_col.warn, ui_col.fg };
		for (unsigned a = 0; a < fall.count && (int)(a + 1u) * rh <= hmax; a++)
			for (unsigned i = 0; i < spec.cfg.bins; i++) {
				uint8_t l = waterfall_at(&fall, a, i);
				if (l > 0u && l < 5u)
					gfx_fill((int)i * px, y + (int)a * rh, px, rh, shade[l]);
			}
	} else if (have && spec.sweeps > 0u) {
		for (unsigned i = 0; i < spec.cfg.bins; i++) {
			int bh = bar_h(spec.dbm[i], hmax);
			int bx = (int)i * px, bw = px > 2 ? px - 1 : px;
			if (bh > 0)
				gfx_fill(bx, base - bh, bw, bh, spec.dbm[i] > -100 ? ui_col.rx : ui_col.dim);
			if (peak_on) {
				int ph = bar_h(spec.peak[i], hmax);
				if (ph > bh)
					gfx_fill(bx, base - ph, bw, 1, ui_col.warn);
			}
		}
	} else {
		const char *wait = TR(SPECTRUM_BODY_SWEEPING, "Sweeping...");
		gfx_text(sm, (w - gfx_text_width(sm, wait)) / 2, y + hmax / 2 - sm->h / 2, wait, ui_col.dim);
	}
	// The marker: a dotted line the full height
	int mx = marker * px + (px - 1) / 2;
	for (int my = y; my < base; my += 2)
		gfx_fill(mx, my, 1, 1, ui_col.fg);
	gfx_hline(0, base, w, ui_col.line);
	spectrum_cfg_t c;
	cfg_now(&c);
	uint32_t ends[3] = { spectrum_bin_hz(&c, 0), center_hz, spectrum_bin_hz(&c, c.bins - 1u) };
	for (unsigned k = 0; k < 3; k++) {
		sb_init(&b, buf, sizeof buf);
		sb_freq(&b, ends[k]);
		int tw = gfx_text_width(t, buf);
		int tx = k == 0 ? 0 : k == 1 ? (w - tw) / 2 : w - tw;
		gfx_text(t, tx, base + 1, buf, ui_col.dim);
	}
	ui_draw_bottom(&ui_st, TR(SPECTRUM_HINT, "Menu tune  Back"));
	ui_draw_banner(&ui_st);
}

static void move_marker(int dir)
{
	int m = marker + dir;
	int n = bins();
	marker = (uint8_t)(m < 0 ? 0 : m >= n ? n - 1 : m);
	ui_dirty();
}

static bool spectrum_key(const input_event_t *ev)
{
	if (ev->action == ACT_ENC_STEP) {
		move_marker(ev->value > 0 ? 1 : ev->value < 0 ? -1 : 0);
		return true;
	}
	if (ev->gesture != GESTURE_PRESS && ev->gesture != GESTURE_REPEAT)
		return false;
	uint32_t span = steps_hz[step_i] * bins();
	switch (ev->action) {
	case ACT_NAV_LEFT:
	case ACT_DIGIT_4: move_marker(-1); return true;
	case ACT_NAV_RIGHT:
	case ACT_DIGIT_6: move_marker(1); return true;
	case ACT_NAV_UP:
	case ACT_NAV_DOWN: {	// the span a quarter up or down, the marker on the same frequency
		uint32_t m = marker_hz();
		uint32_t q = span / 4u;
		center_hz = ev->action == ACT_NAV_UP ? center_hz + q : center_hz > q ? center_hz - q : center_hz;
		restart(m);
		return true;
	}
	default:
		break;
	}
	if (ev->gesture != GESTURE_PRESS)
		return false;
	uint32_t m = marker_hz();
	switch (ev->action) {
	case ACT_DIGIT_1:
	case ACT_DIGIT_3:
		if (ev->action == ACT_DIGIT_1 ? step_i == 0u : step_i + 1u >= STEPS)
			return true;
		step_i = (uint8_t)(ev->action == ACT_DIGIT_1 ? step_i - 1u : step_i + 1u);
		center_hz = m;	// zoom around the marker
		restart(m);
		{
			static char toast[24];	// shown after the key's handling: kept past this call
			sbuf_t tb;
			sb_init(&tb, toast, sizeof toast);
			sb_str(&tb, TR(SPECTRUM_TOAST_STEP, "Step "));
			sb_step(&tb, steps_hz[step_i]);
			ui_toast(toast);
		}
		return true;
	case ACT_DIGIT_7:
	case ACT_DIGIT_9:
		if (ev->action == ACT_DIGIT_7 ? bar_i == 0u : bar_i + 1u >= BARS)
			return true;
		bar_i = (uint8_t)(ev->action == ACT_DIGIT_7 ? bar_i - 1u : bar_i + 1u);
		restart(m);
		return true;
	case ACT_DIGIT_5:
		if (spec.on && spec.sweeps > 0u) {
			marker = (uint8_t)spectrum_strongest(&spec);
			ui_dirty();
		}
		return true;
	case ACT_DIGIT_8:
		fall_on = !fall_on;
		ui_toast(fall_on ? TR(SPECTRUM_TOAST_WATERFALL, "Waterfall") : TR(SPECTRUM_TOAST_BARS, "Bars"));
		return true;
	case ACT_DIGIT_0:
		peak_on = !peak_on;
		ui_toast(peak_on ? TR(SPECTRUM_TOAST_PEAK_ON, "Peak hold on") : TR(SPECTRUM_TOAST_PEAK_OFF, "Peak hold off"));
		return true;
	case ACT_SELECT:	// tune the VFO to the marker and listen there
		ui_svc_spectrum_off();
		radio_req_vfo_set(m);
		ui_go_home();
		return true;
	default:
		return false;
	}
}

static void spectrum_enter(void)
{
	const radio_view_t *v = ui_view();
	fall_on = false;
	center_hz = v->ch.rx_hz;
	step_i = STEP_DEFAULT;
	restart(center_hz);
}

static void spectrum_leave(void)
{
	ui_svc_spectrum_off();
}

// The screen drawn again while the sweep runs (ui_app.c). PTT ends the sweep in the radio core: once the
// transmission is over, the sweep starts again where it was
bool ui_spectrum_due(uint32_t now)
{
	static uint32_t drawn;
	now_ms = now;
	if (now - drawn < REDRAW_MS)
		return false;
	drawn = now;
	if (!ui_svc_spectrum_get(&spec)) {
		if (ui_view()->state != RS_TX && now - asked_ms >= 1000u)
			restart(marker_hz());
	} else if (spec.sweeps != fall_sweep && spec.cfg.bins == bins()) {
		fall_sweep = spec.sweeps;
		waterfall_push(&fall, spec.dbm, spec.cfg.bins);
	}
	return true;
}

const ui_scr_def_t ui_spectrum_screen = {
	.name = "spectrum", .flags = SF_FIELD, .key = spectrum_key, .draw = spectrum_draw, .enter = spectrum_enter,
	.leave = spectrum_leave,
};
#endif
