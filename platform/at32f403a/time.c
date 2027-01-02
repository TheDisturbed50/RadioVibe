// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Millisecond clock from the DWT cycle counter, so it runs before the scheduler and inside critical sections.
// The 32-bit cycle counter wraps every 35 s at 120 MHz; its progress is folded into running microsecond and
// millisecond counts on every read (time_fold.h: 32-bit divides, no 64-bit libgcc call), and the RTOS tick hook reads
// it every millisecond, so no wrap is missed. The counter stops while the core sleeps (hal_idle_wait), which makes up
// the time from the tick timer. hal_delay_us spins on the counter alone: the bit-banged buses wait 1 us
// per half bit, and a fold on every poll made that 2.2 us.
#include "config.h"
#include "platform.h"
#include "hal_time.h"
#include "hal_watchdog.h"
#if CONFIG_CRASH_LOG
#include "app/watchdog.h"
#endif
#include "FreeRTOS.h"
#include "task.h"
#include "../cortexm/msp_stack.h"
#include "../cortexm/dwt_clock.h"
#include "time_fold.h"

static time_fold_t clk;

// Folded up to now; the caller's reads under the same mask
__attribute__((hot)) static void fold(void)
{
	time_fold(&clk, dwt_cycles(clk.last), SystemCoreClock / 1000000u);	// restarted if a debugger stopped it
}

void at32a_time_init(void)
{
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CYCCNT = 0;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
	time_fold_init(&clk, 0);
}

__attribute__((hot)) uint32_t hal_millis(void)
{
	uint32_t primask = __get_PRIMASK();
	__disable_irq();
	fold();
	uint32_t ms = clk.ms;
	__set_PRIMASK(primask);
	return ms;
}

__attribute__((hot)) uint32_t hal_micros(void)
{
	uint32_t primask = __get_PRIMASK();
	__disable_irq();
	fold();
	uint32_t us = clk.us;
	__set_PRIMASK(primask);
	return us;
}

// In pieces of at most a second, so the cycle count of each fits 32 bits; a long wait folds after each piece, as a
// wait with the interrupts off (no tick hook) could pass a counter wrap
#define DELAY_PIECE_US	1000000u

__attribute__((hot)) void hal_delay_us(uint32_t us)
{
	uint32_t per_us = SystemCoreClock / 1000000u;
	while (us > 0) {
		uint32_t n = us < DELAY_PIECE_US ? us : DELAY_PIECE_US;
		us -= n;
		uint32_t start = DWT->CYCCNT;
		uint32_t cycles = n * per_us;
		for (uint32_t now = start; (uint32_t)((now = dwt_cycles(now)) - start) < cycles;) {
		}
		if (n >= 1000u) {
			(void)hal_millis();
		}
	}
}

void hal_delay_ms(uint32_t ms)
{
	if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
		vTaskDelay(pdMS_TO_TICKS(ms));
	} else if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED) {
		for (uint32_t i = 0; i < ms; i++) {	// start-up: no idle task yet, so the waits feed the watchdog
			hal_delay_us(1000u);
			hal_watchdog_feed();
		}
	} else {
		hal_delay_us(ms * 1000u);
	}
}

#if CONFIG_IDLE_SLEEP
// WFI with the interrupts masked, so no handler reads the clock mid-sleep: a pending interrupt still wakes the core
// and its handler runs once the mask lifts. The cycle counter stops while the core sleeps, the tick timer doesn't, so
// the tick timer measures the sleep and the fold gets the cycles the counter missed. The tick's interrupt wakes the
// core at least once a period, and a tick pending already returns at once, so the sleep is always under one period
// and the timer's count down from v0 to v1, taken modulo the period, is the whole of it. The two reads on each side
// are in the same order, so their few cycles apart cancel and the clock gains nothing per sleep
uint32_t hal_idle_wait(void)
{
	uint32_t primask = __get_PRIMASK();
	__disable_irq();
	fold();
	uint32_t period = SysTick->LOAD + 1u;
	uint32_t v0 = SysTick->VAL;
	uint32_t c0 = DWT->CYCCNT;
	__DSB();
	__WFI();
	__ISB();
	uint32_t v1 = SysTick->VAL;
	uint32_t c1 = DWT->CYCCNT;
	uint32_t scale = (SysTick->CTRL & SysTick_CTRL_CLKSOURCE_Msk) ? 1u : 8u;	// HCLK or HCLK / 8
	uint32_t missed = time_fold_missed(v0, v1, period, scale, c1 - c0);
	clk.last -= missed;	// the next fold adds them
	fold();
	__set_PRIMASK(primask);
	uint32_t ticks = v0 >= v1 ? v0 - v1 : v0 + period - v1;
	return ticks * scale / (SystemCoreClock / 1000000u);
}
#endif

__attribute__((hot)) void vApplicationTickHook(void)
{
	// The interrupt handlers' stack (../cortexm/msp_stack.h): from the tick, which runs on it with room to spare
	if (!msp_stack_canary_ok()) {
		vApplicationStackOverflowHook(NULL, (char *)"irq");
	}
	(void)hal_millis();
}

// The tick interrupt: the hang check first (crash-log.md 1.1), as on the STM32F4 (platform/stm32f4/time.c has why)
void xPortSysTickHandler(void);
void SysTick_Handler(void);
__attribute__((hot)) void SysTick_Handler(void)
{
#if CONFIG_CRASH_LOG
	watchdog_tick();
#endif
	xPortSysTickHandler();
}
