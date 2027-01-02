// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The device layer's module update mode (hal_bt_config_t.hold) with the "+IM_" command set: the supply held on
// through a silent module for 15 minutes and from "no module found" (an interrupted update), nothing sent to the module
// meanwhile, its lines still read, and the module restarted and its version read again when the mode ends
#include <stdio.h>
#include <string.h>
#include "bluetooth/bt_dev.h"
#include "bluetooth/cmd_im/bt_cmd_im.h"
#include "hal_time.h"

static int failures, checks;
#define CHECK(cond) do { checks++; if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static uint32_t now;
static unsigned sends, supply_offs;
static bool supply_on;
static char last[64];

uint32_t hal_millis(void) { return now; }
void hal_delay_ms(uint32_t ms) { now += ms; }

static bool fake_send(const bt_part_t *parts, uint8_t count)
{
	size_t n = 0;
	for (uint8_t k = 0; k < count && n + parts[k].n < sizeof last; k++) {
		memcpy(last + n, parts[k].p, parts[k].n);
		n += parts[k].n;
	}
	last[n] = '\0';
	sends++;
	return true;
}

static bool fake_supply(bool on)
{
	if (supply_on && !on)
		supply_offs++;
	supply_on = on;
	return true;
}

void bt_dev_task_lock(void) { }
void bt_dev_task_unlock(void) { }

const bt_port_t bt_port = {
	.cmdset = &bt_cmdset_im,
	.send = fake_send,
	.supply = fake_supply,
};

static void feed(const char *s)
{
	while (*s)
		bt_dev_byte((uint8_t)*s++);
}

static void run(uint32_t ms)
{
	for (uint32_t end = now + ms; now < end; now += 10u)
		(void)bt_dev_poll(now);
}

static void config(bool hold)
{
	hal_bt_config_t c;
	memset(&c, 0, sizeof c);
	c.on = true;
	c.mic_gain = c.spk_gain = HAL_BT_GAIN_DEFAULT;
	c.hold = hold;
	bt_dev_hal.config(&c);
}

static hal_bt_status_t status(void)
{
	hal_bt_status_t st;
	bt_dev_hal.status(&st);
	return st;
}

// An answering module: +IM_READY, then an answer to each set-up line
static void module_answers(uint32_t ms)
{
	for (uint32_t end = now + ms; now < end;) {
		unsigned was = sends;
		run(50);
		if (sends != was) {
			if (strstr(last, "AT+GMR?") != NULL)
				feed("+IM_VERSION:V1.2\r\n");
			else if (strstr(last, "AT+BLE_LOCAL?") != NULL)
				feed("+IM_BLE_LOCAL=11:22:33:44:55:66\r\n");
			else
				feed("+OK\r\n");
		}
	}
}

static void test_hold(void)
{
	now = 0;
	bt_dev_init();
	config(false);
	run(4000);	// the session acts after BT_HOLDOFF_MS
	feed("+IM_READY\r\n");
	module_answers(12000);
	CHECK(status().state == HAL_BT_ON && strcmp(status().module, "V1.2") == 0);
	CHECK((bt_dev_hal.lacks() & HAL_BT_CAP_HOLD) == 0u);

	// Held: the supply stays on through 15 minutes of silence, nothing goes out, no restart
	config(true);
	sends = supply_offs = 0;
	run(15u * 60u * 1000u);
	CHECK(status().state == HAL_BT_HOLD && supply_on && supply_offs == 0u && sends == 0u);
	CHECK(!bt_dev_hal.scan(false));		// requests refused while held
	// The module's own restart (the update ends) is read, and nothing answers it
	feed("+IM_READY\r\n");
	run(5000);
	CHECK(sends == 0u && status().state == HAL_BT_HOLD);

	// Out of it: the supply off a while, on again, the version read again
	config(false);
	run(50);
	CHECK(supply_offs == 1u);
	run(1000);
	CHECK(supply_on);
	feed("+IM_READY\r\n");
	module_answers(12000);
	CHECK(status().state == HAL_BT_ON && strcmp(status().module, "V1.2") == 0);
}

static void test_hold_absent(void)
{
	// A module that never answers (an interrupted update): no module found, then held, the supply on for good
	now = 0;
	supply_on = false;
	bt_dev_init();
	config(false);
	run(20000);
	CHECK(status().state == HAL_BT_ABSENT && !supply_on);
	config(true);
	sends = supply_offs = 0;
	run(10u * 60u * 1000u);
	CHECK(status().state == HAL_BT_HOLD && supply_on && supply_offs == 0u && sends == 0u);
	config(false);
	run(20000);	// restarted, still silent: absent again (once)
	CHECK(status().state == HAL_BT_ABSENT);
}

int main(void)
{
	test_hold();
	test_hold_absent();
	printf("# btDevHoldTest: %d checks, %s\n", checks, failures ? "FAILED" : "PASSED");
	return failures ? 1 : 0;
}
