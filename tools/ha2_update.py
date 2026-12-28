#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""ha2_update: install a RadioVibe build on a running HA2 over the programming cable, then write a report.

No key combination and no power cycle: the running firmware loads the flash stub (stub/at32f403a) into RAM over the
debug link, the stub installs the build (only the 4 KB sectors that changed, each verified by CRC, the first word
last), and the radio restarts into it. Then the debug link is asked for its version, diagnostics, state and log, and
a screenshot is taken, all into one folder to send back.

    python tools/ha2_update.py --port COM5 "firmware/RadioVibe HA2 bringup21.bin"
    python tools/ha2_update.py --port COM5 --report-only                the report alone, nothing installed
    python tools/ha2_update.py --port COM5 --report-only --squelch-log 120   plus 2 minutes of squelch readings

The report goes to reports/RadioVibe report DATE TIME in the tools folder (next to tools/ and firmware/), --out
elsewhere.

The radio must be on and running RadioVibe bringup 14 or later (the first with the stub entry). If anything goes wrong
part way, run the same command again: a stub left running is picked up and the install carries on. The vendor
bootloader's update mode (PTT + side key 1 at power-on, ha2_ymodem.py) is never touched and stays the way back.
Needs Python 3 and pyserial (pip install pyserial).
"""
import argparse
import datetime
import os
import subprocess
import threading
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
OLD_MAX = 0x08050000 - 0x08004000	# the most that fits below bringup 32's storage (boards/ha2/memory.ld)


def find(name):
    """A helper script next to this one (the tools bundle) or where the repository keeps it"""
    for p in (os.path.join(HERE, name), os.path.join(HERE, "stub", name), os.path.join(HERE, "..", "stub", name)):
        if os.path.isfile(p):
            return p
    sys.exit("ha2_update: %s is missing next to this script" % name)


def run(cmd, log, timeout):
    """Run a helper, echo its output as it comes (the install's sector steps count up live) and keep it; its exit
    code"""
    log.write("\n$ %s\n" % " ".join(cmd))
    log.flush()
    if cmd and cmd[0] == sys.executable:
        cmd = [cmd[0], "-u"] + cmd[1:]     # the helper's lines unbuffered, so they arrive as it prints them
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1,
                         encoding="utf-8", errors="replace")
    timer = threading.Timer(timeout, p.kill)
    timer.start()
    try:
        for line in p.stdout:
            log.write(line)
            log.flush()
            sys.stdout.write(line)
            sys.stdout.flush()
        p.wait()
    finally:
        timed_out = not timer.is_alive() and p.returncode != 0
        timer.cancel()
    if timed_out:
        log.write("(timed out after %d s)\n" % timeout)
        print("  timed out")
        return 124
    return p.returncode


def aprs_capture(port, out, log):
    """Bringup 38 and later keep the APRS receive audio's last 1.7 s, stopped after a signal (bringup 39; bringup 38:
    an FCS error) or a frame that decodes (the diagnostics line 'APRS cap ADDR STATE'). Save it as aprs_capture.wav (8-bit, its own rate) and start
    it recording again. Nothing to do on older builds or while it is still recording"""
    import struct
    import wave
    sys.path.insert(0, os.path.dirname(find("rfoundry_debug.py")))
    import rfoundry_debug as rd
    with rd.DebugLink(port) as link:
        _, lines = link.diag()
        cap = [ln.split() for ln in lines if ln.startswith("APRS cap ")]
        if not cap:
            return
        addr, state = int(cap[0][2], 16), cap[0][3]
        log.write("\nAPRS capture at 0x%08X: %s\n" % (addr, state))
        if state == "rec":
            print("-- APRS capture: no frame heard since the last report (still recording)")
            return
        link.mem_arm()
        magic, st, pos, rate, length, fcs, good = link.mem_read(addr, 4, 7)
        if magic != 0x50414341 or not 1024 <= length <= 65536:
            log.write("APRS capture: header not found\n")
            return
        data = bytearray()
        while len(data) < length:          # 64 words a request: the radio's peek limit (DL_MEM_PEEK_MAX)
            n = min(64, (length - len(data) + 3) // 4)
            for w in link.mem_read(addr + 28 + len(data), 4, n):
                data += w.to_bytes(4, "little")
        data = data[:length]
        # Bringup 41 and later: a state byte per 64 samples after the samples (amplifier, chip audio, squelch)
        nfl = length // 64
        flags = bytearray()
        try:
            while len(flags) < nfl:
                n = min(64, (nfl - len(flags) + 3) // 4)
                for w in link.mem_read(addr + 28 + length + len(flags), 4, n):
                    flags += w.to_bytes(4, "little")
            flags = flags[:nfl]
        except Exception:
            flags = bytearray()
        if pos >= length:
            k = pos % length
            data = data[k:] + data[:k]
            if flags:
                flags = flags[k // 64:] + flags[:k // 64]
        else:
            data = data[:pos]
            flags = flags[:(pos + 63) // 64]
        if flags:
            with open(os.path.join(out, "aprs_capture_state.csv"), "w") as fs:
                fs.write("sample,amplifier,chip_audio,squelch_open,level_min,level_max\n")
                for i, f in enumerate(flags):
                    blk = data[i * 64:(i + 1) * 64] or b"\x00"
                    fs.write("%d,%d,%d,%d,%d,%d\n" % (i * 64, f & 1, f >> 1 & 1, f >> 2 & 1, min(blk), max(blk)))
        path = os.path.join(out, "aprs_capture.wav")
        with wave.open(path, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(1)
            w.setframerate(rate)
            w.writeframes(bytes(data))
        lo, hi = (min(data), max(data)) if data else (0, 0)
        clip = sum(1 for v in data if v in (0, 255))
        log.write("APRS capture: %d samples at %d Hz, stopped at %s, level %d..%d, %d at the rails\n"
                  % (len(data), rate, "a signal" if st == 1 else "a good frame", lo, hi, clip))
        link.mem_write(addr + 4, 0, 4)          # record again
        print("-- APRS capture saved (stopped at %s)" % ("a signal" if st == 1 else "a good frame"))


def p25_capture(port, out, log):
    """Bringup 46 and later: about a second of PA6 at 24 kHz, twice: the BK4819 in its digital receive mode (the flat
    discriminator a soft modem reads) and in FM audio. Saved as p25_digital.wav and p25_fm.wav (16-bit, 24 kHz) for the
    P25 decode experiment. Park the radio on a P25 frequency with traffic first"""
    import struct
    import wave
    sys.path.insert(0, os.path.dirname(find("rfoundry_debug.py")))
    import rfoundry_debug as rd
    with rd.DebugLink(port) as link:
        _, lines = link.diag()
        cap = [ln.split() for ln in lines if ln.startswith("P25 cap ")]
        if not cap:
            print("-- P25 capture: this build has none (bringup 46 or later)")
            return
        addr = int(cap[0][2], 16)
        magic = link.mem_read(addr, 4, 1)[0]
        if magic == 0x45353250:		# bringup 49: FM audio at lower gains, so it fits the input; the gain word too
            runs = ((1, "p25_fm.wav"), (1 | 6 << 8, "p25_fm_-6dB.wav"), (1 | 9 << 8, "p25_fm_-9dB.wav"),
                    (1 | 12 << 8, "p25_fm_-12dB.wav"), (1 | 15 << 8, "p25_fm_-15dB.wav"), (1 | 18 << 8, "p25_fm_-18dB.wav"),
                    (5 | 12 << 8, "p25_fm_nodeemph_-12dB.wav"), (0, "p25_digital.wav"))
            head, data_off = 11, 44
        elif magic == 0x44353250:		# bringup 48: the filter variants, and the filter words in the header
            runs = ((0, "p25_digital.wav"), (1, "p25_fm.wav"), (2, "p25_digital_nodc.wav"), (6, "p25_digital_nodc_nodeemph.wav"),
                    (14, "p25_digital_flat.wav"), (5, "p25_fm_nodeemph.wav"), (7, "p25_fm_nodc_nodeemph.wav"), (15, "p25_fm_flat.wav"))
            head, data_off = 10, 40
        else:
            runs = ((0, "p25_digital.wav"), (1, "p25_fm.wav"))
            head, data_off = 9, 36
        for mode, name in runs:
            link.mem_arm()
            link.mem_write(addr + 8, mode, 4)
            link.mem_write(addr + 4, 1, 4)
            t0 = time.monotonic()
            st = 1
            while time.monotonic() - t0 < 6:
                time.sleep(0.25)
                st = link.mem_read(addr + 4, 4, 1)[0]
                if st in (3, 4):
                    break
            if st != 3:
                why = "refused: APRS receive has the input, or the radio was sending" if st == 4 else "no answer"
                log.write("P25 capture %s: %s (state %d)\n" % (name, why, st))
                print("-- P25 capture %s: %s" % (name, why))
                link.mem_arm()
                link.mem_write(addr + 4, 0, 4)
                continue
            hdr = link.mem_read(addr, 4, head)
            _, _, _, rate, length, pos, lost, hz, rssi = hdr[:9]
            regs = "" if head == 9 else ", 0x7E=%04X 0x2B=%04X" % (hdr[9] & 0xFFFF, hdr[9] >> 16)
            if head >= 11:
                regs += " 0x48=%04X" % (hdr[10] & 0xFFFF)
            rssi = rssi - (1 << 32) if rssi >= 1 << 31 else rssi
            words = []
            n = (pos + 1) // 2
            while len(words) < n:
                words += link.mem_read(addr + data_off + 4 * len(words), 4, min(64, n - len(words)))
            raw = []
            for w in words:
                raw += [w & 0xFFFF, w >> 16]
            raw = raw[:pos]
            pcm = b"".join(struct.pack("<h", max(-32768, min(32767, (v - 2048) * 16))) for v in raw)
            with wave.open(os.path.join(out, name), "wb") as w:
                w.setnchannels(1)
                w.setsampwidth(2)
                w.setframerate(rate)
                w.writeframes(pcm)
            lo, hi = (min(raw), max(raw)) if raw else (0, 0)
            log.write("P25 capture %s: mode %d, %d samples at %d Hz on %.5f MHz, signal %d dBm, level %d..%d, %d lost%s\n"
                      % (name, mode, pos, rate, hz / 1e6, rssi, lo, hi, lost, regs))
            print("-- P25 capture %s saved (%.5f MHz, %d dBm%s)" % (name, hz / 1e6, rssi, regs))
            link.mem_arm()
            link.mem_write(addr + 4, 0, 4)


def squelch_log(port, seconds, out, log):
    """Sample the receiver for `seconds`: the squelch's state and level, the noise it sees, and the BK4819's own noise
    (0x65), glitch count (0x63) and signal strength, as fast as the debug link answers. Writes squelch.csv and a
    summary; for tuning the squelch on a quiet channel"""
    sys.path.insert(0, os.path.dirname(find("rfoundry_debug.py")))
    import rfoundry_debug as rd
    rows = []
    print("Logging the squelch for %d s: leave the radio on a quiet channel and don't press anything..." % seconds)
    with rd.DebugLink(port) as link:
        t0 = time.monotonic()
        last = -1
        while time.monotonic() - t0 < seconds:
            _, _, kv = link.view_section("core")
            try:
                raw = link.chip_reg(0, 0x65) & 0x7F
                glitch = link.chip_reg(0, 0x63) & 0xFF
            except rd.DebugLinkError:
                raw = glitch = ""
            t = time.monotonic() - t0
            rows.append((round(t, 2), kv.get("state", ""), kv.get("squelch", ""), kv.get("rx_hz", ""),
                         kv.get("noise", ""), raw, glitch, kv.get("rssi_dbm", "")))
            if int(t) // 10 != last:
                last = int(t) // 10
                print("  %3d s" % int(t))
                sys.stdout.flush()
    with open(os.path.join(out, "squelch.csv"), "w", encoding="utf-8") as f:
        f.write("t_s,state,squelch_level,rx_hz,noise_seen,noise_chip,glitch,rssi_dbm\n")
        for r in rows:
            f.write(",".join(str(x) for x in r) + "\n")
    opens = sum(1 for a, b in zip(rows, rows[1:]) if a[1] != "rx" and b[1] == "rx")
    def ints(i):
        return sorted(int(r[i]) for r in rows if str(r[i]).lstrip("-").isdigit())
    def spread(v):
        if not v:
            return "-"
        return "min %d, median %d, max %d" % (v[0], v[len(v) // 2], v[-1])
    text = ("\nsquelch log: %d samples in %d s (%.1f a second), squelch opened %d times\n"
            "  noise the squelch saw: %s\n  chip noise (0x65): %s\n  glitch count (0x63): %s\n  RSSI dBm: %s\n"
            % (len(rows), seconds, len(rows) / max(seconds, 1), opens, spread(ints(4)), spread(ints(5)),
               spread(ints(6)), spread(ints(7))))
    log.write(text)
    log.flush()
    sys.stdout.write(text)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("image", nargs="?", help="the RadioVibe build (.bin) to install")
    ap.add_argument("--port", required=True, help="the programming cable's serial port (COM5, /dev/ttyUSB0)")
    ap.add_argument("--report-only", action="store_true", help="install nothing; only write the report")
    ap.add_argument("--storage-moved", action="store_true",
                    help="the radio runs bringup 33 or later even if it doesn't answer now (an install over 304 KB that "
                         "stopped part way, run again)")
    ap.add_argument("--squelch-log", type=int, metavar="SECONDS",
                    help="after the report, log the receiver's noise and squelch this long (a quiet channel)")
    ap.add_argument("--p25-capture", action="store_true",
                    help="after the report, record about a second of the receiver's output twice (digital and FM) for "
                         "the P25 decode experiment: park the radio on a P25 frequency with traffic first")
    ap.add_argument("--out", help="the report folder (default: reports/RadioVibe report DATE TIME in the tools folder)")
    a = ap.parse_args()
    if not a.report_only and not a.image:
        ap.error("give the build to install, or --report-only")
    if a.image and not os.path.isfile(a.image):
        sys.exit("ha2_update: %s: no such file" % a.image)

    stamp = datetime.datetime.now().strftime("%Y-%m-%d %H%M%S")
    # The bundle's own folder (tools/ and stub/ are in it); in the repository, where the script is
    root = os.path.dirname(HERE) if os.path.basename(HERE) == "tools" else HERE
    out = a.out or os.path.join(root, "reports", "RadioVibe report " + stamp)
    os.makedirs(out, exist_ok=True)
    debug = [sys.executable, find("rfoundry_debug.py"), "--port", a.port]
    ok = True
    with open(os.path.join(out, "report.txt"), "w", encoding="utf-8") as log:
        log.write("RadioVibe HA2 report %s\nport %s\n" % (stamp, a.port))
        moved = False
        if not a.report_only:
            # Bringup 32 and older keep the settings and codeplug from 0x08050000, in what bringup 33 gives the
            # application. Only a radio that moved them to the top of the flash (bringup 33's first start) says
            # STORE_TOP in its features; any other (or one that doesn't answer) is installed to below 0x08050000 alone,
            # so nothing above is erased, and an image that doesn't fit there is refused
            try:
                r = subprocess.run(debug + ["version"], capture_output=True, text=True, timeout=30)
                moved = "STORE_TOP" in r.stdout
            except (OSError, subprocess.SubprocessError):
                moved = False
            moved = moved or a.storage_moved
            log.write("storage at the top of the flash: %s\n" % ("yes" if moved else "no (bringup 32 or older)"))
            if not moved and os.path.getsize(a.image) > OLD_MAX:
                print("Refused: %s is larger than 304 KB, and this radio hasn't moved its storage out of the way (it "
                      "runs bringup 32 or older, or didn't answer). Install bringup 33 first, then this file. Nothing "
                      "was written." % os.path.basename(a.image))
                return 2
        if not a.report_only:
            log.write("image %s (%d bytes)\n" % (os.path.basename(a.image), os.path.getsize(a.image)))
            print("Installing %s over %s (the radio stays on; about a minute)..." % (os.path.basename(a.image), a.port))
            rc = run([sys.executable, find("stubtool.py"), a.port, "--rfoundry-enter", "--board", "ha2",
                      "--write-app", a.image, "--boot", "reset", "--backup-dir", os.path.join(out, "backup")]
                     + ([] if moved else ["--owned-end", "0x%08X" % (0x08004000 + OLD_MAX)]),
                     log, 900)
            if rc != 0:
                ok = False
                print("\nThe install did not finish. Run the same command again to carry on. If the radio shows "
                      "nothing and doesn't answer, use the bootloader's update mode (PTT + side key 1 at power-on, "
                      "ha2_ymodem.py).")
            else:
                print("Installed; waiting for the radio to start...")
                time.sleep(8)
        for name, args, t in (("version", ["version"], 20), ("diagnostics", ["diag"], 30),
                              ("state", ["view"], 30), ("log", ["log"], 30), ("crash log", ["crash", "show"], 20)):
            print("-- %s" % name)
            if run(debug + args, log, t) != 0 and name == "version":
                ok = False
                print("The radio doesn't answer on its debug link: is it on, and is this the cable's port?")
                break
        else:
            shot = os.path.join(out, "screen.png")
            run(debug + ["screenshot", "-o", shot, "--scale", "3"], log, 60)
            try:
                aprs_capture(a.port, out, log)
            except Exception as e:         # the report so far stands
                log.write("APRS capture failed: %s\n" % e)
            if a.p25_capture:
                try:
                    p25_capture(a.port, out, log)
                except Exception as e:
                    log.write("P25 capture failed: %s\n" % e)
                    print("The P25 capture failed: %s" % e)
            if a.squelch_log:
                try:
                    squelch_log(a.port, a.squelch_log, out, log)
                except Exception as e:     # the report so far stands
                    log.write("squelch log failed: %s\n" % e)
                    print("The squelch log failed: %s" % e)
        log.write("\nresult: %s\n" % ("ok" if ok else "problem (see above)"))
    print("\nReport: %s" % out)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
