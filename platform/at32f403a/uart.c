// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// A USART for a board's simple serial device (a hand microphone or a Bluetooth module): 8N1, transmit on when asked.
// It receives a byte at a time from its receive interrupt (at32a_uart_start; the board's handler calls at32a_uart_take),
// or by DMA into a circular buffer (at32a_uart_start_dma: USART0 or USART2, one at a time), which no interrupt latency can overrun. The
// board sets its pins and owns the interrupt handlers. The GPS receiver has its own driver (gps_uart/)
#include "platform.h"

// The receive DMA: DMA0 channel 4 for USART0_RX, channel 2 for USART2_RX, the part's fixed requests (the F103's map;
// AT32F403A user manual, "DMA"). The channel registers are 0x14 apart from 0x08; the flags and their clear bits are 4
// per channel. One USART receives by DMA at a time (the board's host link)
#define RX_DMA_BASE		DMA0_BASE
static uint32_t rx_dma_ch = 4u;
#define RX_DMA_CH		rx_dma_ch
#define RX_DMA_INTC		DMA_INTC(RX_DMA_BASE)
#define RX_DMA_CHCTL		DMA_CHCTL(RX_DMA_BASE, RX_DMA_CH)
#define RX_DMA_CHCNT		DMA_CHCNT(RX_DMA_BASE, RX_DMA_CH)
#define RX_DMA_CHPADDR		DMA_CHPADDR(RX_DMA_BASE, RX_DMA_CH)
#define RX_DMA_CHMADDR		DMA_CHMADDR(RX_DMA_BASE, RX_DMA_CH)
#define USART_RX_ERRORS		(USART_STAT0_ORERR | USART_STAT0_FERR | USART_STAT0_NERR)

// USART0 is on APB2, the others on APB1
static void clock_on(at32a_usart_t *u, bool on)
{
	volatile uint32_t *en = u == USART0 ? &RCU_APB2EN : &RCU_APB1EN;
	uint32_t bit = u == USART0 ? RCU_APB2EN_USART0EN : u == USART1 ? RCU_APB1EN_USART1EN :
		       u == USART2 ? RCU_APB1EN_USART2EN : u == UART3 ? RCU_APB1EN_UART3EN : RCU_APB1EN_UART4EN;
	if (on) {
		*en |= bit;
	} else {
		*en &= ~bit;
	}
	(void)*en;
}

static void setup(at32a_usart_t *u, uint32_t baud)
{
	clock_on(u, true);
	uint32_t pclk = u == USART0 ? at32a_apb2_hz() : at32a_apb1_hz();
	u->CTL0 = 0;
	u->BAUD = (pclk + baud / 2u) / baud;	// 16x oversampling: integer and fraction at once
	u->CTL1 = 0;
	u->CTL2 = 0;
	(void)u->STAT0;
	(void)u->DATA;
}

void at32a_uart_start(at32a_usart_t *u, uint32_t baud, bool tx)
{
	setup(u, baud);
	u->CTL0 = USART_CTL0_UEN | USART_CTL0_REN | USART_CTL0_RBNEIE | (tx ? USART_CTL0_TEN : 0u);
}

void at32a_uart_start_dma(at32a_usart_t *u, uint32_t baud, bool tx, uint8_t *ring, uint16_t len)
{
	setup(u, baud);
	rx_dma_ch = u == USART2 ? 2u : 4u;
	RCU_AHBEN |= RCU_AHBEN_DMA0EN;
	(void)RCU_AHBEN;
	RX_DMA_CHCTL = 0;
	RX_DMA_INTC = 0xFu << (4u * RX_DMA_CH);
	RX_DMA_CHPADDR = (uint32_t)(uintptr_t)&u->DATA;
	RX_DMA_CHMADDR = (uint32_t)(uintptr_t)ring;
	RX_DMA_CHCNT = len;
	// Peripheral to memory, 8 bits each side
	RX_DMA_CHCTL = DMA_CHCTL_MNAGA | DMA_CHCTL_CMEN | DMA_CHCTL_HTFIE | DMA_CHCTL_FTFIE | DMA_CHCTL_PRIO_HIGH |
		       DMA_CHCTL_CHEN;
	u->CTL2 = USART_CTL2_DENR | USART_CTL2_ERRIE;
	u->CTL0 = USART_CTL0_UEN | USART_CTL0_REN | (tx ? USART_CTL0_TEN : 0u);
}

uint16_t at32a_uart_dma_pos(uint16_t len)
{
	uint32_t left = RX_DMA_CHCNT;
	return (uint16_t)(left == 0u || left > len ? 0u : len - left);
}

void at32a_uart_dma_ack(void)
{
	RX_DMA_INTC = 0xFu << (4u * RX_DMA_CH);
}

int32_t at32a_uart_dma_error(at32a_usart_t *u, uint16_t len)
{
	uint32_t st = u->STAT0;
	if ((st & USART_RX_ERRORS) == 0) {
		return AT32A_UART_NONE;
	}
	// The flags are set with the byte they came with, which the DMA takes a few cycles later: wait for it, so the
	// count holds it. The DMA's read of DATA after the read of STAT0 above clears the flags
	for (uint32_t n = 0; (u->STAT0 & USART_STAT0_RBNE) != 0 && n < 1000u; n++) {
	}
	if ((st & USART_STAT0_RBNE) == 0) {
		(void)u->DATA;	// the DMA had it already: this read clears them. The next byte is a byte time away
	}
	uint16_t pos = at32a_uart_dma_pos(len);
	return pos == 0u ? (int32_t)len - 1 : (int32_t)pos - 1;
}

void at32a_uart_stop(at32a_usart_t *u)
{
	u->CTL0 = 0;
	clock_on(u, false);
}

int32_t at32a_uart_take(at32a_usart_t *u)
{
	uint32_t st = u->STAT0;
	uint8_t c = (uint8_t)u->DATA;	// reading STAT0 then DATA clears RBNE and the error flags
	if (st & USART_RX_ERRORS) {
		return AT32A_UART_ERROR;
	}
	return (st & USART_STAT0_RBNE) ? (int32_t)c : AT32A_UART_NONE;
}

void at32a_uart_put(at32a_usart_t *u, uint8_t c)
{
	while ((u->STAT0 & USART_STAT0_TBE) == 0) {
	}
	u->DATA = c;
}
