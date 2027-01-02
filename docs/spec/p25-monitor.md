<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->
# P25 monitor

P25 Phase 1 receive on a radio without a digital modem: Tools > P25 Monitor. Switch: `CONFIG_P25_MONITOR`
([build-config.md](../build-config.md)). Receive only: no P25 channels, no transmit. It needs a board whose MCU samples
the receiver's discriminator and can play samples on the speaker (`board.p25tap`, `hal/hal_p25tap.h`).

**Status: experimental.** On a radio (third build): a control channel decodes (1651 of 1655 blocks) and trunked voice
reads (117 of 117 frames). A portable's direct voice is understood, 11-16 % of its frames damaged, quiet under the raw
signal. The fourth
build's taps are fitted on that portable too (0 of 36 frames damaged in its recording, 3 before). On a radio 14 % of
2349 frames were damaged over all three levels, worst at the lowest, and the raw signal was still heard under the voice
at each. The lowest level's recording showed why it broke off for 100 ms at a time: wrong decisions walked the symbol
timing off, and it stayed off until the next sync. The fifth build follows the timing slower:
755 of 759 blocks of a control channel good, 5 % of trunked and 7 % of direct voice frames damaged at the lower levels.
The raw signal still covers the voice. The sixth build added its opposite at the speaker, predicted from the input, with
level, delay and polarity set by ear: on the radio that changed the noise's tone and not its loudness, so it is out again.
The seventh build
plays voice after its call instead (3.1): on the radio no noise at all, the voice clear and a little muffled. The eighth
gave back the treble its output lost: tone 3 sounds best. Trunked calls stuttered every second or two below the full
level. The ninth decides symbols over several paths (2) and looks for new calls while it plays (3.1). Builds 10 and 11 light the screen and play louder. The twelfth, not on a radio yet, is on alpha 109 and has
live voice to a computer (3.2).

| Part | Host test | Radio |
|------|-----------|-------|
| Control channel through the receiver (2) | recordings: 213 of 213 blocks with a good CRC; 141 of 141 with taps fitted on two other recordings | no |
| Clear voice, trunked and conventional (3) | `p25MonitorTest`: 99 of 99 frames bit exact through the measured path | no |
| Voice after its call (3.1) | `p25MonitorTest`: silent during the call, then 99 of 99 frames bit exact, the output muted | yes: no raw signal heard, the voice clear |
| Live voice to a computer (3.2) | `p25MonitorTest`: 99 of 99 frames bit exact, the speaker never on | no |
| Encrypted calls silent (3) | `p25MonitorTest` | no |
| The screen | `uiFlowTest` | no |
| Speaker, CPU load | instruction count only (4) | no |

## 1. Behavior

- The monitor listens on the channel's frequency while its page is open. Scan, dual watch, squelch, APRS and battery
  saving stop meanwhile. Back tunes the channel again.
- A frequency that carries a trunked system's control channel starts the follower
  ([p25-trunking.md](p25-trunking.md) 4), listen only, for every talk group. After a call the receiver goes back.
- An encrypted call is never decoded. A grant marked encrypted is not followed, and its talk group is remembered for 30
  minutes, because the updates that follow a grant say nothing about encryption. A call that turns out encrypted although
  its grant said clear has its group left out for 5 minutes. Up to 24 groups. A call entered without its header is
  held back until its encryption sync says clear, up to 360 ms.
- Phase 2 (TDMA) voice channels are not received.
- PTT does nothing while the page is open: the frequency is another system's, and the radio would key FM on it.
- Menu holds the talk group heard (only its calls are followed) and lets it go.
- Key beeps are silent while the page is open: the amplifier would play the raw signal with them.

## 2. The receiver (`core/air/air_dfe.c`)

C4FM has most of its energy near DC. An audio path with a high-pass of several orders loses it, and no linear filter
brings it back without raising the noise there. The lost part is the high-pass's tail of symbols already sent, so a
decision-feedback equalizer predicts it from the past decisions and takes it off:

| Stage | What it does |
|-------|--------------|
| Rest level | followed at about 4 Hz and taken off |
| Forward filter | 42 taps at 24 kHz (16-bit integers): makes the channel causal |
| Sync search | the forward filter's output against what the frame sync looks like there, tail included, at every sample. Real syncs fit to 0.04-0.6 (mean square error in symbol levels); nothing else in the recordings read under 5 |
| Decision | the symbol's output less 12 past symbols times the feedback taps, over four paths of past symbols at once. The path with the least error decides each symbol 16 symbols later: a wrong one spoils those after it, which gives its path away. On four recordings of voice at three levels no frame of 126 is damaged, 9 were with one path; with 600 rms of noise added, 14 % are lost where one path lost 39 % (13 % is the recordings' cut ends) |
| Timing | each sync, and between syncs a loop on the decision error |

The taps are the board's, fitted offline by `tools/p25cap/fit.py` and then `refit.py`: taps from one transmitter alone
read another worse, so they are fitted on several, with noise added. Nothing trains on the air. A sync fills the
decision history, so the unit it opens is already decoded.

With noise added to the recordings, blocks start to fail near 11 dB S/N at the tap and half of them fail near 7 dB.

## 3. Voice

`p25_monitor.c` runs in the radio task's 25 ms poll: samples to the receiver, the framer, the call layer
([p25.md](p25.md) 5) and the full-rate decoder ([mbe.md](mbe.md)). One LDU is queued before a call plays.

### 3.1 Voice after its call

Where the receiver's output feeds the speaker amplifier beside the MCU's, live voice has the raw signal over it. The page
starts with voice played after its call instead, where the board has memory for it (`hal_p25tap_t.store`): the speaker
stays off during a call and its frames are stored, 12 bytes for 20 ms. They play with the receiver's output muted once no
call has come for 1 s, or at the first pause once the store is seven eighths full. A call past the store's end loses the
rest. Nothing can be decoded while they play, so new calls are looked for:

- On a conventional channel by the signal strength, which the receiver still measures: 10 dB over the level the playing
  started at, for 75 ms.
- On a trunked system by a look at the control channel, two units long, in a pause of the voice, a second or more after the
  last look and five at most. A call granted since is entered late.

The playing then stops, the new call is stored behind the rest, and the playing goes on from 0.3 s before where it stopped.
Encrypted calls are
not stored.

The backlight comes on for a call that is received or played, not for a control channel or an encrypted call.

Key 4 steps the voice's tone. Drawing a line between 8 kHz samples loses 2 dB at 2 kHz, 4 dB at 3 kHz: tone 1 makes
up for it, 2 and 3 are brighter, 0 is as decoded. The radio starts at 3.

Key 6 steps the loudness. The board's gain goes through a limiter that follows the peaks every 5 ms, which is step 1; steps 2,
where the radio starts, and 3 add a soft clip. On recordings of four talkers they are 1 to 9, 5 to 13 and 7 to 15 dB over
the ninth build's voice.

Key 0 changes between this and live voice. Key 5 plays the last calls again, or stops playing.

The store may be shared with a capture for the bench: while one runs, and 30 s after, voice is live.

### 3.2 Live voice to a computer

With the receive audio stream on ([debuglink.md](debuglink.md) 3.33, `CONFIG_RX_AUDIO`), the host gets the monitor's voice
(`p25_monitor_host`) in place of the receiver's audio, and the speaker stays off. The raw signal is only on the speaker's
line, so this voice is clean while the radio goes on receiving: nothing waits for a call's end, and no call is missed for
playing another. It is about a third of a second behind the air: an LDU is 180 ms and nine frames wait before the first
plays, then the host's own buffer. Between calls it gets silence, with the squelch flag off. Encrypted calls are silence.
The stream ends 3 s after its last read, and voice is played after its call again.

The page takes the receive audio path from the stream, the weather alert monitor and APRS as it opens.

The core doesn't sleep while the monitor runs (`CONFIG_IDLE_SLEEP`): whether its steps in supply current reach the input
isn't measured, so they are avoided.

## 4. Cost

| | |
|--|--|
| Flash | 37 KB |
| Processor | 11 million instructions a second on a control channel, up to 300,000 in one 25 ms poll, and 210,000 a voice frame more in a call, counted on an emulated Cortex-M4 without flash wait states |

The code that runs per sample, symbol and block is `hot`, so it links into the flash's zero-wait part, and the taps are
copied to RAM. The first radio build had neither, decoded each block three times and set no limit on a poll: the radio
task never slept and the watchdog restarted the radio (HANG, cause EA6: 3750 ms without the idle task). Now:

- A poll stops receiving after 12 ms and starts no voice block after 16 ms. With the board's ring three quarters full the
  samples waiting are dropped, so an overload costs signal.
- Satellite pass searches wait while the monitor is on.
- The radio task rests 5 ms at least between polls while the monitor is on.

## 5. Debug

The page's last row and the diagnostics line `P25 B<good>/<bad> V<frames>/<bad> S<syncs> L E G N C D` (blocks, voice
frames and syncs first):

| | |
|--|--|
| L | the signal's level, keys 1 to 3: as the taps were fitted, 4 dB higher, 5 dB lower (less raw signal under live voice) |
| E | the decisions' mean square error x 100: 3 clean, over 30 most units fail |
| G | the signal against the taps' level x 100: 100 at L1, 158 at L2, 56 at L3 |
| N | the input's noise without a signal, rms, measured as the page opens. The signal is 45 x G in the same unit: it needs 10 times N or more |
| C | the processor's load in percent |
| D | times samples were dropped |
| T, V | the voice's tone and loudness (3.1) |
| after, live, host | voice after its call or live (3.1), and the seconds stored |
