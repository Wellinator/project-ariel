// SPDX-License-Identifier: MIT
/*
 * Project Ariel SDK - board-free test of ariel_display_flip()'s deadline
 * (sdk/PROPOSAL-display-flip-bound.md A): timeout_ms bounds the whole call, the EBUSY retries
 * included, and a flip the kernel still refuses at the deadline answers -EBUSY.
 *
 * No DRM device: drmModePageFlip is replaced at link time (-Wl,--wrap=drmModePageFlip) by a fake
 * that answers EBUSY a set number of times, and the display's fd is the read end of an empty pipe,
 * so ariel_display_dispatch()'s poll() times out for real (no flip event ever comes). Run by
 * `make -C sdk check`. Exit 0 = every expectation held.
 *
 * Also ariel_display_overlay_front() (sdk/PROPOSAL-home-menu-over-title.md, step 3's answer C):
 * over a display struct with two stand-in buffers, the front is the buffer the commits show and
 * the back the other one, before and after a show; NULL with no overlay. Control: the front taken
 * as the back must be seen differing.
 *
 * Control (the check sees the defect): built against the display.c before this change
 * (the one of 2026-11-13), the first case retries 1000 times, ~17 s; the alarm
 * below kills it at 2 s (exit by SIGALRM, not 0).
 */
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ariel/display.h"

static int g_checks, g_bad;
static int g_ebusy_left;        /* EBUSY answers before the fake accepts; < 0: always EBUSY */
static int g_errno = EBUSY;     /* the refusal's errno */
static int g_calls;

int __wrap_drmModePageFlip(int fd, uint32_t crtc_id, uint32_t fb_id, uint32_t flags, void *user_data)
{
	(void)fd, (void)crtc_id, (void)fb_id, (void)flags, (void)user_data;
	g_calls++;
	if (g_ebusy_left != 0) {
		if (g_ebusy_left > 0)
			g_ebusy_left--;
		errno = g_errno;
		return -1;
	}
	return 0;
}

static double now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		g_bad++;
		printf("[bad] %s: %lld, expected %lld\n", what, got, want);
	} else {
		printf("[ok] %s\n", what);
	}
}

/* a display with buffer 0 on the screen, nothing queued, the unplaced (legacy page flip) path */
static void fresh(struct ariel_display *ds, struct ariel_device *dev, int fd)
{
	memset(ds, 0, sizeof *ds);
	memset(dev, 0, sizeof *dev);
	dev->fd = fd;
	ds->dev = dev;
	ds->crtc_id = 41;
	ds->nfb = 2;
	ds->fb[0].fb_id = 100;
	ds->fb[1].fb_id = 101;
	ds->shown = 0;
	ds->queued = -1;
	ds->hotplug_fd = -1;
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	alarm(2);       /* the control's ~17 s loop ends here */
	int p[2];
	if (pipe(p)) {
		printf("[bad] pipe\n");
		return 1;
	}
	struct ariel_display ds;
	struct ariel_device dev;

	/* 1. always EBUSY: -EBUSY at the deadline. Tolerance: the last dispatch slice is cut to the
	 * time left, so the overshoot is the poll()'s wake-up and the clock's ms rounding; 40 ms
	 * covers a loaded container. */
	fresh(&ds, &dev, p[0]);
	g_ebusy_left = -1;
	double t0 = now_ms();
	int r = ariel_display_flip(&ds, 1, 7, 300);
	double took = now_ms() - t0;
	printf("[info] always EBUSY: %d after %.1f ms, %d tries\n", r, took, g_calls);
	expect("always EBUSY: answers -EBUSY", r, -EBUSY);
	expect("always EBUSY: not before the deadline (>= 300 ms)", took >= 300.0, 1);
	expect("always EBUSY: by the deadline (<= 340 ms)", took <= 340.0, 1);
	expect("always EBUSY: nothing queued", ds.queued, -1);
	expect("always EBUSY: every refusal counted", (long long)ds.flip_ebusy, g_calls);
	expect("always EBUSY: no flip requested", (long long)ds.flips_requested, 0);

	/* 2. three EBUSYs, then accepted: 0, the buffer queued, three slices (~51 ms) */
	fresh(&ds, &dev, p[0]);
	g_ebusy_left = 3;
	g_calls = 0;
	t0 = now_ms();
	r = ariel_display_flip(&ds, 1, 8, 300);
	took = now_ms() - t0;
	printf("[info] three EBUSYs: %d after %.1f ms, %d tries\n", r, took, g_calls);
	expect("three EBUSYs: accepted", r, 0);
	expect("three EBUSYs: four tries", g_calls, 4);
	expect("three EBUSYs: buffer 1 queued", ds.queued, 1);
	expect("three EBUSYs: the user value kept", (long long)ds.queued_user, 8);
	expect("three EBUSYs: three counted", (long long)ds.flip_ebusy, 3);
	expect("three EBUSYs: well within the deadline (<= 120 ms)", took <= 120.0, 1);

	/* 3. another refusal: -1 at once, not -EBUSY */
	fresh(&ds, &dev, p[0]);
	g_ebusy_left = -1;
	g_errno = EINVAL;
	g_calls = 0;
	t0 = now_ms();
	r = ariel_display_flip(&ds, 1, 9, 300);
	took = now_ms() - t0;
	expect("EINVAL: answers -1", r, -1);
	expect("EINVAL: one try", g_calls, 1);
	expect("EINVAL: at once (<= 20 ms)", took <= 20.0, 1);
	g_errno = EBUSY;

	/* 4. the previous flip's event never comes: the wait takes the deadline, -1 there, the kernel
	 * not asked (the wait and the retries share one deadline) */
	fresh(&ds, &dev, p[0]);
	ds.nfb = 3;
	ds.fb[2].fb_id = 102;
	ds.queued = 1;          /* buffer 1's flip pending */
	g_calls = 0;
	t0 = now_ms();
	r = ariel_display_flip(&ds, 2, 10, 100);
	took = now_ms() - t0;
	expect("previous flip pending: -1", r, -1);
	expect("previous flip pending: at the deadline (100-140 ms)", took >= 100.0 && took <= 140.0, 1);
	expect("previous flip pending: no flip asked of the kernel", g_calls, 0);

	/* ariel_display_overlay_front(): the shown buffer, the back the other one */
	{
		static uint32_t px0[64], px1[64];
		struct ariel_display ov;
		memset(&ov, 0, sizeof ov);
		unsigned pitch = 0;
		expect("front with no overlay: NULL", ariel_display_overlay_front(&ov, &pitch) == NULL, 1);
		ov.overlay.on = true;
		ov.overlay.buf[0].mem.cpu = px0;
		ov.overlay.buf[1].mem.cpu = px1;
		ov.overlay.buf[0].pitch = ov.overlay.buf[1].pitch = 8 * 4;
		expect("front: buffer 0 (the one shown) before any show",
		       ariel_display_overlay_front(&ov, &pitch) == px0, 1);
		expect("front: pitch in pixels", pitch, 8);
		expect("back: buffer 1", ariel_display_overlay_back(&ov, NULL) == px1, 1);
		ariel_display_overlay_show(&ov, true, 0, 0);
		expect("after a show of the drawn back: the front is buffer 1",
		       ariel_display_overlay_front(&ov, NULL) == px1, 1);
		expect("and the back buffer 0", ariel_display_overlay_back(&ov, NULL) == px0, 1);
		ariel_display_overlay_show(&ov, true, 0, 0);
		expect("a show with the back drawn again swaps back: front buffer 0",
		       ariel_display_overlay_front(&ov, NULL) == px0, 1);
		ariel_display_overlay_show(&ov, true, 0, 0);
		expect("a show with nothing drawn keeps the front", ariel_display_overlay_front(&ov, NULL) == px0, 1);
		expect("control: the back is not the front (taking one for the other is seen)",
		       ariel_display_overlay_back(&ov, NULL) == ariel_display_overlay_front(&ov, NULL), 0);
	}

	printf("test_display_flip: %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
