// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The flash stub's polled USART (a4stub_uart.h). The firmware received through DMA and may have left the receive and
// transmit DMA requests and the USART's interrupts enabled: the stub turns them off (the DMA channels are stopped and
// the NVIC sources disabled already), clears any overrun, and then reads and writes the data register itself.
#include "at32f403a.h"
#include "a4stub_uart.h"

#define CTL0_RBNEIE	(1u << 5)
#define CTL0_TCIE	(1u << 6)
#define CTL0_TBEIE	(1u << 7)
#define CTL0_PERRIE	(1u << 8)
#define CTL0_IDLEIE	(1u << 4)
#define CTL0_UEN	(1u << 13)
#define CTL2_DENT	(1u << 7)	// DMA transmit
#define RX_RING		256u

static at32a_usart_t *u;
static uint8_t ring[RX_RING];
static uint32_t head, tail;

static at32a_usart_t *const usarts[5] = { USART0, USART1, USART2, UART3, UART4 };

bool uart_start(unsigned index)
{
	if (index >= 5u) {
		return false;
	}
	u = usarts[index];
	if (!(u->CTL0 & CTL0_UEN)) {
		u = 0;
		return false;
	}
	u->CTL0 &= ~(CTL0_RBNEIE | CTL0_TCIE | CTL0_TBEIE | CTL0_PERRIE | CTL0_IDLEIE);
	u->CTL2 &= ~(USART_CTL2_DENR | CTL2_DENT | USART_CTL2_ERRIE);
	(void)u->STAT0;		// clears an overrun, framing or noise flag with the data read
	(void)u->DATA;
	head = tail = 0;
	return true;
}

// Move what the USART holds into the ring; an overrun is cleared (the lost byte fails the frame's CRC, the host retries)
static void pump(void)
{
	if (u == 0) {
		return;
	}
	uint32_t st = u->STAT0;
	if (st & (USART_STAT0_RBNE | USART_STAT0_ORERR | USART_STAT0_FERR | USART_STAT0_NERR)) {
		uint8_t c = (uint8_t)u->DATA;
		if ((st & USART_STAT0_RBNE) && head - tail < RX_RING) {
			ring[head % RX_RING] = c;
			head++;
		}
	}
}

uint32_t uart_read(uint8_t *buf, uint32_t max)
{
	pump();
	uint32_t n = 0;
	while (n < max && tail != head) {
		buf[n++] = ring[tail % RX_RING];
		tail++;
		pump();
	}
	return n;
}

void uart_write(const uint8_t *buf, uint32_t n)
{
	if (u == 0) {
		return;
	}
	for (uint32_t i = 0; i < n; i++) {
		uint32_t t0 = stub_ms();
		while (!(u->STAT0 & USART_STAT0_TBE)) {
			pump();		// a byte from the host while a reply goes out stays
			if (stub_ms() - t0 > 100u) {
				return;		// the USART is stuck: give up on the reply
			}
		}
		u->DATA = buf[i];
		pump();
	}
}

void uart_flush(uint32_t ms)
{
	if (u == 0) {
		return;
	}
	uint32_t t0 = stub_ms();
	while (!(u->STAT0 & USART_STAT0_TC) && stub_ms() - t0 < ms) {
	}
}
