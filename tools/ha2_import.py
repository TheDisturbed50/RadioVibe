#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""Move an Ailunce HA2's channels and zones from the factory CPS into RadioVibe.

  ha2_import.py STOCK.json --out radiovibe.bin [--base current.bin]    convert to an image file, with a report
  ha2_import.py STOCK.json --port COM5                                 read the radio, convert, write, verify

STOCK can also be a .bin read from the stock firmware with tools/ha2_stock_cps.py (the factory CPS's layout).

STOCK.json is the factory CPS's export (File > Export, the "HA2_ChannelData" / "HA2_ZoneData" JSON). The stock
codeplug in the radio's EEPROM is never read or written: this works from the export alone, and the result goes into
RadioVibe's own codeplug over the open-firmware CPS protocol (tools/cps_client.py), so going back to the stock
firmware still finds the stock codeplug as it was.

What carries over, per channel: name (14 characters), RX and TX frequency, bandwidth (12.5 / 25 kHz), power (Low,
Middle, High onto the HA2's L, M, H), CTCSS / DCS on receive and transmit, TX permission (anything but "Always" becomes
receive only) and the TX time-out. Stock channel N (0-based) becomes RadioVibe channel N + 1. Zones keep their names
(8 characters in stock) and members, up to 80 channels each. The callsign (the first radio alias, else the APRS
callsign) becomes the radio's callsign.

What doesn't: the VFOs, scan lists, per-channel squelch (RadioVibe's squelch is radio-wide), scrambler, compander,
VOX, DTMF and emergency systems, the FM broadcast list, APRS and GPS settings. Channels outside the HA2's bands
(136-174, 400-520 MHz; the air band, for one) are kept, as receive only, and listed in the report: RadioVibe doesn't
receive them yet.

The import replaces RadioVibe's channels and zones. Everything else in the image (contacts, settings) stays as read.
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cps_client as cps  # noqa: E402

CHANNELS_MAX = 1024
ZONES_MAX = 68
ZONE_MEMBERS = 80
ZONE_SLOT = 0xB0
POWER_LEVELS = 4                        # the HA2's L, M, H, UH (boards/ha2/board.c); no stock channel has UH
POWER_BY_NAME = {"Low": 0, "Middle": 1, "Mid": 1, "High": 2}
HA2_BANDS = ((136.0, 174.0), (400.0, 520.0))


class ImportError_(Exception):
    pass


def tone_word(type_code, high, low):
    """The open-firmware tone word (open-firmware-cps.md 7.3.3) from the stock export's type and bit strings: type 1
    CTCSS in tenths of Hz, type 2 DCS and 3 inverted DCS with the code's octal value. 0 = none"""
    if type_code == 0:
        return 0
    try:
        value = int((high or "0") + (low or "0"), 2)
    except ValueError:
        raise ImportError_(f"tone bits {high!r} {low!r} aren't binary")
    if type_code == 1:
        if not 600 <= value <= 2600:
            raise ImportError_(f"CTCSS {value / 10:.1f} Hz out of range")
        return int(str(value), 16)              # BCD of tenths: 103.5 Hz -> 0x1035
    if type_code in (2, 3):
        octal = int(oct(value)[2:], 16)          # D065 -> 0x065
        if octal > 0x777:
            raise ImportError_(f"DCS code {value} out of range")
        return 0x8000 | (0x4000 if type_code == 3 else 0) | octal
    raise ImportError_(f"tone type {type_code} unknown")


def tone_text(word):
    if word == 0:
        return "-"
    if word & 0x8000:
        return f"D{word & 0x0FFF:03X}{'I' if word & 0x4000 else 'N'}"
    return f"{int(f'{word:X}') / 10:.1f}"


def in_band(mhz):
    return any(lo <= mhz <= hi for lo, hi in HA2_BANDS)


def clean_name(s, n):
    s = (s or "").replace("\0", "").strip()
    out = "".join(c if 32 <= ord(c) < 127 else "?" for c in s)
    return out[:n]


def channel_record(c, report):
    name = clean_name(c.get("ChannelSheetName"), 16) or f"CH{c['ChNum'] + 1}"
    rx = round(float(c["ReciverFre"]) * 1e6)
    tx = round(float(c["LaunchFre"]) * 1e6)
    rec = cps._channel_record(name, rx, tx, False, wide=c.get("BandWidthName") == "25KHz")
    rec[0x19] = cps.power_byte(POWER_BY_NAME.get(c.get("ChannelPowerName") or "Low", 0), POWER_LEVELS)
    rx_tone = tone_word(c.get("ReciverValueType", 0), c.get("ReciverHighValue"), c.get("ReciverLowValue"))
    tx_tone = tone_word(c.get("LaunchValueType", 0), c.get("LaunchHighValue"), c.get("LaunchLowValue"))
    rec[0x20:0x22] = (rx_tone or 0xFFFF).to_bytes(2, "little")
    rec[0x22:0x24] = (tx_tone or 0xFFFF).to_bytes(2, "little")
    rx_only = (c.get("LaunchPermissionsName") or "Always") != "Always"
    out_of_band = not in_band(rx / 1e6)
    if rx_only or out_of_band:
        rec[0x33] |= 0x04
    name_secs = c.get("LaunchTimeName")
    if name_secs and str(name_secs).isdigit():
        rec[0x1B] = min(int(name_secs) // 15, 255)
    if out_of_band:
        report["out_of_band"].append(f"{c['ChNum'] + 1} {name} {rx / 1e6:.4f}")
    report["rows"].append(f"{c['ChNum'] + 1:4d} {name:16s} {rx / 1e6:9.4f} {tx / 1e6:9.4f} "
                          f"{'25' if rec[0x33] & 2 else '12.5':>4s} {'LMH'[POWER_BY_NAME.get(c.get('ChannelPowerName') or 'Low', 0)]} "
                          f"rx {tone_text(rx_tone):6s} tx {tone_text(tx_tone):6s}{' RX only' if rec[0x33] & 4 else ''}")
    return rec


def clear_channels_and_zones(img):
    img[cps.BANK0_BITMAP:cps.BANK0_BITMAP + 16] = bytes(16)
    for bank in range(1, CHANNELS_MAX // cps.CHANNELS_PER_BANK):
        bitmap, _ = cps.channel_addr(bank * cps.CHANNELS_PER_BANK + 1)
        img[bitmap:bitmap + 16] = bytes(16)
    img[cps.ZONE_BITMAP:cps.ZONE_BITMAP + 9] = bytes(9)


def convert(stock, img):
    """Put the export's channels and zones into img (a flat image); returns the report"""
    report = {"rows": [], "out_of_band": [], "skipped": [], "zones": []}
    clear_channels_and_zones(img)
    numbers = set()
    for c in stock.get("HA2_ChannelData", []):
        if not isinstance(c.get("ChNum"), int) or c["ChNum"] >= CHANNELS_MAX or not c.get("ChannelStatus", True):
            if c.get("ChNumStr") not in ("VFOA", "VFOB") and c.get("ChannelSheetName") not in (None, "VFOC"):
                report["skipped"].append(f"{c.get('ChNumStr')} {c.get('ChannelSheetName')}")
            continue
        if c.get("ChannelMode", 0) != 0:
            report["skipped"].append(f"{c['ChNum'] + 1} {c.get('ChannelSheetName')} (not analog)")
            continue
        try:
            rec = channel_record(c, report)
        except (ImportError_, cps.CpsError, ValueError, KeyError) as e:
            report["skipped"].append(f"{c['ChNum'] + 1} {c.get('ChannelSheetName')}: {e}")
            continue
        n = c["ChNum"] + 1
        bitmap, a = cps.channel_addr(n)
        img[a:a + cps.CHANNEL_SIZE] = rec
        i = (n - 1) % cps.CHANNELS_PER_BANK
        img[bitmap + i // 8] |= 1 << (i % 8)
        numbers.add(n)
    slot = 0
    for z in stock.get("HA2_ZoneData", []):
        if not z.get("AreaSheeStatus", True):
            continue
        if slot >= ZONES_MAX:
            report["skipped"].append(f"zone {z.get('AreaSheetName')}: no slot left")
            continue
        members = [m + 1 for m in z.get("AreaChannelList", []) if isinstance(m, int) and m + 1 in numbers]
        dropped = len(z.get("AreaChannelList", [])) - len(members)
        if len(members) > ZONE_MEMBERS:
            dropped += len(members) - ZONE_MEMBERS
            members = members[:ZONE_MEMBERS]
        name = clean_name(z.get("AreaSheetName"), 16) or f"Zone {slot + 1}"
        raw = name.encode("ascii").ljust(16, b"\xff") + b"".join(m.to_bytes(2, "little") for m in members)
        raw += bytes(ZONE_SLOT - len(raw))
        base = cps.ZONE_DATA + slot * ZONE_SLOT
        img[base:base + ZONE_SLOT] = raw
        img[cps.ZONE_BITMAP + slot // 8] |= 1 << (slot % 8)
        report["zones"].append(f"{name}: {len(members)} channels" + (f" ({dropped} left out)" if dropped else ""))
        slot += 1
    call = ""
    aliases = stock.get("HA2_RadioAliasData") or []
    if aliases and aliases[0].get("Alias"):
        call = aliases[0]["Alias"]
    elif (stock.get("HA2_AnaAprs") or {}).get("AprsCommon_CallsignCode"):
        call = stock["HA2_AnaAprs"]["AprsCommon_CallsignCode"]
    call = clean_name(call, 8).upper()
    if call:
        img[cps.GENERAL:cps.GENERAL + 8] = call.encode("ascii").ljust(8, b"\xff")
    report["callsign"] = call
    report["channels"] = len(numbers)
    return report


def print_report(r, out=sys.stdout):
    print(f"{r['channels']} channels, {len(r['zones'])} zones, callsign {r['callsign'] or '(none)'}", file=out)
    for row in r["rows"]:
        print(row, file=out)
    print("Zones:", file=out)
    for z in r["zones"]:
        print("  " + z, file=out)
    if r["out_of_band"]:
        print(f"Outside the HA2's bands, kept as receive only ({len(r['out_of_band'])}):", file=out)
        for s in r["out_of_band"]:
            print("  " + s, file=out)
    if r["skipped"]:
        print(f"Left out ({len(r['skipped'])}):", file=out)
        for s in r["skipped"]:
            print("  " + s, file=out)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("stock", help="the factory CPS's JSON export")
    ap.add_argument("--out", help="write the converted image here")
    ap.add_argument("--base", help="image to start from (default: erased, or the radio's with --port)")
    ap.add_argument("--port", help="the programming cable's serial port: read the radio, convert, write, verify")
    ap.add_argument("--exec", dest="exec_cmd", help=argparse.SUPPRESS)
    ap.add_argument("--report", help="also save the report here")
    a = ap.parse_args(argv)
    if a.stock.lower().endswith(".bin"):
        import ha2_stock_cps
        with open(a.stock, "rb") as f:
            stock = ha2_stock_cps.to_export(f.read())
    else:
        with open(a.stock, encoding="utf-8-sig") as f:
            stock = json.load(f)
    if stock.get("RadioType") not in (None, "HA2"):
        sys.exit(f"{a.stock}: a {stock.get('RadioType')} export, not an HA2's")
    regions = cps.REGIONS["radio"]
    link = None
    if a.port or a.exec_cmd:
        link = cps.open_cps(a.port, a.exec_cmd)
        info = link.info()
        print(f"radio: {info}", file=sys.stderr)
        img = bytearray(b"\xff" * cps.IMAGE_SIZE)
        link.read_image(regions, img, progress=cps.bar)
        before = bytes(img)
    elif a.base:
        img = cps.load_image(a.base)
    else:
        img = bytearray(b"\xff" * cps.IMAGE_SIZE)
    r = convert(stock, img)
    print_report(r)
    if a.report:
        with open(a.report, "w") as f:
            print_report(r, f)
    if a.out:
        with open(a.out, "wb") as f:
            f.write(img)
        print(f"image: {a.out}", file=sys.stderr)
    if link is not None:
        if a.out is None:
            with open("ha2-before-import.bin", "wb") as f:
                f.write(before)
            print("the radio's codeplug before the import: ha2-before-import.bin", file=sys.stderr)
        link.write_image(img, regions, progress=cps.bar)
        link.close()
        print("written; the radio restarts", file=sys.stderr)


if __name__ == "__main__":
    main()
