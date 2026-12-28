# HA2 P25 capture decode (bench)

The HA2's PA6 input loses the low end of the discriminator (about -50 dB at 100 Hz, -35 dB at 400 Hz in digital mode;
a board filter, not a BK4819 one: bringup 48 switched every receive filter off with no change). Linear equalizing can't
bring that back. A decision-feedback equalizer can: the lost lows are the high pass's long tail, postcursor ISI that the
past decisions predict.

- `dfe.py in.wav out.wav centre polarity NB NF lo hi`: NLMS DFE (NF fractionally spaced taps at 5 samples a symbol,
  NB feedback taps), trained on each frame's sync, decision directed elsewhere; writes the decisions as ideal C4FM.
  centre: the sample of a frame's first sync symbol (the matched sync peak + 30); polarity -1 for FM mode
- `p25wav.c`: the WAV through RadioFoundry's soft modem, framer and P25 receiver, with each TSBK's CRC

Elmendorf R1 (154.650, NAC 0x143) at -36 dBm, 2026-12-28: digital mode 30 of 33 TSBKs with a good CRC, FM -12 dB 27 of 30
