// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The open-firmware codeplug's records (docs/spec/open-firmware-cps.md 7.2-7.3), decoded into plain objects and
// encoded back. An encoder writes only the fields it owns onto the record as stored, so vendor bytes and flags no
// field covers survive an edit. Addresses are image addresses (image.js). References between records (a channel's
// contact, a zone's channels) are 1-based numbers here; model.js turns them into objects.

import { EE, FL } from "./image.js?v=90ee60945b";
import { crc32 } from "../flasher/bytes.js?v=90ee60945b";
import { DATA_BYTES as FONT_BYTES } from "./font.js?v=90ee60945b";
import {
	getFreq, putFreq, getBcdId, putBcdId, getTone, putTone, getName, putName, getCoord, coordBytes, u16, put16,
} from "./fields.js?v=90ee60945b";
import { decodeArea, getKey, getRecord, sameRecord, recordValid, putKeys, keyValid, KEYS, RECORD_KEYS, getValue, setValue, deleteValue, dedupe, putArea, getMenuKeys, putMenuKeys } from "./kv.js?v=90ee60945b";
import { THEME_KEY, decodeTheme, encodeTheme, sameTheme, themeValid } from "../editor/themes.js?v=90ee60945b";

export const LIMITS = {
	channels: 1024, zones: 68, zoneChannels: 80, contacts: 1024, rxLists: 76, rxListContacts: 32,
	dtmfContacts: 63, aprs: 8, name: 16, radioName: 8, bootText: 16, aprsName: 8, aprsComment: 23, dtmfCode: 16,
};

// --- Layout ---

export const CH_SIZE = 56;
const CH_PER_BANK = 128;
const BANK0 = EE + 0x3780;
const BANK1 = FL + 0x7B1B0;
const BANK_STRIDE = 16 + CH_PER_BANK * CH_SIZE;

export const bankBitmap = (bank) => (bank === 0 ? BANK0 : BANK1 + (bank - 1) * BANK_STRIDE);
export const channelAddr = (n) => bankBitmap(Math.floor((n - 1) / CH_PER_BANK)) + 16 + ((n - 1) % CH_PER_BANK) * CH_SIZE;

export const GENERAL = EE + 0x00E0;
export const GENERAL_SIZE = 0x28;
export const DTMF_CONTACTS = EE + 0x2F88;
export const APRS_BASE = EE + 0x1588;
export const LUCZ = EE + 0x6000;
export const BOOT_TEXT = EE + 0x7540;
// The quick-key slots (open-firmware-cps.md 7.2): RadioFoundry's side key assignment (core/input/keyassign.h): slot 0
// the marker, slot 1 + k role k, its press in the low byte and its long press in the high byte (layout 2). Layout 1
// (marker 0x4B01: slot 1 + 2k the press, 2 + 2k the long press, three roles) reads as layout 2
export const QUICK_KEYS = EE + 0x7524;
export const KEY_ROLES = 9;
const KEYS_MARKER = 0x4B02, KEYS_MARKER_V1 = 0x4B01;
// The boot picture (codeplug.h CODEPLUG_BOOT_IMAGE): "BIMG", width, height, format 1 (RGB565 LE), version 1, 2 bytes,
// the pixels' CRC-32; then the pixels
export const BOOT_IMG = FL + 0x2000;
export const BOOT_IMG_MAX = 160 * 128;
// The background picture (codeplug.h CODEPLUG_BG_IMAGE): the boot picture's format, always 160 x 114
export const BG_IMG = FL + 0x20000;
export const BG_W = 160, BG_H = 114;
// The user's own font (flash image 0x29000): "RVFN", version 1, the sizes, the CRC-32 of the glyph data, the data
export const FONT_AT = FL + 0x29000;
export const VFO = [EE + 0x7590, EE + 0x75C8];
export const ZONE_BITMAP = EE + 0x8010;
export const ZONE_DATA = EE + 0x8030;
export const ZONE_LAYOUT = EE + 0x806F;
export const ZONE_RECORD = 0xB0;
export const CONTACTS = FL + 0x87620;
export const CONTACT_SIZE = 24;
export const LIST_COUNTS = FL + 0x8D620;
export const LISTS = FL + 0x8D6A0;
export const LIST_SIZE = 80;

// --- Channels (7.3.3) ---

// Power byte: 0 = the radio's master power, n = level n - 1. qdmr's names for the levels it writes
export const POWER_NAMES = { 0: "Default", 1: "Min", 3: "Low", 6: "Mid", 9: "High", 10: "Max" };

export function blankChannel() {
	const r = new Uint8Array(CH_SIZE);
	r.fill(0xFF, 0, 16);
	put16(r, 0x20, 0xFFFF);
	put16(r, 0x22, 0xFFFF);
	r[0x28] = 0x16;		// the vendor defaults the per-channel DMR ID bytes replaced
	return r;
}

// A record, or null if its frequencies don't decode (an erased or broken record)
export function decodeChannel(r) {
	const rxHz = getFreq(r, 0x10), txHz = getFreq(r, 0x14);
	if (rxHz === null || txHz === null) return null;
	const l1 = r[0x26], f1 = r[0x30], f4 = r[0x33];
	const hasLoc = (l1 & 0x08) !== 0;
	return {
		name: getName(r, 0, 16),
		rxHz, txHz,
		mode: r[0x18] === 1 ? "dmr" : "fm",
		power: r[0x19],
		tot: r[0x1B] * 15,
		rxTone: getTone(r, 0x20),
		txTone: getTone(r, 0x22),
		bw: f4 & 0x02 ? 25 : 12.5,
		rxOnly: (f4 & 0x04) !== 0,
		allSkip: (f4 & 0x10) !== 0,
		zoneSkip: (f4 & 0x20) !== 0,
		vox: (f4 & 0x40) !== 0,
		squelch: r[0x37] <= 21 ? r[0x37] : 10,
		colorCode: r[0x2C] & 0x0F,
		timeslot: r[0x31] & 0x40 ? 2 : 1,
		contact: u16(r, 0x2E),
		rxList: r[0x2B],
		aprs: r[0x2D],
		dmrId: l1 & 0x80 ? (r[0x27] << 16) | (r[0x28] << 8) | r[0x29] : 0,
		noBeep: (l1 & 0x40) !== 0,
		noEco: (l1 & 0x20) !== 0,
		dmo: (l1 & 0x04) !== 0,
		roam: (l1 & 0x01) !== 0,
		aliasTs1: f1 & 0x03,
		aliasTs2: (f1 >> 2) & 0x03,
		useLocation: hasLoc,
		lat: getCoord(r[0x1D], r[0x1C], r[0x1A]),
		lon: getCoord(r[0x24], r[0x1F], r[0x1E]),
		sfr: (l1 & 0x02) !== 0,
		sfrA: r[0x25],
		sfrB: r[0x2A] & ~0x70,
		toneBurst: r[0x2A] !== 0xFF && (r[0x2A] & 0x40) !== 0,	// FM: SFR byte B bit 6, read without the SFR flag (7.3.3); 0xFF = not set
		acceptBadCrc: (r[0x2A] & 0x30) === 0x20,	// SFR byte B bits 5-4 = 2 (7.3.3); 0xFF and 0xBF read as off
	};
}

// Write a channel's fields onto its stored record r (a blank one if r doesn't decode); r is changed in place
export function encodeChannel(c, r) {
	if (getFreq(r, 0x10) === null) r.set(blankChannel());
	putName(r, 0, 16, c.name);
	putFreq(r, 0x10, c.rxHz);
	putFreq(r, 0x14, c.txHz);
	r[0x18] = c.mode === "dmr" ? 1 : 0;
	r[0x19] = clamp(c.power, 0, 255);
	r[0x1B] = clamp(Math.ceil((c.tot || 0) / 15), 0, 255);
	putTone(r, 0x20, c.rxTone);
	putTone(r, 0x22, c.txTone);
	r[0x33] = (r[0x33] & ~0x76) | (c.bw === 25 ? 0x02 : 0) | (c.rxOnly ? 0x04 : 0) | (c.allSkip ? 0x10 : 0) |
		(c.zoneSkip ? 0x20 : 0) | (c.vox ? 0x40 : 0);
	r[0x37] = clamp(c.squelch, 0, 21);
	r[0x2C] = (r[0x2C] & 0xF0) | (c.colorCode & 0x0F);
	r[0x31] = (r[0x31] & ~0x40) | (c.timeslot === 2 ? 0x40 : 0);
	put16(r, 0x2E, c.contact || 0);
	r[0x2B] = clamp(c.rxList || 0, 0, 255);
	r[0x2D] = clamp(c.aprs || 0, 0, 255);
	r[0x26] = (r[0x26] & ~0xEF) | (c.dmrId ? 0x80 : 0) | (c.noBeep ? 0x40 : 0) | (c.noEco ? 0x20 : 0) |
		(c.useLocation ? 0x08 : 0) | (c.dmo ? 0x04 : 0) | (c.sfr ? 0x02 : 0) | (c.roam ? 0x01 : 0);
	if (c.dmrId) {
		r[0x27] = (c.dmrId >> 16) & 0xFF;
		r[0x28] = (c.dmrId >> 8) & 0xFF;
		r[0x29] = c.dmrId & 0xFF;
	} else if (r[0x27] !== 0x00 || r[0x28] !== 0x16 || r[0x29] !== 0x00) {
		r[0x27] = 0x00;
		r[0x28] = 0x16;
		r[0x29] = 0x00;
	}
	r[0x30] = (r[0x30] & ~0x0F) | (c.aliasTs1 & 3) | ((c.aliasTs2 & 3) << 2);
	// Location bytes only when they change, so a record whose location bytes hold something else keeps them
	const old = { lat: getCoord(r[0x1D], r[0x1C], r[0x1A]), lon: getCoord(r[0x24], r[0x1F], r[0x1E]) };
	if (Math.abs(old.lat - (c.lat || 0)) > 0.00005 || Math.abs(old.lon - (c.lon || 0)) > 0.00005) {
		const [ah, am, al] = coordBytes(c.lat || 0);
		const [oh, om, ol] = coordBytes(c.lon || 0);
		r[0x1D] = ah; r[0x1C] = am; r[0x1A] = al;
		r[0x24] = oh; r[0x1F] = om; r[0x1E] = ol;
	}
	r[0x25] = c.sfrA & 0xFF;
	r[0x2A] = (c.sfrB & 0x8F) | (c.toneBurst ? 0x40 : 0) | (c.acceptBadCrc ? 0x20 : 0);	// bits 5-4 always written: never 0xFF
	return r;
}

function clamp(v, lo, hi) {
	v = Math.round(Number(v) || 0);
	return v < lo ? lo : v > hi ? hi : v;
}

// --- Zones (7.2, 7.3.4) ---

export function zoneLayout(b) {
	return b[ZONE_LAYOUT] <= 0x04 ? 80 : 16;
}

export function decodeZone(r, per) {
	const out = { name: getName(r, 0, 16), channels: [] };
	for (let i = 0; i < per; i++) {
		const n = u16(r, 16 + 2 * i);
		if (n === 0) break;
		out.channels.push(n);
	}
	return out;
}

// The 80-channel layout: name, channel numbers, zeros after the last
export function encodeZone(z, r) {
	r.fill(0, 0, ZONE_RECORD);
	putName(r, 0, 16, z.name);
	z.channels.slice(0, 80).forEach((n, i) => put16(r, 16 + 2 * i, n));
	return r;
}

// --- Contacts (7.3.5) ---

export const CALL_TYPES = ["group", "private", "all"];

export function decodeContact(r) {
	if (r[0] === 0xFF || r[0x14] > 2) return null;
	const type = CALL_TYPES[r[0x14]];
	const id = type === "all" ? 0xFFFFFF : getBcdId(r, 0x10);
	if (!id) return null;
	const ts = r[0x17] !== 0xFF && (r[0x17] & 1) === 0 ? (r[0x17] & 2 ? 2 : 1) : 0;
	return { name: getName(r, 0, 16), id, type, timeslot: ts };
}

export function encodeContact(c, r) {
	const was = decodeContact(r);
	putName(r, 0, 16, c.name);
	putBcdId(r, 0x10, c.type === "all" ? 0xFFFFFF : c.id);
	r[0x14] = CALL_TYPES.indexOf(c.type);
	if (!was) {
		r[0x15] = 0;
		r[0x16] = 0;
	}
	if (!was || was.timeslot !== c.timeslot) r[0x17] = c.timeslot ? (c.timeslot - 1) << 1 : 0x01;
	return r;
}

// --- RX group lists (7.3.6) ---

export function decodeList(r, count) {
	const out = { name: getName(r, 0, 16), contacts: [] };
	for (let i = 0; i < Math.min(count - 1, 32); i++) {
		const c = u16(r, 16 + 2 * i);
		if (c === 0 || c > 1024) break;
		out.contacts.push(c);
	}
	return out;
}

export function encodeList(l, r) {
	r.fill(0, 0, LIST_SIZE);
	putName(r, 0, 16, l.name);
	l.contacts.slice(0, 32).forEach((n, i) => put16(r, 16 + 2 * i, n));
	return r;
}

// --- DTMF contacts (7.3.7) ---

const DTMF = "0123456789ABCD*#";

export function decodeDtmf(r) {
	if (r[0] === 0xFF || r[0] === 0x00) return null;
	let code = "";
	for (let i = 16; i < 32 && r[i] < 16; i++) code += DTMF[r[i]];
	return { name: getName(r, 0, 16), code };
}

export function encodeDtmf(d, r) {
	putName(r, 0, 16, d.name);
	r.fill(0xFF, 16, 32);
	const code = String(d.code || "").toUpperCase();
	let n = 0;
	for (const ch of code) {
		const v = DTMF.indexOf(ch);
		if (v >= 0 && n < 16) r[16 + n++] = v;
	}
	return r;
}

export const validDtmf = (code) => /^[0-9A-D*#]{1,16}$/i.test(String(code || ""));

// --- APRS configurations (7.3.8) ---

export const APRS_SIZE = 0x40;
const APRS_MAGIC = 0x4153;

function getPath(r, off) {
	const call = getName(r, off, 6).replace(/ +$/, "");
	if (!call) return "";
	const ssid = r[off + 6];
	return ssid >= 1 && ssid <= 15 ? `${call}-${ssid}` : call;
}

function putPath(r, off, text) {
	const [call, ssid] = String(text || "").toUpperCase().split("-");
	r.fill(0x20, off, off + 6);
	for (let i = 0; i < 6 && i < call.length; i++) r[off + i] = call.charCodeAt(i) & 0x7F;
	const s = Number(ssid);
	r[off + 6] = s >= 1 && s <= 15 ? s : 0;
}

export function decodeAprs(r) {
	const magic = u16(r, 0x3E);
	if (r[0] === 0xFF || r[0] === 0x00 || (magic !== APRS_MAGIC && magic !== APRS_MAGIC - 1)) return null;
	const flags = r[0x3D];
	const amb = magic === APRS_MAGIC ? flags >> 5 : (flags >> 4) & 7;
	return {
		name: getName(r, 0, 8),
		ssid: r[0x08] <= 15 ? r[0x08] : 0,
		lat: getCoord(r[0x09], r[0x0A], r[0x0B]),
		lon: getCoord(r[0x0C], r[0x0D], r[0x0E]),
		path1: getPath(r, 0x0F),
		path2: getPath(r, 0x16),
		symTable: String.fromCharCode(r[0x1D]),
		symCode: String.fromCharCode(r[0x1E]),
		comment: getName(r, 0x1F, 23),
		txHz: getFreq(r, 0x37) || 0,
		baud300: (flags & 0x01) !== 0,
		useFixed: (flags & 0x02) !== 0,
		qsy: (flags & 0x04) !== 0,
		silent: (flags & 0x08) !== 0,
		ambiguity: Math.min(amb, 4),
	};
}

export function encodeAprs(a, r) {
	const was = decodeAprs(r);
	if (!was) r.fill(0);
	putName(r, 0, 8, a.name);
	r[0x08] = a.ssid & 0x0F;
	if (!was || was.lat !== a.lat || was.lon !== a.lon) {
		r.set(coordBytes(a.lat), 0x09);
		r.set(coordBytes(a.lon), 0x0C);
	}
	if (!was || was.path1 !== a.path1) putPath(r, 0x0F, a.path1);
	if (!was || was.path2 !== a.path2) putPath(r, 0x16, a.path2);
	r[0x1D] = (a.symTable || "/").charCodeAt(0) & 0xFF;
	r[0x1E] = (a.symCode || ">").charCodeAt(0) & 0xFF;
	if (!was || was.comment !== a.comment) putName(r, 0x1F, 24, a.comment);
	if (a.txHz) putFreq(r, 0x37, a.txHz);
	else r.fill(0, 0x37, 0x3B);
	// Always the current layout: an old (0x4152) record is upgraded, as the firmware does
	r[0x3D] = (a.baud300 ? 1 : 0) | (a.useFixed ? 2 : 0) | (a.qsy ? 4 : 0) | (a.silent ? 8 : 0) | ((a.ambiguity & 7) << 5);
	put16(r, 0x3E, APRS_MAGIC);
	return r;
}

// --- General settings, boot text (7.3.2, 7.2), the settings area's keys (codeplug-settings.md) ---

// The settings area's keys (kv.js KEYS; arsServer, ipGateway: DMR IDs, 0 = off; the Settings > Sound tones: true on,
// false off) are fields too: null when the key is absent (the radio keeps its own setting)
// The side keys: [{press, hold}] a role each (keyfn_t, 0 Default), all Default without a marker (another firmware's)
export function decodeSideKeys(b) {
	const slot = (i) => (QUICK_KEYS + 2 * i + 1 < b.length ? b[QUICK_KEYS + 2 * i] | (b[QUICK_KEYS + 2 * i + 1] << 8) : 0);
	const m = slot(0);
	return Array.from({ length: KEY_ROLES }, (_, k) => {
		if (m === KEYS_MARKER) return { press: slot(1 + k) & 0xFF, hold: slot(1 + k) >> 8 };
		if (m === KEYS_MARKER_V1 && k < 3) return { press: slot(1 + 2 * k) & 0xFF, hold: slot(2 + 2 * k) & 0xFF };
		return { press: 0, hold: 0 };
	});
}

function encodeSideKeys(keys, b) {
	const put = (i, v) => {
		b[QUICK_KEYS + 2 * i] = v & 0xFF;
		b[QUICK_KEYS + 2 * i + 1] = (v >> 8) & 0xFF;
	};
	put(0, KEYS_MARKER);
	for (let k = 0; k < KEY_ROLES; k++) put(1 + k, (keys[k]?.press ?? 0) | ((keys[k]?.hold ?? 0) << 8));
}

// The boot picture: {w, h, px} (px: the RGB565 pixels' bytes, little endian), null without a valid one
export function decodeBootImage(b, at = BOOT_IMG) {
	if (b.length < at + 16 || String.fromCharCode(...b.subarray(at, at + 4)) !== "BIMG" || b[at + 8] !== 1) return null;
	const w = b[at + 4] | (b[at + 5] << 8), h = b[at + 6] | (b[at + 7] << 8);
	if (!w || !h || w * h > BOOT_IMG_MAX || b.length < at + 16 + w * h * 2) return null;
	const px = b.slice(at + 16, at + 16 + w * h * 2);
	const want = (b[at + 12] | (b[at + 13] << 8) | (b[at + 14] << 16) | (b[at + 15] << 24)) >>> 0;
	return crc32(px) >>> 0 === want ? { w, h, px } : null;
}

export function decodeFont(b) {
	const at = FONT_AT;
	if (b.length < at + 16 + FONT_BYTES || String.fromCharCode(...b.subarray(at, at + 4)) !== "RVFN" || b[at + 4] !== 1) return null;
	const data = b.slice(at + 16, at + 16 + FONT_BYTES);
	const want = (b[at + 8] | (b[at + 9] << 8) | (b[at + 10] << 16) | (b[at + 11] << 24)) >>> 0;
	return crc32(data) >>> 0 === want && (b[at + 5] & 0x0F) ? { sizes: b[at + 5] & 0x0F, data } : null;
}

function encodeFont(font, b) {
	if (b.length < FONT_AT + 16 + FONT_BYTES) return;
	if (!font) {
		b.fill(0xFF, FONT_AT, FONT_AT + 16);
		return;
	}
	const crc = crc32(font.data) >>> 0;
	b.set([0x52, 0x56, 0x46, 0x4E, 1, font.sizes, 0, 0, crc & 0xFF, (crc >>> 8) & 0xFF, (crc >>> 16) & 0xFF, crc >>> 24, 0, 0, 0, 0], FONT_AT);
	b.set(font.data, FONT_AT + 16);
}

const sameFont = (x, y) => (x === y) || (!!x && !!y && x.sizes === y.sizes && x.data.every((v, i) => v === y.data[i]));

function encodeBootImage(img, b, at = BOOT_IMG) {
	if (!img) {
		b.fill(0xFF, at, at + 16);	// the header gone: no picture
		return;
	}
	const crc = crc32(img.px) >>> 0;
	b.set([0x42, 0x49, 0x4D, 0x47, img.w & 0xFF, img.w >> 8, img.h & 0xFF, img.h >> 8, 1, 1, 0, 0,
		crc & 0xFF, (crc >>> 8) & 0xFF, (crc >>> 16) & 0xFF, crc >>> 24], at);
	b.set(img.px, at + 16);
}

const samePixels = (x, y) => (x === y) || (!!x && !!y && x.w === y.w && x.h === y.h && x.px.length === y.px.length && x.px.every((v, i) => v === y.px[i]));

// The APRS beacon alerts' mute list (core/codeplug/codeplug_kv.h CODEPLUG_KEY_APRS_MUTE): up to 16 callsigns of 10
// bytes, NUL padded. "N0CALL" mutes every SSID of N0CALL, "N0CALL-7" that one
export const MUTE_KEY = 0x001E;
export const MUTE_MAX = 16;
const MUTE_LEN = 10;
const MUTE_CALL = /^[A-Z0-9]{1,6}(-(1[0-5]|[1-9]))?$/;
export function muteCalls(text) {
	return String(text ?? "").toUpperCase().split(/[\s,;]+/).filter(Boolean);
}
export function muteListValid(text) {
	const calls = muteCalls(text);
	return calls.length <= MUTE_MAX && calls.every((c) => MUTE_CALL.test(c));
}
// The message composer's quick replies (key 0x001F): up to 6 texts of 32 bytes, NUL padded, printable ASCII. The
// editor keeps them as quickReply1..6; all empty: the record goes, and the radio offers its built-in replies
export const QUICK_KEY = 0x001F;
export const QUICK_MAX = 6;
export const QUICK_LEN = 32;
export const QUICK_NAMES = Array.from({ length: QUICK_MAX }, (_, i) => `quickReply${i + 1}`);
export function quickReplyValid(text) {
	return String(text ?? "").length <= QUICK_LEN && /^[\x20-\x7e]*$/.test(String(text ?? ""));
}
function decodeQuickReplies(v) {
	const out = Object.fromEntries(QUICK_NAMES.map((n) => [n, ""]));
	for (let i = 0; v && i < QUICK_MAX && (i + 1) * QUICK_LEN <= v.length; i++)
		out[QUICK_NAMES[i]] = String.fromCharCode(...v.slice(i * QUICK_LEN, (i + 1) * QUICK_LEN)).replace(/\0.*$/s, "");
	return out;
}
function encodeQuickReplies(s) {
	const texts = QUICK_NAMES.map((n) => String(s[n] ?? "").trim()).filter(Boolean);
	const b = new Uint8Array(texts.length * QUICK_LEN);
	texts.forEach((t, i) => [...t].slice(0, QUICK_LEN).forEach((ch, j) => (b[i * QUICK_LEN + j] = ch.charCodeAt(0))));
	return b;
}

// FM Radio's presets (key 0x0022, core/codeplug/codeplug_kv.h CODEPLUG_KEY_FM_PRESETS): up to 20, each the frequency
// in 10 kHz (u16 LE, 6400..10800) and a name of 10 bytes (NUL padded, printable ASCII). The editor keeps them as
// fmPresets, [{mhz: "98.5", name}] in the radio's order; none: the record goes
export const FMP_KEY = 0x0022;
export const FMP_MAX = 20;
export const FMP_NAME = 10;
export const fmpMhzValid = (m) => /^\d{2,3}(\.\d{1,2})?$/.test(String(m ?? "")) && Number(m) >= 88 && Number(m) <= 108 &&
	Math.round(Number(m) * 100) % 10 === 0;	// FM Radio tunes the 100 kHz points
export const fmpNameValid = (n) => String(n ?? "").length <= FMP_NAME && /^[\x20-\x7e]*$/.test(String(n ?? ""));
export const fmPresetsValid = (list) => Array.isArray(list) && list.length <= FMP_MAX &&
	list.every((p) => fmpMhzValid(p.mhz) && fmpNameValid(p.name));
const mhzText = (k10) => {
	const s = (k10 / 100).toFixed(2);
	return s.endsWith("0") ? s.slice(0, -1) : s;
};
function decodeFmPresets(v) {
	const out = [];
	for (let i = 0; v && (i + 1) * 12 <= v.length && i < FMP_MAX; i++) {
		const k10 = v[i * 12] | (v[i * 12 + 1] << 8);
		if (k10 < 6400 || k10 > 10800) break;
		out.push({ mhz: mhzText(k10), name: String.fromCharCode(...v.slice(i * 12 + 2, i * 12 + 12)).replace(/\0.*$/s, "") });
	}
	return out;
}
function encodeFmPresets(list) {
	const b = new Uint8Array(list.length * 12);
	list.forEach((p, i) => {
		const k10 = Math.round(Number(p.mhz) * 100);
		b[i * 12] = k10 & 0xFF;
		b[i * 12 + 1] = k10 >> 8;
		[...p.name].slice(0, FMP_NAME).forEach((ch, j) => (b[i * 12 + 2 + j] = ch.charCodeAt(0)));
	});
	return b;
}

// The quick menu's tiles 1..9 (key 0x0021, core/codeplug/codeplug_kv.h CODEPLUG_KEY_QUICK_TILES): a byte each, the
// firmware's UI_QFN_* (core/ui/ui_screens.h), 0 the radio's default tile there. Absent: all default
export const QTILES_KEY = 0x0021;
export const QTILES = 9;
export const QFN_COUNT = 17;
export function decodeQuickTiles(v) {
	return Array.from({ length: QTILES }, (_, i) => (v && i < v.length && v[i] < QFN_COUNT ? v[i] : 0));
}
export const quickTilesValid = (a) => Array.isArray(a) && a.length === QTILES && a.every((f) => Number.isInteger(f) && f >= 0 && f < QFN_COUNT);

// APRS contacts (key 0x0020): up to 16 entries of a callsign (10 bytes) and a name (14 bytes), NUL padded, printable
// ASCII. The editor keeps them as aprsContacts, [{call, name}] in the radio's order; none: the record goes
export const CONTACTS_KEY = 0x0020;
export const CONTACTS_MAX = 16;
export const CONTACT_CALL = 10;
export const CONTACT_NAME = 14;
const CONTACT_CALL_RE = /^[A-Z0-9]{1,6}(-(1[0-5]|[1-9]))?$/;
export function contactCallValid(call) { return CONTACT_CALL_RE.test(String(call ?? "")); }
export function contactNameValid(name) {
	const n = String(name ?? "");
	return n.length <= CONTACT_NAME && /^[\x20-\x7e]*$/.test(n);
}
export function contactsValid(list) {
	return Array.isArray(list) && list.length <= CONTACTS_MAX &&
		list.every((c) => contactCallValid(c.call) && contactNameValid(c.name));
}
function decodeContacts(v) {
	const out = [];
	const one = CONTACT_CALL + CONTACT_NAME;
	const field = (a, b) => String.fromCharCode(...v.slice(a, b)).replace(/\0.*$/s, "");
	for (let i = 0; v && (i + 1) * one <= v.length && i < CONTACTS_MAX; i++) {
		const call = field(i * one, i * one + CONTACT_CALL);
		if (call) out.push({ call, name: field(i * one + CONTACT_CALL, (i + 1) * one) });
	}
	return out;
}
function encodeContacts(list) {
	const one = CONTACT_CALL + CONTACT_NAME;
	const b = new Uint8Array(list.length * one);
	list.forEach((c, i) => {
		[...c.call].forEach((ch, j) => (b[i * one + j] = ch.charCodeAt(0)));
		[...c.name].slice(0, CONTACT_NAME).forEach((ch, j) => (b[i * one + CONTACT_CALL + j] = ch.charCodeAt(0)));
	});
	return b;
}
const sameContacts = (a, b) => JSON.stringify(a ?? []) === JSON.stringify(b ?? []);

function decodeMuteList(v) {
	if (!v) return "";
	const calls = [];
	for (let i = 0; i + MUTE_LEN <= v.length; i += MUTE_LEN) {
		const c = String.fromCharCode(...v.slice(i, i + MUTE_LEN)).replace(/\0.*$/s, "");
		if (c) calls.push(c);
	}
	return calls.join(", ");
}
function encodeMuteList(text) {
	const calls = [...new Set(muteCalls(text))];
	const b = new Uint8Array(calls.length * MUTE_LEN);
	calls.forEach((c, i) => [...c].forEach((ch, j) => (b[i * MUTE_LEN + j] = ch.charCodeAt(0))));
	return b;
}

export function decodeGeneral(b) {
	const g = b.subarray(GENERAL, GENERAL + GENERAL_SIZE);
	const kv = decodeArea(b).entries;
	return {
		radioName: getName(g, 0, 8),
		dmrId: getBcdId(g, 8),
		groupHang: g[0x18] === 0xFF ? 0 : g[0x18],
		privateHang: g[0x19] === 0xFF ? 0 : g[0x19],
		bootLine1: getName(b, BOOT_TEXT, 16),
		bootLine2: getName(b, BOOT_TEXT + 16, 16),
		...Object.fromEntries(KEYS.map((row) => [row.name, getKey(kv, row)])),
		...Object.fromEntries(RECORD_KEYS.map((row) => [row.name, getRecord(kv, row)])),
		sideKeys: decodeSideKeys(b),
		bootImage: decodeBootImage(b),
		bgImage: decodeBootImage(b, BG_IMG),
		customFont: decodeFont(b),
		// the Custom theme's record (editor/themes.js), null when absent
		customTheme: decodeTheme(getValue(kv, THEME_KEY)),
		// the beacon alerts' mute list (key 0x001E: 10-byte NUL padded callsigns) as "N0CALL, N0CALL-7"
		aprsMute: decodeMuteList(getValue(kv, MUTE_KEY)),
		// the composer's quick replies (key 0x001F) as quickReply1..6, "" where unset
		...decodeQuickReplies(getValue(kv, QUICK_KEY)),
		// APRS contacts (key 0x0020): [{call, name}]
		aprsContacts: decodeContacts(getValue(kv, CONTACTS_KEY)),
		// the quick menu's tiles (key 0x0021): [9 functions], 0 the default
		quickTiles: decodeQuickTiles(getValue(kv, QTILES_KEY)),
		// FM Radio's presets (key 0x0022): [{mhz, name}]
		fmPresets: decodeFmPresets(getValue(kv, FMP_KEY)),
		// the radio's other Settings rows (kv.js getMenuKeys): {key: value}
		menuKeys: getMenuKeys(kv),
	};
}

export function encodeGeneral(s, b) {
	const was = decodeGeneral(b);
	const g = b.subarray(GENERAL, GENERAL + GENERAL_SIZE);
	if (was.radioName !== s.radioName) putName(g, 0, 8, s.radioName);
	if (was.dmrId !== s.dmrId) {
		if (s.dmrId) putBcdId(g, 8, s.dmrId);
		else g.fill(0xFF, 8, 12);
	}
	if (was.groupHang !== s.groupHang) g[0x18] = s.groupHang & 0xFF;
	if (was.privateHang !== s.privateHang) g[0x19] = s.privateHang & 0xFF;
	if (was.bootLine1 !== s.bootLine1) putName(b, BOOT_TEXT, 16, s.bootLine1);
	if (was.bootLine2 !== s.bootLine2) putName(b, BOOT_TEXT + 16, 16, s.bootLine2);
	if (s.sideKeys && JSON.stringify(was.sideKeys) !== JSON.stringify(s.sideKeys)) encodeSideKeys(s.sideKeys, b);
	if (s.bootImage !== undefined && !samePixels(was.bootImage, s.bootImage)) encodeBootImage(s.bootImage, b);
	if (s.bgImage !== undefined && !samePixels(was.bgImage, s.bgImage)) encodeBootImage(s.bgImage, b, BG_IMG);
	if (s.customFont !== undefined && !sameFont(was.customFont, s.customFont)) encodeFont(s.customFont, b);
	// the settings area only when one of its keys changed; an area of a newer version is never written (model.js
	// validate() warns), nor is a value out of range (validate()'s error)
	const vals = {};
	for (const row of KEYS) {
		const v = s[row.name] ?? null;
		if (was[row.name] !== v && (v === null || keyValid(row, v))) vals[row.name] = v;
	}
	for (const row of RECORD_KEYS) {
		const v = s[row.name] ?? null;
		if (!sameRecord(was[row.name], v) && (v === null || recordValid(row, v))) vals[row.name] = v;
	}
	if (Object.keys(vals).length) putKeys(b, vals);
	if (s.aprsMute !== undefined && (was.aprsMute ?? "") !== s.aprsMute && muteListValid(s.aprsMute)) {
		const area = decodeArea(b);
		if (area.state !== "newer") {
			const entries = dedupe(area.entries);
			const bytes = encodeMuteList(s.aprsMute);
			putArea(b, bytes.length ? setValue(entries, MUTE_KEY, bytes) : deleteValue(entries, MUTE_KEY));
		}
	}
	if (QUICK_NAMES.some((n) => s[n] !== undefined && (was[n] ?? "") !== (s[n] ?? "")) &&
	    QUICK_NAMES.every((n) => quickReplyValid(s[n]))) {
		const area = decodeArea(b);
		if (area.state !== "newer") {
			const entries = dedupe(area.entries);
			const bytes = encodeQuickReplies(s);
			putArea(b, bytes.length ? setValue(entries, QUICK_KEY, bytes) : deleteValue(entries, QUICK_KEY));
		}
	}
	if (s.aprsContacts !== undefined && !sameContacts(was.aprsContacts, s.aprsContacts) && contactsValid(s.aprsContacts)) {
		const area = decodeArea(b);
		if (area.state !== "newer") {
			const entries = dedupe(area.entries);
			const bytes = encodeContacts(s.aprsContacts);
			putArea(b, bytes.length ? setValue(entries, CONTACTS_KEY, bytes) : deleteValue(entries, CONTACTS_KEY));
		}
	}
	if (s.fmPresets !== undefined && !sameContacts(was.fmPresets, s.fmPresets) && fmPresetsValid(s.fmPresets)) {
		const area = decodeArea(b);
		if (area.state !== "newer") {
			const entries = dedupe(area.entries);
			const bytes = encodeFmPresets(s.fmPresets);
			putArea(b, bytes.length ? setValue(entries, FMP_KEY, bytes) : deleteValue(entries, FMP_KEY));
		}
	}
	if (s.quickTiles !== undefined && quickTilesValid(s.quickTiles) && s.quickTiles.some((f, i) => f !== was.quickTiles[i])) {
		const area = decodeArea(b);
		if (area.state !== "newer") {
			const entries = dedupe(area.entries);
			putArea(b, s.quickTiles.some((f) => f) ? setValue(entries, QTILES_KEY, Uint8Array.from(s.quickTiles)) : deleteValue(entries, QTILES_KEY));
		}
	}
	if (s.menuKeys !== undefined) {
		const now = s.menuKeys || {}, then = was.menuKeys || {};
		const diff = {};
		for (const k of new Set([...Object.keys(now), ...Object.keys(then)])) {
			const v = now[k] ?? null;
			if ((then[k] ?? null) !== v && (v === null || Number.isInteger(v))) diff[k] = v;
		}
		const area = decodeArea(b);
		if (Object.keys(diff).length && area.state !== "newer") putArea(b, putMenuKeys(area.entries, diff));
	}
	if (s.customTheme !== undefined && !sameTheme(was.customTheme, s.customTheme) && (s.customTheme === null || themeValid(s.customTheme))) {
		const area = decodeArea(b);
		if (area.state !== "newer") {
			const entries = dedupe(area.entries);
			putArea(b, s.customTheme === null ? deleteValue(entries, THEME_KEY) : setValue(entries, THEME_KEY, encodeTheme(s.customTheme)));
		}
	}
}
