// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// A weather station's report (APRS 1.0.1 chapter 12), read from the text after its position or, for a report without
// a position, from its "_MMDDHHMM" on: wind direction and speed (DDD/SSS after a position, cDDD sSSS without one),
// then the letters g gust, t temperature, r rain in the last hour, p in the last 24 hours, P since midnight, h
// humidity, b pressure, L / l luminosity, s snow, # raw rain counts. A field of dots or spaces has no value. Reading
// stops at the first letter that isn't one of these (the station's own text, its software's mark). Pure, for the host
// tests
#ifndef APRS_WX_H
#define APRS_WX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define APRS_WX_NONE	INT16_MIN

typedef struct {
	int16_t wind_dir;	// degrees
	int16_t wind_mph, gust_mph;
	int16_t temp_f;
	int16_t rain_1h, rain_24h, rain_midnight;	// hundredths of an inch
	int16_t humidity;	// percent (00 in the report is 100)
	int32_t pressure10;	// tenths of a hPa (b10132: 1013.2 hPa), 0 none
	int16_t lum;		// W/m2
	uint8_t fields;		// how many fields had a value
} aprs_wx_t;

// n characters at s as a number (a leading '-' allowed), false for dots, spaces or anything else
static inline bool aprs_wx_num(const char *s, size_t n, int32_t *out)
{
	int32_t v = 0;
	bool neg = false, any = false;
	for (size_t i = 0; i < n; i++) {
		char c = s[i];
		if (i == 0 && c == '-') {
			neg = true;
		} else if (c >= '0' && c <= '9') {
			v = v * 10 + (c - '0');
			any = true;
		} else {
			return false;
		}
	}
	if (!any) {
		return false;
	}
	*out = neg ? -v : v;
	return true;
}

static inline void aprs_wx_set(aprs_wx_t *w, int16_t *field, const char *s, size_t n)
{
	int32_t v;
	if (aprs_wx_num(s, n, &v)) {
		*field = (int16_t)v;
		w->fields++;
	}
}

// The fields from s on (len characters). positionless: s is the report's info field from its '_'. True when any field
// had a value
static inline bool aprs_wx_parse(const char *s, size_t len, bool positionless, aprs_wx_t *w)
{
	*w = (aprs_wx_t){ .wind_dir = APRS_WX_NONE, .wind_mph = APRS_WX_NONE, .gust_mph = APRS_WX_NONE,
			  .temp_f = APRS_WX_NONE, .rain_1h = APRS_WX_NONE, .rain_24h = APRS_WX_NONE,
			  .rain_midnight = APRS_WX_NONE, .humidity = APRS_WX_NONE, .pressure10 = 0, .lum = APRS_WX_NONE,
			  .fields = 0 };
	size_t i = 0;
	if (positionless) {
		if (len < 9 || s[0] != '_') {
			return false;
		}
		i = 9;	// _MMDDHHMM
	} else if (len >= 7 && s[3] == '/') {	// DDD/SSS: the wind, where a position's course and speed would be
		aprs_wx_set(w, &w->wind_dir, s, 3);
		aprs_wx_set(w, &w->wind_mph, s + 4, 3);
		i = 7;
	}
	while (i < len) {
		char c = s[i];
		size_t n;
		int16_t *field = NULL;
		switch (c) {
		case 'c': n = 3; field = &w->wind_dir; break;
		case 's': n = 3; field = positionless && w->wind_mph == APRS_WX_NONE && i < 14 ? &w->wind_mph : NULL; break;
		case 'g': n = 3; field = &w->gust_mph; break;
		case 't': n = 3; field = &w->temp_f; break;
		case 'r': n = 3; field = &w->rain_1h; break;
		case 'p': n = 3; field = &w->rain_24h; break;
		case 'P': n = 3; field = &w->rain_midnight; break;
		case 'h': n = 2; field = &w->humidity; break;
		case 'b': n = 5; break;
		case 'L': n = 3; field = &w->lum; break;
		case 'l': n = 4; field = &w->lum; break;
		case '#': n = 3; break;
		default: n = 0; break;
		}
		if (n == 0 || i + 1 + n > len) {
			break;
		}
		if (c == 'b') {
			int32_t v;
			if (aprs_wx_num(s + i + 1, n, &v) && v > 0) {
				w->pressure10 = v;
				w->fields++;
			}
		} else if (c == 'l') {
			int32_t v;
			if (aprs_wx_num(s + i + 1, n, &v)) {
				w->lum = (int16_t)(v + 1000);
				w->fields++;
			}
		} else if (field != NULL) {
			aprs_wx_set(w, field, s + i + 1, n);
		}
		i += 1 + n;
	}
	if (w->humidity == 0) {
		w->humidity = 100;
	}
	return w->fields != 0;
}

#endif
