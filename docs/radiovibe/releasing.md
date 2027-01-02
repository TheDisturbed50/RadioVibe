<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->
# Releasing RadioVibe

Releases are installed from [RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/): the Firmware page carries
the latest release and writes it to the radio, with no file to download. The codeplug editor offers
the update after it reads a radio running an older build.

Every release is an **alpha** from bringup 106 on: the tool titles it "Bringup 106 Alpha" and marks it
`"stage": "alpha"`, and the changelog heading says Alpha. The version the radio shows stays `vYY.M.N`.

The release store is `releases/ha2/` on `main`: `releases.json`, plus one image (`.bin`) and one set of notes (`.md`)
per release. The site carries only the newest (a user can still write their own file); older ones stay in the repository.

## Making a release

1. Commit everything, then update `CHANGELOG.md` with the new bringup (move it out of Unreleased).
   Update the [manual](#the-manual) too.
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

## The manual

The manual is the Markdown in [manual/](manual/README.md). GitHub shows the files as they are, and RadioVibe Web's **Manual**
page is built from the same files each time the site is published.

| When | Do |
|---|---|
| A feature changes | Update its chapter. Mark a new feature "Not yet checked on the air", and remove the mark when the [check](on-air-checks.md) passes |
| A setting is added, renamed or removed | Update [08-settings.md](manual/08-settings.md). `python3 tools/radiovibe_manual.py --check` names missing settings, and the site doesn't build until they are there |
| A screen changes | Run `python3 tools/radiovibe_shots.py`, look at the pictures in `manual/images/` and commit the ones that changed |

## Release names

| Field | Example | Meaning |
|---|---|---|
| `title` | Bringup 106 Alpha | Shown on the Firmware page and in the editor's update offer |
| `stage` | alpha | The release's stage (from bringup 106; older entries have none) |
| `version` | v26.12.65 | Release name in the firmware; RadioFoundry's update checks compare it |
| `git`, `git_time` | 1a2b3c4d | The commit; a radio's running build is matched by it |
| `sha256` | | Checked by the Firmware page after it loads the image |
