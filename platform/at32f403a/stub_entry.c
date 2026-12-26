// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// Runtime entry to the AT32F403A flash stub (CONFIG_STUB_ENTRY, docs/spec/debuglink.md 3.18, docs/spec/stub-at32f403a.md 3),
// platform/gd32f30x/stub_entry.c for this part.
//
// These radios have no RAM to spare for a staging buffer, so the core loads the image into the display's frame buffer
// with the UI held (core/stubentry, hal_system_t.enter_stub_staged) and calls here once it verifies. The image is linked
// to run at the SRAM base, which the firmware's .data and .bss hold until the jump, so this masks everything, stops the
// DMA channels (one still writing into SRAM would corrupt the copy), copies the image down to the SRAM base and jumps
// there. Code stays in flash and the calling task's stack is above the copy (checked), so the copy overwrites nothing
// it still needs. The clocks, the GPIO levels (power latch) and the host link's USART are kept: the stub polls that USART
// at the rate it runs at (the board names it, at32a_stub_uart), so the host carries on over the same port.
#include "config.h"
#if CONFIG_STUB_ENTRY
#include <stdint.h>
#include "platform.h"
#include "board.h"
#include "hal_watchdog.h"
#include "../../stub/at32f403a/a4stub_header.h"	// the stub's image header and entry registers: one definition
#if CONFIG_CRASH_LOG
#include "hal_crash.h"
#endif
#define STACK_MARGIN		256u		// what the copy loop's frame may use below the local it is checked by

_Static_assert(A4STUB_RUN_ADDR == 0x20000000u, "system.c's stub_run_addr");

// The host link's USART (0..4, the platform's USART0..UART4). A board whose host link isn't USART0 says so
__attribute__((weak)) unsigned at32a_stub_uart(void)
{
	return 0;
}

static uint32_t handoff_flags(void)
{
	return (uint32_t)at32a_stub_uart() << A4STUB_ENTRY_UART_SHIFT;
}

// Where the stub's RESET marks the restart as asked for: the firmware's restart-cause word in the kept RAM
static uint32_t soft_mark_addr(void)
{
#if CONFIG_CRASH_LOG
	return (uint32_t)(uintptr_t)&hal_crash_boot()->soft;
#else
	return 0;
#endif
}

bool at32a_stub_image_ok(const uint8_t *img, uint32_t len)
{
	return a4stub_image_ok(img, len, hal_watchdog_timeout_ms() != 0);
}

static void dma_stop(void)
{
	for (uint32_t ch = 0; ch < 7u; ch++) {
		DMA_CHCTL(DMA0_BASE, ch) &= ~DMA_CHCTL_CHEN;
	}
	for (uint32_t ch = 0; ch < 5u; ch++) {
		DMA_CHCTL(DMA1_BASE, ch) &= ~DMA_CHCTL_CHEN;
	}
}

bool at32a_enter_stub_staged(const uint8_t *img, uint32_t len, uint32_t entry)
{
	const uint32_t run = A4STUB_RUN_ADDR;
	const uint32_t src = (uint32_t)(uintptr_t)img;
	uint32_t here = (uint32_t)(uintptr_t)&here;	// the calling task's stack
	if (len == 0 || len > A4STUB_IMAGE_MAX || entry < run || entry >= run + len) {
		return false;
	}
	// The copy goes downward (destination at or below the source), so a forward word copy is safe even where the
	// spans overlap; the stack must lie above what is overwritten
	if (src < run || here - STACK_MARGIN < run + len) {
		return false;
	}
	if (!at32a_stub_image_ok(img, len)) {
		return false;		// checked at ENTER already; again here, whoever calls this
	}
	uint32_t flags = handoff_flags();
	uint32_t mark = soft_mark_addr();
	uint32_t hclk = SystemCoreClock;
	board_rf_safe();		// transmitter off; the power latch and the display stay as they are
	at32a_watchdog_stretch();	// the watchdog keeps running: the stub feeds it (docs/spec/stub-at32f403a.md 3)

	__disable_irq();
	SysTick->CTRL = 0;
	for (unsigned i = 0; i < sizeof(NVIC->ICER) / sizeof(NVIC->ICER[0]); i++) {
		NVIC->ICER[i] = 0xFFFFFFFFu;
		NVIC->ICPR[i] = 0xFFFFFFFFu;
	}
	dma_stop();			// the host link's receive DMA among them: the stub polls the USART
	__DSB();

	volatile uint32_t *dst = (volatile uint32_t *)(uintptr_t)run;
	const volatile uint32_t *from = (const volatile uint32_t *)(uintptr_t)src;
	for (uint32_t i = 0; i < (len + 3u) / 4u; i++) {
		dst[i] = from[i];
	}
	__DSB();
	__ISB();

	// Thread mode on the main stack (CONTROL = 0 also drops the FPU context flag); the stub sets its own SP first
	register uint32_t r0 __asm("r0") = flags;
	register uint32_t r1 __asm("r1") = hclk;
	register uint32_t r2 __asm("r2") = mark;
	uint32_t pc = entry | 1u;
	__asm volatile(
		"msr control, %[zero]\n\t"
		"isb\n\t"
		"bx %[pc]\n\t"
		:
		: [zero] "r"(0u), [pc] "r"(pc), "r"(r0), "r"(r1), "r"(r2)
		: "memory");
	__builtin_unreachable();
}

#endif	// CONFIG_STUB_ENTRY
