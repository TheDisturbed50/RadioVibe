// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The Debug page's side of the debug link (site/radiovibe/debuglink.js) against a simulated radio (debugfake.mjs).

import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";

import { Link } from "../static/js/flasher/link.js";
import * as D from "../radiovibe/debuglink.js";
import { DebugRadio, FakeStream, PALETTE } from "./debugfake.mjs";

const connect = () => {
	const radio = new DebugRadio();
	return { radio, link: new Link(new FakeStream(radio), { timeout: 300 }) };
};

test("the state sections are the firmware's, by number", () => {
	const h = readFileSync(new URL("../../core/debuglink/debuglink.h", import.meta.url), "utf8");
	const rows = [...h.matchAll(/^\tX\(\w+, (\d+), "(\w+)"\)/gm)];
	assert.deepEqual(rows.map((r) => Number(r[1])), rows.map((_, i) => i));
	assert.deepEqual(D.VIEW_SECTIONS, rows.map((r) => r[2]));
});

test("the commands are the firmware's numbers", async () => {
	const h = readFileSync(new URL("../../core/debuglink/debuglink_proto.h", import.meta.url), "utf8");
	const { CMD } = await import("../static/js/flasher/link.js");
	for (const n of ["GET_DIAG", "SCREENSHOT", "KEY", "GET_LOG", "CHIP_REG"]) {
		const m = h.match(new RegExp(`DL_CMD_${n}\\s*=?\\s*(0x[0-9A-Fa-f]+)`));
		assert.equal(CMD[n], Number(m?.[1]), n);
	}
});

test("a report holds every part, the health lines and the files", async () => {
	const { radio, link } = connect();
	const r = await D.report(link);
	for (const s of ["release=v26.12.80", "== diagnostics\nradio FM", "APRS cap", "[core]", "aprs.call=N0CALL-7", "Power / Battery saver = Low",
		"Sound / Key beep volume = 5 %", "(2 older lines were lost)\n100 boot", "300 aprs: ready", "160 x 128 pixels"]) assert.ok(r.text.includes(s), s);
	assert.match(r.text, /Not in this firmware: .*p25/);
	assert.ok(!r.text.includes("failed"), r.text);
	assert.deepEqual(r.health.filter((x) => x.bad).map((x) => x.text),
		["Last start: watchdog", "Crash recorded: stack overflow in task radio", "Least free stack: 96 bytes (ui)"]);
	// the audio: 1024 samples, the oldest (100) first, and the radio recording again with the pokes off
	assert.equal(r.wav.length, 44 + 1024);
	assert.deepEqual([r.wav[44], r.wav.at(-1)], [100, 99]);
	assert.equal(new DataView(r.wav.buffer).getUint32(24, true), 26400);
	assert.equal(radio.capState, 0);
	assert.equal(radio.armed, false);
});

test("a part the radio refuses is named, and the rest of the report stands", async () => {
	const { radio, link } = connect();
	const answer = radio.answer.bind(radio);
	radio.answer = (cmd, p) => (cmd === 0x05 ? Uint8Array.of(4) : answer(cmd, p));
	const r = await D.report(link, { audio: false });
	assert.match(r.text, /== screen\nfailed: not available/);
	assert.equal(r.shot, null);
	assert.match(r.text, /300 aprs: ready/);
});

test("the owner's position, callsign, Bluetooth devices and chip ID can be hidden", async () => {
	const { link } = connect();
	const { text } = await D.report(link);
	const hidden = D.redact(text);
	for (const s of ["N0CALL", "61.2181", "-149.9", "My Phone", "0123456789AB", "01:23:45", "a0a1a2", "A0A1A2"]) assert.ok(!hidden.includes(s), s);
	for (const s of ["aprs.call=(hidden)", "aprs.rx_frames=4", "rssi_dbm=-91", "300 aprs: ready", "calls=3"]) assert.ok(s === "calls=3" ? D.redact(s) === s : hidden.includes(s), s);
	assert.equal(D.redact("set.pos_lat=61.0\npos.lon=1.5\ngps $GNRMC,1,A,6113.0,N"), "set.pos_lat=(hidden)\npos.lon=(hidden)\ngps $G(position hidden)");
});

test("the screen in the panel's colors, read again when it changes", async () => {
	const { radio, link } = connect();
	radio.torn = 2;
	const s = await D.screenshot(link);
	assert.deepEqual([s.w, s.h, s.data.length], [160, 128, 160 * 128 * 4]);
	for (const [x, y] of [[0, 0], [1, 0], [2, 0], [159, 127]]) {
		const b = radio.fb[y * 80 + (x >> 1)], c = PALETTE[(x & 1 ? b : b >> 4) & 15];
		const want = [c >> 11, (c >> 5) & 63, c & 31].map((v, i) => Math.round(v * 255 / (i === 1 ? 63 : 31)));
		const got = [...s.data.subarray((y * 160 + x) * 4, (y * 160 + x) * 4 + 4)];
		assert.deepEqual(got, [...want, 255], `${x},${y}`);
	}
	radio.torn = 1000;
	await assert.rejects(D.screenshot(link), /kept changing/);
});

test("a frame buffer of the safe area alone goes inside the insets", () => {
	const p = D.pixels({ w: 4, h: 3, bpp: 4, insets: [1, 0, 1, 1], safe: true, palette: PALETTE }, Uint8Array.of(0x12, 0x21));
	const red = Array.from({ length: 12 }, (_, i) => p.data[i * 4]);
	const green = Array.from({ length: 12 }, (_, i) => p.data[i * 4 + 1]);
	assert.deepEqual(red, [0, 0, 0, 0, 0, 255, 255, 0, 0, 255, 255, 0]);
	assert.deepEqual(green, [0, 0, 0, 0, 0, 255, 0, 0, 0, 0, 255, 0]);
});

test("smooth edges: a diagonal is filled in, flat areas and straight lines stay, no new colors", () => {
	const pic = (rows) => {
		const px = Uint32Array.from(rows.join(""), (c) => (c === "#" ? 0xFFFFFFFF : 0xFF000000));
		return { w: rows[0].length, h: rows.length, data: new Uint8ClampedArray(px.buffer) };
	};
	const show = ({ w, h, data }) => {
		const px = new Uint32Array(data.buffer);
		return Array.from({ length: h }, (_, y) => [...px.subarray(y * w, y * w + w)].map((v) => ({ 0xFFFFFFFF: "#", 0xFF000000: "." })[v]).join(""));
	};
	assert.deepEqual(show(D.smooth2x(pic([".....", ".#...", "..#..", "...#.", "....."]))), ["..........", "..........", "..##......", "..###.....",
		"...###....", "....###...", ".....###..", "......##..", "..........", ".........."]);
	assert.deepEqual(show(D.smooth2x(pic([".#.", ".#.", ".#."]))), Array(6).fill("..##.."));
});

test("keys: the action, a long press, a busy radio, and no way to transmit", async () => {
	const { radio, link } = connect();
	radio.busy = 2;
	await D.pressKey(link, "menu");
	await D.pressKey(link, "9", true);
	assert.deepEqual(radio.keys, [[0, 5, 0, 0], [0, 18, 1, 0]]);
	for (const k of ["ptt", "sk1", "toString"]) await assert.rejects(D.pressKey(link, k), /no key/);
	assert.ok(!Object.values(D.KEYS).some((a) => a >= 19));	// 19 PTT, 22 emergency, 24-27 the side keys
});

test("console: registers, what changed, memory, and errors in words", async () => {
	const { radio, link } = connect(), memo = {};
	const run = (l) => D.command(link, l, memo);
	assert.deepEqual(await run("reg 0x65"), ["REG_65 = 0x6565  0110010101100101"]);
	assert.match((await run("diff"))[0], /Registers saved/);
	radio.regs[0x30] = 0xBFF1;
	assert.deepEqual(await run("diff"), ["REG_30  0x3030 -> 0xBFF1"]);
	assert.deepEqual(await run("diff"), ["(no register changed)"]);
	const regs = await run("regs");
	assert.equal(regs.length, 127);
	assert.ok(!regs.some((l) => l.startsWith("REG_5F")));	// the FIFO
	assert.equal((await run("peek 0x08004141 17"))[1], "08004151  51".padEnd(57) + "  Q");
	assert.deepEqual(await run("settings battery"), ["Power / Battery saver = Low"]);
	assert.ok((await run("view core")).includes("rssi_dbm=-91"));
	assert.ok((await run("help")).length === Object.keys(D.COMMANDS).length);
	for (const [l, e] of [["reg 0x80", /0x00 to 0x7F/], ["reg", /number/], ["peek 0x08000000 2000", /1 to 1000/], ["view nope", /no state section/], ["tx on", /Unknown command/]]) await assert.rejects(run(l), e);
	const refused = await run("peek 0x40000000").catch((e) => e);
	assert.match(D.why(refused), /isn't allowed/);
	// every command in the list runs
	for (const c of Object.keys(D.COMMANDS)) if (!["reg", "peek", "key"].includes(c)) assert.ok(Array.isArray(await run(c)), c);
});

test("receiver readings as the squelch log's CSV", async () => {
	const { link } = connect();
	assert.equal(D.csvRow({ t: 1.5, ...(await D.sample(link)) }), "1.50,rx,3,146520000,22,101,99,-91");
	const py = readFileSync(new URL("../../tools/ha2_update.py", import.meta.url), "utf8");
	assert.ok(py.includes(`"${D.MONITOR_COLUMNS}\\n"`));
});

test("the battery log decodes as the firmware stores it (core/power/battlog.c)", () => {
	const unit = (seq, recs) => {
		const u = new Uint8Array(4096).fill(0xFF), v = new DataView(u.buffer);
		v.setUint32(0, 0x31474C42, true);
		v.setUint32(4, seq, true);
		v.setUint16(8, 12, true);
		v.setUint16(10, 15, true);
		recs.forEach(([mv, pct, flags, up], i) => {
			const o = 16 + 12 * i;
			v.setUint16(o, mv, true);
			u[o + 2] = pct;
			u[o + 3] = flags;
			v.setUint16(o + 4, 30, true);
			v.setUint16(o + 6, 60, true);
			v.setUint16(o + 8, 90, true);
			v.setUint16(o + 10, up, true);
		});
		return u;
	};
	const blank = new Uint8Array(4096).fill(0xFF);
	assert.deepEqual(D.battlogDecode([blank, blank]), []);
	// The newer unit (seq 8) first in the area: the older's samples still come first
	const recs = D.battlogDecode([unit(8, [[7900, 80, 0, 30]]), unit(7, [[8300, 95, 4 | 16, 1], [8200, 90, 0, 15]])]);
	assert.deepEqual(recs.map((r) => r.mv), [8300, 8200, 7900]);
	assert.deepEqual(recs[0].flags, ["boot", "bt"]);
	assert.equal(recs[0].tx_s, 30);
	// A unit left from before a clear (not the one just before) is not read
	assert.deepEqual(D.battlogDecode([unit(3, [[7000, 10, 0, 5]]), unit(9, [[8000, 85, 1, 1]])]).map((r) => r.mv), [8000]);
	const csv = D.battlogCsv(recs).split("\n");
	assert.equal(csv[0], D.BATTLOG_COLUMNS);
	assert.equal(csv[1], "1,1,8300,95,30,60,90,boot bt");
});
