<h1 align="center"><img src="docs/radiovibe/images/logo.svg" width="640" alt="RadioVibe"></h1>

<p align="center"><b>Retro-styled open firmware for the Ailunce / Retevis HA2 handheld radio.</b></p>

<p align="center">
<a href="https://thedisturbed50.github.io/RadioVibe/"><b>🌐 Install from your browser</b></a> ·
<a href="https://thedisturbed50.github.io/RadioVibe/manual/"><b>📖 Manual</b></a> ·
<a href="#what-it-does">What it does</a> ·
<a href="#install">Install</a> ·
<a href="CHANGELOG.md">Changelog</a> ·
<a href="#contributing">Contributing</a>
</p>

<p align="center"><img src="docs/radiovibe/images/themes.png" width="860" alt="The HA2's home screen in seven themes: Vapor Chrome, Desktop 95, Desktop XP, Obsidian, Night Drive, Hi-Fi Stack and Pixel Pager"></p>

The HA2 is a solid foundation for Radio Hardware, and I hope this software can help prove that - and add value to your experience as a radio operator!

**Early Success** - This firmware already feels *faster* than OEM. And we are able to add features easily with the [RadioFoundry](https://github.com/RadioFoundry/RadioFoundry) engine running the device.

**Low Risk to Try** - Bootloader on the HA2 is isolated by design, so it will always exist as a fallback for OEM or other firmware flashes. The OEM memory is also kept intact and isolated to a read-only rule for RadioVibe, so device calibration and fallback to OEM has a codeplug in place.

**AI Disclosure**:
Yep, this software is *vibe*-coded. I know, I know, you're seeing a lot of this lately... But this isn't just the raw output of a prompt - I used Claude in the role of the Dev Team, and we the users are the Project Managers (as well as the client). This allows changes to be made rapidly, concisely, and with purpose. But we have to take these changes one at a time and do some due diligence through testing.

> [!WARNING]
> **Experimental firmware.** RadioVibe is a hobby project tested on one radio. Keep a copy of your stock firmware and
> codeplug. The firmware transmits across the stock firmware's wide range (136–174 and 400–480 MHz), and **you are
> responsible for transmitting only where you are licensed to**. It also transmits on the 1.25 m band (222–225 MHz)
> **for radios modified for it**: a stock HA2 is not made for that band, and transmitting there unmodified can damage
> it ([The 1.25 m band](docs/radiovibe/1.25m-band.md)).

## What it does

<table>
<tr>
<td align="center"><img src="docs/radiovibe/images/screen-receive.png" width="240" alt="Receiving on an FM channel, with the signal strength"><br>FM receive</td>
<td align="center"><img src="docs/radiovibe/images/screen-aprs-packet.png" width="240" alt="An APRS packet with a compass, distance and bearing"><br>APRS packets with a compass</td>
<td align="center"><img src="docs/radiovibe/images/screen-aprs-messages.png" width="240" alt="An APRS conversation with a delivered reply"><br>APRS conversations</td>
</tr>
<tr>
<td align="center"><img src="docs/radiovibe/images/screen-spectrum.png" width="240" alt="The spectrum analyzer"><br>Spectrum analyzer</td>
<td align="center"><img src="docs/radiovibe/images/screen-fm-radio.png" width="240" alt="FM Radio with the station's name and song"><br>FM Radio (Hi-Fi Stack theme)</td>
<td align="center"><img src="docs/radiovibe/images/screen-satellite.png" width="240" alt="A satellite pass drawn across the sky"><br>Satellite tracking</td>
</tr>
</table>

| Area | Features |
|---|---|
| **Everyday radio** | FM on VHF and UHF, CTCSS/DCS with a tone monitor, 12.5 and 25 kHz, scan, dual watch, airband AM receive, talk permit tones |
| **Power** | Low, Medium and High from the radio's own factory calibration, plus Ultra High (UH) for channels where you choose it |
| **APRS** | Beacons by GPS or from a fixed position, a packet page with compass, distance and bearing, two-way messages and group bulletins, a digipeater, and a KISS TNC for phone apps over Bluetooth |
| **Tools** | Spectrum analyzer with waterfall, fox hunt page with attenuator, activity log, satellite tracking, GPS position |
| **Listening** | FM Radio (88–108 MHz) with seek, presets and RDS. A NOAA weather alert tone heard on the VFO shows a banner |
| **Bluetooth** | Headset audio, wireless PTT buttons, phone link for APRS apps |
| **Battery** | Battery saver (Low, Medium or High), a battery log with graph and drain rate, and a charge-only mode when the radio is off |
| **Make it yours** | Seven retro themes plus your own, an LCD-style font, a boot picture, remappable keys and knob, and a quick menu you can rearrange |

Some of the newest features have passed their software tests but are still waiting for a check on the air. The
[on-air checklist](docs/radiovibe/on-air-checks.md) shows which ones, and test reports are welcome. What may come next is
in the [changelog's Planned list](CHANGELOG.md#planned).

**Not supported:** DMR, P25, NXDN and other digital voice modes, because the HA2's hardware is analog only. VOX isn't
written yet. The menus are in English only.

## Install

You need an HA2, its Programming Cable, and Chrome or Edge on a computer.

**From the stock firmware**

1. Save your codeplug with the Ailunce software, and keep a copy of the stock firmware file.
2. Open [RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/). The latest release is already selected on the
   **Firmware** page.
3. Turn the radio off and connect the Programming Cable.
4. Hold **PTT** and the **PF1** side key, and turn the radio on. The LED turns yellow and the screen stays dark.
5. Select the **Update mode** tab, choose the cable's port, then select **Write to Radio**. Keep the cable connected until
   the page says the update is done.
6. On the **Codeplug** page, select **Open File** to bring in your channels from the Ailunce software's JSON export, or
   from a CHIRP, qdmr or CSV file. Check the channels, then select **Write to Radio**.

**Updating RadioVibe**

Leave the radio on, connect the cable, choose the port and select **Write to Radio**. No key combination is needed, and
your settings and channels are kept.

**Going back to stock**

Flash the Ailunce firmware through the same update mode (**PTT** + **PF1** at power-on). RadioVibe never writes the
bootloader or the memory that holds your stock codeplug and calibration. If something goes wrong, see the manual's
[help chapter](docs/radiovibe/manual/09-help.md).

## First steps on the radio

The **[RadioVibe Manual](https://thedisturbed50.github.io/RadioVibe/manual/)** covers every key, menu and setting. It is also
[in this repository](docs/radiovibe/manual/README.md), and [all on one page](https://thedisturbed50.github.io/RadioVibe/manual/all.html) to print or save as a PDF.

| Key | What it does |
|---|---|
| **Menu** | Opens the menu from Home. In a list, opens or chooses the highlighted item |
| **Exit** | Goes back one level. Hold to return Home |
| **\*** | Opens the quick menu: power, squelch, tone, dual watch, Bluetooth, GPS and more. Hold to lock the keys |
| **#** | Shows more options for the highlighted item |
| **0–9** | On Home, finds a channel. On the VFO, types a frequency |
| **PF1** | Monitor: opens the squelch while held. The menus call this key SK1 |

Good places to start are **Settings > Display** for the theme and **Tools > APRS** for your beacon. The side keys, the
knob and several Home keys can be changed in **Settings > Keys** or on the Codeplug page.

## RadioVibe Web

[RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/) runs in your browser. Your files never leave your computer.

| Page | What it is for |
|---|---|
| [Firmware](https://thedisturbed50.github.io/RadioVibe/) | Installs the latest release, or an image of your own |
| [Codeplug](https://thedisturbed50.github.io/RadioVibe/codeplug/) | Edits channels, zones, keys, themes, APRS and every menu setting |
| [Satellites](https://thedisturbed50.github.io/RadioVibe/tools/satellite/) | Loads satellite orbits. Download AMSAT's daily TLE bulletin first and open it with **Browse for TLE file**, because the AMSAT button doesn't work on the hosted page |
| [Debug](https://thedisturbed50.github.io/RadioVibe/debug/) | Takes screenshots, makes problem reports and shows a receiver monitor and the battery log |
| [Manual](https://thedisturbed50.github.io/RadioVibe/manual/) | Explains how to install and use RadioVibe, with pictures of the screens |

Earlier releases are in [releases/ha2](releases/ha2/). To install one, download the `.bin` file and choose it under
**Use a file instead** on the Firmware page.

## Contributing

Bug reports, test results and pull requests are welcome.

- **Report a problem.** [Open an issue](https://github.com/TheDisturbed50/RadioVibe/issues/new/choose) with the
  alpha number from **Settings > Advanced > About**. Attach a report from the Debug page if you can (**Read report**,
  then **Save all**).
- **Share test results.** Transmit power measurements and on-air reports from other HA2 radios are especially useful.
- **Contribute code.** Fork the repository, create a branch from `main`, run `make -C tests/host run`, then open a pull
  request that says what changed and how you tested the change. Read the
  [contributing guide](docs/dev/contributing.md) and the [clean-room rules](docs/CLEANROOM.md) first, because code
  from other radio firmware or GPL projects cannot be accepted.

*Not a coder? You can also support the developer with a coffee.*

<a href="https://ko-fi.com/thedisturbed50"><img src="docs/radiovibe/images/buy-me-a-coffee.svg" height="48" alt="Buy me a coffee"></a>

<details>
<summary><b>Building from source</b></summary>

Needs `arm-none-eabi-gcc`, GNU Make and Python 3. Clone with the submodules
(`git clone --recurse-submodules https://github.com/TheDisturbed50/RadioVibe.git`).

```sh
make BOARD=ha2 -j2                    # build/ha2/rfoundry_ha2.bin
make BOARD=ha2 HA2_WIDE_TX=0 -j2      # transmit on the 2 m, 1.25 m and 70 cm amateur bands only
make BOARD=ha2 stack-check            # task stack headroom
make -C tests/host run                # host tests and UI flow tests
python3 tools/radiovibe_web.py --out build/radiovibe-web    # RadioVibe Web
```

Board code is in `boards/ha2/`, the AT32F403A platform in `platform/at32f403a/` and the web tools in `site/radiovibe/`.
How a release is made: [docs/radiovibe/releasing.md](docs/radiovibe/releasing.md).

</details>

## Credits and license

RadioVibe is a port of [RadioFoundry](https://github.com/RadioFoundry/RadioFoundry) to the HA2 (AT32F403A processor,
BK4819 RF chip), and keeps RadioFoundry's full history so its fixes can be brought over. The [docs](docs/) folder is mostly
RadioFoundry's own, so parts of it describe other radios and digital modes. RadioFoundry's README is
[here](docs/RADIOFOUNDRY-README.md).

Released under the [MIT License](LICENSE); see [NOTICE.md](NOTICE.md). RadioVibe is not affiliated with Ailunce, Retevis
or the RadioFoundry project.
