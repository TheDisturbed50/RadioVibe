#!/bin/sh
# Build RadioVibe Web and publish it on GitHub Pages (the gh-pages branch, served at
# https://thedisturbed50.github.io/RadioVibe/). Needs the HA2 firmware built first: the page lists its features.
#   tools/publish_pages.sh [remote]      (default remote: radiovibe)
set -e
remote=${1:-radiovibe}
top=$(git rev-parse --show-toplevel)
cd "$top"
[ -f build/ha2/rfoundry_ha2.bin ] || make BOARD=ha2 -j2
out=$(mktemp -d)
python3 tools/radiovibe_web.py --out "$out/site"
touch "$out/site/.nojekyll"
rev=$(git rev-parse --short HEAD)
cd "$out/site"
git init -q -b gh-pages
git add -A
git -c user.name=RadioVibe -c user.email=radiovibe@localhost commit -q -m "RadioVibe Web from $rev"
git push -f "$top/.git" gh-pages:gh-pages
cd "$top"
git push -f "$remote" gh-pages
rm -rf "$out"
