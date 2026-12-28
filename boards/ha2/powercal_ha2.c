// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 transmit power from the factory calibration, as the stock firmware works it out (V1.00.07, 0x08034734).
//
// The factory writes the PA drive for each power level into the stock EEPROM's calibration area (0x1FD7A, read by
// stock 0x08072714): a 64-byte block, "ABCD" and then 15 frequency points of 4 bytes, one per level (stock uses 3:
// L, M, H; the fourth is never asked for by a channel). Each byte is the drive in percent, written to DAC 1 (PA4) as
// percent x 255 / 100. The points:
//
//   VHF   136.8125  146.0625  155.3125  164.5625  173.8125 MHz   (block +4 .. +0x14)
//   1.25m 222.8125  223.3125  223.8125  224.3125  224.8125 MHz   (+0x18 .. +0x28)
//   UHF   400.8125  418.0625  435.3125  452.5625  469.8125 MHz   (+0x2C .. +0x3C)
//
// Between two points the drive is on the straight line between them, in whole percent, worked out as stock does
// (the difference scaled by the distance from the lower point, truncated). Below the first point of a band (from
// 136, 222 or 400 MHz) the first point's drive, above the last (to 174, 225 or 600 MHz) the last one's. Anywhere else,
// or with no calibration, stock falls back to fixed drives of 32 / 49 / 65 / 90 %. RadioVibe takes the calibrated
// drives as they are, but with no calibration (or one that doesn't look like one) it drives every level at the
// lowest, 32 %, rather than trust a radio-blind table.
//
// The fourth level is stock's "Ultra High" (its Power Setting menu: Low, Middle, High, Ultra High). RadioVibe scales it:
// its drive sits ULTRA_PCT of the way from High's calibrated drive to the factory Ultra drive (codeplug key
// CODEPLUG_KEY_ULTRA_PCT, default 60 %), so it can be dialled in with a meter. With no Ultra calibration that looks like
// one (above High, at most 100 %), Ultra is High.
//
// Stock also holds FRS channels 8-14 (467.5625-467.7125 MHz, its table 0x080AFCE0) to the low level whatever the
// channel asks, and so does this.
#include <string.h>
#include "ha2.h"
#include "codeplug/codeplug_kv.h"

#define EE_POWER_CAL	0x1FD7Au	// the calibration area's first block (the factory CPS's image 0x1FD3A)
#define CAL_POINTS	15u
#define CAL_LEVELS	4u
#define DUTY_FALLBACK	32u		// stock's uncalibrated low drive

static const uint32_t cal_hz[CAL_POINTS] = {
	136812500u, 146062500u, 155312500u, 164562500u, 173812500u,
	222812500u, 223312500u, 223812500u, 224312500u, 224812500u,
	400812500u, 418062500u, 435312500u, 452562500u, 469812500u,
};
// A band: its points (first, count) and the range its end points stretch to
static const struct { uint32_t lo_hz, hi_hz; uint8_t first; } bands[] = {
	{ 136000000u, 174000000u, 0u },
	{ 222000000u, 225000000u, 5u },
	{ 400000000u, 600000000u, 10u },
};
static const uint32_t frs_low_hz[] = { 467562500u, 467587500u, 467612500u, 467637500u, 467662500u, 467687500u,
				       467712500u };

#define ULTRA_PCT_DEFAULT	60u

static uint8_t cal[CAL_POINTS][CAL_LEVELS];
static bool cal_ok;
static bool cal_read;
static uint8_t ultra_pct = ULTRA_PCT_DEFAULT;

// A factory block: the header, and every L/M/H drive between 1 and 100 % with M and H no lower than L
static bool cal_sane(void)
{
	for (uint8_t p = 0; p < CAL_POINTS; p++) {
		for (uint8_t l = 0; l < 3u; l++) {
			if (cal[p][l] == 0u || cal[p][l] > 100u)
				return false;
		}
		if (cal[p][1] < cal[p][0] || cal[p][2] < cal[p][0])
			return false;
	}
	return true;
}

void ha2_powercal_load(void)
{
	uint8_t block[4u + CAL_POINTS * CAL_LEVELS];
	cal_read = true;
	cal_ok = false;
	if (!ha2_eeprom_read(EE_POWER_CAL, block, sizeof block) || memcmp(block, "ABCD", 4) != 0)
		return;
	memcpy(cal, block + 4, sizeof cal);
	cal_ok = cal_sane();
	uint8_t v[4] = { 0 };
	if (codeplug_kv_get(CODEPLUG_KEY_ULTRA_PCT, v, sizeof v) > 0)
		ultra_pct = v[0] > 100u ? 100u : v[0];
}

uint8_t ha2_powercal_ultra_pct(void)
{
	return ultra_pct;
}

bool ha2_powercal_ok(void)
{
	return cal_ok;
}

uint8_t ha2_powercal_point(uint8_t point, uint8_t level)
{
	return cal_ok && point < CAL_POINTS && level < CAL_LEVELS ? cal[point][level] : 0u;
}

// Stock 0x08034734's straight line between points a and b at hz, in whole percent
static uint8_t between(uint8_t a, uint8_t b, uint32_t hz, uint8_t level)
{
	uint8_t da = cal[a][level], db = cal[b][level];
	uint32_t span = cal_hz[b] - cal_hz[a], off = hz - cal_hz[a];
	if (da == db)
		return da;
	if (da > db)
		return (uint8_t)(da - (uint8_t)(off * (uint32_t)(da - db) / span));
	return (uint8_t)(da + (uint8_t)(off * (uint32_t)(db - da) / span));
}

static uint8_t level_duty(uint32_t hz, uint8_t level);

uint8_t ha2_powercal_duty(uint32_t hz, uint8_t level)
{
	if (level != HA2_POWER_ULTRA)
		return level_duty(hz, level);
	uint8_t hi = level_duty(hz, 2u), full = level_duty(hz, HA2_POWER_ULTRA);
	if (!cal_ok || full <= hi || full > 100u)
		return hi;		// no Ultra calibration worth the name: High
	return (uint8_t)(hi + (uint32_t)(full - hi) * ultra_pct / 100u);
}

static uint8_t level_duty(uint32_t hz, uint8_t level)
{
	if (!cal_read)
		ha2_powercal_load();
	for (uint8_t k = 0; k < sizeof frs_low_hz / sizeof frs_low_hz[0]; k++) {
		if (hz == frs_low_hz[k])
			level = 0;
	}
	if (!cal_ok || level >= CAL_LEVELS)
		return DUTY_FALLBACK;
	for (uint8_t b = 0; b < sizeof bands / sizeof bands[0]; b++) {
		uint8_t p0 = bands[b].first, pn = (uint8_t)(p0 + 4u);
		if (hz < bands[b].lo_hz || hz > bands[b].hi_hz)
			continue;
		if (hz <= cal_hz[p0])
			return cal[p0][level];
		if (hz >= cal_hz[pn])
			return cal[pn][level];
		for (uint8_t p = p0; p < pn; p++) {
			if (hz < cal_hz[p + 1u])
				return between(p, (uint8_t)(p + 1u), hz, level);
		}
	}
	return DUTY_FALLBACK;	// outside every calibrated band: no transmit there anyway (radio_ha2.c tx_allowed)
}
