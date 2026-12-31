// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The factory CPS's JSON export of an Ailunce HA2 (its File > Export: "HA2_ChannelData", "HA2_ZoneData", ...) into the
// editing model, as tools/ha2_import.py does: stock channel N (0-based) becomes channel N + 1. The channels, the zones
// and the radio's name (the first radio alias, else the APRS callsign) come over. Notes use qdmr.js's codes.

import { followListen, newChannel } from "./model.js?v=f941bb5e84";
import { LIMITS } from "./records.js?v=f941bb5e84";
import { parseTone } from "./fields.js?v=f941bb5e84";

export const HA2_CPS = "ailunce-ha2-cps";

// Power on the ten-step scale (records.js POWER_NAMES), which the page turns into the radio's own (powers.js)
const POWER = [3, 6, 9];
const RX_ONLY_NAME = "Receive Only", ALWAYS = "Always";

// The export's object, or null when text isn't one
export function parseHa2Cps(text) {
	let o;
	try {
		o = JSON.parse(text);
	} catch {
		return null;
	}
	return o && typeof o === "object" && Array.isArray(o.HA2_ChannelData) && [undefined, null, "HA2"].includes(o.RadioType) ? o : null;
}

const clean = (s, max) => String(s ?? "").replace(/\0/g, "").trim().replace(/[^ -~]/g, "?").slice(0, max).trimEnd();
const hz = (mhz) => {
	const n = Math.round(Number(mhz) * 1e6);
	return Number.isFinite(n) && n > 0 ? n : null;
};

// A tone from its type (0 none, 1 CTCSS in tenths of a hertz, 2 DCS and 3 inverted DCS with the code's octal value) and
// its value's bits; null when the radio can't hold it
function tone(type, high, low) {
	if (!type) return "";
	const bits = `${high ?? ""}${low ?? ""}`;
	if (!/^[01]+$/.test(bits)) return null;
	const v = parseInt(bits, 2);
	if (type === 1) return parseTone((v / 10).toFixed(1));
	if (type === 2 || type === 3) return parseTone(`D${v.toString(8).padStart(3, "0")}${type === 3 ? "I" : "N"}`);
	return null;
}

function powerOf(c) {
	if (Number.isInteger(c.ChannelPower)) return POWER[c.ChannelPower] ?? POWER[2];
	return { Low: POWER[0], Middle: POWER[1], Mid: POWER[1], High: POWER[2] }[c.ChannelPowerName] ?? POWER[0];
}

// Only "Always" transmits: any other permission is one the radio doesn't have, so the channel is receive only
function rxOnly(c) {
	if (Number.isInteger(c.LaunchPermissions)) return c.LaunchPermissions !== 0;
	return (c.LaunchPermissionsName ?? RX_ONLY_NAME) !== ALWAYS;
}

// Fill the model m from the export o; returns {counts, notes}
export function importHa2Cps(m, o) {
	const notes = new Map();
	const note = (code, n = 1) => notes.set(code, (notes.get(code) || 0) + n);
	const byNumber = new Map();
	for (const c of o.HA2_ChannelData) {
		// the VFOs are numbered past the channels
		if (!Number.isInteger(c?.ChNum) || c.ChNum < 0 || c.ChNum >= LIMITS.channels || c.ChannelStatus === false) continue;
		if (c.ChannelMode) {
			note("channel_type");
			continue;
		}
		const rxHz = hz(c.ReciverFre);
		if (!rxHz) {
			note("bad_frequency");
			continue;
		}
		const number = c.ChNum + 1;
		let rxTone = tone(c.ReciverValueType, c.ReciverHighValue, c.ReciverLowValue);
		let txTone = tone(c.LaunchValueType, c.LaunchHighValue, c.LaunchLowValue);
		if (rxTone === null) rxTone = (note("bad_tone"), "");
		if (txTone === null) txTone = (note("bad_tone"), "");
		const only = rxOnly(c);
		const secs = /^\d+$/.test(String(c.LaunchTimeName ?? "")) ? Number(c.LaunchTimeName) : 0;
		byNumber.set(number, followListen(newChannel({
			number, name: clean(c.ChannelSheetName, LIMITS.name) || `CH${number}`, rxHz, txHz: hz(c.LaunchFre) ?? rxHz,
			power: powerOf(c), rxTone, txTone, rxOnly: only, tot: only ? 0 : Math.min(Math.ceil(secs / 15), 255) * 15,
			bw: c.BandWidth === 3 || c.BandWidthName === "25KHz" ? 25 : 12.5,
		})));
	}
	const channels = [...byNumber.values()].sort((a, b) => a.number - b.number);
	let zones = [];
	for (const z of o.HA2_ZoneData ?? []) {
		if (z?.AreaSheeStatus === false) continue;
		const members = (z?.AreaChannelList ?? []).map((n) => byNumber.get(n + 1)).filter(Boolean);
		if (!members.length) continue;	// the radio stores no empty zone
		if (members.length > LIMITS.zoneChannels) note("zone_cut");
		zones.push({ name: clean(z.AreaSheetName, LIMITS.name) || `Zone ${zones.length + 1}`, channels: members.slice(0, LIMITS.zoneChannels), slot: null });
	}
	if (zones.length > LIMITS.zones) {
		note("too_many_zones", zones.length - LIMITS.zones);
		zones = zones.slice(0, LIMITS.zones);
	}
	if ((o.HA2_ScanData ?? []).some((s) => s?.ScanStatus)) note("scan_lists");
	Object.assign(m, { channels, zones });
	m.general.radioName = clean(o.HA2_RadioAliasData?.[0]?.Alias || o.HA2_AnaAprs?.AprsCommon_CallsignCode, LIMITS.radioName).toUpperCase();
	return { counts: { channels: channels.length, contacts: 0, rxLists: 0, zones: zones.length }, notes: [...notes].map(([code, n]) => ({ code, n })) };
}
