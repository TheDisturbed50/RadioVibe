// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The Debug page (debug.html): one connection to a running radio, shared by the report, the screen, the keys, the
// receiver monitor and the console. debuglink.js has what they ask the radio. Nothing leaves the page but the files saved.

import { SerialStream, Link, probe } from "../static/js/flasher/link.js";
import { zip } from "../static/js/flasher/zip.js";
import { RXA, rxAudio, rxBlock, wav16 } from "./debuglink.js";
import { COMMANDS, MONITOR_COLUMNS, battlog, battlogCsv, command, csvRow, pressKey, redact, report, sample, screenshot, smooth2x, why } from "./debuglink.js";

const $ = (id) => document.getElementById(id);
const pause = (ms) => new Promise((r) => setTimeout(r, ms));
const THEMES = ["vapor", "desktop95", "xp", "obsidian", "pager", "nightdrive", "hifi"];

function setTheme(t) {
	if (!THEMES.includes(t)) t = "vapor";
	document.documentElement.dataset.theme = t;
	$("theme").value = t;
	try { localStorage.setItem("radiovibe-theme", t); } catch (e) { /* storage refused */ }
	draw();
}

const S = { stream: null, link: null, turn: Promise.resolve(), connecting: false, report: null, reporting: false, shot: null,
	following: false, monitoring: false, rows: [], console: [], memo: {}, history: [], at: 0 };

// ---- the connection

const gone = () => !S.stream || S.stream.lost || !!S.stream.fault;

// One exchange at a time on the cable: each job waits for the ones before
function job(fn) {
	const run = S.turn.then(() => {
		if (!S.link) throw new Error("the radio is not connected");
		return fn(S.link);
	});
	S.turn = run.catch(() => {});
	return run.catch((e) => {
		if (S.stream && gone()) disconnect("The connection was lost. Check the cable, then connect again.", true);
		throw e;
	});
}

const conn = (s, cls = "muted") => { $("conn").className = cls; $("conn").textContent = s; };

function refresh() {
	const on = !!S.link;
	$("connect").textContent = on ? "DISCONNECT" : "CONNECT";
	$("connect").disabled = S.connecting || !("serial" in navigator);
	for (const e of document.querySelectorAll(".live")) e.disabled = !on || (S.reporting && e.id !== "follow");
	for (const id of ["rep-copy", "rep-txt", "rep-zip"]) $(id).disabled = !S.report || S.reporting;
	for (const id of ["shot-save", "shot-copy"]) $(id).disabled = !S.shot;
	$("mon").textContent = S.monitoring ? "Stop" : "Start";
	$("mon-csv").disabled = $("mon-clear").disabled = !S.rows.length;
	$("bl-csv").disabled = !S.batt?.length;
	$("rxa").textContent = S.listening ? "Stop" : "Listen";
	$("rxa-wav").disabled = !S.rxaPcm?.length;
}

async function connect() {
	let port;
	try {
		port = await navigator.serial.requestPort();
	} catch (e) {
		return;	// the chooser was closed
	}
	S.connecting = true;
	refresh();
	conn("Connecting ...");
	let stream = null;
	try {
		stream = await SerialStream.open(port, 115200);
		const link = new Link(stream);
		const p = await probe(link);
		if (!p) throw new Error("The radio doesn't answer. Check that it is on, running RadioVibe, and that this is the programming cable's port.");
		if (!["HA2", "ha2"].includes(p.board)) throw new Error(`This radio is a ${p.board}, not an HA2.`);
		S.stream = stream;
		S.link = link;
		S.memo = {};
		conn(`Connected: ${p.board}, firmware ${p.version.release ? `${p.version.release} (${p.git})` : p.git || "unknown"}`, "ok");
	} catch (e) {
		try { await stream?.close(); } catch (x) { /* gone */ }
		conn(e.name === "NetworkError" || e.name === "InvalidStateError" ?
			"The port could not be opened. Close other RadioVibe tabs and programs that use the cable, then try again." : e.message, "err");
	} finally {
		S.connecting = false;
		refresh();
	}
}

async function disconnect(text = "Not connected.", bad = false) {
	const s = S.stream;
	if (!s) return;
	S.following = S.monitoring = S.listening = false;
	$("follow").checked = false;
	S.stream = S.link = null;
	conn(text, bad ? "err" : "muted");
	S.connecting = true;	// until the port has closed
	refresh();
	await S.turn;
	try { await s.close(); } catch (e) { /* gone */ }
	S.connecting = false;
	refresh();
}

$("connect").addEventListener("click", () => (S.link ? disconnect() : connect()));

// ---- text and files

const shown = (s) => ($("private").checked ? redact(s) : s);
const stamp = () => {
	const d = new Date(), p = (n) => String(n).padStart(2, "0");
	return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())}_${p(d.getHours())}${p(d.getMinutes())}${p(d.getSeconds())}`;
};
function save(name, data, type = "text/plain") {
	const a = document.createElement("a");
	a.href = URL.createObjectURL(data instanceof Blob ? data : new Blob([data], { type }));
	a.download = name;
	a.click();
	setTimeout(() => URL.revokeObjectURL(a.href), 10000);
}
async function copied(button, fn) {
	const was = button.textContent;
	try {
		await fn();
		button.textContent = "Copied";
	} catch (e) {
		button.textContent = "Copy failed";
	}
	setTimeout(() => (button.textContent = was), 1500);
}

// ---- the report

function showReport() {
	if (S.report) $("rep-out").textContent = shown(S.report.text);
}
$("report").addEventListener("click", async () => {
	S.reporting = true;
	refresh();
	const say = (s) => { $("rep-status").className = "muted"; $("rep-status").textContent = s + " ..."; };
	try {
		const r = await job((link) => report(link, { audio: $("audio").checked, say, gone }));
		S.report = r;
		showReport();
		$("health").replaceChildren(...r.health.map(({ text, bad }) => {
			const li = document.createElement("li");
			if (bad) li.className = "err";
			li.textContent = (bad ? "Check: " : "") + text;
			return li;
		}));
		$("health").hidden = !r.health.length;
		if (r.shot) showShot(r.shot);
		$("rep-status").className = "ok";
		$("rep-status").textContent = "Report ready.";
	} catch (e) {
		$("rep-status").className = "err";
		$("rep-status").textContent = `The report failed: ${why(e)}.`;
	} finally {
		S.reporting = false;
		refresh();
	}
});
$("rep-copy").addEventListener("click", (e) => copied(e.target, () => navigator.clipboard.writeText(shown(S.report.text))));
$("rep-txt").addEventListener("click", () => save(`radiovibe_report_${stamp()}.txt`, shown(S.report.text)));
$("rep-zip").addEventListener("click", async () => {
	const r = S.report, files = [{ name: "report.txt", data: shown(r.text) }];
	if (r.shot) files.push({ name: "screen.png", data: new Uint8Array(await (await png(r.shot, false)).arrayBuffer()) });
	if (r.wav) files.push({ name: "aprs_capture.wav", data: r.wav });
	if (S.rows.length) files.push({ name: "receiver.csv", data: csv() });
	if (S.console.length) files.push({ name: "console.txt", data: shown(S.console.join("\n")) });
	save(`radiovibe_report_${stamp()}.zip`, await zip(files), "application/zip");
});
$("private").addEventListener("change", () => { showReport(); showConsole(); });

// ---- the screen and the keys

function showShot(shot) {
	S.shot = shot;
	const from = picture(shot, $("smooth").checked), c = $("screen");
	c.width = from.width;
	c.height = from.height;
	c.classList.toggle("exact", !$("smooth").checked);
	c.getContext("2d").drawImage(from, 0, 0);
	refresh();
}
$("smooth").addEventListener("change", () => { if (S.shot) showShot(S.shot); });

function canvasOf({ w, h, data }) {
	const c = document.createElement("canvas");
	c.width = w;
	c.height = h;
	c.getContext("2d").putImageData(new ImageData(data, w, h), 0, 0);
	return c;
}
// The screen as a canvas. Smooth: eight times its size with the edges filled in, then averaged down to four times, close
// to how the small panel looks to the eye. Exact: each pixel a square of three, as the report script saves it
function picture(shot, smooth) {
	const from = canvasOf(smooth ? smooth2x(smooth2x(smooth2x(shot))) : shot), scale = smooth ? 4 : 3;
	const c = document.createElement("canvas");
	c.width = shot.w * scale;
	c.height = shot.h * scale;
	const g = c.getContext("2d");
	g.imageSmoothingEnabled = smooth;
	g.imageSmoothingQuality = "high";
	g.drawImage(from, 0, 0, c.width, c.height);
	return c;
}
const png = (shot, smooth) => new Promise((ok, no) => picture(shot, smooth).toBlob((x) => (x ? ok(x) : no(new Error("no picture"))), "image/png"));
const shotSays = (s, bad) => { $("shot-status").className = bad ? "err" : "muted"; $("shot-status").textContent = s; };
async function takeShot() {
	try {
		showShot(await job((link) => screenshot(link)));
		shotSays(`Taken at ${new Date().toLocaleTimeString()}`);
		return true;
	} catch (e) {
		shotSays(`The screenshot failed: ${why(e)}.`, true);
		return false;
	}
}
$("shot").addEventListener("click", takeShot);
$("shot-save").addEventListener("click", async () => save(`radiovibe_screen_${stamp()}.png`, await png(S.shot, $("smooth").checked)));
$("shot-copy").addEventListener("click", (e) => copied(e.target, () => navigator.clipboard.write([new ClipboardItem({ "image/png": png(S.shot, $("smooth").checked) })])));

// The radio doesn't redraw for 250 ms after each capture (debuglink.md 3.3): the wait between them lets it
const FOLLOW_GAP = 600;
$("follow").addEventListener("change", async () => {
	S.following = $("follow").checked;
	if (!S.following || S.followLoop) return;
	S.followLoop = true;
	while (S.following && S.link) {
		if (!(await takeShot()) && !S.link) break;
		await pause(FOLLOW_GAP);
	}
	S.followLoop = false;
});

// As on the radio: four across, * 0 # down the right side
const PAD = [["menu", "Menu"], ["up", "\u25B2", "Up"], ["down", "\u25BC", "Down"], ["exit", "Exit"],
	["1"], ["2"], ["3"], ["*"], ["4"], ["5"], ["6"], ["0"], ["7"], ["8"], ["9"], ["#"]];
for (const [key, label = key, name = ""] of PAD) {
	const b = document.createElement("button");
	b.type = "button";
	b.className = "live";
	b.dataset.key = key;
	b.textContent = label;
	if (name) b.setAttribute("aria-label", b.title = name);
	b.addEventListener("click", async () => {
		try {
			await job((link) => pressKey(link, key, $("long").checked));
			await pause($("long").checked ? 950 : 350);
			if (!S.following && S.link) await takeShot();
		} catch (e) {
			shotSays(`The key press failed: ${why(e)}.`, true);
		}
	});
	$("keys").append(b);
}

// ---- receive audio: the radio's blocks (debuglink.js rxAudio) decoded and played a quarter second behind, so a late
// read doesn't leave a gap

const RXA_LEAD = 0.25, RXA_KEEP = 60 * 60;	// seconds of buffer ahead of the play point; seconds a WAV keeps at most

$("rxa").addEventListener("click", async () => {
	S.listening = !S.listening;
	refresh();
	if (!S.listening || S.rxaLoop) return;
	S.rxaLoop = true;
	const say = (s, cls = "muted") => { $("rxa-now").className = cls; $("rxa-now").textContent = s; };
	let ctx = null, gain = null, next = 0, kept = 0, lostAt = 0, heard = 0;
	S.rxaPcm = [];
	try {
		const first = await job((link) => rxAudio(link, RXA.START));
		S.rxaRate = first.rate;
		ctx = new AudioContext();
		gain = ctx.createGain();
		gain.connect(ctx.destination);
		say(`Listening at ${first.rate} Hz ...`);
		while (S.listening && S.link) {
			const r = await job((link) => rxAudio(link, RXA.READ));
			gain.gain.value = Number($("rxa-vol").value) / 100;
			for (const b of r.blocks) {
				const { pcm, open } = rxBlock(b);
				if (kept < RXA_KEEP * r.rate) {
					S.rxaPcm.push(pcm);
					kept += pcm.length;
				}
				const buf = ctx.createBuffer(1, pcm.length, r.rate), ch = buf.getChannelData(0);
				const quiet = $("rxa-sq").checked && !open;
				let peak = 0;
				for (let i = 0; i < pcm.length; i++) {
					ch[i] = quiet ? 0 : pcm[i] / 32768;
					peak = Math.max(peak, Math.abs(pcm[i]));
				}
				level(quiet ? 0 : peak / 32768, open);
				if (next < ctx.currentTime + 0.02) next = ctx.currentTime + RXA_LEAD;	// fell behind (or the start): the lead again
				if (next > ctx.currentTime + 4 * RXA_LEAD) continue;	// too far ahead (the page was in the background): skip it, the delay stays short
				const src = ctx.createBufferSource();
				src.buffer = buf;
				src.connect(gain);
				src.start(next);
				next += pcm.length / r.rate;
				heard += pcm.length;
			}
			if (S.rxaPcm.length === r.blocks.length && r.blocks.length) refresh();
			if (r.lost !== lostAt) lostAt = r.lost;
			say(!r.on ? "The radio stopped the audio." : !r.feeding && !r.blocks.length ? "Waiting for audio from the radio ..." :
				`Listening, ${(heard / r.rate).toFixed(0)} s${lostAt ? `, ${lostAt} blocks lost (the cable was busy)` : ""}`);
			if (!r.on) break;
			await pause(r.blocks.length >= 3 ? 0 : 60);
		}
	} catch (e) {
		say(`The audio stopped: ${why(e)}.`, "err");
	}
	if ($("rxa-now").className !== "err") say(S.rxaPcm.length ? `Stopped. ${(kept / (S.rxaRate || 1)).toFixed(0)} s to save as WAV.` : "Stopped.");
	if (S.link) await job((link) => rxAudio(link, RXA.STOP)).catch(() => {});
	if (ctx) ctx.close().catch(() => {});
	level(0, false);
	S.listening = S.rxaLoop = false;
	refresh();
});
$("rxa-wav").addEventListener("click", () => save(`radiovibe_audio_${stamp()}.wav`, wav16(S.rxaPcm, S.rxaRate), "audio/wav"));

// The level bar: green with the squelch open, gray when closed
function level(v, open) {
	const c = $("rxa-level"), g = c.getContext("2d");
	c.width = c.clientWidth || 300;
	g.clearRect(0, 0, c.width, c.height);
	g.fillStyle = (getComputedStyle(document.body).getPropertyValue(open ? "--ok" : "--muted") || (open ? "#4c4" : "#888")).trim();
	g.fillRect(0, 0, Math.round(c.width * Math.min(1, v * 1.5)), c.height);
}

// ---- the receiver monitor

const SPAN = 60, ROWS_MAX = 60000;	// seconds on the plots; readings kept (over an hour)
const csv = () => MONITOR_COLUMNS + "\n" + S.rows.map(csvRow).join("\n") + "\n";

$("mon").addEventListener("click", async () => {
	S.monitoring = !S.monitoring;
	refresh();
	if (!S.monitoring || S.monitorLoop) return;
	S.monitorLoop = true;
	S.rows = [];
	const t0 = performance.now();
	while (S.monitoring && S.link) {
		try {
			const r = await job((link) => sample(link));
			r.t = (performance.now() - t0) / 1000;
			S.rows.push(r);
			if (S.rows.length > ROWS_MAX) S.rows.shift();
			$("mon-now").className = "muted";
			$("mon-now").textContent = reading(r);
			if (S.rows.length === 1) refresh();
			draw();
		} catch (e) {
			$("mon-now").className = "err";
			$("mon-now").textContent = `The reading failed: ${why(e)}.`;
			if (!S.link || e.status) break;
		}
		await pause(40);
	}
	S.monitoring = S.monitorLoop = false;
	refresh();
});
const reading = (r) => `${r.hz ? (Number(r.hz) / 1e6).toFixed(4) + " MHz, " : ""}${r.rssi} dBm, noise ${r.chip === "" ? r.noise : r.chip}${r.glitch === "" ? "" : ", roughness " + r.glitch}, squelch ${r.state === "rx" ? "open" : r.state === "tx" ? "off (transmitting)" : "closed"}`;
$("mon-csv").addEventListener("click", () => save(`radiovibe_receiver_${stamp()}.csv`, csv(), "text/csv"));
$("mon-clear").addEventListener("click", () => {
	S.rows = [];
	$("mon-now").textContent = "";
	S.monitoring = false;
	draw();
	refresh();
});

// [canvas, value, low, high, unit, the dashed line where the squelch may open (none: no line)]
const openBelow = (r) => (Number(r.squelch) > 0 ? 64 - 3 * (Math.min(Number(r.squelch), 9) - 1) : null);	// radio_squelch.h
const GLITCH_OPEN_MAX = 0x18;	// the HA2's roughness ceiling for opening (boards/ha2/radio_ha2.c SQL_GLITCH_OPEN_MAX)
const PLOTS = [["p-rssi", (r) => r.rssi, -130, -30, "dBm", null],
	["p-noise", (r) => (r.chip === "" ? r.noise : r.chip), 0, 128, "", openBelow],
	["p-glitch", (r) => (r.glitch === "" ? 0 : r.glitch), 0, 255, "", () => GLITCH_OPEN_MAX]];
let pointer = null;	// {id, x}: where the readout is

// Each plot: one line in the theme's ink, the squelch's open times shaded behind, the last value named at its end
function draw() {
	const css = getComputedStyle(document.documentElement), c = (n) => css.getPropertyValue(n).trim();
	const start = (S.rows.at(-1)?.t || 0) - SPAN;	// the newest reading is at "now"
	const rows = S.rows.filter((r) => r.t >= start);
	for (const [id, value, lo0, hi0, unit, line] of PLOTS) {
		const cv = $(id), dpr = devicePixelRatio || 1, w = cv.clientWidth, h = cv.clientHeight;
		if (!w) continue;
		cv.width = w * dpr;
		cv.height = h * dpr;
		const g = cv.getContext("2d");
		g.scale(dpr, dpr);
		g.font = '12px "IBM Plex Mono", ui-monospace, monospace';
		const vals = rows.map((r) => Number(value(r)));
		const lo = Math.min(lo0, ...vals), hi = Math.max(hi0, ...vals);
		const L = 40, R = w - 44, T = 8, B = h - 20;
		const X = (t) => L + (R - L) * (t - start) / SPAN, Y = (v) => B - (B - T) * (v - lo) / (hi - lo);
		const ink = c("--field-ink");
		g.fillStyle = ink;
		g.globalAlpha = 0.16;
		// one band per opening, so readings side by side leave no seams
		for (let i = 0; i < rows.length; i++) {
			if (rows[i].state !== "rx") continue;
			const from = i;
			while (rows[i + 1]?.state === "rx") i++;
			g.fillRect(X(rows[from].t), T, Math.max(1, X((rows[i + 1] || rows[i]).t) - X(rows[from].t)), B - T);
		}
		g.strokeStyle = ink;
		g.lineWidth = 1;
		g.textBaseline = "middle";
		for (let i = 0; i <= 2; i++) {
			const v = lo + (hi - lo) * i / 2;
			g.globalAlpha = 0.25;
			g.beginPath();
			g.moveTo(L, Math.round(Y(v)) + 0.5);
			g.lineTo(R, Math.round(Y(v)) + 0.5);
			g.stroke();
			g.globalAlpha = 0.8;
			g.textAlign = "right";
			g.fillText(String(Math.round(v)), L - 6, Y(v));
		}
		g.textAlign = "center";
		for (let t = 0; t <= SPAN; t += 20) g.fillText(t === SPAN ? "now" : `-${SPAN - t} s`, X(start + t), h - 8);
		g.globalAlpha = 1;
		if (!rows.length) continue;
		const at = line?.(rows.at(-1));
		if (at != null) {
			g.save();
			g.setLineDash([4, 4]);
			g.globalAlpha = 0.7;
			g.beginPath();
			g.moveTo(L, Math.round(Y(at)) + 0.5);
			g.lineTo(R, Math.round(Y(at)) + 0.5);
			g.stroke();
			g.restore();
		}
		g.strokeStyle = c("--field-line");
		g.lineWidth = 2;
		g.lineJoin = "round";
		g.beginPath();
		rows.forEach((r, i) => (i ? g.lineTo(X(r.t), Y(vals[i])) : g.moveTo(X(r.t), Y(vals[i]))));
		g.stroke();
		g.textAlign = "left";
		g.fillText(String(vals.at(-1)), X(rows.at(-1).t) + 6, Y(vals.at(-1)));
		if (!pointer) continue;
		// every plot shows the reading nearest the pointer's time
		const t = start + SPAN * (pointer.x - L) / (R - L);
		const i = rows.reduce((b, r, k) => (Math.abs(r.t - t) < Math.abs(rows[b].t - t) ? k : b), 0);
		g.globalAlpha = 0.6;
		g.strokeStyle = ink;
		g.lineWidth = 1;
		g.beginPath();
		g.moveTo(X(rows[i].t), T);
		g.lineTo(X(rows[i].t), B);
		g.stroke();
		g.globalAlpha = 1;
		const label = `${rows[i].t.toFixed(1)} s: ${vals[i]}${unit ? " " + unit : ""}, squelch ${rows[i].state === "rx" ? "open" : "closed"}`;
		const lw = g.measureText(label).width + 12, lx = Math.min(Math.max(X(rows[i].t) - lw / 2, L), R - lw);
		g.fillStyle = c("--field");
		g.fillRect(lx, T, lw, 20);
		g.strokeRect(lx + 0.5, T + 0.5, lw - 1, 19);
		g.fillStyle = ink;
		g.fillText(label, lx + 6, T + 10);
	}
}
for (const [id] of PLOTS) {
	$(id).addEventListener("pointermove", (e) => { pointer = { x: e.offsetX }; draw(); });
	$(id).addEventListener("pointerleave", () => { pointer = null; draw(); });
}
addEventListener("resize", () => { draw(); drawBatt(); });

// ---- the battery log

// The drain over the newest run off the charger, as the radio works it out (battlog_rate): % an hour, or null
function drainRate(recs) {
	let dt = 0, dp = 0;
	for (let i = recs.length - 1; i > 0; i--) {
		const a = recs[i - 1], b = recs[i];
		if ([...a.flags, ...b.flags].some((f) => f === "charging" || f === "full")) break;
		if (b.flags.includes("boot") || b.up_min < a.up_min || a.pct === null || b.pct === null) continue;
		dt += b.up_min - a.up_min;
		dp += a.pct - b.pct;
		if (dt >= 24 * 60) break;
	}
	return dt >= 30 ? { rate: dp * 60 / dt, minutes: dt } : null;
}

$("bl-read").addEventListener("click", async () => {
	$("bl-now").className = "muted";
	$("bl-now").textContent = "Reading ...";
	try {
		S.batt = await job((link) => battlog(link, (f) => ($("bl-now").textContent = `Reading ... ${Math.round(f * 100)}%`)));
		const last = S.batt.at(-1), d = drainRate(S.batt);
		$("bl-now").textContent = !last ? "The log is empty." : `${S.batt.length} samples. Last: ${last.pct ?? "?"}%, ${(last.mv / 1000).toFixed(2)} V` +
			(d ? `; draining ${d.rate.toFixed(1)}%/h over the last ${(d.minutes / 60).toFixed(1)} h` : "");
	} catch (e) {
		$("bl-now").className = "err";
		$("bl-now").textContent = `The read failed: ${why(e)}.`;
	}
	refresh();
	drawBatt();
});
$("bl-csv").addEventListener("click", () => save(`radiovibe_battery_${stamp()}.csv`, battlogCsv(S.batt), "text/csv"));

function drawBatt() {
	const css = getComputedStyle(document.documentElement), c = (n) => css.getPropertyValue(n).trim();
	const cv = $("p-batt"), dpr = devicePixelRatio || 1, w = cv.clientWidth, h = cv.clientHeight;
	if (!w) return;
	cv.width = w * dpr;
	cv.height = h * dpr;
	const g = cv.getContext("2d");
	g.scale(dpr, dpr);
	g.font = '12px "IBM Plex Mono", ui-monospace, monospace';
	const recs = S.batt || [], n = Math.max(recs.length, 2);
	const L = 40, R = w - 12, T = 8, B = h - 20;
	const X = (i) => L + (R - L) * i / (n - 1), Y = (v) => B - (B - T) * v / 100;
	const ink = c("--field-ink");
	g.fillStyle = g.strokeStyle = ink;
	g.textBaseline = "middle";
	g.lineWidth = 1;
	for (const v of [0, 50, 100]) {
		g.globalAlpha = 0.25;
		g.beginPath();
		g.moveTo(L, Math.round(Y(v)) + 0.5);
		g.lineTo(R, Math.round(Y(v)) + 0.5);
		g.stroke();
		g.globalAlpha = 0.8;
		g.textAlign = "right";
		g.fillText(`${v}%`, L - 6, Y(v));
	}
	g.textAlign = "center";
	if (recs.length > 1) g.fillText(`${((recs.length - 1) * 15 / 60).toFixed(1)} h of samples`, (L + R) / 2, h - 8);
	g.globalAlpha = 0.16;
	recs.forEach((r, i) => {
		if (r.flags.includes("charging") || r.flags.includes("full")) g.fillRect(X(i - 0.5), T, (R - L) / (n - 1), B - T);
	});
	g.globalAlpha = 0.6;
	g.setLineDash([3, 3]);
	recs.forEach((r, i) => {
		if (!i || !r.flags.includes("boot")) return;
		g.beginPath();
		g.moveTo(Math.round(X(i)) + 0.5, T);
		g.lineTo(Math.round(X(i)) + 0.5, B);
		g.stroke();
	});
	g.setLineDash([]);
	g.globalAlpha = 1;
	g.strokeStyle = c("--field-line");
	g.lineWidth = 2;
	g.lineJoin = "round";
	g.beginPath();
	let pen = false;
	recs.forEach((r, i) => {
		if (r.pct === null) return void (pen = false);
		pen ? g.lineTo(X(i), Y(r.pct)) : g.moveTo(X(i), Y(r.pct));
		pen = true;
	});
	g.stroke();
}
drawBatt();

// ---- the console

const CONSOLE_MAX = 4000;
function showConsole() {
	if (!S.console.length) return void ($("log").textContent = "Type help for the commands.");
	$("log").textContent = shown(S.console.join("\n"));
	$("log").scrollTop = 1e9;
}
function print(...lines) {
	S.console.push(...lines);
	if (S.console.length > CONSOLE_MAX) S.console.splice(0, S.console.length - CONSOLE_MAX);
	showConsole();
}
async function runLine(line) {
	line = line.trim();
	if (!line) return;
	if (S.history.at(-1) !== line) S.history.push(line);
	S.at = S.history.length;
	print(`> ${line}`);
	try {
		print(...(await job((link) => command(link, line, S.memo))));
	} catch (e) {
		print(`! ${why(e)}`);
	}
}
$("cmd-form").addEventListener("submit", (e) => {
	e.preventDefault();
	if ($("cmd-run").disabled) return;
	runLine($("cmd").value);
	$("cmd").value = "";
});
$("cmd").addEventListener("keydown", (e) => {
	if (e.key !== "ArrowUp" && e.key !== "ArrowDown") return;
	if ($("cmd").value && S.at === S.history.length) return;	// the suggestions list has the arrows
	e.preventDefault();
	S.at = Math.max(0, Math.min(S.history.length, S.at + (e.key === "ArrowUp" ? -1 : 1)));
	$("cmd").value = S.history[S.at] || "";
});
$("cmd-list").append(...Object.keys(COMMANDS).map((k) => new Option("", k)));
for (const line of ["log", "crash", "tasks", "view core", "view aprs", "view bt", "diff"]) {
	const b = document.createElement("button");
	b.className = "live";
	b.textContent = line;
	b.addEventListener("click", () => runLine(line));
	$("quick").append(b);
}
$("con-copy").addEventListener("click", (e) => copied(e.target, () => navigator.clipboard.writeText(shown(S.console.join("\n")))));
$("con-save").addEventListener("click", () => save(`radiovibe_console_${stamp()}.txt`, shown(S.console.join("\n"))));
$("con-clear").addEventListener("click", () => { S.console = []; showConsole(); });

if (!("serial" in navigator)) $("nosupport").hidden = false;
$("theme").addEventListener("change", (e) => setTheme(e.target.value));
let kept = null;
try { kept = localStorage.getItem("radiovibe-theme"); } catch (e) { /* storage refused */ }
setTheme(kept || "vapor");
refresh();
