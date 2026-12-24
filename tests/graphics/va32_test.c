// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 3 step 2, D2 prep: heaps in the 32-bit VA window, on the board.
 *
 *   va32_test [--control no-gpu]
 *
 * Resource tables (option A, sdk/PROPOSAL-descriptors.md) live where one 32-bit user SGPR plus
 * the constant address32_hi reaches them: ariel_heap_create_va32() (AMDGPU_VA_RANGE_HIGH |
 * AMDGPU_VA_RANGE_32_BIT, as RADV for descriptor memory). Before shaders depend on it, this checks
 * on the board that:
 *   1. the kernel maps such heaps (VRAM and cached GTT), every VA has the high bits address32_hi;
 *   2. the GPU writes there: CP DMA fills 1 MiB of each va32 heap with a value;
 *   3. the GPU reads there: the CPU writes a pattern into the va32 VRAM heap, CP DMA copies it to
 *      an ordinary readback heap;
 * and the CPU sees the right bytes in all three places after the frame fence.
 * --control no-gpu: the same, without the CP DMA packets; the checks must see all three missing.
 *
 * Exit codes: 0 ok (or control detected), 1 setup (includes a heap outside the window), 2 hang,
 * 3 data wrong (or control not detected).
 */
#define _GNU_SOURCE
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"

#define TIMEOUT_NS      3000000000ull
#define BYTES           (1u << 20)
#define FILL            0xA32B17C5u
#define CPU_MARK        0x11111111u

static uint64_t count_not(const uint32_t *p, uint64_t n, uint32_t want, uint32_t xor_index)
{
	uint64_t bad = 0;
	for (uint64_t i = 0; i < n; i++)
		bad += p[i] != (xor_index ? want ^ (uint32_t)i : want);
	return bad;
}

int main(int argc, char **argv)
{
	bool no_gpu = argc == 3 && !strcmp(argv[1], "--control") && !strcmp(argv[2], "no-gpu");
	if (argc != 1 && !no_gpu) {
		printf("usage: %s [--control no-gpu]\n", argv[0]);
		return 1;
	}
	int rc = 1;
	struct ariel_device d;
	struct ariel_heap v32 = { 0 }, r32 = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	if (ariel_heap_create_va32(&d, &v32, "vram-va32", ARIEL_HEAP_VRAM, 2 << 20, true) ||
	    ariel_heap_create_va32(&d, &r32, "readback-va32", ARIEL_HEAP_GTT_READBACK, 2 << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 4 << 20, true))
		goto out;
	ariel_heap_print(&v32);
	ariel_heap_print(&r32);
	ariel_heap_print(&readback);
	struct ariel_alloc a_fill, a_src, r_fill, dst;
	if (!ariel_heap_alloc(&v32, BYTES, 4096, &a_fill) || !ariel_heap_alloc(&v32, BYTES, 4096, &a_src) ||
	    !ariel_heap_alloc(&r32, BYTES, 4096, &r_fill) || !ariel_heap_alloc(&readback, BYTES, 4096, &dst) ||
	    ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;
	printf("[va32] VRAM fill at 0x%" PRIx64 ", VRAM source at 0x%" PRIx64 ", GTT fill at 0x%" PRIx64
	       ": high 32 bits = address32_hi 0x%08x%s\n", a_fill.va, a_src.va, r_fill.va, d.address32_hi,
	       no_gpu ? "  CONTROL: no GPU packets" : "");

	/* CPU: marks everywhere, and the pattern the GPU must read from the va32 VRAM heap */
	uint32_t *p = a_src.cpu;
	for (uint32_t i = 0; i < BYTES / 4; i++)
		p[i] = 0x5A5A0000u ^ i;
	memset(a_fill.cpu, 0x11, BYTES);
	memset(r_fill.cpu, 0x11, BYTES);
	memset(dst.cpu, 0x11, BYTES);

	struct ariel_frame fr;
	if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
		rc = 2;
		goto out;
	}
	bool ok = true;
	if (!no_gpu) {
		ok &= ariel_cmd_fill(&fr.cb, a_fill.va, BYTES, FILL, false);
		ok &= ariel_cmd_fill(&fr.cb, r_fill.va, BYTES, FILL, false);
		ok &= ariel_cmd_copy(&fr.cb, dst.va, a_src.va, BYTES, true);
	}
	if (!ok || ariel_ring_submit(&ring, &fr))
		goto out;
	if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
		fprintf(stderr, "[ERROR] fence did not signal\n");
		rc = 2;
		goto out;
	}
	static uint32_t tmp[BYTES / 4];
	memcpy(tmp, a_fill.cpu, BYTES);         /* VRAM: one bulk read */
	uint64_t b1 = count_not(tmp, BYTES / 4, FILL, 0);
	uint64_t b2 = count_not(r_fill.cpu, BYTES / 4, FILL, 0);
	uint64_t b3 = count_not(dst.cpu, BYTES / 4, 0x5A5A0000u, 1);
	printf("[va32] GPU write to va32 VRAM: %" PRIu64 " dwords wrong; to va32 GTT: %" PRIu64
	       "; GPU read from va32 VRAM (copy): %" PRIu64 " (of %u each)\n", b1, b2, b3, BYTES / 4);
	if (no_gpu) {
		bool seen = b1 == BYTES / 4 && b2 == BYTES / 4 && b3 == BYTES / 4;
		printf("%s control: all three missing GPU accesses seen: %s\n", seen ? "[ok]" : "[ERROR]", seen ? "yes" : "NO");
		rc = seen ? 0 : 3;
	} else if (b1 || b2 || b3) {
		printf("[ERROR] data wrong\n");
		rc = 3;
	} else {
		printf("[ok] the GPU writes and reads heaps in the 32-bit window; the CPU sees it after the fence\n");
		rc = 0;
	}
out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&r32);
	ariel_heap_destroy(&v32);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
