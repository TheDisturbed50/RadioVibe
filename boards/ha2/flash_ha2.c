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
// The core sees a 704 KB area, laid out as the open-firmware codeplug and the codeplug editor's files are:
//   0x00000 open-firmware "EEPROM" image, 64 KB
//   0x10000 settings, 32 KB            0x18000 journal, 8 KB            0x1A000 satellite TLEs, 12 KB
//   0x1D000 battery log, 8 KB
//   0x1F000 RadioVibe's format mark
//   0x20000 open-firmware "flash" image, to 0xB0000 (576 KB: the codeplug's records reach about 0x8EB60 of it)
// Most of the "flash" image is a DMR radio's (its ID database), which the HA2 has none of. So only three parts of the
// area are kept, in the top 300 KB of the flash (DATA_BASE; memory.ld lets the application run up to it):
//   area 0x00000-0x20000 (the EEPROM image, settings, journal, mark)   at 0x080CB000
//   area 0x20000-0x2D000 (flash image 0x0000-0xD000: custom data, the boot picture)   at 0x080BE000
//   area 0x9B000-0xB0000 (flash image 0x7B000-0x90000: channels 129-1024)   at 0x080EB000, where it always was
//   area 0x40000-0x4C000 (flash image 0x20000-0x2C000: background picture, custom font) at 0x080A9000
//   0x080B5000-0x080BE000 (36 KB) stays free: bytes there tell an overrun (ha2_flash_overrun)
// The background picture is below the storage, at the top of the application's room (memory.ld ends the image there).
// Older firmware never looks there, so going back to it with a picture loaded leaves the storage alone
// The rest of the area reads blank; a write there of anything but blank bytes fails, an erase does nothing.
// Bringup 32 and older kept the whole area at 0x08050000 (format mark "store1"). The first start of this layout copies
// the first two parts up (the third is already in place), checks the copies, and only then writes its own mark
// ("store2"): a power cut on the way leaves the old copy whole, and the next start copies again (ha2_flash_migrate).
// An HA2 that ran the stock firmware has the stock image's upper part up here. With neither mark, the first start
// erases the storage (whatever isn't blank already) and then writes the mark, so the core finds blank storage, never
// the stock code read as a codeplug.
#include <string.h>
#include "ha2.h"
#include "hal_flash.h"
#include "hal_time.h"
#include "hal_watchdog.h"
#include "FreeRTOS.h"
#include "task.h"

#define AREA_SIZE	0x000B0000u	// the area the core sees
#define DATA_BASE	0x080B5000u	// the storage: the top 300 KB of the flash
#define DATA_END	0x08100000u
#define OLD_BASE	0x08050000u	// bringup 32 and older: the whole area, straight
#define BANK2_START	0x08080000u
#define SECTOR		2048u
#define ERASE_UNIT	4096u
#define MARK_OFF	0x1F000u

#define FLASH_REGS(b2)	((b2) ? 0x40022040u : 0x40022000u)
#define F_UNLOCK(r)	(*(volatile uint32_t *)((r) + 0x04u))
#ifndef HA2_FLASH_TEST	// tests/host/ha2FlashTest.c: status reads as done, the flags written to it clear
#define F_STS(r)	(*(volatile uint32_t *)((r) + 0x0Cu))
#endif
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

static const uint8_t mark[16] = "RadioVibe store2";
static const uint8_t old_mark[16] = "RadioVibe store1";

typedef struct {
	uint32_t lo, hi;	// the area's offsets
	uint32_t at;		// where in the flash
} seg_t;
static const seg_t segs[] = {
	{ 0x00000u, 0x20000u, 0x080CB000u },	// the EEPROM image, settings, journal, mark
	{ 0x20000u, 0x2D000u, 0x080BE000u },	// flash image 0x0000-0xD000: custom data, the boot picture
	{ 0x40000u, 0x4C000u, 0x080A9000u },	// flash image 0x20000-0x2C000: the background picture, the custom font
	{ 0x9B000u, 0xB0000u, 0x080EB000u },	// flash image 0x7B000-0x90000: channels 129-1024 (OLD_BASE + 0x9B000)
};
#define SEGS	(sizeof segs / sizeof segs[0])
_Static_assert(0x080A9000u + 0xC000u <= DATA_BASE && 0x080BE000u >= DATA_BASE && 0x080EB000u + 0x15000u == DATA_END, "the storage's parts (flash_ha2.c)");

// The part holding area offset a, or NULL; *n: the bytes from a to the end of that part, or to the next part
static const seg_t *seg_of(uint32_t a, uint32_t *n)
{
	uint32_t next = AREA_SIZE;
	for (uint32_t i = 0; i < SEGS; i++) {
		if (a >= segs[i].lo && a < segs[i].hi) {
			*n = segs[i].hi - a;
			return &segs[i];
		}
		if (segs[i].lo > a && segs[i].lo < next)
			next = segs[i].lo;
	}
	*n = next - a;
	return NULL;
}

static const hal_flash_map_t map = {
	.settings_addr = 0x10000u,
	.settings_size = 0x08000u,
	.journal_addr = 0x18000u,
	// Satellite tracking's TLE store (core/satellite/store.c: three 4 KB banks), in the blank between the journal and
	// the format mark, inside the first part: it moves with it
	.satellite_addr = 0x1A000u,
	.satellite_size = 0x03000u,
	// The battery log (core/power/battlog.c: two 4 KB units), the rest of that blank before the format mark
	.battlog_addr = 0x1D000u,
	.battlog_size = 0x02000u,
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
#ifdef HA2_FLASH_TEST
	ha2_flash_test_erase(a);	// tests/host/ha2FlashTest.c: the simulated flash does what the controller would
#endif
	bool ok = wait_done(r);
	F_CTRL(r) &= ~CTRL_SECERS;
	F_CTRL(r) |= CTRL_OPLK;
	return ok && sector_blank(a);
}

// Programs halfwords, the unit every AT32F403A takes (as the F103 it is compatible with). Like the F103, it programs
// only a blank halfword (0xFFFF): one already written can't be programmed again, even to clear bits (the controller
// says PRGMERR and leaves it). Most writes land on blank flash. One that changes a halfword already written, with only
// bits going from 1 to 0 (a byte merged into a halfword whose other byte is written, or a record's marker cleared
// from "pending" to "committed", as the satellite store does), goes through its 2 KB sector instead: read into RAM,
// the change made there, the sector erased and written back (rewrite_sector). A power cut during that loses the
// sector; the stores that do this keep their previous copy elsewhere until the new one is complete
static uint16_t rewrite_buf[SECTOR / 2u];

static bool program_halfwords(uint32_t a, const uint8_t *d, uint32_t n);

// The sector holding a, with the bytes [a, a + n) of d written into it, erased and programmed again
static bool rewrite_sector(uint32_t a, const uint8_t *d, uint32_t n)
{
	uint32_t base = a & ~(SECTOR - 1u);
	memcpy(rewrite_buf, (const void *)base, SECTOR);
	memcpy((uint8_t *)rewrite_buf + (a - base), d, n);
	if (!erase_sector(base))
		return false;
	return program_halfwords(base, (const uint8_t *)rewrite_buf, SECTOR) &&
	       memcmp((const void *)base, rewrite_buf, SECTOR) == 0;
}

// Bytes [a, a + n) of d onto halfwords that are blank or already hold them: true when all are written and read back
static bool program_halfwords(uint32_t a, const uint8_t *d, uint32_t n)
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
		if (want == cur || want == 0xFFFFu) {
			continue;	// nothing to do: a blank halfword left blank stays so
		}
		if (cur != 0xFFFFu) {
			ok = false;	// written already: rewrite_sector's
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
#ifdef HA2_FLASH_TEST
		ha2_flash_test_program(h);	// the simulated chip refuses a halfword that isn't blank, as the real one does
#endif
		*p = want;
		ok = wait_done(r) && *p == want;
	}
	if (r != 0u) {
		F_CTRL(r) &= ~CTRL_FPRGM;
		F_CTRL(r) |= CTRL_OPLK;
	}
	return ok;
}

// A write, sector by sector: straight onto blank halfwords, or through rewrite_sector where it changes written ones.
// A bit that would have to go from 0 to 1 fails it (the caller didn't erase first), before anything is changed
static bool program(uint32_t a, const uint8_t *d, uint32_t n)
{
	while (n > 0u) {
		uint32_t base = a & ~(SECTOR - 1u), k = base + SECTOR - a;
		k = k < n ? k : n;
		bool rewrite = false;
		for (uint32_t i = 0; i < k; i++) {
			uint8_t cur = *(const volatile uint8_t *)(a + i);
			if ((cur & d[i]) != d[i])
				return false;
			uint32_t h = (a + i) & ~1u;
			if (cur != d[i] && *(const volatile uint16_t *)h != 0xFFFFu)
				rewrite = true;
		}
		if (!(rewrite ? rewrite_sector(a, d, k) : program_halfwords(a, d, k)))
			return false;
		a += k;
		d += k;
		n -= k;
	}
	return true;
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
	uint8_t *o = buf;
	while (len > 0u) {
		uint32_t n;
		const seg_t *sg = seg_of(addr, &n);
		n = n < len ? n : len;
		if (sg != NULL)
			memcpy(o, (const void *)(sg->at + addr - sg->lo), n);
		else
			memset(o, 0xFF, n);	// not kept: blank
		o += n;
		addr += n;
		len -= n;
	}
	return true;
}

static bool wr(uint32_t addr, const void *buf, uint32_t len)
{
	if (!in_area(addr, len)) {
		return false;
	}
	const uint8_t *d = buf;
	while (len > 0u) {
		uint32_t n;
		const seg_t *sg = seg_of(addr, &n);
		n = n < len ? n : len;
		if (sg != NULL) {
			if (!program(sg->at + addr - sg->lo, d, n))
				return false;
		} else {
			for (uint32_t i = 0; i < n; i++)
				if (d[i] != 0xFFu)
					return false;	// a part this radio doesn't keep: only blank goes there
		}
		d += n;
		addr += n;
		len -= n;
	}
	return true;
}

static bool er(uint32_t addr)
{
	if (!in_area(addr, ERASE_UNIT) || (addr % ERASE_UNIT) != 0u) {
		return false;
	}
	uint32_t n;
	const seg_t *sg = seg_of(addr, &n);
	if (sg == NULL)
		return true;		// not kept: already blank as read
	uint32_t a = sg->at + addr - sg->lo;
	return erase_sector(a) && erase_sector(a + SECTOR);
}

bool ha2_flash_formatted(void)
{
	return memcmp((const void *)(segs[0].at + MARK_OFF), mark, sizeof(mark)) == 0;
}

// The free zone at the bottom of the storage (DATA_BASE up to the second part) is never written by RadioVibe: bytes
// there mean an image larger than the application area was flashed (the stock firmware's runs to 0x080DDF90), so the
// storage under it holds that image's code, whatever the mark above it says
#define FREE_END	0x080BE000u
bool ha2_flash_overrun(void)
{
	for (const uint32_t *p = (const uint32_t *)DATA_BASE; p < (const uint32_t *)FREE_END; p++) {
		if (*p != 0xFFFFFFFFu)
			return true;
	}
	return false;
}

bool ha2_flash_old_layout(void)
{
	return memcmp((const void *)(OLD_BASE + MARK_OFF), old_mark, sizeof(old_mark)) == 0;
}

static void yield(void)
{
	if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
		vTaskDelay(1);
	} else {
		hal_watchdog_feed();
	}
}

// Bringup 32's storage to this layout: the first two parts copied from where they were (OLD_BASE + offset), each 2 KB
// sector erased, written and compared; the old mark's sector last but one, and this layout's mark last. The old copy is
// left as it was until a larger image is written over it. The third part is already where this layout keeps it
bool ha2_flash_migrate(void (*progress)(uint8_t percent))
{
	uint32_t total = (segs[0].hi - segs[0].lo) + (segs[1].hi - segs[1].lo), done = 0;
	for (uint32_t i = 0; i < 2u; i++) {
		for (uint32_t off = segs[i].lo; off < segs[i].hi; off += SECTOR, done += SECTOR) {
			uint32_t to = segs[i].at + off - segs[i].lo;
			const uint8_t *from = (const uint8_t *)(OLD_BASE + off);
			if (!erase_sector(to))
				return false;
			uint32_t n = SECTOR;
			if (i == 0u && off == (MARK_OFF & ~(SECTOR - 1u)))
				n = MARK_OFF - off;	// the old mark stays behind: this layout's goes there at the end
			if (n > 0u && (!program(to, from, n) || memcmp((const void *)to, from, n) != 0))
				return false;
			if (progress != NULL && (off % (8u * SECTOR)) == 0u)
				progress((uint8_t)(done * 100u / total));
			yield();
		}
	}
	return program(segs[0].at + MARK_OFF, mark, sizeof(mark));
}

// The first start's erase of the whole area, with progress for the caller to draw (percent). Between sectors it gives
// the other tasks a turn, so the idle task keeps feeding the watchdog
bool ha2_flash_format(void (*progress)(uint8_t percent))
{
	uint32_t n = (DATA_END - DATA_BASE) / SECTOR;
	for (uint32_t i = 0; i < n; i++) {
		if (!erase_sector(DATA_BASE + i * SECTOR)) {
			return false;
		}
		if (progress != NULL && (i % 8u) == 0u) {
			progress((uint8_t)(i * 100u / n));
		}
		yield();
	}
	return program(segs[0].at + MARK_OFF, mark, sizeof(mark));
}

static bool init(void)
{
	return ha2_flash_formatted() && !ha2_flash_overrun();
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
