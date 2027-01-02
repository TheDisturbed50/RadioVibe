// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The user's own font: the designer sheet round trip, and what a codeplug keeps of it.
import test from "node:test";
import assert from "node:assert/strict";
import { DATA_BYTES, SHEET_W, SHEET_H, buildFont, fontFromSheet, sheetFromFont, getPixel } from "../static/js/codeplug/font.js";
import { decodeFont, FONT_AT, encodeGeneral, decodeGeneral } from "../static/js/codeplug/records.js";

test("sheet round trip keeps the sizes drawn and leaves the others empty", () => {
	const font = buildFont((i, n, x, y) => i === 2 && n === 33 && x === y);
	assert.equal(font.sizes, 4);
	assert.equal(font.data.length, DATA_BYTES);
	const sheet = sheetFromFont(font);
	assert.equal(sheet.length, SHEET_W * SHEET_H * 4);
	const back = fontFromSheet(sheet, 0x0F);
	assert.deepEqual(back, font);
	assert.equal(getPixel(back.data, 2, 33, 5, 5), 1);
	assert.equal(fontFromSheet(sheet, 0x03), null);
});

test("a codeplug keeps the font, and forgets a removed one", () => {
	const b = new Uint8Array(FONT_AT + 16 + DATA_BYTES + 0x100000).fill(0xFF);
	const font = buildFont((i, n) => n === 1);
	const s = decodeGeneral(b);
	encodeGeneral({ ...s, customFont: font }, b);
	assert.deepEqual(decodeFont(b), font);
	encodeGeneral({ ...decodeGeneral(b), customFont: null }, b);
	assert.equal(decodeFont(b), null);
});
