// SPDX-License-Identifier: MIT
// Copyright (c) 2027 The RadioVibe Authors
// The Debug page's receive audio (radiovibe/debuglink.js): a block the radio codes (core/radio/rxaudio.c, mirrored
// here) decodes alone to the audio, the squelch flag and the stream state read right, and the WAV is well formed
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { RXA, rxAudio, rxBlock, wav16 } from "../radiovibe/debuglink.js";

test("the command and the block are the firmware's", () => {
	const proto = readFileSync(new URL("../../core/debuglink/debuglink_proto.h", import.meta.url), "utf8");
	const h = readFileSync(new URL("../../core/radio/rxaudio.h", import.meta.url), "utf8");
	assert.equal(RXA.CMD, Number(proto.match(/DL_CMD_RXAUDIO\s*=\s*(0x[0-9A-Fa-f]+)/)[1]));
	assert.equal(RXA.SAMPLES, Number(h.match(/RXAUDIO_BLOCK_SAMPLES\s+(\d+)u/)[1]));
	assert.equal(RXA.HEAD, Number(h.match(/RXAUDIO_HEAD\s+(\d+)u/)[1]));
});

const STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
	107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
	1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
	7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767];
const MOVE = [-1, -1, -1, -1, 2, 4, 6, 8];

// rxaudio.c's coder: a block with its start state and flags
function encodeBlock(pcm, st, open) {
	const b = new Uint8Array(RXA.BLOCK);
	b[0] = st.pred & 0xFF; b[1] = (st.pred >> 8) & 0xFF; b[2] = st.idx; b[3] = open ? RXA.OPEN : 0;
	pcm.forEach((s, i) => {
		let diff = s - st.pred, step = STEP[st.idx], code = 0;
		if (diff < 0) { code = 8; diff = -diff; }
		if (diff >= step) { code |= 4; diff -= step; }
		if (diff >= step >> 1) { code |= 2; diff -= step >> 1; }
		if (diff >= step >> 2) code |= 1;
		let d = step >> 3;
		if (code & 4) d += step;
		if (code & 2) d += step >> 1;
		if (code & 1) d += step >> 2;
		st.pred = Math.max(-32768, Math.min(32767, st.pred + (code & 8 ? -d : d)));
		st.idx = Math.max(0, Math.min(88, st.idx + MOVE[code & 7]));
		b[RXA.HEAD + (i >> 1)] |= i & 1 ? code << 4 : code;
	});
	return b;
}

const tone = (n, at) => Int16Array.from({ length: n }, (_, i) => Math.round(9000 * Math.sin(2 * Math.PI * 700 * (at + i) / 9600)));

test("a block decodes alone to the audio it was made from", () => {
	const st = { pred: 0, idx: 0 };
	encodeBlock(tone(RXA.SAMPLES, 0), st, false);		// the first block settles the coder
	const pcm = tone(RXA.SAMPLES, RXA.SAMPLES);
	const { pcm: out, open } = rxBlock(encodeBlock(pcm, st, true));
	assert.equal(open, true);
	let sig = 0, err = 0;
	for (let i = 0; i < pcm.length; i++) { sig += pcm[i] ** 2; err += (pcm[i] - out[i]) ** 2; }
	assert.ok(10 * Math.log10(sig / err) > 20);
});

test("a read gives the state and the blocks", async () => {
	const st = { pred: 0, idx: 0 };
	const blocks = [encodeBlock(tone(RXA.SAMPLES, 0), st, false), encodeBlock(tone(RXA.SAMPLES, RXA.SAMPLES), st, true)];
	// the radio's reply: status, version, flags, rate u32 (9600), lost u32 (3), count; the link hands on what follows the status
	const reply = new Uint8Array(12 + blocks.length * RXA.BLOCK);
	reply.set([0, 1, RXA.ON | RXA.FEEDING, 0x80, 0x25, 0, 0, 3, 0, 0, 0, blocks.length]);
	blocks.forEach((b, i) => reply.set(b, 12 + i * RXA.BLOCK));
	const link = { request: async (cmd, p) => { assert.equal(cmd, RXA.CMD); assert.equal(p[0], RXA.READ); return reply.subarray(1); } };
	const r = await rxAudio(link, RXA.READ);
	assert.deepEqual([r.on, r.feeding, r.rate, r.lost, r.blocks.length], [true, true, 9600, 3, 2]);
	assert.equal(rxBlock(r.blocks[1]).open, true);
});

test("the WAV is 16-bit mono at the stream's rate", () => {
	const w = wav16([Int16Array.of(1, -2, 3)], 9600);
	const v = new DataView(w.buffer);
	assert.equal(new TextDecoder().decode(w.subarray(0, 4)), "RIFF");
	assert.deepEqual([v.getUint16(22, true), v.getUint32(24, true), v.getUint16(34, true), v.getUint32(40, true)], [1, 9600, 16, 6]);
	assert.equal(v.getInt16(46, true), -2);
});
