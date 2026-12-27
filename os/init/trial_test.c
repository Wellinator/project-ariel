/* SPDX-License-Identifier: MIT */
/*
 * ArielOS - os/init/trial.h on the PC: what a start proves about a new system, and PID 1's wait in a shutdown, on a
 * made-up clock.
 *
 *   cc -o trial_test os/init/trial_test.c && ./trial_test
 *
 * Controls: the rules of before (any end is a failure; up for 60 s is good; the starts due wake the loop in a shutdown
 * too) judged by the same facts, each seen to differ. Exit 0: every check as expected.
 */
#include <stdio.h>
#include "trial.h"

static int bad;
static void ck(int ok, const char *what)
{
	printf("[%s] %s\n", ok ? "ok" : "bad", what);
	bad += !ok;
}

/* the launcher's ends, "m" no monitor, "f" any other: the first verdict, and in *at after how many ends */
static enum trial_act ends(enum trial_kind k, const char *s, int *at)
{
	struct trial t = { .kind = k };
	for (*at = 1; *s; s++, ++*at) {
		const enum trial_act a = trial_end(&t, *s == 'm');
		if (a != TRIAL_WAIT)
			return t.kind == TRIAL_NONE && trial_closing(&t, 1) == TRIAL_WAIT ? a : TRIAL_WAIT;  /* once a boot */
	}
	return TRIAL_WAIT;
}
/* the loop's wakes in `ms` of a shutdown that waits, both starts due since before; old: they count, as before */
static int wakes(int ms, int old)
{
	const struct trial t = { 0 };
	struct trial_times w = { .next = 20000, .launcher = 500, .logd = 700, .closing = !old, .asked = 1000 };
	int n = 0;
	for (int64_t now = 1000; now < 1000 + ms; n++) {
		if (now >= w.next)
			w.next = now + 20000;
		const int64_t until = trial_wake(&t, &w, now);
		now = until > now ? until : now + 1;
	}
	return n;
}

int main(void)
{
	int at;
	struct trial t;

	/* the launcher's ends */
	ck(ends(TRIAL_COUNTED, "fff", &at) == TRIAL_ENDED && at == 3, "three failures: recorded, the board restarted");
	ck(ends(TRIAL_COUNTED, "ff", &at) == TRIAL_WAIT, "two: not yet");
	ck(ends(TRIAL_COUNTED, "mmm", &at) == TRIAL_AGAIN && at == 3, "no monitor three times: the try given back, no restart");
	ck(ends(TRIAL_COUNTED, "mfmmf", &at) == TRIAL_WAIT, "no monitor among two failures: neither");
	ck(ends(TRIAL_COUNTED, "mfmmff", &at) == TRIAL_ENDED && at == 6, "no monitor does not hide three failures");
	ck(ends(TRIAL_ALONE, "ffffff", &at) == TRIAL_WAIT, "nothing to go back to: no restart for failures");
	ck(ends(TRIAL_ALONE, "mmm", &at) == TRIAL_AGAIN, "nothing to go back to, no monitor: the try given back");
	ck(ends(TRIAL_NONE, "fffmmm", &at) == TRIAL_WAIT && ends(TRIAL_MOVE, "fffmmm", &at) == TRIAL_WAIT,
	   "a good system and the old layout: PID 1's give-up alone");
	ck(ends(TRIAL_COUNTED, "mmm", &at) != ends(TRIAL_COUNTED, "fff", &at),
	   "control: with every end a failure, three starts without a monitor would discard the system");

	/* the launcher runs */
	t = (struct trial){ .kind = TRIAL_COUNTED };
	ck(trial_look(&t, TRIAL_UP_MS - 1, 1) == TRIAL_WAIT && trial_look(&t, TRIAL_UP_MS, 1) == TRIAL_GOOD && t.kind == TRIAL_NONE,
	   "its first frame shown and 60 s: good, not before");
	t = (struct trial){ .kind = TRIAL_COUNTED };
	ck(trial_look(&t, TRIAL_UP_MS - 1, 0) == TRIAL_WAIT && trial_look(&t, TRIAL_UP_MS, 0) == TRIAL_HUNG,
	   "no first frame in 60 s: hung (control: up for 60 s alone was good)");
	t = (struct trial){ .kind = TRIAL_ALONE };
	ck(trial_look(&t, TRIAL_UP_MS, 0) == TRIAL_WAIT && trial_look(&t, 5 * TRIAL_UP_MS, 1) == TRIAL_GOOD,
	   "nothing to go back to: no restart, good when the frame comes late");
	t = (struct trial){ .kind = TRIAL_MOVE };
	ck(trial_look(&t, TRIAL_UP_MS, 0) == TRIAL_WAIT && trial_look(&t, TRIAL_UP_MS, 1) == TRIAL_GOOD,
	   "the old layout: moved only by a system that shows its launcher");

	/* a clean power-off or restart */
	t = (struct trial){ .kind = TRIAL_COUNTED };
	ck(trial_closing(&t, 1) == TRIAL_GOOD, "asked with the first frame shown: good");
	t = (struct trial){ .kind = TRIAL_COUNTED, .fails = 2 };
	ck(trial_closing(&t, 0) == TRIAL_AGAIN && trial_closing(&t, 0) == TRIAL_WAIT, "without it: the try given back, once");
	t = (struct trial){ .kind = TRIAL_MOVE };
	ck(trial_closing(&t, 1) == TRIAL_WAIT, "the old layout: not moved in a shutdown");
	t = (struct trial){ .kind = TRIAL_COUNTED };
	(void)(trial_end(&t, 0) + trial_end(&t, 0) + trial_end(&t, 0));
	ck(trial_closing(&t, 0) == TRIAL_WAIT, "PID 1's own restart after a failure gives nothing back");

	/* the wait */
	struct trial_times w = { .next = 1000000, .closing = 1, .asked = 5000, .launcher = 1, .logd = 1 };
	ck(trial_wake(&t, &w, 6000) == 5000 + TRIAL_HOLD_MS && !trial_held_enough(5000, 5000 + TRIAL_HOLD_MS - 1) &&
	   trial_held_enough(5000, 5000 + TRIAL_HOLD_MS), "a shutdown waits for system-boot TRIAL_HOLD_MS, then goes on");
	w.next = 20000;
	ck(trial_wake(&t, &w, 6000) == 20000, "the watchdog is fed meanwhile");
	ck(wakes(60000, 0) <= 5, "the launcher and ariel-logd ended while it waits: the loop sleeps");
	ck(wakes(1000, 1) > 900, "control: with the starts due counted it wakes every millisecond");
	t = (struct trial){ .kind = TRIAL_COUNTED };
	w = (struct trial_times){ .next = 100000, .launcher = 9000, .logd = 8000, .started = 10000 };
	ck(trial_wake(&t, &w, 7000) == 8000, "running: the first start due");
	w.launcher = w.logd = 0;
	ck(trial_wake(&t, &w, 20000) == 10000 + TRIAL_UP_MS, "running: the launcher's 60 s");
	t.kind = TRIAL_ALONE;
	ck(trial_wake(&t, &w, 10001 + TRIAL_UP_MS) == 100000, "past them with no verdict: at the next feed, no spin");

	printf("trial_test: %d bad\n", bad);
	return bad != 0;
}
