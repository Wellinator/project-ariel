/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - power track: S4's sampler, shared by clksw_test.c (S4) and smuclk_test.c --sampler
 * (S6, research/bc250-power-telemetry-reading/amendment-3.md B1: "S4's steps 1-8 ... with the same
 * constants"). Moved out of tests/perf/clksw_test.c with every body unchanged; only "static" became
 * "static inline" (a header: no unused-function warning in a program that uses a part of it).
 *
 *   SW_MARK .. MAX_EST_CYCLES  the sampler's constants (the marker, clksw.s's header, the CSW1
 *                              file's magic and flags, the brackets, the guard, the fence and poll
 *                              times, the argument ranges, the dispatch bound);
 *   struct sw_args             clksw.s's 24-byte argument block;
 *   struct bracket, struct poll  the CSW1 file's records;
 *   interface_ok()             the blob is clksw.s (checked before the device is opened);
 *   sample_missing(), check_wave()  one wave's region checked;
 *   struct ctx, bracket()      one epoch bracket (a one-wave dispatch between two TSC reads).
 *
 * clksw_test.c's top comment states the design (research/bc250-power-clock-switch/design.md).
 */
#ifndef ARIEL_PERF_CLKSW_SAMPLER_H
#define ARIEL_PERF_CLKSW_SAMPLER_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"

#include "clksw_common.h"

#define SW_MARK         0x6A6A6A6Au     /* the marker: CP DMA before a bracket, the CPU before the sampler */
#define SW_MAGIC        0xC1C75A00u     /* clksw.s: header dword 0 */
#define SW_HDR_DW       16u
#define SW_HDR_BYTES    64u
#define SW_SAMPLE_BYTES 16u
#define STALL_NONE      0xFFFFFFFFu
#define FILE_MAGIC      0x31575343u     /* "CSW1" */
#define FILE_VERSION    1u
#define FILE_HDR_DW     20u
#define FLAG_NO_WRITE   1u
#define FLAG_STALL      2u
#define BRACKETS_SIDE   8u
#define GUARD_BYTES     4096u
#define TIMEOUT_NS      5000000000ull   /* the fence; the kernel's job timeout is 10 s */
#define POLL_NS         1000000ull
#define MAX_POLLS       16384u
#define MAX_GROUPS      8u
#define MAX_SAMPLES     (1u << 20)
#define MAX_LOOPS       100000u
#define MAX_STALL_LOOPS 1000000u
#define MAX_REPS        100u
#define CYC_PER_ITER    21ull           /* S3: cycles per loop iteration (an estimate for the bound) */
#define MAX_EST_CYCLES  3000000000ull   /* 3 s at 1000 MHz: well under the 5 s fence and 10 s job timeouts */

struct sw_args {
	uint64_t out;
	uint32_t n, loops, stall_at, stall_loops;
} __attribute__((packed));
_Static_assert(sizeof(struct sw_args) == 24, "clksw argument block");

struct bracket { uint64_t t_a, r_e, m_e, t_b; };
struct poll { uint64_t t_p0; int64_t k; uint64_t t_p1; };
_Static_assert(sizeof(struct bracket) == 32 && sizeof(struct poll) == 24, "file records");

/* The blob must be clksw.s. Checked on the parsed blob, before the device is opened. */
static inline bool interface_ok(const struct ariel_shader_blob *pb, char *why, size_t n)
{
	const struct ariel_cs_desc *d = &pb->desc;
	bool sgpr_args = false;
	if (d->abi.num_user == 5) {
		struct sw_args a = { .out = 0x0000123456789ac0ull, .n = 77, .loops = 5, .stall_at = 9, .stall_loops = 3 };
		uint32_t u[ARIEL_CS_MAX_USER_SGPRS], want[6];
		memcpy(want, &a, sizeof want);
		sgpr_args = ariel_cs_abi_user(&d->abi, &a, sizeof a, 0, u) == 6 && !memcmp(u, want, sizeof want);
	}
	const char *bad = pb->version != ARIEL_ASB_VERSION_2 ? "not a v2 blob" :
			  d->wave32 ? "wave32" :
			  d->abi.arg_bytes != sizeof(struct sw_args) ? "argument block is not 24 bytes" :
			  !sgpr_args ? "arguments not addr64 s[0:1], u32 s2, s3, s4, s5" :
			  d->block[0] != 64 || d->block[1] != 1 || d->block[2] != 1 ? "workgroup is not 64x1x1" :
			  !d->tgid_x || d->tgid_y || d->tgid_z ? "workgroup ids other than TGID_X only" :
			  d->tidig_comp_cnt ? "local ids beyond x" :
			  d->has_mode && (d->mode & RSRC1_WGP_MODE) ? "WGP mode (clksw.s runs in CU mode)" :
			  strncmp(pb->name, "clksw", 5) ? "not named clksw* (another kernel with the same interface?)" : NULL;
	if (bad)
		snprintf(why, n, "%s", bad);
	return !bad;
}

static inline bool sample_missing(const uint32_t *s)
{
	return s[0] == SW_MARK && s[1] == SW_MARK && s[2] == SW_MARK && s[3] == SW_MARK;
}

/* One wave's region: NULL if sound, else the reason. *written counts the parts not missing. */
static inline const char *check_wave(const uint32_t *w, unsigned wg, uint32_t n, uint32_t loops, uint32_t s, uint32_t e,
				     uint64_t *written, uint32_t *at)
{
	const char *why = NULL;
	*at = 0;
	if (w[0] == SW_MAGIC)
		(*written)++;
	if (w[0] != SW_MAGIC)
		why = "header not written (magic)";
	else if (w[2] != wg)
		why = "wrong workgroup";
	else if (w[3] != n || w[4] != loops || w[5] != s || w[6] != e)
		why = "N / L / S / E not echoed";
	for (unsigned i = 7; !why && i < SW_HDR_DW; i++)
		if (w[i])
			why = "header pad not zero";
	const uint32_t *smp = w + SW_HDR_DW;
	for (uint32_t i = 0; i < n; i++) {
		const uint32_t *x = smp + 4 * (size_t)i;
		if (sample_missing(x)) {
			if (!why) {
				why = "sample missing";
				*at = i;
			}
			continue;
		}
		(*written)++;
		if (!why && i && (u64_at(x, 0) <= u64_at(x - 4, 0) || u64_at(x, 2) <= u64_at(x - 4, 2))) {
			why = "m or r not increasing";
			*at = i;
		}
	}
	return why;
}

struct ctx {
	struct ariel_device *d;
	struct ariel_ring *ring;
	struct ariel_cs *cs;
	struct ariel_alloc br;          /* one bracket wave's region + guard */
	bool no_dispatch;
};

/* One epoch bracket. 0 ok, 2 fence timeout, 5 guard, -1 error; *ok false if the record is wrong
 * (missing included); *seen true if any of it was written. */
static inline int bracket(struct ctx *c, struct bracket *b, bool *ok, bool *seen)
{
	const uint64_t bytes = SW_HDR_BYTES + SW_SAMPLE_BYTES;
	struct ariel_frame fr;
	if (ariel_ring_begin(c->ring, &fr, TIMEOUT_NS))
		return 2;
	if (!ariel_cmd_fill(&fr.cb, c->br.va, bytes + GUARD_BYTES, SW_MARK, true))
		return -1;
	if (!c->no_dispatch) {
		struct sw_args a = { .out = c->br.va, .n = 1, .loops = 0, .stall_at = STALL_NONE, .stall_loops = 0 };
		if (!ariel_frame_dispatch(&fr, c->cs, &a, sizeof a, 1, 1, 1))
			return -1;
	}
	ariel_cmd_cs_partial_flush(&fr.cb);
	if (tsc(c->d, &b->t_a))
		return -1;
	if (ariel_ring_submit(c->ring, &fr))
		return -1;
	if (ariel_ring_wait_frame(c->ring, &fr, TIMEOUT_NS))
		return 2;
	if (tsc(c->d, &b->t_b))
		return -1;
	uint32_t w[(SW_HDR_BYTES + SW_SAMPLE_BYTES) / 4];
	memcpy(w, c->br.cpu, sizeof w);
	const volatile uint32_t *g = (const volatile uint32_t *)((const uint8_t *)c->br.cpu + bytes);
	for (unsigned i = 0; i < GUARD_BYTES / 4; i++)
		if (g[i] != SW_MARK) {
			fprintf(stderr, "[ERROR] bracket: guard dword %u changed: out-of-bounds write\n", i);
			return 5;
		}
	uint64_t written = 0;
	uint32_t at;
	const char *why = check_wave(w, 0, 1, 0, STALL_NONE, 0, &written, &at);
	b->m_e = u64_at(w + SW_HDR_DW, 0);
	b->r_e = u64_at(w + SW_HDR_DW, 2);
	*ok = !why && b->r_e && b->m_e;
	*seen = written != 0;
	if (why && !c->no_dispatch)
		fprintf(stderr, "[ERROR] bracket record: %s\n", why);
	return 0;
}

#endif
