// SPDX-License-Identifier: MIT
/*
 * Project Ariel - power track S11: per-WGP health test (research/bc250-cu-count/facts.md section 5).
 *
 *   wgp_health_test --blob tests/compute/wgp_health_w4_cu.asb [--waves-per-wgp W] [--iters K]
 *                   [--reps R] [--min-waves N] [--min-simd M]
 *                   [--no-dispatch | --inject | --extra-wgp SE.SA.WGP] [--judge-wgp SE.SA.WGP]
 *
 * Every wave of wgp_health.s runs a fixed workload (VALU float and integer chains, an LDS write
 * and a cross-lane read, a global load and store) and writes each lane's four result words next
 * to the wave's HW_ID1. The CPU computes every answer on its own (wgp_health_analyze.h), places
 * every wave on its (SE, SA, WGP) and judges against the kernel's cu_bitmap
 * (drm_amdgpu_info_device; GFX10 harvests whole WGPs, hwid_analyze.h):
 *
 *   PASS = in every repetition, every WGP of the bitmap ran >= N waves and >= M on each of its
 *          4 SIMDs; no wave outside the bitmap; every header and every result word right.
 *
 * The dispatch is sized from the kernel's own count: active WGPs x W waves (4-wave workgroups),
 * so 24, 36 or 40 CUs need no option. The clock is the caller's: the plan sets it first
 * (gpu-clock-set with tests/perf/clk_pairs/<MHz>.pair, tests/plans/compute-health.tests).
 *
 * Controls (each exits 0 when the judge sees the planted defect, 3 when it does not):
 *   --no-dispatch      no dispatch: every header must be missing (exit 3 of the judge expected)
 *   --inject           one result bit flipped in the CPU's copy of the first repetition, in wave
 *                      0 lane 5's int word: the verdict must be "wrong results" on wave 0's WGP only
 *   --extra-wgp S.A.W  a WGP the kernel does not report added to the judged bitmap: the verdict
 *                      must be coverage failed on that WGP and on no other
 *
 * Not a control:
 *   --judge-wgp S.A.W  a WGP the kernel does not report added to the judged bitmap as a real
 *                      requirement (the ESP switch ARIEL/wgp-test-fail of the bring-up's step 3d,
 *                      os/README/boot-system.md): no wave can reach it, so the normal verdict is
 *                      coverage failed on that WGP, exit 7, its [wgp] line LOW; no [control] line.
 *                      Unlike --extra-wgp, a failure here is the run's failure, never exit 0.
 *
 * Exit codes: 0 PASS (or control seen), 1 setup / blob refused, 2 fence timeout (hang),
 * 3 headers missing or wrong (or a control not seen), 4 a wave on a WGP outside the bitmap,
 * 5 guard corrupted (out-of-bounds write), 6 wrong results, 7 coverage below the rule.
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
#include "wgp_health_analyze.h"

#define GUARD_BYTES     4096u
#define TIMEOUT_NS      3000000000ull
#define MAX_WAVES       65536u
#define MAX_ITERS       65536u
#define MAX_REPS        100u
#define WPG             4u              /* waves per workgroup: wgp_health_w4_cu.json block 256 */

struct wh_args {                        /* wgp_health_w4_cu.json's table: s0 s2 s3 s4 s6 */
	uint64_t hdr;
	uint32_t iters, waves_per_wg;
	uint64_t data, in;
} __attribute__((packed));
_Static_assert(sizeof(struct wh_args) == 32, "wgp_health argument block");

static struct wh_ref g_ref;
static struct wh_stats g_st;

int main(int argc, char **argv)
{
	const char *blob_path = NULL;
	unsigned wpw = 512, iters = 2048, reps = 3;
	struct wh_rules rules = { .min_waves = 64, .min_simd = 8 };
	bool no_dispatch = false, inject = false, extra = false, judge = false;
	unsigned x_se = 0, x_sa = 0, x_wgp = 0, j_se = 0, j_sa = 0, j_wgp = 0;
	static const struct option lo[] = {
		{ "blob", required_argument, 0, 'b' },
		{ "waves-per-wgp", required_argument, 0, 'w' },
		{ "iters", required_argument, 0, 'i' },
		{ "reps", required_argument, 0, 'r' },
		{ "min-waves", required_argument, 0, 'n' },
		{ "min-simd", required_argument, 0, 'm' },
		{ "no-dispatch", no_argument, 0, 'N' },
		{ "inject", no_argument, 0, 'I' },
		{ "extra-wgp", required_argument, 0, 'X' },
		{ "judge-wgp", required_argument, 0, 'J' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'b': blob_path = optarg; break;
		case 'w': wpw = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'r': reps = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'n': rules.min_waves = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'm': rules.min_simd = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'N': no_dispatch = true; break;
		case 'I': inject = true; break;
		case 'X':
			if (sscanf(optarg, "%u.%u.%u", &x_se, &x_sa, &x_wgp) != 3 || x_se > 3 || x_sa > 1 || x_wgp > 15) {
				fprintf(stderr, "[error] --extra-wgp SE.SA.WGP (SE 0..3, SA 0..1, WGP 0..15)\n");
				return 1;
			}
			extra = true;
			break;
		case 'J':
			if (sscanf(optarg, "%u.%u.%u", &j_se, &j_sa, &j_wgp) != 3 || j_se > 3 || j_sa > 1 || j_wgp > 15) {
				fprintf(stderr, "[error] --judge-wgp SE.SA.WGP (SE 0..3, SA 0..1, WGP 0..15)\n");
				return 1;
			}
			judge = true;
			break;
		default:
			printf("usage: %s --blob FILE [--waves-per-wgp W] [--iters K] [--reps R] [--min-waves N] "
			       "[--min-simd M] [--no-dispatch | --inject | --extra-wgp SE.SA.WGP] [--judge-wgp SE.SA.WGP]\n", argv[0]);
			return 1;
		}
	}
	if (!blob_path || !wpw || wpw % WPG || !iters || iters > MAX_ITERS || !reps || reps > MAX_REPS ||
	    no_dispatch + inject + extra > 1 || (judge && (no_dispatch || inject || extra))) {
		fprintf(stderr, "[error] --blob required; --waves-per-wgp a multiple of %u; --iters 1..%u; "
				"--reps 1..%u; at most one control, --judge-wgp with none\n", WPG, MAX_ITERS, MAX_REPS);
		return 1;
	}

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, input = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	struct wh_hdr *hdr = NULL;
	struct wh_lane *data = NULL;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);

	/* --- what the kernel says is there --- */
	struct hwid_topo topo = { .nse = d.info.num_shader_engines, .nsa = d.info.num_shader_arrays_per_engine };
	memcpy(topo.cu_bitmap, d.info.cu_bitmap, sizeof topo.cu_bitmap);
	if (!topo.nse || topo.nse > 4 || !topo.nsa || topo.nsa > 2) {
		fprintf(stderr, "[error] unexpected topology: %u SE x %u SA\n", topo.nse, topo.nsa);
		goto out;
	}
	unsigned active = wh_active_wgps(&topo);
	printf("[topo] kernel: cu_active_number %u, %u WGPs with both CU bits set\n", d.info.cu_active_number, active);
	if (!active || 2 * active != d.info.cu_active_number)
		printf("[info] WARNING: cu_active_number is not 2 x the WGPs in cu_bitmap\n");
	if (!active) {
		fprintf(stderr, "[error] no active WGP in cu_bitmap\n");
		goto out;
	}
	unsigned waves = active * wpw;          /* sized before --extra-wgp / --judge-wgp: the real dispatch */
	if (waves > MAX_WAVES) {
		fprintf(stderr, "[error] %u WGPs x %u waves > %u\n", active, wpw, MAX_WAVES);
		goto out;
	}
	if (extra) {
		if (!wh_add_wgp(&topo, x_se, x_sa, x_wgp)) {
			fprintf(stderr, "[error] --extra-wgp %u.%u.%u: must be an inactive WGP of an existing SA\n",
				x_se, x_sa, x_wgp);
			goto out;
		}
		printf("[cfg] CONTROL: SE%u SA%u WGP%u added to the judged bitmap (no wave can reach it)\n",
		       x_se, x_sa, x_wgp);
	}
	if (judge) {
		if (!wh_add_wgp(&topo, j_se, j_sa, j_wgp)) {
			fprintf(stderr, "[error] --judge-wgp %u.%u.%u: must be an inactive WGP of an existing SA\n",
				j_se, j_sa, j_wgp);
			goto out;
		}
		printf("[cfg] SE%u SA%u WGP%u judged as well (--judge-wgp: no wave can reach it, the run must "
		       "fail on it)\n", j_se, j_sa, j_wgp);
	}
	wh_print_topo(&topo, stdout);

	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, 2 << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &input, "input", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true))
		goto out;

	/* --- the shader --- */
	static uint32_t blob[16384];
	FILE *bf = fopen(blob_path, "rb");
	if (!bf) {
		perror(blob_path);
		goto out;
	}
	size_t bsz = fread(blob, 1, sizeof blob, bf);
	fclose(bf);
	struct ariel_cs cs;
	char err[256] = "";
	if (ariel_cs_load_blob(&cs, &d, &vram, blob, bsz, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused: %s\n", blob_path, err);
		goto out;
	}
	/* The interface this program builds arguments for: wgp_health.s */
	if (cs.wave32 || cs.abi.num_user != 5 || cs.abi.arg_bytes != sizeof(struct wh_args) ||
	    cs.block[0] != 64 * WPG || cs.block[1] != 1 || cs.block[2] != 1 || cs.lds_bytes < WPG * 256 ||
	    (cs.rsrc2 & (RSRC2_TGID_X_EN | RSRC2_TGID_Y_EN | RSRC2_TGID_Z_EN)) != RSRC2_TGID_X_EN) {
		fprintf(stderr, "[error] %s is not a wgp_health.s blob (wave64, 256 threads, TGID_X, 1 KiB LDS, "
				"32-byte args)\n", blob_path);
		goto out;
	}
	unsigned groups = waves / WPG;
	printf("[cfg] %s: %u workgroups x %u waves = %u waves (%u per WGP on average), %s mode, iters %u, "
	       "%u repetitions; rule: >= %u waves per WGP, >= %u per SIMD%s\n", blob_path, groups, WPG, waves,
	       wpw, cs.rsrc1 & RSRC1_WGP_MODE ? "WGP" : "CU", iters, reps, rules.min_waves, rules.min_simd,
	       no_dispatch ? "  NO DISPATCH (control)" : inject ? "  INJECT (control)" : "");

	/* the input table */
	struct ariel_alloc in_mem;
	if (!ariel_heap_alloc(&input, WH_SEEDS * 4, 1 << 16, &in_mem))
		goto out;
	for (uint32_t k = 0; k < WH_SEEDS; k++)
		((uint32_t *)in_mem.cpu)[k] = wh_in_word(k);

	/* headers, then data at the next 64 KiB, then the guard */
	uint64_t hdr_bytes = (uint64_t)waves * WH_HDR_BYTES;
	uint64_t data_off = (hdr_bytes + 0xFFFF) & ~0xFFFFull;
	uint64_t data_bytes = (uint64_t)waves * WH_WAVE_BYTES;
	uint64_t span = data_off + data_bytes;
	if (ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, span + GUARD_BYTES + (2 << 20), true))
		goto out;
	struct ariel_alloc out_mem;
	if (!ariel_heap_alloc(&readback, span + GUARD_BYTES, 1 << 16, &out_mem))
		goto out;
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;
	hdr = malloc(hdr_bytes);
	data = malloc(data_bytes);
	if (!hdr || !data)
		goto out;

	printf("[ref] computing %u seeds x %u iterations on the CPU\n", WH_SEEDS, iters);
	wh_ref_init(&g_ref, iters);

	unsigned guard_bad = 0;
	for (unsigned k = 0; k < reps; k++) {
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		/* hwid_test's sequence: CP DMA marks the records, an end-of-pipe L2 write-back, the dispatch */
		struct ariel_alloc ts;
		if (!ariel_frame_alloc(&fr, 8, 8, &ts))
			goto out;
		if (!ariel_cmd_fill(&fr.cb, out_mem.va, span + GUARD_BYTES, HWID_MARK, true))
			goto out;
		ariel_cmd_release_mem(&fr.cb, ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS, ARIEL_GCR_RELEASE_WB,
				      RELEASE_MEM_DATA_GPU_CLOCK, ts.va, 0);
		if (!no_dispatch) {
			struct wh_args a = { .hdr = out_mem.va, .data = out_mem.va + data_off, .in = in_mem.va,
					     .iters = iters, .waves_per_wg = WPG };
			if (!ariel_frame_dispatch(&fr, &cs, &a, sizeof a, groups, 1, 1))
				goto out;
		}
		ariel_cmd_cs_partial_flush(&fr.cb);
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		memcpy(hdr, out_mem.cpu, hdr_bytes);
		memcpy(data, (const uint8_t *)out_mem.cpu + data_off, data_bytes);
		if (inject && k == 0)
			data[5].i ^= 1u << 7;       /* wave 0, lane 5, int word */
		wh_check(&topo, &g_ref, hdr, data, waves, WPG, &g_st, no_dispatch ? NULL : stderr);

		uint32_t gw = 0;
		const uint32_t *guard = (const uint32_t *)((const uint8_t *)out_mem.cpu + span);
		for (unsigned i = 0; i < GUARD_BYTES / 4; i++)
			gw += guard[i] != HWID_MARK;
		/* the gap between the headers and the data must stay marked too */
		const uint32_t *gap = (const uint32_t *)((const uint8_t *)out_mem.cpu + hdr_bytes);
		for (uint64_t i = 0; i < (data_off - hdr_bytes) / 4; i++)
			gw += gap[i] != HWID_MARK;
		if (gw && !guard_bad++)
			fprintf(stderr, "[ERROR] repetition %u: %u guard dwords changed: out-of-bounds write\n", k, gw);
	}

	int v = wh_verdict(&topo, &g_st, &rules, stdout);
	if (no_dispatch) {
		bool seen = g_st.bad_hdr == (uint64_t)reps * waves && v == WH_HDR;
		printf("[control] no dispatch: %" PRIu64 " of %u headers missing: %s\n", g_st.bad_hdr, reps * waves,
		       seen ? "the judge sees unwritten records" : "NOT SEEN");
		rc = guard_bad ? 5 : seen ? 0 : 3;
	} else if (inject) {
		/* the planted bit must be the only wrong word, on wave 0's WGP */
		bool seen = v == WH_WRONG && g_st.first && g_st.f_wave == 0 && g_st.f_lane == 5 && g_st.f_word == 1 &&
			    g_st.kind[1] == 1 && !g_st.kind[0] && !g_st.kind[2] && !g_st.kind[3] &&
			    g_st.bad_words[g_st.f_se][g_st.f_sa][g_st.f_wgp] == 1;
		printf("[control] inject: %s (SE%u SA%u WGP%u named)\n",
		       seen ? "the judge names the planted wrong word's WGP" : "NOT SEEN", g_st.f_se, g_st.f_sa,
		       g_st.f_wgp);
		rc = guard_bad ? 5 : seen ? 0 : 3;
	} else if (extra) {
		/* the added WGP must be the only LOW one */
		unsigned others = 0;
		for (unsigned se = 0; se < topo.nse; se++)
			for (unsigned sa = 0; sa < topo.nsa; sa++)
				for (unsigned w = 0; w < 16; w++)
					if (hwid_wgp_active(&topo, se, sa, w) && !(se == x_se && sa == x_sa && w == x_wgp))
						others += wh_wgp_low(&g_st, &rules, se, sa, w);
		bool named = g_st.waves[x_se][x_sa][x_wgp] == 0 && wh_wgp_low(&g_st, &rules, x_se, x_sa, x_wgp);
		bool seen = v == WH_COVERAGE && named && !others;
		if (others)
			printf("[control] extra WGP: %u other WGPs LOW as well\n", others);
		printf("[control] extra WGP: %s\n", seen ? "coverage fails on the WGP no wave reached" : "NOT SEEN");
		rc = guard_bad ? 5 : seen ? 0 : 3;
	} else {
		rc = guard_bad ? 5 : v;
	}

out:
	free(hdr);
	free(data);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&input);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
