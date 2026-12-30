// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The radio's Settings rows the codeplug can hold (kv.js menu keys, 0x0040-0x00FF): from the connected radio
// (DL_CMD_SETTINGS, core/debuglink/debuglink_settings.c), else the last radio's (kept in this browser), else this
// build's (radios.json "settings", tools/settings_keys.py --manifest). A row is
// {group, name, id, key, type: "toggle"|"list"|"number", min, max, step, unit?, choices?: [[value, name]], value?}
import { CMD } from "../flasher/link.js?v=e07e03ef0e";
import { isMenuKey } from "./kv.js?v=e07e03ef0e";

const STORE = "radiovibe.settings.v1";

// One reply's text: its rows and the next page's first row (null: the last page)
export function parseSettings(text) {
	const rows = [];
	let more = null;
	for (const line of text.split("\n")) {
		if (line.startsWith("more=")) more = Number(line.slice(5));
		if (!line.startsWith("row=")) continue;
		const f = line.slice(4).split("|");
		if (f.length < 12) continue;
		const [, key, id, type, min, max, step, value, group, name, unit, choices] = f;
		const row = { group, name, id: Number(id), key: parseInt(key, 16), type, min: Number(min), max: Number(max),
			step: Number(step) || 1, value: Number(value) };
		if (unit) row.unit = unit;
		if (type === "list") row.choices = choices.split("~").filter(Boolean).map((c) => {
			const i = c.indexOf(":");
			return [Number(c.slice(0, i)), c.slice(i + 1)];
		});
		rows.push(row);
	}
	return { rows, more };
}

// Every row the radio on link lists, page by page; null from a radio without the command
export async function fetchSettings(link) {
	const rows = [];
	let from = 0;
	for (let pages = 0; pages < 64; pages++) {
		let bytes;
		try {
			bytes = await link.request(CMD.SETTINGS, Uint8Array.of(from & 0xFF, from >> 8));
		} catch {
			return pages ? rows : null;
		}
		const page = parseSettings(new TextDecoder().decode(bytes));
		rows.push(...page.rows.filter((r) => isMenuKey(r.key)));	// not the rows with fields of their own
		if (page.more == null || page.more <= from) break;
		from = page.more;
	}
	return rows;
}

export function keepSettings(rows) {
	try {
		localStorage.setItem(STORE, JSON.stringify(rows.map(({ value, ...r }) => r)));
	} catch { /* storage off: next time the build's list */ }
}

export function keptSettings() {
	try {
		const v = JSON.parse(localStorage.getItem(STORE) || "null");
		return Array.isArray(v) ? v.filter((r) => isMenuKey(r.key)) : null;
	} catch {
		return null;
	}
}

// What the editor shows: the connected radio's rows, the last radio's, or the build's
export function settingsRows(connected, build) {
	return connected || keptSettings() || build || [];
}

// The rows of a and b, compared by key and type: a's that b lacks, b's that a lacks
export function settingsDiff(a, b) {
	const sig = (r) => `${r.key}:${r.type}`;
	const as = new Set(a.map(sig)), bs = new Set(b.map(sig));
	return { onlyA: a.filter((r) => !bs.has(sig(r))), onlyB: b.filter((r) => !as.has(sig(r))) };
}
