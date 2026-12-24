/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - power track, S6: smuclk_test's raw SMC1 file, its sampler-mode layout
 * (research/bc250-power-telemetry-reading/amendment-3.md B3), composed in memory by one function
 * so that tests/perf/smc1_selftest.c checks the very code smuclk_test --sampler writes with.
 * put_u32() / put_u64() and the SMC1_* constants moved here from smuclk_test.c unchanged.
 *
 * Mode 3 (sampler), little-endian:
 *   header, 32 bytes: u32 magic 0x31434D53 ("SMC1"), u32 version 1, u32 mode 3, u32 file (0 freq,
 *     1 query, 2 none: --no-reads), u32 n_reads, u32 csw_bytes, u32 gap_us, u32 the window word
 *     (bits 0-7 window 1's end, bits 8-15 window 2's, bit 16 --no-reads, the other bits 0; ends:
 *     0 not run, 1 past its end time, 2 the read cap, 3 the fence, 4 a read failed);
 *   then csw_bytes bytes: the CSW1 file clksw_test writes for the same repetition, byte for byte
 *     (its pieces copied in order as clksw_test fwrite()s them: the 20-word header, the 4 stamps,
 *     the brackets, the polls, the waves; native byte order, as clksw_test's);
 *   then n_reads records of 32 bytes (mode 2's): u64 ta, u64 tb, u32 file, u32 v, i32 ret, u32 pad 0.
 *
 * Mode 4 (smuclk_test --load, research/bc250-power-telemetry-reading/amendment-7.md G8),
 * little-endian:
 *   header, 32 bytes: mode 3's with mode 4, word 6 = P (MHz) in place of gap_us, word 7 the window
 *     word (bits 0-7 the one window's end, bit 16 --no-reads; the other bits 0);
 *   then csw_bytes bytes of the load part: u32 magic 0x31444C41 ("ALD1"), u32 groups (4096), u32
 *     iters (65536), u32 brackets (16), u64 t_sub, u64 t_f, u64 c0, u64 c1 (48 bytes); then the 16
 *     bracket records of 32 bytes (8 before the dispatch, 8 after, in order: S4's struct bracket
 *     { t_a, r_e, m_e, t_b }, clksw_sampler.h, native byte order as mode 3's CSW1 part); then the
 *     4096 records of S3b, 64 bytes each, as the GPU wrote them (alu.comp -DARIEL_CLOCK: magic,
 *     workgroup, iters, pad, u64 m0, r0, m1, r1, 4 pad dwords);
 *   then n_reads records as mode 3's (32 bytes each).
 */
#ifndef ARIEL_PERF_SMC1_COMPOSE_H
#define ARIEL_PERF_SMC1_COMPOSE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "smuclk_common.h"

#define SMC1_MAGIC    0x31434D53u   /* the bytes 'S','M','C','1' read as a little-endian u32 */
#define SMC1_VERSION  1u
#define SMC1_HDR      32u
#define SMC1_REC      32u
#define SMC1_MODE_SAMPLER  3u
#define SMC1_FILE_NONE     2u       /* --no-reads */
#define SMC1_END_NONE      0u       /* the window ends (amendment 3 B3) */
#define SMC1_END_PAST      1u
#define SMC1_END_CAP       2u
#define SMC1_END_FENCE     3u
#define SMC1_END_FAILED    4u
#define SMC1_WIN_NO_READS  (1u << 16)
/* mode 4, --load (amendment 7 G8) */
#define SMC1_MODE_LOAD     4u
#define SMC1_LOAD_MAGIC    0x31444C41u  /* the bytes 'A','L','D','1' read as a little-endian u32 */
#define SMC1_LOAD_HEAD     48u
#define SMC1_LOAD_GROUPS   4096u        /* pm_sample.c LOAD_GROUPS */
#define SMC1_LOAD_ITERS    65536u       /* pm_sample.c LOAD_ITERS */
#define SMC1_LOAD_BRACKETS 16u          /* 8 before the dispatch, 8 after (S4's BRACKETS_SIDE x 2) */
#define SMC1_BRACKET       32u          /* S4's struct bracket */
#define SMC1_LOAD_REC      64u          /* alu.comp -DARIEL_CLOCK's record (pm_sample.c CLK_REC_BYTES) */
#define SMC1_LOAD_PART     (SMC1_LOAD_HEAD + SMC1_LOAD_BRACKETS * SMC1_BRACKET + SMC1_LOAD_GROUPS * SMC1_LOAD_REC)

static inline void put_u32(unsigned char *p, uint32_t v)
{
	for (unsigned i = 0; i < 4; i++)
		p[i] = (unsigned char)(v >> (8 * i));
}

static inline void put_u64(unsigned char *p, uint64_t v)
{
	for (unsigned i = 0; i < 8; i++)
		p[i] = (unsigned char)(v >> (8 * i));
}

static inline uint32_t smc1_window_word(uint32_t end1, uint32_t end2, bool no_reads)
{
	return (end1 & 0xFFu) | (end2 & 0xFFu) << 8 | (no_reads ? SMC1_WIN_NO_READS : 0);
}

/* One piece of the CSW1 part: n bytes at p, copied as they are. */
struct smc1_piece {
	const void *p;
	size_t n;
};

/*
 * The mode-3 file: the header, the CSW1 part (the pieces in order), n records r[0..n) with the
 * given file id. Returns a malloc'd buffer of *len bytes (the caller frees it), NULL when out of
 * memory or the CSW1 part does not fit a u32.
 */
static inline unsigned char *smc1_compose_sampler(uint32_t file, uint32_t gap_us, uint32_t window,
						  const struct smc1_piece *pc, unsigned npc,
						  const struct rec *r, uint32_t n, size_t *len)
{
	size_t csw = 0;
	for (unsigned i = 0; i < npc; i++)
		csw += pc[i].n;
	if (csw > 0xFFFFFFFFu)
		return NULL;
	size_t total = SMC1_HDR + csw + (size_t)n * SMC1_REC;
	unsigned char *out = calloc(1, total);
	if (!out)
		return NULL;
	put_u32(out + 0, SMC1_MAGIC);
	put_u32(out + 4, SMC1_VERSION);
	put_u32(out + 8, SMC1_MODE_SAMPLER);
	put_u32(out + 12, file);
	put_u32(out + 16, n);
	put_u32(out + 20, (uint32_t)csw);
	put_u32(out + 24, gap_us);
	put_u32(out + 28, window);
	size_t o = SMC1_HDR;
	for (unsigned i = 0; i < npc; i++) {
		if (pc[i].n)
			memcpy(out + o, pc[i].p, pc[i].n);
		o += pc[i].n;
	}
	for (uint32_t i = 0; i < n; i++, o += SMC1_REC) {
		put_u64(out + o + 0, r[i].ta);
		put_u64(out + o + 8, r[i].tb);
		put_u32(out + o + 16, file);
		put_u32(out + o + 20, r[i].v);
		put_u32(out + o + 24, (uint32_t)r[i].ret);
		put_u32(out + o + 28, 0);
	}
	*len = total;
	return out;
}

static inline void smc1_put_reads(unsigned char *o, uint32_t file, const struct rec *r, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++, o += SMC1_REC) {
		put_u64(o + 0, r[i].ta);
		put_u64(o + 8, r[i].tb);
		put_u32(o + 16, file);
		put_u32(o + 20, r[i].v);
		put_u32(o + 24, (uint32_t)r[i].ret);
		put_u32(o + 28, 0);
	}
}

/* Mode 4's load part, as smuclk_test --load holds it. */
struct smc1_load {
	uint64_t t_sub, t_f, c0, c1;
	const void *br;         /* SMC1_LOAD_BRACKETS x 32 bytes: struct bracket { t_a, r_e, m_e, t_b } */
	const void *recs;       /* SMC1_LOAD_GROUPS x 64 bytes, as the GPU wrote them */
};

/*
 * The mode-4 file: the header (P in MHz, the window word), the load part, n records r[0..n) with
 * the given file id. Returns a malloc'd buffer of *len bytes (the caller frees it), NULL when out
 * of memory.
 */
static inline unsigned char *smc1_compose_load(uint32_t file, uint32_t mhz, uint32_t window, const struct smc1_load *ld,
					       const struct rec *r, uint32_t n, size_t *len)
{
	size_t total = SMC1_HDR + SMC1_LOAD_PART + (size_t)n * SMC1_REC;
	unsigned char *out = calloc(1, total);
	if (!out)
		return NULL;
	put_u32(out + 0, SMC1_MAGIC);
	put_u32(out + 4, SMC1_VERSION);
	put_u32(out + 8, SMC1_MODE_LOAD);
	put_u32(out + 12, file);
	put_u32(out + 16, n);
	put_u32(out + 20, SMC1_LOAD_PART);
	put_u32(out + 24, mhz);
	put_u32(out + 28, window);
	unsigned char *o = out + SMC1_HDR;
	put_u32(o + 0, SMC1_LOAD_MAGIC);
	put_u32(o + 4, SMC1_LOAD_GROUPS);
	put_u32(o + 8, SMC1_LOAD_ITERS);
	put_u32(o + 12, SMC1_LOAD_BRACKETS);
	put_u64(o + 16, ld->t_sub);
	put_u64(o + 24, ld->t_f);
	put_u64(o + 32, ld->c0);
	put_u64(o + 40, ld->c1);
	o += SMC1_LOAD_HEAD;
	memcpy(o, ld->br, SMC1_LOAD_BRACKETS * SMC1_BRACKET);
	o += SMC1_LOAD_BRACKETS * SMC1_BRACKET;
	memcpy(o, ld->recs, SMC1_LOAD_GROUPS * SMC1_LOAD_REC);
	o += SMC1_LOAD_GROUPS * SMC1_LOAD_REC;
	smc1_put_reads(o, file, r, n);
	*len = total;
	return out;
}

#endif
