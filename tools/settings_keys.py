#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""Every radio setting row in the codeplug: the registry of their keys (core/ui/ui_setkeys.c).

Each Settings row of the radio's menus (core/ui/ui_menus.c: TOGGLE, LIST and NUMBER rows) gets a key of the codeplug's
settings area for good, from 0x0040 up, so the codeplug editor can hold it (the radio reads it as it reads the other
keys, core/ui/ui_svc_storage.c, and lists its rows on the debug link, DL_CMD_SETTINGS). A row with a key of its own
(ui_svc_storage.c ui_key_ids) keeps it, and a few rows that belong to one radio, not to a codeplug, stay out (OUT).

  --check   fail when a row has no key or a key's row is gone (the tests run this)
  --fix     give new rows the next free keys and retire the keys of rows gone: a retired key is never given again,
            so an old codeplug's value can't land on another setting
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MENUS = os.path.join(ROOT, "core", "ui", "ui_menus.c")
STORAGE = os.path.join(ROOT, "core", "ui", "ui_svc_storage.c")
REGISTRY = os.path.join(ROOT, "core", "ui", "ui_setkeys.c")
FIRST, LAST = 0x0040, 0x00FF

# The radio's own, not a codeplug's: the volume knob's level, its USB address, a measured trim
OUT = {"UI_SET_VOLUME", "UI_SET_USB_FIXED_LINK", "UI_SET_REF_TRIM",
       "UI_SET_BLUETOOTH"}	# on or off on the radio itself (Settings > Power), as the Bluetooth screen sets it
# Held by keys of their own outside ui_key_ids: the four tone keys (0x0003-0x0006, radio_keys.h) and the signaling
# tone records (one per event, codeplug_kv.h), which the editor already edits
OUT |= {"UI_SET_CALL_END_TONE", "UI_SET_TOT_WARN_TONE", "UI_SET_BATTERY_TONE", "UI_SET_TX_DENY_TONE"}
OUT_PREFIX = ("UI_SET_SIG_DMR", "UI_SET_SIG_FM")

HEAD = """// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The codeplug keys of the radio's Settings rows (ui_setkeys.h): kept by tools/settings_keys.py --fix, checked by
// --check with the tests. A key is the row's for good; a row gone leaves its key retired, never given again.
#include "ui_setkeys.h"
#include "radio/sigtone.h"

const ui_setkey_t ui_setkeys[] = {
"""


def norm(expr):
    return re.sub(r"\s+", " ", expr.strip())


def macro_args(text, start):
    """The top-level arguments of the macro call whose '(' is at start."""
    depth, args, cur, i, quote = 0, [], [], start, None
    while i < len(text):
        c = text[i]
        if quote:
            cur.append(c)
            if c == "\\":
                cur.append(text[i + 1])
                i += 1
            elif c == quote:
                quote = None
        elif c in "\"'":
            quote = c
            cur.append(c)
        elif c == "(":
            depth += 1
            if depth > 1:
                cur.append(c)
        elif c == ")":
            depth -= 1
            if depth == 0:
                args.append("".join(cur))
                return args
            cur.append(c)
        elif c == "," and depth == 1:
            args.append("".join(cur))
            cur = []
        else:
            cur.append(c)
        i += 1
    raise SystemExit("settings_keys: an unclosed row in ui_menus.c")


def menu_rows():
    text = open(MENUS, encoding="utf-8").read()
    rows = []
    for m in re.finditer(r"^\s*(TOGGLE|LIST|NUMBER)\(", text, re.M):
        args = macro_args(text, m.end() - 1)
        if len(args) < 3:
            continue
        expr = norm(args[2])
        if "UI_SET_" in expr and "KEY_FIRST" not in expr and "sid" not in expr:
            rows.append(expr)
    return rows


def own_keys():
    text = open(STORAGE, encoding="utf-8").read()
    m = re.search(r"ui_key_ids\[\]\s*=\s*\{(.*?)\};", text, re.S)
    return {norm(x) for x in m.group(1).split(",") if x.strip()} if m else set()


def registry():
    keys, retired = {}, {}
    if os.path.exists(REGISTRY):
        text = open(REGISTRY, encoding="utf-8").read()
        for expr, key in re.findall(r"\{\s*([^{}]+?),\s*(0x[0-9A-Fa-f]+)u?\s*\}", text):
            keys[norm(expr)] = int(key, 16)
        for key, expr in re.findall(r"// retired (0x[0-9A-Fa-f]+) (.+)", text):
            retired[int(key, 16)] = expr.strip()
    return keys, retired


APRS_UI = os.path.join(ROOT, "core", "ui", "ui_aprs.c")


def screen_problems():
    """Rows of other screens that hold a setting: Tools > APRS's ap_setting table (ui_aprs.c) names every AP_* row,
    and each setting it names has a codeplug key (own or registry), so the editor has it."""
    text = open(APRS_UI, encoding="utf-8").read()
    m = re.search(r"enum\s*\{\s*(AP_SEND[^}]*)\}", text)
    rows = [x.strip() for x in m.group(1).split(",") if x.strip() and x.strip() != "AP_COUNT"] if m else []
    t = re.search(r"ap_setting\[\]\s*=\s*\{(.*?)\};", text, re.S)
    table = dict(re.findall(r"\[(AP_\w+)\]\s*=\s*(\w+)", re.sub(r"/\*.*?\*/", "", t.group(1), flags=re.S))) if t else {}
    keys, _ = registry()
    own = own_keys()
    out = []
    for r in rows:
        if r not in table:
            out.append("ui_aprs.c ap_setting: %s has no entry" % r)
        elif table[r].startswith("UI_SET_") and table[r] not in keys and table[r] not in own:
            out.append("ui_aprs.c %s: %s has no codeplug key (add its row to ui_menus.c tool_groups)" % (r, table[r]))
    return out


def wanted():
    own = own_keys()
    seen, out = set(), []
    for expr in menu_rows():
        if expr in seen or expr in OUT or expr in own or expr.startswith(OUT_PREFIX):
            continue
        seen.add(expr)
        out.append(expr)
    return out


def write(keys, retired):
    lines = [HEAD]
    for expr, key in sorted(keys.items(), key=lambda kv: kv[1]):
        lines.append("\t{ %s, 0x%04Xu },\n" % (expr, key))
    lines.append("};\nconst uint8_t ui_setkeys_n = (uint8_t)(sizeof ui_setkeys / sizeof ui_setkeys[0]);\n")
    for key in sorted(retired):
        lines.append("// retired 0x%04X %s\n" % (key, retired[key]))
    open(REGISTRY, "w", encoding="utf-8").write("".join(lines))


# The rows as the codeplug editor shows them (--manifest): ui_menus.c run through the board's own preprocessor command
# (its configuration's #if decide the rows and choices), the TRN names kept as their English text
def compile_cmd(board):
    import shlex, subprocess
    menus = os.path.relpath(MENUS, ROOT)
    subprocess.run(["touch", MENUS], check=True)
    out = subprocess.run(["make", "BOARD=" + board, "-n"], cwd=ROOT, capture_output=True, text=True).stdout
    for line in out.splitlines():
        if menus in line and " -c " in line:
            return shlex.split(line)
    raise SystemExit("settings_keys: no compile line for ui_menus.c from make BOARD=%s -n" % board)


def preprocess(board):
    import subprocess, tempfile
    cmd = compile_cmd(board)
    src = open(MENUS, encoding="utf-8").read()
    src = re.sub(r"\bTRN\(", "MF_TRN(", src)
    src = re.sub(r"\bTRX\(", "MF_TRX(", src)
    src = "#define MF_TRN(id, s) MFSTR(s)\n#define MF_TRX(id, s) MFSTR(s)\n" + src
    with tempfile.TemporaryDirectory() as d:
        tmp = os.path.join(d, "ui_menus_mf.c")
        open(tmp, "w", encoding="utf-8").write(src)
        args, skip = [], False
        for a in cmd:
            if skip:
                skip = False
                continue
            if a in ("-o", "-MF", "-MT", "-MQ"):
                skip = True
                continue
            if a in ("-c", "-MMD", "-MP", "-MD") or a.startswith("-fcallgraph") or a.startswith("-flto"):
                continue
            if a.endswith("ui_menus.c"):
                a = tmp
            args.append(a)
        args += ["-E", "-P", "-I", os.path.join(ROOT, "core", "ui")]
        r = subprocess.run(args, cwd=ROOT, capture_output=True, text=True)
        if r.returncode:
            raise SystemExit("settings_keys: preprocessing ui_menus.c failed:\n" + r.stderr[-2000:])
        return r.stdout


def c_string(tok):
    """The text of adjacent C string literals; the first of TEXT_ALT's alternatives."""
    parts = re.findall(r'"((?:[^"\\]|\\.)*)"', tok)
    raw = "".join(parts)
    raw = re.sub(r"\\x([0-9A-Fa-f]{1,2})", lambda m: chr(int(m.group(1), 16)), raw)
    raw = raw.replace('\\"', '"').replace("\\\\", "\\").replace("\\n", " ")
    raw = re.sub("\x1d([^\x1f\x1e]*)(?:\x1f[^\x1e]*)?\x1e", r"\1", raw)
    return raw


def c_int(expr):
    e = re.sub(r"\((?:u?int\d+_t|int|unsigned|long)\)", "", expr)
    e = re.sub(r"(\d)[uUlL]+\b", r"\1", e).strip()
    if not re.fullmatch(r"[0-9xXa-fA-F+\-*/() <>]+", e):
        return None
    try:
        return int(eval(e.replace("/", "//"), {}, {}))
    except Exception:
        return None


def split_top(body):
    out, depth, cur, q = [], 0, [], False
    for i, c in enumerate(body):
        if q:
            cur.append(c)
            if c == '"' and body[i - 1] != "\\":
                q = False
            continue
        if c == '"':
            q = True
        elif c in "({":
            depth += 1
        elif c in ")}":
            depth -= 1
        if c == "," and depth == 0:
            out.append("".join(cur).strip())
            cur = []
        else:
            cur.append(c)
    if "".join(cur).strip():
        out.append("".join(cur).strip())
    return out


def enum_values(text):
    """Every enumerator of the preprocessed source and its value: a list's values may name them (v_accent's
    UI_ACCENT_*), which c_int alone can't read."""
    vals = {}
    for m in re.finditer(r"\benum\b[^{;]*\{([^}]*)\}", text):
        n = -1
        for part in split_top(m.group(1)):
            part = part.strip()
            if not part:
                continue
            name, _, expr = part.partition("=")
            name = name.strip()
            if not re.fullmatch(r"[A-Za-z_]\w*", name):
                break
            if expr.strip():
                v = c_int(re.sub(r"\b[A-Za-z_]\w*\b", lambda k: str(vals.get(k.group(0), k.group(0))), expr))
                if v is None:
                    break
                n = v
            else:
                n += 1
            vals[name] = n
    return vals


def array(text, name):
    m = re.search(r"\b%s\s*\[\s*\]\s*=\s*\{" % re.escape(name), text)
    if not m:
        return None
    i, depth = m.end() - 1, 0
    for j in range(i, len(text)):
        if text[j] == "{":
            depth += 1
        elif text[j] == "}":
            depth -= 1
            if depth == 0:
                return split_top(text[i + 1:j])
    return None


# The rows a build leaves out of its menus (ui_menus.c set_absent, set_why_reason) that its configuration decides: the
# radio's own list (DL_CMD_SETTINGS) is the last word, this keeps a page without a radio from offering what the build
# doesn't have
def absent(sid, cfg):
    on = lambda name: cfg.get("CONFIG_" + name, 0) != 0
    dmr = on("DMR")
    rules = {
        "UI_SET_VOICE_PROMPTS": True,
        "UI_SET_TALK_PERMIT": not (dmr and on("BEEP")),
        "UI_SET_SCAN_TONE": not on("BEEP") or not on("SCAN"),
        "UI_SET_EMERGENCY_TONE": not on("BEEP") or not on("DMR_EMERGENCY"),
        "UI_SET_MESSAGE_TONE": not (on("DMR_SMS") or on("APRS_AFSK")),
        "UI_SET_REPLY_S": not dmr, "UI_SET_CHECK_REPLY": not dmr, "UI_SET_ALERT_ANSWER": not dmr,
        "UI_SET_POS_REPLY": not dmr, "UI_SET_MIC_AGC": not dmr, "UI_SET_NOISE_REDUCTION": not dmr,
        "UI_SET_HEAR_ALL_DEFAULT": not dmr,
        "UI_SET_HOTSPOT_AUTO": not on("HOTSPOT"),
        "UI_SET_ALIAS_SHOW": not on("DMR_TALKER_ALIAS"),
        "UI_SET_POS_DMR_CALLS": not on("DMR_GPS"),
    }
    return rules.get(sid, False)


def board_hidden(board):
    """Rows the radio leaves off at run time on this board (ui_menus.c set_hidden), from its board files: RX past bands
    without a measured range (board_t.rx_ext_count), Knob when locked where the MCU doesn't read the volume knob (no
    power volume(), or one that answers -1: radio_volume_follows_knob), the key lock rows on a radio without one"""
    d = os.path.join(ROOT, "boards", board)
    text = ""
    for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        if f.endswith(".c"):
            text += open(os.path.join(d, f), encoding="utf-8", errors="replace").read()
    out = set()
    if not re.search(r"\.rx_ext_count\s*=", text):
        out.add("UI_SET_RX_EXT")
    vol = re.search(r"\bint8_t\s+volume\s*\(\s*void\s*\)\s*\{(.*?)\n\}", text, re.S)
    if vol is None or re.fullmatch(r"\s*return\s+-1\s*;\s*", vol.group(1)):
        out.add("UI_SET_KNOB_WHEN_LOCKED")
    if re.search(r"\.no_key_lock\s*=\s*(true|1)", text):
        out |= {"UI_SET_KNOB_WHEN_LOCKED", "UI_SET_PTT_LOCKED", "UI_SET_AUTO_LOCK_S"}
    return out


# Each row's value on a radio reset to its factory settings (settings_defaults, radio_settings_default, ui_svc_ram_get's
# table): the editor says it beside the row's Default. A row the board shows without one here stops --manifest, so a
# new menu row comes with its default. MASTER_POWER is the board's power_default
DEFAULTS = {
    "UI_SET_TALK_PERMIT": 1, "UI_SET_SCAN_TONE": 0, "UI_SET_MESSAGE_TONE": 1, "UI_SET_TPT_VOLUME": -1,
    "UI_SET_STRIP": 1, "UI_SET_LARGE_TEXT": 0, "UI_SET_HINTS": 1, "UI_SET_REPLY_S": 10, "UI_SET_VFO_STEP": 0,
    "UI_SET_ALIAS_SHOW": 1, "UI_SET_DUAL_TALK_BACK": 0, "UI_SET_DUAL_DELAY_MS": 1000, "UI_SET_PTT_LOCKED": 1,
    "UI_SET_KNOB_WHEN_LOCKED": 1, "UI_SET_POS_FORMAT": 0, "UI_SET_POS_SEND_S": 0, "UI_SET_POS_SOURCE": 0,
    "UI_SET_HOTSPOT_AUTO": 1, "UI_SET_LONG_PRESS_MS": 600, "UI_SET_REPEAT_MS": 120, "UI_SET_UPDOWN_HOME": 0,
    "UI_SET_RX_EXT": 0, "UI_SET_VIBRATE": 1, "UI_SET_SCANLINES": 1, "UI_SET_FONT": 0, "UI_SET_BG_MODE": 0, "UI_SET_BG_COLOR": 0, "UI_SET_BG_DIM": 0, "UI_SET_APRS_POPUP_S": 15, "UI_SET_ACCENT": 0,
    "UI_SET_APRS_BEACONS": 0, "UI_SET_APRS_POWER": 0, "UI_SET_APRS_INTERVAL": 600, "UI_SET_APRS_SMART": 1,
    "UI_SET_APRS_KISS": 0, "UI_SET_APRS_MUTE": 0, "UI_SET_POS_FIXED_LAT": 0, "UI_SET_POS_FIXED_LON": 0, "UI_SET_POS_FIXED_ALT": None, "UI_SET_CLOCK": 0, "UI_SET_CLOCK_SHOW": 1, "UI_SET_TONE_MONITOR": 1, "UI_SET_APRS_DIGI": 0, "UI_SET_BCAST_STEP": 200, "UI_SET_SAVER_DEEP": 0,	# Not set
}


def board_power_default(board):
    p = os.path.join(ROOT, "boards", board, "board.c")
    m = re.search(r"\.power_default\s*=\s*(\d+)", open(p, encoding="utf-8").read()) if os.path.exists(p) else None
    return int(m.group(1)) if m else 0


def power_default_count(board):
    """How many levels Settings' default power offers (board_t.power_default_levels, 0 or absent: all)"""
    names = power_names(board) or []
    p = os.path.join(ROOT, "boards", board, "board.c")
    m = re.search(r"\.power_default_levels\s*=\s*(\d+)", open(p, encoding="utf-8").read()) if os.path.exists(p) else None
    n = int(m.group(1)) if m else 0
    return n if 0 < n < len(names) else len(names)


def power_names(board):
    p = os.path.join(ROOT, "boards", board, "board.c")
    if not os.path.exists(p):
        return None
    m = re.search(r"power_names\[\]\s*=\s*\{([^}]*)\}", open(p, encoding="utf-8").read())
    return re.findall(r'"([^"]*)"', m.group(1)) if m else None


def manifest(board):
    cfg = {}
    for a in compile_cmd(board):
        m = re.fullmatch(r"-D(CONFIG_\w+)=(\d+)u?", a)
        if m:
            cfg[m.group(1)] = int(m.group(2))
    text = preprocess(board)
    keys, _ = registry()
    own = own_keys()
    hidden = board_hidden(board)
    # the Settings groups, then the other screens' rows that hold a setting (ui_menus.c tool_groups)
    groups = (array(text, "groups") or []) + (array(text, "tool_groups") or [])
    enums = enum_values(text)
    rows = []
    for g in groups:
        f = split_top(g.strip()[1:-1])
        if len(f) < 3 or not f[2].startswith("s_"):
            continue
        gname = c_string(f[0])
        for it in array(text, f[2]) or []:
            x = split_top(it.strip()[1:-1])
            if len(x) < 6:
                continue
            kind, sid = x[2], norm(x[3])
            if kind not in ("ST_TOGGLE", "ST_LIST", "ST_NUMBER") or sid not in keys or absent(sid, cfg) or sid in hidden:
                continue
            row = {"group": gname, "name": c_string(x[0]), "id": sid.replace("UI_SET_", "").lower(), "key": keys[sid],
                   "type": kind[3:].lower()}
            u = split_top(x[5].strip()[1:-1])
            if kind == "ST_NUMBER":
                inner = split_top(u[0].strip()[1:-1]) if u and u[0].startswith("{") else u
                row["min"], row["max"], row["step"] = (c_int(v) for v in inner[:3])
                unit = inner[3] if len(inner) > 3 else ""
                if '"' in unit:
                    row["unit"] = c_string(unit)
                if None in (row["min"], row["max"], row["step"]):
                    raise SystemExit("settings_keys: %s (%s): its range can't be read" % (sid, row["name"]))
                full = {"L": "Low", "M": "Medium", "H": "High", "U": "Ultra", "UH": "Ultra High"}
                if sid == "UI_SET_MASTER_POWER":	# the board's levels (ui_menus.c set_range)
                    names = power_names(board)
                    if names:
                        row.update(type="list", choices=[[i, full.get(n, n)] for i, n in enumerate(names[:power_default_count(board)])])
                        for k in ("min", "max", "step", "unit"):
                            row.pop(k, None)
                elif sid == "UI_SET_APRS_POWER":	# the channel's power, then the board's levels (set_range)
                    names = power_names(board) or []
                    row.update(type="list", choices=[[0, "Channel's power"]] +
                               [[i + 1, full.get(n, n)] for i, n in enumerate(names)])
                    for k in ("min", "max", "step", "unit"):
                        row.pop(k, None)
                elif sid in ("UI_SET_POS_FIXED_LAT", "UI_SET_POS_FIXED_LON"):	# 1e-7 degree (set_range)
                    hi = 900000000 if sid.endswith("LAT") else 1800000000
                    row.update(min=-hi, max=hi, step=1, scale=7, unit="\u00b0")
            elif kind == "ST_LIST":
                vals = dict(re.findall(r"\.(values|names)\s*=\s*(\w+)", x[5]))
                raw = array(text, vals.get("values", "")) or []
                v = [c_int(a) if c_int(a) is not None else enums.get(a.strip()) for a in raw]
                n = [c_string(a) for a in array(text, vals.get("names", "")) or []]
                if not v or None in v:
                    # never left out quietly: the editor would miss a radio menu row (bringup 62: Highlight color)
                    raise SystemExit("settings_keys: %s (%s): its choices can't be read (%s)" %
                                     (sid, c_string(x[0]), ", ".join(a.strip() for a, b in zip(raw, v) if b is None)))
                row["choices"] = [[a, n[i] if i < len(n) else str(a)] for i, a in enumerate(v)]
            else:
                row["min"], row["max"], row["step"] = 0, 1, 1
            if sid == "UI_SET_MASTER_POWER":
                row["default"] = board_power_default(board)
            elif sid in DEFAULTS:
                if DEFAULTS[sid] is not None:	# None: the radio's own is "Not set", no value to name
                    row["default"] = DEFAULTS[sid]
            else:
                raise SystemExit("settings_keys: %s (%s) has no factory default: add it to DEFAULTS" % (sid, row["name"]))
            rows.append(row)
    # a setting shown in two menus (Settings > Power saving gathers some) is listed once, in its own menu
    home = {}
    for r in rows:
        if r["key"] not in home or home[r["key"]]["group"] == "Power saving":
            home[r["key"]] = r
    return [r for r in rows if home[r["key"]] is r]


def layout(board):
    """The radio's Settings groups in its menus' order, each with its rows' ids in order (every TOGGLE, LIST and NUMBER
    row the board shows, those with fields of their own in the editor too), for the editor to lay its settings out as
    the radio does. A row shown in two groups (Settings > Power saving gathers some) is listed in its own group"""
    cfg = {}
    for a in compile_cmd(board):
        m = re.fullmatch(r"-D(CONFIG_\w+)=(\d+)u?", a)
        if m:
            cfg[m.group(1)] = int(m.group(2))
    text = preprocess(board)
    hidden = board_hidden(board)
    out, seen = [], {}
    for g in (array(text, "groups") or []) + (array(text, "tool_groups") or []):
        f = split_top(g.strip()[1:-1])
        if len(f) < 3 or not f[2].startswith("s_"):
            continue
        ids = []
        for it in array(text, f[2]) or []:
            x = split_top(it.strip()[1:-1])
            if len(x) < 6 or x[2] not in ("ST_TOGGLE", "ST_LIST", "ST_NUMBER"):
                continue
            sid = norm(x[3])
            if not re.fullmatch(r"UI_SET_\w+", sid) or absent(sid, cfg) or sid in hidden:
                continue
            ids.append(sid[len("UI_SET_"):].lower())
        out.append([c_string(f[0]), ids])
    for gi, (name, ids) in enumerate(out):
        for i in ids:
            if i not in seen or out[seen[i]][0] == "Power saving":
                seen[i] = gi
    return [[name, [i for i in ids if seen[i] == gi]] for gi, (name, ids) in enumerate(out)]


# The factory value of each Settings row, for the radio itself (core/ui/ui_setdefaults.c): its menus mark the value a
# row has on a radio reset to its factory settings "(Default)". Made from the same two sources the editor reads, so
# the radio and the editor never disagree: DEFAULTS above (the rows with keys of their own, 0x0040 on) and the
# codeplug editor's KEYS (site/static/js/codeplug/kv.js def) for the preference keys ui_svc_storage.c's ui_keys maps
# to settings (ui_key_ids). The default power is the board's (board.power_default), and a row without a known value has
# no entry
DEFAULTS_C = os.path.join(ROOT, "core", "ui", "ui_setdefaults.c")
KV_JS = os.path.join(ROOT, "site", "static", "js", "codeplug", "kv.js")
KV_H = os.path.join(ROOT, "core", "codeplug", "codeplug_kv.h")


def factory_values():
    out = {sid: v for sid, v in DEFAULTS.items() if v is not None}
    text = open(STORAGE, encoding="utf-8").read()
    rows = re.search(r"ui_keys\[\]\s*=\s*\{(.*?)\};", text, re.S).group(1)
    ckeys = re.findall(r"CODEPLUG_KEY_ROW\((CODEPLUG_KEY_\w+),", rows)
    ids = [norm(x) for x in re.search(r"ui_key_ids\[\]\s*=\s*\{(.*?)\};", text, re.S).group(1).split(",") if x.strip()]
    if len(ckeys) != len(ids):
        raise SystemExit("settings_keys: ui_keys and ui_key_ids differ in length")
    nums = {n: int(v, 16) for n, v in re.findall(r"#define (CODEPLUG_KEY_\w+)\s+(0x[0-9A-Fa-f]+)u", open(KV_H, encoding="utf-8").read())}
    defs = {}
    for key, d in re.findall(r"key: (0x[0-9A-Fa-f]+),[^}]*?def: (true|false|-?\d+)", open(KV_JS, encoding="utf-8").read()):
        defs[int(key, 16)] = 1 if d == "true" else 0 if d == "false" else int(d)
    for ck, sid in zip(ckeys, ids):
        if nums.get(ck) in defs:
            out.setdefault(sid, defs[nums[ck]])
    return out


def defaults_c():
    lines = ["// SPDX-License-Identifier: MIT\n// Copyright (c) 2027 The RadioVibe Authors\n",
             "// Each Settings row's value on a radio reset to its factory settings (ui_setdefaults.h): written by\n",
             "// tools/settings_keys.py --fix from its DEFAULTS and the codeplug editor's KEYS, checked by --check. Don't edit\n",
             "#include \"ui_setdefaults.h\"\n\nconst ui_setdefault_t ui_setdefaults[] = {\n"]
    for sid, v in sorted(factory_values().items()):
        lines.append("\t{ %s, %d },\n" % (sid, v))
    lines.append("};\nconst uint8_t ui_setdefaults_n = (uint8_t)(sizeof ui_setdefaults / sizeof ui_setdefaults[0]);\n")
    return "".join(lines)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--fix", action="store_true")
    ap.add_argument("--manifest", metavar="OUT", help="write the rows the board shows, as JSON, for the editor")
    ap.add_argument("--board", required="--manifest" in sys.argv)
    a = ap.parse_args(argv)
    if a.manifest:
        import json
        rows = manifest(a.board)
        with open(a.manifest, "w", encoding="utf-8") as f:
            json.dump({"format": "radiovibe-settings", "version": 1, "board": a.board, "rows": rows}, f, indent=1)
        print("settings_keys: %d rows for %s in %s" % (len(rows), a.board, a.manifest))
        return 0
    want = wanted()
    keys, retired = registry()
    missing = [e for e in want if e not in keys]
    gone = [e for e in keys if e not in want]
    if a.fix:
        for e in gone:
            retired[keys.pop(e)] = e
        used = set(keys.values()) | set(retired)
        nxt = FIRST
        for e in missing:
            while nxt in used:
                nxt += 1
            if nxt > LAST:
                raise SystemExit("settings_keys: no free key left (0x%04X-0x%04X)" % (FIRST, LAST))
            keys[e] = nxt
            used.add(nxt)
        write(keys, retired)
        open(DEFAULTS_C, "w", encoding="utf-8").write(defaults_c())
        print("settings_keys: %d rows, %d new, %d retired" % (len(keys), len(missing), len(gone)))
        return 0
    if missing or gone:
        for e in missing:
            print("settings_keys: a Settings row without a codeplug key: %s" % e)
        for e in gone:
            print("settings_keys: a key whose Settings row is gone: %s" % e)
        print("settings_keys: run python3 tools/settings_keys.py --fix (then rebuild the firmware and RadioVibe Web)")
        return 1
    if not os.path.exists(DEFAULTS_C) or open(DEFAULTS_C, encoding="utf-8").read() != defaults_c():
        print("settings_keys: core/ui/ui_setdefaults.c is out of step with DEFAULTS or the editor's KEYS")
        print("settings_keys: run python3 tools/settings_keys.py --fix")
        return 1
    bad = screen_problems()
    for e in bad:
        print("settings_keys: " + e)
    if bad:
        return 1
    print("settings_keys: %d rows, every one with its key; every Tools > APRS row placed" % len(keys))
    return 0


if __name__ == "__main__":
    sys.exit(main())
