#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
# Build RadioVibe Web, with the newest releases (releases/ha2, tools/radiovibe_release.py), and publish it on GitHub
# Pages: a new commit on the gh-pages branch, served at https://thedisturbed50.github.io/RadioVibe/. The firmware is
# built first if it isn't: the page lists its features. The AMSAT bulletin the scheduled job keeps there stays.
#   tools/publish_pages.sh [remote]      (default remote: radiovibe)
set -e
remote=${1:-radiovibe}
top=$(git rev-parse --show-toplevel)
cd "$top"
[ -f build/ha2/rfoundry_ha2.bin ] || make BOARD=ha2 -j2
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
python3 tools/radiovibe_web.py --out "$out/site"
touch "$out/site/.nojekyll"
# today's AMSAT bulletin, kept on gh-pages by .github/workflows/amsat-tle.yml: carried over, not dropped
git fetch -q "$remote" gh-pages 2>/dev/null || true
if git cat-file -e FETCH_HEAD:data/amsat-tle.txt 2>/dev/null; then
	git show FETCH_HEAD:data/amsat-tle.txt > "$out/site/data/amsat-tle.txt"
fi
# the site's tree, written from its own index so the working tree and index stay as they are
GIT_INDEX_FILE="$out/index" git --git-dir="$top/.git" --work-tree="$out/site" -C "$out/site" add -A -f .
tree=$(GIT_INDEX_FILE="$out/index" git --git-dir="$top/.git" write-tree)
git fetch -q "$remote" gh-pages 2>/dev/null || true
parent=$(git rev-parse -q --verify FETCH_HEAD 2>/dev/null || true)
if [ -n "$parent" ] && [ "$(git rev-parse "$parent^{tree}")" = "$tree" ]; then
	echo "publish_pages: the site is unchanged"
	exit 0
fi
commit=$(git -c user.name=RadioVibe -c user.email=radiovibe@localhost commit-tree "$tree" ${parent:+-p "$parent"} \
	-m "RadioVibe Web from $(git rev-parse --short HEAD)")
git push "$remote" "$commit:refs/heads/gh-pages"
echo "publish_pages: $commit"
