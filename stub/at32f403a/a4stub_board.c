// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The AT32F403A stub's chip facts and its board record check (a4stub.h). Portable: the host tests run it too.
#include "a4stub.h"

const stubeng_run_t a4_sector_runs[1] = {
	{ A4_SECTOR_SIZE, A4_STUB_SECTORS },
};

// The flash size word and the unique ID; the user system data (option bytes); SRAM up to 224 KB
const stubeng_range_t a4_peek_ranges[3] = {
	{ 0x1FFFF7E0u, 0x1FFFF7F4u },
	{ 0x1FFFF800u, 0x1FFFF810u },
	{ 0x20000000u, 0x20038000u },
};

stubeng_flash_t a4_flash(uint16_t flash_kb)
{
	uint32_t size = (uint32_t)flash_kb * 1024u;
	stubeng_flash_t f = {
		.base = A4_FLASH_START,
		.size = size < A4_STUB_FLASH_MAX ? size : A4_STUB_FLASH_MAX,
		.runs = a4_sector_runs,
		.nruns = 1,
		.prog_unit = 4,		// the engine's unit; a4stub_flash.c writes each word as two halfwords
		.min_app_base = A4_MIN_APP_BASE,
	};
	return f;
}

static uint32_t get32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

bool a4_board_parse(const uint8_t *rec, uint32_t n, a4_board_t *b)
{
	if (n != A4_REC_LEN || rec[A4_REC_FORMAT] != A4_REC_LAYOUT || rec[A4_REC_BOARD] == 0 || rec[A4_REC_ZERO] != 0 ||
	    rec[A4_REC_ZERO + 1] != 0) {
		return false;
	}
	b->board = rec[A4_REC_BOARD];
	b->app_base = get32(rec + A4_REC_APP_BASE);
	return true;
}
