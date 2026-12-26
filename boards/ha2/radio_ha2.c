// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 radio, bring-up stage: the BK4819 is only read, never set up, and nothing transmits.
//
// The HA2 has one BK4819 (direct conversion, no superhet) on a 3-wire bus: SCK PD0, SDATA PD1, SCN PD2 (stock register
// writer 0x08064B80; read flag bit 7 of the address, MSB first, sampled before the rising edge). This first image
// reads the chip's ID and its RSSI for the diagnostics, accepts every receive request without tuning (so the UI and
// the radio core run normally on the built-in channels), and refuses every transmit request. The receive and transmit
// set-ups come with the BK4819 bring-up, from the stock firmware's register writes (docs/dev/adding-a-radio.md,
// bring-up order 5). The RF switches, PA and audio outputs stay where ha2_rf_safe puts them.
#include "ha2.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"
#include "rf/rfbus/rfbus.h"
#include "FreeRTOS.h"
#include "task.h"

static rfbus_3w_t bus;
static uint16_t chip_id;

static void bus_cs(bool level)
{
	mcu_pin_write(PIN_RF_SCN, level);
}

static void bus_clk(bool level)
{
	mcu_pin_write(PIN_RF_SCK, level);
}

static void bus_data_out(bool level)
{
	mcu_pin_out(PIN_RF_SDATA, level, false);
}

static void bus_data_release(void)
{
	mcu_pin_in(PIN_RF_SDATA, MCU_PULL_NONE);
}

static bool bus_data_in(void)
{
	return mcu_pin_read(PIN_RF_SDATA);
}

// The bus frame runs with the scheduler held, so no task switch splits it. Before the scheduler runs there is nothing
// to hold. The lock returns whether it suspended, and the unlock resumes only then: the state reads "suspended" in
// between, so it can't be asked again
static uint32_t bus_lock(void)
{
	if (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING) {
		return 0;
	}
	vTaskSuspendAll();
	return 1;
}

static void bus_unlock(uint32_t saved)
{
	if (saved != 0u) {
		(void)xTaskResumeAll();
	}
}

static const rfbus_3w_pins_t pins = {
	bus_cs, bus_clk, bus_data_out, bus_data_release, bus_data_in, hal_delay_us, bus_lock, bus_unlock, hal_delay_ms,
	false,
};

static void init(void)
{
	mcu_pin_out(PIN_RF_SCN, true, false);
	mcu_pin_out(PIN_RF_SCK, true, false);
	bus_data_release();
	rfbus_3w_attach(&bus, &pins);
	chip_id = rfbus_read(&bus.bus, 0x00);
}

static void set_mode(radio_mode_t mode)
{
	(void)mode;
}

static bool rx(uint32_t hz, radio_bw_t bw, const subtone_t *rx_tone)
{
	(void)hz;
	(void)bw;
	(void)rx_tone;
	return true;
}

// Nothing transmits in this image
static bool tx(uint32_t hz, radio_bw_t bw, uint8_t power, const subtone_t *tx_tone)
{
	(void)hz;
	(void)bw;
	(void)power;
	(void)tx_tone;
	return false;
}

static void tx_off(void)
{
	ha2_rf_safe();
}

// RSSI: 0x67 bits 8:0 in half dB over -160 dBm (the BK4819's register list). No squelch is set up, so no carrier
static void status(radio_status_t *st)
{
	uint16_t r = rfbus_read(&bus.bus, 0x67) & 0x01FFu;
	st->rssi_dbm = (int16_t)(r / 2u) - 160;
	st->noise = UINT8_MAX;
	st->carrier = false;
	st->tone_ok = true;
	st->unlocked = false;
}

static void audio(bool on)
{
	(void)on;
}

uint16_t ha2_rf_chip_id(void)
{
	return chip_id;
}

const hal_radio_t ha2_radio = {
	.init = init,
	.set_mode = set_mode,
	.rx = rx,
	.tx = tx,
	.tx_off = tx_off,
	.status = status,
	.audio = audio,
};
