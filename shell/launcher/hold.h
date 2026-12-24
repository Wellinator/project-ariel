/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the system holding the screen while a title stays open behind
 * Home (sdk/PROPOSAL-home-with-title-open.md 1A, step 2). No device: the order of the hand-over
 * on the status page (system/libs/frame_ring.h), so shell/hold_test runs it against a model of
 * the runtime's flip worker on the CPU.
 *
 * The lease stays the title's. The launcher is the screen's owner (it controls every mode object,
 * leased ones included: linux drm_lease.c:88-94), but a commit of its own beside a title's flips
 * costs the title flips (docs/BOARD-FACTS/input-and-display.md, "The system's overlay beside a leased title's
 * flips"). So:
 *   hold_take()  the hold's number in `hold`, then ARIEL_SYS_DISPLAY_HELD; the runtime's flip worker
 *                lets its pending flip land, its flips go on the vblank clock and it answers the
 *                number in `held_ack` (system/libs/videoout.c held_watch()). Only then take()
 *                runs: the launcher's own commits (its modeset). No answer within the bound
 *                (HOLD_BOUND_NS, 100 ms: a design value, six vblanks; the runtime answered in
 *                11 ms idle and 5 ms flipping in test_videoout): take() is not run, the caller
 *                falls back to the revoke (the title then can only be closed).
 *   hold_back()  before() first, with the bit still set (the launcher's last flip landed and the
 *                overlay put back: its last commits), then the bit cleared; the runtime answers 0
 *                and shows the title's latest buffer by a modeset.
 * The other system flags (ARIEL_SYS_UI_OVERLAID, launcher/home_menu.h hm_publish()) are kept.
 *
 *   hold_title_answers()  whether to ask at all: only a title whose runtime has set up its block
 *                (ariel_frame_ring_ready: system/loader/ariel_run.c sets it up before the title
 *                runs, and system/libs/videoout.c answers holds from then on: an early look until
 *                port 1's flip worker exists, then the worker). A program that drives the display through
 *                the SDK itself (the samples of titles.conf, Triangle and Cube) never answers; the
 *                revoke then fails its next flip (ENOENT) and it ends with an error the system
 *                caused (board, 20261118-133735-shell-kms, title-pad: exit 9, AR-304). Such a
 *                title is closed by the hold instead, as before Home with the title open.
 *
 * Controls of hold_test only: HOLD_CTL_NO_WAIT (take() without the answer), HOLD_CTL_CLEAR_FIRST
 * (the bit cleared before before()), HOLD_CTL_ANY_TITLE (every title asked, its block set up or
 * not).
 */
#ifndef ARIEL_LAUNCHER_HOLD_H
#define ARIEL_LAUNCHER_HOLD_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "../../system/libs/frame_ring.h"

#define HOLD_BOUND_NS 100000000ull

enum hold_res { HOLD_TAKEN, HOLD_NO_ANSWER, HOLD_TAKE_FAILED };
enum { HOLD_CTL_NO_WAIT = 1u << 0, HOLD_CTL_CLEAR_FIRST = 1u << 1, HOLD_CTL_ANY_TITLE = 1u << 2 };

struct hold {
	uint32_t seq;                   /* the last hold's number (from 1) */
	bool on;                        /* the bit set */
	unsigned ctl;
	uint64_t answer_ns;             /* the last hold_take(): the time to the answer */
};

static inline uint64_t hold_now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/* true: the title's runtime answers holds (its block set up); false: the hold closes it */
static inline bool hold_title_answers(const struct hold *h, const struct ariel_frame_ring *ring)
{
	if (!ring)
		return false;
	return (h->ctl & HOLD_CTL_ANY_TITLE) || ariel_frame_ring_ready(ring);
}

/* the page's flags with the bit set or cleared, the others kept (the launcher is their one writer) */
static inline void hold_flag(struct ariel_frame_ring *ring, bool on)
{
	const uint32_t f = ariel_system_flags(ring);
	ariel_system_set(ring, on ? f | (uint32_t)ARIEL_SYS_DISPLAY_HELD : f & ~(uint32_t)ARIEL_SYS_DISPLAY_HELD);
}

/* Asks for the screen, waits up to bound_ns for the answer, then take(arg) (0: done). */
static inline enum hold_res hold_take(struct hold *h, struct ariel_frame_ring *ring, uint64_t bound_ns,
                                      int (*take)(void *), void *arg)
{
	h->seq++;
	__atomic_store_n(&ring->hold, h->seq, __ATOMIC_RELEASE);
	hold_flag(ring, true);
	h->on = true;
	const uint64_t t0 = hold_now_ns();
	const struct timespec ms = { 0, 1000000L };
	bool answered = (h->ctl & HOLD_CTL_NO_WAIT) != 0;
	while (!answered) {
		answered = ariel_system_held_ack(ring) == h->seq;
		if (answered || hold_now_ns() - t0 >= bound_ns)
			break;
		nanosleep(&ms, NULL);
	}
	h->answer_ns = hold_now_ns() - t0;
	if (!answered)
		return HOLD_NO_ANSWER;
	return take(arg) ? HOLD_TAKE_FAILED : HOLD_TAKEN;
}

/* Gives the screen back: before(arg) with the bit still set, then the bit cleared. Returns
 * before()'s answer (the bit is cleared either way: the title must not stay without its screen). */
static inline int hold_back(struct hold *h, struct ariel_frame_ring *ring, int (*before)(void *), void *arg)
{
	if (h->ctl & HOLD_CTL_CLEAR_FIRST)
		hold_flag(ring, false);
	const int r = before ? before(arg) : 0;
	hold_flag(ring, false);
	h->on = false;
	return r;
}

#endif
