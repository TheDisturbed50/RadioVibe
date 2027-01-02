// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioVibe Authors
// The battery log (battlog.h, docs/spec/battery-log.md). Each of the two units starts with a 16-byte header (magic
// "BLG1", a sequence number, the record size and the interval); records follow it in order. The newer unit (the
// higher sequence) is written; when it is full the other is erased and takes the next sequence.
#include <string.h>
#include "config.h"
#if CONFIG_BATT_LOG
#include "board.h"
#include "power/battlog.h"
#include "storage/storage.h"

#define MAGIC		0x31474C42u	// "BLG1"
#define HDR		16u
#define PER_UNIT	((STORAGE_SECTOR - HDR) / BATTLOG_REC_SIZE)

static bool ok;			// the board has the area and the flash works
static uint32_t base;		// the area's address
static uint8_t cur;		// the unit written (0 or 1)
static uint32_t seq[2];		// each unit's sequence, 0 = none (no header)
static uint16_t used[2];	// records in each unit
static uint32_t next_s;		// the next sample's time since power-on
static bool booted;		// this power-on's first sample written
static uint32_t tx_s, rx_s, lit_s;

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static void put32(uint8_t *p, uint32_t v) { put16(p, (uint16_t)v); put16(p + 2, (uint16_t)(v >> 16)); }
static uint32_t get32(const uint8_t *p) { return get16(p) | ((uint32_t)get16(p + 2) << 16); }

void battlog_pack(const battlog_rec_t *r, uint8_t out[BATTLOG_REC_SIZE])
{
	put16(out, r->mv);
	out[2] = r->pct;
	out[3] = r->flags;
	put16(out + 4, r->tx_s);
	put16(out + 6, r->rx_s);
	put16(out + 8, r->lit_s);
	put16(out + 10, r->up_min);
}

void battlog_unpack(const uint8_t in[BATTLOG_REC_SIZE], battlog_rec_t *r)
{
	r->mv = get16(in);
	r->pct = in[2];
	r->flags = in[3];
	r->tx_s = get16(in + 4);
	r->rx_s = get16(in + 6);
	r->lit_s = get16(in + 8);
	r->up_min = get16(in + 10);
}

static uint32_t unit_addr(uint8_t u) { return base + (uint32_t)u * STORAGE_SECTOR; }
static uint32_t rec_addr(uint8_t u, uint16_t i) { return unit_addr(u) + HDR + (uint32_t)i * BATTLOG_REC_SIZE; }

static bool free_rec(const uint8_t *b)
{
	for (unsigned k = 0; k < BATTLOG_REC_SIZE; k++)
		if (b[k] != 0xFFu)
			return false;
	return true;
}

// A unit's header and how many records it holds (they are written in order: the first free one ends them)
static void scan(uint8_t u)
{
	uint8_t h[HDR];
	seq[u] = 0;
	used[u] = 0;
	if (!board.flash->read(unit_addr(u), h, HDR) || get32(h) != MAGIC || get16(h + 8) != BATTLOG_REC_SIZE)
		return;
	seq[u] = get32(h + 4);
	uint8_t b[BATTLOG_REC_SIZE];
	while (used[u] < PER_UNIT && board.flash->read(rec_addr(u, used[u]), b, sizeof b) && !free_rec(b))
		used[u]++;
}

void battlog_init(void)
{
	const hal_flash_map_t *m = storage_map();
	ok = m != NULL && m->battlog_size >= 2u * STORAGE_SECTOR && board.flash != NULL && board.flash->read != NULL &&
	     board.flash->write != NULL && board.flash->erase != NULL && board.flash->erase_size == STORAGE_SECTOR;
	if (!ok)
		return;
	base = m->battlog_addr;
	storage_lock();
	scan(0);
	scan(1);
	storage_unlock();
	cur = seq[1] > seq[0] ? 1u : 0u;
	next_s = BATTLOG_FIRST_S;
	booted = false;
	tx_s = rx_s = lit_s = 0;
}

// A fresh unit u after sequence s: erased, its header written
static bool start_unit(uint8_t u, uint32_t s)
{
	uint8_t h[HDR];
	memset(h, 0xFF, sizeof h);
	put32(h, MAGIC);
	put32(h + 4, s);
	put16(h + 8, BATTLOG_REC_SIZE);
	put16(h + 10, (uint16_t)(BATTLOG_INTERVAL_S / 60u));
	if (!board.flash->erase(unit_addr(u)) || !board.flash->write(unit_addr(u), h, HDR))
		return false;
	seq[u] = s;
	used[u] = 0;
	return true;
}

static void append(const battlog_now_t *n, uint32_t up_s, uint8_t extra)
{
	if (!ok || !storage_ready())
		return;
	battlog_rec_t r;
	r.mv = n->mv;
	r.pct = n->pct;
	r.flags = (uint8_t)(extra | (n->charging ? BATTLOG_F_CHARGING : 0u) | (n->full ? BATTLOG_F_FULL : 0u) |
			    (n->bt ? BATTLOG_F_BT : 0u) | (n->gps ? BATTLOG_F_GPS : 0u) | (n->saver ? BATTLOG_F_SAVER : 0u) |
			    (booted ? 0u : BATTLOG_F_BOOT));
	r.tx_s = (uint16_t)(tx_s > 0xFFFEu ? 0xFFFEu : tx_s);
	r.rx_s = (uint16_t)(rx_s > 0xFFFEu ? 0xFFFEu : rx_s);
	r.lit_s = (uint16_t)(lit_s > 0xFFFEu ? 0xFFFEu : lit_s);
	r.up_min = (uint16_t)(up_s / 60u > 0xFFFEu ? 0xFFFEu : up_s / 60u);
	if (r.mv == 0xFFFFu)
		r.mv = 0xFFFEu;	// never read as free
	uint8_t b[BATTLOG_REC_SIZE];
	battlog_pack(&r, b);
	storage_lock();
	bool done = true;
	if (seq[cur] == 0u) {
		done = start_unit(cur, (seq[cur ^ 1u] != 0u ? seq[cur ^ 1u] : 0u) + 1u);
	} else if (used[cur] >= PER_UNIT) {
		uint8_t o = (uint8_t)(cur ^ 1u);
		done = start_unit(o, seq[cur] + 1u);
		if (done)
			cur = o;
	}
	if (done && board.flash->write(rec_addr(cur, used[cur]), b, sizeof b))
		used[cur]++;
	storage_unlock();
	booted = true;
	tx_s = rx_s = lit_s = 0;
}

void battlog_second(const battlog_now_t *n, uint32_t up_s)
{
	tx_s += n->tx;
	rx_s += n->rx && !n->tx;
	lit_s += n->lit;
	if (up_s < next_s)
		return;
	append(n, up_s, 0);
	next_s = up_s - up_s % BATTLOG_INTERVAL_S + BATTLOG_INTERVAL_S;
	if (next_s - up_s < 60u)	// the first, at BATTLOG_FIRST_S: the next on the interval after it
		next_s += BATTLOG_INTERVAL_S;
}

void battlog_power_off(const battlog_now_t *n, uint32_t up_s)
{
	append(n, up_s, BATTLOG_F_OFF);
}

// The older unit counts only when it is the one before the newer (not a stale one from before a clear)
static uint8_t older(void) { return (uint8_t)(cur ^ 1u); }
static bool older_kept(void) { return seq[older()] != 0u && seq[older()] + 1u == seq[cur]; }

uint16_t battlog_count(void)
{
	if (!ok)
		return 0;
	return (uint16_t)((older_kept() ? used[older()] : 0u) + (seq[cur] != 0u ? used[cur] : 0u));
}

bool battlog_get(uint16_t i, battlog_rec_t *out)
{
	if (i >= battlog_count())
		return false;
	uint8_t u = cur;
	if (older_kept()) {
		if (i < used[older()])
			u = older();
		else
			i = (uint16_t)(i - used[older()]);
	}
	uint8_t b[BATTLOG_REC_SIZE];
	storage_lock();
	bool r = board.flash->read(rec_addr(u, i), b, sizeof b);
	storage_unlock();
	if (r)
		battlog_unpack(b, out);
	return r;
}

bool battlog_clear(void)
{
	if (!ok || !storage_ready())
		return false;
	storage_lock();
	bool r = board.flash->erase(unit_addr(0)) && board.flash->erase(unit_addr(1));
	storage_unlock();
	seq[0] = seq[1] = 0;
	used[0] = used[1] = 0;
	cur = 0;
	return r;
}
#endif
