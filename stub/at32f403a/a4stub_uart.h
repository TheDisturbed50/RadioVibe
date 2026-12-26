// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The flash stub's link: the USART the firmware's host link runs on, polled (no interrupts, no DMA), at the baud rate,
// pins and clock the firmware left set up. The host talks to the stub on the same port and rate it used for the
// debug link.
#ifndef A4STUB_UART_H
#define A4STUB_UART_H

#include <stdbool.h>
#include <stdint.h>

// Take over USART index (0..4: the platform's USART0..UART4); false for an index that doesn't exist or a USART that
// isn't enabled (the stub then has no link and waits for the watchdog or a power cycle)
bool uart_start(unsigned index);
// Received bytes, up to max; 0 when none
uint32_t uart_read(uint8_t *buf, uint32_t max);
// Send bytes (blocks)
void uart_write(const uint8_t *buf, uint32_t n);
// Wait until the last byte has left the shift register, at most ms
void uart_flush(uint32_t ms);

// Time (a4stub_main.c): milliseconds since start, from the cycle counter
uint32_t stub_ms(void);
void stub_feed(void);		// feed the watchdog (stub_ms does too)
void stub_delay_ms(uint32_t ms);

#endif
