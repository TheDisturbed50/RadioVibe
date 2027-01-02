// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Tools > P25 Monitor (CONFIG_P25_MONITOR, docs/spec/p25-monitor.md): P25 heard on the channel's frequency while the
// screen is open. On a trunked system's control channel its clear calls are followed. The screen shows what is received
// now, the call's talk group and radio ID, the system, and how well it decodes. Menu holds the talk group heard (only
// its calls are followed) and lets it go. PTT does nothing here; Back gives the receiver back to the channel.
#include "config.h"
#if CONFIG_P25_MONITOR
#include "ui_nav.h"
#include "fmt.h"
#include "i18n.h"

#define REDRAW_MS	250u
#define START_MS	1000u	// not running this long after the ask: the radio refused

static p25_mon_view_t mon;
static uint32_t asked_ms, now_ms;

static void p25mon_draw(void)
{
	const ui_layout_t *L = &ui_layout;
	const font_t *sm = L->small, *t = L->tiny;
	int w = gfx_width();
	char buf[40];
	sbuf_t b;

	gfx_clear(ui_col.bg);
	int y = ui_draw_top(ui_view(), &ui_st, TR(TITLE_P25_MONITOR, "P25 Monitor"), NULL) + 2;
	bool run = ui_svc_p25_monitor_get(&mon);
	// The frequency received now, its strength at the right
	sb_init(&b, buf, sizeof buf);
	sb_freq(&b, run ? mon.hz : ui_view()->ch.rx_hz);
	gfx_text(sm, 0, y, buf, ui_col.fg);
	if (run) {
		sb_init(&b, buf, sizeof buf);
		sb_i32(&b, mon.rssi_dbm);
		sb_str(&b, " dBm");
		gfx_text(t, w - gfx_text_width(t, buf), y + sm->h - t->h, buf, ui_col.dim);
	}
	y += sm->h + 3;
	// What is on the air
	const char *s;
	color_t c = ui_col.dim;
	if (!run) {
		s = now_ms - asked_ms < START_MS ? TR(P25MON_BODY_STARTING, "Starting...") :
			TR(P25MON_BODY_REFUSED, "Receiver in use");
	} else if (mon.state == P25_MON_VOICE) {
		s = mon.emergency ? TR(P25MON_STATE_EMERGENCY, "Emergency call") : TR(P25MON_STATE_VOICE, "Receiving voice");
		c = mon.emergency ? ui_col.warn : ui_col.rx;
	} else if (mon.state == P25_MON_REPLAY) {
		s = TR(P25MON_STATE_REPLAY, "Playing the call");
		c = ui_col.rx;
	} else if (mon.state == P25_MON_ENCRYPTED) {
		s = TR(P25MON_STATE_ENCRYPTED, "Encrypted call");
		c = ui_col.warn;
	} else if (mon.state == P25_MON_CONTROL) {
		s = TR(P25MON_STATE_CONTROL, "Control channel");
		c = ui_col.fg;
	} else if (mon.state == P25_MON_WAIT) {
		s = TR(P25MON_STATE_WAIT, "Voice channel");
		c = ui_col.fg;
	} else {
		s = TR(P25MON_STATE_NO_SIGNAL, "No P25 signal");
	}
	gfx_text(sm, 0, y, s, c);
	if (mon.held) {
		s = TR(P25MON_BODY_HOLD, "HOLD");
		gfx_text(t, w - gfx_text_width(t, s), y + sm->h - t->h, s, ui_col.warn);
	}
	y += sm->h + 1;
	// The call now, or the last one
	if (run && mon.have_call && mon.tg != 0) {
		bool live = mon.state == P25_MON_VOICE || mon.state == P25_MON_REPLAY;
		sb_init(&b, buf, sizeof buf);
		sb_str(&b, "TG ");
		sb_u32(&b, mon.tg, 1);
		if (mon.call_enc && !live) {
			sb_chr(&b, ' ');
			sb_str(&b, TR(P25MON_VALUE_ENCRYPTED, "encrypted"));
		} else if (mon.src != 0) {
			sb_str(&b, TR(P25MON_BODY_FROM, " from "));
			sb_u32(&b, mon.src, 1);
		}
		gfx_text(sm, 0, y, buf, live ? ui_col.fg : ui_col.dim);
	}
	y += sm->h + 2;
	gfx_hline(0, y, w, ui_col.line);
	y += 3;
	// The system, small
	if (run && mon.nac != 0xFFFFu) {
		sb_init(&b, buf, sizeof buf);
		sb_str(&b, "NAC ");
		sb_hex(&b, mon.nac, 3);
		if (mon.sysid != 0xFFFFu) {
			sb_str(&b, "  SYS ");
			sb_hex(&b, mon.sysid, 3);
		}
		if (mon.site != 0xFFu) {
			sb_str(&b, TR(P25MON_BODY_SITE, "  Site "));
			sb_u32(&b, mon.rfss, 1);
			sb_chr(&b, '-');
			sb_u32(&b, mon.site, 1);
		}
		gfx_text(t, 0, y, buf, ui_col.fg);
		y += t->h + 2;
		sb_init(&b, buf, sizeof buf);
		sb_str(&b, TR(P25MON_BODY_DECODE, "Decode "));
		sb_u32(&b, mon.quality, 1);
		sb_str(&b, TR(P25MON_BODY_CALLS, "%  Calls "));
		sb_u32(&b, mon.calls, 1);
		if (mon.skipped != 0) {
			sb_str(&b, TR(P25MON_BODY_SKIPPED, "  Skipped "));
			sb_u32(&b, mon.skipped, 1);
		}
		gfx_text(t, 0, y, buf, ui_col.dim);
	}
	y += t->h + 2;
	// The receiver's own numbers, for reports while this is experimental: the level chosen (keys 1-3), the decisions'
	// error and the signal against the taps' (x 100), the input's noise, the processor's load, times samples were dropped
	if (run && y + t->h < L->hint_y) {
		sb_init(&b, buf, sizeof buf);
		sb_chr(&b, 'L');
		sb_u32(&b, mon.level + 1u, 1);
		sb_str(&b, " E");
		sb_u32(&b, mon.err_q8 * 100u / 256u, 1);
		sb_str(&b, " G");
		sb_u32(&b, mon.gain_q8 * 100u / 256u, 1);
		sb_str(&b, " N");
		sb_u32(&b, mon.noise, 1);
		sb_str(&b, " C");
		sb_u32(&b, mon.load, 1);
		sb_str(&b, " D");
		sb_u32(&b, mon.lost, 1);
		sb_str(&b, " T");
		sb_u32(&b, mon.tone, 1);
		if (mon.loud != 0) {
			sb_str(&b, " V");
			sb_u32(&b, mon.loud, 1);
		}
		gfx_text(t, 0, y, buf, mon.load > 70 ? ui_col.warn : ui_col.dim);
		y += t->h + 2;
	}
	if (run && mon.can_after && y + t->h < L->hint_y) {	// the keys for voice played after its call, and what is stored
		sb_init(&b, buf, sizeof buf);
		sb_str(&b, mon.host ? TR(P25MON_BODY_HOST, "Voice to the computer") : mon.after ? TR(P25MON_BODY_AFTER, "0 After call") : TR(P25MON_BODY_LIVE, "0 Live"));
		if (mon.after && !mon.host) {
			sb_str(&b, TR(P25MON_BODY_REPLAY, "  5 Replay "));
			sb_u32(&b, mon.stored_s, 1);
			sb_str(&b, " s");
		}
		gfx_text(t, 0, y, buf, ui_col.dim);
	}
	ui_draw_bottom(&ui_st, mon.held ? TR(P25MON_HINT_RELEASE, "Menu release  Back") : TR(P25MON_HINT, "Menu hold TG  Back"));
	ui_draw_banner(&ui_st);
}

static bool p25mon_key(const input_event_t *ev)
{
	if (ev->gesture != GESTURE_PRESS)
		return false;
	if (ev->action >= ACT_DIGIT_1 && ev->action <= ACT_DIGIT_3) {	// the signal level, for tests (the L in the last row)
		ui_svc_p25_monitor((uint8_t)(3 + ev->action - ACT_DIGIT_1));
		return true;
	}
	if (ev->action == ACT_DIGIT_4 || (ev->action == ACT_DIGIT_6 && mon.loud != 0)) {
		// The voice's tone and loudness (the T and V in the numbers' row): the next step
		bool tone = ev->action == ACT_DIGIT_4;
		static char buf[32];	// the toast keeps the pointer
		sbuf_t b;

		sb_init(&b, buf, sizeof buf);
		sb_str(&b, tone ? TR(P25MON_TOAST_TONE, "Voice tone ") : TR(P25MON_TOAST_LOUD, "Voice loudness "));
		sb_u32(&b, tone ? (mon.tone + 1u) % 4u : mon.loud % 3u + 1u, 1);
		ui_toast(buf);
		ui_svc_p25_monitor(tone ? 8 : 9);
		return true;
	}
	if (mon.can_after && (ev->action == ACT_DIGIT_0 || ev->action == ACT_DIGIT_5)) {
		if (ev->action == ACT_DIGIT_0)
			ui_toast(mon.after ? TR(P25MON_TOAST_LIVE, "Voice live") : TR(P25MON_TOAST_AFTER, "Voice after calls"));
		ui_svc_p25_monitor(ev->action == ACT_DIGIT_0 ? 6 : 7);
		return true;
	}
	if (ev->action != ACT_SELECT)
		return false;
	if (!mon.trunked)
		ui_toast(TR(P25MON_TOAST_NOT_TRUNKED, "Trunked systems only"));
	else if (!mon.held && mon.tg == 0)
		ui_toast(TR(P25MON_TOAST_NO_CALL, "No call heard yet"));
	else
		ui_svc_p25_monitor(2);
	return true;
}

static void p25mon_enter(void)
{
	mon = (p25_mon_view_t){ 0 };
	asked_ms = now_ms;
	ui_svc_p25_monitor(1);
}

static void p25mon_leave(void)
{
	ui_svc_p25_monitor(0);
}

bool ui_p25mon_wakes(void)	// not for a control channel or an encrypted call, which are nothing to hear
{
	return ui_svc_p25_monitor_get(&mon) && (mon.state == P25_MON_VOICE || mon.state == P25_MON_REPLAY);
}

bool ui_p25mon_due(uint32_t now)
{
	static uint32_t drawn;
	now_ms = now;
	if (now - drawn < REDRAW_MS)
		return false;
	drawn = now;
	return true;
}

const ui_scr_def_t ui_p25mon_screen = {
	.name = "p25mon", .flags = SF_FIELD, .key = p25mon_key, .draw = p25mon_draw, .enter = p25mon_enter,
	.leave = p25mon_leave,
};
#endif
