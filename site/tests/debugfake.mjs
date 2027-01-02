// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// A simulated HA2 on the debug link for the Debug page's tests, from docs/spec/debuglink.md: feed() takes the bytes the
// host sends and returns the radio's. serialPort() wraps one as a Web Serial port, for the page in a browser.

import { frame, parseFrames } from "../static/js/flasher/link.js";
import { concat, le32, u16le, u32le } from "../static/js/flasher/bytes.js";
import { rng } from "../static/js/flasher/fake.js";
import { encodeBlock } from "../static/js/flasher/lz4.js";
import { VIEW_SECTIONS } from "../radiovibe/debuglink.js";

const enc = (s) => new TextEncoder().encode(s);
export const CAP = 0x20001000, CAP_LEN = 1024;
export const PALETTE = [0x0000, 0xFFFF, 0xF800, 0x07E0, 0x001F, ...Array(11).fill(0)];

export class DebugRadio {
	constructor() {
		this.buf = new Uint8Array(0);
		this.keys = [];
		this.busy = 0;
		this.armed = false;
		this.frameNo = 7;
		this.torn = 0;	// screen passes that change under the reader
		this.logs = ["100 boot", "250 bt: 01:23:45:67:89:AB linked", "300 aprs: ready"];
		this.dropped = 2;
		this.regs = Array.from({ length: 128 }, (_, i) => i * 257);
		this.capState = 1;
		this.w = 160;
		this.h = 128;
		const r = rng(1701);	// noise, so the packed stream takes several replies
		this.fb = Uint8Array.from({ length: 80 * 128 }, () => (r() % 5) << 4 | r() % 5);
		this.view = {
			core: ["view=8", "state=rx", "rx_hz=146520000", "squelch=3", "rssi_dbm=-91", "noise=22"],
			aprs: ["aprs.built=1", "aprs.call=N0CALL-7", "aprs.pos_valid=1", "aprs.lat=61.2181000", "aprs.lon=-149.9003000", "aprs.rx_frames=4"],
			tasks: ["tasks.count=8", "tasks.min_free=96", "tasks.min_task=ui", "tasks.heap_min_free=9000"],
			crash: ["crash.built=1", "crash.valid=1", "crash.kind=2", "crash.task=radio"],
			reset: ["reset.built=1", "reset.cause=watchdog"],
			features: ["battery_pct=80", "battery_mv=7900"],
			bt: ["bt.built=1", "bt.name=My Phone", "bt.link.0=0123456789AB,spp"],
		};
	}

	word(addr) {
		if (addr >= CAP && addr < CAP + 28 + CAP_LEN) {
			const o = addr - CAP;
			if (o < 28) return [0x50414341, this.capState, CAP_LEN + 100, 26400, CAP_LEN, 0, 0][o >> 2];
			return [0, 1, 2, 3].reduce((v, k) => v | ((((o - 28 + k) & 0xFF) << (8 * k)) >>> 0), 0) >>> 0;
		}
		return null;
	}

	answer(cmd, p) {
		const ok = (...parts) => concat(Uint8Array.of(0), ...parts);
		const no = (st) => Uint8Array.of(st);
		switch (cmd) {
		case 0x01: return ok(p);
		case 0x02: return ok(enc("proto=1\nview=8\ngit=9fca0098\nrelease=v26.12.80\nboard=HA2\nfeatures=FM,APRS,DEBUGLINK\ndisplay=160x128x4\nuptime_ms=125000\n"));
		case 0x03: {
			const lines = ["radio FM MEM ch 2 '2M CALL' 146.52000 RX", "BK4819 id 4819", `APRS cap ${CAP.toString(16).toUpperCase().padStart(8, "0")} ${this.capState ? "sig" : "rec"}`];
			const first = p[0] || 0;	// two lines a reply, so a reader has to page
			const next = first + 2 >= lines.length ? 0xFF : first + 2;
			return ok(le32(125000), Uint8Array.of(next), enc(lines.slice(first, first + 2).map((l) => l + "\n").join("")));
		}
		case 0x05: return this.shot(p, ok, no);
		case 0x06:
			if (this.busy) { this.busy--; return no(3); }
			this.keys.push([...p]);
			return ok();
		case 0x08: {
			const line = this.logs.shift(), d = this.dropped;
			this.dropped = 0;
			return ok(le32(d), Uint8Array.of(this.logs.length ? 1 : 0), enc(line ? line + "\n" : ""));
		}
		case 0x09: {
			const i = p[0] || 0;
			if (i >= VIEW_SECTIONS.length) return no(2);
			const n = VIEW_SECTIONS[i];
			return ok(le32(125000), Uint8Array.of(i + 1 < VIEW_SECTIONS.length ? i + 1 : 0xFF),
				enc([`section=${n}`, ...(this.view[n] || [`${n}.built=0`])].join("\n") + "\n"));
		}
		case 0x0B: return ok(le32(0x70050344), Uint8Array.of(0, 4), Uint8Array.from({ length: 12 }, (_, i) => 0xA0 + i), new Uint8Array(11));
		case 0x0C: {
			const addr = u32le(p, 0), n = u16le(p, 4);
			if (addr < 0x08000000 || addr >= 0x08100000) return no(7);
			return ok(p.slice(0, 4), Uint8Array.from({ length: n }, (_, i) => (addr + i) & 0xFF));
		}
		case 0x20: return this.chipReg(p, ok, no);
		case 0x25: return ok(enc("source=official\nhw.rf=BK4819\n"));
		case 0x2A: return ok(enc("row=0|0x0011|1|list|0|3|1|1|Power|Battery saver||0:Off~1:Low\nrow=1|0x0070|2|number|0|9|1|5|Sound|Key beep volume|%|\n"));
		case 0x2C: return this.rxAudio(p, ok, no);
		default: return no(1);
		}
	}

	// Receive audio (DL_CMD_RXAUDIO): a 700 Hz tone, three blocks a read, the squelch open every other read; a block of
	// silence coded as zero codes from rest decodes to silence, which is all a test of the page needs
	rxAudio(p, ok, no) {
		if (p[0] === 0) { this.rxa = true; this.rxaReads = 0; }
		else if (p[0] === 1) this.rxa = false;
		else if (p[0] !== 2) return no(2);
		const state = Uint8Array.of(1, this.rxa ? 3 : 0, 0x80, 0x25, 0, 0, 0, 0, 0, 0);
		if (p[0] !== 2) return ok(state);
		const open = (this.rxaReads++ & 1) === 0;
		const block = (o) => { const b = new Uint8Array(256); b[3] = o ? 1 : 0; for (let i = 4; i < 256; i++) b[i] = 0x97; return b; };
		return ok(state, Uint8Array.of(this.rxa ? 3 : 0), ...(this.rxa ? [block(open), block(open), block(open)] : []));
	}

	chipReg(p, ok, no) {
		if (p[0] === 0) return p.length === 3 && p[2] < 128 ? ok(le32(this.regs[p[2]])) : no(2);
		if (p[0] !== 0xFE) return no(2);
		if (p[1] === 0) {
			const at = u32le(p, 3), words = Array.from({ length: p[7] }, (_, i) => this.word(at + 4 * i));
			return words.includes(null) || p[7] > 64 ? no(7) : ok(...words.map(le32));
		}
		if (p[1] === 1) {
			if (!this.armed || u32le(p, 3) !== CAP + 4) return no(7);
			this.capState = u32le(p, 7);
			return ok(le32(this.capState));
		}
		if (p[1] === 4) { this.armed = u32le(p, 2) === 0x454B4F50; return this.armed ? ok() : no(7); }
		if (p[1] === 5) { this.armed = false; return ok(); }
		return no(2);
	}

	shot(p, ok, no) {
		if (p.length !== 5 || p[4] !== 3) return no(2);
		const s = encodeBlock(this.fb), off = u32le(p, 0);
		if (off && this.torn) { this.torn--; this.frameNo++; }
		if (off >= s.length) return no(2);
		const u16 = (v) => Uint8Array.of(v & 0xFF, v >> 8);
		return ok(u16(this.w), u16(this.h), Uint8Array.of(4, 3, 0, 0, 0, 0), le32(s.length), le32(off), le32(this.fb.length), le32(this.frameNo),
			Uint8Array.of(0), ...PALETTE.map(u16), s.slice(off, off + 200));
	}

	feed(bytes) {
		this.buf = concat(this.buf, bytes);
		const out = [];
		let end = 0;
		for (const f of parseFrames(this.buf)) {
			out.push(frame(f.cmd | 0x80, f.seq, this.answer(f.cmd, f.payload)));
			end = f.end;
		}
		this.buf = this.buf.slice(end).slice(-256);
		return concat(...out);
	}
}

// The stream link.js's Link reads and writes
export class FakeStream {
	constructor(radio) { this.radio = radio; this.buf = new Uint8Array(0); }
	clear() { this.buf = new Uint8Array(0); }
	take(n) { const b = this.buf.slice(0, n); this.buf = this.buf.slice(n); return b; }
	async write(data) { this.buf = concat(this.buf, this.radio.feed(data)); }
}

export function serialPort(radio) {
	let ctl;
	const port = {
		getInfo: () => ({}), setSignals: async () => {}, addEventListener() {}, removeEventListener() {},
		async open() {
			port.readable = new ReadableStream({ start: (c) => (ctl = c) });
			port.writable = new WritableStream({ write: (b) => { const r = radio.feed(new Uint8Array(b)); if (r.length) ctl.enqueue(r); } });
		},
		async close() { port.readable = port.writable = null; },
		unplug() { ctl.error(new DOMException("The device has been lost.", "NetworkError")); port.readable = port.writable = null; },
	};
	return port;
}
