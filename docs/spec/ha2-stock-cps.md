<!-- SPDX-License-Identifier: MIT -->

# Ailunce HA2: the stock firmware's programming protocol and codeplug layout

What the factory CPS (RetevisCps 1.4.2, a .NET 8 single-file program) sends to an HA2 running the stock firmware,
and how it lays out the codeplug it reads. Taken from the CPS's own code: `CpsHelper.dll` (`RDTP_RRCP_ReadAndWrite`,
`Spec.HA2Cps`, `Spec.HA2.HA2ReadUtil`, `Spec.HA2.Model.HA2DataModel`, `Spec.HA2.Enum.*`) and `RetevisCps.Utils.dll`
(`CRCUtil`, `CommUtil`). `tools/ha2_stock_cps.py` reads a radio this way; `tools/ha2_import.py` takes its image or the
CPS's JSON export. Neither has been run against a radio yet.

## 1. Serial line

115200 baud, 8N1, no flow control, RTS on. The same programming cable as the vendor bootloader and RadioVibe's link;
the radio runs its normal firmware (not update mode).

## 2. Frames

All multi-byte numbers little endian.

| Bytes | Field |
| --- | --- |
| 0-3 | `RDTP` |
| 4-11 | `01 00 00 00 00 00 00 00` |
| 12-13 | Length: the body's bytes |
| 14.. | Body |
| then 2 | CRC-16/ARC (reflected polynomial 0x8005, table 0xA001, initial 0, no final XOR) over every byte before it, low byte first |
| then 1 | `FF` |

Bodies the CPS sends:

| Command | Body |
| --- | --- |
| Handshake (`GetHandshakeByRadioStr`) | `00 00 00 00 01 00`, the radio type `Ailunce HA2` zero padded to 32 bytes, then the read password (up to 9 bytes; none when unset) |
| Read (`GetStepReadStr`) | block type, `02`, `00 00`, `01 00`, page (2). Pages count from 1 |
| Write (`GetStepWirteStr`) | block type, `00`, page (2), page count (2), data |

Replies use the same framing: byte 14 is the block type, 15 a status (the CPS tests for 1 and 3), 16-17 the page,
18-19 the page count, and the data runs from byte 20 to the CRC. The CPS reads page 1 of each block, takes the page
count from that reply, and reads the rest in order.

## 3. Blocks and the image

The CPS reads every block type below, in this order, and puts each at its offset in a 130362-byte image; its saved
.bin (131002 bytes) appends a 640-byte commissioning block at 130362, headed `ABCD` (the factory power calibration the
stock firmware looks for). Whether the commissioning block can be read over this protocol isn't known yet.

| Block | Type | Offset |
| --- | --- | --- |
| radioHead | 0x02 | 0x00000 |
| radioInfo | 0x03 | 0x0000E |
| radioVer | 0x04 | 0x00052 |
| settingData | 0x06 | 0x0005C |
| zoneData | 0x07 | 0x000F4 |
| chData | 0x08 | 0x00A16 |
| vfoCHData | 0x09 | 0x0B218 |
| scanData | 0x0B | 0x0B298 |
| vfoScanData | 0x0C | 0x0C0BA |
| alarmData | 0x0D | 0x0C0FE |
| fMData | 0x0E | 0x0C200 |
| dTMFData | 0x0F | 0x0C802 |
| (nOAAData) | - | 0x0CB4C |
| aprsData | 0x26 | 0x0CC6E |
| gpsSettingData | 0x33 | 0x11812 |
| radioAliasData | 0x35 | 0x14038 |
| outFactoryData | 0x11 | 0x1EC1E |

Records (packed, no padding):

| Record | Layout |
| --- | --- |
| radioInfo (68) | model 32, hardware version 2, serial 16, lowest and highest frequency (u32 Hz each), sale territory u16, radio mode u8, 7 reserved |
| zoneData | count u16, 16 slot numbers u16, 16 zones of 144: name 14, channel count u16, 64 channel numbers u16 (the channels' numbers, 0-based) |
| chData | count u16, 1024 channel numbers u16, 1024 channels of 40 (below) |
| vfoCHData | count u16, 3 numbers u16, 3 channels of 40 |
| scanData | count u16, 16 numbers u16, 16 lists of 222: name 14, config u8, hang u8, channel count u8, TX channel u16, priority 1 u16, priority 2 u16, mode u8, 100 channels u16 |
| radioAliasData | count u16, 30 numbers u16, 30 aliases of 8 |

Channel (40 bytes):

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 14 | Name |
| 14 | 1 | Mode (0 analog) |
| 15 | 1 | Bits 7 power fixed, 6 bandwidth fixed, 5-4 tail elimination, 3-2 power (0 Low, 1 Middle, 2 High), 1-0 bandwidth (1 = 12.5 kHz, 3 = 25 kHz) |
| 16 | 4 | RX frequency, Hz |
| 20 | 4 | TX frequency, Hz |
| 24 | 2 | RX tone: byte 24 bits 7-6 the type (0 none, 1 CTCSS, 2 DCS, 3 inverted DCS), bit 5 a type code, bits 3-0 and byte 25 a 12-bit value: CTCSS in tenths of a hertz, DCS the code (its octal digits' value) |
| 26 | 1 | RX squelch mode |
| 27 | 2 | TX tone, as the RX tone |
| 29 | 1 | TX permission (0 always, 3 receive only) |
| 30 | 1 | Channel switches |
| 31 | 1 | Scrambler frequency |
| 32 | 1 | Offset index |
| 33 | 1 | Scan list |
| 34 | 1 | Alarm system |
| 35 | 1 | DTMF system |
| 36 | 4 | Offset frequency |

The sizes agree with the block offsets above (zones 2338 bytes, channels 43010, VFOs 128, scan lists 3618).

## 4. Open points

- The reply's magic and status values on a real radio (the tool prints every frame with `--verbose`).
- How the CPS ends a session (the radio may need a power cycle to leave programming mode).
- Whether the `ABCD` commissioning block (TX power calibration) can be read this way.
- Writing: the frame is known; nothing here writes yet.
