/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 The RadioVibe Authors */
/* Ailunce (Retevis) HA2, AT32F403AVGT7: 1 MB flash, SRAM 224 KB (the EOPB0 option the stock firmware runs with: its
 * initial stack pointer is 0x2002AE88). The vendor bootloader holds 0x08000000..0x08003FFF and starts the image at
 * 0x08004000 (board.mk APP_BASE). The image may run to 0x080A9000 (660 KB); above it are the background picture and the custom
 * font (48 KB) and the storage, the top 300 KB (flash_ha2.c).
 * The initial stack pointer in the vector table is the stock image's own, 0x2002AE88: the bootloader's update mode
 * writes and starts images whose first word is that, and whether it checks the word isn't known, so this image keeps
 * it. RAM ends there; the 20 KB above KEPT stay unused until the bootloader is known not to care.
 * The layout is the platform's (platform/at32f403a/common.ld). */

MEMORY
{
	/* The application ends at 0x080A9000: the flash above it is RadioVibe's own (flash_ha2.c). Bringup 32 and
	 * older kept it from 0x08050000: an image past that is installed only once a radio has moved it (bringup 33's
	 * first start), which the radio says on the debug link (features STORE_TOP) */
	FLASH  (rx)  : ORIGIN = __app_start, LENGTH = 0x080A9000 - __app_start
	RAM    (xrw) : ORIGIN = 0x20000000, LENGTH = 0x2AE88
	/* The crash record and the restart cause's words, kept across a reset (platform/at32f403a/common.ld) */
	KEPT   (rw)  : ORIGIN = 0x20000000 + 0x2AE88, LENGTH = 272
}

INCLUDE common.ld
