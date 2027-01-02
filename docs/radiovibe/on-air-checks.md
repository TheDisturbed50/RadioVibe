<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# On-air checks

Features that pass the host tests but have not been checked on the radio yet. Work down the list, mark each row pass or
fail, and note what you saw for a failure. A second radio or a receiver helps. Transmit only on frequencies your
license allows, into an antenna or a dummy load.

## New in alpha 101

| # | Check | Steps | Pass when | Result |
|---|---|---|---|---|
| 1 | Waterfall | Tools > Spectrum, press 8, key a second radio inside the span | A bright trace appears at that frequency and moves down; 8 returns to bars | |
| 2 | Activity log, receive | Key a second radio for about 5 s, twice, 10 s apart; open Tools > Activity log | Two RX entries with the right frequency and length | |
| 3 | Activity log, transmit | Press PTT for a few seconds | One TX entry | |
| 4 | Activity log, tune | Press Menu on an entry | Home shows the VFO on that frequency | |
| 5 | Fox hunt reading | Tools > Fox hunt; have a second radio transmit from across a room, then farther away | The figure and graph fall as the distance grows | |
| 6 | Fox hunt attenuator | With a strong steady signal, press 3 twice, then 1 twice | The dBm figure stays about the same (within 10 dB) at each step; with a weak signal, 40 dB loses the audio | |
| 7 | Attenuator restore | Set 40 dB, press Back, listen to a weak station | Reception is the same as before opening Fox hunt | |
| 8 | Digipeater, fill-in | Tune to the APRS frequency and set Fill-in; send a WIDE1-1 beacon from a second station on the APRS frequency | The radio sends the packet once, with its callsign in the path | |
| 9 | Digipeater, off | Set Off and repeat | Nothing is sent | |

If check 6 fails, note the three readings. The attenuation figures in `boards/ha2/radio_ha2.c` (`atten_db`) are
estimates and can be corrected from them.

## New in alpha 102

| # | Check | Steps | Pass when | Result |
|---|---|---|---|---|
| 1 | Module version | Settings > Connections > Bluetooth | Module version shows the module's version | |
| 2 | Module update | Open Module update, run the update from the Retevis app | The update finishes; after Back the module restarts and shows the new version | |
| 3 | After Module update | Use a headset, a PTT button and the phone's KISS link | All work as before | |
| 4 | Deep sleep, click | Battery saver Low, Deep sleep On, idle on a quiet FM channel | No click at each sleep | |
| 5 | Deep sleep, wake | With Deep sleep on, key a second radio | The call opens as quickly as with Deep sleep off | |
| 6 | Deep sleep, drain | A battery log run with Deep sleep off, then on | Lower %/h with it on | |
| 7 | WX ALERT (in alpha 103; 102 did not have it) | VFO on a NOAA channel during the weekly test, or a second radio sending a 1050 Hz tone for 2 s | The red WX ALERT banner shows once, the screen lights, then times out | |
| 8 | WX ALERT, no false alarm (103) | Listen to voice and APRS on the VFO for a while | No banner | |

## New in alpha 104

| # | Check | Steps | Pass when | Result |
|---|---|---|---|---|
| 1 | Theme and font kept | Pick a new theme and a font, wait 10 s, turn the radio off and on | Both are still set | |
| 2 | Night Drive at night | Use Night Drive in a dark room | The dimmer text and the meter can be read | |
| 3 | LCD font | With Hi-Fi Stack, check the small tone and power line, then dual watch | Text can be read | |

## New in alpha 108

| # | Check | Steps | Pass when | Result |
|---|---|---|---|---|
| 1 | (Default) marks | Open a few Settings pages, change a setting away from its default and back | The factory setting shows (Default) or (Def.) after it, and the mark goes and comes back | |
| 2 | Side keys | Settings > Keys | SK1, SK2 and TK name their own function with (Default), and still do that function | |
| 3 | Settings kept | Compare your changed settings before and after the update | Nothing changed by itself | |

## New in alpha 109

| # | Check | Steps | Pass when | Result |
|---|---|---|---|---|
| 1 | Receive audio | Debug page, Connect, Listen; receive a call | The call plays on the computer, a fraction of a second behind the speaker | |
| 2 | Follow the squelch | Clear it between calls, then select it again | Hiss between calls only while it is cleared | |
| 3 | With APRS | Listen on the APRS frequency with APRS receive on | Packets still decode; the packets' sound plays | |
| 4 | Save WAV | Save after a call | The file plays the call | |
| 5 | Boot pictures | Codeplug page, Themes tab, pick Night Drive's, then Hi-Fi Stack's; write; restart | The picture shows at power-on | |

## New in alpha 106

| # | Check | Steps | Pass when | Result |
|---|---|---|---|---|
| 1 | Large text, single | Settings > Display > Large text on; a channel with a tone, the VFO, then PTT on a repeater channel | Name (or VFO A), frequency and "FM" with the tone; the transmit frequency in red while keyed | |
| 2 | Large text, dual watch | Start dual watch with Large text on; receive on one side | Each side shows its name, then the frequency with the tone; the receiving side turns green | |
| 3 | 1.25 m receive | VFO on a 222–225 MHz frequency in use nearby | The radio tunes there; note how well it hears compared with a 1.25 m radio | |
| 4 | 1.25 m transmit (modified radios only) | Into a dummy load with a power meter, L first | Power out as expected, low reflected power | |

## New in alpha 105: processor sleep

The processor now sleeps between tasks. It should change nothing you can see or hear, only the battery drain.

| # | Check | Steps | Pass when | Result |
|---|---|---|---|---|
| 1 | Battery | A battery log run with the same settings as an alpha 104 run (GPS, Bluetooth, battery saver) | Lower %/h in the same range | |
| 2 | Clock | Note the status bar clock against a phone, then again after a few hours | Still within a few seconds | |
| 3 | Timers | Backlight dim and off, auto lock, TX timeout | They take as long as before | |
| 4 | Audio | Key beeps, a received call, FM Radio, a Bluetooth headset | No crackle, stutter or gaps | |
| 5 | Keys and knob | Fast key presses and knob turns, scanning a zone | Nothing missed, scan as fast as before | |
| 6 | APRS and debug link | Receive APRS packets; take a report and a screenshot on the Debug page | Packets decode; the report shows `watchdog.sleep_ms` | |

## New in alpha 103

Save the codeplug to a file before installing this build: the way settings are saved has changed.

| # | Check | Steps | Pass when | Result |
|---|---|---|---|---|
| 1 | Settings kept | Install over alpha 102, compare a few settings, change three, wait 10 s, turn the radio off and on | The old settings are still there, and the three changes are kept | |
| 2 | Monitor | Turn monitor on for an FM channel, then change channel | The squelch closes on the new channel | |
| 3 | Dual watch, save | In dual watch, change the power of the selected channel and save while the other channel is receiving | Only the selected channel's power changes | |
| 4 | Dual watch, power | Set a temporary low power on both channels, then save only one | The other channel still transmits at its temporary power | |
| 5 | Dual watch, zone | In dual watch, pick another zone for the selected channel | The selected channel moves to that zone; the other channel stays | |
| 6 | Tone tile | Open the quick menu on a channel with different receive and transmit tones | The tile shows both tones; a tone picked in the editor applies when it closes | |
| 7 | Screen | Use the menus, a theme change and a scan for a few minutes | No leftover or missing rows on the screen | |
| 8 | GPS icon | Switch GPS off, then on | The map pin leaves the status bar while off and comes back | Pass (alpha 103) |

## Waiting from earlier alphas

| # | Check | Steps | Pass when | Result |
|---|---|---|---|---|
| 10 | Tone monitor (93) | Receive signals with a CTCSS tone, then a DCS code, with the tone monitor on | The hint row shows the right tone or code | |
| 11 | Spectrum analyzer (95) | Key a second radio inside the span, press 5, then Menu | The marker finds the signal and the VFO tunes to it | |
| 12 | APRS messaging (96) | Send a message each way with a second APRS station | Both arrive and are acknowledged | |
| 13 | Charge-full backstop and battery log (97) | Charge from low to full with the log on | Charging ends and the log shows the charge curve | |
| 14 | Quick menu tiles (98) | Press \*, then 5, 6 and 9 | Bluetooth, GPS and Battery saver respond | |
| 15 | FM Radio (99, 100) | Tools > FM Radio, press 8, then key PTT and receive a call on the channel | Stations are saved; the call takes the speaker | |
