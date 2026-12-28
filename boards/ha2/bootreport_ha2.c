// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 bring-up: text on the panel before the UI runs (ha2_text, the 5x8 font), and the boot report. Drawn once after the panel is set up, before the core's splash: why the last run
// ended (the chip's reset flags, as main() found them) and the crash record a reset keeps (hal_crash.h), for a radio
// with no debug link open yet. HA2_BOOT_REPORT=1 builds it (board.mk); 0 leaves it out
#include <stdio.h>
#include <string.h>
#include "ha2.h"
#include "config.h"
#include "platform.h"
#include "hal_crash.h"
#include "hal_time.h"
#include "font5x8.h"
#include "crash/crash.h"

#define COLS	32u

void ha2_text(void (*put)(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *px), unsigned row,
		 const char *s, uint16_t fg)
{
	uint16_t px[5 * 8];
	for (unsigned col = 0; col < COLS; col++) {
		char ch = *s ? *s++ : ' ';
		if (ch < 0x20 || ch > 0x7E) {
			ch = '?';
		}
		const uint8_t *g = font5x8[ch - 0x20];
		for (unsigned y = 0; y < 8u; y++) {
			for (unsigned x = 0; x < 5u; x++) {
				px[y * 5u + x] = (g[y] & (0x80u >> x)) ? fg : 0x0000u;
			}
		}
		put((uint16_t)(col * 5u), (uint16_t)(row * 8u), 5, 8, px);
	}
}

#if HA2_BOOT_REPORT

#define text ha2_text

static uint32_t reset_raw;	// the reset flags as the earliest start-up found them

void ha2_boot_report_capture(void)
{
	reset_raw = RCU_RSTSCK;
}

void ha2_boot_report(void (*put)(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *px))
{
	crash_record_t *rec = hal_crash_store();
	if (!crash_valid(rec) || (rec->flags & CRASH_F_SEEN)) {
		return;	// nothing new to show: a normal start goes straight to the splash
	}
	char line[40];
	const uint16_t white = 0xFFFFu, yellow = 0xFFE0u, cyan = 0x07FFu, red = 0xF800u;
	unsigned r = 0;
	text(put, r++, "RadioVibe HA2 boot report", yellow);
	snprintf(line, sizeof(line), "reset flags %08lX", (unsigned long)reset_raw);
	text(put, r++, line, white);
	const char *why = (reset_raw & (3u << 29)) ? "watchdog" : (reset_raw & (1u << 28)) ? "software" :
			  (reset_raw & (1u << 27)) ? "power on" : (reset_raw & (1u << 26)) ? "reset pin" : "?";
	snprintf(line, sizeof(line), " = %s", why);
	text(put, r++, line, white);
	crash_boot_t *b = hal_crash_boot();
	if (b->magic == CRASH_BOOT_MAGIC) {
		snprintf(line, sizeof(line), "last run %lu ms, start %lu", (unsigned long)b->uptime_ms,
			 (unsigned long)b->warm);
		text(put, r++, line, white);
		snprintf(line, sizeof(line), "soft %08lX", (unsigned long)b->soft);
		text(put, r++, line, white);
	}
	crash_record_t *c = hal_crash_store();
	if (c->magic != CRASH_MAGIC) {
		text(put, r++, "no crash record", cyan);
	} else {
		static const char *const kinds[] = { "?", "FAULT", "STACK", "HEAP", "ASSERT", "HANG", "STALL", "LINK" };
		char task[CRASH_TASK_LEN + 1];
		memcpy(task, c->task, CRASH_TASK_LEN);
		task[CRASH_TASK_LEN] = 0;
		snprintf(line, sizeof(line), "CRASH %s x%u cause %lX", c->kind < 8u ? kinds[c->kind] : "?", c->count,
			 (unsigned long)c->cause);
		text(put, r++, line, red);
		snprintf(line, sizeof(line), "task %s up %lu ms", task, (unsigned long)c->uptime_ms);
		text(put, r++, line, white);
		snprintf(line, sizeof(line), "pc %08lX lr %08lX", (unsigned long)c->pc, (unsigned long)c->lr);
		text(put, r++, line, white);
		snprintf(line, sizeof(line), "cfsr %08lX hfsr %08lX", (unsigned long)c->status[0],
			 (unsigned long)c->status[1]);
		text(put, r++, line, white);
		snprintf(line, sizeof(line), "bfar %08lX sp %08lX", (unsigned long)c->status[3], (unsigned long)c->sp);
		text(put, r++, line, white);
		for (unsigned i = 0; i < c->ntasks && i < CRASH_TASKS && r < 16u; i += 2) {
			char n0[CRASH_TAG_LEN + 1] = { 0 }, n1[CRASH_TAG_LEN + 1] = { 0 };
			memcpy(n0, c->tasks[i].name, CRASH_TAG_LEN);
			if (i + 1u < c->ntasks) {
				memcpy(n1, c->tasks[i + 1u].name, CRASH_TAG_LEN);
				snprintf(line, sizeof(line), "%-4s %08lX %-4s %08lX", n0, (unsigned long)c->tasks[i].where, n1,
					 (unsigned long)c->tasks[i + 1u].where);
			} else {
				snprintf(line, sizeof(line), "%-4s %08lX", n0, (unsigned long)c->tasks[i].where);
			}
			text(put, r++, line, cyan);
		}
	}
	hal_delay_ms(5000);	// time to photograph it
	// Shown once: the record stays for Settings > Advanced > Crash log and the debug link, but the next start goes
	// straight to the splash (before bringup 60 it came back at every start until the Crash log screen was opened)
	rec->flags |= CRASH_F_SEEN;
	crash_reseal(rec);
}

#endif
