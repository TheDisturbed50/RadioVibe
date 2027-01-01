<h1 align="center"><img src="docs/radiovibe/images/logo.svg" width="640" alt="RadioVibe"></h1>

**Retro-styled open firmware for the Ailunce / Retevis HA2 handheld.** RadioVibe is a port of
[RadioFoundry](https://github.com/RadioFoundry/RadioFoundry) (MIT) to the HA2's AT32F403A MCU and BK4819 RF chip,
with a 90s look: Vapor Chrome, Desktop 95, Desktop XP, Obsidian, Pixel Pager, Night Drive, Hi-Fi Stack and your own Custom theme.

The HA2 is a solid foundation for Radio Hardware, and I hope this software can help prove that - and add value to your experience as a radio operator!

**Early Success** - This firmware already feels *faster* than OEM. And we are able to add features easily with the RadioFoundry engine running the device.

**Low Risk to Try** - Bootloader on the HA2 is isolated by design, so it will always exist as a fallback for OEM or other firmware flashes. The OEM memory is also kept in tact and isolated to a read-only rule for RadioVibe, so device calibration and fallback to OEM has a codeplug in place.

**AI Disclosure**:
Yep, this software is *vibe*-coded. I know, I know, you're seeing a lot of this lately... But this isn't just the raw output of a prompt - I used Claude in the role of the Dev Team, and we the users are the Project Managers (as well as the client). This allows changes to be made rapidly, concisely, and with purpose. but we have to take these changes one at a time and do some due diligence through testing.

### 🌐 [RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/)

Install and update firmware and edit the radio's codeplug from a Chromium browser (Chrome, Edge) over the
Programming Cable. The latest release is built in, so there is nothing to download, and your files never leave your
computer.

**[RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/)** · **[Changelog](CHANGELOG.md)** ·
**[Release images](releases/ha2/)**

<p><img src="docs/radiovibe/images/themes.png" width="640" alt="Vapor Chrome, Desktop 95, Desktop XP, Obsidian and Pixel Pager on the HA2's home screen"></p>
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

The [Debug page](https://thedisturbed50.github.io/RadioVibe/debug/) reads a running radio over the Programming Cable:
a report for a problem, the screen with on-screen keys, a receiver monitor (signal, noise, squelch) and a console.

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

## Contributing

Bug reports, test results and pull requests are welcome.

- **Report a problem.** [Open an issue](https://github.com/TheDisturbed50/RadioVibe/issues/new/choose) with the
  bringup number from Settings > About, and attach a report from RadioVibe Web's Debug page if you can (**Read report**, then **Save all**).
- **Share test results.** Transmit power measurements and on-air reports from other HA2 radios are especially useful.
- **Contribute code.** Fork the repository, create a branch from `main`, run `make -C tests/host run`, then open a pull
  request that says what changed and how you tested the change. Read the
  [contributing guide](docs/dev/contributing.md) and the [clean-room rules](docs/CLEANROOM.md) first, because code
  from other radio firmware or GPL projects cannot be accepted.

*Not a coder? You can also support the developer with a coffee.*

<a href="https://ko-fi.com/thedisturbed50"><img src="docs/radiovibe/images/buy-me-a-coffee.svg" height="48" alt="Buy me a coffee"></a>
