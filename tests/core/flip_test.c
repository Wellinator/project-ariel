// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 1, step 4: KMS page flips on vblank, driven by the ring.
 *
 * For --seconds, every frame:
 *   1. takes a scanout buffer that is neither on screen nor queued (display.h);
 *   2. GPU (through the ring): fills it with a slowly cycling background color and
 *      draws a white vertical bar that moves 8 px per frame (one CP DMA fill per
 *      row), between two GPU timestamps;
 *   3. CPU waits for the frame's user fence (all writes in memory), spot-checks
 *      17 pixels of the buffer through the CPU mapping;
 *   4. queues a flip at the next vblank (no ASYNC: no tearing by construction).
 * Flip events report the CRTC vblank counter and timestamp of each flip.
 *
 * Objective results (no one has to watch the screen):
 *   - flips requested vs. delivered, against the frames the mode allows;
 *   - missed vblanks = sum of (sequence delta - 1) between consecutive flips;
 *   - interval between flips (vblank timestamps): p50 / p99 / max vs. the mode period;
 *   - frame ready -> on screen (includes waiting for the queued flip: +1 frame
 *     with triple buffering), GPU time per frame, CPU fence wait;
 *   - pixel spot-check before each flip (frame complete when shown);
 *   - drmModeGetCrtc: one of our framebuffers is on the CRTC (start, every 10 s, end);
 *   - heap allocations during the loop (must be 0).
 *
 * --stall-every N --stall-ms M: control. Sleeps M ms before every Nth flip, so
 * vblanks MUST be missed; the run passes only if the counter sees them.
 * --heap-fb: experimental. Scanout buffers are offsets inside one always-valid
 * VRAM heap, and submissions carry no BO list at all.
 *
 * Exit codes: 0 ok, 1 setup, 2 GPU fence timeout, 3 pixel spot-check wrong,
 * 4 scanout check failed, 9 flip event never arrived, 10 missed vblanks
 * (above --max-missed; or, in the stall control, not detected).
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/display.h"
#include "ariel/heap.h"
#include "ariel/ring.h"

#define TIMEOUT_NS      3000000000ull
#define FLIP_TIMEOUT_MS 1000
#define BAR_W           64u
#define BAR_STEP        8u
#define BAR_COLOR       0x00FFFFFFu
#define HUE_PERIOD_S    6.0         /* slow color cycle: no full-screen flashing */
#define NSAMPLES        17u

struct flip_rec {
	uint64_t frame;
	uint32_t seq;
	uint64_t vblank_ns, received_ns;
};

struct run {
	struct flip_rec *flips;
	unsigned nflips, max_flips;
	uint64_t *req_ns;                   /* per frame: when it was ready to flip */
};

static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

static void on_flip(void *arg, const struct ariel_flip_event *ev)
{
	struct run *r = arg;
	if (r->nflips < r->max_flips)
		r->flips[r->nflips++] = (struct flip_rec){ ev->user, ev->sequence, ev->vblank_ns,
							   ev->received_ns };
}

static int cmp_u64(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return x < y ? -1 : x > y;
}

/* Sorts v in place. */
static uint64_t pct(uint64_t *v, unsigned n, double p)
{
	if (!n)
		return 0;
	qsort(v, n, sizeof *v, cmp_u64);
	return v[(unsigned)(p * (n - 1) + 0.5)];
}

/* HSV (s = 1, v = 1) to XRGB8888. */
static uint32_t hue_color(double h)
{
	h -= (long)h;
	double x = h * 6.0;
	int i = (int)x;
	double f = x - i;
	unsigned up = (unsigned)(f * 255.0 + 0.5), dn = 255 - up;
	unsigned rr, gg, bb;
	switch (i % 6) {
	case 0: rr = 255; gg = up; bb = 0; break;
	case 1: rr = dn; gg = 255; bb = 0; break;
	case 2: rr = 0; gg = 255; bb = up; break;
	case 3: rr = 0; gg = dn; bb = 255; break;
	case 4: rr = up; gg = 0; bb = 255; break;
	default: rr = 255; gg = 0; bb = dn; break;
	}
	return (rr << 16) | (gg << 8) | bb;
}

int main(int argc, char **argv)
{
	unsigned nbuf = 3, inflight = 2, stall_every = 0, stall_ms = 0, max_missed = 0;
	double seconds = 60;
	bool heap_fb = false, bar = true;
	static const struct option lo[] = {
		{ "buffers", required_argument, 0, 'b' },
		{ "seconds", required_argument, 0, 's' },
		{ "in-flight", required_argument, 0, 'n' },
		{ "stall-every", required_argument, 0, 'e' },
		{ "stall-ms", required_argument, 0, 'm' },
		{ "max-missed", required_argument, 0, 'x' },
		{ "heap-fb", no_argument, 0, 'H' },
		{ "no-bar", no_argument, 0, 'B' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 'b': nbuf = (unsigned)strtoul(optarg, NULL, 0); break;
		case 's': seconds = atof(optarg); break;
		case 'n': inflight = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'e': stall_every = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'm': stall_ms = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'x': max_missed = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'H': heap_fb = true; break;
		case 'B': bar = false; break;
		default:
			printf("usage: %s [--buffers 2..%d] [--seconds S] [--in-flight 1..%d] [--heap-fb]\n"
			       "          [--stall-every N --stall-ms M] [--max-missed N] [--no-bar]\n",
			       argv[0], ARIEL_DISPLAY_MAX_FB, ARIEL_RING_MAX);
			return 1;
		}
	}
	bool control = stall_every && stall_ms;
	if (nbuf < 2 || nbuf > ARIEL_DISPLAY_MAX_FB || seconds <= 0 || seconds > 600) {
		fprintf(stderr, "[error] --buffers 2..%d, --seconds (0, 600]\n", ARIEL_DISPLAY_MAX_FB);
		return 1;
	}
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	int rc = 1;
	struct ariel_device d;
	struct ariel_display ds = { 0 };
	struct ariel_heap scan = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	amdgpu_bo_list_handle list = NULL;
	struct run run = { 0 };
	uint64_t *gpu_ns = NULL, *wait_ns = NULL;
	bool display_up = false;

	/* Primary node: KMS needs DRM master (the runner stops the graphical session). */
	if (ariel_device_open(&d, NULL, false))
		return 1;
	ariel_device_print(&d);
	if (ariel_display_open(&ds, &d))
		goto out;
	double hz = ds.refresh_hz > 1 ? ds.refresh_hz : 60.0;
	unsigned max_frames = (unsigned)(seconds * hz * 1.1) + 64;
	printf("[cfg] buffers=%u (%s) in_flight=%u seconds=%.0f bar=%s scanout=%s\n", nbuf,
	       nbuf == 2 ? "double" : nbuf == 3 ? "triple" : "quad", inflight, seconds,
	       bar ? "yes" : "no", heap_fb ? "always-valid heap, no BO list (experimental)"
					   : "own BOs + persistent BO list");
	if (control)
		printf("[cfg] CONTROL: sleeping %u ms before every %u-th flip; missed vblanks are expected\n",
		       stall_ms, stall_every);

	/* --- everything is allocated here, once --- */
	run.max_flips = max_frames;
	run.flips = calloc(max_frames, sizeof *run.flips);
	run.req_ns = calloc(max_frames, sizeof *run.req_ns);
	gpu_ns = calloc(max_frames, sizeof *gpu_ns);
	wait_ns = calloc(max_frames, sizeof *wait_ns);
	if (!run.flips || !run.req_ns || !gpu_ns || !wait_ns)
		goto out;

	uint32_t pitch = (uint32_t)(((uint64_t)ds.width * 4 + ARIEL_SCANOUT_PITCH_ALIGN - 1) &
				    ~(uint64_t)(ARIEL_SCANOUT_PITCH_ALIGN - 1));
	uint64_t fb_bytes = ((uint64_t)pitch * ds.height + 4095) & ~4095ull;
	if (heap_fb &&
	    ariel_heap_create(&d, &scan, "scanout", ARIEL_HEAP_VRAM,
			      nbuf * (fb_bytes + ARIEL_SCANOUT_HEAP_ALIGN), true))
		goto out;
	/* One CP DMA packet (7 dw) per bar row: ~30 KiB of commands at 1080 rows. */
	uint64_t slot_bytes = 2 * (((uint64_t)ds.height + 64) * 7 * 4 + 4096);
	if (ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD,
			      inflight * slot_bytes + (1 << 20), true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK,
			      (uint64_t)max_frames * 16 + (1 << 20), true))
		goto out;
	struct ariel_alloc ts;
	if (!ariel_heap_alloc(&readback, (uint64_t)max_frames * 16, 256, &ts))
		goto out;
	memset(ts.cpu, 0, ts.size);
	if (ariel_display_buffers(&ds, nbuf, heap_fb ? &scan : NULL))
		goto out;
	if (!heap_fb && ariel_display_bo_list(&ds, NULL, 0, &list))
		goto out;
	if (ariel_ring_init(&ring, &d, &upload, &readback, inflight, slot_bytes, list))
		goto out;
	ds.on_flip = on_flip;
	ds.on_flip_arg = &run;

	/* First frame: CPU clears buffer 0 to black and shows it with a modeset. */
	memset(ds.fb[0].mem.cpu, 0, ds.fb[0].mem.size);
	if (ariel_display_modeset(&ds, 0))
		goto out;
	display_up = true;
	if (!ariel_display_check_scanout(&ds, "after modeset")) {
		rc = 4;
		goto out;
	}

	ariel_heap_print(&upload);
	ariel_heap_print(&readback);
	if (heap_fb)
		ariel_heap_print(&scan);
	uint64_t allocs0 = upload.allocs + readback.allocs + scan.allocs;
	printf("[run] flipping for %.0f s (expect ~%.0f flips at %.3f Hz)\n", seconds, seconds * hz, hz);
	fflush(stdout);

	unsigned frames = 0, bad_frames = 0, first_bad = 0, stalls = 0, scan_fail = 0;
	uint32_t first_bad_got = 0, first_bad_want = 0;
	uint64_t t_start = ariel_now_ns(), next_check = t_start + 10000000000ull;
	uint64_t t_end = t_start + (uint64_t)(seconds * 1e9);
	while (!g_stop && frames < max_frames && ariel_now_ns() < t_end) {
		unsigned k = frames;
		int b = ariel_display_acquire(&ds, FLIP_TIMEOUT_MS);
		if (b < 0) {
			rc = 9;
			goto out;
		}
		struct ariel_scanout *fb = &ds.fb[b];
		uint32_t bg = hue_color((double)k / (hz * HUE_PERIOD_S));
		unsigned bx = (k * BAR_STEP) % (ds.width - BAR_W);

		struct ariel_frame fr;
		int w = ariel_ring_begin(&ring, &fr, TIMEOUT_NS);
		if (w) {
			rc = w;
			goto out;
		}
		uint64_t tsa = ts.va + (uint64_t)k * 16;
		ariel_cmd_timestamp(&fr.cb, tsa);
		/* CP_SYNC on the background so the bar rows are written after it. */
		ariel_cmd_fill(&fr.cb, fb->mem.va, (uint64_t)pitch * ds.height, bg, true);
		if (bar)
			for (unsigned y = 0; y < ds.height; y++)
				ariel_cmd_fill(&fr.cb, fb->mem.va + (uint64_t)y * pitch + bx * 4u,
					       BAR_W * 4u, BAR_COLOR, y == ds.height - 1);
		ariel_cmd_timestamp(&fr.cb, tsa + 8);
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		uint64_t tw = ariel_now_ns();
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		wait_ns[k] = ariel_now_ns() - tw;

		/* Spot-check: a 4x4 grid plus the bar center, read through the CPU mapping
		 * (VRAM reads are slow, ~150 ns each: 17 reads ~ 3 us). */
		const volatile uint8_t *px = fb->mem.cpu;
		for (unsigned s = 0; s < NSAMPLES; s++) {
			unsigned x, y;
			if (s < 16) {
				x = (ds.width - 1) * (s % 4) / 3;
				y = (ds.height - 1) * (s / 4) / 3;
			} else {
				x = bx + BAR_W / 2;
				y = ds.height / 2;
			}
			uint32_t want = (bar && x >= bx && x < bx + BAR_W) ? BAR_COLOR : bg;
			uint32_t got = *(const volatile uint32_t *)(px + (uint64_t)y * pitch + x * 4u) & 0x00FFFFFFu;
			if (got != want) {
				if (!bad_frames) {
					first_bad = k;
					first_bad_got = got;
					first_bad_want = want;
				}
				bad_frames++;
				break;
			}
		}

		if (control && k && k % stall_every == 0) {
			struct timespec st = { stall_ms / 1000, (long)(stall_ms % 1000) * 1000000L };
			nanosleep(&st, NULL);
			stalls++;
		}
		run.req_ns[k] = ariel_now_ns();     /* frame ready (fence reached, checked) */
		if (ariel_display_flip(&ds, (unsigned)b, k, FLIP_TIMEOUT_MS)) {
			rc = 9;
			goto out;
		}
		frames++;

		if (ariel_now_ns() >= next_check) {
			next_check += 10000000000ull;
			if (!ariel_display_check_scanout(&ds, "periodic"))
				scan_fail++;
		}
	}
	/* Let the last queued flip land. */
	while (ds.queued >= 0)
		if (ariel_display_dispatch(&ds, FLIP_TIMEOUT_MS)) {
			rc = 9;
			goto out;
		}
	uint64_t t_stop = ariel_now_ns();
	if (!ariel_display_check_scanout(&ds, "end of loop"))
		scan_fail++;
	if (ariel_ring_drain(&ring, TIMEOUT_NS)) {
		rc = 2;
		goto out;
	}
	uint64_t allocs1 = upload.allocs + readback.allocs + scan.allocs;

	/* --- analysis --- */
	unsigned nf = run.nflips;
	double wall = (t_stop - t_start) / 1e9;
	double period_ns = 1e9 / hz;
	printf("[flip] requested %u, delivered %u in %.2f s; the mode allows %.0f -> %.2f%% of vblanks used\n",
	       frames, nf, wall, wall * hz, wall > 0 ? 100.0 * nf / (wall * hz) : 0.0);

	uint64_t missed = 0, max_delta = 0, out_of_order = 0;
	unsigned nint = 0;
	uint64_t *iv = calloc(nf ? nf : 1, sizeof *iv), *lat = calloc(nf ? nf : 1, sizeof *lat);
	if (!iv || !lat)
		goto out;
	for (unsigned i = 0; i < nf; i++) {
		const struct flip_rec *f = &run.flips[i];
		lat[i] = f->received_ns - run.req_ns[f->frame];
		if (!i)
			continue;
		const struct flip_rec *p = &run.flips[i - 1];
		uint32_t dseq = f->seq - p->seq;
		if (f->frame != p->frame + 1)
			out_of_order++;
		if (dseq == 0 || dseq > 1000000) {
			out_of_order++;
			continue;
		}
		missed += dseq - 1;
		if (dseq > max_delta)
			max_delta = dseq;
		iv[nint++] = f->vblank_ns - p->vblank_ns;
	}
	uint64_t i50 = pct(iv, nint, 0.50), i99 = pct(iv, nint, 0.99);
	uint64_t imin = nint ? iv[0] : 0, imax = nint ? iv[nint - 1] : 0;
	unsigned long_iv = 0;
	for (unsigned i = 0; i < nint; i++)
		long_iv += iv[i] > period_ns * 1.5;
	printf("[vblank] missed vblanks: %" PRIu64 " over %u flip intervals (largest sequence step %" PRIu64
	       ")%s\n", missed, nint, max_delta, out_of_order ? "  WARNING: out-of-order events" : "");
	printf("[vblank] flip interval: p50 %.3f ms  p99 %.3f ms  min %.3f ms  max %.3f ms  "
	       "(mode period %.3f ms; %u intervals > 1.5 periods)\n",
	       i50 / 1e6, i99 / 1e6, imin / 1e6, imax / 1e6, period_ns / 1e6, long_iv);
	uint64_t l50 = pct(lat, nf, 0.50), l99 = pct(lat, nf, 0.99);
	printf("[time] frame ready -> on screen (fence reached -> flip event): p50 %.3f ms  p99 %.3f ms\n",
	       l50 / 1e6, l99 / 1e6);

	unsigned ng = 0;
	for (unsigned k = 0; k < frames; k++) {
		const uint64_t *t = (const uint64_t *)((const uint8_t *)ts.cpu + (uint64_t)k * 16);
		if (t[1] > t[0])
			gpu_ns[ng++] = (t[1] - t[0]) * 1000000ull / d.info.gpu_counter_freq;
	}
	uint64_t g50 = pct(gpu_ns, ng, 0.50), g99 = pct(gpu_ns, ng, 0.99);
	printf("[time] GPU per frame (%s): p50 %.1f us  p99 %.1f us  max %.1f us  (%u/%u timestamps valid)\n",
	       bar ? "background + bar rows" : "background", g50 / 1e3, g99 / 1e3,
	       ng ? gpu_ns[ng - 1] / 1e3 : 0.0, ng, frames);
	uint64_t w50 = pct(wait_ns, frames, 0.50), w99 = pct(wait_ns, frames, 0.99);
	printf("[time] CPU wait for the frame fence: p50 %.1f us  p99 %.1f us\n", w50 / 1e3, w99 / 1e3);
	printf("[mem] heap allocations during the loop: %" PRIu64 " (no kernel memory calls in the loop)\n",
	       allocs1 - allocs0);
	printf("[kms] EBUSY retries: %" PRIu64 "; scanout check failures: %u\n", ds.flip_ebusy, scan_fail);

	if (bad_frames)
		fprintf(stderr, "[ERROR] %u of %u frames failed the pixel spot-check before the flip; first "
			"frame %u: 0x%06x, expected 0x%06x\n", bad_frames, frames, first_bad,
			first_bad_got, first_bad_want);
	else
		printf("[ok] pixel spot-check passed on all %u frames before their flip\n", frames);

	rc = 0;
	if (control) {
		printf("[info] control: %u stalls of %u ms injected; %" PRIu64 " missed vblanks detected\n",
		       stalls, stall_ms, missed);
		if (missed < stalls) {
			fprintf(stderr, "[ERROR] control: fewer missed vblanks than stalls; the counter does not "
					"see them\n");
			rc = 10;
		} else {
			printf("[ok] control: the missed-vblank counter detects the injected stalls\n");
		}
	} else if (missed > max_missed) {
		fprintf(stderr, "[ERROR] %" PRIu64 " missed vblanks (allowed %u)\n", missed, max_missed);
		rc = 10;
	} else {
		printf("[ok] no more than %u missed vblanks: one new frame on every vblank\n", max_missed);
	}
	if (out_of_order)
		rc = rc ? rc : 9;
	if (allocs1 != allocs0 && !rc)
		rc = 1;
	if (scan_fail && !rc)
		rc = 4;
	if (bad_frames)
		rc = 3;
	free(iv);
	free(lat);

out:
	if (display_up || ds.dev)
		ariel_display_close(&ds);
	if (list)
		amdgpu_bo_list_destroy(list);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&scan);
	ariel_device_close(&d);
	free(run.flips);
	free(run.req_ns);
	free(gpu_ns);
	free(wait_ns);
	printf("[end] exit code %d\n", rc);
	return rc;
}
