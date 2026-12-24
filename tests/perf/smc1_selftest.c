// SPDX-License-Identifier: MIT
/*
 * Project Ariel - power track, S6: the round trip of smuclk_test --sampler's raw file (SMC1 mode
 * 3, research/bc250-power-telemetry-reading/amendment-3.md B3) and --load's (SMC1 mode 4,
 * amendment-7.md G8). CPU only, no device.
 *
 *   smc1_selftest DIR
 *
 * Writes four synthetic repetitions through smc1_compose_sampler() (smc1_compose.h, the function
 * smuclk_test writes with), each with a synthetic CSW1 part in the layout clksw_test writes (the
 * pieces S4's code builds: the 20-word header, the 4 stamps, 16 brackets, the polls, the waves;
 * clksw_sampler.h's constants and structs), to DIR/<name>.bin, and every field it wrote to
 * DIR/expect.json, for smc1_roundtrip.py to read back with smuclk_judge.read_smc1():
 *   steady    --no-write at 1000 (ctl-1000), --file freq, 5 reads, window 1 ended by the fence (3)
 *   switch    1000 -> 2000 (sw-1000-2000), --file query, --gap-us 25, 3 reads before t0 and 4
 *             after t1, both windows ended by their time (1, 1)
 *   noreads   2000 -> 1000 (sw-2000-1000), --no-reads: file 2, no record, window word bit 16
 *   stopped   1250 -> 1000 (sw-1250-1000), --file freq, window 2's third read ret -5: window 1
 *             ended by its time (1), window 2 by the failed read (4), the bad record last
 * and three of smuclk_test --load's (SMC1 mode 4, amendment 7 G8) through smc1_compose_load(),
 * each with a synthetic load part (16 brackets, 4096 records in alu.comp -DARIEL_CLOCK's layout):
 *   load-freq     P 1000, --file freq, 5 reads, the window ended by the fence (3)
 *   load-noreads  P 2000, --no-reads: file 2, no record, window word bit 16
 *   load-stopped  P 2000, --file query, the third read ret -5: the window ended by it (4)
 * The data are synthetic (no measured value): counts and stamps chosen to exercise every field.
 * Exit 0 written, 1 failed.
 */
#define _GNU_SOURCE
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "clksw_sampler.h"
#include "smc1_compose.h"

#define N_SYN      8u
#define WAVES_SYN  2u
#define POLLS_SYN  3u
#define OD_SYN     993u     /* a reading in the synthetic CSW1 header (S3's value at 1000 mV) */

struct syn {
	const char *name, *file;    /* file: freq, query or none */
	uint32_t file_id, gap_us, end1, end2;
	unsigned a, b;
	bool no_write;
	uint32_t n1, n2;            /* reads in window 1 / 2 */
	int bad_ret;                /* the last record's ret when non-zero */
};

static int write_one(const char *dir, const struct syn *y, FILE *ex, bool last)
{
	uint32_t hdr[FILE_HDR_DW] = {
		FILE_MAGIC, FILE_VERSION, y->a, y->b, y->no_write ? FLAG_NO_WRITE : 0, N_SYN, 400, WAVES_SYN,
		STALL_NONE, 0, 100, 500, 2 * BRACKETS_SIDE, POLLS_SYN, OD_SYN, y->no_write ? 0 : OD_SYN, SW_MARK, 0, 0, 0,
	};
	const uint64_t t_sub = 1000000, t0 = y->no_write ? 0 : t_sub + 10000000, t1 = y->no_write ? 0 : t0 + 2000;
	const uint64_t t_fence = t_sub + 30000000;
	uint64_t ts[4] = { t_sub, t0, t1, t_fence };
	struct bracket br[2 * BRACKETS_SIDE];
	for (unsigned i = 0; i < 2 * BRACKETS_SIDE; i++) {
		uint64_t base = i < BRACKETS_SIDE ? 100000 + 1000 * i : t_fence + 1000 * i;
		br[i] = (struct bracket){ base, base * 10 + 5, base * 20 + 7, base + 300 };
	}
	struct poll polls[POLLS_SYN];
	for (unsigned i = 0; i < POLLS_SYN; i++)
		polls[i] = (struct poll){ t_sub + 100 + 1000 * i, (int64_t)i - 1, t_sub + 150 + 1000 * i };
	uint32_t waves[WAVES_SYN * (SW_HDR_DW + 4 * N_SYN)];
	memset(waves, 0, sizeof waves);
	for (unsigned w = 0; w < WAVES_SYN; w++) {
		uint32_t *h = waves + w * (SW_HDR_DW + 4 * N_SYN);
		h[0] = SW_MAGIC;
		h[1] = 0x100u + w;  /* HW_ID1: any value */
		h[2] = w;
		h[3] = N_SYN;
		h[4] = 400;
		h[5] = STALL_NONE;
		h[6] = 0;
		for (unsigned i = 0; i < N_SYN; i++) {
			uint64_t m = 5000000 + 8000 * i + w, r = 2000000 + 400 * i + w;
			memcpy(h + SW_HDR_DW + 4 * i, &m, 8);
			memcpy(h + SW_HDR_DW + 4 * i + 2, &r, 8);
		}
	}
	struct rec r[16];
	uint32_t n = y->n1 + y->n2;
	for (uint32_t i = 0; i < n; i++) {
		uint64_t ta = i < y->n1 ? t_sub + 500 + 3000 * i : t1 + 500 + 3000 * (i - y->n1);
		r[i] = (struct rec){ ta, ta + 2400 + i, 0x7d0u + i, 0 };
	}
	if (y->bad_ret && n)
		r[n - 1] = (struct rec){ r[n - 1].ta, r[n - 1].tb, 0, y->bad_ret };
	const struct smc1_piece pc[5] = {
		{ hdr, sizeof hdr }, { ts, sizeof ts }, { br, sizeof br }, { polls, sizeof polls }, { waves, sizeof waves },
	};
	bool no_reads = y->file_id == SMC1_FILE_NONE;
	size_t len = 0;
	unsigned char *b = smc1_compose_sampler(y->file_id, y->gap_us, smc1_window_word(y->end1, y->end2, no_reads),
						pc, 5, r, n, &len);
	char path[4096];
	snprintf(path, sizeof path, "%s/%s.bin", dir, y->name);
	FILE *f = b ? fopen(path, "wb") : NULL;
	bool bad = !f || fwrite(b, 1, len, f) != len;
	if (f && fclose(f))
		bad = true;
	free(b);
	if (bad) {
		perror(path);
		return 1;
	}
	size_t csw = sizeof hdr + sizeof ts + sizeof br + sizeof polls + sizeof waves;
	fprintf(ex, "  {\"name\": \"%s\", \"file\": \"%s\", \"file_id\": %u, \"n\": %u, \"csw_bytes\": %zu, \"gap_us\": %u, "
		"\"end1\": %u, \"end2\": %u, \"no_reads\": %s, \"len\": %zu, \"A\": %u, \"B\": %u, \"t_sub\": %" PRIu64
		", \"t0\": %" PRIu64 ", \"t1\": %" PRIu64 ", \"t_fence\": %" PRIu64 ", \"npolls\": %u, \"waves\": %u, \"N\": %u, "
		"\"n1\": %u, \"n2\": %u, \"recs\": [", y->name, y->file, y->file_id, n, csw, y->gap_us, y->end1, y->end2,
		no_reads ? "true" : "false", len, y->a, y->b, t_sub, t0, t1, t_fence, POLLS_SYN, WAVES_SYN, N_SYN, y->n1, y->n2);
	for (uint32_t i = 0; i < n; i++)
		fprintf(ex, "%s[%" PRIu64 ", %" PRIu64 ", %u, %u, %d, 0]", i ? ", " : "", r[i].ta, r[i].tb, y->file_id,
			r[i].v, r[i].ret);
	fprintf(ex, "]}%s\n", last ? "" : ",");
	printf("[out] %s: %zu bytes (CSW1 part %zu, %u records)\n", path, len, csw, n);
	return 0;
}

/* Mode 4 (--load, amendment 7 G8): a synthetic load part and its reads. */
struct syn_load {
	const char *name, *file;    /* file: freq, query or none */
	uint32_t file_id, mhz, end, n;
	int bad_ret;                /* the last record's ret when non-zero */
};

static int write_load(const char *dir, const struct syn_load *y, FILE *ex, bool last)
{
	static uint32_t lrec[SMC1_LOAD_GROUPS * 16];
	memset(lrec, 0, sizeof lrec);
	for (uint32_t wg = 0; wg < SMC1_LOAD_GROUPS; wg++) {
		uint32_t *p = lrec + 16 * wg;
		uint64_t m0 = 7000000 + 3ull * wg, r0 = 3000000 + wg, m1 = m0 + 900000 + wg, r1 = r0 + 45000;
		p[0] = 0xC1C70A1Cu;         /* alu.comp -DARIEL_CLOCK's magic */
		p[1] = wg;
		p[2] = SMC1_LOAD_ITERS;
		memcpy(p + 4, &m0, 8);
		memcpy(p + 6, &r0, 8);
		memcpy(p + 8, &m1, 8);
		memcpy(p + 10, &r1, 8);
	}
	const uint64_t t_sub = 2000000 + y->mhz, t_f = t_sub + 31000000, c0 = 123456789, c1 = c0 + 30000000 + y->n;
	struct bracket br[2 * BRACKETS_SIDE];
	for (unsigned i = 0; i < 2 * BRACKETS_SIDE; i++) {
		uint64_t base = i < BRACKETS_SIDE ? 100000 + 1000 * i : t_f + 1000 * i;
		br[i] = (struct bracket){ base, base * 10 + 5, base * 20 + 7, base + 300 + i };
	}
	struct rec r[16];
	for (uint32_t i = 0; i < y->n; i++) {
		uint64_t ta = t_sub + 500 + 3000 * i;
		r[i] = (struct rec){ ta, ta + 2400 + i, 0x7d0u + i, 0 };
	}
	if (y->bad_ret && y->n)
		r[y->n - 1] = (struct rec){ r[y->n - 1].ta, r[y->n - 1].tb, 0, y->bad_ret };
	const struct smc1_load ld = { t_sub, t_f, c0, c1, br, lrec };
	bool no_reads = y->file_id == SMC1_FILE_NONE;
	size_t len = 0;
	unsigned char *b = smc1_compose_load(y->file_id, y->mhz, smc1_window_word(y->end, SMC1_END_NONE, no_reads), &ld,
					     r, y->n, &len);
	char path[4096];
	snprintf(path, sizeof path, "%s/%s.bin", dir, y->name);
	FILE *f = b ? fopen(path, "wb") : NULL;
	bool bad = !f || fwrite(b, 1, len, f) != len;
	if (f && fclose(f))
		bad = true;
	free(b);
	if (bad) {
		perror(path);
		return 1;
	}
	fprintf(ex, "  {\"mode\": 4, \"name\": \"%s\", \"file\": \"%s\", \"file_id\": %u, \"n\": %u, \"csw_bytes\": %u, "
		"\"P\": %u, \"end\": %u, \"no_reads\": %s, \"len\": %zu, \"groups\": %u, \"iters\": %u, \"t_sub\": %" PRIu64
		", \"t_f\": %" PRIu64 ", \"c0\": %" PRIu64 ", \"c1\": %" PRIu64 ", \"brackets\": [", y->name, y->file,
		y->file_id, y->n, SMC1_LOAD_PART, y->mhz, y->end, no_reads ? "true" : "false", len, SMC1_LOAD_GROUPS,
		SMC1_LOAD_ITERS, t_sub, t_f, c0, c1);
	for (unsigned i = 0; i < 2 * BRACKETS_SIDE; i++)
		fprintf(ex, "%s[%" PRIu64 ", %" PRIu64 ", %" PRIu64 ", %" PRIu64 "]", i ? ", " : "", br[i].t_a, br[i].r_e,
			br[i].m_e, br[i].t_b);
	fprintf(ex, "], \"load_recs\": [");
	for (uint32_t wg = 0; wg < SMC1_LOAD_GROUPS; wg++) {
		const uint32_t *p = lrec + 16 * wg;
		fprintf(ex, "%s[%u, %u, %u, %u, %" PRIu64 ", %" PRIu64 ", %" PRIu64 ", %" PRIu64 ", %u, %u, %u, %u]",
			wg ? ", " : "", p[0], p[1], p[2], p[3], u64_at(p, 4), u64_at(p, 6), u64_at(p, 8), u64_at(p, 10),
			p[12], p[13], p[14], p[15]);
	}
	fprintf(ex, "], \"recs\": [");
	for (uint32_t i = 0; i < y->n; i++)
		fprintf(ex, "%s[%" PRIu64 ", %" PRIu64 ", %u, %u, %d, 0]", i ? ", " : "", r[i].ta, r[i].tb, y->file_id,
			r[i].v, r[i].ret);
	fprintf(ex, "]}%s\n", last ? "" : ",");
	printf("[out] %s: %zu bytes (load part %u, %u records)\n", path, len, SMC1_LOAD_PART, y->n);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s DIR\n", argv[0]);
		return 1;
	}
	static const struct syn ys[] = {
		{ "steady", "freq", 0, 0, SMC1_END_FENCE, SMC1_END_NONE, 1000, 1000, true, 5, 0, 0 },
		{ "switch", "query", 1, 25, SMC1_END_PAST, SMC1_END_PAST, 1000, 2000, false, 3, 4, 0 },
		{ "noreads", "none", SMC1_FILE_NONE, 0, SMC1_END_NONE, SMC1_END_NONE, 2000, 1000, false, 0, 0, 0 },
		{ "stopped", "freq", 0, 0, SMC1_END_PAST, SMC1_END_FAILED, 1250, 1000, false, 2, 3, -5 },
	};
	char path[4096];
	snprintf(path, sizeof path, "%s/expect.json", argv[1]);
	FILE *ex = fopen(path, "w");
	if (!ex) {
		perror(path);
		return 1;
	}
	static const struct syn_load yl[] = {
		{ "load-freq", "freq", 0, 1000, SMC1_END_FENCE, 5, 0 },
		{ "load-noreads", "none", SMC1_FILE_NONE, 2000, SMC1_END_NONE, 0, 0 },
		{ "load-stopped", "query", 1, 2000, SMC1_END_FAILED, 3, -5 },
	};
	fprintf(ex, "[\n");
	const unsigned ny = sizeof ys / sizeof ys[0], nl = sizeof yl / sizeof yl[0];
	for (unsigned i = 0; i < ny; i++)
		if (write_one(argv[1], &ys[i], ex, false)) {
			fclose(ex);
			return 1;
		}
	for (unsigned i = 0; i < nl; i++)
		if (write_load(argv[1], &yl[i], ex, i + 1 == nl)) {
			fclose(ex);
			return 1;
		}
	fprintf(ex, "]\n");
	if (fclose(ex)) {
		perror(path);
		return 1;
	}
	return 0;
}
