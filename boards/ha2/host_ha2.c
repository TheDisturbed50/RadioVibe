// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 host port: the programming cable on the part's USART3 (the platform's USART2), PB10 TX / PB11 RX, 115200 8N1. The
// stock firmware's factory CPS protocol and its tuning mode read this USART (its init 0x080A6840, interrupt ring
// 0x20014245 read by 0x080255A4 for the CPS state machine 0x080387C8; replies through 0x080255D8). Bring-ups 1-14 had
// it on USART1 (PA9 / PA10), which stock reads for its GPS position instead (ring 0x20015C6E, parser 0x080232DC).
// Received bytes land in a ring by DMA (no interrupt can lose one); sending waits for
// each byte, which at 115200 baud is about 87 us. The cable has no detect line (PROBE7), so the port is always up.
#include <stddef.h>
#include "ha2.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"
#include "FreeRTOS.h"
#include "task.h"

#define HOST_BAUD	115200u
#define RING_LEN	1024u

static uint8_t ring[RING_LEN];
static uint16_t rd_pos;

static bool start(void)
{
	mcu_pin_af(PIN_HOST_TX, 0, false);
	mcu_pin_in(PIN_HOST_RX, MCU_PULL_UP);
	at32a_uart_start_dma(USART2, HOST_BAUD, true, ring, RING_LEN);
	rd_pos = 0;
	return true;
}

static bool connected(void)
{
	return true;
}

static size_t available(void)
{
	uint16_t wr = at32a_uart_dma_pos(RING_LEN);
	return (size_t)((wr + RING_LEN - rd_pos) % RING_LEN);
}

static size_t rd(uint8_t *buf, size_t max)
{
	size_t n = 0;
	(void)at32a_uart_dma_error(USART2, RING_LEN);	// clears an overrun or framing flag; the byte stays in the ring
	while (n < max && available() > 0) {
		buf[n++] = ring[rd_pos];
		rd_pos = (uint16_t)((rd_pos + 1u) % RING_LEN);
	}
	return n;
}

static bool wait_rx(uint32_t timeout_ms)
{
	uint32_t t0 = hal_millis();
	while (available() == 0) {
		if (hal_millis() - t0 >= timeout_ms) {
			return false;
		}
		vTaskDelay(1);
	}
	return true;
}

static size_t wr(const uint8_t *buf, size_t len)
{
	for (size_t i = 0; i < len; i++) {
		at32a_uart_put(USART2, buf[i]);
	}
	return len;
}

// The flash stub talks on the same USART (platform/at32f403a/stub_entry.c, entry r0)
unsigned at32a_stub_uart(void)
{
	return 2u;	// USART2 in the platform's numbering
}

const hal_stream_t ha2_host_uart = {
	.start = start,
	.connected = connected,
	.read = rd,
	.wait_rx = wait_rx,
	.write = wr,
};
