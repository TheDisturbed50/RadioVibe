// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The radio's Settings rows for the codeplug editor (DL_CMD_SETTINGS): from row u16 LE, one line a row that the
// codeplug can hold (a key, ui_setkeys.h), as many as fit, then more=<the next row> while rows are left:
//   row=<i>|<key hex>|<id>|<type>|<min>|<max>|<step>|<value>|<group>|<name>|<unit>|<value>:<name>~...
// type toggle, list or number; names in English, '|', '~' and control characters replaced. Rows the codeplug can't
// hold (actions, a key's assignment, the radio's own) aren't listed, so the editor shows what it can write
#include <string.h>
#include "debuglink/debuglink.h"
#include "debuglink/debuglink_proto.h"
#include "debuglink/dl_fmt.h"
#include "ui/font.h"
#include "ui/ui_setkeys.h"
#include "ui/ui_setrows.h"
#include "ui/ui_svc.h"

static char line[400];	// the host task's only: one row's line

// s's first alternative (font.h TEXT_ALT), cleaned of the separators, after line[at]
static size_t put(size_t at, const char *s)
{
	if (s == NULL)
		return at;
	const char *alt = strchr(s, TEXT_ALT_OPEN[0]);
	bool in_alt = false;
	for (const char *p = s; *p != '\0' && at + 1 < sizeof line; p++) {
		char c = *p;
		if (c == TEXT_ALT_OPEN[0]) {
			in_alt = true;
			continue;
		}
		if (alt != NULL && in_alt && c == TEXT_ALT_NEXT[0]) {
			while (*p != '\0' && *p != TEXT_ALT_CLOSE[0])	// the shorter alternatives: dropped
				p++;
			if (*p == '\0')
				break;
			in_alt = false;
			continue;
		}
		if (c == TEXT_ALT_CLOSE[0]) {
			in_alt = false;
			continue;
		}
		line[at++] = (c == '|' || c == '~' || (unsigned char)c < 0x20) ? '/' : c;
	}
	return at;
}

static size_t put_fmt(size_t at, const char *fmt, int32_t v)
{
	if (at + 1 < sizeof line)
		at += dl_fmt(line + at, sizeof line - at, fmt, (long)v);
	return at < sizeof line ? at : sizeof line - 1;
}

size_t debuglink_cmd_settings(const uint8_t *req, uint16_t len, uint8_t *out, size_t cap)
{
	if (len != 2) {
		out[0] = DL_ST_BAD_ARG;
		return 1;
	}
	static const char *const types[] = { "toggle", "list", "number" };
	uint16_t i = (uint16_t)(req[0] | req[1] << 8);
	dl_text_t t;
	out[0] = DL_ST_OK;
	dl_text_init(&t, (char *)out + 1, cap - 1);
	ui_set_row_t r;
	for (; ui_set_row(i, &r); i++) {
		uint16_t key = r.type == UI_SET_ROW_ACTION ? 0 : ui_setkey_of(r.id);
		if (key == 0)
			continue;
		size_t at = (size_t)dl_fmt(line, sizeof line, "row=%u|0x%04X|%u|%s", i, key, r.id, types[r.type]);
		at = put_fmt(at, "|%ld", r.min);
		at = put_fmt(at, "|%ld", r.max);
		at = put_fmt(at, "|%ld", r.step);
		at = put_fmt(at, "|%ld", ui_svc_setting_get(r.id));
		line[at++] = '|';
		at = put(at, r.group);
		line[at++] = '|';
		at = put(at, r.name);
		line[at++] = '|';
		at = put(at, r.unit);
		line[at++] = '|';
		for (uint8_t k = 0; k < r.choices && at + 24 < sizeof line; k++) {
			int16_t v;
			const char *nm = ui_set_row_choice(i, k, &v);
			if (nm == NULL)
				break;
			at = put_fmt(at, k ? "~%ld:" : "%ld:", v);
			at = put(at, nm);
		}
		line[at] = '\0';
		if (t.len + at + 1 + 12 > t.cap)	// no room for it and the more= line: the next page starts here
			break;
		dl_text(&t, "%s\n", line);
	}
	if (ui_set_row(i, &r))
		dl_text(&t, "more=%u\n", (unsigned)i);
	return 1 + t.len;
}
