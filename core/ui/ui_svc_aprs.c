// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The UI's APRS services over core/aprs (ui_svc_aprs.h)
#include "config.h"
#if CONFIG_APRS
#include "ui_svc_aprs.h"
#include "aprs/aprs_fmt.h"
#include "ui_svc.h"
#include "board.h"
#include "storage/storage.h"
#include "hal_time.h"
#include "codeplug/codeplug_kv.h"
#include <string.h>

bool ui_svc_aprs_view(aprs_view_t *v)
{
	aprs_get_view(v);
	return true;
}

void ui_svc_aprs_cfg(aprs_cfg_t *c)
{
	aprs_get_cfg(c);
}

// The path, the SSID and the frequency also live in the codeplug's APRS record (aprs.md 11): written there by the
// housekeeping task
static void codeplug_job(void *ctx)
{
	(void)ctx;
	(void)aprs_to_codeplug();
}

void ui_svc_aprs_set_cfg(const aprs_cfg_t *c)
{
	aprs_cfg_t old;
	aprs_get_cfg(&old);
	aprs_set_cfg(c, hal_millis());
	if (c->path != old.path || c->ssid != old.ssid || c->region != old.region || c->freq_hz != old.freq_hz) {
		(void)storage_job_post(codeplug_job, NULL);	// busy with another job: the codeplug keeps its own
	}
}

bool ui_svc_aprs_send_now(void)
{
	return aprs_send_now();
}

bool ui_svc_aprs_send_message(const char *to, const char *text, uint8_t flags)
{
	return aprs_send_message_opts(to, text, flags);
}

#if CONFIG_APRS_RX
uint8_t ui_svc_aprs_msg_count(void) { return aprs_msg_count(); }
bool ui_svc_aprs_msg(uint8_t i, aprs_msg_t *out, bool read)
{
	return read ? aprs_msg(i, out) : aprs_msg_peek(i, out);
}
bool ui_svc_aprs_msg_delete(uint8_t i) { return aprs_msg_delete(i); }
#endif

#if CONFIG_APRS_RX
// The beacon alerts' mute list, read again when the codeplug's settings area changes
static char mute[CODEPLUG_APRS_MUTES][CODEPLUG_APRS_MUTE_LEN + 1];
static uint8_t mute_serial = 0xFFu;

static void mute_load(void)
{
	uint8_t serial = codeplug_kv_serial();
	if (serial == mute_serial)
		return;
	mute_serial = serial;
	uint8_t raw[CODEPLUG_APRS_MUTES * CODEPLUG_APRS_MUTE_LEN];
	memset(raw, 0, sizeof raw);
	memset(mute, 0, sizeof mute);
	if (codeplug_kv_get(CODEPLUG_KEY_APRS_MUTE, raw, sizeof raw) <= 0)
		return;
	for (uint8_t i = 0; i < CODEPLUG_APRS_MUTES; i++)
		memcpy(mute[i], raw + i * CODEPLUG_APRS_MUTE_LEN, CODEPLUG_APRS_MUTE_LEN);
}

// An entry "N0CALL" covers N0CALL and every N0CALL-n; "N0CALL-7" that one only
static bool mute_covers(const char *entry, const char *call)
{
	size_t n = strlen(entry);
	if (n == 0u || strncmp(entry, call, n) != 0)
		return false;
	return call[n] == '\0' || (strchr(entry, '-') == NULL && call[n] == '-');
}

bool ui_svc_aprs_muted(const char *call)
{
	mute_load();
	for (uint8_t i = 0; i < CODEPLUG_APRS_MUTES; i++) {
		if (mute_covers(mute[i], call))
			return true;
	}
	return false;
}

bool ui_svc_aprs_mute_set(const char *call, bool on)
{
	mute_load();
	char next[CODEPLUG_APRS_MUTES][CODEPLUG_APRS_MUTE_LEN + 1];
	memset(next, 0, sizeof next);
	uint8_t n = 0;
	bool had = false;
	for (uint8_t i = 0; i < CODEPLUG_APRS_MUTES; i++) {
		if (!mute[i][0])
			continue;
		if (strcmp(mute[i], call) == 0 || (!on && mute_covers(mute[i], call))) {
			had = true;
			if (!on)
				continue;	// off: the entries that cover it go
		}
		memcpy(next[n++], mute[i], CODEPLUG_APRS_MUTE_LEN);
	}
	if (on && !had) {
		if (n >= CODEPLUG_APRS_MUTES || strlen(call) > CODEPLUG_APRS_MUTE_LEN)
			return false;
		memcpy(next[n++], call, strlen(call));
	}
	uint8_t raw[CODEPLUG_APRS_MUTES * CODEPLUG_APRS_MUTE_LEN];
	memset(raw, 0, sizeof raw);
	for (uint8_t i = 0; i < n; i++)
		memcpy(raw + i * CODEPLUG_APRS_MUTE_LEN, next[i], CODEPLUG_APRS_MUTE_LEN);
	bool ok = n == 0u ? codeplug_kv_remove(CODEPLUG_KEY_APRS_MUTE) :
		codeplug_kv_set(CODEPLUG_KEY_APRS_MUTE, raw, (uint16_t)(n * CODEPLUG_APRS_MUTE_LEN));
	mute_serial = 0xFFu;	// read the list again
	return ok;
}

// A packet from a station that isn't muted (not a message to us: that has its own alert)
static void heard_poll(void)
{
	static uint32_t seen;
	aprs_view_t v;
	aprs_get_view(&v);
	if (v.heard_serial == seen)
		return;
	seen = v.heard_serial;
	if (v.last_heard_type == APRS_T_MESSAGE || !v.last_heard_call[0] || ui_svc_aprs_muted(v.last_heard_call))
		return;
	ui_event_t ev;
	memset(&ev, 0, sizeof ev);
	ev.kind = UI_EV_APRS_HEARD;
	strncpy(ev.name, v.last_heard_call, sizeof ev.name - 1);
	ui_notify(&ev);
}

void ui_svc_aprs_msg_poll(void)
{
	static uint32_t seen;
	heard_poll();
	aprs_view_t v;
	aprs_get_view(&v);
	if (v.msg_serial == seen)
		return;
	seen = v.msg_serial;
	aprs_msg_t m;
	if (!aprs_msg_peek(0, &m))
		return;
	ui_event_t ev;
	memset(&ev, 0, sizeof ev);
	ev.kind = UI_EV_APRS_MESSAGE;
	strncpy(ev.name, m.from, sizeof ev.name - 1);
	strncpy(ev.text, m.text, sizeof ev.text - 1);
	ui_notify(&ev);
}
#else
void ui_svc_aprs_msg_poll(void) { }
bool ui_svc_aprs_muted(const char *call) { (void)call; return false; }
bool ui_svc_aprs_mute_set(const char *call, bool mute) { (void)call; (void)mute; return false; }
#endif

#if CONFIG_APRS_RX
uint8_t ui_svc_aprs_station_count(void)
{
	return aprs_station_count();
}

bool ui_svc_aprs_station(uint8_t i, aprs_station_t *out)
{
	return aprs_station(i, out);
}

bool ui_svc_aprs_station_find(const char *call, aprs_station_t *out)
{
	return aprs_station_find(call, out);
}

bool ui_svc_aprs_range(const aprs_station_t *s, uint32_t *m, uint16_t *deg)
{
	int32_t lat, lon;
	uint32_t err_m;
	bool dmr_gps;
	if (!s->has_pos || !position_now(&lat, &lon, &err_m, &dmr_gps, hal_millis())) {
		return false;
	}
	*m = aprs_distance_m(lat, lon, s->lat, s->lon);
	*deg = aprs_bearing_deg(lat, lon, s->lat, s->lon);
	return true;
}
#endif
#endif
