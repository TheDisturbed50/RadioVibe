<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioVibe Authors -->

# AT32F403A flash stub

A small RAM monitor that installs, checks and backs up the internal flash of an AT32F403A radio behind a vendor
bootloader (the Ailunce HA2), loaded by the running firmware over the debug link and entered with no power cycle. It
is the GD32F30x stub ([stub-gd32f30x.md](stub-gd32f30x.md)) with a UART link in place of USB, and it speaks the same
protocol through the same engine (`stub/common/stubeng.c`).

| Part | Where |
|---|---|
| Firmware side: staging in the frame buffer, quiesce, copy, jump | `core/stubentry`, `platform/at32f403a/stub_entry.c`, `hal_system_t.enter_stub_staged / stub_run_addr / stub_image_ok` |
| The stub | `stub/at32f403a/` (`make -C stub/at32f403a` writes `build/stub-at32f403a/a4stub.bin`, about 4.4 KB) |
| Host tool | `stub/f4stub.py` target `at32f403a` (through `stub/stubtool.py`); `tools/ha2_update.py` wraps an install and a report |
| Host test | `tests/host/a4stubSim.c` with `f4stub_wire_check.py --a4`: the host tool against the real engine and record check |

Status: host tested, and in use on the HA2 for updates with no key combination since bringup 15b. The registry still
says `tested = false` (the HA2's `[flash.stub]`), because no bring-up record covers the stub.

## 1. Differences from the GD32F30x stub

| | GD32F30x stub | AT32F403A stub |
|---|---|---|
| Name in HELLO, magic | `GDSTUB`, `0x47445342` | `A4STUB`, `0x41345342` ('A4SB'); image header `A4SH` |
| Link | USBD core (adopt or enumerate again) | the firmware's host link USART, polled at the rate the firmware set; its index in entry r0 bits 8-15 (`at32a_stub_uart`, weak, 0 = USART0). HELLO flag 0x01: the link was kept |
| Erase | 2 KB pages in bank 0, 4 KB in bank 1 | 2 KB sectors in both banks: two per 4 KB logical sector; a sector already blank is skipped |
| Program | 32-bit words | halfwords (the unit `boards/ha2/flash_ha2.c` uses on the radio), each read back |
| SPI NAND | layout 2 | none: the record is layout 1 only (board id, layout, 0, the bootloader's end) |
| PEEK | SRAM to 96 KB | SRAM to 224 KB |

## 2. Entry

As the GD32F30x stub (section 3 there): the image is staged in the frame buffer, checked (header, feed flag with the
watchdog running), `board_rf_safe()`, the watchdog stretched (`at32a_watchdog_stretch`), interrupts masked, every DMA
channel stopped (the host link's receive DMA among them), the image copied to 0x20000000 and entered. The stub turns
off the USART's DMA requests and interrupt enables, clears any overrun and polls the data register. The protocol is
request and reply, so nothing arrives while the stub erases or programs.

## 3. Safety

The engine never erases or programs below the record's application base (the HA2's 16 KB vendor bootloader) and holds
the application's first word back until everything else verifies. The host refuses the board's `[[flash.protect]]`
regions before sending: on the HA2 the bootloader and the settings and codeplug storage from 0x080B5000 (the top 300 KB, since bringup 33; 0x08050000 before). The vendor
bootloader's update mode (PTT + side key 1 at power-on, `tools/ha2_ymodem.py`) stays the way back after an install cut
short with the radio switched off; while the radio is on, the same command again attaches to the stub and carries on.
