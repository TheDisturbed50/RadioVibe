// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The ui_svc.h calls storage-cps answers (docs/spec/settings-store.md, core/codeplug editing):
//   - settings: each UI setting is read from where it is kept across power cycles. The radio core's own settings
//     (key tones, tone volume, TX timeout, backlight time, battery saver) from radio_get_settings, which the radio
//     core saves and restores itself (ui_svc_apply sends changes there); the preferences in settings_t (brightness,
//     default squelch, hotspot allowed) directly; the DMR data service's answers (radio check, call alert, LRRP) from
//     its settings, which the radio core saves; the UI's own (reply window, mic gain, auto lock, key timing, GPS
//     options) from their settings_t fields; the position settings from the position service, which saves them.
//     Settings nobody stores yet stay in the stub's RAM table.
//   - save to channel, the permanent talk target and the factory reset: the UI task only takes a copy of what to
//     write and hands a job to the housekeeping task (storage_job_post), so the UI never waits for a flash erase. The
//     channel is written with codeplug_set_channel; the radio core re-reads it when codeplug_serial() changes. A job
//     that fails tells the UI with a UI_EV_SAVE_FAILED event (a toast).
#include <string.h>
#include "board.h"
#include "ui_svc.h"
#include "ui_setkeys.h"
#include "fmt.h"	// POS_FMT_*
#include "i18n.h"
#include "radio/radio.h"
#include "settings/settings.h"
#include "radio/ref_trim.h"
#include "storage/storage.h"
#include "codeplug/codeplug_kv.h"
#include "crash/crash.h"
#include "codeplug/codeplug.h"
#include "codeplug/codeplug_kv.h"
#include "radio/radio_keys.h"
#include "dmr/dmr_emergency.h"	// the emergency tone (Settings > Sound); stubs without CONFIG_DMR_EMERGENCY
#include "hal_time.h"
#include "config.h"
#if CONFIG_SCAN && CONFIG_DUAL_WATCH
#include "radio/dual_power.h"
#include "radio/scan.h"
#endif
#if CONFIG_BT
#include "bt/bt.h"
#endif
#if CONFIG_HOSTLINK
#include "hostlink/hostlink.h"
#endif
#if CONFIG_DMR_DATA_CORE
#include "dmr/dmr_data_api.h"
#endif
#if CONFIG_TFTP
#include "net/tftp_codeplug.h"
#endif
#if CONFIG_ZONE_SHARE
#include "dmr/zone_share_api.h"
#endif
#if CONFIG_DMR_AES
#include "codeplug/codeplug_records.h"
#include "dmr/dmrAes.h"
#endif
#if CONFIG_DMR_PRIVACY
#include "dmr/dmrPrivacy.h"
#endif
#if CONFIG_POSITION
#include "position/position.h"
#endif
#include "codeplug/codeplug_tag.h"
#if CONFIG_P25
#include "p25/p25_codeplug.h"
#include "radio/radio_p25.h"
#endif
#if CONFIG_NXDN
#include "nxdn/nxdn_codeplug.h"
#include "radio/radio_nxdn.h"
#endif
#if CONFIG_YSF
#include "ysf/ysf_codeplug.h"
#include "radio/radio_ysf.h"
#endif
#if CONFIG_KEY_ASSIGN
#include "input/input.h"
#include "input/input_engine.h"
#include "input/keyassign.h"
#endif

// The crash report's target is a contact number in 11 spare bits (settings.h)
#if CONFIG_CRASH_REPORT
_Static_assert(CODEPLUG_CONTACTS_MAX <= 0x7FF, "the crash report's target doesn't fit settings_crash_contact");
#endif

uint32_t ui_svc_feat_storage(void)
{
	return UI_FEAT_SAVE_CHANNEL | UI_FEAT_FACTORY_RESET;
}

static uint16_t clamp16(int32_t v, int32_t lo, int32_t hi)
{
	return (uint16_t)(v < lo ? lo : v > hi ? hi : v);
}

// The UI's on / off settings kept as settings_t.ui_flags bits (0: not one of them)
static uint8_t ui_flag(uint8_t id)
{
	switch (id) {
	case UI_SET_LARGE_TEXT: return SETTINGS_UI_LARGE_TEXT;
	case UI_SET_HINTS: return SETTINGS_UI_HINTS;
	case UI_SET_MESSAGE_TONE: return SETTINGS_UI_MESSAGE_TONE;
	case UI_SET_ALIAS_SHOW: return SETTINGS_UI_ALIAS;
	case UI_SET_PTT_LOCKED: return SETTINGS_UI_PTT_LOCKED;
	case UI_SET_HEAR_ALL_DEFAULT: return SETTINGS_UI_HEAR_ALL;
#if CONFIG_DUAL_WATCH
	case UI_SET_DUAL_TALK_BACK: return SETTINGS_UI_DUAL_TALK_BACK;
#endif
	default: return 0;
	}
}

radio_view_t ui_svc_view;	// ui_svc.h

#if CONFIG_DMR_PRIVACY
// Privacy key slot 1 (settings-store.md 3.1), typed in on the radio. While privacy is on, the radio core holds the
// key in use and writes it back to slot 1 itself, so it gets the new one too (type off turns privacy off)
static void privacy_store(uint8_t type, uint32_t key)
{
	if (type >= DMR_PRIVACY_NUM_TYPES) {
		type = DMR_PRIVACY_OFF;
	}
	if (type == DMR_PRIVACY_MOTOROLA_BP && (key < 1 || key > 255)) {
		key = key == 0 ? 1 : 255;
	}
	key &= 0xFFFFu;
	settings_t *st = settings_begin();
	st->privacy_type[0] = type;
	st->privacy_key[0] = type != DMR_PRIVACY_OFF ? key : 0;
	if (type == DMR_PRIVACY_OFF && st->privacy_active == 1) {
		st->privacy_active = 0;
	}
	settings_end(hal_millis());
	radio_get_view(&ui_svc_view);
	if (ui_svc_view.dmr.privacy) {
		radio_req_dmr_privacy(type, (uint16_t)key);
	}
}
#endif

#if CONFIG_KEY_ASSIGN
static int32_t key_get(uint8_t id);
static bool key_set(uint8_t id, int32_t value);
#endif

#if CONFIG_DMR
static bool dmr_id_post(uint32_t id);	// a job: the codeplug write is the housekeeping task's
#endif
// The settings area's key of a Settings > Sound tone row (radio_keys.h radio_tone_rows)
static uint16_t tone_row_key(uint8_t id)
{
	return id == UI_SET_CALL_END_TONE ? CODEPLUG_KEY_CALL_END_TONE : id == UI_SET_TOT_WARN_TONE ? CODEPLUG_KEY_TOT_WARN_TONE :
		id == UI_SET_BATTERY_TONE ? CODEPLUG_KEY_BATTERY_TONE : CODEPLUG_KEY_TX_DENY_TONE;
}
static bool tone_post(uint16_t key, bool on);
#if CONFIG_SIG_TONES
static bool sig_post(uint8_t id, int32_t value);	// a job: the record's write is the housekeeping task's
#endif
#if CONFIG_DMR_DATA_CORE
// The menu row of a setting kept as a key of the settings area (radio_keys.h), else 0
static uint16_t data_row_key(uint8_t id)
{
	return id == UI_SET_ARS_SERVER ? CODEPLUG_KEY_ARS_SERVER : id == UI_SET_IP_GATEWAY ? CODEPLUG_KEY_IP_GATEWAY : 0;
}
static bool data_id_post(uint16_t key, uint32_t id);	// a job too: the key's write is the housekeeping task's
#endif

// The settings the radio core holds (radio_get_settings), apart from those read from flash below: two functions, so
// the radio_settings_t of this one is not on the stack under the latter's structs (the static stack check). INT32_MIN: not
// one of these
static __attribute__((noinline)) int32_t setting_get_radio(uint8_t id)
{
	radio_settings_t rs;
	switch (id) {
	case UI_SET_KEY_TONES:
	case UI_SET_TONE_VOLUME:
	case UI_SET_TPT_VOLUME:
	case UI_SET_TOT_S:
	case UI_SET_BACKLIGHT_S:
	case UI_SET_BATTERY_SAVER:
	case UI_SET_TONE_MONITOR:
	case UI_SET_SAVER_DEEP:
		radio_get_settings(&rs);
		if (id == UI_SET_KEY_TONES)
			return rs.key_beep;
		if (id == UI_SET_SAVER_DEEP)
			return rs.rx_save_deep;
		if (id == UI_SET_TONE_MONITOR)
			return rs.tone_monitor;
		if (id == UI_SET_TONE_VOLUME)
			return (rs.beep_level + 5) / 10;
		if (id == UI_SET_TPT_VOLUME)
			return rs.tpt_level > 100 ? -1 : (rs.tpt_level + 5) / 10;
		if (id == UI_SET_TOT_S)
			return rs.tot_s;
		if (id == UI_SET_BACKLIGHT_S)	// < 0: dims, never goes off
			return rs.backlight_off_s == 0 && rs.backlight_dim_s != 0 ? -(int32_t)rs.backlight_dim_s
										    : rs.backlight_dim_s;
		return rs.rx_save;	// 0 off, 1-3: asleep x1, x2, x4 (Low, Medium, High)
	case UI_SET_REPLY_S:
		radio_get_settings(&rs);
		return ui_svc_reply_shown(&rs);
#if CONFIG_SFR
	case UI_SET_SFR_RX:
		radio_get_settings(&rs);
		return rs.sfr_rx;
#endif
#if CONFIG_SFR
	case UI_SET_SFR_CWID:
		radio_get_settings(&rs);
		return rs.sfr_cwid;
#endif
#if CONFIG_DUAL_WATCH
	case UI_SET_DUAL_DELAY_MS:
		radio_get_settings(&rs);
		return rs.dual_delay_ms;
#endif
#if CONFIG_BCAST_FM
	case UI_SET_BCAST_STEP:
		radio_get_settings(&rs);
		return rs.bcast_step == RADIO_BCAST_STEP_100 ? 100 : 200;
#endif
	case UI_SET_TALK_PERMIT:
	case UI_SET_SCAN_TONE:
		radio_get_settings(&rs);
		return id == UI_SET_TALK_PERMIT ? rs.talk_permit : rs.scan_beep;
#if CONFIG_SIG_TONES
	case UI_SET_SIG_DMR ... UI_SET_SIG_DMR_LAST:
		radio_get_settings(&rs);
		return rs.sig_dmr[id - UI_SET_SIG_DMR];
	case UI_SET_SIG_FM ... UI_SET_SIG_FM_LAST:
		radio_get_settings(&rs);
		return rs.sig_fm[id - UI_SET_SIG_FM];
	case UI_SET_SIG_HZ ... UI_SET_SIG_HZ_LAST:
		radio_get_settings(&rs);
		return rs.sig_hz[(id - UI_SET_SIG_HZ) / SIG_STEPS][(id - UI_SET_SIG_HZ) % SIG_STEPS];
	case UI_SET_SIG_MS ... UI_SET_SIG_MS_LAST:
		radio_get_settings(&rs);
		return (int32_t)rs.sig_ms[(id - UI_SET_SIG_MS) / SIG_STEPS][(id - UI_SET_SIG_MS) % SIG_STEPS] * 10;
#endif
	case UI_SET_CALL_END_TONE:
	case UI_SET_TOT_WARN_TONE:
	case UI_SET_BATTERY_TONE:
	case UI_SET_TX_DENY_TONE: {
		// The keys' bits come from the radio core (no flash read here, which sat on the radio and UI tasks' deepest
		// paths)
		radio_get_settings(&rs);
		int row = radio_tone_row(tone_row_key(id));
		return row < 0 || (rs.tones_off >> row & 1u) == 0;
	}
#if CONFIG_DMR_ROAMING
	case UI_SET_ROAM_SURVEY:
	case UI_SET_ROAM_BEACON_S:
	case UI_SET_ROAM_BEACON_LEN:
	case UI_SET_ROAM_PROBE:
		radio_get_settings(&rs);
		return id == UI_SET_ROAM_SURVEY ? rs.roam_survey : id == UI_SET_ROAM_BEACON_S ? rs.roam_beacon_s :
			id == UI_SET_ROAM_BEACON_LEN ? rs.roam_beacon_len_s : rs.roam_probe;
#endif
	default:
		return INT32_MIN;
	}
}

// A setting kept in settings_t. Each case reads just its field (SETTINGS_FIELD): a whole settings_t on this frame once
// made it one of the deepest on the radio, UI and host tasks' paths (docs/dev/stack-check.md)
static __attribute__((noinline)) int32_t setting_get_flash(uint8_t id)
{
	switch (id) {
	case UI_SET_VOLUME:
		return radio_volume_step(SETTINGS_FIELD(volume));
	case UI_SET_KNOB_WHEN_LOCKED:
		return (SETTINGS_FIELD(sound_flags) & SETTINGS_KNOB_LOCK) == 0;	// stored as the lock, shown as the knob working
	case UI_SET_FONT:
		return SETTINGS_FIELD(ui_font);
	case UI_SET_BG_MODE:
		return SETTINGS_FIELD(bg_mode);
	case UI_SET_BG_COLOR:
		return (int16_t)SETTINGS_FIELD(bg_color);
	case UI_SET_BG_DIM:
		return SETTINGS_FIELD(bg_dim);
	case UI_SET_SCANLINES: {
		uint8_t m = (uint8_t)((SETTINGS_FIELD(sound_flags) & SETTINGS_SCAN_MASK) >> SETTINGS_SCAN_SHIFT);
		return m == SETTINGS_SCAN_AUTO ? SETTINGS_SCAN_OFF : m;	// Auto, an older record's: Off
	}
	case UI_SET_CLOCK:
		return (SETTINGS_FIELD(clock_mode) & SETTINGS_CLOCK_FORMAT) == SETTINGS_CLOCK_24H ? SETTINGS_CLOCK_24H :
		       SETTINGS_CLOCK_12H;
	case UI_SET_CLOCK_SHOW: {
		uint8_t m = SETTINGS_FIELD(clock_mode);
		return (m & SETTINGS_CLOCK_HIDE) == 0 && (m & SETTINGS_CLOCK_FORMAT) != SETTINGS_CLOCK_OFF;
	}
	case UI_SET_HANDSET_SPK:
		return (SETTINGS_FIELD(sound_flags) & SETTINGS_SOUND_HANDSET_SPK) != 0;
	case UI_SET_BRIGHTNESS: {
		uint8_t brightness = SETTINGS_FIELD(brightness);
		return brightness >= 10 && brightness <= 100 ? brightness : 100;
	}
	case UI_SET_SQUELCH: {
		uint8_t squelch = SETTINGS_FIELD(squelch);
		return squelch <= 9 ? squelch : ui_svc_ram_get(id);
	}
	case UI_SET_MASTER_POWER: {
		uint8_t power = SETTINGS_FIELD(master_power);
		return power < board_power_default_count() ? power : board.power_default;
	}
#if CONFIG_RX_EXT
	case UI_SET_RX_EXT:
		return (SETTINGS_FIELD(cp_flags) & SETTINGS_CP_RX_EXT) != 0;
#endif
	case UI_SET_HOTSPOT_AUTO:
		return SETTINGS_FIELD(hotspot_allowed) != 0;
	case UI_SET_MIC_GAIN: {
		uint8_t mic_gain = SETTINGS_FIELD(mic_gain);
		return mic_gain <= 10 ? mic_gain : 5;
	}
	case UI_SET_REF_TRIM:
		return ref_trim_clamp(SETTINGS_FIELD(ref_trim_ppb));
	case UI_SET_VFO_STEP: {
		uint32_t step = SETTINGS_FIELD(vfo_step_hz);
		return step >= 1000u && step <= 1000000u ? (int32_t)(step / 10u) : 0;
	}
#if CONFIG_DUAL_WATCH
	case UI_SET_DUAL_B: {
		uint16_t dual_b = SETTINGS_FIELD(dual_b);
		uint8_t dual_state = SETTINGS_FIELD(dual_state);
		if (dual_b > UI_DUAL_B_VFO2)
			return 0;
		return dual_b | ((dual_state & SETTINGS_DUAL_ON) ? UI_DUAL_ON : 0) |
		       ((dual_state & SETTINGS_DUAL_B_SEL) ? UI_DUAL_B_SEL : 0);
	}
#endif
	case UI_SET_AUTO_LOCK_S:
		return SETTINGS_FIELD(auto_lock_s);
	case UI_SET_LONG_PRESS_MS: {
		uint16_t ms = SETTINGS_FIELD(long_press_ms);
		return ms != 0 ? ms : ui_svc_ram_get(id);
	}
	case UI_SET_REPEAT_MS: {
		uint16_t ms = SETTINGS_FIELD(repeat_ms);
		return ms != 0 ? ms : ui_svc_ram_get(id);
	}
	case UI_SET_GPS:
		return SETTINGS_FIELD(gps) != 0;
	case UI_SET_TZ:
		return SETTINGS_FIELD(tz_quarters);
	case UI_SET_BLUETOOTH:
		return SETTINGS_FIELD(bt_off) == 0;
#if CONFIG_BT
	case UI_SET_BT_PTT_TOGGLE:
		return (SETTINGS_FIELD(bt_flags) & BT_FLAG_PTT_TOGGLE) != 0;
	case UI_SET_BT_LOCAL_SPK:
		return (SETTINGS_FIELD(bt_flags) & BT_FLAG_LOCAL_SPK) != 0;
	case UI_SET_BT_MIC_GAIN:
		return bt_flag_level(SETTINGS_FIELD(bt_flags), BT_FLAG_MIC_SHIFT);
	case UI_SET_BT_SPK_GAIN:
		return bt_flag_level(SETTINGS_FIELD(bt_flags), BT_FLAG_SPK_SHIFT);
	case UI_SET_BT_HOST_LINK:
		return bt_host_link();
#endif
	case UI_SET_POS_FORMAT: {
		uint8_t format = SETTINGS_FIELD(pos_format);
		return format < POS_FMT_COUNT ? format : POS_FMT_DEGREES;
	}
	case UI_SET_POS_SEND_S:
		return SETTINGS_FIELD(pos_send_s);
	case UI_SET_LANGUAGE:
		return (int32_t)((uint8_t)SETTINGS_FIELD(lang[0]) << 8 | (uint8_t)SETTINGS_FIELD(lang[1]));
	case UI_SET_LARGE_TEXT:
	case UI_SET_HINTS:
	case UI_SET_MESSAGE_TONE:
	case UI_SET_ALIAS_SHOW:
	case UI_SET_PTT_LOCKED:
	case UI_SET_HEAR_ALL_DEFAULT:
#if CONFIG_DUAL_WATCH
	case UI_SET_DUAL_TALK_BACK:
#endif
		return (SETTINGS_FIELD(ui_flags) & ui_flag(id)) != 0;
	case UI_SET_VIBRATE:
		return (SETTINGS_FIELD(ui_flags) & SETTINGS_UI_NO_VIBRATE) == 0;
	case UI_SET_THEME: {
		uint8_t vibe = SETTINGS_FIELD(vibe_theme);
		if (vibe == SETTINGS_VIBE_XP)
			return SETTINGS_THEME_XP;
		if (vibe == SETTINGS_VIBE_OBSIDIAN)
			return SETTINGS_THEME_OBSIDIAN;
		if (vibe == SETTINGS_VIBE_CUSTOM)
			return SETTINGS_THEME_CUSTOM;
		if (vibe == SETTINGS_VIBE_NIGHT_DRIVE)
			return SETTINGS_THEME_NIGHT_DRIVE;
		if (vibe == SETTINGS_VIBE_HIFI)
			return SETTINGS_THEME_HIFI;
		if (vibe == SETTINGS_VIBE_RETIRED)
			return SETTINGS_THEME_VIBE_BASE;	// a retired theme (bringup 83): Vapor Chrome, the default
		if (vibe < SETTINGS_VIBE_THEMES)
			return SETTINGS_THEME_VIBE_BASE + vibe;
		uint8_t classic = settings_theme_of(SETTINGS_FIELD(theme));
		// the classic Night (red) is retired: Night Drive
		return classic == SETTINGS_THEME_NIGHT ? SETTINGS_THEME_NIGHT_DRIVE : classic;
	}
	case UI_SET_ACCENT:
		return SETTINGS_FIELD(accent) & SETTINGS_ACCENT_COLOR;
	case UI_SET_STRIP:
		return (SETTINGS_FIELD(accent) & SETTINGS_ACCENT_PLAIN) == 0;
	case UI_SET_UPDOWN_HOME:
		return settings_updown_home_of(SETTINGS_FIELD(updown_home));
	case UI_SET_KNOB_HOME:
		return SETTINGS_FIELD(knob_home) <= SETTINGS_KNOB_HOME_SQUELCH ? SETTINGS_FIELD(knob_home) : 0;
	case UI_SET_APRS_HEARD_ALERT:
		return SETTINGS_FIELD(aprs_alerts) & 1u;
	case UI_SET_APRS_POPUP_S: {
		static const uint16_t times[] = SETTINGS_APRS_POPUP_TIMES;
		uint8_t code = (SETTINGS_FIELD(aprs_alerts) & SETTINGS_APRS_POPUP_MASK) >> SETTINGS_APRS_POPUP_SHIFT;
		return code == 0u || code > sizeof times / sizeof times[0] ? SETTINGS_APRS_POPUP_DEFAULT : times[code - 1u];
	}
	case UI_SET_LABEL_FIRST:
		return (SETTINGS_FIELD(updown_home) & SETTINGS_HOME_LABEL_FIRST) != 0;
	case UI_SET_LOW_BATTERY:
		return SETTINGS_FIELD(low_batt_pct);
	case UI_SET_AUTO_OFF_MIN:
		return SETTINGS_FIELD(auto_off_min);
	case UI_SET_EMERGENCY_TONE: {
		dmr_emergency_settings_t es;
		dmr_emergency_get_settings(&es);
		return es.rx_tone;
	}
	case UI_SET_TFTP_WRITE:
		return (SETTINGS_FIELD(net_flags) & SETTINGS_NET_TFTP_NO_WRITE) == 0;
#if CONFIG_ZONE_SHARE
	case UI_SET_ZONE_OFFERS:
		return settings_zs_accept_of(SETTINGS_FIELD(zs_offers));
#endif
#if CONFIG_DMR
	case UI_SET_DMR_ID:
		return (int32_t)codeplug_dmr_id();
#endif
	case UI_SET_NOISE_REDUCTION:
		return (SETTINGS_FIELD(accent) & SETTINGS_AUDIO_NO_NOISE_REDUCTION) == 0;
	case UI_SET_MIC_AGC:
		return (SETTINGS_FIELD(accent) & SETTINGS_AUDIO_AGC) != 0;
#if CONFIG_DMR_PRIVACY
	case UI_SET_PRIVACY_TYPE: {
		uint8_t type = SETTINGS_FIELD(privacy_type[0]);
		return type < DMR_PRIVACY_NUM_TYPES ? type : DMR_PRIVACY_OFF;
	}
	case UI_SET_PRIVACY_KEY:
		return (int32_t)(SETTINGS_FIELD(privacy_key[0]) & 0xFFFFu);
#endif
#if CONFIG_DMR_DATA_CORE
	case UI_SET_CHECK_REPLY:
	case UI_SET_ALERT_ANSWER:
	case UI_SET_POS_REPLY:
	case UI_SET_ARS_SERVER:
	case UI_SET_IP_GATEWAY: {
		dmrDataSettings_t ds;
		dmr_data_get_settings(&ds);
		if (data_row_key(id) != 0) {
			const codeplug_key_row_t *k = codeplug_keys_find(radio_keys, RADIO_KEYS_N, data_row_key(id));
			return k != NULL ? (int32_t)codeplug_keys_field(k, &ds) : 0;
		}
		return id == UI_SET_CHECK_REPLY ? ds.radioCheckReply : id == UI_SET_ALERT_ANSWER ? ds.callAlertAck :
			ds.lrrpReply;
	}
#endif
	case UI_SET_MSG_FORMAT:
#if CONFIG_DMR_SMS
		{
			dmrDataSettings_t ds;
			dmr_data_get_settings(&ds);
			return ds.smsFormat;
		}
#else
		return 2;
#endif
#if CONFIG_CRASH_REPORT
	case UI_SET_CRASH_MODE: {
		uint8_t mode = settings_crash_mode_of(SETTINGS_FIELD(accent));
		return mode <= UI_CRASH_SEND_AUTO ? mode : UI_CRASH_SEND_OFF;
	}
	case UI_SET_CRASH_CONTACT:
		return settings_crash_contact_of(SETTINGS_FIELD(theme), SETTINGS_FIELD(updown_home));
#endif
#if CONFIG_USB_NETWORK && CONFIG_HOSTLINK
	case UI_SET_USB_BOOT_NET:
		return SETTINGS_FIELD(usb_mode) == 1;
	case UI_SET_PC_ENDPOINT:
		return (SETTINGS_FIELD(net_flags) & SETTINGS_NET_PASSTHROUGH) != 0;
	case UI_SET_USB_FIXED_LINK:
		return (SETTINGS_FIELD(net_flags) & SETTINGS_NET_FIXED_LINK) != 0;
#endif
#if CONFIG_POSITION
	case UI_SET_POS_SOURCE:
	case UI_SET_POS_FIXED_LAT:
	case UI_SET_POS_FIXED_LON:
	case UI_SET_POS_FIXED_ALT:
	case UI_SET_POS_DMR_CALLS:
	case UI_SET_POS_YSF_CALLS: {
		position_cfg_t pc;
		position_get_cfg(&pc);
		if (id == UI_SET_POS_FIXED_ALT)
			return pc.fix_alt_m == INT16_MIN ? POSITION_ALT_NONE : pc.fix_alt_m;
		return id == UI_SET_POS_SOURCE ? pc.pref : id == UI_SET_POS_FIXED_LAT ? pc.fix_lat :
		       id == UI_SET_POS_FIXED_LON ? pc.fix_lon :
		       id == UI_SET_POS_DMR_CALLS ? pc.dmr_gps : pc.ysf_gps;
	}
#endif
	default:
		return ui_svc_ram_get(id);
	}
}

int32_t ui_svc_setting_get(uint8_t id)
{
#if CONFIG_KEY_ASSIGN
	if (id >= UI_SET_KEY_FIRST && id <= UI_SET_KEY_LAST) {	// not under setting_get_flash's frame: key_apply is deep
		return key_get(id);
	}
#endif
	if (id >= UI_SET_APRS_FIRST && id <= UI_SET_APRS_LAST)
		return ui_svc_aprs_setting_get(id);	// INT32_MIN without APRS
	int32_t val = setting_get_radio(id);
	return val != INT32_MIN ? val : setting_get_flash(id);
}

static bool key_follow(uint8_t id, int32_t value);

static bool setting_set(uint8_t id, int32_t value)
{
	settings_t *st;
#if CONFIG_KEY_ASSIGN
	if (id >= UI_SET_KEY_FIRST && id <= UI_SET_KEY_LAST) {
		return key_set(id, value);
	}
#endif
	if (id >= UI_SET_APRS_FIRST && id <= UI_SET_APRS_LAST)
		return ui_svc_aprs_setting_set(id, value);	// Tools > APRS's rows: the APRS engine keeps them
	switch (id) {
	case UI_SET_KEY_TONES:
	case UI_SET_TONE_VOLUME:
	case UI_SET_TPT_VOLUME:
	case UI_SET_TOT_S:
	case UI_SET_BACKLIGHT_S:
	case UI_SET_BATTERY_SAVER:
	case UI_SET_TONE_MONITOR:
	case UI_SET_SAVER_DEEP:
	case UI_SET_REPLY_S:
	case UI_SET_TALK_PERMIT:
	case UI_SET_SCAN_TONE:
#if !CONFIG_SIG_TONES
	case UI_SET_SIG_DMR ... UI_SET_SIG_STEP:	// nothing to set in this build (the menu has no row)
#endif
#if CONFIG_SFR
	case UI_SET_SFR_RX:
#endif
#if CONFIG_SFR
	case UI_SET_SFR_CWID:
#endif
#if CONFIG_DUAL_WATCH
	case UI_SET_DUAL_DELAY_MS:
#endif
#if CONFIG_BCAST_FM
	case UI_SET_BCAST_STEP:
#endif
#if CONFIG_DMR_ROAMING
	case UI_SET_ROAM_SURVEY:
	case UI_SET_ROAM_BEACON_S:
	case UI_SET_ROAM_BEACON_LEN:
	case UI_SET_ROAM_PROBE:
#endif
		return true;	// ui_svc_apply hands it to the radio core, which saves it
	case UI_SET_LARGE_TEXT:
	case UI_SET_HINTS:
	case UI_SET_MESSAGE_TONE:
	case UI_SET_ALIAS_SHOW:
	case UI_SET_PTT_LOCKED:
	case UI_SET_HEAR_ALL_DEFAULT:
#if CONFIG_DUAL_WATCH
	case UI_SET_DUAL_TALK_BACK:
#endif
		st = settings_begin();
		st->ui_flags = (uint8_t)(value != 0 ? st->ui_flags | ui_flag(id) : st->ui_flags & ~ui_flag(id));
		settings_end(hal_millis());
		return true;
	case UI_SET_LABEL_FIRST:
		st = settings_begin();
		st->updown_home = (uint8_t)(value != 0 ? st->updown_home | SETTINGS_HOME_LABEL_FIRST :
					    st->updown_home & ~SETTINGS_HOME_LABEL_FIRST);
		settings_end(hal_millis());
		return true;
	case UI_SET_VIBRATE:
		st = settings_begin();
		st->ui_flags = (uint8_t)(value != 0 ? st->ui_flags & ~SETTINGS_UI_NO_VIBRATE :
					 st->ui_flags | SETTINGS_UI_NO_VIBRATE);
		settings_end(hal_millis());
		return true;
	case UI_SET_BLUETOOTH:
		st = settings_begin();
		st->bt_off = value == 0;
		settings_end(hal_millis());
		return true;
	case UI_SET_KNOB_HOME:
		st = settings_begin();
		st->knob_home = (uint8_t)clamp16(value, 0, SETTINGS_KNOB_HOME_SQUELCH);
		settings_end(hal_millis());
		return true;
	case UI_SET_APRS_HEARD_ALERT:
		st = settings_begin();
		st->aprs_alerts = (uint8_t)((st->aprs_alerts & ~1u) | (value != 0));
		settings_end(hal_millis());
		return true;
	case UI_SET_APRS_POPUP_S: {
		static const uint16_t times[] = SETTINGS_APRS_POPUP_TIMES;
		uint8_t best = 0;	// the nearest time offered
		for (uint8_t i = 1; i < sizeof times / sizeof times[0]; i++) {
			int32_t d = value - (int32_t)times[i], db = value - (int32_t)times[best];
			if ((d < 0 ? -d : d) < (db < 0 ? -db : db))
				best = i;
		}
		st = settings_begin();
		st->aprs_alerts = (uint8_t)((st->aprs_alerts & ~SETTINGS_APRS_POPUP_MASK) |
					    ((best + 1u) << SETTINGS_APRS_POPUP_SHIFT));
		settings_end(hal_millis());
		return true;
	}
#if CONFIG_BT
	case UI_SET_BT_PTT_TOGGLE:
	case UI_SET_BT_LOCAL_SPK:
	case UI_SET_BT_MIC_GAIN:
	case UI_SET_BT_SPK_GAIN: {
		st = settings_begin();
		uint8_t f = st->bt_flags;
		if (id == UI_SET_BT_PTT_TOGGLE || id == UI_SET_BT_LOCAL_SPK) {
			uint8_t bit = id == UI_SET_BT_PTT_TOGGLE ? BT_FLAG_PTT_TOGGLE : BT_FLAG_LOCAL_SPK;
			f = (uint8_t)(value != 0 ? f | bit : f & ~bit);
		} else {
			f = bt_flag_set_level(f, id == UI_SET_BT_MIC_GAIN ? BT_FLAG_MIC_SHIFT : BT_FLAG_SPK_SHIFT,
					      (uint8_t)clamp16(value, 0, HAL_BT_GAIN_LEVELS - 1));
		}
		st->bt_flags = f;
		settings_end(hal_millis());
		return true;
	}
	case UI_SET_BT_HOST_LINK:
		bt_set_host_link(value != 0);
		return true;
#endif
	case UI_SET_THEME:
	case UI_SET_ACCENT:
	case UI_SET_FONT:
	case UI_SET_BG_MODE:
	case UI_SET_BG_COLOR:
	case UI_SET_BG_DIM:
	case UI_SET_STRIP:
	case UI_SET_UPDOWN_HOME:
	case UI_SET_LOW_BATTERY:
	case UI_SET_AUTO_OFF_MIN:
		st = settings_begin();
		if (id == UI_SET_THEME) {
			if (value >= (int)SETTINGS_THEME_VIBE_BASE &&
			    value < (int)(SETTINGS_THEME_VIBE_BASE + SETTINGS_VIBE_THEMES)) {
				st->vibe_theme = (uint8_t)(value - SETTINGS_THEME_VIBE_BASE);
			} else if (value == (int)SETTINGS_THEME_XP) {
				st->vibe_theme = SETTINGS_VIBE_XP;
			} else if (value == (int)SETTINGS_THEME_OBSIDIAN) {
				st->vibe_theme = SETTINGS_VIBE_OBSIDIAN;
			} else if (value == (int)SETTINGS_THEME_CUSTOM) {
				st->vibe_theme = SETTINGS_VIBE_CUSTOM;
			} else if (value == (int)SETTINGS_THEME_NIGHT_DRIVE) {
				st->vibe_theme = SETTINGS_VIBE_NIGHT_DRIVE;
			} else if (value == (int)SETTINGS_THEME_HIFI) {
				st->vibe_theme = SETTINGS_VIBE_HIFI;
			} else if (value == (int)SETTINGS_THEME_RETIRED) {
				st->vibe_theme = 0;	// a retired theme: Vapor Chrome
			} else {
				st->vibe_theme = SETTINGS_VIBE_CLASSIC;
				st->theme = (uint8_t)((st->theme & ~SETTINGS_SMALL_MASK) | clamp16(value, 0, 3));
				if (clamp16(value, 0, 3) == SETTINGS_THEME_NIGHT)	// retired: Night Drive
					st->vibe_theme = SETTINGS_VIBE_NIGHT_DRIVE;
			}
		} else if (id == UI_SET_FONT) {
			st->ui_font = (uint8_t)clamp16(value, 0, SETTINGS_FONT_LCD);
		} else if (id == UI_SET_BG_MODE) {
			st->bg_mode = (uint8_t)clamp16(value, 0, SETTINGS_BG_IMAGE);
		} else if (id == UI_SET_BG_COLOR) {
			st->bg_color = (uint16_t)value;
		} else if (id == UI_SET_BG_DIM) {
			st->bg_dim = (uint8_t)clamp16(value, 0, SETTINGS_DIM_75);
		} else if (id == UI_SET_ACCENT) {
			st->accent = (uint8_t)((st->accent & ~SETTINGS_ACCENT_COLOR) |
					       clamp16(value, 0, SETTINGS_ACCENT_COLOR));
		} else if (id == UI_SET_STRIP) {
			st->accent = (uint8_t)(value ? st->accent & ~SETTINGS_ACCENT_PLAIN : st->accent | SETTINGS_ACCENT_PLAIN);
		} else if (id == UI_SET_UPDOWN_HOME) {
			st->updown_home = (uint8_t)((st->updown_home & ~SETTINGS_SMALL_MASK) | clamp16(value, 0, 2));
		} else if (id == UI_SET_LOW_BATTERY) {
			st->low_batt_pct = (uint8_t)clamp16(value, 0, 50);
		} else {
			st->auto_off_min = clamp16(value, 0, 24u * 60u);
		}
		settings_end(hal_millis());
		return true;
#if CONFIG_DMR_PRIVACY
	case UI_SET_PRIVACY_TYPE:
		privacy_store((uint8_t)clamp16(value, 0, DMR_PRIVACY_NUM_TYPES - 1),
			      (uint32_t)ui_svc_setting_get(UI_SET_PRIVACY_KEY));
		return true;
	case UI_SET_PRIVACY_KEY:
		privacy_store((uint8_t)ui_svc_setting_get(UI_SET_PRIVACY_TYPE), (uint32_t)clamp16(value, 0, 0xFFFF));
		return true;
#endif
#if CONFIG_CRASH_REPORT
	case UI_SET_CRASH_MODE:
	case UI_SET_CRASH_CONTACT:
		st = settings_begin();
		if (id == UI_SET_CRASH_MODE)
			settings_set_crash_mode(st, (uint8_t)clamp16(value, UI_CRASH_SEND_OFF, UI_CRASH_SEND_AUTO));
		else
			settings_set_crash_contact(st, clamp16(value, 0, CODEPLUG_CONTACTS_MAX));
		settings_end(hal_millis());
		return true;
#endif
	case UI_SET_REF_TRIM:
		st = settings_begin();
		st->ref_trim_ppb = ref_trim_clamp(value);
		settings_end(hal_millis());
		return true;
	case UI_SET_TZ:
		st = settings_begin();
		st->tz_quarters = (int8_t)(value < -48 ? -48 : value > 56 ? 56 : value);
		settings_end(hal_millis());
		return true;
	case UI_SET_MIC_GAIN:
	case UI_SET_AUTO_LOCK_S:
	case UI_SET_LONG_PRESS_MS:
	case UI_SET_REPEAT_MS:
	case UI_SET_GPS:
	case UI_SET_POS_FORMAT:
	case UI_SET_POS_SEND_S:
		st = settings_begin();
		if (id == UI_SET_MIC_GAIN) {
			st->mic_gain = (uint8_t)clamp16(value, 0, 10);
		} else if (id == UI_SET_AUTO_LOCK_S) {
			st->auto_lock_s = clamp16(value, 0, 3600);
		} else if (id == UI_SET_LONG_PRESS_MS) {
			st->long_press_ms = clamp16(value, 200, 3000);
		} else if (id == UI_SET_REPEAT_MS) {
			st->repeat_ms = clamp16(value, 40, 1000);
		} else if (id == UI_SET_GPS) {
			st->gps = value != 0;
		} else if (id == UI_SET_POS_FORMAT) {
			st->pos_format = (uint8_t)clamp16(value, 0, POS_FMT_COUNT - 1);
		} else {
			st->pos_send_s = clamp16(value, 0, 0xFFFF);
		}
		settings_end(hal_millis());
		return true;
	case UI_SET_LANGUAGE:
		if (value < 0 || value > 0xFFFF)
			return false;
		st = settings_begin();
		st->lang[0] = (char)(value >> 8);
		st->lang[1] = (char)value;
		settings_end(hal_millis());
		return true;
	case UI_SET_KNOB_WHEN_LOCKED:
		st = settings_begin();
		st->sound_flags = (uint8_t)(value == 0 ? st->sound_flags | SETTINGS_KNOB_LOCK :
							st->sound_flags & ~SETTINGS_KNOB_LOCK);
		settings_end(hal_millis());
		return true;
	case UI_SET_CLOCK:
	case UI_SET_CLOCK_SHOW: {
		st = settings_begin();
		uint8_t m = st->clock_mode;
		bool hide = (m & SETTINGS_CLOCK_HIDE) != 0 || (m & SETTINGS_CLOCK_FORMAT) == SETTINGS_CLOCK_OFF;
		uint8_t fmt = (m & SETTINGS_CLOCK_FORMAT) == SETTINGS_CLOCK_24H ? SETTINGS_CLOCK_24H : SETTINGS_CLOCK_12H;
		if (id == UI_SET_CLOCK)
			fmt = value == SETTINGS_CLOCK_24H ? SETTINGS_CLOCK_24H : SETTINGS_CLOCK_12H;
		else
			hide = value == 0;
		st->clock_mode = (uint8_t)(fmt | (hide ? SETTINGS_CLOCK_HIDE : 0u));
		settings_end(hal_millis());
		return true;
	}
	case UI_SET_SCANLINES:
		st = settings_begin();
		st->sound_flags = (uint8_t)((st->sound_flags & ~SETTINGS_SCAN_MASK) |
					    ((uint8_t)clamp16(value, 0, SETTINGS_SCAN_ALL) << SETTINGS_SCAN_SHIFT));
		settings_end(hal_millis());
		return true;
	case UI_SET_HANDSET_SPK:	// ui_svc_apply hands it to radio/speaker_out.h
		st = settings_begin();
		st->sound_flags = (uint8_t)(value != 0 ? st->sound_flags | SETTINGS_SOUND_HANDSET_SPK :
							st->sound_flags & ~SETTINGS_SOUND_HANDSET_SPK);
		settings_end(hal_millis());
		return true;
	case UI_SET_VOLUME:
		st = settings_begin();
		st->volume = radio_volume_stored((uint8_t)clamp16(value, 0, RADIO_VOLUME_MAX));
		settings_end(hal_millis());
		radio_req_volume((uint8_t)clamp16(value, 0, RADIO_VOLUME_MAX));	// in force now, not at the next reload
		return true;
	case UI_SET_BRIGHTNESS:
		st = settings_begin();
		st->brightness = (uint8_t)(value < 10 ? 10 : value > 100 ? 100 : value);
		settings_end(hal_millis());
		return true;
	case UI_SET_SQUELCH:
		st = settings_begin();
		st->squelch = (uint8_t)(value < 0 ? 0 : value > 9 ? 9 : value);
		settings_end(hal_millis());
		radio_req_reload();	// the default squelch is a preference the radio core reads on reload
		return true;
	case UI_SET_MASTER_POWER:
		if (board.power_count == 0)
			return false;
		st = settings_begin();
		st->master_power = (uint8_t)clamp16(value, 0, board_power_default_count() - 1);
		settings_end(hal_millis());
		radio_req_reload();	// so is the power of channels set to the radio's
		return true;
#if CONFIG_RX_EXT
	case UI_SET_RX_EXT:
		st = settings_begin();
		st->cp_flags = (uint8_t)(value != 0 ? (st->cp_flags | SETTINGS_CP_RX_EXT) : (st->cp_flags & ~SETTINGS_CP_RX_EXT));
		settings_end(hal_millis());
		board_rx_ext_set(value != 0);
		radio_req_reload();	// a VFO past the table goes back in band when this goes off
		return true;
#endif
	case UI_SET_HOTSPOT_AUTO:
		st = settings_begin();
		st->hotspot_allowed = value != 0;
		settings_end(hal_millis());
#if CONFIG_HOSTLINK
		hostlink_set_hotspot_allowed(value != 0);
#endif
		return true;
	case UI_SET_TFTP_WRITE:
		st = settings_begin();
		st->net_flags = (uint8_t)(value != 0 ? (st->net_flags & ~SETTINGS_NET_TFTP_NO_WRITE) :
					  (st->net_flags | SETTINGS_NET_TFTP_NO_WRITE));
		settings_end(hal_millis());
#if CONFIG_TFTP
		tftp_codeplug_allow_write(value != 0);
#endif
		return true;
#if CONFIG_ZONE_SHARE
	case UI_SET_ZONE_OFFERS:
		if (value != 0 && value != 1)
			return false;
		st = settings_begin();
		st->zs_offers = value ? 1u : SETTINGS_ZS_OFF;
		settings_end(hal_millis());
		zone_share_set_offers(value ? ZS_OFFERS_ASK : ZS_OFFERS_OFF);
		return true;
#endif
#if CONFIG_DMR
	case UI_SET_DMR_ID:
		return dmr_id_post((uint32_t)value);
#endif
	case UI_SET_NOISE_REDUCTION:	// ui_svc_apply hands them to the vocoder
	case UI_SET_MIC_AGC: {
		// The stored bit is set for "on" with AGC, for "off" with noise reduction (0 = the defaults)
		uint8_t bit = id == UI_SET_MIC_AGC ? SETTINGS_AUDIO_AGC : SETTINGS_AUDIO_NO_NOISE_REDUCTION;
		bool set = (value != 0) == (id == UI_SET_MIC_AGC);
		st = settings_begin();
		st->accent = (uint8_t)(set ? (st->accent | bit) : (st->accent & ~bit));
		settings_end(hal_millis());
		return true;
	}
#if CONFIG_DMR_DATA_CORE
	case UI_SET_CHECK_REPLY:
	case UI_SET_ALERT_ANSWER:
	case UI_SET_POS_REPLY: {
		dmrDataSettings_t ds;
		dmr_data_get_settings(&ds);
		if (id == UI_SET_CHECK_REPLY)
			ds.radioCheckReply = value != 0;
		else if (id == UI_SET_ALERT_ANSWER)
			ds.callAlertAck = value != 0;
		else
			ds.lrrpReply = value != 0;
		dmr_data_set_settings(&ds);	// the radio core saves the data service's settings when they change
		return true;
	}
	case UI_SET_ARS_SERVER:
	case UI_SET_IP_GATEWAY:
		return data_id_post(data_row_key(id), (uint32_t)value);
#endif
#if CONFIG_SIG_TONES
	case UI_SET_SIG_DMR ... UI_SET_SIG_STEP:
		return sig_post(id, value);
#endif
	case UI_SET_CALL_END_TONE:
	case UI_SET_TOT_WARN_TONE:
	case UI_SET_BATTERY_TONE:
	case UI_SET_TX_DENY_TONE:
		return tone_post(tone_row_key(id), value != 0);
	case UI_SET_EMERGENCY_TONE: {
		dmr_emergency_settings_t es;
		dmr_emergency_get_settings(&es);
		es.rx_tone = value != 0;
		dmr_emergency_set_settings(&es);	// the radio core saves them when they change (em_flags)
		return CONFIG_DMR_EMERGENCY;
	}
	case UI_SET_MSG_FORMAT:
#if CONFIG_DMR_SMS
		if ((value != DMR_SMS_FORMAT_DEFAULT) && (value != DMR_SMS_FORMAT_ETSI_IP) && (value != DMR_SMS_FORMAT_ETSI) &&
		    !(CONFIG_DMR_TMS && (value == DMR_SMS_FORMAT_TMS)))
			return false;
		{
			dmrDataSettings_t ds;
			dmr_data_get_settings(&ds);
			ds.smsFormat = (uint8_t)value;
			dmr_data_set_settings(&ds);
		}
		return true;
#else
		return false;
#endif
#if CONFIG_USB_NETWORK && CONFIG_HOSTLINK
	case UI_SET_USB_BOOT_NET:
	case UI_SET_PC_ENDPOINT:
	case UI_SET_USB_FIXED_LINK:
		st = settings_begin();
		if (id == UI_SET_USB_BOOT_NET)
			st->usb_mode = value != 0;
		else if (CONFIG_DMR_CONTROL_STATION) {
			uint8_t bit = id == UI_SET_PC_ENDPOINT ? SETTINGS_NET_PASSTHROUGH : SETTINGS_NET_FIXED_LINK;
			st->net_flags = (uint8_t)(value ? (st->net_flags | bit) : (st->net_flags & ~bit));
		}
		settings_end(hal_millis());
		hostlink_settings_changed();
		return true;
#endif
	case UI_SET_VFO_STEP:
		return true;	// ui_svc_apply hands it to the radio core, which saves it
#if CONFIG_DUAL_WATCH
	case UI_SET_DUAL_B:
		st = settings_begin();
		st->dual_b = (uint16_t)clamp16(value & UI_DUAL_CODE, 0, UI_DUAL_B_VFO2);
		st->dual_state = (uint8_t)(((value & UI_DUAL_ON) ? SETTINGS_DUAL_ON : 0) |
					   ((value & UI_DUAL_B_SEL) ? SETTINGS_DUAL_B_SEL : 0));
		settings_end(hal_millis());
		return true;
#endif
#if CONFIG_POSITION
	case UI_SET_POS_SOURCE:
	case UI_SET_POS_FIXED_LAT:
	case UI_SET_POS_FIXED_LON:
	case UI_SET_POS_FIXED_ALT:
	case UI_SET_POS_DMR_CALLS:
	case UI_SET_POS_YSF_CALLS: {
		position_cfg_t pc;
		position_get_cfg(&pc);
		if (id == UI_SET_POS_FIXED_ALT) {
			if (value != POSITION_ALT_NONE && (value < -500 || value > 9999))
				return false;
			pc.fix_alt_m = value == POSITION_ALT_NONE ? INT16_MIN : (int16_t)value;
		} else if (id == UI_SET_POS_SOURCE) {
			if (value < 0 || value >= POSITION_PREF_COUNT)
				return false;
			pc.pref = (uint8_t)value;
		} else if (id == UI_SET_POS_FIXED_LAT) {
			if (value < -900000000 || value > 900000000)
				return false;
			pc.fix_lat = value;
		} else if (id == UI_SET_POS_FIXED_LON) {
			if (value < -1800000000 || value > 1800000000)
				return false;
			pc.fix_lon = value;
		} else if (id == UI_SET_POS_DMR_CALLS) {
			pc.dmr_gps = value != 0;
		} else {
			pc.ysf_gps = value != 0;
		}
		position_set_cfg(&pc, hal_millis());	// in use at once, and saved
		return true;
	}
#endif
	default:
		return ui_svc_ram_set(id, value);
	}
}

// Every setting set, from any menu or quick setting: stored as the radio's own, and where the codeplug's settings area
// holds its key (ui_keys below), the key follows, so a reload of the keys doesn't put the old value back
bool ui_svc_setting_set(uint8_t id, int32_t value)
{
	if (!setting_set(id, value))
		return false;
	key_follow(id, value);
	return true;
}



// --- Codeplug writes, on the housekeeping task (storage_job_post) ---

// why: a key (TRN). The UI shows it in the language in use (tr), so this task needs no language
static void save_failed(tr_id_t why)
{
	ui_event_t ev;
	memset(&ev, 0, sizeof ev);
	ev.kind = UI_EV_SAVE_FAILED;
	ev.why = why;
	ui_notify(&ev);
}

// What the job writes: a copy of the radio's view taken when the UI asked (the job runs up to 100 ms later), and the
// talk target for a permanent one. Only the UI task fills it, and only while no job is pending
static struct {
	uint16_t channel;
	uint8_t temp;
	uint8_t power;
	uint8_t squelch;
	uint8_t held;		// a write held for the foreign codeplug question: cp_jobs[held - 1], 0 none (in padding)
	union {
		channel_t now;		// the channel as the radio has it now (temporary changes included)
#if CONFIG_CONTACT_EDIT
		contact_t contact;	// the contact editor's, at index channel (one job at a time: RAM is short)
#endif
		char name[CODEPLUG_NAME_LEN + 1];	// a name field's new text, UI_NAME_* in channel
#if CONFIG_DMR
		contact_t target;	// save_target_job's search: the stored contact found
#endif
	};
	uint32_t id;		// the talk target's, or the radio's own DMR ID
	bool private_call;
#if CONFIG_SCAN && CONFIG_DUAL_WATCH
	bool dual_power;
#endif
#if CONFIG_P25 || CONFIG_NXDN || CONFIG_YSF
	bool air_set;		// write_channel_job: air is the channel's block
	ui_air_conv_t air;
#endif
} job;

// Another firmware's codeplug (codeplug_foreign, docs/spec/codeplug-native.md 2): the radio erases nothing of it on
// its own. The first codeplug write is held (job.held) and the UI asks (UI_EV_CODEPLUG_FOREIGN,
// ui_svc_codeplug_answer). While one is held no other write starts (job_busy), so the job struct keeps what the held
// write needs. An index into this table, not a pointer: no RAM of its own (some radios have none to spare)
static void save_channel_job(void *ctx);
#if CONFIG_DMR_AES && CONFIG_CHANNEL_EDIT
void ui_svc_next_aes_key(channel_t *c)
{
	// Step through system/PI key ID in numeric order. Read only the public record headers.
	uint32_t current = c->kind == CODEPLUG_KIND_DMR_AES ? (uint32_t)c->system * 256 + c->aes_ref : 0;
	uint32_t best = 0x10000u;
	codeplug_kv_cursor_t cursor;
	uint8_t hdr[CODEPLUG_TRAFFIC_HDR];
	uint16_t record;
	int len;
	codeplug_kv_begin(&cursor, CODEPLUG_KEY_TRAFFIC, CODEPLUG_KEY_TRAFFIC + 1023);
	while ((len = codeplug_kv_next(&cursor, &record, hdr, sizeof hdr)) >= 0) {
		if (len != CODEPLUG_TRAFFIC_HDR + DMR_AES_KEY_BYTES || hdr[0] == CODEPLUG_SYSTEM_NONE ||
		    hdr[1] != DMR_AES_ALG_AES256 || hdr[3] != 0)
			continue;
		uint32_t rank = (uint32_t)hdr[0] * 256 + hdr[2] + 1;
		if (rank > current && rank < best) {
			codeplug_system_t sys;
			uint8_t block[CODEPLUG_SYS_HDR];
			if (codeplug_system(hdr[0], &sys, block, 0) >= 0 && sys.type == CODEPLUG_SYSTYPE_DMR_AES)
				best = rank;
		}
	}
	c->kind = best == 0x10000u ? CODEPLUG_KIND_NONE : CODEPLUG_KIND_DMR_AES;
	c->system = best == 0x10000u ? CODEPLUG_SYSTEM_NONE : (uint8_t)((best - 1) >> 8);
	c->aes_ref = best == 0x10000u ? 0 : (uint16_t)(1u + ((best - 1) & 255));
}
#endif

static void write_channel_job(void *ctx);
static void name_job(void *ctx);
#if CONFIG_DMR
static void dmr_id_job(void *ctx);
static void save_target_job(void *ctx);
#endif
#if CONFIG_CONTACT_EDIT
static void write_contact_job(void *ctx);
#endif
#if CONFIG_ZONE_EDIT
static void zone_edit_job(void *ctx);
#endif
#if CONFIG_KEY_ASSIGN
static void key_write_job(void *ctx);
#endif
static void (*const cp_jobs[])(void *ctx) = {
	save_channel_job, write_channel_job, name_job,
#if CONFIG_DMR
	dmr_id_job, save_target_job,
#endif
#if CONFIG_CONTACT_EDIT
	write_contact_job,
#endif
#if CONFIG_ZONE_EDIT
	zone_edit_job,
#endif
#if CONFIG_KEY_ASSIGN
	key_write_job,
#endif
};

static bool job_busy(void)
{
	return storage_job_busy() || job.held != 0;
}

// A codeplug write as a storage job, or held for the question
static bool cp_post(void (*fn)(void *ctx))
{
	if (job.held != 0) {
		return false;
	}
#if CONFIG_SCAN && CONFIG_DUAL_WATCH
	if (fn == save_channel_job)
		job.dual_power = ui_svc_view.scan == SCAN_DUAL && job.temp == RADIO_TEMP_POWER &&
				 ui_svc_view.split == RADIO_SPLIT_OFF;
#endif
	if (!codeplug_foreign()) {
		return storage_job_post(fn, NULL);
	}
	const uint8_t n = (uint8_t)(sizeof(cp_jobs) / sizeof(cp_jobs[0]));
	uint8_t i = 0;
	while (i < n && cp_jobs[i] != fn) {
		i++;
	}
	if (i == n) {
		return false;
	}
	ui_event_t ev;
	memset(&ev, 0, sizeof ev);
	ev.kind = UI_EV_CODEPLUG_FOREIGN;
	job.held = (uint8_t)(i + 1u);
	if (!ui_notify(&ev)) {
		job.held = 0;
		return false;
	}
	return true;
}

#if CONFIG_ZONE_EDIT
static void zone_drop(void);
#endif
#if CONFIG_KEY_ASSIGN
static void key_reload(void);
#endif

// What a held write changed on the UI task alone goes back to the codeplug's: the side keys, the zone edits queued
static void cp_drop(void)
{
	job.held = 0;
#if CONFIG_KEY_ASSIGN
	key_reload();
#endif
#if CONFIG_ZONE_EDIT
	zone_drop();
#endif
}

static void cp_answer_job(void *ctx)
{
	void (*fn)(void *ctx) = cp_jobs[job.held - 1u];
	if ((uintptr_t)ctx == UI_CP_USE) {
		codeplug_accept(true);		// app.c stores it
		codeplug_reload();		// the old codeplug's records shown; the write made on the built-in set dropped
		cp_drop();
	} else if (codeplug_start_new()) {
		job.held = 0;
		fn(NULL);
	} else {
		cp_drop();
		save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
	}
}

bool ui_svc_codeplug_answer(uint8_t answer)
{
	if (job.held == 0 || storage_job_busy()) {
		return false;
	}
	if (answer != UI_CP_NEW && answer != UI_CP_USE) {
		cp_drop();
		return true;
	}
	return storage_job_post(cp_answer_job, (void *)(uintptr_t)answer);	// the answer in ctx: no RAM of its own
}

#if CONFIG_DMR
// The radio's own DMR ID, written into the codeplug (Settings > My radio): the radio core takes it when
// codeplug_serial() changes, and a CPS read shows it
static void dmr_id_job(void *ctx)
{
	(void)ctx;
	if (!codeplug_set_dmr_id(job.id))
		save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
}

static bool dmr_id_post(uint32_t id)
{
	if (id == 0 || id > CODEPLUG_DMR_ID_MAX || job_busy())
		return false;
	job.id = id;
	return cp_post(dmr_id_job);
}
#endif

#if CONFIG_DMR_DATA_CORE
// The ARS server or the IP gateway (Settings > Connections > Data services), set as every keyed setting is
// (docs/spec/codeplug-settings.md 5): the key is written when the settings area can be, so a CPS read shows it, and
// the data service takes the setting, which the radio core saves as the radio's own. Not a codeplug write that asks
// about another firmware's codeplug: there the area can't be written and holds no key, so the setting is only the
// radio's own. Refused only when the codeplug has the key and it couldn't be updated (a CPS session holds the
// flash), since the key would put the old value back. The key in job.channel, the ID in job.id
static void data_id_job(void *ctx)
{
	(void)ctx;
	const codeplug_key_row_t *row = codeplug_keys_find(radio_keys, RADIO_KEYS_N, job.channel);
	dmrDataSettings_t was, set;
	dmr_data_get_settings(&set);
	was = set;
	codeplug_keys_set_field(row, &set, job.id);
	if (!codeplug_keys_store(radio_keys, RADIO_KEYS_N, &was, &set))
		save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
	else
		dmr_data_set_settings(&set);
}

static bool data_id_post(uint16_t key, uint32_t id)
{
	const codeplug_key_row_t *row = codeplug_keys_find(radio_keys, RADIO_KEYS_N, key);
	if (row == NULL || !codeplug_keys_valid(row, id) || job_busy())
		return false;
	job.channel = key;
	job.id = id;
	return storage_job_post(data_id_job, NULL);
}
#endif

// A Settings > Sound tone on or off, set as every keyed setting is (docs/spec/codeplug-settings.md 5.2, data_id_job):
// the key is written when the settings area can be, and the radio core takes the tone into its settings, which it
// saves as the radio's own. Refused only when the codeplug has the key and it couldn't be updated. The key in
// job.channel, on or off in job.temp
static void tone_job(void *ctx)
{
	(void)ctx;
	radio_settings_t rs;
	radio_get_settings(&rs);
	radio_tones_t was, now;
	radio_tones_unpack(rs.tones_off, &was);
	now = was;
	codeplug_keys_set_field(codeplug_keys_find(radio_tone_rows, RADIO_TONE_ROWS_N, job.channel), &now, job.temp);
	if (!codeplug_keys_store(radio_tone_rows, RADIO_TONE_ROWS_N, &was, &now)) {
		save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
		return;
	}
	// Read again after the write (a flash write can take a while): a setting the UI or the debug link changed
	// meanwhile stays, only this tone's bit changes
	uint8_t bit = (uint8_t)(1u << radio_tone_row(job.channel));
	radio_get_settings(&rs);
	rs.tones_off = (uint8_t)(job.temp != 0 ? rs.tones_off & ~bit : rs.tones_off | bit);
	radio_set_settings(&rs);
}

static bool tone_post(uint16_t key, bool on)
{
	if (codeplug_keys_find(radio_tone_rows, RADIO_TONE_ROWS_N, key) == NULL || job_busy())
		return false;
	job.channel = key;
	job.temp = on ? 1u : 0u;
	return storage_job_post(tone_job, NULL);
}

#if CONFIG_SIG_TONES
// A signaling tone setting (Settings > Signaling tones), set as every keyed setting is (docs/spec/codeplug-settings.md
// 5.2): the event's record is written when the settings area can be, and the radio core takes the change into its
// settings, which it saves as the radio's own. Refused only when the codeplug has the key and it couldn't be updated.
// The setting's id in job.channel, the value in job.id

// The event a setting belongs to, or SIG_EV_COUNT
static sig_event_t sig_event_of(uint8_t id, int32_t value)
{
	unsigned ev = SIG_EV_COUNT;
	if (id >= UI_SET_SIG_DMR && id <= UI_SET_SIG_DMR_LAST)
		ev = id - UI_SET_SIG_DMR;
	else if (id >= UI_SET_SIG_FM && id <= UI_SET_SIG_FM_LAST)
		ev = id - UI_SET_SIG_FM;
	else if (id >= UI_SET_SIG_HZ && id <= UI_SET_SIG_HZ_LAST)
		ev = (id - UI_SET_SIG_HZ) / SIG_STEPS;
	else if (id >= UI_SET_SIG_MS && id <= UI_SET_SIG_MS_LAST)
		ev = (id - UI_SET_SIG_MS) / SIG_STEPS;
	else if (id == UI_SET_SIG_STEP && ((uint32_t)value >> 19 & 15u) < SIG_STEPS)
		ev = (uint32_t)value >> 23 & 3u;
	return ev < SIG_EV_COUNT ? (sig_event_t)ev : SIG_EV_COUNT;
}

// The setting's change in its event's record
static void sig_change(sig_rec_t *r, uint8_t id, int32_t value)
{
	uint32_t x = (uint32_t)value;
	if (id >= UI_SET_SIG_DMR && id <= UI_SET_SIG_DMR_LAST) {
		r->dmr = (uint8_t)(x > 255u ? 255u : x);
	} else if (id >= UI_SET_SIG_FM && id <= UI_SET_SIG_FM_LAST) {
		r->fm = (uint8_t)(x > 255u ? 255u : x);
	} else if (id >= UI_SET_SIG_HZ && id <= UI_SET_SIG_HZ_LAST) {
		r->hz[(id - UI_SET_SIG_HZ) % SIG_STEPS] = (uint16_t)(x > 0xFFFFu ? 0xFFFFu : x);
	} else if (id >= UI_SET_SIG_MS && id <= UI_SET_SIG_MS_LAST) {
		r->ms10[(id - UI_SET_SIG_MS) % SIG_STEPS] = (uint8_t)(x / SIG_MS_UNIT > 255u ? 255u : x / SIG_MS_UNIT);
	} else if (id == UI_SET_SIG_STEP) {
		unsigned k = x >> 19 & 15u;
		r->hz[k] = (uint16_t)(x & 0xFFFu);
		r->ms10[k] = (uint8_t)(x >> 12 & 0x7Fu);
	}
}

// A whole FM record at once (ui_svc_sig_fm_set): the event and the new outputs-and-chain, for the job
static bool sig_whole;
static sig_event_t sig_whole_ev;
static sig_rec_t sig_whole_rec;

static void sig_job(void *ctx)
{
	(void)ctx;
	radio_settings_t rs;
	sig_event_t ev = sig_whole ? sig_whole_ev : sig_event_of((uint8_t)job.channel, (int32_t)job.id);
	if (ev == SIG_EV_COUNT)
		return;
	radio_get_settings(&rs);
	sig_rec_t was, now;
	uint8_t a[SIG_REC_LEN], b[SIG_REC_LEN];
	radio_sig_get(&rs, ev, &was);
	now = was;
	if (sig_whole) {
		sig_whole = false;
		now.fm = sig_whole_rec.fm;	// the DMR output stays as it is
		memcpy(now.hz, sig_whole_rec.hz, sizeof now.hz);
		memcpy(now.ms10, sig_whole_rec.ms10, sizeof now.ms10);
	} else {
		sig_change(&now, (uint8_t)job.channel, (int32_t)job.id);
	}
	sig_rec_encode(&was, a);
	sig_rec_encode(&now, b);
	if (!codeplug_keys_write_record((uint16_t)(CODEPLUG_KEY_SIG_BEGIN + ev), a, b, SIG_REC_LEN)) {
		save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
		return;
	}
	// Read again after the write (a flash write can take a while): only this event's record changes
	radio_get_settings(&rs);
	radio_sig_put(&rs, ev, &now);
	radio_set_settings(&rs);
}

static bool sig_post(uint8_t id, int32_t value)
{
	radio_settings_t rs;
	sig_rec_t r;
	uint8_t b[SIG_REC_LEN];
	sig_event_t ev = sig_event_of(id, value);
	if (ev == SIG_EV_COUNT || job_busy())
		return false;
	radio_get_settings(&rs);
	radio_sig_get(&rs, ev, &r);
	sig_change(&r, id, value);
	sig_rec_encode(&r, b);
	if (!sig_rec_decode(b, SIG_REC_LEN, ev, &r))
		return false;	// a value the setting can't take
	job.channel = id;
	job.id = (uint32_t)value;
	return storage_job_post(sig_job, NULL);
}

bool ui_svc_sig_fm_set(uint8_t ev, uint8_t out, const uint16_t *hz, const uint8_t *ms10)
{
	if (ev >= SIG_EV_COUNT || job_busy())
		return false;
	radio_settings_t rs;
	sig_rec_t r;
	uint8_t b[SIG_REC_LEN];
	radio_get_settings(&rs);
	radio_sig_get(&rs, (sig_event_t)ev, &r);
	r.fm = out;
	memcpy(r.hz, hz, sizeof r.hz);
	memcpy(r.ms10, ms10, sizeof r.ms10);
	sig_rec_encode(&r, b);
	if (!sig_rec_decode(b, SIG_REC_LEN, (sig_event_t)ev, &r))
		return false;	// not a record the event can take
	sig_whole = true;
	sig_whole_ev = (sig_event_t)ev;
	sig_whole_rec = r;
	if (!storage_job_post(sig_job, NULL)) {
		sig_whole = false;
		return false;
	}
	return true;
}
#endif

static channel_t job_ch;	// the job's working copy of the stored channel

#if CONFIG_P25
// A plain channel in P25 (the VFO, a mode changed for now) made a stored P25 channel from the radio's P25 settings
// (p25-codeplug.md 2.3): its NACs, the squelch, the talk target's stored contact (none: talk group 1), talkaround
// on or automatic; the NACs and squelch from conv instead when given (the channel editor's). Uses job_ch
static bool p25_save_now(uint16_t number, const channel_t *ch, const p25_conv_t *given)
{
	radio_p25_settings_t s;
	radio_p25_settings(&s);
	p25_conv_t conv = { .rx_nac = s.rx_nac, .tx_nac = s.tx_nac,
			    .squelch = s.rx_tgid != 0 ? P25_SQUELCH_SELECTIVE : P25_SQUELCH_NORMAL };
	if (given != NULL)
		conv = *given;
	if (ch != &job_ch)
		job_ch = *ch;
#if CONFIG_DMR
	job_ch.contact = codeplug_contact_find_index(s.tx_dst, !s.unit_call, NULL);
#else
	job_ch.contact = 0;
#endif
	job_ch.dmo = s.talkaround == RADIO_P25_TA_ON;
	return p25_conv_save(number, &job_ch, &conv);
}
#endif

#if CONFIG_NXDN
// A plain channel in NXDN (the VFO, a mode changed for now) made a stored NXDN channel from the radio's NXDN settings
// (nxdn-codeplug.md 2.2): the rate, the RANs, the squelch, the talk target's stored contact (none: group 1); the
// block from conv instead when given (the channel editor's). Uses job_ch
static bool nxdn_save_now(uint16_t number, const channel_t *ch, const nxdn_conv_t *given)
{
	radio_nxdn_settings_t s;
	radio_nxdn_settings(&s);
	nxdn_conv_t conv = { .rate9600 = s.rate9600, .rx_ran = s.rx_ran, .tx_ran = s.tx_ran,
			     .squelch = s.rx_gid != 0 ? NXDN_SQUELCH_SELECTIVE : NXDN_SQUELCH_RAN };
	if (given != NULL)
		conv = *given;
	if (ch != &job_ch)
		job_ch = *ch;
	job_ch.contact = codeplug_contact_find_index(s.tx_dst, !s.unit_call, NULL);	// CONFIG_NXDN needs CONFIG_DMR
	return nxdn_conv_save(number, &job_ch, &conv);
}
#endif

#if CONFIG_YSF
// A plain channel in YSF (the VFO, a mode changed for now) made a stored YSF channel from the radio's YSF settings
// (ysf-codeplug.md 2.1): the DG-IDs and DN / VW in force on it (its own for now, else the VFO's); the block from given
// instead when given (the channel editor's). Uses job_ch
static bool ysf_save_now(uint16_t number, const channel_t *ch, const ysf_chan_t *given)
{
	radio_ysf_settings_t s;
	radio_ysf_settings(&s);
	ysf_chan_t yc = { .tx_dgid = s.tx_dgid, .rx_dgid = s.rx_dgid, .tx_vw = s.tx_vw };
	if (s.temp_chan == number) {
		yc.tx_dgid = s.temp_tx_dgid;
		yc.rx_dgid = s.temp_rx_dgid;
		yc.tx_vw = s.temp_tx_vw;
	}
	if (given != NULL)
		yc = *given;
	if (ch != &job_ch)
		job_ch = *ch;
	return ysf_chan_save(number, &job_ch, &yc);
}
#endif

// A plain channel in an air mode written as a stored channel of its kind (the VFO, a mode changed for now); false in
// *ok's place when it isn't one: the caller writes it as a plain channel
static bool air_save_now(uint16_t number, const channel_t *ch, bool *ok)
{
	if (ch->kind != CODEPLUG_KIND_NONE)
		return false;
#if CONFIG_P25
	if (ch->mode == RADIO_MODE_P25) {
		*ok = p25_save_now(number, ch, NULL);
		return true;
	}
#endif
#if CONFIG_NXDN
	if (ch->mode == RADIO_MODE_NXDN) {
		*ok = nxdn_save_now(number, ch, NULL);
		return true;
	}
#endif
#if CONFIG_YSF
	if (ch->mode == RADIO_MODE_YSF) {
		*ok = ysf_save_now(number, ch, NULL);
		return true;
	}
#endif
	(void)number;
	(void)ok;
	return false;
}

// Power, bandwidth, tones, mode, color code and timeslot go into the channel, and the squelch when the channel has a
// level of its own; else it becomes the default squelch preference. The radio core re-reads the channel
// (codeplug_serial), and the clear makes the remaining flags follow the new values
static void save_channel_job(void *ctx)
{
	(void)ctx;
	if (!codeplug_channel(job.channel, &job_ch)) {
		save_failed(TRN(STORE_ERR_CHANNEL_READ, "Couldn't read the channel: not saved"));
		return;
	}
	if (job.temp & RADIO_TEMP_POWER)
		job_ch.power = job.power;
	if (job.temp & RADIO_TEMP_BW)
		job_ch.bw = job.now.bw;
	if (job.temp & RADIO_TEMP_TX_TONE)
		job_ch.tx_tone = job.now.tx_tone;
	if (job.temp & RADIO_TEMP_RX_TONE)
		job_ch.rx_tone = job.now.rx_tone;
	if (job.temp & RADIO_TEMP_MODE)
		job_ch.mode = job.now.mode;
	if (job.temp & RADIO_TEMP_CC)
		job_ch.color_code = job.now.color_code;
	if (job.temp & RADIO_TEMP_TS)
		job_ch.timeslot = job.now.timeslot;
	bool own_squelch = job_ch.squelch != 0;
	if ((job.temp & RADIO_TEMP_SQUELCH) && own_squelch)
		job_ch.squelch = job.squelch != 0 ? job.squelch : 1;	// a stored 0 is the radio's default, not open: the loosest
	bool ok;
	if (!air_save_now(job.channel, &job_ch, &ok)) {
#if CONFIG_SCAN && CONFIG_DUAL_WATCH
		// Publish the channel with the write. A clear request here would follow a later A/B selection.
		if (job.dual_power) {
			storage_lock();
			ok = codeplug_set_channel(job.channel, &job_ch);
			if (ok)
				radio_dual_power_saved(job.channel);
			storage_unlock();
			if (ok)
				return;
		} else
#endif
			ok = codeplug_set_channel(job.channel, &job_ch);
	}
	if (!ok) {
		save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
		return;
	}
	if ((job.temp & RADIO_TEMP_SQUELCH) && !own_squelch) {
		settings_t *st = settings_begin();
		st->squelch = job.squelch;
		settings_end(hal_millis());
	}
	radio_req_clear_temporary();
}

#if CONFIG_DUAL_WATCH
static const radio_view_t *selected;	// ui_svc_selected_view: the UI's, NULL the radio's

void ui_svc_selected_view(const radio_view_t *v)
{
	selected = v;
}
#endif

// The view a save acts on, in ui_svc_view: in dual watch the selected channel's wherever the receiver is, as the
// requests after it do (RQ_SELECTED, #1843)
static void selected_view(void)
{
	radio_get_view(&ui_svc_view);
#if CONFIG_DUAL_WATCH
	if (selected != NULL)
		ui_svc_view = *selected;
#endif
}

// A save belongs to the selected pane, even while the receiver is listening to the other one.
static const radio_view_t *save_view(void)
{
	selected_view();
#if CONFIG_DUAL_WATCH
	ui_dual_ref_t ref[2];
	uint8_t sel;
	if (ui_svc_dual_get(ref, &sel)) {
		// ui_dual_view can fall back to the tuned channel until the selected pane has a snapshot.
		const radio_view_t *v = &ui_svc_view;
		if (v->vfo != ref[sel].vfo || (!v->vfo && (v->zone_index != ref[sel].zone || v->zone_pos != ref[sel].pos)))
			return NULL;
	}
#endif
	return &ui_svc_view;
}

// Take the channel number and the changes for now from the same view before posting the job.
static bool take_channel(const radio_view_t *v)
{
	if (job_busy() || !v || v->vfo || v->channel_number == 0 || v->hotspot)
		return false;
	job.channel = v->channel_number;
	job.temp = v->temp;
	job.power = v->power;
	job.squelch = v->squelch;
	job.now = v->ch;
	return true;
}

bool ui_svc_save_channel(void)
{
	return take_channel(save_view()) && cp_post(save_channel_job);
}

#if CONFIG_P25 || CONFIG_NXDN || CONFIG_YSF
// The channel editor's P25, NXDN or YSF channel with its block: a plain one in that mode becomes a stored one as in
// air_save_now; one of the kind is written with the block over its tag's, the rest of the tag kept. A copy (from: the
// source, another number) takes the source's tag first, so it keeps the same; where that fails its tag is new. False
// in *ok's place when ch is neither: the caller writes it as usual
static bool air_conv_save(uint16_t number, uint16_t from, const channel_t *ch, const ui_air_conv_t *conv, bool *ok)
{
	bool plain = ch->kind == CODEPLUG_KIND_NONE;
	bool p25 = false, nxdn = false, ysf = false;
#if CONFIG_P25
	p25 = plain ? ch->mode == RADIO_MODE_P25 : ch->kind == CODEPLUG_KIND_P25;
#endif
#if CONFIG_NXDN
	nxdn = plain ? ch->mode == RADIO_MODE_NXDN : ch->kind == CODEPLUG_KIND_NXDN;
#endif
#if CONFIG_YSF
	ysf = plain ? ch->mode == RADIO_MODE_YSF : ch->kind == CODEPLUG_KIND_YSF;
#endif
	if (!p25 && !nxdn && !ysf)
		return false;
	if (!plain && from != 0 && from != number && codeplug_set_channel(number, ch))
		(void)codeplug_tag_copy(from, number, ch);
#if CONFIG_P25
	if (p25)
		*ok = plain ? p25_save_now(number, ch, &conv->p25) : p25_conv_save(number, ch, &conv->p25);
#endif
#if CONFIG_NXDN
	if (nxdn)
		*ok = plain ? nxdn_save_now(number, ch, &conv->nxdn) : nxdn_conv_save(number, ch, &conv->nxdn);
#endif
#if CONFIG_YSF
	if (ysf)
		*ok = plain ? ysf_save_now(number, ch, &conv->ysf) : ysf_chan_save(number, ch, &conv->ysf);
#endif
	return true;
}
#endif

// The channel editor's whole channel (ui.md 2.1). Writing the channel in use drops its temporary changes: the radio
// core re-reads it (codeplug_serial), and the edited values are what the user wants now. Whether it is the channel in
// use is decided here on the UI task: the job runs on the housekeeping task, which must not touch ui_svc_view. A copy
// of a channel of a kind takes its source's tag (job.id: the source); a plain channel in P25 or NXDN becomes a stored
// one of that kind
static void write_channel_job(void *ctx)
{
	(void)ctx;
	bool ok = false;
	uint16_t from = (uint16_t)job.id;
	bool done = false;
#if CONFIG_P25 || CONFIG_NXDN || CONFIG_YSF
	done = job.air_set && air_conv_save(job.channel, from, &job.now, &job.air, &ok);
#endif
	if (!done && !air_save_now(job.channel, &job.now, &ok))
		ok = codeplug_set_channel(job.channel, &job.now) &&
		     (job.now.kind == CODEPLUG_KIND_NONE ||
#if CONFIG_DMR_AES
		      (job.now.kind == CODEPLUG_KIND_DMR_AES && job.now.aes_ref) ||
#endif
		      from == 0 || from == job.channel ||
		      codeplug_tag_copy(from, job.channel, &job.now));
	if (!ok) {
		save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
		return;
	}
	if (job.temp != 0) {
		radio_req_clear_temporary();
	}
}

// conv: the block of a P25, NXDN or YSF channel (the channel editor's), NULL: none given
static bool write_channel_post(uint16_t number, const channel_t *ch, uint16_t from, const void *conv)
{
	if (number == 0 || number > CODEPLUG_CHANNELS_MAX || job_busy()) {
		return false;
	}
	selected_view();
	job.channel = number;
	job.temp = !ui_svc_view.vfo && ui_svc_view.channel_number == number && ui_svc_view.temporary;	// here: drop the temporary changes after it
	job.now = *ch;
	job.id = from;
#if CONFIG_P25 || CONFIG_NXDN || CONFIG_YSF
	job.air_set = conv != NULL;	// before the post: the job may run at once on its own task
	if (conv != NULL)
		job.air = *(const ui_air_conv_t *)conv;
#else
	(void)conv;
#endif
	return cp_post(write_channel_job);
}

bool ui_svc_write_channel(uint16_t number, const channel_t *ch, uint16_t from)
{
	return write_channel_post(number, ch, from, NULL);
}

#if CONFIG_P25 || CONFIG_NXDN || CONFIG_YSF
bool ui_svc_write_channel_air(uint16_t number, const channel_t *ch, uint16_t from, const ui_air_conv_t *conv)
{
	return write_channel_post(number, ch, from, conv);
}
#endif

#if CONFIG_CONTACT_EDIT
// The contact editor's contact (ui.md 2.4). The radio core's name cache follows codeplug_serial()

static void write_contact_job(void *ctx)
{
	(void)ctx;
	if (!codeplug_set_contact(job.channel, &job.contact)) {
		save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
	}
}

bool ui_svc_write_contact(uint16_t index, const contact_t *c)
{
	if (index == 0 || index > CODEPLUG_CONTACTS_MAX || job_busy()) {
		return false;
	}
	job.channel = index;
	job.contact = *c;
	return cp_post(write_contact_job);
}
#endif

#if CONFIG_ZONE_EDIT
// The zone editor's changes (ui.md 2.2), queued: Move up pressed again while the last move is still being written
// waits its turn instead of being refused. The UI task adds at zq_head, the job takes from zq_tail. A new zone ahead
// of others or a deleted zone moves zone indexes: the radio core and dual watch follow them through zone_edit's log
// when they see the codeplug change, so the job only writes
#define ZONE_QUEUE	4u
static zone_op_t zq[ZONE_QUEUE];
static volatile uint8_t zq_head, zq_tail;

static tr_id_t zone_edit_text(zone_edit_result_t r)
{
	switch (r) {
	case ZONE_EDIT_FULL: return TRN(STORE_ERR_ZONE_FULL, "Zone full: not saved");
	case ZONE_EDIT_ZONES_FULL: return TRN(ZONE_ERR_NO_ROOM, "No room for another zone");
	case ZONE_EDIT_IN_ZONE: return TRN(STORE_ERR_ALREADY_IN_ZONE, "Already in this zone");
	case ZONE_EDIT_NO_FREE: return TRN(TOAST_NO_FREE_CHANNEL, "No free channel");
	case ZONE_EDIT_NO_NAME: return TRN(TOAST_NAME_FIRST, "Give it a name first");
	case ZONE_EDIT_EDGE: return TRN(STORE_ERR_ALREADY_AT_END, "Already at the end");
	case ZONE_EDIT_NO_ZONE: return TRN(STORE_ERR_ZONE_GONE, "That zone is gone");
	case ZONE_EDIT_NO_CHANNEL: return TRN(STORE_ERR_CHANNEL_GONE, "That channel is gone");
	default: return TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved");
	}
}

// A refusal drops the changes queued after it: they were made on the zone as the UI saw it with this one done
static void zone_edit_job(void *ctx)
{
	(void)ctx;
	while (zq_tail != zq_head) {
		zone_edit_result_t r = zone_edit_apply(&zq[zq_tail % ZONE_QUEUE], NULL);
		if (r != ZONE_EDIT_OK) {
			save_failed(zone_edit_text(r));
			zq_tail = zq_head;
			break;
		}
		zq_tail = (uint8_t)(zq_tail + 1u);
	}
}

// The job, unless one (this or another write) is running: then ui_svc_zone_poll posts it later
static void zone_kick(void)
{
	if (zq_tail != zq_head && !job_busy()) {
		cp_post(zone_edit_job);
	}
}

// The edits queued, dropped with the held write (cp_drop)
static void zone_drop(void)
{
	zq_tail = zq_head;
}

bool ui_svc_zone_edit(const zone_op_t *op)
{
	if ((uint8_t)(zq_head - zq_tail) >= ZONE_QUEUE) {
		return false;
	}
	zq[zq_head % ZONE_QUEUE] = *op;
	zq_head = (uint8_t)(zq_head + 1u);
	zone_kick();
	return true;
}

void ui_svc_zone_poll(void)
{
	zone_kick();
}

bool ui_svc_zone_pending(void)
{
	return zq_tail != zq_head;
}
#endif

#if CONFIG_DMR
// The first stored contact with this ID and kind becomes the channel's talk target. Searching the contacts reads up
// to 1024 records, so it is part of the job too. Until it is done the target is a temporary one (ui_svc_talk_to)
static void save_target_job(void *ctx)
{
	(void)ctx;
	if (!codeplug_channel(job.channel, &job_ch)) {
		save_failed(TRN(STORE_ERR_TARGET_CHANNEL_READ, "Couldn't read the channel: for now only"));
		return;
	}
	// A contact record that couldn't be read counts as not stored: nothing is written then
	uint16_t found = codeplug_contact_find_index(job.id, !job.private_call, &job.target);
	if (found == 0) {
		save_failed(TRN(STORE_ERR_TARGET_NOT_STORED, "Not a stored contact: for now only"));
		return;
	}
	job_ch.contact = found;
	if (!codeplug_set_channel(job.channel, &job_ch)) {
		save_failed(TRN(STORE_ERR_TARGET_NOT_WRITTEN, "Codeplug not written: for now only"));
		return;
	}
}

bool ui_svc_save_talk_target(uint32_t id, bool private_call)
{
	if (id == 0)
		return false;
	const radio_view_t *v = save_view();
	if (!v)
		return false;
	if (v->vfo) {
		if (!(CONFIG_VFO && CONFIG_DMR) || v->hotspot)
			return false;
		radio_req_dmr_target(id, private_call, false);	// the VFO's own target: kept with its settings, nothing to write
		return true;
	}
	if (!take_channel(v))
		return false;
	job.id = id;
	job.private_call = private_call;
	if (!cp_post(save_target_job))
		return false;
	radio_req_dmr_target(id, private_call, true);	// in effect at once; the job makes it the channel's
	return true;
}
#endif

// Factory reset: the settings back to the defaults (saved at once), the native area emptied when it holds our data
// or nothing (storage_native_erase leaves another firmware's data alone), then a restart so every task starts from
// the defaults. Never the open-firmware codeplug, the calibration, or the settings ring and journal as raw flash (the
// defaults go in as a new record, through the foreign region guard)
static void factory_reset_job(void *ctx)
{
	(void)ctx;
	settings_t *st = settings_begin();
	settings_defaults(st);	// cp_flags too: "Use anyway" doesn't outlive a reset
	board_rx_ext_set(false);
	settings_end(hal_millis());
	codeplug_accept(false);
	bool saved = settings_flush();
	// A detour's hold saves nothing (settings_flush false): no erase then, never half a reset
	storage_native_t n = settings_held() ? STORAGE_NATIVE_FAILED : storage_native_erase();
	if (!saved && storage_ready()) {
		save_failed(TRN(STORE_ERR_RESET_SETTINGS, "Reset: the settings couldn't be saved"));
		return;
	}
	if (n == STORAGE_NATIVE_FAILED && storage_ready()) {
		save_failed(TRN(STORE_ERR_RESET_ERASE, "Reset: native area couldn't be erased"));
		return;
	}
	if (board.system != NULL && board.system->reboot != NULL) {
		(void)crash_reboot(board.system, HAL_REBOOT_NORMAL, CRASH_WHY_SETTINGS_RESET);	// returns only when it failed
	}
	radio_req_reload();	// no restart: the radio core takes the defaults now
}

bool ui_svc_factory_reset(void)
{
	return storage_job_post(factory_reset_job, NULL);
}

#if CONFIG_FONT_CUSTOM
uint8_t ui_svc_font(void)
{
	return codeplug_font();
}

bool ui_svc_font_read(uint32_t off, uint8_t *buf, unsigned n)
{
	return codeplug_font_read(off, buf, n);
}
#endif

#if CONFIG_BACKDROP
bool ui_svc_bg_image(void)
{
	return codeplug_bg_image();
}

bool ui_svc_bg_image_row(uint16_t y, uint16_t *px)
{
	return codeplug_bg_image_row(y, px);
}
#endif

bool ui_svc_boot_image(uint16_t *w, uint16_t *h)
{
	return codeplug_boot_image(w, h);
}

bool ui_svc_boot_image_row(uint16_t y, uint16_t w, uint16_t *px)
{
	return codeplug_boot_image_row(y, w, px);
}

void ui_svc_boot_text(char line1[17], char line2[17])
{
	codeplug_boot_text(line1, line2);
}

void ui_svc_name_get(uint8_t which, char out[17])
{
	char other[CODEPLUG_NAME_LEN + 1];
	if (which == UI_NAME_RADIO)
		codeplug_radio_name(out);
	else if (which == UI_NAME_BOOT1)
		codeplug_boot_text(out, other);
	else if (which == UI_NAME_BOOT2)
		codeplug_boot_text(other, out);
#if CONFIG_YSF
	else if (which == UI_NAME_YSF_CALL) {
		ysf_radio_t r;

		ysf_radio_load(&r);	// as stored; "" none
		memcpy(out, r.callsign, sizeof r.callsign);
	}
#endif
	else
		out[0] = '\0';
}

// The boot lines are one record: the line not changed is read again here, so a CPS write since stays
static void name_job(void *ctx)
{
	(void)ctx;
	char l1[CODEPLUG_NAME_LEN + 1], l2[CODEPLUG_NAME_LEN + 1];
	bool ok;
	if (job.channel == UI_NAME_RADIO) {
		ok = codeplug_set_radio_name(job.name);
#if CONFIG_YSF
	} else if (job.channel == UI_NAME_YSF_CALL) {
		// The YSF record (ysf-codeplug.md 1): the callsign, upper case, over the front of the record: what a later
		// version keeps past it stays. Empty with nothing past it: removed
		ysf_radio_t r;
		uint8_t rec[YSF_CP_RADIO_MAX];
		uint16_t key = (uint16_t)(CODEPLUG_KEY_MODE_SET + CODEPLUG_KIND_YSF);
		int len = codeplug_kv_get(key, rec, sizeof rec);

		memset(&r, 0, sizeof r);
		for (uint8_t i = 0; i < YSF_CP_CALL_LEN && job.name[i]; i++)
			r.callsign[i] = (char)(job.name[i] >= 'a' && job.name[i] <= 'z' ? job.name[i] - 'a' + 'A' : job.name[i]);
		ysf_radio_encode(&r, rec);
		if (len < (int)YSF_CP_CALL_LEN)
			len = YSF_CP_CALL_LEN;
		if (len > (int)sizeof rec)
			ok = false;	// longer than any version's: not cut short
		else if (r.callsign[0] || len > (int)YSF_CP_CALL_LEN)
			ok = codeplug_kv_set(key, rec, (uint16_t)len);
		else
			ok = codeplug_kv_remove(key);
#endif
	} else {
		codeplug_boot_text(l1, l2);
		ok = codeplug_set_boot_text(job.channel == UI_NAME_BOOT1 ? job.name : l1,
					    job.channel == UI_NAME_BOOT2 ? job.name : l2);
	}
	if (!ok)
		save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
}

bool ui_svc_name_set(uint8_t which, const char *text)
{
	if (which >= UI_NAME_COUNT || job_busy())
		return false;
	job.channel = which;
	strncpy(job.name, text, CODEPLUG_NAME_LEN);
	job.name[CODEPLUG_NAME_LEN] = '\0';
	return cp_post(name_job);
}

#if CONFIG_KEY_ASSIGN
// --- Side keys (core/input/keyassign.h): the codeplug's quick-key slots, a copy here (UI task only), the key map
// built from them handed to the input task. A codeplug a CPS wrote is read again; a change made in Settings is
// written by a storage job, and until it lands the copy here is the one that counts ---

_Static_assert(UI_KEY_ROLES == KEYASSIGN_ROLES, "a setting pair per role");
static uint16_t key_slots[KEYASSIGN_SLOTS];
static uint16_t key_job_slots[KEYASSIGN_SLOTS];	// what the job writes (filled only while no job is pending)
static uint32_t key_serial;
static bool key_loaded, key_dirty;
static bool key_ab;	// the map key_apply handed the input task has an A/B key

static void key_apply(void)
{
	keymap_entry_t map[INPUT_KEYS_MAX];
	uint8_t n = board.keymap_len > INPUT_KEYS_MAX ? INPUT_KEYS_MAX : board.keymap_len;
	keyassign_build(board.keymap, n, board.side_keys, board.side_key_count, key_slots, map);
	keyassign_build_home(map, n, board.home_keys, board.home_key_count, board.side_key_count, key_slots);
	input_set_keymap(map);
	key_ab = false;
	for (uint8_t i = 0; i < n; i++)
		key_ab = key_ab || map[i].short_action == ACT_AB || map[i].long_action == ACT_AB;
}

bool ui_svc_ab_key(void)
{
	if (key_loaded)
		return key_ab;
	for (uint8_t i = 0; i < board.keymap_len; i++)	// not loaded yet: the board's
		if (board.keymap[i].short_action == ACT_AB || board.keymap[i].long_action == ACT_AB)
			return true;
	return false;
}

static void key_load(void)
{
	key_serial = codeplug_serial();
	(void)codeplug_quick_keys(key_slots);	// none stored: all 0, no marker, the board's key map
	for (uint8_t i = 0; i < board.home_key_count && i < 8u; i++) {
		uint8_t role = (uint8_t)(board.side_key_count + i);
		if ((board.home_keys_hold_only & (1u << i)) && keyassign_get(key_slots, role, false) != KEYFN_DEFAULT)
			keyassign_set(key_slots, role, false, KEYFN_DEFAULT);	// its press is the menus' (a codeplug said otherwise)
	}
	key_loaded = true;
	key_apply();
}

// The slots read again at the next poll (the UI task's): a held write of them was dropped
static void key_reload(void)
{
	key_loaded = false;
}

static void key_write_job(void *ctx)
{
	(void)ctx;
	if (!codeplug_set_quick_keys(key_job_slots)) {
		save_failed(TRN(STORE_ERR_KEYS_NOT_SAVED, "Couldn't save the keys: for now only"));
	}
}

void ui_svc_keys_poll(void)
{
	if (!key_loaded) {
		key_load();
	}
	if (key_dirty) {
		if (job_busy()) {
			return;
		}
		memcpy(key_job_slots, key_slots, sizeof(key_job_slots));
		if (cp_post(key_write_job)) {
			key_dirty = false;
		}
		return;
	}
	if (!job_busy() && codeplug_serial() != key_serial) {
		key_load();	// a CPS or TFTP write, or our own job, landed
	}
}

static int32_t key_get(uint8_t id)
{
	if (!key_loaded) {
		key_load();
	}
	uint8_t k = (uint8_t)(id - UI_SET_KEY_FIRST);
	uint8_t fn = keyassign_get(key_slots, k / 2u, (k & 1u) != 0);
	// A home key's slot holding what it can't do (Monitor, Tone burst from a CPS) reads as Default, as it acts
	if (k / 2u >= board.side_key_count && !keyassign_home_allowed(fn, (k & 1u) != 0)) {
		return KEYFN_DEFAULT;
	}
	return fn;
}

uint8_t ui_svc_home_key(uint8_t action, uint8_t gesture, bool home)
{
	if (action < ACT_HOME_KEY_1) {
		return action;
	}
	if (!key_loaded) {
		key_load();
	}
	uint8_t n = board.keymap_len > INPUT_KEYS_MAX ? INPUT_KEYS_MAX : board.keymap_len;
	return keyassign_home_event(action, gesture, home, board.keymap, n, board.home_keys, board.home_key_count,
				    board.side_key_count, key_slots);
}

bool ui_svc_key_offered(uint8_t id, int32_t value)
{
	uint8_t k = (uint8_t)(id - UI_SET_KEY_FIRST);
	if (id < UI_SET_KEY_FIRST || id > UI_SET_KEY_LAST || value < 0 || value >= KEYFN_COUNT) {
		return false;
	}
	if (k / 2u < board.side_key_count) {
		return keyassign_allowed((uint8_t)value, (k & 1u) != 0);
	}
	if (k / 2u >= board.side_key_count + board.home_key_count)
		return false;
	if (!(k & 1u) && (board.home_keys_hold_only & (1u << (k / 2u - board.side_key_count))) && value != KEYFN_DEFAULT)
		return false;	// a key the menus need: its press stays
	return keyassign_home_allowed((uint8_t)value, (k & 1u) != 0);
}

static bool key_set(uint8_t id, int32_t value)
{
	if (!ui_svc_key_offered(id, value)) {
		return false;
	}
	uint8_t k = (uint8_t)(id - UI_SET_KEY_FIRST);
	if (!key_loaded) {
		key_load();
	}
	keyassign_set(key_slots, k / 2u, (k & 1u) != 0, (uint8_t)value);
	key_apply();
	key_dirty = true;
	return true;
}
#endif

int ui_svc_custom_theme(uint8_t *rec, uint16_t max)
{
	return codeplug_kv_get(CODEPLUG_KEY_CUSTOM_THEME, rec, max);
}

// --- The radio's preferences as keys of the codeplug's settings area (docs/spec/codeplug-settings.md 3) ---
// A key the codeplug editor wrote holds its setting: taken at start and whenever codeplug_kv_serial() moves on (a
// codeplug written, a key written), through the same path a menu row takes (ui_svc_prefs_take, then the UI applies it).
// An absent key leaves the radio's own setting. A change on the radio writes the key only when the codeplug has it.
// Each row is the key, the setting's id and its range; the value is the one the menu row stores
typedef struct {
	uint8_t theme, brightness, key_tones, tone_volume, squelch, batt_saver, gps, low_batt, mic_gain, knob_home, aprs_heard;
	int8_t tz;
	int16_t backlight;
	uint16_t tot, auto_lock, auto_off;
} ui_keyed_t;

static const codeplug_key_row_t ui_keys[] = {
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_THEME, CODEPLUG_T_ENUM, CONFIG_UI_COLOR, ui_keyed_t, theme, 0, 12),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_BRIGHTNESS, CODEPLUG_T_UINT, 1, ui_keyed_t, brightness, 10, 100),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_BACKLIGHT, CODEPLUG_T_INT, 1, ui_keyed_t, backlight, -600, 600),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_KEY_TONES, CODEPLUG_T_BOOL, CONFIG_BEEP, ui_keyed_t, key_tones, 0, 1),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_TONE_VOLUME, CODEPLUG_T_UINT, CONFIG_BEEP, ui_keyed_t, tone_volume, 0, 10),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_SQUELCH, CODEPLUG_T_UINT, 1, ui_keyed_t, squelch, 0, 9),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_TOT, CODEPLUG_T_UINT, 1, ui_keyed_t, tot, 0, 3600),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_BATT_SAVER, CODEPLUG_T_ENUM, CONFIG_BATTERY_SAVE, ui_keyed_t, batt_saver, 0, 3),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_GPS, CODEPLUG_T_BOOL, CONFIG_GPS, ui_keyed_t, gps, 0, 1),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_TZ, CODEPLUG_T_INT, 1, ui_keyed_t, tz, -48, 56),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_AUTO_LOCK, CODEPLUG_T_UINT, 1, ui_keyed_t, auto_lock, 0, 3600),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_AUTO_OFF, CODEPLUG_T_UINT, 1, ui_keyed_t, auto_off, 0, 1440),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_LOW_BATT, CODEPLUG_T_UINT, 1, ui_keyed_t, low_batt, 0, 50),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_MIC_GAIN, CODEPLUG_T_UINT, 1, ui_keyed_t, mic_gain, 0, 10),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_KNOB_HOME, CODEPLUG_T_ENUM, 1, ui_keyed_t, knob_home, 0, 2),
	CODEPLUG_KEY_ROW(CODEPLUG_KEY_APRS_HEARD_ALERT, CODEPLUG_T_BOOL, CONFIG_APRS_RX, ui_keyed_t, aprs_heard, 0, 1),
};
#define UI_KEYS_N	((uint8_t)(sizeof(ui_keys) / sizeof(ui_keys[0])))
// The setting of each row, in the same order
static const uint8_t ui_key_ids[] = {
	UI_SET_THEME, UI_SET_BRIGHTNESS, UI_SET_BACKLIGHT_S, UI_SET_KEY_TONES, UI_SET_TONE_VOLUME, UI_SET_SQUELCH,
	UI_SET_TOT_S, UI_SET_BATTERY_SAVER, UI_SET_GPS, UI_SET_TZ, UI_SET_AUTO_LOCK_S, UI_SET_AUTO_OFF_MIN,
	UI_SET_LOW_BATTERY, UI_SET_MIC_GAIN, UI_SET_KNOB_HOME, UI_SET_APRS_HEARD_ALERT,
};
_Static_assert(sizeof(ui_key_ids) == UI_KEYS_N, "a setting per key row");
_Static_assert(UI_KEYS_N <= CODEPLUG_KEYS_MAX, "codeplug_keys_store's batch");
_Static_assert(UI_KEYS_N <= UI_SVC_PREFS_MAX, "ui_svc_prefs_take's output");

static int key_row_of(uint8_t id)
{
	for (uint8_t i = 0; i < UI_KEYS_N; i++) {
		if (ui_key_ids[i] == id && ui_keys[i].built)
			return i;
	}
	return -1;
}

// The radio's settings as the rows hold them
static void keyed_now(ui_keyed_t *k)
{
	memset(k, 0, sizeof *k);
	for (uint8_t i = 0; i < UI_KEYS_N; i++) {
		if (ui_keys[i].built)
			codeplug_keys_set_field(&ui_keys[i], k, (uint32_t)ui_svc_setting_get(ui_key_ids[i]));
	}
}

static uint8_t keys_seen;
static bool keys_loaded;

// The Settings rows' own keys (ui_setkeys.h): read in turns after each change of the area, as many a pass as
// ui_svc_prefs_take's output has room for, so a codeplug that sets them all takes a few passes, not a larger buffer
static uint8_t mirror_seen;
static uint8_t mirror_at = 0xFFu;	// the next row to read; 0xFF: none left

static int32_t mirror_value(const uint8_t *v, int len)
{
	uint32_t u = 0;
	for (int i = 0; i < len && i < 4; i++)
		u |= (uint32_t)v[i] << (8 * i);
	if (len > 0 && len < 4 && (v[len - 1] & 0x80u))
		u |= 0xFFFFFFFFu << (8 * len);
	return (int32_t)u;
}

static uint8_t mirror_take(ui_svc_pref_change_t *out, uint8_t n)
{
	static bool started;
	uint8_t serial = codeplug_kv_serial();
	if (!started || serial != mirror_seen) {	// the first pass, then each change of the area
		started = true;
		mirror_seen = serial;
		mirror_at = 0;
	}
	while (mirror_at < ui_setkeys_n && n < UI_SVC_PREFS_MAX) {
		const ui_setkey_t *k = &ui_setkeys[mirror_at++];
		uint8_t v[4];
		int len = codeplug_kv_get(k->key, v, sizeof v);
		if (len <= 0)
			continue;	// no key: the radio's own setting
		int32_t value = mirror_value(v, len);
		if (value == ui_svc_setting_get(k->id))
			continue;
		if (setting_set(k->id, value)) {	// not ui_svc_setting_set: the key has the value already
			out[n].id = k->id;
			out[n].value = value;
			n++;
		}
	}
	if (mirror_at >= ui_setkeys_n)
		mirror_at = 0xFFu;
	return n;
}

uint16_t ui_setkey_of(uint8_t id)
{
	int r = key_row_of(id);
	if (r >= 0)
		return ui_keys[r].key;
	for (uint8_t i = 0; i < ui_setkeys_n; i++) {
		if (ui_setkeys[i].id == id)
			return ui_setkeys[i].key;
	}
	return 0;
}

static uint8_t own_take(ui_svc_pref_change_t *out);

uint8_t ui_svc_prefs_take(ui_svc_pref_change_t *out)
{
	uint8_t n = own_take(out);
	return mirror_take(out, n);
}

static uint8_t own_take(ui_svc_pref_change_t *out)
{
	uint8_t serial = codeplug_kv_serial();
	if (keys_loaded && serial == keys_seen)
		return 0;
	keys_loaded = true;
	keys_seen = serial;
	ui_keyed_t was, now;
	keyed_now(&was);
	now = was;
	if (!codeplug_keys_apply(ui_keys, UI_KEYS_N, &now))
		return 0;
	uint8_t n = 0;
	for (uint8_t i = 0; i < UI_KEYS_N; i++) {
		if (!ui_keys[i].built)
			continue;
		uint32_t v = codeplug_keys_field(&ui_keys[i], &now);
		if (v == codeplug_keys_field(&ui_keys[i], &was))
			continue;
		int32_t value = (int32_t)v;	// an int row's field comes back sign-extended
		if (setting_set(ui_key_ids[i], value)) {	// not ui_svc_setting_set: the key has the value already
			out[n].id = ui_key_ids[i];
			out[n].value = value;
			n++;
		}
	}
	return n;
}

// A key's write, on the housekeeping task: only when the codeplug holds it (the setting is the radio's own
// otherwise). job.channel the key, job.id the value
static void key_follow_job(void *ctx)
{
	(void)ctx;
	int r = key_row_of((uint8_t)job.temp);
	if (r < 0)
		return;
	uint8_t v[CODEPLUG_KV_SCALAR];
	if (codeplug_kv_get(ui_keys[r].key, v, sizeof v) < 0)
		return;
	ui_keyed_t was, now;
	keyed_now(&was);
	now = was;
	codeplug_keys_set_field(&ui_keys[r], &was, ~codeplug_keys_field(&ui_keys[r], &now));	// differs: written
	codeplug_keys_set_field(&ui_keys[r], &now, job.id);
	if (!codeplug_keys_store(&ui_keys[r], 1, &was, &now))
		save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
	keys_seen = codeplug_kv_serial();	// our own write: nothing to take back
}

// A Settings row's own key (ui_setkeys.h), on the housekeeping task: written only when the codeplug holds it.
// job.temp the row's index in ui_setkeys, job.id the value
static void mirror_follow_job(void *ctx)
{
	(void)ctx;
	const ui_setkey_t *k = &ui_setkeys[job.temp];
	uint8_t v[4];
	if (codeplug_kv_get(k->key, v, sizeof v) <= 0)
		return;
	int32_t value = (int32_t)job.id;
	for (int i = 0; i < 4; i++)
		v[i] = (uint8_t)((uint32_t)value >> (8 * i));
	if (!codeplug_kv_set(k->key, v, sizeof v))
		save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
	keys_seen = codeplug_kv_serial();	// our own write: nothing to take back
	mirror_seen = keys_seen;
}

// Every Settings row's key the codeplug has, brought up to the radio's value (ui_svc_setting_follow): for a setting
// changed off ui_svc_setting_set's path, or two at once (Save GPS position). Not while a codeplug change waits for the
// UI to take it (mirror_take): the editor's new value would be overwritten with the radio's old one
static void mirror_sweep_job(void *ctx)
{
	(void)ctx;
	if (codeplug_kv_serial() != mirror_seen)
		return;
	bool wrote = false;
	for (uint8_t i = 0; i < ui_setkeys_n; i++) {
		const ui_setkey_t *k = &ui_setkeys[i];
		uint8_t v[4];
		int len = codeplug_kv_get(k->key, v, sizeof v);
		if (len <= 0)
			continue;
		int32_t value = ui_svc_setting_get(k->id);
		if (value == INT32_MIN || mirror_value(v, len) == value)
			continue;
		for (int b = 0; b < 4; b++)
			v[b] = (uint8_t)((uint32_t)value >> (8 * b));
		if (!codeplug_kv_set(k->key, v, sizeof v)) {
			save_failed(TRN(STORE_ERR_CODEPLUG_WRITE, "Couldn't write the codeplug: not saved"));
			break;
		}
		wrote = true;
	}
	if (wrote) {
		keys_seen = codeplug_kv_serial();	// our own writes: nothing to take back
		mirror_seen = keys_seen;
	}
}

void ui_svc_setting_follow(void)
{
	if (!job_busy())
		(void)storage_job_post(mirror_sweep_job, NULL);
}

static bool mirror_follow(uint8_t id, int32_t value)
{
	for (uint8_t i = 0; i < ui_setkeys_n; i++) {
		if (ui_setkeys[i].id != id)
			continue;
		uint8_t v[4];
		int len = codeplug_kv_get(ui_setkeys[i].key, v, sizeof v);
		if (len <= 0 || mirror_value(v, len) == value || job_busy())
			return false;	// no key (the setting is the radio's own), the same value, or a job already running
		job.temp = i;
		job.id = (uint32_t)value;
		return storage_job_post(mirror_follow_job, NULL);
	}
	return false;
}

static bool key_follow(uint8_t id, int32_t value)
{
	int r = key_row_of(id);
	if (r < 0)
		return mirror_follow(id, value);
	uint8_t v[CODEPLUG_KV_SCALAR];
	int len = codeplug_kv_get(ui_keys[r].key, v, sizeof v);
	if (len < 0)
		return false;	// no key: the setting is the radio's own
	ui_keyed_t k;
	memset(&k, 0, sizeof k);
	codeplug_keys_set_field(&ui_keys[r], &k, (uint32_t)value);
	uint32_t want = codeplug_keys_field(&ui_keys[r], &k), have = 0;
	for (int i = 0; i < len && i < 4; i++)
		have |= (uint32_t)v[i] << (8 * i);
	if (ui_keys[r].type == CODEPLUG_T_INT && len < 4 && (v[len - 1] & 0x80u) != 0)
		have |= 0xFFFFFFFFu << (8 * len);
	if (have == want || job_busy())
		return false;
	job.temp = id;
	job.id = (uint32_t)value;
	return storage_job_post(key_follow_job, NULL);
}

#if CONFIG_BCAST_FM
_Static_assert(UI_FM_PRESETS == CODEPLUG_FM_PRESETS && UI_FM_PRESET_NAME == CODEPLUG_FM_PRESET_NAME, "FM presets");

uint8_t ui_svc_fm_presets(ui_fm_preset_t out[UI_FM_PRESETS])
{
	static uint8_t raw[CODEPLUG_FM_PRESETS * CODEPLUG_FM_PRESET_LEN];	// off the UI task's stack
	int len = codeplug_kv_get(CODEPLUG_KEY_FM_PRESETS, raw, sizeof raw);
	uint8_t n = 0;
	for (int at = 0; len > 0 && at + (int)CODEPLUG_FM_PRESET_LEN <= len && n < UI_FM_PRESETS;
	     at += (int)CODEPLUG_FM_PRESET_LEN) {
		uint32_t k10 = (uint32_t)raw[at] | ((uint32_t)raw[at + 1] << 8);
		if (k10 < 6400u || k10 > 10800u)
			break;
		out[n].khz = k10 * 10u;
		uint8_t j = 0;
		for (; j < UI_FM_PRESET_NAME; j++) {
			char c = (char)raw[at + 2 + j];
			if (c == '\0')
				break;
			out[n].name[j] = c >= ' ' && c <= '~' ? c : '?';
		}
		out[n].name[j] = '\0';
		n++;
	}
	return n;
}

bool ui_svc_fm_presets_save(const ui_fm_preset_t *p, uint8_t n)
{
	static uint8_t raw[CODEPLUG_FM_PRESETS * CODEPLUG_FM_PRESET_LEN];
	if (n > UI_FM_PRESETS)
		n = UI_FM_PRESETS;
	memset(raw, 0, sizeof raw);
	for (uint8_t i = 0; i < n; i++) {
		uint8_t *e = raw + i * CODEPLUG_FM_PRESET_LEN;
		uint32_t k10 = p[i].khz / 10u;
		e[0] = (uint8_t)k10;
		e[1] = (uint8_t)(k10 >> 8);
		strncpy((char *)e + 2, p[i].name, CODEPLUG_FM_PRESET_NAME);
	}
	return codeplug_kv_set(CODEPLUG_KEY_FM_PRESETS, raw, (uint16_t)(n * CODEPLUG_FM_PRESET_LEN));
}

uint32_t ui_svc_fmr_last(void)
{
	settings_t *st = settings_begin();
	uint32_t k = (uint32_t)st->fmr_khz10 * 10u;
	settings_end(hal_millis());
	return k;
}

void ui_svc_fmr_set_last(uint32_t khz)
{
	settings_t *st = settings_begin();
	st->fmr_khz10 = (uint16_t)(khz / 10u);
	settings_end(hal_millis());
}
#endif

// The quick menu's tiles: absent, short or a byte left 0 is the default there
void ui_svc_quick_tiles(uint8_t out[9])
{
	memset(out, 0, 9);
	(void)codeplug_kv_get(CODEPLUG_KEY_QUICK_TILES, out, 9);
}

_Static_assert(UI_QUICK_REPLIES == CODEPLUG_QUICK_REPLIES && UI_QUICK_REPLY_LEN == CODEPLUG_QUICK_REPLY_LEN,
	       "the UI's quick replies are the codeplug record's");

// The quick replies, read again when the codeplug's settings area changes: a text with a byte outside printable
// ASCII ends there (the editor writes only those)
uint8_t ui_svc_quick_replies(char out[UI_QUICK_REPLIES][UI_QUICK_REPLY_LEN + 1u])
{
	static uint8_t raw[CODEPLUG_QUICK_REPLIES * CODEPLUG_QUICK_REPLY_LEN];
	static uint8_t serial = 0xFFu;
	static int len;
	if (codeplug_kv_serial() != serial) {
		serial = codeplug_kv_serial();
		memset(raw, 0, sizeof raw);
		len = codeplug_kv_get(CODEPLUG_KEY_QUICK_REPLIES, raw, sizeof raw);
	}
	uint8_t n = 0;
	for (uint8_t i = 0; len > 0 && i < CODEPLUG_QUICK_REPLIES; i++) {
		const uint8_t *r = raw + i * CODEPLUG_QUICK_REPLY_LEN;
		uint8_t k = 0;
		while (k < CODEPLUG_QUICK_REPLY_LEN && r[k] >= 0x20u && r[k] <= 0x7Eu) {
			out[n][k] = (char)r[k];
			k++;
		}
		out[n][k] = '\0';
		if (k > 0)
			n++;
	}
	return n;
}

#if CONFIG_BATT_LOG
uint16_t ui_svc_battlog_count(void) { return battlog_count(); }
bool ui_svc_battlog_get(uint16_t i, battlog_rec_t *out) { return battlog_get(i, out); }
bool ui_svc_battlog_clear(void) { return battlog_clear(); }
#endif
