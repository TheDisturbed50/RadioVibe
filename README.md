# RadioVibe

**Retro-styled open firmware for the Ailunce / Retevis HA2 handheld.** RadioVibe is a port of
[RadioFoundry](https://github.com/RadioFoundry/RadioFoundry) (MIT) to the HA2's AT32F403A MCU and BK4819 RF chip,
with a 90s look: Vapor Chrome, Desktop 95, Desktop XP, Obsidian, Terminal, Pixel Pager and your own Custom theme.

The HA2 is a solid foundation for Radio Hardware, and I hope this software can help prove that - and add value to your experience as a radio operator!

**AI Disclosure**:
Yep, this software is *vibe*-coded. But this isn't just the raw output of a prompt - I used Claude in the role of the Dev Team, and we the users are the Project Managers (as well as the client). This allows changes to be made rapidly, but we have to take these changes one at a time and do some due diligence through testing.

### 🌐 [RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/)

Install and update firmware and edit the radio's codeplug from a Chromium browser (Chrome, Edge) over the
Programming Cable. The latest release is built in, so there is nothing to download, and your files never leave your
computer.

**[RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/)** · **[Changelog](CHANGELOG.md)** ·
**[Release images](releases/ha2/)**

<p><img src="docs/radiovibe/images/themes.png" width="640" alt="Vapor Chrome, Desktop 95, Desktop XP, Obsidian, Terminal and Pixel Pager on the HA2's home screen"></p>
<p><img src="docs/radiovibe/images/screens.png" width="640" alt="FM receive, airband AM in dual watch, the APRS packet page with its compass, and Tools > APRS"></p>

> ⚠️ **Experimental firmware.** RadioVibe is a hobby project tested on one radio. RadioVibe Web shows this notice
> when the Firmware page first opens. Keep a backup of your stock
> firmware and codeplug. The default build transmits across the stock firmware's wide range (136–174 and
> 400–480 MHz); **you are responsible for transmitting only where you are licensed to**. Build with `HA2_WIDE_TX=0`
> for amateur-band transmit only.

## What works on the HA2

- **FM** receive and transmit with the stock calibration (L/M/H power plus a scaled Ultra level), CTCSS/DCS,
  12.5/25 kHz, airband AM receive, battery saver, UHF squelch tuned from on-air logs.
- **APRS**: receive past the squelch, beacons (fixed or GPS), Monitor Mode with a full-screen packet page
  (compass, distance and bearing, decoded fields, raw packet), packet log, beacon alerts and a mute list.
- **GPS** receiver, position screens, degrees/minutes formats, fixed position with altitude.
- **Satellite tracking** from TLEs loaded with RadioVibe Web.
- **Themes**, a boot picture of your own, scan lines, remappable keys and knob function on Home.
- **Codeplug editor**: channels, zones, side keys, every menu setting, synced both ways with the radio.
- Talk permit tones (including a trunking-style preset), charging LED and charge-only mode, crash report.

DMR, P25 and NXDN are part of RadioFoundry but the HA2's hardware is FM only; P25 receive is an open experiment.

## Installing

1. Open [RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/) in Chrome or Edge.
2. On the **Firmware** page the latest release is already selected. Connect the radio with the Programming Cable,
   choose the port, then select **Write to Radio**. A radio on the stock firmware goes through the **Update mode** tab
   once; after that, updates run on the radio as it is, with no key combination.
3. The page never writes the vendor bootloader (0x08000000–0x08003FFF), and it refuses files not built for the HA2.
   Earlier releases are in the same list, and **Use a file instead** takes an image of your own.

To go back to stock, flash the Ailunce firmware through the radio's own update mode. RadioVibe keeps its settings in
the MCU's flash and only reads the stock EEPROM (for calibration); it never writes it.

The AMSAT button on the Satellites page needs the local launcher (`Start RadioVibe Web.py` in RadioVibe Web's zip);
on the hosted page, paste TLEs instead.

## How RadioVibe differs

### From the stock (OEM) firmware

| | Stock V1.00.07 | RadioVibe |
|---|---|---|
| Squelch closing | Long tail after a signal drops (since V1.00.06) | RadioFoundry's squelch without the stock tail-detection wait; noise decides, with an adjustable UHF backstop |
| Programming | Factory CPS on Windows | RadioVibe Web in the browser: codeplug, every menu setting, side keys, boot picture, themes |
| Firmware updates | Key combination at power-on, full rewrite | Live over the Programming Cable, only the changed sectors; the latest release is built into the page |
| APRS | Beacons and messages | Adds Monitor Mode: a full-screen packet page with compass, distance and bearing, a packet log, alerts and a mute list |
| Extras | | Satellite tracking, airband AM receive, scaled Ultra power, remappable keys, six themes plus Custom, crash report |
| Kept from stock | | The factory calibration (read from the EEPROM, never written) and the vendor bootloader, so stock can always go back on |
| Not yet in RadioVibe | Bluetooth, voice prompts, languages other than English | |

### From RadioFoundry

- **One radio.** RadioVibe targets only the HA2 and drops what its FM-only hardware can't use: DMR, P25 and NXDN
  stay in the tree but are not built.
- **New platform and board.** The Artery AT32F403A platform, the HA2 board (display, keypad, BK4819 receive and
  transmit paths, GPS, charging) and a flash loader for live updates were written for this port.
- **HA2 features.** Ultra power level, UHF squelch backstop, APRS Monitor Mode and its packet page, scan lines,
  charge-only mode.
- **Its own look and tools.** The RadioVibe themes and boot pictures, RadioVibe Web (RadioFoundry's codeplug editor
  and loader inside RadioVibe's own pages), and releases installed straight from GitHub Pages.
- **Upstream fixes still come in.** The full RadioFoundry history is kept, and fixes that fit are cherry-picked (bringup 64
  brought six).

## Milestones so far

| When | Milestone |
|---|---|
| Dec 18 | AT32F403A platform boots; images written through the vendor bootloader |
| Dec 25 | FM receive and transmit with the factory calibration; settings in the MCU's own flash |
| Dec 25 | Live updates over the Programming Cable, no key combination |
| Dec 25–26 | GPS, APRS transmit, RadioVibe Web with the codeplug editor |
| Dec 27 | Satellite tracking, APRS receive decoding real packets, airband AM, battery saver |
| Dec 28 | Every menu setting in the editor, APRS Monitor Mode packet page, upstream fixes, public repository and web page |

64 bringups in eleven days, most of them tried on the air. A session on bringup 63 decoded 31 APRS packets from seven
stations with no crash. Details are in the [changelog](CHANGELOG.md).

## Building

```sh
make BOARD=ha2 -j2                    # build/ha2/rfoundry_ha2.bin
make BOARD=ha2 stack-check            # task stack headroom
make -C tests/host run                # host tests and UI flow tests
python3 tools/radiovibe_web.py --out build/radiovibe-web --zip build/radiovibe-web.zip
tools/publish_pages.sh                # rebuild the web tools, with the releases, and publish them on Pages
```

Needs `arm-none-eabi-gcc` and Python 3. Board code is in `boards/ha2/`, the AT32F403A platform in
`platform/at32f403a/`, the web tools in `site/radiovibe/`. Making a release:
[docs/radiovibe/releasing.md](docs/radiovibe/releasing.md).

## Upstream and credits

RadioVibe keeps RadioFoundry's full history so upstream fixes can be cherry-picked. RadioFoundry's own README is at
[docs/RADIOFOUNDRY-README.md](docs/RADIOFOUNDRY-README.md) and its developer docs under [docs/](docs/).
Licensed under the [MIT License](LICENSE), copyright the RadioFoundry Authors; see [NOTICE.md](NOTICE.md).

RadioVibe is not affiliated with Ailunce, Retevis or the RadioFoundry project.
