// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 display: ST7735S, 160x128 landscape, on the part's SPI4 (SCK PE11, MOSI PE14; CS PE12, D/C PE13, reset PE10).
// The panel is set up with the stock firmware's own sequence and MADCTL 0xA0 (stock 0x080A5F9C; the bring-up probes
// drew with it, colors right with RGB565 high byte first), then drawn through the shared driver's row writer.
#include "ha2.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"
#include "display/st7735/st7735.h"

#define LCD_W		160u
#define LCD_H		128u

// The part's SPI4 at 0x40004000, its clock enable APB1 bit 16, and the IOMUX remap register that routes it to PE11 /
// PE14 (REMAP5, spi4_gmux at bits 31:28 = 0001): as the bring-up probes drove it
#define SPI4_BASE	0x40004000u
#define SPI_CTRL1	(*(volatile uint32_t *)(SPI4_BASE + 0x00u))
#define SPI_STS		(*(volatile uint32_t *)(SPI4_BASE + 0x08u))
#define SPI_DT		(*(volatile uint32_t *)(SPI4_BASE + 0x0Cu))
#define SPI_STS_TDBE	(1u << 1)
#define SPI_STS_BF	(1u << 7)
#define CRM_APB1EN_REG	(*(volatile uint32_t *)0x4002101Cu)
#define CRM_APB1EN_SPI4	(1u << 16)
#define IOMUX_REMAP5	(*(volatile uint32_t *)0x40010028u)

static bool ready;

static inline void spi_put(uint8_t b)
{
	while (!(SPI_STS & SPI_STS_TDBE)) {
	}
	SPI_DT = b;
}

// The last bit out, before D/C may change
static inline void spi_drain(void)
{
	while (!(SPI_STS & SPI_STS_TDBE)) {
	}
	while (SPI_STS & SPI_STS_BF) {
	}
}

static void bus_begin(void)
{
	mcu_pin_write(PIN_LCD_CS, false);
}

static void bus_end(void)
{
	spi_drain();
	mcu_pin_write(PIN_LCD_CS, true);
}

static void bus_cmd(uint8_t c)
{
	spi_drain();
	mcu_pin_write(PIN_LCD_DC, false);
	spi_put(c);
	spi_drain();
	mcu_pin_write(PIN_LCD_DC, true);
}

static void bus_data(const uint8_t *d, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++) {
		spi_put(d[i]);
	}
}

// The panel is set up for RGB order by the stock sequence (MADCTL bit 3 clear), so the driver's swap is not used
static void bus_pixels(const uint16_t *px, uint32_t n, bool swap_rb)
{
	(void)swap_rb;
	for (uint32_t i = 0; i < n; i++) {
		spi_put((uint8_t)(px[i] >> 8));
		spi_put((uint8_t)px[i]);
	}
}

static void bus_reset(bool level)
{
	mcu_pin_write(PIN_LCD_RESET, level);
}

static const st7735_bus_t bus = {
	.begin = bus_begin,
	.end = bus_end,
	.cmd = bus_cmd,
	.data = bus_data,
	.pixels = bus_pixels,
	.reset = bus_reset,
	.delay_ms = hal_delay_ms,
};

static const st7735_t panel = {
	.bus = &bus,
	.type = 0,
	.width = LCD_W,
	.height = LCD_H,
};

// The stock panel set-up (0x080A5F9C): command, count, data..., or 0xFF and a delay in ms
static const uint8_t init_seq[] = {
	0x01, 0, 0xFF, 80,		// software reset
	0x11, 0, 0xFF, 120,		// out of sleep
	0xB1, 3, 0x05, 0x3C, 0x3C,
	0xB2, 3, 0x05, 0x3C, 0x3C,
	0xB3, 6, 0x05, 0x3C, 0x3C, 0x05, 0x3C, 0x3C,
	0xB4, 1, 0x03,
	0xC0, 3, 0x28, 0x08, 0x04,
	0xC1, 1, 0xC0,
	0xC2, 2, 0x0D, 0x00,
	0xC3, 2, 0x8D, 0x2A,
	0xC4, 2, 0x8D, 0xEE,
	0xC5, 1, 0x1A,
	0x36, 1, 0xA0,			// MADCTL: landscape, RGB
	0xE0, 16, 0x04, 0x22, 0x07, 0x0A, 0x2E, 0x30, 0x25, 0x2A, 0x28, 0x26, 0x2E, 0x3A, 0x00, 0x01, 0x03, 0x13,
	0xE1, 16, 0x04, 0x16, 0x06, 0x0D, 0x2D, 0x26, 0x23, 0x27, 0x27, 0x25, 0x2D, 0x3B, 0x00, 0x01, 0x04, 0x13,
	0x3A, 1, 0x05,			// 16 bits a pixel
};

static void put_px(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *px);

static void init(void)
{
	CRM_APB1EN_REG |= CRM_APB1EN_SPI4;
	(void)CRM_APB1EN_REG;
	IOMUX_REMAP5 = (IOMUX_REMAP5 & ~(0xFu << 28)) | (1u << 28);
	mcu_pin_af(PIN_LCD_SCK, 0, false);
	mcu_pin_af(PIN_LCD_MOSI, 0, false);
	mcu_pin_out(PIN_LCD_CS, true, false);
	mcu_pin_out(PIN_LCD_DC, true, false);
	mcu_pin_out(PIN_LCD_RESET, true, false);
	// Master, software CS held high inside, mode 0, MSB first, 8 bits, APB1 / 4 (9 MHz at the stock 36 MHz APB1)
	SPI_CTRL1 = (1u << 9) | (1u << 8) | (1u << 3) | (1u << 2);
	SPI_CTRL1 |= 1u << 6;

	// Reset as stock: high 10 ms, low 50 ms, high 10 ms
	hal_delay_ms(10);
	bus_reset(false);
	hal_delay_ms(50);
	bus_reset(true);
	hal_delay_ms(10);

	bus_begin();
	for (unsigned i = 0; i < sizeof(init_seq);) {
		if (init_seq[i] == 0xFFu) {
			bus_end();
			hal_delay_ms(init_seq[i + 1]);
			bus_begin();
			i += 2;
			continue;
		}
		bus_cmd(init_seq[i]);
		bus_data(&init_seq[i + 2], init_seq[i + 1]);
		i += 2u + init_seq[i + 1];
	}
	bus_end();
	st7735_fill_raw(&panel, 0, 0, LCD_W, LCD_H, 0x0000);
	st7735_display_on(&panel, true);
#if HA2_BOOT_REPORT
	ha2_backlight(100);
	ha2_boot_report(put_px);
#endif
	ready = true;
}

static void put_px(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *px)
{
	uint8_t a[4];
	bus_begin();
	bus_cmd(0x2A);
	a[0] = 0; a[1] = (uint8_t)x; a[2] = 0; a[3] = (uint8_t)(x + w - 1u);
	bus_data(a, 4);
	bus_cmd(0x2B);
	a[1] = (uint8_t)y; a[3] = (uint8_t)(y + h - 1u);
	bus_data(a, 4);
	bus_cmd(0x2C);
	bus_pixels(px, (uint32_t)w * h, false);
	bus_end();
}

// A line of text before the UI runs (the first start's storage set-up): row 0-15, 32 columns
void ha2_display_text(unsigned row, const char *s, uint16_t fg)
{
	ha2_text(put_px, row, s, fg);
}

static void flush(const void *fb, const uint16_t *palette, uint16_t y0, uint16_t y1)
{
	if (ready) {
		st7735_write_rows_indexed(&panel, (const uint8_t *)fb, palette, y0, y1);
	}
}

static void set_backlight(uint8_t percent)
{
	ha2_backlight(percent);
}

static void draw_rgb565(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *px)
{
	if (ready) {
		st7735_write_rect(&panel, x, y, w, h, px);
	}
}

const hal_display_t ha2_display = {
	.width = LCD_W,
	.height = LCD_H,
	.bpp = 4,
	.init = init,
	.flush_indexed = flush,
	.set_backlight = set_backlight,
	.draw_rgb565 = draw_rgb565,	// the boot picture's own colors (the frame buffer has 16)
};
