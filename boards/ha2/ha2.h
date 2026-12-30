// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Ailunce (Retevis) HA2: the board's private declarations and its keys
#ifndef HA2_H
#define HA2_H

#include <stdint.h>
#include <stdbool.h>
#include "hal_display.h"
#include "hal_input.h"
#include "hal_power.h"
#include "hal_radio.h"
#include "hal_stream.h"
#include "hal_afsk.h"
#include "config.h"

// The key scan's bits (input_ha2.c): the keypad matrix in the stock key-ID order (ID n is bit n - 1: 0 is ID 1),
// then the four direct keys. The names are the drawing's key ids (docs/dev/adding-a-radio.md, The drawing)
enum {
	KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9,
	KEY_STAR, KEY_HASH, KEY_UP, KEY_DOWN, KEY_MENU, KEY_EXIT,
	KEY_PTT, KEY_SK1, KEY_SK2, KEY_TK,
	KEY_COUNT
};
_Static_assert(KEY_COUNT <= 32, "the key scan is a 32-bit mask");

extern const hal_display_t ha2_display;
extern const hal_input_t ha2_input;
extern const hal_power_t ha2_power;
extern const hal_radio_t ha2_radio;
extern const hal_stream_t ha2_host_uart;

// The backlight, 0-100 % (power_ha2.c): the PWM duty on PA2
void ha2_backlight(uint8_t percent);
// A speaker mic or headset is plugged in (power_ha2.c)
bool ha2_mic_plugged(void);
// The charger: plugged in, and whether its status pin says it is charging (power_ha2.c)
bool ha2_charger_in(void);
bool ha2_charging(void);
bool ha2_knob_on(void);
void ha2_off_charge(void);
// Every RF output to the state the stock firmware sets at power-on: transmitter, PA and RF switches off
void ha2_rf_safe(void);
uint16_t ha2_rf_chip_id(void);
void ha2_diag_reset(void);
bool ha2_diag_line(uint8_t i, char *buf, uint8_t len);

// The bring-up boot report (bootreport_ha2.c, HA2_BOOT_REPORT): the reset flags as start-up found them, and the
// crash record drawn on the panel through put
void ha2_boot_report_capture(void);
// Text on the panel before the UI runs: row 0-15, 32 columns of the 5x8 font (bootreport_ha2.c, display_ha2.c)
void ha2_text(void (*put)(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *px), unsigned row,
	      const char *s, uint16_t fg);
void ha2_display_text(unsigned row, const char *s, uint16_t fg);
// The data flash in the MCU's own flash (flash_ha2.c)
#include "hal_flash.h"
extern hal_flash_t ha2_flash;
bool ha2_flash_formatted(void);
bool ha2_flash_format(void (*progress)(uint8_t percent));
// Bringup 32 and older's storage (the whole area at 0x08050000) is there to move up (flash_ha2.c)
bool ha2_flash_old_layout(void);
// An image larger than the application was flashed over the storage (the stock firmware's): it must be set up again
bool ha2_flash_overrun(void);
bool ha2_flash_migrate(void (*progress)(uint8_t percent));
void ha2_boot_report(void (*put)(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *px));
// The stock EEPROM, read only (eeprom_ha2.c); the device address that answered, 0 before the first read, 0xFF none
bool ha2_eeprom_read(uint32_t addr, void *buf, uint32_t len);
uint8_t ha2_eeprom_device(void);
// The stock codeplug into RadioVibe's (stockimport_ha2.c)
#include "codeplug/codeplug.h"
bool ha2_stock_channel(const uint8_t *rec, channel_t *out);
bool ha2_stock_present(uint16_t *channels);
bool ha2_stock_cal_present(void);

// Transmit power from the factory calibration (powercal_ha2.c, as stock 0x08034734). load: read it from the stock
// EEPROM (once, at start); ok: it is there and looks like one; point: a calibration point's drive for a level (0 when
// none); duty: the PA drive in percent for a frequency and power level (0 L, 1 M, 2 H), 32 for every level without one
void ha2_powercal_load(void);
// The GNSS receiver (gps_ha2.c, CONFIG_GPS): its supply and USART1 handed to the platform's GPS driver
void ha2_gps_init(void);
// The Bluetooth module (bt_ha2.c, CONFIG_BT): its transport at start-up, and its PTT from the key scan
void ha2_bt_init(void);
// Broadcast FM (bcast_ha2.c, CONFIG_BCAST_FM): the tuner's bus and the shared RDA5807M HAL, at start-up; its audio to
// the speaker with the BK4819's output muted (radio_ha2.c)
void ha2_bcast_init(void);
void ha2_bcast_audio(bool on);
uint8_t ha2_radio_audio(void);			// radio_ha2.c: BT_RADIO_* for the Bluetooth audio path
void ha2_bt_route(uint8_t path, bool local, bool link);	// radio_ha2.c: the Bluetooth audio path (BT_ROUTE_*)
uint32_t ha2_bt_scan(void);
#if CONFIG_APRS_AFSK
// APRS AFSK (radio_ha2.c): the BK4819's tone generator for transmit, PA6's audio for receive
extern const hal_afsk_t ha2_afsk;
#endif
bool ha2_powercal_ok(void);
uint8_t ha2_powercal_point(uint8_t point, uint8_t level);
uint8_t ha2_powercal_duty(uint32_t hz, uint8_t level);
// Level 3: stock's Ultra High, scaled (powercal_ha2.c); the scale in percent, CODEPLUG_KEY_ULTRA_PCT
#define HA2_POWER_ULTRA	3u
uint8_t ha2_powercal_ultra_pct(void);
int ha2_stock_import(void (*progress)(unsigned done, unsigned total));
bool ha2_boot_busy(void);

bool ha2_chip_reg(uint8_t chip, uint8_t page, uint8_t reg, uint32_t *val, bool write);

// The APRS receive audio capture (radio_ha2.c): the bench's view of what the decoder got
#define HA2_AFSK_CAP_MAGIC	0x50414341u	// 'ACAP'
#define HA2_AFSK_CAP_LEN	16384u
typedef struct {
	uint32_t magic;
	volatile uint32_t state;	// 0 recording, 1 stopped after a signal, 2 stopped at a good frame
	uint32_t pos;			// samples written (the oldest is at pos % len once it has wrapped)
	uint32_t rate, len;
	uint32_t fcs_seen, good_seen;
	uint8_t data[HA2_AFSK_CAP_LEN];
	uint8_t flags[HA2_AFSK_CAP_LEN / 64u];	// per 64 samples: bit 0 amplifier on, 1 chip audio on, 2 squelch open
} ha2_afsk_cap_t;
extern ha2_afsk_cap_t ha2_afsk_cap;

// The P25 capture experiment (radio_ha2.c): PA6 at 24 kHz for about a second, 12-bit samples, the BK4819 in its
// digital receive mode (mode 0, the flat discriminator a modem needs) or its FM audio (mode 1), for the bench to see
// whether the soft modem can read C4FM there. A tool writes mode and then state 1; the radio task records and sets 3
#define HA2_P25CAP_MAGIC	0x45353250u	// 'P25E': bringup 49's layout, with the gain word ('P25D' without, 'P25C' no filter words)
#define HA2_P25CAP_LEN		24576u
#define HA2_P25CAP_HZ		24000u
typedef struct {
	uint32_t magic;
	volatile uint32_t state;	// 0 idle, 1 asked, 2 recording, 3 done, 4 refused (APRS receive or transmit has PA6)
	uint32_t mode;			// bit 0 FM audio (else digital receive), 1 RX DC filter off, 2 de-emphasis off, 3 LPF off, 15-8 dB less audio
	uint32_t rate, len, pos, lost;	// pos: samples recorded; lost: what the ring dropped (a read later than its 85 ms)
	uint32_t hz;			// the frequency recorded
	int32_t rssi_dbm;		// the signal at the start
	uint16_t reg7e, reg2b;		// the BK4819's DC filter and AF filter words while recording
	uint32_t reg48;			// its AF gain word while recording (bringup 49, 'P25E')
	uint16_t data[HA2_P25CAP_LEN];
} ha2_p25cap_t;
extern ha2_p25cap_t ha2_p25cap;

#endif
