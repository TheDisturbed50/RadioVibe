<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# 3. Channels, zones and the VFO

The radio holds up to 1,024 channels, grouped in up to 68 zones of 80 channels each. A channel can be in several zones.
The Codeplug page is the quickest way to enter many channels, and everything can also be done on the radio.

## Choosing a channel

**Up**, **Down** and the knob step through the zone's channels. To change the zone, press **SK2** for the previous one,
or open **Zones** and choose one.

![The zone list](images/zones.png) ![A zone's channels](images/zone.png)

In the zone list, **#** shows the channels in the highlighted zone. There, **Menu** goes to a channel, **#** edits the
channel, and **Add channel** puts another channel in the zone.

## Finding a channel

![Find, with a frequency typed](images/find.png)

Type on Home:

- **A number** finds the channel at that place in the zone.
- **A frequency**, such as 146520, offers to tune the VFO to 146.520 MHz.
- **Letters** find channel names and settings. Press each letter's key once: 8 2 5 finds
  "Valley".

**Menu** opens the highlighted result.

## The VFO

![The VFO](images/vfo.png)

The VFO tunes to any frequency without a channel. Open **Zones** and choose **VFO**, the first row.

- **Type a frequency.** 1 4 6 5 2 followed by **Menu** tunes to 146.520 MHz. Below 100 MHz, start with 0. An unfinished
  entry is dropped after 10 seconds.
- **Step** with Up, Down or the knob. The step is set in **Settings > Talk & listen > VFO step**.
- **Use a repeater.** Go to a channel with the right offset and tone and choose **To VFO** in the quick menu. You can also
  put a **TX freq** tile on the quick menu ([how](02-keys-and-screens.md#the-quick-menu)).

To keep what you tuned to as a channel, choose **Channels > New from current**.

| Band | What you can do |
|---|---|
| 88–108 MHz | Receive broadcast FM. [FM Radio](07-tools.md#fm-radio) is the better page for this |
| 108–136 MHz | Receive aircraft (AM) |
| 136–174 MHz | Receive and transmit FM |
| 222–225 MHz | Receive and transmit FM, **for modified radios only** ([below](#the-125-m-band)) |
| 400–480 MHz | Receive and transmit FM |
| 480–520 MHz | Receive FM |

## The 1.25 m band

RadioVibe receives and transmits on 222–225 MHz, the 1.25 m amateur band, for operators who have modified their HA2
for it. The factory calibration already has power points there, so the power levels work as on 2 m and 70 cm.

> **A stock HA2 is not made for this band.** Its filters, amplifier and antenna are for 2 m and 70 cm. Transmitting on
> 222–225 MHz without the modification can give little power out, reflect power back into the amplifier and damage it,
> and send out harmonics above what the rules allow. **You alone are responsible** for the modification, for checking
> what the radio then transmits, and for transmitting only where your license allows: the band is for amateurs only in
> the Americas, and not in every country there. RadioVibe checks neither. Modifying the radio can void its warranty.

RadioVibe on 1.25 m is not yet checked on the air.

Before keying up on 1.25 m, check the power and the reflected power into a dummy load, start on **L**, and use an antenna
made for the band. [The 1.25 m band](../1.25m-band.md) has the details.

## Editing a channel on the radio

![The channel editor](images/channel.png)

Open **Channels** and choose a channel, or press **#** on a channel in a zone. Change a row with **Menu**. Hold **Menu** to
save.

| Row | What it sets |
|---|---|
| Name, Number | Up to 16 characters, and the channel's number |
| RX, TX | The two frequencies. The TX row shows the offset |
| Power | **Radio's** follows the radio's default power. Otherwise Low, Medium, High or Ultra High |
| RX only | **Yes** blocks transmitting on this channel |
| Bandwidth | 12.5 or 25 kHz |
| RX CTCSS/DCS, TX CTCSS/DCS | The tone needed to open the squelch, and the tone that is sent |
| Tone burst | A tone sent at the start of a transmission |
| TX time-out | A time limit for this channel, or the radio's own |
| Scan | Whether a zone scan includes the channel |
| Battery saver | Whether the radio may sleep between checks on this channel |
| Squelch | The radio's default, shown as its level (**5 (Default)**), or 1–9 |
| Zones | The zones that hold the channel |

The last rows tune to the channel, or save your changes as a new channel.

## Transmit power

| Level | On the screen | Use |
|---|---|---|
| Low, Medium, High | L, M, H | Set from your radio's own factory calibration |
| Ultra High | UH | Above High, for channels where you choose it. Uses more battery and makes more heat |

**Settings > Talk & listen > Default power** applies to every channel whose power is **Radio's**. The default can be
Low, Medium or High, never Ultra High.

## The Codeplug page

The [Codeplug page](https://thedisturbed50.github.io/RadioVibe/codeplug/) edits everything the radio stores. Files stay on
your computer.

1. Turn the radio on, connect the cable and select **Read from Radio**.
2. Make your changes.
3. Select **Write to Radio**. Only what changed is written, and the radio does not need to restart.

| Tab | What it holds |
|---|---|
| Radio | Every menu setting, and the FM Radio presets |
| Themes | Your own theme, and the boot picture |
| Keys | The side keys, Home keys and quick menu tiles |
| Channels | Frequencies, tones, power and squelch. **Bulk Edit** changes many channels at once |
| Zones | Which channels are in which zone, and their order |
| DTMF Contacts | Names and DTMF codes |
| APRS | Beacon settings, contacts, quick replies and the mute list |
| Problems | Mistakes and things to check before you write. **Show** opens the place to fix |

Save a file with **Save** before you make large changes. **Open File** brings a saved file back.

---

Previous: [2. Keys and screens](02-keys-and-screens.md) · [Contents](README.md) · Next: [4. Scan, dual watch and tones](04-scan-and-tones.md)
