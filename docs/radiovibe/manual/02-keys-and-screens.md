<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# 2. Keys and screens

## The home screen

![The home screen](images/home.png) ![The home screen with a temporary change](images/temporary.png)

From top to bottom, the home screen shows:

| Row | What it shows |
|---|---|
| Status bar | IDLE, RX or TX; the mode; the time; icons for the key lock, messages, Bluetooth and GPS; the battery |
| Zone | The zone's name, and the channel's place in the zone |
| Channel | The channel's number and name |
| Frequency | The receive frequency, and the repeater offset if there is one. While you transmit, the transmit frequency |
| Details | The tone, bandwidth, power (L, M, H or UH) and squelch. A yellow value with a dot is a [temporary change](#the-quick-menu) |
| Activity | The signal strength while receiving (an S-meter reading such as S9+9, with dBm under it; dual watch shows dBm only), and the time left while transmitting |
| Hint row | What the keys do here. With the tone monitor on, also the tone that is being received |

### Large text

![Large text on a channel](images/large-text.png) ![Large text in dual watch](images/large-text-dual.png)

**Settings > Display > Large text** shows less on Home, in larger letters: the channel name, the frequency, and the mode
with the tone. The frequency is green while you receive, and while you transmit, the transmit frequency is shown in red. In
dual watch, each channel has its name with the frequency and tone under it.

This view doesn't show the power level, the squelch or temporary changes. Press **\*** to check them in the quick menu
before you transmit.

## Keys

| Key | Press | Hold |
|---|---|---|
| **PTT** | Transmit while held | |
| **PF1** (SK1 in the menus) | Opens the squelch while held, to hear weak signals | |
| **SK2**, the second side key | Previous zone | Dual watch on or off |
| **TK** | Next power level | |
| **Up / Down** | Next or previous channel | Keeps stepping |
| **Channel knob** | Channel | |
| **Menu** | Opens the menu, or chooses the highlighted item | Saves, in editors, the quick menu and on Home |
| **Exit** | Back one level | Home, from anywhere |
| **\*** | The [quick menu](#the-quick-menu) | Locks or unlocks the keys |
| **#** | More options for the highlighted item | |
| **0–9** | On Home, [finds a channel](03-channels.md#finding-a-channel). In a menu, opens the item with that number | |

The side keys, the knob and most Home keys can do other jobs. Choose them in **Settings > Keys**, or in the **Keys** tab
of the Codeplug page.

### Functions you can give a key

| Function | What it does |
|---|---|
| Monitor, Monitor toggle | Opens the squelch while held, or until you press again |
| Power level | Steps through the power levels |
| Next zone, Prev zone, Home zone | Changes the zone |
| Scan, Scan skip | Starts or stops a scan, or skips the channel that the scan stopped on |
| Talkaround/Rev | Transmits on the repeater's output, or swaps the two frequencies |
| VFO/Channel, Copy to VFO | Switches between the channels and the VFO, or copies the channel to the VFO |
| Dual watch, A/B | Turns dual watch on or off, or changes the side you talk on |
| Tone burst | Sends a tone while held, for repeaters that need one |
| Key lock | Locks the keys |
| Send APRS beacon | Sends your position now |
| Spectrum | Opens the spectrum analyzer |
| Nothing | Turns the key off |
| The choice marked **(Default)** | Returns the key to its normal job. Keys without a named function show **Default** |

Monitor and Tone burst need the key held down, so only a press can have them, not a hold.

## The menus

![The main menu](images/menu.png) ![Tools](images/tools.png) ![Settings](images/settings.png)

Press **Menu** on Home. Move with **Up**, **Down** or the knob, and choose with **Menu**, or press the number in front of
the item. Numbers can follow each other quickly: **Menu**, **5**, **4** opens Tools > APRS.

| Menu | What is inside |
|---|---|
| 1 Contacts | DTMF contacts |
| 2 Messages | [APRS messages](05-aprs.md#messages) |
| 3 Zones | The VFO and your zones |
| 4 Channels | Every channel, and a new one from the current channel |
| 5 Tools | 1 Scan, 2 Position, 3 Diagnostics, 4 APRS, 5 Satellite, 6 Spectrum, 7 FM Radio, 8 Activity log, 9 Fox hunt |
| 6 Settings | [Every setting](08-settings.md) |

**Settings > Connections** appears once the radio has found its Bluetooth module, a few seconds after power-on.

## The quick menu

![The quick menu](images/quick.png)

Press **\*** on Home. Each tile has the number of its key.

| Key | Tile | What a press does |
|---|---|---|
| 1 | Power | Steps through L, M, H and UH |
| 2 | SQL | Changes the squelch with Up and Down |
| 3 | Tone | [Changes the CTCSS or DCS tone](04-scan-and-tones.md#tones) |
| 4 | To VFO | Copies the channel to the VFO |
| 5 | BT | Bluetooth on or off |
| 6 | GPS | GPS on or off |
| 7 | Dual | Dual watch on or off |
| 8 | Width | 12.5 or 25 kHz |
| 9 | Saver | Battery saver level |
| 0 | | Opens Settings |

> **Watch the power tile.** From High, the next press is Ultra High. Check the value before you transmit.

Changes made here to power, squelch, tone and bandwidth are temporary. They show in yellow with a dot on Home, and apply
until you change the channel or press **Exit** on Home.

- To keep the changes in the channel, hold **Menu** on Home or in the quick menu.
- In the VFO, the changes are kept by themselves.

To put other functions on the tiles, open the **Keys** tab of the Codeplug page and find **Quick menu**. The choices also
include the transmit frequency, Monitor, Brightness, Talkaround/Rev, Spectrum and Send APRS beacon.

## Key lock

![Locked keys](images/locked.png)

Hold **\*** on Home to lock the keys, and hold **\*** again to unlock them. PTT and Monitor keep working while the keys
are locked. **Settings > Key lock** can lock the keys after a time, or stop PTT from working while locked.

## Typing text

Press a number key several times to step through its letters. **#** switches between capitals, numbers and small letters.
**Exit** deletes the last character, and **Menu** keeps the text. A channel name holds 16 characters.

## Themes

**Settings > Display > Theme** has Vapor Chrome, Desktop 95, Desktop XP, Obsidian, Night Drive, Hi-Fi Stack, Pixel Pager,
Dark, Light and High contrast. **Custom** is a theme of your own, made in the **Themes** tab of the Codeplug page. The boot
picture is set there too. Night Drive uses dim red only, to keep your eyes adjusted to the dark.

---

Previous: [1. Install and update](01-install.md) · [Contents](README.md) · Next: [3. Channels, zones and the VFO](03-channels.md)
