<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# On-air checks

Features that pass the host tests but have not been checked on an HA2 yet. Work down the list, mark each row pass or
fail, and note what you saw for a failure. A second radio or a receiver helps. Transmit only on frequencies your
license allows, into an antenna or a dummy load.

## New since bringup 100

| # | Check | Steps | Pass when | Result |
|---|---|---|---|---|
| 1 | Waterfall | Tools > Spectrum, press 8, key a second radio inside the span | A bright trace appears at that frequency and moves down; 8 returns to bars | |
| 2 | Activity log, receive | Key a second radio for about 5 s, twice, 10 s apart; open Tools > Activity log | Two RX entries with the right frequency and length | |
| 3 | Activity log, transmit | Press PTT for a few seconds | One TX entry | |
| 4 | Activity log, tune | Press Menu on an entry | Home shows the VFO on that frequency | |
| 5 | Fox hunt reading | Tools > Fox hunt; have a second radio transmit from across a room, then farther away | The figure and graph fall as the distance grows | |
| 6 | Fox hunt attenuator | With a strong steady signal, press 3 twice, then 1 twice | The dBm figure stays about the same (within 10 dB) at each step; with a weak signal, 40 dB loses the audio | |
| 7 | Attenuator restore | Set 40 dB, press Back, listen to a weak station | Reception is the same as before opening Fox hunt | |
| 8 | Digipeater, fill-in | Tune to the APRS frequency and set Fill-in; send a WIDE1-1 beacon from a second station on the APRS frequency | The HA2 sends the packet once, with its callsign in the path | |
| 9 | Digipeater, off | Set Off and repeat | Nothing is sent | |

If check 6 fails, note the three readings. The attenuation figures in `boards/ha2/radio_ha2.c` (`atten_db`) are
estimates and can be corrected from them.

## Waiting from earlier bringups

| # | Check | Steps | Pass when | Result |
|---|---|---|---|---|
| 10 | Tone monitor (93) | Receive signals with a CTCSS tone, then a DCS code, with the tone monitor on | The hint row shows the right tone or code | |
| 11 | Spectrum analyzer (95) | Key a second radio inside the span, press 5, then Menu | The marker finds the signal and the VFO tunes to it | |
| 12 | APRS messaging (96) | Send a message each way with a second APRS station | Both arrive and are acknowledged | |
| 13 | Charge-full backstop and battery log (97) | Charge from low to full with the log on | Charging ends and the log shows the charge curve | |
| 14 | Quick menu tiles (98) | Press \*, then 5, 6 and 9 | Bluetooth, GPS and Battery saver respond | |
| 15 | FM Radio (99, 100) | Tools > FM Radio, press 8, then key PTT and receive a call on the channel | Stations are saved; the call takes the speaker | |
