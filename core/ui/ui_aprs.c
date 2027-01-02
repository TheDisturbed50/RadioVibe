// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Tools > APRS (docs/spec/aprs.md 10): what APRS is doing (callsign, frequency, position, next beacon, or why nothing
// can be sent) and the everyday choices, one row each: send now, automatic beacons, the frequency (region), the RF
// power (as the channel, or a level of its own), the digipeater path (the hops), our SSID, the interval, SmartBeaconing, the
// way out (radio / DMR / both), KISS on the host port, and the stations heard and the digipeater (receive builds). Where the position
// comes from is the position service's (Settings > Location, ui_position.c). Stepping the frequency onto Custom
// opens a frequency entry on that row. The rest (symbol, comment, digital
// destination, iGate) is set with qdmr, the debug link or tools/rfoundry_debug.py (aprs.md 11).
#include <string.h>
#include "ui_nav.h"
#include "aprs/aprs_igate.h"	// the digipeater modes
#include "ui_svc_aprs.h"
#include "fmt.h"
#include "i18n.h"
#include "config.h"
#include "board.h"
#include "settings/settings.h"
#include "ui_screens.h"
#include "aprs/aprs_wx.h"

// The services when APRS isn't built (and in the UI simulator): nothing there
#define WEAK __attribute__((weak))
WEAK bool ui_svc_aprs_view(aprs_view_t *v) { memset(v, 0, sizeof(*v)); return false; }
WEAK void ui_svc_aprs_cfg(aprs_cfg_t *c) { memset(c, 0, sizeof(*c)); }
WEAK void ui_svc_aprs_set_cfg(const aprs_cfg_t *c) { (void)c; }
WEAK bool ui_svc_aprs_send_now(void) { return false; }
WEAK bool ui_svc_aprs_send_message(const char *to, const char *text, uint8_t flags)
{
	(void)to;
	(void)text;
	(void)flags;
	return false;
}
WEAK uint8_t ui_svc_aprs_msg_count(void) { return 0; }
WEAK bool ui_svc_aprs_msg(uint8_t i, aprs_msg_t *out, bool read)
{
	(void)i; (void)out; (void)read; return false;
}
WEAK bool ui_svc_aprs_msg_delete(uint8_t i) { (void)i; return false; }
WEAK uint8_t ui_svc_aprs_sent_count(void) { return 0; }
WEAK uint8_t ui_svc_aprs_contacts(const ui_aprs_contact_t **list) { *list = NULL; return 0; }
WEAK bool ui_svc_aprs_sent(uint8_t i, aprs_sent_t *out) { (void)i; (void)out; return false; }
WEAK uint8_t ui_svc_aprs_group_count(void) { return 0; }
WEAK bool ui_svc_aprs_group(uint8_t i, aprs_group_t *out, bool read) { (void)i; (void)out; (void)read; return false; }
WEAK bool ui_svc_aprs_group_delete(uint8_t i) { (void)i; return false; }
WEAK void ui_svc_aprs_conv_read(const char *peer) { (void)peer; }
WEAK uint8_t ui_svc_aprs_conv_delete(const char *peer) { (void)peer; return 0; }
WEAK uint8_t ui_svc_aprs_station_count(void) { return 0; }
WEAK bool ui_svc_aprs_station(uint8_t i, aprs_station_t *out) { (void)i; (void)out; return false; }
WEAK bool ui_svc_aprs_station_find(const char *call, aprs_station_t *out) { (void)call; (void)out; return false; }
WEAK bool ui_svc_aprs_range(const aprs_station_t *s, uint32_t *m, uint16_t *deg) { (void)s; (void)m; (void)deg; return false; }
WEAK uint8_t ui_svc_aprs_log_count(void) { return 0; }
WEAK bool ui_svc_aprs_log(uint8_t i, uint32_t serial, ui_aprs_packet_t *out) { (void)i; (void)serial; (void)out; return false; }

enum { AP_SEND, AP_AUTO, AP_FREQ, AP_POWER, AP_PATH, AP_SSID, AP_INTERVAL, AP_SMART, AP_VIA, AP_KISS, AP_HEARD, AP_MUTE,
       AP_MONITOR, AP_POPUP, AP_LOG, AP_DIGI, AP_COUNT };

// The rows this build shows, in order: the packet rows (SSID too) only with the AX.25 backend (CONFIG_APRS_AFSK),
// "Send via" only when there is a choice (both backends built)
static const uint8_t rows[] = {
	AP_SEND, AP_AUTO,
#if CONFIG_APRS_AFSK
	AP_FREQ, AP_POWER, AP_PATH,
#endif
	AP_INTERVAL, AP_SMART,
#if CONFIG_APRS_AFSK && CONFIG_DMR
	AP_VIA,
#endif
	AP_KISS,
#if CONFIG_APRS_AFSK
	AP_HEARD,
#endif
#if CONFIG_APRS_RX
	AP_MUTE,	// after Stations heard: the rows above keep their digits
	AP_DIGI,	// the digipeater: off, fill-in or wide
	AP_MONITOR,	// Monitor Mode: a tick and the caller for each station heard (UI_SET_APRS_HEARD_ALERT)
	AP_POPUP,	// how long Monitor Mode's packet page stays open (UI_SET_APRS_POPUP_S)
	AP_LOG,		// the last packets heard, each on its page
#endif
#if CONFIG_APRS_AFSK
	AP_SSID,	// set once: last
#endif
};
#define N_ROWS	((uint16_t)(sizeof(rows) / sizeof(rows[0])))

// Where each row's value lives, so none is left out of the codeplug editor (ui_menus.c tool_groups; settings_keys.py
// --check reads this table): a setting with a codeplug key (UI_SET_*), the codeplug's APRS record (the APRS tab: SSID,
// path, frequency), or no value (an action, a list). A new row fails the build until it has its entry here
#define AP_RECORD	0xFEu	// the codeplug's APRS record 1
#define AP_NONE		0xFFu	// an action or a screen: nothing to keep
static const uint8_t ap_setting[] = {
	[AP_SEND] = AP_NONE, [AP_AUTO] = UI_SET_APRS_BEACONS, [AP_FREQ] = AP_RECORD, [AP_POWER] = UI_SET_APRS_POWER,
	[AP_PATH] = AP_RECORD, [AP_SSID] = AP_RECORD, [AP_INTERVAL] = UI_SET_APRS_INTERVAL,
	[AP_SMART] = UI_SET_APRS_SMART, [AP_VIA] = AP_NONE /* DMR builds: the APRS record's own */, [AP_KISS] = UI_SET_APRS_KISS,
	[AP_HEARD] = AP_NONE, [AP_MUTE] = UI_SET_APRS_MUTE, [AP_MONITOR] = UI_SET_APRS_HEARD_ALERT,
	[AP_POPUP] = UI_SET_APRS_POPUP_S, [AP_LOG] = AP_NONE, [AP_DIGI] = UI_SET_APRS_DIGI,
};
_Static_assert(sizeof ap_setting == AP_COUNT, "Tools > APRS: each row says where its value lives (ap_setting)");

// Beacons go out on RF only: no DMR backend, or the setting says so
static bool rf_only(const aprs_cfg_t *c)
{
	return !(CONFIG_APRS && CONFIG_DMR) || c->via == APRS_VIA_RF;
}

// The interval's choices: Tools > APRS > Interval's row in ui_menus.c's tool rows (the codeplug editor's list too)
extern const int16_t ui_aprs_intervals[];
extern const tr_id_t ui_aprs_interval_names[];
extern const uint8_t ui_aprs_interval_count;
#if CONFIG_APRS && CONFIG_APRS_RX
extern const tr_id_t ui_aprs_digi_names[];
#endif
#define intervals	ui_aprs_intervals
#define interval_names	ui_aprs_interval_names
#define N_INTERVALS	ui_aprs_interval_count
// aprs_path_t order; the text is aprs_path_text()'s, kept here so the page builds without APRS (the simulator)
static const tr_id_t path_names[APRS_PATH_COUNT] = { TRN(VALUE_NONE, "None"), TRX(APRS_VALUE_WIDE1_1, "WIDE1-1"),
	TRX(APRS_VALUE_WIDE1_1_WIDE2_1, "WIDE1-1,WIDE2-1"), TRX(APRS_VALUE_WIDE2_1, "WIDE2-1"),
	TRX(APRS_VALUE_WIDE2_2, "WIDE2-2") };
static const tr_id_t via_names[] = { TRX(APRS_VALUE_AFSK, "AFSK"), TRX(APRS_VALUE_DMR, "DMR"),
	TRN(APRS_VALUE_BOTH, "Both") };
static const tr_id_t pos_names[] = { TRN(VALUE_AUTO, "Auto"), TRX(WORD_GPS, "GPS"), TRN(POS_VALUE_COMPUTER, "Computer"),
	TRN(POS_VALUE_FIXED, "Fixed") };
static const tr_id_t region_names[APRS_REGION_COUNT] = { TRN(APRS_VALUE_REGION_N_AMERICA, "N America"),
	TRN(APRS_VALUE_REGION_EUROPE, "Europe"), TRN(APRS_VALUE_REGION_AUSTRALIA, "Australia"),
	TRN(APRS_VALUE_REGION_NEW_ZEALAND, "New Zealand"), TRN(APRS_VALUE_REGION_JAPAN, "Japan"),
	TRN(APRS_VALUE_REGION_CHINA, "China"), TRN(APRS_VALUE_REGION_CUSTOM, "Custom") };

// The radio can send APRS on RF (a board with an AFSK transmit path; some only receive)
static bool rf_send(void)
{
	return board.afsk != NULL && board.afsk->tx_start != NULL;
}

static const char *why_text(uint8_t block)
{
	switch (block) {
	case APRS_NO_CALL: return TR(APRS_WHY_NO_CALLSIGN, "Set your callsign (the radio name) in qdmr.");
	case APRS_NO_FREQ: return TR(APRS_WHY_NO_FREQUENCY, "No APRS frequency: pick a region.");
	case APRS_NOT_AMATEUR: return TR(APRS_WHY_NOT_HAM_BAND, "Pick a frequency in a ham band this radio sends on.");
	case APRS_NO_AFSK: return TR(APRS_WHY_NO_TONES, "No APRS tones on this radio; DMR positions work.");
	default: return NULL;
	}
}

static const char *aprs_body(void)
{
	static char t[160];
	sbuf_t b;
	aprs_view_t v;
	sb_init(&b, t, sizeof t);
	if (!ui_svc_aprs_view(&v)) {
		sb_str(&b, TR(WHY_APRS_NOT_IN_BUILD, "APRS: not in this build"));
		return t;
	}
	if (CONFIG_APRS_AFSK) {		// who and where on RF: the AX.25 backend's
		sb_str(&b, v.call[0] != '\0' ? v.call : TR(APRS_BODY_NO_CALLSIGN, "No callsign"));
		sb_str(&b, TR(APRS_BODY_ON, " on "));
		sb_freq(&b, v.freq_hz);
		if (v.rf_active) {
			sb_str(&b, TR(APRS_BODY_SENDING, " (sending)"));
		}
		const char *why = why_text(v.block);
		if (why != NULL) {
			sb_chr(&b, '\n');
			sb_str(&b, why);
		}
		sb_chr(&b, '\n');
	}
	if (v.pos_valid) {
		sb_str(&b, tr(pos_names[v.pos_src < 4 ? v.pos_src : 0]));
		sb_chr(&b, ' ');
		sb_degrees(&b, v.lat);
		sb_chr(&b, ' ');
		sb_degrees(&b, v.lon);
	} else {
		sb_str(&b, TR(APRS_BODY_NO_POSITION, "No position"));
	}
	if (v.next_s != 0xFFFFu) {
		sb_chr(&b, '\n');
		sb_str(&b, TR(APRS_BODY_NEXT_IN, "Next in "));
		sb_mmss(&b, v.next_s);
	}
	if (v.rf_sent + v.dmr_sent != 0) {
		sb_str(&b, TR(APRS_BODY_SENT, "  Sent "));
		sb_u32(&b, v.rf_sent + v.dmr_sent, 1);
	}
	return t;
}

static uint16_t aprs_count(void) { return N_ROWS; }

// The custom frequency typed on the Frequency row (aprs.md 10). Its own digits, not the VFO's buffer: quick settings
// open over this page (Split types into that buffer) and return to it with the entry still open
static bool freq_typing;
static char freq_digits[UI_ENTRY_MAX + 1];
static uint8_t freq_len;

static void freq_start(void)
{
	freq_typing = true;
	freq_len = 0;
	freq_digits[0] = '\0';
}

// OK: the typed frequency becomes the custom one. With nothing typed, the custom frequency set before stays, or,
// with none, the regions go on from the first
static void freq_done(void)
{
	aprs_cfg_t c;
	ui_svc_aprs_cfg(&c);
	if (freq_len > 0) {
		uint32_t hz = ui_freq_entry_hz(freq_digits, freq_len);
		if (hz == 0) {
			return;		// the toast says why; still typing
		}
		c.freq_hz = hz;
	}
	freq_typing = false;
	c.region = c.freq_hz != 0 ? APRS_REGION_CUSTOM : 0;
	ui_svc_aprs_set_cfg(&c);
}

static bool aprs_key(const input_event_t *ev)
{
	if (!freq_typing) {
		return false;
	}
	bool press = ev->gesture == GESTURE_PRESS || ev->gesture == GESTURE_LONG;
	bool digit = ev->action >= ACT_DIGIT_0 && ev->action <= ACT_DIGIT_9;
	if (digit || ev->action == ACT_SELECT || ev->action == ACT_BACK) {
		if (digit && press) {
			(void)ui_freq_entry_digit(freq_digits, &freq_len,
				(char)('0' + (ev->action - ACT_DIGIT_0)));
		} else if (ev->action == ACT_SELECT && press) {
			freq_done();
		} else if (ev->action == ACT_BACK && ev->gesture == GESTURE_PRESS) {
			if (freq_len > 0) {
				freq_digits[--freq_len] = '\0';	// takes the last digit back
			} else {
				freq_typing = false;	// leaves the entry, the frequency unchanged
			}
		}
		ui_dirty();
		return true;	// the other gestures of these keys too: a long Back doesn't leave the page mid-entry
	}
	if (press || ev->gesture == GESTURE_REPEAT || ev->action == ACT_ENC_STEP) {
		freq_typing = false;	// another key (Up, Down, the knob) leaves the entry unchanged and does its own job
		ui_dirty();
	}
	return false;
}

// An entry left open (Home, a call) is gone when the page opens again
static void aprs_enter(void)
{
	freq_typing = false;
}

static const char *aprs_hint(void)
{
	return freq_typing ? TR(APRS_HINT_TYPING, "0-9 type  OK set  Back") : TR(HINT_0_9_PICK_BACK, "0-9 pick  Back");
}

static uint8_t interval_index(uint16_t s)
{
	for (uint8_t i = 0; i < N_INTERVALS; i++) {
		if (intervals[i] >= (int32_t)s) {
			return i;
		}
	}
	return (uint8_t)(N_INTERVALS - 1u);
}

// Monitor popup's value: "15 s", "Off", "Until Back"
static void popup_name(sbuf_t *b, int32_t s)
{
	if (s <= 0) {
		sb_str(b, TR(VALUE_OFF, "Off"));
	} else if (s >= (int32_t)SETTINGS_APRS_POPUP_UNTIL) {
		sb_str(b, TR(APRS_VALUE_UNTIL_BACK, "Until Back"));
	} else {
		sb_u32(b, (uint32_t)s, 1);
		sb_str(b, " s");
	}
}

static void aprs_item(uint16_t i, ui_item_t *it)
{
	static const tr_id_t names[] = { TRN(APRS_ROW_SEND_NOW, "Send position now"),
		TRN(APRS_LABEL_BEACONS, "Automatic beacons"), TRN(APRS_LABEL_FREQUENCY, "Frequency"),
		TRN(LABEL_POWER, "Power"), TRN(APRS_LABEL_PATH, "Path"), TRX(APRS_LABEL_SSID, "SSID"),
		TRN(APRS_LABEL_INTERVAL, "Interval"),
		TRN(APRS_LABEL_SMARTBEACONING, "SmartBeaconing"), TRN(APRS_LABEL_SEND_VIA, "Send via"),
		TRN(APRS_LABEL_KISS_ON_USB, "KISS on USB"), TRN(APRS_ROW_STATIONS_HEARD, "Stations heard"),
		TRN(APRS_LABEL_MUTE, "Mute APRS audio"), TRN(APRS_LABEL_MONITOR_MODE, "Monitor Mode"),
		TRN(APRS_LABEL_MONITOR_POPUP, "Monitor popup"), TRN(APRS_TITLE_PACKET_LOG, "Packet log"),
		TRN(APRS_LABEL_DIGIPEATER, "Digipeater") };
	aprs_view_t v;
	aprs_cfg_t c;
	bool built = ui_svc_aprs_view(&v);
	ui_svc_aprs_cfg(&c);
	it->num = i < 10u ? (char)('0' + (i + 1u) % 10u) : 0;	// rows after the 10th have no digit
	i = i < N_ROWS ? rows[i] : AP_COUNT;
	if (i >= AP_COUNT) {
		return;
	}
	// Without the AX.25 backend the host port is no TNC: it only takes NMEA positions
	str_copy(it->label, sizeof it->label, i == AP_KISS && !CONFIG_APRS_AFSK ?
		TR(APRS_LABEL_NMEA_ON_USB, "NMEA on USB") : tr(names[i]));
	sbuf_t b;
	sb_init(&b, it->value, sizeof it->value);
	if (!built) {
		it->flags |= UI_ITEM_DIM;
		return;
	}
	switch (i) {
	case AP_SEND:
		if (v.block != APRS_OK && rf_only(&c)) {
			it->flags |= UI_ITEM_DIM;
		}
		break;
	case AP_AUTO: sb_str(&b, c.tx_on ? TR(VALUE_ON, "On") : TR(VALUE_OFF, "Off")); break;
	case AP_FREQ:
		if (board.afsk == NULL && !CONFIG_APRS_RX) {
			it->flags |= UI_ITEM_DIM;	// no APRS on RF here
		} else if (freq_typing) {
			// What has been typed so far: "145.57_"
			for (uint8_t k = 0; k < freq_len; k++) {
				if (k == UI_ENTRY_MHZ) {
					sb_chr(&b, '.');
				}
				sb_chr(&b, freq_digits[k]);
			}
			sb_chr(&b, '_');
		} else if (c.region == APRS_REGION_CUSTOM) {
			sb_freq(&b, c.freq_hz);
		} else {
			sb_str(&b, tr(region_names[c.region < APRS_REGION_COUNT ? c.region : 0]));
		}
		break;
	case AP_POWER:
		if (!rf_send()) {
			it->flags |= UI_ITEM_DIM;	// no APRS on RF here (no transmit tone path)
		} else {
			sb_str(&b, c.power == 0 ? TR(APRS_VALUE_AS_CHANNEL, "As channel") :
				ui_power_name((uint8_t)(c.power - 1u), v.freq_hz));
		}
		break;
	case AP_PATH:
		if (!rf_send()) {
			it->flags |= UI_ITEM_DIM;	// the path is for RF packets only
		} else {
			sb_str(&b, tr(path_names[c.path < APRS_PATH_COUNT ? c.path : 0]));
		}
		break;
	case AP_SSID:
		if (!rf_send()) {
			it->flags |= UI_ITEM_DIM;	// RF packets only: DMR positions carry the network's SSID
		} else {
			sb_u32(&b, c.ssid, 1);
		}
		break;
	case AP_INTERVAL: sb_str(&b, tr(interval_names[interval_index(c.interval_s)])); break;
	case AP_SMART: sb_str(&b, c.smart ? TR(VALUE_ON, "On") : TR(VALUE_OFF, "Off")); break;
	case AP_VIA: sb_str(&b, tr(via_names[c.via < APRS_VIA_COUNT ? c.via : 0])); break;
	case AP_KISS: sb_str(&b, c.kiss ? TR(VALUE_ON, "On") : TR(VALUE_OFF, "Off")); break;
	case AP_MUTE: sb_str(&b, c.mute ? TR(VALUE_ON, "On") : TR(VALUE_OFF, "Off")); break;
	case AP_MONITOR:
		sb_str(&b, ui_svc_setting_get(UI_SET_APRS_HEARD_ALERT) ? TR(VALUE_ON, "On") : TR(VALUE_OFF, "Off"));
		break;
	case AP_POPUP: popup_name(&b, ui_svc_setting_get(UI_SET_APRS_POPUP_S)); break;
	case AP_LOG: sb_u32(&b, ui_svc_aprs_log_count(), 1); break;
#if CONFIG_APRS_RX
	case AP_DIGI: sb_str(&b, tr(ui_aprs_digi_names[c.digi <= APRS_DIGI_WIDE ? c.digi : 0])); break;
#endif
	case AP_HEARD:
		if (!CONFIG_APRS_RX) {
			it->flags |= UI_ITEM_DIM;
		} else {
			sb_u32(&b, v.stations, 1);
		}
		break;
	default: break;
	}
}

void ui_aprs_beacon_now(void)
{
	aprs_view_t v;
	if (!ui_svc_aprs_view(&v)) {
		ui_toast(TR(WHY_APRS_NOT_IN_BUILD, "APRS: not in this build"));
	} else if (ui_svc_aprs_send_now()) {
		ui_toast(TR(APRS_TOAST_SENDING_POSITION, "Sending position"));
	} else {
		ui_toast(v.block == APRS_NO_CALL ? TR(APRS_TOAST_SET_CALLSIGN_FIRST, "Set your callsign first") :
			TR(APRS_TOAST_CANT_SEND_NOW, "Can't send now"));
	}
}

static void aprs_select(uint16_t i, bool hold)
{
	aprs_view_t v;
	aprs_cfg_t c;
	if (!ui_svc_aprs_view(&v)) {
		ui_toast(TR(WHY_APRS_NOT_IN_BUILD, "APRS: not in this build"));
		return;
	}
	ui_svc_aprs_cfg(&c);
	switch (i < N_ROWS ? rows[i] : AP_COUNT) {
	case AP_SEND:
		ui_aprs_beacon_now();
		return;
	case AP_AUTO:
		c.tx_on = !c.tx_on;
		ui_toast(c.tx_on ? TR(APRS_TOAST_BEACONS_ON, "Beacons on") : TR(APRS_TOAST_BEACONS_OFF, "Beacons off"));
		break;
	case AP_FREQ:
		if (board.afsk == NULL && !CONFIG_APRS_RX) {
			return;
		}
		if (c.region + 1u == APRS_REGION_CUSTOM) {
			freq_start();	// the region stays until OK sets the custom frequency
			ui_dirty();
			return;
		}
		c.region = (uint8_t)((c.region + 1u) % APRS_REGION_COUNT);
		break;
	case AP_POWER:
		if (!rf_send()) {
			return;
		}
		c.power = (uint8_t)((c.power + 1u) % (board.power_count + 1u));	// as the channel, then each level
		break;
	case AP_PATH:
		if (!rf_send()) {
			return;
		}
		c.path = (uint8_t)((c.path + 1u) % APRS_PATH_COUNT);	// none, then more hops; WIDE2-2 wraps to none
		break;
	case AP_SSID:
		if (!rf_send()) {
			return;
		}
		c.ssid = (uint8_t)((c.ssid + (hold ? 15u : 1u)) % 16u);	// 0-15, wrapping; hold steps back
		break;
	case AP_INTERVAL: c.interval_s = (uint16_t)intervals[(interval_index(c.interval_s) + 1u) % N_INTERVALS]; break;
	case AP_SMART: c.smart = !c.smart; break;
	case AP_VIA: c.via = (uint8_t)((c.via + 1u) % APRS_VIA_COUNT); break;
	case AP_KISS: c.kiss = !c.kiss; break;
	case AP_MUTE: c.mute = !c.mute; break;
	case AP_MONITOR: {
		// kept as a setting (the codeplug's key 0x001D), not in the APRS record: set as a Settings row would
		int32_t on = ui_svc_setting_get(UI_SET_APRS_HEARD_ALERT) ? 0 : 1;
		if (!ui_svc_setting_set(UI_SET_APRS_HEARD_ALERT, on)) {
			ui_toast(TR(TOAST_SAVE_FAILED, "Couldn't save: try again"));
			return;
		}
		ui_apply_setting(UI_SET_APRS_HEARD_ALERT, on);
		ui_svc_apply(UI_SET_APRS_HEARD_ALERT, on);
		ui_toast(on ? TR(APRS_TOAST_MONITOR_ON, "Monitor Mode on") : TR(APRS_TOAST_MONITOR_OFF, "Monitor Mode off"));
		ui_dirty();
		return;
	}
	case AP_POPUP: {
		static const int16_t times[] = SETTINGS_APRS_POPUP_TIMES;
		int32_t now = ui_svc_setting_get(UI_SET_APRS_POPUP_S);
		uint8_t k = 0;
		while (k + 1u < sizeof times / sizeof times[0] && times[k] != now)
			k++;
		int32_t next = times[(k + 1u) % (sizeof times / sizeof times[0])];
		if (!ui_svc_setting_set(UI_SET_APRS_POPUP_S, next)) {
			ui_toast(TR(TOAST_SAVE_FAILED, "Couldn't save: try again"));
			return;
		}
		ui_dirty();
		return;
	}
	case AP_LOG:
		ui_push(SCR_APRS_LOG, 0);
		return;
	case AP_DIGI: c.digi = (uint8_t)((c.digi + 1u) % (APRS_DIGI_WIDE + 1u)); break;
	case AP_HEARD:
		if (!CONFIG_APRS_RX) {
			ui_toast(TR(APRS_WHY_CANT_RECEIVE, "This radio can't receive APRS"));
		} else {
			ui_push(SCR_APRS_HEARD, 0);
		}
		return;
	default: return;
	}
	ui_svc_aprs_set_cfg(&c);
	ui_dirty();
}

const ui_scr_def_t ui_aprs_screen = {
	.name = "aprs", .flags = SF_LIST | SF_NUMBERED | SF_FIELD | SF_HINT_FN, .prefix = TRX(WORD_APRS, "APRS"),
	.hint_fn = aprs_hint,
	.count = aprs_count, .item = aprs_item, .select = aprs_select, .key = aprs_key, .enter = aprs_enter,
	.body = aprs_body,
};

// --- Stations heard (receive builds) ---

#if CONFIG_APRS_RX
static char station_call[AX25_CALL_LEN + 4];
#endif

static uint16_t heard_count(void) { return ui_svc_aprs_station_count(); }

static void heard_select(uint16_t i, bool hold)
{
	(void)hold;
#if CONFIG_APRS_RX
	aprs_station_t s;
	if (ui_svc_aprs_station((uint8_t)i, &s)) {
		str_copy(station_call, sizeof station_call, s.call);
		ui_push(SCR_APRS_STATION, 0);
	}
#else
	ui_push(SCR_APRS_STATION, i);
#endif
}

static void heard_item(uint16_t i, ui_item_t *it)
{
	aprs_station_t s;
	if (!ui_svc_aprs_station((uint8_t)i, &s)) {
		return;
	}
	sbuf_t b;
	uint32_t m, at = s.heard_ms;
	uint16_t deg;
	sb_init(&b, it->label, sizeof it->label);
	sb_str(&b, s.call);
	if (ui_svc_aprs_range(&s, &m, &deg)) {
		// How far and which way ("12.3 km NE"): an alternate, so a narrow row drops it before the call (font.h)
		sb_str(&b, TEXT_ALT_OPEN " ");
		sb_range(&b, m, deg);
		sb_str(&b, TEXT_ALT_NEXT TEXT_ALT_CLOSE);
		at = s.pos_ms;	// the age of the position the range is from, not of the station's last packet
	}
	ui_sb_age(it->value, sizeof it->value, ui_st.now_ms - at);
	if (!s.direct) {
		it->flags |= UI_ITEM_TEMP;	// heard through a digipeater
	}
}

const ui_scr_def_t ui_aprs_heard_screen = {
	.name = "aprs-heard", .flags = SF_LIST | SF_FIELD, .prefix = TRN(APRS_TITLE_HEARD, "Heard"),
	.hint = TRN(HINT_BACK, "Back"),
	.empty = TRN(APRS_EMPTY_NOTHING_HEARD, "Nothing heard yet"),
	.count = heard_count, .item = heard_item, .select = heard_select,
};

#if CONFIG_APRS_RX
enum { ST_MESSAGE, ST_MUTE, ST_RANGE, ST_HEARD, ST_PATH, ST_POS_AGE, ST_SPEED, ST_COURSE, ST_SYMBOL, ST_TEXT, ST_PACKETS, ST_COUNT };

// Resolve the rows to show from one station copy in one pass. Each row draw looks the station up again, so no copy
// of the engine's station table lives in the UI between draws.
static uint8_t station_rows(const aprs_station_t *s, uint8_t shown[ST_COUNT], uint32_t *m, uint16_t *deg)
{
	bool range = ui_svc_aprs_range(s, m, deg);
	uint8_t n = 0;
	for (uint8_t row = 0; row < ST_COUNT; row++) {
		if ((row == ST_MUTE && !ui_st.aprs_heard) ||	// the mute row with beacon alerts on only
		    (row == ST_RANGE && !range) ||
		    (row == ST_POS_AGE && (!s->has_pos || s->pos_ms == s->heard_ms)) ||
		    (row == ST_SPEED && (!s->has_pos || s->speed_kn == 0xFFFFu)) ||
		    (row == ST_COURSE && (!s->has_pos || s->course == 0xFFFFu)) ||
		    (row == ST_SYMBOL && (!s->sym_table || !s->sym_code)) ||
		    (row == ST_TEXT && !s->text[0])) {
			continue;
		}
		shown[n++] = row;
	}
	return n;
}

static uint16_t station_count(void)
{
	aprs_station_t s;
	if (!ui_svc_aprs_station_find(station_call, &s)) {
		return 2;
	}
	uint8_t shown[ST_COUNT];
	uint32_t m;
	uint16_t deg;
	return station_rows(&s, shown, &m, &deg);
}

static void station_item(uint16_t i, ui_item_t *it)
{
	aprs_station_t s;
	bool found = ui_svc_aprs_station_find(station_call, &s);
	if (i == 0) {
		str_copy(it->label, sizeof it->label, TR(WORD_MESSAGE, "Message"));
		return;
	}
	if (!found) {
		str_copy(it->label, sizeof it->label, TR(APRS_BODY_STATION_GONE, "No longer in list"));
		return;
	}
	sbuf_t b;
	sb_init(&b, it->value, sizeof it->value);
	const char *label = "";
	uint8_t shown[ST_COUNT];
	uint32_t m;
	uint16_t deg;
	uint8_t n = station_rows(&s, shown, &m, &deg);
	switch (i < n ? shown[i] : ST_COUNT) {
	case ST_MUTE:
		label = TR(APRS_LABEL_MONITOR, "Monitor");
		sb_str(&b, ui_svc_aprs_muted(s.call) ? TR(APRS_VALUE_MUTED, "Muted") : TR(VALUE_ON, "On"));
		break;
	case ST_RANGE:
		label = TR(APRS_LABEL_DISTANCE, TEXT_ALT_OPEN "Distance" TEXT_ALT_NEXT "Dist"
			TEXT_ALT_NEXT "" TEXT_ALT_CLOSE);
		sb_range(&b, m, deg);
		break;
	case ST_HEARD:
		label = TR(APRS_TITLE_HEARD, "Heard");
		ui_sb_age(it->value, sizeof it->value, ui_st.now_ms - s.heard_ms);
		break;
	case ST_PATH: label = s.direct ? TR(APRS_VALUE_DIRECT, "Direct") :
		TR(APRS_VALUE_VIA_DIGIPEATER, "Via digipeater"); break;
	case ST_POS_AGE:
		label = TR(APRS_LABEL_POSITION_AGE, TEXT_ALT_OPEN "Position age"
			TEXT_ALT_NEXT "Pos age" TEXT_ALT_CLOSE);
		ui_sb_age(it->value, sizeof it->value, ui_st.now_ms - s.pos_ms);
		break;
	case ST_SPEED:
		label = TR(LABEL_SPEED, "Speed");
		sb_u32(&b, ((uint32_t)s.speed_kn * 1852u + 500u) / 1000u, 1);
		sb_str(&b, " km/h");
		break;
	case ST_COURSE:
		label = TR(APRS_LABEL_COURSE, "Course");
		sb_u32(&b, s.course, 1);
		sb_str(&b, GLYPH_DEGREE " ");
		sb_compass(&b, s.course);
		break;
	case ST_SYMBOL:
		label = TR(APRS_LABEL_SYMBOL, "Symbol");
		sb_chr(&b, s.sym_table);
		sb_chr(&b, s.sym_code);
		break;
	case ST_TEXT:
		label = s.text;
		it->flags |= UI_ITEM_PREVIEW;
		break;
	case ST_PACKETS:
		label = TR(APRS_LABEL_PACKETS, "Packets");
		sb_u32(&b, s.count, 1);
		break;
	default: break;
	}
	str_copy(it->label, sizeof it->label, label);
}

static const char *station_title(void) { return station_call; }
static void station_select(uint16_t i, bool hold)
{
	(void)hold;
	if (i == 0) {
		ui_aprs_compose(station_call);
		return;
	}
	aprs_station_t s;
	uint8_t shown[ST_COUNT];
	uint32_t m;
	uint16_t deg;
	if (!ui_svc_aprs_station_find(station_call, &s) || i >= station_rows(&s, shown, &m, &deg) || shown[i] != ST_MUTE)
		return;
	bool mute = !ui_svc_aprs_muted(s.call);
	if (!ui_svc_aprs_mute_set(s.call, mute))
		ui_toast(TR(APRS_TOAST_MUTE_FULL, "Couldn't save: mute list full?"));
	else
		ui_toast(mute ? TR(APRS_TOAST_MUTED, "Muted in Monitor Mode") : TR(APRS_TOAST_UNMUTED, "Unmuted in Monitor Mode"));
	ui_dirty();
}
#else
static uint16_t station_count(void) { return 1; }
static void station_item(uint16_t i, ui_item_t *it)
{
	(void)i;
	str_copy(it->label, sizeof it->label, TR(WORD_MESSAGE, "Message"));
}
static const char *station_title(void)
{
	static char call[AX25_CALL_LEN + 4];
	aprs_station_t s;
	if (!ui_svc_aprs_station((uint8_t)ui_frame()->arg, &s))
		return "";
	str_copy(call, sizeof call, s.call);
	return call;
}
static void station_select(uint16_t i, bool hold)
{
	(void)i; (void)hold;
	aprs_station_t s;
	if (ui_svc_aprs_station((uint8_t)ui_frame()->arg, &s))
		ui_aprs_compose(s.call);
}
#endif
const ui_scr_def_t ui_aprs_station_screen = {
	.name = "aprs-station", .flags = SF_LIST | SF_FIELD, .prefix = TRN(APRS_TITLE_HEARD, "Heard"),
	.hint = TRN(HINT_OK_CHOOSE_BACK, "OK choose  Back"),
	.count = station_count, .item = station_item, .select = station_select, .title = station_title,
};

// --- The packet log and a packet's page (Monitor Mode's popup) ---


static ui_aprs_packet_t pkt;		// the page's packet, and a row's (one at a time: the UI task's stack is small)
static uint32_t pkt_serial;		// the page's packet (the log's serial, stable while new ones come in)
static uint32_t pkt_opened_ms;		// when the popup opened (ui_aprs_popup_due)
static uint16_t pkt_first, pkt_max;	// the page's first line shown, its largest

static const char *type_name(uint8_t type)
{
	switch (type) {
	case APRS_T_POSITION: return TR(APRS_TYPE_POSITION, "Position");
	case APRS_T_MICE: return tr(TRX(APRS_TYPE_MICE, "Mic-E"));
	case APRS_T_OBJECT: return TR(APRS_TYPE_OBJECT, "Object");
	case APRS_T_ITEM: return TR(APRS_TYPE_ITEM, "Item");
	case APRS_T_STATUS: return TR(APRS_TYPE_STATUS, "Status");
	case APRS_T_MESSAGE: return TR(WORD_MESSAGE, "Message");
	case APRS_T_THIRD_PARTY: return TR(APRS_TYPE_THIRD_PARTY, "Third party");
	case APRS_T_QUERY: return TR(APRS_TYPE_QUERY, "Query");
	case APRS_T_WEATHER: return TR(APRS_TYPE_WEATHER, "Weather");
	case APRS_T_TELEMETRY: return TR(APRS_TYPE_TELEMETRY, "Telemetry");
	default: return TR(APRS_TYPE_OTHER, "Other");
	}
}

static uint8_t pos_fmt(void)
{
	int32_t f = ui_svc_setting_get(UI_SET_POS_FORMAT);
	return f >= 0 && f < POS_FMT_COUNT ? (uint8_t)f : POS_FMT_DEGREES;
}

// The page: who and what, how far and which way, where, the text, the path, then the packet as heard
static const char *packet_text(void)
{
	static char t[720];
	if (!ui_svc_aprs_log(0, pkt_serial, &pkt))
		return TR(APRS_BODY_PACKET_GONE, "No longer in the log");
	sbuf_t b;
	sb_init(&b, t, sizeof t);
	sb_str(&b, TR(APRS_LINE_FROM, "From: "));
	sb_str(&b, pkt.call);
	sb_str(&b, "\n");
	sb_str(&b, TR(APRS_LINE_TYPE, "Type: "));
	sb_str(&b, type_name(pkt.type));
	if ((pkt.type == APRS_T_OBJECT || pkt.type == APRS_T_ITEM) && pkt.name[0]) {
		sb_chr(&b, ' ');
		sb_str(&b, pkt.name);
		if (pkt.killed)
			sb_str(&b, TR(APRS_BODY_KILLED, " (removed)"));
	}
	sb_str(&b, "\n");
	sb_str(&b, TR(APRS_LINE_HEARD, "Heard: "));
	sb_age_long(&b, ui_st.now_ms - pkt.ms);
	sb_str(&b, pkt.direct ? TR(APRS_BODY_DIRECT, ", direct") : TR(APRS_BODY_VIA_DIGI, ", via digipeater"));
	sb_str(&b, "\n");
	if (pkt.has_pos) {
		if (pkt.range_ok) {
			sb_str(&b, TR(APRS_LINE_DISTANCE, "Distance: "));
			sb_range(&b, pkt.range_m, pkt.bearing);
			sb_str(&b, "\n");
			sb_str(&b, TR(APRS_LINE_BEARING, "Bearing: "));
			sb_u32(&b, pkt.bearing, 1);
			sb_str(&b, GLYPH_DEGREE " ");
			sb_compass(&b, pkt.bearing);
			sb_str(&b, "\n");
		} else {
			sb_str(&b, TR(APRS_LINE_DISTANCE_UNKNOWN, "Distance: no position of ours"));
			sb_str(&b, "\n");
		}
		sb_str(&b, TR(APRS_LINE_POSITION, "Position: "));
		uint8_t pf = pos_fmt();	// Settings > Location > Position format
		sb_position(&b, pkt.lat, 'N', 'S', pf);
		sb_chr(&b, pf == POS_FMT_DEGREES || pf == POS_FMT_GRID ? ' ' : '\n');	// the longer forms: a line each
		sb_position(&b, pkt.lon, 'E', 'W', pf);
		sb_str(&b, "\n");
		bool wx = pkt.type == APRS_T_WEATHER;	// its extension is the wind, shown at the page's top
		if (pkt.speed_kn != APRS_SPEED_NONE && !wx) {
			sb_str(&b, TR(APRS_LINE_SPEED, "Speed: "));
			sb_u32(&b, ((uint32_t)pkt.speed_kn * 1852u + 500u) / 1000u, 1);
			sb_str(&b, " km/h\n");
		}
		if (pkt.course != APRS_COURSE_NONE && !wx) {
			sb_str(&b, TR(APRS_LINE_COURSE, "Course: "));
			sb_u32(&b, pkt.course, 1);
			sb_str(&b, GLYPH_DEGREE " ");
			sb_compass(&b, pkt.course);
			sb_str(&b, "\n");
		}
		if (pkt.alt_m != APRS_ALT_NONE) {
			sb_str(&b, TR(APRS_LINE_ALTITUDE, "Altitude: "));
			sb_i32(&b, pkt.alt_m);
			sb_str(&b, " m\n");
		}
		if (pkt.sym_table && pkt.sym_code) {
			sb_str(&b, TR(APRS_LINE_SYMBOL, "Symbol: "));
			sb_chr(&b, pkt.sym_table);
			sb_chr(&b, pkt.sym_code);
			sb_str(&b, "\n");
		}
	}
	if (pkt.type == APRS_T_MESSAGE) {
		sb_str(&b, TR(APRS_LINE_TO, "To: "));
		sb_str(&b, pkt.addressee);
		sb_str(&b, "\n");
		if (pkt.ack || pkt.rej) {
			sb_str(&b, pkt.ack ? TR(APRS_LINE_ACK, "Ack: ") : TR(APRS_LINE_REJ, "Reject: "));
			sb_str(&b, pkt.msgno);
			sb_str(&b, "\n");
		} else {
			sb_str(&b, TR(APRS_LINE_MESSAGE, "Message: "));
			sb_str(&b, pkt.text);
			sb_str(&b, "\n");
		}
	} else if (pkt.text[0]) {
		sb_str(&b, pkt.type == APRS_T_STATUS ? TR(APRS_LINE_STATUS, "Status: ") : TR(APRS_LINE_COMMENT, "Comment: "));
		sb_str(&b, pkt.text);
		sb_str(&b, "\n");
	}
	sb_str(&b, TR(APRS_LINE_PATH, "Path: "));
	sb_str(&b, pkt.path[0] ? pkt.path : TR(APRS_VALUE_NONE_DIRECT, "none"));
	sb_str(&b, "\n");
	sb_str(&b, TR(APRS_LINE_RAW, "Raw:"));
	sb_str(&b, "\n");
	sb_str(&b, pkt.raw);
	return t;
}

static void packet_enter(void)
{
	pkt_first = 0;
}

// The compass at the page's top: the sender, how far and which way, and an arrow on a compass card pointing at it
// (north up). The packet's own position, else the station's last one (a message carries none)
// A weather station's report shows its weather there in place of the compass
static struct {
	bool on, last;		// a range to show; from the station's last position, not this packet
	bool wx;		// a weather report with a field to show
	uint32_t m;
	uint16_t deg;
} head;
static aprs_wx_t head_wx;

// The report's fields: after its position (the comment), or from the info field of one without a position
static bool wx_find(void)
{
	if (pkt.type != APRS_T_WEATHER)
		return false;
	if (pkt.has_pos)
		return aprs_wx_parse(pkt.text, strlen(pkt.text), false, &head_wx);
	const char *info = strchr(pkt.raw, ':');
	return info != NULL && aprs_wx_parse(info + 1, strlen(info + 1), true, &head_wx);
}

static void head_find(void)
{
	head.wx = wx_find();
	head.on = pkt.range_ok;
	head.last = false;
	head.m = pkt.range_m;
	head.deg = pkt.bearing;
	if (!head.on && pkt.call[0]) {
		static aprs_station_t st;	// the UI task's stack is small
		uint32_t m;
		uint16_t deg;
		if (ui_svc_aprs_station_find(pkt.call, &st) && ui_svc_aprs_range(&st, &m, &deg)) {
			head = (typeof(head)){ true, true, head.wx, m, deg };
		}
	}
}

// sin x 256 of a whole degree, from a 6 degree table (as the GPS sky view's)
static int isin(int deg)
{
	static const uint16_t q[16] = { 0, 27, 53, 79, 104, 128, 150, 171, 190, 207, 222, 234, 243, 250, 255, 256 };
	deg %= 360;
	if (deg < 0)
		deg += 360;
	int sign = deg >= 180 ? -1 : 1;
	deg %= 180;
	if (deg > 90)
		deg = 180 - deg;
	int i = deg / 6, r = deg % 6;
	return sign * (q[i] + (i < 15 ? (q[i + 1] - q[i]) * r / 6 : 0));
}

static void ring(int cx, int cy, int r, color_t c)
{
	int x = r, y = 0, e = 1 - r;
	while (x >= y) {
		gfx_pixel(cx + x, cy + y, c); gfx_pixel(cx - x, cy + y, c);
		gfx_pixel(cx + x, cy - y, c); gfx_pixel(cx - x, cy - y, c);
		gfx_pixel(cx + y, cy + x, c); gfx_pixel(cx - y, cy + x, c);
		gfx_pixel(cx + y, cy - x, c); gfx_pixel(cx - y, cy - x, c);
		y++;
		if (e < 0) {
			e += 2 * y + 1;
		} else {
			x--;
			e += 2 * (y - x) + 1;
		}
	}
}

// A filled triangle, row by row
static void tri(int x0, int y0, int x1, int y1, int x2, int y2, color_t c)
{
	int lo = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
	int hi = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
	const int px[3] = { x0, x1, x2 }, py[3] = { y0, y1, y2 };
	for (int y = lo; y <= hi; y++) {
		int a = 32767, b = -32768;
		for (int k = 0; k < 3; k++) {
			int ax = px[k], ay = py[k], bx = px[(k + 1) % 3], by = py[(k + 1) % 3];
			if ((y < ay && y < by) || (y > ay && y > by))
				continue;
			int x = ay == by ? (ax < bx ? ax : bx) : ax + (bx - ax) * (y - ay) / (by - ay);
			int x2b = ay == by ? (ax > bx ? ax : bx) : x;
			if (x < a)
				a = x;
			if (x2b > b)
				b = x2b;
		}
		if (a <= b)
			gfx_fill(a, y, b - a + 1, 1, c);
	}
}

// The compass card at the page's right
static void head_card(int y, int h, const font_t *pf)
{
	int w = gfx_width();
	int r = (h - pf->h) / 2 - 1;	// the points sit on the ring: room for half a letter above and below
	if (r > w / 4)
		r = w / 4;
	int cx = w - r - pf->w / 2 - 2, cy = y + h / 2;
	// the card: a ring, the four points on it (north stands out), the arrow from the middle towards the station
	ring(cx, cy, r, ui_col.line);
	ring(cx, cy, r - 1, ui_col.line);
	static const char *const pts[4] = { "N", "E", "S", "W" };
	for (int k = 0; k < 4; k++) {
		int px = cx + (k == 1 ? r : k == 3 ? -r : 0), py = cy + (k == 0 ? -r : k == 2 ? r : 0);
		int tw = gfx_text_width(pf, pts[k]);
		gfx_fill(px - tw / 2 - 1, py - pf->h / 2, tw + 2, pf->h, ui_col.bg);
		gfx_text(pf, px - tw / 2, py - pf->h / 2, pts[k], k == 0 ? ui_col.warn : ui_col.fg);
	}
	int a = r - 4;	// the arrow nearly to the ring (a point letter may cover its tip only on that point)
	int s = isin(head.deg), c = isin(head.deg + 90);
	int tx = cx + a * s / 256, ty = cy - a * c / 256;
	int b = a * 5 / 10;
	int s1 = isin(head.deg + 145), c1 = isin(head.deg + 235), s2 = isin(head.deg + 215), c2 = isin(head.deg + 305);
	int lx = cx + b * s1 / 256, ly = cy - b * c1 / 256, rx = cx + b * s2 / 256, ry = cy - b * c2 / 256;
	tri(tx, ty, lx, ly, cx, cy, ui_col.fg);
	tri(tx, ty, rx, ry, cx, cy, gfx_bpp() == 1 ? ui_col.fg : ui_col.dim);	// a shaded half, as a needle
}

// The weather, right aligned in up to four lines: temperature and humidity, wind and gust, pressure, rain in the last
// hour (else since midnight, else in 24 hours), each only with a value. In the report's units, as stations send them
static void wx_draw(int y, int h, const font_t *pf)
{
	const aprs_wx_t *w = &head_wx;
	char lines[4][16];
	int n = 0;
	sbuf_t sb;
	if (w->temp_f != APRS_WX_NONE || w->humidity != APRS_WX_NONE) {
		sb_init(&sb, lines[n], sizeof lines[n]);
		if (w->temp_f != APRS_WX_NONE) {
			sb_i32(&sb, w->temp_f);
			sb_str(&sb, GLYPH_DEGREE "F");
		}
		if (w->humidity != APRS_WX_NONE) {
			if (w->temp_f != APRS_WX_NONE)
				sb_chr(&sb, ' ');
			sb_u32(&sb, (uint32_t)w->humidity, 1);
			sb_chr(&sb, '%');
		}
		n++;
	}
	if (w->wind_mph != APRS_WX_NONE || w->gust_mph != APRS_WX_NONE) {
		sb_init(&sb, lines[n], sizeof lines[n]);
		if (w->wind_dir != APRS_WX_NONE && w->wind_mph != 0) {
			sb_compass(&sb, (uint16_t)(w->wind_dir % 360));
			sb_chr(&sb, ' ');
		}
		sb_u32(&sb, w->wind_mph != APRS_WX_NONE ? (uint32_t)w->wind_mph : 0u, 1);
		if (w->gust_mph != APRS_WX_NONE && w->gust_mph > w->wind_mph) {
			sb_chr(&sb, 'G');
			sb_u32(&sb, (uint32_t)w->gust_mph, 1);
		}
		sb_str(&sb, " mph");
		n++;
	}
	if (w->pressure10 != 0) {
		sb_init(&sb, lines[n], sizeof lines[n]);
		sb_u32(&sb, (uint32_t)(w->pressure10 / 10), 1);
		sb_chr(&sb, '.');
		sb_u32(&sb, (uint32_t)(w->pressure10 % 10), 1);
		sb_str(&sb, " hPa");
		n++;
	}
	int16_t rain = w->rain_1h != APRS_WX_NONE ? w->rain_1h : w->rain_midnight != APRS_WX_NONE ? w->rain_midnight :
		       w->rain_24h;
	if (rain != APRS_WX_NONE && n < 4) {
		sb_init(&sb, lines[n], sizeof lines[n]);
		sb_str(&sb, TR(APRS_WX_RAIN, "Rain "));
		sb_u32(&sb, (uint32_t)(rain < 0 ? 0 : rain) / 100u, 1);
		sb_chr(&sb, '.');
		sb_u32(&sb, (uint32_t)(rain < 0 ? 0 : rain) % 100u, 2);
		sb_chr(&sb, '"');
		n++;
	}
	int lh = pf->h + 1, ty = y + (h - n * lh) / 2;
	for (int i = 0; i < n; i++) {
		int tw = gfx_text_width(pf, lines[i]);
		gfx_text(pf, gfx_width() - tw - 2, ty + i * lh, lines[i], i == 0 ? ui_col.fg : ui_col.dim);
	}
}

static void head_draw(int y, int h)
{
	const ui_layout_t *L = &ui_layout;
	const font_t *f = L->medium != NULL ? L->medium : L->small, *t = L->tiny, *pf = L->small != NULL ? L->small : t;
	if (head.wx) {
		wx_draw(y, h, pf);
	} else {
		head_card(y, h, pf);
	}
	// beside it: who, how far, which way
	char line[24];
	sbuf_t sb;
	int x = 2, nrow = head.on ? 4 : 2, ty0 = y + (h - nrow * f->h) / 2;
	if (ty0 < y)
		ty0 = y;
	gfx_text(f, x, ty0, pkt.call, ui_col.fg);
	if (head.on) {
		sb_init(&sb, line, sizeof line);
		sb_range(&sb, head.m, head.deg);
		char *sp = strrchr(line, ' ');	// the distance alone: the bearing has its own line
		if (sp != NULL)
			*sp = '\0';
		gfx_text(f, x, ty0 + f->h, line, ui_col.fg);
		sb_init(&sb, line, sizeof line);
		sb_u32(&sb, head.deg, 1);
		sb_str(&sb, GLYPH_DEGREE " ");
		sb_compass(&sb, head.deg);
		gfx_text(f, x, ty0 + 2 * f->h, line, ui_col.fg);
	}
	gfx_text(t, x, ty0 + (nrow - 1) * f->h + (f->h - t->h) / 2,
		 head.last ? TR(APRS_HEAD_LAST_POS, "last position") : type_name(pkt.type), ui_col.dim);
}


// A message to the packet's sender: our callsign set, a sender that isn't us
static bool packet_reply_ok(void)
{
	aprs_view_t v;
	return pkt.call[0] != '\0' && ui_svc_aprs_view(&v) && v.call[0] != '\0' && strcmp(v.call, pkt.call) != 0;
}

static void packet_draw(void)
{
	const char *text = packet_text();	// reads the packet
	head_find();
	const ui_layout_t *L = &ui_layout;
	const font_t *f = L->medium != NULL ? L->medium : L->small;
	pkt_max = (uint16_t)ui_draw_text_page_big(ui_view(), &ui_st, TR(APRS_TITLE_PACKET, "Packet"), text,
		&pkt_first, true, true, head.on || head.wx ? 4 * f->h : 0, head_draw);
	if (packet_reply_ok())	// # sends the station a message
		ui_draw_bottom(&ui_st, pkt_max > 0 ? TR(APRS_PKT_HINT_MORE_REPLY, "Up/Dn more  # reply") :
			TR(APRS_PKT_HINT_REPLY, "# reply  Back"));
}

static bool packet_key(const input_event_t *ev)
{
	if (ev->action == ACT_CONTEXT && ev->gesture == GESTURE_PRESS) {
		if (packet_reply_ok())
			ui_aprs_compose(pkt.call);
		return true;
	}
	int dir = ev->action == ACT_NAV_UP ? -1 : ev->action == ACT_NAV_DOWN ? 1 :
		ev->action == ACT_ENC_STEP ? (ev->value > 0 ? 1 : -1) : 0;
	if (dir == 0 || (ev->gesture != GESTURE_PRESS && ev->gesture != GESTURE_REPEAT && ev->gesture != GESTURE_LONG &&
			ev->action != ACT_ENC_STEP))
		return false;
	int n = ev->action == ACT_ENC_STEP ? (ev->value < 0 ? -ev->value : ev->value) : 1;
	int f = pkt_first + dir * n;
	pkt_first = (uint16_t)(f < 0 ? 0 : f > pkt_max ? pkt_max : f);
	ui_dirty();
	return true;
}

// A row, so PTT has nothing to call here; Menu is Back's twin: the page is only read
static uint16_t packet_count(void) { return 1; }

const ui_scr_def_t ui_aprs_packet_screen = {
	.name = "aprs-packet", .flags = SF_FIELD | SF_NO_STRIP, .key = packet_key, .draw = packet_draw,
	.enter = packet_enter, .count = packet_count,
};

void ui_aprs_show_packet(uint32_t serial, bool popup)
{
	pkt_serial = serial;
	pkt_first = 0;
	pkt_opened_ms = ui_st.now_ms;
	if (ui_frame()->scr == SCR_APRS_PACKET) {
		ui_frame()->arg = popup ? 1u : 0u;	// a newer packet takes the open page's place
		ui_dirty();
		return;
	}
	ui_push(SCR_APRS_PACKET, popup ? 1u : 0u);
}

bool ui_aprs_popup_due(uint32_t now_ms, uint32_t last_key_ms)
{
	if (ui_frame()->scr != SCR_APRS_PACKET || ui_frame()->arg != 1u)
		return false;
	int32_t secs = ui_svc_setting_get(UI_SET_APRS_POPUP_S);
	if (secs <= 0 || secs >= (int32_t)SETTINGS_APRS_POPUP_UNTIL)
		return false;
	uint32_t open = now_ms - pkt_opened_ms, idle = now_ms - last_key_ms;	// a key since it opened reads on
	if ((int32_t)idle >= 0 && idle < open)
		open = idle;
	return open >= (uint32_t)secs * 1000u;
}

// The packet log: the last packets heard, newest first, each its sender and kind; OK opens its page
static uint16_t log_count(void) { return ui_svc_aprs_log_count(); }

static void log_item(uint16_t i, ui_item_t *it)
{
	if (!ui_svc_aprs_log((uint8_t)i, 0, &pkt))
		return;
	sbuf_t b;
	sb_init(&b, it->label, sizeof it->label);
	sb_str(&b, pkt.call);
	sb_chr(&b, ' ');
	sb_str(&b, pkt.type == APRS_T_MESSAGE ? TR(APRS_ROW_MSG, "msg") : type_name(pkt.type));
	ui_sb_age(it->value, sizeof it->value, ui_st.now_ms - pkt.ms);
	if (!pkt.direct)
		it->flags |= UI_ITEM_TEMP;
}

static void log_select(uint16_t i, bool hold)
{
	(void)hold;
	if (ui_svc_aprs_log((uint8_t)i, 0, &pkt))
		ui_aprs_show_packet(pkt.serial, false);
}

const ui_scr_def_t ui_aprs_log_screen = {
	.name = "aprs-log", .flags = SF_LIST | SF_FIELD, .prefix = TRN(APRS_TITLE_PACKET_LOG, "Packet log"),
	.hint = TRN(HINT_OK_CHOOSE_BACK, "OK choose  Back"),
	.empty = TRN(APRS_EMPTY_NOTHING_HEARD, "Nothing heard yet"),
	.count = log_count, .item = log_item, .select = log_select,
};
