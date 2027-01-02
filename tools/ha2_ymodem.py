#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
"""Write an application image to an Ailunce (Retevis) HA2 through its vendor bootloader.

The bootloader ("HA2 Radio IAP Application") starts when the radio is powered on with PTT and PF1 held (the LED turns
red) and talks on the programming cable (or an adapter to it) at 115200 8N1. It prints a menu; "1111" selects the download, after which
it asks for a file the YMODEM way, with repeated 'C'. The transfer is YMODEM with 1 KB blocks (STX), the header block
1 KB too, and one difference from the standard: the CRC-16 (XMODEM polynomial) goes low byte first. After the header
the bootloader erases the application area (0x08004000 up), which takes seconds. The file ends with EOT, EOT and a
null header block; "4444" then leaves the bootloader for the new application. The bootloader itself is never
written, so a failed transfer is repeated from update mode.

Protocol facts as recorded by the Tempest project for its HA2 flasher (github.com/Tempitor/Tempest, checked on a
radio 2026-11-29); this file is RadioFoundry's own implementation of them.

Usage:  ha2_ymodem.py --port COM5 image.bin [--no-reboot] [--dry-run]
        ha2_ymodem.py --selftest        (runs the transfer against a simulated bootloader)
"""
import argparse
import os
import struct
import sys
import time

SOH, STX, EOT, ACK, NAK, CAN, CRC_REQ = 0x01, 0x02, 0x04, 0x06, 0x15, 0x18, 0x43

BAUD = 115200
APP_BASE = 0x08004000
FLASH_END = 0x08100000		# AT32F403AVG: 1 MB
APP_END = 0x080A9000		# above it: the background picture and custom font, then the storage (boards/ha2/flash_ha2.c)
APP_MAX = APP_END - APP_BASE
OLD_MAX = 0x08050000 - APP_BASE	# below bringup 32's storage: larger goes only to a radio that moved it (--storage-moved)
SRAM_LO, SRAM_HI = 0x20000000, 0x20038000	# up to the 224 KB SRAM option
SELECT, LEAVE = b"1111", b"4444"
BLOCK = 1024
RETRIES = 5


class Ha2Error(Exception):
    pass


def crc16(data):
    """CRC-16/XMODEM (polynomial 0x1021, initial 0)."""
    c = 0
    for b in data:
        c ^= b << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    return c


def packet(num, payload):
    """One block: SOH (128 bytes) or STX (1 KB), the number and its complement, the payload, the CRC low byte
    first (the HA2 bootloader's order)."""
    start = STX if len(payload) == BLOCK else SOH
    c = crc16(payload)
    return bytes((start, num & 0xFF, ~num & 0xFF)) + bytes(payload) + bytes((c & 0xFF, c >> 8))


def header(name, size):
    """Block 0: the file name and its size in decimal, NUL-terminated, in a 1 KB block (as the vendor CPS sends)."""
    meta = name.encode("ascii", "replace") + b"\0" + str(size).encode() + b"\0"
    return packet(0, meta[:BLOCK].ljust(BLOCK, b"\0"))


def closing():
    """The null header that ends a YMODEM batch: block 0 of 128 zero bytes."""
    return packet(0, bytes(128))


def check_image(img):
    """Refuse what isn't an application image for this bootloader: too big, or no vector table at its start."""
    if not img:
        raise Ha2Error("the image is empty")
    if len(img) > APP_MAX:
        raise Ha2Error("the image is %d bytes; the application area holds %d" % (len(img), APP_MAX))
    if len(img) < 8:
        raise Ha2Error("the image is too short to hold a vector table")
    sp, reset = struct.unpack_from("<II", img, 0)
    if not (SRAM_LO < sp <= SRAM_HI):
        raise Ha2Error("the first word (stack pointer 0x%08X) is not in SRAM: not an HA2 application image" % sp)
    if not (reset & 1) or not (APP_BASE <= (reset & ~1) < APP_BASE + len(img)):
        raise Ha2Error("the reset vector 0x%08X is not Thumb code inside the image (linked at 0x%08X?)" % (reset, APP_BASE))
    return sp, reset


class Link:
    """A serial port with a read buffer and a log of what the radio printed."""

    def __init__(self, port, log):
        self.port, self.log, self.seen, self.buf = port, log, bytearray(), bytearray()

    def write(self, data):
        self.port.write(data)
        self.port.flush()

    def _fill(self, timeout):
        self.port.timeout = max(0.0, timeout)
        chunk = self.port.read(max(1, self.port.in_waiting))
        if chunk:
            self.buf += chunk
            self.seen += chunk
            del self.seen[:-16384]
        return bool(chunk)

    def byte(self, timeout):
        end = time.monotonic() + timeout
        while not self.buf:
            left = end - time.monotonic()
            if left <= 0 or not self._fill(min(left, 0.2)):
                if time.monotonic() >= end:
                    return None
        b = self.buf[0]
        del self.buf[0]
        return b

    def drain(self, quiet=0.3, limit=3.0):
        """Read until `quiet` seconds of silence (at most `limit`); return the bytes."""
        out, end = bytearray(), time.monotonic() + limit
        while time.monotonic() < end:
            b = self.byte(quiet)
            if b is None:
                break
            out.append(b)
        return bytes(out)


def show(log, data):
    text = "".join(chr(b) if (32 <= b < 127 or b in (9, 10)) else ("" if b == 13 else "<%02x>" % b) for b in data)
    if text.strip():
        log(text.rstrip())


def wait_request(link, timeout):
    """The bootloader's 'C' asking for a file. Menu text can hold a 'C' ("Copyright"): a real request is followed by
    silence or another 'C'."""
    end, junk = time.monotonic() + timeout, bytearray()
    while time.monotonic() < end:
        b = link.byte(min(0.5, end - time.monotonic()))
        if b is None:
            continue
        if b == CRC_REQ:
            nxt = link.byte(0.25)
            if nxt is None or nxt == CRC_REQ:
                show(link.log, junk)
                time.sleep(0.03)
                link.drain(0.05, 0.3)
                return True
            junk += bytes((b, nxt))
        else:
            junk.append(b)
    show(link.log, junk)
    return False


def answer(link, timeout):
    """The first ACK, NAK or CAN (other bytes, such as a 'C', are not an answer)."""
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        b = link.byte(end - time.monotonic())
        if b in (ACK, NAK, CAN):
            return b
    return None


def family_check(seen):
    """The bootloader names its radio in its menu. HA1G and HA1UV loaders print 'HA1G Radio IAP'."""
    text = seen.decode("latin-1")
    if "HA2 Radio IAP" in text:
        return True
    if "HA1G Radio IAP" in text or "HA1UV" in text:
        raise Ha2Error("this bootloader belongs to an HA1G / HA1UV, not an HA2: nothing was written")
    return None


def flash(port, img, name, log=print, reboot=True, progress=None):
    check_image(img)
    link = Link(port, log)
    try:
        port.rts, port.dtr = True, False	# as the vendor CPS sets them
    except (AttributeError, OSError):
        log("note: could not set RTS/DTR")

    ready = wait_request(link, 1.5)
    if not ready:
        show(log, link.drain(0.4, 1.5))
        for attempt in (1, 2):
            log("selecting the download (%s)%s" % (SELECT.decode(), "" if attempt == 1 else ", again"))
            link.write(SELECT)
            if wait_request(link, 3.0 if attempt == 1 else 20.0):
                ready = True
                break
    if not ready:
        raise Ha2Error("the radio never asked for a file. Power it on with PTT and PF1 held (red LED), and check the "
                       "port is the programming cable's")
    named = family_check(link.seen)
    log("bootloader: HA2" if named else "note: the bootloader did not print its name; going by the image checks")

    hdr = header(name, len(img))
    for attempt in range(1, RETRIES + 1):
        log("header: %s, %d bytes%s" % (name, len(img), "" if attempt == 1 else " (try %d)" % attempt))
        link.drain(0.05, 0.3)
        link.write(hdr)
        a = answer(link, 3.0)
        if a == ACK:
            break
        if a == CAN:
            raise Ha2Error("the bootloader refused the file at the header (too big, or not accepted)")
        if attempt == RETRIES or not wait_request(link, 8.0):
            raise Ha2Error("the header block was not acknowledged")

    log("erasing the application area ...")
    end = time.monotonic() + 30.0
    while True:	# the 'C' that asks for block 1 comes once the erase is done
        b = link.byte(max(0.0, end - time.monotonic()))
        if b == CRC_REQ:
            break
        if b is None:
            raise Ha2Error("no request for data within 30 s of the header (erase not finished?)")
        if b == CAN and link.byte(1.0) == CAN:
            raise Ha2Error("the bootloader canceled the transfer after the header")
    time.sleep(0.05)
    link.drain(0.05, 0.3)

    blocks = (len(img) + BLOCK - 1) // BLOCK
    t0 = time.monotonic()
    for i in range(blocks):
        # the last block padded with zeros, as the vendor CPS does
        pkt = packet(i + 1, img[i * BLOCK:(i + 1) * BLOCK].ljust(BLOCK, b"\0"))
        for attempt in range(1, RETRIES + 1):
            link.write(pkt)
            a = answer(link, 20.0)
            if a == ACK:
                break
            if a == CAN:
                raise Ha2Error("the bootloader canceled the transfer at block %d" % (i + 1))
            if attempt == RETRIES:
                raise Ha2Error("block %d was not acknowledged after %d tries; the radio is still in update mode, "
                               "write again" % (i + 1, RETRIES))
            log("block %d: %s, sending again" % (i + 1, "NAK" if a == NAK else "no answer"))
        if progress:
            progress(i + 1, blocks, time.monotonic() - t0)

    # End of file: EOT, EOT (the bootloader answers NAK, then ACK and 'C'), then the null header, answered by ACK or
    # 'C'. The bytes the radio gave on the hardware: one, two, one
    link.write(bytes((EOT,)))
    r1 = link.byte(10.0)
    link.write(bytes((EOT,)))
    r2 = [link.byte(10.0)]
    if r2[0] is not None:
        r2.append(link.byte(0.5))
    link.write(closing())
    r3 = link.byte(10.0)
    fmt = lambda v: "--" if v is None else "%02x" % v
    log("end of transfer: %s / %s / %s" % (fmt(r1), "".join(fmt(v) for v in r2 if v is not None) or "--", fmt(r3)))
    if r3 not in (ACK, CRC_REQ):
        raise Ha2Error("the bootloader did not confirm the end of the file. Leave the radio on; if it is still in "
                       "update mode, write again")
    time.sleep(1.0)
    show(log, link.drain(0.4, 3.0))
    if reboot:
        log("leaving the bootloader (%s)" % LEAVE.decode())
        link.write(LEAVE)
        show(log, link.drain(0.4, 2.0))
    return blocks


# ---------------------------------------------------------------------------------------------------------------
# A simulated bootloader, for the self-test and the host tests: it keeps the protocol's rules and the flash it would
# write, so a test can compare the result with the image.

class FakeBootloader:
    """Behaves like a serial port connected to an HA2 in update mode."""
    MENU = (b"\r\n=================================\r\n  HA2 Radio IAP Application\r\n"
            b"=================================\r\n  Download image to the internal Flash ------ 1111\r\n"
            b"  Return to System ------------------------ 4444\r\n")

    def __init__(self, nak_block=None, cancel_header=False):
        self.out = bytearray(self.MENU)
        self.inbuf = bytearray()
        self.state = "menu"
        self.flash = bytearray()
        self.size = None
        self.next_block = 0
        self.eots = 0
        self.rebooted = False
        self.nak_block = nak_block
        self.cancel_header = cancel_header
        self.timeout = 0.0
        self.rts = self.dtr = None

    # the pyserial surface Link uses
    @property
    def in_waiting(self):
        return len(self.out)

    def flush(self):
        pass

    def read(self, n):
        n = min(n, len(self.out))
        data = bytes(self.out[:n])
        del self.out[:n]
        return data

    def write(self, data):
        self.inbuf += data
        self._run()

    def _run(self):
        while self.inbuf:
            if self.state == "menu":
                if self.inbuf.startswith(SELECT):
                    del self.inbuf[:4]
                    self.out += b"\r\nWaiting for the file to be sent ... (press 'a' to abort)\r\nCC"
                    self.state = "header"
                elif self.inbuf.startswith(LEAVE) and self.flash:
                    del self.inbuf[:4]
                    self.rebooted = True
                elif len(self.inbuf) >= 4 or not (SELECT.startswith(bytes(self.inbuf)) or LEAVE.startswith(bytes(self.inbuf))):
                    del self.inbuf[0]
                else:
                    return
            elif self.state in ("header", "data", "closing"):
                if self.state == "data" and self.inbuf[0] == EOT:
                    del self.inbuf[0]
                    self.eots += 1
                    if self.eots == 1:
                        self.out.append(NAK)
                    else:
                        self.out += bytes((ACK, CRC_REQ))
                        self.state = "closing"
                    continue
                start = self.inbuf[0]
                size = BLOCK if start == STX else 128 if start == SOH else None
                if size is None:
                    del self.inbuf[0]
                    continue
                if len(self.inbuf) < size + 5:
                    return
                pkt = bytes(self.inbuf[:size + 5])
                del self.inbuf[:size + 5]
                num, inv, data = pkt[1], pkt[2], pkt[3:3 + size]
                crc = pkt[3 + size] | pkt[4 + size] << 8	# low byte first
                if (num ^ inv) != 0xFF or crc != crc16(data):
                    self.out.append(NAK)
                    continue
                if self.state == "header":
                    if num != 0 or size != BLOCK:
                        self.out.append(NAK)
                        continue
                    if self.cancel_header:
                        self.out += bytes((CAN, CAN))
                        self.state = "menu"
                        continue
                    name, sz = data.split(b"\0")[:2]
                    self.size = int(sz)
                    if self.size > APP_MAX:
                        self.out += bytes((CAN, CAN))
                        self.state = "menu"
                        continue
                    self.out += bytes((ACK, CRC_REQ))	# 'C' once the erase is done
                    self.state, self.next_block = "data", 1
                elif self.state == "data":
                    if num == (self.next_block - 1) & 0xFF:
                        self.out.append(ACK)	# a repeat of the block just taken
                        continue
                    if num != self.next_block & 0xFF:
                        self.out += bytes((CAN, CAN))
                        self.state = "menu"
                        continue
                    if self.nak_block == self.next_block:
                        self.nak_block = None
                        self.out.append(NAK)
                        continue
                    self.flash += data
                    self.next_block += 1
                    self.out.append(ACK)
                else:	# closing: the null header
                    if num == 0 and not any(data):
                        self.out.append(ACK)
                        self.out += b"\r\nProgramming Completed Successfully!\r\n" + self.MENU
                        self.state = "menu"
                    else:
                        self.out.append(NAK)

    def written(self):
        return bytes(self.flash[:self.size])


def selftest():
    import random
    rnd = random.Random(1)
    body = bytes(rnd.randrange(256) for _ in range(5000))
    img = struct.pack("<II", 0x20018000, APP_BASE + 0x1C1) + body
    quiet = lambda s: None
    fake = FakeBootloader(nak_block=3)
    blocks = flash(fake, img, "test.bin", log=quiet)
    assert fake.written() == img, "the simulated flash differs from the image"
    assert fake.rebooted and blocks == 5
    for bad, why in ((b"\0" * 8, "stack pointer"), (struct.pack("<II", 0x20018000, 0x08000101) + body, "reset vector"),
                     (struct.pack("<II", 0x20018000, APP_BASE + 0x101) + bytes(APP_MAX), "holds")):
        try:
            flash(FakeBootloader(), bad, "bad.bin", log=quiet)
            raise AssertionError("accepted an image with a bad " + why)
        except Ha2Error as e:
            assert why in str(e), e
    try:
        flash(FakeBootloader(cancel_header=True), img, "test.bin", log=quiet)
        raise AssertionError("a canceled header went on")
    except Ha2Error as e:
        assert "refused" in str(e)
    print("ha2_ymodem selftest passed")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("image", nargs="?")
    ap.add_argument("--port", help="the programming cable's serial port (COM5, /dev/ttyUSB0)")
    ap.add_argument("--no-reboot", action="store_true", help="stay in the bootloader after writing")
    ap.add_argument("--dry-run", action="store_true", help="check the image and stop")
    ap.add_argument("--storage-moved", action="store_true",
                    help="the radio already runs bringup 33 or later: an image over 304 KB may be written")
    ap.add_argument("--selftest", action="store_true", help="run against a simulated bootloader")
    a = ap.parse_args()
    if a.selftest:
        selftest()
        return 0
    if not a.image:
        ap.error("an image file is needed")
    img = open(a.image, "rb").read()
    try:
        sp, reset = check_image(img)
    except Ha2Error as e:
        print("refused:", e, file=sys.stderr)
        return 2
    print("%s: %d bytes, %d blocks, SP 0x%08X, reset 0x%08X" % (a.image, len(img), (len(img) + BLOCK - 1) // BLOCK, sp, reset))
    if len(img) > OLD_MAX and not a.storage_moved:
        print("refused: the image is over 304 KB and would overwrite the settings and codeplug of a radio on bringup 32 "
              "or older. Install bringup 33 first; if the radio already runs it, add --storage-moved", file=sys.stderr)
        return 2
    if a.dry_run:
        return 0
    if not a.port:
        ap.error("--port is needed")
    import serial	# pyserial
    with serial.Serial(a.port, BAUD, bytesize=8, parity="N", stopbits=1, timeout=0.2, rtscts=False, dsrdtr=False) as port:
        def prog(done, total, secs):
            if done == total or done % 32 == 0:
                print("  %d/%d blocks, %.0f s" % (done, total, secs))
        try:
            flash(port, img, os.path.basename(a.image), reboot=not a.no_reboot, progress=prog)
        except Ha2Error as e:
            print("failed:", e, file=sys.stderr)
            return 1
    print("done")
    return 0


if __name__ == "__main__":
    sys.exit(main())
