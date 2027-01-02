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
# The LCD font choice (Settings > Display > Font)
CONFIG_FONT_LCD ?= y
# ...and a Custom one, loaded with the codeplug editor
CONFIG_FONT_CUSTOM ?= y
# A solid color or a picture behind the screens (Settings > Display > Background)
CONFIG_BACKDROP ?= y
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
BOARD_UNSUPPORTED += SPEAKER_SELECT	# the speaker mic's speaker is switched by its jack, not by the firmware
# What the hardware can do but this board's glue doesn't yet: off by default and in ci's maximal configuration
# The Bluetooth module on USART2 with its supply on PB4 (bt_ha2.c), "+IM_" dialect (drivers/bluetooth/cmd_im): PTT
# buttons and headsets' buttons; its raw log and an AT line from the debug link (BT_HOSTLINK, the bring-up)
CONFIG_BT ?= y
CONFIG_BT_AUDIO ?= y	# untested on the air (bringup 86): AT+BT_CALL opens a headset's audio, as stock
CONFIG_BT_HOSTLINK ?= y
CONFIG_BT01 ?= n
BOARD_UNSUPPORTED += BT01	# Anytone's speaker microphone protocol; this module speaks another dialect
# Broadcast FM: an RDA5807-class tuner on PA11 / PA12 (bcast_ha2.c), from the stock firmware's FM driver
CONFIG_BCAST_FM ?= y
CONFIG_SPECTRUM ?= y
CONFIG_BATT_LOG ?= y
CONFIG_WX_ALERT ?= y
CONFIG_IDLE_SLEEP ?= y
CONFIG_RX_AUDIO ?= y
CONFIG_ACTIVITY_LOG ?= y
CONFIG_FOXHUNT ?= y
# The GNSS receiver on USART1 with its supply on PA8 (gps_ha2.c), found from the stock firmware; detected at start
CONFIG_GPS ?= y
CONFIG_VOX ?= n
BOARD_NOT_WRITTEN += VOX	# no hal_power_t.mic_level yet
# APRS: AFSK sent with the BK4819's tone generator, received from PA6's audio (radio_ha2.c), the position from the GPS
CONFIG_APRS ?= y
# English menus only: the Spanish catalog took 23.6 KB of the application's flash
CONFIG_LANG_ES ?= n
CONFIG_CPS_OPENFW ?= y
# Satellite tracking: its TLE store is the 12 KB at area 0x1A000, between the journal and the format mark (flash_ha2.c)
CONFIG_SATELLITE_TLE ?= y
# The air band in AM (radio_ha2.c rx_am): stock receives 108-136 MHz in AM (0x08031156, 0x0800A4BE)
CONFIG_AM_RX ?= y
BOARD_REQUIRED := FM
# No PCM path from the MCU to the speaker: beeps are the BK4819's tone generator (radio_ha2.c beep_tone)
BOARD_NO_PCM := y
