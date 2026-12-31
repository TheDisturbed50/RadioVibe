<!-- SPDX-License-Identifier: MIT -->

# The battery log

`CONFIG_BATT_LOG` (on where a board's flash map has the area: [feature-matrix.md](../feature-matrix.md)). `core/power/battlog.c` keeps a sample of the battery every 15 minutes in the
board's flash, so a charge or a drain test can be read afterwards on the radio (Settings > Power saving > Battery
log, `core/ui/ui_battlog.c`) or over the debug link (the web Debug page, `site/radiovibe/debuglink.js` `battlog`).
User guide: [16-battery-and-power.md](../user/16-battery-and-power.md).

## 1. When a sample is taken

The housekeeping task (`core/app/app.c`) calls `battlog_second` once a second with the time since power-on. It counts
the second (transmitting: `radio_get_state() == RS_TX`; receiving: `RS_RX`; backlight: `ui_backlight() != 0`) and
takes a sample at 60 s, then on every 15-minute mark of the uptime. `power_off` takes a last one (`BATTLOG_F_OFF`)
after the settings are flushed, before the latch drops. The first sample of each power-on has `BATTLOG_F_BOOT`.

## 2. The area

`hal_flash_map_t.battlog_addr` / `battlog_size`: two erase units (4 KB each), placed by the board's
flash map (its `flash_*.c`). Each unit:

| Offset | Size | Field |
| --- | --- | --- |
| 0 | u32 | magic 0x31474C42 ("BLG1") |
| 4 | u32 | sequence: the newer unit has the higher one, the units go 1, 2, 3, ... |
| 8 | u16 | record size, 12 |
| 10 | u16 | interval in minutes, 15 |
| 12 | 4 | 0xFF |
| 16 | 12 × 340 | the records, in order; the first all-0xFF one ends them |

A full unit makes the other one erased and started with the next sequence. A reader takes the newer unit's records
after the older's, and the older's only when its sequence is one less (a unit left from before a clear is skipped).
So the log holds 340 to 680 samples (85 to 170 hours). Hold 0 on the radio's page erases both units.

## 3. The record

Little-endian, 12 bytes:

| Offset | Size | Field |
| --- | --- | --- |
| 0 | u16 | battery mV (`hal_power_t.battery_mv`) |
| 2 | u8 | battery % (0xFF unknown) |
| 3 | u8 | flags: bit 0 charging, 1 full (on the charger), 2 first since power-on, 3 at power-off, 4 Bluetooth on, 5 GPS on, 6 battery saver on |
| 4 | u16 | seconds transmitting since the sample before (since power-on for the first) |
| 6 | u16 | seconds with the squelch open |
| 8 | u16 | seconds with the backlight on |
| 10 | u16 | minutes since power-on |

## 4. The drain rate

`battlog_rate` (and the Debug page's `drainRate`): from the newest sample back, over consecutive pairs while neither is
on the charger, leaving out a pair whose newer sample has `BATTLOG_F_BOOT` (the time the radio was off is unknown),
until a day is covered. The percent lost over the minutes covered gives tenths of a percent an hour; under 30
minutes gives none. The radio's page divides the latest percent by it for the time left.

## 5. Reading it over the debug link

STORAGE INFO ([debuglink.md](debuglink.md)) ends with the area's address and size; STORAGE READ reads inside it
(`storage_debug_read_allowed`). The Debug page reads both units in 1000-byte pieces, decodes them as above, draws
the percent and saves a CSV: `sample,minutes_on,battery_mv,battery_pct,tx_s,rx_s,backlight_s,flags`.
