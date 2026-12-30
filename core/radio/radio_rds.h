// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// RDS / RBDS (IEC 62106, NRSC-4-B): the station name (programme service name, PS) from the groups a broadcast receiver
// decodes (hal_bcast_t rds). Group type 0 (0A and 0B alike) carries the name two characters at a time, segment 0..3
// in block B bits 1:0, the characters in block D. A pair counts once it has come twice alike for its segment, and the
// name once every segment has: a block D the receiver can't rate (most rate A and B only) then can't garble it. A
// new programme identification (block A) is a new station: everything heard before goes. Pure, for the radio core and
// its tests.
#ifndef RADIO_RDS_H
#define RADIO_RDS_H
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define RDS_PS_LEN	8u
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
	uint32_t groups;		// groups fed (diagnostics: 0 = the receiver decodes nothing)
} rds_t;

static inline void rds_reset(rds_t *r)
{
	uint32_t groups = r->groups;
	memset(r, 0, sizeof *r);
	r->groups = groups;
}

// RDS's character set agrees with ASCII for the printable range; anything else shows as a space
static inline char rds_char(uint8_t c)
{
	return c >= 0x20u && c < 0x7Fu ? (char)c : ' ';
}

// One group from the receiver. True when the station name changed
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
	if ((errors & (RDS_ERR_B | RDS_ERR_D)) != 0u || (blk[1] >> 12) != 0u) {
		return false;
	}
	uint8_t seg = (uint8_t)(blk[1] & 3u), bit = (uint8_t)(1u << seg);
	char a = rds_char((uint8_t)(blk[3] >> 8)), b = rds_char((uint8_t)blk[3]);
	bool again = (r->heard_seg & bit) != 0u && r->heard[2 * seg] == a && r->heard[2 * seg + 1u] == b;
	r->heard[2 * seg] = a;
	r->heard[2 * seg + 1u] = b;
	r->heard_seg |= bit;
	if (!again) {
		return false;
	}
	r->kept[2 * seg] = a;
	r->kept[2 * seg + 1u] = b;
	r->kept_seg |= bit;
	if (r->kept_seg != 0x0Fu) {
		return false;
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
		return false;
	}
	memcpy(r->ps, ps, sizeof ps);
	return true;
}

#endif
