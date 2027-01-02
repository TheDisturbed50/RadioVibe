// SPDX-License-Identifier: MIT
// Copyright (c) 2027 The RadioVibe Authors
// DL_CMD_RXAUDIO (docs/spec/debuglink.md 3.33): the receive audio stream (radio/rxaudio.h) started, stopped and read
#include "config.h"
#include "debuglink/debuglink.h"
#include "debuglink/debuglink_proto.h"
#include "board.h"
#include "hal_time.h"
#include "radio/rxaudio.h"

#if CONFIG_RX_AUDIO
#define STATE_BYTES	11u	// status, version, flags, rate u32, lost u32

static void wr32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

size_t debuglink_cmd_rxaudio(const uint8_t *req, uint16_t len, uint8_t *out, size_t cap)
{
	uint32_t now = hal_millis();
	const hal_afsk_t *h = board.afsk;
	if (len < 1u || cap < STATE_BYTES + 1u) {
		out[0] = DL_ST_BAD_ARG;
		return 1;
	}
	if (h == NULL || h->rx_start == NULL || h->rx_read == NULL) {
		out[0] = DL_ST_UNAVAILABLE;	// no receive audio path on this radio
		return 1;
	}
	switch (req[0]) {
	case DL_RXAUDIO_OP_START:
		rxaudio_start(now);
		break;
	case DL_RXAUDIO_OP_STOP:
		rxaudio_stop();
		break;
	case DL_RXAUDIO_OP_READ:
		break;
	default:
		out[0] = DL_ST_BAD_ARG;
		return 1;
	}
	size_t n = STATE_BYTES;
	if (req[0] == DL_RXAUDIO_OP_READ) {
		uint16_t got = rxaudio_read(out + STATE_BYTES + 1u, (uint16_t)(cap - STATE_BYTES - 1u), now);
		out[STATE_BYTES] = (uint8_t)(got / RXAUDIO_BLOCK_BYTES);
		n += 1u + got;
	}
	out[0] = DL_ST_OK;
	out[1] = 1u;
	out[2] = (uint8_t)((rxaudio_on() ? DL_RXAUDIO_F_ON : 0u) | (rxaudio_feeding() ? DL_RXAUDIO_F_FEEDING : 0u));
	wr32(out + 3, h->rx_rate_hz);
	wr32(out + 7, rxaudio_lost());
	return n;
}
#endif
