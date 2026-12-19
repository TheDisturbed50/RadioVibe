// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// AT32F403A system clock: HEXT through the PLL (Artery CRM). The register map is the GD32F303's RCU with these
// differences (at32f403a.h): the PLL multiplier's high bits at 29..30, pllrange at 31 for a PLL over 72 MHz, the USB
// divider's high bit at 27, and no high-driver mode. A switch to a system clock above 108 MHz goes through the auto
// step mode (MISC3), which ramps the clock so the supply doesn't dip. AHB and APB2 run at the core clock, at most
// 120 MHz on APB2; APB1 at half. The HA2's stock image runs the core at 72 MHz (HEXT x 9), with the PLL range bit
// clear, which fits an 8 MHz crystal
#include "platform.h"
#include "../cortexm/dwt_clock.h"

uint32_t SystemCoreClock = 8000000u;	// HICK after a reset
uint32_t dwt_ns_q8 = 3u;	// 8 MHz, as SystemCoreClock (dwt_clock_hz)

#define SPINS	200000u
#define APB_MAX_HZ	120000000u

static bool wait_set(volatile uint32_t *reg, uint32_t bit)
{
	for (uint32_t i = 0; i < SPINS; i++) {
		if (*reg & bit) {
			return true;
		}
	}
	return false;
}

static uint32_t usb_div(uint32_t sys_hz)
{
	// The divider code that gives 48 MHz from the PLL (Artery's crm_usb_div_type)
	switch (sys_hz) {
	case 48000000u: return crm_usbdiv(1u);	// /1
	case 72000000u: return crm_usbdiv(0u);	// /1.5
	case 96000000u: return crm_usbdiv(3u);	// /2
	case 120000000u: return crm_usbdiv(2u);	// /2.5
	case 144000000u: return crm_usbdiv(5u);	// /3
	case 168000000u: return crm_usbdiv(4u);	// /3.5
	case 192000000u: return crm_usbdiv(6u);	// /4
	default: return 0u;	// no 48 MHz: USB won't run
	}
}

bool at32a_clock_init(const at32a_clock_t *c)
{
	// HICK as the system clock while the PLL is changed (the bootloader leaves the PLL running)
	RCU_CTL |= RCU_CTL_IRC8MEN;
	if (!wait_set(&RCU_CTL, RCU_CTL_IRC8MSTB)) {
		return false;
	}
	RCU_CFG0 &= ~RCU_CFG0_SCS_MASK;
	for (uint32_t i = 0; i < SPINS && (RCU_CFG0 & RCU_CFG0_SCSS_MASK) != 0; i++) {
	}
	RCU_CTL &= ~RCU_CTL_PLLEN;
	dwt_clock_hz(8000000u);

	if (c->hxtal_bypass) {
		RCU_CTL |= RCU_CTL_HXTALBPS;
	}
	RCU_CTL |= RCU_CTL_HXTALEN;
	if (!wait_set(&RCU_CTL, RCU_CTL_HXTALSTB)) {
		RCU_CTL &= ~RCU_CTL_HXTALEN;
		return false;
	}

	uint32_t sys_hz = (c->hxtal_hz / (c->hxtal_div2 ? 2u : 1u)) * c->pll_mul;
	uint32_t cfg = RCU_CFG0;
	cfg &= ~(RCU_CFG0_AHBPSC_MASK | RCU_CFG0_APB1PSC_MASK | RCU_CFG0_APB2PSC_MASK | RCU_CFG0_ADCPSC_MASK |
		RCU_CFG0_PLLSEL | RCU_CFG0_PREDV0 | RCU_CFG0_PLLMF_MASK | CRM_CFG_PLLRANGE_GT72 | RCU_CFG0_USBDPSC_MASK);
	// APB1 at half the core clock, as on the GD32F30x (its timers then run at the core clock: at32a_apb1_hz). APB2 at
	// the core clock up to 120 MHz, the APB limit; above, at half (at32a_apb2_hz)
	cfg |= RCU_CFG0_APB1PSC_DIV2;
	if (sys_hz > APB_MAX_HZ) {
		cfg |= RCU_CFG0_APB1PSC_DIV2 << 3;	// apb2div: the same code one field up
	}
	cfg |= RCU_CFG0_ADCPSC_DIV6;	// the ADC at most 28 MHz: 20 MHz from 120 MHz
	cfg |= RCU_CFG0_PLLSEL | (c->hxtal_div2 ? RCU_CFG0_PREDV0 : 0u) | rcu_pllmf(c->pll_mul) | usb_div(sys_hz);
	if (sys_hz > 72000000u) {
		cfg |= CRM_CFG_PLLRANGE_GT72;
	}
	RCU_CFG0 = cfg;
	RCU_CTL |= RCU_CTL_PLLEN;
	if (!wait_set(&RCU_CTL, RCU_CTL_PLLSTB)) {
		return false;
	}

	// The switch itself: stepped above 108 MHz (Artery's system clock template turns the step mode on for the switch
	// and off after it)
	bool step = sys_hz > 108000000u;
	if (step) {
		CRM_MISC3 |= CRM_MISC3_AUTO_STEP;
	}
	RCU_CFG0 = (RCU_CFG0 & ~RCU_CFG0_SCS_MASK) | RCU_CFG0_SCS_PLL;
	bool ok = wait_set(&RCU_CFG0, RCU_CFG0_SCSS_PLL);
	if (step) {
		CRM_MISC3 &= ~CRM_MISC3_AUTO_STEP;
	}
	if (!ok) {
		return false;
	}
	dwt_clock_hz(sys_hz);
	return true;
}

uint32_t at32a_apb1_hz(void)
{
	return SystemCoreClock / 2u;
}

uint32_t at32a_apb2_hz(void)
{
	return SystemCoreClock > APB_MAX_HZ ? SystemCoreClock / 2u : SystemCoreClock;
}
