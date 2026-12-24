// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 2, step 1: first compute dispatch, hand-written ISA.
 *
 * The shader (fill.s, assembled offline by llvm-mc for gfx1013) stores one
 * dword per thread. Per iteration, one IB:
 *   1. CP DMA marks the destination, a 64 KiB guard after it, and a second
 *      buffer with MARK;
 *   2. timestamp, compute fill of the destination with V_k, CS_PARTIAL_FLUSH,
 *      timestamp;
 *   3. CP DMA fill of the second buffer with V_k, timestamp; fence.
 * V_k changes every iteration, so a result left over from an earlier one is caught.
 *
 * Checks: destination == V_k (full check on the first and last iteration,
 * 4096 spread samples on the others), guard still MARK, second buffer == V_k.
 * Times: compute fill vs CP DMA fill of the same size (GPU timestamps, each
 * taken after an L2 write-back so the intervals include getting data to memory).
 *
 * --blob FILE: load the shader from an .asb blob (step 2) instead of the embedded
 * array. Safety lock: the blob-loaded shader must match the embedded step 1
 * shader exactly (code in the heap, RSRC1/2/3, limits, CU masks, workgroup);
 * otherwise nothing is dispatched (exit 1).
 * --expect-lock: control for that lock. Never dispatches; passes (exit 0) only if
 * the lock refuses the given (valid but different) blob.
 *
 * Step 4: a v2 blob carries a user-SGPR table; the shader then gets its
 * arguments through ariel_frame_dispatch() from one argument block
 * { u64 dst; u32 value; } (in SGPRs for the hand-written fill, in frame memory
 * behind s[4:5] for the LLVM fill). For the hand-written v2 blob the lock also
 * requires the table to produce exactly step 1's raw user dwords.
 * --compiled: replaces the identity lock for compiler-made code (fill_cl.asb).
 * The blob must then be a v2 fill with the same interface as step 1: wave64,
 * 64x1x1 workgroups, TGID_X only, the 12-byte argument block. First dispatch of
 * compiler-made code: only with physical access to the board (tests/plans/compute-llvm.tests).
 *
 * --no-dispatch: control. Skips the dispatch; the check MUST then fail
 * (reported as info, exit 0), proving it can see a missing shader write.
 *
 * Exit codes: 0 ok, 1 setup, 2 fence timeout (hang), 3 destination wrong,
 * 5 guard corrupted (the shader wrote out of bounds).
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

#include "fill_bin.h"

#define MARK            0x6A6A6A6Au
#define GUARD_BYTES     (64u << 10)
#define TIMEOUT_NS      3000000000ull
#define MAX_ITERS       1000u
#define WG_THREADS      64u          /* fill.s: one wave64 per workgroup */
#define SAMPLES         4096u

/* The argument block every fill takes (tests/compute/fill.json, fill_cl.cl). */
struct fill_args {
	uint64_t dst;
	uint32_t value;
} __attribute__((packed));
_Static_assert(sizeof(struct fill_args) == 12, "fill argument block");

/* Timestamp taken after an end-of-pipe L2 write-back: every interval starts with
 * no dirty L2 lines from earlier work and ends with its writes in memory, so
 * write-back cost is charged to the work that caused it. */
static void ts_flushed(struct ariel_cmdbuf *cb, uint64_t addr)
{
	ariel_cmd_release_mem(cb, ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS, ARIEL_GCR_RELEASE_WB,
			      RELEASE_MEM_DATA_GPU_CLOCK, addr, 0);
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

/* Counts dwords != want; 'step' > 1 checks a spread subset. */
static uint64_t check(const volatile uint32_t *p, uint64_t ndw, uint64_t step, uint32_t want,
		      uint64_t *first, uint32_t *got)
{
	uint64_t bad = 0;
	for (uint64_t i = 0; i < ndw; i += step) {
		uint32_t v = p[i];
		if (v != want) {
			if (!bad) {
				*first = i;
				*got = v;
			}
			bad++;
		}
	}
	return bad;
}

int main(int argc, char **argv)
{
	unsigned kib = 4096, iters = 20;
	bool gtt = false, no_dispatch = false;
	const char *blob_path = NULL;
	bool expect_lock = false, compiled = false;
	static const struct option lo[] = {
		{ "compiled", no_argument, 0, 'C' },
		{ "kib", required_argument, 0, 'k' },
		{ "iters", required_argument, 0, 'i' },
		{ "gtt", no_argument, 0, 'g' },
		{ "no-dispatch", no_argument, 0, 'n' },
		{ "blob", required_argument, 0, 'b' },
		{ "expect-lock", no_argument, 0, 'L' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'k': kib = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'g': gtt = true; break;
		case 'n': no_dispatch = true; break;
		case 'b': blob_path = optarg; break;
		case 'L': expect_lock = true; break;
		case 'C': compiled = true; break;
		default:
			printf("usage: %s [--kib N] [--iters N] [--gtt] [--no-dispatch] "
			       "[--blob FILE [--expect-lock | --compiled]]\n", argv[0]);
			return 1;
		}
	}
	if (compiled && (!blob_path || expect_lock)) {
		fprintf(stderr, "[error] --compiled needs --blob and excludes --expect-lock\n");
		return 1;
	}
	if (expect_lock && !blob_path) {
		fprintf(stderr, "[error] --expect-lock needs --blob\n");
		return 1;
	}
	if (!kib || !iters || iters > MAX_ITERS) {
		fprintf(stderr, "[error] --kib > 0, --iters 1..%u\n", MAX_ITERS);
		return 1;
	}

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	uint64_t *t_cs = calloc(iters, sizeof *t_cs), *t_dma = calloc(iters, sizeof *t_dma);
	if (!t_cs || !t_dma || ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);

	uint64_t bytes = (uint64_t)kib << 10;
	uint64_t wgs = bytes / (WG_THREADS * 4);
	printf("[cfg] fill %u KiB = %" PRIu64 " workgroups x %u threads, destination in %s, %u iterations%s\n",
	       kib, wgs, WG_THREADS, gtt ? "cached GTT" : "VRAM", iters,
	       no_dispatch ? "  NO DISPATCH (control)" : "");

	uint64_t dst_heap = gtt ? 0 : 2 * bytes + GUARD_BYTES;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, dst_heap + (2 << 20), true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK,
			      (gtt ? 2 * bytes + GUARD_BYTES : 0) + (uint64_t)iters * 32 + (2 << 20), true))
		goto out;

	/* --- load the shader once (code lives in VRAM) --- */
	struct ariel_cs cs;
	struct ariel_cs_desc desc = {
		.code = fill_code,
		.code_bytes = sizeof fill_code,
		.vgprs = 3,
		.user_sgprs = 3,
		.tgid_x = true,
		.tidig_comp_cnt = 0,
		.block = { WG_THREADS, 1, 1 },
		.wave32 = false,
	};
	if (ariel_cs_load(&cs, &d, &vram, &desc))
		goto out;
	if (blob_path) {
		static uint32_t blob[16384];      /* 64 KiB, 4-byte aligned for the parser */
		FILE *bf = fopen(blob_path, "rb");
		if (!bf) {
			perror(blob_path);
			goto out;
		}
		size_t bsz = fread(blob, 1, sizeof blob, bf);
		fclose(bf);
		struct ariel_cs bcs;
		char err[256] = "";
		if (ariel_cs_load_blob(&bcs, &d, &vram, blob, bsz, err, sizeof err)) {
			fprintf(stderr, "[error] blob %s refused: %s\n", blob_path, err);
			goto out;
		}
		struct ariel_shader_blob pb;
		ariel_shader_blob_parse(blob, bsz, &pb, NULL, 0);
		printf("[blob] %s: v%u '%s' gfx%u%u%x, %zu bytes, code CRC-32 0x%08x, header CRC-32 0x%08x, "
		       "user-SGPR table %u entries, args %u B\n",
		       blob_path, pb.version, pb.name, pb.hdr->gfx_major, pb.hdr->gfx_minor, pb.hdr->gfx_stepping,
		       bsz, pb.hdr->code_crc32, pb.header_crc32, bcs.abi.num_user, bcs.abi.arg_bytes);
		/* Safety lock: identical to the step 1 shader, or no dispatch at all. */
		uint64_t padded = (cs.code_bytes + ARIEL_CS_PREFETCH_PAD + 63) & ~63ull;
		const void *ref_code = (const uint8_t *)vram.cpu + (cs.va - vram.va);
		const void *blob_code = (const uint8_t *)vram.cpu + (bcs.va - vram.va);
		bool same = bcs.code_bytes == cs.code_bytes && bcs.rsrc1 == cs.rsrc1 &&
			    bcs.rsrc2 == cs.rsrc2 && bcs.rsrc3 == cs.rsrc3 &&
			    bcs.resource_limits == cs.resource_limits && bcs.cu_mask == cs.cu_mask &&
			    bcs.num_se == cs.num_se && bcs.user_sgprs == cs.user_sgprs &&
			    bcs.wave32 == cs.wave32 && !memcmp(bcs.block, cs.block, sizeof cs.block) &&
			    !memcmp(ref_code, blob_code, padded);
		if (same && bcs.abi.num_user) {
			/* v2: the table must turn the argument block into step 1's raw user dwords */
			struct fill_args a = { .dst = 0x0000123456789ac0ull, .value = 0x5EED1234u };
			uint32_t u[ARIEL_CS_MAX_USER_SGPRS];
			uint32_t want[3] = { (uint32_t)a.dst, (uint32_t)(a.dst >> 32), a.value };
			bool kernarg = false;
			for (unsigned i = 0; i < bcs.abi.num_user; i++)
				kernarg |= bcs.abi.user[i].kind == ARIEL_CS_USER_KERNARG_PTR;
			same = !kernarg && ariel_cs_abi_user(&bcs.abi, &a, sizeof a, 0, u) == 3 &&
			       !memcmp(u, want, sizeof want);
		}
		if (compiled) {
			/* Compiler-made code: no identity possible. Require step 1's interface, so
			 * the grid, the argument block and the checks below mean the same thing. */
			bool kernarg = false;
			for (unsigned i = 0; i < bcs.abi.num_user; i++)
				kernarg |= bcs.abi.user[i].kind == ARIEL_CS_USER_KERNARG_PTR;
			/* Arguments either in memory (LLVM: kernarg) or in SGPRs; then the table must
			 * produce exactly step 1's raw user dwords (ACO: push constants as u32 x 3). */
			bool sgpr_args = false;
			if (!kernarg) {
				struct fill_args a = { .dst = 0x0000123456789ac0ull, .value = 0x5EED1234u };
				uint32_t u[ARIEL_CS_MAX_USER_SGPRS];
				uint32_t want[3] = { (uint32_t)a.dst, (uint32_t)(a.dst >> 32), a.value };
				sgpr_args = ariel_cs_abi_user(&bcs.abi, &a, sizeof a, 0, u) == 3 &&
					    !memcmp(u, want, sizeof want);
			}
			bool iface = pb.version == ARIEL_ASB_VERSION_2 && (kernarg || sgpr_args) && !bcs.wave32 &&
				     bcs.abi.arg_bytes == sizeof(struct fill_args) && bcs.block[0] == WG_THREADS &&
				     bcs.block[1] == 1 && bcs.block[2] == 1 &&
				     (bcs.rsrc2 & (RSRC2_TGID_X_EN | RSRC2_TGID_Y_EN | RSRC2_TGID_Z_EN)) == RSRC2_TGID_X_EN &&
				     !(bcs.rsrc2 & RSRC2_TIDIG_COMP_CNT(3));
			if (!iface) {
				fprintf(stderr, "[error] --compiled: blob is not a v2 fill with step 1's interface "
						"(kernarg, or SGPR arguments equal to step 1's; wave64, 64x1x1, TGID_X, "
						"12-byte arguments); NOT dispatching\n");
				goto out;
			}
			printf("[blob] compiled shader: %u bytes of code, rsrc1=0x%08x (%s mode) rsrc2=0x%08x; "
			       "same interface as step 1; dispatching\n", bcs.code_bytes, bcs.rsrc1,
			       bcs.rsrc1 & RSRC1_WGP_MODE ? "WGP" : "CU", bcs.rsrc2);
			cs = bcs;
		} else if (expect_lock) {
			/* control: never dispatches, whatever the lock says */
			if (same) {
				fprintf(stderr, "[ERROR] control: the safety lock accepted a different shader\n");
				rc = 3;
			} else {
				printf("[ok] control: safety lock refused a valid but different blob "
				       "(rsrc1 0x%08x vs 0x%08x); nothing dispatched\n", bcs.rsrc1, cs.rsrc1);
				rc = 0;
			}
			goto out;
		} else if (!same) {
			fprintf(stderr, "[error] safety lock: the blob shader differs from the step 1 shader "
					"(blob rsrc 0x%08x/0x%08x/0x%08x, code %u B, %u table entries); NOT dispatching\n",
				bcs.rsrc1, bcs.rsrc2, bcs.rsrc3, bcs.code_bytes, bcs.abi.num_user);
			goto out;
		} else {
			printf("[blob] safety lock: identical to the step 1 shader (code + padding in the heap, "
			       "RSRC, limits, CU masks, workgroup%s); dispatching the blob-loaded copy\n",
			       bcs.abi.num_user ? ", user SGPRs from the table" : "");
			cs = bcs;
		}
	}
	printf("[cs] fill: %u bytes of code at VA 0x%" PRIx64 " rsrc1=0x%08x rsrc2=0x%08x rsrc3=0x%08x "
	       "limits=0x%08x cu_mask=0x%08x x %u SE, %s\n", cs.code_bytes, cs.va, cs.rsrc1, cs.rsrc2,
	       cs.rsrc3, cs.resource_limits, cs.cu_mask, cs.num_se,
	       cs.abi.num_user ? "arguments through the user-SGPR table" : "raw user SGPRs");
	printf("[cs] code (first dwords in the heap):");
	const uint32_t *hc = (const uint32_t *)((const uint8_t *)vram.cpu + (cs.va - vram.va));
	for (unsigned i = 0; i < cs.code_bytes / 4 && i < 18; i++)
		printf(" %08x", hc[i]);
	printf("\n");

	struct ariel_heap *dh = gtt ? &readback : &vram;
	struct ariel_alloc dst, dst2, ts;
	if (!ariel_heap_alloc(dh, bytes + GUARD_BYTES, 1 << 16, &dst) ||
	    !ariel_heap_alloc(dh, bytes, 1 << 16, &dst2) ||
	    !ariel_heap_alloc(&readback, (uint64_t)iters * 32, 256, &ts))
		goto out;
	memset(ts.cpu, 0, ts.size);
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;

	uint64_t ndw = bytes / 4;
	unsigned bad_iters = 0, guard_bad = 0, dma_bad = 0;
	for (unsigned k = 0; k < iters; k++) {
		uint32_t v = 0x5EED0000u ^ (k * 0x9E37u);
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		uint64_t t = ts.va + (uint64_t)k * 32;
		ariel_cmd_fill(&fr.cb, dst.va, bytes + GUARD_BYTES, MARK, true);
		ariel_cmd_fill(&fr.cb, dst2.va, bytes, MARK, true);
		ts_flushed(&fr.cb, t);
		if (!no_dispatch) {
			bool ok;
			if (cs.abi.num_user) {
				struct fill_args a = { .dst = dst.va, .value = v };
				ok = ariel_frame_dispatch(&fr, &cs, &a, sizeof a, (unsigned)wgs, 1, 1);
			} else {
				uint32_t user[3] = { (uint32_t)dst.va, (uint32_t)(dst.va >> 32), v };
				ok = ariel_cmd_dispatch(&fr.cb, &cs, user, (unsigned)wgs, 1, 1);
			}
			if (!ok)
				goto out;
		}
		ariel_cmd_cs_partial_flush(&fr.cb);
		ts_flushed(&fr.cb, t + 8);
		ariel_cmd_fill(&fr.cb, dst2.va, bytes, v, true);
		ts_flushed(&fr.cb, t + 16);
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}

		bool full = k == 0 || k == iters - 1;
		uint64_t step = full ? 1 : (ndw / SAMPLES ? ndw / SAMPLES : 1);
		uint64_t first = 0;
		uint32_t got = 0;
		uint64_t bad = check(dst.cpu, ndw, step, v, &first, &got);
		if (bad && !bad_iters++)
			fprintf(no_dispatch ? stdout : stderr,
				"%s iteration %u: %" PRIu64 " of %" PRIu64 " %s dwords wrong; first at dword %"
				PRIu64 " = 0x%08x (expected 0x%08x)\n", no_dispatch ? "[info]" : "[ERROR]", k,
				bad, full ? ndw : (ndw + step - 1) / step, full ? "" : "sampled", first, got, v);
		uint64_t gb = check((const uint32_t *)((const uint8_t *)dst.cpu + bytes), GUARD_BYTES / 4,
				    1, MARK, &first, &got);
		if (gb && !guard_bad++)
			fprintf(stderr, "[ERROR] iteration %u: guard after the destination changed (%" PRIu64
				" dwords; first +%" PRIu64 " = 0x%08x): out-of-bounds shader write\n",
				k, gb, first * 4, got);
		if (check(dst2.cpu, ndw, step, v, &first, &got))
			dma_bad++;

		const uint64_t *tt = (const uint64_t *)((const uint8_t *)ts.cpu + (uint64_t)k * 32);
		t_cs[k] = (tt[1] - tt[0]) * 1000000ull / d.info.gpu_counter_freq;
		t_dma[k] = (tt[2] - tt[1]) * 1000000ull / d.info.gpu_counter_freq;
	}

	if (no_dispatch) {
		printf("[info] control (no dispatch): %u of %u iterations show the destination unwritten%s\n",
		       bad_iters, iters, bad_iters == iters ? ": the check detects a missing shader write"
							    : ": WARNING, the check missed it");
		rc = bad_iters == iters ? 0 : 3;
		goto out;
	}
	if (dma_bad)
		fprintf(stderr, "[ERROR] CP DMA reference buffer wrong in %u iterations\n", dma_bad);
	if (!bad_iters && !guard_bad)
		printf("[ok] compute fill correct in all %u iterations (%" PRIu64 " dwords; full check on "
		       "the first and last), guard intact\n", iters, ndw);

	uint64_t cs_min = pct(t_cs, iters, 0.0), cs50 = pct(t_cs, iters, 0.5), cs_max = t_cs[iters - 1];
	uint64_t dm_min = pct(t_dma, iters, 0.0), dm50 = pct(t_dma, iters, 0.5), dm_max = t_dma[iters - 1];
	printf("[time] compute fill: min %.1f us  p50 %.1f us  max %.1f us  (p50 %.1f GB/s)\n",
	       cs_min / 1e3, cs50 / 1e3, cs_max / 1e3, cs50 ? bytes / (double)cs50 : 0.0);
	printf("[time] CP DMA fill:  min %.1f us  p50 %.1f us  max %.1f us  (p50 %.1f GB/s)\n",
	       dm_min / 1e3, dm50 / 1e3, dm_max / 1e3, dm50 ? bytes / (double)dm50 : 0.0);
	printf("[time] (clocks on 'auto': DPM may vary between iterations; see the Phase 4 follow-up)\n");
	rc = guard_bad ? 5 : (bad_iters || dma_bad) ? 3 : 0;

out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	free(t_cs);
	free(t_dma);
	printf("[end] exit code %d\n", rc);
	return rc;
}
