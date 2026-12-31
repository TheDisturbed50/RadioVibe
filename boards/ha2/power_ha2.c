// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 power: battery, charger, backlight and the accessory jack.
//
// Battery: PC0, ADC channel 10, through a 302k / 82k divider and a diode: V = raw x 3.288 / 4096 x 302 / 82 + 0.1
// (stock 0x08024328). The stock firmware also adds a factory offset against a nominal 0x9E9 that it keeps in the
// EEPROM; not read yet, so the reading may be off by a little (PROBE7 read 8.19 V at raw 0xAB3).
// Charger: its input on PC1 (ADC channel 11), plugged in above 0x992 (stock 0x0800EC9C; PROBE7 read 0xD1B with it,
// 0x029 without), and its status on PC2: high while charging, low once charged. Stock 0x0800EC9C gives state 1 for
// high and 2 for low; its caller at 0x080250F8 lights the red light for state 1 and the green for state 2. (The
// first port read it the other way round and showed Full at 61%.)
// Under the radio's own load the charger chip can stay in its charging state for good (the user saw red for hours on
// a full battery): charged() also counts the battery full after CHARGED_HOLD_MS at or above CHARGED_MV on the charger
// (two cells at 4.15 V; the stock firmware reads only the pin).
// Backlight: PWM on PA2, the part's TMR2 channel 3, 20 kHz, active high (stock 0x0803EBB0 / 0x0803FB18).
// The volume knob is the power switch and acts on the audio path itself: the MCU never reads it (PROBE6 saw no pin or
// ADC change while it turned), so volume() is -1. The status light: led() (PB7 green, PB6 red).
#include "ha2.h"
#include "pins.h"
#include "mcu_io.h"
#include "hal_time.h"
#include "hal_watchdog.h"
#include "power/battery/battery.h"

// The part's TMR2 (the platform's TIMER1) registers, for channel 3's PWM
#define TMR2_BASE	TIMER_BASE(1)
#define TMR2_CTRL1	(*(volatile uint32_t *)(TMR2_BASE + 0x00u))
#define TMR2_SWEVT	(*(volatile uint32_t *)(TMR2_BASE + 0x14u))
#define TMR2_CM2	(*(volatile uint32_t *)(TMR2_BASE + 0x1Cu))
#define TMR2_CCTRL	(*(volatile uint32_t *)(TMR2_BASE + 0x20u))
#define TMR2_DIV	(*(volatile uint32_t *)(TMR2_BASE + 0x28u))
#define TMR2_PR		(*(volatile uint32_t *)(TMR2_BASE + 0x2Cu))
#define TMR2_C3DT	(*(volatile uint32_t *)(TMR2_BASE + 0x3Cu))

#define CHARGER_IN_RAW	0x992u		// stock threshold on PC1

// The battery's empty and full points for the percentage: a 2-cell Li-ion pack (7.4 V nominal)
#define BATTERY_EMPTY_MV	6800u
#define BATTERY_FULL_MV		8300u

static battery_avg_t avg;

void ha2_backlight(uint8_t percent)
{
	TMR2_C3DT = percent > 100u ? 100u : percent;
}

static void backlight_init(void)
{
	mcu_tim_clock_on(2);	// the part's TMR2
	TMR2_CTRL1 = 0;
	// 2 MHz count, as stock: the timer clock is the core clock (APB1 divided, so twice APB1)
	TMR2_DIV = SystemCoreClock / 2000000u - 1u;
	TMR2_PR = 100u - 1u;	// 20 kHz
	TMR2_CM2 = (TMR2_CM2 & ~0xFFu) | (6u << 4) | (1u << 3);	// channel 3: PWM mode A, buffered
	TMR2_C3DT = 0;
	TMR2_CCTRL = (TMR2_CCTRL & ~(0xFu << 8)) | (1u << 8);	// channel 3 on, active high
	TMR2_SWEVT = 1u;
	TMR2_CTRL1 = (1u << 7) | 1u;
	mcu_pin_af(PIN_BACKLIGHT, 0, false);
}

static void init(void)
{
	mcu_pin_analog(PIN_BATTERY);
	mcu_pin_analog(PIN_CHARGER_IN);
	mcu_pin_in(PIN_CHARGE_STATUS, MCU_PULL_NONE);
	mcu_pin_in(PIN_MIC_DETECT, MCU_PULL_NONE);
	mcu_pin_in(PIN_POWER_KNOB, MCU_PULL_UP);
	mcu_adc_init();
	backlight_init();
}

static uint32_t read_mv(void)
{
	uint32_t raw = mcu_adc_read(ADC_CH_BATTERY);
	return raw * 3288u / 4096u * 302u / 82u + 100u;
}

static uint16_t battery_mv(void)
{
	return battery_avg_mv(&avg, hal_millis(), read_mv);
}

static uint8_t battery_pct(void)
{
	return battery_linear_pct(battery_mv(), BATTERY_EMPTY_MV, BATTERY_FULL_MV);
}

bool ha2_charger_in(void)
{
	return mcu_adc_read(ADC_CH_CHARGER) > CHARGER_IN_RAW;
}

bool ha2_mic_plugged(void)
{
	return !mcu_pin_read(PIN_MIC_DETECT);
}

// Charged by voltage: the charger's status pin goes low only once the charge current falls below its end point, and a
// running radio draws more than that, so on the air the pin can stay high for good (bringup 96: red and "charging"
// for hours). The battery held at the charger's constant-voltage level instead says it is full: at least
// CHARGED_MV for CHARGED_HOLD_MS on the charger, kept until the charger comes out or the battery falls below
// CHARGED_DROP_MV. The pin going low still says so at once
#define CHARGED_MV		8300u
#define CHARGED_DROP_MV		8200u
#define CHARGED_HOLD_MS		(30u * 60u * 1000u)
static uint32_t cv_since;	// when the battery reached CHARGED_MV on the charger, 0 = not there
static bool cv_full;

static bool charged(void)
{
	if (!ha2_charger_in()) {
		cv_since = 0;
		cv_full = false;
		return false;
	}
	if (!mcu_pin_read(PIN_CHARGE_STATUS))
		return true;
	uint16_t mv = battery_mv();
	uint32_t now = hal_millis();
	if (cv_full) {
		cv_full = mv >= CHARGED_DROP_MV;
	} else if (mv < CHARGED_MV) {
		cv_since = 0;
	} else if (cv_since == 0) {
		cv_since = now != 0u ? now : 1u;
	} else if (now - cv_since >= CHARGED_HOLD_MS) {
		cv_full = true;
	}
	if (!cv_full && mv < CHARGED_DROP_MV)
		cv_since = 0;
	return cv_full;
}

bool ha2_charging(void)
{
	return ha2_charger_in() && !charged();
}

// The charger for the core (hal_power_t.charge): plugged in and charging, or plugged in and charged (the status pin
// low, or charged() by voltage; the stock lights, above)
static uint8_t charge(void)
{
	if (!ha2_charger_in())
		return HAL_CHARGE_NONE;
	return charged() ? HAL_CHARGE_FULL : HAL_CHARGE_CHARGING;
}

// The knob on: low, the same on three reads a millisecond apart
bool ha2_knob_on(void)
{
	uint8_t low = 0;
	for (uint8_t i = 0; i < 3u; i++) {
		low = (uint8_t)(low + (mcu_pin_read(PIN_POWER_KNOB) ? 0u : 1u));
		if (i < 2u) {
			hal_delay_ms(1);
		}
	}
	return low >= 2u;
}

// Switched off with the charger in, the supply stays: restart, and the start goes into the charge-only loop
// (ha2_off_charge). With no charger the knob's switch has cut the supply already
static void latch(bool on)
{
	if (!on && ha2_charger_in()) {
		NVIC_SystemReset();
	}
}

static int8_t volume(void)
{
	return -1;
}

// Off only with the charger in and the knob read off twice in a row (two housekeeping polls): without a charger the
// knob cuts the supply itself, and a misread must never leave a battery-powered radio dark
static bool switch_on(void)
{
	static uint8_t off_reads;
	if (!ha2_charger_in() || ha2_knob_on()) {
		off_reads = 0;
		return true;
	}
	return ++off_reads < 2u;
}

// At start (board_init, before the display and the radio): the knob off with the charger in, as when a charger is
// plugged into a radio that's off. Stay dark with the receiver and transmitter never started; the status light shows
// the charge (red flashing while charging, green once charged, as stock and the running radio). Returns when the knob
// comes on (the start goes on) or the charger comes out (the supply goes with it)
void ha2_off_charge(void)
{
	if (!ha2_charger_in() || ha2_knob_on()) {
		return;
	}
	ha2_backlight(0);
	mcu_pin_out(PIN_LED_GREEN, false, false);
	mcu_pin_out(PIN_LED_RED, false, false);
	uint8_t on_reads = 0, out_reads = 0;
	for (uint32_t t = 0;; t += 50u) {
		hal_watchdog_feed();
		hal_delay_ms(50);
		on_reads = ha2_knob_on() ? (uint8_t)(on_reads + 1u) : 0u;
		out_reads = ha2_charger_in() ? 0u : (uint8_t)(out_reads + 1u);
		if (on_reads >= 3u || out_reads >= 10u) {
			break;
		}
		bool charging = !charged();
		mcu_pin_write(PIN_LED_GREEN, !charging);
		mcu_pin_write(PIN_LED_RED, charging && t % 2000u < 700u);
	}
	mcu_pin_write(PIN_LED_GREEN, false);
	mcu_pin_write(PIN_LED_RED, false);
}

// The status light: green PB7, red PB6, high = lit (stock's light control 0x08029AFC: index 0 PB7, index 2 PB6; which
// colour each is comes from the usual 0 = green, 2 = red order, not from a stock string)
static void led(uint8_t which, bool on)
{
	if (which == LED_GREEN) {
		mcu_pin_write(PIN_LED_GREEN, on);
	} else if (which == LED_RED) {
		mcu_pin_write(PIN_LED_RED, on);
	}
}

const hal_power_t ha2_power = {
	.init = init,
	.latch = latch,
	.battery_mv = battery_mv,
	.battery_pct = battery_pct,
	.volume = volume,
	.switch_on = switch_on,
	.led = led,
	.charge = charge,
	.accessory = ha2_mic_plugged,	// PB9 low
};
