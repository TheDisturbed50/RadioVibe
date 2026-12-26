// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// AT32F403A internal flash: sector erase and halfword program (Artery AT32F403A reference manual, "Flash memory": the
// unlock key pair, SECERS / FPRGM with ERSTR, the STS busy and error flags, written 1 to clear). 1 MB parts have a
// second bank from 0x08080000 with its own unlock, status, control and address registers (0x40022044 up). Both banks
// have 2 KB sectors. Halfword programming is what boards/ha2/flash_ha2.c uses on the radio (proven there).
// The stub runs from SRAM, so the CPU keeps going while the flash is busy. Nothing here touches the user system data
// (option bytes), its unlock or the access protection.
#include "at32f403a.h"
#include "a4stub.h"
#include "a4stub_flash.h"
#include "a4stub_uart.h"

#define F_UNLOCK(b)	AT32A_REG(FMC_BASE + ((b) ? 0x44u : 0x04u))
#define F_STS(b)	AT32A_REG(FMC_BASE + ((b) ? 0x4Cu : 0x0Cu))
#define F_CTRL(b)	AT32A_REG(FMC_BASE + ((b) ? 0x50u : 0x10u))
#define F_ADDR(b)	AT32A_REG(FMC_BASE + ((b) ? 0x54u : 0x14u))

#define STS_OBF		(1u << 0)	// operation busy
#define STS_PRGMERR	(1u << 2)
#define STS_EPPERR	(1u << 4)
#define STS_ODF		(1u << 5)	// operation done
#define STS_CLEAR	(STS_PRGMERR | STS_EPPERR | STS_ODF)
#define CTRL_FPRGM	(1u << 0)
#define CTRL_SECERS	(1u << 1)
#define CTRL_ERSTR	(1u << 6)
#define CTRL_OPLK	(1u << 7)

#define KEY1		0x45670123u
#define KEY2		0xCDEF89ABu
#define SECTOR		0x800u	// the part's sector, both banks
#define ERASE_MS	1000u	// one sector: tens of ms; more before calling it failed
#define PROGRAM_MS	10u	// one halfword: tens of us

static bool two_banks;

static unsigned bank_of(uint32_t addr)
{
	return two_banks && addr >= A4_BANK1_END ? 1u : 0u;
}

static bool unlock(unsigned b)
{
	if (F_CTRL(b) & CTRL_OPLK) {
		F_UNLOCK(b) = KEY1;
		F_UNLOCK(b) = KEY2;
	}
	return (F_CTRL(b) & CTRL_OPLK) == 0;
}

static void lock(unsigned b)
{
	F_CTRL(b) = CTRL_OPLK;
}

static bool wait_idle(unsigned b, uint32_t ms)
{
	uint32_t t0 = stub_ms();
	while (F_STS(b) & STS_OBF) {
		if (stub_ms() - t0 > ms) {
			return false;
		}
	}
	uint32_t st = F_STS(b);
	F_STS(b) = STS_CLEAR;
	return (st & (STS_PRGMERR | STS_EPPERR)) == 0;
}

void a4flash_init(uint16_t flash_kb)
{
	two_banks = (uint32_t)flash_kb * 1024u > A4_BANK1_END - A4_FLASH_START;
	lock(0);
	if (two_banks) {
		lock(1);
	}
}

static bool blank(uint32_t addr, uint32_t n)
{
	for (uint32_t i = 0; i < n; i += 4u) {
		if (*(const volatile uint32_t *)(addr + i) != 0xFFFFFFFFu) {
			return false;
		}
	}
	return true;
}

static bool erase_sector(uint32_t addr)
{
	if (blank(addr, SECTOR)) {
		return true;
	}
	unsigned b = bank_of(addr);
	if (F_STS(b) & STS_OBF) {
		return false;
	}
	F_STS(b) = STS_CLEAR;
	if (!unlock(b)) {
		return false;
	}
	F_CTRL(b) = CTRL_SECERS;
	F_ADDR(b) = addr;
	F_CTRL(b) = CTRL_SECERS | CTRL_ERSTR;
	__DSB();
	bool ok = wait_idle(b, ERASE_MS);
	lock(b);
	return ok && blank(addr, SECTOR);
}

bool a4flash_erase(uint32_t addr)
{
	return erase_sector(addr) && erase_sector(addr + SECTOR);
}

bool a4flash_program(uint32_t addr, const uint32_t *words, uint32_t n)
{
	bool ok = true;
	int cur = -1;		// the bank whose FPRGM is set
	for (uint32_t i = 0; i < 2u * n && ok; i++) {
		uint32_t a = addr + 2u * i;
		uint16_t want = (uint16_t)(words[i / 2u] >> (16u * (i & 1u)));
		volatile uint16_t *p = (volatile uint16_t *)a;
		if (*p == want) {
			continue;	// already so (0xFFFF over an erased halfword)
		}
		if ((*p & want) != want) {
			ok = false;	// would need a 0 to become 1: not erased
			break;
		}
		unsigned b = bank_of(a);
		if ((int)b != cur) {
			if (cur >= 0) {
				lock((unsigned)cur);
			}
			cur = (int)b;
			F_STS(b) = STS_CLEAR;
			if (!unlock(b)) {
				ok = false;
				cur = -1;
				break;
			}
			F_CTRL(b) = CTRL_FPRGM;
		}
		*p = want;
		__DSB();
		ok = wait_idle(b, PROGRAM_MS) && *p == want;
	}
	if (cur >= 0) {
		lock((unsigned)cur);
	}
	return ok;
}
