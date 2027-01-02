// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The HA2 vendor bootloader's update mode over the programming cable (tools/ha2_ymodem.py): 115200 8N1, RTS on / DTR
// off, "1111" selects the download, YMODEM with 1 KB STX blocks and the CRC low byte first, EOT, EOT, null header,
// "4444" to start the new firmware. The bootloader itself is never written.

const SOH = 0x01, STX = 0x02, EOT = 0x04, ACK = 0x06, NAK = 0x15, CAN = 0x18, C = 0x43;
// The application area: to 0x080A9000, below the background picture and the storage (boards/ha2/memory.ld). OLD_MAX: what fits below the storage
// of bringup 32 and older (0x08050000), the most a radio that hasn't moved its storage up may be given
export const APP_BASE = 0x08004000, APP_MAX = 0x080A9000 - APP_BASE, OLD_MAX = 0x08050000 - APP_BASE, SRAM_LO = 0x20000000, SRAM_HI = 0x20038000;
export const BLOCK = 1024, RETRIES = 5;
const enc = s => new TextEncoder().encode(s);

export function crc16(d) {
  let c = 0;
  for (const b of d) { c ^= b << 8; for (let i = 0; i < 8; i++) c = c & 0x8000 ? ((c << 1) ^ 0x1021) & 0xFFFF : (c << 1) & 0xFFFF; }
  return c;
}
export function packet(num, payload) {          // CRC low byte first: the HA2 bootloader's order
  const n = payload.length, p = new Uint8Array(n + 5), c = crc16(payload);
  p[0] = n === BLOCK ? STX : SOH; p[1] = num & 0xFF; p[2] = ~num & 0xFF; p.set(payload, 3);
  p[n + 3] = c & 0xFF; p[n + 4] = c >> 8; return p;
}
export function header(name, size) {
  const d = new Uint8Array(BLOCK);
  d.set(enc(name.replace(/[^\x20-\x7e]/g, "?") + "\0" + size + "\0").slice(0, BLOCK)); return packet(0, d);
}
export const closing = () => packet(0, new Uint8Array(128));

// Whose image this is, from the text inside it: RadioVibe's ("RadioVibe HA2", every bringup has it), the stock
// firmware's ("Ailunce HA2", its Bluetooth name), else null. Another radio's RadioFoundry build or any other file has
// neither, and is refused before anything is written
const has = (img, ascii) => {
  const t = new TextEncoder().encode(ascii);
  for (let i = img.indexOf(t[0]); i >= 0 && i + t.length <= img.length; i = img.indexOf(t[0], i + 1)) {
    let k = 1;
    while (k < t.length && img[i + k] === t[k]) k++;
    if (k === t.length) return true;
  }
  return false;
};
export function imageKind(img) {
  return has(img, "RadioVibe HA2") ? "radiovibe" : has(img, "Ailunce HA2") ? "stock" : null;
}

export function checkImage(img) {
  if (!img.length) throw new Error("the file is empty");
  if (img.length > APP_MAX) throw new Error("the file is " + img.length + " bytes; the application area holds " + APP_MAX);
  if (img.length < 8) throw new Error("the file is too short to hold a vector table");
  const dv = new DataView(img.buffer, img.byteOffset), sp = dv.getUint32(0, true), reset = dv.getUint32(4, true);
  if (!(sp > SRAM_LO && sp <= SRAM_HI)) throw new Error("the first word (stack pointer 0x" + sp.toString(16) + ") is not in SRAM: not an HA2 application image");
  const r = reset & ~1;
  if (!(reset & 1) || r < APP_BASE || r >= APP_BASE + img.length)
    throw new Error("the reset vector 0x" + reset.toString(16) + " is not Thumb code inside the image");
  const kind = imageKind(img);
  if (!kind) throw new Error("this file isn't built for the HA2 (neither RadioVibe HA2 nor the stock Ailunce HA2 firmware): nothing was written");
  return { sp, reset, kind };
}

// A byte stream over any port with readable / writable streams (Web Serial, or the test double)
class Link {
  constructor(port, log) { this.port = port; this.log = log; this.buf = []; this.seen = ""; this.waiter = null; }
  async open() {
    this.writer = this.port.writable.getWriter(); this.reader = this.port.readable.getReader();
    this.loop = (async () => { try { for (;;) { const { value, done } = await this.reader.read(); if (done) break;
      if (value) { for (const b of value) this.buf.push(b); this.seen = (this.seen + String.fromCharCode(...value)).slice(-16384);
        const w = this.waiter; this.waiter = null; if (w) w(); } } } catch (e) {} })();
  }
  async close() {
    try { await this.reader.cancel(); await this.loop; this.reader.releaseLock(); } catch (e) {}
    try { this.writer.releaseLock(); } catch (e) {}
  }
  write(b) { return this.writer.write(b); }
  arrival(ms) { return new Promise(r => { const t = setTimeout(() => { this.waiter = null; r(); }, Math.max(0, ms));
    this.waiter = () => { clearTimeout(t); r(); }; }); }
  async byte(ms) {
    const end = Date.now() + ms;
    while (!this.buf.length) { const left = end - Date.now(); if (left <= 0) return null; await this.arrival(left); }
    return this.buf.shift();
  }
  async drain(quiet, limit) {
    const out = [], end = Date.now() + limit;
    while (Date.now() < end) { const b = await this.byte(quiet); if (b === null) break; out.push(b); }
    return out;
  }
}
function text(bytes) {
  let s = ""; for (const b of bytes) s += (b >= 32 && b < 127) || b === 10 || b === 9 ? String.fromCharCode(b) : b === 13 ? "" : "<" + b.toString(16).padStart(2, "0") + ">";
  return s.trim();
}
async function waitRequest(link, ms) {   // a 'C' followed by silence or another 'C' (not one inside menu text)
  const end = Date.now() + ms, junk = [];
  while (Date.now() < end) {
    const b = await link.byte(Math.min(500, end - Date.now()));
    if (b === null) continue;
    if (b === C) { const n = await link.byte(250);
      if (n === null || n === C) { if (text(junk)) link.log(text(junk)); await link.drain(50, 300); return true; }
      junk.push(b, n); } else junk.push(b);
  }
  if (text(junk)) link.log(text(junk)); return false;
}
async function answer(link, ms) {
  const end = Date.now() + ms;
  while (Date.now() < end) { const b = await link.byte(end - Date.now()); if (b === ACK || b === NAK || b === CAN) return b; }
  return null;
}

export async function flashHA2(port, img, name, { log, progress, reboot }) {
  checkImage(img);
  const link = new Link(port, log); await link.open();
  try {
    let ready = await waitRequest(link, 1500);
    if (!ready) {
      const menu = await link.drain(400, 1500); if (text(menu)) log(text(menu));
      for (let t = 1; t <= 2 && !ready; t++) {
        log("selecting the download (1111)" + (t > 1 ? ", again" : ""));
        await link.write(enc("1111")); ready = await waitRequest(link, t === 1 ? 3000 : 20000);
      }
    }
    if (!ready) throw new Error("the radio never asked for a file. Power it on with PTT + PF1 held (yellow LED), and pick the programming cable's port");
    if (/HA1G Radio IAP|HA1UV/.test(link.seen)) throw new Error("this bootloader belongs to an HA1G / HA1UV, not an HA2: nothing was written");
    log(/HA2 Radio IAP/.test(link.seen) ? "bootloader: HA2" : "note: the bootloader did not print its name; going by the file checks");

    const hdr = header(name, img.length); let a = null;
    for (let t = 1; t <= RETRIES; t++) {
      log("header: " + name + ", " + img.length + " bytes" + (t > 1 ? " (try " + t + ")" : ""));
      await link.drain(50, 300); await link.write(hdr); a = await answer(link, 3000);
      if (a === ACK) break;
      if (a === CAN) throw new Error("the bootloader refused the file at the header (too big, or not accepted)");
      if (t === RETRIES || !await waitRequest(link, 8000)) throw new Error("the header block was not acknowledged");
    }
    log("erasing the application area ...");
    for (const end = Date.now() + 30000; ;) {
      const b = await link.byte(Math.max(0, end - Date.now()));
      if (b === C) break;
      if (b === null) throw new Error("no request for data within 30 s of the header");
      if (b === CAN && await link.byte(1000) === CAN) throw new Error("the bootloader canceled the transfer after the header");
    }
    await link.drain(50, 300);

    const n = Math.ceil(img.length / BLOCK), t0 = Date.now();
    for (let i = 0; i < n; i++) {
      const d = new Uint8Array(BLOCK); d.set(img.subarray(i * BLOCK, (i + 1) * BLOCK));   // last block zero-padded
      const pkt = packet(i + 1, d);
      for (let t = 1; ; t++) {
        await link.write(pkt); const r = await answer(link, 20000);
        if (r === ACK) break;
        if (r === CAN) throw new Error("the bootloader canceled the transfer at block " + (i + 1));
        if (t === RETRIES) throw new Error("block " + (i + 1) + " was not acknowledged after " + RETRIES + " tries; the radio is still in update mode, write again");
        log("block " + (i + 1) + ": " + (r === NAK ? "NAK" : "no answer") + ", sending again");
      }
      progress(i + 1, n, (Date.now() - t0) / 1000);
    }
    await link.write(new Uint8Array([EOT])); const r1 = await link.byte(10000);
    await link.write(new Uint8Array([EOT])); const r2 = [await link.byte(10000)]; if (r2[0] !== null) r2.push(await link.byte(500));
    await link.write(closing()); const r3 = await link.byte(10000);
    const h = v => v === null || v === undefined ? "--" : v.toString(16).padStart(2, "0");
    log("end of transfer: " + h(r1) + " / " + r2.filter(v => v !== null).map(h).join("") + " / " + h(r3));
    if (r3 !== ACK && r3 !== C) throw new Error("the bootloader did not confirm the end of the file. Leave the radio on; if it is still in update mode, write again");
    await new Promise(r => setTimeout(r, 1000));
    const after = await link.drain(400, 3000); if (text(after)) log(text(after));
    if (reboot) { log("starting the new firmware (4444)"); await link.write(enc("4444"));
      const bye = await link.drain(400, 2000); if (text(bye)) log(text(bye)); }
    return n;
  } finally { await link.close(); }
}
