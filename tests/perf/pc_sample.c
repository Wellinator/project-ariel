// SPDX-License-Identifier: MIT
/*
 * Project Ariel - power track, S7: the external perf-counter sampler (research/bc250-power-
 * characterization.md 4.2 option A, 5.1's pc_sample row; the register sequence of
 * research/bc250-perfcounters-gfx1013.md sections 2-4, radeonsi's GFX10 sequence, in pc_regs.h).
 *
 *   pc_sample --once --out FILE                                         (run 0a: GRBM only, GPU idle)
 *   pc_sample [--grbm-only] [--noclk] --period-ms 10|100 (--samples N | --seconds S) --out FILE
 *   pc_sample [--once | the options above] --check-only [--se N --gl2c M] [--dump] [--out FILE]
 *             [--inject cc|reg|event|nobcast|endcntl]
 *
 * What it does, on its own amdgpu context, GFX ring 0 (the only queue it uses):
 *   1. reads num_shader_engines and num_tcc_blocks from the kernel's device info
 *      (struct drm_amdgpu_info_device, include/uapi/drm/amdgpu_drm.h; as sdk/src/device.c) and prints
 *      them; refused outside 1..8 SEs and 1..64 GL2C instances (exit 1);
 *   2. the begin IB (pc_emit_begin(): DISABLE_AND_RESET, SQ_PERFCOUNTER_CTRL, the perfmon clock
 *      gating inhibited, broadcast, the selects, PERFCOUNTER_START, START_COUNTING), its fence waited
 *      for (5 s);
 *   3. one sample IB every period (10 or 100 ms, absolute deadlines from the end of step 2; a sample
 *      submitted after its deadline is recorded as late, the next deadline is not moved): a CP
 *      timestamp cp_s, PERFCOUNTER_SAMPLE, START_COUNTING | SAMPLE_ENABLE, per SE and instance a
 *      64-bit copy of every counter, GRBM_GFX_INDEX back to broadcast, a CP timestamp cp_e. No wait
 *      for idle, no fence waited for between samples: each sample has its own IB and result slot (64
 *      slots in turn); a slot is reused only after the kernel fence of its last submit signalled, and
 *      its results are read then (the fence is the kernel's end-of-pipe write, so the copies are in
 *      memory);
 *   4. the end IB (pc_emit_end(): DISABLE_AND_RESET, the clock gating allowed again, broadcast), its
 *      fence waited for. Sent on every exit after the begin IB was submitted (the last sample, a
 *      failure, SIGINT or SIGTERM); not after SIGKILL (nothing can be).
 *
 * Every IB passes pc_ib_check() before its submit (exit 4 if not; never seen unless the code is
 * wrong): only SET_UCONFIG_REG of the perf-counter registers, the two perf-counter events, COPY_DATA
 * and NOP; GRBM_GFX_INDEX left at broadcast; the end IB leaves CP_PERFMON_CNTL at DISABLE_AND_RESET.
 * The design's section 11 in the code: no SMU or sysfs write (nothing is opened for writing but FILE),
 * no second queue (GFX ring 0 of the one context ariel_device_open() creates), no CONTEXT_CONTROL,
 * no SET_STABLE_PSTATE (the profiling lock is never taken), no SET_SH_REG.
 *
 * --once: --grbm-only --period-ms 100 --samples 2 (run 0a: "GRBM only, GPU idle, two samples 100 ms
 * apart"); refused with --period-ms, --samples, --seconds, --grbm-only or --noclk.
 * --grbm-only: GRBM's two counters only (no SQ_PERFCOUNTER_CTRL, no SQ or GL2C register).
 * --noclk: RLC_PERFMON_CLK_CNTL not written at the begin (run 0b's K-d, pc-alu-4096-noclk); the end
 *   still writes 0.
 * --samples N (1..200000) or --seconds S (1..3600, N = S * 1000 / period): one of them is required.
 * --check-only: the IBs are built (begin, sample 0 on fixed fake addresses, end) and checked by
 *   pc_ib_check(); nothing is submitted. With --se N --gl2c M (both) no device is opened; without
 *   them the device is opened to read the two counts only. --dump prints each IB's words as submitted
 *   (padded): "ib begin|sample|end <ndw> <hex words>", "res <ts va> <values va>" (the word test,
 *   pc_words_test.py). --out FILE writes a PCS1 file with no samples (the header and descriptors).
 *   --inject: a test control; the named defect is put into the IBs before the check, which must
 *   refuse them (exit 4): cc appends CONTEXT_CONTROL to the sample IB, reg turns the begin IB's first
 *   select into a write of SPI_CONFIG_CNTL (0x31100), event turns PERFCOUNTER_START into
 *   CS_PARTIAL_FLUSH, nobcast drops the sample IB's last GRBM_GFX_INDEX write (a NOP of the same
 *   length), endcntl makes the end IB's CP_PERFMON_CNTL START_COUNTING.
 *
 * The PCS1 file, little-endian (char_judge.py reads it on the PC with Python struct):
 *   header, 96 bytes: u32 magic 0x31534350 (the bytes "PCS1"), u32 version 1, u32 flags (bit 0 SQ and
 *     GL2C sampled, bit 1 the perfmon clock gating inhibited, bit 2 --once), u32 period_us,
 *     u32 n_se, u32 n_gl2c, u32 n_values (V), u32 n_samples, u32 gpu_counter_freq (kHz, the CP
 *     timestamps' rate; 0 in --check-only without a device), u32 sample_bytes (40 + 8 V),
 *     u32 n_late, u32 stop (0 all samples taken, 1 SIGINT / SIGTERM, 2 a failure),
 *     u64 t_begin_ns (CLOCK_MONOTONIC just before the begin IB's submit), u64 t_end_ns (just after
 *     the end IB's fence; 0 if not seen), u64 tsc (the GPU TSC, AMDGPU_INFO_TIMESTAMP through
 *     clksw_common.h tsc(), read once after the begin IB's fence), u64 tsc_m0, u64 tsc_m1
 *     (CLOCK_MONOTONIC just before and after that read), u64 0;
 *   V descriptors of 16 bytes, in the order of each sample's values (pc_values()): u32 block (0 GRBM,
 *     1 SQ, 2 GL2C), u32 select (the PERF_SEL event ID), u32 grbm_gfx_index (the value written before
 *     the copy: SE in bits 23:16, instance in 7:0, SA broadcast bit 29), u32 lo_reg (the _LO
 *     register's byte address; the copy reads LO and HI as one 64-bit value);
 *   n_samples samples of sample_bytes: u32 index (0, 1, ...), u32 late_us (submit stamp minus the
 *     deadline, 0 if on time), u64 t0_ns, u64 t1_ns (CLOCK_MONOTONIC just before the submit and just
 *     after it returned), u64 cp_s, u64 cp_e (the CP's GPU counter, top of pipe, before the sample
 *     event and after the last copy), V u64 values (as the GPU wrote them).
 * The file is written as the samples are read (one fwrite each) and the header rewritten at the end;
 * a sample whose fence was not seen is not in it.
 *
 * Checked per sample (the first failure stops; the end IB is still sent): every value and both
 * timestamps written (the slot is filled with 0x6A6A6A6A6A6A6A6A before its IB is recorded; a value
 * still equal to it is a copy not written), cp_s < cp_e (exit 3). The counters' own checks (not
 * decreasing, the instance counts, the windows) are the judge's (data check 7.2).
 *
 * Exit codes: 0 ok (also after SIGINT / SIGTERM: the samples so far, the end IB sent); 1 setup or
 * usage (a refused option, the device or a heap, FILE not written, a count outside its bounds);
 * 2 a fence not seen within 5 s (likely a GPU hang); 3 a copy not written or cp_s >= cp_e; 4 an IB
 * refused by pc_ib_check() (and every --inject); 5 the end IB not submitted or its fence not seen
 * (the counters may be left counting: say so to the author).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <getopt.h>
#include <inttypes.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/pm4.h"

#include "clksw_common.h"       /* parse_u32(), tsc() */
#include "pc_regs.h"

#define PCS1_MAGIC      0x31534350u     /* 'P','C','S','1' read as a little-endian u32 */
#define PCS1_VERSION    1u
#define PCS1_HDR        96u
#define PCS1_DESC       16u
#define PCS1_HEAD       40u
#define FLAG_ALL        1u
#define FLAG_CLK        2u
#define FLAG_ONCE       4u

#define SLOTS           64u
#define MARK64          0x6A6A6A6A6A6A6A6Aull
#define TIMEOUT_NS      5000000000ull
#define SAMPLES_MAX     200000u
#define SECONDS_MAX     3600u
#define FAKE_RES_VA     0x0000800000100000ull   /* --check-only: the slot's results, a fixed fake VA */

static volatile sig_atomic_t stop_sig;

static void on_signal(int s)
{
	(void)s;
	stop_sig = 1;
}

static uint64_t now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static void put_u32(uint8_t *p, uint32_t v)
{
	memcpy(p, &v, 4);
}

static void put_u64(uint8_t *p, uint64_t v)
{
	memcpy(p, &v, 8);
}

struct hdr {
	uint32_t flags, period_us, n_values, n_samples, khz, n_late, stop;
	uint64_t t_begin, t_end, tsc, tsc_m0, tsc_m1;
};

static void hdr_bytes(uint8_t *b, const struct pc_cfg *c, const struct hdr *h)
{
	memset(b, 0, PCS1_HDR);
	put_u32(b + 0, PCS1_MAGIC);
	put_u32(b + 4, PCS1_VERSION);
	put_u32(b + 8, h->flags);
	put_u32(b + 12, h->period_us);
	put_u32(b + 16, c->n_se);
	put_u32(b + 20, c->n_gl2c);
	put_u32(b + 24, h->n_values);
	put_u32(b + 28, h->n_samples);
	put_u32(b + 32, h->khz);
	put_u32(b + 36, PCS1_HEAD + 8u * h->n_values);
	put_u32(b + 40, h->n_late);
	put_u32(b + 44, h->stop);
	put_u64(b + 48, h->t_begin);
	put_u64(b + 56, h->t_end);
	put_u64(b + 64, h->tsc);
	put_u64(b + 72, h->tsc_m0);
	put_u64(b + 80, h->tsc_m1);
}

/* The header (n_samples 0 for now) and the descriptors. 0 ok, 1. */
static int file_start(FILE *f, const struct pc_cfg *c, const struct hdr *h, const struct pc_desc *d)
{
	uint8_t b[PCS1_HDR];
	hdr_bytes(b, c, h);
	if (fwrite(b, 1, sizeof b, f) != sizeof b)
		return 1;
	for (uint32_t i = 0; i < h->n_values; i++) {
		uint8_t e[PCS1_DESC];
		put_u32(e + 0, d[i].block);
		put_u32(e + 4, d[i].select);
		put_u32(e + 8, d[i].gfx_index);
		put_u32(e + 12, d[i].lo_reg);
		if (fwrite(e, 1, sizeof e, f) != sizeof e)
			return 1;
	}
	return 0;
}

/* The header rewritten with the final counts. 0 ok, 1. */
static int file_finish(FILE *f, const struct pc_cfg *c, const struct hdr *h)
{
	uint8_t b[PCS1_HDR];
	hdr_bytes(b, c, h);
	if (fflush(f) || fseek(f, 0, SEEK_SET) || fwrite(b, 1, sizeof b, f) != sizeof b || fflush(f))
		return 1;
	return 0;
}

/* Records into a CPU buffer (check-only) or a heap allocation. */
static void cb_on(struct ariel_cmdbuf *cb, const struct ariel_alloc *a)
{
	ariel_cmd_begin(cb, a);
}

/* Pads and checks an IB; 0 ok (ndw set), 1 overflow, 4 refused (reported). */
static int finish_ib(struct ariel_cmdbuf *cb, unsigned pad, enum pc_ib_kind kind, const char *name, int *ndw)
{
	char why[160];
	if (!pc_ib_check(cb->buf, cb->cdw, kind, why, sizeof why)) {
		fprintf(stderr, "[ERROR] the %s IB refused by pc_ib_check(): %s; not submitted\n", name, why);
		return 4;
	}
	*ndw = ariel_cmd_end(cb, pad);
	if (*ndw < 0) {
		fprintf(stderr, "[error] the %s IB overflowed its slot\n", name);
		return 1;
	}
	if (!pc_ib_check(cb->buf, (unsigned)*ndw, kind, why, sizeof why)) {     /* the padding too */
		fprintf(stderr, "[ERROR] the padded %s IB refused by pc_ib_check(): %s; not submitted\n", name, why);
		return 4;
	}
	return 0;
}

static void dump_ib(const char *name, const uint32_t *w, int n)
{
	printf("ib %s %d", name, n);
	for (int i = 0; i < n; i++)
		printf(" %08x", w[i]);
	printf("\n");
}

/* --inject: the named defect put into the built (unpadded) IBs. */
static bool inject(const char *what, struct ariel_cmdbuf *b, struct ariel_cmdbuf *s, struct ariel_cmdbuf *e)
{
	if (!strcmp(what, "cc")) {
		uint32_t *p = ariel_cmd_reserve(s, 3);
		if (!p)
			return false;
		p[0] = PM4_PKT3(PC_OP_CONTEXT_CONTROL, 1);
		p[1] = 0;
		p[2] = 0;
		return true;
	}
	for (unsigned i = 0; i + 2 < b->cdw; i++)
		if (!strcmp(what, "reg") && b->buf[i] == (PM4_PKT3(PC_OP_SET_UCONFIG_REG, 1) | PC_RESET_FILTER_CAM) &&
		    b->buf[i + 1] == (PC_GRBM_SEL0 - PC_UCONFIG_BASE) >> 2) {
			b->buf[i + 1] = (0x31100u - PC_UCONFIG_BASE) >> 2;     /* SPI_CONFIG_CNTL (survey 4.4) */
			return true;
		} else if (!strcmp(what, "event") && b->buf[i] == PM4_PKT3(PC_OP_EVENT_WRITE, 0) &&
			   b->buf[i + 1] == PC_EV_PERFCOUNTER_START) {
			b->buf[i + 1] = 7u | (4u << 8);         /* CS_PARTIAL_FLUSH, EVENT_INDEX 4 */
			return true;
		}
	if (!strcmp(what, "nobcast")) {
		for (unsigned i = s->cdw - 3; i > 0; i--)
			if (s->buf[i] == PM4_PKT3(PC_OP_SET_UCONFIG_REG, 1) &&
			    s->buf[i + 1] == (PC_GRBM_GFX_INDEX - PC_UCONFIG_BASE) >> 2) {
				s->buf[i] = PM4_PKT3(PC_OP_NOP, 1);
				s->buf[i + 1] = 0;
				s->buf[i + 2] = 0;
				return true;
			}
	}
	if (!strcmp(what, "endcntl") && e->cdw >= 3) {
		e->buf[2] = PC_PERFMON_START_COUNTING;  /* the end IB's first packet: CP_PERFMON_CNTL */
		return true;
	}
	return false;
}

/* --check-only: build, (inject,) check, (dump,) (write the header). */
static int check_only(const struct pc_cfg *c, struct hdr *h, bool dump, const char *inj, const char *out,
		      unsigned pad)
{
	static uint32_t bb[4096], sb[16384], eb[256];
	struct ariel_alloc ab = { .va = 0x0000800000000000ull, .cpu = bb, .size = sizeof bb };
	struct ariel_alloc as = { .va = 0x0000800000010000ull, .cpu = sb, .size = sizeof sb };
	struct ariel_alloc ae = { .va = 0x0000800000020000ull, .cpu = eb, .size = sizeof eb };
	struct ariel_cmdbuf b, s, e;
	cb_on(&b, &ab);
	cb_on(&s, &as);
	cb_on(&e, &ae);
	if (!pc_emit_begin(&b, c) || !pc_emit_sample(&s, c, FAKE_RES_VA, FAKE_RES_VA + 16) || !pc_emit_end(&e)) {
		fprintf(stderr, "[error] an IB did not fit its buffer\n");
		return 1;
	}
	if (s.cdw > pc_sample_dw(c)) {
		fprintf(stderr, "[error] the sample IB has %u dwords, more than pc_sample_dw() %u\n", s.cdw, pc_sample_dw(c));
		return 1;
	}
	if (inj && !inject(inj, &b, &s, &e)) {
		fprintf(stderr, "[error] --inject %s: not applied\n", inj);
		return 1;
	}
	int nb, ns, ne, rc;
	if ((rc = finish_ib(&b, pad, PC_IB_BEGIN, "begin", &nb)) || (rc = finish_ib(&s, pad, PC_IB_SAMPLE, "sample", &ns)) ||
	    (rc = finish_ib(&e, pad, PC_IB_END, "end", &ne)))
		return rc;
	if (inj) {
		fprintf(stderr, "[error] --inject %s: the defect was not refused\n", inj);
		return 1;
	}
	printf("[pc] check-only: SEs %u, GL2C %u, %u values a sample; begin %d, sample %d, end %d dwords; "
	       "every IB passed pc_ib_check(); nothing submitted\n", c->n_se, c->n_gl2c, h->n_values, nb, ns, ne);
	if (dump) {
		dump_ib("begin", bb, nb);
		dump_ib("sample", sb, ns);
		dump_ib("end", eb, ne);
		printf("res 0x%016" PRIx64 " 0x%016" PRIx64 "\n", (uint64_t)FAKE_RES_VA, (uint64_t)FAKE_RES_VA + 16);
	}
	if (out) {
		static struct pc_desc d[2 + 8 * PC_SE_MAX + 4 * PC_GL2C_MAX];
		pc_values(c, d);
		FILE *f = fopen(out, "wb");
		if (!f || file_start(f, c, h, d) || fclose(f)) {
			fprintf(stderr, "[error] %s not written\n", out);
			return 1;
		}
		printf("[pc] %s: the PCS1 header and %u descriptors, no samples\n", out, h->n_values);
	}
	return 0;
}

struct slot {
	struct ariel_alloc ib, res;
	uint64_t seq, t0, t1;
	uint32_t index, late_us;
	bool busy;
};

struct run {
	struct ariel_device d;
	bool dev_open;
	struct ariel_heap upload, readback;
	struct slot s[SLOTS];
	struct ariel_alloc bib, eib;            /* the begin and end IBs */
	struct pc_cfg c;
	struct hdr h;
	FILE *f;
	uint8_t *rec;                           /* one sample record */
};

/* The slot's fence waited for, its results checked and written. 0 ok, 1 file, 2 fence, 3 a copy. */
static int harvest(struct run *R, struct slot *sl)
{
	if (!sl->busy)
		return 0;
	int w = ariel_wait_gfx(&R->d, sl->seq, TIMEOUT_NS);
	if (w) {
		fprintf(stderr, "[ERROR] sample %u: its fence %s (likely a GPU hang)\n", sl->index,
			w > 0 ? "not seen in 5 s" : "query failed");
		return 2;
	}
	sl->busy = false;
	const uint64_t *r = sl->res.cpu;
	const uint32_t V = R->h.n_values;
	uint32_t miss = 0, first = 0;
	for (uint32_t i = 0; i < 2 + V; i++)
		if (r[i] == MARK64 && !miss++)
			first = i;
	put_u32(R->rec + 0, sl->index);
	put_u32(R->rec + 4, sl->late_us);
	put_u64(R->rec + 8, sl->t0);
	put_u64(R->rec + 16, sl->t1);
	memcpy(R->rec + 24, r, 16 + 8u * V);
	if (fwrite(R->rec, 1, PCS1_HEAD + 8u * V, R->f) != PCS1_HEAD + 8u * V) {
		fprintf(stderr, "[error] the out file: write failed\n");
		return 1;
	}
	R->h.n_samples++;
	if (miss) {
		fprintf(stderr, "[ERROR] sample %u: %u of %u copies not written (first: %s %u)\n", sl->index, miss, 2 + V,
			first < 2 ? "timestamp" : "value", first < 2 ? first : first - 2);
		return 3;
	}
	if (r[0] >= r[1]) {
		fprintf(stderr, "[ERROR] sample %u: cp_s %" PRIu64 " not before cp_e %" PRIu64 "\n", sl->index, r[0], r[1]);
		return 3;
	}
	return 0;
}

/* Records, checks and submits one IB of a fixed kind on its own allocation. 0 ok, 1, 4. */
static int submit_fixed(struct run *R, const struct ariel_alloc *a, enum pc_ib_kind kind, uint64_t *seq)
{
	struct ariel_cmdbuf cb;
	cb_on(&cb, a);
	bool ok = kind == PC_IB_BEGIN ? pc_emit_begin(&cb, &R->c) : pc_emit_end(&cb);
	int ndw, rc;
	const char *name = kind == PC_IB_BEGIN ? "begin" : "end";
	if (!ok) {
		fprintf(stderr, "[error] the %s IB did not fit\n", name);
		return 1;
	}
	if ((rc = finish_ib(&cb, R->d.ib_pad_dw, kind, name, &ndw)))
		return rc;
	return ariel_submit_gfx(&R->d, cb.va, (unsigned)ndw, NULL, seq) ? 1 : 0;
}

/* The end IB, its fence waited for. 0 ok, 5. */
static int send_end(struct run *R)
{
	uint64_t seq;
	int rc = submit_fixed(R, &R->eib, PC_IB_END, &seq);
	if (!rc && ariel_wait_gfx(&R->d, seq, TIMEOUT_NS) == 0) {
		R->h.t_end = now_ns();
		printf("[pc] end IB done: CP_PERFMON_CNTL DISABLE_AND_RESET, RLC_PERFMON_CLK_CNTL 0, GRBM_GFX_INDEX broadcast\n");
		return 0;
	}
	fprintf(stderr, "[ERROR] the end IB %s: the counters may be left counting and GRBM_GFX_INDEX not at "
		"broadcast; tell the author, read the kernel log\n", rc ? "was not submitted" : "fence not seen in 5 s");
	return 5;
}

static void sleep_until(uint64_t t)
{
	struct timespec ts = { .tv_sec = (time_t)(t / 1000000000ull), .tv_nsec = (long)(t % 1000000000ull) };
	while (!stop_sig && clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR)
		;
}

static int run_samples(struct run *R, uint32_t n, uint32_t period_us)
{
	const uint32_t V = R->h.n_values;
	uint64_t seq;
	R->h.t_begin = now_ns();
	int rc = submit_fixed(R, &R->bib, PC_IB_BEGIN, &seq);
	if (rc)
		return rc == 4 ? 4 : 1;                 /* not submitted: no end IB needed */
	int w = ariel_wait_gfx(&R->d, seq, TIMEOUT_NS);
	if (w) {
		fprintf(stderr, "[ERROR] the begin IB's fence %s (likely a GPU hang)\n", w > 0 ? "not seen in 5 s" : "query failed");
		rc = 2;
	} else {
		R->h.tsc_m0 = now_ns();
		if (tsc(&R->d, &R->h.tsc))
			R->h.tsc = 0;
		R->h.tsc_m1 = now_ns();
		printf("[pc] begin IB done: counters reset, selected, START_COUNTING; sampling every %u ms, %u samples\n",
		       period_us / 1000, n);
	}
	const uint64_t t_start = now_ns();
	for (uint32_t k = 0; k < n && !rc && !stop_sig; k++) {
		const uint64_t dl = t_start + (uint64_t)k * period_us * 1000ull;
		sleep_until(dl);
		if (stop_sig)
			break;
		struct slot *sl = &R->s[k % SLOTS];
		if ((rc = harvest(R, sl)))
			break;
		for (uint32_t i = 0; i < 2 + V; i++)
			((uint64_t *)sl->res.cpu)[i] = MARK64;
		struct ariel_cmdbuf cb;
		cb_on(&cb, &sl->ib);
		if (!pc_emit_sample(&cb, &R->c, sl->res.va, sl->res.va + 16)) {
			fprintf(stderr, "[error] sample %u: the IB did not fit its slot\n", k);
			rc = 1;
			break;
		}
		int ndw;
		if ((rc = finish_ib(&cb, R->d.ib_pad_dw, PC_IB_SAMPLE, "sample", &ndw)))
			break;
		sl->index = k;
		sl->t0 = now_ns();
		sl->late_us = sl->t0 > dl + 1000000ull ? (uint32_t)((sl->t0 - dl) / 1000) : 0;   /* > 1 ms after */
		if (sl->late_us)
			R->h.n_late++;
		if (ariel_submit_gfx(&R->d, cb.va, (unsigned)ndw, NULL, &sl->seq)) {
			rc = 1;
			break;
		}
		sl->t1 = now_ns();
		sl->busy = true;
	}
	/* the slots still in flight, in sample order */
	for (uint32_t i = 0; i < SLOTS; i++) {
		uint32_t best = SLOTS;
		for (uint32_t j = 0; j < SLOTS; j++)
			if (R->s[j].busy && (best == SLOTS || R->s[j].index < R->s[best].index))
				best = j;
		if (best == SLOTS)
			break;
		int r2 = harvest(R, &R->s[best]);
		if (r2 && !rc)
			rc = r2;
		if (r2 == 2)
			break;                          /* a hang: the rest would wait 5 s each */
	}
	R->h.stop = rc ? 2 : stop_sig ? 1 : 0;
	if (stop_sig)
		printf("[pc] stopped by a signal after %u samples\n", R->h.n_samples);
	int e = send_end(R);                    /* the begin IB was submitted: always */
	if (e && !rc)
		rc = e;
	return rc;
}

static int setup(struct run *R, uint32_t V)
{
	const uint64_t ib_bytes = ((uint64_t)pc_sample_dw(&R->c) + R->d.ib_pad_dw + 8) * 4;
	const uint64_t ib_slot = (ib_bytes + 255) & ~255ull, res_slot = ((16 + 8ull * V) + 255) & ~255ull;
	if (ariel_heap_create(&R->d, &R->upload, "upload", ARIEL_HEAP_GTT_UPLOAD, SLOTS * ib_slot + 2 * 4096 + (1u << 20), true) ||
	    ariel_heap_create(&R->d, &R->readback, "readback", ARIEL_HEAP_GTT_READBACK, SLOTS * res_slot + (1u << 20), true))
		return 1;
	for (unsigned i = 0; i < SLOTS; i++)
		if (!ariel_heap_alloc(&R->upload, ib_slot, 256, &R->s[i].ib) ||
		    !ariel_heap_alloc(&R->readback, res_slot, 256, &R->s[i].res))
			return 1;
	if (!ariel_heap_alloc(&R->upload, 4096, 256, &R->bib) || !ariel_heap_alloc(&R->upload, 4096, 256, &R->eib))
		return 1;
	return 0;
}

static void usage(const char *p)
{
	fprintf(stderr,
		"usage: %s --once --out FILE\n"
		"       %s [--grbm-only] [--noclk] --period-ms 10|100 (--samples N | --seconds S) --out FILE\n"
		"       %s [--once | the options above] --check-only [--se N --gl2c M] [--dump] [--out FILE]\n"
		"          [--inject cc|reg|event|nobcast|endcntl]\n", p, p, p);
}

int main(int argc, char **argv)
{
	enum { O_ONCE = 256, O_GRBM, O_NOCLK, O_PERIOD, O_SAMPLES, O_SECONDS, O_OUT, O_CHECK, O_SE, O_GL2C, O_DUMP, O_INJ };
	static const struct option opts[] = {
		{ "once", no_argument, NULL, O_ONCE }, { "grbm-only", no_argument, NULL, O_GRBM },
		{ "noclk", no_argument, NULL, O_NOCLK }, { "period-ms", required_argument, NULL, O_PERIOD },
		{ "samples", required_argument, NULL, O_SAMPLES }, { "seconds", required_argument, NULL, O_SECONDS },
		{ "out", required_argument, NULL, O_OUT }, { "check-only", no_argument, NULL, O_CHECK },
		{ "se", required_argument, NULL, O_SE }, { "gl2c", required_argument, NULL, O_GL2C },
		{ "dump", no_argument, NULL, O_DUMP }, { "inject", required_argument, NULL, O_INJ },
		{ NULL, 0, NULL, 0 },
	};
	bool once = false, grbm = false, noclk = false, check = false, dump = false;
	uint32_t period = 0, samples = 0, seconds = 0, se = 0, gl2c = 0;
	const char *out = NULL, *inj = NULL;
	int o;
	while ((o = getopt_long(argc, argv, "", opts, NULL)) != -1) {
		switch (o) {
		case O_ONCE: once = true; break;
		case O_GRBM: grbm = true; break;
		case O_NOCLK: noclk = true; break;
		case O_CHECK: check = true; break;
		case O_DUMP: dump = true; break;
		case O_OUT: out = optarg; break;
		case O_INJ: inj = optarg; break;
		case O_PERIOD:
			if (!parse_u32(optarg, &period) || (period != 10 && period != 100)) {
				fprintf(stderr, "[error] --period-ms: 10 or 100\n");
				return 1;
			}
			break;
		case O_SAMPLES:
			if (!parse_u32(optarg, &samples) || !samples || samples > SAMPLES_MAX) {
				fprintf(stderr, "[error] --samples: 1..%u\n", SAMPLES_MAX);
				return 1;
			}
			break;
		case O_SECONDS:
			if (!parse_u32(optarg, &seconds) || !seconds || seconds > SECONDS_MAX) {
				fprintf(stderr, "[error] --seconds: 1..%u\n", SECONDS_MAX);
				return 1;
			}
			break;
		case O_SE:
			if (!parse_u32(optarg, &se) || !se || se > PC_SE_MAX) {
				fprintf(stderr, "[error] --se: 1..%u\n", PC_SE_MAX);
				return 1;
			}
			break;
		case O_GL2C:
			if (!parse_u32(optarg, &gl2c) || !gl2c || gl2c > PC_GL2C_MAX) {
				fprintf(stderr, "[error] --gl2c: 1..%u\n", PC_GL2C_MAX);
				return 1;
			}
			break;
		default:
			usage(argv[0]);
			return 1;
		}
	}
	if (optind != argc) {
		usage(argv[0]);
		return 1;
	}
	if (once && (grbm || noclk || period || samples || seconds)) {
		fprintf(stderr, "[error] --once is GRBM only, 100 ms, 2 samples: not with --grbm-only, --noclk, "
			"--period-ms, --samples or --seconds\n");
		return 1;
	}
	if (once)
		grbm = true, period = 100, samples = 2;
	if (!check && (se || gl2c || dump || inj)) {
		fprintf(stderr, "[error] --se, --gl2c, --dump and --inject are --check-only's\n");
		return 1;
	}
	if (!!se != !!gl2c) {
		fprintf(stderr, "[error] --se and --gl2c: both or neither\n");
		return 1;
	}
	if (!period || (!!samples == !!seconds)) {
		fprintf(stderr, "[error] --period-ms and one of --samples / --seconds are required (or --once)\n");
		return 1;
	}
	if (!check && !out) {
		fprintf(stderr, "[error] --out FILE is required\n");
		return 1;
	}
	const uint32_t n = samples ? samples : seconds * (1000u / period);
	if (n > SAMPLES_MAX) {
		fprintf(stderr, "[error] %u samples: more than %u\n", n, SAMPLES_MAX);
		return 1;
	}

	static struct run R;
	R.c.all = !grbm;
	R.c.clk_inhibit = !noclk;
	R.h.flags = (R.c.all ? FLAG_ALL : 0) | (R.c.clk_inhibit ? FLAG_CLK : 0) | (once ? FLAG_ONCE : 0);
	R.h.period_us = period * 1000u;

	if (check && se) {
		R.c.n_se = se, R.c.n_gl2c = gl2c;
		R.h.n_values = pc_values(&R.c, NULL);
		return check_only(&R.c, &R.h, dump, inj, out, PM4_GFX_IB_PAD_DW);
	}
	if (ariel_device_open(&R.d, NULL, true))
		return 1;
	R.dev_open = true;
	ariel_device_print(&R.d);
	R.c.n_se = R.d.info.num_shader_engines;
	R.c.n_gl2c = R.d.info.num_tcc_blocks;
	R.h.khz = R.d.info.gpu_counter_freq;
	printf("[pc] device info: num_shader_engines %u, num_tcc_blocks %u (GL2C instances), GPU counter %u kHz\n",
	       R.c.n_se, R.c.n_gl2c, R.h.khz);
	int rc = 1;
	if (!pc_cfg_ok(&R.c)) {
		fprintf(stderr, "[error] the counts are outside 1..%u SEs / 1..%u GL2C instances: refused\n", PC_SE_MAX,
			PC_GL2C_MAX);
		goto done;
	}
	R.h.n_values = pc_values(&R.c, NULL);
	if (check) {
		rc = check_only(&R.c, &R.h, dump, inj, out, R.d.ib_pad_dw);
		goto done;
	}
	static struct pc_desc d[2 + 8 * PC_SE_MAX + 4 * PC_GL2C_MAX];
	pc_values(&R.c, d);
	if (setup(&R, R.h.n_values)) {
		fprintf(stderr, "[error] the heaps or slots not set up\n");
		goto done;
	}
	if (!(R.rec = malloc(PCS1_HEAD + 8u * R.h.n_values)) || !(R.f = fopen(out, "wb+")) ||
	    file_start(R.f, &R.c, &R.h, d)) {
		fprintf(stderr, "[error] %s not opened or not written\n", out);
		goto done;
	}
	printf("[pc] %s: %u values a sample (GRBM 2%s), %s, period %u ms\n", out, R.h.n_values,
	       R.c.all ? ", SQ 8 per SE, GL2C 4 per instance" : " only", R.c.clk_inhibit ? "clock gating inhibited" :
	       "RLC_PERFMON_CLK_CNTL not written (noclk)", period);
	struct sigaction sa;
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_signal;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	rc = run_samples(&R, n, R.h.period_us);
	if (file_finish(R.f, &R.c, &R.h)) {
		fprintf(stderr, "[error] %s: the header not rewritten\n", out);
		if (!rc)
			rc = 1;
	}
	printf("[pc] %u samples written, %u late, stop %u, exit %d\n", R.h.n_samples, R.h.n_late, R.h.stop, rc);
done:
	if (R.f)
		fclose(R.f);
	free(R.rec);
	ariel_heap_destroy(&R.readback);
	ariel_heap_destroy(&R.upload);
	if (R.dev_open)
		ariel_device_close(&R.d);
	return rc;
}
