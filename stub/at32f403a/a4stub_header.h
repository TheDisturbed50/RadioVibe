// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The AT32F403A flash stub's image header and entry registers (docs/spec/stub-at32f403a.md 3): the one definition shared
// by the stub (a4stub_main.c), the firmware (platform/at32f403a/stub_entry.c) and the host tests. The layout is the
// GD32F30x stub's (stub/gd32f30x/gd32stub_header.h) with this target's own magic, so neither image is taken for the
// other's. Little endian, as the image.
#ifndef A4STUB_HEADER_H
#define A4STUB_HEADER_H

#include <stdbool.h>
#include <stdint.h>

#define A4STUB_HDR_OFFSET	0x10u		// a4stub.ld places .stub_header here
#define A4STUB_HDR_MAGIC	0x48533441u	// "A4SH" in image byte order
#define A4STUB_HDR_LAYOUT	1u
#define A4STUB_HDR_SIZE		16u

// The stub's version, in the header and in HELLO. 1: the first (UART link, 2 KB sectors in both banks, halfword program)
#define A4STUB_VERSION		1u
#define A4STUB_FLAG_FEEDS_WDT	0x00000001u	// feeds the watchdog in every loop that can take time

#define A4STUB_RUN_ADDR		0x20000000u	// the link address: the firmware copies the image here before the jump
#define A4STUB_IMAGE_MAX	(8u * 1024u)	// a4stub.ld refuses a bigger image

// The registers at entry (Thread mode, main stack, interrupts masked, every NVIC source off):
//   r0  A4STUB_ENTRY_* flags, bits 8-15 the host link's USART (0..4: USART1, USART2, USART3, UART4, UART5 in Artery's
//       numbering; the platform's USART0..UART4)
//   r1  the core clock in Hz, as the firmware set it (the stub's timing)
//   r2  where the stub's RESET writes A4STUB_SOFT_MARK (the restart-cause word, docs/spec/crash-log.md 1.3), 0 for none
#define A4STUB_ENTRY_UART_SHIFT	8u
#define A4STUB_SOFT_MARK	0x54464F53u	// "SOFT", CRASH_BOOT_SOFT

typedef struct {
	uint32_t magic;		// A4STUB_HDR_MAGIC
	uint16_t layout;	// A4STUB_HDR_LAYOUT
	uint16_t size;		// A4STUB_HDR_SIZE
	uint32_t version;	// A4STUB_VERSION
	uint32_t flags;		// A4STUB_FLAG_*
} a4stub_header_t;

static inline uint32_t a4stub_hdr_le(const uint8_t *p, unsigned n)
{
	uint32_t v = 0;
	while (n-- > 0) {
		v = (v << 8) | p[n];
	}
	return v;
}

// The image may run here: it has this target's header and, with the watchdog running, the feed flag. Read byte by
// byte: the staging span need not be aligned
static inline bool a4stub_image_ok(const uint8_t *img, uint32_t len, bool wdt_running)
{
	if (img == 0 || len < A4STUB_HDR_OFFSET + A4STUB_HDR_SIZE || len > A4STUB_IMAGE_MAX) {
		return false;
	}
	const uint8_t *h = img + A4STUB_HDR_OFFSET;
	if (a4stub_hdr_le(h, 4) != A4STUB_HDR_MAGIC || a4stub_hdr_le(h + 4, 2) < A4STUB_HDR_LAYOUT ||
	    a4stub_hdr_le(h + 6, 2) < A4STUB_HDR_SIZE || a4stub_hdr_le(h + 8, 4) < 1u) {
		return false;
	}
	return !wdt_running || (a4stub_hdr_le(h + 12, 4) & A4STUB_FLAG_FEEDS_WDT) != 0;
}

#endif
