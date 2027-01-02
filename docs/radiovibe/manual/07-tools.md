<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# 7. Tools

## Spectrum

![The spectrum analyzer](images/spectrum.png)

**Tools > Spectrum** shows the signals around the current frequency. Not yet checked on the air.

| Key | What it does |
|---|---|
| Knob, **4** / **6** | Moves the marker |
| **Up** / **Down** | Shows a wider or narrower range |
| **1** / **3** | Changes the step, from 6.25 to 500 kHz |
| **7** / **9** | Changes the width of the bars |
| **5** | Moves the marker to the strongest signal |
| **8** | Waterfall on or off |
| **0** | Peak hold on or off |
| **Menu** | Tunes the VFO to the marker |

There is no sound while the page is open. **PTT** transmits on your channel, not at the marker.

## FM Radio

![FM Radio](images/fm-radio.png) ![FM Radio options](images/fm-options.png)

**Tools > FM Radio** plays 88–108 MHz, with the station's name and text where the station sends them.

| Key | What it does |
|---|---|
| **Up** / **Down**, knob | Tunes |
| **4** / **6** | Finds the previous or next station |
| **1** / **3** | Previous or next preset |
| **5** | Saves the station as a preset |
| **7** / **9** | Scans the presets, or the band |
| **8** | Finds stations and saves them as presets |
| **Menu** | Options, including the preset list. **#** deletes a preset there |

Up to 20 presets can be stored. The radio still watches your channel: a call pauses the station, and the station returns
when the call ends. Sound is mono. The station stops when you leave the page.

## Activity log

**Tools > Activity log** lists the last 50 calls received and sent, with their frequency and length. **Menu** tunes the VFO
to an entry, and holding **0** clears the list. The log is cleared when the radio is turned off. Not yet checked on the air.

## Fox hunt

**Tools > Fox hunt** shows the signal strength in large figures with a graph, for finding a hidden transmitter. When the
signal gets too strong to tell directions apart, **3** adds attenuation (20, then 40 dB) and **1** removes it. **0** starts
the graph again. Not yet checked on the air.

## Satellites

![The next passes](images/satellites.png) ![A pass across the sky](images/satellite.png)

The radio can predict passes of FM satellites and correct the frequency for Doppler shift during a pass.

**Load the orbits**, about every two weeks:

1. Download AMSAT's daily TLE bulletin to your computer.
2. Open the [Satellites page](https://thedisturbed50.github.io/RadioVibe/tools/satellite/), select **Browse for TLE file**
   and choose the file. The AMSAT button on that page doesn't work.
3. Choose up to 10 FM satellites and write them to the radio.

**Work a pass:**

1. Get a GPS position first. The radio needs your position, altitude and the time.
2. Open **Tools > Satellite** and choose a satellite. The list shows the time until each pass, and how high the satellite
   rises.
3. Press **Menu** to start tracking, and press **Menu** again to stop. On SO-50, hold **Menu** to send the 74.4 Hz tone that
   turns the satellite's repeater on.

## Weather alerts

Tune the VFO to your NOAA weather channel, with the squelch open enough to hear the station. When the 1050 Hz warning tone
is received, the screen lights and shows a red **WX ALERT** banner. This works only while the radio is on that channel, and
is not yet checked on the air. Don't rely on the radio as your only source of warnings.

## Battery

![The battery log](images/battery-log.png)

The LED is red while charging and green when the battery is full. A radio that is turned off while charging shows a dark
screen and keeps charging.

**Settings > Power saving > Battery saver** lets the radio sleep between checks for a signal:

| Level | Sleeps for | What you notice |
|---|---|---|
| Off | | Nothing |
| Low | 0.2 s | The first moment of a call may be missing |
| Medium | 0.4 s | A little more is missing |
| High | 0.8 s | Up to a second is missing. Longest battery life |

**Deep sleep**, in the same menu, saves more during each sleep. Not yet checked on the air.

**Battery log**, also there, draws the charge over the last days with the drain per hour and the time left. The radio
records a point 1 minute after power-on, every 15 minutes, and at power-off. Hold **0** to clear the log.

---

Previous: [6. Bluetooth](06-bluetooth.md) · [Contents](README.md) · Next: [8. Settings](08-settings.md)
