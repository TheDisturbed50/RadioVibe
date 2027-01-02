#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""RadioVibe releases: the images RadioVibe Web installs, kept in releases/ha2/ (releases.json, one .bin and one .md
of notes a release). tools/radiovibe_web.py puts the newest of them on the site, so the firmware page installs a
release without a download, and the codeplug editor offers an update after a read; tools/publish_pages.sh publishes.

    # build the release from a clean, committed tree (RELEASE=vYY.M.N, BUILD_SOURCE=official) and add it
    python3 tools/radiovibe_release.py add --alpha 107 --summary "APRS decoder gain" --notes notes.md --build
    # add an image already built (its commit: --git, default HEAD)
    python3 tools/radiovibe_release.py add --alpha 107 --summary "..." --notes notes.md --bin build/ha2/rfoundry_ha2.bin
    python3 tools/radiovibe_release.py list

A release's name is vYY.M.N: the year and month it was made, N its alpha number (tools/release_version.py's form, so
the radio shows it on its splash and About, and RadioFoundry's update checks compare it).
"""

import argparse
import datetime
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BOARD = "ha2"
DIR = os.path.join(ROOT, "releases", BOARD)
INDEX = os.path.join(DIR, "releases.json")
REPO = "TheDisturbed50/RadioVibe"


def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, check=True, capture_output=True, text=True).stdout.strip()


def load():
    if not os.path.exists(INDEX):
        return {"format": "radiovibe-releases/1", "board": BOARD, "releases": []}
    return json.load(open(INDEX, encoding="utf-8"))


def save(idx):
    idx["releases"].sort(key=lambda r: r["bringup"])
    with open(INDEX, "w", encoding="utf-8") as f:
        json.dump(idx, f, indent=1, ensure_ascii=False)
        f.write("\n")


def features(data):
    found = re.findall(rb"[A-Z0-9_,]{20,}HOSTLINK", data)
    return found[0].decode("ascii").strip(",") if len(found) == 1 else ""


def features_unlisted():
    text = open(os.path.join(ROOT, "config", "features.mk")).read()
    defined = re.findall(r"^CONFIG_([A-Z0-9_]+) \?= ", text, re.M)
    m = re.search(r"^FEATURES\s*:?=((?:.*\\\n)*.*)", text, re.M)
    listed = set(m.group(1).replace("\\", " ").split()) if m else set()
    return [d for d in defined if d not in listed]


def add(a):
    idx = load()
    if any(r["bringup"] == a.bringup for r in idx["releases"]) and not a.replace:
        raise SystemExit("radiovibe_release: alpha %d is already released (--replace to redo it)" % a.bringup)
    when = datetime.date.fromisoformat(a.date) if a.date else datetime.date.today()
    version = "v%d.%d.%d" % (when.year % 100, when.month, a.bringup)
    unlisted = features_unlisted()
    if unlisted:
        # A switch left out of FEATURES is never passed to the compiler, so its code is built out whatever config.mk says
        raise SystemExit("radiovibe_release: config/features.mk defines %s but leaves it out of FEATURES" % ", ".join(unlisted))
    if a.build:
        if git("status", "--porcelain", "--untracked-files=no"):
            raise SystemExit("radiovibe_release: commit first (a release is built from a clean tree)")
        subprocess.run(["make", "BOARD=%s" % BOARD, "-j2", "RELEASE=%s" % version, "BUILD_SOURCE=official",
                        "BUILD_SOURCE_REPO=%s" % REPO], cwd=ROOT, check=True)
        image = os.path.join(ROOT, "build", BOARD, "rfoundry_%s.bin" % BOARD)
        commit = "HEAD"
    else:
        if not a.bin:
            raise SystemExit("radiovibe_release: --build or --bin FILE")
        image, commit = a.bin, a.git
    data = open(image, "rb").read()
    if b"RadioVibe HA2" not in data:
        raise SystemExit("radiovibe_release: %s is not a RadioVibe HA2 image" % image)
    full = git("rev-parse", commit)
    name = "RadioVibe_HA2_alpha%d" % a.bringup
    os.makedirs(DIR, exist_ok=True)
    if os.path.abspath(image) != os.path.join(DIR, name + ".bin"):
        shutil.copyfile(image, os.path.join(DIR, name + ".bin"))
    if a.notes and os.path.abspath(a.notes) != os.path.join(DIR, name + ".md"):
        shutil.copyfile(a.notes, os.path.join(DIR, name + ".md"))
    entry = {
        "board": BOARD, "variant": "full", "version": version, "bringup": a.bringup,
        # Every release is an alpha (the owner's call, Jan 1 2027): "Alpha 106" wherever it shows. The index keeps its
        # number under "bringup", the key every reader sorts by
        "title": "Alpha %d" % a.bringup, "stage": "alpha", "summary": a.summary, "date": when.isoformat(),
        "git": full[:8], "git_time": int(git("log", "-1", "--format=%ct", full)),
        "file": name + ".bin", "notes": name + ".md" if a.notes or os.path.exists(os.path.join(DIR, name + ".md")) else "",
        "size": len(data), "sha256": hashlib.sha256(data).hexdigest(), "features": features(data),
    }
    idx["releases"] = [r for r in idx["releases"] if r["bringup"] != a.bringup] + [entry]
    save(idx)
    print("radiovibe_release: %s (%s), %d bytes, sha256 %s, commit %s" % (entry["title"], version, len(data),
                                                                          entry["sha256"][:16], entry["git"]))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("add", help="add a release")
    p.add_argument("--alpha", "--bringup", dest="bringup", type=int, required=True, help="the alpha number")
    p.add_argument("--summary", required=True, help="one line: what the release brings")
    p.add_argument("--notes", help="the release notes (Markdown)")
    p.add_argument("--build", action="store_true", help="build it now, from a clean tree")
    p.add_argument("--bin", help="an image already built")
    p.add_argument("--git", default="HEAD", help="the commit the --bin image was built from")
    p.add_argument("--date", help="YYYY-MM-DD (default today)")
    p.add_argument("--replace", action="store_true")
    sub.add_parser("list", help="list the releases")
    a = ap.parse_args(argv)
    if a.cmd == "add":
        add(a)
    else:
        for r in load()["releases"]:
            print("%-11s %-12s %s  %s  %s" % (r["title"], r["version"], r["date"], r["git"], r["summary"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
