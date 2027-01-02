// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The user's own font (core/ui/fonts.c font_custom_set): it replaces the sizes it holds, cell by cell, with blank
// rows trimmed; empty cells and other sizes stay the built-in font's.
#include <stdio.h>
#include <string.h>
#include "ui/font.h"

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint8_t data[FONT_CUSTOM_BYTES];
static bool read_data(uint32_t off, uint8_t *buf, unsigned n)
{
	if (off + n > sizeof data)
		return false;
	memcpy(buf, data + off, n);
	return true;
}

int main(void)
{
	// 'A' in 8x16 (after the 5x8 and 6x12 blocks), rows 3 and 5; 'B' in 12x24, two bytes a row
	uint32_t at8 = 99u * (8u + 12u), at12 = at8 + 99u * 16u;
	data[at8 + ('A' - 0x20) * 16u + 3] = 0x81;
	data[at8 + ('A' - 0x20) * 16u + 5] = 0x42;
	data[at12 + ('B' - 0x20) * 48u + 2 * 2 + 1] = 0xF0;
	int top, rows, t0, r0;
	const uint8_t *std_a = font_glyph(&font_8x16, 'A', &t0, &r0);
	const uint8_t *std_z = font_glyph(&font_8x16, 'Z', &top, &rows);
	font_custom_set(0x0C, read_data);	// 8x16 and 12x24
	const uint8_t *g = font_glyph(&font_8x16, 'A', &top, &rows);
	CHECK(g != NULL && g != std_a && top == 3 && rows == 3 && g[0] == 0x81 && g[1] == 0 && g[2] == 0x42);
	g = font_glyph(&font_12x24, 'B', &top, &rows);
	CHECK(g != NULL && top == 2 && rows == 1 && g[0] == 0 && g[1] == 0xF0);
	CHECK(font_glyph(&font_8x16, 'Z', &top, &rows) == std_z);	// an empty cell
	CHECK(font_glyph(&font_8x16, ' ', &top, &rows) != NULL && rows == 0);
	CHECK(font_glyph(&font_6x12, 'A', &top, &rows) != NULL && rows > 3);	// a size it doesn't hold
	font_custom_set(0, read_data);
	CHECK(font_glyph(&font_8x16, 'A', &top, &rows) == std_a && top == t0 && rows == r0);
	printf("# fontCustomTest: %d checks, %s\n", checks, fails ? "FAILED" : "PASSED");
	return fails != 0;
}
