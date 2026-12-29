// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The "+IM_" command set behind the device layer (bt_cmdset.h): its parser, session and requests (bt_im.h). No serial
// data link yet: what a phone's link carries in this dialect isn't known, so the module lacks HAL_BT_CAP_DATA. One module
// per radio: the state is this file's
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
	case BT_ASK_AUDIO: break;	// the module opens its hands-free audio itself
	case BT_ASK_SET_UP: bt_ctl_ask(&ctl.want, BT_IM_DO_STATE); break;
	default: return false;
	}
	return true;
}

// Nothing goes to a peer: no data link in this dialect yet
static uint8_t im_data_ready(const bt_t *b)
{
	(void)b;
	return BT_DATA_NONE;
}

const bt_cmdset_t bt_cmdset_im = {
	.lacks = HAL_BT_CAP_PIN | HAL_BT_CAP_DATA,
	.audio_by_module = true,
	.name_default = BT_IM_NAME_DEFAULT,
	.line_end = "\r\n",
	.init = im_init,
	.byte = im_byte,
	.tick = im_tick,
	.request = im_request,
	.ask = im_ask,
	.data_ready = im_data_ready,
};
#endif
