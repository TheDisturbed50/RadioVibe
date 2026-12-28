// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The radio's other Settings rows in the editor: the radio's list (menusettings.js) and their keys (kv.js menu keys,
// records.js general.menuKeys). Run with node --test site/tests/.

import { test } from "node:test";
import assert from "node:assert/strict";

import { parseSettings, settingsDiff } from "../static/js/codeplug/menusettings.js";
import { getMenuKeys, putMenuKeys, decodeArea, putArea, KV_ADDR, KV_SIZE } from "../static/js/codeplug/kv.js";
import { decode, encode, empty } from "../static/js/codeplug/model.js";

test("the radio's rows parse, a list with its choices", () => {
	const p = parseSettings("row=3|0x0040|12|toggle|0|1|1|1|Sound|Scan stop tone||\n" +
		"row=9|0x0058|30|list|0|0|1|500|Talk & listen|VFO step||0:Auto~500:5 kHz\nmore=10\n");
	assert.equal(p.more, 10);
	assert.equal(p.rows.length, 2);
	assert.deepEqual(p.rows[1].choices, [[0, "Auto"], [500, "5 kHz"]]);
	assert.equal(p.rows[1].key, 0x58);
	assert.equal(p.rows[0].value, 1);
	assert.equal(parseSettings("row=1|0x0041|2|number|60|300|20|100|Keys|Key repeat|ms|\n").more, null);
});

test("menu keys: 32-bit values, sign-extended, other keys left alone", () => {
	let entries = [{ key: 0x000A, value: Uint8Array.of(4) }];
	entries = putMenuKeys(entries, { 0x40: 1, 0x41: -5, 0x42: 100000 });
	assert.deepEqual(getMenuKeys(entries), { 0x40: 1, 0x41: -5, 0x42: 100000 });
	assert.equal(entries[0].key, 0x000A);
	entries = putMenuKeys(entries, { 0x41: null, 0x0A: 7 });	// 0x0A isn't a menu key: untouched
	assert.deepEqual(getMenuKeys(entries), { 0x40: 1, 0x42: 100000 });
	assert.deepEqual([...entries.find((x) => x.key === 0x0A).value], [4]);
});

test("a menu key set in the editor is in the image, and a removed one goes", () => {
	const m = empty();
	m.general = { ...m.general, menuKeys: { 0x58: 500 } };
	const img = encode(m);
	const back = decode(img);
	assert.equal(back.general.menuKeys[0x58], 500);
	back.general = { ...back.general, menuKeys: { 0x58: null } };
	const img2 = encode(back, img);
	assert.equal(decode(img2).general.menuKeys[0x58], undefined);
});

test("the radio's rows against the build's", () => {
	const a = [{ key: 1, type: "toggle", name: "A" }, { key: 2, type: "list", name: "B" }];
	const b = [{ key: 2, type: "list", name: "B" }, { key: 3, type: "toggle", name: "C" }];
	const d = settingsDiff(a, b);
	assert.deepEqual(d.onlyA.map((r) => r.name), ["A"]);
	assert.deepEqual(d.onlyB.map((r) => r.name), ["C"]);
});

test("every setting key has the radio's own default, in its range", async () => {
	const { KEYS, keyValid } = await import("../static/js/codeplug/kv.js");
	for (const row of KEYS) {
		if (row.type === "id") continue;	// an ID, not a setting with a value of its own
		assert.ok(row.def !== undefined, `${row.name} has no def`);
		assert.ok(keyValid(row, row.def), `${row.name}'s def ${row.def} is outside its range`);
	}
});
