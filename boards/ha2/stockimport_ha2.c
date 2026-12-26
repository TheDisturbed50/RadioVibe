// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2: the stock codeplug from the EEPROM (read only, eeprom_ha2.c) into RadioVibe's own codeplug.
//
// The EEPROM holds the factory CPS's image 0x40 bytes in (docs/spec/ha2-stock-cps.md 3): the channel block (count,
// 1024 channel numbers, 1024 records of 40 bytes) at 0xA56, the zones (count, 16 slot numbers, 16 zones of 144 bytes)
// at 0x134, the radio aliases at 0x14078, the model name at 0x4E and the factory calibration ("ABCD", 640 bytes) at
// 0x1FD7A. Stock channel n (0-based) becomes RadioVibe channel n + 1, as tools/ha2_import.py does from a CPS export.
//
// Started by holding the alert key at power-on (board.c ha2_boot_busy). The import replaces RadioVibe's channels and
// zones and sets the radio name from the first alias; nothing is written to the EEPROM.
#include <string.h>
#include "ha2.h"
#include "codeplug/codeplug.h"
#include "FreeRTOS.h"
#include "task.h"

#define EE_OFFSET	0x40u		// the CPS image's offset 0 in the EEPROM
#define EE_INFO		(EE_OFFSET + 0x0000Eu)
#define EE_ZONES	(EE_OFFSET + 0x000F4u)
#define EE_CHANNELS	(EE_OFFSET + 0x00A16u)
#define EE_ALIASES	(EE_OFFSET + 0x14038u)
#define EE_CAL		(EE_OFFSET + 130362u)
#define CH_REC		40u
#define ZONE_REC	144u
#define STOCK_CHANNELS	1024u
#define STOCK_ZONES	16u
#define STOCK_ZONE_MEMBERS 64u

static uint16_t le16(const uint8_t *p)
{
	return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void copy_name(char *out, const uint8_t *in, unsigned n)
{
	unsigned k = 0;
	for (unsigned i = 0; i < n && in[i] != 0 && in[i] != 0xFF; i++) {
		out[k++] = (in[i] >= 32 && in[i] < 127) ? (char)in[i] : '?';
	}
	while (k > 0 && out[k - 1] == ' ') {
		k--;
	}
	out[k] = '\0';
}

// A stock tone (type byte: bits 7-6 none / CTCSS / DCS / inverted DCS, bits 3-0 and the value byte a 12-bit value:
// CTCSS in tenths of a hertz, DCS the code's octal value) as RadioVibe's
static subtone_t tone(uint8_t t, uint8_t v)
{
	uint16_t value = (uint16_t)((t & 0x0Fu) << 8 | v);
	switch (t >> 6) {
	case 1: return (subtone_t){ TONE_CTCSS, value };
	case 2: return (subtone_t){ TONE_DCS, value };
	case 3: return (subtone_t){ TONE_DCS_INV, value };
	default: return (subtone_t){ TONE_NONE, 0 };
	}
}

bool ha2_stock_channel(const uint8_t *r, channel_t *out)
{
	memset(out, 0, sizeof *out);
	uint32_t rx = le32(&r[16]), tx = le32(&r[20]);
	if (rx == 0u || rx == 0xFFFFFFFFu || r[14] != 0u) {
		return false;		// empty, or not an analog channel
	}
	copy_name(out->name, r, 14);
	out->rx_hz = rx;
	out->tx_hz = (tx == 0u || tx == 0xFFFFFFFFu) ? rx : tx;
	out->mode = RADIO_MODE_FM;
	out->bw = (r[15] & 3u) == 3u ? RADIO_BW_25K : RADIO_BW_12K5;
	uint8_t level = (uint8_t)((r[15] >> 2) & 3u);	// 0 Low, 1 Middle, 2 High: the HA2's L, M, H
	out->power = level > 2u ? 2u : level;
	out->rx_tone = tone(r[24], r[25]);
	out->tx_tone = tone(r[27], r[28]);
	out->rx_only = r[29] == 3u;
	out->timeslot = 1;
	out->kind = 0;
	out->system = 0xFF;
	if (out->name[0] == '\0') {
		strcpy(out->name, "CH");
	}
	return true;
}

bool ha2_stock_present(uint16_t *channels)
{
	uint8_t model[16];
	uint8_t cnt[2];
	if (!ha2_eeprom_read(EE_INFO, model, sizeof model) || !ha2_eeprom_read(EE_CHANNELS, cnt, 2)) {
		return false;
	}
	if (memcmp(model, "Ailunce HA2", 11) != 0) {
		return false;
	}
	*channels = le16(cnt);
	return *channels <= STOCK_CHANNELS;
}

bool ha2_stock_cal_present(void)
{
	uint8_t m[4];
	return ha2_eeprom_read(EE_CAL, m, 4) && memcmp(m, "ABCD", 4) == 0;
}

// Replace RadioVibe's channels and zones with the stock ones. progress(done, total) between steps; returns the
// channels imported, -1 when the EEPROM couldn't be read
int ha2_stock_import(void (*progress)(unsigned done, unsigned total))
{
	uint16_t count;
	if (!ha2_stock_present(&count)) {
		return -1;
	}
	static uint16_t numbers[STOCK_CHANNELS];
	if (!ha2_eeprom_read(EE_CHANNELS + 2u, numbers, sizeof numbers)) {
		return -1;
	}
	unsigned total = count + CODEPLUG_CHANNELS_MAX / 64u + STOCK_ZONES;
	unsigned done = 0;
	// Zones first (a zone can't hold a channel that is gone), then RadioVibe's channels
	for (int z = (int)codeplug_zone_count() - 1; z >= 0; z--) {
		(void)codeplug_delete_zone((uint16_t)z);
	}
	for (uint16_t n = 1; n <= CODEPLUG_CHANNELS_MAX; n++) {
		if (codeplug_channel_used(n)) {
			(void)codeplug_delete_channel(n);
			vTaskDelay(1);
		}
		if ((n % 64u) == 0u && progress != NULL) {
			progress(++done, total);
		}
	}
	int imported = 0;
	for (uint16_t k = 0; k < count; k++) {
		uint8_t rec[CH_REC];
		channel_t ch;
		uint16_t num = numbers[k];
		if (num < STOCK_CHANNELS &&
		    ha2_eeprom_read(EE_CHANNELS + 2u + 2u * STOCK_CHANNELS + (uint32_t)k * CH_REC, rec, CH_REC) &&
		    ha2_stock_channel(rec, &ch) && codeplug_set_channel((uint16_t)(num + 1u), &ch)) {
			imported++;
		}
		vTaskDelay(1);		// the idle task feeds the watchdog
		if (progress != NULL) {
			progress(++done, total);
		}
	}
	uint8_t zc[2];
	if (ha2_eeprom_read(EE_ZONES, zc, 2)) {
		uint16_t zn = le16(zc) > STOCK_ZONES ? STOCK_ZONES : le16(zc);
		for (uint16_t z = 0; z < zn; z++) {
			static uint8_t zr[ZONE_REC];
			zone_t zone;
			memset(&zone, 0, sizeof zone);
			if (!ha2_eeprom_read(EE_ZONES + 2u + 2u * STOCK_ZONES + (uint32_t)z * ZONE_REC, zr, ZONE_REC)) {
				continue;
			}
			copy_name(zone.name, zr, 14);
			uint16_t members = le16(&zr[14]);
			for (uint16_t m = 0; m < members && m < STOCK_ZONE_MEMBERS && zone.count < CODEPLUG_ZONE_MAX; m++) {
				uint16_t c = (uint16_t)(le16(&zr[16 + 2u * m]) + 1u);
				if (c <= CODEPLUG_CHANNELS_MAX && codeplug_channel_used(c)) {
					zone.channels[zone.count++] = c;
				}
			}
			if (zone.count > 0u) {
				(void)codeplug_set_zone(codeplug_zone_add_index(), &zone);
			}
			vTaskDelay(1);
			if (progress != NULL) {
				progress(++done, total);
			}
		}
	}
	uint8_t alias[2 + 60 + 8];
	if (ha2_eeprom_read(EE_ALIASES, alias, sizeof alias) && le16(alias) > 0u) {
		char name[CODEPLUG_NAME_LEN + 1];
		copy_name(name, &alias[62], 8);
		if (name[0] != '\0') {
			(void)codeplug_set_radio_name(name);
		}
	}
	return imported;
}
