// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The user's own font (open-firmware-cps.md 7.1): its glyph data, and the designer sheet (a PNG of every cell on a
// grid) it is drawn in. core/ui/font.h has the layout the radio reads
export const SIZES = [[5, 8], [6, 12], [8, 16], [12, 24]];
export const GLYPHS = 99;
// ASCII 0x20..0x7E, then the radio's extras: ellipsis, middle dot, right arrow, degree
export const CHARS = [...Array.from({ length: 95 }, (_, i) => String.fromCharCode(0x20 + i)), "\u2026", "\u00B7", "\u2192", "\u00B0"];
const rowBytes = (w) => (w + 7) >> 3;
const blockBytes = ([w, h]) => GLYPHS * h * rowBytes(w);
const blockAt = (i) => SIZES.slice(0, i).reduce((n, s) => n + blockBytes(s), 0);
export const DATA_BYTES = blockAt(SIZES.length);
const COLS = 16, LINES = Math.ceil(GLYPHS / COLS), GAP = 4;
export const SHEET_W = Math.max(...SIZES.map(([w]) => COLS * (w + 1) + 1));
export const SHEET_H = SIZES.reduce((n, [, h]) => n + LINES * (h + 1) + 1, GAP * (SIZES.length - 1));

// The top left pixel of glyph n of size i on the sheet
function cellAt(i, n) {
	const y0 = SIZES.slice(0, i).reduce((y, [, h]) => y + LINES * (h + 1) + 1 + GAP, 0);
	const [w, h] = SIZES[i];
	return [(n % COLS) * (w + 1) + 1, y0 + Math.floor(n / COLS) * (h + 1) + 1];
}

export function getPixel(data, i, n, x, y) {
	const [w, h] = SIZES[i];
	return (data[blockAt(i) + (n * h + y) * rowBytes(w) + (x >> 3)] >> (7 - (x & 7))) & 1;
}

function setPixel(data, i, n, x, y) {
	const [w, h] = SIZES[i];
	data[blockAt(i) + (n * h + y) * rowBytes(w) + (x >> 3)] |= 0x80 >> (x & 7);
}

// {sizes, data} from ink(i, n, x, y), for the sizes wanted (bits); a size with nothing drawn isn't held. null: none is
export function buildFont(ink, wanted = 0x0F) {
	const data = new Uint8Array(DATA_BYTES);
	let sizes = 0;
	SIZES.forEach(([w, h], i) => {
		if (!(wanted & (1 << i))) return;
		for (let n = 0; n < GLYPHS; n++) {
			for (let y = 0; y < h; y++) {
				for (let x = 0; x < w; x++) {
					if (ink(i, n, x, y)) {
						setPixel(data, i, n, x, y);
						sizes |= 1 << i;
					}
				}
			}
		}
	});
	return sizes ? { sizes, data } : null;
}

// From the sheet's RGBA pixels (SHEET_W x SHEET_H): dark pixels inside a cell are ink
export function fontFromSheet(rgba, wanted) {
	return buildFont((i, n, x, y) => {
		const [cx, cy] = cellAt(i, n);
		const p = 4 * ((cy + y) * SHEET_W + cx + x);
		return rgba[p + 3] >= 128 && rgba[p] < 128 && rgba[p + 1] < 128 && rgba[p + 2] < 128;
	}, wanted);
}

// The sheet of a font, as RGBA: black ink on white cells, a magenta grid
export function sheetFromFont(font) {
	const out = new Uint8ClampedArray(SHEET_W * SHEET_H * 4);
	const put = (x, y, r, g, b) => out.set([r, g, b, 255], 4 * (y * SHEET_W + x));
	for (let y = 0; y < SHEET_H; y++) for (let x = 0; x < SHEET_W; x++) put(x, y, 128, 128, 128);
	let y0 = 0;
	SIZES.forEach(([w, h], i) => {
		for (let y = 0; y < LINES * (h + 1) + 1; y++) {
			for (let x = 0; x < COLS * (w + 1) + 1; x++) {
				const grid = x % (w + 1) === 0 || y % (h + 1) === 0;
				put(x, y0 + y, 255, grid ? 0 : 255, 255);
			}
		}
		for (let n = 0; n < GLYPHS; n++) {
			const [cx, cy] = cellAt(i, n);
			for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) if (getPixel(font.data, i, n, x, y)) put(cx + x, cy + y, 0, 0, 0);
		}
		y0 += LINES * (h + 1) + 1 + GAP;
	});
	return out;
}

// A TrueType or OpenType face (already loaded as `family`) drawn into the cells: the largest size whose letters fit the
// cell's height and whose digits fit its width; a wider character is squeezed. The extras are left to the radio
export function fontFromFace(ctx, family, wanted) {
	const cells = SIZES.map(([w, h]) => {
		let px, asc, desc;
		for (px = h * 2; px > 3; px--) {
			ctx.font = `${px}px "${family}"`;
			const m = ctx.measureText("AHMbdfhklgjpqy0123456789");
			asc = Math.round(m.actualBoundingBoxAscent);
			desc = Math.round(m.actualBoundingBoxDescent);
			if (asc + desc <= h && ctx.measureText("0").width <= w + 0.25) break;
		}
		const base = Math.floor((h - asc - desc) / 2) + asc;
		return CHARS.map((ch, n) => {
			if (n >= 95) return null;
			ctx.canvas.width = w;
			ctx.canvas.height = h;
			ctx.font = `${px}px "${family}"`;
			const adv = ctx.measureText(ch).width;
			const squeeze = adv > w ? w / adv : 1;
			ctx.scale(squeeze, 1);
			ctx.fillText(ch, Math.max(0, Math.round((w - adv) / 2)), base);
			return ctx.getImageData(0, 0, w, h).data;
		});
	});
	return buildFont((i, n, x, y) => !!cells[i][n] && cells[i][n][4 * (y * SIZES[i][0] + x) + 3] >= 110, wanted);
}
