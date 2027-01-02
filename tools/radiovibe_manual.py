#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
"""radiovibe_manual: the HA2's manual (docs/radiovibe/manual/*.md) as RadioVibe Web's Manual pages.

radiovibe_web.py calls pages() for the site. By hand:

    python3 tools/radiovibe_manual.py --check      every Settings row of the radio is in the settings chapter, every
                                                   picture is there and used
The Markdown is rendered as the docs pages of RadioFoundry's site are (site/rfoundrysite/docs.py: the same parser and
GitHub's heading ids), so a page reads the same on GitHub and here.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "docs", "radiovibe", "manual")
BLOB = "https://github.com/TheDisturbed50/RadioVibe/blob/main/"
SETTINGS = "08-settings.md"
WHOLE = "all.html"
# Rows of the shared menus the HA2 doesn't show, with the reason
NOT_SHOWN = {"Volume": "the volume knob sets it", "Call end tone": "digital calls only", "Emergency tone": "digital only"}


def chapters():
    return ["README.md"] + sorted(f for f in os.listdir(SRC) if re.match(r"\d\d-.*\.md$", f))


def text_of(name):
    """A page's Markdown without the license comments and the links to the next page that GitHub's readers use"""
    text = open(os.path.join(SRC, name), encoding="utf-8").read()
    text = re.sub(r"\A(<!--.*?-->\s*)+", "", text, flags=re.S)
    return re.sub(r"\n---\n\n[^\n]*\[Contents\]\(README\.md\)[^\n]*\n\Z", "\n", text)


def title_of(name):
    return re.match(r"# (.*)", text_of(name)).group(1)


def html_name(name):
    return "index.html" if name == "README.md" else name[:-3] + ".html"


def render(name, whole=False):
    """The page's HTML and its second-level headings, [(id, text)]. whole: for the one page that holds every chapter,
    where ids carry the chapter's name and links stay on the page"""
    sys.path.insert(0, os.path.join(ROOT, "site"))
    from markdown_it import MarkdownIt
    from rfoundrysite.docs import slug
    md = MarkdownIt("commonmark", {"html": True}).enable(["table", "strikethrough"])
    tokens = md.parse(text_of(name))
    own = name[:-3]
    heads = []

    def link(href):
        if re.match(r"https?:", href):
            return href.replace("https://thedisturbed50.github.io/RadioVibe/", "../", 1)
        path, _, frag = href.partition("#")
        if path in names:
            if whole:
                return "#" + path[:-3] + ("--" + frag if frag else "")
            return html_name(path) + ("#" + frag if frag else "")
        if not path:
            return "#" + (own + "--" + frag if whole else frag)
        return BLOB + os.path.relpath(os.path.normpath(os.path.join(SRC, path)), ROOT).replace(os.sep, "/") + (
            "#" + frag if frag else "")

    names = chapters()
    for i, t in enumerate(tokens):
        if t.type == "heading_open":
            words = tokens[i + 1].content
            at = slug(words)
            t.attrSet("id", own if whole and t.tag == "h1" else own + "--" + at if whole else at)
            if t.tag == "h2":
                heads.append((at, re.sub(r"[`*\\]", "", words)))
        for c in t.children or []:
            if c.type == "link_open":
                c.attrSet("href", link(c.attrGet("href")))
            elif c.type == "image":
                c.attrSet("loading", "lazy")
                c.attrSet("width", "320")
                c.attrSet("height", "256")
    html = md.renderer.render(tokens, md.options, {})
    # a wide table scrolls inside its own box on a phone
    return html.replace("<table>", '<div class="rv-table"><table>').replace("</table>", "</table></div>"), heads


def pages():
    """[(file name, title, the HTML between the header and the footer)]"""
    names = chapters()
    titles = {n: title_of(n) for n in names}
    done = {n: render(n) for n in names}
    out = []

    def side(current):
        rows = []
        for n in names:
            here = n == current
            rows.append('<li><a href="%s"%s>%s</a>' % (html_name(n), ' aria-current="page"' if here else "",
                                                      "Contents" if n == "README.md" else titles[n]))
            if here and n != "README.md" and done[n][1]:
                rows.append("<ul>%s</ul>" % "".join('<li><a href="#%s">%s</a></li>' % h for h in done[n][1]))
            rows.append("</li>")
        rows.append('<li><a href="%s"%s>All chapters, to print</a></li>' % (
            WHOLE, ' aria-current="page"' if current == WHOLE else ""))
        return ('<nav class="win rv-toc" aria-label="Manual"><div class="bar"><span>MANUAL</span></div>'
                '<div class="body"><ul>%s</ul></div></nav>' % "".join(rows))

    for i, n in enumerate(names):
        step = []
        if i:
            step.append('<a href="%s">&larr; %s</a>' % (html_name(names[i - 1]), "Contents" if i == 1 else titles[names[i - 1]]))
        if i + 1 < len(names):
            step.append('<a class="next" href="%s">%s &rarr;</a>' % (html_name(names[i + 1]), titles[names[i + 1]]))
        edit = '<p class="muted"><a href="%sdocs/radiovibe/manual/%s">This page on GitHub</a></p>' % (BLOB, n)
        out.append((html_name(n), titles[n], '<div class="rv-manual">%s<article class="win rv-doc"><div class="body">%s'
                    '<nav class="rv-step" aria-label="Previous and next chapter">%s</nav>%s</div></article></div>'
                    % (side(n), done[n][0], "".join(step), edit)))
    every = "".join("<section>%s</section>" % render(n, True)[0] for n in names)
    out.append((WHOLE, "RadioVibe Manual, all chapters", '<div class="rv-manual">%s<article class="win rv-doc"><div class="body">'
                '<p class="rv-print"><button type="button" onclick="print()">Print or save as PDF</button></p>%s</div></article></div>'
                % (side(WHOLE), every)))
    return out


def radio_rows():
    """The names of the HA2's Settings rows, as its build compiles them"""
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import settings_keys as k
    cfg = {m.group(1): int(m.group(2)) for a in k.compile_cmd("ha2")
           for m in [re.fullmatch(r"-D(CONFIG_\w+)=(\d+)u?", a)] if m}
    text, hidden = k.preprocess("ha2"), k.board_hidden("ha2")
    rows = []
    for g in k.array(text, "groups"):
        f = k.split_top(g.strip()[1:-1])
        if len(f) < 3 or not f[2].startswith("s_"):
            continue
        rows.append(k.c_string(f[0]))
        for it in k.array(text, f[2]) or []:
            x = k.split_top(it.strip()[1:-1])
            name = k.c_string(x[0]) if len(x) > 3 else None
            sid = k.norm(x[3]) if len(x) > 3 else ""
            if name and (x[2] == "ST_ACTION" or not (k.absent(sid, cfg) or sid in hidden)):
                rows.append(name)
    return rows


def problems():
    bad = []
    chapter = text_of(SETTINGS)
    for r in dict.fromkeys(radio_rows()):
        if r and r not in NOT_SHOWN and not re.search(r"(^\| |^## (\d )?|, |\*\*)%s\b" % re.escape(r), chapter, re.M):
            bad.append("%s has no row for the radio's setting %r" % (SETTINGS, r))
    used = set()
    for n in chapters():
        used |= set(re.findall(r"\]\(images/([^)]+)\)", text_of(n)))
    there = set(os.listdir(os.path.join(SRC, "images")))
    bad += ["picture %s is missing" % f for f in sorted(used - there)]
    bad += ["picture %s is not used" % f for f in sorted(there - used)]
    index = text_of("README.md")
    bad += ["README.md doesn't list %s" % n for n in chapters()[1:] if "(%s)" % n not in index]
    return bad


def main():
    if sys.argv[1:] != ["--check"]:
        sys.exit(__doc__)
    bad = problems()
    for b in bad:
        print("radiovibe_manual: " + b)
    print("radiovibe_manual: %s" % ("%d problems" % len(bad) if bad else "%d pages, in step with the radio's settings" % len(chapters())))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
