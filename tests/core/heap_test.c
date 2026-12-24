// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 1, step 1: fixed heaps.
 *
 * What it proves:
 *   1. Cost: a kernel BO create + VA map vs. a heap sub-allocation (the reason
 *      a console reserves memory once and never calls the kernel per frame).
 *   2. Correctness: N buffers sub-allocated from ONE VRAM heap, with guard gaps,
 *      are filled by the GPU in ONE IB. Every dword of the used heap range is
 *      checked: buffers must hold their value, everything else must keep the
 *      guard pattern (the GPU wrote nothing outside its buffers).
 *   3. Residency: with --always-valid the heaps are VM_ALWAYS_VALID and the
 *      submit carries NO BO list (the console model: memory is always resident).
 *   4. CPU read speed: VRAM vs. CPU-cached GTT (why a readback heap exists),
 *      including CPU/GPU coherency on cached GTT (CPU-written guard, then GPU write).
 *
 * Exit codes: 0 ok, 1 setup, 2 fence timeout (hang), 3 buffer contents wrong,
 *             5 GPU wrote outside a buffer (guard corrupted), 6 alignment violated.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/pm4.h"

#define GUARD            0xDEADBEEFu
#define NBUF             32
#define GUARD_GAP        4096u
#define RB_BYTES         (8u << 20)
#define FENCE_TIMEOUT_NS 2000000000ull

struct opts {
	bool always_valid;
	uint64_t vram_mib, upload_mib, readback_mib;
	uint64_t seed;
};

static uint64_t rng(uint64_t *s)
{
	/* xorshift64 */
	uint64_t x = *s;
	x ^= x << 13; x ^= x >> 7; x ^= x << 17;
	return *s = x;
}

static void fill32(void *p, uint64_t bytes, uint32_t v)
{
	volatile uint32_t *q = p;
	for (uint64_t i = 0; i < bytes / 4; i++)
		q[i] = v;
}

/* Returns the number of dwords != v; the first mismatch goes to first_off and first_val. */
static uint64_t check32(const void *p, uint64_t bytes, uint32_t v, uint64_t *first_off, uint32_t *first_val)
{
	const volatile uint32_t *q = p;
	uint64_t bad = 0;
	for (uint64_t i = 0; i < bytes / 4; i++) {
		uint32_t x = q[i];
		if (x != v) {
			if (!bad) { *first_off = i * 4; *first_val = x; }
			bad++;
		}
	}
	return bad;
}

static void bench_kernel_alloc(struct ariel_device *d, int iters)
{
	uint64_t total = 0;
	int done = 0;
	for (int i = 0; i < iters; i++) {
		struct amdgpu_bo_alloc_request req = {
			.alloc_size = 64 << 10, .phys_alignment = 4096,
			.preferred_heap = AMDGPU_GEM_DOMAIN_VRAM,
		};
		amdgpu_bo_handle bo;
		amdgpu_va_handle vh;
		uint64_t va;
		uint64_t t0 = ariel_now_ns();
		if (amdgpu_bo_alloc(d->dev, &req, &bo))
			continue;
		if (amdgpu_va_range_alloc(d->dev, amdgpu_gpu_va_range_general, req.alloc_size, 4096, 0, &va, &vh, 0)) {
			amdgpu_bo_free(bo);
			continue;
		}
		if (amdgpu_bo_va_op(bo, 0, req.alloc_size, va, 0, AMDGPU_VA_OP_MAP)) {
			amdgpu_va_range_free(vh);
			amdgpu_bo_free(bo);
			continue;
		}
		uint64_t t1 = ariel_now_ns();
		total += t1 - t0;
		done++;
		amdgpu_bo_va_op(bo, 0, req.alloc_size, va, 0, AMDGPU_VA_OP_UNMAP);
		amdgpu_va_range_free(vh);
		amdgpu_bo_free(bo);
	}
	if (done)
		printf("[time] kernel BO create+VA map (64 KiB VRAM): avg %.1f us over %d\n",
		       total / 1e3 / done, done);
}

static void bench_suballoc(struct ariel_heap *h, int iters, uint64_t seed)
{
	/* a stress loop, not real usage: keep it out of the heap's statistics */
	uint64_t saved_hw = h->high_water, saved_allocs = h->allocs;
	uint64_t mark = ariel_heap_mark(h), s = seed | 1, sink = 0;
	uint64_t t0 = ariel_now_ns();
	for (int i = 0; i < iters; i++) {
		struct ariel_alloc a;
		uint64_t r = rng(&s);
		uint64_t size = 64 + (r % 65536);
		uint64_t align = 256ull << (r % 5);
		if (!ariel_heap_alloc(h, size, align, &a)) {
			ariel_heap_release_to(h, mark);
			ariel_heap_alloc(h, size, align, &a);
		}
		sink ^= a.va;
	}
	uint64_t t1 = ariel_now_ns();
	ariel_heap_release_to(h, mark);
	h->high_water = saved_hw;
	h->allocs = saved_allocs;
	printf("[time] heap sub-allocation: avg %.1f ns over %d (sink=%" PRIx64 ")\n",
	       (double)(t1 - t0) / iters, iters, sink & 0xff);
}

static int parse(int argc, char **argv, struct opts *o)
{
	static const struct option lo[] = {
		{ "always-valid", no_argument, 0, 'a' },
		{ "vram-mib", required_argument, 0, 'v' },
		{ "upload-mib", required_argument, 0, 'u' },
		{ "readback-mib", required_argument, 0, 'r' },
		{ "seed", required_argument, 0, 's' },
		{ "help", no_argument, 0, 'h' },
		{ 0, 0, 0, 0 },
	};
	*o = (struct opts){ .vram_mib = 256, .upload_mib = 32, .readback_mib = 32, .seed = 0xA51E1 };
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'a': o->always_valid = true; break;
		case 'v': o->vram_mib = strtoull(optarg, NULL, 0); break;
		case 'u': o->upload_mib = strtoull(optarg, NULL, 0); break;
		case 'r': o->readback_mib = strtoull(optarg, NULL, 0); break;
		case 's': o->seed = strtoull(optarg, NULL, 0); break;
		default:
			printf("usage: %s [--always-valid] [--vram-mib N] [--upload-mib N] [--readback-mib N] [--seed N]\n",
			       argv[0]);
			return -1;
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	struct opts o;
	if (parse(argc, argv, &o))
		return 1;

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	amdgpu_bo_list_handle list = NULL;

	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	printf("[cfg] always_valid=%d vram=%" PRIu64 " MiB upload=%" PRIu64 " MiB readback=%" PRIu64
	       " MiB seed=0x%" PRIx64 "\n", o.always_valid, o.vram_mib, o.upload_mib, o.readback_mib, o.seed);

	/* 1. kernel path cost (what the heaps avoid) */
	bench_kernel_alloc(&d, 64);

	/* heaps: the only memory kernel calls of the whole run */
	uint64_t th0 = ariel_now_ns();
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, o.vram_mib << 20, o.always_valid) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, o.upload_mib << 20, o.always_valid) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, o.readback_mib << 20, o.always_valid))
		goto out;
	uint64_t th1 = ariel_now_ns();
	printf("[time] create 3 heaps (%" PRIu64 " MiB total): %.2f ms, once at startup\n",
	       (vram.size + upload.size + readback.size) >> 20, (th1 - th0) / 1e6);

	bench_suballoc(&vram, 1000000, o.seed);

	/* 2. correctness: N buffers with guard gaps in one VRAM heap */
	struct { struct ariel_alloc a; uint32_t value; uint64_t align; } buf[NBUF];
	uint64_t s = o.seed | 1;
	bool align_ok = true;
	for (int i = 0; i < NBUF; i++) {
		uint64_t r = rng(&s);
		uint64_t size = (4096ull << (r % 9)) + ((r >> 8) % 16) * 256;   /* 4 KiB .. ~1 MiB */
		uint64_t align = 256ull << ((r >> 16) % 9);                   /* 256 B .. 64 KiB */
		struct ariel_alloc gap;
		if (!ariel_heap_alloc(&vram, GUARD_GAP, 4, &gap) ||
		    !ariel_heap_alloc(&vram, size, align, &buf[i].a)) {
			fprintf(stderr, "[error] VRAM heap too small for the test\n");
			goto out;
		}
		buf[i].value = 0xA0000000u | (uint32_t)i;
		buf[i].align = align;
		if (buf[i].a.va % align || buf[i].a.offset % align)
			align_ok = false;
	}
	struct ariel_alloc tail_gap, vr, rb, ib;
	if (!ariel_heap_alloc(&vram, GUARD_GAP, 4, &tail_gap)) {
		fprintf(stderr, "[error] VRAM heap too small for the test\n");
		goto out;
	}
	/* the guarded range ends here; the read-speed buffer below is checked on its own */
	uint64_t used = vram.head;
	if (!ariel_heap_alloc(&vram, RB_BYTES, 256, &vr) ||
	    !ariel_heap_alloc(&readback, RB_BYTES, 256, &rb) ||
	    !ariel_heap_alloc(&upload, 64 << 10, 256, &ib)) {
		fprintf(stderr, "[error] heap too small for the test\n");
		goto out;
	}
	printf("[mem] %d buffers + guard gaps use %" PRIu64 " KiB of the VRAM heap; alignment %s\n",
	       NBUF, used >> 10, align_ok ? "OK" : "VIOLATED");
	if (!align_ok) {
		rc = 6;
		goto out;
	}

	/* CPU writes the guard pattern over the whole used range (VRAM and readback) */
	fill32(vram.cpu, used, GUARD);
	fill32(rb.cpu, RB_BYTES, GUARD);

	/* one IB fills every buffer + the two read-speed buffers; CP_SYNC on the last packet */
	uint32_t *p = ib.cpu;
	unsigned max_dw = (unsigned)(ib.size / 4), n = 0;
	for (int i = 0; i < NBUF; i++) {
		int k = ariel_pm4_fill(p + n, max_dw - n, buf[i].a.va, buf[i].a.size, buf[i].value, false);
		if (k < 0) goto ib_full;
		n += (unsigned)k;
	}
	int k = ariel_pm4_fill(p + n, max_dw - n, vr.va, RB_BYTES, 0x11111111u, false);
	if (k < 0) goto ib_full;
	n += (unsigned)k;
	k = ariel_pm4_fill(p + n, max_dw - n, rb.va, RB_BYTES, 0x22222222u, true);
	if (k < 0) goto ib_full;
	n += (unsigned)k;
	if (n + d.ib_pad_dw > max_dw) goto ib_full;
	n = ariel_pm4_pad(p, n, d.ib_pad_dw);
	printf("[pm4] IB: %u dwords in the upload heap at VA=0x%" PRIx64 "\n", n, ib.va);

	/* 3. residency: one list for the whole run, or none at all */
	if (!o.always_valid) {
		amdgpu_bo_handle bos[3] = { vram.bo, upload.bo, readback.bo };
		if (amdgpu_bo_list_create(d.dev, 3, bos, NULL, &list)) {
			fprintf(stderr, "[error] amdgpu_bo_list_create failed\n");
			goto out;
		}
		printf("[cfg] submit with a BO list of 3 heaps (created once)\n");
	} else {
		printf("[cfg] submit with NO BO list (heaps are VM_ALWAYS_VALID)\n");
	}

	uint64_t seq, t0 = ariel_now_ns();
	if (ariel_submit_gfx(&d, ib.va, n, list, &seq))
		goto out;
	uint64_t t1 = ariel_now_ns();
	int w = ariel_wait_gfx(&d, seq, FENCE_TIMEOUT_NS);
	uint64_t t2 = ariel_now_ns();
	if (w) {
		fprintf(stderr, "[ERROR] fence did not signal within %.0f ms (r=%d). Likely GPU hang.\n",
			FENCE_TIMEOUT_NS / 1e6, w);
		rc = 2;
		goto out;
	}
	printf("[time] submit (ioctl) = %.3f ms   submit->fence = %.3f ms\n", (t1 - t0) / 1e6, (t2 - t0) / 1e6);

	/* verify every dword of the used VRAM range: buffer value inside, guard outside */
	uint64_t bad_in = 0, bad_out = 0, off = 0;
	for (int i = 0; i <= NBUF; i++) {
		uint64_t start = i < NBUF ? buf[i].a.offset : used;
		uint64_t fo; uint32_t fv;
		uint64_t g = check32(vram.cpu + off, start - off, GUARD, &fo, &fv);
		if (g) {
			fprintf(stderr, "[ERROR] guard corrupted before buffer %d: %" PRIu64
				" dwords, first at heap offset 0x%" PRIx64 " = 0x%08x\n", i, g, off + fo, fv);
			bad_out += g;
		}
		if (i == NBUF)
			break;
		uint64_t b = check32(buf[i].a.cpu, buf[i].a.size, buf[i].value, &fo, &fv);
		if (b) {
			fprintf(stderr, "[ERROR] buffer %d (offset 0x%" PRIx64 ", %" PRIu64 " bytes): %" PRIu64
				" dwords wrong, first at +0x%" PRIx64 " = 0x%08x\n",
				i, buf[i].a.offset, buf[i].a.size, b, fo, fv);
			bad_in += b;
		}
		off = buf[i].a.offset + buf[i].a.size;
	}
	if (!bad_in && !bad_out)
		printf("[ok] %d sub-allocated buffers correct; guard intact over %" PRIu64 " KiB\n", NBUF, used >> 10);

	/* 4. CPU read speed and cached-GTT coherency */
	uint64_t fo; uint32_t fv;
	uint64_t r0 = ariel_now_ns();
	uint64_t bv = check32(vr.cpu, RB_BYTES, 0x11111111u, &fo, &fv);
	uint64_t r1 = ariel_now_ns();
	uint64_t bg = check32(rb.cpu, RB_BYTES, 0x22222222u, &fo, &fv);
	uint64_t r2 = ariel_now_ns();
	printf("[time] CPU read 8 MiB: VRAM %.1f MB/s   GTT cached %.1f MB/s\n",
	       RB_BYTES / 1e6 / ((r1 - r0) / 1e9), RB_BYTES / 1e6 / ((r2 - r1) / 1e9));
	if (bv) {
		fprintf(stderr, "[ERROR] VRAM read buffer: %" PRIu64 " dwords wrong\n", bv);
		bad_in += bv;
	}
	if (bg) {
		fprintf(stderr, "[ERROR] readback (cached GTT): %" PRIu64 " dwords wrong, first at +0x%" PRIx64
			" = 0x%08x (0x%08x = stale CPU-written guard: coherency problem)\n", bg, fo, fv, GUARD);
		bad_in += bg;
	} else {
		printf("[ok] cached GTT: GPU write visible to the CPU after the fence (coherent)\n");
	}

	ariel_heap_print(&vram);
	ariel_heap_print(&upload);
	ariel_heap_print(&readback);
	rc = bad_out ? 5 : bad_in ? 3 : 0;
	goto out;

ib_full:
	fprintf(stderr, "[error] IB does not fit in %" PRIu64 " bytes\n", ib.size);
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
