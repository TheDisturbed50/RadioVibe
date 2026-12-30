// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 Bluetooth: the module on USART2 remapped to PD5 (TX) / PD6 (RX), 115200 8N1, its supply on PB4 (high = on), as
// the stock firmware runs it (its USART2 set-up 0x0800CC60 with the IOMUX remap 0x2C140401, the supply 0x0800B678).
// It speaks the "+IM_" dialect (drivers/bluetooth/cmd_im), run by drivers/bluetooth (bt_dev.h) from the key scan. This
// file is its transport and the audio path's hooks: the module's audio lines are wired to the BK4819's audio output and
// microphone input, and it opens a headset's audio on AT+BT_CALL=ON (drivers/bluetooth/cmd_im); radio_ha2.c silences
// the radio's own speaker and microphone while the headset carries them
#include "config.h"
#include "ha2.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"

#if CONFIG_BT
#include "bluetooth/bt_dev.h"
#include "bluetooth/cmd_im/bt_cmd_im.h"

#define BT_BAUD			115200u
#define BT_IRQ_PRIORITY		6
// IOMUX_REMAP7 (AT32F403A): USART2_GMUX in bits 20-23, 1 = TX PD5, RX PD6
#define IOMUX_REMAP7		(*(volatile uint32_t *)0x4001002Cu)
#define USART2_GMUX_MASK	(0xFu << 20)
#define USART2_GMUX_PD5_PD6	(1u << 20)

void MCU_USART2_HANDLER(void)
{
	int32_t c = mcu_uart_take(MCU_USART2);
	if (c == MCU_UART_ERROR) {
		bt_dev_error();
	} else if (c != MCU_UART_NONE) {
		bt_dev_byte((uint8_t)c);
	}
}

static bool send(const bt_part_t *parts, uint8_t count)
{
	for (uint8_t k = 0; k < count; k++) {
		const uint8_t *p = parts[k].p;
		for (uint16_t i = 0; i < parts[k].n; i++) {
			mcu_uart_put(MCU_USART2, p[i]);
		}
	}
	return true;
}

static bool supply(bool on)
{
	mcu_pin_write(PIN_BT_POWER, on);
	return true;
}

static void lock(void)
{
	NVIC_DisableIRQ(MCU_USART2_IRQn);
}

static void unlock(void)
{
	NVIC_EnableIRQ(MCU_USART2_IRQn);
}

const bt_port_t bt_port = {
	.cmdset = &bt_cmdset_im,
	.send = send,
	.supply = supply,
	.lock = lock,
	.unlock = unlock,
#if CONFIG_BT_AUDIO
	.radio_audio = ha2_radio_audio,
	.route = ha2_bt_route,
#endif
};

void ha2_bt_init(void)
{
	mcu_pin_out(PIN_BT_POWER, false, false);	// off until the session turns it on (the user's setting)
	mcu_pin_rx(PIN_BT_RX, 0, MCU_PULL_UP);
	mcu_pin_af(PIN_BT_TX, 0, false);
	IOMUX_REMAP7 = (IOMUX_REMAP7 & ~USART2_GMUX_MASK) | USART2_GMUX_PD5_PD6;
	mcu_uart_start(MCU_USART2, BT_BAUD, true);
	bt_dev_init();
	NVIC_SetPriority(MCU_USART2_IRQn, BT_IRQ_PRIORITY);
	NVIC_EnableIRQ(MCU_USART2_IRQn);
}

// From the key scan: PTT while Bluetooth is on and a linked device holds it
uint32_t ha2_bt_scan(void)
{
	uint8_t k = bt_dev_poll(hal_millis());
	return (k & BT_KEY_PTT) != 0u ? 1u << KEY_PTT : 0u;
}
#endif
