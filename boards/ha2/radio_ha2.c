// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// HA2 radio: one BK4819, direct conversion (no superhet). FM receive, and FM transmit at the low drive only, on the
// amateur bands only (TX_BANDS below) while transmit is being brought up into a dummy load.
//
// Bus: a 3-wire bus, SCK PD0, SDATA PD1, SCN PD2 (stock register writer 0x08064B80; read flag bit 7 of the address,
// MSB first). All the set-ups below are the stock V1.00.07 firmware's, read from its register writes:
//
// - Power-on (0x0800A190): soft reset, 0x37 on, 0x13, the AGC table (0x0803337E, table 0), 0x36, 0x7D, 0x48 = 0xB354,
//   the AF output muted (0x47 = 0x6042), 0x1E 0x1F 0x3E 0x25 0x77 0x2A 0x28 0x29 0x1A, 0x7D again, 0x3F.
// - Channel (0x0800A3C8): bandwidth 0x43 (0x0803349C), the frequency 0x38/0x39 in 10 Hz units (0x080335F4), the AF
//   filters 0x2B (0x08033198), the receive equalizer 0x54/0x55/0x75 at its middle setting (0x08033240), 0x37 on and
//   0x30 idle then receive 0xBFF1 (0x08032FD0), then the front end's receive path: PB3 above 270 MHz (UHF), PB5 below
//   (VHF), the other low (0x08016D8C, 0x08039DD8). 0x31 with the scrambler and compander off (0x0803305C).
// - Audio (0x08031156, 0x0803E018): the AF output on, 0x47 = 0x6142 (FM), and the speaker amplifier: PC10 for the
//   radio's own speaker, PB8 for a speaker microphone's (PB9 low: one is plugged in, ha2_mic_plugged), never both.
//   Off: the amplifiers first, then the AF output muted.
// - Beep: not the BK4819. The stock key beeps (0x08016D38 -> 0x0803ECAC) are PWM on PA1 from TMR5 channel 2
//   (0x40000C00), counting at 2 MHz, into the speaker amplifier; stock steps the duty through a sine table at a 20 kHz
//   carrier from TMR5's interrupt (IRQ 50), and so does this, so the receiver keeps running under the beep. The
//   amplifier takes a while to wake: each beep runs silent first (beep_lead_ms), and the amplifier stays on a moment
//   after a beep (AMP_HOLD_MS) with the PWM held at half duty, so a run of key presses all sound and no beep starts or
//   ends on a step. The BK4819 beep (0x0800AD34) is stock's only
//   when a mode flag (0x20002A7E bit 1) asks for it.
//
// - Transmit (0x0800AE34 with 0x08067800, 0x08033CA4): the receive path off and the transmit path on (PE1 below
//   270 MHz, PE0 above; 0x08016DC0), 0x7D = 0xE340 | mic gain, 0x43, 0x38/0x39, the transmit equalizer 0x44/0x45/0x74
//   (0x08066F00 at its middle), 0x37 on, 0x52 = 0x028F, 0x30 = 0 then 0xC1FE, the microphone live (0x50 = 0x3B18),
//   the deviation 0x40 = 0x3000 | word. 0x36 = 0xBB below 222 MHz at low power, else 0xBF (0x080A6428). The PA's
//   drive is DAC 1 on PA4, 8 bits, duty % x 255 / 100 ("Drv TxPwr", 0x08016EC8), per level and frequency from the
//   factory calibration in the stock EEPROM, as stock works it out (powercal_ha2.c). 0x36 = 0xBB only for the low
//   level below 222 MHz (0x080A6428 takes the level). The speaker is off while transmitting (0x080A6392). The
//   microphone's mute line PC3 (stock "MICMUTE", 0x0802B080) is high while transmitting, low otherwise.
//
// Squelch: the core's own on the chip's noise reading (0x65 bits 6:0), as on the other BK4819 radios. The stock
// firmware's (0x0807ACC4) is on RSSI against a table per level with noise and glitch ceilings; the RSSI reading
// (0x67) goes to the screen's meter as it does there. Two of stock's checks are kept, in the noise status() reports:
// UHF reads sql_uhf_offset noisier (SQL_UHF_OFFSET_DEFAULT, or the codeplug's; bringup 52: 4, was 2) (stock's ceiling is 60 there, 62 on VHF) and, as a backstop, a carrier must also reach stock's UHF signal strength for the level (uhf_open_raw), and a weak signal (noise over
// SQL_GLITCH_WEAK_NOISE) is judged on its glitch count (0x63) too. With the squelch shut it reads as no carrier until
// SQL_OPEN_POLLS polls in a row have counted at most SQL_GLITCH_OPEN_MAX (stock's loosest opening ceiling); once
// open, SQL_CLOSE_POLLS polls in a row over SQL_GLITCH_CLOSE_MIN close it. Why (bringup 27's squelch log, 2 minutes
// on a quiet channel at level 3): the floor's noise sat at 55-62 with glitches mostly 30-50, now and then one read at
// 23-24; each of the 11 false opens followed one such read, and the floor's noise then held the squelch open for
// 0.1-1 s.
//
// Sub-audio: the chip's CTCSS / DCS detector (bk4819_set_rx_tone), its verdict in 0x0C.
#include "ha2.h"
#include "pins.h"
#include "mcu_io.h"
#include "platform.h"
#include "hal_time.h"
#include "rf/rfbus/rfbus.h"
#include "rf/bk4819/bk4819.h"
#include "rf/subaudio/subaudio.h"	// subaudio_dcs_decode (the tone monitor)
#include "radio/tones.h"	// tones_dcs: the codes a received DCS word may be
#include "radio/sql_rssi.h"
#include "codeplug/codeplug_kv.h"
#if CONFIG_BT_AUDIO
#include "bluetooth/bt_dev.h"
#endif
#include <string.h>
#if CONFIG_APRS_RX
#include "aprs/aprs.h"
#endif
#include "FreeRTOS.h"
#include "task.h"

#define VHF_UHF_SPLIT_HZ	270000000u	// the receive path's split (stock 0x08016DA2)
#define BK_AF_FM		0x6142u		// the stock AF word for FM audio (0x6042 | 1 << 8)
#define BK_AF_GAIN_STOCK	0xB354u		// 0x48 at power-on (0x0800A10C with the AF level 0x35)
#define BK_STATE_TX		0xC1FEu		// stock's transmit state (0x08033BB4 from the receive state)
#define BK_MIC_GAIN		0xE35Eu		// 0x7D: 0xE340 | mic gain 0x1E, the power-on value
#define TX_SPLIT_HZ		270000000u	// the transmit path's split (0x08016DC0): PE1 below, PE0 above
#define DRIVE_MAX		255u		// the PA drive in stock's 8-bit DAC counts (100 %)
// The beep's timer: the part's TMR5 (the platform's TIMER4), channel 2 on PA1, counting at 2 MHz as stock
#define BEEP_TMR		TIMER_BASE(4)
#define BEEP_CTRL1		(*(volatile uint32_t *)(BEEP_TMR + 0x00u))
#define BEEP_SWEVT		(*(volatile uint32_t *)(BEEP_TMR + 0x14u))
#define BEEP_CM1		(*(volatile uint32_t *)(BEEP_TMR + 0x18u))
#define BEEP_CCTRL		(*(volatile uint32_t *)(BEEP_TMR + 0x20u))
#define BEEP_DIV		(*(volatile uint32_t *)(BEEP_TMR + 0x28u))
#define BEEP_PR			(*(volatile uint32_t *)(BEEP_TMR + 0x2Cu))
#define BEEP_C2DT		(*(volatile uint32_t *)(BEEP_TMR + 0x38u))
#define BEEP_COUNT_HZ		2000000u
#define BEEP_CARRIER_HZ		20000u		// the PWM's own rate: period 100 counts, as stock
#define BEEP_PERIOD		(BEEP_COUNT_HZ / BEEP_CARRIER_HZ)
#define PCM_PERIODS		(BEEP_CARRIER_HZ / HAL_BEEP_PCM_HZ)	// carrier periods per recorded sample
#define PCM_LEAD_PERIODS	(BEEP_LEAD_MS * (BEEP_CARRIER_HZ / 1000u))
#define BEEP_LEAD_MS		100u		// the amplifier's wake-up ahead of a beep (hal_radio_t.beep_lead_ms)
#define AMP_HOLD_MS		5000u		// the amplifier stays on this long after a beep

static rfbus_3w_t bus;
static bk4819_t bk;
static uint16_t chip_id;
static bool chip_ok;		// the ID read 0x4819 at start: everything below writes only then

static uint32_t rx_hz;		// the last rx(); 0 = none yet
static radio_bw_t rx_bw = RADIO_BW_12K5;
static subtone_t rx_tone;
static bool tone_scan_on;	// the tone monitor looks on a channel with no RX tone (hal_radio_t tone_scan)
static bool audio_open;		// what audio() was last asked
static bool beeping;		// a beep plays on PA1 (beep_tone): the amplifier stays on
static bool amp_on;		// the amplifier's state as amp() left it
static uint32_t amp_off_at;	// after a beep: when the amplifier may go off (amp_settle)
static volatile uint32_t beep_phase, beep_step;	// the sine's phase and step per carrier period, Q32 of a turn
static volatile uint8_t beep_amp;	// the sine's amplitude in counts (0 = the silent lead), at most half the period
static const int8_t *volatile pcm_s;	// a recording plays (beep_pcm): its samples, NULL for the sine
static volatile uint32_t pcm_i, pcm_end;	// in carrier periods: where it is (the lead first), and where it ends
static uint16_t last_rssi_raw, last_noise_raw = 0x7Fu;
static uint8_t last_glitch;
#define SQL_UHF_OFFSET_DEFAULT	4u	// UHF's noise reads this much higher for the squelch (codeplug key: 0-15)
#define SQL_UHF_OFFSET_MAX	15u
// The UHF signal strength backstop: stock's uncalibrated open thresholds for levels 1-9 on UHF (0x080AFD10, reg 0x67
// counts; stock opens above them), as dBm. A carrier on UHF opens a level only with this much signal as well as clean
// enough audio: the noise decides, the strength stops a carrier too weak to be worth hearing
static const uint8_t uhf_open_raw[RADIO_SQUELCH_MAX] = { 75, 78, 80, 82, 84, 88, 93, 95, 100 };
static int16_t uhf_open_dbm[RADIO_SQUELCH_MAX];
static uint8_t sql_uhf_offset = SQL_UHF_OFFSET_DEFAULT;
static bool sql_uhf_rssi = true;
static uint8_t sql_kv_serial = 0xFFu;
#define SQL_GLITCH_OPEN_MAX	0x18u	// stock's loosest glitch ceiling for opening
#define SQL_OPEN_POLLS		4u	// polls in a row (about 0.1 s) at or under it
#define SQL_GLITCH_CLOSE_MIN	0x1Cu	// an open squelch: over this
#define SQL_CLOSE_POLLS		4u	// polls in a row (about 0.1 s) close it
static uint8_t sql_quiet, sql_rough;	// the polls in a row under the opening ceiling, over the closing one
#define SQL_GLITCH_WEAK_NOISE	40u	// below this noise a signal opens whatever the glitches
#define BK4819_REG_GLITCH	0x63u
static bool transmitting;
// A Bluetooth headset carries the audio (ha2_bt_route, from the key scan): its speaker plays the received audio, its
// microphone feeds the transmitter. The module's audio lines are wired to the BK4819's audio output and microphone
// input, so the radio's side is only to silence its own: the speaker unless "Radio speaker too", the microphone (PC3)
// while the headset's transmits. Stock 0x080A6360 and 0x0802B080 do the same with a headset linked
static bool afsk_listen;		// APRS receive is listening (afsk_rx_start)
static bool bcast_audio;		// the broadcast tuner plays (ha2_bcast_audio): the amplifier on, the BK4819 muted
static volatile bool bt_spk_mute, bt_mic;
static bool p25_on;			// the P25 monitor has the receiver (p25tap_open)
static volatile bool voice_on;		// its voice has the beep's PWM (p25tap_speaker): no beeps meanwhile
#if CONFIG_P25_MONITOR
#include "dsp/rawcancel.h"
#include "p25_cancel.h"
_Static_assert(P25_CANCEL_TAPS == RAWCANCEL_TAPS && P25_CANCEL_STEP == RAWCANCEL_STEP, "p25_cancel.h is of another predictor");
#define VOICE_CARRIER_HZ	P25_CANCEL_HZ	// 64 kHz: a cancelled signal's opposite goes out a period after it is known
#define VOICE_SUBS		(VOICE_CARRIER_HZ / 8000u)	// carrier periods a sample of the voice
#define VOICE_RING		1024u		// 128 ms, 80 of them used; a power of two: the counts below run free
static int16_t voice_ring[VOICE_RING];
static volatile uint16_t voice_rd, voice_wr;	// samples taken (the interrupt) and written (the radio task)
static uint8_t voice_sub;		// carrier period within the sample
static int16_t voice_last;		// the sample before, for the line between the two
// The raw signal's opposite, added to the voice (p25tap_cancel, core/dsp/rawcancel.h)
static rawcancel_t cancel_line;
static volatile bool cancel_on;
static int16_t cancel_taps[RAWCANCEL_TAPS];	// in RAM: the table is in the flash that has wait states
static volatile int32_t cancel_q8;	// its gain, negative for the opposite of the input
static int32_t cancel_next(void);
#endif
// The headset's link is up: the AF output (the module's input too) is muted with the squelch closed, or the headset
// hears the receiver's hiss (bringup 86 on the air). On a packet channel the link closes as the audio ends
// (BT_RADIO_QUIET), and the decoder has its audio below the squelch back. Set from the key scan, applied by the radio
// task (amp_settle)
static volatile bool bt_routed;

static void bus_cs(bool level)
{
	mcu_pin_write(PIN_RF_SCN, level);
}

static void bus_clk(bool level)
{
	mcu_pin_write(PIN_RF_SCK, level);
}

static void bus_data_out(bool level)
{
	mcu_pin_out(PIN_RF_SDATA, level, false);
}

static void bus_data_release(void)
{
	mcu_pin_in(PIN_RF_SDATA, MCU_PULL_NONE);
}

static bool bus_data_in(void)
{
	return mcu_pin_read(PIN_RF_SDATA);
}

// The bus frame runs with the scheduler held, so no task switch splits it. Before the scheduler runs there is nothing
// to hold. The lock returns whether it suspended, and the unlock resumes only then: the state reads "suspended" in
// between, so it can't be asked again
// APRS sends its symbols from the AFSK timer's interrupt (afsk_tick), one BK4819 write each: a task's transaction holds
// that interrupt off while it runs (a symbol edge moves by tens of microseconds at most), and the interrupt's own write
// takes no lock (no scheduler call from an interrupt)
#define AFSK_IRQn	TIMER5_IRQn	// TMR6 (TIMER_BASE(5))

static uint32_t bus_lock(void)
{
	if (__get_IPSR() != 0u) {
		return 0;		// the AFSK interrupt: tasks hold it off while they use the bus
	}
	NVIC_DisableIRQ(AFSK_IRQn);
	if (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING) {
		return 2;
	}
	vTaskSuspendAll();
	return 1;
}

static void bus_unlock(uint32_t saved)
{
	if (saved == 1u) {
		(void)xTaskResumeAll();
	}
	if (saved != 0u) {
		NVIC_EnableIRQ(AFSK_IRQn);	// enabled at start; nothing pends while the timer is stopped
	}
}

static const rfbus_3w_pins_t pins = {
	bus_cs, bus_clk, bus_data_out, bus_data_release, bus_data_in, hal_delay_us, bus_lock, bus_unlock, hal_delay_ms,
	false,
};

static void wr(uint8_t reg, uint16_t val)
{
	bk4819_write(&bk, reg, val);
}

// The speaker amplifiers: the speaker microphone's when one is plugged in, else the radio's own; never both
static void amp(bool on)
{
	amp_on = on;
	bool mic = ha2_mic_plugged();
	on = on && !bt_spk_mute;
	mcu_pin_write(PIN_SPK_INTERNAL, on && !mic);
	mcu_pin_write(PIN_SPK_MIC, on && mic);
}

#if CONFIG_BT_AUDIO
// What the radio's audio does now, for the Bluetooth audio path (bt_port_t radio_audio)
uint8_t ha2_radio_audio(void)
{
	// listening for packets below the squelch: the headset's link closes at once, so the decoder keeps that audio
	// broadcast FM opens the headset's link too: the tuner's output reaches the module (bringup 89 on the air), over the
	// hands-free link's voice quality (the module has no music profile)
	return transmitting ? BT_RADIO_TX : audio_open || bcast_audio ? BT_RADIO_RX : afsk_listen ? BT_RADIO_QUIET :
	       BT_RADIO_IDLE;
}

// The Bluetooth audio path (bt_port_t route): received audio to the headset (the radio's speaker too with local), or
// the headset's microphone into the transmitter
void ha2_bt_route(uint8_t path, bool local, bool link)
{
	bt_spk_mute = path != BT_ROUTE_NONE && !local;
	bt_mic = path == BT_ROUTE_TX;
	bt_routed = path != BT_ROUTE_NONE && link;
	amp(amp_on);
	if (transmitting)
		mcu_pin_write(PIN_MIC_ON, !ha2_mic_plugged() && !bt_mic);
}
#endif

// Power-on table (stock 0x0800A190)
// The BK4819's audio output (0x47): it feeds the speaker amplifier and PA6, the APRS receive input. On while the
// squelch is open; while APRS receive listens it stays on with the squelch shut too, so the decoder hears a packet's
// start before the squelch opens and through a weak signal's flutter, the amplifier off so the speaker stays quiet.
// Muted while the amplifier plays a beep with the squelch shut: the channel's noise would come out under it
static uint16_t af_written = 0xFFFFu;
static bool am_on;			// the air band set-up is on (rx_am)
#define BK_AF_AM	0x6740u		// 0x47 for AM audio, type 7 (stock 0x0803317A, mode 15)


static void af_update(void)
{
	if (!chip_ok || transmitting || p25_on) {
		return;			// tx() mutes it; tx_off() comes back here; the P25 monitor holds its own
	}
	uint16_t on = am_on ? BK_AF_AM : BK_AF_FM;
	uint16_t v = bcast_audio ? BK4819_AF_MUTE : audio_open || (afsk_listen && !amp_on && !bt_routed) ? on :
		     BK4819_AF_MUTE;
	if (v != af_written) {
		wr(BK4819_REG_AF, v);
		af_written = v;
	}
}

static void chip_init(void)
{
	wr(0x00, 0x8000);	// soft reset
	wr(0x00, 0x0000);
	wr(0x37, BK4819_POWER_ON);
	wr(0x13, 0x03BE);
	// AGC table 0 (stock 0x0803337E)
	wr(0x12, 0x037B);
	wr(0x11, 0x027B);
	wr(0x10, 0x007A);
	wr(0x14, 0x0019);
	wr(0x49, 0x2A38);
	wr(0x7B, 0x8420);
	wr(0x36, BK4819_PA_MAX);
	wr(0x7D, 0xE95E);
	wr(BK4819_REG_AF_GAIN, BK_AF_GAIN_STOCK);
	wr(BK4819_REG_AF, BK4819_AF_MUTE);
	af_written = BK4819_AF_MUTE;
	wr(0x1E, 0x4C58);
	wr(0x1F, 0xA656);
	wr(0x3E, 0xA037);
	wr(0x25, 0xC1BA);
	wr(0x77, 0x88EF);
	wr(0x2A, 0x4F18);
	wr(0x28, 0x6B00);
	wr(0x29, 0xAB40);
	wr(0x1A, 0x5C00);
	wr(0x7D, 0xE35E);
	wr(0x3F, 0x0FF0);
	// 0x31: scrambler, compander and bit 0 off, the rest as the chip has it (stock 0x0803305C)
	wr(0x31, (uint16_t)(bk4819_read(&bk, 0x31) & ~0x000Bu));
	wr(BK4819_REG_AF_FILTER, 0x0000);	// all the receive and transmit audio filters in (stock 0x08033198)
	// Receive equalizer at its middle setting (stock 0x08033240, offset 0)
	wr(0x54, 0x9009);
	wr(0x55, 0x31A9);
	wr(0x75, 0xF50B);
}

static void init(void)
{
	mcu_pin_out(PIN_RF_SCN, true, false);
	mcu_pin_out(PIN_RF_SCK, true, false);
	bus_data_release();
	mcu_pin_out(PIN_SPK_INTERNAL, false, false);
	mcu_pin_out(PIN_SPK_MIC, false, false);
	mcu_pin_out(PIN_RX_UHF, false, false);
	mcu_pin_out(PIN_RX_VHF, false, false);
	mcu_pin_out(PIN_TX_UHF, false, false);
	mcu_pin_out(PIN_TX_VHF, false, false);
	at32a_dac_init(0);			// PA4: the PA's drive, at 0
	mcu_pin_out(PIN_MIC_ON, false, false);	// the microphone muted until a transmission
	// The beep's timer, stopped; PA1 stays a low output until a beep
	mcu_pin_out(PIN_BEEP, false, false);
	mcu_tim_clock_on(5);
	BEEP_CTRL1 = 0;
	BEEP_DIV = SystemCoreClock / BEEP_COUNT_HZ - 1u;
	BEEP_PR = BEEP_PERIOD - 1u;
	BEEP_CM1 = (BEEP_CM1 & ~0xFF00u) | (6u << 12) | (1u << 11);	// channel 2: PWM mode A, buffered
	BEEP_C2DT = 0;
	TIMER_DMAINTEN(BEEP_TMR) = 1u;			// the overflow interrupt steps the sine
	NVIC_SetPriority(TIMER4_IRQn, 5);
	NVIC_EnableIRQ(TIMER4_IRQn);
	NVIC_SetPriority(AFSK_IRQn, 3);		// the AFSK symbol clock: no RTOS calls, ahead of the beep's sine
	NVIC_EnableIRQ(AFSK_IRQn);
	BEEP_CCTRL = (BEEP_CCTRL & ~(0xFu << 4)) | (1u << 4);		// channel 2 on, active high
	rfbus_3w_attach(&bus, &pins);
	bk4819_attach(&bk, &bus.bus);
	bk.idle = BK4819_STATE_IDLE_MAIN;	// the stock idle 0x0200 (0x08032FDC)
	chip_id = bk4819_read(&bk, BK4819_REG_ID);
	chip_ok = chip_id == BK4819_ID;
	if (chip_ok) {
		chip_init();
	}
#if CONFIG_BCAST_FM
	ha2_bcast_init();
#endif
}

static void am_off(void);

static void set_mode(radio_mode_t mode)
{
	(void)mode;	// FM only
	am_off();
}

static bk4819_tone_t bk_tone(uint8_t type)
{
	switch (type) {
	case TONE_CTCSS: return BK4819_TONE_CTCSS;
	case TONE_DCS: return BK4819_TONE_DCS;
	case TONE_DCS_INV: return BK4819_TONE_DCS_INV;
	default: return BK4819_TONE_NONE;
	}
}

// The board's bands (board.c): VHF 136-174 MHz, UHF 400-520 MHz
static bool in_band(uint32_t hz)
{
	return (hz >= 136000000u && hz <= 174000000u) || (hz >= 400000000u && hz <= 520000000u);
}

// The channel set-up in the stock order (0x0800A3C8); the AF output stays as audio() left it
static bool rx_asleep;

static void tune(void)
{
	bool uhf = rx_hz >= VHF_UHF_SPLIT_HZ;
	rx_asleep = false;	// tune() powers the chip (0x37) and the front end
	wr(BK4819_REG_BANDWIDTH, rx_bw == RADIO_BW_25K ? BK4819_BW_25K : BK4819_BW_12K5);
	bk4819_set_freq(&bk, rx_hz);			// idle, then 0x38 / 0x39
	wr(0x37, BK4819_POWER_ON);
	bk4819_set_state(&bk, BK4819_STATE_RX);
	// Front end: one receive path at a time, the transmit paths off
	mcu_pin_write(PIN_TX_UHF, false);
	mcu_pin_write(PIN_TX_VHF, false);
	if (uhf) {	// the pin macros are "port, pin": no ?: on them
		mcu_pin_write(PIN_RX_VHF, false);
		mcu_pin_write(PIN_RX_UHF, true);
	} else {
		mcu_pin_write(PIN_RX_UHF, false);
		mcu_pin_write(PIN_RX_VHF, true);
	}
	bk4819_set_rx_tone(&bk, bk_tone(rx_tone.type), rx_tone.value);
	if (rx_tone.type == TONE_NONE && tone_scan_on)
		bk4819_tone_scan(&bk, true);
}

// --- The air band in AM (CONFIG_AM_RX, docs/spec/airband-and-broadcast.md 3) ---
// Stock tunes 108-136 MHz in AM (0x08031156: mode 15 there, 1 elsewhere) and at each tune there (0x0800A4BE) narrows
// the receive filter (0x43 &= 0x81FF), runs 0x13 at full gain and writes 0x4A = 0x5448; 0x47 = 0x6740 is the AM audio
// output (0x0803317A). The gain loop and squelch value are the FD6818's (a BK4819-class chip, drivers/rf/fd6818): 0x13
// stepped through a 42-entry table to hold a signal's 0x67 just under 142, the squelch from 0x65's noise indicator
// with an offset that puts level 1 at the chip's own threshold (0x4F). Leaving AM writes back 0x13 and 0x4A
#if CONFIG_AM_RX
#define AM_LO_HZ	108000000u
#define AM_HI_HZ	136000000u
#define AM_GAIN_FULL	0x03FFu
#define AM_4A		0x5448u
#define AM_BW_MASK	0x81FFu
#define AGC_TARGET	142u
#define AGC_HOLD	30u
#define SQL_OPEN_L1	64u		// the core's level 1 (radio_sm.h RADIO_SQL_OPEN_L1)
static const struct {
	uint16_t word;
	int8_t db;
} agc_table[] = {
	{ 0x000, -93 }, { 0x008, -91 }, { 0x010, -88 }, { 0x001, -87 }, { 0x009, -85 }, { 0x011, -82 }, { 0x002, -81 },
	{ 0x00A, -79 }, { 0x012, -76 }, { 0x003, -75 }, { 0x00B, -73 }, { 0x013, -70 }, { 0x004, -69 }, { 0x00C, -67 },
	{ 0x00D, -64 }, { 0x01C, -61 }, { 0x01D, -58 }, { 0x01E, -55 }, { 0x01F, -52 }, { 0x03E, -50 }, { 0x03F, -47 },
	{ 0x05E, -45 }, { 0x05F, -42 }, { 0x07E, -40 }, { 0x07F, -37 }, { 0x09F, -34 }, { 0x0BF, -32 }, { 0x0DF, -30 },
	{ 0x0FF, -28 }, { 0x1DF, -26 }, { 0x1FF, -24 }, { 0x2BF, -23 }, { 0x2DF, -21 }, { 0x2FF, -19 }, { 0x35E, -17 },
	{ 0x35F, -14 }, { 0x37E, -12 }, { 0x37F, -9 }, { 0x38F, -6 }, { 0x3BF, -4 }, { 0x3DF, -2 }, { 0x3FF, 0 },
};
#define AGC_TOP		(uint8_t)(sizeof(agc_table) / sizeof(agc_table[0]) - 1u)
static uint16_t am_r13, am_r4a;		// 0x13 and 0x4A before AM, written back when it ends
static uint8_t am_noise_off, agc_idx, agc_hold;
static uint16_t agc_prev = 0xFFFFu;

// The AM set-up over a tune (tune() wrote the FM filter and left 0x13 and 0x4A as FM has them)
static void am_setup(void)
{
	wr(BK4819_REG_BANDWIDTH, (uint16_t)(bk4819_read(&bk, BK4819_REG_BANDWIDTH) & AM_BW_MASK));
	wr(0x13, AM_GAIN_FULL);
	wr(0x4A, AM_4A);
	agc_idx = AGC_TOP;
	agc_hold = 0;
	agc_prev = 0xFFFFu;
	af_written = 0xFFFFu;
	af_update();
}

static void am_off(void)
{
	if (!am_on) {
		return;
	}
	am_on = false;
	if (chip_ok) {
		wr(0x13, am_r13);
		wr(0x4A, am_r4a);
		af_written = 0xFFFFu;
		af_update();
	}
}

// One step of the gain loop on a 0x67 reading: true when 0x13 changes (fd6818_agc_step)
static bool agc_step(uint16_t r67)
{
	uint16_t raw = r67 & 0x1FFu;
	uint16_t avg = agc_prev == 0xFFFFu ? raw : (uint16_t)((raw + agc_prev) / 2u);
	agc_prev = raw;
	int32_t db = ((int32_t)avg - (int32_t)AGC_TARGET) / 2;	// 0.5 dB steps
	uint8_t idx = agc_idx;
	if (agc_hold > 0) {
		agc_hold--;
	}
	if (db >= 10) {
		int32_t want = agc_table[idx].db - (db - 8);
		while (idx > 0 && agc_table[idx].db > want) {
			idx--;
		}
	} else if (db >= 1) {
		if (idx > 0) {
			idx--;
		}
	} else if (db < -6 && agc_hold == 0 && idx < AGC_TOP) {
		idx++;
	}
	bool changed = idx != agc_idx;
	if (idx < agc_idx || db >= -6) {
		agc_hold = AGC_HOLD;
	}
	agc_idx = idx;
	return changed;
}

static bool rx_am(uint32_t hz, radio_bw_t bw)
{
	if (hz < AM_LO_HZ || hz >= AM_HI_HZ) {
		return false;
	}
	rx_hz = hz;
	rx_bw = bw;
	rx_tone = (subtone_t){ TONE_NONE, 0 };
	sql_quiet = sql_rough = 0;
	if (chip_ok && !am_on) {
		am_r13 = bk4819_read(&bk, 0x13);
		am_r4a = bk4819_read(&bk, 0x4A);
		uint8_t th = (uint8_t)(bk4819_read(&bk, 0x4F) & 0x7Fu);
		am_noise_off = th < SQL_OPEN_L1 ? (uint8_t)(SQL_OPEN_L1 - th) : 0u;
	}
	am_on = true;
	if (chip_ok && !transmitting) {
		tune();
		am_setup();
	}
	return true;
}
#else
static void am_off(void)
{
}
#endif

static bool rx(uint32_t hz, radio_bw_t bw, const subtone_t *tone)
{
	if (!in_band(hz)) {
		return false;
	}
	am_off();
	rx_hz = hz;
	sql_quiet = sql_rough = 0;	// the squelch's glitch runs start over
	rx_bw = bw;
	rx_tone = tone != NULL ? *tone : (subtone_t){ TONE_NONE, 0 };
	if (chip_ok && !transmitting) {
		tune();
	}
	return true;
}

// Transmit only here: the 2 m and 70 cm amateur bands, or in the wide-transmit build the stock firmware's wide table
// (136-174 and 400-480 MHz, 0x08041038)
static bool tx_allowed(uint32_t hz)
{
#if HA2_WIDE_TX
	return (hz >= 136000000u && hz <= 174000000u) || (hz >= 400000000u && hz <= 480000000u);
#else
	return (hz >= 144000000u && hz <= 148000000u) || (hz >= 420000000u && hz <= 450000000u);
#endif
}

// The PA drive in stock's units: 8-bit DAC counts, percent x 255 / 100 (0x08016EC8)
static uint16_t drive_override;	// the debug link's drive for the next transmission (power_cal.py), 0 = the level's
static uint16_t drive_top;	// the highest level's drive at the frequency being sent on, 0 when not sending

static void pa_counts(uint32_t counts)
{
	at32a_dac_write(0, (uint16_t)((counts > DRIVE_MAX ? DRIVE_MAX : counts) << 4));	// 8 bits, on the 12-bit channel
}

static void pa_drive(uint32_t pct)
{
	pa_counts(pct * 255u / 100u);
}

static uint16_t tx_drive_level(uint32_t hz, uint8_t level)
{
	if (!tx_allowed(hz) || level > HA2_POWER_ULTRA)
		return 0;
	return (uint16_t)(ha2_powercal_duty(hz, level) * 255u / 100u);
}

static bool tx_drive(uint16_t drive)
{
	if (drive > DRIVE_MAX)
		return false;
	drive_override = drive;
	return true;
}

static uint16_t tx_drive_top(void)
{
	return transmitting ? drive_top : 0;
}

static bool tx_drive_now(uint16_t drive)
{
	if (!transmitting || drive > DRIVE_MAX)
		return false;
	pa_counts(drive);
	return true;
}

// FM transmit in the stock order (0x0800AE34), the PA driven at the level's calibrated drive
static bool tx(uint32_t hz, radio_bw_t bw, uint8_t power, const subtone_t *tx_tone)
{
	if (power > 2u)
		power = 2u;
	if (!chip_ok || !tx_allowed(hz)) {
		return false;
	}
	if (rx_asleep) {
		wr(0x37, BK4819_POWER_ON);	// awake first (bk4819_tx powers and tunes the chip again)
		rx_asleep = false;
	}
	transmitting = true;
	amp(false);
	wr(BK4819_REG_AF, BK4819_AF_MUTE);
	af_written = BK4819_AF_MUTE;
	// Front end: receive paths off, the band's transmit path on
	mcu_pin_write(PIN_RX_UHF, false);
	mcu_pin_write(PIN_RX_VHF, false);
	if (hz < TX_SPLIT_HZ) {
		mcu_pin_write(PIN_TX_UHF, false);
		mcu_pin_write(PIN_TX_VHF, true);
	} else {
		mcu_pin_write(PIN_TX_VHF, false);
		mcu_pin_write(PIN_TX_UHF, true);
	}
	wr(0x7D, BK_MIC_GAIN);
	wr(BK4819_REG_BANDWIDTH, bw == RADIO_BW_25K ? BK4819_BW_25K : BK4819_BW_12K5);
	subtone_t t = tx_tone != NULL ? *tx_tone : (subtone_t){ TONE_NONE, 0 };
	bk4819_tx_prepare(&bk, bk_tone(t.type), t.value);	// 0x40 deviation and 0x51 sub-audio
	if (bw != RADIO_BW_25K) {
		wr(0x40, 0x3430);				// narrower deviation at 12.5 kHz
	}
	bk4819_set_freq(&bk, hz);
	wr(0x44, 0x9009);					// transmit equalizer at its middle
	wr(0x45, 0x31A9);
	wr(0x74, 0xF50B);
	wr(0x37, BK4819_POWER_ON);
	wr(0x52, 0x028F);
	wr(BK4819_REG_ENABLES, 0x0000);
	wr(BK4819_REG_ENABLES, BK_STATE_TX);
	wr(BK4819_REG_TX_AUDIO, BK4819_TX_AUDIO_LIVE);	// the microphone live
	// The radio's own microphone: PC3 high lets it through. A speaker microphone's is wired in on its own, so with one
	// plugged in (PB9 low) PC3 stays low and only the accessory's is heard; stock 0x0802B080 does the same, with the
	// plug state (bit 2 of its audio flags) inverting the line
	mcu_pin_write(PIN_MIC_ON, !ha2_mic_plugged() && !bt_mic);
	wr(BK4819_REG_PA, hz < 222000000u && power == 0u ? 0x00BBu : BK4819_PA_MAX);
	drive_top = tx_drive_level(hz, 2u);
	if (drive_override != 0u)
		pa_counts(drive_override);
	else
		pa_drive(ha2_powercal_duty(hz, power));
	return true;
}

// Back to receive on the last rx() settings: the PA's drive off first, then the chip, then the paths
static void tx_off(void)
{
	pa_drive(0);
	drive_override = 0;	// one transmission only
	drive_top = 0;
	mcu_pin_write(PIN_MIC_ON, false);
	if (transmitting) {
		transmitting = false;
		if (chip_ok) {
			wr(BK4819_REG_TX_AUDIO, BK4819_TX_AUDIO_TONE);	// the microphone off
			wr(BK4819_REG_SUBAUDIO, 0x0000);
			wr(BK4819_REG_ENABLES, bk.idle);
			wr(BK4819_REG_PA, BK4819_PA_MAX);
		}
	}
	mcu_pin_write(PIN_TX_UHF, false);
	mcu_pin_write(PIN_TX_VHF, false);
	if (chip_ok && rx_hz != 0u) {
		tune();
		if (audio_open || bcast_audio) {
			amp(true);
		}
		af_update();
	}
}

static void amp_settle(void);

#if CONFIG_BCAST_FM
// The broadcast tuner's audio (rda5807m_hal_cfg_t.audio_path): its output and the BK4819's reach the amplifier
// together, so while the tuner plays the BK4819's output is muted and the amplifier stays on whatever its squelch does
void ha2_bcast_audio(bool on)
{
	bcast_audio = on;
	if (!chip_ok || transmitting) {
		return;
	}
	if (on) {
		amp(true);
	} else if (!audio_open && !beeping) {
		amp(false);
	}
	af_update();
}
#endif
static void beep_stop(void);

// The UHF squelch's settings from the codeplug, read again when its settings area changes
static void sql_settings(void)
{
	uint8_t serial = codeplug_kv_serial();
	if (serial == sql_kv_serial)
		return;
	sql_kv_serial = serial;
	uint8_t v[4] = { 0 };
	sql_uhf_offset = codeplug_kv_get(CODEPLUG_KEY_UHF_SQL_OFFSET, v, sizeof v) > 0 ?
		(v[0] > SQL_UHF_OFFSET_MAX ? SQL_UHF_OFFSET_MAX : v[0]) : SQL_UHF_OFFSET_DEFAULT;
	memset(v, 0, sizeof v);
	sql_uhf_rssi = codeplug_kv_get(CODEPLUG_KEY_UHF_SQL_RSSI, v, sizeof v) > 0 ? v[0] != 0u : true;
	if (uhf_open_dbm[0] == 0) {
		for (uint8_t n = 0; n < RADIO_SQUELCH_MAX; n++)
			uhf_open_dbm[n] = (int16_t)(((uhf_open_raw[n] + 1) >> 1) - 160);	// the first count over stock's line
		(void)radio_sql_rssi_levels(uhf_open_dbm);
	}
}

// The noise as the squelch is to see it (the checks above). On UHF: the offset, and the reading no lower than the
// signal strength allows (radio_sql_rssi_noise: under level n's line only at or over level n's strength)
static uint8_t squelch_noise(uint8_t noise)
{
	sql_settings();
	if (rx_hz >= VHF_UHF_SPLIT_HZ) {
		noise = (uint8_t)(noise + sql_uhf_offset > 0x7Fu ? 0x7Fu : noise + sql_uhf_offset);
		if (sql_uhf_rssi) {
			uint8_t by_rssi = radio_sql_rssi_noise(uhf_open_dbm, bk4819_rssi_dbm(last_rssi_raw));
			if (by_rssi > noise)
				noise = by_rssi > 0x7Fu ? 0x7Fu : by_rssi;
		}
	}
	sql_quiet = last_glitch <= SQL_GLITCH_OPEN_MAX ? (uint8_t)(sql_quiet < 0xFFu ? sql_quiet + 1u : 0xFFu) : 0u;
	sql_rough = last_glitch > SQL_GLITCH_CLOSE_MIN ? (uint8_t)(sql_rough < 0xFFu ? sql_rough + 1u : 0xFFu) : 0u;
	if (noise > SQL_GLITCH_WEAK_NOISE &&
	    (audio_open ? sql_rough >= SQL_CLOSE_POLLS : sql_quiet < SQL_OPEN_POLLS)) {
		noise = 0x7Fu;
	}
	return noise;
}

// Bench reads of the BK4819's registers (board_t.chip_reg: chip 0, page 0); no writes
bool ha2_chip_reg(uint8_t chip, uint8_t page, uint8_t reg, uint32_t *val, bool write)
{
	if (chip != 0u || page != 0u || write || reg > 0x7Fu || !chip_ok) {
		return false;
	}
	*val = bk4819_read(&bk, reg);
	return true;
}


static void status(radio_status_t *st)
{
	amp_settle();
	st->unlocked = false;
	st->carrier = false;
	if (!chip_ok || rx_hz == 0u) {
		st->rssi_dbm = -160;
		st->noise = UINT8_MAX;		// all noise: the squelch stays shut
		st->tone_ok = false;
		return;
	}
	if (transmitting) {			// nothing to measure while sending; the last reading stands
		st->rssi_dbm = bk4819_rssi_dbm(last_rssi_raw);
		st->noise = (uint8_t)(last_noise_raw & 0x7Fu);
		st->tone_ok = false;
		return;
	}
	last_rssi_raw = bk4819_read(&bk, BK4819_REG_RSSI);
	last_noise_raw = bk4819_read(&bk, BK4819_REG_NOISE);
#if CONFIG_AM_RX
	if (am_on) {
		// The reading and the gain it was taken at, before the loop's step changes the gain; the squelch from the
		// noise indicator alone (the loop holds 0x67 near its target with or without a signal)
		st->rssi_dbm = (int16_t)(bk4819_rssi_dbm(last_rssi_raw) - agc_table[agc_idx].db);
		uint32_t n = (last_noise_raw & 0x7Fu) + am_noise_off;
		st->noise = (uint8_t)(n > 0x7Fu ? 0x7Fu : n);
		st->tone_ok = true;
		if (agc_step(last_rssi_raw)) {
			wr(0x13, agc_table[agc_idx].word);
		}
		return;
	}
#endif
	last_glitch = (uint8_t)(bk4819_read(&bk, BK4819_REG_GLITCH) & 0xFFu);
	st->rssi_dbm = bk4819_rssi_dbm(last_rssi_raw);
	st->noise = squelch_noise((uint8_t)(last_noise_raw & 0x7Fu));
	st->tone_ok = bk4819_rx_tone_ok(&bk, bk_tone(rx_tone.type));
}

// Battery saving (hal_radio_t.rx_sleep, the core's duty cycle while idle on an FM channel): asleep, the chip's receive
// blocks are idle (0x30); its power (0x37), its tune and the front end stay as they are, and waking turns the receive
// blocks on again. Bringup 77 also powered the chip down (0x37 = 0x1D00) and switched the front end off, then tuned
// again to wake: a click from the speaker at each sleep and each wake (on the air: pairs 124 ms apart, 200 / 400 /
// 800 ms between them by the level), most likely the supply's step reaching the audio path. The core
// skips the squelch readings while asleep and for the first ones after waking (radio_sm.h RADIO_SAVE_SETTLE_MS)
static void rx_sleep(bool sleep)
{
	if (!chip_ok || transmitting || sleep == rx_asleep || (sleep && p25_on)) {
		return;		// the P25 monitor keeps the receiver awake
	}
	rx_asleep = sleep;
	if (sleep) {
		bk4819_set_state(&bk, BK4819_STATE_IDLE);
	} else if (rx_hz != 0u) {
		bk4819_set_state(&bk, BK4819_STATE_RX);
	}
}

static void audio(bool on)
{
	audio_open = on;
	if (!chip_ok) {
		return;
	}
	if (on) {
		if (transmitting) {
			return;			// tx_off puts the speaker back as asked
		}
		amp(true);
		af_update();
	} else {
		if (!beeping && !bcast_audio && (int32_t)(hal_millis() - amp_off_at) >= 0) {
			amp(false);	// else a beep or its hold has it: amp_settle turns it off
			beep_stop();
		}
		af_update();
	}
}

// A quarter of a sine, 65 points from 0 to 127
static const uint8_t sine_q[65] = {
	0, 3, 6, 9, 12, 16, 19, 22, 25, 28, 31, 34, 37, 40, 43, 46, 49, 51, 54, 57, 60, 63, 65, 68, 71, 73, 76, 78, 81,
	83, 85, 88, 90, 92, 94, 96, 98, 100, 102, 104, 106, 107, 109, 111, 112, 113, 115, 116, 117, 118, 120, 121, 122,
	122, 123, 124, 125, 125, 126, 126, 126, 127, 127, 127, 127,
};

static int sine(uint32_t phase)		// phase: a Q32 turn; -127..127
{
	uint32_t i = phase >> 24;		// 0..255
	uint32_t q = i & 63u;
	int v = (i & 64u) != 0 ? sine_q[64u - q] : sine_q[q];
	return (i & 128u) != 0 ? -v : v;
}

// Every carrier period (20 kHz) while a beep plays: the next point of the sine as the duty
__attribute__((hot)) void TIMER4_IRQHandler(void)
{
	TIMER_INTF(BEEP_TMR) = 0;
#if CONFIG_P25_MONITOR
	if (voice_on) {
		// The P25 monitor's voice: a line between samples, VOICE_SUBS carrier periods long; at rest when the ring is dry
		const int half = (int)(BEEP_PR / 2u);
		int next = voice_rd != voice_wr ? voice_ring[voice_rd % VOICE_RING] : 0;
		int v = (voice_last * (int)(VOICE_SUBS - voice_sub) + next * (int)voice_sub) / (int)VOICE_SUBS;

		if (cancel_on) {
			v = v * 5 / 8 + cancel_next();	// room for both
			v = v > 32767 ? 32767 : v < -32767 ? -32767 : v;
		}
		if (++voice_sub >= VOICE_SUBS) {
			voice_sub = 0;
			voice_last = (int16_t)next;
			if (voice_rd != voice_wr) {
				voice_rd++;
			}
		}
		BEEP_C2DT = (uint32_t)(half + v * (half - 1) / 32768);
		return;
	}
#endif
	const int8_t *pcm = pcm_s;
	if (pcm != NULL) {
		// A recording: each sample for two carrier periods (HAL_BEEP_PCM_HZ), after the lead's silent ones
		uint32_t i = pcm_i++;
		int v = 0;
		if (i >= pcm_end) {
			pcm_s = NULL;
			beep_amp = 0;
		} else if (i >= PCM_LEAD_PERIODS) {
			v = pcm[(i - PCM_LEAD_PERIODS) / PCM_PERIODS] * (int)beep_amp / 127;
		}
		BEEP_C2DT = (uint32_t)((int)(BEEP_PERIOD / 2u) + v);
		return;
	}
	uint32_t ph = beep_phase + beep_step;
	beep_phase = ph;
	BEEP_C2DT = (uint32_t)((int)(BEEP_PERIOD / 2u) + sine(ph) * (int)beep_amp / 127);
}

// The PWM off and PA1 back to a low output, with the amplifier already off (so the step isn't heard)
static void beep_stop(void)
{
	if ((BEEP_CTRL1 & 1u) != 0u) {
		BEEP_CTRL1 = 0;
		mcu_pin_out(PIN_BEEP, false, false);
	}
}

// The amplifier off once a beep's hold has run out, with nothing else playing. Radio task (status polls)
static void amp_settle(void)
{
	if (amp_on && !voice_on && !beeping && pcm_s == NULL && !audio_open && !bcast_audio && (int32_t)(hal_millis() - amp_off_at) >= 0) {
		amp(false);
		beep_stop();
		af_update();
	}
#if CONFIG_BT_AUDIO
	af_update();	// the headset's route changes from the key scan (bt_routed): written only on a change
#endif
}

static uint8_t beep_counts(uint8_t level)	// a level 0..100 as the sine's or the recording's amplitude in counts
{
	return (uint8_t)((BEEP_PERIOD / 2u - 1u) * (level > 100u ? 100u : level) / 100u);
}

// The PWM up at half duty before the amplifier, its step unheard, and the amplifier on
static void beep_up(void)
{
	if ((BEEP_CTRL1 & 1u) == 0u) {
		beep_phase = 0;
		BEEP_C2DT = BEEP_PERIOD / 2u;
		BEEP_SWEVT = 1u;
		BEEP_CTRL1 = (1u << 7) | 1u;	// buffered period, counting
		mcu_pin_af(PIN_BEEP, 0, false);
	}
	if (!amp_on) {
		amp(true);
		af_update();	// the channel's noise off under the beep
	}
}

// A beep (hal_radio_t.beep_tone): a sine of hz on PA1, its amplitude the level, through the speaker amplifier. Level
// 0 with hz is the silent lead (beep_lead_ms): the amplifier on and the PWM at half duty, so the amplifier's wake-up
// and the step to half duty come ahead of the tone. hz 0: the beep over; the amplifier stays on AMP_HOLD_MS
static void beep_tone(uint16_t hz, uint8_t level)
{
	if (hz == 0u) {
		if (!beeping) {
			return;
		}
		beeping = false;
		if (voice_on) {
			return;
		}
		beep_amp = 0;		// the PWM stays at half duty through the hold: no step at the next beep
		amp_off_at = hal_millis() + AMP_HOLD_MS;
		return;
	}
	if (p25_on) {
		return;			// the amplifier would play the P25 monitor's raw signal, and its voice has the PWM
	}
	pcm_s = NULL;		// a recording still playing gives way
	beep_step = (uint32_t)(((uint64_t)hz << 32) / BEEP_CARRIER_HZ);
	beep_amp = beep_counts(level);
	if (!beeping) {
		beeping = true;
		beep_up();
	}
}

// A recording (hal_radio_t.beep_pcm): its samples on PA1 at HAL_BEEP_PCM_HZ, timed by the PWM's own interrupt, so the
// pips of a talk permit tone keep their rhythm whatever the radio task is doing. The amplifier asleep: it runs the
// beep's silent lead first (beep_lead_ms)
static void beep_pcm(const int8_t *pcm, uint16_t n, uint8_t level)
{
	if (p25_on) {
		return;			// as beep_tone
	}
	pcm_s = NULL;
	bool asleep = !amp_on;
	beeping = false;	// the sine's over; the recording keeps the amplifier on (amp_settle)
	beep_amp = beep_counts(level);
	beep_up();
	uint32_t lead = asleep ? PCM_LEAD_PERIODS : 0u;
	pcm_i = PCM_LEAD_PERIODS - lead;
	pcm_end = PCM_LEAD_PERIODS + (uint32_t)n * PCM_PERIODS;
	amp_off_at = hal_millis() + (pcm_end - pcm_i) / (BEEP_CARRIER_HZ / 1000u) + AMP_HOLD_MS;
	pcm_s = pcm;
}

uint16_t ha2_rf_chip_id(void)
{
	return chip_id;
}

#if CONFIG_APRS_AFSK
// ---- APRS AFSK (hal_afsk.h). Transmit: the BK4819's own tone generator replaces the microphone (bk4819_tone_start,
// as stock's tone path), retuned to mark or space at each symbol by TMR6's interrupt at the baud rate, the phase carried
// over by the chip. The deviation follows 0x40 (bk4819_tone_deviation), scaled from the level. Receive: the FM audio
// the stock firmware samples for its own APRS decoder, on PA6 (ADC channel 6; about 0x94E at rest), streamed by the
// platform's ADC stream (the part's ADC1, TMR3 trigger, DMA1 channel 1: stock's own route, its literals at 0x0809F99C
// and 0x0809F994) into a ring the radio task reads. Until bringup 37 the stream ran on ADC3, which can't reach PA6, so
// nothing was ever decoded
#define AFSK_TMR		TIMER_BASE(5)
#define AFSK_COUNT_HZ		1000000u	// TMR6 counts microseconds
#define AFSK_TONE_GAIN		0x30u		// the tone generator's level; the deviation is 0x40's
#define AFSK_DEV_NOMINAL	0x04D0u		// 0x40 bits 11:0 at level 50, the plain TX deviation word
#define AFSK_RX_HZ		9600u
#define AFSK_RX_LEN		2048u		// 213 ms of audio: the core reads every poll
#define PIN_AFSK_RX		GPIOA, MCU_PIN(6)
#define ADC_CH_AFSK_RX		6u

static const uint8_t *afsk_tones;
static volatile uint16_t afsk_n, afsk_i;
static uint16_t afsk_mark, afsk_space;
static volatile bool afsk_sending;

static uint16_t afsk_hz(uint16_t i)
{
	return (afsk_tones[i >> 3] >> (i & 7u)) & 1u ? afsk_mark : afsk_space;
}

void TIMER5_IRQHandler(void)
{
	TIMER_INTF(AFSK_TMR) = 0;
	if (!afsk_sending) {
		return;
	}
	uint16_t i = afsk_i;
	if (i >= afsk_n) {
		TIMER_CTL0(AFSK_TMR) = 0;
		afsk_sending = false;
		return;
	}
	afsk_i = (uint16_t)(i + 1u);
	bk4819_tone_freq(&bk, afsk_hz(i));
}

static bool afsk_tx_start(const uint8_t *tones, uint16_t nbits, uint16_t baud, uint16_t mark_hz, uint16_t space_hz,
			  uint8_t level)
{
	if (!chip_ok || !transmitting || afsk_sending || tones == NULL || nbits == 0u || baud == 0u) {
		return false;
	}
	afsk_tones = tones;
	afsk_n = nbits;
	afsk_mark = mark_hz;
	afsk_space = space_hz;
	uint32_t dev = (uint32_t)AFSK_DEV_NOMINAL * (level > 100u ? 100u : level) / 50u;
	bk4819_tone_deviation(&bk, (uint16_t)(dev > 0xFFFu ? 0xFFFu : dev));
	bk4819_tone_start(&bk, afsk_hz(0), AFSK_TONE_GAIN);	// the first symbol now, the rest from the timer
	afsk_i = 1;
	mcu_tim_clock_on(6);
	TIMER_CTL0(AFSK_TMR) = 0;
	TIMER_PSC(AFSK_TMR) = SystemCoreClock / AFSK_COUNT_HZ - 1u;
	TIMER_CAR(AFSK_TMR) = (AFSK_COUNT_HZ + baud / 2u) / baud - 1u;
	TIMER_SWEVG(AFSK_TMR) = TIMER_SWEVG_UPG;	// load PSC and CAR
	TIMER_INTF(AFSK_TMR) = 0;
	TIMER_DMAINTEN(AFSK_TMR) = TIMER_DMAINTEN_UPIE;
	afsk_sending = true;
	TIMER_CTL0(AFSK_TMR) = TIMER_CTL0_UPS | TIMER_CTL0_CEN;
	return true;
}

static bool afsk_tx_busy(void)
{
	return afsk_sending;
}

static void afsk_tx_stop(void)
{
	TIMER_CTL0(AFSK_TMR) = 0;
	afsk_sending = false;
	if (chip_ok && transmitting) {
		bk4819_tone_stop(&bk);		// the microphone path back; the core unkeys next
	}
}

static uint16_t afsk_rx_buf[AFSK_RX_LEN];
static uint16_t afsk_rx_pos;
// The pin's rest level (Q8 of the 12-bit reading), followed slowly: it sits near 0x94E, not mid-scale, and the
// demodulator wants the tones centred on zero. A time constant of 256 samples (27 ms) is far below 1200 Hz
#define AFSK_RX_REST	0x94Eu
static int32_t afsk_rx_dc;
// Counts for the debug link (hal_afsk_t.rx_stats): samples handed to the core, and the audio lost when a read came more
// than the ring's 213 ms after the last one (the stream wrapped over what was not read yet)
#define AFSK_RX_SETTLE		512u		// samples dropped after a start while the rest level settles (53 ms)
static uint32_t afsk_rx_samples, afsk_rx_lost, afsk_rx_last_ms;
static uint16_t afsk_rx_settle;

// The receive audio's last 1.7 s, 8 bits a sample (the reading's top 8), for the bench: it stops when a signal has
// been heard (the squelch open 300 ms and then shut, or open 1.5 s: state 1) or a frame decodes (state 2), so a tool
// can read what the decoder got (tools/ha2_update.py finds it on the diagnostics page and writes 0 to state to record
// again). Not on FCS errors: the noise of a quiet channel makes those
#define AFSK_CAP_MIN_MS		300u
#define AFSK_CAP_LONG_MS	1500u
ha2_afsk_cap_t ha2_afsk_cap;	// zeroed; its header is filled at the first start
static uint32_t afsk_cap_open_ms;	// when the squelch opened, 0 while shut

static void afsk_cap_check(void)
{
#if CONFIG_APRS_RX
	aprs_rx_stats_t rs;
	aprs_rx_stats(&rs);
	uint32_t now = hal_millis();
	bool open = audio_open && !transmitting;
	uint32_t held = afsk_cap_open_ms != 0 ? now - afsk_cap_open_ms : 0;
	if (ha2_afsk_cap.state == 0 && ha2_afsk_cap.pos >= HA2_AFSK_CAP_LEN) {
		if (rs.frames != ha2_afsk_cap.good_seen) {
			ha2_afsk_cap.state = 2;
		} else if ((!open && held >= AFSK_CAP_MIN_MS) || (open && held >= AFSK_CAP_LONG_MS)) {
			ha2_afsk_cap.state = 1;
		}
	}
	if (open && afsk_cap_open_ms == 0) {
		afsk_cap_open_ms = now | 1u;
	} else if (!open) {
		afsk_cap_open_ms = 0;
	}
	ha2_afsk_cap.fcs_seen = rs.fcs_errors;
	ha2_afsk_cap.good_seen = rs.frames;
#endif
}

static bool afsk_rx_start(void)
{
	mcu_pin_analog(PIN_AFSK_RX);
	afsk_listen = true;
	af_update();
	mcu_adc_stream_start(ADC_CH_AFSK_RX, AFSK_RX_HZ, afsk_rx_buf, AFSK_RX_LEN);
	afsk_rx_pos = 0;
	afsk_rx_dc = (int32_t)AFSK_RX_REST << 8;
	afsk_rx_settle = AFSK_RX_SETTLE;
	afsk_rx_last_ms = hal_millis();
	ha2_afsk_cap.magic = HA2_AFSK_CAP_MAGIC;
	ha2_afsk_cap.rate = AFSK_RX_HZ;
	ha2_afsk_cap.len = HA2_AFSK_CAP_LEN;
	if (ha2_afsk_cap.state == 0) {
		ha2_afsk_cap.pos = 0;		// a fresh start: no audio from before the gap in front of a frame
	}
	return true;
}

static uint16_t afsk_rx_read(int16_t *buf, uint16_t max)
{
	uint32_t now = hal_millis(), gap = now - afsk_rx_last_ms;
	afsk_rx_last_ms = now;
	afsk_cap_check();	// what the decoder made of the audio handed over before this read
	uint32_t ring_ms = AFSK_RX_LEN * 1000u / AFSK_RX_HZ;
	if (gap > ring_ms) {
		afsk_rx_lost += (gap - ring_ms) * AFSK_RX_HZ / 1000u;
	}
	uint16_t wr_pos = mcu_adc_stream_pos(AFSK_RX_LEN) % AFSK_RX_LEN, n = 0;
	while (n < max && afsk_rx_pos != wr_pos) {
		int32_t raw = (int32_t)(afsk_rx_buf[afsk_rx_pos] & 0xFFFu) << 8;
		afsk_rx_pos = (uint16_t)((afsk_rx_pos + 1u) % AFSK_RX_LEN);
		afsk_rx_dc += (raw - afsk_rx_dc) >> (afsk_rx_settle ? 4 : 8);	// settles fast, then follows slowly
		if (afsk_rx_settle) {
			afsk_rx_settle--;
			continue;
		}
		if (ha2_afsk_cap.state == 0) {
			uint32_t at = ha2_afsk_cap.pos % HA2_AFSK_CAP_LEN;
			ha2_afsk_cap.data[at] = (uint8_t)(raw >> 12);
			if ((at & 63u) == 0u) {
				ha2_afsk_cap.flags[at / 64u] = (uint8_t)((amp_on ? 1u : 0u) | (af_written == BK_AF_FM ? 2u : 0u) |
									 (audio_open ? 4u : 0u));
			}
			ha2_afsk_cap.pos++;
		}
		// Q8 to Q15 at x8 on the 12-bit swing: x16 put about 14 % of a strong packet's samples on the rails
		// (on-air reports of bringups 58 and 63), and a clipped tone pair loses the decoder bits
		int32_t v = (raw - afsk_rx_dc) >> 5;
		buf[n++] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
	}
	afsk_rx_samples += n;
	return n;
}

static void afsk_rx_stats(uint32_t *blocks, uint32_t *lost)
{
	*blocks = afsk_rx_samples / 64u;
	*lost = afsk_rx_lost / 64u;
}

static void afsk_rx_stop(void)
{
	mcu_adc_stream_stop();
	afsk_listen = false;
	af_update();
}

const hal_afsk_t ha2_afsk = {
	.tx_start = afsk_tx_start,
	.tx_busy = afsk_tx_busy,
	.tx_stop = afsk_tx_stop,
	.rx_rate_hz = HAL_AFSK_RX_RATE(AFSK_RX_HZ),
	.rx_start = afsk_rx_start,
	.rx_read = afsk_rx_read,
	.rx_stop = afsk_rx_stop,
	.rx_stats = afsk_rx_stats,
};
#endif
#if CONFIG_P25_MONITOR
// ---- The P25 monitor's tap (hal_p25tap.h, docs/spec/p25-monitor.md). Receive: the BK4819 in its digital receive mode
// (bk4819_dmr_rx_enter: the discriminator without the audio filters) on PA6 at 24 kHz. The board loses the low end on the
// way (-20 dB at 700 Hz, -50 dB at 100 Hz, whatever the chip's filters: bringup 48's recordings), which the taps below
// undo: fitted by tools/p25cap on recordings of a P25 control channel and of a portable's simplex voice. Speaker: the beep's PWM on PA1, counting at
// the full clock (10 bits instead of a beep's 6) at 64 kHz, eight carrier periods a voice sample
#include "air/air_dfe.h"
#include "p25_taps.h"
// The chip's output feeds the speaker amplifier too, so the raw signal sounds under the decoded voice. Its level can go down
// for that (P25 Monitor's keys 1-3), at the cost of its margin over PA6's own noise. Level 0 is the one the taps' recordings
// were made at. The second build ran 10 dB down and lost most of the voice of a strong signal (V495/367, no overload): as
// if PA6 had 150 rms of noise in the band, of the signal's 4465. The taps are fitted with that much and more, and in
// simulation lose less voice 7 dB down than the first ones did at level 0
static const uint16_t p25_levels[] = {
	BK4819_AF_GAIN_DMR,					// as recorded, 280 counts rms
	(BK4819_AF_GAIN_DMR & ~0x0FF0u) | 0x00D0u,		// -5 dB: AF Rx Gain2 0x17 to 0x0D, 0.5 dB a code
	(BK4819_AF_GAIN_DMR & ~0x0FF0u) | 0x0070u,		// -8 dB
};
static uint8_t p25_level;
static uint16_t p25_noise;	// PA6 with the chip's output muted, rms in 1/16 counts
#define P25_OVER	8u
#define P25_RAW_LEN	(AFSK_RX_LEN / P25_OVER)	// samples the DMA's buffer holds: 10.7 ms, an interrupt each half
#define P25_RING	4096u				// 170 ms of samples
static int16_t p25_ring[P25_RING];
static volatile uint16_t p25_wr;		// samples written, running free
static const air_dfe_taps_t p25_taps = {
	.nf = sizeof(p25_fwd) / sizeof(p25_fwd[0]), .nb = sizeof(p25_back) / sizeof(p25_back[0]),
	.fwd = p25_fwd, .unit = P25_TAPS_UNIT, .back = p25_back,
};

ha2_p25cap_t ha2_p25cap;
static uint16_t p25_rd;
static uint16_t p25_7e, p25_2b;		// the filter words before, put back after
static struct {				// ... and the channel's tuning
	uint32_t hz;
	radio_bw_t bw;
	subtone_t tone;
	bool scan;
} p25_was;

// Half the DMA's buffer is in: its readings summed, P25_OVER a sample
__attribute__((hot)) void MCU_ADC_STREAM_HANDLER(void)
{
	mcu_adc_stream_ack();
	// The DMA writes one half: the other is the one that filled
	const uint16_t *src = mcu_adc_stream_pos(AFSK_RX_LEN) % AFSK_RX_LEN < AFSK_RX_LEN / 2u ? &afsk_rx_buf[AFSK_RX_LEN / 2u] :
			      afsk_rx_buf;
	uint16_t w = p25_wr;

	for (unsigned i = 0; i < P25_RAW_LEN / 2u; i++) {
		uint32_t sum = 0;

		for (unsigned k = 0; k < P25_OVER; k++) {
			sum += *src++;		// 12 bits: the data register's others are 0
		}
		p25_ring[w++ % P25_RING] = (int16_t)(((int32_t)sum - (int32_t)(2048u * P25_OVER)) * (int32_t)(16u / P25_OVER));
	}
	p25_wr = w;
}

// The raw signal's opposite for the carrier period after this one, from the newest three readings (the beep timer's
// interrupt)
__attribute__((hot)) static int32_t cancel_next(void)
{
	uint16_t at = mcu_adc_stream_pos(AFSK_RX_LEN);
	uint32_t sum = 0;

	for (uint8_t i = 0; i < 3u; i++) {
		at = (uint16_t)((at - 1u) % AFSK_RX_LEN);
		sum += afsk_rx_buf[at];
	}
	return rawcancel_step(&cancel_line, (int16_t)((int32_t)(sum * 16u / 3u) - 32768), cancel_taps) * cancel_q8 / 256;
}

// The rms of the last 21 ms of samples about their mean
static uint16_t p25_rms(void)
{
	const uint16_t n = 512, from = (uint16_t)(p25_wr - n);
	int32_t mean = 0;
	uint32_t root = 0;
	uint64_t sq = 0;

	for (uint16_t i = 0; i < n; i++) {
		mean += p25_ring[(uint16_t)(from + i) % P25_RING];
	}
	mean /= n;
	for (uint16_t i = 0; i < n; i++) {
		int32_t d = p25_ring[(uint16_t)(from + i) % P25_RING] - mean;

		sq += (uint64_t)((int64_t)d * d);
	}
	sq /= n;
	while ((uint64_t)(root + 1u) * (root + 1u) <= sq && root < 0xFFFFu) {
		root++;
	}
	return (uint16_t)root;
}

static bool p25tap_open(void)
{
	if (!chip_ok || transmitting || afsk_listen || p25_on || rx_hz == 0u || bcast_audio || am_on) {
		return false;
	}
	p25_on = true;			// af_update leaves the output alone from here
	pcm_s = NULL;			// the key beep that opened the page: its amplifier hold would play the raw signal
	beeping = false;
	amp(false);
	beep_stop();
	wr(BK4819_REG_AF, BK4819_AF_MUTE);
	mcu_pin_analog(PIN_AFSK_RX);
	p25_rd = p25_wr = 0;
	mcu_adc_stream_start(ADC_CH_AFSK_RX, HA2_P25CAP_HZ * P25_OVER, afsk_rx_buf, AFSK_RX_LEN);
	NVIC_SetPriority(MCU_ADC_STREAM_IRQn, 6);	// no RTOS call in it
	NVIC_EnableIRQ(MCU_ADC_STREAM_IRQn);
	hal_delay_ms(40);
	p25_noise = p25_rms();
	p25_7e = bk4819_read(&bk, BK4819_REG_AGC_DC);
	p25_2b = bk4819_read(&bk, BK4819_REG_AF_FILTER);
	bk4819_set_state(&bk, BK4819_STATE_IDLE);
	bk4819_dmr_rx_enter(&bk);	// 0x47 = 0x6143: the output on, digital
	// The taps are this filter's, and the chip's tone decoders stay off the discriminator
	p25_was.hz = rx_hz;
	p25_was.bw = rx_bw;
	p25_was.tone = rx_tone;
	p25_was.scan = tone_scan_on;
	rx_bw = RADIO_BW_12K5;
	rx_tone = (subtone_t){ TONE_NONE, 0 };
	tone_scan_on = false;
	tune();
	wr(BK4819_REG_AF_GAIN, p25_levels[p25_level]);	// bk4819_dmr_rx_end writes the channel's back
	p25_rd = p25_wr;
	ha2_p25cap.magic = HA2_P25CAP_MAGIC;
	ha2_p25cap.rate = HA2_P25CAP_HZ;
	ha2_p25cap.len = HA2_P25CAP_LEN;
	ha2_p25cap.state = 0;
	return true;
}

// The voice's PWM period, and back to the beep's. The amplifier is off, or the duty at half in both
static bool voice_wanted;		// the monitor has the speaker on; the cancel trial's listening holds it on besides
static hal_p25tap_cancel_t cancel;

static void voice_output(bool on)
{
	if (on == voice_on) {
		return;
	}
	if (on) {
		pcm_s = NULL;
		beeping = false;
		voice_rd = voice_wr = voice_sub = 0;
		voice_last = 0;
		BEEP_CTRL1 = 0;
		BEEP_DIV = 0;
		BEEP_PR = SystemCoreClock / VOICE_CARRIER_HZ - 1u;
		BEEP_C2DT = SystemCoreClock / VOICE_CARRIER_HZ / 2u;
		BEEP_SWEVT = 1u;
		voice_on = true;
		BEEP_CTRL1 = (1u << 7) | 1u;
		mcu_pin_af(PIN_BEEP, 0, false);
		amp(true);
	} else {
		amp(false);
		BEEP_CTRL1 = 0;
		voice_on = false;
		mcu_pin_out(PIN_BEEP, false, false);
		BEEP_DIV = SystemCoreClock / BEEP_COUNT_HZ - 1u;
		BEEP_PR = BEEP_PERIOD - 1u;
	}
}

static void p25tap_close(void)
{
	voice_wanted = cancel.listen = false;
	voice_output(false);
	NVIC_DisableIRQ(MCU_ADC_STREAM_IRQn);
	mcu_adc_stream_stop();
	NVIC_ClearPendingIRQ(MCU_ADC_STREAM_IRQn);
	bk4819_set_state(&bk, BK4819_STATE_IDLE);
	bk4819_dmr_rx_end(&bk);
	wr(BK4819_REG_AGC_DC, p25_7e);
	wr(BK4819_REG_AF_FILTER, p25_2b);
	if (ha2_p25cap.state == 1u || ha2_p25cap.state == 2u) {
		ha2_p25cap.state = 4u;
	}
	rx_hz = p25_was.hz;
	rx_bw = p25_was.bw;
	rx_tone = p25_was.tone;
	tone_scan_on = p25_was.scan;
	p25_on = false;
	af_written = 0xFFFFu;
	af_update();
}

static void p25tap_tune(uint32_t hz)
{
	rx_hz = hz;
	tune();
}

__attribute__((hot)) static uint16_t p25tap_read(int16_t *buf, uint16_t max, bool *lost)
{
	uint16_t n = 0;

	*lost = (uint16_t)(p25_wr - p25_rd) > P25_RING;
	if (*lost) {
		p25_rd = (uint16_t)(p25_wr - P25_RING / 2u);
	}
	if (ha2_p25cap.state == 1u) {
		ha2_p25cap.pos = ha2_p25cap.lost = 0;
		ha2_p25cap.hz = rx_hz;
		ha2_p25cap.rssi_dbm = bk4819_rssi_dbm(last_rssi_raw);
		ha2_p25cap.state = 2u;
	}
	ha2_p25cap.lost += *lost;
	while (n < max && p25_rd != p25_wr) {
		int16_t v = p25_ring[p25_rd++ % P25_RING];

		buf[n++] = v;
		if (ha2_p25cap.state == 2u) {
			ha2_p25cap.data[ha2_p25cap.pos++] = v;
			if (ha2_p25cap.pos >= HA2_P25CAP_LEN) {
				ha2_p25cap.state = 3u;
			}
		}
	}
	return n;
}

static uint16_t p25tap_waiting(void)
{
	return (uint16_t)(p25_wr - p25_rd);
}

static uint8_t p25tap_set_level(int8_t level)
{
	if (level >= 0 && (size_t)level < sizeof(p25_levels) / sizeof(p25_levels[0])) {
		p25_level = (uint8_t)level;
		wr(BK4819_REG_AF_GAIN, p25_levels[p25_level]);
	}
	return p25_level;
}

static uint16_t p25tap_noise(void)
{
	return p25_noise;
}

static int16_t p25tap_rssi(void)
{
	last_rssi_raw = bk4819_read(&bk, 0x67) & 0x1FFu;
	return bk4819_rssi_dbm(last_rssi_raw);
}

static void p25tap_speaker(bool on)
{
	voice_wanted = on;
	voice_output(on || cancel.listen);
}

// How the raw signal and the MCU's output add at the amplifier isn't known: level, delay and polarity are set by ear on the
// monitor's page. The settings last until the radio is switched off
static hal_p25tap_cancel_t p25tap_cancel(uint8_t op)
{
	static const uint16_t gain[] = { 64, 81, 102, 128, 161, 203, 256, 322, 406, 511, 643, 810, 1019, 1283, 1615, 2033 };	// 2 dB apart
	static uint8_t g = 6, d;	// 0 dB, no delay but the MCU's

	switch (op) {
	case HAL_P25TAP_CANCEL_TOGGLE:	cancel.on = !cancel.on; break;
	case HAL_P25TAP_CANCEL_LESS:	g = g > 0u ? (uint8_t)(g - 1u) : g; break;
	case HAL_P25TAP_CANCEL_MORE:	g = g + 1u < sizeof(gain) / sizeof(gain[0]) ? (uint8_t)(g + 1u) : g; break;
	case HAL_P25TAP_CANCEL_EARLIER:	d = d > 0u ? (uint8_t)(d - 1u) : d; break;
	case HAL_P25TAP_CANCEL_LATER:	d = d + 1u < sizeof(p25_cancel_us) ? (uint8_t)(d + 1u) : d; break;
	case HAL_P25TAP_CANCEL_FLIP:	cancel.flip = !cancel.flip; break;
	case HAL_P25TAP_CANCEL_LISTEN:	cancel.listen = !cancel.listen; break;
	default:			return cancel;
	}
	cancel.db = (int8_t)(2 * (int)g - 12);
	cancel.us = p25_cancel_us[d];
	NVIC_DisableIRQ(TIMER4_IRQn);
	memcpy(cancel_taps, p25_cancel_taps[d], sizeof(cancel_taps));
	cancel_q8 = cancel.flip ? gain[g] : -(int32_t)gain[g];
	if (cancel.on && !cancel_on) {
		rawcancel_start(&cancel_line, p25_ring[(uint16_t)(p25_wr - 1u) % P25_RING]);
	}
	cancel_on = cancel.on;
	NVIC_EnableIRQ(TIMER4_IRQn);
	voice_output(voice_wanted || cancel.listen);
	return cancel;
}

static bool p25tap_spk_ready(void)
{
	return voice_on && (uint16_t)(voice_wr - voice_rd) <= 3u * HAL_P25TAP_BLOCK;
}

static void p25tap_spk_write(const int16_t *pcm)
{
	uint16_t w = voice_wr;

	for (unsigned i = 0; i < HAL_P25TAP_BLOCK; i++) {
		voice_ring[(uint16_t)(w + i) % VOICE_RING] = pcm[i];
	}
	voice_wr = (uint16_t)(w + HAL_P25TAP_BLOCK);
}

const hal_p25tap_t ha2_p25tap = {
	.taps = &p25_taps, .open = p25tap_open, .close = p25tap_close, .tune = p25tap_tune, .read = p25tap_read, .waiting = p25tap_waiting, .drop_over = P25_RING * 3u / 4u,
	.voice_gain_q8 = 2560,	// 20 dB, through the peak limiter: decoded speech peaks near 4700, and the raw signal is under it
	.rssi_dbm = p25tap_rssi, .set_level = p25tap_set_level,
	.noise = p25tap_noise, .speaker = p25tap_speaker, .spk_ready = p25tap_spk_ready, .spk_write = p25tap_spk_write,
	.cancel = p25tap_cancel,
};
#endif

#if CONFIG_SPECTRUM
// The spectrum analyzer's sweep (hal_radio.h sweep, sweep_rssi), after stock V1.00.07.007's "spectrumGraph" task
// (0x080A5B1C): the registers it changes are saved and written back after (0x08033AA4, 0x08033B1C), and each step
// retunes with the band's receive path (0x08016D8C) and reads 0x67. The receiver stays set up as for a channel (its
// register changes for the sweep read nothing on the radio: bringup 94), and the reading waits until it settles
static uint16_t sweep_saved[BK4819_SWEEP_SAVED];
static bool sweeping;
static int8_t sweep_uhf = -1;	// the receive path set for the sweep (-1: none yet)

static bool sweep(bool on)
{
	if (!chip_ok || transmitting)
		return false;
	if (on == sweeping)
		return true;
	if (on) {
		audio(false);
		bk4819_sweep_begin(&bk, sweep_saved, BK4819_BW_12K5);
		sweep_uhf = -1;
	} else {
		bk4819_sweep_end(&bk, sweep_saved);
		af_written = 0xFFFFu;	// 0x47 came back as it was: write the AF output as audio() has it again
		af_update();
	}
	sweeping = on;
	return true;
}

static int16_t sweep_rssi(uint32_t hz)
{
	if (!sweeping)
		return -160;
	int8_t uhf = hz >= VHF_UHF_SPLIT_HZ;
	if (uhf != sweep_uhf) {	// one receive path at a time, as tune()
		sweep_uhf = uhf;
		if (uhf) {
			mcu_pin_write(PIN_RX_VHF, false);
			mcu_pin_write(PIN_RX_UHF, true);
		} else {
			mcu_pin_write(PIN_RX_UHF, false);
			mcu_pin_write(PIN_RX_VHF, true);
		}
	}
	bk4819_sweep_tune(&bk, hz);
	return bk4819_rssi_dbm(bk4819_sweep_read(&bk, hal_delay_ms));
}
#endif

#if CONFIG_SUBTONE
// The tone monitor: the chip's CTCSS / DCS scan on a channel with no RX tone. The scan's registers and its words as
// stock V1.00.07.007 reads them (0x08009F92 starts the scan, 0x08009FBC reads 0x69 / 0x6A, then 0x68): DCS as a
// 23-bit word, matched against every code's word at every rotation (0x08014B14), CTCSS as Hz x 10. Stock shows a DCS
// code as "D%03oN / D%03oI": the code read and its inverted twin
static void tone_scan(bool on)
{
	tone_scan_on = on;
	if (chip_ok && !transmitting && !am_on && rx_hz != 0u && rx_tone.type == TONE_NONE)
		bk4819_tone_scan(&bk, on);
}

static bool tone_heard(subtone_t *t, uint16_t *dcs_inv)
{
	if (!tone_scan_on || !chip_ok || transmitting || am_on || rx_tone.type != TONE_NONE)
		return false;
	uint16_t ct = 0;
	uint32_t word = 0;
	switch (bk4819_tone_scan_read(&bk, &ct, &word)) {
	case BK4819_TONE_CTCSS:
		*t = (subtone_t){ TONE_CTCSS, ct };
		*dcs_inv = UINT16_MAX;
		return ct >= 600u && ct <= 2600u;
	case BK4819_TONE_DCS: {
		uint16_t code = 0, inv = 0;
		if (!subaudio_dcs_decode(word, tones_dcs, TONES_DCS_COUNT, &code))
			return false;
		*t = (subtone_t){ TONE_DCS, code };
		*dcs_inv = subaudio_dcs_decode(~word & 0x7FFFFFu, tones_dcs, TONES_DCS_COUNT, &inv) ? inv : UINT16_MAX;
		return true;
	}
	default:
		return false;
	}
}
#endif

const hal_radio_t ha2_radio = {
	.init = init,
	.set_mode = set_mode,
	.rx = rx,
	.tx = tx,
	.tx_off = tx_off,
	.tx_drive_level = tx_drive_level,
	.tx_drive = tx_drive,
	.tx_drive_top = tx_drive_top,
	.tx_drive_now = tx_drive_now,
	.status = status,
	.rx_sleep = rx_sleep,
#if CONFIG_SUBTONE
	.tone_scan = tone_scan,
	.tone_heard = tone_heard,
#endif
#if CONFIG_SPECTRUM
	.sweep = sweep,
	.sweep_rssi = sweep_rssi,
#endif
#if CONFIG_AM_RX
	.rx_am = rx_am,
#endif
	.audio = audio,
	.beep_tone = beep_tone,
	.beep_pcm = beep_pcm,
	.beep_lead_ms = BEEP_LEAD_MS,	// the amplifier's wake-up ahead of the tone (10 ms lost a 25 ms key beep, 60 clipped some)
};
