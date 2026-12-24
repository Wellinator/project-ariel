/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the system holding the screen, on the CPU (sdk/PROPOSAL-home-with-title-open.md
 * step 2; shell/launcher/hold.h).
 *
 * No device here: the runtime's side is a model of system/libs/videoout.c's flip worker on the
 * status page (held_watch(), step 1, checked by system/test_videoout): a thread that "page flips"
 * (a 3 ms window marked busy) every 4 ms while it has the screen, and between two flips reads the
 * page: ARIEL_SYS_DISPLAY_HELD set, it stops flipping and answers `hold` in `held_ack`; cleared,
 * it answers 0 and flips again. The launcher's commits are callbacks that record what they saw.
 *
 * Checks: the take (the launcher's modeset) runs once, after the answer, never inside a title's
 * flip, within the 100 ms bound; a runtime that never answers: no take, HOLD_NO_ANSWER at the
 * bound; the give back runs its commits with the bit still set, then the runtime answers 0 and
 * flips again; a second hold answers its own number; the Home menu's hm_publish() keeps the bit
 * (and the menu's flag); hold_back keeps the menu's flag.
 * Controls, each must be seen failing its check: (a) HOLD_CTL_NO_WAIT: the take before the answer;
 * (b) HOLD_CTL_CLEAR_FIRST: the give back's commits with the bit already cleared.
 *
 * Exit: 0 every check and every control as expected, 1 otherwise.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "launcher/hold.h"
#include "launcher/home_menu.h"

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static void control(bool check, const char *what)
{
	printf("%s control: %s\n", !check ? "[ok]   " : "[FAIL] ", what);
	fails += check;
}

/* the runtime's flip worker, modelled */
static struct {
	struct ariel_frame_ring *ring;
	int stop, mute;                 /* mute: never answers (a hung flip worker) */
	int flipping;                   /* inside a page flip */
	unsigned flips;
	bool held;
} rt;

static void *runtime(void *arg)
{
	(void)arg;
	while (!__atomic_load_n(&rt.stop, __ATOMIC_ACQUIRE)) {
		if (!__atomic_load_n(&rt.mute, __ATOMIC_ACQUIRE)) {
			const bool held = (ariel_system_flags(rt.ring) & ARIEL_SYS_DISPLAY_HELD) != 0;
			if (held)
				__atomic_store_n(&rt.ring->held_ack, __atomic_load_n(&rt.ring->hold, __ATOMIC_ACQUIRE),
				                 __ATOMIC_RELEASE);
			else if (rt.held)
				__atomic_store_n(&rt.ring->held_ack, 0u, __ATOMIC_RELEASE);
			rt.held = held;
		}
		if (!rt.held) {
			__atomic_store_n(&rt.flipping, 1, __ATOMIC_RELEASE);
			usleep(3000);
			__atomic_add_fetch(&rt.flips, 1, __ATOMIC_ACQ_REL);
			__atomic_store_n(&rt.flipping, 0, __ATOMIC_RELEASE);
		}
		usleep(1000);
	}
	return NULL;
}

/* the launcher's commits: what they saw */
static struct {
	unsigned takes, backs;
	bool take_unanswered, take_in_flip, back_unheld;
	uint32_t want;
} seen;

static int take(void *arg)
{
	struct ariel_frame_ring *ring = arg;
	seen.takes++;
	seen.take_unanswered |= ariel_system_held_ack(ring) != seen.want;
	seen.take_in_flip |= __atomic_load_n(&rt.flipping, __ATOMIC_ACQUIRE) != 0;
	return 0;
}

static int before(void *arg)
{
	struct ariel_frame_ring *ring = arg;
	seen.backs++;
	seen.back_unheld |= !(ariel_system_flags(ring) & ARIEL_SYS_DISPLAY_HELD);
	usleep(5000);                   /* the launcher's last flip landing, the overlay commit */
	seen.back_unheld |= !(ariel_system_flags(ring) & ARIEL_SYS_DISPLAY_HELD);
	return 0;
}

static double wait_ack(struct ariel_frame_ring *ring, uint32_t want, double max_ms)
{
	const uint64_t t0 = hold_now_ns();
	while (ariel_system_held_ack(ring) != want && (hold_now_ns() - t0) / 1e6 < max_ms)
		usleep(500);
	return (hold_now_ns() - t0) / 1e6;
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	struct ariel_frame_ring *ring = calloc(1, sizeof *ring);
	rt.ring = ring;
	pthread_t th;
	if (!ring || pthread_create(&th, NULL, runtime, NULL)) {
		printf("[FAIL] setup\n");
		return 1;
	}
	usleep(20000);
	char what[160];

	/* 1. a hold taken: the take after the answer, outside every flip, within the bound */
	struct hold h = { 0 };
	seen = (typeof(seen)){ .want = 1 };
	enum hold_res r = hold_take(&h, ring, HOLD_BOUND_NS, take, ring);
	snprintf(what, sizeof what, "hold 1 taken (answered after %.1f ms; bound 100 ms)", h.answer_ns / 1e6);
	expect(r == HOLD_TAKEN && h.answer_ns < HOLD_BOUND_NS, what);
	expect(seen.takes == 1 && !seen.take_unanswered && !seen.take_in_flip,
	       "hold 1: the launcher's commit once, after the answer, never inside a title's flip");
	unsigned f0 = __atomic_load_n(&rt.flips, __ATOMIC_ACQUIRE);
	usleep(30000);
	expect(__atomic_load_n(&rt.flips, __ATOMIC_ACQUIRE) == f0, "hold 1: the title flips no more while held");

	/* 2. the Home menu's publish while held: the bit kept, the menu's flag too */
	struct home_menu m;
	hm_init(&m, "T", 2);
	hm_home(&m, false, 1);
	hm_publish(&m, ring);
	expect(ariel_system_flags(ring) == (ARIEL_SYS_DISPLAY_HELD | ARIEL_SYS_UI_OVERLAID),
	       "hm_publish while held: the hold's bit kept beside the menu's flag");

	/* 3. given back: the commits with the bit set, then the runtime answers 0 and flips */
	int b = hold_back(&h, ring, before, ring);
	expect(!b && seen.backs == 1 && !seen.back_unheld, "back: the launcher's last commits made with the bit still set");
	expect(ariel_system_flags(ring) == ARIEL_SYS_UI_OVERLAID, "back: the bit cleared, the menu's flag kept");
	double ms = wait_ack(ring, 0, 1000.0);
	f0 = __atomic_load_n(&rt.flips, __ATOMIC_ACQUIRE);
	usleep(30000);
	snprintf(what, sizeof what, "back: the runtime answers 0 (%.1f ms) and flips again", ms);
	expect(ms < 100.0 && __atomic_load_n(&rt.flips, __ATOMIC_ACQUIRE) > f0, what);
	m.view = HM_CLOSED;
	hm_publish(&m, ring);

	/* 4. a second hold answers its own number */
	seen = (typeof(seen)){ .want = 2 };
	r = hold_take(&h, ring, HOLD_BOUND_NS, take, ring);
	expect(r == HOLD_TAKEN && h.seq == 2 && ariel_system_held_ack(ring) == 2 && !seen.take_unanswered,
	       "hold 2: answered with its own number");
	hold_back(&h, ring, before, ring);
	wait_ack(ring, 0, 1000.0);

	/* 5. a runtime that never answers: no take, HOLD_NO_ANSWER at the bound */
	__atomic_store_n(&rt.mute, 1, __ATOMIC_RELEASE);
	usleep(10000);
	seen = (typeof(seen)){ .want = 3 };
	r = hold_take(&h, ring, HOLD_BOUND_NS, take, ring);
	snprintf(what, sizeof what, "no answer: HOLD_NO_ANSWER after %.1f ms (the bound 100 ms), no launcher commit",
	         h.answer_ns / 1e6);
	expect(r == HOLD_NO_ANSWER && seen.takes == 0 && h.answer_ns >= HOLD_BOUND_NS && h.answer_ns < 2 * HOLD_BOUND_NS,
	       what);
	hold_flag(ring, false);
	__atomic_store_n(&rt.mute, 0, __ATOMIC_RELEASE);
	wait_ack(ring, 0, 1000.0);
	usleep(20000);

	/* 5b. who is asked: only a title whose runtime set up its block (the samples never answer) */
	{
		struct ariel_frame_ring *blank = calloc(1, sizeof *blank);
		struct hold q = { 0 };
		const bool none = !hold_title_answers(&q, NULL), raw = !hold_title_answers(&q, blank);
		ariel_frame_ring_init(blank);
		expect(none && raw && hold_title_answers(&q, blank),
		       "asked only when the title's block is set up (none, or not set up: the hold closes the title)");
		struct hold any = { .ctl = HOLD_CTL_ANY_TITLE };
		memset(blank, 0, sizeof *blank);
		control(hold_title_answers(&any, blank) == false,
		        "every title asked (HOLD_CTL_ANY_TITLE): a sample with no block is asked");
		free(blank);
	}

	/* 6. controls */
	struct hold c = { .seq = 10, .ctl = HOLD_CTL_NO_WAIT };
	bool caught = false;
	for (int i = 0; i < 20 && !caught; i++) {       /* the take at once: before the answer, or in a flip */
		seen = (typeof(seen)){ .want = c.seq + 1 };
		hold_take(&c, ring, HOLD_BOUND_NS, take, ring);
		caught = seen.take_unanswered || seen.take_in_flip;
		hold_back(&c, ring, NULL, NULL);
		wait_ack(ring, 0, 1000.0);
		usleep(2000);
	}
	control(!caught, "(a) HOLD_CTL_NO_WAIT: the launcher's commit before the title stood aside");
	struct hold d = { .seq = 30, .ctl = HOLD_CTL_CLEAR_FIRST };
	seen = (typeof(seen)){ .want = 31 };
	hold_take(&d, ring, HOLD_BOUND_NS, take, ring);
	hold_back(&d, ring, before, ring);
	control(!seen.back_unheld, "(b) HOLD_CTL_CLEAR_FIRST: the give back's commits with the bit already cleared");

	__atomic_store_n(&rt.stop, 1, __ATOMIC_RELEASE);
	pthread_join(th, NULL);
	free(ring);
	printf("%s\n", fails ? "hold_test: FAIL" : "hold_test: PASS");
	return fails ? 1 : 0;
}
