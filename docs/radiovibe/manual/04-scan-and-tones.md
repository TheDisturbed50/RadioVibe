<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# 4. Scan, dual watch and tones

## Scan

![A zone scan](images/scan.png)

**Tools > Scan** scans the zone. In the VFO, the same item scans the band.

- The scan stops on a signal, and moves on 2 seconds after the signal ends.
- **#** offers **Skip channel for now** and **Stay here**.
- **PTT** stops the scan and talks on the channel the radio is on.
- **Exit** stops the scan.

To leave a channel out of every scan, set its **Scan** row to off in the channel editor. To start a scan with one key,
give a key the **Scan** function in **Settings > Keys**.

## Dual watch

![Dual watch](images/dual.png) ![Dual watch options](images/dual-actions.png)

Dual watch listens to two channels in turn. Hold **SK2**, or press **\*** then **7**. Side A is the channel you were on,
and side B is the next one.

- The side marked **PTT** is the one you talk on.
- **#** opens the options: talk on the other side, change A, change B, or stop.
- Press **Exit** twice to stop.

Two settings in **Settings > Talk & listen** matter here:

| Setting | What it does |
|---|---|
| Dual watch talk back | When on, PTT answers on the side that received last |
| Dual watch delay | How long the radio stays on a side after a signal ends |

The radio has one receiver, so a call on one side is not heard while the other side is receiving.

## Tones

A CTCSS or DCS tone keeps the squelch closed to signals without the tone, and opens repeaters that need one.

![Changing the tone](images/tone.png)

To change the tone quickly, press **\*** then **3**:

1. **Up** and **Down** choose the tone.
2. **#** switches between the transmit tone and the receive tone.
3. **Menu** keeps the choice, and **Exit** leaves without changing the tone.

The change is temporary until you save it with a long press of **Menu** in the quick menu.

### Finding a station's tone

With **Settings > Talk & listen > Tone monitor** on, the bottom row of Home shows the tone that is being received, such as
`CTCSS 100.0` or `DCS 065N/134I`. The tone is shown only on channels without a receive tone. In dual watch, `A:` or `B:` says
which side the tone is from. Not yet checked on the air.

## Squelch

The squelch runs from 0 (always open) to 9 (strong signals only). **Settings > Talk & listen > Default squelch** sets the
radio's level, and a channel can have its own. To hear a signal that is too weak, hold **PF1**.

## DTMF

Hold **PTT** and press the number keys, **\*** and **#** to send DTMF tones. **Contacts** holds codes that you use often.
Enter them in the **DTMF Contacts** tab of the Codeplug page.

## Transmit time-out

**Settings > Talk & listen > TX timeout** ends a transmission that runs too long. The radio warns you with a tone 10
seconds before.

---

Previous: [3. Channels, zones and the VFO](03-channels.md) · [Contents](README.md) · Next: [5. APRS and GPS](05-aprs.md)
