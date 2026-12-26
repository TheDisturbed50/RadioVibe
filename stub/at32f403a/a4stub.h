// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The AT32F403A flash stub's target facts (docs/spec/stub-at32f403a.md): the flash map the protocol engine sees, PEEK's
// ranges, and the board record the host sends in CONFIG. The protocol engine is shared (stub/common/stubeng.h);
// a4stub_main.c is the glue, a4stub_board.c checks a board record (portable, host tested).
#ifndef A4STUB_H
#define A4STUB_H

#include <stdbool.h>
#include <stdint.h>
#include "a4stub_header.h"
#include "stubeng.h"

#define A4STUB_NAME		"A4STUB"
#define A4STUB_MAGIC		0x41345342u	// 'A4SB': ERASE and RESET carry it (big endian on the wire)

#define A4_FLASH_START		0x08000000u
#define A4_BANK1_END		0x08080000u	// bank 1 (its registers at 0x40022000) ends here; bank 2 follows on 1 MB parts
// The engine's sectors are 4 KB everywhere: two of the part's 2 KB sectors in either bank. The map covers the part's
// flash, up to the family's largest (1 MB, 256 sectors)
#define A4_SECTOR_SIZE		0x1000u
#define A4_STUB_SECTORS		256u
#define A4_STUB_FLASH_MAX	(A4_STUB_SECTORS * A4_SECTOR_SIZE)
// No board record opens sector 0 for writing; each board's bootloader end comes in its record
#define A4_MIN_APP_BASE		0x08001000u

// The board record (CONFIG payload, big endian), the GD32F30x stub's layout 1: board id, layout, 0, the application
// base. The stub drives no board pin
#define A4_REC_LEN		8u
#define A4_REC_LAYOUT		1u
enum {
	A4_REC_BOARD		= 0,	// u8, nonzero: the host's board id, echoed by HELLO
	A4_REC_FORMAT		= 1,	// u8, A4_REC_LAYOUT
	A4_REC_ZERO		= 2,	// u16 reserved, 0
	A4_REC_APP_BASE		= 4,	// u32: the first writable flash address, the end of the bootloader
};

// HELLO flags (the target's bits): the host link's USART taken over as it was (the host tools' "adopted" bit)
#define A4_HELLO_LINK_KEPT	0x01u

typedef struct {
	uint8_t board;
	uint32_t app_base;
} a4_board_t;

// Check a board record and decode it. The application base is only decoded here; the engine checks it against the
// flash map
bool a4_board_parse(const uint8_t *rec, uint32_t n, a4_board_t *b);

extern const stubeng_run_t a4_sector_runs[1];
extern const stubeng_range_t a4_peek_ranges[3];
// The engine's flash description for a part with flash_kb of flash (cut to A4_STUB_FLASH_MAX)
stubeng_flash_t a4_flash(uint16_t flash_kb);

#endif
