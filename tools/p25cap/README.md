<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->
# P25 receive tap: recordings and equalizer taps

Tools for the P25 monitor's receiver ([docs/spec/p25-monitor.md](../../docs/spec/p25-monitor.md) 2). Recordings stay out
of the repository.

1. Record: open Tools > P25 Monitor on a strong control channel, then
   `python3 tools/ha2_update.py --port COM5 --report-only --p25-capture` writes `p25_monitor.wav` to the report.
2. Fit: `python3 tools/p25cap/fit.py --taps boards/ha2/p25_taps.h --path tests/host/p25MonitorPath.h REC.wav ...`. Give
   several recordings: each is also scored with taps fitted without it. Recordings from the monitor are 10 dB lower than
   those the first taps were fitted on, so `P25_AF_LEVEL` in `boards/ha2/radio_ha2.c` becomes 1 with taps from them.
3. Check a recording with the firmware's own receiver:

```
gcc -O2 -DCONFIG_P25_MONITOR=1 -Icore -Ihal -o p25live tools/p25cap/p25live.c core/air/air_dfe.c core/air/air_framer.c \
    core/p25/p25_unit.c core/p25/p25_rx.c core/p25/p25_tsbk.c core/fec/*.c -lm
./p25live REC.wav        # blocks with a good CRC
./p25live REC.wav 1200   # with noise added
```
