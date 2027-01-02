// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The battery log (core/power/battlog.c) on the simulated flash: the first sample a minute after power-on, then one
// every 15 minutes, the counts of the seconds between, the power-off sample, the samples kept across a restart, the
// two units taking turns when one fills (the oldest dropped), a clear, the record bytes, and the drain rate
#include <stdio.h>
#include <string.h>
#include "power/battlog.h"
#include "storage/storage.h"
#include "sim/sim_flash.h"

static int failures, checks;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

void storage_lock(void) { }
void storage_unlock(void) { }
void storage_quick_lock(void) { }
void storage_quick_unlock(void) { }

#define FLASH_SIZE 0x20000u
static band_t test_band = { .lo_hz = 10000000u, .hi_hz = 999999999u, .tx = true };
static const hal_flash_map_t map = {
	.settings_addr = 0x01000u, .settings_size = 0x02000u, .journal_addr = 0x03000u,
	.openfw_eeprom = 0, .openfw_flash = 0x08000u, .openfw_end = 0x10000u,
	.battlog_addr = 0x1D000u, .battlog_size = 0x02000u,
};
const board_t board = { .name = "battlog-test", .bands = &test_band, .band_count = 1u, .flash = &sim_flash };

static battlog_now_t now_at(uint16_t mv, uint8_t pct)
{
	battlog_now_t n = { .mv = mv, .pct = pct };
	return n;
}

// s seconds of radio time from up_s on, transmitting for the first tx of them
static uint32_t run(uint32_t up_s, uint32_t s, uint32_t tx, uint16_t mv, uint8_t pct)
{
	for (uint32_t k = 0; k < s; k++) {
		battlog_now_t n = now_at(mv, pct);
		n.tx = k < tx;
		n.rx = k >= tx && k < 2u * tx;
		n.lit = true;
		battlog_second(&n, up_s + k + 1u);
	}
	return up_s + s;
}

static void test_samples(void)
{
	sim_flash_create(FLASH_SIZE, &map);
	CHECK(storage_init());
	battlog_init();
	CHECK(battlog_count() == 0);
	uint32_t t = run(0, 59, 0, 8000, 90);
	CHECK(battlog_count() == 0);
	t = run(t, 1, 0, 8000, 90);	// 60 s: the first
	CHECK(battlog_count() == 1);
	battlog_rec_t r;
	CHECK(battlog_get(0, &r) && r.mv == 8000 && r.pct == 90 && (r.flags & BATTLOG_F_BOOT) && r.up_min == 1 &&
	      r.lit_s == 60);
	t = run(t, 839, 30, 7900, 88);	// to 899 s
	CHECK(battlog_count() == 1);
	t = run(t, 1, 0, 7900, 88);	// 900 s: on the interval
	CHECK(battlog_count() == 2);
	CHECK(battlog_get(1, &r) && r.tx_s == 30 && r.rx_s == 30 && r.lit_s == 840 && r.up_min == 15 &&
	      !(r.flags & BATTLOG_F_BOOT));
	t = run(t, 900, 0, 7800, 85);
	CHECK(battlog_count() == 3);
	battlog_now_t off = now_at(7790, 84);
	off.bt = true;
	battlog_power_off(&off, t + 100);
	CHECK(battlog_count() == 4 && battlog_get(3, &r) && (r.flags & BATTLOG_F_OFF) && (r.flags & BATTLOG_F_BT) &&
	      r.mv == 7790);
	// A restart keeps them, and the next power-on's first is a boot sample after them
	battlog_init();
	CHECK(battlog_count() == 4);
	run(0, 60, 0, 7780, 84);
	CHECK(battlog_count() == 5 && battlog_get(4, &r) && (r.flags & BATTLOG_F_BOOT) && r.up_min == 1);
	CHECK(battlog_clear() && battlog_count() == 0);
	battlog_init();
	CHECK(battlog_count() == 0);
	CHECK(sim_flash_violations() == 0);
	sim_flash_free();
}

static void test_wrap(void)
{
	sim_flash_create(FLASH_SIZE, &map);
	CHECK(storage_init());
	battlog_init();
	unsigned per = (4096u - 16u) / BATTLOG_REC_SIZE;	// 340
	uint32_t t = 0;
	for (unsigned i = 0; i < 2u * per + 10u; i++) {
		battlog_now_t n = now_at((uint16_t)(8400u - i), 50);
		t = i == 0 ? 60u : t + BATTLOG_INTERVAL_S;
		battlog_second(&n, t);
	}
	// The first unit filled, the second filled, then the first was erased for the last 10
	CHECK(battlog_count() == per + 10u);
	battlog_rec_t r;
	CHECK(battlog_get(0, &r) && r.mv == 8400u - per);
	CHECK(battlog_get((uint16_t)(per + 9u), &r) && r.mv == 8400u - (2u * per + 9u));
	battlog_init();	// found again after a restart, in order
	CHECK(battlog_count() == per + 10u);
	CHECK(battlog_get(0, &r) && r.mv == 8400u - per);
	CHECK(sim_flash_violations() == 0);
	sim_flash_free();
}

static void test_pack_rate(void)
{
	battlog_rec_t a = { .mv = 0x1F40, .pct = 77, .flags = BATTLOG_F_GPS | BATTLOG_F_BOOT, .tx_s = 0x0102,
			    .rx_s = 0x0304, .lit_s = 0x0506, .up_min = 0x0708 }, b;
	uint8_t raw[BATTLOG_REC_SIZE];
	battlog_pack(&a, raw);
	CHECK(raw[0] == 0x40 && raw[1] == 0x1F && raw[2] == 77 && raw[4] == 0x02 && raw[11] == 0x07);
	battlog_unpack(raw, &b);
	CHECK(memcmp(&a, &b, sizeof a) == 0);

	battlog_rec_t r[8];
	memset(r, 0, sizeof r);
	int32_t rate;
	uint32_t mins;
	// Charging, then off, then 1.5 h on the battery losing 6 %: 4.0 %/h
	r[0] = (battlog_rec_t){ .pct = 90, .flags = BATTLOG_F_CHARGING, .up_min = 1 };
	r[1] = (battlog_rec_t){ .pct = 100, .flags = BATTLOG_F_FULL | BATTLOG_F_OFF, .up_min = 16 };
	r[2] = (battlog_rec_t){ .pct = 100, .flags = BATTLOG_F_BOOT, .up_min = 1 };
	for (unsigned i = 3; i < 8; i++)
		r[i] = (battlog_rec_t){ .pct = (uint8_t)(100 - (i - 2) * 6 / 5), .up_min = (uint16_t)(1 + (i - 2) * 18) };
	CHECK(battlog_rate(r, 8, &rate, &mins) && mins == 90 && rate == 40);
	CHECK(!battlog_rate(r, 4, &rate, &mins) && mins == 18);	// under 30 minutes
	CHECK(!battlog_rate(r, 2, &rate, &mins));		// all on the charger
}

int main(void)
{
	test_samples();
	test_wrap();
	test_pack_rate();
	printf("battlogTest: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
