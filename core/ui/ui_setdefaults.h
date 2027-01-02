// SPDX-License-Identifier: MIT
// Copyright (c) 2027 The RadioVibe Authors
// Each Settings row's factory value (ui_setdefaults.c, written by tools/settings_keys.py --fix): the menus mark a row
// showing it "(Default)". A row not listed has no known one and is never marked
#ifndef UI_SETDEFAULTS_H
#define UI_SETDEFAULTS_H

#include <stdbool.h>
#include <stdint.h>
#include "ui_svc.h"

typedef struct {
	uint8_t id;		// ui_setting_t
	int32_t value;		// the row's stored value on a factory-fresh radio
} ui_setdefault_t;

extern const ui_setdefault_t ui_setdefaults[];
extern const uint8_t ui_setdefaults_n;

// Setting id's factory value into *value; false when none is known (the default power is the board's)
bool ui_setdefault(uint8_t id, int32_t *value);

#endif
