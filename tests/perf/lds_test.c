// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 4: shared memory (LDS) and barriers on the GPU (tests/perf/README/lds.md, "LDS").
 *
 *   lds_test --blob tests/perf/lds_aco_big.asb --words 8192 [--groups N] [--reps N] [--no-dispatch]
 *   lds_test --blob FILE --words N (--check-only | --expect-refusal)      (CPU only)
 *   lds_test --blob tests/perf/ctl_lds_under.asb --words 8192 --expect-wrong  (control, GPU)
 *
 * The kernel (lds.comp / lds_cl.cl, LDS_WORDS = --words) writes the whole shared array, reads
 * what the next wave wrote after a barrier, and reduces over the workgroup with a barrier per
 * level; every value depends on the workgroup and the seed (new each repetition). Results
 * are integers: checked bit-exact against lds_ref.h, every thread, every repetition.
 *
 * Interface check, before the device is opened: v2, wave64, 256x1x1, TGID_X only, the 12-byte
 * argument block { u64 dst; u32 seed; } as kernarg or as 3 dwords in s0..s2, and LDS bytes
 * == 4 * words (the blob and --words describe the same array). --expect-wrong turns the last rule around (LDS bytes < 4 *
 * words: the under-allocated control) and passes only if the results come back wrong while the
 * fence signals and the guard holds: it shows RSRC2.LDS_SIZE really is what the hardware
 * allocates, so the encoding is checked by the board and not only by the loader.
 *
 * --no-dispatch: control; the check must then fail on every repetition.
 *
 * Exit codes: 0 ok, 1 setup / interface, 2 fence timeout (hang), 3 results wrong (or a control
 * missed what it looks for), 5 guard corrupted.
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

#include "lds_ref.h"

#define MARK            0x6A6A6A6Au
#define GUARD_BYTES     (64u << 10)
#define TIMEOUT_NS      5000000000ull
#define MAX_REPS        1000u
#define SEED0           0x51DEu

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

static bool interface_ok(const struct ariel_shader_blob *pb, unsigned words, bool under, char *why, size_t n)
{
	const struct ariel_cs_desc *d = &pb->desc;
	bool kernarg = false;
	for (unsigned i = 0; i < d->abi.num_user; i++)
		kernarg |= d->abi.user[i].kind == ARIEL_CS_USER_KERNARG_PTR;
	bool sgpr_args = false;
	if (!kernarg && d->abi.num_user) {
		struct lds_args a = { .dst = 0x0000123456789ac0ull, .seed = 0x5EED };
		uint32_t u[ARIEL_CS_MAX_USER_SGPRS], want[3];
		memcpy(want, &a, sizeof want);
		sgpr_args = ariel_cs_abi_user(&d->abi, &a, sizeof a, 0, u) == 3 && !memcmp(u, want, sizeof want);
	}
	bool fits = d->lds_bytes == 4u * words;    /* exactly this array: --words and the blob agree */
	const char *bad = pb->version != ARIEL_ASB_VERSION_2 ? "not a v2 blob" :
			  d->wave32 ? "wave32" :
			  d->abi.arg_bytes != sizeof(struct lds_args) ? "argument block is not 12 bytes" :
			  !kernarg && !sgpr_args ? "arguments neither kernarg nor the 3 dwords in s0..s2" :
			  d->block[0] != LDS_WG || d->block[1] != 1 || d->block[2] != 1 ? "workgroup is not 256x1x1" :
			  !d->tgid_x || d->tgid_y || d->tgid_z ? "workgroup ids other than TGID_X only" :
			  d->tidig_comp_cnt ? "local ids beyond x" :
			  !under && !fits ? "LDS bytes are not 4 x --words" :
			  under && d->lds_bytes >= 4u * words ? "LDS holds the array: not an under-allocated control" : NULL;
	if (bad)
		snprintf(why, n, "%s", bad);
	return !bad;
}

int main(int argc, char **argv)
{
	unsigned groups = 1536, reps = 10, words = 0;
	bool no_dispatch = false, expect_refusal = false, check_only = false, expect_wrong = false;
	const char *blob_path = NULL;
	static const struct option lo[] = {
		{ "blob", required_argument, 0, 'b' },
		{ "words", required_argument, 0, 'w' },
		{ "groups", required_argument, 0, 'g' },
		{ "reps", required_argument, 0, 'r' },
		{ "no-dispatch", no_argument, 0, 'n' },
		{ "expect-refusal", no_argument, 0, 'R' },
		{ "check-only", no_argument, 0, 'K' },
		{ "expect-wrong", no_argument, 0, 'W' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'b': blob_path = optarg; break;
		case 'w': words = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'g': groups = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'r': reps = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'n': no_dispatch = true; break;
		case 'R': expect_refusal = true; break;
		case 'K': check_only = true; break;
		case 'W': expect_wrong = true; break;
		default:
			printf("usage: %s --blob FILE --words N [--groups N] [--reps N] "
			       "[--no-dispatch | --expect-wrong | --check-only | --expect-refusal]\n", argv[0]);
			return 1;
		}
	}
	if (!blob_path || words < LDS_WG || (words & (words - 1)) || words > ARIEL_CS_MAX_LDS_BYTES / 4 ||
	    !groups || groups > (1u << 16) || !reps || reps > MAX_REPS ||
	    (no_dispatch + expect_refusal + check_only) > 1 || (expect_wrong && (no_dispatch || expect_refusal))) {
		fprintf(stderr, "[error] --blob, --words (power of two, 256..16384); --groups 1..65536, --reps 1..%u; "
				"at most one of the control options\n", MAX_REPS);
		return 1;
	}

	/* --- the blob first, checked before the device is opened --- */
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
	bool iface = interface_ok(&pb, words, expect_wrong, err, sizeof err);
	if (expect_refusal) {
		if (iface) {
			fprintf(stderr, "[ERROR] control: the interface check accepted %s\n", blob_path);
			return 3;
		}
		printf("[ok] control: interface check refused %s (%s); nothing dispatched\n", blob_path, err);
		return 0;
	}
	if (!iface) {
		fprintf(stderr, "[error] %s is not the LDS kernel's interface for %u words: %s; NOT dispatching\n",
			blob_path, words, err);
		return 1;
	}
	if (check_only) {
		printf("[ok] %s: the LDS kernel's interface (%u words, LDS %u bytes, %s mode)\n", blob_path, words,
		       pb.desc.lds_bytes, pb.desc.mode & RSRC1_WGP_MODE ? "WGP" : "CU");
		return 0;
	}

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	uint64_t *t_cs = calloc(reps, sizeof *t_cs);
	uint32_t *ref = calloc((size_t)groups * LDS_WG, sizeof *ref);
	if (!t_cs || !ref || ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	uint64_t threads = (uint64_t)groups * LDS_WG, bytes = threads * 4;
	printf("[cfg] %u workgroups x %u threads, LDS array %u words (%u bytes), blob LDS %u bytes, %s mode, "
	       "%u repetitions%s\n", groups, LDS_WG, words, words * 4, pb.desc.lds_bytes,
	       pb.desc.mode & RSRC1_WGP_MODE ? "WGP" : "CU", reps,
	       no_dispatch ? "  NO DISPATCH (control)" : expect_wrong ? "  UNDER-ALLOCATED LDS (control)" : "");

	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, bytes + GUARD_BYTES + (2 << 20), true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, (uint64_t)reps * 16 + (2 << 20), true))
		goto out;
	struct ariel_cs cs;
	if (ariel_cs_load_blob(&cs, &d, &vram, blob, bsz, err, sizeof err)) {
		fprintf(stderr, "[error] blob %s refused by the loader: %s\n", blob_path, err);
		goto out;
	}
	printf("[blob] %s: '%s', %u bytes of code, rsrc1=0x%08x rsrc2=0x%08x (LDS_SIZE %u granules = %u bytes)\n",
	       blob_path, pb.name, cs.code_bytes, cs.rsrc1, cs.rsrc2, (cs.rsrc2 >> 15) & 0x1FF,
	       ((cs.rsrc2 >> 15) & 0x1FF) * ARIEL_CS_LDS_GRANULE);
	struct ariel_alloc dst, ts;
	if (!ariel_heap_alloc(&vram, bytes + GUARD_BYTES, 1 << 16, &dst) ||
	    !ariel_heap_alloc(&readback, (uint64_t)reps * 16, 256, &ts))
		goto out;
	memset(ts.cpu, 0, ts.size);
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;

	const volatile uint32_t *outp = dst.cpu;
	unsigned bad_reps = 0, guard_bad = 0;
	uint64_t worst = 0;
	for (unsigned k = 0; k < reps; k++) {
		uint32_t seed = SEED0 + k * 0x10001u;
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		uint64_t t = ts.va + (uint64_t)k * 16;
		ariel_cmd_fill(&fr.cb, dst.va, bytes + GUARD_BYTES, MARK, true);
		ts_flushed(&fr.cb, t);
		if (!no_dispatch) {
			struct lds_args a = { .dst = dst.va, .seed = seed };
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
		for (uint32_t g = 0; g < groups; g++)
			lds_ref_group(g, words, seed, ref + (size_t)g * LDS_WG);
		uint64_t bad = 0, first = 0;
		for (uint64_t i = 0; i < threads; i++)
			if (outp[i] != ref[i] && !bad++)
				first = i;
		if (bad > worst)
			worst = bad;
		if (bad && !bad_reps++)
			fprintf(no_dispatch || expect_wrong ? stdout : stderr, "%s repetition %u: %" PRIu64 " of %" PRIu64
				" threads wrong; first %" PRIu64 " (workgroup %" PRIu64 ") = 0x%08x, expected 0x%08x\n",
				no_dispatch || expect_wrong ? "[info]" : "[ERROR]", k, bad, threads, first,
				first / LDS_WG, outp[first], ref[first]);
		uint64_t gbad = 0;
		for (uint64_t w = 0; w < GUARD_BYTES / 4; w++)
			gbad += outp[threads + w] != MARK;
		if (gbad && !guard_bad++)
			fprintf(stderr, "[ERROR] repetition %u: %" PRIu64 " guard dwords changed: out-of-bounds write\n",
				k, gbad);
		const uint64_t *tt = (const uint64_t *)((const uint8_t *)ts.cpu + (uint64_t)k * 16);
		t_cs[k] = (tt[1] - tt[0]) * 1000000ull / d.info.gpu_counter_freq;
	}

	if (guard_bad) {
		rc = 5;
		goto out;
	}
	if (no_dispatch || expect_wrong) {
		bool seen = bad_reps == reps;
		printf("[info] control (%s): %u of %u repetitions wrong (worst %" PRIu64 " of %" PRIu64 " threads)%s\n",
		       no_dispatch ? "no dispatch" : "under-allocated LDS", bad_reps, reps, worst, threads,
		       seen ? ": the check sees it" : ": WARNING, the check missed it");
		rc = seen ? 0 : 3;
		goto out;
	}
	if (!bad_reps)
		printf("[ok] results bit-exact in all %u repetitions (%" PRIu64 " threads each), guard intact\n",
		       reps, threads);
	qsort(t_cs, reps, sizeof *t_cs, cmp_u64);
	printf("[time] LDS kernel: min %.1f us  p50 %.1f us  max %.1f us\n", t_cs[0] / 1e3, t_cs[reps / 2] / 1e3,
	       t_cs[reps - 1] / 1e3);
	rc = bad_reps ? 3 : 0;

out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	free(t_cs);
	free(ref);
	printf("[end] exit code %d\n", rc);
	return rc;
}
