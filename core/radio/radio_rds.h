// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// RDS / RBDS (IEC 62106, NRSC-4-B) from the groups a broadcast receiver decodes (hal_bcast_t rds):
//   - the station name (programme service name, PS): group type 0 (0A, 0B), two characters a group, segment 0..3 in
//     block B bits 1:0, the characters in block D;
//   - RadioText (RT): group type 2, segment 0..15 in block B bits 3:0, four characters (2A: blocks C, D) or two (2B:
//     block D), up to a carriage return; the A/B flag (block B bit 4) changing means a new text;
//   - the programme type (PTY): block B bits 9:5 of every group, 0 none;
//   - clock time (CT): group 4A, the UTC hour and minute in blocks C and D, sent at the start of a minute.
// Most receivers rate blocks A and B only, so a piece counts once it has come twice alike (a name's pair, a text's
// segment, the type), and a time once the next minute's follows it: a bad block C or D then can't garble anything. A
// new programme identification (block A) is a new station: everything heard before goes. Pure, for the radio core and
// its tests.
#ifndef RADIO_RDS_H
#define RADIO_RDS_H
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define RDS_PS_LEN	8u
#define RDS_RT_LEN	64u
#define RDS_PTY_NONE	0u
#define RDS_CT_NONE	(-1)
#define RDS_ERR_A	0x01u	// hal_bcast_t rds errors: block A uncorrectable
#define RDS_ERR_B	0x02u
#define RDS_ERR_C	0x04u
#define RDS_ERR_D	0x08u

typedef struct {
	uint16_t pi;			// programme identification of the station heard (0 = none yet)
	char ps[RDS_PS_LEN + 1];	// the station name, spaces at the ends left out; "" until complete
	char heard[RDS_PS_LEN];		// the last pair per segment
	char kept[RDS_PS_LEN];		// pairs that came twice alike
	uint8_t heard_seg, kept_seg;	// segments in heard / kept (bit per segment)
	char rt[RDS_RT_LEN + 1];	// RadioText, spaces at the end left out: the segments kept from the first on
	char rt_heard[RDS_RT_LEN];
	char rt_kept[RDS_RT_LEN];
	uint16_t rt_heard_seg, rt_kept_seg;
	int8_t rt_ab;			// the text's A/B flag, -1 none yet
	uint8_t rt_per;			// characters a segment: 4 (2A) or 2 (2B)
	uint8_t rt_end;			// segments up to the carriage return (16 = none seen)
	uint8_t pty, pty_heard;		// the programme type kept / last heard
	int16_t ct;			// UTC minute of the day from CT, RDS_CT_NONE until two agreed
	int16_t ct_heard;
	bool ct_new;			// ct was just set (the caller notes when)
	uint32_t groups;		// groups fed (diagnostics: 0 = the receiver decodes nothing)
} rds_t;

// RDS's character set agrees with ASCII for the printable range; anything else shows as a space
static inline char rds_char(uint8_t c)
{
	return c >= 0x20u && c < 0x7Fu ? (char)c : ' ';
}

// A new station: everything but the group count (and the time, which is the same for every station)
static inline void rds_reset(rds_t *r)
{
	uint32_t groups = r->groups;
	int16_t ct = r->ct;
	memset(r, 0, sizeof *r);
	r->groups = groups;
	r->rt_ab = -1;
	r->rt_per = 4;
	r->rt_end = 16;
	r->ct = ct;
	r->ct_heard = RDS_CT_NONE;
}

static inline void rds_init(rds_t *r)
{
	memset(r, 0, sizeof *r);
	r->ct = RDS_CT_NONE;
	rds_reset(r);
}

// The text from the segments kept from the first on, up to the carriage return; spaces at the end left out
static inline void rds_rt_build(rds_t *r)
{
	unsigned n = 0;
	for (unsigned seg = 0; seg < r->rt_end && (r->rt_kept_seg & (1u << seg)) != 0u; seg++) {
		n = (seg + 1u) * r->rt_per;
	}
	for (unsigned i = 0; i < n; i++) {
		if (r->rt_kept[i] == '\r') {
			n = i;
			break;
		}
	}
	while (n > 0u && r->rt_kept[n - 1u] == ' ') {
		n--;
	}
	memcpy(r->rt, r->rt_kept, n);
	r->rt[n] = '\0';
}

// Group type 2: a RadioText segment, kept once it has come twice alike. True when the text changed
static inline bool rds_rt_group(rds_t *r, const uint16_t blk[4], uint8_t errors)
{
	bool b_ver = (blk[1] & 0x0800u) != 0u;
	int8_t ab = (int8_t)((blk[1] >> 4) & 1u);
	if ((errors & RDS_ERR_D) != 0u || (!b_ver && (errors & RDS_ERR_C) != 0u)) {
		return false;
	}
	bool changed = false;
	uint8_t per = b_ver ? 2u : 4u;
	if (ab != r->rt_ab || per != r->rt_per) {
		r->rt_per = per;
		changed = r->rt[0] != '\0';
		r->rt_ab = ab;
		r->rt_heard_seg = r->rt_kept_seg = 0;
		r->rt_end = 16;
		r->rt[0] = '\0';
	}
	uint8_t seg = (uint8_t)(blk[1] & 0x0Fu);
	unsigned at = seg * per;	// 2A: 64 characters, four a segment; 2B: 32, two
	char c[4];
	unsigned n = 0;
	if (!b_ver) {
		c[n++] = (char)(blk[2] >> 8);
		c[n++] = (char)blk[2];
	}
	c[n++] = (char)(blk[3] >> 8);
	c[n++] = (char)blk[3];
	for (unsigned i = 0; i < per; i++) {
		c[i] = c[i] == '\r' ? '\r' : rds_char((uint8_t)c[i]);
	}
	uint16_t bit = (uint16_t)(1u << seg);
	bool again = (r->rt_heard_seg & bit) != 0u && memcmp(&r->rt_heard[at], c, per) == 0;
	memcpy(&r->rt_heard[at], c, per);
	r->rt_heard_seg |= bit;
	if (!again) {
		return changed;
	}
	memcpy(&r->rt_kept[at], c, per);
	r->rt_kept_seg |= bit;
	for (unsigned i = 0; i < per; i++) {
		if (c[i] == '\r' && seg + 1u < r->rt_end) {
			r->rt_end = (uint8_t)(seg + 1u);
		}
	}
	char old[RDS_RT_LEN + 1];
	memcpy(old, r->rt, sizeof old);
	rds_rt_build(r);
	return changed || strcmp(old, r->rt) != 0;
}

// Group 4A: the UTC time; kept once the next minute's follows. True when ct was set
static inline bool rds_ct_group(rds_t *r, const uint16_t blk[4], uint8_t errors)
{
	if ((errors & (RDS_ERR_C | RDS_ERR_D)) != 0u || (blk[1] & 0x0800u) != 0u) {
		return false;
	}
	unsigned hour = ((blk[2] & 1u) << 4) | (blk[3] >> 12), minute = (blk[3] >> 6) & 0x3Fu;
	if (hour > 23u || minute > 59u) {
		return false;
	}
	int16_t t = (int16_t)(hour * 60u + minute);
	bool ok = r->ct_heard != RDS_CT_NONE && t == (int16_t)((r->ct_heard + 1) % 1440);
	r->ct_heard = t;
	if (!ok) {
		return false;
	}
	r->ct = t;
	r->ct_new = true;
	return true;
}

// One group from the receiver. True when the name, the text or the type changed (ct_new says the time came)
static inline bool rds_group(rds_t *r, const uint16_t blk[4], uint8_t errors)
{
	r->groups++;
	if ((errors & RDS_ERR_A) == 0u && blk[0] != 0u && blk[0] != r->pi) {
		bool had = r->ps[0] != '\0';
		if (r->pi != 0u) {
			rds_reset(r);
		}
		r->pi = blk[0];
		if (had) {
			return true;	// the old station's name went
		}
	}
	if ((errors & RDS_ERR_B) != 0u) {
		return false;
	}
	bool changed = false;
	uint8_t pty = (uint8_t)((blk[1] >> 5) & 0x1Fu);
	if (pty == r->pty_heard && pty != r->pty) {
		r->pty = pty;
		changed = true;
	}
	r->pty_heard = pty;
	uint8_t type = (uint8_t)(blk[1] >> 12);
	if (type == 2u) {
		return rds_rt_group(r, blk, errors) || changed;
	}
	if (type == 4u) {
		(void)rds_ct_group(r, blk, errors);
		return changed;
	}
	if ((errors & RDS_ERR_D) != 0u || type != 0u) {
		return changed;
	}
	uint8_t seg = (uint8_t)(blk[1] & 3u), bit = (uint8_t)(1u << seg);
	char a = rds_char((uint8_t)(blk[3] >> 8)), b = rds_char((uint8_t)blk[3]);
	bool again = (r->heard_seg & bit) != 0u && r->heard[2 * seg] == a && r->heard[2 * seg + 1u] == b;
	r->heard[2 * seg] = a;
	r->heard[2 * seg + 1u] = b;
	r->heard_seg |= bit;
	if (!again) {
		return changed;
	}
	r->kept[2 * seg] = a;
	r->kept[2 * seg + 1u] = b;
	r->kept_seg |= bit;
	if (r->kept_seg != 0x0Fu) {
		return changed;
	}
	unsigned lo = 0, hi = RDS_PS_LEN;
	while (lo < hi && r->kept[lo] == ' ') {
		lo++;
	}
	while (hi > lo && r->kept[hi - 1u] == ' ') {
		hi--;
	}
	char ps[RDS_PS_LEN + 1];
	memcpy(ps, &r->kept[lo], hi - lo);
	ps[hi - lo] = '\0';
	if (strcmp(ps, r->ps) == 0) {
		return changed;
	}
	memcpy(r->ps, ps, sizeof ps);
	return true;
}

#endif
