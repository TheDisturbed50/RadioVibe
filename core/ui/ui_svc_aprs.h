// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The UI's way into the APRS engine (core/aprs/aprs.h): ui_svc_aprs.c with CONFIG_APRS, weak stand-ins in ui_aprs.c
// otherwise (and in the UI simulator).
#ifndef UI_SVC_APRS_H
#define UI_SVC_APRS_H

#include <stdint.h>
#include <stdbool.h>
#include "aprs/aprs.h"
#include "aprs/aprs_fmt.h"

// False when APRS isn't in this build
bool ui_svc_aprs_view(aprs_view_t *v);
void ui_svc_aprs_cfg(aprs_cfg_t *c);
void ui_svc_aprs_set_cfg(const aprs_cfg_t *c);
bool ui_svc_aprs_send_now(void);
bool ui_svc_aprs_send_message(const char *to, const char *text, uint8_t flags);
uint8_t ui_svc_aprs_msg_count(void);
bool ui_svc_aprs_msg(uint8_t i, aprs_msg_t *out, bool read);
bool ui_svc_aprs_msg_delete(uint8_t i);
// Our messages and their delivery (aprs_sent_t), group traffic (aprs_group_t), a conversation read or deleted
uint8_t ui_svc_aprs_sent_count(void);
bool ui_svc_aprs_sent(uint8_t i, aprs_sent_t *out);
uint8_t ui_svc_aprs_group_count(void);
bool ui_svc_aprs_group(uint8_t i, aprs_group_t *out, bool read);
bool ui_svc_aprs_group_delete(uint8_t i);
void ui_svc_aprs_conv_read(const char *peer);
uint8_t ui_svc_aprs_conv_delete(const char *peer);
uint8_t ui_svc_aprs_station_count(void);
bool ui_svc_aprs_station(uint8_t i, aprs_station_t *out);
bool ui_svc_aprs_station_find(const char *call, aprs_station_t *out);
// How far and which way a heard station is from our position (position_now, as the beacons and DMR GPS Info use
// it): false when the station or we have no position
bool ui_svc_aprs_range(const aprs_station_t *s, uint32_t *m, uint16_t *deg);

// A packet of the log (aprs_log_t), decoded for its page: what it is, where it is, how far and which way from us, its
// text, its path and the packet as heard
typedef struct {
	uint32_t serial, ms;
	bool direct, to_me, has_pos, range_ok, ack, rej, killed;
	uint8_t type;			// aprs_type_t
	char call[AX25_CALL_LEN + 4];
	char name[10];			// an object's or item's
	char addressee[10];		// a message's
	char msgno[6];
	int32_t lat, lon, alt_m;	// 1e-7 degree; meters (APRS_ALT_NONE: unknown)
	uint16_t course, speed_kn;	// APRS_COURSE_NONE / APRS_SPEED_NONE: unknown
	char sym_table, sym_code;
	uint32_t range_m;
	uint16_t bearing;
	char text[100];			// comment, status or message
	char path[64];			// "WIDE1-1,WIDE2-1*"; "" heard direct with no path
	char raw[APRS_LOG_RAW];
} ui_aprs_packet_t;
uint8_t ui_svc_aprs_log_count(void);
// serial 0: the i-th newest; else the packet with that serial (i ignored). False: no such packet
bool ui_svc_aprs_log(uint8_t i, uint32_t serial, ui_aprs_packet_t *out);

#endif
