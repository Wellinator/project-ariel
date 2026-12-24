// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 1, step 2: PM4 recorder + explicit synchronization.
 *
 * What it proves:
 *   1. Our own flush works, without the kernel's: the IB writes two buffers
 *      (VRAM and cached GTT), then RELEASE_MEM (L2 write-back) signals a
 *      user-space fence word, then keeps the GPU busy with a large fill. The
 *      CPU polls the fence word and checks the data WHILE the kernel fence is
 *      still pending, i.e. before the kernel's own end-of-IB flush has run.
 *   2. GPU timestamps (RELEASE_MEM with the GPU clock) measure the big fill on
 *      the GPU itself: first GPU-side timing of the project.
 *   3. ACQUIRE_MEM (full-range write-back + invalidate) is accepted by the CP.
 *   4. The recorder never writes past its buffer (canary after a tiny buffer).
 *
 * --no-flush: control experiment. The user fence uses BOTTOM_OF_PIPE_TS with no
 * cache actions, to see whether the flush is actually required on this APU.
 * Its result is informational and does not fail the run.
 *
 * Exit codes: 0 ok, 1 setup, 2 kernel fence timeout (hang), 3 data wrong when
 *             the user fence was seen, 7 user fence never seen, 8 recorder overflow.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/heap.h"

#define GUARD            0xDEADBEEFu
#define SMALL_BYTES      (64u << 10)
#define DELAY_BYTES      ((uint64_t)384 << 20)
#define TIMEOUT_NS       3000000000ull
#define VAL_VRAM         0x5A5A0001u
#define VAL_GTT          0x5A5A0002u

static void fill32(void *p, uint64_t bytes, uint32_t v)
{
	volatile uint32_t *q = p;
	for (uint64_t i = 0; i < bytes / 4; i++)
		q[i] = v;
}

static uint64_t count_ne(const void *p, uint64_t bytes, uint32_t v)
{
	const volatile uint32_t *q = p;
	uint64_t bad = 0;
	for (uint64_t i = 0; i < bytes / 4; i++)
		bad += q[i] != v;
	return bad;
}

/* Spin on a fence word written by the GPU. Returns ns waited, or 0 on timeout. */
static uint64_t poll_u32(const volatile uint32_t *p, uint32_t want, uint64_t timeout_ns)
{
	uint64_t t0 = ariel_now_ns();
	for (;;) {
		if (*p == want)
			return ariel_now_ns() - t0 + 1;
		if (ariel_now_ns() - t0 > timeout_ns)
			return 0;
		__builtin_ia32_pause();
	}
}

/* Test 4: emits more than fits into a 64-byte command buffer, checks the canary. */
static bool overflow_test(struct ariel_heap *upload)
{
	struct ariel_alloc small, canary;
	if (!ariel_heap_alloc(upload, 64, 256, &small) || !ariel_heap_alloc(upload, 256, 4, &canary))
		return false;
	if (canary.offset != small.offset + small.size) {
		printf("[warn] overflow test: canary not adjacent; skipping\n");
		return true;
	}
	fill32(canary.cpu, canary.size, GUARD);
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &small);                     /* 16 dwords */
	bool a = ariel_cmd_signal(&cb, 0x1000, 1);        /* 8 dw: fits */
	bool b = ariel_cmd_signal(&cb, 0x1000, 2);        /* 8 dw: fits exactly */
	bool c = ariel_cmd_signal(&cb, 0x1000, 3);        /* 8 dw: must be refused */
	int end = ariel_cmd_end(&cb, 8);
	uint64_t smashed = count_ne(canary.cpu, canary.size, GUARD);
	bool ok = a && b && !c && cb.overflow && end == -1 && smashed == 0;
	printf("[%s] recorder overflow: fits=%d,%d refused=%d end=%d canary_smashed=%" PRIu64 "\n",
	       ok ? "ok" : "ERROR", a, b, !c, end, smashed);
	return ok;
}

int main(int argc, char **argv)
{
	bool no_flush = false, listed = false;
	static const struct option lo[] = {
		{ "no-flush", no_argument, 0, 'n' },
		{ "listed", no_argument, 0, 'l' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		if (c == 'n') no_flush = true;
		else if (c == 'l') listed = true;
		else { printf("usage: %s [--no-flush] [--listed]\n", argv[0]); return 1; }
	}

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	amdgpu_bo_list_handle list = NULL;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	printf("[gpu] gpu_counter_freq=%u kHz\n", d.info.gpu_counter_freq);
	printf("[cfg] user fence: %s; heaps %s\n",
	       no_flush ? "BOTTOM_OF_PIPE_TS, NO cache actions (control)" : "CACHE_FLUSH_AND_INV_TS + GL2/GLM write-back",
	       listed ? "in a BO list" : "VM_ALWAYS_VALID, no BO list");

	bool av = !listed;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, DELAY_BYTES + (16 << 20), av) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 4 << 20, av) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 4 << 20, av))
		goto out;
	if (listed) {
		amdgpu_bo_handle bos[3] = { vram.bo, upload.bo, readback.bo };
		if (amdgpu_bo_list_create(d.dev, 3, bos, NULL, &list))
			goto out;
	}

	if (!overflow_test(&upload)) {
		rc = 8;
		goto out;
	}

	struct ariel_alloc ibm, a_vram, a_gtt, delay, fences, ts;
	if (!ariel_heap_alloc(&upload, 64 << 10, 256, &ibm) ||
	    !ariel_heap_alloc(&vram, SMALL_BYTES, 256, &a_vram) ||
	    !ariel_heap_alloc(&vram, DELAY_BYTES, 1 << 16, &delay) ||
	    !ariel_heap_alloc(&readback, SMALL_BYTES, 256, &a_gtt) ||
	    !ariel_heap_alloc(&readback, 64, 64, &fences) ||
	    !ariel_heap_alloc(&readback, 64, 64, &ts)) {
		fprintf(stderr, "[error] heap too small\n");
		goto out;
	}
	volatile uint32_t *fence = fences.cpu;      /* [0] early user fence, [1] final user fence */
	volatile uint64_t *tsv = ts.cpu;            /* [0] before delay fill, [1] after */
	fill32(a_vram.cpu, SMALL_BYTES, GUARD);
	fill32(a_gtt.cpu, SMALL_BYTES, GUARD);
	fill32(fences.cpu, 64, 0);
	fill32(ts.cpu, 64, 0);

	/* --- record --- */
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &ibm);
	ariel_cmd_fill(&cb, a_vram.va, SMALL_BYTES, VAL_VRAM, false);
	ariel_cmd_fill(&cb, a_gtt.va, SMALL_BYTES, VAL_GTT, true);          /* CP waits for both fills */
	if (no_flush)
		ariel_cmd_release_mem(&cb, ARIEL_EVENT_BOTTOM_OF_PIPE_TS, 0, RELEASE_MEM_DATA_32, fences.va, 1);
	else
		ariel_cmd_signal(&cb, fences.va, 1);                          /* our flush + user fence */
	/* The control must not contain ANY write-back before the CPU check:
	 * ACQUIRE_MEM writes L2 back too, so it is left out in --no-flush mode. */
	if (!no_flush)
		ariel_cmd_acquire_mem_all(&cb, ARIEL_GCR_ACQUIRE_ALL);
	ariel_cmd_timestamp(&cb, ts.va);
	ariel_cmd_fill(&cb, delay.va, DELAY_BYTES, 0x0BADF00Du, true);      /* keeps the GPU busy */
	ariel_cmd_timestamp(&cb, ts.va + 8);
	ariel_cmd_signal(&cb, fences.va + 4, 2);
	int ndw = ariel_cmd_end(&cb, d.ib_pad_dw);
	if (ndw < 0) {
		fprintf(stderr, "[error] command buffer overflow while recording\n");
		goto out;
	}
	printf("[pm4] IB: %d dwords (fill, fill, %s, timestamp, %" PRIu64
	       " MiB fill, timestamp, signal)\n", ndw,
	       no_flush ? "release(no flush)" : "signal, ACQUIRE_MEM", DELAY_BYTES >> 20);

	/* --- submit and race the kernel fence --- */
	uint64_t seq, t0 = ariel_now_ns();
	if (ariel_submit_gfx(&d, cb.va, (unsigned)ndw, list, &seq))
		goto out;
	uint64_t seen = poll_u32(&fence[0], 1, TIMEOUT_NS);
	int kstate = ariel_wait_gfx(&d, seq, 0);                 /* 1 = kernel fence still pending */
	uint64_t bad_gtt = count_ne(a_gtt.cpu, SMALL_BYTES, VAL_GTT);
	uint64_t bad_vram = count_ne(a_vram.cpu, SMALL_BYTES, VAL_VRAM);
	int kstate_after = ariel_wait_gfx(&d, seq, 0);
	uint64_t seen2 = poll_u32(&fence[1], 2, TIMEOUT_NS);
	int w = ariel_wait_gfx(&d, seq, TIMEOUT_NS);
	uint64_t t_end = ariel_now_ns();

	if (w) {
		fprintf(stderr, "[ERROR] fence did not signal within %.0f ms (r=%d). Likely GPU hang.\n",
			TIMEOUT_NS / 1e6, w);
		rc = 2;
		goto out;
	}
	if (!seen || !seen2) {
		fprintf(stderr, "[ERROR] user fence never seen (early=%d final=%d)\n", seen != 0, seen2 != 0);
		rc = 7;
		goto out;
	}
	printf("[time] user fence seen %.3f ms after submit; kernel fence %s at that point "
	       "(%s after the data check)\n", seen / 1e6, kstate == 1 ? "STILL PENDING" : "already signaled",
	       kstate_after == 1 ? "still pending" : "signaled");
	printf("[time] submit->kernel fence = %.3f ms\n", (t_end - t0) / 1e6);
	bool proof = kstate == 1 && kstate_after == 1;
	if (!proof)
		printf("[warn] the GPU finished before the check: this run cannot tell our flush from the kernel's\n");

	bool data_ok = !bad_gtt && !bad_vram;
	printf("[%s] data at user-fence time: cached GTT %" PRIu64 " wrong, VRAM %" PRIu64 " wrong (of %u dwords each)%s\n",
	       data_ok ? "ok" : (no_flush ? "info" : "ERROR"), bad_gtt, bad_vram, SMALL_BYTES / 4,
	       data_ok && proof && !no_flush ? ": our RELEASE_MEM flush made it visible, kernel flush not yet run" : "");
	if (no_flush)
		printf("[info] control (no flush, no ACQUIRE_MEM): %s\n", data_ok
		       ? "data was visible without any write-back: CP DMA writes reached memory on their own "
			 "for these heaps; keep the flush anyway (shader writes will need it)"
		       : "stale data without the flush: the explicit write-back is required");

	uint64_t t0g = tsv[0], t1g = tsv[1];
	if (t1g > t0g && d.info.gpu_counter_freq) {
		double us = (double)(t1g - t0g) * 1000.0 / d.info.gpu_counter_freq;   /* kHz -> us */
		printf("[time] GPU timestamps: %" PRIu64 " MiB CP DMA fill took %.1f us on the GPU = %.1f GB/s\n",
		       DELAY_BYTES >> 20, us, DELAY_BYTES / 1e3 / us);
	} else {
		printf("[warn] GPU timestamps not usable: t0=%" PRIu64 " t1=%" PRIu64 "\n", t0g, t1g);
	}

	rc = (data_ok || no_flush) ? 0 : 3;

out:
	if (list)
		amdgpu_bo_list_destroy(list);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
