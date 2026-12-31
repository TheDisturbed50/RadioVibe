<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->
# P25 receive tap: recordings and equalizer taps

Tools for the P25 monitor's receiver ([docs/spec/p25-monitor.md](../../docs/spec/p25-monitor.md) 2). Recordings stay out
of the repository.

1. Record: open Tools > P25 Monitor on a strong control channel, then
   `python3 tools/ha2_update.py --port COM5 --report-only --p25-capture` writes `p25_monitor.wav` to the report.
2. Fit: `python3 tools/p25cap/fit.py --taps boards/ha2/p25_taps.h --path tests/host/p25MonitorPath.h REC.wav ...`. Give
   several recordings: each is also scored with taps fitted without it. Record at
   level 1 (key 1): the taps' unit is that level's.
3. Refit on several transmitters: build the receiver below with `-DSYMBOLS -Icore/air` as `p25syms` (without
   `air_dfe.c`, which it includes), then `python3 tools/p25cap/refit.py --symbols ./p25syms --taps boards/ha2/p25_taps.h
   trunk=A.wav trunk=B.wav portable=C.wav`. It takes voice too, and starts from the taps in the tree.
4. `python3 tools/p25cap/cancel.py --header boards/ha2/p25_cancel.h REC.wav ...` makes the predictors that cancel the raw
   signal at the speaker.
5. Check a recording with the firmware's own receiver:

```
gcc -O2 -DCONFIG_P25_MONITOR=1 -Icore -Ihal -o p25live tools/p25cap/p25live.c core/air/air_dfe.c core/air/air_framer.c \
    core/p25/p25_unit.c core/p25/p25_rx.c core/p25/p25_tsbk.c core/fec/*.c -lm
./p25live REC.wav        # blocks with a good CRC
./p25live REC.wav 1200   # with noise added
```
