// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 2, step 5: which WGP / SIMD ran each wave.
 *
 *   hwid_test --blob tests/compute/hwid_w4_cu.asb [--groups N] [--spin S] [--iters K] [--no-dispatch]
 *
 * The shader (hwid.s) makes every wave write { HW_ID1, HW_ID2, wg, wave|magic,
 * t0, t1 }. The CPU decodes HW_ID1 (field layout: see hwid.s) and checks it
 * against what the kernel reports (drm_amdgpu_info_device). The analysis lives
 * in hwid_analyze.h and is tested with synthetic records by hwid_selftest.
 *
 *   - every record written, with the right workgroup and wave index;
 *   - SE < num_shader_engines, SA < num_shader_arrays_per_engine, and the WGP
 *     active in cu_bitmap[SE][SA]. On GFX10 the kernel harvests whole WGPs: CU
 *     bits 2w and 2w+1 are WGP w (linux gfx_v10_0.c
 *     gfx_v10_0_get_cu_active_bitmap_per_sh(); amdgpu_kms.c copies the bitmap
 *     into dev_info.cu_bitmap);
 *   - all waves of a workgroup on the same WGP (LLVM AMDGPUUsage, "Memory Model
 *     GFX10-GFX11": "The wavefronts for a single work-group are executed in the
 *     same WGP"). A violation means the decode is wrong: exit 4.
 *
 * Reported, not enforced (no source states it):
 *   - HW_ID1 has no CU field inside the WGP. Hypothesis: SIMD_ID 0-1 = CU 0,
 *     2-3 = CU 1. In CU mode all waves of a work-group are in the same CU
 *     (same AMDGPUUsage section), so a CU-mode workgroup that mixes SIMDs
 *     {0,1} and {2,3} refutes it. WGP mode is allowed to mix.
 *   - HW_ID2 (ME/PIPE/QUEUE/VM_ID) values seen.
 *   - How many waves were resident at the same time (t0/t1 from s_memrealtime;
 *     only their order is used).
 *
 * --no-dispatch: control. Skips the dispatch; every record must then be seen
 * as missing (exit 0 if so), proving the check sees unwritten records.
 *
 * Exit codes: 0 ok, 1 setup / blob refused, 2 fence timeout (hang),
 * 3 records missing or wrong, 4 decode contradicts the kernel or the ABI docs,
 * 5 guard corrupted.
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
#include "hwid_analyze.h"

#define GUARD_BYTES     4096u
#define TIMEOUT_NS      3000000000ull
#define MAX_GROUPS      65536u
#define MAX_SPIN        100000u
#define MAX_ITERS       100u

struct hwid_args {
	uint64_t out;
	uint32_t spin;
	uint32_t waves_per_wg;
} __attribute__((packed));
_Static_assert(sizeof(struct hwid_args) == 16, "hwid argument block");

static struct hwid_stats g_st;

int main(int argc, char **argv)
{
	const char *blob_path = NULL;
	unsigned groups = 240, spin = 2000, iters = 3;
	bool no_dispatch = false;
	static const struct option lo[] = {
		{ "blob", required_argument, 0, 'b' },
		{ "groups", required_argument, 0, 'g' },
		{ "spin", required_argument, 0, 's' },
		{ "iters", required_argument, 0, 'i' },
		{ "no-dispatch", no_argument, 0, 'n' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'b': blob_path = optarg; break;
		case 'g': groups = (unsigned)strtoul(optarg, NULL, 0); break;
		case 's': spin = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'n': no_dispatch = true; break;
		default:
			printf("usage: %s --blob FILE [--groups N] [--spin S] [--iters K] [--no-dispatch]\n", argv[0]);
			return 1;
		}
	}
	if (!blob_path || !groups || groups > MAX_GROUPS || spin > MAX_SPIN || !iters || iters > MAX_ITERS) {
		fprintf(stderr, "[error] --blob required; --groups 1..%u, --spin 0..%u, --iters 1..%u\n",
			MAX_GROUPS, MAX_SPIN, MAX_ITERS);
		return 1;
	}

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	uint64_t *ev = NULL;
	struct hwid_rec *copy = NULL;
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
	unsigned active_wgps = 0, odd_pairs = 0;
	for (unsigned se = 0; se < topo.nse; se++) {
		for (unsigned sa = 0; sa < topo.nsa; sa++) {
			uint32_t bm = topo.cu_bitmap[se][sa];
			printf("[topo] SE%u SA%u cu_bitmap 0x%08x  active WGPs:", se, sa, bm);
			for (unsigned w = 0; w < 16; w++) {
				unsigned pair = (bm >> (2 * w)) & 3;
				if (pair == 3) {
					printf(" %u", w);
					active_wgps++;
				} else if (pair) {
					odd_pairs++;
				}
			}
			printf("\n");
		}
	}
	printf("[topo] %u active WGPs = %u CUs (kernel cu_active_number %u)%s\n", active_wgps,
	       2 * active_wgps, d.info.cu_active_number,
	       odd_pairs ? "; WARNING: some WGPs have only one CU bit set" : "");

	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, 2 << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true))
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
	/* The interface this program builds arguments for: hwid.s */
	if (cs.wave32 || cs.abi.num_user != 3 || cs.abi.arg_bytes != sizeof(struct hwid_args) ||
	    cs.block[0] % 64 || cs.block[0] / 64 > 16 || cs.block[1] != 1 || cs.block[2] != 1 ||
	    (cs.rsrc2 & (RSRC2_TGID_X_EN | RSRC2_TGID_Y_EN | RSRC2_TGID_Z_EN)) != RSRC2_TGID_X_EN) {
		fprintf(stderr, "[error] %s is not an hwid.s blob (wave64, Nx64 threads, TGID_X, 16-byte args)\n",
			blob_path);
		goto out;
	}
	unsigned wpg = cs.block[0] / 64;
	bool wgp_mode = cs.rsrc1 & RSRC1_WGP_MODE;
	unsigned nrec = groups * wpg;
	printf("[cfg] %s: %u workgroups x %u waves (wave64), %s mode, spin %u, %u iterations%s\n",
	       blob_path, groups, wpg, wgp_mode ? "WGP" : "CU", spin, iters,
	       no_dispatch ? "  NO DISPATCH (control)" : "");

	uint64_t bytes = (uint64_t)nrec * HWID_REC_BYTES;
	if (ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, bytes + GUARD_BYTES + (2 << 20), true))
		goto out;
	struct ariel_alloc out_mem;
	if (!ariel_heap_alloc(&readback, bytes + GUARD_BYTES, 1 << 16, &out_mem))
		goto out;
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;
	ev = calloc(2 * (size_t)nrec, sizeof *ev);
	copy = calloc(nrec, sizeof *copy);
	if (!ev || !copy)
		goto out;

	unsigned guard_bad = 0;
	for (unsigned k = 0; k < iters; k++) {
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		/* Same sequence as compute_test (validated in step 1): CP DMA marks the records,
		 * then an end-of-pipe L2 write-back (timestamp into its own frame slot), then
		 * the dispatch. */
		struct ariel_alloc ts;
		if (!ariel_frame_alloc(&fr, 8, 8, &ts))
			goto out;
		ariel_cmd_fill(&fr.cb, out_mem.va, bytes + GUARD_BYTES, HWID_MARK, true);
		ariel_cmd_release_mem(&fr.cb, ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS, ARIEL_GCR_RELEASE_WB,
				      RELEASE_MEM_DATA_GPU_CLOCK, ts.va, 0);
		if (!no_dispatch) {
			struct hwid_args a = { .out = out_mem.va, .spin = spin, .waves_per_wg = wpg };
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
		memcpy(copy, out_mem.cpu, bytes);
		hwid_analyze(&topo, copy, groups, wpg, ev, &g_st, no_dispatch ? NULL : stderr);

		uint32_t gw = 0;
		for (unsigned i = 0; i < GUARD_BYTES / 4; i++)
			if (((const uint32_t *)((const uint8_t *)out_mem.cpu + bytes))[i] != HWID_MARK)
				gw++;
		if (gw && !guard_bad++)
			fprintf(stderr, "[ERROR] iteration %u: %u guard dwords changed: out-of-bounds write\n", k, gw);
	}

	if (no_dispatch) {
		printf("[info] control (no dispatch): %u of %u iterations show every record missing (%u of %u)%s\n",
		       g_st.bad_iters, iters, g_st.bad_rec, iters * nrec,
		       g_st.bad_rec == iters * nrec ? ": the check detects unwritten records"
						    : ": WARNING, the check missed it");
		rc = guard_bad ? 5 : g_st.bad_rec == iters * nrec ? 0 : 3;
		goto out;
	}

	/* --- report --- */
	printf("[hwid] %" PRIu64 " waves decoded (%u iterations x %u)\n", g_st.total, iters, nrec);
	unsigned used = 0;
	for (unsigned se = 0; se < topo.nse; se++)
		for (unsigned sa = 0; sa < topo.nsa; sa++)
			for (unsigned w = 0; w < 16; w++) {
				if (!hwid_wgp_active(&topo, se, sa, w))
					continue;
				uint64_t *s = g_st.simd[se][sa][w];
				used += g_st.waves[se][sa][w] != 0;
				printf("[hwid] SE%u SA%u WGP%-2u (WGP_ID %2u) waves %6" PRIu64 "  SIMD0..3 %5" PRIu64 " %5" PRIu64
				       " %5" PRIu64 " %5" PRIu64 "\n", se, sa, w, hwid_wgp_id(&topo, w), g_st.waves[se][sa][w],
				       s[0], s[1], s[2], s[3]);
			}
	printf("[hwid] active WGPs used: %u of %u\n", used, active_wgps);
	hwid_print_outside(&topo, (const uint64_t (*)[2][16])g_st.outside, stdout);
	if (g_st.contradictions)
		printf("[hwid] %u waves not placed on the bitmap, %u of them on an unmapped WGP_ID "
		       "(hwid_analyze.h, hwid_wgp_map_board)\n", g_st.contradictions, g_st.unmapped);
	printf("[hwid] HW_ID2 seen: ME mask 0x%x, PIPE mask 0x%x, QUEUE mask 0x%x, VM_ID mask 0x%x\n",
	       g_st.me, g_st.pipe, g_st.queue, g_st.vmid);
	if (g_st.h1_unknown)
		printf("[info] HW_ID1 bits outside the documented fields were set: 0x%08x\n", g_st.h1_unknown);
	printf("[hwid] at most %u waves resident at the same time (s_memrealtime intervals)%s\n",
	       g_st.overlap_max, g_st.bad_time ? "; WARNING: some t1 < t0" : "");
	if (wpg > 1) {
		printf("[hwid] %u multi-wave workgroups: %u waves outside their workgroup's WGP (must be 0); "
		       "%u workgroups mix SIMDs {0,1} and {2,3}\n",
		       g_st.multi_wave_groups, g_st.span_wgp, g_st.mixed_pairs);
		printf("[hwid] workgroups by SIMD_IDs used:");
		for (unsigned m = 1; m < 16; m++)
			if (g_st.simd_sets[m])
				printf(" {%s%s%s%s} %u", m & 1 ? "0" : "", m & 2 ? "1" : "", m & 4 ? "2" : "",
				       m & 8 ? "3" : "", g_st.simd_sets[m]);
		printf("\n");
		unsigned odd_even = 0;          /* workgroups that used both an even and an odd SIMD_ID */
		for (unsigned m = 1; m < 16; m++)
			if ((m & 0x5) && (m & 0xA))
				odd_even += g_st.simd_sets[m];
		if (!wgp_mode) {
			printf("[hwid] CU mode, hypothesis 'SIMD 0-1 = CU0, 2-3 = CU1': %s\n",
			       g_st.mixed_pairs ? "REFUTED (a CU-mode workgroup used both pairs)"
						: "consistent (no CU-mode workgroup used both pairs)");
			printf("[hwid] CU mode, hypothesis 'CU = SIMD_ID bit 0 (0,2 = CU0; 1,3 = CU1)': %s\n",
			       odd_even ? "REFUTED (a CU-mode workgroup used even and odd SIMD_IDs)"
					: "consistent (every CU-mode workgroup stayed on even or on odd SIMD_IDs)");
		}
		else
			printf("[hwid] WGP mode: workgroups using both SIMD pairs: %u (allowed in WGP mode)\n",
			       g_st.mixed_pairs);
	}
	if (!g_st.bad_rec && !guard_bad && !g_st.contradictions && !g_st.span_wgp)
		printf("[ok] all %u records correct in %u iterations; every wave on a WGP the kernel reports active\n",
		       nrec, iters);
	rc = guard_bad ? 5 : (g_st.contradictions || g_st.span_wgp) ? 4 : g_st.bad_rec ? 3 : 0;

out:
	free(ev);
	free(copy);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
