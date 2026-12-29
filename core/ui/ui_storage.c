// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Settings > Advanced > Storage: how the program flash is used (the board's layout, board_t.flash_layout: bootloader,
// firmware, the free room for later firmware, the radio's data store) as one stacked bar with its sizes, then what the
// data store holds against what it can hold (channels, zones, satellites), a bar each. Read only.
#include <stdint.h>
#include "config.h"
#include "board.h"
#include "ui_nav.h"
#include "ui_svc.h"
#include "ui_screens.h"
#include "codeplug/codeplug.h"
#include "fmt.h"
#include "i18n.h"
#if CONFIG_SATELLITE_TLE
#include "satellite/store.h"
#endif

// One part of the stacked bar
typedef struct {
	tr_id_t name;
	uint32_t bytes;
	color_t c;
	bool outline;	// drawn as an outline (the free room)
} part_t;

static uint32_t kb(uint32_t bytes)
{
	return (bytes + 1023u) / 1024u;
}

// The parts of the program flash, false when the board doesn't give its layout
static bool flash_parts(part_t p[4], uint32_t *total)
{
	const board_flash_layout_t *L = board.flash_layout;
	if (L == NULL || L->flash_end <= L->base)
		return false;
	uint32_t addr = 0, len = 0;
	if (board.system != NULL && board.system->image != NULL)
		board.system->image(&addr, &len);
	uint32_t room = L->app_end - L->boot_end;
	if (len > room)
		len = room;
	p[0] = (part_t){ TRN(STORAGE_PART_FIRMWARE, "Firmware"), len, ui_col.focus, false };
	p[1] = (part_t){ TRN(STORAGE_PART_FREE, "Free"), room - len, ui_col.line, true };
	p[2] = (part_t){ TRN(STORAGE_PART_DATA, "Data"), L->flash_end - L->app_end, ui_col.warn, false };
	p[3] = (part_t){ TRN(STORAGE_PART_BOOT, "Boot"), L->boot_end - L->base, ui_col.dim, false };
	*total = L->flash_end - L->base;
	return true;
}

// The bar: boot, firmware, free, data from left to right, as they sit in the flash
static void draw_bar(int x, int y, int w, int h, const part_t p[4], uint32_t total)
{
	static const uint8_t order[4] = { 3, 0, 1, 2 };
	int at = x;
	uint32_t sum = 0;
	for (int i = 0; i < 4; i++) {
		const part_t *q = &p[order[i]];
		sum += q->bytes;
		int end = x + (int)((uint64_t)sum * (uint32_t)w / total);
		int pw = end - at;
		if (pw > 0) {
			if (q->outline)
				gfx_rect(at, y, pw, h, q->c);
			else
				gfx_fill(at, y, pw, h, q->c);
		}
		at = end;
	}
}

// A legend entry: a swatch, the part's name and its size
static int legend(const font_t *f, int x, int y, const part_t *q)
{
	int s = f->h - 2;
	if (q->outline)
		gfx_rect(x, y + 1, s, s, q->c);
	else
		gfx_fill(x, y + 1, s, s, q->c);
	char t[24];
	sbuf_t b;
	sb_init(&b, t, sizeof t);
	sb_str(&b, tr(q->name));
	sb_chr(&b, ' ');
	sb_u32(&b, kb(q->bytes), 1);
	sb_str(&b, "K");
	gfx_text(f, x + s + 2, y, t, ui_col.fg);
	return s + 2 + gfx_text_width(f, t);
}

// A count against its room, on one line: the name, a bar, "used/room" at the right
static int count_row(int y, int w, int label_w, tr_id_t name, uint32_t used, uint32_t room)
{
	const font_t *f = ui_layout.small;
	char t[16];
	sbuf_t b;
	sb_init(&b, t, sizeof t);
	sb_u32(&b, used, 1);
	sb_chr(&b, '/');
	sb_u32(&b, room, 1);
	int tw = gfx_text_width(f, t);
	gfx_text(f, 0, y, tr(name), ui_col.fg);
	gfx_text(f, w - tw, y, t, ui_col.dim);
	int bx = label_w + 3, bw = w - tw - 4 - bx, by = y + (f->h - 6) / 2;
	if (bw >= 8) {
		gfx_rect(bx, by, bw, 6, ui_col.line);
		int fw = room > 0 ? (int)((uint64_t)used * (uint32_t)(bw - 2) / room) : 0;
		if (used > 0 && fw < 1)
			fw = 1;
		if (fw > 0)
			gfx_fill(bx + 1, by + 1, fw, 4, ui_col.focus);
	}
	return y + f->h + 3;
}

static uint32_t channels_used(void)
{
	uint32_t n = 0;
	uint16_t top = codeplug_channel_count();
	for (uint16_t i = 1; i <= top; i++)
		n += codeplug_channel_used(i);
	return n;
}

static void storage_draw(void)
{
	gfx_clear(ui_col.bg);
	int w = gfx_width();
	int y = ui_draw_top(ui_view(), &ui_st, NULL, TR(STORAGE_TITLE, "Storage")) + 2;
	const font_t *t = ui_layout.tiny != NULL ? ui_layout.tiny : ui_layout.small;
	part_t p[4];
	uint32_t total;
	if (flash_parts(p, &total)) {
		char head[32];
		sbuf_t b;
		sb_init(&b, head, sizeof head);
		sb_str(&b, TR(STORAGE_FLASH, "Flash "));
		sb_u32(&b, kb(total), 1);
		sb_str(&b, " KB");
		gfx_text(ui_layout.small, 0, y, head, ui_col.fg);
		y += ui_layout.small->h + 1;
		draw_bar(0, y, w, 9, p, total);
		y += 11;
		// two legend lines (what the firmware takes and what is left for it, then the rest) where the counts still
		// fit under them; a small screen gives them up for the counts
		if (ui_layout.hint_y - y >= 2 * (t->h + 1) + 3 + 3 * (ui_layout.small->h + 3)) {
			int x = legend(t, 0, y, &p[0]) + 6;
			legend(t, x, y, &p[1]);
			y += t->h + 1;
			x = legend(t, 0, y, &p[2]) + 6;
			legend(t, x, y, &p[3]);
			y += t->h + 4;
		}
	}
	// the rows' bars line up after the longest name
	static const tr_id_t names[] = { TRN(STORAGE_CHANNELS, "Channels"), TRN(STORAGE_ZONES, "Zones"),
		TRN(STORAGE_SATELLITES, "Satellites") };
	int label_w = 0;
	for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) {
		int lw = gfx_text_width(ui_layout.small, tr(names[i]));
		label_w = lw > label_w ? lw : label_w;
	}
	int bottom = ui_layout.hint_y, row_h = ui_layout.small->h + 3;
	if (y + row_h <= bottom)
		y = count_row(y, w, label_w, names[0], channels_used(), CODEPLUG_CHANNELS_MAX);
	if (y + row_h <= bottom)
		y = count_row(y, w, label_w, names[1], codeplug_zones_stored() ? codeplug_zone_count() : 0,
			      CODEPLUG_ZONES_MAX);
#if CONFIG_SATELLITE_TLE
	if (y + row_h <= bottom)
		y = count_row(y, w, label_w, names[2], ui_svc_satellite_count(), SATELLITE_STORE_MAX_RECORDS);
#endif
	(void)y;
	ui_draw_bottom(&ui_st, TR(STORAGE_HINT, "Back"));
	ui_draw_banner(&ui_st);
}

// A row, so PTT has nothing to call here; Menu is Back's twin: the page is only read
static uint16_t storage_count(void) { return 1; }

const ui_scr_def_t ui_storage_screen = {
	.name = "storage", .flags = SF_FIELD, .draw = storage_draw, .count = storage_count,
};
