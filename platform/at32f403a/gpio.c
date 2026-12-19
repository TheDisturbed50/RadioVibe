// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT32F403A pin set-up: four bits a pin in CTL0 / CTL1 (at32f403a.h)
#include "platform.h"

void at32a_gpio_clock(at32a_gpio_t *port)
{
	RCU_APB2EN |= (RCU_APB2EN_PAEN << GPIO_PORT_INDEX(port)) | RCU_APB2EN_AFEN;
	(void)RCU_APB2EN;
}

// A read-modify-write of both control words: interrupts masked, so a task or handler that changes another pin of the
// port in between (the RF bus and the receiver's I2C share port B) isn't undone
static void pin_cfg(at32a_gpio_t *port, uint16_t pins, uint32_t nibble)
{
	uint32_t primask = __get_PRIMASK();
	__disable_irq();
	uint32_t ctl0 = port->CTL0;
	uint32_t ctl1 = port->CTL1;
	for (uint32_t n = 0; n < 16u; n++) {
		if ((pins & (1u << n)) == 0) {
			continue;
		}
		if (n < 8u) {
			ctl0 = (ctl0 & ~(0xFu << (4u * n))) | (nibble << (4u * n));
		} else {
			ctl1 = (ctl1 & ~(0xFu << (4u * (n - 8u)))) | (nibble << (4u * (n - 8u)));
		}
	}
	port->CTL0 = ctl0;
	port->CTL1 = ctl1;
	__set_PRIMASK(primask);
}

void at32a_pin_force(at32a_gpio_t *port, uint16_t pins, bool level)
{
	at32a_gpio_clock(port);
	at32a_pin_write(port, pins, level);	// level first, so the pin never glitches
	pin_cfg(port, pins, AT32A_PIN_OUT_PP);
}

void at32a_pin_out(at32a_gpio_t *port, uint16_t pins, bool level, bool open_drain)
{
	at32a_gpio_clock(port);
	at32a_pin_write(port, pins, level);
	pin_cfg(port, pins, open_drain ? AT32A_PIN_OUT_OD : AT32A_PIN_OUT_PP);
}

void at32a_pin_in(at32a_gpio_t *port, uint16_t pins, at32a_pull_t pull)
{
	at32a_gpio_clock(port);
	if (pull == AT32A_PULL_NONE) {
		pin_cfg(port, pins, AT32A_PIN_IN_FLOAT);
		return;
	}
	at32a_pin_write(port, pins, pull == AT32A_PULL_UP);	// OCTL picks up or down
	pin_cfg(port, pins, AT32A_PIN_IN_PULL);
}

void at32a_pin_af(at32a_gpio_t *port, uint16_t pins, bool open_drain)
{
	at32a_gpio_clock(port);
	pin_cfg(port, pins, open_drain ? AT32A_PIN_AF_OD : AT32A_PIN_AF_PP);
}

void at32a_pin_analog(at32a_gpio_t *port, uint16_t pins)
{
	at32a_gpio_clock(port);
	pin_cfg(port, pins, AT32A_PIN_ANALOG);
}

void at32a_swj(uint32_t mode)
{
	RCU_APB2EN |= RCU_APB2EN_AFEN;
	(void)RCU_APB2EN;
	// The field to 0 first, then the mode: a GD32F303 ignored a direct change from SW-DP only to off (measured on a
	// radio; the pins stayed SWD)
	uint32_t v = AFIO_PCF0 & ~AFIO_PCF0_SWJ_MASK;
	AFIO_PCF0 = v;
	AFIO_PCF0 = v | mode;
}

void at32a_exti_route(at32a_gpio_t *port, uint8_t line)
{
	RCU_APB2EN |= RCU_APB2EN_AFEN;
	(void)RCU_APB2EN;
	uint32_t shift = 4u * (line & 3u);
	AFIO_EXTISS(line >> 2) = (AFIO_EXTISS(line >> 2) & ~(0xFu << shift)) | (GPIO_PORT_INDEX(port) << shift);
}
