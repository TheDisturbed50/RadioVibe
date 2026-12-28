// The HA2 P25 capture through RadioFoundry's soft modem, framer and P25 receiver: a 16-bit mono WAV in, the units out
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "air/air_softmodem.h"
#include "air/air_framer.h"
#include "p25/p25.h"
#include "p25/p25_tsbk.h"

static air_framer_t fr;
static uint8_t hard[(P25_UNIT_SYMS_MAX + 3) / 4];
static int8_t soft[P25_UNIT_SYMS_MAX];
static p25_rx_t rx;
static int units, tsbk_ok, tsbk_bad;

static void on_chunk(const air_chunk_t *c, void *ctx) { air_framer_rx(&fr, c); }

static void on_unit(const p25_rx_unit_t *u, void *ctx)
{
	units++;
	printf("unit %2d: t=%7.3f ms NAC 0x%03X DUID %X nid_errs %d syms %u", units, u->t_us / 1000.0, u->nac, u->duid,
	       u->nid_errs, u->nsyms);
	if (u->duid == P25_DUID_TSDU) {
		for (uint8_t k = 0; k < 3; k++) {
			uint8_t blk[P25_TSBK_BYTES];
			int e = p25_block_decode(u->air, k, blk);
			if (e < 0) { printf("  blk%u: undecodable", k); tsbk_bad++; break; }
			bool crc = p25_tsbk_crc(blk) == (uint16_t)(blk[10] << 8 | blk[11]);
			p25_tsbk_t m; memset(&m, 0, sizeof m);
			bool known = crc && p25_tsbk_parse(blk, &m);
			printf("\n    blk%u: op %02X mfid %02X crc %s trellis %d%s  ", k, blk[0] & 0x3F, blk[1], crc ? "ok" : "BAD", e, known ? " parsed" : ""); for (int b = 0; b < 12; b++) printf("%02X", blk[b]);
			if (crc) tsbk_ok++; else tsbk_bad++;
			if (blk[0] & 0x80) break;	// last block
		}
	}
	printf("\n");
}
static void on_lost(void *ctx) { printf("-- lost\n"); }

int main(int argc, char **argv)
{
	FILE *f = fopen(argv[1], "rb");
	uint16_t hp = argc > 2 ? (uint16_t)atoi(argv[2]) : 0;
	static int16_t x[200000];
	fseek(f, 44, SEEK_SET);
	int n = (int)fread(x, 2, 200000, f);
	air_profile_t p = p25_air_mode.profile;
	p25_rx_init(&rx, P25_NAC_ANY, on_unit, on_lost, NULL);
#if CONFIG_P25_TRUNK
	rx.trunk = true;
#endif
	air_framer_init(&fr, &p25_air_mode, &rx, hard, soft, P25_UNIT_SYMS_MAX);
	static air_softmodem_t m;
	if (!air_softmodem_rx_open(&m, &p, 24000, 0, 0, on_chunk, NULL)) { printf("open failed\n"); return 1; }
	if (hp && !air_softmodem_rx_hp(&m, hp)) printf("hp %u refused\n", hp);
	for (int i = 0; i < n; i += 240)
		air_softmodem_rx(&m, x + i, (uint16_t)(n - i < 240 ? n - i : 240), (uint32_t)((uint64_t)i * 1000000 / 24000));
	printf("units %d, TSBKs ok %d bad %d, framer frames %u syncs %u\n", units, tsbk_ok, tsbk_bad, fr.stats.frames, fr.stats.syncs);
	return 0;
}
