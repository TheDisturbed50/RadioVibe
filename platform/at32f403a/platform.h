// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT32F403A platform services for boards built on it
#ifndef PLATFORM_AT32F403A_H
#define PLATFORM_AT32F403A_H

#include <stdint.h>
#include <stdbool.h>
#include "at32f403a.h"
#include "hal_system.h"

extern uint32_t SystemCoreClock;

typedef struct {
	uint32_t hxtal_hz;	// the crystal
	bool hxtal_bypass;	// an external clock fed in, no crystal
	bool hxtal_div2;	// PREDV0: HXTAL / 2 into the PLL
	uint8_t pll_mul;	// 2..63
} at32a_clock_t;

// HICK first (the bootloader leaves the PLL running), then HEXT and the PLL from the table, stepped above 108 MHz.
// APB1 runs at half the core clock, APB2 at the core clock up to 120 MHz (half above), the USB divider set for 48 MHz
// where the core clock allows it. False when a clock never became stable: the core then runs from whatever it reached (SystemCoreClock
// says what)
bool at32a_clock_init(const at32a_clock_t *c);
uint32_t at32a_apb1_hz(void);
uint32_t at32a_apb2_hz(void);

// System services for board.system (system.c): chip identity, memory reads, reboot
extern const hal_system_t at32a_system;

// Watchdog (watchdog.c): the free watchdog can't be stopped, so before the stub entry it gets its longest
// timeout (about 26 s) and a feed. The stub feeds it from then on
void at32a_watchdog_stretch(void);
// The flash stub entry (stub_entry.c, CONFIG_STUB_ENTRY): the image check and the copy-and-jump the core calls with the
// image staged in the frame buffer (hal_system_t.stub_image_ok / enter_stub_staged); the host link's USART for the
// stub (weak, 0 = USART0)
bool at32a_stub_image_ok(const uint8_t *img, uint32_t len);
bool at32a_enter_stub_staged(const uint8_t *img, uint32_t len, uint32_t entry);
unsigned at32a_stub_uart(void);

// Pin modes (the CTL nibble: MD in the low two bits, CTL in the high two)
#define AT32A_PIN_ANALOG		0x0u
#define AT32A_PIN_IN_FLOAT	0x4u
#define AT32A_PIN_IN_PULL	0x8u
#define AT32A_PIN_OUT_PP		0x3u	// 50 MHz
#define AT32A_PIN_OUT_OD		0x7u
#define AT32A_PIN_AF_PP		0xBu
#define AT32A_PIN_AF_OD		0xFu

typedef enum { AT32A_PULL_NONE, AT32A_PULL_UP, AT32A_PULL_DOWN } at32a_pull_t;

#define AT32A_PIN(n)		((uint16_t)(1u << (n)))

void at32a_gpio_clock(at32a_gpio_t *port);
// For board_rf_safe: the port's clock on, the level, then push-pull output, with plain register writes. Safe in a
// fault handler and before the clocks are set up
void at32a_pin_force(at32a_gpio_t *port, uint16_t pins, bool level);
void at32a_pin_out(at32a_gpio_t *port, uint16_t pins, bool level, bool open_drain);
void at32a_pin_in(at32a_gpio_t *port, uint16_t pins, at32a_pull_t pull);
void at32a_pin_af(at32a_gpio_t *port, uint16_t pins, bool open_drain);
void at32a_pin_analog(at32a_gpio_t *port, uint16_t pins);
// The SWD and JTAG pins (AFIO_PCF0_SWJ_*): AFIO_PCF0_SWJ_SWDP frees PA15, PB3 and PB4, AFIO_PCF0_SWJ_OFF PA13 and PA14
// too (a debugger then has to connect under reset)
void at32a_swj(uint32_t mode);
// EXTI line `line` (0..15) from this port's pin of the same number
void at32a_exti_route(at32a_gpio_t *port, uint8_t line);

static inline void at32a_pin_write(at32a_gpio_t *port, uint16_t pins, bool level)
{
	port->BOP = level ? pins : ((uint32_t)pins << 16);
}

static inline bool at32a_pin_read(at32a_gpio_t *port, uint16_t pin)
{
	return (port->ISTAT & pin) != 0;
}

// ADC0 (adc.c): calibrate and power up once, then read a channel (0..17), 12 bits. Any task may read
void at32a_adc_init(void);
uint16_t at32a_adc_read(uint8_t ch);
// The stream (adc.c): ch converted at hz on ADC2, each reading stored by DMA into buf (len readings, circular)
void at32a_adc_stream_start(uint8_t ch, uint32_t hz, uint16_t *buf, uint16_t len);
void at32a_adc_stream_stop(void);
uint16_t at32a_adc_stream_left(void);	// readings until the DMA wraps
void at32a_adc_stream_ack(void);

// The output stream (out_stream.c): each update request of TIMER5 (MCU_TIM6) moves the next item of buf (len items,
// circular, a byte each or two when wide) to reg by DMA. The half and full interrupts are the caller's
void at32a_out_stream_start(volatile uint32_t *reg, const void *buf, uint16_t len, bool wide);
void at32a_out_stream_stop(void);
uint16_t at32a_out_stream_left(void);	// items until the DMA wraps
void at32a_out_stream_ack(void);

// DAC (dac.c): channel 0 on PA4, 1 on PA5. Init makes the pin analog and starts the channel at 0; write takes 12 bits
void at32a_dac_init(uint8_t ch);
void at32a_dac_write(uint8_t ch, uint16_t value);

// A USART a byte at a time (uart.c): 8N1, receive and its interrupt on, transmit too when tx. The board sets the pins
// and calls at32a_uart_take from its handler: the byte, AT32A_UART_ERROR (overrun, framing, noise) or AT32A_UART_NONE.
// put waits for room
#define AT32A_UART_NONE		(-1)
#define AT32A_UART_ERROR		(-2)
void at32a_uart_start(at32a_usart_t *u, uint32_t baud, bool tx);
void at32a_uart_stop(at32a_usart_t *u);
int32_t at32a_uart_take(at32a_usart_t *u);
void at32a_uart_put(at32a_usart_t *u, uint8_t c);
// Or receive by DMA into ring (len bytes, circular), USART0 only, with the DMA's half and full transfer interrupts
// (AT32A_UART_RX_DMA_IRQn; the handler calls at32a_uart_dma_ack) and the USART's error interrupt on. dma_pos is the
// index the DMA writes next. From the USART's handler, dma_error clears the error flags (framing, noise, overrun) and
// gives the index of the byte they came with, or AT32A_UART_NONE; it must run within a byte's time of the error
#define AT32A_UART_RX_DMA_IRQn	DMA0_Channel4_IRQn
#define AT32A_UART_RX_DMA_HANDLER	DMA0_Channel4_IRQHandler
void at32a_uart_start_dma(at32a_usart_t *u, uint32_t baud, bool tx, uint8_t *ring, uint16_t len);
uint16_t at32a_uart_dma_pos(uint16_t len);
void at32a_uart_dma_ack(void);
int32_t at32a_uart_dma_error(at32a_usart_t *u, uint16_t len);

// USB identity (a board's board_usb_ids): the pair every RadioFoundry radio enumerates with (platform/stm32f4 has the
// reasons), so the host tools find this one too
#define AT32A_USB_VID		0x1FC9
#define AT32A_USB_PID_SERIAL	0x0094
#define AT32A_USB_PID_NETWORK	0x0096

#endif
