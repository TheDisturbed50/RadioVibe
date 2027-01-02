// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Settings > Power saving > Battery log (CONFIG_BATT_LOG, docs/spec/battery-log.md): the battery's percent over the
// samples the log kept (one every 15 minutes), the drain rate over the latest run off the charger, and the time that
// leaves. Hold 0 clears the log.
#include "config.h"
#if CONFIG_BATT_LOG
#include <string.h>
#include "ui_nav.h"
#include "fmt.h"
#include "i18n.h"

#define COL_PX		2	// a sample's column
#define SHOW_MAX	96	// the most samples drawn and read for the rate (a day)

static battlog_rec_t recs[SHOW_MAX];	// the newest samples, oldest first: too big for the UI task's stack
static unsigned shown;

static void load(void)
{
	uint16_t n = ui_svc_battlog_count();
	unsigned k = n > SHOW_MAX ? SHOW_MAX : n;
	shown = 0;
	for (unsigned i = 0; i < k; i++)
		if (ui_svc_battlog_get((uint16_t)(n - k + i), &recs[shown]))
			shown++;
}

// "8.05 V"
static void sb_volts(sbuf_t *b, uint16_t mv)
{
	sb_u32(b, mv / 1000u, 1);
	sb_chr(b, '.');
	sb_u32(b, mv % 1000u / 10u, 2);
	sb_str(b, " V");
}

// "1.5" from tenths
static void sb_tenths(sbuf_t *b, int32_t t)
{
	if (t < 0) {
		sb_chr(b, '-');
		t = -t;
	}
	sb_u32(b, (uint32_t)t / 10u, 1);
	sb_chr(b, '.');
	sb_chr(b, (char)('0' + (uint32_t)t % 10u));
}

static void battlog_draw(void)
{
	const ui_layout_t *L = &ui_layout;
	const font_t *sm = L->small, *t = L->tiny;
	int w = gfx_width();
	char buf[40];
	sbuf_t b;
	const char *title = TR(TITLE_BATTERY_LOG, "Battery log");
	const char *hint = TR(BATTLOG_HINT, "Hold 0 clear  Back");
	if (shown == 0u) {
		uint16_t first = 0;
		ui_draw_text_page_titled(ui_view(), &ui_st, title, TR(BATTLOG_BODY_EMPTY,
			"No samples yet. The first is taken a minute after power-on, then one every 15 minutes."), &first, false);
		return;
	}
	gfx_clear(ui_col.bg);
	int y = ui_draw_top(ui_view(), &ui_st, title, NULL) + 1;
	// The newest sample, and the rate over the latest run off the charger
	const battlog_rec_t *last = &recs[shown - 1u];
	sb_init(&b, buf, sizeof buf);
	if (last->pct <= 100u) {
		sb_u32(&b, last->pct, 1);
		sb_str(&b, "%  ");
	}
	sb_volts(&b, last->mv);
	gfx_text(sm, 0, y, buf, ui_col.fg);
	int32_t rate;
	uint32_t mins;
	bool have = battlog_rate(recs, shown, &rate, &mins);
	sb_init(&b, buf, sizeof buf);
	if (have) {
		sb_tenths(&b, -rate);
		sb_str(&b, TR(BATTLOG_UNIT_PER_H, "%/h"));
		gfx_text(sm, w - gfx_text_width(sm, buf), y, buf, rate > 0 ? ui_col.warn : ui_col.rx);
	}
	y += sm->h + 1;
	sb_init(&b, buf, sizeof buf);
	if (last->flags & BATTLOG_F_FULL)
		sb_str(&b, TR(BATTLOG_BODY_FULL, "On the charger, full"));
	else if (last->flags & BATTLOG_F_CHARGING)
		sb_str(&b, TR(BATTLOG_BODY_CHARGING, "On the charger, charging"));
	else if (have && rate > 0 && last->pct <= 100u) {
		uint32_t h10 = (uint32_t)last->pct * 100u / (uint32_t)rate;	// tenths of an hour left
		sb_str(&b, TR(BATTLOG_BODY_ABOUT, "About "));
		if (h10 < 100u) {
			sb_tenths(&b, (int32_t)h10);
		} else {
			sb_u32(&b, (h10 + 5u) / 10u, 1);
		}
		sb_str(&b, TR(BATTLOG_BODY_H_LEFT, " h left"));
	} else if (!have)
		sb_str(&b, TR(BATTLOG_BODY_NEED_MORE, "Rate after 30 min off the charger"));
	gfx_text(t, 0, y, buf, ui_col.dim);
	y += t->h + 2;
	// The graph: a column a sample, newest at the right; dim lines at 25, 50 and 75 %, a dotted line where the radio
	// was switched on
	int base = L->hint_y - 2 - t->h;
	int hmax = base - y;
	if (hmax >= 8) {
		for (int q = 1; q < 4; q++)
			for (int gx = 0; gx < w; gx += 4)
				gfx_fill(gx, base - hmax * q / 4, 1, 1, ui_col.line);
		unsigned cols = (unsigned)w / COL_PX;
		unsigned from = shown > cols ? shown - cols : 0u;
		int x0 = w - (int)(shown - from) * COL_PX;
		for (unsigned i = from; i < shown; i++) {
			const battlog_rec_t *r = &recs[i];
			int x = x0 + (int)(i - from) * COL_PX;
			bool boot = (r->flags & BATTLOG_F_BOOT) && i > from;
			if (r->pct > 100u)
				continue;
			int h = (int)r->pct * hmax / 100;
			color_t c = r->flags & (BATTLOG_F_CHARGING | BATTLOG_F_FULL) ? ui_col.rx
				      : r->pct <= 20u ? ui_col.tx : ui_col.fg;
			if (h > 0)
				gfx_fill(x, base - h, COL_PX, h < 2 ? h : 2, c);	// the line
			if (h > 2)
				gfx_fill(x, base - h + 2, COL_PX, h - 2, ui_col.line);	// and the area under it
			if (boot)
				for (int my = y; my < base; my += 2)
					gfx_fill(x, my, 1, 1, ui_col.warn);
		}
		gfx_hline(0, base, w, ui_col.line);
		// The span drawn, under it
		unsigned n = shown - from;
		sb_init(&b, buf, sizeof buf);
		if (n > 1u) {
			sb_str(&b, "-");
			sb_u32(&b, (n - 1u) * 15u / 60u, 1);
			sb_str(&b, " h");
		}
		gfx_text(t, w - (int)n * COL_PX < 0 ? 0 : w - (int)n * COL_PX, base + 1, buf, ui_col.dim);
		const char *now = TR(BATTLOG_LABEL_NOW, "now");
		gfx_text(t, w - gfx_text_width(t, now), base + 1, now, ui_col.dim);
	}
	ui_draw_bottom(&ui_st, hint);
	ui_draw_banner(&ui_st);
}

static bool battlog_key(const input_event_t *ev)
{
	if (ev->action != ACT_DIGIT_0)
		return false;
	if (ev->gesture == GESTURE_PRESS) {
		ui_toast(TR(BATTLOG_TOAST_HOLD, "Hold 0 to clear the log"));
	} else if (ev->gesture == GESTURE_LONG) {
		ui_svc_battlog_clear();
		load();
		ui_toast(TR(BATTLOG_TOAST_CLEARED, "Battery log cleared"));
		ui_dirty();
	}
	return true;
}

static void battlog_enter(void)
{
	load();
}

const ui_scr_def_t ui_battlog_screen = {
	.name = "battlog", .key = battlog_key, .draw = battlog_draw, .enter = battlog_enter,
};
#endif
