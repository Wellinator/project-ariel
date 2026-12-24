// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 1, step 3: submission ring with N frames in flight.
 *
 * Every frame:
 *   CPU: writes a frame-specific 192-byte pattern into its slot's scratch;
 *   GPU: timestamp, fills a VRAM work buffer (simulated GPU work), copies the
 *        scratch pattern into results[frame], timestamp, fence.
 * After the run every results[frame] must hold that frame's pattern. If the CPU
 * ever overwrote a slot the GPU had not consumed yet, some frame would show
 * another frame's data (or none): the ring hazard this design must prevent.
 *
 * It reports:
 *   - GPU utilization from GPU timestamps: busy time / total span, and the idle
 *     gaps between frames (N=1 leaves gaps; N>=2 should keep the GPU fed);
 *   - CPU cost per frame (record + submit), p50/p99; how often and how long the
 *     CPU had to wait for a slot.
 *
 * --unsafe: control. The ring never waits, so the CPU overwrites slots that are
 * still in flight. Corruption is EXPECTED there and is reported as info (exit 0);
 * it proves the check can see the race.
 *
 * Exit codes: 0 ok, 1 setup, 2 fence timeout (hang), 3 frame data wrong (race).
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
#include "ariel/ring.h"

#define PATTERN_BYTES   192u
#define RESULT_STRIDE   256u      /* [0] ts_start, [8] ts_end, [64..255] copied pattern */
#define MAX_FRAMES      20000u
#define TIMEOUT_NS      3000000000ull

static int cmp_u64(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return x < y ? -1 : x > y;
}

static uint64_t pct(uint64_t *v, unsigned n, double p)
{
	qsort(v, n, sizeof *v, cmp_u64);
	unsigned i = (unsigned)(p * (n - 1) + 0.5);
	return v[i];
}

static uint32_t pattern(uint32_t frame, unsigned j)
{
	return (frame << 8) ^ (j * 0x9E3779B1u) ^ 0xA5000000u;
}

int main(int argc, char **argv)
{
	unsigned frames = 600, inflight = 2, work_kib = 4096;
	bool unsafe = false;
	static const struct option lo[] = {
		{ "frames", required_argument, 0, 'f' },
		{ "in-flight", required_argument, 0, 'n' },
		{ "work-kib", required_argument, 0, 'w' },
		{ "unsafe", no_argument, 0, 'u' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'f': frames = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'n': inflight = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'w': work_kib = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'u': unsafe = true; break;
		default:
			printf("usage: %s [--frames N] [--in-flight 1..%d] [--work-kib N] [--unsafe]\n",
			       argv[0], ARIEL_RING_MAX);
			return 1;
		}
	}
	if (frames < 2 || frames > MAX_FRAMES || !work_kib) {
		fprintf(stderr, "[error] --frames must be 2..%u and --work-kib > 0\n", MAX_FRAMES);
		return 1;
	}

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	uint64_t *cpu_ns = calloc(frames, sizeof *cpu_ns);
	uint64_t *gpu_ns = calloc(frames, sizeof *gpu_ns);
	if (!cpu_ns || !gpu_ns || ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	printf("[cfg] frames=%u in_flight=%u gpu_work=%u KiB fill per frame%s\n",
	       frames, inflight, work_kib, unsafe ? "  UNSAFE (ring never waits: control)" : "");

	uint64_t work_bytes = (uint64_t)work_kib << 10;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, work_bytes + (2 << 20), true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 4 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK,
			      (uint64_t)frames * RESULT_STRIDE + (2 << 20), true))
		goto out;

	struct ariel_alloc work, results;
	if (!ariel_heap_alloc(&vram, work_bytes, 1 << 16, &work) ||
	    !ariel_heap_alloc(&readback, (uint64_t)frames * RESULT_STRIDE, 256, &results))
		goto out;
	memset(results.cpu, 0, results.size);
	if (ariel_ring_init(&ring, &d, &upload, &readback, inflight, 64 << 10, NULL))
		goto out;
	ring.unsafe = unsafe;

	uint64_t t_run0 = ariel_now_ns();
	for (unsigned f = 0; f < frames; f++) {
		struct ariel_frame fr;
		uint64_t t0 = ariel_now_ns();
		int b = ariel_ring_begin(&ring, &fr, TIMEOUT_NS);
		if (b) {
			rc = b;
			goto out;
		}
		uint64_t t1 = ariel_now_ns();
		struct ariel_alloc pat;
		if (!ariel_frame_alloc(&fr, PATTERN_BYTES, 256, &pat))
			goto out;
		uint32_t *pp = pat.cpu;
		for (unsigned j = 0; j < PATTERN_BYTES / 4; j++)
			pp[j] = pattern(f, j);
		uint64_t res = results.va + (uint64_t)f * RESULT_STRIDE;
		ariel_cmd_timestamp(&fr.cb, res);
		ariel_cmd_fill(&fr.cb, work.va, work_bytes, f, true);
		ariel_cmd_copy(&fr.cb, res + 64, pat.va, PATTERN_BYTES, true);
		ariel_cmd_timestamp(&fr.cb, res + 8);
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		cpu_ns[f] = ariel_now_ns() - t1;     /* record + submit, excluding the slot wait */
		(void)t0;
	}
	if (ariel_ring_drain(&ring, TIMEOUT_NS)) {
		rc = 2;
		goto out;
	}
	/* the final fence signal wrote back L2, but be explicit for the very last frame */
	if (ariel_wait_gfx(&d, ring.kseq[(frames - 1) % inflight], TIMEOUT_NS)) {
		rc = 2;
		goto out;
	}
	uint64_t t_run1 = ariel_now_ns();

	/* --- verify every frame --- */
	unsigned bad_frames = 0, first_bad = 0, bad_ts = 0, overlaps = 0;
	uint64_t busy = 0, gaps = 0, max_gap = 0, gmin = UINT64_MAX, gmax = 0;
	const uint8_t *rb = results.cpu;
	for (unsigned f = 0; f < frames; f++) {
		const uint64_t *ts = (const uint64_t *)(rb + (uint64_t)f * RESULT_STRIDE);
		const uint32_t *got = (const uint32_t *)(rb + (uint64_t)f * RESULT_STRIDE + 64);
		bool ok = true;
		for (unsigned j = 0; j < PATTERN_BYTES / 4 && ok; j++)
			ok = got[j] == pattern(f, j);
		if (!ok && !bad_frames++)
			first_bad = f;
		if (ts[1] <= ts[0]) {
			bad_ts++;
			gpu_ns[f] = 0;
			continue;
		}
		gpu_ns[f] = (ts[1] - ts[0]) * 1000000ull / d.info.gpu_counter_freq;   /* kHz ticks -> ns */
		busy += gpu_ns[f];
		if (gpu_ns[f] < gmin) gmin = gpu_ns[f];
		if (gpu_ns[f] > gmax) gmax = gpu_ns[f];
		if (f) {
			const uint64_t *prev = (const uint64_t *)(rb + (uint64_t)(f - 1) * RESULT_STRIDE);
			if (ts[0] < prev[1])
				overlaps++;       /* this frame "started" before the previous one ended */
			if (ts[0] > prev[1]) {
				uint64_t g = (ts[0] - prev[1]) * 1000000ull / d.info.gpu_counter_freq;
				gaps += g;
				if (g > max_gap)
					max_gap = g;
			}
		}
	}
	const uint64_t *ts0 = (const uint64_t *)rb;
	const uint64_t *tsn = (const uint64_t *)(rb + (uint64_t)(frames - 1) * RESULT_STRIDE);
	uint64_t span = tsn[1] > ts0[0] ? (tsn[1] - ts0[0]) * 1000000ull / d.info.gpu_counter_freq : 0;

	if (unsafe) {
		printf("[info] control (no waiting): %u of %u frames hold another frame's data%s\n",
		       bad_frames, frames, bad_frames ? ": the check detects the race" :
		       ": no race observed this run (CPU did not outrun the GPU)");
	} else if (bad_frames) {
		fprintf(stderr, "[ERROR] %u of %u frames have wrong data; first is frame %u: "
			"the CPU reused a slot still in flight\n", bad_frames, frames, first_bad);
	} else {
		printf("[ok] all %u frames carried their own CPU data through the ring\n", frames);
	}
	if (bad_ts)
		printf("[warn] %u frames with unusable timestamps\n", bad_ts);
	if (unsafe) {
		printf("[info] timing statistics skipped: timestamps are corrupted by the race on purpose\n");
		rc = 0;
		goto out;
	}

	unsigned valid = frames - bad_ts;
	printf("[time] GPU per frame: min %.1f us  mean %.1f us  max %.1f us; overlapping intervals: %u\n",
	       gmin / 1e3, valid ? busy / 1e3 / valid : 0.0, gmax / 1e3, overlaps);
	uint64_t gp50 = pct(gpu_ns, frames, 0.50), gp99 = pct(gpu_ns, frames, 0.99);
	uint64_t cp50 = pct(cpu_ns, frames, 0.50), cp99 = pct(cpu_ns, frames, 0.99);
	printf("[time] GPU per frame: p50 %.1f us  p99 %.1f us  (timestamps)\n", gp50 / 1e3, gp99 / 1e3);
	printf("[time] GPU utilization: %.1f%% busy over %.2f ms; idle gaps total %.2f ms, max %.1f us\n",
	       span ? 100.0 * busy / span : 0.0, span / 1e6, gaps / 1e6, max_gap / 1e3);
	printf("[time] CPU record+submit per frame: p50 %.1f us  p99 %.1f us\n", cp50 / 1e3, cp99 / 1e3);
	printf("[time] CPU waited for a slot in %" PRIu64 " of %u frames (avg %.1f us)\n",
	       ring.waits, frames, ring.waits ? ring.wait_ns / 1e3 / ring.waits : 0.0);
	printf("[time] wall clock: %u frames in %.2f ms = %.0f frames/s\n", frames,
	       (t_run1 - t_run0) / 1e6, frames / ((t_run1 - t_run0) / 1e9));

	rc = (bad_frames && !unsafe) ? 3 : 0;

out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	free(cpu_ns);
	free(gpu_ns);
	printf("[end] exit code %d\n", rc);
	return rc;
}
