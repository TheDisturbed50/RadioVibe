// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Files into and out of a codeplug for a radio with its own power levels (codeplug/powers.js), and the factory CPS's
// JSON export (codeplug/stock_ailunce.js). Run with site/tests/run.sh.

import { test } from "node:test";
import assert from "node:assert/strict";

import { adoptPowers, importedPower, ownPowerParse, standardPower } from "../static/js/codeplug/powers.js";
import { importChirp, exportChirp } from "../static/js/codeplug/chirp.js";
import { importQdmr, exportQdmr } from "../static/js/codeplug/qdmr.js";
import { importTable, exportTable } from "../static/js/codeplug/csv.js";
import { decode, empty, newChannel } from "../static/js/codeplug/model.js";
import { openFile, FileError } from "../static/js/editor/files.js";

const F = "FM,POWER_ULTRA";
const LOW = 1, MIDDLE = 4, HIGH = 7, ULTRA = 10;
const withPowers = (list) => {
	const m = empty();
	m.channels = list.map((power, i) => newChannel({ number: i + 1, name: `C${i + 1}`, rxHz: 146520000, txHz: 146520000, bw: 25, power }));
	return m;
};
const powers = (m) => m.channels.map((c) => c.power);

test("an imported level name is the radio's level of that name, never Ultra High", () => {
	assert.deepEqual([0, 1, 3, 6, 9, 10].map((b) => importedPower(b, F)), [0, LOW, LOW, MIDDLE, HIGH, HIGH]);
	assert.deepEqual([0, 1, 3, 6, 9, 10].map((b) => importedPower(b, "FM")), [0, 1, 3, 6, 9, 10]);
	assert.deepEqual([0, LOW, MIDDLE, HIGH, ULTRA].map((b) => standardPower(b, F)), [0, 3, 6, 9, 10]);
});

test("CHIRP: watts and names, and the levels come back from an export", () => {
	const head = "Location,Name,Frequency,Duplex,Offset,Tone,Mode,Power";
	const rows = ["1.0W", "4.0W", "5.0W", "50W", "High", "Low", ""].map((p, i) => `${i + 1},C${i},146.52,,0,,FM,${p}`);
	const m = empty();
	importChirp(m, [head, ...rows].join("\n"), "Z", F);
	adoptPowers(m.channels, F);
	assert.deepEqual(powers(m), [LOW, HIGH, HIGH, HIGH, HIGH, LOW, 0]);
	const back = empty();
	importChirp(back, exportChirp(withPowers([0, LOW, MIDDLE, HIGH, ULTRA]), F).text, "Z", F);
	adoptPowers(back.channels, F);
	assert.deepEqual(powers(back), [0, LOW, MIDDLE, HIGH, HIGH]);
});

test("qdmr YAML: the levels by name both ways", () => {
	const { text, notes } = exportQdmr(withPowers([0, LOW, MIDDLE, HIGH, ULTRA]), F);
	assert.ok(!notes.some((n) => n.code === "power_level"));
	const m = empty();
	importQdmr(m, text);
	adoptPowers(m.channels, F);
	assert.deepEqual(powers(m), [0, LOW, MIDDLE, HIGH, HIGH]);
});

test("CSV: the radio's own names; Ultra High only when the table says so", () => {
	const m = withPowers([0, LOW, MIDDLE, HIGH, ULTRA, 9, 3]);
	const text = exportTable(m, "channels", F);
	assert.match(text, /,Ultra High,/);
	assert.equal(importTable(m, text, undefined, F).problems.length, 0);
	assert.deepEqual(powers(m), [0, LOW, MIDDLE, HIGH, ULTRA, 9, 3], "an unchanged level keeps its byte");
	for (const [cell, byte] of [["", 0], ["Min", LOW], ["low", LOW], ["Mid", MIDDLE], ["High", HIGH], ["Max", HIGH], ["10", HIGH], ["7", HIGH], ["ultra high", ULTRA], ["turbo", null], ["11", null]]) {
		assert.equal(ownPowerParse(cell, F), byte, cell);
	}
});

// The factory CPS's export, cut to the fields read (invented channels)
const ch = (ChNum, name, rx, tx, more = {}) => ({
	ChNum, ChannelStatus: true, ChannelSheetName: name, ChannelMode: 0, BandWidth: 3, ChannelPower: 2, ReciverFre: rx, LaunchFre: tx,
	LaunchPermissions: 0, LaunchTimeName: "180", ReciverValueType: 0, ReciverHighValue: "0000", ReciverLowValue: "00000000",
	LaunchValueType: 0, LaunchHighValue: "0000", LaunchLowValue: "00000000", ...more,
});
const EXPORT = {
	RadioType: "HA2",
	HA2_ChannelData: [
		ch(1024, "VFO-A", 446.5, 446.5),
		ch(0, "RPT        ", 146.94, 146.34, { LaunchValueType: 1, LaunchHighValue: "0100", LaunchLowValue: "00001011" }),
		ch(1, "DCS", 462.575, 467.575, { ChannelPower: 1, ReciverValueType: 2, ReciverLowValue: "00110101", LaunchValueType: 3, LaunchLowValue: "00110101" }),
		ch(4, "LISTEN", 155.22, 155.22, { LaunchPermissions: 3, ChannelPower: 0, BandWidth: 1, LaunchTimeName: "5" }),
		ch(5, "TOWER", 118.3, 118.3, { ChannelPower: 0, BandWidth: 1 }),
	],
	HA2_ZoneData: [{ AreaSheeStatus: true, AreaSheetName: "Home", AreaChannelList: [4, 0, 99] }],
	HA2_ScanData: [{ ScanStatus: true }],
	HA2_RadioAliasData: [{ Alias: "n0call" }],
};
const bytes = (o) => new TextEncoder().encode(typeof o === "string" ? o : "\uFEFF" + JSON.stringify(o));

test("the factory CPS's JSON export opens as a converted codeplug", async () => {
	const f = await openFile("stock.json", bytes(EXPORT));
	assert.equal(f.kind, "converted");
	assert.deepEqual([f.counts.channels, f.counts.zones], [4, 1]);
	assert.deepEqual(f.notes, [{ code: "scan_lists", n: 1 }]);
	const m = decode(f.image);
	adoptPowers(m.channels, F);
	const row = (c) => [c.number, c.name, c.rxHz, c.txHz, c.power, c.rxTone, c.txTone, c.bw, c.rxOnly, c.tot];
	assert.deepEqual(m.channels.map(row), [
		[1, "RPT", 146940000, 146340000, HIGH, "", "103.5", 25, false, 180],
		[2, "DCS", 462575000, 467575000, MIDDLE, "D065N", "D065I", 25, false, 180],
		[5, "LISTEN", 155220000, 155220000, LOW, "", "", 12.5, true, 0],
		[6, "TOWER", 118300000, 118300000, LOW, "", "", 12.5, true, 180],
	]);
	assert.deepEqual(m.zones.map((z) => [z.name, z.channels.map((c) => c.number)]), [["Home", [5, 1]]]);
	assert.equal(m.general.radioName, "N0CALL");
});

test("any other JSON file is refused", async () => {
	for (const o of ["{", { name: "a theme" }, { ...EXPORT, RadioType: "HA1" }]) {
		await assert.rejects(openFile("x.json", bytes(o)), (e) => e instanceof FileError && e.code === "unknown_file");
	}
});
