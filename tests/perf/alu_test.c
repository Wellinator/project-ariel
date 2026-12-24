// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 4: ALU-heavy compute, ACO vs LLVM (tests/perf/README/alu-aco-llvm.md).
 *
 *   alu_test --blob tests/perf/alu_aco.asb --arith split [--groups N] [--iters N] [--reps N]
 *            [--samples N] [--no-dispatch] [--expect-us R --tolerance PCT]
 *            [--clock [--clock-csv PATH]]
 *
 * The same kernel compiled three ways (alu.comp / alu_cl.cl): ACO with GLSL fma (split
 * arithmetic, v_mad_f32), ACO with OpFmaKHR (fused, v_fma_f32) and LLVM (fused). All take
 * the same 20-byte argument block { u64 dst; u32 iters; u32 seed; float a; }: in user SGPRs
 * for ACO, through the kernarg pointer for LLVM (the .asb v2 table says which).
 *
 * Before anything is dispatched the blob must have this kernel's interface (v2, wave64,
 * 64x1x1, TGID_X only, the 20-byte block either as 5 SGPR dwords or as kernarg); otherwise
 * exit 1 and nothing runs.
 *
 * Per repetition, one IB: CP DMA marks the destination and a 64 KiB guard after it,
 * timestamp, dispatch (seed changes every repetition, so a stale result is caught),
 * CS_PARTIAL_FLUSH, timestamp (both after an L2 write-back, as tests/compute/compute_test).
 *
 * Checks, bit-exact against alu_ref.h in the arithmetic given by --arith, on every repetition:
 * every thread with --samples 0 (the default when threads x iters <= 2^24, so the CPU
 * reference stays fast), otherwise N threads spread over the grid, the last one included;
 * guard intact. The other arithmetic is computed too on the first repetition and reported: it shows
 * which instructions really ran.
 *
 * --check-only / --expect-refusal: that interface check alone, on the CPU (the device is never
 * opened). --expect-refusal passes (exit 0) only if the check refuses the blob (e.g.
 * tests/compute/fill_aco.asb: valid, but another kernel); `make check` runs both in the container.
 *
 * --no-dispatch: control. Skips the dispatch; the check MUST then fail on every repetition
 * (reported as info, exit 0), proving it sees a missing result.
 *
 * --expect-us R --tolerance PCT: the clock calibration of a locked plan (calib.h,
 * sdk/PROPOSAL-telemetry.md 2A): every repetition must time within +-PCT % of R, or exit 6 (the
 * clock state is not the one R was measured in). At 1000 MHz R = 18181.4 us, PCT = 1.
 *
 * --ts both: the same dispatch also timed RADV's way, in the same repetition (ts_pair.h,
 * sdk/PROPOSAL-telemetry.md step 3): ariel_cmd_write_timestamp() TOP before the dispatch and
 * BOTTOM after it, nested inside the flushing pair. Each repetition must obey ts_pair.h's order
 * (exit 4); reported: both intervals, their difference (the flushing form's extra: the partial
 * flush and the L2 write-back) and the ratio, all within one repetition, so the clock state
 * cancels. --expect-us still judges the flushing interval. Default: --ts flushed (that pair alone).
 * With --ts both the frame CSV's GPU columns are RADV's pair (top, bottom), the interval
 * tools/radv-compare/vkwork times (sdk/PROPOSAL-radv-compare.md); with --ts flushed, the flushed pair.
 *
 * --clock (power track S3b, research/bc250-power-clock-under-load.md): the clock-sensor build of
 * the kernel (alu.comp -DARIEL_CLOCK, tests/perf/alu_aco_clock.asb). Its argument block is 32
 * bytes, { u64 dst; u32 iters; u32 seed; float a; u32 pad; u64 rec; }, as the 8 dwords in
 * s0..s7; in clock mode only that interface is accepted, outside it that blob is refused. In
 * clock mode the blob must also be the ALU clock kernel itself, by the name in its header and its
 * code's CRC-32 (the alu_aco_clock row of clk_kernels.h, shared with pm_sample): S7's
 * lds_aco_clock and mem_aco_clock have the same interface, but the destination here is sized and
 * checked for the ALU kernel (one dword per thread; mem_aco_clock writes a 32 KiB slice per
 * workgroup, 128 MiB at 4096 workgroups), so they are refused, as is any rebuilt alu_aco_clock
 * whose code no longer matches its row. Each
 * workgroup's wave writes one 64-byte record at rec + wg * 64:
 *   { 0xC1C70A1C, wg, iters, 0, m0 lo, m0 hi, r0 lo, r0 hi, m1 lo, m1 hi, r1 lo, r1 hi, 0, 0, 0, 0 }
 * (m = s_memtime, r = s_memrealtime, read before (0) and after (1) the loop). Per repetition the
 * IB also zeroes the records and marks a 64 KiB guard after them (CP DMA, before the dispatch).
 * Checked after every repetition: every record written (magic), the right workgroup, iters
 * echoed, the pads zero, m1 > m0, r1 > r0; the repetition's timestamps c0 < c1; the guard
 * intact. The ALU check and the frame CSV are unchanged. --no-dispatch is then also the
 * records' control: every record must be seen missing.
 *
 * --clock-csv PATH (clock mode): written at the end (not with --no-dispatch), the first line
 *   # alu_test clock iters=<N> groups=<G> counter_khz=<gpu_counter_freq> reps=<R>
 * then the header rep,wg,c0,c1,m0,r0,m1,r1 and one row per workgroup per repetition, decimal
 * integers: c0 / c1 the repetition's raw CP counter values (the RELEASE_MEM timestamps the frame
 * CSV converts to ns), m* / r* the record's 64-bit counters. The verdict is on the PC
 * (tests/perf/clkload_judge.py).
 *
 * Exit codes: 0 ok, 1 setup / interface, 2 fence timeout (hang), 3 results wrong (in clock mode
 * also a record missing or wrong, a repetition's c0 / c1 not in order, or the no-dispatch control
 * missing a record),
 * 4 a repetition's timestamps out of order (--ts both), 5 guard corrupted (out-of-bounds write),
 * 6 a repetition outside the calibration tolerance.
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

#include "alu_ref.h"
#include "clk_kernels.h"            /* --clock: the ALU clock kernel's name and code CRC-32 */
#include "calib.h"
#include "ts_pair.h"
#include "frame_csv.h"
#include "telemetry.h"

#define MARK            0x6A6A6A6Au
#define GUARD_BYTES     (64u << 10)
#define TIMEOUT_NS      5000000000ull
#define MAX_REPS        1000u
#define ALU_A           0.7182818f      /* alu_selftest.c: a full mantissa, no denormals */
#define SEED0           0x1234u
#define TS_STRIDE       32u             /* struct ts_pair per repetition */
#define CLK_MAGIC       0xC1C70A1Cu     /* alu.comp -DARIEL_CLOCK: dword 0 of every record */
#define CLK_REC_DW      16u             /* 64-byte record per workgroup */
#define CLK_MAX_ROWS    (1u << 22)      /* groups x reps kept for the record CSV */

/* alu.comp -DARIEL_CLOCK's argument block: alu_args, then a pad and the records' address */
struct alu_clock_args {
	struct alu_args base;
	uint32_t pad;
	uint64_t rec;
} __attribute__((packed));
_Static_assert(sizeof(struct alu_clock_args) == 32, "alu clock argument block");

struct clk_row {
	uint64_t m0, r0, m1, r1;
};

static uint64_t u64_at(const uint32_t *r, unsigned i)
{
	return (uint64_t)r[i] | (uint64_t)r[i + 1] << 32;
}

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

static int cmp_i64(const void *a, const void *b)
{
	int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
	return x < y ? -1 : x > y;
}

static int cmp_u64(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return x < y ? -1 : x > y;
}

static uint64_t pct(uint64_t *v, unsigned n, double p)
{
	qsort(v, n, sizeof *v, cmp_u64);
	return v[(unsigned)(p * (n - 1) + 0.5)];
}

/* The blob must be this kernel. Checked on the parsed blob (no device needed, so the
 * container can test it with --check-only), before the device is even opened. */
static bool interface_ok(const struct ariel_shader_blob *pb, bool clock, char *why, size_t n)
{
	const struct ariel_cs_desc *d = &pb->desc;
	bool kernarg = false;
	for (unsigned i = 0; i < d->abi.num_user; i++)
		kernarg |= d->abi.user[i].kind == ARIEL_CS_USER_KERNARG_PTR;
	bool sgpr_args = false;
	if (!kernarg && d->abi.num_user) {
		/* ACO: the 5 (clock mode: 8) dwords of the block, in order, in s0..s4 (s0..s7) */
		struct alu_clock_args a = { .base = { .dst = 0x0000123456789ac0ull, .iters = 77, .seed = 0x5EED, .a = ALU_A },
					    .pad = 0xA5A5A5A5u, .rec = 0x0000fedcba987640ull };
		const int nd = clock ? 8 : 5;
		uint32_t u[ARIEL_CS_MAX_USER_SGPRS], want[8];
		memcpy(want, &a, sizeof want);
		sgpr_args = ariel_cs_abi_user(&d->abi, &a, (size_t)nd * 4, 0, u) == nd && !memcmp(u, want, (size_t)nd * 4);
	}
	const char *bad = pb->version != ARIEL_ASB_VERSION_2 ? "not a v2 blob" :
			  d->wave32 ? "wave32" :
			  !clock && d->abi.arg_bytes != sizeof(struct alu_args) ? "argument block is not 20 bytes" :
			  clock && d->abi.arg_bytes != sizeof(struct alu_clock_args) ?
				"argument block is not 32 bytes (clock mode: the -DARIEL_CLOCK build)" :
			  clock && (kernarg || !sgpr_args) ? "clock mode: arguments not the 8 dwords in s0..s7" :
			  !kernarg && !sgpr_args ? "arguments neither kernarg nor the 5 dwords in s0..s4" :
			  d->block[0] != ALU_WG || d->block[1] != 1 || d->block[2] != 1 ? "workgroup is not 64x1x1" :
			  !d->tgid_x || d->tgid_y || d->tgid_z ? "workgroup ids other than TGID_X only" :
			  d->tidig_comp_cnt ? "local ids beyond x" : NULL;
	if (bad)
		snprintf(why, n, "%s", bad);
	return !bad;
}

int main(int argc, char **argv)
{
	unsigned groups = 4096, iters = 4096, reps = 20, samples = ~0u;
	bool no_dispatch = false, expect_refusal = false, check_only = false, ts_both = false, clock = false;
	const char *blob_path = NULL, *arith_s = NULL, *clock_csv = NULL;
	double expect_us = 0.0, tol_pct = -1.0;
	/* the workload form (tests/perf/README/workloads.md, "compute on every CU"): off unless one is given */
	const char *csv = NULL, *tele_csv = NULL;
	int cutoff_c = -1;
	static const struct option lo[] = {
		{ "blob", required_argument, 0, 'b' },
		{ "arith", required_argument, 0, 'a' },
		{ "groups", required_argument, 0, 'g' },
		{ "iters", required_argument, 0, 'i' },
		{ "reps", required_argument, 0, 'r' },
		{ "samples", required_argument, 0, 's' },
		{ "no-dispatch", no_argument, 0, 'n' },
		{ "expect-refusal", no_argument, 0, 'R' },
		{ "check-only", no_argument, 0, 'K' },
		{ "expect-us", required_argument, 0, 'E' },
		{ "tolerance", required_argument, 0, 'T' },
		{ "ts", required_argument, 0, 'S' },
		{ "csv", required_argument, 0, 'o' },
		{ "tele-csv", required_argument, 0, 'q' },
		{ "cutoff", required_argument, 0, 'X' },
		{ "clock", no_argument, 0, 'C' },
		{ "clock-csv", required_argument, 0, 'Q' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'b': blob_path = optarg; break;
		case 'a': arith_s = optarg; break;
		case 'g': groups = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'r': reps = (unsigned)strtoul(optarg, NULL, 0); break;
		case 's': samples = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'n': no_dispatch = true; break;
		case 'R': expect_refusal = true; break;
		case 'K': check_only = true; break;
		case 'E': expect_us = strtod(optarg, NULL); break;
		case 'T': tol_pct = strtod(optarg, NULL); break;
		case 'o': csv = optarg; break;
		case 'q': tele_csv = optarg; break;
		case 'X': cutoff_c = atoi(optarg); break;
		case 'C': clock = true; break;
		case 'Q': clock_csv = optarg; break;
		case 'S':
			if (!strcmp(optarg, "both"))
				ts_both = true;
			else if (strcmp(optarg, "flushed")) {
				fprintf(stderr, "[error] --ts flushed|both\n");
				return 1;
			}
			break;
		default:
			printf("usage: %s --blob FILE --arith fused|split [--groups N] [--iters N] [--reps N] "
			       "[--samples N] [--no-dispatch] [--expect-us R --tolerance PCT] [--ts flushed|both]\n"
			       "           [--csv PATH] [--tele-csv PATH] [--cutoff C]   (the workload form)\n"
			       "           [--clock [--clock-csv PATH]]   (the -DARIEL_CLOCK build and its records)\n"
			       "       %s --blob FILE [--clock] (--check-only | --expect-refusal)   (no device, CPU only)\n",
			       argv[0], argv[0]);
			return 1;
		}
	}
	bool dispatching = !check_only && !expect_refusal;
	if (!blob_path || (check_only && expect_refusal) ||
	    (dispatching && (!arith_s || (strcmp(arith_s, "fused") && strcmp(arith_s, "split"))))) {
		fprintf(stderr, "[error] --blob is required; --arith fused|split too unless --check-only or "
				"--expect-refusal (not both)\n");
		return 1;
	}
	if ((expect_us > 0.0) != (tol_pct >= 0.0) || expect_us < 0.0 || tol_pct > 50.0) {
		fprintf(stderr, "[error] --expect-us R (> 0) and --tolerance PCT (0..50) go together\n");
		return 1;
	}
	if (clock_csv && !clock) {
		fprintf(stderr, "[error] --clock-csv needs --clock\n");
		return 1;
	}
	enum alu_arith arith = arith_s && !strcmp(arith_s, "fused") ? ALU_FUSED : ALU_SPLIT;
	if (!groups || groups > (1u << 20) || !iters || !reps || reps > MAX_REPS) {
		fprintf(stderr, "[error] --groups 1..2^20, --iters > 0, --reps 1..%u\n", MAX_REPS);
		return 1;
	}
	uint64_t threads = (uint64_t)groups * ALU_WG;
	if (samples == ~0u)
		samples = threads * iters <= (1u << 24) ? 0 : 1024;     /* 0 = every thread */
	if (samples > threads)
		samples = 0;
	if (clock && (uint64_t)groups * reps > CLK_MAX_ROWS) {
		fprintf(stderr, "[error] --clock: groups x reps <= %u\n", CLK_MAX_ROWS);
		return 1;
	}

	/* --- the blob first: parsed and checked before the device is opened --- */
	static uint32_t blob[16384];            /* 64 KiB, 4-byte aligned for the parser */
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
	bool iface = interface_ok(&pb, clock, err, sizeof err);
	if (iface && clock && clk_kernel_find(pb.name, pb.hdr->code_crc32) != CLK_KERNEL_ALU) {
		/* the interface is shared by S7's clocked kernels; dst and the check here are the ALU kernel's */
		snprintf(err, sizeof err, "clock mode: '%s' with code CRC-32 0x%08x is not the ALU clock kernel "
			 "(%s, code CRC-32 0x%08x, clk_kernels.h): its destination is not sized here", pb.name,
			 pb.hdr->code_crc32, CLK_KERNEL_ALU->name, CLK_KERNEL_ALU->code_crc32);
		iface = false;
	}
	if (expect_refusal) {
		/* control: never dispatches (never opens the device), whatever the check says */
		if (iface) {
			fprintf(stderr, "[ERROR] control: the interface check accepted %s\n", blob_path);
			return 3;
		}
		printf("[ok] control: interface check refused %s%s (%s); nothing dispatched\n", blob_path,
		       clock ? " in clock mode" : "", err);
		return 0;
	}
	if (!iface) {
		fprintf(stderr, "[error] %s is not the ALU kernel's interface: %s; NOT dispatching\n", blob_path, err);
		return 1;
	}
	if (check_only) {
		printf("[ok] %s: the ALU kernel's interface (%s arguments%s)\n", blob_path,
		       pb.desc.abi.user[pb.desc.abi.num_user - 1].kind == ARIEL_CS_USER_KERNARG_PTR ? "kernarg" : "SGPR",
		       clock ? "; clock mode: the 32-byte block in s0..s7" : "");
		return 0;
	}

	int rc = 1;
	const bool workload = csv || tele_csv || cutoff_c >= 0;
	if (workload && cutoff_c < 0)
		cutoff_c = TELE_CUTOFF_C;
	struct tele tl = { 0 };
	struct frame_row *rows = workload ? calloc(reps, sizeof *rows) : NULL;
	bool tripped = false;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	uint64_t *t_cs = calloc(reps, sizeof *t_cs), *t_radv = calloc(reps, sizeof *t_radv);
	double *ratio = calloc(reps, sizeof *ratio);
	int64_t *top_lead = calloc(reps, sizeof *top_lead), *t_extra = calloc(reps, sizeof *t_extra);
	uint64_t *t_tail = calloc(reps, sizeof *t_tail);
	/* clock mode: every record of every repetition, each repetition's c0 / c1, a copy of the records */
	const uint64_t rec_bytes = clock ? (uint64_t)groups * CLK_REC_DW * 4 : 0;
	struct clk_row *crow = clock ? calloc((size_t)groups * reps, sizeof *crow) : NULL;
	uint64_t *c0s = calloc(reps, sizeof *c0s), *c1s = calloc(reps, sizeof *c1s);
	uint32_t *rcopy = clock ? malloc(rec_bytes) : NULL;
	double *qv = clock ? calloc((size_t)groups * reps, sizeof *qv) : NULL;
	if (!t_cs || !t_radv || !t_extra || !ratio || !top_lead || !t_tail || !c0s || !c1s ||
	    (clock && (!crow || !rcopy || !qv)) || ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);

	uint64_t bytes = threads * 4;
	printf("[cfg] %u workgroups x %u threads = %" PRIu64 " threads (%" PRIu64 " waves), %u loop iterations, "
	       "%u repetitions, a = %a, expected arithmetic %s, check %s, timestamps %s%s\n", groups, ALU_WG,
	       threads, threads / 64, iters, reps, ALU_A, arith_s, samples ? "sampled" : "every thread",
	       ts_both ? "both forms (flushed outside, RADV's TOP/BOTTOM inside)" : "flushed",
	       no_dispatch ? "  NO DISPATCH (control)" : "");
	if (clock)
		printf("[cfg] clock mode: one 64-byte record per workgroup (s_memtime / s_memrealtime around the loop), "
		       "GPU counter %u kHz, record CSV %s\n", d.info.gpu_counter_freq, clock_csv ? clock_csv : "none");

	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, bytes + GUARD_BYTES + (2 << 20), true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK,
			      (uint64_t)reps * TS_STRIDE + (clock ? rec_bytes + GUARD_BYTES + (1 << 16) : 0) + (2 << 20), true))
		goto out;

	/* --- load the checked blob (the loader parses it again and recomputes RSRC) --- */
	struct ariel_cs cs;
	if (ariel_cs_load_blob(&cs, &d, &vram, blob, bsz, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused by the loader: %s\n", blob_path, err);
		goto out;
	}
	printf("[blob] %s: '%s', %u bytes of code, %u VGPRs, rsrc1=0x%08x (FLOAT_MODE 0x%02x, %s%s mode) "
	       "rsrc2=0x%08x, arguments %s\n", blob_path, pb.name, cs.code_bytes, pb.hdr->vgprs, cs.rsrc1,
	       (cs.rsrc1 >> 12) & 0xFF, cs.rsrc1 & RSRC1_IEEE_MODE ? "IEEE, " : "",
	       cs.rsrc1 & RSRC1_WGP_MODE ? "WGP" : "CU", cs.rsrc2,
	       cs.abi.user[cs.abi.num_user - 1].kind == ARIEL_CS_USER_KERNARG_PTR ? "through kernarg" : "in s0..s4");

	struct ariel_alloc dst, ts, rec = { 0 };
	if (!ariel_heap_alloc(&vram, bytes + GUARD_BYTES, 1 << 16, &dst) ||
	    !ariel_heap_alloc(&readback, (uint64_t)reps * TS_STRIDE, 256, &ts) ||
	    (clock && !ariel_heap_alloc(&readback, rec_bytes + GUARD_BYTES, 1 << 16, &rec)))
		goto out;
	memset(ts.cpu, 0, ts.size);
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;

	if (workload) {
		char tdev[512];
		if (!rows || tele_find_device(tdev, sizeof tdev) || tele_open(&tl, tdev) <= 0 ||
		    tele_start(&tl, 100, cutoff_c, 36000)) {
			fprintf(stderr, "[error] the workload form needs the telemetry for its %d C cutoff\n", cutoff_c);
			goto out;
		}
		printf("[cfg] workload form: frame CSV %s, telemetry CSV %s, cutoff %d C\n", csv ? csv : "none",
		       tele_csv ? tele_csv : "none", cutoff_c);
	}
	const volatile uint32_t *out = dst.cpu;
	unsigned bad_reps = 0, guard_bad = 0, order_bad = 0;
	uint64_t other_match = 0, other_checked = 0;
	unsigned reps_run = reps;
	unsigned rec_bad_reps = 0, rec_guard_bad = 0, ts_bad = 0;
	uint64_t rec_bad = 0, rec_missing = 0, nq = 0;
	for (unsigned k = 0; k < reps; k++) {
		if (workload && tele_tripped(&tl)) {
			printf("[tele] THERMAL CUTOFF: the edge reached %d C before repetition %u\n", cutoff_c, k);
			tripped = true;
			reps_run = k;
			break;
		}
		if (rows)
			rows[k].frame = k, rows[k].cpu_begin_ns = tele_now_ns();
		uint32_t seed = SEED0 + k;
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		/* ts_pair.h's layout: f0, top, bottom, f1; the flushed form alone uses f0 and f1 */
		uint64_t t = ts.va + (uint64_t)k * TS_STRIDE;
		ariel_cmd_fill(&fr.cb, dst.va, bytes + GUARD_BYTES, MARK, true);
		if (clock) {    /* the records zeroed, their guard marked */
			ariel_cmd_fill(&fr.cb, rec.va, rec_bytes, 0, true);
			ariel_cmd_fill(&fr.cb, rec.va + rec_bytes, GUARD_BYTES, MARK, true);
		}
		ts_flushed(&fr.cb, t);
		if (ts_both && !ariel_cmd_write_timestamp(&fr.cb, t + 8, ARIEL_TS_TOP_OF_PIPE))
			goto out;
		if (!no_dispatch) {
			struct alu_clock_args a = { .base = { .dst = dst.va, .iters = iters, .seed = seed, .a = ALU_A },
						    .pad = 0, .rec = rec.va };
			if (!ariel_frame_dispatch(&fr, &cs, &a, clock ? sizeof a : sizeof a.base, groups, 1, 1))
				goto out;
		}
		if (ts_both && !ariel_cmd_write_timestamp(&fr.cb, t + 16, ARIEL_TS_BOTTOM_OF_PIPE))
			goto out;
		ariel_cmd_cs_partial_flush(&fr.cb);
		ts_flushed(&fr.cb, t + 24);
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (rows)
			rows[k].cpu_submit_ns = tele_now_ns();
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}

		/* results: every thread (--samples 0) or spread samples, the last thread included */
		uint64_t n = samples ? samples : threads;
		uint64_t bad = 0, first = 0;
		uint32_t got0 = 0, want0 = 0;
		for (uint64_t s = 0; s < n; s++) {
			uint32_t i = (uint32_t)(n == threads ? s : (s == n - 1 ? threads - 1 : s * (threads / n)));
			uint32_t want = alu_ref_thread(i, iters, seed, ALU_A, arith, NULL, NULL);
			uint32_t got = out[i];
			if (got != want && !bad++) {
				first = i;
				got0 = got;
				want0 = want;
			}
			if (k == 0) {
				other_checked++;
				other_match += got == alu_ref_thread(i, iters, seed, ALU_A, !arith, NULL, NULL);
			}
		}
		if (bad && !bad_reps++)
			fprintf(no_dispatch ? stdout : stderr, "%s repetition %u: %" PRIu64 " of %" PRIu64
				" checked threads wrong; first thread %" PRIu64 " = 0x%08x (expected 0x%08x)\n",
				no_dispatch ? "[info]" : "[ERROR]", k, bad, n, first, got0, want0);
		uint64_t gbad = 0;
		for (uint64_t w = 0; w < GUARD_BYTES / 4; w++)
			gbad += out[threads + w] != MARK;
		if (gbad && !guard_bad++)
			fprintf(stderr, "[ERROR] repetition %u: %" PRIu64 " guard dwords changed: out-of-bounds write\n",
				k, gbad);
		const volatile uint64_t *tt = (const volatile uint64_t *)((const uint8_t *)ts.cpu + (uint64_t)k * TS_STRIDE);
		struct ts_pair tp = { tt[0], tt[1], tt[2], tt[3] };
		c0s[k] = tp.f0, c1s[k] = tp.f1;         /* the frame CSV's pair (RADV's, below, with --ts both) */
		t_cs[k] = ariel_gpu_ticks_to_ns(&d, tp.f1 - tp.f0);
		if (rows)       /* the frame's GPU interval: the flushed pair around the dispatch */
			rows[k].gpu_begin_ns = ariel_gpu_ticks_to_ns(&d, tp.f0), rows[k].gpu_end_ns = ariel_gpu_ticks_to_ns(&d, tp.f1);
		if (ts_both) {
			const char *why = ts_pair_bad(&tp);
			if (why && !order_bad++)
				fprintf(stderr, "[ERROR] repetition %u: timestamps out of order: %s (f0 %" PRIu64 " top %"
					PRIu64 " bottom %" PRIu64 " f1 %" PRIu64 ")\n", k, why, tp.f0, tp.top, tp.bottom, tp.f1);
			if (!why) {
				t_radv[k] = ariel_gpu_ticks_to_ns(&d, tp.bottom - tp.top);
				if (rows)       /* --ts both: the CSV holds RADV's pair (tools/radv-compare/vkwork's interval) */
					rows[k].gpu_begin_ns = ariel_gpu_ticks_to_ns(&d, tp.top),
					rows[k].gpu_end_ns = ariel_gpu_ticks_to_ns(&d, tp.bottom);
				t_extra[k] = (int64_t)t_cs[k] - (int64_t)t_radv[k];    /* signed: top may precede f0 */
				t_tail[k] = ariel_gpu_ticks_to_ns(&d, tp.f1 - tp.bottom);
				c0s[k] = tp.top, c1s[k] = tp.bottom;
				ratio[k] = t_cs[k] ? (double)t_radv[k] / (double)t_cs[k] : 0.0;
				top_lead[k] = tp.top >= tp.f0 ? (int64_t)ariel_gpu_ticks_to_ns(&d, tp.top - tp.f0)
							      : -(int64_t)ariel_gpu_ticks_to_ns(&d, tp.f0 - tp.top);
			}
		}
		if (clock) {
			uint64_t c0 = c0s[k], c1 = c1s[k];
			if ((!c0 || !c1 || c0 >= c1) && !ts_bad++)
				fprintf(stderr, "[ERROR] repetition %u: timestamps c0 %" PRIu64 " c1 %" PRIu64
					" not written or not in order\n", k, c0, c1);
			memcpy(rcopy, rec.cpu, rec_bytes);
			uint64_t bad_here = 0;
			for (unsigned g = 0; g < groups; g++) {
				const uint32_t *r = rcopy + (size_t)g * CLK_REC_DW;
				struct clk_row *row = &crow[(size_t)k * groups + g];
				*row = (struct clk_row){ .m0 = u64_at(r, 4), .r0 = u64_at(r, 6), .m1 = u64_at(r, 8), .r1 = u64_at(r, 10) };
				const char *why = r[0] != CLK_MAGIC ? "not written (magic)" :
						  r[1] != g ? "wrong workgroup" :
						  r[2] != iters ? "iters not echoed" :
						  r[3] || r[12] || r[13] || r[14] || r[15] ? "pad not zero" :
						  row->m1 <= row->m0 ? "m1 <= m0" :
						  row->r1 <= row->r0 ? "r1 <= r0" : NULL;
				rec_missing += r[0] != CLK_MAGIC;
				if (why) {
					if (!bad_here++ && !no_dispatch)
						fprintf(stderr, "[ERROR] repetition %u record %u: %s (dwords 0x%08x 0x%08x 0x%08x 0x%08x)\n",
							k, g, why, r[0], r[1], r[2], r[3]);
					continue;
				}
				qv[nq++] = (double)(row->m1 - row->m0) / (double)(row->r1 - row->r0);
			}
			rec_bad += bad_here;
			rec_bad_reps += bad_here != 0;
			uint64_t rg = 0;
			const volatile uint32_t *rgw = (const volatile uint32_t *)((const uint8_t *)rec.cpu + rec_bytes);
			for (uint64_t w = 0; w < GUARD_BYTES / 4; w++)
				rg += rgw[w] != MARK;
			if (rg && !rec_guard_bad++)
				fprintf(stderr, "[ERROR] repetition %u: %" PRIu64 " record guard dwords changed: out-of-bounds write\n",
					k, rg);
		}
	}

	if (clock && clock_csv && !no_dispatch) {
		FILE *f = fopen(clock_csv, "w");
		if (!f) {
			perror(clock_csv);
			goto out;
		}
		fprintf(f, "# alu_test clock iters=%u groups=%u counter_khz=%u reps=%u\n", iters, groups,
			d.info.gpu_counter_freq, reps_run);
		fprintf(f, "rep,wg,c0,c1,m0,r0,m1,r1\n");
		for (unsigned k = 0; k < reps_run; k++)
			for (unsigned g = 0; g < groups; g++) {
				const struct clk_row *w = &crow[(size_t)k * groups + g];
				fprintf(f, "%u,%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
					k, g, c0s[k], c1s[k], w->m0, w->r0, w->m1, w->r1);
			}
		if (fclose(f)) {
			perror(clock_csv);
			goto out;
		}
		printf("[csv] %s: %" PRIu64 " rows\n", clock_csv, (uint64_t)groups * reps_run);
	}
	if (clock && !no_dispatch) {
		if (nq) {
			qsort(qv, nq, sizeof *qv, cmp_dbl);
			printf("[clk] (m1 - m0) / (r1 - r0) over %" PRIu64 " records: min %.6f  median %.6f  max %.6f "
			       "(not judged here)\n", nq, qv[0], qv[nq / 2], qv[nq - 1]);
		}
		if (!rec_bad && !rec_guard_bad && !ts_bad)
			printf("[ok] clock records: all %u correct in %u repetitions (m1 > m0, r1 > r0), timestamps in order, "
			       "guard intact\n", groups, reps_run);
		else
			printf("[ERROR] clock records: %" PRIu64 " wrong in %u repetitions, %u repetitions with bad timestamps, "
			       "%u with the record guard changed\n", rec_bad, rec_bad_reps, ts_bad, rec_guard_bad);
	}

	if (workload) {
		tele_stop(&tl);
		struct frame_summary sum;
		if (!frame_summarize(rows, reps_run, &sum)) {
			char nm[64];
			snprintf(nm, sizeof nm, "alu %u x %u", groups, iters);
			frame_print_summary(nm, &sum, expect_us > 0.0 ? "locked (judged by --expect-us below)" : "not judged",
					    tl.rows ? tele_max_edge_mC(&tl) : -1);
		}
		if (csv && frame_csv_write(csv, rows, reps_run))
			printf("[warn] could not write %s\n", csv);
		if (tele_csv && tl.rows && tele_write_csv(&tl, tele_csv))
			printf("[warn] could not write %s\n", tele_csv);
		if (tripped) {
			printf("[stop] %u of %u repetitions run before the cutoff\n", reps_run, reps);
			rc = TELE_EXIT_THERMAL;
			goto out;
		}
	}
	if (ts_both && !order_bad) {
		/* every list sorted on its own: the p50s need not come from one repetition */
		unsigned m = reps - 1, h = (unsigned)(0.5 * m + 0.5);
		qsort(t_radv, reps, sizeof *t_radv, cmp_u64);
		qsort(t_extra, reps, sizeof *t_extra, cmp_i64);
		qsort(ratio, reps, sizeof *ratio, cmp_dbl);
		qsort(top_lead, reps, sizeof *top_lead, cmp_i64);
		qsort(t_tail, reps, sizeof *t_tail, cmp_u64);
		printf("[ts] RADV's form (bottom - top): min %.3f us  p50 %.3f us  max %.3f us\n",
		       t_radv[0] / 1e3, t_radv[h] / 1e3, t_radv[m] / 1e3);
		printf("[ts] the flushing form's extra (f1 - f0 - (bottom - top)): min %+.3f us  p50 %+.3f us  max %+.3f us\n",
		       t_extra[0] / 1e3, t_extra[h] / 1e3, t_extra[m] / 1e3);
		printf("[ts] ratio RADV / flushed in the same repetition: min %.6f  p50 %.6f  max %.6f\n",
		       ratio[0], ratio[h], ratio[m]);
		printf("[ts] top - f0 (not judged; negative = the CP reached top before f0's event retired): "
		       "min %+.3f us  p50 %+.3f us  max %+.3f us\n", top_lead[0] / 1e3, top_lead[h] / 1e3, top_lead[m] / 1e3);
		printf("[ts] f1 - bottom (the end's partial flush + flush + L2 write-back): min %.3f us  p50 %.3f us  "
		       "max %.3f us\n", t_tail[0] / 1e3, t_tail[h] / 1e3, t_tail[m] / 1e3);
	}
	if (ts_both)
		printf("[%s] timestamps: %u of %u repetitions out of order (ts_pair.h)\n", order_bad ? "ERROR" : "ok",
		       order_bad, reps);

	if (no_dispatch) {
		printf("[info] control (no dispatch): %u of %u repetitions show wrong results%s\n", bad_reps, reps,
		       bad_reps == reps ? ": the check detects a missing result" : ": WARNING, the check missed it");
		if (clock) {
			uint64_t all = (uint64_t)reps * groups;
			printf("[info] control (no dispatch): %" PRIu64 " of %" PRIu64 " clock records missing%s\n", rec_missing,
			       all, rec_missing == all ? ": the check detects unwritten records" : ": WARNING, the check missed it");
		}
		rc = bad_reps != reps ? 3 : clock && rec_missing != (uint64_t)reps * groups ? 3 :
		     rec_guard_bad ? 5 : order_bad ? 4 : 0;
		goto out;
	}
	printf("[info] repetition 0: %" PRIu64 " of %" PRIu64 " checked threads also equal the %s reference\n",
	       other_match, other_checked, arith == ALU_FUSED ? "split" : "fused");
	if (!bad_reps && !guard_bad)
		printf("[ok] results bit-exact (%s arithmetic) in all %u repetitions, guard intact\n", arith_s, reps);

	uint64_t mn = pct(t_cs, reps, 0.0), p50 = pct(t_cs, reps, 0.5), mx = t_cs[reps - 1];
	double flop = (double)threads * iters * ALU_FLOP_PER_IT;
	printf("[time] ALU kernel: min %.1f us  p50 %.1f us  max %.1f us  (p50 %.1f GFLOP/s, %u FMA per "
	       "iteration and thread)\n", mn / 1e3, p50 / 1e3, mx / 1e3, p50 ? flop / p50 : 0.0, ALU_FMA_PER_IT);
	rc = guard_bad || rec_guard_bad ? 5 : bad_reps || rec_bad || ts_bad ? 3 : order_bad ? 4 : 0;
	if (expect_us > 0.0) {
		struct calib_result cr = calib_judge(t_cs, reps, expect_us, tol_pct);
		printf("[%s] calibration: %u of %u repetitions outside %.2f %% of R = %.1f us (min %+.3f %%, max %+.3f %%)%s\n",
		       cr.outside ? "ERROR" : "ok", cr.outside, reps, tol_pct, expect_us, cr.min_dev_pct, cr.max_dev_pct,
		       cr.outside ? ": the clock is not in R's state" : ": the clock state is R's");
		if (cr.outside && !rc)
			rc = 6;
	} else
		printf("[time] (clock not judged: no --expect-us; see tests/plans/perf-alu.tests)\n");

out:
	tele_free(&tl);
	free(rows);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	free(t_cs);
	free(t_radv);
	free(t_extra);
	free(ratio);
	free(top_lead);
	free(t_tail);
	free(crow);
	free(c0s);
	free(c1s);
	free(rcopy);
	free(qv);
	printf("[end] exit code %d\n", rc);
	return rc;
}
