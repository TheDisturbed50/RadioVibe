// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The channel power byte on a radio that names its own levels in its features. Files from elsewhere (CHIRP, qdmr, CSV,
// a vendor's codeplug) name Low, Mid and High on the ten-step scale (records.js POWER_NAMES); spread over the radio's
// levels those bytes would read as other levels, so an import takes them by name. A file never gives a channel the
// Ultra level: the vendor's software has none per channel, so only the user sets it, in the editor or by its name in
// a CSV table.

const OWN_POWERS = { POWER_ULTRA: ["low", "middle", "high", "ultra"] };
const TEXT = { low: "Low", middle: "Middle", high: "High", ultra: "Ultra High" };
const STANDARD = { low: 3, middle: 6, high: 9, ultra: 10 };	// the ten-step scale's bytes for the levels
const WATTS = { low: "1.0W", middle: "3.0W", high: "5.0W", ultra: "8.0W" };	// nominal: CHIRP's column is in watts

// The levels a radio names, lowest first; null for any other radio (and for no features)
export function ownPowers(features) {
	const own = Object.keys(OWN_POWERS).find((f) => String(features ?? "").split(",").includes(f));
	return own ? OWN_POWERS[own] : null;
}

// The scale spread over a radio's count levels (under 7), as its firmware reads and writes the power byte
// (codeplug.c power_from_byte, power_to_byte; open-firmware-cps.md 7.3.3): level is 0-based, the byte 1-10
export const powerLevel = (byte, count) => Math.floor((Math.min(byte - 1, 9) * (count - 1) + 4) / 9);
export const powerByte = (level, count) => Math.floor((level * 9 + Math.floor((count - 1) / 2)) / (count - 1)) + 1;

const byteOf = (own, name) => powerByte(own.indexOf(name), own.length);
const nameOf = (own, byte) => own[powerLevel(byte, own.length)];

// An imported file's byte (a name on the ten-step scale) as this radio stores the level, High at most
export function importedPower(byte, features) {
	const own = ownPowers(features);
	if (!own || !byte) return byte;
	return byteOf(own, byte <= STANDARD.low ? "low" : byte <= STANDARD.middle ? "middle" : "high");
}

// The same for every channel of an import that replaced them all
export function adoptPowers(channels, features) {
	for (const c of channels) c.power = importedPower(c.power, features);
}

// A stored byte as the ten-step scale names its level, for a file another program reads
export function standardPower(byte, features) {
	const own = ownPowers(features);
	return own && byte ? STANDARD[nameOf(own, byte)] : byte;
}

// A stored byte's nominal watts on a radio with its own levels; null on any other
export function ownWatts(byte, features) {
	const own = ownPowers(features);
	return own ? (byte ? WATTS[nameOf(own, byte)] : "") : null;
}

// The CSV cell for a stored byte, and the byte for a cell (null: not a level), on a radio with its own levels
export function ownPowerText(byte, features) {
	return byte ? TEXT[nameOf(ownPowers(features), byte)] : "Default";
}

export function ownPowerParse(cell, features) {
	const own = ownPowers(features);
	const s = cell.trim().toLowerCase();
	if (!s || s === "default" || s === "0") return 0;
	const name = own.find((k) => TEXT[k].toLowerCase() === s);
	if (name) return byteOf(own, name);
	// the names an earlier export or another radio's has, and a bare byte: High at most
	const std = { min: 1, mid: 6, medium: 6, max: 10 }[s];
	if (std) return importedPower(std, features);
	const n = Number(s);
	if (!Number.isInteger(n) || n < 1 || n > 10) return null;
	return powerByte(Math.min(powerLevel(n, own.length), own.indexOf("high")), own.length);
}

export const ownPowerWords = (features) => ["Default", ...ownPowers(features).map((k) => TEXT[k])].join(", ");
