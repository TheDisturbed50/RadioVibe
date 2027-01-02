// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Tools > Activity log (CONFIG_ACTIVITY_LOG, docs/spec/radio-features.md 3.13): each signal received and each
// transmission since power-on, with its frequency, length, strength and age. Menu tunes the VFO to the entry's
// frequency. Hold 0 clears the log.
#include "config.h"
#if CONFIG_ACTIVITY_LOG
#include <string.h>
#include "ui_nav.h"
#include "fmt.h"
#include "i18n.h"
#include "radio/actlog.h"

static actlog_t act;
static uint32_t now_ms;

// From the UI task's tick, whatever screen is up. True when the log's screen should be drawn again
bool ui_activity_tick(const radio_view_t *v, uint32_t now)
{
	static uint32_t drawn;
	now_ms = now;
	bool tx = v->state == RS_TX && !v->tx_auto && !v->aprs_tx;
	bool rx = v->state == RS_RX && !v->bcast;
	bool added = actlog_feed(&act, tx || rx, tx, tx ? v->ch.tx_hz : v->ch.rx_hz, v->rssi_dbm, now);
	if (!added && now - drawn < 1000u)
		return false;
	drawn = now;
	return true;
}

static uint16_t activity_count(void)
{
	return act.count;
}

// "RX 12s -87 dBm 3m", shorter where that doesn't fit
static void sb_entry(sbuf_t *b, const actlog_rec_t *r, bool level)
{
	sb_str(b, r->tx ? "TX " : "RX ");
	sb_u32(b, (r->end_ms - r->start_ms + 500u) / 1000u, 1);
	sb_str(b, "s ");
	if (level && !r->tx) {
		sb_i32(b, r->peak_dbm);
		sb_chr(b, ' ');
	}
	sb_age(b, now_ms - r->end_ms);
}

static void activity_item(uint16_t i, ui_item_t *it)
{
	const actlog_rec_t *r = actlog_get(&act, i);
	if (r == NULL)
		return;
	sbuf_t b;
	sb_init(&b, it->label, sizeof it->label);
	sb_freq(&b, r->hz);
	sb_init(&b, it->value, sizeof it->value);
	sb_entry(&b, r, true);
}

static void activity_select(uint16_t i, bool hold)
{
	(void)hold;
	const actlog_rec_t *r = actlog_get(&act, i);
	if (r == NULL)
		return;
	radio_req_vfo_set(r->hz);
	ui_go_home();
}

static bool activity_key(const input_event_t *ev)
{
	if (ev->action != ACT_DIGIT_0 || ev->gesture != GESTURE_LONG)
		return false;
	memset(&act, 0, sizeof act);
	ui_toast(TR(ACTLOG_TOAST_CLEARED, "Log cleared"));
	ui_dirty();
	return true;
}

const ui_scr_def_t ui_activity_screen = {
	.name = "activity", .flags = SF_LIST | SF_FIELD, .prefix = TRN(TITLE_ACTLOG, "Activity log"),
	.hint = TRN(ACTLOG_HINT, "Menu tune  Back"), .empty = TRN(ACTLOG_EMPTY, "Nothing heard yet"),
	.count = activity_count, .item = activity_item, .select = activity_select, .key = activity_key,
};
#endif
