// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 diagnostics page: the bring-up readings
#include <stdio.h>
#include "ha2.h"
#include "config.h"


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
		snprintf(buf, len, "Charger %s%s", ha2_charger_in() ? "in" : "out", ha2_charging() ? ", charging" : "");
		return true;
	case 2:
		snprintf(buf, len, "Speaker mic %s", ha2_mic_plugged() ? "in" : "out");
		return true;
	case 3:
		snprintf(buf, len, "Storage %s", ha2_flash_formatted() ? "ready" : "not set up");
		return true;
	default:
		return false;
	}
}
