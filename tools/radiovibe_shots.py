#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""radiovibe_shots: draw the manual's pictures of the HA2's screens (docs/radiovibe/manual/images/).

The UI simulator (tests/host/uiSim.c) stands in for a DMR radio. This tool copies the sources it needs to a temporary
folder, gives the copy the HA2's build switches, keys, quick tiles and power levels and FM sample channels, builds it and
runs the scripts below. The menus are then the HA2's own, with their numbers. Run it after a change to the screens, and
look at the pictures before committing them.

    python3 tools/radiovibe_shots.py              every picture
    python3 tools/radiovibe_shots.py home aprs    these only
    python3 tools/radiovibe_shots.py --out DIR    somewhere else

Needs a host C compiler with zlib, arm-none-eabi-gcc's make setup (for the build switches) and Pillow.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "docs", "radiovibe", "manual", "images")
CHAT = "acontacts:QJ4XYZ=Jim aprs:chat "
SHOTS = {
    "home": "down", "receive": "down fmrx", "transmit": "down pttdown wait:5000", "quick": "down quick",
    "tone": "down quick 3", "temporary": "down quick 1 1 back", "menu": "down ok", "tools": "bcast down ok 5",
    "settings": "bt:on down ok 6", "vfo": "ok 3 up ok wait:3000", "locked": "down long:quick wait:200",
    "find": "down 1 4 6 5 2",
    "large-text": "down ok 6 2 down down down down down down down ok long:back",
    "large-text-dual": "down ok 6 2 down down down down down down down ok long:back dualkey wait:3000", "scan": "down ok 5 1 wait:400", "dual": "down dualkey wait:3000",
    "dual-actions": "down dualkey ctx", "zones": "down ok 3", "zone": "down ok 3 ctx", "channel": "down ok 4 ok",
    "aprs": "ok 5 4", "aprs-packet": "ok 5 4 up up ok ok", "aprs-messages": CHAT + "ok 2",
    "aprs-chat": CHAT + "ok 2 ok", "aprs-station": "ok 5 4 9 ok", "gps": "ok 5 2", "gps-sky": "ok 5 2 2",
    "bluetooth": "bt:on ok 6 5 ok", "bluetooth-pair": "bt:on ok 6 5 ok down ok",
    "bluetooth-device": "bt:on ok 6 5 ok down down down ok ok", "spectrum": "down ok 5 6",
    "fm-radio": "bcast ok 5 7 up up up ok 6 wait:2500", "fm-options": "bcast ok 5 7 ok", "satellites": "ok 5 5",
    "satellite": "ok 5 5 ok", "battery-log": "battery:84 bt:on ok 6 6 up ok",
}
# The board's choices the simulator's own copy must not lose: fonts and languages compile both ways there, and the
# features the Makefile's UIFLAGS set already
KEEP = re.compile(r"CONFIG_(FONT_|LANG_|CJK|BT=|SPECTRUM|BATT_LOG|WX_ALERT|ACTIVITY|FOXHUNT|SATELLITE_TLE|SYNTH_LOCK)")
# The sample channels that are DMR in the simulator, renamed
NAMES = {"COUNTY DMR": "Downtown", "Metro DMR": "Metro rpt", "Airport DMR": "Airport", "Ridge DMR": "Ridge",
         "Tower DMR": "Tower", "Downtown": "Eastside", "HS 438.8": "UHF 1", "HS 433.5": "UHF 2", "HS 430.1": "UHF 3"}


def switches():
    """The HA2 build's -D switches, from the compile line make would run"""
    text = subprocess.run(["make", "-n", "-B", "BOARD=ha2"], cwd=ROOT, capture_output=True, text=True).stdout
    line = next((l for l in text.splitlines() if "ui_menus.c" in l), None)
    if line is None:
        sys.exit("radiovibe_shots: make names no compile line for ui_menus.c")
    return [w for w in line.split() if re.match(r"-DCONFIG_\w+=\d", w) and not KEEP.search(w)]


def change(path, *pairs):
    text = open(path, encoding="utf-8").read()
    for old, new in pairs:
        if old not in text:
            sys.exit("radiovibe_shots: %s no longer has %r: bring this tool up to date" % (os.path.basename(path), old[:60]))
        text = text.replace(old, new)
    open(path, "w", encoding="utf-8").write(text)


def as_ha2(top):
    for h in ("core/radio/radio.h", "core/codeplug/codeplug.h"):     # the simulator's fakes name the DMR types
        change(os.path.join(top, h), ("\n#if CONFIG_DMR\n", "\n#if 1\n"))
    sim = os.path.join(top, "tests", "host", "sim", "ui_sim.c")
    change(sim, ('{ "50mW", "250mW", "500mW", "750mW", "1W", "2W", "3W", "4W", "5W" }', '{ "L", "M", "H", "UH" }'),
           (".power_count = 9", '.ok_label = "Menu", .power_count = 4'),
           ("	board.power_default = 4;", "	board.power_default = 2;"),
           ("	board.power_default_levels = 0;", "	board.power_default_levels = 3;"),
           ("view.fmr_station = view.fmr_stereo = true;", "view.fmr_station = true;"),
           ('{ "Hotspots", 29, 12 }', '{ "UHF", 29, 12 }'),
           ("	board.side_key_count = maps[map].side_n;",
            "	static const uint8_t ha_side[] = { K_SK1, K_SK2, K_SK3 };\n"
            "	static const uint8_t ha_home[] = { K_UP, K_DOWN, K_RED, K_GREEN, K_STAR, K_HASH };\n"
            '	static const char *const ha_sn[] = { "SK1", "SK2", "TK" };\n'
            '	static const char *const ha_hn[] = { "Up", "Down", "Exit", "Menu", "*", "#" };\n'
            "	static const uint8_t ha_quick[9] = { 0, 0, 0, 0, 10, 11, 0, 0, 12 };\n"
            "	board.side_keys = ha_side; board.side_key_names = ha_sn; board.side_key_count = 3;\n"
            "	board.home_keys = ha_home; board.home_key_names = ha_hn; board.home_key_count = 6;\n"
            "	board.home_keys_hold_only = 0x38u; board.quick_tiles = ha_quick; board.power_cycle_all = true;"))
    text = open(sim, encoding="utf-8").read()
    a = text.index("static const sim_ch_t chans[40]")
    b = text.index("};", a)
    table = re.sub(r'"([^"]*)"', lambda m: '"%s"' % NAMES.get(m.group(1), m.group(1).replace("DMR", "UHF")), text[a:b])
    text = text[:a] + table.replace("RADIO_MODE_DMR", "RADIO_MODE_FM") + text[b:]
    text, n = re.subn(r"(uint32_t ui_svc_features\(void\)\n\{\n)", r"\1"
                      "	if (true)\n"
                      "		return UI_FEAT_MONITOR_LATCH | UI_FEAT_SCAN | UI_FEAT_GPS | UI_FEAT_REF_TRIM | UI_FEAT_SPECTRUM |\n"
                      "		       UI_FEAT_TONE_MONITOR | UI_FEAT_SAVER_DEEP | UI_FEAT_ATTEN | UI_FEAT_SAVE_CHANNEL |\n"
                      "		       UI_FEAT_FACTORY_RESET | (bcast_rx ? UI_FEAT_BCAST : 0);\n", text)
    if n != 1:
        sys.exit("radiovibe_shots: ui_svc_features has changed: bring this tool up to date")
    open(sim, "w", encoding="utf-8").write(text)


def build(top):
    host = os.path.join(top, "tests", "host")
    text = subprocess.run(["make", "-n", "-B", "uiSim"], cwd=host, capture_output=True, text=True).stdout
    line = next((l for l in text.replace("\\\n", " ").splitlines() if "-o uiSim" in l), None)
    if line is None:
        sys.exit("radiovibe_shots: make names no build line for uiSim")
    line = line.replace("-o uiSim", " ".join(switches()) + " -o uiShots")
    r = subprocess.run(line, shell=True, cwd=host, capture_output=True, text=True)
    if r.returncode:
        sys.exit("radiovibe_shots: the simulator did not build:\n" + "\n".join(
            [l for l in r.stderr.splitlines() if "error" in l][:10]))
    return os.path.join(host, "uiShots")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("names", nargs="*", help="pictures to draw (default: all)")
    ap.add_argument("--out", default=OUT)
    a = ap.parse_args()
    unknown = [n for n in a.names if n not in SHOTS]
    if unknown:
        ap.error("no such picture: %s (there are %s)" % (", ".join(unknown), ", ".join(SHOTS)))
    from PIL import Image
    os.makedirs(a.out, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="radiovibe-shots-") as d:
        files = subprocess.run(["git", "ls-files", "-z", "--", ":!releases", ":!third_party", ":!docs", ":!site"], cwd=ROOT,
                               capture_output=True, text=True).stdout.split("\0")
        for f in filter(None, files):
            src = os.path.join(ROOT, f)
            if os.path.isfile(src):
                os.makedirs(os.path.dirname(os.path.join(d, f)), exist_ok=True)
                shutil.copy(src, os.path.join(d, f))
        as_ha2(d)
        sim = build(d)
        for name in a.names or SHOTS:
            png = os.path.join(d, name + ".png")
            r = subprocess.run([sim, "--geom", "160x128", "--scale", "2", "--script", "theme:vapor gps:fix " + SHOTS[name],
                                "--out", png], cwd=os.path.dirname(sim), capture_output=True, text=True)
            if r.returncode:
                sys.exit("radiovibe_shots: %s: %s" % (name, (r.stdout + r.stderr).strip()))
            Image.open(png).convert("RGB").quantize(64, dither=0).save(os.path.join(a.out, name + ".png"), optimize=True)
    print("radiovibe_shots: %d pictures in %s" % (len(a.names or SHOTS), a.out))


if __name__ == "__main__":
    main()
