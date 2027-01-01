// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The RadioVibe firmware page: an image written to an HA2 over its programming cable, one of two ways.
//   Running RadioVibe: the firmware hands over to the AT32F403A flash stub (stub/at32f403a) over the debug link, the
//     stub writes only the 4 KB sectors that changed, each checked by CRC, the first word last, and restarts the radio
//     (RadioFoundry's loader route: static/js/flasher/f4stub.js, as tools/ha2_update.py does it from a terminal).
//   Update mode: the vendor bootloader (PTT + PF1 at power-on) takes the image over YMODEM (ymodem.js), for the
//     stock firmware or a radio that doesn't start.
// The vendor bootloader at 0x08000000-0x08003FFF is never written either way.

import { SerialStream, Link, probe, CMD } from "../static/js/flasher/link.js";
import { F4Stub, f4Image, f4StubEntry } from "../static/js/flasher/f4stub.js";
import { keepWriting } from "../static/js/flasher/stub.js";
import { fetchSettings, keepSettings, settingsDiff } from "../static/js/codeplug/menusettings.js";
import { checkImage, flashHA2, BLOCK, OLD_MAX } from "./ymodem.js";

const $ = (id) => document.getElementById(id);
const THEMES = ["vapor", "desktop95", "xp", "obsidian", "pager", "nightdrive", "hifi"];
// the names the HA2 gives on the debug link (radios.json codeplug.names)
const HA2_NAMES = ["HA2", "ha2"];

function setTheme(t) {
	if (!THEMES.includes(t)) t = "vapor";
	document.documentElement.dataset.theme = t;
	$("theme").value = t;
	try { localStorage.setItem("radiovibe-theme", t); } catch (e) { /* storage refused */ }
}
let saved = null;
try { saved = localStorage.getItem("radiovibe-theme"); } catch (e) { /* storage refused */ }
setTheme(saved || "vapor");
$("theme").addEventListener("change", (e) => setTheme(e.target.value));

const S = { img: null, name: "", port: null, busy: false, mode: "live", logText: "" };
const log = (s, cls) => {
	S.logText += s + "\n";
	const e = document.createElement("div");
	if (cls) e.className = cls;
	e.textContent = s;
	$("log").appendChild(e);
	$("log").scrollTop = 1e9;
};
const status = (s, cls = "muted") => { $("status").className = cls; $("status").textContent = s; };
const progress = (done, todo, text) => { $("prog").max = todo || 1; $("prog").value = done; if (text) status(text); };
const refresh = () => {
	$("flash").disabled = S.busy || !S.img || !S.port;
	$("pick").disabled = S.busy || !("serial" in navigator);
	$("query").disabled = S.busy || !S.port;
	$("bt-send").disabled = S.busy || !S.port || !$("bt-line").value.trim();
	$("bt-read").disabled = S.busy || !S.port;
	$("file").disabled = S.busy;
	$("release").disabled = S.busy || !$("release").options.length;
	for (const b of [$("tab-live"), $("tab-boot")]) b.disabled = S.busy;
};
if (!("serial" in navigator)) $("nosupport").hidden = false;

function setMode(m) {
	S.mode = m;
	$("tab-live").setAttribute("aria-selected", String(m === "live"));
	$("tab-boot").setAttribute("aria-selected", String(m === "boot"));
	$("how-live").hidden = m !== "live";
	$("how-boot").hidden = m !== "boot";
	$("reboot-row").hidden = m !== "boot";
	bigRow();
	$("radio").hidden = true;
}
// An image past 0x08050000 runs into where bringup 32 and older keep the settings and codeplug: it goes only to a radio
// that has moved them to the top of the flash (bringup 33's first start). Running RadioVibe says so (features
// STORE_TOP); in update mode nothing answers, so the person says it
const big = () => S.img != null && S.img.length > OLD_MAX;
const OLD_END = 0x08050000;
const STORE_WHY = "this file is larger than 304 KB, and on a radio still running bringup 32 or older it would overwrite the settings and codeplug. Install bringup 33 first (it moves them up on its first start), then this file";
function bigRow() { $("moved-row").hidden = !(S.mode === "boot" && big()); }
$("tab-live").addEventListener("click", () => setMode("live"));
$("tab-boot").addEventListener("click", () => setMode("boot"));

// The firmware to write: a release from this site (data/releases.json, the image in firmware/), or a file
async function useImage(data, name, from) {
	S.img = null;
	try {
		const v = checkImage(data);
		S.img = data;
		S.name = name;
		S.kind = v.kind;
		const sha = Array.from(new Uint8Array(await crypto.subtle.digest("SHA-256", data)), (b) => b.toString(16).padStart(2, "0")).join("");
		if (from?.sha256 && from.sha256 !== sha) throw new Error("the downloaded release does not match its checksum. Reload this page and try again");
		$("info").className = "ok";
		$("info").textContent = from ? `${from.title} (${from.version}), ${data.length} bytes, ready to write` :
			`${name}: ${v.kind === "stock" ? "stock HA2 firmware (Update mode only)" : "RadioVibe HA2"}, ${data.length} bytes, SP 0x${v.sp.toString(16)}, reset 0x${v.reset.toString(16)}`;
		bigRow();
		log(`${from ? "release " + from.title : "file " + name}, sha256 ${sha}`);
	} catch (err) {
		S.img = null;
		$("info").className = "err";
		$("info").textContent = "Refused: " + err.message;
	}
	refresh();
}

$("file").addEventListener("change", async (e) => {
	const f = e.target.files[0];
	if (!f) {
		S.img = null;
		return refresh();
	}
	$("release").value = "";
	showRelease(null);
	await useImage(new Uint8Array(await f.arrayBuffer()), f.name, null);
});

S.releases = [];
const relOf = (v) => S.releases.find((r) => r.version === v) || null;
function showRelease(r) {
	$("rel-summary").textContent = r ? `${r.date}: ${r.summary}` : "";
	$("rel-notes").hidden = !r?.notes;
	if (r?.notes) $("rel-notes").href = `https://github.com/TheDisturbed50/RadioVibe/blob/main/releases/ha2/${r.notes}`;
}
async function pickRelease(r) {
	showRelease(r);
	if (!r) return;
	$("file").value = "";
	$("info").className = "muted";
	$("info").textContent = `Loading ${r.title} ...`;
	try {
		const res = await fetch("firmware/" + r.file, { cache: "no-cache" });
		if (!res.ok) throw new Error(`the release image could not be loaded (HTTP ${res.status})`);
		await useImage(new Uint8Array(await res.arrayBuffer()), r.file, r);
	} catch (e) {
		S.img = null;
		$("info").className = "err";
		$("info").textContent = "Refused: " + e.message;
		refresh();
	}
}
$("release").addEventListener("change", () => pickRelease(relOf($("release").value)));

// The release this site carries (the newest only); chosen at once, or the user's own file
async function loadReleases() {
	const sel = $("release");
	try {
		const list = (await (await fetch("data/releases.json", { cache: "no-cache" })).json()).releases || [];
		S.releases = list.filter((r) => r.board === "ha2").sort((a, b) => b.bringup - a.bringup);
	} catch (e) { S.releases = []; }
	sel.replaceChildren();
	for (const [i, r] of S.releases.entries()) sel.append(new Option(`${r.title} (${r.date})${i === 0 ? ", latest" : ""}`, r.version));
	sel.append(new Option("Your own file", ""));
	sel.disabled = false;
	if (S.releases.length) {
		sel.value = S.releases[0].version;
		await pickRelease(S.releases[0]);
	} else {
		sel.value = "";
		$("own-file").open = true;
		$("info").textContent = "No releases on this page. Choose a file.";
	}
}

// The release a radio runs, by its commit, and whether the newest release is newer (by commit time)
function releaseNote(p) {
	const git = String(p.git || "").slice(0, 8), t = Number(p.version?.git_time) || 0;
	const runs = git && S.releases.find((r) => r.git && (r.git.startsWith(git) || git.startsWith(r.git)));
	const latest = S.releases[0];
	const name = runs ? `${runs.title} (${runs.version})` : p.version?.release || (git ? `build ${git}` : "unknown");
	if (!latest) return { name, text: "" };
	if (runs === latest) return { name, text: "up to date" };
	if (t && latest.git_time > t) return { name, text: `${latest.title} is available` };
	return { name, text: t ? "newer than the latest release" : "" };
}

$("pick").addEventListener("click", async () => {
	try {
		S.port = await navigator.serial.requestPort();
		const i = S.port.getInfo();
		$("portinfo").textContent = i.usbVendorId ? `USB ${i.usbVendorId.toString(16).padStart(4, "0")}:${(i.usbProductId || 0).toString(16).padStart(4, "0")}` : "port chosen";
	} catch (e) { /* the chooser was closed */ }
	refresh();
});

let dataCache = null;
async function siteData() {
	if (!dataCache) {
		const get = async (n) => (await fetch(`data/${n}`)).json();
		const [stubJson, boards] = await Promise.all([get("f4-stub.json"), get("flash-boards.json")]);
		dataCache = { stubJson, board: boards.f4stub.boards.ha2 };
	}
	return dataCache;
}

function showRadio(p) {
	const dl = $("radio");
	dl.replaceChildren();
	const row = (k, v) => {
		const dt = document.createElement("dt"), dd = document.createElement("dd");
		dt.textContent = k;
		dd.textContent = v;
		dl.append(dt, dd);
	};
	row("Radio", p.board || "?");
	const rel = releaseNote(p);
	row("Firmware", rel.name);
	if (rel.text) row("Update", rel.text);
	dl.hidden = false;
}

// Running RadioVibe: probe, hand over to the stub, write what changed, restart
async function liveUpdate() {
	if (S.kind === "stock") throw new Error("this is the stock firmware: install it from the Update mode tab (a live update writes RadioVibe images only). Nothing was written");
	const { stubJson, board } = await siteData();
	let s = await SerialStream.open(S.port, 115200);
	let stub = null;
	try {
		const link = new Link(s);
		const p = await probe(link);
		if (!p) throw new Error("the radio doesn't answer on this port. Is it on and running RadioVibe (bringup 14 or later), and is this the programming cable's port? A radio in update mode or on the stock firmware: use the Update mode tab");
		showRadio(p);
		log(`radio: ${p.board}, firmware ${p.git || "?"}`);
		if (!HA2_NAMES.includes(p.board)) throw new Error(`this radio says it is a ${p.board}, not an HA2: nothing was written`);
		// A radio on bringup 32 or older keeps its settings and codeplug from 0x08050000, in what this layout gives the
		// application, and an install blanks the owned flash where the image has nothing: so on such a radio the
		// firmware owns only what is below 0x08050000 this time, and that flash is protected as well
		const moved = String(p.features || "").split(",").includes("STORE_TOP");
		if (big() && !moved) throw new Error(`${STORE_WHY}. Nothing was written`);
		const owned = moved ? board.owned : board.owned.map(([lo, hi]) => [lo, Math.min(hi, OLD_END)]);
		const guarded = moved ? board : { ...board, protect: [...(board.protect || []), { mem: "progmem", start: OLD_END - 0x08000000, end: 0x100000, what: "the settings and codeplug of bringup 32 and older" }] };
		log(moved ? "storage at the top of the flash (bringup 33 or later)" : "storage below the top (bringup 32 or older): writing below 0x08050000 only");
		stub = new F4Stub(s, { log, reopen: async () => (s = await SerialStream.open(S.port, 115200)), board: guarded });
		progress(0, 1, "handing over to the loader ...");
		await stub.enterFromRFoundry(f4Image(stubJson, stub.t.key), (d, n) => progress(d, n, `sending the loader: ${d} / ${n} bytes`), { entry: f4StubEntry(stubJson, stub.t.key).run });
		await stub.configure();
		progress(0, 1, "comparing the radio's flash with the image ...");
		const t0 = Date.now();
		const r = await keepWriting(stub, () => stub.writeImage(owned, [[board.app_base, S.img]], {
			progress: (done, todo) => progress(done, todo, `writing: sector step ${done} of ${todo}`),
		}), { log });
		const secs = ((Date.now() - t0) / 1000).toFixed(0);
		log(r.written ? `${r.written} sectors written, ${r.same} already the same, ${secs} s` : "the radio already holds this image: nothing written", "ok");
		try {
			await stub.restartFirmware();
			log("the radio restarts into the new firmware");
		} catch (e) {
			log(`the radio was not restarted (${e.message}): switch it off and on`);
		}
		return r;
	} catch (e) {
		// The loader still runs once it was entered: an install that stopped part way carries on with Write again
		if (stub?.jumped && stub.mayBeIncomplete?.()) e.message += ". The loader still runs: leave the radio on and click Write again";
		throw e;
	} finally {
		try { await (stub?.s || s).close?.(); } catch (e) { /* gone */ }
	}
}

// Update mode: the vendor bootloader's YMODEM download
async function bootUpdate() {
	if (big() && !$("moved").checked) throw new Error(`${STORE_WHY}. If it already runs bringup 33 or later, tick the box above. Nothing was written`);
	await S.port.open({ baudRate: 115200, dataBits: 8, parity: "none", stopBits: 1, flowControl: "none", bufferSize: 4096 });
	try {
		try { await S.port.setSignals({ dataTerminalReady: false, requestToSend: true }); } catch (e) { log("note: could not set RTS/DTR"); }
		const n = await flashHA2(S.port, S.img, S.name, { log, reboot: $("reboot").checked,
			progress: (d, t, s) => progress(d, t, `${d} / ${t} blocks, ${s.toFixed(0)} s`) });
		log(`${n} blocks of ${BLOCK} bytes written`, "ok");
	} finally {
		try { await S.port.close(); } catch (e) { /* gone */ }
	}
}

$("flash").addEventListener("click", async () => {
	S.busy = true;
	refresh();
	$("prog").value = 0;
	status("writing ...");
	try {
		if (S.mode === "live") await liveUpdate();
		else await bootUpdate();
		status("Done.", "ok");
		log("done", "ok");
	} catch (e) {
		status("Failed: " + e.message, "err");
		log("failed: " + e.message, "err");
	} finally {
		S.busy = false;
		refresh();
	}
});

// Query device: the cable's USB interface, then what the radio says about itself over the RadioVibe link (version,
// chip, storage, memory), all in the log. Read only: nothing on the radio changes. In update mode or on the stock
// firmware nothing answers, which the log says
const USB_CHIPS = { "1a86": "WCH CH340 / CH341", "10c4": "Silicon Labs CP210x", "067b": "Prolific PL2303", "0403": "FTDI",
	"2e8a": "Raspberry Pi RP2040", "0483": "STMicroelectronics" };
const hex = (v, n) => (v >>> 0).toString(16).toUpperCase().padStart(n, "0");
const kb = (b) => `${(Number(b) / 1024).toFixed(1)} KB`;
function age(ms) {
	const s = Math.floor(Number(ms) / 1000);
	return s < 60 ? `${s} s` : s < 3600 ? `${Math.floor(s / 60)} min ${s % 60} s` : `${Math.floor(s / 3600)} h ${Math.floor(s / 60) % 60} min`;
}
function parseKvText(bytes) {
	const kv = {};
	for (const line of new TextDecoder().decode(bytes).split("\n")) {
		const i = line.indexOf("=");
		if (i > 0) kv[line.slice(0, i)] = line.slice(i + 1);
	}
	return kv;
}

async function queryDevice() {
	log("--- query device " + new Date().toLocaleString());
	const i = S.port.getInfo();
	if (i.usbVendorId !== undefined) {
		const vid = hex(i.usbVendorId, 4), pid = hex(i.usbProductId || 0, 4);
		log(`USB interface: ${vid}:${pid} ${USB_CHIPS[vid.toLowerCase()] || "(unknown USB-serial chip)"}`);
	} else {
		log("USB interface: not a USB device (a built-in or Bluetooth serial port)");
	}
	let s = null;
	try {
		s = await SerialStream.open(S.port, 115200);
		log("port opened at 115200 baud");
		const link = new Link(s);
		const p = await probe(link);
		if (!p) {
			log("no answer from RadioVibe: the radio is off, in update mode, on the stock firmware, or this isn't the programming cable's port", "err");
			return;
		}
		showRadio(p);
		const v = p.version || {};
		const isHa2 = HA2_NAMES.includes(p.board);
		log(isHa2 ? "running RadioVibe: yes" : `running RadioFoundry firmware for a ${p.board}, not the HA2`, isHa2 ? "ok" : "err");
		log(`radio: ${p.board}, display ${p.display || "?"}`);
		const built = v.git_time ? new Date(Number(v.git_time) * 1000).toLocaleString() : "?";
		log(`firmware: ${p.git || "?"} (${v.source || "?"}), built ${built}`);
		const rel = releaseNote(p);
		log(`release: ${rel.name}${rel.text ? ", " + rel.text : ""}`);
		if (v.uptime_ms) log(`on for ${age(v.uptime_ms)}`);
		log(`features: ${p.features || "?"}`);
		if (p.chip) log(`chip: ID ${hex(p.chip.idcode, 8)}, ${p.chip.flashKb} KB flash, UID ${p.chip.uid}`);
		try {
			const st = await link.storageInfo();
			if (st) log(`storage: ${st.region === "ours" ? "RadioVibe's, ready" : st.region}${st.pending ? ", a save pending" : ""}` +
				(st.settings ? `, settings at 0x${hex(st.settings.addr, 8)}` : ""), st.region === "ours" ? "" : "err");
		} catch (e) { log("storage: no answer (" + e.message + ")"); }
		try {
			const view = parseKvText(await link.request(CMD.GET_VIEW));
			if (view["tasks.heap_free"] !== undefined) {
				const low = Number(view["tasks.min_free"]);
				log(`memory: heap ${kb(view["tasks.heap_free"])} free (lowest ${kb(view["tasks.heap_min_free"])}), ` +
					`interrupt stack ${kb(view["tasks.irq_free"])} free`);
				const tasks = Object.keys(view).filter((k) => k.startsWith("tasks.free.")).map((k) => `${k.slice(11)} ${view[k]}`);
				log(`task stacks, least free bytes: ${tasks.join(", ")}`);
				log(low < 128 ? `memory check: a task stack is down to ${low} bytes, report this` : "memory check: OK", low < 128 ? "err" : "ok");
			} else {
				log("memory: this firmware doesn't report it");
			}
			if (view.battery_pct !== undefined) log(`battery: ${view.battery_pct} %, ${(Number(view.battery_mv) / 1000).toFixed(2)} V (${view.battery})`);
			if (view.state !== undefined) log(`radio state: ${view.state}, ${view.mode || "?"}`);
		} catch (e) { log("memory: no answer (" + e.message + ")"); }
		// the Settings rows the codeplug editor can set (DL_CMD_SETTINGS), against this page's build
		const rows = await fetchSettings(link);
		if (!rows) {
			log("CPS settings: this firmware doesn't list them (older than bringup 54)");
		} else {
			keepSettings(rows);
			let build = [];
			try { build = (await (await fetch("data/radios.json")).json()).radios?.[0]?.settings || []; } catch (e) { /* offline file */ }
			const d = settingsDiff(rows, build);
			log(`CPS settings: the radio lists ${rows.length} menu rows the editor can set` +
				(d.onlyA.length || d.onlyB.length ? `; differs from this page's build (radio only: ${d.onlyA.map((r) => r.name).join(", ") || "none"};` +
					` page only: ${d.onlyB.map((r) => r.name).join(", ") || "none"}), the editor follows the radio` : ", the same as this page's build"),
				d.onlyA.length ? "" : "ok");
		}
	} finally {
		try { await s?.close?.(); } catch (e) { /* gone */ }
	}
}

$("query").addEventListener("click", async () => {
	S.busy = true;
	refresh();
	try {
		await queryDevice();
		status("Query done: see the log", "ok");
	} catch (e) {
		status("Query failed: " + e.message, "err");
		log("query failed: " + e.message, "err");
	} finally {
		S.busy = false;
		refresh();
	}
});

// The Bluetooth module's bring-up (debug link BT, debuglink.md 3.32): one AT line sent as typed, then the module's raw
// log of lines both ways, read until it stays the same for a while
S.btSeq = 0;
async function btConsole(line) {
	let s = null;
	try {
		s = await SerialStream.open(S.port, 115200);
		const link = new Link(s);
		const p = await probe(link);
		if (!p) throw new Error("the radio doesn't answer: is it on, running RadioVibe, and is this the programming cable's port?");
		if (line) {
			const text = new TextEncoder().encode(line);
			try {
				await link.request(CMD.BT, new Uint8Array([0, ...text]));
			} catch (e) {
				if (e.status === 4) throw new Error("this firmware has no Bluetooth console (bringup 66 or later), or Bluetooth is off");
				if (e.status === 3) throw new Error("the module is still sending the line before: try again in a moment");
				throw e;
			}
			log(`bt > ${line}`);
		}
		const deadline = Date.now() + (line ? 2500 : 300);
		do {
			await new Promise((r) => setTimeout(r, 250));
			const from = S.btSeq;
			const req = new Uint8Array([1, from & 255, (from >> 8) & 255, (from >> 16) & 255, (from >>> 24) & 255]);
			const kv = parseKvText(await link.request(CMD.BT, req));
			const seq = Number(kv["bt.raw_seq"] || 0);
			if (seq < from) S.btSeq = 0;	// the radio restarted: its log starts again
			for (let n = Math.max(from, seq - 8); n < seq; n++) {
				const l = kv[`bt.raw.${n}`];
				if (l !== undefined) log(`bt ${l.startsWith("> ") ? "" : "< "}${l}`, l.startsWith("> ") ? "" : "ok");
			}
			S.btSeq = seq;
		} while (Date.now() < deadline);
	} finally {
		try { await s?.close?.(); } catch (e) { /* gone */ }
	}
}
async function btRun(line) {
	S.busy = true;
	refresh();
	try {
		await btConsole(line);
		status("Bluetooth: see the log", "ok");
	} catch (e) {
		status("Bluetooth console: " + e.message, "err");
		log("bluetooth console: " + e.message, "err");
	} finally {
		S.busy = false;
		refresh();
	}
}
$("bt-line").addEventListener("input", refresh);
$("bt-line").addEventListener("keydown", (e) => { if (e.key === "Enter" && !$("bt-send").disabled) $("bt-send").click(); });
$("bt-send").addEventListener("click", () => btRun($("bt-line").value.trim()));
$("bt-read").addEventListener("click", () => btRun(""));

$("save").addEventListener("click", () => {
	const a = document.createElement("a");
	a.href = URL.createObjectURL(new Blob([S.logText], { type: "text/plain" }));
	a.download = "radiovibe_flash_" + new Date().toISOString().replace(/[:.]/g, "-").slice(0, 19) + ".log";
	a.click();
});

// The experimental software notice: shown on the first visit, and again from its link under the log
const EXP_KEY = "radiovibe-experimental-ok";
$("exp-ok").addEventListener("click", () => {
	try { localStorage.setItem(EXP_KEY, "1"); } catch (e) { /* storage refused: the notice comes back next visit */ }
	$("experimental").close();
});
$("exp-open").addEventListener("click", (e) => { e.preventDefault(); $("experimental").showModal(); });
let seen = false;
try { seen = localStorage.getItem(EXP_KEY) === "1"; } catch (e) { /* storage refused */ }
if (!seen) $("experimental").showModal();

setMode("live");
refresh();
// #update (the codeplug editor's update offer): the newest release, written to a radio running RadioVibe
loadReleases().then(() => { if (location.hash === "#update") status("The latest release is selected. Choose the port, then select Write to Radio."); });
