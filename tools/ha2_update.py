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


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("image", nargs="?", help="the RadioVibe build (.bin) to install")
    ap.add_argument("--port", required=True, help="the programming cable's serial port (COM5, /dev/ttyUSB0)")
    ap.add_argument("--report-only", action="store_true", help="install nothing; only write the report")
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
        if not a.report_only:
            log.write("image %s (%d bytes)\n" % (os.path.basename(a.image), os.path.getsize(a.image)))
            print("Installing %s over %s (the radio stays on; about a minute)..." % (os.path.basename(a.image), a.port))
            rc = run([sys.executable, find("stubtool.py"), a.port, "--rfoundry-enter", "--board", "ha2",
                      "--write-app", a.image, "--boot", "reset", "--backup-dir", os.path.join(out, "backup")],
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
        log.write("\nresult: %s\n" % ("ok" if ok else "problem (see above)"))
    print("\nReport: %s" % out)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
