// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The radio's Settings rows, described for the codeplug editor (ui_menus.c; listed by DL_CMD_SETTINGS,
// core/debuglink/debuglink_settings.c): every row this radio shows, counted across the groups in menu order
#ifndef UI_SETROWS_H
#define UI_SETROWS_H

#include <stdbool.h>
#include <stdint.h>

enum { UI_SET_ROW_TOGGLE, UI_SET_ROW_LIST, UI_SET_ROW_NUMBER, UI_SET_ROW_ACTION };

typedef struct {
	const char *group;	// the group's English name
	const char *name;	// the row's English name (may hold TEXT_ALT alternatives)
	const char *unit;	// a number's unit, or NULL
	int32_t min, max;	// a number's range (a toggle 0-1)
	int16_t step;
	uint8_t type;		// UI_SET_ROW_*
	uint8_t id;		// ui_setting_t (an action's SA_*)
	uint8_t choices;	// a list's values (ui_set_row_choice)
} ui_set_row_t;

// Row i, false past the last
bool ui_set_row(uint16_t i, ui_set_row_t *r);
// A list row's k-th value and its English name, NULL past the last
const char *ui_set_row_choice(uint16_t i, uint8_t k, int16_t *value);

#endif
