// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 EEPROM, READ ONLY: the 128 KB I2C EEPROM (24M01 type) that holds the stock firmware's codeplug and its factory
// calibration. The stock driver (0x08017110, through 0x08024BD8 in 256-byte pieces) bit-bangs I2C on PB14 (SDA) and
// PB15 (SCL): start, the device address with address bit 16 in its P0 bit, the address's two lower bytes, a repeated
// start, the device address with the read bit, then the bytes, each acknowledged but the last, and a stop.
//
// This file has no write path at all, by design: RadioVibe never changes the stock data, so flashing the stock firmware
// back finds its codeplug and calibration as they were. The EEPROM holds the factory CPS's image 0x40 bytes in (the
// CPS's settings block at 0x5C is read from 0x9C; docs/spec/ha2-stock-cps.md 3).
#include "ha2.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"

#define I2C_HALF_US	5u		// about 100 kHz
#define EEPROM_SIZE	0x20000u

static uint8_t dev_addr;		// the address byte that answered (0 until probed, 0xFF when none did)

static void sda(bool level)
{
	mcu_pin_write(PIN_EE_SDA, level);	// open drain: high releases the line
}

static void scl(bool level)
{
	mcu_pin_write(PIN_EE_SCL, level);
	hal_delay_us(I2C_HALF_US);
}

static bool sda_in(void)
{
	return mcu_pin_read(PIN_EE_SDA);
}

static void bus_init(void)
{
	mcu_pin_out(PIN_EE_SDA, true, true);
	mcu_pin_out(PIN_EE_SCL, true, true);
	hal_delay_us(I2C_HALF_US);
}

static void start(void)
{
	sda(true);
	scl(true);
	sda(false);
	hal_delay_us(I2C_HALF_US);
	scl(false);
}

static void stop(void)
{
	sda(false);
	scl(true);
	sda(true);
	hal_delay_us(I2C_HALF_US);
}

// One byte out; true when the device acknowledged it
static bool put(uint8_t b)
{
	for (int i = 7; i >= 0; i--) {
		sda(((b >> i) & 1u) != 0u);
		scl(true);
		scl(false);
	}
	sda(true);
	scl(true);
	bool ack = !sda_in();
	scl(false);
	return ack;
}

static uint8_t get(bool ack)
{
	uint8_t b = 0;
	sda(true);
	for (int i = 0; i < 8; i++) {
		scl(true);
		b = (uint8_t)(b << 1 | (sda_in() ? 1u : 0u));
		scl(false);
	}
	sda(!ack);
	scl(true);
	scl(false);
	sda(true);
	return b;
}

// A read at addr; false on no acknowledge
static bool read_at(uint8_t dev, uint32_t addr, uint8_t *buf, uint32_t len)
{
	uint8_t d = (uint8_t)(dev | ((addr >> 16) & 1u) << 1);
	start();
	if (!put(d) || !put((uint8_t)(addr >> 8)) || !put((uint8_t)addr)) {
		stop();
		return false;
	}
	start();
	if (!put((uint8_t)(d | 1u))) {
		stop();
		return false;
	}
	for (uint32_t i = 0; i < len; i++) {
		buf[i] = get(i + 1u < len);
	}
	stop();
	return true;
}

// The device's address: 0xA0 (A1 = A2 = 0) as is usual, else the other strappings
static bool probe(void)
{
	static const uint8_t try_addr[] = { 0xA0, 0xA4, 0xA8, 0xAC };
	uint8_t b;
	bus_init();
	for (unsigned i = 0; i < sizeof try_addr; i++) {
		if (read_at(try_addr[i], 0, &b, 1)) {
			dev_addr = try_addr[i];
			return true;
		}
	}
	dev_addr = 0xFF;
	return false;
}

bool ha2_eeprom_read(uint32_t addr, void *buf, uint32_t len)
{
	if (len == 0u || addr >= EEPROM_SIZE || len > EEPROM_SIZE - addr) {
		return false;
	}
	if (dev_addr == 0u && !probe()) {
		return false;
	}
	if (dev_addr == 0xFFu) {
		return false;
	}
	uint8_t *p = buf;
	while (len > 0u) {		// in 256-byte pieces, as stock, and never across the 64 KB halves
		uint32_t n = len > 256u ? 256u : len;
		if (((addr & 0xFFFFu) + n) > 0x10000u) {
			n = 0x10000u - (addr & 0xFFFFu);
		}
		if (!read_at(dev_addr, addr, p, n)) {
			return false;
		}
		addr += n;
		p += n;
		len -= n;
	}
	return true;
}

uint8_t ha2_eeprom_device(void)
{
	return dev_addr;
}
