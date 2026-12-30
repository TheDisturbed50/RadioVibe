// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The "+IM_" AT dialect (docs/spec/bluetooth.md 2.3): a module that answers AT+ commands with +IM_ lines, as the one in
// an Ailunce handheld (115200 8N1, its supply switched by the board). The parser and the session, pure (no RTOS, no UART):
// bt_cmd_im.c runs them behind the device layer and the host tests run them alone.
//
// What is known of the dialect, from the lines it prints and the commands a radio sends it:
//   +IM_READY                       the module started (after its supply came on)
//   +IM_VERSION:<text>              the answer to AT+GMR?
//   +IM_BLE_LOCAL=<a>:<b>:...       the answer to AT+BLE_LOCAL?: its own Low Energy address
//   +IM_EARDEV:<12 hex>,<name>      a classic device a search (AT+BT_SCAN=ON) found; +IM_BT_SCAN_STOP its end
//   +IM_BLE:<12 hex>,<name>         a Low Energy device a PTT search found (AT+BLE_MASTER=ON, AT+BLE_SCANATCN=ON,
//                                   AT+BLE_SCAN=ON); +IM_SCAN_RING_STOP its end
//   +IM_BT_EAR_CONN, +IM_BT_DISCN   a headset linked (AT+EAR_CONN=<12 hex>) and its link ended (AT+BT_DISCN)
//   +IM_BLE_RING_CONN, +IM_BLE_RING_DISCN   a PTT button linked (AT+RING_CONN=<12 hex>) and its link ended
//                                   (AT+BLE_DISCN)
//   +IM_EAR_PTT_KEYDOWN / _KEYUP    a headset's button; +IM_RING_PTT_KEYDOWN / _KEYUP a PTT button's
//   +IM_BLE_PHONE_CONN / _DISCN, +IM_BT_PHONE_CONN, +IM_BT_SPP_DISCN   a phone's link (Low Energy or serial)
//   +IM_SCO_CONN / +IM_SCO_DISCN    the module's hands-free audio link
//   +OK                             a command taken
//   AT+KISS_DATA=ON / OFF, AT+SPP_DATA=ON / OFF   the module's echo of these commands: its KISS pass-through to a
//                                   phone over Low Energy (KISS_DATA) or a classic serial link (SPP_DATA) is on / off
// A phone's data comes through the module as it is: a KISS frame (FEND 0xC0 ... FEND) between the module's lines. The
// stock firmware feeds every byte to its line parser and to its KISS decoder alike, and sends its KISS frames to the
// module raw, once it has put the module in its pass-through (AT+KISS_DATA=ON from its KISS BLE mode, AT+SPP_DATA=ON
// from its KISS TNC mode; both OFF at its start). A phone's frames reach the radio either way; the radio's reach the
// phone only in that mode. Here a FEND where a line would start opens a frame: its bytes go to the data link (the host link's KISS
// TNC) up to its closing FEND, none to the lines.
// The lines name no address when a link comes up: the address is the one the last connect asked for, else none
// (a device the module linked again by itself), and a later AT+CONN_STATE? or search fills in what it can.
#ifndef BT_IM_H
#define BT_IM_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "bluetooth/bt_cmdset.h"

#define BT_IM_BOOT_MS		3000u	// from supply on to +IM_READY
#define BT_IM_PROBES		3u	// version queries when no +IM_READY came
#define BT_IM_CUT_MS		400u	// supply off for a restart
#define BT_IM_NAME_DEFAULT	"Ailunce"	// how the module's own name starts

// bt_t reply values of this dialect (bt_t.reply)
enum { BT_IM_R_READY = BT_R_CMDSET, BT_IM_R_LOCAL, BT_IM_R_STATE };

#define BT_IM_IN_KISS		1u	// bt_t.in: a KISS frame from a phone
#define BT_IM_FEND		0xC0u
#define BT_IM_KISS_STALL_MS	1000u
enum { BT_IM_KISS_NONE, BT_IM_KISS_LE, BT_IM_KISS_SPP };	// which pass-through a phone's link takes	// a frame with no byte for this long is dropped (a phone's packets come apart)
// The phone's data link: the dialect names no address for it, so it goes by this one (locally administered), the
// device the user allows the Computer link (one phone at a time on the module)
static const uint8_t bt_im_phone_addr[6] = { 0x02, 0x00, 0x00, 'I', 'M', 'P' };

typedef struct {
	uint8_t want[6];	// the address the last connect asked for (the next link's), all zero none
	uint8_t want_kind;	// its kind
	uint8_t readies;	// +IM_READY lines (wraps)
	bool want_set;
	bool kiss_body;		// the frame under way has a byte that isn't a FEND
	bool kiss_on;		// the module echoed AT+KISS_DATA=ON or AT+SPP_DATA=ON: its pass-through is on
	uint8_t kiss_want;	// the pass-through a linked phone wants: BT_IM_KISS_*
	bool kiss_asked;	// asked for it on this link (once: a module that never echoes isn't asked over and over)
	uint16_t kiss_frames;	// frames from a phone (wraps)
} bt_im_t;

static inline void bt_im_init(bt_im_t *m)
{
	memset(m, 0, sizeof(*m));
}

// A link the module reported: the address the last connect asked for when there was one, else the all-zero address.
// The list keeps one entry per address
static inline void bt_im_link(bt_im_t *m, bt_t *b, uint8_t kind)
{
	uint8_t a[6] = { 0 };
	const char *name = "";
	if (m->want_set && m->want_kind == kind) {
		memcpy(a, m->want, 6);
		m->want_set = false;
		int f = bt_peer_find(b->scan, b->scan_n, a);
		if (f >= 0) {
			name = b->scan[f].name;
		}
	}
	for (uint8_t i = 0; i < b->links; i++) {
		if (b->linked[i].kind == kind) {
			return;		// one of each kind: the module links one headset and one PTT button
		}
	}
	if (b->links >= BT_LINKED_MAX) {
		return;
	}
	bt_peer_t *p = &b->linked[b->links++];
	memset(p, 0, sizeof(*p));
	memcpy(p->addr, a, 6);
	p->kind = kind;
	bt_name(p->name, name);
	if (bt_kind_hf(kind)) {
		b->hf_ptt = false;	// a press before counts for nobody now
	}
	b->link_gen++;
}

// The links of one kind ended (the dialect names no address), and the PTT that came from them
static inline void bt_im_unlink(bt_t *b, uint8_t kind)
{
	uint8_t k = 0;
	for (uint8_t i = 0; i < b->links; i++) {
		if (b->linked[i].kind != kind) {
			b->linked[k++] = b->linked[i];
		}
	}
	if (k != b->links) {
		b->links = k;
		b->link_gen++;
	}
	if (kind == HAL_BT_KIND_PTT) {
		b->fob_ptt = false;
	} else {
		b->hf_ptt = false;
	}
}

// A found device: <12 hex>,<name>. le: from the PTT search
static inline void bt_im_found(bt_t *b, const char *s, bool le)
{
	uint8_t a[6];
	if (!bt_addr(s, a) || bt_addr_zero(a)) {
		return;
	}
	const char *name = s[12] == ',' ? s + 13 : "";
	uint8_t kind = le ? HAL_BT_KIND_PTT : HAL_BT_KIND_HEADSET;
	if (le && strstr(name, "PTT") == NULL) {
		kind = HAL_BT_KIND_OTHER;	// another Low Energy device: shown, linked only as a PTT button would be
	}
	bt_scan_add(b, a, kind, 0, name);
}

// A PTT press or release from a device of this kind
static inline void bt_im_ptt(bt_t *b, uint8_t kind, bool down)
{
	if (kind == HAL_BT_KIND_PTT) {
		if (b->fob_toggle) {
			if (down) {
				b->fob_ptt = !b->fob_ptt;
			}
		} else {
			b->fob_ptt = down;
		}
	} else {
		b->hf_ptt = down;
	}
	b->key_events++;
}

// A phone's data link is up. hello: a lone FEND to the host link, so the radio's received packets go to the phone
// before it has sent a frame (an empty KISS frame, nothing to a TNC; dropped while the cable's port is held)
static inline void bt_im_phone(bt_t *b, bool hello)
{
	b->data_kind = HAL_BT_KIND_PHONE;
	memcpy(b->data_addr, bt_im_phone_addr, 6);
	bool was = b->data_link;
	b->data_link = true;
	if (hello && !was && b->data_byte != NULL) {
		b->data_byte(BT_IM_FEND);
	}
}

static inline void bt_im_phone_gone(bt_im_t *m, bt_t *b)
{
	b->data_link = false;
	b->mic_ptt = false;
	m->kiss_on = false;
	m->kiss_want = BT_IM_KISS_NONE;
	m->kiss_asked = false;
}

// The phone's link kind (a frame from a phone with no link line before it: Low Energy, as phones link to this module)
static inline void bt_im_phone_kind(bt_im_t *m, uint8_t kind)
{
	if (m->kiss_want != kind) {
		m->kiss_want = kind;
		m->kiss_asked = false;
	}
}

// Whether the module's pass-through is due: a phone linked, allowed the Computer link, and the mode not yet asked
static inline bool bt_im_kiss_due(const bt_im_t *m, const bt_t *b)
{
	return m->kiss_want != BT_IM_KISS_NONE && !m->kiss_on && !m->kiss_asked && b->data_link &&
	       (bt_data_uses(b) & HAL_BT_USE_HOST) != 0u;
}

// One whole line from the module
static inline void bt_im_line(bt_im_t *m, bt_t *b, const char *s)
{
	b->lines++;
	if (s[0] == '\0') {
		return;
	}
	if (strcmp(s, "+OK") == 0 || strcmp(s, "OK") == 0) {
		bt_reply(b, BT_R_OK);
	} else if (bt_starts(s, "+ERR") || bt_starts(s, "ERROR")) {
		bt_reply(b, BT_R_ERR);
	} else if (strcmp(s, "+IM_READY") == 0) {
		b->present = true;
		m->readies++;
		bt_reply(b, BT_IM_R_READY);
	} else if (bt_named(s, "+IM_VERSION")) {
		b->present = true;
		bt_field(b->module_ver, sizeof b->module_ver, s + 12);
		bt_reply(b, BT_R_VER);
	} else if (bt_named(s, "+IM_BLE_LOCAL")) {
		b->present = true;
		bt_reply(b, BT_IM_R_LOCAL);
	} else if (bt_starts(s, "+IM_CONN_STATE")) {
		bt_reply(b, BT_IM_R_STATE);
	} else if (bt_named(s, "+IM_EARDEV")) {
		bt_im_found(b, s + 11, false);
	} else if (bt_named(s, "+IM_BLE") && !bt_starts(s, "+IM_BLE_")) {
		bt_im_found(b, s + 8, true);
	} else if (strcmp(s, "+IM_BT_SCAN_STOP") == 0 || strcmp(s, "+IM_SCAN_RING_STOP") == 0) {
		b->scanning = false;
	} else if (bt_starts(s, "+IM_BT_EAR_CONN")) {
		bt_im_link(m, b, HAL_BT_KIND_HEADSET);
	} else if (strcmp(s, "+IM_BT_DISCN") == 0) {
		bt_im_unlink(b, HAL_BT_KIND_HEADSET);
	} else if (bt_starts(s, "+IM_BLE_RING_CONN")) {
		bt_im_link(m, b, HAL_BT_KIND_PTT);
	} else if (bt_starts(s, "+IM_BLE_RING_DISCN")) {
		bt_im_unlink(b, HAL_BT_KIND_PTT);
	} else if (strcmp(s, "+IM_EAR_PTT_KEYDOWN") == 0 || strcmp(s, "+IM_EAR_PTT_KEYUP") == 0) {
		bt_im_ptt(b, HAL_BT_KIND_HEADSET, strstr(s, "KEYDOWN") != NULL);
	} else if (strcmp(s, "+IM_RING_PTT_KEYDOWN") == 0 || strcmp(s, "+IM_RING_PTT_KEYUP") == 0) {
		bt_im_ptt(b, HAL_BT_KIND_PTT, strstr(s, "KEYDOWN") != NULL);
	} else if (bt_starts(s, "+IM_BLE_PHONE_CONN") || bt_starts(s, "+IM_BT_PHONE_CONN")) {
		bt_im_phone_kind(m, s[4] == 'B' && s[5] == 'L' ? BT_IM_KISS_LE : BT_IM_KISS_SPP);
		bt_im_phone(b, true);
	} else if (bt_starts(s, "+IM_BLE_PHONE_DISCN") || bt_starts(s, "+IM_BT_SPP_DISCN")) {
		bt_im_phone_gone(m, b);
	} else if (strcmp(s, "AT+KISS_DATA=ON") == 0 || strcmp(s, "AT+SPP_DATA=ON") == 0) {
		m->kiss_on = true;
		bt_im_phone(b, true);
	} else if (strcmp(s, "AT+KISS_DATA=OFF") == 0 || strcmp(s, "AT+SPP_DATA=OFF") == 0) {
		m->kiss_on = false;
	} else if (strcmp(s, "+IM_SCO_CONN") == 0) {
		b->audio = true;
	} else if (strcmp(s, "+IM_SCO_DISCN") == 0) {
		b->audio = false;
	}
}

// A byte from the module: lines end in LF (a CR before it dropped); a FEND where a line would start opens a phone's
// KISS frame, which its next FEND after a byte of the frame closes (FENDs before that are the frame's start)
static inline void bt_im_byte(bt_im_t *m, bt_t *b, uint8_t c)
{
	if (b->in == BT_IM_IN_KISS) {
		bt_data_byte(b, c);
		if (c != BT_IM_FEND) {
			m->kiss_body = true;
		} else if (m->kiss_body) {
			m->kiss_frames++;
			b->n = 0;
			b->in = BT_IN_LINE;
		}
		return;
	}
	if (c == BT_IM_FEND && b->n == 0) {
		if (m->kiss_want == BT_IM_KISS_NONE) {
			bt_im_phone_kind(m, BT_IM_KISS_LE);
		}
		bt_im_phone(b, false);	// the link is up before the frame's first byte goes to the host link
		b->in = BT_IM_IN_KISS;
		m->kiss_body = false;
		bt_data_byte(b, c);
		return;
	}
	if (c == '\n') {
		if (bt_line_end(b)) {
			bt_im_line(m, b, b->line);
		}
		return;
	}
	bt_line_add(b, c);
}

// --- The session: supply on, the module's +IM_READY (or an answer to the version query), the set-up, on; the user's
// off turns the supply off (the module draws current with nothing linked) ---

#define BT_IM_SETUP_STEPS	3u
typedef struct {
	const char *cmd;
	uint8_t reply;
	uint8_t tries;
} bt_im_step_t;
// The version, the module's own address (a check that it answers), the links it kept
static const bt_im_step_t bt_im_setup[BT_IM_SETUP_STEPS] = {
	{ "AT+GMR?\r\n", BT_R_VER, 4 },
	{ "AT+BLE_LOCAL?\r\n", BT_IM_R_LOCAL, 3 },
	{ "AT+CONN_STATE?\r\n", BT_IM_R_STATE, 2 },
};

static inline void bt_im_session_init(bt_session_t *s, bool on, uint32_t now)
{
	memset(s, 0, sizeof(*s));
	s->want_on = on;
	bt_session_go(s, BT_S_PROBE, 0, now);
}

// What to do now (the device layer sends cmd and switches the supply)
static inline bt_do_t bt_im_session_tick(bt_session_t *s, bt_im_t *m, bt_t *b, bool on, uint32_t now)
{
	bt_do_t d = { NULL, -1 };
	s->want_on = on;
	switch (s->state) {
	case BT_S_PROBE:	// at start: the supply on when wanted, else off
	case BT_S_OFF:
		if (on) {
			s->readies = m->readies;
			bt_session_go(s, BT_S_BOOT, 0, now);
			d.supply = 1;
		} else if (s->state == BT_S_PROBE) {
			bt_session_go(s, BT_S_OFF, 0, now);
			d.supply = 0;
		}
		break;
	case BT_S_CUT:		// a restart: off a while, then on again
		if (now - s->t >= BT_IM_CUT_MS) {
			s->readies = m->readies;
			bt_session_go(s, BT_S_BOOT, 0, now);
			d.supply = on ? 1 : 0;
			if (!on) {
				s->state = BT_S_OFF;
			}
		}
		break;
	case BT_S_BOOT:		// +IM_READY, else a version query a few times, else a restart once, else absent
		if (m->readies != s->readies) {
			bt_session_go(s, BT_S_SETUP, 0, now);
		} else if (b->present && b->reply == BT_R_VER) {
			bt_session_go(s, BT_S_SETUP, 1, now);	// it answered: the version is known
		} else if (now - s->t >= BT_IM_BOOT_MS + (uint32_t)s->tries * BT_REPLY_MS * 2u) {
			if (s->tries < BT_IM_PROBES) {
				s->tries++;
				s->mark = b->replies;
				d.cmd = "AT+GMR?\r\n";
			} else if (!s->restarted) {
				s->restarted = true;
				bt_session_go(s, BT_S_CUT, 0, now);
				d.supply = 0;
			} else {
				bt_session_go(s, BT_S_ABSENT, 0, now);
				d.supply = 0;
			}
		}
		break;
	case BT_S_SETUP: {
		if (s->step >= BT_IM_SETUP_STEPS) {
			bt_session_go(s, on ? BT_S_ON : BT_S_OFF, 0, now);
			break;
		}
		const bt_im_step_t *st = &bt_im_setup[s->step];
		if (s->sent && b->replies != s->mark && b->reply == st->reply) {
			bt_session_go(s, BT_S_SETUP, (uint8_t)(s->step + 1u), now);
		} else if (!s->sent || now - s->t >= BT_REPLY_MS * 2u) {
			if (s->tries >= st->tries) {
				bt_session_go(s, BT_S_SETUP, (uint8_t)(s->step + 1u), now);	// no answer: on anyway
			} else {
				s->tries++;
				s->sent = true;
				s->t = now;
				s->mark = b->replies;
				d.cmd = st->cmd;
			}
		}
		break;
	}
	case BT_S_ON:
		if (!on) {
			bt_release(b);
			b->links = 0;
			b->scanning = false;
			b->data_link = false;
			bt_im_phone_gone(m, b);
			b->link_gen++;
			bt_session_go(s, BT_S_OFF, 0, now);
			d.supply = 0;
		} else if (m->readies != s->readies) {
			s->readies = m->readies;	// it restarted by itself: its links are gone, set up again
			bt_release(b);
			b->links = 0;
			bt_im_phone_gone(m, b);
			b->link_gen++;
			bt_session_go(s, BT_S_SETUP, 0, now);
		}
		break;
	default:
		break;
	}
	return d;
}

// --- Requests while on (one line at a time, each when the one before was answered or timed out) ---

enum {
	BT_IM_DO_SCAN,		// AT+BT_SCAN=ON: classic devices
	BT_IM_DO_LE_MASTER,	// the PTT search: master role, link by itself, scan
	BT_IM_DO_LE_AUTO,
	BT_IM_DO_LE_SCAN,
	BT_IM_DO_EAR_CONN,	// AT+EAR_CONN=<want>
	BT_IM_DO_RING_CONN,	// AT+RING_CONN=<want>
	BT_IM_DO_BT_DISCN,
	BT_IM_DO_BLE_DISCN,
	BT_IM_DO_NAME,		// AT+WRITE_NAME=<name>
	BT_IM_DO_MICGAIN,
	BT_IM_DO_SPKGAIN,
	BT_IM_DO_STATE,		// AT+CONN_STATE?
	BT_IM_DO_KISS,		// AT+KISS_DATA=ON or AT+SPP_DATA=ON: the pass-through the linked phone's link takes
	BT_IM_DO_CALL,		// AT+BT_CALL=ON / OFF: a headset's audio open or closed, as the radio wants it (call_want)
	BT_IM_DO_COUNT
};

typedef struct {
	uint16_t want;		// BT_IM_DO_* bits
	uint8_t mic, spk;	// levels in the module's range
	char name[HAL_BT_NAME_MAX + 1];
	bool call_want;		// a headset's audio should be open (BT_ASK_AUDIO: BT_AUDIO_LINK)
	bool call_play;		// the radio's audio plays to or from the headset (BT_AUDIO_SPK or MIC)
	uint8_t call_sent;	// 0 OFF, 1 ON as last asked
	uint32_t call_ms;	// when the last was asked
} bt_im_ctl_t;

// As the stock firmware does it: AT+BT_CALL=ON once as the radio's audio starts (the squelch opens, a transmission)
// with the module's link down (+IM_SCO_CONN / DISCN), so a link the module or the headset ended by itself comes back
// at the next audio; AT+BT_CALL=OFF once as the hold ends with the link up or asked for. Never a second ON while the module may
// still be opening the link (bringup 87 on the air: lines repeated every 3 s lost the link), so not within
// BT_IM_CALL_GAP_MS of the last
#define BT_IM_CALL_GAP_MS	2000u
static inline void bt_im_ctl_audio(bt_im_ctl_t *c, const bt_t *b, uint8_t want, uint32_t now)
{
	bool link = (want & BT_AUDIO_LINK) != 0u;
	bool play = (want & (BT_AUDIO_SPK | BT_AUDIO_MIC)) != 0u;
	bool start = play && !c->call_play;
	bool end = !link && c->call_want;
	c->call_play = play;
	c->call_want = link;
	if (start && !b->audio && (c->call_sent == 0u || now - c->call_ms >= BT_IM_CALL_GAP_MS)) {
		c->call_sent = 1u;
		c->call_ms = now;
		bt_ctl_ask(&c->want, BT_IM_DO_CALL);
	} else if (end && (b->audio || c->call_sent != 0u)) {	// also a link asked for that hasn't come up yet
		c->call_sent = 0u;
		c->call_ms = now;
		bt_ctl_ask(&c->want, BT_IM_DO_CALL);
	}
}

static inline uint8_t bt_im_ctl_line(bt_im_ctl_t *c, bt_im_t *m, bt_t *b, char *out)
{
	if (bt_im_kiss_due(m, b)) {
		bt_ctl_ask(&c->want, BT_IM_DO_KISS);
	}
	unsigned what = bt_ctl_take(&c->want, BT_IM_DO_COUNT);
	uint8_t k = 0;
	char hex[13];
	switch (what) {
	case BT_IM_DO_SCAN:
		b->scan_n = 0;
		b->scanning = true;
		k = bt_ctl_put(out, k, "AT+BT_SCAN=ON");
		break;
	case BT_IM_DO_LE_MASTER:
		b->scan_n = 0;
		b->scanning = true;
		k = bt_ctl_put(out, k, "AT+BLE_MASTER=ON");
		break;
	case BT_IM_DO_LE_AUTO: k = bt_ctl_put(out, k, "AT+BLE_SCANATCN=ON"); break;
	case BT_IM_DO_LE_SCAN: k = bt_ctl_put(out, k, "AT+BLE_SCAN=ON"); break;
	case BT_IM_DO_EAR_CONN:
	case BT_IM_DO_RING_CONN:
		bt_addr_text(m->want, hex);
		k = bt_ctl_put(out, k, what == BT_IM_DO_EAR_CONN ? "AT+EAR_CONN=" : "AT+RING_CONN=");
		k = bt_ctl_put(out, k, hex);
		break;
	case BT_IM_DO_BT_DISCN: k = bt_ctl_put(out, k, "AT+BT_DISCN"); break;
	case BT_IM_DO_BLE_DISCN: k = bt_ctl_put(out, k, "AT+BLE_DISCN"); break;
	case BT_IM_DO_NAME:
		k = bt_ctl_put(out, k, "AT+WRITE_NAME=");
		k = bt_ctl_put(out, k, c->name);
		bt_field(b->name, sizeof b->name, c->name);	// no read-back query is known: as written
		break;
	case BT_IM_DO_MICGAIN:
		k = bt_ctl_put(out, k, "AT+MICGAIN=");
		k = bt_ctl_num(out, k, c->mic);
		break;
	case BT_IM_DO_SPKGAIN:
		k = bt_ctl_put(out, k, "AT+SPKGAIN=");
		k = bt_ctl_num(out, k, c->spk);
		break;
	case BT_IM_DO_STATE: k = bt_ctl_put(out, k, "AT+CONN_STATE?"); break;
	case BT_IM_DO_CALL:
		if (c->call_sent != 0u && b->audio) {
			return 0;	// the link is up by now
		}
		k = bt_ctl_put(out, k, c->call_sent != 0u ? "AT+BT_CALL=ON" : "AT+BT_CALL=OFF");
		break;
	case BT_IM_DO_KISS:
		if (m->kiss_want == BT_IM_KISS_NONE || m->kiss_on) {
			return 0;	// the phone went, or the mode came, since it was asked
		}
		m->kiss_asked = true;
		k = bt_ctl_put(out, k, m->kiss_want == BT_IM_KISS_LE ? "AT+KISS_DATA=ON" : "AT+SPP_DATA=ON");
		break;
	default: return 0;
	}
	out[k++] = '\r';
	out[k++] = '\n';
	out[k] = '\0';
	return k;
}

#endif
