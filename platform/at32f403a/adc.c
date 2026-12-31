// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// ADC1 (the part's ADC2), one channel at a time by software trigger: a board's key ladders, knobs and supply sense.
// A conversion takes a few microseconds, so callers from any task share it inside a short critical section.
//
// The stream (receive audio): ADC0 (the part's ADC1) on its own, so the reads above never cost the stream a sample.
// It has to be ADC0 or ADC1: the part's ADC3 reaches only PA0..PA3, PC0..PC3 and port F's pins, and the 100-pin
// package has no port F, so a stream there of channel 6 (PA6) read nothing at all. TIMER2's (the part's TMR3) update starts each
// conversion, so the sample times are the crystal's, with no interrupt latency in them, and DMA0 channel 0 (ADC0's
// fixed request) stores each reading in a circular buffer. Its half and full transfer interrupts are the reader's
// (mcu_io.h). The whole SRAM is reachable by DMA
#include "platform.h"
#include "hal_time.h"
#include "FreeRTOS.h"
#include "task.h"

static bool ready;
#define READ_ADC	ADC1_BASE
#define STREAM_ADC	ADC0_BASE
#define STREAM_DMA	DMA0_BASE
#define STREAM_DMA_CH	0u
#define STREAM_TMR	TIMER_BASE(2)

// Calibrate ADC b (on, its clock on) and leave it on
static void calibrate(uint32_t b)
{
	ADC_CTL1(b) |= ADC_CTL1_ADCON;
	hal_delay_ms(1);
	ADC_CTL1(b) |= ADC_CTL1_RSTCLB;
	while (ADC_CTL1(b) & ADC_CTL1_RSTCLB) {
	}
	ADC_CTL1(b) |= ADC_CTL1_CLB;
	while (ADC_CTL1(b) & ADC_CTL1_CLB) {
	}
}

void at32a_adc_init(void)
{
	if (ready) {
		return;
	}
	RCU_APB2EN |= RCU_APB2EN_ADC1EN;
	ADC_CTL1(READ_ADC) = ADC_CTL1_ETERC | ADC_CTL1_ETSRC_SW;
	// The longest sample time on every channel (239.5 cycles): the ladders and dividers have high source impedance
	ADC_SAMPT0(READ_ADC) = 0x00FFFFFFu;
	ADC_SAMPT1(READ_ADC) = 0x3FFFFFFFu;
	ADC_RSQ0(READ_ADC) = 0;	// one conversion in the regular sequence
	calibrate(READ_ADC);
	ready = true;
}

uint16_t at32a_adc_read(uint8_t ch)
{
	if (!ready) {
		return 0;
	}
	bool rtos = xTaskGetSchedulerState() == taskSCHEDULER_RUNNING;
	if (rtos) {
		taskENTER_CRITICAL();
	}
	ADC_RSQ2(READ_ADC) = ch & 0x1Fu;
	ADC_STAT(READ_ADC) = 0;
	ADC_CTL1(READ_ADC) |= ADC_CTL1_SWRCST;
	uint32_t n = 0;
	while (!(ADC_STAT(READ_ADC) & ADC_STAT_EOC) && ++n < 100000u) {
	}
	uint16_t v = (uint16_t)(ADC_RDATA(READ_ADC) & 0xFFFu);
	if (rtos) {
		taskEXIT_CRITICAL();
	}
	return v;
}

void at32a_adc_stream_start(uint8_t ch, uint32_t hz, uint16_t *buf, uint16_t len)
{
	static bool cal;

	at32a_adc_stream_stop();
	RCU_APB2EN |= RCU_APB2EN_ADC0EN;
	RCU_APB1EN |= RCU_APB1EN_TIMER2EN;
	RCU_AHBEN |= RCU_AHBEN_DMA0EN;
	(void)RCU_AHBEN;
	ch &= 0x1Fu;
	// The longest sample time whose conversion fits the period (239.5 cycles, 12.6 us at 20 MHz, up to about 75 kHz): its
	// aperture is a first low-pass against what the pin carries past the band
	static const uint16_t conv[8] = { 14, 20, 26, 41, 54, 68, 84, 252 };	// cycles a conversion, by sample time code
	uint32_t period = at32a_apb2_hz() / 6u / hz, code = 7;		// the ADC clock is APB2 / 6 (clock.c)
	while (code > 0 && conv[code] + 2u > period) {
		code--;
	}
	if (ch < 10u) {
		ADC_SAMPT1(STREAM_ADC) = code << (3u * ch);
	} else {
		ADC_SAMPT0(STREAM_ADC) = code << (3u * (ch - 10u));
	}
	ADC_RSQ0(STREAM_ADC) = 0;	// one conversion
	ADC_RSQ2(STREAM_ADC) = ch;
	if (!cal) {
		calibrate(STREAM_ADC);
		cal = true;
	}
	ADC_CTL1(STREAM_ADC) = ADC_CTL1_ADCON | ADC_CTL1_DMA | ADC_CTL1_ETERC | ADC_CTL1_ETSRC_T2_TRGO;

	DMA_INTC(STREAM_DMA) = DMA_INTC_ALL(STREAM_DMA_CH);
	DMA_CHPADDR(STREAM_DMA, STREAM_DMA_CH) = (uint32_t)&ADC_RDATA(STREAM_ADC);
	DMA_CHMADDR(STREAM_DMA, STREAM_DMA_CH) = (uint32_t)buf;
	DMA_CHCNT(STREAM_DMA, STREAM_DMA_CH) = len;
	DMA_CHCTL(STREAM_DMA, STREAM_DMA_CH) = DMA_CHCTL_PWIDTH_16 | DMA_CHCTL_MWIDTH_16 | DMA_CHCTL_MNAGA |
		DMA_CHCTL_CMEN | DMA_CHCTL_HTFIE | DMA_CHCTL_FTFIE | DMA_CHCTL_PRIO_HIGH;
	DMA_CHCTL(STREAM_DMA, STREAM_DMA_CH) |= DMA_CHCTL_CHEN;

	TIMER_CTL0(STREAM_TMR) = TIMER_CTL0_UPS;
	TIMER_CTL1(STREAM_TMR) = TIMER_CTL1_MMC_UPDATE;
	TIMER_PSC(STREAM_TMR) = 0;
	TIMER_CAR(STREAM_TMR) = SystemCoreClock / hz - 1u;
	TIMER_SWEVG(STREAM_TMR) = TIMER_SWEVG_UPG;
	TIMER_INTF(STREAM_TMR) = 0;
	TIMER_CTL0(STREAM_TMR) |= TIMER_CTL0_CEN;
}

void at32a_adc_stream_stop(void)
{
	if (!(RCU_APB2EN & RCU_APB2EN_ADC0EN)) {
		return;
	}
	TIMER_CTL0(STREAM_TMR) = 0;
	DMA_CHCTL(STREAM_DMA, STREAM_DMA_CH) = 0;
	DMA_INTC(STREAM_DMA) = DMA_INTC_ALL(STREAM_DMA_CH);
	ADC_CTL1(STREAM_ADC) &= ~ADC_CTL1_DMA;
}

uint16_t at32a_adc_stream_left(void)
{
	return (uint16_t)DMA_CHCNT(STREAM_DMA, STREAM_DMA_CH);
}

void at32a_adc_stream_ack(void)
{
	DMA_INTC(STREAM_DMA) = DMA_INTC_ALL(STREAM_DMA_CH);
}
