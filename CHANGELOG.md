# RadioVibe changelog

Firmware builds are called *alphas* while the port is young. Releases install straight from the Firmware page of
[RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/); the images and their notes are in
[releases/ha2](releases/ha2/). This file is the running summary. Alphas up to 102 are from
2026, later ones from 2027. "Web" marks changes to [RadioVibe Web](https://thedisturbed50.github.io/RadioVibe/).

## Alpha 111 (2027-01-02)

- The S-meter reading is now the large figure while receiving, and dBm is under it in the smaller font

## Alpha 110 (2027-01-02)

- A font of your own: load a TTF, OTF or PNG font sheet in the Codeplug Editor, then set Font to Custom. Web and
  firmware
- Settings > Display > Background: Theme, Solid color or Image, with Image dim. The Codeplug Editor loads the picture
  and picks any color. Web and firmware
- The S-meter reading (for example S9+9) under the dBm figure while receiving
- The background picture and the custom font take the top 48 KB of the application area

## Planned

Ideas in rough priority order. Nothing here is promised.

### Next

- **NOAA weather mode**: the US weather channels ready to pick, and an alert monitor that watches them (the WX ALERT
  banner on the VFO is the first step).

### Features

- **APRS messaging**: message history kept across power-off.
- **FM Radio**: type a frequency, a key function that opens FM Radio, keep playing after leaving the page.
- **Real-time tracking** of a station's position.
- **Bluetooth module name** from the radio's name.
- **Single Frequency Repeater mode**: record a transmission and send it again on the same frequency.
- **Nearby Frequency Detect**: find the frequency of a strong transmitter close by and tune to it.

### Research

- **Winlink and WOAD**: test email over APRS and packet with the radio as a KISS TNC (connected packet).
- **SSTV and CW**: look into what is possible (pictures and Morse over FM).
- **P25 Phase 1 receive**: experimental, halted, on its own branch (`experimental/p25-rx`).

### On hold

Programming over Bluetooth, the HA1UV / HA1G port, a transmit squelch tail (reverse
burst, 55 Hz, DCS turn-off). Further RadioFoundry fixes are brought over when they help the HA2 (the last set is in
alpha 103).

### On-air checks

Passed the host tests, not yet checked on the radio ([checklist](docs/radiovibe/on-air-checks.md)):

- Alpha 109: receive audio over the cable, the Night Drive and Hi-Fi Stack boot pictures.
- Alpha 108: (Default) on settings, radio and editor; the Large text mode line at one size.
- Alpha 107: the Large text mode and tone line.
- Alpha 106: Large text Home, the 1.25 m band (modified radios).
- Alpha 105: processor sleep (battery, clock, timers, audio, keys).
- Alpha 104: the Night Drive and Hi-Fi Stack themes and the LCD font.
- Alpha 103: WX ALERT (first build that has it), the GPS icon, the RadioFoundry fixes.
- Alpha 102: Bluetooth module update mode, deep sleep.
- Alpha 101: the waterfall, activity log, fox hunt and digipeater.
- Alphas 97-100: the charge-full backstop and battery log, the quick menu tiles, FM Radio.
- Alphas 93-96: the tone monitor, the spectrum analyzer, APRS messaging.
- Alphas 56-82.

## Alpha 111 (2027-01-02)

- **Satellites page: the AMSAT button works on the published site.** It needed the local launcher to fetch the
  bulletin, so on GitHub Pages the TLEs had to be pasted in. The site now keeps today's bulletin beside its pages
  (data/amsat-tle.txt), refreshed every six hours by a scheduled job in the repository (.github/workflows/amsat-tle.yml),
  and the button reads it when there is no launcher.
## Alpha 109 (v27.1.109) — Jan 1 — Receive audio on the Debug page, new boot pictures, editor defaults fix

- **Codeplug Editor fix**: a setting set to its factory value (Large text Off, Scan lines Off, and the others marked
  "(Default)") now reaches the radio. Since alpha 108 picking the factory value left the setting out of the codeplug,
  which leaves the radio as it is, so a radio showing On stayed On. Every value picked is written now. A setting the
  codeplug doesn't hold shows the connected radio's own value where the editor has it, not the factory one.
- **Receive audio on the Debug page**: **Listen** plays what the radio receives over the Programming Cable, a fraction
  of a second behind the speaker, with **Follow the squelch** (quiet between calls), a volume and **Save WAV**. The
  radio sends the audio it samples for APRS, IMA ADPCM coded at 9600 samples a second (DL_CMD_RXAUDIO); it stops by
  itself once the page stops reading.
- **Boot pictures**: Night Drive's is a red sunset over the grid road with its name in lit segments and the theme's
  rising meter; Hi-Fi Stack's a component's front panel, brushed aluminum over an LCD window with the name in
  dot-matrix letters and two LED level meters. Pick them on the Codeplug page's Themes tab.

## Alpha 108 (v27.1.108) — Jan 1 — Settings show (Default); Large text mode line at one size

- **"(Default)" instead of "Default"**, on the radio and in the Codeplug Editor: every setting shows its current value,
  and the factory one has "(Default)" after it ("(Def.)" where a long row name leaves less room). In the editor each
  list marks the factory choice and selects it when the codeplug leaves the setting to the radio. Font and Highlight
  color call their theme-following choice **Theme**; a side key at its own function shows it ("Monitor (Default)");
  Talk permit tone's default reads **None**; a channel on the radio's squelch shows the level ("5 (Default)").
- Large text Home, single watch: the mode and tone line always uses one size, the smaller of the two Alpha 107 could
  pick, whatever the channel name's length.
- Docs and web: the manual shows the Large text Home and describes the Problems tab's **Show** button, and the last
  "bringup" texts on the Firmware page and in the issue form say "alpha".

## Alpha 107 (v27.1.107) — Jan 1 — Large text: mode and tone line a size under the name

- Large text Home, single watch: the mode and tone line is a size smaller than the channel name (which itself gets
  smaller for a long name), so the name stands out.

## Alpha 106 (v27.1.106) — Jan 1 — Large text Home, 1.25 m band for modified radios

- **1.25 m band** (222–225 MHz): receive and transmit FM, for operators who have modified their radio for it. The
  factory calibration's 1.25 m power points set the levels. A stock HA2's filters and antenna are for 2 m and 70 cm:
  transmitting there unmodified can damage it. See [The 1.25 m band](docs/radiovibe/1.25m-band.md) before keying up.
- Releases are now **alpha** builds, named "Alpha" instead of "Bringup": the Firmware page shows "Alpha 106".

- **Large text Home** (Settings > Display > Large text): three lines on a single channel: the channel name ("VFO A" on
  the VFO), the frequency (the transmit frequency while transmitting, in red; green while receiving) and the mode with
  the tone ("FM T100.0"). In dual watch, each channel has its name large and the frequency with the tone under it.
  The power level is gone from this view (the normal Home shows it).

- Codeplug Editor: the Night Drive and Hi-Fi Stack themes no longer show as an error on the Problems tab (the theme's
  range stopped at 10); a test now holds every setting's range to the radio's. Problems name a setting by its label
  ("Theme", not editor.field.theme), and Show opens the tab that holds it (Themes, Keys, APRS or Radio) with the setting
  focused.

## Alpha 105 (v27.1.105) — Jan 1 — Processor sleep

- **Processor sleep**: the processor now sleeps whenever every task is waiting, instead of running at full clock
  between them, and wakes on the next interrupt (at least once a millisecond). The millisecond clock keeps time through
  each sleep: its cycle counter stops while the processor sleeps, so the tick timer measures the sleep and the clock
  adds it back. The debug report's `watchdog.sleep_ms` shows how long it slept; against the uptime, the share of time
  nothing needed the processor. Compare a battery log run with alpha 104's.
- Web: a **Manual** page. The [RadioVibe Manual](docs/radiovibe/manual/README.md) covers installing, every key and
  setting, APRS, Bluetooth and the tools, with pictures of the screens and a one-page version to print.

## Alpha 104 (v27.1.104) — Jan 1 — Night Drive and Hi-Fi Stack themes, LCD font

- Themes: **Night Drive**, red on black with a segmented signal meter, and **Hi-Fi Stack**, a charcoal faceplate with
  ice-blue text, a brushed-metal status bar and a rising LED meter.
- Settings > Display > **Font**: Default, Standard or LCD (dot-matrix letters and 7-segment numbers). Default follows
  the theme, so Hi-Fi Stack uses LCD.
- The classic Night (red) theme is retired. A radio or codeplug set to it shows Night Drive.
- Web: both themes on RadioVibe Web and in the Codeplug Editor, which also has the Font setting.

## Alpha 103 (v27.1.103) — Jan 1 — WX ALERT built, GPS icon, RadioFoundry fixes

- GPS icon: gone from the status bar while GPS is switched off (it showed a hollow pin), the way the Bluetooth mark shows only while a device is linked.
- Debug page, Receiver Monitor: a third plot for the chip's roughness (glitch) reading, dashed lines where the squelch may open (the level's noise line, the roughness ceiling), and roughness in the live readout.
- WX ALERT: the alert tone monitor is actually built now. Alpha 102 left its switch out of the build's feature list, so the detector and the banner were compiled out (the report's features line had no WX_ALERT). The release tool now refuses a build when a switch is missing from that list.
- Debug report: the GPS fix, heard and satellite keys move to the aprs_set part, because the digipeater's counter filled the aprs part (truncated=1). Settings lines now read as the radio shows them: time zone as UTC-9:00, an unset fixed altitude as "not set", and no double space before units.

From RadioFoundry, on top of alpha 102. Not yet checked on the radio:

- **Transmitter off after an unhandled interrupt** (#2475): the transmitter goes off at once instead of when the
  watchdog resets the radio, up to 5 s later. Added to the HA2's processor here.
- **Settings are not lost when the radio is busy** (#2166, and its correction in #2252): a change made while the radio's
  queue is full still takes effect, before a PTT press that follows it.
- **Monitor ends on a channel change** (#2092, and its correction in #2191), a change of VFO included.
- **Dual watch** (#1867, #1844, #2158, #2091, #2082): a save goes to the selected channel, one channel keeps its
  temporary power when the other is saved, picking a zone skips the other channel, and dual watch starts when the last
  second channel can't be watched.
- **Quick menu Tone** (#2095): shows the receive and transmit tones, and applies what the editor shows when it closes.
- **About 1.7 KB more free memory** (#2214, #2407).
- Web: Open File asks before it replaces unsaved changes (#2286); Move To takes rows to a number (#2164); CSV files in
  GBK or Windows-1252 (#2049); a new CSV channel with an unreadable mode is skipped (#2093); qdmr names with a bracket or
  quote (#2193); Show All Serial Ports on the Codeplug and Satellites pages (#2163).

## Alpha 102 (v26.12.102) — Dec 31 — Bluetooth module update, deep sleep, WX ALERT

- **Bluetooth module update mode**: Settings > Connections > Bluetooth > Module update keeps the module powered and
  the radio quiet toward the module while Retevis's phone app updates the module, also when the radio shows "No
  Bluetooth module found" after an interrupted update. Auto power off waits meanwhile; Back restarts the module. The
  Bluetooth page also shows the module's version.
- **Battery saver deep sleep**: a new Deep sleep setting under Power saving also switches the receiver's front end off
  while the saver sleeps. Compare the drain with the battery log.
- **WX ALERT**: the 1050 Hz NOAA weather alert tone heard on the VFO shows a red WX ALERT banner and lights the screen
  once. (Left out of this build by mistake; first built in alpha 103.)

## Alpha 101 (v26.12.101) — Dec 31 — Waterfall, activity log, fox hunt, digipeater

- **Waterfall**: press 8 in Tools > Spectrum to switch between bars and a waterfall.
- **Activity log**: a new Tools > Activity log page lists the signals received and your transmissions since power-on,
  with frequency, length, strength and age. Menu tunes to the entry; hold 0 clears.
- **Fox hunt**: a new Tools > Fox hunt page for direction finding, with large signal strength, peak hold, a graph and
  a receive attenuator (1/3).
- **APRS digipeater**: Off, Fill-in or Wide, now in Tools > APRS and the Codeplug Editor.

## Alpha 100 (v26.12.100) — Dec 31 — FM Radio: Find stations

- **FM Radio**: Find stations (8, or Menu) goes once round the band and saves each station found as a new preset,
  named from RDS. FM Radio now covers 88 to 108 MHz only, in 0.1 MHz steps (a seek no longer shows 0.05 MHz steps), Up
  and Down wrap at the ends, and the backlight stays on while a scan or seek runs.

## Alpha 99 (v26.12.99) — Dec 31 — FM Radio

- **FM Radio**: a new Tools > FM Radio page for broadcast stations, with seek (4/6), up to 20 presets (1/3, 5 saves),
  a preset scan (7) and a band scan (9) that play each station for 5 seconds, and the station's RDS name, type and
  text. Your channel stays monitored: a call there pauses the station, and PTT transmits on the channel.
- **Codeplug Editor**: FM Radio presets (frequency and name) on the Radio tab.
- **Speaker hum**: the amplifier now goes off as soon as a beep or tone ends (was 1 second after).

## Alpha 98 (v26.12.98) — Dec 31 — Quick menu tiles

- **Quick menu (\*)**: tiles 5, 6 and 9 are now Bluetooth, GPS and Battery saver (in place of Monitor, the empty VOX
  tile and Brightness), in every mode. Bluetooth and GPS switch on or off; Battery saver steps Off, Low, Medium, High.
- **Codeplug Editor**: Keys > Quick menu puts any function on tiles 1 to 9: Power, Squelch, Tone, Copy to VFO,
  Monitor, TX freq, Dual watch, Width, Brightness, Bluetooth, GPS, Battery saver, Talkaround/Rev, Spectrum, Send APRS
  beacon, or None.
- **Fix: speaker hum after a key press.** The speaker amplifier stayed on, idle, for 5 seconds after each key beep,
  and a faint hum could be heard for that long. It now goes off after 1 second.

## Alpha 97 (v26.12.97) — Dec 31 — Battery log

- **Battery log**: Settings > Power saving > Battery log keeps a sample of the battery a minute after power-on, then
  every 15 minutes and at power-off, in the radio's memory (the last 85 to 170 hours, through power-off and a flat
  battery). The page graphs the percentage, gives the drain rate over the latest stretch off the charger and the time
  left at that rate; hold 0 clears it. Each sample also counts the time transmitting, receiving and with the backlight
  on, and whether Bluetooth, GPS and the battery saver were on.
- **Web**: the Debug page reads the battery log over the Programming Cable, graphs it and saves it as a CSV.
- **Fix: charging never ended.** The charger chip can stay in its charging state under the radio's own load, so the
  light stayed red and the icon showed charging for good. The radio now also counts the battery full after 30 minutes
  at 8.3 V or more on the charger (light green, icon full) until the charger is unplugged or the battery drops below
  8.2 V.

## Alpha 96 (v26.12.96) — Dec 30 — APRS messaging

- **APRS conversations**: Messages lists one row per station with the latest message to or from it. Opening a row
  shows the whole conversation, oldest first and scrolled to the newest, with how each of your messages went:
  sending, delivered, no reply, refused or sent. Menu replies; # offers Reply and Delete conversation. The radio keeps
  the last 12 messages to you and 8 of yours (cleared at power-off).
- **APRS group messages**: bulletins (BLN), announcements, NWS weather bulletins and CQ / QST / ALL messages go to a
  Group messages list of their own (never acknowledged, no message alert); # replies to the sender.
- **Reply anywhere**: the new-message banner's # opens the conversation, and a packet's page (packet log, Monitor
  Mode) replies to its sender with #.
- **APRS contacts and quick replies from the Codeplug Editor** (APRS tab): up to 16 contacts (callsign and name) and
  up to 6 quick replies. On the HA2, Contacts in the main menu lists the contacts, the composer's To callsign row
  offers them first, and their names show in Messages. The composer starts on the first quick reply when replying.
- **Web**: on the Codeplug Editor's settings tabs, focus and what you're typing stay put when a change redraws the
  tab.

## Alpha 95 (v26.12.95) — Dec 30 — Spectrum analyzer fix

- **Spectrum analyzer fix**: alpha 94's sweep read the floor (-128 dBm) on every step. Each step now keeps the
  receiver set up as for normal listening and waits for the signal reading to settle (3 to 20 ms) before reading it.

## Alpha 94 (v26.12.94) — Dec 30 — Spectrum analyzer

- **Spectrum analyzer** (untested on the air): Tools > Spectrum, or a side key set to Spectrum in Settings > Keys, shows
  signal strength across a span around your channel as bars, with a peak hold and a marker. The knob moves the marker,
  Up / Down move the span, 1 / 3 change the step (6.25 to 500 kHz), 7 / 9 the bar width, 5 jumps to the strongest
  signal, 0 turns the peak hold on or off, and Menu tunes the VFO to the marker. The receiver sweeps instead of
  listening while the page is open; Back returns to the channel and PTT still works. The HA2's sweep follows the
  stock firmware's own.
- **Dual watch: PTT beside the frequency**: the PTT badge sits at the right of the frequency line, so a long channel
  name gets the whole top line. It moves up beside the name while a call comes in on that channel.

- **Codeplug Editor laid out like the radio**: every setting sits under the radio's own Settings group, in the radio's
  order. Radio holds Sound, Talk & listen, Location (with Fixed position), Power saving and the signaling tones;
  Themes holds Display; a new Keys tab holds the key assignments, Keys and Key lock; the APRS tab starts with Tools >
  APRS, Monitor Mode and its mute list. It follows the build's menus, so a row added to the radio lands in its group.
- **Codeplug Editor matches the radio's menus**: the editor's list of radio settings no longer offers Advanced > RX
  past bands or Key lock > Knob when locked, which the HA2 doesn't have. Settings > Power saving > Low battery warning
  on the radio now goes down to Off, as the editor already offered.

## Alpha 93 (v26.12.93) — Dec 30 — Tone monitor

- **Tone monitor** (untested on the air, Settings > Talk & listen, on by default): on an FM channel or the VFO with no
  RX tone, the CTCSS tone or DCS code a received signal carries shows in the bottom row of every screen while the
  squelch is open, "CTCSS 100.0" or "DCS 065N/134I" (both DCS polarities: they can't be told apart), with "A:" or "B:"
  ahead in dual watch. The HA2's BK4819 tone scan, as the stock firmware runs it.

## Alpha 92 (v26.12.92) — Dec 30 — Broadcast FM always mono

- **Broadcast FM always mono** (the HA2, `rda5807m_cfg_t` mono): one speaker, and a headset over the hands-free link.
  Stereo / Mono is gone from Home.

## Alpha 91 (v26.12.91) — Dec 30 — RDS on the Home screen

- **RDS on Home**: on broadcast FM, Home's lower area shows the station's RDS name, programme type and RadioText (the
  song or programme, a line at a time) in place of the activity, and the chips line shows Stereo or Mono. Programme
  types use RBDS's list on a receiver set up for the Americas. A station's clock time sets the status strip's clock
  when GPS gives no time.

## Alpha 90 (v26.12.90) — Dec 30 — RDS station name (first test), FM to a headset

- **RDS station name** (first test, `CONFIG_BCAST_RDS`): the broadcast receiver's RDS decoding is switched on, and the
  station's name replaces "Broadcast FM" on the Home screen once it has been received cleanly. The Debug page's view
  shows `bcast_ps` (the name) and `bcast_rds` (RDS groups received: 0 on a station that sends RDS means this chip has
  none).
- **Broadcast FM to a headset**: confirmed on the air, so the radio's speaker now goes quiet for broadcast FM with a
  headset linked, as for other receive (unless Radio speaker too). The sound is at the hands-free link's voice
  quality: the module has no music profile (A2DP).

## Alpha 89 (v26.12.89) — Dec 30 — Bluetooth headset audio, OEM style

- **Bluetooth headset audio follows the stock firmware further**: the radio's speaker and microphone give way to a
  linked headset whether or not its audio link is up yet, and the headset's audio closes as soon as the radio's audio
  ends (no 30 s hold).
- **Broadcast FM to a headset** (experiment): broadcast FM now opens the headset's audio, with the radio's speaker
  playing as well. The tuner's output may not be wired to the Bluetooth module.

## Alpha 88 (v26.12.88) — Dec 30 — Bluetooth headset audio routing, take 3

- **Bluetooth headset audio, asked for as the stock firmware does**: alpha 87's retries made the routing worse (a
  counter that ran out after a few links, and requests repeated while the module was still opening the link). The
  radio now asks for the headset's audio once each time its audio starts (the squelch opens, a transmission) with the
  link down, and closes it once the 30 s hold is over.
- **APRS channels**: the headset's link closes as soon as the audio ends, so the packet decoder keeps hearing weak
  packets below the squelch.

## Alpha 87 (v26.12.87) — Dec 30 — Bluetooth headset audio fixes

- **Bluetooth headset audio fixes** (from the first test on the air):
  - The headset's audio follows the module's link instead of the last request: when the link ends by itself (the
    audio fell back to the radio's speaker after an over) or the first request comes to nothing (no headset audio until
    a transmission), the radio asks again, every 3 s, 3 times per change.
  - No more receiver hiss in the headset on an APRS channel: the packet decoder's below-squelch audio is muted while
    the headset carries the audio.
  - The headset's link stays open 30 s after the last audio instead of 5 s: fewer link openings, so fewer pops.

## Alpha 86 (v26.12.86) — Dec 30 — Bluetooth headset audio (first test)

- **Bluetooth headset audio** (untested on the air): a linked headset now carries the radio's audio. When the
  squelch opens or you transmit, the radio asks the module to open the headset's audio (`AT+BT_CALL=ON`, as the stock
  firmware does) and closes it 5 s after the last over. While the headset's audio is up the radio's own speaker is
  silent (unless Settings > Bluetooth > Radio speaker too is on), and transmitting uses the headset's microphone.
  Headphones without a microphone leave the radio's own microphone on. Headset mic level and volume are dimmed: the
  module's range for them isn't known.

## Alpha 85 (v26.12.85) — Dec 30 — Broadcast FM start-up fix

- **Broadcast FM start-up fix**: entering the broadcast band (from a VFO, or switching between VFO and channel mode)
  could leave the receiver silent with the meter at its floor until the next frequency change. The tuner sometimes
  misses the first tune after it powers up; the radio now checks that each tune took and writes it again if not.

## Alpha 84 (v26.12.84) — Dec 30 — Power saving switches

- **Power saving switches**: Settings > Power saving gains Backlight Dim/Off, GPS, Bluetooth, Send position and APRS
  beacons, the settings that draw the most battery, in one place. Each row is the same setting as in its own menu; GPS
  and Bluetooth off power their modules down. The codeplug editor lists each setting once, in its own menu.
- A list with a toast over its last rows no longer draws the "more below" mark half under it.

## Alpha 83 (v26.12.83) — Dec 30 — Clock switch, Terminal retired, FM volume

- **Broadcast FM volume**: alpha 82 played (confirmed on the air: good signal strength) but a little overdriven and
  clipping. The tuner's level at the top of the scale is now 11 of 15 (`rda5807m_hal_cfg_t.volume_top`): the HA2's
  fixed level 12 plays as 9.
- **RadioVibe Web, Debug page** (web only, no new firmware): over the programming cable, a report as
  `ha2_update.py --report-only` writes it, with a health summary; the radio's screen (live view, PNG, edges smoothed
  or exact pixels) with on-screen keys and no PTT; a receiver monitor with plots and CSV; a console for the state sections, log, crash record, BK4819
  registers and memory. Location, callsign, Bluetooth devices and chip ID are hidden from its text by default.
- **Terminal theme retired**: its greens don't suit the HA2's screen. Gone from Settings > Display > Theme, the web
  tools' theme picker, the editor's theme presets and the boot pictures. A radio set to Terminal comes up in Vapor
  Chrome.
- **Scan lines** stay, for any theme, and are now Off by default; Auto (Terminal's own) is gone, a stored Auto reads Off.
- **Clock in status bar** (Settings > Display, on by default): turns the status strip's clock off, so it can't crowd
  the icons. Settings > Location > Clock is now the format alone: 12-hour or 24-hour. A clock set to Off in alpha 76
  stays hidden.
- **Codeplug editor themes**: the Theme setting no longer offers Terminal. The Themes tab gains High contrast and Night
  as starting points, so every built-in theme is there.

## Alpha 82 (v26.12.82) — Dec 29 — Broadcast FM: the tuner's supply (test)

- **Broadcast FM**: alpha 81 showed "FM receiver not found". The stock firmware switches PA15 high for its FM
  receiver (0x0801B60C, low at start-up and at power-down): the tuner's supply, which RadioVibe never turned on. PA15
  now powers the tuner while the broadcast band is tuned, 50 ms before the first bus access.

## Alpha 81 (v26.12.81) — Dec 29 — Broadcast FM: the stock firmware's bus mode (test)

- **Broadcast FM**: on alpha 80 a local station showed no signal at all (no audio, no RSSI). The stock firmware
  talks to its tuner only in the RDA5807 family's sequential mode (address 0x10); RadioVibe used random access at
  0x11, which some family members don't answer. The shared RDA5807M HAL gains a sequential option
  (`rda5807m_hal_cfg_t.sequential`, host-tested with the chip model), and the HA2 uses it with stock's 0x06.
- **Home**: a broadcast receiver that doesn't answer shows "FM receiver not found" in place of "Broadcast FM".

## Alpha 80 (v26.12.80) — Dec 29 — Broadcast FM (test)

- **Broadcast FM receive**: the HA2's second receiver, found in the stock firmware's FM driver: an RDA5807-class tuner
  (chip ID 0x58xx) on a bit-banged I2C pair, SCL PA11 / SDA PA12, set up as stock (32.768 kHz crystal, 75 us
  de-emphasis, LNA input P). It uses RadioFoundry's shared RDA5807M driver: an FM channel or the VFO tuned to
  65-108 MHz plays on the tuner, receive only, with the BK4819's output muted and the speaker amplifier on.
  Settings > Talk & listen > FM broadcast step (200 kHz odd tenths by default, or 100 kHz). Playing since alpha 82.

## Alpha 79 (v26.12.79) — Dec 29 — Battery saver click fix

- **Battery saver clicks**: with Battery saver on, the speaker clicked at each receiver sleep and wake (an on-air
  video: pairs 124 ms apart, 200 / 400 / 800 ms between pairs by the level). The receiver now sleeps by idling the
  chip's receive blocks only; the chip's power and the front end stay on. Confirmed on the air: no clicks. It saves
  less per sleep than alpha 77's deeper sleep. The stock firmware sleeps 100 / 200 / 400 ms (1:1, 1:2, 1:4) with
  the front end off.

## Alpha 78 (v26.12.78) — Dec 29 — Weather on the packet page

- **APRS weather reports**: a weather station's packet page shows its weather at the top in place of the compass:
  temperature and humidity, wind and gust, pressure, rain. Reports with or without a position. Its wind no longer
  shows as a course and speed in the page's text (`core/aprs/aprs_wx.h`, host-tested).

## Alpha 77 (v26.12.77) — Dec 29 — Battery saver levels, smaller GPS icon

- **Battery saver levels**: Off, Low, Medium or High: the receiver asleep 200, 400 or 800 ms between its 125 ms looks.
  A radio that had it on keeps Low. Codeplug key 0x0011 is now an enum 0-3; RadioVibe Web offers the four.
- **GPS icon**: a 7-pixel map pin (the satellite dish was up to 19): hollow while GPS is off, hollow with a dot while
  it searches, solid with its hole once it has a fix.

## Alpha 76 (v26.12.76) — Dec 29 — Clock in the status strip

- **Clock**: with GPS on, the local time (GPS's time in Settings > Location > Time zone) shows in the top bar where
  there is room. **Settings > Location > Clock**: 12-hour (the default), 24-hour or Off; RadioVibe Web shows it too.

## Alpha 72-75 (v26.12.72-75) — Dec 29 — Speaker mic icon

- **Speaker mic mark** in the top bar while a speaker mic or headset is plugged into the jack (`hal_power_t.accessory`),
  in the Ailunce speaker mic's shape (75).
- Web: the codeplug editor's channel power now stores the level it names. High and Ultra High were saved as values the
  radio reads as Medium, and Medium as Low. A stored value also shows as the level the radio transmits, where some
  showed as a bare number. Check channels whose power was set in the editor before this fix.
- Web: imports (CHIRP, qdmr, CSV) take power by the level's name, and never give a channel Ultra High. High came in as
  Ultra High, Medium as High and Low as Medium. Only a CSV table that says "Ultra High" sets that level.
- Web: the editor opens the factory CPS's JSON export (Open File): channels, zones and the radio's name, with receive
  only, tones, bandwidth, power and TX timeout.
- `tools/ha2_import.py`: factory High imports as High, not Ultra High.

## Alpha 71 (v26.12.71) — Dec 29 — Bluetooth status icon

- **Bluetooth mark in the status strip**: shown left of the signal bars while a Bluetooth device is linked (a phone's
  KISS link, a PTT button or a headset).
- KISS TNC over Bluetooth confirmed both ways on the air (alpha 69: messages sent and received from a phone app;
  Monitor Mode doesn't affect it).

## Alpha 70 (v26.12.70) — Dec 29 — Channel squelch fixes

- **RadioVibe Web, channel squelch**: the editor offered 1-21 (the record's raw value), and the radio reads that as
  half: the editor's 2 was the radio's 1. It now offers the radio's own levels, Default and 1-9.
- **Channel squelch on the radio**: the channel editor has a Squelch row (OK steps Default, 1-9). Since alpha 64 a
  channel's own level is used instead of the radio-wide one.

## Alpha 69 (v26.12.69) — Dec 29 — Bluetooth Computer link remembered

- **Bluetooth Computer link stays on**: the Settings > Connections > Bluetooth > Computer link switch is now
  remembered across power-on on the HA2 (it reset to Off each time). Safe here: the module's data link carries only
  KISS frames, never the debug link.

## Alpha 68 (v26.12.68) — Dec 29 — KISS over Bluetooth receive fix, web footer

- **KISS TNC over Bluetooth, receive**: the radio now puts the module in its KISS pass-through
  (`AT+KISS_DATA=ON`, or `AT+SPP_DATA=ON` over a classic link), as the stock firmware's KISS BLE mode does, so
  received packets reach the phone. Alpha 67 sent the phone's packets but delivered none to it.
- **RadioVibe Web**: the Firmware page offers only the latest release (or your own file). Every page's footer links
  the GitHub repository, the README's Contributing section and the Ko-fi button.

## Alpha 67 (v26.12.67) — Dec 29 — KISS TNC over Bluetooth (experimental)

- **KISS TNC over Bluetooth** (experimental): a phone app's KISS frames through the module reach the radio's KISS
  TNC, and received packets go back to the phone. Learned from the stock firmware: the module passes KISS bytes on
  raw. Needs APRS > KISS on, Bluetooth > Computer link on, and Computer link allowed for the phone.

## Alpha 66 (v26.12.66) — Dec 28 — Bluetooth bring-up (experimental)

- **Bluetooth on the HA2**, built on RadioFoundry's shared Bluetooth stack (merged from upstream): Settings >
  Connections > Bluetooth turns the module on and off (its supply follows), pairs a PTT button or a headset, lists
  paired devices, and a paired device's PTT button keys the radio. Headset audio stays on the radio for now.
- **Bluetooth console** on the Firmware page (under the log): send one AT command to the module and read its replies,
  to work out the rest of its command set together.

## Alpha 65 (v26.12.65) — Dec 28 — UH power, beacon key, storage page

- **Ultra High shows as "UH"**, and it is never a default: Settings > Talk & listen > Default power offers Low,
  Medium and High (High by default, was Low), so a channel set to Default never transmits on Ultra High. A channel
  or the Power quick tile can still choose UH.
- **Send APRS beacon** is a key function (Settings > Keys and the editor's side keys), as Tools > APRS > Send position
  now.
- **Settings > Advanced > Storage**: a bar of the flash (boot, firmware, free room, data), then channels, zones and
  satellites against what the radio can hold.
- **APRS receive gain halved** (x8, was x16): on-air reports showed strong packets clipping.
- Web: the RadioVibe mark as the page icon, and a Theme drop-down in the page headers.
- Web: an Experimental Software notice (with the AI disclosure) when the Firmware page first opens, and again from a link under the log.
- Web: the Firmware page installs releases straight from the page: the latest is selected when the page opens, with
  its summary and notes, and earlier releases are in the same list. After a read, the codeplug editor offers an update
  when the radio runs an older build. The page names RadioVibe throughout and links to this repository.


## Alpha 64 (v26.12.64) — Dec 28 — upstream fixes

- From RadioFoundry: APRS texts starting with "ack"/"rej" kept (#2179); a stale GPS fix is forgotten (#1505);
  degrees and decimal minutes position format (#1901); fixed position altitude (#1640); six-digit satellite catalog
  numbers (#1168); a channel's own squelch level (#2143).
- Fixed altitude in the codeplug editor; the APRS packet page follows the Position format setting.
- Web: the firmware page refuses files not built for the HA2, and a live update refuses stock images.

## Alpha 63 — Dec 28 — readable packet page

- APRS packet page in the medium font with no scan lines while it is open.
- A compass card at the top of each packet: distance and bearing to the station (for a message, its last known
  position).

## Alpha 62 — Dec 28 — every setting in the editor

- Tools > APRS rows and the fixed position get codeplug keys, so every menu value is in the editor.
- A change on the radio now syncs back to the codeplug for every key (never overwriting an editor change the radio
  hasn't taken yet). Highlight color was missing from the editor; fixed.

## Alpha 61 — Dec 28 — APRS wakes the screen

- Monitor Mode packets and APRS messages light the backlight; a timed popup keeps it lit while open.

## Alpha 60 — Dec 28 — crash screen once

- The boot crash report shows a record only once, and only a valid one (an old record was showing after every
  update).

## Alpha 59 — Dec 28 — APRS packet page and log

- Monitor Mode opens a full-screen packet page (range, bearing, decoded fields, raw packet) as a timed popup
  (Settings > Display > APRS popup, 15 s default).
- Tools > APRS > Packet log keeps the last 16 packets.

## Alphas 50–58 — Dec 28

- **58** APRS receive hang fixed (at most a quarter second of audio per poll).
- **57** Settings > Display > Scan lines: Auto, Off, Background, All.
- **56** Terminal theme: green phosphor on black with scan lines.
- **55** Monitor Mode replaces the beacon alert (Tools > APRS); talk permit tone volume.
- **54** Every Settings row gets a codeplug key; Web: "More radio settings" and Query device.
- **53** APRS beacon alert (a tick and the caller for each station) and a mute list.
- **52** UHF squelch noise correction as a setting; stock UHF signal levels.
- **51** Boot loop after flashing over a stock image fixed (storage found by its free zone).
- **50** Ultra power level, remappable keys and knob function on Home, Custom theme; Web: Themes tab with JSON
  export.

## Alphas 45–49 — Dec 27–28

- **45** Battery saver (receiver sleep) and airband AM receive.
- **46–49** P25 capture experiments: raw receive audio captured at several filter and gain settings and decoded on the
  bench. Result: not workable yet (parked).

## Alphas 38–44 — Dec 27

- **43–44** Obsidian theme (black and violet gloss), then darker.
- **42** Charging with the radio switched off: a dark charge-only mode.
- **41** APRS receive diagnostics and capture tool.
- **40** Packets from your own call (another radio) are shown.
- **39** APRS listens past the squelch, so a packet's start isn't lost.
- **38** Wide transmit range (136–174, 400–480 MHz) is the default build, with an out-of-band disclaimer.

## Alphas 31–37 — Dec 26–27

- **37** Charge "Full" at 61% fixed; APRS receive (ADC stream) fixed.
- **36** Satellite store fix.
- **35** Charging LED (red flash, green when full) and battery icon bolt.
- **34** Satellite tracking; Web: Satellites page.
- **33** Storage moved to the top 300 KB of flash (settings copied up on first start).
- **32** Dual watch styled for the Desktop themes.
- **31** Desktop XP theme and shaded bevels for Desktop 95; Web: Desktop XP.

## Alphas 16–30 — Dec 25–26

- **30** Boot picture of your own (160×128) and side keys in the codeplug editor.
- **29** Radio preferences (theme, brightness, backlight, tones, squelch, TOT, mic gain...) as codeplug settings.
- **27–28** UHF squelch: stock's noise margin and glitch check, tuned from an on-air squelch log.
- **25–26** Talk permit tone: trunking-style triple tone, then a recorded sample.
- **21–24** RadioVibe logo: a handheld silhouette traced from the HA2.
- **19–20** Talk permit tone options; APRS transmit (AFSK); preset save fix.
- **18** Hints name the HA2's Menu key.
- **16–17** GPS receiver and its menus.
- Web: RadioVibe Web (firmware page with live update, codeplug editor, retro themes and fonts).

## Alphas 1–15 — Dec 18–25 — the port

- AT32F403A platform (clock, vector table) and an HA2 updater over the vendor bootloader (YMODEM).
- HA2 board: ST7735S display, keypad, channel knob, backlight; RF bus lock hang fixed.
- Settings and codeplug in the MCU's own flash; the stock EEPROM is read only.
- BK4819 FM receive and transmit with the stock set-ups; microphone, speaker mic sensing, key beeps through the
  speaker amplifier.
- Transmit power from the radio's factory calibration.
- RadioVibe branding and first themes (Vapor Chrome, Desktop 95, Pixel Pager).
- Factory CPS import tool and documented stock programming protocol.
- AT32F403A flash stub and host link on the Programming Cable (alphas 14b and 15b for the first stub installs).
