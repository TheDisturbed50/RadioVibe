<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# RadioVibe Manual

How to install and use RadioVibe on the Ailunce / Retevis HA2. Read it here or on
[RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/manual/). It describes the latest release; what changed in
each release is in the [changelog](../../../CHANGELOG.md).

![The home screen on an FM channel](images/home.png) ![The home screen while receiving](images/receive.png) ![The home screen while transmitting](images/transmit.png)

| Chapter | What it covers |
|---|---|
| [1. Install and update](01-install.md) | Installing from the stock firmware, updating, and bringing in your channels |
| [2. Keys and screens](02-keys-and-screens.md) | The home screen, every key, the menus and the quick menu |
| [3. Channels, zones and the VFO](03-channels.md) | Picking, typing and editing channels on the radio and on the Codeplug page |
| [4. Scan, dual watch and tones](04-scan-and-tones.md) | Scanning, watching two channels, CTCSS and DCS, DTMF |
| [5. APRS and GPS](05-aprs.md) | Beacons, stations heard, messages, phone apps and the GPS pages |
| [6. Bluetooth](06-bluetooth.md) | Headsets, PTT buttons and phones |
| [7. Tools](07-tools.md) | Spectrum, FM Radio, activity log, fox hunt, satellites and the battery |
| [8. Settings](08-settings.md) | Every setting, its choices and its default |
| [9. Help and going back to stock](09-help.md) | Common problems, reports, and returning to the Ailunce firmware |

## Before you transmit

> **You are responsible for where you transmit.** RadioVibe transmits on 136–174 MHz and 400–480 MHz, the same wide
> range as the stock firmware. Transmit only where your license allows. Receiving needs no such care.
>
> It also transmits on **222–225 MHz, the 1.25 m amateur band, for radios modified for it**. A stock HA2's filters and
> antenna are for 2 m and 70 cm: transmitting there unmodified can damage the radio and cause interference. Read
> [The 1.25 m band](03-channels.md#the-125-m-band) before you do.

RadioVibe is a hobby project tested mostly on one radio. Keep a copy of your stock firmware and codeplug. Features marked
**not yet checked on the air** have passed their software tests only. The [on-air checklist](../on-air-checks.md) lists
them, and test reports are welcome.

## Conventions

- **Menu**, **Exit**, **\*** and **#** are the keys on the front of the radio. The hint row at the bottom of the screen
  calls Exit **Back**.
- **Tools > APRS** means: press Menu, choose Tools, then choose APRS.
- *Hold* means until the radio reacts, a little over half a second. *Press* means a short press.
