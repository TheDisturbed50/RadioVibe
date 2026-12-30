// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 broadcast FM: an RDA5807-class tuner on a bit-banged I2C pair, SCL PA11 / SDA PA12, as the board's hal_bcast_t.
// The chip, its register shadows and the HAL are shared (drivers/bcast/rda5807m); this file is the wiring only.
//
// From the stock firmware (V1.00.07.007): its FM driver (0x08032168..) talks to 7-bit 0x10 only (the family's
// sequential mode), looks for 0x5801 / 0x5804 / 0x5808 (the RDA5807 family's IDs) in what it reads and starts from
// 0x02 = 0xC001 (a 32.768 kHz crystal), 0x04 = 0x0400 (75 us de-emphasis) and 0x05 = 0x88AF (seek threshold 8, LNA
// input P, volume 15) (its RAM image). Its supply is PA15 (pins.h). The tuner's audio reaches the speaker amplifier
// with the BK4819's output muted (radio_ha2.c ha2_bcast_audio)
#include "ha2.h"
#include "config.h"

#if CONFIG_BCAST_FM	// the whole file: broadcast FM only
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"
#include "bcast/rda5807m/rda5807m_hal.h"

static void scl(bool high)
{
	mcu_pin_write(PIN_FM_SCL, high);
}

// SDA is open drain: released (an input with its pull-up, the bus's own pull-up too) or driven low
static void sda(bool high)
{
	if (high) {
		mcu_pin_in(PIN_FM_SDA, MCU_PULL_UP);
	} else {
		mcu_pin_out(PIN_FM_SDA, false, false);
	}
}

static bool sda_in(void)
{
	return mcu_pin_read(PIN_FM_SDA);
}

// The tuner's supply (PA15), on before the probe and off after power-down; the chip's I2C comes up within its reset
// time, waited out here (bringup 81 never powered it: "FM receiver not found")
#define FM_POWER_UP_MS	50u
static void enable(bool on)
{
	mcu_pin_write(PIN_FM_POWER, on);
	if (on) {
		hal_delay_ms(FM_POWER_UP_MS);
	}
}

static const i2c_gpio_t bus = {
	.scl = scl, .sda = sda, .sda_in = sda_in, .delay_us = hal_delay_us, .half_us = 5,
};

static const rda5807m_hal_cfg_t cfg = {
	.bus = &bus,
	.delay_ms = hal_delay_ms,
	.enable = enable,
	.audio_path = ha2_bcast_audio,
	// As stock: a 32.768 kHz crystal (CLK_MODE 0), 75 us de-emphasis, seek threshold 8
	.cfg = { .clk_mode = 0, .rclk_direct = false, .de_50us = false, .seek_th = 8, .rds = CONFIG_BCAST_RDS,
		 .mono = true },	// one speaker, and a headset over the hands-free link: mono always
	.start_khz = 100100,
	// The stock driver's mode (0x10, sequential) and its 0x06: with random access at 0x11 (bringup 80) the radio showed
	// no signal at all
	.sequential = true,
	.seq_r06 = 0x6000,
	// Bringup 82 on the air: a station at the core's fixed level 12 (the knob after the amplifier) sounded overdriven
	// and clipped a little. 12 now plays as 9
	.volume_top = 11,
};

void ha2_bcast_init(void)
{
	mcu_pin_out(PIN_FM_POWER, false, false);	// off until the broadcast band is tuned
	mcu_pin_out(PIN_FM_SCL, true, false);
	mcu_pin_in(PIN_FM_SDA, MCU_PULL_UP);
	rda5807m_hal_init(&cfg);
}

#endif	// CONFIG_BCAST_FM
