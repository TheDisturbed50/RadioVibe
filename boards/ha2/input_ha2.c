// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 input: the 4x4 keypad matrix, the four direct keys and the channel knob.
//
// The keypad is scanned as the stock firmware scans it (0x0802AA98): group A (PE9, PE8, PE7, PB2) driven low with
// group B (PB1, PB0, PC5, PC4) read through pull-ups, then the other way round. A key joins one line of each group;
// which key is where was read from the stock code table (0x080166D0) and confirmed key by key on a radio (PROBE6).
// The direct keys are low when pressed: PTT PD8 (the speaker mic's PTT too), side key 1 PD9, side key 2 PD10, the
// alert key PE4. The knob is a quadrature encoder on PE2 / PE3, half a cycle per click, resting where both lines
// are equal; clockwise moves PE2 first (PROBE7), and clockwise is "forward" (the next channel)
#include "ha2.h"
#include "pins.h"
#include "mcu_io.h"
#include "input/quadrature/quadrature.h"
#include "core_cm4.h"

typedef struct {
	mcu_gpio_t *port;
	uint16_t pin;
} line_t;

static const line_t group_a[4] = { { KP_A0 }, { KP_A1 }, { KP_A2 }, { KP_A3 } };
static const line_t group_b[4] = { { KP_B0 }, { KP_B1 }, { KP_B2 }, { KP_B3 } };

// key_at[a][b]: the key joining line a of group A and line b of group B (from the stock code table, PROBE6)
static const uint8_t key_at[4][4] = {
	{ KEY_7, KEY_4, KEY_1, KEY_MENU },
	{ KEY_8, KEY_5, KEY_2, KEY_UP },
	{ KEY_9, KEY_6, KEY_3, KEY_DOWN },
	{ KEY_HASH, KEY_0, KEY_STAR, KEY_EXIT },
};

#define ENC_LINES	((1u << 2) | (1u << 3))

static quad_dec_t enc;
static int32_t enc_taken;

static void group_drive(const line_t *g)
{
	for (unsigned i = 0; i < 4u; i++) {
		mcu_pin_out(g[i].port, g[i].pin, false, false);
	}
}

static void group_listen(const line_t *g)
{
	for (unsigned i = 0; i < 4u; i++) {
		mcu_pin_in(g[i].port, g[i].pin, MCU_PULL_UP);
	}
}

// The lines of a group that read low, a bit each
static uint8_t group_low(const line_t *g)
{
	uint8_t low = 0;
	for (unsigned i = 0; i < 4u; i++) {
		if (!mcu_pin_read(g[i].port, g[i].pin)) {
			low |= (uint8_t)(1u << i);
		}
	}
	return low;
}

static void settle(void)
{
	for (volatile unsigned n = 0; n < 200u; n++) {	// about 20 us at 72 MHz, for the pull-ups to lift the lines
	}
}

static uint32_t keypad_scan(void)
{
	group_listen(group_b);
	group_drive(group_a);
	settle();
	uint8_t b = group_low(group_b);
	group_listen(group_a);
	group_drive(group_b);
	settle();
	uint8_t a = group_low(group_a);
	group_listen(group_b);	// both groups at rest as pull-up inputs between scans
	if (a == 0 || b == 0) {
		return 0;
	}
	// More than one line low in both groups: which keys are down is ambiguous (ghosting), so none is reported
	bool one_a = (a & (a - 1u)) == 0, one_b = (b & (b - 1u)) == 0;
	if (!one_a && !one_b) {
		return 0;
	}
	uint32_t mask = 0;
	for (unsigned i = 0; i < 4u; i++) {
		for (unsigned j = 0; j < 4u; j++) {
			if ((a & (1u << i)) && (b & (1u << j))) {
				mask |= 1u << key_at[i][j];
			}
		}
	}
	return mask;
}

// Clockwise moves PE2 first: with PE3 as the decoder's A line, that is the forward direction
static uint8_t enc_ab(void)
{
	return QUAD_AB(mcu_pin_read(PIN_ENC_B), mcu_pin_read(PIN_ENC_A));
}

void EXTI2_IRQHandler(void)
{
	mcu_exti_clear(1u << 2);
	quad_sample(&enc, enc_ab());
}

void EXTI3_IRQHandler(void)
{
	mcu_exti_clear(1u << 3);
	quad_sample(&enc, enc_ab());
}

static void init(void)
{
	group_listen(group_a);
	group_listen(group_b);
	mcu_pin_in(PIN_KEY_PTT, MCU_PULL_UP);
	mcu_pin_in(PIN_KEY_SK1, MCU_PULL_UP);
	mcu_pin_in(PIN_KEY_SK2, MCU_PULL_UP);
	mcu_pin_in(PIN_KEY_TK, MCU_PULL_UP);
	mcu_pin_in(PIN_ENC_A, MCU_PULL_UP);
	mcu_pin_in(PIN_ENC_B, MCU_PULL_UP);
	quad_init(&enc, 2, QUAD_REST_EQUAL, enc_ab());
	mcu_exti_route(GPIOE, 2);
	mcu_exti_route(GPIOE, 3);
	mcu_exti_both_edges(ENC_LINES);
	mcu_exti_clear(ENC_LINES);
	mcu_exti_enable(ENC_LINES);
	NVIC_SetPriority(EXTI2_IRQn, 6);
	NVIC_SetPriority(EXTI3_IRQn, 6);
	NVIC_EnableIRQ(EXTI2_IRQn);
	NVIC_EnableIRQ(EXTI3_IRQn);
#if CONFIG_BT
	ha2_bt_init();
#endif
}

static uint32_t scan(void)
{
	uint32_t mask = keypad_scan();
	if (!mcu_pin_read(PIN_KEY_PTT)) {
		mask |= 1u << KEY_PTT;
	}
	if (!mcu_pin_read(PIN_KEY_SK1)) {
		mask |= 1u << KEY_SK1;
	}
	if (!mcu_pin_read(PIN_KEY_SK2)) {
		mask |= 1u << KEY_SK2;
	}
	if (!mcu_pin_read(PIN_KEY_TK)) {
		mask |= 1u << KEY_TK;
	}
#if CONFIG_BT
	mask |= ha2_bt_scan();	// a PTT button or a headset's button
#endif
	return mask;
}

static int8_t encoder(void)
{
	// A sample here too, in case an edge's interrupt was missed (the decoder ignores a sample that didn't change)
	NVIC_DisableIRQ(EXTI2_IRQn);
	NVIC_DisableIRQ(EXTI3_IRQn);
	quad_sample(&enc, enc_ab());
	int8_t n = quad_take(&enc, &enc_taken);
	NVIC_EnableIRQ(EXTI2_IRQn);
	NVIC_EnableIRQ(EXTI3_IRQn);
	return n;
}

static void encoder_stats(hal_encoder_stats_t *st)
{
	st->detents = enc.detents;
	st->transitions = enc.transitions;
	st->illegal = enc.illegal;
	st->reversals = enc.reversals;
	st->steps_per_detent = enc.steps;
}

const hal_input_t ha2_input = {
	.init = init,
	.scan = scan,
	.encoder = encoder,
	.encoder_stats = encoder_stats,
};
