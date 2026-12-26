# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
# HA2 feature defaults (config/features.mk lists them all). Bring-up state: display, keys, knob, backlight, battery and
# the host link on the programming cable, FM receive and low-drive transmit on the BK4819 (radio_ha2.c). Settings and the
# codeplug are stored in the MCU's own flash (flash_ha2.c), so the open-firmware CPS works on the cable.
# The host link on the programming cable (debug link: screenshots, key injection, logs). The core ties it to USB by
# default; this radio's link is its UART (host_ha2.c)
CONFIG_HOSTLINK ?= y
CONFIG_DEBUGLINK ?= y
# RadioVibe's menus show only what the HA2 has (no dimmed DMR rows, no GPS or Bluetooth settings)
CONFIG_UI_HIDE_ABSENT ?= y
# The HA2 has no DMR modem
CONFIG_DMR ?= n
# 160x128 like the other 160x128 radios
CONFIG_FONT_XL ?= n
# The core's NAND storage: the HA2 has a 128 KB I2C EEPROM, no NAND
CONFIG_NAND_STORAGE ?= n
# What the radio's hardware can't do, one switch per line with the reason (tools/boards.py checks there is one;
# docs/build-config.md, "Unsupported, not written, unconfirmed")
BOARD_UNSUPPORTED += FONT_XL	# the 160x128 panel is too small for the large font (it is for 240 px and wider)
BOARD_UNSUPPORTED += FONT_BIG	# the 9x18 font is drawn only on panels 220 px and wider; this one is 160x128
BOARD_UNSUPPORTED += DMR	# no DMR modem: the BK4819 is an analog transceiver
BOARD_UNSUPPORTED += NAND_STORAGE	# no NAND: the data memory is a 128 KB I2C EEPROM
BOARD_UNSUPPORTED += USB	# the radio has no USB data port (its USB-C is charge only)
BOARD_UNSUPPORTED += VIBRATE	# no vibration motor
BOARD_UNSUPPORTED += AM_RX	# no air band receive path found in the stock firmware
BOARD_UNSUPPORTED += SPEAKER_SELECT	# the speaker mic's speaker is switched by its jack, not by the firmware
# What the hardware can do but this board's glue doesn't yet: off by default and in ci's maximal configuration
CONFIG_BT_PTT ?= n
BOARD_NOT_WRITTEN += BT_PTT	# the Bluetooth module (AT commands, "+IM_" events, USART2) has no glue yet
CONFIG_BCAST_FM ?= n
BOARD_NOT_WRITTEN += BCAST_FM	# a BK1080-like receiver on PA11 / PA12 (I2C), not confirmed or written
CONFIG_GPS ?= n
BOARD_NOT_WRITTEN += GPS	# the stock firmware has GNSS settings; whether a receiver is fitted, and where, isn't known
CONFIG_VOX ?= n
BOARD_NOT_WRITTEN += VOX	# no hal_power_t.mic_level yet
CONFIG_APRS ?= n
BOARD_NOT_WRITTEN += APRS	# the receive audio on PA6 and the transmit audio on PA5 (DAC) have no glue yet
BOARD_NOT_WRITTEN += APRS_RX	# needs the receive audio on PA6 (above)
BOARD_NOT_WRITTEN += GPS_SKY	# needs a GPS receiver's glue (above)
CONFIG_CPS_OPENFW ?= y
CONFIG_SATELLITE_TLE ?= n
BOARD_NOT_WRITTEN += SATELLITE_TLE	# the data area has no room left for a TLE store (flash_ha2.c)
BOARD_REQUIRED := FM
# No PCM path from the MCU to the speaker: beeps are the BK4819's tone generator (radio_ha2.c beep_tone)
BOARD_NO_PCM := y
