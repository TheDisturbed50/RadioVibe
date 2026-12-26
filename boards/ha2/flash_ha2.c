// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 data flash: RadioVibe keeps its settings and codeplug in the AT32F403A's own flash, above the application, so the
// 128 KB I2C EEPROM that holds the stock codeplug is never touched.
//
// The part: 1 MB in 2 KB sectors, bank 1 to 0x0807FFFF (its registers at 0x40022000), bank 2 from 0x08080000
// (registers 0x40022040 up: unlock 0x44, status 0x4C, control 0x50, address 0x54). Programming writes a halfword with
// the program bit set; a sector erase writes the address and the start bit. Code runs from bank 1, so an erase or
// a write there holds instruction fetches until it is done (tens of ms for an erase); the status flags are cleared by
// writing them. (Artery AT32F403A reference manual, "Flash memory".)
//
// The core works in 4 KB erase units (core/storage/storage.h STORAGE_SECTOR): one erase here is two sectors.
// The area: 0x08050000 to the end of the flash, 704 KB (memory.ld ends the application below it):
//   0x00000 open-firmware "EEPROM" image, 64 KB
//   0x10000 settings, 32 KB            0x18000 journal, 8 KB            0x1F000 RadioVibe's format mark
//   0x20000 open-firmware "flash" image, to 0xB0000 (576 KB: the codeplug's records reach about 0x8EB60 of it)
// The "flash" image starts 0x20000 after the "EEPROM" image, as the codeplug editor's files lay them out
// An HA2 that ran the stock firmware has the stock image's upper part in this area. Without the mark, the first start
// erases the area (whatever isn't blank already) and then writes the mark, so the core finds blank storage, never the
// stock code read as a codeplug.
#include <string.h>
#include "ha2.h"
#include "hal_flash.h"
#include "hal_time.h"
#include "hal_watchdog.h"
#include "FreeRTOS.h"
#include "task.h"

#define AREA_BASE	0x08050000u
#define AREA_SIZE	0x000B0000u
#define BANK2_START	0x08080000u
#define SECTOR		2048u
#define ERASE_UNIT	4096u
#define MARK_OFF	0x1F000u

#define FLASH_REGS(b2)	((b2) ? 0x40022040u : 0x40022000u)
#define F_UNLOCK(r)	(*(volatile uint32_t *)((r) + 0x04u))
#define F_STS(r)	(*(volatile uint32_t *)((r) + 0x0Cu))
#define F_CTRL(r)	(*(volatile uint32_t *)((r) + 0x10u))
#define F_ADDR(r)	(*(volatile uint32_t *)((r) + 0x14u))
#define STS_OBF		(1u << 0)	// operation busy
#define STS_PRGMERR	(1u << 2)
#define STS_EPPERR	(1u << 4)
#define STS_ODF		(1u << 5)	// operation done
#define CTRL_FPRGM	(1u << 0)
#define CTRL_SECERS	(1u << 1)
#define CTRL_ERSTR	(1u << 6)
#define CTRL_OPLK	(1u << 7)
#define KEY1		0x45670123u
#define KEY2		0xCDEF89ABu
#define SPINS		20000000u

static const uint8_t mark[16] = "RadioVibe store1";

static const hal_flash_map_t map = {
	.settings_addr = 0x10000u,
	.settings_size = 0x08000u,
	.journal_addr = 0x18000u,
	.openfw_eeprom = 0x00000u,
	.openfw_flash = 0x20000u,
	.openfw_end = 0xB0000u,
};

static uint32_t regs_for(uint32_t addr)
{
	return FLASH_REGS(addr >= BANK2_START);
}

static void unlock(uint32_t r)
{
	if (F_CTRL(r) & CTRL_OPLK) {
		F_UNLOCK(r) = KEY1;
		F_UNLOCK(r) = KEY2;
	}
}

static bool wait_done(uint32_t r)
{
	for (uint32_t i = 0; i < SPINS && (F_STS(r) & STS_OBF); i++) {
	}
	uint32_t st = F_STS(r);
	F_STS(r) = STS_PRGMERR | STS_EPPERR | STS_ODF;
	return !(st & STS_OBF) && !(st & (STS_PRGMERR | STS_EPPERR));
}

static bool sector_blank(uint32_t a)
{
	const uint32_t *p = (const uint32_t *)a;
	for (uint32_t i = 0; i < SECTOR / 4u; i++) {
		if (p[i] != 0xFFFFFFFFu) {
			return false;
		}
	}
	return true;
}

static bool erase_sector(uint32_t a)
{
	if (sector_blank(a)) {
		return true;
	}
	uint32_t r = regs_for(a);
	unlock(r);
	F_STS(r) = STS_PRGMERR | STS_EPPERR | STS_ODF;
	F_CTRL(r) |= CTRL_SECERS;
	F_ADDR(r) = a;
	F_CTRL(r) |= CTRL_ERSTR;
	bool ok = wait_done(r);
	F_CTRL(r) &= ~CTRL_SECERS;
	F_CTRL(r) |= CTRL_OPLK;
	return ok && sector_blank(a);
}

// Programs halfwords, the unit every AT32F403A takes (as the F103 it is compatible with). A byte that shares its
// halfword with one already written is merged with it: that halfword is programmed again with only bits going from
// 1 to 0, and the result read back; the core writes records at aligned starts, so it rarely happens
static bool program(uint32_t a, const uint8_t *d, uint32_t n)
{
	bool ok = true;
	uint32_t r = 0;
	uint32_t end = a + n;
	for (uint32_t h = a & ~1u; h < end && ok; h += 2u) {
		volatile uint16_t *p = (volatile uint16_t *)h;
		uint16_t cur = *p, want = cur;
		for (uint32_t b = 0; b < 2u; b++) {
			uint32_t at = h + b;
			if (at >= a && at < end) {
				want = (uint16_t)((want & ~(0xFFu << (8u * b))) | ((uint16_t)d[at - a] << (8u * b)));
			}
		}
		if (want == cur) {
			continue;
		}
		if ((cur & want) != want) {
			ok = false;	// a bit would have to go from 0 to 1: the caller didn't erase first
			break;
		}
		uint32_t rh = regs_for(h);
		if (rh != r) {
			if (r != 0u) {
				F_CTRL(r) &= ~CTRL_FPRGM;
				F_CTRL(r) |= CTRL_OPLK;
			}
			r = rh;
			unlock(r);
			F_STS(r) = STS_PRGMERR | STS_EPPERR | STS_ODF;
			F_CTRL(r) |= CTRL_FPRGM;
		}
		*p = want;
		ok = wait_done(r) && *p == want;
	}
	if (r != 0u) {
		F_CTRL(r) &= ~CTRL_FPRGM;
		F_CTRL(r) |= CTRL_OPLK;
	}
	return ok;
}

static bool in_area(uint32_t addr, uint32_t len)
{
	return addr <= AREA_SIZE && len <= AREA_SIZE - addr;
}

static bool rd(uint32_t addr, void *buf, uint32_t len)
{
	if (!in_area(addr, len)) {
		return false;
	}
	memcpy(buf, (const void *)(AREA_BASE + addr), len);
	return true;
}

static bool wr(uint32_t addr, const void *buf, uint32_t len)
{
	if (!in_area(addr, len)) {
		return false;
	}
	return program(AREA_BASE + addr, (const uint8_t *)buf, len);
}

static bool er(uint32_t addr)
{
	if (!in_area(addr, ERASE_UNIT) || (addr % ERASE_UNIT) != 0u) {
		return false;
	}
	return erase_sector(AREA_BASE + addr) && erase_sector(AREA_BASE + addr + SECTOR);
}

bool ha2_flash_formatted(void)
{
	return memcmp((const void *)(AREA_BASE + MARK_OFF), mark, sizeof(mark)) == 0;
}

// The first start's erase of the whole area, with progress for the caller to draw (percent). Between sectors it gives
// the other tasks a turn, so the idle task keeps feeding the watchdog
bool ha2_flash_format(void (*progress)(uint8_t percent))
{
	uint32_t n = AREA_SIZE / SECTOR;
	for (uint32_t i = 0; i < n; i++) {
		if (!erase_sector(AREA_BASE + i * SECTOR)) {
			return false;
		}
		if (progress != NULL && (i % 8u) == 0u) {
			progress((uint8_t)(i * 100u / n));
		}
		if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
			vTaskDelay(1);
		} else {
			hal_watchdog_feed();
		}
	}
	return program(AREA_BASE + MARK_OFF, mark, sizeof(mark));
}

static bool init(void)
{
	return ha2_flash_formatted();
}

hal_flash_t ha2_flash = {
	.init = init,
	.size = AREA_SIZE,
	.erase_size = ERASE_UNIT,
	.read = rd,
	.write = wr,
	.erase = er,
	.map = &map,
};
