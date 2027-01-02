// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The editor's setting ranges (codeplug/kv.js) against the radio's (core/ui/ui_svc_storage.c CODEPLUG_KEY_ROW): a
// value the radio takes must never be an error on the Problems tab, as the new themes were
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { KEYS } from "../static/js/codeplug/kv.js";

const src = (f) => readFileSync(new URL(`../../${f}`, import.meta.url), "utf8");

test("every setting the radio keeps has the radio's range in the editor", () => {
	const ids = new Map([...src("core/codeplug/codeplug_kv.h").matchAll(/#define (CODEPLUG_KEY_\w+)\s+(0x[0-9A-Fa-f]+)u/g)]
		.map(([, n, v]) => [n, parseInt(v, 16)]));
	const rows = [...src("core/ui/ui_svc_storage.c").matchAll(/CODEPLUG_KEY_ROW\((CODEPLUG_KEY_\w+),[^)]*?,\s*(-?\d+),\s*(-?\d+)\)/g)];
	assert.ok(rows.length >= 10);
	for (const [, name, lo, hi] of rows) {
		const key = KEYS.find((k) => k.key === ids.get(name));
		if (!key) continue;
		assert.equal(key.min, Number(lo), `${key.name} min`);
		assert.equal(key.max, Number(hi), `${key.name} max`);
	}
});
