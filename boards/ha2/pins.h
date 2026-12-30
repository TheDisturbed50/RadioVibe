// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Ailunce (Retevis) HA2 pin map: AT32F403AVGT7. Each line says where the fact comes from: the stock V1.00.07.007
// image (its GPIO set-up, read statically), or the bring-up probes on a radio (PROBE1-PROBE7, 2026-12-25). Pin names
// are the part's (PA0 ..); the platform's GPIO, timer and USART names count from 0 as the GD32 parts do (its USART0
// is the part's USART1, TIMER1 its TMR2).
#ifndef HA2_PINS_H
#define HA2_PINS_H

#include "mcu_io.h"

// ST7735S 160x128 on the part's SPI4, remapped (stock SPI4_GMUX_0001: SCK PE11, MOSI PE14), with CS, D/C and reset
// on GPIO (stock 0x080A5F9C; the probes drew with this)
#define PIN_LCD_SCK		GPIOE, MCU_PIN(11)
#define PIN_LCD_MOSI		GPIOE, MCU_PIN(14)
#define PIN_LCD_CS		GPIOE, MCU_PIN(12)
#define PIN_LCD_DC		GPIOE, MCU_PIN(13)	// high = data
#define PIN_LCD_RESET		GPIOE, MCU_PIN(10)
// Backlight: PWM on PA2, the part's TMR2 channel 3, active high (stock 0x0803EBB0; PROBE4 lit the screen with it)
#define PIN_BACKLIGHT		GPIOA, MCU_PIN(2)

// BK4819 on its 3-wire bus (stock register writer 0x08064B80)
#define PIN_RF_SCK		GPIOD, MCU_PIN(0)
#define PIN_RF_SDATA		GPIOD, MCU_PIN(1)
#define PIN_RF_SCN		GPIOD, MCU_PIN(2)

// Front end (stock 0x08039DD8 / 0x08039E1A): one receive path and one transmit path, by band. Receive splits at
// 270 MHz; transmit at 174 MHz / 270 MHz (0x08016DC0). High = on
#define PIN_RX_UHF		GPIOB, MCU_PIN(3)
#define PIN_RX_VHF		GPIOB, MCU_PIN(5)
#define PIN_TX_UHF		GPIOE, MCU_PIN(0)
#define PIN_TX_VHF		GPIOE, MCU_PIN(1)

// Speaker amplifiers (stock SPK_Control, 0x0803E018): the radio's own, a speaker microphone's. High = on, one at a time
#define PIN_SPK_INTERNAL	GPIOC, MCU_PIN(10)
#define PIN_SPK_MIC		GPIOB, MCU_PIN(8)
#define PIN_LED_GREEN		GPIOB, MCU_PIN(7)	// status light (stock 0x08029AFC index 0), high = lit
#define PIN_LED_RED		GPIOB, MCU_PIN(6)	// status light (stock 0x08029AFC index 2), high = lit
#define PIN_TX_POWER		GPIOA, MCU_PIN(4)	// DAC 1: the PA drive ("Drv TxPwr: duty", stock 0x08016EC8)
#define PIN_EE_SDA		GPIOB, MCU_PIN(14)	// the stock EEPROM's I2C (stock 0x08017110), open drain
#define PIN_EE_SCL		GPIOB, MCU_PIN(15)
#define PIN_MIC_ON		GPIOC, MCU_PIN(3)	// the radio's own microphone (stock "MICMUTE", 0x0802B080): high = live; a speaker mic's is always in
#define PIN_BEEP		GPIOA, MCU_PIN(1)	// key beeps: TMR5 channel 2 PWM into the amplifier (stock 0x0803ECAC)
#define PIN_PSAVE		GPIOC, MCU_PIN(12)	// the stock power save line ("Psave:ON"), low in use

// Keypad: a 4x4 matrix scanned in both directions (stock 0x0802AA98, pin tables in its start-up data; PROBE6)
#define KP_A0			GPIOE, MCU_PIN(9)
#define KP_A1			GPIOE, MCU_PIN(8)
#define KP_A2			GPIOE, MCU_PIN(7)
#define KP_A3			GPIOB, MCU_PIN(2)
#define KP_B0			GPIOB, MCU_PIN(1)
#define KP_B1			GPIOB, MCU_PIN(0)
#define KP_B2			GPIOC, MCU_PIN(5)
#define KP_B3			GPIOC, MCU_PIN(4)
// Direct keys, low when pressed, pull-ups (stock 0x08026314; PROBE6). The speaker mic's PTT is on PD8 too (PROBE7)
#define PIN_KEY_PTT		GPIOD, MCU_PIN(8)
#define PIN_KEY_SK1		GPIOD, MCU_PIN(9)
#define PIN_KEY_SK2		GPIOD, MCU_PIN(10)
#define PIN_KEY_TK		GPIOE, MCU_PIN(4)	// the orange alert key on top
// Channel knob: quadrature encoder, half a cycle per click (stock EXINT2 / EXINT3, decoder 0x0801901C; PROBE7:
// clockwise moves PE2 first)
#define PIN_ENC_A		GPIOE, MCU_PIN(2)
#define PIN_ENC_B		GPIOE, MCU_PIN(3)
// Speaker mic or headset plugged in: low (PROBE7). A floating input in stock: the jack pulls it
#define PIN_MIC_DETECT		GPIOB, MCU_PIN(9)

// Power: battery on PC0 (ADC channel 10), the charger's input on PC1 (channel 11), the charger's status on PC2
// (stock 0x08024328, 0x0800EC9C; PROBE7)
#define PIN_BATTERY		GPIOC, MCU_PIN(0)
#define ADC_CH_BATTERY		10u
#define PIN_CHARGER_IN		GPIOC, MCU_PIN(1)
#define ADC_CH_CHARGER		11u
#define PIN_CHARGE_STATUS	GPIOC, MCU_PIN(2)
// The power knob's switch, read back (stock "sleep pin", 0x080254B4): low = on. With the knob off the charger still
// powers the MCU; the stock firmware then sits in a dark charge-only loop (0x08025036) until the knob comes on
#define PIN_POWER_KNOB		GPIOC, MCU_PIN(11)
// The GNSS receiver: its supply on PA8 (stock 0x08023060, high = on, switched with USART1 in 0x08046AA6 / 0x0802DA1E),
// its NMEA on USART1 (the platform's USART0) RX PA10 / TX PA9 at 115200 (0x0801CDD8 called with 0x1C200; parser
// 0x0801CE90 on '$' with the *checksum, GGA and RMC 0x080A30A4 / 0x080A3160). Earlier notes took PA8 for Bluetooth
#define PIN_GPS_POWER		GPIOA, MCU_PIN(8)
#define PIN_GPS_RX		GPIOA, MCU_PIN(10)
#define PIN_GPS_TX		GPIOA, MCU_PIN(9)
// The Bluetooth module: its supply on PB4 (stock 0x0800B678, high = on; Settings > Bluetooth, low after the board set-up
// 0x08024FC8), its AT commands on USART2 remapped to PD5 (TX) / PD6 (RX), 115200 (stock 0x0800CC60, called from
// 0x0802468C)
#define PIN_BT_POWER		GPIOB, MCU_PIN(4)
#define PIN_BT_TX		GPIOD, MCU_PIN(5)
#define PIN_BT_RX		GPIOD, MCU_PIN(6)
// The broadcast FM tuner (bcast_ha2.c): an RDA5807-class chip on a bit-banged I2C pair, SCL PA11 / SDA PA12 (the
// stock firmware's second I2C bus, its FM driver at 0x08032168). The part's USB pins: the radio's USB-C is charge only
#define PIN_FM_SCL		GPIOA, MCU_PIN(11)
#define PIN_FM_SDA		GPIOA, MCU_PIN(12)
// The tuner's supply: PA15 high = on (stock 0x0801B60C, through its hardware control table 0x08023C24; low at start-up
// and in its power-down path 0x080166A2). A JTAG pin: free once mcu_jtag_release has run (board.c)
#define PIN_FM_POWER		GPIOA, MCU_PIN(15)

// The programming cable: the part's USART3 on PB10 (TX) / PB11 (RX), 115200 8N1, as the stock CPS uses it
#define PIN_HOST_TX		GPIOB, MCU_PIN(10)	// USART3 (platform USART2), the programming cable
#define PIN_HOST_RX		GPIOB, MCU_PIN(11)

#endif
