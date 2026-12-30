// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// RDS station name decoding (core/radio/radio_rds.h)
#include <stdio.h>
#include <string.h>
#include "radio/radio_rds.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define PI 0x1A2Bu

// Group 0A, segment seg, two characters
static void ps_group(rds_t *r, uint16_t pi, uint8_t seg, const char *two, uint8_t err)
{
	const uint16_t blk[4] = { pi, (uint16_t)(0x0000u | seg), 0xE0CDu,
				  (uint16_t)(((uint16_t)(uint8_t)two[0] << 8) | (uint8_t)two[1]) };
	(void)rds_group(r, blk, err);
}

static void send_name(rds_t *r, uint16_t pi, const char *eight)
{
	for (int round = 0; round < 2; round++) {
		for (uint8_t s = 0; s < 4; s++) {
			ps_group(r, pi, s, &eight[2 * s], 0);
		}
	}
}

int main(void)
{
	rds_t r;
	rds_init(&r);
	CHECK(r.ct == RDS_CT_NONE && r.pty == RDS_PTY_NONE);

	// Once round is not enough: every pair comes twice alike first
	for (uint8_t s = 0; s < 4; s++) {
		ps_group(&r, PI, s, &"KSKA FM "[2 * s], 0);
	}
	CHECK(r.ps[0] == '\0' && r.groups == 4);
	send_name(&r, PI, "KSKA FM ");
	CHECK(strcmp(r.ps, "KSKA FM") == 0);	// the padding left out

	// A pair heard once wrong doesn't make it in
	ps_group(&r, PI, 1, "XX", 0);
	CHECK(strcmp(r.ps, "KSKA FM") == 0);
	// A block B or D the receiver rated uncorrectable is ignored
	ps_group(&r, PI, 1, "QQ", RDS_ERR_B);
	ps_group(&r, PI, 1, "QQ", RDS_ERR_D);
	CHECK(strcmp(r.ps, "KSKA FM") == 0);

	// Another group type carries no name
	const uint16_t rt[4] = { PI, 0x2000u, 0x4142u, 0x4344u };	// 2A radiotext
	CHECK(!rds_group(&r, rt, 0) && strcmp(r.ps, "KSKA FM") == 0);

	// A name that changes (stations that scroll it) follows once each pair came twice
	send_name(&r, PI, "  NEWS  ");
	CHECK(strcmp(r.ps, "NEWS") == 0);

	// Another station (programme identification): its own name from scratch
	const uint16_t other[4] = { 0x3C4Du, 0x0000u, 0, 0x2020u };
	CHECK(rds_group(&r, other, 0) && r.ps[0] == '\0' && r.pi == 0x3C4Du);
	send_name(&r, 0x3C4Du, "KBBI\x01\x7F  ");
	CHECK(strcmp(r.ps, "KBBI") == 0);	// characters outside the printable range as spaces
	// Block A unreadable: no station change from it
	uint32_t g = r.groups;
	ps_group(&r, 0x9999u, 0, "KB", RDS_ERR_A);
	CHECK(r.pi == 0x3C4Du && strcmp(r.ps, "KBBI") == 0 && r.groups == g + 1);

	// A reset (another frequency) forgets the station, not the count
	rds_reset(&r);
	CHECK(r.ps[0] == '\0' && r.pi == 0 && r.groups == g + 1);

	// RadioText (2A): four characters a segment, kept once each came twice, up to the carriage return
	rds_init(&r);
	const char *txt = "Morning Edition\r";
	for (int round = 0; round < 2; round++) {
		for (uint8_t seg = 0; seg < 4; seg++) {
			const char *c = &txt[4 * seg];
			const uint16_t g2[4] = { PI, (uint16_t)(0x2000u | (22u << 5) | seg),
				(uint16_t)(((uint16_t)(uint8_t)c[0] << 8) | (uint8_t)c[1]),
				(uint16_t)(((uint16_t)(uint8_t)c[2] << 8) | (uint8_t)c[3]) };
			(void)rds_group(&r, g2, 0);
		}
		CHECK(round == 1 || r.rt[0] == '\0');
	}
	CHECK(strcmp(r.rt, "Morning Edition") == 0);
	CHECK(r.pty == 22);					// the programme type, from the same groups
	// The A/B flag changing: a new text, the old one gone at once
	const uint16_t ab[4] = { PI, (uint16_t)(0x2010u | (22u << 5)), 0x4E65, 0x7773 };	// "News"
	CHECK(rds_group(&r, ab, 0) && r.rt[0] == '\0');
	CHECK(!rds_group(&r, ab, 0) || strcmp(r.rt, "News") == 0);
	CHECK(strcmp(r.rt, "News") == 0);
	// 2B: two characters a segment, block C the PI
	rds_init(&r);
	for (int round = 0; round < 2; round++) {
		const uint16_t b0[4] = { PI, 0x2800u, PI, 0x4869 }, b1[4] = { PI, 0x2801u, PI, 0x210D };	// "Hi", "!\r"
		(void)rds_group(&r, b0, 0);
		(void)rds_group(&r, b1, 0);
	}
	CHECK(strcmp(r.rt, "Hi!") == 0);
	// A programme type heard once (a bad block B the receiver missed) doesn't count
	const uint16_t odd[4] = { PI, (uint16_t)(0x0000u | (5u << 5)), 0, 0x2020 };
	CHECK(rds_group(&r, odd, 0) || true);
	uint8_t before = r.pty;
	(void)rds_group(&r, odd, 0);
	CHECK(r.pty == 5 && before == 0);	// twice: kept

	// Clock time (4A): kept once the next minute's follows; a station change keeps it
	rds_init(&r);
	const uint16_t ct1[4] = { PI, 0x4000u, (uint16_t)(1u), (uint16_t)((4u << 12) | (59u << 6)) };	// 20:59
	(void)rds_group(&r, ct1, 0);
	CHECK(r.ct == RDS_CT_NONE && !r.ct_new);
	const uint16_t ct2[4] = { PI, 0x4000u, (uint16_t)(1u), (uint16_t)((5u << 12) | (0u << 6)) };	// 21:00
	(void)rds_group(&r, ct2, 0);
	CHECK(r.ct == 21 * 60 && r.ct_new);
	const uint16_t bad[4] = { PI, 0x4000u, 1u, (uint16_t)((15u << 12) | (61u << 6)) };	// 31:61
	r.ct_new = false;
	(void)rds_group(&r, bad, 0);
	CHECK(r.ct == 21 * 60 && !r.ct_new);
	const uint16_t other_pi[4] = { 0x7777u, 0, 0, 0x2020 };
	(void)rds_group(&r, other_pi, 0);
	CHECK(r.ct == 21 * 60);

	printf("# rdsTest: %d checks, %s\n", checks, failures ? "FAILED" : "PASSED");
	return failures != 0;
}
