// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 GNSS: the receiver on USART1 (the platform's USART0; RX PA10, TX PA9), 115200 8N1, through the platform's GPS
// driver (gps_uart/), with its supply on PA8, as the stock firmware runs it (pins.h). Stock sends it nothing that the
// default output needs: its NMEA (GGA, RMC and the rest) is parsed as it comes. The driver powers it at start-up,
// listens for a first valid sentence, and from then on follows Settings > Location > GPS
#include "config.h"
#include "ha2.h"
#include "pins.h"
#include "mcu_io.h"
#include "gps_uart/gps_uart.h"

#if CONFIG_GPS	// off: the driver and its interrupt handler are left out, and the radio has no GPS

#define PORT_OF(p)		PORT_OF_(p)
#define PORT_OF_(port, mask)	port
#define MASK_OF(p)		MASK_OF_(p)
#define MASK_OF_(port, mask)	mask

static void gps_power(bool on)
{
	mcu_pin_write(PIN_GPS_POWER, on);
}

static const mcu_gps_cfg_t gps = {
	.uart = MCU_USART1, .irq = MCU_USART1_IRQn,
	.rx_port = PORT_OF(PIN_GPS_RX), .rx_pin = MASK_OF(PIN_GPS_RX),
	.baud = 115200,
	// A cold receiver can take a few seconds to its first sentence after the supply comes on
	.listen_ms = 8000,
	.power = gps_power,
	.tx_port = PORT_OF(PIN_GPS_TX), .tx_pin = MASK_OF(PIN_GPS_TX),
	.setup_n = 0, .setup = 0,
};

void MCU_USART1_HANDLER(void)
{
	mcu_gps_irq();
}

void ha2_gps_init(void)
{
	mcu_pin_out(PIN_GPS_POWER, false, false);
	mcu_gps_init(&gps);
}
#endif
