// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The HA2's storage (boards/ha2/flash_ha2.c) on a simulated chip: the flash mapped where the MCU has it (0x08000000,
// 1 MB) and the flash controller's registers as plain memory, so the board's own code runs unchanged. Checks the parts
// the area is kept in (reads, writes, erases, the blank rest), a first start's format, and the move from bringup 32's
// layout: everything carried over, the old copy left as it was, and a move cut short leaving the old copy whole
#define HA2_FLASH_TEST 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "hal_watchdog.h"
void hal_watchdog_feed(void) {}
void ha2_flash_test_erase(uint32_t addr);
void ha2_flash_test_program(uint32_t addr);
// The controller's status register: the flags written to it clear (a write of 1 clears one), so it reads done, no error
static uint32_t sts_scratch;
static volatile uint32_t *sts(void) { sts_scratch = 0; return &sts_scratch; }
#define F_STS(r)	(*((void)(r), sts()))
#include "../../boards/ha2/flash_ha2.c"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t *const FL = (uint8_t *)0x08000000u;
static int erase_budget = -1;	// >= 0: erases left before the simulated power cut
static bool cut;

void ha2_flash_test_erase(uint32_t a)
{
	if (erase_budget == 0) {
		cut = true;	// the power went: nothing happens, and the caller's check fails
		return;
	}
	if (erase_budget > 0)
		erase_budget--;
	memset((void *)a, 0xFF, SECTOR);
}

// The chip programs only blank halfwords: programming one that isn't is counted (the real one sets PRGMERR)
static int not_blank;
void ha2_flash_test_program(uint32_t a)
{
	if (*(volatile uint16_t *)a != 0xFFFFu)
		not_blank++;
}

static uint8_t pat(uint32_t off) { return (uint8_t)((off * 2654435761u) >> 24) | 1u; }	// never 0xFF... mostly

// Bringup 32's storage: the old mark, and a pattern over the parts that matter, with the stock image's leftovers and
// an ID database nobody wrote in between
static void old_layout(void)
{
	memset(FL + 0x50000, 0xFF, 0xB0000);
	for (uint32_t o = 0; o < 0x2D000; o++)
		FL[0x50000 + o] = pat(o);
	for (uint32_t o = 0x9B000; o < 0xB0000; o++)
		FL[0x50000 + o] = pat(o);
	memset(FL + 0x50000 + MARK_OFF, 0xFF, 0x1000);
	memcpy(FL + 0x50000 + MARK_OFF, "RadioVibe store1", 16);
}

static bool area_matches_old(void)
{
	static uint8_t b[0x1000];
	for (uint32_t o = 0; o < AREA_SIZE; o += sizeof b) {
		if (!rd(o, b, sizeof b))
			return false;
		for (uint32_t i = 0; i < sizeof b; i++) {
			uint32_t a = o + i;
			bool kept = a < 0x2D000 || a >= 0x9B000;
			uint8_t want = !kept || (a >= MARK_OFF && a < MARK_OFF + 0x1000) ? 0xFF : pat(a);
			if (a >= MARK_OFF && a < MARK_OFF + 16)
				want = ((const uint8_t *)"RadioVibe store2")[a - MARK_OFF];
			if (b[i] != want) {
				printf("  area 0x%05x: 0x%02x, want 0x%02x\n", a, b[i], want);
				return false;
			}
		}
	}
	return true;
}

int main(void)
{
	void *m = mmap((void *)FL, 0x100000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
	void *r = mmap((void *)0x40022000u, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
	if (m != (void *)FL || r != (void *)0x40022000u) {
		printf("# ha2FlashTest: can't map the simulated chip here: skipped\n");
		return 0;
	}

	// A radio that ran the stock firmware: no mark of either layout; the first start erases the storage alone
	memset(FL, 0x5A, 0x100000);
	CHECK(!ha2_flash_formatted() && !ha2_flash_old_layout(), "stock leftovers read as no storage");
	CHECK(ha2_flash_format(NULL), "format");
	CHECK(ha2_flash_formatted(), "formatted");
	CHECK(FL[DATA_BASE - 0x08000000u - 1] == 0x5A, "the format stops at the storage: the application area untouched");
	CHECK(!ha2_flash_overrun() && init(), "formatted storage: no overrun");
	// RadioVibe, then the stock firmware flashed (its image to 0x080DDF90, short of the mark), then RadioVibe again:
	// the mark is still there, the storage under the image is stock code
	memset(FL + (DATA_BASE - 0x08000000u), 0x5A, 0x080DDF90u - DATA_BASE);
	CHECK(ha2_flash_formatted() && ha2_flash_overrun() && !init(), "a stock image over the storage: overrun, not ready");
	CHECK(ha2_flash_format(NULL) && !ha2_flash_overrun() && init(), "set up again: ready");
	uint8_t b[64];
	CHECK(rd(0x50000, b, sizeof b) && b[0] == 0xFF && b[63] == 0xFF, "a part not kept reads blank");

	// Writes and erases land in their parts, across a part's end too
	memset(b, 0x42, sizeof b);
	CHECK(wr(0x2CFE0, b, 32), "the last bytes of the boot picture's part");
	CHECK(FL[0x080BE000u - 0x08000000u + 0xCFE0] == 0x42, "written where the part is kept");
	CHECK(!wr(0x2CFF0, b, 32), "past the part with data: refused");
	memset(b, 0xFF, sizeof b);
	CHECK(wr(0x50000, b, sizeof b), "blank into a part not kept: fine");
	CHECK(er(0x50000), "erasing a part not kept: nothing to do");
	// The background picture sits below the storage, so writing one is no overrun
	b[0] = 0x42;
	CHECK(wr(0x40000, b, 1) && FL[0xA9000] == 0x42, "the picture and font part, below the storage");
	CHECK(!ha2_flash_overrun(), "a background picture is no overrun");
	CHECK(er(0x40000) && FL[0xA9000] == 0xFF, "erased there");
	b[0] = 0x11;
	CHECK(wr(0x9B000, b, 1) && FL[0xEB000] == 0x11, "channels 129-1024 where they always were");
	CHECK(er(0x9B000) && FL[0xEB000] == 0xFF, "erased there");
	CHECK(!er(0x9B800), "an erase off a 4 KB unit: refused");
	CHECK(!rd(0xAFFF0, b, 32), "past the area: refused");
	// Satellite tracking's TLE store (map.satellite_addr): three 4 KB banks inside the first part, clear of the mark
	CHECK(map.satellite_addr >= 0x1A000u && map.satellite_addr + map.satellite_size <= MARK_OFF &&
	      map.satellite_size >= 3u * ERASE_UNIT, "the TLE store between the journal and the mark");
	CHECK(er(map.satellite_addr + 0x2000u), "a TLE bank erased");
	b[0] = 0x5C;
	CHECK(wr(map.satellite_addr + 0x2000u, b, 1) && FL[0xCB000 + map.satellite_addr + 0x2000u] == 0x5C,
	      "a TLE bank in the first part's flash, which the move carries");

	// Writes that touch halfwords already written (the satellite store: 59-byte pieces, odd starts; a marker cleared
	// from pending to committed). The chip programs only blank halfwords, so these go through their sector
	{
		uint32_t base = map.satellite_addr;
		CHECK(er(base), "a bank erased");
		uint8_t piece[59], want[59 * 4];
		for (int i = 0; i < (int)sizeof want; i++)
			want[i] = (uint8_t)(i * 7 + 3);
		bool all = true;
		for (int i = 0; i < 4; i++) {
			memcpy(piece, want + 59 * i, 59);
			all = all && wr(base + 172u + 59u * (uint32_t)i, piece, 59);
		}
		uint8_t back[sizeof want];
		CHECK(all && rd(base + 172u, back, sizeof back) && memcmp(back, want, sizeof want) == 0,
		      "four 59-byte pieces in a row, each after an odd end, read back whole");
		uint8_t pending[4] = { 0x43, 0x4D, 0x49, 0xD4 }, committed[4] = { 0x43, 0x4D, 0x49, 0x54 };
		CHECK(wr(base + 20u, pending, 4) && wr(base + 20u, committed, 4) && rd(base + 20u, b, 4) &&
		      memcmp(b, committed, 4) == 0, "a marker cleared from pending to committed");
		CHECK(rd(base + 172u, back, sizeof back) && memcmp(back, want, sizeof want) == 0, "the rest of the sector kept");
		uint8_t up = 0xFF;
		CHECK(!wr(base + 23u, &up, 1), "a bit from 0 back to 1: refused");
	}

	// The move from bringup 32: everything carried over, the old copy kept until something is written over it
	old_layout();
	memset(FL + 0xBE000, 0xA5, 0x2D000);	// where the parts go: whatever bringup 32 left up there	// whatever bringup 32 left up there
	CHECK(!ha2_flash_formatted() && ha2_flash_old_layout(), "bringup 32's storage found");
	CHECK(ha2_flash_migrate(NULL), "move");
	CHECK(ha2_flash_formatted(), "this layout's mark after the move");
	CHECK(area_matches_old(), "the area reads as before the move");
	CHECK(ha2_flash_old_layout() && FL[0x50000] == pat(0) && FL[0x7CFFF] == pat(0x2CFFF), "the old copy left whole");

	// A move cut short (the power goes at an erase part way): no new mark, the old copy whole; the next start moves it
	for (int at = 1; at <= 90; at += 17) {
		old_layout();
		memset(FL + 0xBE000, 0xA5, 0x2D000);	// where the parts go: whatever bringup 32 left up there
		erase_budget = at;
		cut = false;
		bool ok = ha2_flash_migrate(NULL);
		CHECK(!ok && cut && !ha2_flash_formatted(), "cut after %d erases: not marked moved", at);
		CHECK(ha2_flash_old_layout() && FL[0x50000 + 0x1234] == pat(0x1234), "cut after %d erases: the old copy whole", at);
		erase_budget = -1;
		CHECK(ha2_flash_migrate(NULL) && ha2_flash_formatted() && area_matches_old(), "moved at the next start (cut at %d)", at);
	}
	CHECK(not_blank == 0, "no halfword programmed that wasn't blank (%d)", not_blank);
	printf("ha2FlashTest: %d checks, %d failures\n", checks, fails);
	return fails != 0;
}
