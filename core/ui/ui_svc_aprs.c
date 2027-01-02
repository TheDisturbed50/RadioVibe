// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The UI's APRS services over core/aprs (ui_svc_aprs.h)
#include "aprs/aprs_igate.h"	// the digipeater modes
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
	} else if (c->tx_on != old.tx_on || c->power != old.power || c->interval_s != old.interval_s ||
		   c->smart != old.smart || c->kiss != old.kiss || c->mute != old.mute || c->digi != old.digi) {
		ui_svc_setting_follow();	// the codeplug's keys of Tools > APRS's rows, where it has them
	}
}

// Tools > APRS's rows as settings (UI_SET_APRS_*): the codeplug's keys for them (ui_setkeys.c) and the editor
int32_t ui_svc_aprs_setting_get(uint8_t id)
{
	aprs_cfg_t c;
	aprs_get_cfg(&c);
	switch (id) {
	case UI_SET_APRS_BEACONS: return c.tx_on;
	case UI_SET_APRS_POWER: return c.power;
	case UI_SET_APRS_INTERVAL: return c.interval_s;
	case UI_SET_APRS_SMART: return c.smart;
	case UI_SET_APRS_KISS: return c.kiss;
	case UI_SET_APRS_MUTE: return c.mute;
	case UI_SET_APRS_DIGI: return c.digi;
	default: return INT32_MIN;
	}
}

bool ui_svc_aprs_setting_set(uint8_t id, int32_t value)
{
	aprs_cfg_t c;
	aprs_get_cfg(&c);
	switch (id) {
	case UI_SET_APRS_BEACONS: c.tx_on = value != 0; break;
	case UI_SET_APRS_POWER:
		if (value < 0 || value > board.power_count)
			return false;
		c.power = (uint8_t)value;
		break;
	case UI_SET_APRS_INTERVAL:
		if (value < 0 || value > 3600)
			return false;
		c.interval_s = (uint16_t)value;
		break;
	case UI_SET_APRS_SMART: c.smart = value != 0; break;
	case UI_SET_APRS_KISS: c.kiss = value != 0; break;
	case UI_SET_APRS_MUTE: c.mute = value != 0; break;
	case UI_SET_APRS_DIGI:
		if (value < APRS_DIGI_OFF || value > APRS_DIGI_WIDE)
			return false;
		c.digi = (uint8_t)value;
		break;
	default: return false;
	}
	(void)aprs_set_cfg_only(&c, hal_millis());	// in use at once, and saved; none of the identity's fields changed
	return true;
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
uint8_t ui_svc_aprs_group_count(void) { return aprs_group_count(); }
bool ui_svc_aprs_group(uint8_t i, aprs_group_t *out, bool read) { return aprs_group(i, out, read); }
bool ui_svc_aprs_group_delete(uint8_t i) { return aprs_group_delete(i); }
void ui_svc_aprs_conv_read(const char *peer) { aprs_conv_read(peer); }
uint8_t ui_svc_aprs_conv_delete(const char *peer) { return aprs_conv_delete(peer); }
#endif
uint8_t ui_svc_aprs_sent_count(void) { return aprs_sent_count(); }
bool ui_svc_aprs_sent(uint8_t i, aprs_sent_t *out) { return aprs_sent(i, out); }

_Static_assert(UI_APRS_CONTACTS == CODEPLUG_APRS_CONTACTS && sizeof(((ui_aprs_contact_t *)0)->call) ==
	       CODEPLUG_APRS_CONTACT_CALL + 1u && sizeof(((ui_aprs_contact_t *)0)->name) == CODEPLUG_APRS_CONTACT_NAME + 1u,
	       "the UI's APRS contacts are the codeplug record's");

// The APRS contacts, read again when the codeplug's settings area changes: an entry without a callsign is skipped, a
// byte outside printable ASCII ends a field
uint8_t ui_svc_aprs_contacts(const ui_aprs_contact_t **list)
{
	static ui_aprs_contact_t c[CODEPLUG_APRS_CONTACTS];
	static uint8_t n, serial = 0xFFu;
	*list = c;
	if (codeplug_kv_serial() == serial)
		return n;
	serial = codeplug_kv_serial();
	n = 0;
	enum { ONE = CODEPLUG_APRS_CONTACT_CALL + CODEPLUG_APRS_CONTACT_NAME };
	static uint8_t raw[CODEPLUG_APRS_CONTACTS * ONE];	// static: the UI task's stack has no room for it
	memset(raw, 0, sizeof raw);
	int len = codeplug_kv_get(CODEPLUG_KEY_APRS_CONTACTS, raw, sizeof raw);
	for (uint8_t i = 0; len > 0 && i < CODEPLUG_APRS_CONTACTS && (i + 1) * ONE <= len; i++) {
		const uint8_t *r = raw + i * ONE;
		memset(&c[n], 0, sizeof c[n]);
		for (uint8_t k = 0; k < CODEPLUG_APRS_CONTACT_CALL && r[k] > 0x20u && r[k] <= 0x7Eu; k++)
			c[n].call[k] = (char)r[k];
		for (uint8_t k = 0; k < CODEPLUG_APRS_CONTACT_NAME && r[CODEPLUG_APRS_CONTACT_CALL + k] >= 0x20u &&
		     r[CODEPLUG_APRS_CONTACT_CALL + k] <= 0x7Eu; k++)
			c[n].name[k] = (char)r[CODEPLUG_APRS_CONTACT_CALL + k];
		if (c[n].call[0])
			n++;
	}
	return n;
}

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
	// The packet log's newest packet: a message for us has its own alert; the others, a muted station's aside, go
	// to Monitor Mode (its tick or its packet page, ui_app.c) with the log's serial
	static uint32_t seen;
	static aprs_log_t e;	// the UI task's stack is small
	aprs_view_t v;
	aprs_get_view(&v);
	if (v.log_serial == seen)
		return;
	seen = v.log_serial;
	if (!aprs_log_get(0, &e) || e.to_me)
		return;
	char call[AX25_CALL_LEN + 4];
	size_t k = strcspn(e.raw, ">");
	k = k < sizeof call - 1u ? k : sizeof call - 1u;
	memcpy(call, e.raw, k);
	call[k] = '\0';
	if (!call[0] || ui_svc_aprs_muted(call))
		return;
	ui_event_t ev;
	memset(&ev, 0, sizeof ev);
	ev.kind = UI_EV_APRS_HEARD;
	ev.id = e.serial;
	strncpy(ev.name, call, sizeof ev.name - 1);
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

uint8_t ui_svc_aprs_log_count(void)
{
	return aprs_log_count();
}

// The frame, its parse and the log entry are static: the UI task's stack is small, and only the UI calls this
bool ui_svc_aprs_log(uint8_t i, uint32_t serial, ui_aprs_packet_t *out)
{
	static aprs_log_t e;
	static ax25_frame_t f;
	static aprs_parsed_t p;
	if (!(serial != 0 ? aprs_log_find(serial, &e) : aprs_log_get(i, &e)))
		return false;
	memset(out, 0, sizeof *out);
	out->serial = e.serial;
	out->ms = e.ms;
	out->direct = e.direct;
	out->to_me = e.to_me;
	memcpy(out->raw, e.raw, sizeof out->raw);
	out->course = APRS_COURSE_NONE;
	out->speed_kn = APRS_SPEED_NONE;
	out->alt_m = APRS_ALT_NONE;
	size_t n = strlen(e.raw);
	const char *gt = memchr(e.raw, '>', n), *colon = memchr(e.raw, ':', n);
	if (gt != NULL) {
		size_t k = (size_t)(gt - e.raw) < sizeof out->call - 1u ? (size_t)(gt - e.raw) : sizeof out->call - 1u;
		memcpy(out->call, e.raw, k);
	}
	if (gt != NULL && colon != NULL && colon > gt) {
		const char *comma = memchr(gt, ',', (size_t)(colon - gt));
		if (comma != NULL) {
			size_t k = (size_t)(colon - comma - 1);
			k = k < sizeof out->path - 1u ? k : sizeof out->path - 1u;
			memcpy(out->path, comma + 1, k);
		}
	}
	out->type = APRS_T_UNKNOWN;
	if (!ax25_from_tnc2(e.raw, n, &f) || !aprs_parse(&f.dst, f.info, f.info_len, &p))
		return true;	// the call, the path and the raw text are still worth a look
	out->type = p.type;
	out->killed = p.killed;
	memcpy(out->name, p.name, sizeof out->name - 1u);
	memcpy(out->addressee, p.addressee, sizeof out->addressee - 1u);
	memcpy(out->msgno, p.msgno, sizeof out->msgno - 1u);
	out->ack = p.ack;
	out->rej = p.rej;
	if (p.text != NULL) {
		size_t k = p.text_len < sizeof out->text - 1u ? p.text_len : sizeof out->text - 1u;
		memcpy(out->text, p.text, k);
	}
	if (p.has_pos) {
		out->has_pos = true;
		out->lat = p.pos.lat;
		out->lon = p.pos.lon;
		out->alt_m = p.pos.alt_m;
		out->course = p.pos.course;
		out->speed_kn = p.pos.speed_kn;
		out->sym_table = p.pos.sym_table;
		out->sym_code = p.pos.sym_code;
		int32_t lat, lon;
		uint32_t err_m;
		bool dmr_gps;
		if (position_now(&lat, &lon, &err_m, &dmr_gps, hal_millis())) {
			out->range_ok = true;
			out->range_m = aprs_distance_m(lat, lon, p.pos.lat, p.pos.lon);
			out->bearing = aprs_bearing_deg(lat, lon, p.pos.lat, p.pos.lon);
		}
	}
	return true;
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
