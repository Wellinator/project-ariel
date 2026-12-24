// SPDX-License-Identifier: MIT
/*
 * Project Ariel - power track, S3: the clock sensor's raw data (research/bc250-ps5-power-model.md
 * section 10).
 *
 *   clk_test --blob tests/perf/clk_w1.asb [--groups N] [--loops N] [--reps N] [--csv PATH]
 *            [--no-dispatch]
 *   clk_test --blob FILE (--check-only | --expect-refusal)   (no device, CPU only)
 *
 * The shader (clk.s) makes every wave write { HW_ID1, wg, wave|magic, loops, m0, r0, m1, r1 }:
 * s_memtime (m) and s_memrealtime (r) read before and after a SALU loop of 'loops' iterations.
 * This program does not judge the clock: it checks that the data is sound and writes it to a CSV
 * for the PC-side verdict (clk_judge.py, over the CSVs of every clock point).
 *
 * Before anything is dispatched the blob must be clk.s's (v2, wave64, 64x1x1, TGID_X only, the
 * 16-byte block as addr64 s[0:1], u32 s2, u32 s3, CU mode, name "clk*": hwid.s has the same
 * argument block, so the name tells them apart); otherwise exit 1 and nothing runs.
 *
 * Per repetition, one IB (the sequence of tests/compute/hwid_test.c and tests/perf/alu_test.c):
 * CP DMA marks the records and a 4 KiB guard after them, the flushed GPU-clock timestamp c0
 * (RELEASE_MEM CACHE_FLUSH_AND_INV_TS + L2 write-back, data GPU_CLOCK: the CP's counter,
 * gpu_counter_freq kHz), the dispatch, CS_PARTIAL_FLUSH, the flushed timestamp c1.
 *
 * Checks, every record of every repetition: written (the magic and the wave index), the right
 * workgroup, loops echoed, the pad zero, m1 > m0, r1 > r0; c0 and c1 written and c0 < c1; the
 * guard intact.
 *
 * --csv PATH: the first line
 *   # clk_test loops=<N> groups=<G> waves_per_wg=1 counter_khz=<gpu_counter_freq> reps=<R>
 * then the header rep,wg,wave,se,sa,wgp,simd,c0,c1,m0,r0,m1,r1 and one row per wave per
 * repetition, decimal integers (c0 / c1 repeated on every row of their repetition). Raw
 * counter values: no unit conversion. Not written with --no-dispatch.
 *
 * Printed (not judged): the window c1 - c0 in us, the medians over waves of (m1 - m0) / (r1 - r0)
 * and of (r1 - r0) / (c1 - c0), and how many waves ran on each SE (HW_ID1.SE_ID).
 *
 * --no-dispatch: control. Skips the dispatch; every record must then be seen as missing (exit 0
 * if so), proving the check sees unwritten records.
 *
 * --check-only / --expect-refusal: the interface check alone (the device is never opened).
 * --expect-refusal passes (exit 0) only if the check refuses the blob (e.g. tests/perf/alu_aco.asb
 * or tests/compute/hwid_w1_cu.asb: valid, but another kernel); `make check` runs both.
 *
 * Exit codes: 0 ok, 1 setup / interface, 2 fence timeout (hang), 3 records missing or wrong (or
 * the no-dispatch control missed it), 5 guard corrupted (out-of-bounds write).
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"

#define CLK_MARK        0x6A6A6A6Au     /* what the CP DMA writes before the dispatch */
#define CLK_MAGIC       0xC1C70000u     /* clk.s: wave | magic in dword 2 */
#define CLK_REC_DW      16u             /* 64-byte record */
#define GUARD_BYTES     4096u
#define TIMEOUT_NS      5000000000ull
#define MAX_GROUPS      65536u
#define MAX_LOOPS       100000000u
#define MAX_REPS        1000u
#define MAX_ROWS        (1u << 22)
#define TS_STRIDE       16u             /* c0, c1 per repetition */

/* HW_ID1 fields (clk.s header: Linux gc_10_1_0_sh_mask.h SQ_WAVE_HW_ID1, Mesa gfx10.json) */
#define H1_SIMD(x)      (((x) >> 8) & 0x3u)
#define H1_WGP(x)       (((x) >> 10) & 0xFu)
#define H1_SA(x)        (((x) >> 16) & 0x1u)
#define H1_SE(x)        (((x) >> 18) & 0x3u)

struct clk_args {
	uint64_t out;
	uint32_t loops;
	uint32_t waves_per_wg;
} __attribute__((packed));
_Static_assert(sizeof(struct clk_args) == 16, "clk argument block");

struct clk_row {
	uint32_t rep, wg, wave, hwid1;
	uint64_t c0, c1, m0, r0, m1, r1;
};

static void ts_flushed(struct ariel_cmdbuf *cb, uint64_t addr)
{
	ariel_cmd_release_mem(cb, ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS, ARIEL_GCR_RELEASE_WB,
			      RELEASE_MEM_DATA_GPU_CLOCK, addr, 0);
}

static int cmp_dbl(const void *a, const void *b)
{
	double x = *(const double *)a, y = *(const double *)b;
	return x < y ? -1 : x > y;
}

static double median(double *v, size_t n)
{
	if (!n)
		return 0.0;
	qsort(v, n, sizeof *v, cmp_dbl);
	return n & 1 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

static uint64_t u64_at(const uint32_t *r, unsigned i)
{
	return (uint64_t)r[i] | (uint64_t)r[i + 1] << 32;
}

/* The blob must be clk.s. Checked on the parsed blob (no device needed), before the device is
 * even opened. */
static bool interface_ok(const struct ariel_shader_blob *pb, char *why, size_t n)
{
	const struct ariel_cs_desc *d = &pb->desc;
	bool sgpr_args = false;
	if (d->abi.num_user == 3) {
		struct clk_args a = { .out = 0x0000123456789ac0ull, .loops = 77, .waves_per_wg = 1 };
		uint32_t u[ARIEL_CS_MAX_USER_SGPRS], want[4];
		memcpy(want, &a, sizeof want);
		sgpr_args = ariel_cs_abi_user(&d->abi, &a, sizeof a, 0, u) == 4 && !memcmp(u, want, sizeof want);
	}
	const char *bad = pb->version != ARIEL_ASB_VERSION_2 ? "not a v2 blob" :
			  d->wave32 ? "wave32" :
			  d->abi.arg_bytes != sizeof(struct clk_args) ? "argument block is not 16 bytes" :
			  !sgpr_args ? "arguments not addr64 s[0:1], u32 s2, u32 s3" :
			  d->block[0] != 64 || d->block[1] != 1 || d->block[2] != 1 ? "workgroup is not 64x1x1" :
			  !d->tgid_x || d->tgid_y || d->tgid_z ? "workgroup ids other than TGID_X only" :
			  d->tidig_comp_cnt ? "local ids beyond x" :
			  d->has_mode && (d->mode & RSRC1_WGP_MODE) ? "WGP mode (clk.s runs in CU mode)" :
			  strncmp(pb->name, "clk", 3) ? "not named clk* (another kernel with the same interface?)" : NULL;
	if (bad)
		snprintf(why, n, "%s", bad);
	return !bad;
}

int main(int argc, char **argv)
{
	const char *blob_path = NULL, *csv = NULL;
	unsigned groups = 96, loops = 2000000, reps = 20;
	bool no_dispatch = false, check_only = false, expect_refusal = false;
	static const struct option lo[] = {
		{ "blob", required_argument, 0, 'b' },
		{ "groups", required_argument, 0, 'g' },
		{ "loops", required_argument, 0, 'l' },
		{ "reps", required_argument, 0, 'r' },
		{ "csv", required_argument, 0, 'o' },
		{ "no-dispatch", no_argument, 0, 'n' },
		{ "check-only", no_argument, 0, 'K' },
		{ "expect-refusal", no_argument, 0, 'R' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'b': blob_path = optarg; break;
		case 'g': groups = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'l': loops = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'r': reps = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'o': csv = optarg; break;
		case 'n': no_dispatch = true; break;
		case 'K': check_only = true; break;
		case 'R': expect_refusal = true; break;
		default:
			printf("usage: %s --blob FILE [--groups N] [--loops N] [--reps N] [--csv PATH] [--no-dispatch]\n"
			       "       %s --blob FILE (--check-only | --expect-refusal)   (no device, CPU only)\n",
			       argv[0], argv[0]);
			return 1;
		}
	}
	if (!blob_path || (check_only && expect_refusal) || !groups || groups > MAX_GROUPS ||
	    loops > MAX_LOOPS || !reps || reps > MAX_REPS || (uint64_t)groups * reps > MAX_ROWS) {
		fprintf(stderr, "[error] --blob required; --groups 1..%u, --loops 0..%u, --reps 1..%u, "
			"groups x reps <= %u; --check-only and --expect-refusal not together\n",
			MAX_GROUPS, MAX_LOOPS, MAX_REPS, MAX_ROWS);
		return 1;
	}

	/* --- the blob first: parsed and checked before the device is opened --- */
	static uint32_t blob[16384];
	FILE *bf = fopen(blob_path, "rb");
	if (!bf) {
		perror(blob_path);
		return 1;
	}
	size_t bsz = fread(blob, 1, sizeof blob, bf);
	fclose(bf);
	struct ariel_shader_blob pb;
	char err[256] = "";
	if (ariel_shader_blob_parse(blob, bsz, &pb, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused: %s\n", blob_path, err);
		return 1;
	}
	bool iface = interface_ok(&pb, err, sizeof err);
	if (expect_refusal) {
		if (iface) {
			fprintf(stderr, "[ERROR] control: the interface check accepted %s\n", blob_path);
			return 3;
		}
		printf("[ok] control: interface check refused %s (%s); nothing dispatched\n", blob_path, err);
		return 0;
	}
	if (!iface) {
		fprintf(stderr, "[error] %s is not clk.s's interface: %s; NOT dispatching\n", blob_path, err);
		return 1;
	}
	if (check_only) {
		printf("[ok] %s: clk.s's interface ('%s', 16-byte block in s0..s3, 64x1x1, CU mode)\n",
		       blob_path, pb.name);
		return 0;
	}

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	const unsigned nrec = groups;           /* one wave per workgroup */
	struct clk_row *rows = calloc((size_t)nrec * reps, sizeof *rows);
	double *qv = calloc((size_t)nrec * reps, sizeof *qv), *av = calloc((size_t)nrec * reps, sizeof *av);
	double *win = calloc(reps, sizeof *win);
	uint32_t *copy = calloc((size_t)nrec, CLK_REC_DW * 4);
	if (!rows || !qv || !av || !win || !copy || ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	printf("[cfg] %s: %u workgroups x 1 wave (wave64), loops %u, %u repetitions, GPU counter %u kHz%s\n",
	       blob_path, groups, loops, reps, d.info.gpu_counter_freq, no_dispatch ? "  NO DISPATCH (control)" : "");

	uint64_t bytes = (uint64_t)nrec * CLK_REC_DW * 4;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, 2 << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK,
			      bytes + GUARD_BYTES + (uint64_t)reps * TS_STRIDE + (2 << 20), true))
		goto out;
	struct ariel_cs cs;
	if (ariel_cs_load_blob(&cs, &d, &vram, blob, bsz, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused by the loader: %s\n", blob_path, err);
		goto out;
	}
	struct ariel_alloc out_mem, ts;
	if (!ariel_heap_alloc(&readback, bytes + GUARD_BYTES, 1 << 16, &out_mem) ||
	    !ariel_heap_alloc(&readback, (uint64_t)reps * TS_STRIDE, 256, &ts))
		goto out;
	memset(ts.cpu, 0, ts.size);
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;

	unsigned guard_bad = 0, bad_reps = 0, ts_bad = 0;
	uint64_t bad_rec = 0, missing = 0, nq = 0;
	unsigned se_waves[4] = { 0 };
	for (unsigned k = 0; k < reps; k++) {
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		uint64_t t = ts.va + (uint64_t)k * TS_STRIDE;
		ariel_cmd_fill(&fr.cb, out_mem.va, bytes + GUARD_BYTES, CLK_MARK, true);
		ts_flushed(&fr.cb, t);
		if (!no_dispatch) {
			struct clk_args a = { .out = out_mem.va, .loops = loops, .waves_per_wg = 1 };
			if (!ariel_frame_dispatch(&fr, &cs, &a, sizeof a, groups, 1, 1))
				goto out;
		}
		ariel_cmd_cs_partial_flush(&fr.cb);
		ts_flushed(&fr.cb, t + 8);
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		memcpy(copy, out_mem.cpu, bytes);
		const volatile uint64_t *tt = (const volatile uint64_t *)((const uint8_t *)ts.cpu + (uint64_t)k * TS_STRIDE);
		uint64_t c0 = tt[0], c1 = tt[1];
		if ((!c0 || !c1 || c0 >= c1) && !ts_bad++)
			fprintf(stderr, "[ERROR] repetition %u: timestamps c0 %" PRIu64 " c1 %" PRIu64
				" not written or not in order\n", k, c0, c1);
		win[k] = c1 > c0 ? ariel_gpu_ticks_to_ns(&d, c1 - c0) / 1e3 : 0.0;

		uint64_t bad_here = 0;
		for (unsigned i = 0; i < nrec; i++) {
			const uint32_t *r = copy + (size_t)i * CLK_REC_DW;
			struct clk_row *row = &rows[(size_t)k * nrec + i];
			*row = (struct clk_row){ .rep = k, .wg = r[1], .wave = r[2] & 0xFFFFu, .hwid1 = r[0],
						 .c0 = c0, .c1 = c1, .m0 = u64_at(r, 4), .r0 = u64_at(r, 6),
						 .m1 = u64_at(r, 8), .r1 = u64_at(r, 10) };
			const char *why = r[2] != CLK_MAGIC ? "not written (magic / wave index)" :
					  r[1] != i ? "wrong workgroup" :
					  r[3] != loops ? "loops not echoed" :
					  r[12] || r[13] || r[14] || r[15] ? "pad not zero" :
					  row->m1 <= row->m0 ? "m1 <= m0" :
					  row->r1 <= row->r0 ? "r1 <= r0" : NULL;
			if (r[2] != CLK_MAGIC)
				missing++;
			if (why) {
				if (!bad_here++ && !no_dispatch)
					fprintf(stderr, "[ERROR] repetition %u record %u: %s (dwords 0x%08x 0x%08x 0x%08x 0x%08x)\n",
						k, i, why, r[0], r[1], r[2], r[3]);
				continue;
			}
			se_waves[H1_SE(r[0])]++;
			qv[nq] = (double)(row->m1 - row->m0) / (double)(row->r1 - row->r0);
			av[nq] = c1 > c0 ? (double)(row->r1 - row->r0) / (double)(c1 - c0) : 0.0;
			nq++;
		}
		bad_rec += bad_here;
		bad_reps += bad_here != 0;

		uint32_t gw = 0;
		for (unsigned i = 0; i < GUARD_BYTES / 4; i++)
			if (((const volatile uint32_t *)((const uint8_t *)out_mem.cpu + bytes))[i] != CLK_MARK)
				gw++;
		if (gw && !guard_bad++)
			fprintf(stderr, "[ERROR] repetition %u: %u guard dwords changed: out-of-bounds write\n", k, gw);
	}

	if (no_dispatch) {
		uint64_t all = (uint64_t)reps * nrec;
		printf("[info] control (no dispatch): %" PRIu64 " of %" PRIu64 " records missing%s\n", missing, all,
		       missing == all ? ": the check detects unwritten records" : ": WARNING, the check missed it");
		rc = guard_bad ? 5 : missing == all ? 0 : 3;
		goto out;
	}

	if (csv) {
		FILE *f = fopen(csv, "w");
		if (!f) {
			perror(csv);
			goto out;
		}
		fprintf(f, "# clk_test loops=%u groups=%u waves_per_wg=1 counter_khz=%u reps=%u\n", loops, groups,
			d.info.gpu_counter_freq, reps);
		fprintf(f, "rep,wg,wave,se,sa,wgp,simd,c0,c1,m0,r0,m1,r1\n");
		for (size_t i = 0; i < (size_t)nrec * reps; i++) {
			const struct clk_row *w = &rows[i];
			fprintf(f, "%u,%u,%u,%u,%u,%u,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
				",%" PRIu64 "\n", w->rep, w->wg, w->wave, H1_SE(w->hwid1), H1_SA(w->hwid1),
				H1_WGP(w->hwid1), H1_SIMD(w->hwid1), w->c0, w->c1, w->m0, w->r0, w->m1, w->r1);
		}
		if (fclose(f)) {
			perror(csv);
			goto out;
		}
		printf("[csv] %s: %u rows\n", csv, nrec * reps);
	}

	/* --- report (not judged here) --- */
	double w_med = median(win, reps), w_min = win[0], w_max = win[reps - 1];
	printf("[clk] window c1 - c0: min %.3f us  median %.3f us  max %.3f us\n", w_min, w_med, w_max);
	if (nq) {
		double q_min, q_max, a_min, a_max;
		double q_med = median(qv, nq);
		q_min = qv[0], q_max = qv[nq - 1];
		double a_med = median(av, nq);
		a_min = av[0], a_max = av[nq - 1];
		printf("[clk] (m1 - m0) / (r1 - r0) over %" PRIu64 " waves: min %.6f  median %.6f  max %.6f\n",
		       nq, q_min, q_med, q_max);
		printf("[clk] (r1 - r0) / (c1 - c0) over %" PRIu64 " waves: min %.6f  median %.6f  max %.6f\n",
		       nq, a_min, a_med, a_max);
	}
	printf("[clk] waves per SE (HW_ID1.SE_ID): SE0 %u  SE1 %u  SE2 %u  SE3 %u\n", se_waves[0], se_waves[1],
	       se_waves[2], se_waves[3]);
	if (!bad_rec && !guard_bad && !ts_bad)
		printf("[ok] all %u records correct in %u repetitions (m1 > m0, r1 > r0), timestamps in order, guard intact\n",
		       nrec, reps);
	else
		printf("[ERROR] %" PRIu64 " records wrong in %u repetitions, %u repetitions with bad timestamps, "
		       "%u with the guard changed\n", bad_rec, bad_reps, ts_bad, guard_bad);
	rc = guard_bad ? 5 : (bad_rec || ts_bad) ? 3 : 0;

out:
	free(rows);
	free(qv);
	free(av);
	free(win);
	free(copy);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
