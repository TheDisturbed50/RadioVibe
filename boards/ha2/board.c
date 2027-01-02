// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Ailunce (Retevis) HA2: the board descriptor, its keys and its start-up.
//
// Bring-up stage (docs/dev/adding-a-radio.md, bring-up order 1-5): the display, keys, knob, backlight, battery and
// the host port on the programming cable run, and the BK4819 receives FM with the stock set-ups (radio_ha2.c); it
// transmits FM at the low drive on the amateur bands. Settings and the codeplug are kept in the MCU's own flash above the application (flash_ha2.c); the
// 128 KB EEPROM with the stock codeplug is never touched. Every band is receive only.
#include "board.h"
#include "config.h"
#include "ha2.h"
#include "pins.h"
#include "mcu_io.h"
#if CONFIG_BT
#include "bluetooth/bt_dev.h"
#endif
#if CONFIG_BCAST_FM
#include "bcast/rda5807m/rda5807m_hal.h"
#endif
#include "hal_time.h"
#include "hal_watchdog.h"
#include "input/keyassign.h"
#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#if CONFIG_GPS
#include "gps_uart/gps_uart.h"
#endif

// The HA2's ranges (Ailunce's specification: 136-174 and 400-520 MHz). Transmit on the 2 m and 70 cm amateur bands
// only (radio_ha2.c checks the same); the rest receives only. The wide-transmit build (HA2_WIDE_TX) uses the stock
// firmware's wide table instead: 136-174 and 400-480 MHz. Both add the 1.25 m amateur band, 222-225 MHz, receive and
// transmit, for radios their owners have modified for it: the factory calibration has five points there and the stock
// firmware sets the chip's PA by it, but a stock HA2's filters are for 2 m and 70 cm (docs/radiovibe/1.25m-band.md)
#if CONFIG_AM_RX
#define HA2_CAP_AM	CAP_AM_RX
#else
#define HA2_CAP_AM	0
#endif
#if CONFIG_BCAST_FM
#define HA2_CAP_BCAST	CAP_BCAST_FM
// The broadcast band on the RDA5807-class tuner (bcast_ha2.c, airband-and-broadcast.md 4), receive only, below the
// air band
#define HA2_BCAST_BAND	{ 65000000, 107999999, false },
#else
#define HA2_CAP_BCAST	0
#define HA2_BCAST_BAND
#endif
// The air band, 108-136 MHz, receive only and in AM (radio_ha2.c rx_am), as stock: first in both tables
#if CONFIG_AM_RX
#define HA2_AIR_BAND	{ 108000000, 135999999, false },
#else
#define HA2_AIR_BAND
#endif
#if HA2_WIDE_TX
static const band_t bands[] = {
	HA2_BCAST_BAND
	HA2_AIR_BAND
	{ 136000000, 174000000, true },
	{ 222000000, 225000000, true },
	{ 400000000, 480000000, true },
	{ 480000001, 520000000, false },
};
#else
static const band_t bands[] = {
	HA2_BCAST_BAND
	HA2_AIR_BAND
	{ 136000000, 143999999, false },
	{ 144000000, 148000000, true },
	{ 148000001, 174000000, false },
	{ 222000000, 225000000, true },
	{ 400000000, 419999999, false },
	{ 420000000, 450000000, true },
	{ 450000001, 520000000, false },
};
#endif

// The AT32F403A's 1 MB: the vendor bootloader (16 KB, never written), the firmware's room (the linker script's), then
// RadioVibe's storage, the top 300 KB (flash_ha2.c DATA_BASE)
static const board_flash_layout_t ha2_flash_layout = { 0x08000000u, 0x08004000u, 0x080B5000u, 0x08100000u };

// Ailunce's power levels for the HA2 (low, middle, high, ultra), driven from the factory calibration (powercal_ha2.c)
static const char *const power_names[] = { "L", "M", "H", "UH" };	// UH: stock's Ultra High, scaled

#if CONFIG_DMR_EMERGENCY
#define TK_ACTION	ACT_EMERGENCY
#define TK_DEFAULTS	KEYFN_EMERGENCY, KEYFN_EMERGENCY
#else
#define TK_ACTION	ACT_USER_3
#define TK_DEFAULTS	KEYFN_POWER, KEYFN_NONE
#endif

// The five key rules (docs/ux/principles.md): MENU is Ok, EXIT is Back, the arrows move (and repeat), * is Quick and #
// the context menu (and send their DTMF digits while PTT is held), the digits type. Side key 1 is Monitor, side key 2
// and the alert key are assignable (side_keys below)
static const keymap_entry_t keymap[] = {
	{ KEY_MENU, ACT_SELECT, ACT_SELECT, false, false, 0 },
	{ KEY_EXIT, ACT_BACK, ACT_BACK, false, false, 0 },
	{ KEY_UP, ACT_NAV_UP, ACT_NAV_UP, false, true, 0 },
	{ KEY_DOWN, ACT_NAV_DOWN, ACT_NAV_DOWN, false, true, 0 },
	{ KEY_STAR, ACT_QUICK, ACT_QUICK, false, false, '*' },
	{ KEY_HASH, ACT_CONTEXT, ACT_CONTEXT, false, false, '#' },
	{ KEY_0, ACT_DIGIT_0, ACT_DIGIT_0, false, false, 0 },
	{ KEY_1, ACT_DIGIT_1, ACT_DIGIT_1, false, false, 0 },
	{ KEY_2, ACT_DIGIT_2, ACT_DIGIT_2, false, false, 0 },
	{ KEY_3, ACT_DIGIT_3, ACT_DIGIT_3, false, false, 0 },
	{ KEY_4, ACT_DIGIT_4, ACT_DIGIT_4, false, false, 0 },
	{ KEY_5, ACT_DIGIT_5, ACT_DIGIT_5, false, false, 0 },
	{ KEY_6, ACT_DIGIT_6, ACT_DIGIT_6, false, false, 0 },
	{ KEY_7, ACT_DIGIT_7, ACT_DIGIT_7, false, false, 0 },
	{ KEY_8, ACT_DIGIT_8, ACT_DIGIT_8, false, false, 0 },
	{ KEY_9, ACT_DIGIT_9, ACT_DIGIT_9, false, false, 0 },
	{ KEY_PTT, ACT_PTT, ACT_PTT, true, false, 0 },
	{ KEY_SK1, ACT_MONITOR, ACT_MONITOR, true, false, 0 },
	{ KEY_SK2, ACT_USER_1, ACT_USER_2, false, false, 0 },
	{ KEY_TK, TK_ACTION, TK_ACTION, false, false, 0 },
};

static const uint8_t side_keys[] = { KEY_SK1, KEY_SK2, KEY_TK };
// What the key map above does with each, press and long press, as Settings names it: SK1 the monitor, SK2 the previous
// zone and dual watch (ACT_USER_1 / _2 on Home), TK the power level
static const uint8_t side_key_defaults[] = { KEYFN_MONITOR, KEYFN_MONITOR, KEYFN_ZONE_DOWN, KEYFN_DUAL_WATCH, TK_DEFAULTS };
static const char *const side_key_names[] = { "SK1", "SK2", "TK" };
// Keys the menus need, programmable on Home (keyassign.h): the arrows and EXIT press and hold; MENU, * and # their
// hold only (their press opens the menu, the quick tiles and the context menu)
static const uint8_t home_keys[] = { KEY_UP, KEY_DOWN, KEY_EXIT, KEY_MENU, KEY_STAR, KEY_HASH };
static const char *const home_key_names[] = { "Up", "Down", "Exit", "Menu", "*", "#" };

// The quick menu (*): in place of the built-in Monitor (Monitor has SK1), VOX (none on this radio) and Brightness
// (Settings > Display), Bluetooth, GPS and the battery saver, in every mode. UI_QFN_* (core/ui/ui_screens.h)
static const uint8_t quick_tiles[9] = { 0, 0, 0, 0, 10 /* Bluetooth */, 11 /* GPS */, 0, 0, 12 /* Battery saver */ };

const board_t board = {
	.name = "HA2",
#if CONFIG_GPS
	.caps = CAP_KEYPAD | CAP_ENCODER | CAP_VOLUME_POT | CAP_GPS | CAP_BEEP_NOT_IN_FM_TX | HA2_CAP_AM | HA2_CAP_BCAST,	// the GNSS receiver, said only once it is heard
#else
	.caps = CAP_KEYPAD | CAP_ENCODER | CAP_VOLUME_POT | CAP_BEEP_NOT_IN_FM_TX | HA2_CAP_AM | HA2_CAP_BCAST,
#endif
	.bands = bands,
	.band_count = sizeof(bands) / sizeof(bands[0]),
	.power_count = sizeof(power_names) / sizeof(power_names[0]),
	.power_names = power_names,
	.power_default = 2,		// High
	.power_default_levels = 3,	// Ultra High only where a channel or the quick tile asks for it
	.power_cycle_all = true,	// the quick tile steps through all four, Ultra included
	.quick_tiles = quick_tiles,
	.display = &ha2_display,
	.input = &ha2_input,
	.keymap = keymap,
	.keymap_len = sizeof(keymap) / sizeof(keymap[0]),
	.side_keys = side_keys,
	.side_key_names = side_key_names,
	.side_key_count = sizeof(side_keys),
	.side_key_defaults = side_key_defaults,
	.home_keys = home_keys,
	.home_key_names = home_key_names,
	.home_key_count = sizeof(home_keys),
	.home_keys_hold_only = 0x38u,	// Menu, *, #
	.quick_label = "*",
	.context_label = "#",
	.ok_label = "Menu",	// the select key is printed MENU: the hints' "OK" names it
	.chip_reg = ha2_chip_reg,	// the BK4819's registers, read only (the squelch log)
	.lock_label = "#",
	.radio = &ha2_radio,
	.power = &ha2_power,
	.flash_layout = &ha2_flash_layout,
#if CONFIG_BCAST_FM
	.bcast = &rda5807m_hal,	// the broadcast FM tuner on PA11 / PA12 (bcast_ha2.c)
#endif
#if CONFIG_BT
	.bt = &bt_dev_hal,	// the Bluetooth module on USART2 (bt_ha2.c)
	.bt_host_keep = true,	// its data link carries KISS frames alone
#endif
#if CONFIG_APRS_AFSK
	.afsk = &ha2_afsk,	// APRS: the BK4819's tone generator, PA6's receive audio (radio_ha2.c)
#endif
#if CONFIG_P25_MONITOR
	.p25tap = &ha2_p25tap,	// PA6's discriminator audio and the beep's PWM as the voice's speaker (radio_ha2.c)
#endif
#if CONFIG_GPS
	.gps = &mcu_gps,	// the GNSS receiver on USART1 (gps_ha2.c); present once it has been heard
#endif
	.flash = &ha2_flash,
	.host_port = &ha2_host_uart,
	.system = &mcu_system,
#if CONFIG_DIAG
	.diag_line = ha2_diag_line,
	.boot_busy = ha2_boot_busy,
	.diag_reset = ha2_diag_reset,
#endif
	// 2-cell Li-ion: about 10 % and 0 % on power_ha2.c's 6.8-8.3 V scale
	.battery_low_mv = 6950,
	.battery_critical_mv = 6800,
};

#define CRYSTAL_HZ	8000000u
#define CORE_HZ		72000000u	// the stock firmware's clock (HEXT x 9; stock 0x080A7E78)

// The stock firmware's power-on output levels (its GPIO set-up, 0x08016348): every output low but PD12 (the receive
// side of the PD4 / PD12 pair), then PB4 low (0x08024FC8). Among them are the transmitter's, the PA's and the RF
// switches' controls (which line is which isn't known yet), so this is the safe state: nothing keyed. PA2 is the
// backlight (power_ha2.c sets it up) and PA8 the Bluetooth module's supply, held off
void ha2_rf_safe(void)
{
	mcu_pin_force(GPIOE, MCU_PIN(0) | MCU_PIN(1) | MCU_PIN(15), false);
	mcu_pin_force(GPIOB, MCU_PIN(3) | MCU_PIN(4) | MCU_PIN(5) | MCU_PIN(6) | MCU_PIN(7) | MCU_PIN(8), false);
	mcu_pin_force(GPIOC, MCU_PIN(3) | MCU_PIN(7) | MCU_PIN(10) | MCU_PIN(12), false);
	mcu_pin_force(GPIOD, MCU_PIN(4), false);
	mcu_pin_force(GPIOD, MCU_PIN(12), true);
	mcu_pin_force(GPIOA, MCU_PIN(1) | MCU_PIN(4) | MCU_PIN(5) | MCU_PIN(7) | MCU_PIN(8) | MCU_PIN(15), false);
}

void board_rf_safe(void)
{
	ha2_rf_safe();
#if HA2_BOOT_REPORT
	static bool captured;	// main() calls this first, before the core clears the reset flags
	if (!captured) {
		captured = true;
		ha2_boot_report_capture();
	}
#endif
}

void board_early_init(void)
{
	mcu_clock_init(CRYSTAL_HZ, CORE_HZ);
	mcu_jtag_release();	// SWD stays; PA15, PB3 and PB4 become GPIO, as in stock
	ha2_rf_safe();		// again, now that the JTAG pins are free
}

static void import_progress(unsigned done, unsigned total)
{
	char line[24];
	snprintf(line, sizeof line, "  %u / %u   ", done, total);
	ha2_display_text(8, line, 0xFFFFu);
}

// Under the boot splash, once (the UI task, after the codeplug is up): the alert key held at power-on offers the stock
// codeplug import; held 2 s more it runs (stockimport_ha2.c), let go it doesn't
bool ha2_boot_busy(void)
{
	static bool done;
	if (done) {
		return false;
	}
	done = true;
	if (mcu_pin_read(PIN_KEY_TK)) {
		return false;		// active low: not held
	}
	uint16_t channels = 0;
	if (!ha2_stock_present(&channels)) {
		ha2_display_text(4, " Stock codeplug not found", 0xF800u);
		vTaskDelay(pdMS_TO_TICKS(2000));
		return false;
	}
	char line[32];
	ha2_display_text(3, " Import stock codeplug?", 0xFFE0u);
	snprintf(line, sizeof line, " %u channels, replaces", (unsigned)channels);
	ha2_display_text(4, line, 0xFFFFu);
	ha2_display_text(5, " RadioVibe's channels+zones", 0xFFFFu);
	for (int t = 20; t > 0; t--) {
		snprintf(line, sizeof line, " Keep holding the alert key %u ", (unsigned)(t + 9) / 10u);
		ha2_display_text(7, line, 0xFFFFu);
		vTaskDelay(pdMS_TO_TICKS(100));
		if (mcu_pin_read(PIN_KEY_TK)) {
			ha2_display_text(7, " Cancelled                    ", 0xF800u);
			vTaskDelay(pdMS_TO_TICKS(1000));
			return false;
		}
	}
	ha2_display_text(7, " Importing...                 ", 0xFFE0u);
	int n = ha2_stock_import(import_progress);
	snprintf(line, sizeof line, n >= 0 ? " Imported %d channels   " : " EEPROM read failed      ", n);
	ha2_display_text(9, line, n >= 0 ? 0x07E0u : 0xF800u);
	vTaskDelay(pdMS_TO_TICKS(2500));
	return false;
}

static void format_progress(uint8_t percent)
{
	char line[33];
	snprintf(line, sizeof(line), "  %u %%", percent);
	ha2_display_text(6, line, 0xFFFFu);
}

void board_init(void)
{
	ha2_power.init();	// the backlight's timer before the display turns it on
	ha2_off_charge();	// switched off with the charger in: dark, the light shows the charge, until the knob comes on
	// The first start on this radio: the storage area still holds what the stock firmware left there (flash_ha2.c).
	// Erasing it takes several seconds, so the panel says so
	// An update from bringup 32 or older: the storage moves to the top of the flash first (flash_ha2.c), the settings
	// and codeplug with it; if that fails the old copy is still whole, and the next start tries again
	// The stock firmware flashed after RadioVibe (a return to stock and back) ran over the storage's lower part but not
	// over the mark: the storage is set up again as on a first start (ha2_flash_overrun)
	bool overrun = ha2_flash_overrun();
	if (!ha2_flash_formatted() || overrun) {
		bool move = !overrun && ha2_flash_old_layout();
		ha2_display.init();
		ha2_backlight(100);
		ha2_display_text(2, move ? "RadioVibe: update" : overrun ? "RadioVibe: after stock" : "RadioVibe: first start", 0xFFE0u);
		ha2_display_text(4, move ? "Moving storage..." : "Preparing storage...", 0xFFFFu);
		bool ok = move ? ha2_flash_migrate(format_progress) : ha2_flash_format(format_progress);
		ha2_display_text(8, ok ? "Done" : move ? "Move failed: restart" : "Storage set-up failed", ok ? 0x07E0u : 0xF800u);
		hal_delay_ms(ok ? 500 : 3000);
		if (!ok && move) {
			for (;;) {	// the core must not start on half-moved storage: the old copy waits for the next start
				hal_watchdog_feed();
				hal_delay_ms(100);
			}
		}
	}
	(void)ha2_flash.init();
	ha2_powercal_load();	// the factory power calibration, before any transmission (no task uses the EEPROM yet)
#if CONFIG_GPS
	ha2_gps_init();
#endif
}
