// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The picture behind the screens (core/ui/gfx.c gfx_backdrop), as the panel gets it: it shows where the background
// color is, only in its rows, faded toward that color, with a plain one pixel edge round what is drawn.
#include <stdio.h>
#include "ui/gfx.h"

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static bool row(uint16_t r, uint16_t *px)
{
	(void)r;
	for (int x = 0; x < GFX_BACKDROP_W; x++)
		px[x] = 0xFFFF;		// white
	return true;
}

static uint16_t panel[128][160];
static void rows(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *px)
{
	for (int j = 0; j < h; j++)
		for (int i = 0; i < w; i++)
			panel[y + j][x + i] = px[j * w + i];
}

static void indexed(const void *fb, const uint16_t *pal, uint16_t y0, uint16_t y1)
{
	const uint8_t *p = fb;
	for (int y = y0; y < y1; y++)
		for (int x = 0; x < 160; x++) {
			uint8_t b = p[y * 80 + x / 2];
			panel[y][x] = pal[(x & 1) ? b & 15 : b >> 4];
		}
}

int main(void)
{
	static const hal_display_t d = { .width = 160, .height = 128, .bpp = 4, .flush_indexed = indexed,
					 .draw_rgb565 = rows };
	CHECK(gfx_init(&d));
	color_t key = 0, half = RGB565(123, 125, 123), other = RGB565(200, 0, 0);
	gfx_backdrop(row, key, 12, 100, 2);
	gfx_clear(key);
	gfx_fill(10, 20, 4, 4, other);
	gfx_flush();
	CHECK(panel[11][0] == key);		// above the picture's rows
	CHECK(panel[12][0] == half);		// white, half way to black
	CHECK(panel[111][159] == half);
	CHECK(panel[112][0] == key);		// below them
	CHECK(panel[20][10] == other);		// what is drawn stays
	CHECK(panel[19][9] == key && panel[24][14] == key && panel[22][9] == key);	// with a plain edge
	CHECK(panel[18][8] == half && panel[22][16] == half);	// and the picture beyond it
	CHECK(gfx_get_pixel(0, 50) == key);	// the frame buffer itself is unchanged

	gfx_fill(10, 20, 4, 4, key);		// erased: the picture comes back, the edge's rows too
	gfx_flush();
	CHECK(panel[20][10] == half);
	CHECK(panel[19][10] == half && panel[24][10] == half);

	gfx_backdrop(NULL, key, 12, 100, 2);
	gfx_clear(key);
	gfx_flush();
	CHECK(panel[50][0] == key);
	printf("# backdropTest: %d checks, %s\n", checks, fails ? "FAILED" : "PASSED");
	return fails != 0;
}
