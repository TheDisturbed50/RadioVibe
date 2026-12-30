// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The RDA5807M as hal_bcast_t (rda5807m_hal.h)
#include "rda5807m_hal.h"

#define SETTLE_POLLS		40	// at most 40 x 5 ms for the power-up tune to finish
#define SETTLE_POLL_MS		5

static const rda5807m_hal_cfg_t *wiring;
static rda5807m_t dev;
static uint32_t last_khz;
static bool tune_pending;	// the tune that came with the power-up may still be running

// A tune checked until the chip shows it running: done, with a signal strength above 0. Soon after power-up the chip
// can miss a tune and sit at RSSI 0 with no audio until the next one (bringup 84 on the air: entering the band from a
// VFO or a channel stuck at the meter's floor, and any retune fixed it). Status polls with the tune not running write
// it again, a few times at most
#define VERIFY_STALL_POLLS	12	// status polls (25 ms apart in the core) before the tune is written again
#define VERIFY_TRIES		3
static uint32_t want_khz;
static bool verifying;
static uint8_t verify_polls, verify_tries;

static void verify_start(uint32_t khz)
{
	want_khz = khz;
	verifying = true;
	verify_polls = verify_tries = 0;
}

// Sequential mode: the writable registers 0x02-0x07 as last written. A rewrite of 0x02 or 0x03 for a later register
// carries neither SEEK nor TUNE (nor SOFT_RESET): the chip would start the operation again
static uint16_t seq[8];
#define SEQ_FIRST	0x02u
#define SEQ_LAST	0x07u
#define SEQ_READ_FIRST	0x0Au

static bool seq_write(uint8_t reg, uint16_t val)
{
	if (reg < SEQ_FIRST || reg > SEQ_LAST) {
		return false;
	}
	seq[6] = wiring->seq_r06;
	uint8_t w[2 * (SEQ_LAST - SEQ_FIRST + 1)];
	size_t n = 0;
	for (uint8_t r = SEQ_FIRST; r <= reg; r++) {
		uint16_t v = r == reg ? val : seq[r];
		w[n++] = (uint8_t)(v >> 8);
		w[n++] = (uint8_t)v;
	}
	seq[reg] = val;
	seq[2] &= (uint16_t)~(RDA5807M_SEEK | RDA5807M_SOFT_RESET);
	seq[3] &= (uint16_t)~RDA5807M_TUNE;
	return i2c_gpio_write(wiring->bus, RDA5807M_I2C_ADDR_SEQ, w, n);
}

// From 0x0A on: n registers, big endian
static bool seq_read_n(uint8_t *r, size_t n)
{
	return i2c_gpio_read(wiring->bus, RDA5807M_I2C_ADDR_SEQ, r, 2 * n);
}

static bool seq_read(uint8_t reg, uint16_t *val)
{
	uint8_t r[2 * 7];
	if (reg == RDA5807M_REG_CHIPID) {
		// 0x0A-0x0F, then 0x00 where the chip wraps: the ID where the family keeps it
		if (!seq_read_n(r, 7)) {
			return false;
		}
		size_t at = r[12] == RDA5807M_CHIP_ID ? 12u : r[8] == RDA5807M_CHIP_ID ? 8u : 4u;
		*val = (uint16_t)(((uint16_t)r[at] << 8) | r[at + 1]);
		return true;
	}
	if (reg < SEQ_READ_FIRST || reg > 0x0Fu) {
		return false;
	}
	size_t n = (size_t)(reg - SEQ_READ_FIRST) + 1u;
	if (!seq_read_n(r, n)) {
		return false;
	}
	*val = (uint16_t)(((uint16_t)r[2 * n - 2] << 8) | r[2 * n - 1]);
	return true;
}

// The chip's random-access mode: a write is register, high byte, low byte; a read sends the register and then reads two
static bool reg_write(void *ctx, uint8_t reg, uint16_t val)
{
	(void)ctx;
	if (wiring->sequential) {
		return seq_write(reg, val);
	}
	const uint8_t w[3] = { reg, (uint8_t)(val >> 8), (uint8_t)val };
	return i2c_gpio_write(wiring->bus, RDA5807M_I2C_ADDR, w, sizeof(w));
}

static bool reg_read(void *ctx, uint8_t reg, uint16_t *val)
{
	(void)ctx;
	if (wiring->sequential) {
		return seq_read(reg, val);
	}
	uint8_t r[2];
	if (!i2c_gpio_write_read(wiring->bus, RDA5807M_I2C_ADDR, &reg, 1, r, sizeof(r))) {
		return false;
	}
	*val = (uint16_t)(((uint16_t)r[0] << 8) | r[1]);
	return true;
}

static void reg_delay(uint32_t ms)
{
	if (wiring->delay_ms != NULL) {
		wiring->delay_ms(ms);
	}
}

// From 0x0A on, n registers: one transfer in sequential mode, one register at a time in random access
static bool reg_read_n(void *ctx, uint16_t *val, uint8_t n)
{
	if (!wiring->sequential) {
		for (uint8_t i = 0; i < n; i++) {
			if (!reg_read(ctx, (uint8_t)(SEQ_READ_FIRST + i), &val[i])) {
				return false;
			}
		}
		return true;
	}
	uint8_t r[2 * 6];
	if (n > 6u || !seq_read_n(r, n)) {
		return false;
	}
	for (uint8_t i = 0; i < n; i++) {
		val[i] = (uint16_t)(((uint16_t)r[2 * i] << 8) | r[2 * i + 1]);
	}
	return true;
}

const rda5807m_bus_t rda5807m_i2c_bus = { reg_write, reg_read, reg_delay, NULL, reg_read_n };

void rda5807m_hal_init(const rda5807m_hal_cfg_t *cfg)
{
	wiring = cfg;
	rda5807m_attach(&dev, &rda5807m_i2c_bus, &cfg->cfg);
	last_khz = cfg->start_khz;
}

static bool hal_power(bool on)
{
	if (on) {
		if (wiring->enable != NULL) {
			wiring->enable(true);
		}
		// A tuner left holding SDA by a reset in the middle of a transfer would never answer
		i2c_gpio_recover(wiring->bus);
		if (rda5807m_probe(&dev) && rda5807m_power(&dev, true, last_khz)) {
			tune_pending = true;
			verify_start(last_khz);
			return true;
		}
		if (wiring->enable != NULL) {
			wiring->enable(false);
		}
		return false;
	}
	verifying = false;
	bool ok = rda5807m_power(&dev, false, 0);
	if (wiring->audio_path != NULL) {
		wiring->audio_path(false);
	}
	if (wiring->enable != NULL) {
		wiring->enable(false);
	}
	return ok;
}

// A tune written while the power-up tune is still running leaves the chip on the first frequency: wait for its STC
static void settle_tune(void)
{
	rda5807m_status_t s;
	for (int i = 0; tune_pending && i < SETTLE_POLLS; i++) {
		if (!rda5807m_status(&dev, &s) || s.done) {
			break;
		}
		reg_delay(SETTLE_POLL_MS);
	}
	tune_pending = false;
}

static bool hal_tune(uint32_t khz)
{
	settle_tune();
	if (!rda5807m_tune(&dev, khz)) {
		return false;
	}
	last_khz = khz;
	verify_start(khz);
	return true;
}

static bool hal_seek(bool up)
{
	verifying = false;	// a seek runs long and may end on no station
	return rda5807m_seek(&dev, up);
}

static void verify(const rda5807m_status_t *s)
{
	if (!verifying) {
		return;
	}
	if (s->done && s->rssi > 0u) {
		verifying = false;
		return;
	}
	if (++verify_polls < VERIFY_STALL_POLLS) {
		return;
	}
	verify_polls = 0;
	if (verify_tries++ >= VERIFY_TRIES) {
		verifying = false;
		return;
	}
	(void)rda5807m_tune(&dev, want_khz);
}

static void hal_volume(uint8_t level)
{
	uint8_t top = wiring->volume_top;
	if (top != 0u && top < BCAST_VOLUME_MAX && level > 0u) {
		level = (uint8_t)((level * top + BCAST_VOLUME_MAX - 1u) / BCAST_VOLUME_MAX);	// never 0 from a level above 0
	}
	(void)rda5807m_volume(&dev, level);
}

static bool hal_status(bcast_status_t *st)
{
	rda5807m_status_t s;
	if (!dev.on || !rda5807m_status(&dev, &s)) {
		return false;
	}
	verify(&s);
	st->rbds = !wiring->cfg.de_50us;
	st->khz = s.khz;
	st->tuning = !s.done;
	st->seek_failed = s.seek_failed;
	st->stereo = s.stereo;
	st->station = s.station;
	st->rssi = s.rssi;
	if (s.done) {
		last_khz = s.khz;	// a seek ends on a new frequency; power-up comes back to it
	}
	return true;
}

static void hal_audio(bool on)
{
	if (!dev.on) {
		on = false;
	}
	(void)rda5807m_mute(&dev, !on);
	if (wiring->audio_path != NULL) {
		wiring->audio_path(on);
	}
}

static bool hal_rds(uint16_t blk[4], uint8_t *errors)
{
	return rda5807m_rds(&dev, blk, errors);
}

const hal_bcast_t rda5807m_hal = {
	.lo_khz = RDA5807M_LO_KHZ,
	.hi_khz = RDA5807M_HI_KHZ,
	.grid_khz = RDA5807M_GRID_KHZ,
	.power = hal_power,
	.tune = hal_tune,
	.seek = hal_seek,
	.volume = hal_volume,
	.status = hal_status,
	.audio = hal_audio,
	.rds = hal_rds,
};
