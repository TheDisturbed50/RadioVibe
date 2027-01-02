// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The battery log (CONFIG_BATT_LOG, docs/spec/battery-log.md): a sample every BATTLOG_INTERVAL_S of the battery and of
// how the time since the last one was spent, kept in the board's flash (hal_flash_map_t battlog_*: two erase units,
// written a record at a time, the older unit erased when the newer one fills), so a drain test that ends with the
// radio switched off, or flat, can be read afterwards.
#ifndef RADIO_BATTLOG_H
#define RADIO_BATTLOG_H

#include <stdint.h>
#include <stdbool.h>

#define BATTLOG_INTERVAL_S	(15u * 60u)
#define BATTLOG_FIRST_S		60u	// the first sample after power-on: the voltage settled after the start

// One sample, 12 bytes as stored (little-endian). A record whose mv and up_min are both 0xFFFF is free (erased)
#define BATTLOG_F_CHARGING	0x01u	// on the charger, charging
#define BATTLOG_F_FULL		0x02u	// on the charger, charged
#define BATTLOG_F_BOOT		0x04u	// the first sample since this power-on
#define BATTLOG_F_OFF		0x08u	// the last one, at power-off
#define BATTLOG_F_BT		0x10u	// Bluetooth on
#define BATTLOG_F_GPS		0x20u	// GPS on
#define BATTLOG_F_SAVER		0x40u	// battery saver on (any level)
typedef struct {
	uint16_t mv;		// battery voltage
	uint8_t pct;		// battery percent, 0xFF unknown
	uint8_t flags;		// BATTLOG_F_*
	uint16_t tx_s;		// seconds transmitting since the sample before (this power-on's start for the first)
	uint16_t rx_s;		// seconds with the squelch open
	uint16_t lit_s;		// seconds with the backlight on (dim counts)
	uint16_t up_min;	// minutes since this power-on
} battlog_rec_t;
#define BATTLOG_REC_SIZE	12u

// What the radio is doing now (the housekeeping task, once a second)
typedef struct {
	uint16_t mv;
	uint8_t pct;
	bool charging, full;
	bool tx, rx, lit;
	bool bt, gps, saver;
} battlog_now_t;

// At start, after storage_init: find the newest record
void battlog_init(void);
// Once a second with the time since power-on: count the second; a sample at BATTLOG_FIRST_S, then every
// BATTLOG_INTERVAL_S
void battlog_second(const battlog_now_t *n, uint32_t up_s);
// At power-off: a last sample (BATTLOG_F_OFF) with the counts since the one before
void battlog_power_off(const battlog_now_t *n, uint32_t up_s);
// The samples, oldest first
uint16_t battlog_count(void);
bool battlog_get(uint16_t i, battlog_rec_t *out);
// Erase both units (the log starts over)
bool battlog_clear(void);

// The drain rate over the newest run off the charger (records r[0..n-1], oldest first): tenths of a percent an hour
// (positive: draining), over at most a day of it, and the minutes it covered. A stretch the radio was off (a sample
// with BATTLOG_F_BOOT) is left out, since the log can't tell how long that was. False with under 30 minutes of it
static inline bool battlog_rate(const battlog_rec_t *r, unsigned n, int32_t *tenths_per_h, uint32_t *minutes)
{
	uint32_t dt = 0;
	int32_t dp = 0;
	for (unsigned i = n; i-- > 1u;) {
		const battlog_rec_t *a = &r[i - 1u], *b = &r[i];
		if ((a->flags | b->flags) & (BATTLOG_F_CHARGING | BATTLOG_F_FULL))
			break;
		if ((b->flags & BATTLOG_F_BOOT) || b->up_min < a->up_min || a->pct > 100u || b->pct > 100u)
			continue;
		dt += (uint32_t)(b->up_min - a->up_min);
		dp += (int32_t)a->pct - (int32_t)b->pct;
		if (dt >= 24u * 60u)
			break;
	}
	*minutes = dt;
	if (dt < 30u)
		return false;
	*tenths_per_h = dp * 600 / (int32_t)dt;
	return true;
}

// The record's bytes as stored, and back (shared with the host tests)
void battlog_pack(const battlog_rec_t *r, uint8_t out[BATTLOG_REC_SIZE]);
void battlog_unpack(const uint8_t in[BATTLOG_REC_SIZE], battlog_rec_t *r);

#endif
