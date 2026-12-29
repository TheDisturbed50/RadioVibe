<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->
# Releasing RadioVibe

Releases are installed from [RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/): the Firmware page lists
the newest releases and writes the selected one to the radio, with no file to download. The codeplug editor offers
the update after it reads a radio running an older build.

The release store is `releases/ha2/` on `main`: `releases.json`, plus one image (`.bin`) and one set of notes (`.md`)
per release. The site carries only the newest (a user can still write their own file); older ones stay in the repository.

## Making a release

1. Commit everything, then update `CHANGELOG.md` with the new bringup (move it out of Unreleased).
2. Write the release notes in a Markdown file.
3. Build and add the release:

   ```sh
   python3 tools/radiovibe_release.py add --bringup 65 --summary "One line for the Firmware page" --notes notes.md --build
   ```

   `--build` refuses a tree with uncommitted changes. It builds with `RELEASE=vYY.M.N` (year and month of the
   release, then the bringup number), so the radio shows the release name on its splash and About screen, and with
   `BUILD_SOURCE=official`.
4. Commit `releases/ha2/` and `CHANGELOG.md`, then push `main`.
5. Publish the site:

   ```sh
   tools/publish_pages.sh
   ```

   This builds RadioVibe Web with the releases and adds a commit to the `gh-pages` branch. GitHub Pages serves the
   new site within a minute or two.

## Release names

| Field | Example | Meaning |
|---|---|---|
| `title` | Bringup 65 | Shown on the Firmware page and in the editor's update offer |
| `version` | v26.12.65 | Release name in the firmware; RadioFoundry's update checks compare it |
| `git`, `git_time` | 1a2b3c4d | The commit; a radio's running build is matched by it |
| `sha256` | | Checked by the Firmware page after it loads the image |
