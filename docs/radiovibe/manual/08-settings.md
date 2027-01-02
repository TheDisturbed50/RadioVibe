<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# 8. Settings

Every setting in the radio's **Settings** menu. The same settings are in the **Radio** tab of the Codeplug page. The radio
saves a change a few seconds after you make it.

Each row shows its current setting. When that is the factory setting, **(Default)** follows it, or **(Def.)** when the
row's name leaves less room. The Codeplug page marks the factory choice in each list the same way.

The numbers below count **Connections**, which appears once the radio has found its Bluetooth module. Until then, the
menus after Location are numbered one lower.

## 1 Sound

| Setting | Choices | Default | What it does |
|---|---|---|---|
| Key tones | On, Off | On | A beep for each key |
| Tone volume | 0–10 | 5 | How loud the radio's own tones are |
| TOT warning tone | On, Off | On | Warns 10 seconds before the transmit time-out |
| Battery tone | On, Off | On | Warns when the battery is low |
| TX denied tone | On, Off | On | Sounds when PTT can't transmit |
| Scan stop tone | On, Off | Off | Sounds when a scan stops on a signal |
| Message tone | On, Off | On | Sounds when an APRS message arrives |
| Talk permit tone | None, Single tone, Triple tone | None | A tone in the speaker when the radio is ready for you to talk |
| TPT volume | Same as tones, 0–10 | Same as tones | How loud the talk permit tone is |

The volume itself is set with the volume knob.

## 2 Display

| Setting | Choices | Default | What it does |
|---|---|---|---|
| Brightness | 10–100 % | 100 % | How bright the screen is |
| Backlight Dim/Off | Pairs from 5s/20s to 2m/8m, dim only, Never | 30s/2m | When the screen dims, and when it turns off |
| Theme | [See the list](02-keys-and-screens.md#themes) | Vapor Chrome | Colors and style |
| Font | Theme, Standard, LCD, Custom | Theme | Theme uses the theme's own font (LCD for Hi-Fi Stack). Custom uses the font the Codeplug Editor loads, see below |
| Background | Theme, Solid color, Image | Theme | Image shows the picture the Codeplug Editor loads (Themes tab) |
| Background color | Black, Navy, Purple, Maroon, Teal, Green, Gray, Light gray, White | Black | Used with Solid color. The Codeplug Editor can pick any color, shown as Custom |
| Image dim | 25%, 50%, 75% | 50% | How much the picture is darkened |
| Highlight color | Theme, or one of 7 colors | Theme | The color of the highlighted row; Theme uses the theme's own. Night Drive is always red |
| Filled status bar | On, Off | On | Fills the top bar with the theme's color |
| Scan lines | Off, Background, All | Off | Lines across the screen, as on an old monitor |
| Large text | On, Off | Off | [Home with larger letters](02-keys-and-screens.md#large-text) and fewer details |
| Hint row | On, Off | On | The key hints at the bottom of the screen |
| APRS popup | Off, 5–60 s, Until Back | 15 s | How long a packet stays on the screen in Monitor Mode |
| Clock in status bar | On, Off | On | Shows the time at the top |
| Language | English | English | English is the only language in RadioVibe |

## 3 Talk & listen

| Setting | Choices | Default | What it does |
|---|---|---|---|
| TX timeout | Off, 30 s to 10 min | 3 min | Ends a transmission that runs too long |
| Default squelch | 0–9 | 5 | The squelch of channels without their own level |
| Default power | Low, Medium, High | High | The power of channels set to Radio's |
| VFO step | Auto, 2.5–100 kHz | Auto | The step in the VFO. Auto follows the bandwidth |
| FM broadcast step | 200 kHz, 100 kHz | 200 kHz | The step in the FM broadcast band. Choose 100 kHz outside the Americas |
| Mic gain | 0–10 | 5 | How loud your voice is on the air |
| Dual watch talk back | On, Off | Off | PTT answers on the side that received last |
| Dual watch delay | 0.5–5 s | 1 s | How long the radio stays on a side after a signal |
| Tone monitor | On, Off | On | Shows the tone that is being received |

## 4 Location

| Setting | Choices | Default | What it does |
|---|---|---|---|
| GPS | On, Off | On | Turns the GPS receiver on |
| Position format | Degrees, Deg min, Deg min sec, Grid | Degrees | How coordinates are shown |
| Send position | Off, 1, 5 or 15 min | Off | Has no effect on this radio. Set up beacons in [Tools > APRS](05-aprs.md) |
| Position source | Auto, GPS, Computer, Fixed | Auto | Auto uses the GPS, or the fixed position when there is none |
| Fixed position | Latitude, longitude, altitude | Not set | For a radio that stays in one place |
| Save GPS position |  |  | Stores the current GPS position as the fixed position |
| Time zone | Hours from UTC | UTC | The clock's time zone |
| Clock | 12-hour, 24-hour | 12-hour | How the time is shown |

## 5 Connections

**Bluetooth** is described in [chapter 6](06-bluetooth.md).

## 6 Power saving

| Setting | Choices | Default | What it does |
|---|---|---|---|
| Battery saver | Off, Low, Medium, High | Off | [Sleeps between checks for a signal](07-tools.md#battery) |
| Auto power off | Off, 30 min, 1 h, 2 h | Off | Turns the radio off when it is not used |
| Low battery warning | Off, up to 30 % | 15 % | When the radio starts to warn you |
| Deep sleep | On, Off | Off | Saves more power in each sleep. Not yet checked on the air |
| Battery log |  |  | [The battery's charge over time](07-tools.md#battery) |

**Backlight Dim/Off**, **GPS**, **Bluetooth**, **Send position** and **APRS beacons** are listed here too, because they use
the most battery. **APRS beacons** is the **Automatic beacons** switch of [Tools > APRS](05-aprs.md#the-aprs-page).

## 7 Keys

| Setting | Choices | Default | What it does |
|---|---|---|---|
| Long press time | 400–1200 ms | 600 ms | How long a hold is |
| Key repeat | 60–300 ms | 120 ms | How fast a held Up or Down steps |
| Up/Down on Home | Channel, Zone | Channel | What the keys change. Talk target is for digital modes |
| Knob on Home | Channel, Zone, Squelch | Channel | What the channel knob changes |
| SK1, SK2, TK, Up, Down, Exit, Menu, *, # | [Functions](02-keys-and-screens.md#functions-you-can-give-a-key) | Each key's own (SK1 Monitor, SK2 Prev zone and Dual watch, TK Power level) | A press and a hold for each key. Menu, \* and # offer a hold only. The key's own function shows with (Default) |

## 8 Key lock

| Setting | Choices | Default | What it does |
|---|---|---|---|
| Auto lock | Off, 30 s, 1 min, 5 min | Off | Locks the keys when they are not used |
| PTT when locked | On, Off | On | Allows PTT while the keys are locked |

## 9 My radio

| Setting | What it does |
|---|---|
| Radio name | Your callsign, and a name if you like. The first word is the APRS callsign |
| About | The release and version the radio runs |

## 0 Signaling tones

Tones at the start of a transmission, at the end, and after the other station stops. **FM start tone**, **FM end tone** and **FM idle tone**
turn each one on and choose where the tone is heard. **Start steps**, **End steps** and **Idle steps** set the notes. Tones sent on the air are heard by
everyone, so leave them off on repeaters that don't want them.

## Advanced

| Item | What it does |
|---|---|
| About | The release and version the radio runs |
| Codeplug | How many channels, zones and contacts are stored |
| Diagnostics | Readings for testing |
| Factory reset | Sets every setting back to its default. Channels are kept. The radio asks first |
| Crash log | What happened before an unexpected restart, for a [report](09-help.md#reporting-a-problem) |
| Storage | How much space is used |
| Freq trim | Corrects the radio's frequency by up to 10 ppm. Change this only with a frequency counter or a known signal |

---

Previous: [7. Tools](07-tools.md) · [Contents](README.md) · Next: [9. Help and going back to stock](09-help.md)

## Custom font

Load a font on the Codeplug Editor's Themes tab, write the codeplug to the radio, then set Font to Custom. Not yet
checked on a radio.

| To | Do |
|---|---|
| Use a font file | Load a TTF or OTF. Pixel and monospaced fonts come out best, because every character has the same width |
| Draw your own | Download the font sheet template, edit it in a pixel editor (black pixels are the letters) and load the PNG. Keep the picture 209 x 464 pixels |
| Replace only some sizes | Untick the other sizes before loading, or leave their blocks empty in the sheet |
| Fix a converted font | Download the font as a PNG, edit it and load it again |

A size or character left empty uses the standard font. The letters in the template are Spleen, BSD-2-Clause, so keep
that notice if you share a sheet based on the template. Check that a font's license allows it before sharing a
converted copy.
