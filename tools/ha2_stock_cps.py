#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""Read an Ailunce HA2's codeplug from its STOCK firmware, the way the factory CPS does (read only).

  ha2_stock_cps.py --port COM5 read ha2-stock.bin      handshake, read every block, save the image
  ha2_stock_cps.py info ha2-stock.bin                  decode a saved image's header, zones and channels
  ha2_stock_cps.py frames                              print the frames it would send (no radio)

The radio must run the stock firmware, switched on normally (not in update mode), programming cable in. Nothing is
written to the radio. The protocol and layout come from the factory CPS (RetevisCps 1.4.2, CpsHelper.dll:
RDTP_RRCP_ReadAndWrite, HA2Cps, HA2ReadUtil, HA2DataModel); see docs/spec/ha2-stock-cps.md. Not yet run against a
radio: the first run prints every frame and reply (--verbose) so a mismatch can be found.

Frames (all multi-byte numbers little endian):
  "RDTP" | 01 00 00 00 00 00 00 00 | length (2: the bytes after it, up to the CRC) | body | CRC-16/ARC (2, low byte
  first) over everything before it | FF
Bodies:
  handshake   00 00 00 00 01 00 | radio type "Ailunce HA2", zero padded to 32 | password (optional, up to 9 bytes)
  read        type | 02 | 00 00 | 01 00 | page (2)                   (pages count from 1)
  write       type | 00 | page (2) | page count (2) | data           (not used here)
Replies: the same framing; byte 14 the type, 15 a status, 16-17 the page, 18-19 the page count, data from byte 20 to
the CRC.
"""
import argparse
import struct
import sys
import time

RADIO_TYPE = "Ailunce HA2"
HEAD = b"RDTP" + bytes([1, 0, 0, 0, 0, 0, 0, 0])
IMAGE_SIZE = 130362                    # HA2Cps.Read: AllStepsLen; the CPS's .bin adds the commissioning block after

# NewCloneTypeEnum (block type on the wire) -> NewFileAddrReadEnum (offset in the image), in the CPS's read order
BLOCKS = [
    ("radioHead", 0x02, 0x00000), ("radioInfo", 0x03, 0x0000E), ("radioVer", 0x04, 0x00052),
    ("settingData", 0x06, 0x0005C), ("zoneData", 0x07, 0x000F4), ("chData", 0x08, 0x00A16),
    ("vfoCHData", 0x09, 0x0B218), ("scanData", 0x0B, 0x0B298), ("vfoScanData", 0x0C, 0x0C0BA),
    ("alarmData", 0x0D, 0x0C0FE), ("fMData", 0x0E, 0x0C200), ("dTMFData", 0x0F, 0x0C802),
    ("outFactoryData", 0x11, 0x1EC1E), ("aprsData", 0x26, 0x0CC6E), ("gpsSettingData", 0x33, 0x11812),
    ("radioAliasData", 0x35, 0x14038),
]

CRC_TAB = []
for _i in range(256):
    _c = _i
    for _ in range(8):
        _c = (_c >> 1) ^ 0xA001 if _c & 1 else _c >> 1
    CRC_TAB.append(_c)


def crc16(data):
    """CRC-16/ARC: reflected 0x8005 (table 0xA001), initial 0 (RetevisCps.Utils CRCUtil.getCRCBytes)"""
    c = 0
    for b in data:
        c = (c >> 8) ^ CRC_TAB[(c ^ b) & 0xFF]
    return c


def frame(body):
    f = HEAD + struct.pack("<H", len(body)) + body
    return f + struct.pack("<H", crc16(f)) + b"\xff"


def handshake_frame(password=b""):
    return frame(bytes([0, 0, 0, 0, 1, 0]) + RADIO_TYPE.encode("ascii").ljust(32, b"\0") + password[:9])


def read_frame(block_type, page):
    return frame(bytes([block_type, 0x02, 0, 0, 1, 0]) + struct.pack("<H", page))


class Reply:
    def __init__(self, raw):
        self.raw = raw
        self.type = raw[14] if len(raw) > 14 else None
        self.status = raw[15] if len(raw) > 15 else None
        self.page = struct.unpack_from("<H", raw, 16)[0] if len(raw) >= 18 else None
        self.pages = struct.unpack_from("<H", raw, 18)[0] if len(raw) >= 20 else None
        self.data = raw[20:-3] if len(raw) > 23 else b""

    def __repr__(self):
        return (f"type {self.type:#04x} status {self.status} page {self.page}/{self.pages} data {len(self.data)}"
                if self.type is not None else f"short reply {self.raw.hex()}")


class Link:
    def __init__(self, port, verbose=False, timeout=1.5):
        import serial  # pyserial
        self.s = serial.Serial(port, 115200, bytesize=8, parity="N", stopbits=1, timeout=0.05, rtscts=False)
        self.s.rts = True                  # as the CPS (RtsEnable); DTR left as the driver has it
        self.verbose = verbose
        self.timeout = timeout

    def _read_frame(self):
        """One reply frame: 12 header bytes, the length, the body, CRC and FF; checked"""
        end = time.monotonic() + self.timeout
        buf = b""
        while time.monotonic() < end:
            buf += self.s.read(512)
            i = buf.find(b"RDTP")
            if i < 0 or len(buf) < i + 14:
                continue
            n = struct.unpack_from("<H", buf, i + 12)[0]
            total = 14 + n + 3
            if len(buf) >= i + total:
                f = buf[i:i + total]
                ok = struct.unpack_from("<H", f, total - 3)[0] == crc16(f[:total - 3]) and f[-1] == 0xFF
                if self.verbose:
                    print(f"  <- {f.hex()} {'' if ok else '(CRC or end byte wrong)'}", file=sys.stderr)
                return Reply(f) if ok else None
        if self.verbose:
            print(f"  <- (timeout) {buf.hex()}", file=sys.stderr)
        return None

    def ask(self, f, tries=3):
        for _ in range(tries):
            self.s.reset_input_buffer()
            if self.verbose:
                print(f"  -> {f.hex()}", file=sys.stderr)
            self.s.write(f)
            r = self._read_frame()
            if r is not None:
                return r
        return None

    def handshake(self, password=b""):
        r = self.ask(handshake_frame(password))
        if r is None:
            raise SystemExit("no answer to the handshake: is the radio on the stock firmware, switched on normally, "
                             "with the programming cable in?")
        return r

    def read_block(self, block_type):
        r = self.ask(read_frame(block_type, 1))
        if r is None or r.type != block_type:
            raise SystemExit(f"block {block_type:#04x}: no answer or a wrong one ({r})")
        data = bytearray(r.data)
        pages = r.pages or 1
        for page in range(2, pages + 1):
            r = self.ask(read_frame(block_type, page))
            if r is None or r.type != block_type or r.page != page:
                raise SystemExit(f"block {block_type:#04x} page {page}/{pages}: no answer or a wrong one ({r})")
            data += r.data
        return bytes(data), pages


def read_image(port, out, verbose=False, password=b""):
    link = Link(port, verbose)
    r = link.handshake(password)
    print(f"handshake: {r}", file=sys.stderr)
    img = bytearray(IMAGE_SIZE)
    for name, t, off in BLOCKS:
        data, pages = link.read_block(t)
        end = min(off + len(data), IMAGE_SIZE)
        img[off:end] = data[:end - off]
        print(f"{name:15s} type {t:#04x} at {off:#07x}: {len(data)} bytes in {pages} pages", file=sys.stderr)
    with open(out, "wb") as f:
        f.write(img)
    print(f"saved {out} ({IMAGE_SIZE} bytes); the radio is unchanged. Turn it off and on to leave programming mode.",
          file=sys.stderr)


# --- decoding a saved image (HA2DataModel; Pack = 1) ---
CH_FMT = "<14sBBIIBBBBBBBBBBBBI"          # ChannelInfo, 40 bytes
CH_SIZE = struct.calcsize(CH_FMT)
ZONE_SIZE = 14 + 2 + 64 * 2


def cstr(b):
    return b.split(b"\0")[0].split(b"\xff")[0].decode("ascii", "replace").strip()


POWER_NAMES = {0: "Low", 1: "Middle", 2: "High"}
BW_NAMES = {1: "12.5KHz", 3: "25KHz"}


def _tone(t, v):
    """(type 0 none / 1 CTCSS / 2 DCS / 3 inverted DCS, high 4 bits, low 8 bits) as the export's fields"""
    return (t >> 6) & 3, format(t & 0x0F, "04b"), format(v, "08b")


def to_export(d):
    """A stock image as the factory CPS's JSON export has it (the fields tools/ha2_import.py reads)"""
    out = {"RadioType": "HA2", "HA2_ChannelData": [], "HA2_ZoneData": []}
    cn = struct.unpack_from("<H", d, 0xA16)[0]
    cl = struct.unpack_from("<1024H", d, 0xA18)
    base = 0xA18 + 2048
    for k in range(min(cn, 1024)):
        f = struct.unpack_from(CH_FMT, d, base + k * CH_SIZE)
        pro = f[2]
        rt, rh, rl = _tone(f[5], f[6])
        tt, th, tl = _tone(f[8], f[9])
        out["HA2_ChannelData"].append({
            "ChNum": cl[k], "ChNumStr": str(cl[k]), "ChannelStatus": True, "ChannelSheetName": cstr(f[0]),
            "ChannelMode": f[1], "ReciverFre": f[3] / 1e6, "LaunchFre": f[4] / 1e6,
            "BandWidthName": BW_NAMES.get(pro & 3, "12.5KHz"), "ChannelPowerName": POWER_NAMES.get((pro >> 2) & 3, "Low"),
            "ReciverValueType": rt, "ReciverHighValue": rh, "ReciverLowValue": rl,
            "LaunchValueType": tt, "LaunchHighValue": th, "LaunchLowValue": tl,
            "LaunchPermissionsName": "Receive Only" if f[10] == 3 else "Always",
        })
    zn = struct.unpack_from("<H", d, 0xF4)[0]
    for k in range(min(zn, 16)):
        z = d[0x116 + k * ZONE_SIZE:0x116 + (k + 1) * ZONE_SIZE]
        cnt = min(struct.unpack_from("<H", z, 14)[0], 64)
        out["HA2_ZoneData"].append({"AreaSheeStatus": True, "AreaSheetName": cstr(z[:14]),
                                    "AreaChannelList": list(struct.unpack_from("<64H", z, 16)[:cnt])})
    alias = cstr(d[0x14038 + 2 + 60:0x14038 + 2 + 60 + 8])
    if alias:
        out["HA2_RadioAliasData"] = [{"Alias": alias}]
    return out


def info(path):
    d = open(path, "rb").read()
    model = cstr(d[0x0E:0x0E + 32])
    serial_no = cstr(d[0x0E + 34:0x0E + 50])
    fmin, fmax = struct.unpack_from("<II", d, 0x0E + 50)
    print(f"model {model!r} serial {serial_no!r} range {fmin} - {fmax}")
    zn = struct.unpack_from("<H", d, 0xF4)[0]
    zl = struct.unpack_from("<16H", d, 0xF6)
    print(f"zones: {zn}, list {list(zl[:zn])}")
    for k in range(min(zn, 16)):
        z = d[0x116 + k * ZONE_SIZE:0x116 + (k + 1) * ZONE_SIZE]
        cnt = struct.unpack_from("<H", z, 14)[0]
        print(f"  zone {k}: {cstr(z[:14])!r} {cnt} channels {list(struct.unpack_from('<64H', z, 16)[:min(cnt, 64)])}")
    cn = struct.unpack_from("<H", d, 0xA16)[0]
    cl = struct.unpack_from("<1024H", d, 0xA18)
    print(f"channels: {cn}")
    base = 0xA18 + 2048
    for k in range(min(cn, 1024)):
        f = struct.unpack_from(CH_FMT, d, base + k * CH_SIZE)
        print(f"  {cl[k]:4d} {cstr(f[0]):14s} mode {f[1]} pro {f[2]:#04x} rx {f[3]} tx {f[4]} "
              f"rxtone {f[5]}/{f[6]} sql {f[7]} txtone {f[8]}/{f[9]} permit {f[10]} switch {f[11]:#04x}")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    ap.add_argument("--verbose", action="store_true", help="print every frame sent and received")
    ap.add_argument("--password", default="", help="the CPS read password, if one is set")
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("read")
    r.add_argument("out")
    i = sub.add_parser("info")
    i.add_argument("image")
    sub.add_parser("frames")
    a = ap.parse_args(argv)
    if a.cmd == "read":
        if not a.port:
            ap.error("read needs --port")
        read_image(a.port, a.out, a.verbose, a.password.encode("ascii"))
    elif a.cmd == "info":
        info(a.image)
    else:
        print("handshake", handshake_frame().hex())
        for name, t, _ in BLOCKS[:3]:
            print(f"read {name} page 1", read_frame(t, 1).hex())


if __name__ == "__main__":
    main()
