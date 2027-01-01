// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The Custom theme (theme 9): its colors, the record the radio reads (codeplug key 0x001A, core/codeplug/codeplug_kv.h
// CODEPLUG_KEY_CUSTOM_THEME), the built-in themes to start from, a .json file to share, and a preview of Home.
//
// Record: version 1, style (0 flat, 1 bevels, 2 gloss), flags (bit 0 a light background), a reserved byte, then the
// 24 colors of FIELDS as RGB565 little endian, in FIELDS' order (ui_screens.c CUSTOM_*).

export const THEME_KEY = 0x001A;
export const THEME_VERSION = 1;
export const STYLES = ["flat", "bevel", "gloss"];

// The colors, in the record's order, each in a group for the editor
export const FIELDS = [
	{ id: "bg", group: "base" }, { id: "fg", group: "base" }, { id: "dim", group: "base" }, { id: "line", group: "base" },
	{ id: "tx", group: "meaning" }, { id: "rx", group: "meaning" }, { id: "warn", group: "meaning" },
	{ id: "idle", group: "meaning" }, { id: "pillFg", group: "meaning" }, { id: "pillDarkFg", group: "meaning" },
	{ id: "focus", group: "select" }, { id: "focusFg", group: "select" }, { id: "hintBg", group: "bars" },
	{ id: "priv", group: "meaning" }, { id: "chnum", group: "select" }, { id: "stripBg", group: "bars" },
	{ id: "stripWarn", group: "bars" }, { id: "decoHi", group: "chrome" }, { id: "decoLo", group: "chrome" },
	{ id: "decoShine", group: "chrome" }, { id: "decoKey", group: "chrome" }, { id: "decoKeyShine", group: "chrome" },
	{ id: "decoEdge", group: "chrome" }, { id: "idleFg", group: "meaning" },
];
export const GROUPS = ["base", "bars", "select", "meaning", "chrome"];

// The built-in themes as the firmware draws them with the Default highlight (ui_screens.c ui_theme_set, accent_apply)
const P = (style, light, c) => ({ style, light, colors: c });
const base = (o) => ({
	pillFg: "#ffffff", pillDarkFg: "#000000", idleFg: "#ffffff", decoHi: "#ffffff", decoLo: "#808080",
	decoShine: "#000000", decoKey: "#000000", decoKeyShine: "#000000", decoEdge: "#000000",
	stripBg: "#d8d8d8", stripWarn: "#884400", ...o,
	focusFg: o.focusFg ?? o.fg, chnum: o.chnum ?? o.dim,
});
export const PRESETS = {
	vapor: P("flat", false, base({ bg: "#14052a", fg: "#e9fbff", dim: "#b888e0", line: "#502070", tx: "#e01c0e", rx: "#28c896",
		warn: "#ffe36e", idle: "#603088", focus: "#00d4ff", hintBg: "#2b0a47", priv: "#b0a0ff",
		stripBg: "#ff70b8", stripWarn: "#000070", focusFg: "#000000", chnum: "#00d4ff" })),
	desktop95: P("bevel", true, base({ bg: "#c0c0c0", fg: "#000000", dim: "#404040", line: "#808080", tx: "#960000", rx: "#005818",
		warn: "#784000", pillDarkFg: "#ffffff", idle: "#606060", focus: "#000080", hintBg: "#c0c0c0", priv: "#0000b0",
		decoHi: "#ffffff", decoLo: "#808080", decoEdge: "#000000",
		stripBg: "#000080", stripWarn: "#ffff00", focusFg: "#ffffff", chnum: "#000080" })),
	xp: P("gloss", true, base({ bg: "#ece9d8", fg: "#000000", dim: "#484848", line: "#a09c8c", tx: "#b80000", rx: "#007018",
		warn: "#884800", pillDarkFg: "#ffffff", idle: "#606060", focus: "#c8dcfa", hintBg: "#0054e3", priv: "#0040c0",
		decoHi: "#ffffff", decoShine: "#3080f8", decoKey: "#247c18", decoKeyShine: "#60b040", decoEdge: "#316ac5",
		stripBg: "#0054e3", stripWarn: "#ffe800", focusFg: "#000000", chnum: "#0054e3" })),
	obsidian: P("gloss", false, base({ bg: "#040208", fg: "#eae2fa", dim: "#9c8cbe", line: "#30204c", tx: "#c81828", rx: "#007c40",
		warn: "#ffd058", pillDarkFg: "#ffffff", idle: "#40305c", focus: "#280e54", hintBg: "#3c1474", priv: "#7cacff",
		decoHi: "#ffffff", decoShine: "#6034a4", decoKey: "#7c1068", decoKeyShine: "#ac4098", decoEdge: "#9660e8",
		stripBg: "#3c1474", stripWarn: "#ffe800", focusFg: "#ffffff", chnum: "#b082f5" })),
	pager: P("flat", false, base({ bg: "#000000", fg: "#ffb000", dim: "#b88000", line: "#503800", tx: "#e01c0e", rx: "#30c858",
		warn: "#ffe060", idle: "#604400", focus: "#ffb000", hintBg: "#201600", priv: "#60c8ff",
		stripBg: "#ffb000", stripWarn: "#002898", focusFg: "#000000", chnum: "#ffb000" })),
	nightDrive: P("bevel", false, base({ bg: "#000000", fg: "#ff2818", dim: "#b81000", line: "#600800", tx: "#ff2818",
		rx: "#a01000", warn: "#ff6040", idle: "#380400", idleFg: "#ff2818", pillFg: "#000000", focus: "#d81808",
		focusFg: "#000000", hintBg: "#180000", priv: "#c01808", decoHi: "#a01000", decoLo: "#300400",
		decoEdge: "#600800", stripBg: "#a01000", stripWarn: "#000000", chnum: "#ff4030" })),
	hifi: P("bevel", false, base({ bg: "#181c20", fg: "#90d8ff", dim: "#6898c0", line: "#485058", tx: "#c82028",
		rx: "#48b0ff", warn: "#ffb040", idle: "#383c48", focus: "#90d8ff", focusFg: "#000810", hintBg: "#282c34",
		priv: "#b0a8ff", decoHi: "#687078", decoLo: "#080808", decoEdge: "#000000", stripBg: "#a8b0b8",
		stripWarn: "#703800", chnum: "#d0f0ff" })),
	dark: P("flat", false, base({ bg: "#000000", fg: "#ffffff", dim: "#a8a8a8", line: "#484848", tx: "#e02020", rx: "#28b848",
		warn: "#f0a800", idle: "#606060", focus: "#2060c8", hintBg: "#202020", priv: "#408cff" })),
	light: P("flat", true, base({ bg: "#ffffff", fg: "#000000", dim: "#585858", line: "#b0b0b0", tx: "#c80000", rx: "#008828",
		warn: "#b06000", idle: "#808080", focus: "#4080e8", hintBg: "#e0e0e0", priv: "#0048c8" })),
	highContrast: P("flat", false, base({ bg: "#000000", fg: "#ffffff", dim: "#ffffff", line: "#ffffff", tx: "#ff0000", rx: "#00ff00",
		warn: "#ffff00", idle: "#ffffff", idleFg: "#000000", focus: "#0000ff", hintBg: "#000000", priv: "#00ffff",
		stripBg: "#ffffff" })),
	night: P("flat", false, base({ bg: "#000000", fg: "#ff0000", dim: "#b00000", line: "#700000", tx: "#ff0000", rx: "#b00000",
		warn: "#ff0000", idle: "#380000", idleFg: "#ff0000", pillFg: "#000000", focus: "#ff0000", focusFg: "#000000",
		hintBg: "#380000", priv: "#b00000", stripBg: "#ff0000", stripWarn: "#000000", chnum: "#ff0000" })),
};
export const PRESET_ORDER = ["vapor", "desktop95", "xp", "obsidian", "nightDrive", "hifi", "pager", "dark", "light", "highContrast", "night"];

// A theme in the editor's model: {name, style, light, colors: {id: "#rrggbb"}}
export function themeFrom(preset, name = "") {
	const p = PRESETS[preset] || PRESETS.obsidian;
	return { name, style: p.style, light: p.light, colors: { ...p.colors } };
}

const hex6 = /^#[0-9a-f]{6}$/i;
export function themeValid(th) {
	return !!th && STYLES.includes(th.style) && typeof th.light === "boolean" && !!th.colors &&
		FIELDS.every((f) => hex6.test(th.colors[f.id] || ""));
}

// "#rrggbb" to RGB565 and back (the radio keeps 5-6-5 bits: the preview shows what it will draw)
export function to565(hex) {
	const n = parseInt(hex.slice(1), 16);
	return (((n >> 16) & 0xF8) << 8) | (((n >> 8) & 0xFC) << 3) | ((n & 0xFF) >> 3);
}
export function from565(v) {
	const r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
	const c = (x, bits) => Math.round(x * 255 / ((1 << bits) - 1));
	return "#" + [c(r, 5), c(g, 6), c(b, 5)].map((x) => x.toString(16).padStart(2, "0")).join("");
}

export function encodeTheme(th) {
	const b = new Uint8Array(4 + 2 * FIELDS.length);
	b[0] = THEME_VERSION;
	b[1] = STYLES.indexOf(th.style);
	b[2] = th.light ? 1 : 0;
	FIELDS.forEach((f, i) => {
		const v = to565(th.colors[f.id]);
		b[4 + 2 * i] = v & 0xFF;
		b[5 + 2 * i] = v >> 8;
	});
	return b;
}

// null for an absent key or one this editor can't read (a later version)
export function decodeTheme(v) {
	if (!v || v.length < 4 + 2 * FIELDS.length || v[0] !== THEME_VERSION) return null;
	const colors = {};
	FIELDS.forEach((f, i) => (colors[f.id] = from565(v[4 + 2 * i] | (v[5 + 2 * i] << 8))));
	return { name: "", style: STYLES[v[1]] || "flat", light: (v[2] & 1) !== 0, colors };
}

export function sameTheme(a, b) {
	if (!a || !b) return a === b;
	return a.style === b.style && a.light === b.light && FIELDS.every((f) => to565(a.colors[f.id]) === to565(b.colors[f.id]));
}

// The shared file: plain JSON a person can read and edit
export const FILE_FORMAT = "radiovibe-theme";
export function themeToJson(th) {
	return JSON.stringify({ format: FILE_FORMAT, version: THEME_VERSION, name: th.name || "Custom", style: th.style,
		light: th.light, colors: Object.fromEntries(FIELDS.map((f) => [f.id, th.colors[f.id].toLowerCase()])) }, null, 2) + "\n";
}
// The theme in a file's text; throws Error("theme_file") for anything else. Colors left out keep Obsidian's
export function themeFromJson(text) {
	let o;
	try {
		o = JSON.parse(text);
	} catch {
		throw new Error("theme_file");
	}
	if (!o || o.format !== FILE_FORMAT || typeof o.colors !== "object") throw new Error("theme_file");
	const th = themeFrom("obsidian", String(o.name || "").slice(0, 40));
	if (STYLES.includes(o.style)) th.style = o.style;
	th.light = !!o.light;
	for (const f of FIELDS) if (hex6.test(o.colors[f.id] || "")) th.colors[f.id] = o.colors[f.id].toLowerCase();
	return th;
}

// A sketch of Home in the theme, on a canvas of the radio's size: the status strip, the zone, the channel, the RX
// pill, the separator, a list row with the focus, and the hint row. Each color through RGB565, as the radio has it
export function drawPreview(canvas, th) {
	const W = canvas.width, H = canvas.height, x = canvas.getContext("2d");
	const c = (id) => from565(to565(th.colors[id]));
	const rect = (col, a, b, w, hgt) => { x.fillStyle = col; x.fillRect(a, b, w, hgt); };
	const text = (s, col, a, b, size = 11, bold = false) => {
		x.fillStyle = col;
		x.font = `${bold ? "bold " : ""}${size}px monospace`;
		x.textBaseline = "top";
		x.fillText(s, a, b);
	};
	rect(c("bg"), 0, 0, W, H);
	// the status strip, filled
	rect(c("stripBg"), 0, 0, W, 14);
	if (th.style === "gloss") rect(c("decoShine"), 0, 0, W, 5);
	text("12:34", c("pillDarkFg"), 3, 2, 10);
	text("SCAN", c("stripWarn"), 48, 2, 10, true);
	rect(c("pillDarkFg"), W - 20, 4, 14, 7);
	// the zone and the channel
	text("Zone 1", c("dim"), 4, 18, 10);
	text("12", c("chnum"), 4, 32, 18, true);
	text("Repeater", c("fg"), 32, 33, 14, true);
	text("146.940", c("dim"), 32, 50, 10);
	// the pills: RX, TX, idle, private
	const pill = (s, bgc, fgc, a, b) => {
		rect(bgc, a, b, 22, 11);
		text(s, fgc, a + 3, b + 1, 9, true);
	};
	pill("RX", c("rx"), c("pillDarkFg"), 4, 64);
	pill("TX", c("tx"), c("pillFg"), 30, 64);
	pill("H", c("idle"), c("idleFg"), 56, 64);
	text("PRV", c("priv"), 84, 65, 9, true);
	text("LOW", c("warn"), 110, 65, 9, true);
	// the separator
	if (th.style === "bevel") {
		rect(c("decoLo"), 0, 80, W, 1);
		rect(c("decoHi"), 0, 81, W, 1);
	} else rect(c("line"), 0, 80, W, 1);
	// a list row and the focused row
	text("Simplex 2", c("fg"), 6, 85, 10);
	rect(c("focus"), 2, 97, W - 4, 13);
	if (th.style === "gloss") {
		x.strokeStyle = c("decoEdge");
		x.strokeRect(2.5, 97.5, W - 5, 12);
	}
	text("Simplex 3", c("focusFg"), 6, 98, 10);
	// the hint row
	const hy = H - 15;
	rect(c("hintBg"), 0, hy, W, 15);
	if (th.style === "gloss") {
		rect(c("decoShine"), 0, hy, W, 5);
		rect(c("decoKey"), 2, hy + 2, 40, 11);
		rect(c("decoKeyShine"), 2, hy + 2, 40, 4);
	}
	if (th.style === "bevel") {
		for (const a of [2, 55, 108]) {
			rect(c("decoHi"), a, hy + 1, 48, 1);
			rect(c("decoHi"), a, hy + 1, 1, 13);
			rect(c("decoLo"), a, hy + 13, 48, 1);
			rect(c("decoLo"), a + 47, hy + 1, 1, 13);
		}
	}
	const hint = th.style === "flat" ? c("fg") : c("decoHi");
	text("Menu", th.style === "bevel" ? c("fg") : hint, 8, hy + 3, 9, true);
	text("Quick", th.style === "bevel" ? c("fg") : hint, 60, hy + 3, 9);
	text("Back", th.style === "bevel" ? c("fg") : hint, 114, hy + 3, 9);
}
