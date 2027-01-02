// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Tools > FM Radio (CONFIG_BCAST_FM, docs/spec/airband-and-broadcast.md 5): the broadcast receiver on its own page. It
// plays on its own frequency while the channel receiver stays on the selected channel, whose calls take the speaker
// (the radio core's outputs()); PTT transmits on the channel. Leaving the page stops it.
//
// Keys: Up / Down (and the knob) step the frequency, 4 / 6 seek down / up, 1 / 3 the previous / next preset, 5 saves
// the frequency as a preset, 7 scans the presets and 9 the band, 8 finds the stations and saves each new one as a
// preset (any key stops a scan where it is), Menu the options. The backlight stays on while a scan or seek runs.
// The presets are the codeplug's (CODEPLUG_KEY_FM_PRESETS: the Codeplug Editor's too). SCR_FMR_MENU: the options;
// SCR_FMR_PRESETS: the presets, OK tunes, # deletes
#include "config.h"
#if CONFIG_BCAST_FM
#include <string.h>
#include "ui_nav.h"
#include "fmt.h"
#include "i18n.h"
#include "radio/radio_bcast.h"

#define SCAN_SETTLE_MS	700u	// after a preset's tune: the receiver's station flag and level settle
#define SCAN_DWELL_MS	5000u	// a station a scan finds plays this long (the RDS name comes in meanwhile)
#define SCAN_RSSI	40u	// a preset scan also stops on this level (about dBuV) when the receiver's flag is off
#define STORE_NAME_MS	2500u	// Find stations: how long it waits on a station for its RDS name before saving it
#define REDRAW_MS	250u

enum { SCAN_NONE, SCAN_PRESETS, SCAN_BAND, SCAN_STORE };
enum { PH_WAIT, PH_DWELL };	// a scan's phase: waiting for the tune or seek, or playing a station

static ui_fm_preset_t presets[UI_FM_PRESETS];	// the codeplug's, read on entry
static uint8_t npresets;
static uint8_t scan, phase;
static uint8_t scan_i;		// the preset a preset scan is on
static uint8_t scan_misses;	// presets in a row with nothing heard (a round of them ends the scan)
static uint32_t phase_ms;	// when the phase began
static uint32_t asked_serial;	// view.fmr_serial before the last tune or seek asked for
static bool waiting;		// a tune or seek asked for: the view still shows the one before
static uint32_t now_ms;
static uint8_t store_new;	// Find stations: presets it added (saved to the codeplug when it ends)
static uint32_t store_last;	// ... the station before (a seek that comes round below it has done the band)

// The VFO's broadcast step setting, for Up / Down here too
static uint8_t step_setting(void)
{
	return ui_svc_setting_get(UI_SET_BCAST_STEP) == 100 ? RADIO_BCAST_STEP_100 : RADIO_BCAST_STEP_200_ODD;
}

static uint32_t khz_now(void)
{
	return ui_view()->fmr_khz;
}

// The preset on the frequency now, -1 none
static int preset_here(void)
{
	uint32_t k = khz_now();
	for (uint8_t i = 0; i < npresets; i++)
		if (presets[i].khz == k)
			return i;
	return -1;
}

// "98.5" ("98.55" off the 100 kHz grid)
static void sb_mhz(sbuf_t *b, uint32_t khz)
{
	sb_u32(b, khz / 1000u, 1);
	sb_chr(b, '.');
	sb_u32(b, khz % 1000u / 100u, 1);
	if (khz % 100u != 0u)
		sb_u32(b, khz % 100u / 10u, 1);
}

static void ask(void)
{
	asked_serial = ui_view()->fmr_serial;
	waiting = true;
}

static void tune_to(uint32_t khz);

// Up / Down: the broadcast step, round from one end of FM Radio's band to the other
static void step(int dir)
{
	uint32_t k = radio_bcast_step(khz_now() * 1000u, dir, step_setting()) / 1000u;
	if (k < RADIO_FMR_LO_KHZ)
		k = RADIO_FMR_HI_KHZ - 100u;
	else if (k > RADIO_FMR_HI_KHZ)
		k = RADIO_FMR_LO_KHZ + 100u;
	tune_to(k);
}

static void tune_to(uint32_t khz)
{
	ask();
	radio_req_fmr_tune(khz);
	ui_svc_fmr_set_last(khz);
	ui_dirty();
}

static void seek(int dir)
{
	ask();
	radio_req_fmr_seek(dir);
	ui_dirty();
}

// Find stations ends: the presets it added are written once, here
static void store_end(void)
{
	static char toast[32];
	sbuf_t tb;
	sb_init(&tb, toast, sizeof toast);
	if (store_new == 0u) {
		sb_str(&tb, TR(FMR_TOAST_NO_NEW, "No new stations found"));
	} else if (!ui_svc_fm_presets_save(presets, npresets)) {
		npresets = (uint8_t)(npresets - store_new);	// not kept
		sb_str(&tb, TR(TOAST_SAVE_FAILED, "Couldn't save: try again"));
	} else {
		sb_u32(&tb, store_new, 1);
		sb_str(&tb, store_new == 1u ? TR(FMR_TOAST_NEW_ONE, " new preset saved") : TR(FMR_TOAST_NEW_MANY, " new presets saved"));
	}
	ui_toast(toast);
}

static void scan_stop(void)
{
	if (scan != SCAN_NONE) {
		if (scan == SCAN_STORE)
			store_end();
		scan = SCAN_NONE;
		ui_svc_fmr_set_last(khz_now());
		ui_dirty();
	}
}

// Find stations: the station now as a preset, unless it is one already
static void store_here(void)
{
	if (preset_here() >= 0 || npresets >= UI_FM_PRESETS)
		return;
	ui_fm_preset_t *p = &presets[npresets++];
	p->khz = khz_now();
	const char *ps = ui_view()->bcast_ps;
	while (*ps == ' ')
		ps++;
	str_copy(p->name, sizeof p->name, ps);
	for (int k = (int)strlen(p->name) - 1; k >= 0 && p->name[k] == ' '; k--)
		p->name[k] = '\0';
	store_new++;
}

static void scan_start(uint8_t kind)
{
	if (kind == SCAN_PRESETS && npresets == 0u) {
		ui_toast(TR(FMR_TOAST_NO_PRESETS, "No presets yet: 5 saves one"));
		return;
	}
	if (kind == SCAN_STORE && npresets >= UI_FM_PRESETS) {
		ui_toast(TR(FMR_TOAST_FULL, "Presets full: delete one first"));
		return;
	}
	scan = kind;
	scan_misses = 0;
	if (kind == SCAN_STORE) {
		// From the bottom of the band up, once round
		store_new = 0;
		store_last = 0;
		tune_to(RADIO_FMR_LO_KHZ);
		phase = PH_DWELL;	// a short wait on 88.0, then the first seek
		phase_ms = now_ms;
		return;
	}
	if (kind == SCAN_PRESETS) {
		int here = preset_here();
		scan_i = (uint8_t)(here >= 0 ? (here + 1) % npresets : 0);
		tune_to(presets[scan_i].khz);
	} else {
		seek(1);
	}
	phase = PH_WAIT;
	phase_ms = now_ms;
}

static void preset_step(int dir)
{
	if (npresets == 0u) {
		ui_toast(TR(FMR_TOAST_NO_PRESETS, "No presets yet: 5 saves one"));
		return;
	}
	int here = preset_here();
	int i;
	if (here >= 0) {
		i = (here + dir + npresets) % npresets;
	} else {
		// Off the presets: the nearest one that way
		uint32_t k = khz_now();
		i = dir > 0 ? 0 : npresets - 1;
		for (uint8_t j = 0; j < npresets; j++) {
			uint8_t c = (uint8_t)(dir > 0 ? j : npresets - 1u - j);
			if (dir > 0 ? presets[c].khz > k : presets[c].khz < k) {
				i = c;
				break;
			}
		}
	}
	tune_to(presets[i].khz);
}

// The frequency now as a new preset, named from RDS when a name was heard
static void save_preset(void)
{
	int here = preset_here();
	static char toast[28];
	sbuf_t tb;
	sb_init(&tb, toast, sizeof toast);
	if (here >= 0) {
		sb_str(&tb, TR(FMR_TOAST_ALREADY, "Already preset "));
		sb_u32(&tb, (uint32_t)here + 1u, 1);
		ui_toast(toast);
		return;
	}
	if (npresets >= UI_FM_PRESETS) {
		ui_toast(TR(FMR_TOAST_FULL, "Presets full: delete one first"));
		return;
	}
	ui_fm_preset_t *p = &presets[npresets];
	p->khz = khz_now();
	const char *ps = ui_view()->bcast_ps;
	while (*ps == ' ')
		ps++;
	strncpy(p->name, ps, UI_FM_PRESET_NAME);
	p->name[UI_FM_PRESET_NAME] = '\0';
	for (int k = (int)strlen(p->name) - 1; k >= 0 && p->name[k] == ' '; k--)
		p->name[k] = '\0';
	if (!ui_svc_fm_presets_save(presets, (uint8_t)(npresets + 1u))) {
		ui_toast(TR(TOAST_SAVE_FAILED, "Couldn't save: try again"));
		return;
	}
	npresets++;
	sb_str(&tb, TR(FMR_TOAST_SAVED, "Saved as preset "));
	sb_u32(&tb, npresets, 1);
	ui_toast(toast);
	ui_dirty();
}

static void fmr_enter(void)
{
	npresets = ui_svc_fm_presets(presets);
	scan = SCAN_NONE;
	uint32_t k = ui_svc_fmr_last();
	if (k == 0u && npresets > 0u)
		k = presets[0].khz;
	ask();
	radio_req_fmr(true, k);
}

static void fmr_leave(void)
{
	scan = SCAN_NONE;
	radio_req_fmr(false, 0);
}

static void fmr_draw(void)
{
	const radio_view_t *v = ui_view();
	const ui_layout_t *L = &ui_layout;
	const font_t *t = L->tiny, *sm = L->small, *md = L->medium, *lg = L->large;
	int w = gfx_width();
	char buf[48], fit[48];
	sbuf_t b;
	gfx_clear(ui_col.bg);
	int y = ui_draw_top(v, &ui_st, TR(TITLE_FM_RADIO, "FM Radio"), NULL) + 1;
	// What it is doing: a scan, a seek, a call on the channel, the preset it is on
	sb_init(&b, buf, sizeof buf);
	color_t sc = ui_col.dim;
	int here = preset_here();
	if (v->fmr_fault) {
		sb_str(&b, TR(FMR_BODY_FAULT, "FM receiver not answering"));
		sc = ui_col.warn;
	} else if (v->state == RS_RX || v->state == RS_TX) {
		sb_str(&b, v->state == RS_TX ? TR(FMR_BODY_TX, "Transmitting on the channel")
					     : TR(FMR_BODY_CHANNEL, "Channel call: FM paused"));
		sc = v->state == RS_TX ? ui_col.tx : ui_col.rx;
	} else if (scan == SCAN_PRESETS) {
		sb_str(&b, TR(FMR_BODY_SCAN_PRESETS, "Scanning presets"));
		sc = ui_col.warn;
	} else if (scan == SCAN_BAND) {
		sb_str(&b, TR(FMR_BODY_SCAN_BAND, "Scanning the band"));
		sc = ui_col.warn;
	} else if (scan == SCAN_STORE) {
		sb_str(&b, TR(FMR_BODY_FINDING, "Finding stations: "));
		sb_u32(&b, store_new, 1);
		sb_str(&b, TR(FMR_BODY_FOUND_NEW, " new"));
		sc = ui_col.warn;
	} else if (v->fmr_tuning) {
		sb_str(&b, TR(FMR_BODY_SEEKING, "Seeking..."));
	} else if (v->fmr_seek_failed) {
		sb_str(&b, TR(FMR_BODY_NONE_FOUND, "No station found"));
	}
	if (here >= 0) {
		if (b.p != buf)
			sb_str(&b, "  ");
		sb_chr(&b, 'P');
		sb_u32(&b, (uint32_t)here + 1u, 1);
		if (presets[here].name[0] != '\0') {
			sb_chr(&b, ' ');
			sb_str(&b, presets[here].name);
		}
	}
	gfx_text_fit(sm, buf, w, fit, sizeof fit);
	gfx_text(sm, 0, y, fit, sc);
	y += sm->h + 1;
	// The frequency, large and centred, MHz after it
	sb_init(&b, buf, sizeof buf);
	sb_mhz(&b, v->fmr_khz);
	const char *mhz = " MHz";
	int fw = gfx_text_width(lg, buf), mw = gfx_text_width(sm, mhz);
	int fx = (w - fw - mw) / 2;
	gfx_text(lg, fx < 0 ? 0 : fx, y, buf, v->fmr_tuning ? ui_col.dim : ui_col.fg);
	gfx_text(sm, (fx < 0 ? 0 : fx) + fw, y + lg->h - sm->h, mhz, ui_col.dim);
	y += lg->h + 2;
	// The level and stereo
	int base = L->hint_y - t->h - 1;
	sb_init(&b, buf, sizeof buf);
	if (v->fmr_stereo)
		sb_str(&b, TR(FMR_LABEL_STEREO, "Stereo  "));
	sb_u32(&b, v->fmr_rssi, 1);
	sb_str(&b, " dBuV");
	int lw = gfx_text_width(t, buf);
	gfx_text(t, w - lw, base, buf, ui_col.dim);
	ui_draw_meter(0, base + t->h / 4, w - lw - t->w, t->h / 2 > 2 ? t->h / 2 : 2,
		      (int16_t)(v->fmr_rssi + RADIO_BCAST_DBUV_DBM));
	// The station (RDS): its name and programme type, then its text
#if CONFIG_BCAST_RDS
	if (y + md->h > base)
		md = sm;
	const char *pty = ui_rds_pty(v);
	int pw = pty != NULL ? gfx_text_width(t, pty) : 0;
	if (v->bcast_ps[0] != '\0' && y + md->h <= base) {
		gfx_text_fit(md, v->bcast_ps, pty != NULL ? w - pw - t->w : w, fit, sizeof fit);
		gfx_text(md, 0, y, fit, ui_col.fg);
	}
	if (pty != NULL && y + md->h <= base)
		gfx_text(t, w - pw, y + md->h - t->h, pty, ui_col.dim);
	if (v->bcast_ps[0] != '\0' || pty != NULL)
		y += md->h;
	ui_draw_rt(v->bcast_rt, sm, y, (base - 1 - y) / sm->h, now_ms, ui_col.fg);
#else
	(void)md;
#endif
	ui_draw_bottom(&ui_st, scan != SCAN_NONE ? TR(FMR_HINT_SCAN, "Any key stops")
						: TR(FMR_HINT, "4/6 Seek  Menu Options"));
	ui_draw_banner(&ui_st);
}

static bool fmr_key(const input_event_t *ev)
{
	const radio_view_t *v = ui_view();
	if (scan != SCAN_NONE && ev->action != ACT_PTT && ev->gesture == GESTURE_PRESS) {
		scan_stop();	// stays on the station it was on
		return ev->action != ACT_BACK;
	}
	if (ev->action == ACT_ENC_STEP) {
		step(ev->value > 0 ? 1 : -1);
		return true;
	}
	if (ev->gesture != GESTURE_PRESS && ev->gesture != GESTURE_REPEAT)
		return false;
	switch (ev->action) {
	case ACT_NAV_UP:
	case ACT_NAV_DOWN:
		step(ev->action == ACT_NAV_UP ? 1 : -1);
		return true;
	default:
		break;
	}
	if (ev->gesture != GESTURE_PRESS)
		return false;
	switch (ev->action) {
	case ACT_NAV_LEFT:
	case ACT_DIGIT_4: seek(-1); return true;
	case ACT_NAV_RIGHT:
	case ACT_DIGIT_6: seek(1); return true;
	case ACT_DIGIT_1: preset_step(-1); return true;
	case ACT_DIGIT_3: preset_step(1); return true;
	case ACT_DIGIT_5: save_preset(); return true;
	case ACT_DIGIT_7: scan_start(SCAN_PRESETS); return true;
	case ACT_DIGIT_9: scan_start(SCAN_BAND); return true;
	case ACT_DIGIT_8: scan_start(SCAN_STORE); return true;
	case ACT_SELECT: ui_push(SCR_FMR_MENU, 0); return true;
	default:
		(void)v;
		return false;
	}
}

// The page drawn again while it is up (ui_app.c), and its scans run on
bool ui_fmradio_due(uint32_t now)
{
	static uint32_t drawn;
	now_ms = now;
	const radio_view_t *v = ui_view();
	if (waiting && v->fmr_serial != asked_serial)
		waiting = false;
	bool busy = waiting || v->fmr_tuning;
	if (scan != SCAN_NONE || busy)
		ui_keep_lit();	// a scan or seek the user watches
	if (scan == SCAN_STORE && v->state == RS_IDLE) {
		if (phase == PH_WAIT && !busy) {
			uint32_t k = khz_now();
			if (v->fmr_seek_failed || (store_last != 0u && k <= store_last)) {
				scan_stop();	// round the band (or nothing in it)
			} else {
				store_last = k;
				phase = PH_DWELL;
				phase_ms = now;
			}
		} else if (phase == PH_DWELL && !busy && store_last != 0u &&
			   (now - phase_ms >= STORE_NAME_MS || (v->bcast_ps[0] != '\0' && now - phase_ms >= 600u))) {
			store_here();
			if (npresets >= UI_FM_PRESETS) {
				scan_stop();
			} else {
				seek(1);
				phase = PH_WAIT;
			}
		} else if (phase == PH_DWELL && !busy && store_last == 0u && now - phase_ms >= 300u) {
			seek(1);	// the first, from 88.0
			phase = PH_WAIT;
		}
	} else if (scan != SCAN_NONE && v->state == RS_IDLE) {
		if (phase == PH_WAIT && !busy && now - phase_ms >= (scan == SCAN_PRESETS ? SCAN_SETTLE_MS : 0u)) {
			bool heard = scan == SCAN_BAND ? !v->fmr_seek_failed
						       : v->fmr_station || v->fmr_rssi >= SCAN_RSSI;
			if (scan == SCAN_BAND && !heard) {
				scan_stop();
				ui_toast(TR(FMR_BODY_NONE_FOUND, "No station found"));
			} else if (heard) {
				scan_misses = 0;
				phase = PH_DWELL;
				phase_ms = now;
			} else if (++scan_misses >= npresets) {
				scan_stop();
				ui_toast(TR(FMR_TOAST_NOTHING_HEARD, "No preset heard"));
			} else {
				scan_i = (uint8_t)((scan_i + 1u) % npresets);
				tune_to(presets[scan_i].khz);
				phase_ms = now;
			}
		} else if (phase == PH_DWELL && now - phase_ms >= SCAN_DWELL_MS) {
			if (scan == SCAN_PRESETS) {
				scan_i = (uint8_t)((scan_i + 1u) % npresets);
				tune_to(presets[scan_i].khz);
			} else {
				seek(1);
			}
			phase = PH_WAIT;
			phase_ms = now;
		}
	}
	if (now - drawn < REDRAW_MS)
		return false;
	drawn = now;
	return true;
}

const ui_scr_def_t ui_fmradio_screen = {
	.name = "fmradio", .key = fmr_key, .draw = fmr_draw, .enter = fmr_enter, .leave = fmr_leave,
};

// ---- SCR_FMR_MENU: the options
enum { OPT_PRESETS, OPT_SAVE, OPT_FIND, OPT_SCAN_PRESETS, OPT_SCAN_BAND, OPT_SEEK_UP, OPT_SEEK_DOWN, OPT_COUNT };

static uint16_t opt_count(void) { return OPT_COUNT; }
static void opt_item(uint16_t i, ui_item_t *it)
{
	static const tr_id_t lab[OPT_COUNT] = {
		TRN(FMR_ROW_PRESETS, "Presets"), TRN(FMR_ROW_SAVE, "Save as preset"),
		TRN(FMR_ROW_FIND, "Find stations"),
		TRN(FMR_ROW_SCAN_PRESETS, "Scan presets"), TRN(FMR_ROW_SCAN_BAND, "Scan the band"),
		TRN(FMR_ROW_SEEK_UP, "Seek up"), TRN(FMR_ROW_SEEK_DOWN, "Seek down"),
	};
	// The key that does the same on the radio's page, as the value (a number before the label picks by row here)
	static const char *const keys[OPT_COUNT] = { NULL, "5", "8", "7", "9", "6", "4" };
	str_copy(it->label, sizeof it->label, tr(lab[i]));
	item_num_set(it, (uint16_t)(i + 1u));
	sbuf_t b;
	sb_init(&b, it->value, sizeof it->value);
	if (i == OPT_PRESETS) {
		sb_u32(&b, npresets, 1);
	} else {
		sb_str(&b, TR(FMR_VALUE_KEY, "Key "));
		sb_str(&b, keys[i]);
	}
}
static void opt_select(uint16_t i, bool hold)
{
	(void)hold;
	if (i == OPT_PRESETS) {
		ui_push(SCR_FMR_PRESETS, 0);
		return;
	}
	ui_pop();	// back on the radio's page, then the action
	switch (i) {
	case OPT_SAVE: save_preset(); break;
	case OPT_FIND: scan_start(SCAN_STORE); break;
	case OPT_SCAN_PRESETS: scan_start(SCAN_PRESETS); break;
	case OPT_SCAN_BAND: scan_start(SCAN_BAND); break;
	case OPT_SEEK_UP: seek(1); break;
	case OPT_SEEK_DOWN: seek(-1); break;
	default: break;
	}
}

const ui_scr_def_t ui_fmr_menu_screen = {
	.name = "fmradio-menu", .flags = SF_LIST | SF_NUMBERED, .prefix = TRN(TITLE_FM_RADIO, "FM Radio"),
	.hint = TRN(HINT_MENU_SELECT_BACK, "Menu select  Back"),
	.count = opt_count, .item = opt_item, .select = opt_select,
};

// ---- SCR_FMR_PRESETS: OK tunes, # deletes
static uint16_t pre_count(void) { return npresets; }
static void pre_item(uint16_t i, ui_item_t *it)
{
	sbuf_t b;
	item_num_set(it, (uint16_t)(i + 1u));
	sb_init(&b, it->label, sizeof it->label);
	sb_mhz(&b, presets[i].khz);
	sb_init(&b, it->value, sizeof it->value);
	sb_str(&b, presets[i].name);
	if (presets[i].khz == khz_now())
		it->flags |= UI_ITEM_TEMP;
}
static void pre_select(uint16_t i, bool hold)
{
	(void)hold;
	ui_pop();
	ui_pop();
	tune_to(presets[i].khz);
}
static void pre_context(uint16_t i)
{
	if (i >= npresets)
		return;
	ui_fm_preset_t keep[UI_FM_PRESETS];
	uint8_t n = 0;
	for (uint8_t j = 0; j < npresets; j++)
		if (j != i)
			keep[n++] = presets[j];
	if (!ui_svc_fm_presets_save(keep, n)) {
		ui_toast(TR(TOAST_SAVE_FAILED, "Couldn't save: try again"));
		return;
	}
	memcpy(presets, keep, sizeof keep);
	npresets = n;
	ui_toast(TR(FMR_TOAST_DELETED, "Preset deleted"));
	ui_dirty();
}

const ui_scr_def_t ui_fmr_presets_screen = {
	.name = "fmradio-presets", .flags = SF_LIST | SF_NUMBERED, .prefix = TRN(FMR_ROW_PRESETS, "Presets"),
	.hint = TRN(FMR_HINT_PRESETS, "Menu tune  # delete  Back"),
	.empty = TRN(FMR_EMPTY_PRESETS, "No presets yet. On the FM Radio page 5 saves the station, or add them in the Codeplug Editor."),
	.count = pre_count, .item = pre_item, .select = pre_select, .context = pre_context,
};
#endif
