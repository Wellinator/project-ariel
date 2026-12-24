// SPDX-License-Identifier: MIT
/*
 * Project Ariel - power track, S4: the clock change's latency and whether in-flight work stalls.
 * The design and its pre-registered verdict: research/bc250-power-clock-switch/design.md.
 *
 *   clksw_test --blob tests/perf/clksw_w1.asb --from A (--to B | --no-write [--stall-at S --stall-loops E])
 *              [--groups 2] [--samples N] [--loops L] [--after-ms F] [--settle-ms T] [--reps R]
 *              --out PREFIX [--od-file PATH]
 *   clksw_test --blob FILE --no-dispatch [--groups G] [--samples N] [--reps R]   (control)
 *   clksw_test --blob FILE (--check-only | --expect-refusal)      (no device, CPU only)
 *   clksw_test --od-file PATH --set-only --from A [--settle-ms T]  (the writer alone, no device:
 *                                                                   the offline tests' fake file)
 *
 * Per repetition (the design's steps):
 *   1  the start point A: "vc 0 A 1000", "c", the settle time, then OD_VDDC read back;
 *   2  the epoch brackets: 8 short IBs, each t_a = AMDGPU_INFO_TIMESTAMP, a one-wave dispatch of
 *      clksw.s with N = 1, L = 0, its fence, t_b; the bracket is { t_a, r_e, m_e, t_b } with r_e /
 *      m_e the one sample's s_memrealtime / s_memtime;
 *   3  "vc 0 B 1000" (the kernel stores the pair only);
 *   4  the sampler dispatch, submitted at TSC t_sub; the sample area and a guard are filled with
 *      the marker by the CPU before the submit (with --no-dispatch, after first writing the
 *      marker's complement: the control that the polls never read an earlier repetition's data);
 *   5  the CPU polls (below) until TSC t_sub + F, then t0, write("c"), t1;
 *   6  polls until the fence (t_fence: the TSC when the CPU saw it), then OD_VDDC read back;
 *   7  the epoch brackets again;
 *   8  every record checked, the raw data written to PREFIX-r<k>.bin (k from 0).
 * --no-write skips step 5's write (the no-change control; B = A, t0 = t1 = 0); B = A is the
 * message without a clock change; --stall-at S --stall-loops E (with --no-write) makes the loop
 * after sample S run L + E iterations (the stall detector's control).
 *
 * The polls: TSC t_p0, then wave 0's newest written sample k (scanned forward from the last
 * poll's k while the next slot no longer holds the marker in all four dwords; -1: none), TSC
 * t_p1. One poll every 1 ms (CLOCK_MONOTONIC between them), at most MAX_POLLS recorded.
 *
 * TSC: AMDGPU_INFO_TIMESTAMP (0x05, include/uapi/drm/amdgpu_drm.h) through libdrm
 * amdgpu_query_info(); the kernel (amdgpu_kms.c amdgpu_info_ioctl) returns
 * amdgpu_gfx_get_gpu_clock_counter(), on GC 10.1.3 SMUIO GOLDEN_TSC_COUNT_UPPER/LOWER_Cyan_Skillfish,
 * "100MHz" by gfx_v10_0.c's comment: F (ms) is turned into TSC ticks with that 100 MHz (F is a
 * delay only; no judged number depends on it). The SDK exposes no TSC query: libdrm directly.
 *
 * The clock write: pp_od_clk_voltage found from the render node (fstat on the device fd:
 * /sys/dev/char/MAJ:MIN/device/pp_od_clk_voltage), or --od-file (the offline tests' fake file).
 * Each write opens the file O_WRONLY (no O_TRUNC, no O_APPEND: sysfs stores ignore the offset;
 * a regular fake file then shows both writes at offset 0) and writes "vc 0 <MHZ> 1000\n" or
 * "c\n", the two writes of gpu-clock-set (os/br2-external/board/arielos/rootfs-overlay/usr/lib/
 * arielos/gpu-clock-set; the kernel's side: v6.18 cyan_skillfish_ppt.c
 * cyan_skillfish_od_edit_dpm_table). Refused before anything is written or opened: any clock
 * that is not a plain integer in 1000-2000, any voltage argument (the voltage is the constant
 * 1000 mV; no option sets it), any positional argument. A failed write: exit 1, no retry, no
 * other value. OD_VDDC ("OD_VDDC:" then "0: <mV>mV", cyan_skillfish_print_clk_levels) is read
 * back after each "c", never while the sampler runs.
 *
 * The raw file, little-endian (the design's table):
 *   0    20 x u32: magic 0x31575343, version 1, A, B, flags (bit 0 no-write, bit 1 stall
 *        control), N, L, waves, S, E, F (ms), settle (ms), brackets count, polls count,
 *        OD_VDDC after step 1's c (mV), OD_VDDC after step 5's c (mV, 0 when no write), the
 *        marker, 0, 0, 0
 *   80   4 x u64: t_sub, t0, t1, t_fence (TSC; t0 = t1 = 0 when no write)
 *   112  brackets count x { u64 t_a, u64 r_e, u64 m_e, u64 t_b } (the first half before the
 *        sampler, the second after)
 *   then polls count x { u64 t_p0, i64 k, u64 t_p1 }
 *   then waves x ( the 64-byte header as written by the shader, then N x { u64 m, u64 r } )
 *
 * Exit codes: 0 ok, 1 setup / interface / refused / a clock write or read-back failed, 2 fence
 * timeout (no file for that repetition, the case ends), 3 records missing or wrong (the file is
 * still written; or the no-dispatch control missed it), 5 guard changed (no file, the case ends).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"

#include "clksw_common.h"
#include "clksw_sampler.h"

static void usage(const char *p)
{
	printf("usage: %s --blob FILE --from MHZ (--to MHZ | --no-write [--stall-at S --stall-loops E])\n"
	       "          [--groups G] [--samples N] [--loops L] [--after-ms F] [--settle-ms T] [--reps R]\n"
	       "          --out PREFIX [--od-file PATH]\n"
	       "       %s --blob FILE --no-dispatch [--groups G] [--samples N] [--reps R]\n"
	       "       %s --blob FILE (--check-only | --expect-refusal)\n"
	       "       %s --od-file PATH --set-only --from MHZ [--settle-ms T]\n"
	       "MHZ: an integer in %u-%u; the voltage is always %u mV (no option sets it)\n",
	       p, p, p, p, MHZ_MIN, MHZ_MAX, VOLT_MV);
}

#define REFUSE(...) do { fprintf(stderr, "[error] refused: " __VA_ARGS__); fputc('\n', stderr); \
			 printf("[end] exit code 1\n"); return 1; } while (0)

int main(int argc, char **argv)
{
	const char *blob_path = NULL, *prefix = NULL, *od_file = NULL;
	unsigned from = 0, to = 0;
	uint32_t groups = 2, n = 131072, loops = 400, after_ms = 100, settle_ms = 500, reps = 5;
	uint32_t stall_at = STALL_NONE, stall_loops = 0;
	bool have_from = false, have_to = false, have_sa = false, have_sl = false;
	bool no_write = false, no_dispatch = false, check_only = false, expect_refusal = false, set_only = false;
	static const struct option lo[] = {
		{ "blob", required_argument, 0, 'b' },
		{ "from", required_argument, 0, 'A' },
		{ "to", required_argument, 0, 'B' },
		{ "groups", required_argument, 0, 'g' },
		{ "samples", required_argument, 0, 'N' },
		{ "loops", required_argument, 0, 'L' },
		{ "stall-at", required_argument, 0, 'S' },
		{ "stall-loops", required_argument, 0, 'E' },
		{ "after-ms", required_argument, 0, 'F' },
		{ "settle-ms", required_argument, 0, 'T' },
		{ "reps", required_argument, 0, 'r' },
		{ "out", required_argument, 0, 'o' },
		{ "od-file", required_argument, 0, 'f' },
		{ "no-write", no_argument, 0, 'w' },
		{ "no-dispatch", no_argument, 0, 'n' },
		{ "check-only", no_argument, 0, 'K' },
		{ "expect-refusal", no_argument, 0, 'R' },
		{ "set-only", no_argument, 0, 'O' },
		/* a voltage, in any spelling: always refused (the voltage is the constant VOLT_MV) */
		{ "voltage", optional_argument, 0, 'V' },
		{ "volt", optional_argument, 0, 'V' },
		{ "vddc", optional_argument, 0, 'V' },
		{ "mv", optional_argument, 0, 'V' },
		{ 0, 0, 0, 0 },
	};
	int c;
	opterr = 0;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'b': blob_path = optarg; break;
		case 'A':
			if (!parse_mhz(optarg, &from))
				REFUSE("--from '%s' is not an integer clock in %u-%u MHz; nothing written", optarg, MHZ_MIN, MHZ_MAX);
			have_from = true;
			break;
		case 'B':
			if (!parse_mhz(optarg, &to))
				REFUSE("--to '%s' is not an integer clock in %u-%u MHz; nothing written", optarg, MHZ_MIN, MHZ_MAX);
			have_to = true;
			break;
		case 'V':
			REFUSE("a voltage argument; the voltage is always %u mV and no option sets it; nothing written", VOLT_MV);
		case 'g': case 'N': case 'L': case 'S': case 'E': case 'F': case 'T': case 'r': {
			uint32_t v;
			if (!parse_u32(optarg, &v))
				REFUSE("'%s' is not a plain integer; nothing written", optarg);
			switch (c) {
			case 'g': groups = v; break;
			case 'N': n = v; break;
			case 'L': loops = v; break;
			case 'S': stall_at = v; have_sa = true; break;
			case 'E': stall_loops = v; have_sl = true; break;
			case 'F': after_ms = v; break;
			case 'T': settle_ms = v; break;
			default: reps = v; break;
			}
			break;
		}
		case 'o': prefix = optarg; break;
		case 'f': od_file = optarg; break;
		case 'w': no_write = true; break;
		case 'n': no_dispatch = true; break;
		case 'K': check_only = true; break;
		case 'R': expect_refusal = true; break;
		case 'O': set_only = true; break;
		default:
			usage(argv[0]);
			REFUSE("unknown or incomplete argument '%s'; nothing written", argv[optind - 1]);
		}
	}
	if (optind < argc)
		REFUSE("positional argument '%s' (a voltage is never an argument); nothing written", argv[optind]);

	/* --- the modes and the parameters, all before anything is opened or written --- */
	const bool stall = have_sa || have_sl;
	if (set_only) {
		if (!od_file || !have_from || blob_path || have_to || no_write || no_dispatch || check_only ||
		    expect_refusal || stall || prefix)
			REFUSE("--set-only takes --od-file and --from only (and --settle-ms)");
	} else if (check_only || expect_refusal) {
		if (!blob_path || (check_only && expect_refusal))
			REFUSE("--check-only / --expect-refusal need --blob, not together");
	} else if (no_dispatch) {
		if (!blob_path || have_from || have_to || no_write || stall || prefix)
			REFUSE("--no-dispatch writes no clock and no file: no --from, --to, --no-write, stall or --out");
	} else {
		if (!blob_path || !have_from || !prefix)
			REFUSE("--blob, --from and --out are required");
		if (no_write == have_to)
			REFUSE("exactly one of --to and --no-write (with --no-write B = A)");
		if (stall && (!no_write || !have_sa || !have_sl || stall_at == STALL_NONE))
			REFUSE("the stall control is --no-write with both --stall-at and --stall-loops");
	}
	if (!groups || groups > MAX_GROUPS || !n || n > MAX_SAMPLES || loops > MAX_LOOPS ||
	    stall_loops > MAX_STALL_LOOPS || !reps || reps > MAX_REPS || !after_ms || after_ms > 2000 ||
	    settle_ms > 5000 || (stall && (uint64_t)stall_at + 1 >= n))
		REFUSE("--groups 1..%u, --samples 1..%u, --loops 0..%u, --stall-loops 0..%u, --reps 1..%u, "
		       "--after-ms 1..2000, --settle-ms 0..5000, --stall-at S with S + 1 < N",
		       MAX_GROUPS, MAX_SAMPLES, MAX_LOOPS, MAX_STALL_LOOPS, MAX_REPS);
	const uint64_t est = ((uint64_t)n * (loops + 8) + stall_loops) * CYC_PER_ITER;
	if (est > MAX_EST_CYCLES)
		REFUSE("the dispatch would take about %.2f s at %u MHz (S3's %llu cycles per iteration); at most %.1f s",
		       est / (MHZ_MIN * 1e6), MHZ_MIN, CYC_PER_ITER, MAX_EST_CYCLES / (MHZ_MIN * 1e6));
	if (no_write)
		to = from;

	/* --- the writer alone (the offline tests): step 1 on the given file --- */
	if (set_only) {
		uint32_t mv;
		if (od_write_pair(od_file, from) || od_write(od_file, "c\n"))
			return printf("[end] exit code 1\n"), 1;
		sleep_ms(settle_ms);
		if (od_read_vddc(od_file, &mv))
			return printf("[end] exit code 1\n"), 1;
		printf("[ok] %s: vc 0 %u %u, c; read back OD_VDDC %u mV\n[end] exit code 0\n", od_file, from, VOLT_MV, mv);
		return 0;
	}

	/* --- the blob: parsed and checked before the device is opened --- */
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
		fprintf(stderr, "[error] %s is not clksw.s's interface: %s; NOT dispatching\n", blob_path, err);
		return 1;
	}
	if (check_only) {
		printf("[ok] %s: clksw.s's interface ('%s', 24-byte block in s0..s5, 64x1x1, CU mode)\n",
		       blob_path, pb.name);
		return 0;
	}

	int rc = 1;
	bool bad_any = false;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	const uint64_t wave_bytes = SW_HDR_BYTES + (uint64_t)SW_SAMPLE_BYTES * n;
	const uint64_t bytes = wave_bytes * groups;
	const uint64_t f_ticks = (uint64_t)after_ms * TSC_TICKS_PER_MS;
	uint32_t *copy = malloc(bytes);
	struct poll *polls = calloc(MAX_POLLS, sizeof *polls);
	char od_path[96] = "";
	if (!copy || !polls || ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	if (!no_dispatch) {
		if (od_file) {
			snprintf(od_path, sizeof od_path, "%s", od_file);
		} else {
			struct stat st;
			if (fstat(d.fd, &st) || !S_ISCHR(st.st_mode)) {
				fprintf(stderr, "[error] fstat of %s: not a character device\n", d.node);
				goto out;
			}
			snprintf(od_path, sizeof od_path, "/sys/dev/char/%u:%u/device/pp_od_clk_voltage",
				 major(st.st_rdev), minor(st.st_rdev));
		}
		printf("[cfg] clock file %s\n", od_path);
	}
	printf("[cfg] %s: %u workgroups x 1 wave, N %u, L %u, %s, A %u B %u MHz at %u mV, F %u ms, settle %u ms, "
	       "%u repetitions%s%s\n", blob_path, groups, n, loops,
	       stall ? "stall control" : "no stall", from, to, VOLT_MV, after_ms, settle_ms, reps,
	       no_write ? "  NO WRITE (control)" : "", no_dispatch ? "  NO DISPATCH (control)" : "");
	if (stall)
		printf("[cfg] stall: the loop after sample %u runs %u + %u iterations\n", stall_at, loops, stall_loops);

	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, 2 << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, bytes + GUARD_BYTES + (4 << 20), true))
		goto out;
	struct ariel_cs cs;
	if (ariel_cs_load_blob(&cs, &d, &vram, blob, bsz, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused by the loader: %s\n", blob_path, err);
		goto out;
	}
	struct ariel_alloc out_mem;
	struct ctx cx = { .d = &d, .ring = &ring, .cs = &cs, .no_dispatch = no_dispatch };
	if (!ariel_heap_alloc(&readback, bytes + GUARD_BYTES, 1 << 16, &out_mem) ||
	    !ariel_heap_alloc(&readback, SW_HDR_BYTES + SW_SAMPLE_BYTES + GUARD_BYTES, 256, &cx.br))
		goto out;
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;

	uint64_t nd_written = 0, nd_all = 0, nd_seen = 0, nd_nopoll = 0;
	for (unsigned k = 0; k < reps; k++) {
		uint32_t vddc1 = 0, vddc2 = 0;
		uint64_t t_sub = 0, t0 = 0, t1 = 0, t_fence = 0;
		struct bracket br[2 * BRACKETS_SIDE];
		bool rep_bad = false;
		unsigned npolls = 0, seen = 0;

		/* 1. the start point A */
		if (!no_dispatch) {
			if (od_write_pair(od_path, from) || od_write(od_path, "c\n"))
				goto out;
			sleep_ms(settle_ms);
			if (od_read_vddc(od_path, &vddc1))
				goto out;
		}
		/* 2. the epoch brackets before */
		for (unsigned i = 0; i < BRACKETS_SIDE; i++) {
			bool ok, sn;
			int r = bracket(&cx, &br[i], &ok, &sn);
			if (r) {
				rc = r > 0 ? r : 1;
				goto out;
			}
			rep_bad |= !ok;
			nd_written += sn;
			nd_all++;
		}
		/* 3. B stored */
		if (!no_dispatch && od_write_pair(od_path, to))
			goto out;
		/* 4. the sampler */
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		/* The marker, written by the CPU before the submit. A fill inside the IB (CP DMA) runs
		 * after the first polls, which then read the previous repetition's samples (or a former
		 * owner's data) as written: S4 run 1, 2026-11-26, every poll "saw" a sample at once. The
		 * no-dispatch control writes the complement first, so a fill that came after the polls
		 * would show as a poll that saw a sample (exit 3). */
		{
			volatile uint32_t *a = (volatile uint32_t *)out_mem.cpu;
			const size_t dw = (bytes + GUARD_BYTES) / 4;
			if (no_dispatch)
				for (size_t i = 0; i < dw; i++)
					a[i] = ~SW_MARK;
			for (size_t i = 0; i < dw; i++)
				a[i] = SW_MARK;
			__atomic_thread_fence(__ATOMIC_SEQ_CST);
			__builtin_ia32_sfence();
		}
		if (!no_dispatch) {
			struct sw_args a = { .out = out_mem.va, .n = n, .loops = loops, .stall_at = stall_at,
					     .stall_loops = stall_loops };
			if (!ariel_frame_dispatch(&fr, &cs, &a, sizeof a, groups, 1, 1))
				goto out;
		}
		ariel_cmd_cs_partial_flush(&fr.cb);
		if (tsc(&d, &t_sub) || ariel_ring_submit(&ring, &fr))
			goto out;
		/* 5, 6. polls, the write at t_sub + F, polls until the fence */
		const volatile uint32_t *w0 = (const volatile uint32_t *)((const uint8_t *)out_mem.cpu + SW_HDR_BYTES);
		const uint64_t start = ariel_now_ns();
		int64_t kk = -1;
		bool wrote = false, write_due = !no_dispatch && !no_write;
		/* The fence is not checked before the first poll, so every repetition makes at least one
		 * poll: the no-dispatch control's IB (a partial flush only) could signal before the first
		 * iteration and leave a repetition with no poll (S4 runs with amendment 4, 2026-11-27,
		 * sw-no-dispatch rep 1: exit 3). The first iteration is right after the submit, long
		 * before t_sub + F, so it never writes. */
		for (;;) {
			uint64_t now = ariel_now_ns();
			if (npolls && ariel_ring_frame_done(&ring, &fr)) {
				if (tsc(&d, &t_fence))
					goto out;
				break;
			}
			if (now - start > TIMEOUT_NS) {
				fprintf(stderr, "[ERROR] repetition %u: the sampler's fence did not signal in %.0f ms (GPU hang?)\n",
					k, TIMEOUT_NS / 1e6);
				rc = 2;
				goto out;
			}
			struct poll p;
			if (tsc(&d, &p.t_p0))
				goto out;
			while (kk + 1 < (int64_t)n) {
				const volatile uint32_t *x = w0 + 4 * (size_t)(kk + 1);
				if (x[0] == SW_MARK && x[1] == SW_MARK && x[2] == SW_MARK && x[3] == SW_MARK)
					break;
				kk++;
			}
			p.k = kk;
			if (tsc(&d, &p.t_p1))
				goto out;
			if (npolls < MAX_POLLS)
				polls[npolls++] = p;
			seen += p.k >= 0;
			if (write_due && p.t_p1 >= t_sub + f_ticks) {
				write_due = false;
				int fd = open(od_path, O_WRONLY | O_CLOEXEC);
				if (fd < 0) {
					fprintf(stderr, "[error] open %s: %s; nothing written\n", od_path, strerror(errno));
					ariel_ring_drain(&ring, TIMEOUT_NS);
					goto out;
				}
				if (tsc(&d, &t0)) {
					close(fd);
					goto out;
				}
				ssize_t wr = write(fd, "c\n", 2);
				int e = errno;
				if (tsc(&d, &t1)) {
					close(fd);
					goto out;
				}
				close(fd);
				if (wr != 2) {
					fprintf(stderr, "[error] write 'c' to %s failed (%s); nothing else written\n", od_path,
						wr < 0 ? strerror(e) : "short write");
					ariel_ring_drain(&ring, TIMEOUT_NS);
					goto out;
				}
				wrote = true;
			}
			while (ariel_now_ns() - now < POLL_NS)
				__builtin_ia32_pause();
		}
		if (write_due) {
			fprintf(stderr, "[ERROR] repetition %u: the sampler ended before t_sub + F: no write took place\n", k);
			rep_bad = true;
		}
		if (wrote && od_read_vddc(od_path, &vddc2))
			goto out;
		/* the sampler's data, its guard */
		memcpy(copy, out_mem.cpu, bytes);
		const volatile uint32_t *g = (const volatile uint32_t *)((const uint8_t *)out_mem.cpu + bytes);
		for (unsigned i = 0; i < GUARD_BYTES / 4; i++)
			if (g[i] != SW_MARK) {
				fprintf(stderr, "[ERROR] repetition %u: guard dword %u changed: out-of-bounds write\n", k, i);
				rc = 5;
				goto out;
			}
		/* 7. the epoch brackets after */
		for (unsigned i = BRACKETS_SIDE; i < 2 * BRACKETS_SIDE; i++) {
			bool ok, sn;
			int r = bracket(&cx, &br[i], &ok, &sn);
			if (r) {
				rc = r > 0 ? r : 1;
				goto out;
			}
			rep_bad |= !ok;
			nd_written += sn;
			nd_all++;
		}
		/* 8. the checks */
		for (unsigned wv = 0; wv < groups; wv++) {
			uint64_t written = 0;
			uint32_t at;
			const uint32_t *w = copy + wv * (wave_bytes / 4);
			const char *why = check_wave(w, wv, n, loops, stall_at, stall_loops, &written, &at);
			nd_written += written;
			nd_all += 1 + n;
			if (why) {
				rep_bad = true;
				if (!no_dispatch)
					fprintf(stderr, "[ERROR] repetition %u wave %u: %s (sample %u)\n", k, wv, why, at);
			}
		}
		if (no_dispatch) {
			printf("[rep %u] no dispatch: %u polls, %u saw a sample\n", k, npolls, seen);
			nd_seen += seen;
			nd_nopoll += npolls == 0;
			continue;
		}
		bad_any |= rep_bad;
		/* the raw file (the OD_VDDC values are recorded here and judged on the PC) */
		uint32_t hdr[FILE_HDR_DW] = {
			FILE_MAGIC, FILE_VERSION, from, to, (no_write ? FLAG_NO_WRITE : 0) | (stall ? FLAG_STALL : 0),
			n, loops, groups, stall_at, stall_loops, after_ms, settle_ms, 2 * BRACKETS_SIDE, npolls,
			vddc1, vddc2, SW_MARK, 0, 0, 0,
		};
		uint64_t ts[4] = { t_sub, wrote ? t0 : 0, wrote ? t1 : 0, t_fence };
		char path[4096];
		snprintf(path, sizeof path, "%s-r%u.bin", prefix, k);
		FILE *f = fopen(path, "wb");
		if (!f || fwrite(hdr, sizeof hdr, 1, f) != 1 || fwrite(ts, sizeof ts, 1, f) != 1 ||
		    fwrite(br, sizeof br, 1, f) != 1 || (npolls && fwrite(polls, sizeof *polls, npolls, f) != npolls) ||
		    fwrite(copy, 1, bytes, f) != bytes || fclose(f)) {
			perror(path);
			goto out;
		}
		/* printed, not judged */
		const uint32_t *s0 = copy + SW_HDR_DW;
		uint32_t q4 = n / 4;
		double qa = 0, qb = 0;
		if (q4 >= 1 && !rep_bad) {
			qa = (double)(u64_at(s0, 4 * q4) - u64_at(s0, 0)) / (double)(u64_at(s0, 4 * q4 + 2) - u64_at(s0, 2));
			qb = (double)(u64_at(s0, 4 * (n - 1)) - u64_at(s0, 4 * (n - 1 - q4))) /
			     (double)(u64_at(s0, 4 * (n - 1) + 2) - u64_at(s0, 4 * (n - 1 - q4) + 2));
		}
		printf("[rep %u] %s: OD_VDDC %u / %u mV; polls %u (%u saw a sample); write t1 - t0 %.2f us, "
		       "at t_sub + %.2f ms; fence at t_sub + %.2f ms; wave 0 dm/dr first quarter %.4f, last %.4f; "
		       "HW_ID1 0x%08x 0x%08x%s\n", k, path, vddc1, vddc2, npolls, seen,
		       wrote ? (t1 - t0) / 100.0 : 0.0, wrote ? (t0 - t_sub) / 1e5 : 0.0, (t_fence - t_sub) / 1e5, qa, qb,
		       copy[1], groups > 1 ? copy[wave_bytes / 4 + 1] : 0, rep_bad ? "  RECORDS WRONG" : "");
	}

	if (no_dispatch) {
		printf("[info] control (no dispatch): %" PRIu64 " of %" PRIu64 " records seen written%s\n", nd_written, nd_all,
		       nd_written ? ": WARNING, the check missed it" : ": the check detects unwritten records");
		printf("[info] control (no dispatch): %" PRIu64 " polls saw a sample%s\n", nd_seen,
		       nd_seen ? ": WARNING, the polls read data this dispatch did not write" :
				 ": the marker was in place before the first poll");
		if (nd_nopoll)
			printf("[info] control (no dispatch): %" PRIu64 " repetitions made no poll: WARNING, the poll check saw nothing\n", nd_nopoll);
		rc = nd_written || nd_seen || nd_nopoll ? 3 : 0;
		goto out;
	}
	if (!bad_any)
		printf("[ok] all records correct in %u repetitions (brackets, headers, every sample written, m and r "
		       "increasing), guards intact\n", reps);
	rc = bad_any ? 3 : 0;

out:
	free(copy);
	free(polls);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
