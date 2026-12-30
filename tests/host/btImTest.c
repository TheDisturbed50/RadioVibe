// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The "+IM_" dialect (drivers/bluetooth/cmd_im/bt_im.h): its lines (ready, version, found devices, links, PTT of a
// headset and a PTT button, the toggle, phones, audio), the requests as lines, then the session: supply on, the
// module's start, the set-up, a module that never answers, the user's off and on, a restart by itself
#include <stdio.h>
#include "bluetooth/cmd_im/bt_im.h"

static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static bt_im_t im;

static void feed(bt_t *b, const char *s)
{
	while (*s != '\0') {
		bt_im_byte(&im, b, (uint8_t)*s++);
	}
}

static void allow_all(bt_t *b)
{
	for (uint8_t i = 0; i < b->links; i++) {
		b->linked[i].uses = HAL_BT_USE_ALL;
	}
}

static void test_lines(void)
{
	bt_t b;
	bt_init(&b);
	bt_im_init(&im);
	feed(&b, "+IM_READY\r\n");
	CHECK(b.present && im.readies == 1 && b.reply == BT_IM_R_READY);
	feed(&b, "+IM_VERSION:IM_BT_V1.2\r\n");
	CHECK(strcmp(b.module_ver, "IM_BT_V1.2") == 0 && b.reply == BT_R_VER);
	feed(&b, "+OK\r\n");
	CHECK(b.reply == BT_R_OK);
	// a search: two headsets (one twice) and its end
	b.scanning = true;
	feed(&b, "+IM_EARDEV:A1B2C3D4E5F6,Earbud X\r\n+IM_EARDEV:0011223344FF,Car kit\r\n+IM_EARDEV:A1B2C3D4E5F6,Earbud X\r\n");
	CHECK(b.scan_n == 2 && b.scan[0].kind == HAL_BT_KIND_HEADSET && strcmp(b.scan[0].name, "Earbud X") == 0);
	feed(&b, "+IM_BT_SCAN_STOP\r\n");
	CHECK(!b.scanning);
	// a PTT search: a button by its name, another device as other
	b.scan_n = 0;
	feed(&b, "+IM_BLE:C0FFEE001122,BT PTT-Z1\r\n+IM_BLE:C0FFEE001133,Tag\r\n");
	CHECK(b.scan_n == 2 && b.scan[0].kind == HAL_BT_KIND_PTT && b.scan[1].kind == HAL_BT_KIND_OTHER);
	// the button links with the address the connect asked for and its name from the search
	memcpy(im.want, b.scan[0].addr, 6);
	im.want_kind = HAL_BT_KIND_PTT;
	im.want_set = true;
	uint8_t gen = b.link_gen;
	feed(&b, "+IM_BLE_RING_CONN\r\n");
	CHECK(b.links == 1 && b.linked[0].kind == HAL_BT_KIND_PTT && b.link_gen != gen);
	CHECK(memcmp(b.linked[0].addr, b.scan[0].addr, 6) == 0 && strcmp(b.linked[0].name, "BT PTT-Z1") == 0);
	feed(&b, "+IM_BLE_RING_CONN\r\n");	// again: one entry
	CHECK(b.links == 1);
	// its PTT counts only once the core allowed it
	feed(&b, "+IM_RING_PTT_KEYDOWN\r\n");
	CHECK(b.fob_ptt && !bt_ptt(&b));
	allow_all(&b);
	CHECK(bt_ptt(&b));
	feed(&b, "+IM_RING_PTT_KEYUP\r\n");
	CHECK(!bt_ptt(&b));
	// toggle: a press keys, the next press ends it, releases change nothing
	b.fob_toggle = true;
	feed(&b, "+IM_RING_PTT_KEYDOWN\r\n+IM_RING_PTT_KEYUP\r\n");
	CHECK(bt_ptt(&b));
	feed(&b, "+IM_RING_PTT_KEYDOWN\r\n+IM_RING_PTT_KEYUP\r\n");
	CHECK(!bt_ptt(&b));
	b.fob_toggle = false;
	// a headset the module linked by itself: no address, its button PTT once allowed
	feed(&b, "+IM_BT_EAR_CONN\r\n");
	CHECK(b.links == 2 && b.linked[1].kind == HAL_BT_KIND_HEADSET && bt_addr_zero(b.linked[1].addr));
	allow_all(&b);
	feed(&b, "+IM_EAR_PTT_KEYDOWN\r\n");
	CHECK(b.hf_ptt && bt_ptt(&b));
	// its link ends: its PTT with it, the button stays
	feed(&b, "+IM_BT_DISCN\r\n");
	CHECK(b.links == 1 && b.linked[0].kind == HAL_BT_KIND_PTT && !bt_ptt(&b));
	feed(&b, "+IM_RING_PTT_KEYDOWN\r\n");
	CHECK(bt_ptt(&b));
	feed(&b, "+IM_BLE_RING_DISCN\r\n");
	CHECK(b.links == 0 && !bt_ptt(&b));
	// audio and phones
	feed(&b, "+IM_SCO_CONN\r\n");
	CHECK(b.audio);
	feed(&b, "+IM_SCO_DISCN\r\n+IM_BLE_PHONE_CONN\r\n");
	CHECK(!b.audio && b.data_kind == HAL_BT_KIND_PHONE);
	// a CR-less line, an empty one and an unknown one: counted, nothing else
	uint32_t lines = b.lines;
	feed(&b, "+IM_SOMETHING_NEW\n\r\n");
	CHECK(b.lines == lines + 2u && b.links == 0);
}

static void test_requests(void)
{
	bt_t b;
	bt_init(&b);
	bt_im_init(&im);
	bt_im_ctl_t c;
	memset(&c, 0, sizeof c);
	char out[BT_CTL_LINE];
	CHECK(bt_im_ctl_line(&c, &im, &b, out) == 0);
	bt_ctl_ask(&c.want, BT_IM_DO_SCAN);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+BT_SCAN=ON\r\n") == 0 && b.scanning);
	bt_ctl_ask(&c.want, BT_IM_DO_LE_SCAN);
	bt_ctl_ask(&c.want, BT_IM_DO_LE_MASTER);
	bt_ctl_ask(&c.want, BT_IM_DO_LE_AUTO);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+BLE_MASTER=ON\r\n") == 0);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+BLE_SCANATCN=ON\r\n") == 0);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+BLE_SCAN=ON\r\n") == 0);
	static const uint8_t a[6] = { 0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6 };
	memcpy(im.want, a, 6);
	bt_ctl_ask(&c.want, BT_IM_DO_EAR_CONN);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+EAR_CONN=A1B2C3D4E5F6\r\n") == 0);
	bt_ctl_ask(&c.want, BT_IM_DO_RING_CONN);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+RING_CONN=A1B2C3D4E5F6\r\n") == 0);
	strcpy(c.name, "RadioVibe radio");
	bt_ctl_ask(&c.want, BT_IM_DO_NAME);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+WRITE_NAME=RadioVibe radio\r\n") == 0 &&
	      strcmp(b.name, "RadioVibe radio") == 0);
	c.mic = 7;
	bt_ctl_ask(&c.want, BT_IM_DO_MICGAIN);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+MICGAIN=7\r\n") == 0);
	// A headset's audio, as the stock firmware asks for it: ON as the radio's audio starts with the link down, OFF as
	// the hold ends with the link up, never again while the module may still be opening the link
	b.audio = false;
	bt_im_ctl_audio(&c, &b, 0, 0);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) == 0);		// none open: nothing to close
	bt_im_ctl_audio(&c, &b, BT_AUDIO_LINK | BT_AUDIO_SPK, 100);			// the squelch opens
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+BT_CALL=ON\r\n") == 0);
	bt_im_ctl_audio(&c, &b, BT_AUDIO_LINK | BT_AUDIO_SPK, 5000);			// still playing, no link yet: no second line
	CHECK(bt_im_ctl_line(&c, &im, &b, out) == 0);
	b.audio = true;						// +IM_SCO_CONN
	bt_im_ctl_audio(&c, &b, BT_AUDIO_LINK, 6000);		// held between overs
	bt_im_ctl_audio(&c, &b, BT_AUDIO_LINK | BT_AUDIO_SPK, 7000);			// the next over: the link is up
	CHECK(bt_im_ctl_line(&c, &im, &b, out) == 0);
	b.audio = false;					// the module ended the link by itself
	bt_im_ctl_audio(&c, &b, BT_AUDIO_LINK, 8000);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) == 0);		// nothing until the radio's audio starts again
	bt_im_ctl_audio(&c, &b, BT_AUDIO_LINK | BT_AUDIO_MIC, 9000);	// a transmission: asked again
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+BT_CALL=ON\r\n") == 0);
	bt_im_ctl_audio(&c, &b, BT_AUDIO_LINK, 9500);
	bt_im_ctl_audio(&c, &b, BT_AUDIO_LINK | BT_AUDIO_SPK, 10000);			// within the gap of the last ON: not again
	CHECK(bt_im_ctl_line(&c, &im, &b, out) == 0);
	b.audio = true;
	bt_im_ctl_audio(&c, &b, BT_AUDIO_LINK, 12000);
	bt_im_ctl_audio(&c, &b, 0, 40000);			// the hold is over
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+BT_CALL=OFF\r\n") == 0);
	bt_im_ctl_audio(&c, &b, 0, 41000);			// once
	CHECK(bt_im_ctl_line(&c, &im, &b, out) == 0);
	b.audio = false;
	bt_im_ctl_audio(&c, &b, BT_AUDIO_LINK | BT_AUDIO_SPK, 50000);			// a later squelch opening
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+BT_CALL=ON\r\n") == 0);
	bt_im_ctl_audio(&c, &b, 0, 51000);			// over before the link came up: closed all the same
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+BT_CALL=OFF\r\n") == 0);
	// The module's audio link reports
	bt_im_line(&im, &b, "+IM_SCO_CONN");
	CHECK(b.audio);
	bt_im_line(&im, &b, "+IM_SCO_DISCN");
	CHECK(!b.audio);
}

// The session's commands until it is on: what it sent, in order, into log
static void test_session(void)
{
	bt_t b;
	bt_session_t s;
	bt_init(&b);
	bt_im_init(&im);
	uint32_t now = 1000;
	bt_im_session_init(&s, true, now);
	bt_do_t d = bt_im_session_tick(&s, &im, &b, true, now);
	CHECK(d.supply == 1 && d.cmd == NULL && s.state == BT_S_BOOT);
	now += 500;
	d = bt_im_session_tick(&s, &im, &b, true, now);
	CHECK(d.cmd == NULL && s.state == BT_S_BOOT);
	feed(&b, "+IM_READY\r\n");
	d = bt_im_session_tick(&s, &im, &b, true, now);
	CHECK(s.state == BT_S_SETUP && s.step == 0);
	d = bt_im_session_tick(&s, &im, &b, true, now);
	CHECK(d.cmd != NULL && strcmp(d.cmd, "AT+GMR?\r\n") == 0);
	feed(&b, "+IM_VERSION:V1\r\n");
	now += 10;
	d = bt_im_session_tick(&s, &im, &b, true, now);
	CHECK(s.step == 1);
	d = bt_im_session_tick(&s, &im, &b, true, now);
	CHECK(d.cmd != NULL && strcmp(d.cmd, "AT+BLE_LOCAL?\r\n") == 0);
	feed(&b, "+IM_BLE_LOCAL=12:34:56:78:9a:bc\r\n");
	d = bt_im_session_tick(&s, &im, &b, true, now);
	d = bt_im_session_tick(&s, &im, &b, true, now);
	CHECK(d.cmd != NULL && strcmp(d.cmd, "AT+CONN_STATE?\r\n") == 0);
	// no answer: tried again, then on anyway
	for (int i = 0; i < 10 && s.state != BT_S_ON; i++) {
		now += BT_REPLY_MS * 2u;
		d = bt_im_session_tick(&s, &im, &b, true, now);
	}
	CHECK(s.state == BT_S_ON);
	// the user's off: the supply off, links and PTT gone; on again: supply on and the set-up again
	b.links = 1;
	b.linked[0].kind = HAL_BT_KIND_PTT;
	b.fob_ptt = true;
	d = bt_im_session_tick(&s, &im, &b, false, now);
	CHECK(d.supply == 0 && s.state == BT_S_OFF && b.links == 0 && !b.fob_ptt);
	d = bt_im_session_tick(&s, &im, &b, true, now);
	CHECK(d.supply == 1 && s.state == BT_S_BOOT);
	feed(&b, "+IM_READY\r\n");
	d = bt_im_session_tick(&s, &im, &b, true, now);
	CHECK(s.state == BT_S_SETUP);
	// a restart by itself while on: the set-up again
	s.state = BT_S_ON;
	s.readies = im.readies;
	feed(&b, "+IM_READY\r\n");
	d = bt_im_session_tick(&s, &im, &b, true, now);
	CHECK(s.state == BT_S_SETUP && s.step == 0);

	// a module that never answers: version queries, one restart, then absent with the supply off
	bt_init(&b);
	bt_im_init(&im);
	bt_im_session_init(&s, true, now);
	bt_im_session_tick(&s, &im, &b, true, now);
	int queries = 0, cuts = 0;
	for (int i = 0; i < 200 && s.state != BT_S_ABSENT; i++) {
		now += 100;
		d = bt_im_session_tick(&s, &im, &b, true, now);
		queries += d.cmd != NULL;
		cuts += d.supply == 0;
	}
	CHECK(s.state == BT_S_ABSENT && queries == 2 * BT_IM_PROBES && cuts == 2 && d.supply == 0);
	// off from the start: the supply off, nothing sent
	bt_init(&b);
	bt_im_init(&im);
	bt_im_session_init(&s, false, now);
	d = bt_im_session_tick(&s, &im, &b, false, now);
	CHECK(d.supply == 0 && d.cmd == NULL && s.state == BT_S_OFF);
}

static uint8_t got[64];
static unsigned got_n;
static void got_byte(uint8_t c)
{
	if (got_n < sizeof got) {
		got[got_n] = c;
	}
	got_n++;
}

static void feed_n(bt_t *b, const uint8_t *d, unsigned n)
{
	for (unsigned i = 0; i < n; i++) {
		bt_im_byte(&im, b, d[i]);
	}
}

// A phone's KISS frames between the module's lines: to the data link whole, none to the lines; the phone's link and
// its app's KISS lines; a frame that stalls
static void test_kiss(void)
{
	bt_t b;
	bt_init(&b);
	bt_im_init(&im);
	b.data_byte = got_byte;
	got_n = 0;
	// the phone links: its address is the dialect's, and a lone FEND says hello to the host link
	feed(&b, "+IM_BLE_PHONE_CONN\r\n");
	CHECK(b.data_link && b.data_kind == HAL_BT_KIND_PHONE && memcmp(b.data_addr, bt_im_phone_addr, 6) == 0);
	CHECK(got_n == 1 && got[0] == BT_IM_FEND);
	feed(&b, "+IM_BLE_PHONE_CONN\r\n");	// again: no second hello
	CHECK(got_n == 1);
	got_n = 0;
	// a frame (leading FENDs, an escaped FEND inside), a line, another frame
	static const uint8_t f1[] = { 0xC0, 0xC0, 0x00, 'A', 0xDB, 0xDC, 'B', 0xC0 };
	feed_n(&b, f1, sizeof f1);
	CHECK(got_n == sizeof f1 && memcmp(got, f1, sizeof f1) == 0 && b.in == BT_IN_LINE && im.kiss_frames == 1);
	uint16_t lines = b.lines;
	feed(&b, "+IM_RING_PTT_KEYDOWN\r\n");
	CHECK(b.lines == lines + 1u && got_n == sizeof f1);	// a line after a frame is read as a line
	static const uint8_t f2[] = { 0xC0, 0x00, '\n', '+', 0xC0 };	// a frame's LF and '+' are the frame's
	feed_n(&b, f2, sizeof f2);
	CHECK(got_n == sizeof f1 + sizeof f2 && b.lines == lines + 1u && im.kiss_frames == 2);
	// the module's pass-through: asked once the phone is allowed the Computer link, AT+KISS_DATA=ON over Low Energy
	bt_im_ctl_t c;
	memset(&c, 0, sizeof c);
	char out[BT_CTL_LINE];
	CHECK(im.kiss_want == BT_IM_KISS_LE && !bt_im_kiss_due(&im, &b));	// not allowed yet
	CHECK(bt_im_ctl_line(&c, &im, &b, out) == 0);
	b.data_uses = HAL_BT_USE_HOST;
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+KISS_DATA=ON\r\n") == 0);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) == 0);	// once, echo or not
	feed(&b, "AT+KISS_DATA=ON\r\n");	// its echo
	CHECK(im.kiss_on);
	feed(&b, "AT+KISS_DATA=OFF\r\n");
	CHECK(!im.kiss_on);
	// a frame that stops coming: dropped after its stall, lines read again
	static const uint8_t f3[] = { 0xC0, 0x00, 'x' };
	feed_n(&b, f3, sizeof f3);
	CHECK(b.in == BT_IM_IN_KISS);
	CHECK(!bt_stalled(&b, 1000, BT_IM_KISS_STALL_MS));
	CHECK(bt_stalled(&b, 1000 + BT_IM_KISS_STALL_MS, BT_IM_KISS_STALL_MS));
	bt_error(&b);
	CHECK(b.in == BT_IN_LINE);
	feed(&b, "+IM_SCO_CONN\r\n");
	CHECK(b.audio);
	// the phone goes: the data link ends
	feed(&b, "+IM_BLE_PHONE_DISCN\r\n");
	CHECK(!b.data_link && !im.kiss_on && im.kiss_want == BT_IM_KISS_NONE);
	// a classic serial link: AT+SPP_DATA=ON, asked again on the new link
	feed(&b, "+IM_BT_PHONE_CONN\r\n");
	CHECK(im.kiss_want == BT_IM_KISS_SPP);
	CHECK(bt_im_ctl_line(&c, &im, &b, out) > 0 && strcmp(out, "AT+SPP_DATA=ON\r\n") == 0);
	feed(&b, "AT+SPP_DATA=ON\r\n");
	CHECK(im.kiss_on);
	feed(&b, "+IM_BT_SPP_DISCN\r\n");
	CHECK(!b.data_link && !im.kiss_on);
	// a frame with no phone line first still brings the data link up (a module that linked it by itself)
	got_n = 0;
	feed_n(&b, f1, sizeof f1);
	CHECK(b.data_link && got_n == sizeof f1);
}

int main(void)
{
	test_lines();
	test_requests();
	test_session();
	test_kiss();
	printf("btImTest: %s (%d failures)\n", failures ? "FAILED" : "passed", failures);
	return failures != 0;
}
