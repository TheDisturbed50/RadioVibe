<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# 1. Install and update

You need the HA2, its Programming Cable, and Chrome or Edge on a computer. Other browsers can't reach the cable.

Installing never changes the radio's bootloader, its factory calibration or the stock codeplug, so the radio can
always go [back to the stock firmware](09-help.md#going-back-to-the-stock-firmware).

## Installing from the stock firmware

1. Save your codeplug with the Ailunce software, and export the codeplug as JSON. Keep a copy of the stock firmware file.
2. Charge the radio.
3. Open the [Firmware page](https://thedisturbed50.github.io/RadioVibe/). The latest release is already selected.
4. Turn the radio off and connect the Programming Cable to the radio and the computer.
5. Hold **PTT** and the **PF1** side key, and turn the radio on. The LED turns yellow and the screen stays dark. This is
   update mode.
6. Select the **Update mode** tab, then **Choose port**, and pick the cable.
7. Select **Write to Radio**. Keep the cable connected until the page says the update is done. The radio then starts
   RadioVibe.

## Bringing in your channels

A new installation has no channels of yours, because RadioVibe keeps its own codeplug apart from the stock one.

1. Open the [Codeplug page](https://thedisturbed50.github.io/RadioVibe/codeplug/) and select **Open File**. The page
   reads the Ailunce software's JSON export, and CHIRP, qdmr and CSV files.
2. Look at the **Problems** tab, and check the channels' frequencies, tones and power.
3. Turn the radio on, connect the cable, and select **Write to Radio**.
4. Select **Save** to keep a copy of the codeplug on your computer.

An import never sets a channel to Ultra High power. You choose that per channel
([transmit power](03-channels.md#transmit-power)).

## Updating RadioVibe

1. Save your codeplug first: on the Codeplug page, select **Read from Radio**, then **Save**.
2. Turn the radio on and connect the cable. No key combination is needed.
3. On the Firmware page, leave **Running RadioVibe** selected, choose the port and select **Write to Radio**.

Your channels and settings are kept. If the update stops part way and the screen stays frozen, leave the radio on and
select **Write to Radio** again. If the radio was turned off in the meantime, use update mode as for a first installation.

**Settings > Advanced > About** shows which release the radio runs. To install an older one, download its `.bin` file
from [releases/ha2](https://github.com/TheDisturbed50/RadioVibe/tree/main/releases/ha2) and choose the file under **Use a
file instead**.

## Setting up a new radio

| Setting | Where |
|---|---|
| Your callsign | **Settings > My radio > Radio name**. APRS uses the first word as its callsign |
| Time zone | **Settings > Location > Time zone**. The clock sets itself by GPS |
| Theme | **Settings > Display > Theme** |
| Battery saver | **Settings > Power saving > Battery saver** ([how the levels differ](07-tools.md#battery)) |

---

[Contents](README.md) · Next: [2. Keys and screens](02-keys-and-screens.md)
