<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# 9. Help and going back to stock

## Common problems

| Problem | What to try |
|---|---|
| The browser doesn't list the cable | Use Chrome or Edge. Close the Ailunce software and other programs that use the cable, then connect the cable again |
| The Firmware page can't reach the radio | While RadioVibe is running, use **Running RadioVibe**. From the stock firmware, or if the radio doesn't start, use **Update mode** |
| The screen is dark with a yellow LED | The radio is in update mode. Turn the radio off and on to leave |
| An update stopped part way | Leave the radio on and select **Write to Radio** again. If the radio was turned off, use update mode |
| PTT doesn't transmit | Check the frequency is in 136–174, 222–225 or 400–480 MHz, the channel's **RX only** is off, and **PTT when locked** is on |
| I can't hear a station | Hold **PF1**. If you hear the station now, lower the squelch, or remove the channel's receive tone |
| A repeater doesn't answer | Check the offset and the transmit tone |
| The start of calls is missing | Lower the **Battery saver** level, or turn it off |
| The clock is wrong | Set the time zone, then wait for a GPS position |
| No APRS stations are heard | Tune to your region's APRS frequency, with no receive tone on the channel |
| Beacons are not sent | Set your callsign as the first word of **Radio name**, and wait for a GPS position |
| Connections is missing in Settings | Wait a few seconds after power-on for the Bluetooth module |
| A phone app gets no APRS packets | Check all three switches in [Phone and computer apps](05-aprs.md#phone-and-computer-apps) |
| The keys do nothing | Hold **\*** to unlock them |
| A temporary change won't stay | Hold **Menu** in the quick menu to save the change to the channel |

If a setting causes trouble and you can't find which one, **Settings > Advanced > Factory reset** sets them all back. Your
channels are kept.

## Reporting a problem

1. Connect the radio and open the [Debug page](https://thedisturbed50.github.io/RadioVibe/debug/).
2. Select **Read report**, then **Save all**. **Take screenshot** copies the radio's screen.
3. [Open an issue](https://github.com/TheDisturbed50/RadioVibe/issues/new/choose) and attach the files. Say what you did,
   what you expected and what happened.

The report has the version, settings and crash log. Keep **Hide my location, callsign, Bluetooth devices** selected before
you share files in public, and look through a screenshot for the same details.

## Listening on a computer

The Debug page's **Receive audio** plays what the radio receives, over the Programming Cable, in Chrome or Edge:

1. Connect the radio on the [Debug page](https://thedisturbed50.github.io/RadioVibe/debug/) and select **Listen**.
2. With **Follow the squelch** selected you hear calls only; clear it to hear the channel's hiss between them too.
   **Volume** sets the computer's level, not the radio's.
3. **Save WAV** keeps everything heard since **Listen**, as a sound file.

The audio is the same the radio decodes APRS from, a fraction of a second behind the speaker, at 9600 samples a second
(telephone quality and a little better). The radio's own speaker works as usual. The stream stops by itself a few
seconds after the page closes or the cable comes out.

## Going back to the stock firmware

1. Turn the radio off and connect the Programming Cable.
2. Hold **PTT** and **PF1**, and turn the radio on. The LED turns yellow and the screen stays dark.
3. Write the Ailunce firmware file with Ailunce's own update program.

The stock codeplug and the calibration are where you left them, because RadioVibe never writes to that memory. To return to
RadioVibe later, [install it again](01-install.md#installing-from-the-stock-firmware).

## What RadioVibe doesn't do

- DMR, P25, NXDN and other digital voice modes. The HA2's hardware is analog only.
- VOX.
- Menu languages other than English.

What may come next is in the [changelog's Planned list](../../../CHANGELOG.md#planned).

---

Previous: [8. Settings](08-settings.md) · [Contents](README.md)
