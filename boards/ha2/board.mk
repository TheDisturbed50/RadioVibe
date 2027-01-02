# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioVibe Authors
# Ailunce (Retevis) HA2 (handheld): Artery AT32F403AVGT7 (Cortex-M4F, 1 MB flash, 224 KB SRAM as the stock firmware
# sets it up), one BK4819 (direct conversion), ST7735S 160x128 on SPI4, a 128 KB I2C EEPROM (bit-banged, PB14 / PB15),
# a Bluetooth module on USART2. No DMR. The PC link is the programming cable on USART1 (PA9 / PA10)
PLATFORM   := at32f403a
MCU        := at32f403a
# The vendor bootloader holds 0x08000000..0x08003FFF and starts the application at 0x08004000; its update mode
# (PTT + PF1 at power-on, YMODEM on the cable: tools/ha2_ymodem.py) writes the image there and never itself
APP_BASE   := 0x08004000
BOARD_DIRS := boards/ha2 drivers/display/st7735 drivers/input/quadrature drivers/rf/rfbus drivers/rf/bk4819 drivers/rf/subaudio \
              platform/at32f403a/gps_uart drivers/gps/nmea_line drivers/gps/gps_rx drivers/bluetooth drivers/bluetooth/cmd_im \
              drivers/bcast/rda5807m drivers/bus/i2c_gpio
# The 160x128 panel in 16 colors: the 4 bpp frame buffer is 10240 B and 128 rows (as the other 160x128 radios)
# The GNSS receiver talks at 115200: 11.5 bytes/ms, so its receive ring holds 90 ms (drivers/gps/gps_rx/gps_rx.h)
MCU_DEFS   += -DGPS_RX_RING=1024u
MCU_DEFS   += -DGFX_INDEXED=1 -DGFX_FB_BYTES=10240u -DGFX_MAX_ROWS=128u
# The storage at the top of the flash (flash_ha2.c, since bringup 33): said in the features on the debug link, so the
# web tool writes an image past 0x08050000 only to a radio that has moved its storage out of the way
HA2_FEAT_WIDE := WIDE_TX,
MCU_DEFS   += -DBOARD_FEATURES='"STORE_TOP,POWER_ULTRA,UHF_SQL,$(if $(filter 1,$(HA2_WIDE_TX)),$(HA2_FEAT_WIDE))"'
# The RTOS heap (task stacks): 2 KB over the platform's 24 for the radio task with the P25 monitor
MCU_DEFS   += -DconfigTOTAL_HEAP_SIZE=26624
# Bring-up: the boot report on the panel before the splash (bootreport_ha2.c): the reset flags and the kept crash record
HA2_BOOT_REPORT ?= 1
MCU_DEFS   += -DHA2_BOOT_REPORT=$(HA2_BOOT_REPORT)
# Transmit on the stock firmware's wide table (136-174 and 400-480 MHz, stock 0x08041038), said as WIDE_TX in the debug
# link's features: the default. HA2_WIDE_TX=0 builds the amateur-band image (2 m, 1.25 m and 70 cm transmit only)
HA2_WIDE_TX ?= 1
MCU_DEFS   += -DHA2_WIDE_TX=$(HA2_WIDE_TX)
