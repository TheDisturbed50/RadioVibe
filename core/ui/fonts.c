// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The UI's fonts. The bitmaps are Spleen 2.1.0 by Frederic Cambus (BSD-2-Clause, see core/ui/fonts/spleen_*.inc and
// LICENSES/BSD-2-Clause.txt). CONFIG_FONT_AA replaces the sizes from 6x12 up with JetBrains Mono Bold, anti-aliased,
// for color panels (font.h), and CONFIG_FONT_BIG adds its 9x18 (OFL-1.1, core/ui/fonts/jbmono_*.inc and
// LICENSES/OFL-1.1.txt). Both converted by tools/fontconv.py. CONFIG_LANG_ZH adds a 16x16 CJK face from Noto Sans
// CJK SC 2.004 (OFL-1.1, core/ui/cjk_font_data.c and LICENSES/OFL-1.1.txt), which tools/cjkfont.py builds from the
// catalogs themselves.
#include "font.h"

#define FONT(var, n, N, bpp) \
	const font_t var = { N##_W, N##_H, N##_ASCENT, N##_MISSING, bpp, FONT_LATIN1 && N##_LATIN1, n##_bits, n##_index }

#include "fonts/spleen_5x8.inc"
FONT(font_5x8, spleen_5x8, SPLEEN_5X8, 1);

#if CONFIG_FONT_AA
#include "fonts/jbmono_6x12.inc"
#include "fonts/jbmono_8x16.inc"
#include "fonts/jbmono_12x24.inc"
#if CONFIG_FONT_BIG
#include "fonts/jbmono_9x18.inc"
#endif
#if CONFIG_FONT_XL
#include "fonts/jbmono_16x32.inc"
#endif
#ifdef FONT_BOTH
bool font_aa_on = true;
#if CONFIG_FONT_BIG
bool font_big_on = true;
#endif
#define AA(n)	font_aa_##n
#else
#define AA(n)	font_##n
#endif
FONT(AA(6x12), jbmono_6x12, JBMONO_6X12, JBMONO_6X12_BPP);
FONT(AA(8x16), jbmono_8x16, JBMONO_8X16, JBMONO_8X16_BPP);
FONT(AA(12x24), jbmono_12x24, JBMONO_12X24, JBMONO_12X24_BPP);
#if CONFIG_FONT_BIG
FONT(AA(9x18), jbmono_9x18, JBMONO_9X18, JBMONO_9X18_BPP);
#endif
#if CONFIG_FONT_XL
FONT(AA(16x32), jbmono_16x32, JBMONO_16X32, JBMONO_16X32_BPP);
#endif
#endif

#if !CONFIG_FONT_AA || defined(FONT_BOTH)
#include "fonts/spleen_6x12.inc"
#include "fonts/spleen_8x16.inc"
#include "fonts/spleen_12x24.inc"
FONT(font_6x12, spleen_6x12, SPLEEN_6X12, 1);
FONT(font_8x16, spleen_8x16, SPLEEN_8X16, 1);
FONT(font_12x24, spleen_12x24, SPLEEN_12X24, 1);
#if CONFIG_FONT_XL
#include "fonts/spleen_16x32.inc"
FONT(font_16x32, spleen_16x32, SPLEEN_16X32, 1);
#endif
#endif

#if CONFIG_FONT_LCD
#include "fonts/lcd.inc"
bool font_lcd_on;

// The LCD font's glyph for one of the Spleen sizes it stands in for, or NULL (another font, or a character it lacks:
// the Spleen glyph is drawn)
static const uint8_t *lcd_glyph(const font_t *f, uint8_t c)
{
	if (!font_lcd_on || c < 0x20 || c >= 0x7F)
		return NULL;
	if (f->bits == spleen_6x12_bits)
		return lcd_6x12_bits + lcd_6x12_index[c - 0x20];
	if (f->bits == spleen_8x16_bits)
		return lcd_8x16_bits + lcd_8x16_index[c - 0x20];
	if (f->bits == spleen_12x24_bits)
		return lcd_12x24_bits + lcd_12x24_index[c - 0x20];
	return NULL;
}
#endif

#if CONFIG_FONT_CUSTOM
static uint8_t custom_sizes;
static bool (*custom_read)(uint32_t off, uint8_t *buf, unsigned n);
static uint8_t custom_cell[FONT_CUSTOM_CELL_MAX];	// the glyph last asked for, drawn before the next one

void font_custom_set(uint8_t sizes, bool (*read)(uint32_t off, uint8_t *buf, unsigned n))
{
	custom_sizes = read != NULL ? sizes : 0;
	custom_read = read;
}

// The custom font's glyph for one of the four sizes, its blank rows trimmed as the built-in glyphs are, or NULL (not
// replaced, or an empty cell: the built-in glyph is drawn)
static const uint8_t *custom_glyph(const font_t *f, uint8_t c, unsigned slot, int *top, int *rows)
{
	if (custom_sizes == 0 || slot >= FONT_CUSTOM_GLYPHS || c >= FONT_LATIN1_FIRST)
		return NULL;
	const font_t *const fonts[] = { &font_5x8, &font_6x12, &font_8x16, &font_12x24 };
	uint32_t at = 0;
	unsigned i = 0;
	for (; i < 4u && f != fonts[i]; i++)
		at += FONT_CUSTOM_GLYPHS * fonts[i]->h * ((fonts[i]->w + 7u) / 8u);
	if (i == 4u || !(custom_sizes & (1u << i)) || f->bpp != 1)
		return NULL;
	unsigned bpr = (f->w + 7u) / 8u, n = f->h * bpr;
	if (n > sizeof custom_cell || !custom_read(at + slot * n, custom_cell, n))
		return NULL;
	int first = -1, last = -1;
	for (unsigned k = 0; k < n; k++) {
		if (custom_cell[k]) {
			if (first < 0)
				first = (int)(k / bpr);
			last = (int)(k / bpr);
		}
	}
	if (first < 0) {
		if (c != ' ')
			return NULL;
		*top = 0;
		*rows = 0;
		return custom_cell;
	}
	*top = first;
	*rows = last - first + 1;
	return custom_cell + (unsigned)first * bpr;
}
#endif

// Latin-1 0xA0..0xFF as plain ASCII, for a font or a build without those glyphs
static const char fold[] = " !cLoY|S ca<--r-o+23'uP.,1o>///?"
			     "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPs"
			     "aaaaaaaceeeeiiiidnooooo/ouuuuypy";

char font_fold(char c)
{
	return (uint8_t)c >= FONT_LATIN1_FIRST ? fold[(uint8_t)c - FONT_LATIN1_FIRST] : c;
}

const uint8_t *font_glyph(const font_t *f, uint8_t c, int *top, int *rows)
{
	unsigned slot;
	if (c >= 0x20 && c < 0x7F) {
		slot = c - 0x20u;
	} else if (c >= GLYPH_FIRST_EXTRA && c < GLYPH_FIRST_EXTRA + GLYPH_EXTRA_COUNT) {
		slot = 95u + (c - GLYPH_FIRST_EXTRA);
#if CONFIG_FONT_CUSTOM
		const uint8_t *own = custom_glyph(f, c, slot, top, rows);
		if (own != NULL)
			return own;
#endif
		if (f->missing & (1u << (c - GLYPH_FIRST_EXTRA)))
			return NULL;
	} else if (c >= FONT_LATIN1_FIRST && f->latin1) {
		slot = 95u + GLYPH_EXTRA_COUNT + (c - FONT_LATIN1_FIRST);
	} else if (c >= FONT_LATIN1_FIRST) {
		slot = (unsigned)fold[c - FONT_LATIN1_FIRST] - 0x20u;	// the letter without its accent
	} else {
		return NULL;
	}
#if CONFIG_FONT_CUSTOM
	const uint8_t *custom = custom_glyph(f, c, slot, top, rows);
	if (custom != NULL)
		return custom;
#endif
	const uint8_t *g = f->bits + f->index[slot];
#if CONFIG_FONT_LCD
	const uint8_t *lcd = lcd_glyph(f, c);
	if (lcd != NULL)
		g = lcd;
#endif
	*top = g[0];
	*rows = g[1];
	return g + 2;
}
