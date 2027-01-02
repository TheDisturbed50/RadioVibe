// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 diagnostics page: the bring-up readings
#include <stdio.h>
#include "ha2.h"
#include "radio/radio.h"
#include "config.h"
#if CONFIG_GPS
#include "mcu_io.h"
#include "gps_uart/gps_uart.h"
#endif


void ha2_diag_reset(void)
{
}

bool ha2_diag_line(uint8_t i, char *buf, uint8_t len)
{
	switch (i) {
	case 0:
		snprintf(buf, len, "BK4819 id %04X", ha2_rf_chip_id());
		return true;
	case 1:
		snprintf(buf, len, "Charger %s%s, knob %s", ha2_charger_in() ? "in" : "out", ha2_charging() ? ", charging" : "",
			 ha2_knob_on() ? "on" : "off");
		return true;
	case 2:
		snprintf(buf, len, "Speaker mic %s", ha2_mic_plugged() ? "in" : "out");
		return true;
	case 3:
		snprintf(buf, len, "Storage %s", ha2_flash_formatted() ? "ready" : "not set up");
		return true;
	case 4:
	case 5: {
		// The stock EEPROM, read once (it never changes under RadioVibe)
		static int8_t stock = -1, cal = -1;
		static uint16_t stock_ch;
		if (stock < 0) {
			stock = ha2_stock_present(&stock_ch) ? 1 : 0;
			cal = ha2_stock_cal_present() ? 1 : 0;
		}
		if (i == 4) {
			if (stock != 0) {
				snprintf(buf, len, "Stock codeplug %u ch", (unsigned)stock_ch);
			} else {
				snprintf(buf, len, "Stock EEPROM %s", ha2_eeprom_device() == 0xFFu ? "no answer" : "not stock");
			}
		} else {
			snprintf(buf, len, "Factory cal %s", cal != 0 ? "found" : "not found");
		}
		return true;
	}
	case 6:
	case 7: {
		// The PA drive each level gets (percent of full), from the factory calibration, at a 2 m and a 70 cm frequency
		uint32_t hz = i == 6 ? 146520000u : 446000000u;
		if (!ha2_powercal_ok()) {
			snprintf(buf, len, i == 6 ? "Power cal none: all L" : "(drive 32%% every level)");
			return true;
		}
		snprintf(buf, len, "%s L%u M%u H%u%%", i == 6 ? "146.52" : "446.00", (unsigned)ha2_powercal_duty(hz, 0),
			 (unsigned)ha2_powercal_duty(hz, 1), (unsigned)ha2_powercal_duty(hz, 2));
		return true;
	}
#if CONFIG_GPS
	case 8: {
		// The GNSS receiver: heard at start or not, powered now, and its sentences (good / bad)
		uint32_t good, bad, bytes;
		mcu_gps_counts(&good, &bad, &bytes);
		snprintf(buf, len, "GPS %s %s %lu/%lu", mcu_gps_present() ? "found" : "none",
			 mcu_gps_running() ? "on" : "off", (unsigned long)good, (unsigned long)bad);
		return true;
	}
#endif
#if CONFIG_APRS_AFSK
	case 9:
		// The APRS receive capture (radio_ha2.c): where it is for tools/ha2_aprs_capture.py, and its state
		snprintf(buf, len, "APRS cap %08lX %s", (unsigned long)(uintptr_t)&ha2_afsk_cap,
			 ha2_afsk_cap.state == 1 ? "sig" : ha2_afsk_cap.state == 2 ? "good" : "rec");
		return true;
#endif
#if CONFIG_P25_MONITOR
	case 10:
		// The P25 monitor's capture (radio_ha2.c): where it is for ha2_update.py --p25-capture, and its state
		snprintf(buf, len, "P25 cap %08lX %lu", (unsigned long)(uintptr_t)&ha2_p25cap,
			 (unsigned long)ha2_p25cap.state);
		return true;
	case 11: {
		// Its receiver now: blocks good/bad, voice frames all/bad, syncs, the decisions' error and level (x 100),
		// the share of the time receiving took, overruns
		p25_mon_view_t v;
		if (!radio_get_p25_monitor(&v)) {
			return false;
		}
		snprintf(buf, len, "P25 B%lu/%lu V%lu/%lu S%lu L%u E%u G%u N%u C%u D%lu %s%u T%u V%u", (unsigned long)v.blocks,
			 (unsigned long)v.blocks_bad, (unsigned long)v.voice, (unsigned long)v.voice_bad,
			 (unsigned long)v.syncs, v.level + 1u, v.err_q8 * 100u / 256u, v.gain_q8 * 100u / 256u, v.noise, v.load,
			 (unsigned long)v.lost, v.host ? "host" : v.after ? "after" : "live", v.stored_s, v.tone, v.loud);
		return true;
	}
#endif
	default:
		return false;
	}
}
