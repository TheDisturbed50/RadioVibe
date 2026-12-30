// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The "+IM_" command set behind the device layer (bt_cmdset.h): its parser, session and requests (bt_im.h). A phone's
// data link carries KISS frames raw both ways (the host link's KISS TNC). One module per radio: the state is this
// file's
#include "config.h"
#if CONFIG_BT
#include "bt_cmd_im.h"
#include "bt_im.h"

static bt_im_t im;
static bt_im_ctl_t ctl;

static int8_t im_init(bt_session_t *s, bt_t *b, bool fitted, bool on, uint8_t steps, uint32_t now)
{
	(void)b;
	(void)steps;
	bt_im_init(&im);
	memset(&ctl, 0, sizeof ctl);
	bt_im_session_init(s, on, now);
	if (!fitted) {
		s->state = BT_S_ABSENT;
	}
	return 0;	// the board holds the supply off until the session turns it on
}

static void im_byte(bt_t *b, uint8_t c)
{
	bt_im_byte(&im, b, c);
}

// A phone's frame waits longer than a line for its next byte: its packets come apart
static uint32_t im_now;	// the poll's time, for the audio line's retries (im_ask has none)

static void im_stall(bt_t *b, uint32_t now)
{
	im_now = now;
	if (bt_stalled(b, now, b->in == BT_IM_IN_KISS ? BT_IM_KISS_STALL_MS : BT_STALL_MS)) {
		bt_error(b);
	}
}

static bt_do_t im_tick(bt_session_t *s, bt_t *b, bool on, bool stored, uint32_t now)
{
	(void)stored;
	return bt_im_session_tick(s, &im, b, on, now);
}

static uint8_t im_request(bt_t *b, char *out)
{
	return bt_im_ctl_line(&ctl, &im, b, out);
}

static bool im_ask(bt_t *b, uint8_t what, const hal_bt_peer_t *p, uint8_t v)
{
	switch (what) {
	case BT_ASK_SEARCH: bt_ctl_ask(&ctl.want, BT_IM_DO_SCAN); break;
	case BT_ASK_PTT_SEARCH:
		bt_ctl_ask(&ctl.want, BT_IM_DO_LE_MASTER);
		bt_ctl_ask(&ctl.want, BT_IM_DO_LE_AUTO);
		bt_ctl_ask(&ctl.want, BT_IM_DO_LE_SCAN);
		break;
	case BT_ASK_CONNECT:
		memcpy(im.want, p->addr, 6);
		im.want_kind = p->kind == HAL_BT_KIND_PTT || p->kind == HAL_BT_KIND_OTHER ? HAL_BT_KIND_PTT : HAL_BT_KIND_HEADSET;
		im.want_set = true;
		bt_ctl_ask(&ctl.want, im.want_kind == HAL_BT_KIND_PTT ? BT_IM_DO_RING_CONN : BT_IM_DO_EAR_CONN);
		break;
	case BT_ASK_DISCONNECT:
		if (p == NULL || p->kind == HAL_BT_KIND_PTT) {
			bt_ctl_ask(&ctl.want, BT_IM_DO_BLE_DISCN);
		}
		if (p == NULL || p->kind != HAL_BT_KIND_PTT) {
			bt_ctl_ask(&ctl.want, BT_IM_DO_BT_DISCN);
		}
		break;
	case BT_ASK_NAME:
		bt_field(ctl.name, sizeof ctl.name, b->name);
		bt_ctl_ask(&ctl.want, BT_IM_DO_NAME);
		break;
	case BT_ASK_MIC_LEVEL:
		ctl.mic = v;
		bt_ctl_ask(&ctl.want, BT_IM_DO_MICGAIN);
		break;
	case BT_ASK_SPK_LEVEL:
		ctl.spk = v;
		bt_ctl_ask(&ctl.want, BT_IM_DO_SPKGAIN);
		break;
	case BT_ASK_AUDIO: bt_im_ctl_audio(&ctl, b, v, im_now); break;
	case BT_ASK_SET_UP:
		ctl.call_sent = 0u;	// a module set up (again) has no headset audio open
		ctl.call_play = false;
		bt_ctl_ask(&ctl.want, BT_IM_DO_STATE);
		break;
	default: return false;
	}
	return true;
}

// To a phone while its link is up, raw (the module passes bytes on as they are)
static uint8_t im_data_ready(const bt_t *b)
{
	return b->data_link ? BT_DATA_OK : BT_DATA_NONE;
}

const bt_cmdset_t bt_cmdset_im = {
	.lacks = HAL_BT_CAP_PIN | HAL_BT_CAP_LEVELS,	// no PIN; the levels' range (AT+MICGAIN, AT+SPKGAIN) isn't known
	.audio_by_module = true,
	.audio_hold_ms = 30000u,	// the headset's link clicks as it opens: held through a conversation's pauses
	.name_default = BT_IM_NAME_DEFAULT,
	.line_end = "\r\n",
	.init = im_init,
	.byte = im_byte,
	.stall = im_stall,
	.tick = im_tick,
	.request = im_request,
	.ask = im_ask,
	.data_ready = im_data_ready,
};
#endif
