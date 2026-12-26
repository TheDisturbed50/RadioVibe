// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The AT32F403A flash stub's entry and main loop (docs/spec/stub-at32f403a.md), the GD32F30x stub's
// (stub/gd32f30x/gd32stub_main.c) with a UART link in place of USB. The firmware copies the image to 0x20000000 and
// jumps to a4stub_entry with interrupts masked, every NVIC source off, the DMA channels stopped and the entry registers
// of a4stub_header.h (r0 flags with the host link's USART, r1 the core clock, r2 the restart-cause word). The clocks,
// the GPIO levels and the USART's set-up are as the firmware left them. The stub never enables an interrupt: it polls
// the USART and runs until a RESET request or a power cycle.
//
// Nothing here is a board fact: the USART comes in r0, the bootloader's end in the host's board record (CONFIG,
// a4stub.h); until then the stub reads the internal flash and writes nothing (stub/common/stubeng.h).
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "at32f403a.h"
#include "a4stub.h"
#include "stubeng.h"
#include "a4stub_flash.h"
#include "a4stub_uart.h"

#define IDLE_MS			200u	// a request that stops arriving for this long is dropped (as the debug link's)
#define CLOCK_DEFAULT_HZ	8000000u	// HICK, if the firmware passed no clock

extern uint32_t _sbss, _ebss, _estack;
void stub_main(uint32_t flags, uint32_t hclk, uint32_t soft_mark) __attribute__((noreturn, used));

// First bytes of the image (the linker puts .entry at 0x20000000): set the stack, keep r0-r2, go to C
__attribute__((naked, section(".entry"))) void a4stub_entry(void)
{
	__asm volatile(
		"ldr r3, =_estack\n\t"
		"mov sp, r3\n\t"
		"b stub_main\n\t"
		".ltorg\n\t");
}

// ---- freestanding C library pieces the compiler may call

void *memcpy(void *dst, const void *src, size_t n)
{
	uint8_t *d = dst;
	const uint8_t *s = src;
	while (n-- > 0) {
		*d++ = *s++;
	}
	return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
	uint8_t *d = dst;
	const uint8_t *s = src;
	if (d < s) {
		while (n-- > 0) {
			*d++ = *s++;
		}
	} else {
		while (n-- > 0) {
			d[n] = s[n];
		}
	}
	return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
	const uint8_t *x = a, *y = b;
	for (; n > 0; n--, x++, y++) {
		if (*x != *y) {
			return *x - *y;
		}
	}
	return 0;
}

void *memset(void *dst, int c, size_t n)
{
	uint8_t *d = dst;
	while (n-- > 0) {
		*d++ = (uint8_t)c;
	}
	return dst;
}

// ---- time: the cycle counter at the clock the firmware left running

static uint32_t cycles_per_ms;
static uint32_t last_cyc, acc_cyc, now_ms;
static uint32_t soft_mark_addr;

// The image header (a4stub_header.h), at A4STUB_HDR_OFFSET by the linker script. The firmware reads it before the copy
// and the jump (docs/spec/stub-at32f403a.md 3)
_Static_assert(sizeof(a4stub_header_t) == A4STUB_HDR_SIZE, "the image header is 16 bytes");
__attribute__((section(".stub_header"), used)) const a4stub_header_t a4stub_header = {
	.magic = A4STUB_HDR_MAGIC,
	.layout = A4STUB_HDR_LAYOUT,
	.size = A4STUB_HDR_SIZE,
	.version = A4STUB_VERSION,
	.flags = A4STUB_FLAG_FEEDS_WDT,
};

// The watchdog (WDT, the F103's IWDG): the firmware started it and nothing but a reset stops it, so the stub feeds it
// everywhere it can spend time. A write to its control register while it isn't running does nothing
void stub_feed(void)
{
	FWDGT_CTL = 0xAAAAu;
}

static void port_feed(void *ctx)
{
	(void)ctx;
	stub_feed();
}

// Every loop that waits reads the time here (the main loop, the flash busy waits, the UART waits, the delays), so it
// feeds the watchdog too
uint32_t stub_ms(void)
{
	stub_feed();
	uint32_t c = DWT->CYCCNT;
	acc_cyc += c - last_cyc;
	last_cyc = c;
	now_ms += acc_cyc / cycles_per_ms;
	acc_cyc %= cycles_per_ms;
	return now_ms;
}

void stub_delay_ms(uint32_t ms)
{
	uint32_t t0 = stub_ms();
	while (stub_ms() - t0 < ms) {
	}
}

// ---- the port the protocol engine drives

static stubeng_port_t port;

static void port_write(void *ctx, const uint8_t *buf, uint32_t n)
{
	(void)ctx;
	uart_write(buf, n);
}

static void port_read(void *ctx, uint32_t addr, void *dst, uint32_t n)
{
	(void)ctx;
	memcpy(dst, (const void *)(uintptr_t)addr, n);
}

static bool port_erase(void *ctx, unsigned sector)
{
	(void)ctx;
	return a4flash_erase(stubeng_sector_addr(&port.flash, sector));
}

static bool port_program(void *ctx, uint32_t addr, const uint32_t *words, uint32_t n)
{
	(void)ctx;
	return a4flash_program(addr, words, n);
}

// CONFIG: the board record gives the bootloader's end
static bool port_configure(void *ctx, const uint8_t *rec, uint32_t n, stubeng_config_t *out)
{
	(void)ctx;
	a4_board_t b;
	if (!a4_board_parse(rec, n, &b)) {
		return false;
	}
	out->app_base = b.app_base;
	return true;
}

static void port_reset(void *ctx)
{
	(void)ctx;
	uart_flush(200);	// the RESET reply leaves first
	stub_delay_ms(20);
	if (soft_mark_addr != 0) {
		*(volatile uint32_t *)(uintptr_t)soft_mark_addr = A4STUB_SOFT_MARK;	// asked for: not the watchdog
	}
	__DSB();
	NVIC_SystemReset();
}

static stubeng_t engine;
// The soft mark goes above the stub's own RAM (the kept words lie at the top of SRAM on every board), never into it
static bool soft_mark_ok(uint32_t a)
{
	return a % 4u == 0 && a >= (uint32_t)(uintptr_t)&_estack && a < 0x20038000u;
}

void stub_main(uint32_t flags, uint32_t hclk, uint32_t soft_mark)
{
	stub_feed();			// first: the firmware stretched the watchdog for the copy and the jump, nothing more
	for (uint32_t *p = &_sbss; p < &_ebss; p++) {
		*p = 0;
	}
	soft_mark_addr = soft_mark_ok(soft_mark) ? soft_mark : 0;
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CYCCNT = 0;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
	cycles_per_ms = (hclk != 0 ? hclk : CLOCK_DEFAULT_HZ) / 1000u;

	uint16_t flash_kb = AT32A_FLASH_SIZE_KB;
	a4flash_init(flash_kb);
	port.name = A4STUB_NAME;
	port.version = A4STUB_VERSION;
	port.magic = A4STUB_MAGIC;
	port.flash = a4_flash(flash_kb);
	port.peek = a4_peek_ranges;
	port.npeek = sizeof(a4_peek_ranges) / sizeof(a4_peek_ranges[0]);
	port.write = port_write;
	port.read = port_read;
	port.erase = port_erase;
	port.program = port_program;
	port.reset = port_reset;
	port.configure = port_configure;
	port.feed = port_feed;
	if (uart_start((flags >> A4STUB_ENTRY_UART_SHIFT) & 0xFFu)) {
		port.flags |= A4_HELLO_LINK_KEPT;	// the host carries on over the same port, as an adopted USB device
	}
	stubeng_init(&engine, &port);

	uint32_t last_rx = stub_ms();
	for (;;) {
		uint8_t buf[64];
		uint32_t n = uart_read(buf, sizeof(buf));
		if (n > 0) {
			stubeng_feed(&engine, buf, n);
			last_rx = stub_ms();
		} else if (stub_ms() - last_rx > IDLE_MS) {
			stubeng_idle(&engine);
			last_rx = stub_ms();
		}
	}
}
