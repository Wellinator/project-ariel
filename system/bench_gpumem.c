// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board measurement (needs the GPU; tests/plans/system.tests `bench-gpumem`, gfx-ok):
 * what the GPU loses when the title's memory is GTT (CPU-cached, snooped) instead of VRAM
 * (sdk/PROPOSAL-direct-memory-placement.md, plan step 1).
 *
 *   Two 128 MiB buffers in VRAM and two in cached GTT (the SDK's ARIEL_HEAP_VRAM and
 *   ARIEL_HEAP_GTT_READBACK, sdk/src/heap.c). For each source and destination kind the CP copies
 *   128 MiB with DMA_DATA through L2 (ariel_cmd_copy(), pm4.h), between two bottom-of-pipe GPU
 *   timestamps (ariel_cmd_write_timestamp()); best of REPS, GB/s from the counter's frequency.
 *   This is the CP DMA path, not the shaders' texture path: it compares memory kinds, it does not
 *   give a shader's bandwidth.
 *   Control: the source is filled by the CPU with a pattern of its offsets, the destination with
 *   another; after each copy dwords across the destination must equal the source, so a copy that
 *   did not happen (or a timestamp pair around nothing) is seen.
 * Exit 0 = measured; 3 = a copy's contents were wrong; 1 = setup; 4 = a GPU timeout.
 */
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/pm4.h"

#define SIZE (128ull << 20)
#define REPS 3
#define TIMEOUT_NS 5000000000ull

static int g_bad;

static void fill_pattern(void *cpu, uint32_t salt)
{
	uint32_t *p = cpu;
	for (uint64_t i = 0; i < SIZE / 4; i++)
		p[i] = (uint32_t)i ^ salt;
}

/* dwords spread over the destination, read back by the CPU */
static int check_copy(const void *dst, uint32_t salt, const char *what)
{
	const volatile uint32_t *p = dst;
	for (uint64_t i = 0; i < SIZE / 4; i += SIZE / 4 / 4096 + 7) {
		if (p[i] != ((uint32_t)i ^ salt)) {
			printf("[bad] %s: dword %" PRIu64 " is %#x, want %#x\n", what, i, p[i], (uint32_t)i ^ salt);
			return 1;
		}
	}
	return 0;
}

int main(void)
{
	struct ariel_device d;
	if (ariel_device_open(&d, NULL, true)) {
		printf("[bench] no amdgpu render node\n");
		return 1;
	}
	struct ariel_heap vram = { 0 }, gtt = { 0 }, ib = { 0 }, rb = { 0 };
	if (ariel_heap_create(&d, &vram, "bench-vram", ARIEL_HEAP_VRAM, 2 * SIZE, true) ||
	    ariel_heap_create(&d, &gtt, "bench-gtt", ARIEL_HEAP_GTT_READBACK, 2 * SIZE, true) ||
	    ariel_heap_create(&d, &ib, "bench-ib", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &rb, "bench-ts", ARIEL_HEAP_GTT_READBACK, 2 << 20, true)) {
		printf("[bench] could not create the heaps\n");
		return 1;
	}
	struct ariel_alloc buf[2][2], ibm, ts;
	for (int k = 0; k < 2; k++)
		for (int j = 0; j < 2; j++)
			if (!ariel_heap_alloc(k ? &gtt : &vram, SIZE, 1 << 16, &buf[k][j]))
				return 1;
	if (!ariel_heap_alloc(&ib, 1 << 20, 256, &ibm) || !ariel_heap_alloc(&rb, 4096, 256, &ts))
		return 1;
	static const char *kind[2] = { "VRAM", "GTT" };
	uint32_t khz = d.info.gpu_counter_freq;
	printf("[bench] GPU counter %u kHz; CP DMA copies of %llu MiB, best of %d\n", khz,
	       (unsigned long long)(SIZE >> 20), REPS);
	for (int s = 0; s < 2; s++)
		for (int t = 0; t < 2; t++) {
			const struct ariel_alloc *src = &buf[s][0], *dst = &buf[t][1];
			uint64_t best = UINT64_MAX;
			for (int r = 0; r < REPS; r++) {
				fill_pattern(src->cpu, 0x5a000000u + r);
				fill_pattern(dst->cpu, 0xa5000000u);
				volatile uint64_t *tv = ts.cpu;
				tv[0] = tv[1] = 0;
				struct ariel_cmdbuf cb;
				ariel_cmd_begin(&cb, &ibm);
				ariel_cmd_write_timestamp(&cb, ts.va, ARIEL_TS_BOTTOM_OF_PIPE);
				ariel_cmd_copy(&cb, dst->va, src->va, SIZE, true);
				ariel_cmd_write_timestamp(&cb, ts.va + 8, ARIEL_TS_BOTTOM_OF_PIPE);
				int n = ariel_cmd_end(&cb, 8);
				uint64_t seq;
				if (n < 0 || ariel_submit_gfx(&d, ibm.va, (unsigned)n, NULL, &seq)) {
					printf("[bench] could not record or submit\n");
					return 1;
				}
				if (ariel_wait_gfx(&d, seq, TIMEOUT_NS)) {
					printf("[bench] the GPU did not finish in 5 s\n");
					return 4;
				}
				char what[64];
				snprintf(what, sizeof what, "%s -> %s pass %d", kind[s], kind[t], r);
				g_bad += check_copy(dst->cpu, 0x5a000000u + r, what);
				uint64_t dt = tv[1] - tv[0];
				if (tv[1] > tv[0] && dt < best)
					best = dt;
			}
			uint64_t ns = best == UINT64_MAX ? 0 : ariel_ticks_to_ns(best, khz);
			printf("[gpumem] %-4s -> %-4s %7.2f GB/s (%" PRIu64 " us)\n", kind[s], kind[t],
			       ns ? (double)SIZE / ns : 0.0, ns / 1000);
		}
	printf("[result] %s\n", g_bad ? "a copy's contents were wrong" : "measured");
	return g_bad ? 3 : 0;
}
