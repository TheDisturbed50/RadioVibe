// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The codeplug keys of the radio's Settings rows that have none of their own (ui_setkeys.c, tools/settings_keys.py):
// each holds the row's value as a 32-bit little endian int. A key present is the setting, read at start and whenever
// the codeplug's settings area changes; a change on the radio writes it only when the codeplug has it (as the other
// keyed settings, ui_svc_storage.c). The codeplug editor finds the rows from the radio (DL_CMD_SETTINGS)
#ifndef UI_SETKEYS_H
#define UI_SETKEYS_H

#include <stdint.h>
#include "ui_svc.h"

typedef struct {
	uint8_t id;		// ui_setting_t
	uint16_t key;		// codeplug key, 0x0040-0x00FF
} ui_setkey_t;

extern const ui_setkey_t ui_setkeys[];
extern const uint8_t ui_setkeys_n;

// The key of setting id: its own (ui_svc_storage.c) or its row's (ui_setkeys), 0 for none
uint16_t ui_setkey_of(uint8_t id);

#endif
