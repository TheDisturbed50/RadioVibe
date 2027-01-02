// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// What the Debug page asks a running radio over the debug link (docs/spec/debuglink.md), without the page: the
// diagnostics, the state sections, the log, the screen, key presses, registers and memory, and the report
// tools/ha2_update.py --report-only writes. Everything here reads, apart from three: reading the log empties it, a key
// press does what the key does, and saving the APRS receive audio starts its recording again.

import { CMD } from "../static/js/flasher/link.js";
import { concat, le32, sleep, u16le, u32le } from "../static/js/flasher/bytes.js";
import { decodeBlock } from "../static/js/flasher/lz4.js";
import { parseSettings } from "../static/js/codeplug/menusettings.js";

const text = (b) => new TextDecoder().decode(b);
const hex = (v, n = 8) => (v >>> 0).toString(16).toUpperCase().padStart(n, "0");

// GET_VIEW's sections by number (core/debuglink/debuglink.h DL_VIEW_TABLE; site/tests/debugpage.test.mjs compares them)
export const VIEW_SECTIONS = ["core", "channel", "dmr", "dmr_call", "dmr_stats", "hotspot", "link", "features", "dmr_data",
	"storage", "dmr_ext", "dmr_data_stats", "roam", "aprs", "aprs_set", "dmr_ip", "net", "snmp", "usrp", "sfr", "tasks",
	"crash", "watchdog", "reset", "air", "net_svc", "net_link", "cps", "board", "audio", "t3", "t3_svc", "t3_roam",
	"voice_cap", "t3_msg", "t3_ra", "p25", "p25_trunk", "nxdn", "power", "dmrip", "sensors", "ysf", "ysf_rx",
	"ysf_rooms", "bt"];

// The keys the page presses: KEY's logical actions (3.4). No PTT and no side keys: nothing here keys the transmitter
export const KEYS = { up: 1, down: 2, menu: 5, exit: 6, "*": 7, "#": 8, 0: 9, 1: 10, 2: 11, 3: 12, 4: 13, 5: 14, 6: 15, 7: 16, 8: 17, 9: 18 };
const PRESS = 0, LONG = 1;
const ST_BUSY = 3;

const STATUS = { 1: "this firmware doesn't have the command. Install the latest release from the Firmware page",
	2: "the radio refused the value", 3: "the radio is busy. Try again", 4: "not available in this firmware, or nothing to read",
	7: "the radio refused: that address or action isn't allowed" };
// An error in the page's words
export const why = (e) => STATUS[e?.status] || String(e?.message || e);

// ---- the reads

export async function diag(link) {
	const lines = [];
	for (let first = 0, n = 0; n < 32; n++) {
		const r = await link.request(CMD.GET_DIAG, Uint8Array.of(first));
		const body = text(r.subarray(5));
		if (body) lines.push(...body.replace(/\n$/, "").split("\n"));
		if (r[4] === 0xFF || r[4] <= first) break;
		first = r[4];
	}
	return lines;
}

// One state section: {next, lines}, without its section= line
export async function viewSection(link, section) {
	const i = typeof section === "string" ? VIEW_SECTIONS.indexOf(section) : section;
	if (i < 0) throw new Error(`no state section "${section}". The sections: ${VIEW_SECTIONS.join(", ")}`);
	const r = await link.request(CMD.GET_VIEW, Uint8Array.of(i));
	const lines = text(r.subarray(5)).split("\n").filter(Boolean);
	const name = lines[0]?.startsWith("section=") ? lines.shift().slice(8) : VIEW_SECTIONS[i] || String(i);
	return { name, next: r[4], lines };
}

export function kv(lines) {
	const out = {};
	for (const l of lines) {
		const i = l.indexOf("=");
		if (i > 0) out[l.slice(0, i)] = l.slice(i + 1);
	}
	return out;
}

// Every section the firmware has; progress(done, about) after each
export async function viewAll(link, progress = () => {}) {
	const out = [];
	for (let i = 0; i !== 0xFF && i < 64;) {
		const s = await viewSection(link, i);
		out.push(s);
		progress(out.length, VIEW_SECTIONS.length);
		if (s.next <= i) break;
		i = s.next;
	}
	return out;
}

// A section of something this build doesn't have: its built=0 key and nothing that says otherwise
export const unbuilt = (s) => s.lines.length > 0 && s.lines.every((l) => /(^|[._])built=0$/.test(l));

// The log's lines since the last read (the radio forgets them): {dropped, lines}
export async function readLog(link) {
	let dropped = 0, body = "";
	for (let n = 0; n < 32; n++) {
		const r = await link.request(CMD.GET_LOG);
		dropped += u32le(r, 0);
		body += text(r.subarray(5));
		if (!r[4]) break;
	}
	return { dropped, lines: body.split("\n").filter(Boolean) };
}

// Every row of the radio's Settings as "group / name = value"
// A row's value as the radio shows it: a choice by its name, a number with its unit (the radio's own unit text starts
// with a space), one outside its range as "not set" (the fixed altitude's unset mark), and the time zone's quarter
// hours as a UTC offset
export function settingText(r) {
	const name = r.choices?.find(([v]) => v === r.value)?.[1];
	if (name !== undefined) return name;
	if (r.type === "number" && (r.value < r.min || r.value > r.max)) return "not set";
	if (r.type === "number" && !r.unit && r.min === -48 && r.max === 56 && /time zone/i.test(r.name)) {
		const q = Math.abs(r.value);
		return `UTC${r.value < 0 ? "-" : "+"}${Math.floor(q / 4)}:${String((q % 4) * 15).padStart(2, "0")}`;
	}
	const unit = r.unit?.trim();
	return `${r.value}${unit ? " " + unit : ""}`;
}

export async function settings(link) {
	const out = [];
	for (let from = 0, n = 0; n < 64; n++) {
		const { rows, more } = parseSettings(text(await link.request(CMD.SETTINGS, Uint8Array.of(from & 0xFF, from >> 8))));
		out.push(...rows.map((r) => `${r.group} / ${r.name} = ${settingText(r)}`));
		if (more === null || more <= from) break;
		from = more;
	}
	return out;
}

// ---- the screen (3.3, the packed form)

const HDR = 27;	// the packed reply's header, after the status byte

async function screenPass(link) {
	const parts = [];
	let have = 0, first = null, last = null;
	do {
		let r;
		try {
			r = await link.request(CMD.SCREENSHOT, concat(le32(have), Uint8Array.of(3)));
		} catch (e) {
			if (first && e.status === 2) return { whole: false };	// a new frame, shorter than this offset
			throw e;
		}
		const flags = r[26];
		last = { w: u16le(r, 0), h: u16le(r, 2), bpp: r[4], insets: [...r.subarray(6, 10)], total: u32le(r, 10), size: u32le(r, 18),
			frame: u32le(r, 22), drawing: !!(flags & 1), safe: !!(flags & 2) };
		const at = HDR + (last.bpp === 4 ? 32 : 0);
		if (!first) first = { ...last, palette: Array.from({ length: 16 }, (_, i) => (last.bpp === 4 ? u16le(r, HDR + 2 * i) : 0)) };
		else if (last.total !== first.total || last.frame !== first.frame) return { whole: false };
		if (u32le(r, 14) !== have || r.length <= at) throw new Error("the radio's screen came back incomplete. Try again");
		parts.push(r.slice(at));
		have += r.length - at;
	} while (have < first.total);
	try {
		return { info: first, fb: decodeBlock(concat(...parts), first.size), whole: !first.drawing && !last.drawing };
	} catch {
		return { whole: false };	// chunks of a frame being drawn
	}
}

// The frame buffer as RGBA pixels, the whole panel
export function pixels({ w, h, bpp, insets: [top, bottom, left, right], safe, palette }, fb) {
	const data = new Uint8ClampedArray(w * h * 4);
	const put = (x, y, c) => {
		const o = (y * w + x) * 4;
		const r = c >> 11, g = (c >> 5) & 63, b = c & 31;
		data[o] = (r << 3) | (r >> 2);
		data[o + 1] = (g << 2) | (g >> 4);
		data[o + 2] = (b << 3) | (b >> 2);
		data[o + 3] = 255;
	};
	const [x0, y0] = safe ? [left, top] : [0, 0];
	const fw = safe ? w - left - right : w, fh = safe ? h - top - bottom : h;
	if (safe) for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) put(x, y, palette[0]);
	const stride = bpp === 1 ? (fw + 7) >> 3 : bpp === 4 ? (fw + 1) >> 1 : fw * 2;
	for (let y = 0; y < fh; y++) for (let x = 0; x < fw; x++) {
		const row = y * stride;
		const c = bpp === 16 ? u16le(fb, row + 2 * x) :
			bpp === 4 ? palette[(fb[row + (x >> 1)] >> (x & 1 ? 0 : 4)) & 15] :
				(fb[row + (x >> 3)] >> (7 - (x & 7))) & 1 ? 0 : 0xFFFF;
		put(x + x0, y + y0, c);
	}
	return { w, h, data };
}

// The picture twice its size with its diagonals and curves filled in (the Scale2x rule: a corner takes its two
// neighbors' color where they agree and the opposite ones don't). No new colors, so text stays sharp
export function smooth2x({ w, h, data }) {
	const src = new Uint32Array(data.buffer, data.byteOffset, w * h), out = new Uint32Array(4 * w * h), W = 2 * w;
	for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
		const i = y * w + x, e = src[i];
		const up = y ? src[i - w] : e, down = y < h - 1 ? src[i + w] : e;
		const left = x ? src[i - 1] : e, right = x < w - 1 ? src[i + 1] : e;
		const edge = up !== down && left !== right, o = 2 * (y * W + x);
		out[o] = edge && left === up ? left : e;
		out[o + 1] = edge && right === up ? right : e;
		out[o + W] = edge && left === down ? left : e;
		out[o + W + 1] = edge && right === down ? right : e;
	}
	return { w: W, h: 2 * h, data: new Uint8ClampedArray(out.buffer) };
}

export async function screenshot(link, tries = 4) {
	let got = null;
	for (let i = 0; i < tries; i++) {
		const p = await screenPass(link);
		if (p.fb) got = p;
		if (p.whole) break;
	}
	if (!got) throw new Error("the radio's screen kept changing. Try again");
	return pixels(got.info, got.fb);
}

export async function pressKey(link, name, long = false) {
	if (!Object.hasOwn(KEYS, name)) throw new Error(`no key "${name}". The keys: ${Object.keys(KEYS).join(" ")}`);
	const req = Uint8Array.of(0, KEYS[name], long ? LONG : PRESS, 0);
	for (let i = 0; ; i++) {
		try {
			await link.request(CMD.KEY, req);
			return;
		} catch (e) {
			if (e.status !== ST_BUSY || i >= 20) throw e;	// the key before is still held
			await sleep(60);
		}
	}
}

// ---- registers and memory

// A register of the RF chip (chip 0; the radio gives them read only)
export async function rfReg(link, reg) {
	return u32le(await link.request(CMD.CHIP_REG, Uint8Array.of(0, 0, reg)), 0);
}

const FIFO = 0x5F;	// reading it takes a word out of the chip's data FIFO
export async function rfRegs(link, progress = () => {}) {
	const out = new Map();
	for (let r = 0; r < 0x80; r++) {
		if (r !== FIFO) out.set(r, await rfReg(link, r));
		progress(r + 1, 0x80);
	}
	return out;
}

const MEM = 0xFE, MEM_READ = 0, MEM_WRITE = 1, MEM_ARM = 4, MEM_DISARM = 5, MEM_KEY = 0x454B4F50;	// 3.24
const memWords = async (link, addr, n) => {
	const r = await link.request(CMD.CHIP_REG, concat(Uint8Array.of(MEM, MEM_READ, 4), le32(addr), Uint8Array.of(n)));
	return r.slice(0, 4 * n);
};

// The APRS receive audio's last seconds, kept by the radio after a signal (tools/ha2_update.py aprs_capture): null with
// none to give, else {wav, note}. Saving it starts the recording again
export async function aprsCapture(link, lines, progress = () => {}) {
	const cap = lines.map((l) => l.trim().split(/\s+/)).find((f) => f[0] === "APRS" && f[1] === "cap");
	if (!cap) return { note: "this firmware keeps none" };
	const addr = parseInt(cap[2], 16);
	if (cap[3] === "rec") return { note: "no signal heard since the last report (still recording)" };
	const h = await memWords(link, addr, 7);
	const [magic, state, pos, rate, length] = [0, 4, 8, 12, 16].map((o) => u32le(h, o));
	if (magic !== 0x50414341 || length < 1024 || length > 65536) return { note: "its header was not found" };
	let data = new Uint8Array(length + 256);
	for (let at = 0; at < length; at += 256) {
		data.set(await memWords(link, addr + 28 + at, Math.min(64, (length - at + 3) >> 2)), at);
		progress(Math.min(at + 256, length), length);
	}
	data = data.slice(0, length);
	data = pos >= length ? concat(data.subarray(pos % length), data.subarray(0, pos % length)) : data.slice(0, pos);
	await link.request(CMD.CHIP_REG, concat(Uint8Array.of(MEM, MEM_ARM), le32(MEM_KEY)));
	try {
		await link.request(CMD.CHIP_REG, concat(Uint8Array.of(MEM, MEM_WRITE, 4), le32(addr + 4), le32(0)));	// record again
	} finally {
		await link.request(CMD.CHIP_REG, Uint8Array.of(MEM, MEM_DISARM));
	}
	return { wav: wav8(data, rate), note: `${data.length} samples at ${rate} Hz, stopped at ${state === 1 ? "a signal" : "a good frame"}` };
}

function wav8(data, rate) {
	const a = (s) => new TextEncoder().encode(s);
	return concat(a("RIFF"), le32(36 + data.length), a("WAVEfmt "), le32(16), Uint8Array.of(1, 0, 1, 0), le32(rate), le32(rate),
		Uint8Array.of(1, 0, 8, 0), a("data"), le32(data.length), data);
}

export function hexDump(addr, bytes) {
	const out = [];
	for (let i = 0; i < bytes.length; i += 16) {
		const row = [...bytes.subarray(i, i + 16)];
		out.push(`${hex(addr + i)}  ${row.map((b) => hex(b, 2)).join(" ").padEnd(47)}  ${row.map((b) => (b > 31 && b < 127 ? String.fromCharCode(b) : ".")).join("")}`);
	}
	return out;
}

// ---- what a report shows of its owner

const PRIVATE_KEY = /^((?:[\w.]*[._])?(?:lat|lon|call|callsign)|aprs\.(?:last_info|msg_from|msg_text)|bt\.(?:name|link\.\d+|raw\.\d+)|uid|chip\.uid)=.+$/gm;
// The text without the user's position, callsign, last APRS texts, Bluetooth devices and chip ID
export function redact(s) {
	return s.replace(PRIVATE_KEY, "$1=(hidden)")
		.replace(/\b(?:[0-9A-F]{2}[:-]){5}[0-9A-F]{2}\b/gi, "(address hidden)")
		.replace(/\$G[A-Z]{4},[^\r\n]*/g, "$G(position hidden)");
}

// ---- the report

const CRASH_KINDS = { 1: "fault", 2: "stack overflow", 3: "out of memory", 4: "assert", 5: "hang", 6: "stall" };
const STACK_LOW = 128;

// The radio's health in a few lines: [{text, bad}]
export function health(state, version = {}) {
	const out = [];
	const add = (t, bad = false) => out.push({ text: t, bad });
	if (version.git) add(`Firmware ${version.release || version.git}${version.release ? ` (${version.git})` : ""}`);
	if (version.uptime_ms) add(`On for ${duration(Number(version.uptime_ms))}`);
	if (state["reset.cause"]) add(`Last start: ${state["reset.cause"]}`, ["watchdog", "brownout"].includes(state["reset.cause"]));
	if (state["crash.valid"] === "1") {
		add(`Crash recorded: ${CRASH_KINDS[state["crash.kind"]] || "kind " + state["crash.kind"]} in task ${state["crash.task"] || "?"}`, true);
	} else if (state["crash.valid"] === "0") {
		add("No crash recorded");
	}
	if (state["tasks.min_free"] !== undefined) {
		const low = Number(state["tasks.min_free"]) < STACK_LOW;
		add(`Least free stack: ${state["tasks.min_free"]} bytes (${state["tasks.min_task"] || "?"})`, low);
	}
	if (state["tasks.heap_min_free"] !== undefined) add(`Lowest free heap: ${state["tasks.heap_min_free"]} bytes`);
	if (state.battery_pct !== undefined) add(`Battery: ${state.battery_pct} %${state.battery_mv ? `, ${(Number(state.battery_mv) / 1000).toFixed(2)} V` : ""}`);
	return out;
}

export function duration(ms) {
	const s = Math.floor(ms / 1000);
	return s < 60 ? `${s} s` : s < 3600 ? `${Math.floor(s / 60)} min ${s % 60} s` : `${Math.floor(s / 3600)} h ${Math.floor(s / 60) % 60} min`;
}

const block = (title, lines) => `\n== ${title}\n${lines.length ? lines.join("\n") : "(none)"}\n`;

// The whole report: {text, health, state, shot, audio}. Each part that fails says so and the rest goes on; only a radio
// that doesn't answer VERSION, or a cable that went away (gone()), ends it
export async function report(link, { audio = true, say = () => {}, gone = () => false, at = new Date() } = {}) {
	say("Reading the version");
	const version = await link.version();
	let out = `RadioVibe HA2 report ${at.toISOString().replace("T", " ").slice(0, 19)} UTC\n`;
	const part = async (title, fn) => {
		say(`Reading ${title}`);
		try {
			out += block(title, await fn());
		} catch (e) {
			if (gone()) throw e;
			out += block(title, [`failed: ${why(e)}`]);
		}
	};
	out += block("version", Object.entries(version).map(([k, v]) => `${k}=${v}`));
	await part("chip", async () => {
		const c = await link.chip();
		return c ? [`idcode=${hex(c.idcode)}`, `flash_kb=${c.flashKb}`, `uid=${c.uid}`] : [];
	});
	await part("support info", async () => Object.entries((await link.support()) || {}).map(([k, v]) => `${k}=${v}`));
	let lines = [];
	await part("diagnostics", async () => (lines = await diag(link)));
	const state = {};
	await part("state", async () => {
		const all = await viewAll(link, (n, of) => say(`Reading state section ${n} of ${of}`));
		const body = [];
		for (const s of all.filter((x) => !unbuilt(x))) {
			Object.assign(state, kv(s.lines));
			body.push(`[${s.name}]`, ...s.lines);
		}
		const off = all.filter(unbuilt).map((s) => s.name);
		if (off.length) body.push(`Not in this firmware: ${off.join(", ")}`);
		return body;
	});
	await part("settings", () => settings(link));
	await part("log", async () => {
		const l = await readLog(link);
		return l.dropped ? [`(${l.dropped} older lines were lost)`, ...l.lines] : l.lines;
	});
	let shot = null, wav = null;
	await part("screen", async () => {
		shot = await screenshot(link);
		return [`${shot.w} x ${shot.h} pixels, saved as screen.png`];
	});
	if (audio) await part("APRS receive audio", async () => {
		const c = await aprsCapture(link, lines, (d, n) => say(`Reading APRS receive audio, ${Math.floor(100 * d / n)} %`));
		wav = c.wav || null;
		return [c.note + (wav ? ", saved as aprs_capture.wav" : "")];
	});
	return { text: out, health: health(state, version), state, shot, wav };
}

// ---- the receiver monitor (tools/ha2_update.py squelch_log)

export const MONITOR_COLUMNS = "t_s,state,squelch_level,rx_hz,noise_seen,noise_chip,glitch,rssi_dbm";

export async function sample(link) {
	const v = kv((await viewSection(link, "core")).lines);
	let chip = "", glitch = "";
	try {
		chip = (await rfReg(link, 0x65)) & 0x7F;
		glitch = (await rfReg(link, 0x63)) & 0xFF;
	} catch (e) {
		if (e.status === undefined) throw e;	// no answer; a refusal leaves the columns empty
	}
	return { state: v.state || "", squelch: v.squelch || "", hz: v.rx_hz || "", noise: v.noise ?? "", chip, glitch, rssi: v.rssi_dbm ?? "" };
}

export const csvRow = (r) => [r.t.toFixed(2), r.state, r.squelch, r.hz, r.noise, r.chip, r.glitch, r.rssi].join(",");

// ---- the console

const number = (s, what) => {
	const v = /^(0x[0-9a-f]+|\d+)$/i.test(s || "") ? Number(s) : NaN;
	if (!Number.isInteger(v) || v > 0xFFFFFFFF) throw new Error(`${what} must be a number, such as 48 or 0x30`);
	return v;
};
const regLine = (r, v) => `REG_${hex(r, 2)} = 0x${hex(v, 4)}  ${(v & 0xFFFF).toString(2).padStart(16, "0")}`;

export const COMMANDS = {
	help: ["", "List the commands"],
	version: ["", "Firmware, build and features"],
	support: ["", "Hardware parts and build source"],
	chip: ["", "Processor ID and flash size"],
	diag: ["", "Diagnostics lines"],
	view: ["[section]", "Radio state, one section or all of them"],
	sections: ["", "Names of the state sections"],
	log: ["", "New log lines since the last read"],
	crash: ["", "Crash record and the reason for the last start"],
	tasks: ["", "Free stack and heap memory"],
	settings: ["[text]", "Settings, or only the ones containing the text"],
	reg: ["number", "One BK4819 register, such as reg 0x65"],
	regs: ["", "All BK4819 registers"],
	diff: ["", "BK4819 registers that changed since the last regs or diff"],
	peek: ["address [bytes]", "Memory, up to 1000 bytes, such as peek 0x08004000 64"],
	key: ["name [long]", "Press a key: up, down, menu, exit, 0-9, * or #"],
	ping: ["", "Time one answer from the radio"],
};

// Run one typed line; memo keeps the registers between lines. Returns the lines to show
export async function command(link, line, memo = {}, progress = () => {}) {
	const [name, ...args] = line.trim().split(/\s+/);
	switch (name.toLowerCase()) {
	case "help": return Object.entries(COMMANDS).map(([k, [a, d]]) => `${(k + " " + a).trim().padEnd(24)}${d}`);
	case "version": return Object.entries(await link.version()).map(([k, v]) => `${k}=${v}`);
	case "support": return Object.entries((await link.support()) || {}).map(([k, v]) => `${k}=${v}`);
	case "chip": {
		const c = await link.chip();
		return c ? [`idcode=${hex(c.idcode)}`, `flash_kb=${c.flashKb}`, `uid=${c.uid}`] : [];
	}
	case "diag": return diag(link);
	case "sections": return [VIEW_SECTIONS.join(" ")];
	case "view": {
		if (args[0]) return (await viewSection(link, args[0])).lines;
		return (await viewAll(link, progress)).filter((s) => !unbuilt(s)).flatMap((s) => [`[${s.name}]`, ...s.lines]);
	}
	case "log": {
		const l = await readLog(link);
		return [...(l.dropped ? [`(${l.dropped} older lines were lost)`] : []), ...l.lines, ...(l.lines.length ? [] : ["(no new lines)"])];
	}
	case "crash": return [...(await viewSection(link, "crash")).lines, ...(await viewSection(link, "reset")).lines];
	case "tasks": return (await viewSection(link, "tasks")).lines;
	case "settings": {
		const find = args.join(" ").toLowerCase();
		const got = (await settings(link)).filter((l) => l.toLowerCase().includes(find));
		return got.length ? got : ["(no setting has that text)"];
	}
	case "reg": {
		const r = number(args[0], "The register");
		if (r > 0x7F) throw new Error("The BK4819's registers are 0x00 to 0x7F");
		return [regLine(r, await rfReg(link, r))];
	}
	case "regs":
		memo.regs = await rfRegs(link, progress);
		return [...memo.regs].map(([r, v]) => regLine(r, v));
	case "diff": {
		const was = memo.regs;
		memo.regs = await rfRegs(link, progress);
		if (!was) return ["Registers saved. Change something on the radio, then run diff again."];
		const got = [...memo.regs].filter(([r, v]) => was.get(r) !== v).map(([r, v]) => `REG_${hex(r, 2)}  0x${hex(was.get(r), 4)} -> 0x${hex(v, 4)}`);
		return got.length ? got : ["(no register changed)"];
	}
	case "peek": {
		const addr = number(args[0], "The address"), n = args[1] === undefined ? 64 : number(args[1], "The length");
		if (n < 1 || n > 1000) throw new Error("The length must be 1 to 1000 bytes");
		const r = await link.request(CMD.READ_MEM, concat(le32(addr), Uint8Array.of(n & 0xFF, n >> 8)));
		return hexDump(addr, r.subarray(4));
	}
	case "key":
		await pressKey(link, (args[0] || "").toLowerCase(), /^long$/i.test(args[1] || ""));
		return ["pressed"];
	case "ping": {
		const t0 = performance.now();
		await link.request(CMD.PING, new TextEncoder().encode("RadioVibe"));
		return [`answered in ${Math.round(performance.now() - t0)} ms`];
	}
	default: throw new Error(`Unknown command "${name}". Type help for the list`);
	}
}

// ---- the battery log (core/power/battlog.h, docs/spec/battery-log.md)

const BATTLOG_MAGIC = 0x31474C42, BATTLOG_HDR = 16, BATTLOG_REC = 12;
const BATTLOG_FLAGS = [[1, "charging"], [2, "full"], [4, "boot"], [8, "off"], [16, "bt"], [32, "gps"], [64, "saver"]];

// The samples in the log's two units (each a Uint8Array as read from the flash), oldest first: the newer unit's after
// the older's, the older's only when it is the one just before
export function battlogDecode(units) {
	const read = (u) => {
		if (u.length < BATTLOG_HDR || u32le(u, 0) !== BATTLOG_MAGIC || u16le(u, 8) !== BATTLOG_REC) return null;
		const recs = [];
		for (let o = BATTLOG_HDR; o + BATTLOG_REC <= u.length; o += BATTLOG_REC) {
			if (u.subarray(o, o + BATTLOG_REC).every((b) => b === 0xFF)) break;
			const f = u[o + 3];
			recs.push({ mv: u16le(u, o), pct: u[o + 2] > 100 ? null : u[o + 2], flags: BATTLOG_FLAGS.filter(([m]) => f & m).map(([, n]) => n),
				tx_s: u16le(u, o + 4), rx_s: u16le(u, o + 6), lit_s: u16le(u, o + 8), up_min: u16le(u, o + 10) });
		}
		return { seq: u32le(u, 4), recs };
	};
	const [a, b] = units.map(read);
	if (!a && !b) return [];
	if (!a || !b) return (a || b).recs;
	const [old, cur] = a.seq > b.seq ? [b, a] : [a, b];
	return old.seq + 1 === cur.seq ? [...old.recs, ...cur.recs] : cur.recs;
}

export const BATTLOG_COLUMNS = "sample,minutes_on,battery_mv,battery_pct,tx_s,rx_s,backlight_s,flags";
export const battlogCsv = (recs) => [BATTLOG_COLUMNS, ...recs.map((r, i) =>
	[i + 1, r.up_min, r.mv, r.pct ?? "", r.tx_s, r.rx_s, r.lit_s, r.flags.join(" ")].join(","))].join("\n") + "\n";

// Read the log from the radio: its area from STORAGE INFO (bytes 27 on), then the two units in pieces
export async function battlog(link, progress = () => {}) {
	const info = await link.request(CMD.STORAGE, Uint8Array.of(0));
	if (info.length < 35) throw new Error("this firmware has no battery log. Install the latest release from the Firmware page");
	const base = u32le(info, 27), size = u32le(info, 31);
	if (!size) throw new Error("this radio has no battery log");
	const all = new Uint8Array(size);
	for (let done = 0; done < size;) {
		const n = Math.min(1000, size - done);
		const r = await link.request(CMD.STORAGE, concat(Uint8Array.of(1), le32(base + done), Uint8Array.of(n & 0xFF, n >> 8)));
		all.set(r.subarray(4, 4 + n), done);
		done += n;
		progress(done / size);
	}
	const half = size / 2;
	return battlogDecode([all.subarray(0, half), all.subarray(half)]);
}

// ---- receive audio (core/radio/rxaudio.h, DL_CMD_RXAUDIO, docs/spec/debuglink.md 3.33)

export const RXA = { CMD: 0x2C, START: 0, STOP: 1, READ: 2, HEAD: 4, SAMPLES: 504, OPEN: 1, ON: 1, FEEDING: 2 };
RXA.BLOCK = RXA.HEAD + RXA.SAMPLES / 2;

// One operation: the stream's state {on, feeding, rate, lost} and, for a read, the blocks (each RXA.BLOCK bytes)
export async function rxAudio(link, op) {
	const r = await link.request(RXA.CMD, Uint8Array.of(op));
	const state = { on: !!(r[1] & RXA.ON), feeding: !!(r[1] & RXA.FEEDING), rate: u32le(r, 2), lost: u32le(r, 6), blocks: [] };
	if (op === RXA.READ && r.length > 10) {
		for (let i = 0, at = 11; i < r[10] && at + RXA.BLOCK <= r.length; i++, at += RXA.BLOCK) state.blocks.push(r.subarray(at, at + RXA.BLOCK));
	}
	return state;
}

// IMA ADPCM, as the radio codes it (rxaudio.c): the step sizes and the index moves
const IMA_STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88,
	97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876,
	963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
	6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767];
const IMA_MOVE = [-1, -1, -1, -1, 2, 4, 6, 8];

// A block alone, from its own start state: {pcm: Int16Array of RXA.SAMPLES, open: the squelch was open in it}
export function rxBlock(b) {
	let pred = (b[0] | (b[1] << 8)) << 16 >> 16, idx = Math.min(b[2], 88);
	const pcm = new Int16Array(RXA.SAMPLES);
	for (let i = 0; i < RXA.SAMPLES; i++) {
		const code = i & 1 ? b[RXA.HEAD + (i >> 1)] >> 4 : b[RXA.HEAD + (i >> 1)] & 15;
		const st = IMA_STEP[idx];
		let diff = st >> 3;
		if (code & 4) diff += st;
		if (code & 2) diff += st >> 1;
		if (code & 1) diff += st >> 2;
		pred = Math.max(-32768, Math.min(32767, pred + (code & 8 ? -diff : diff)));
		idx = Math.max(0, Math.min(88, idx + IMA_MOVE[code & 7]));
		pcm[i] = pred;
	}
	return { pcm, open: !!(b[3] & RXA.OPEN) };
}

// 16-bit mono PCM as a WAV file
export function wav16(chunks, rate) {
	const n = chunks.reduce((a, c) => a + c.length, 0);
	const out = new Uint8Array(44 + 2 * n), v = new DataView(out.buffer);
	const put = (at, s) => [...s].forEach((c, i) => (out[at + i] = c.charCodeAt(0)));
	put(0, "RIFF"); v.setUint32(4, 36 + 2 * n, true); put(8, "WAVEfmt "); v.setUint32(16, 16, true); v.setUint16(20, 1, true);
	v.setUint16(22, 1, true); v.setUint32(24, rate, true); v.setUint32(28, rate * 2, true); v.setUint16(32, 2, true);
	v.setUint16(34, 16, true); put(36, "data"); v.setUint32(40, 2 * n, true);
	let at = 44;
	for (const c of chunks) for (const s of c) { v.setInt16(at, s, true); at += 2; }
	return out;
}
