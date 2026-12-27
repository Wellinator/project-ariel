/* SPDX-License-Identifier: MIT */
/*
 * ArielOS - os/init/trial.h on the PC: what a start proves about a new system, and PID 1's wait in a shutdown, on a
 * made-up clock.
 *
 *   cc -Isystem/libs -o trial_test os/init/trial_test.c && ./trial_test
 *
 * Controls: the rules of before (any end is a failure; up for 60 s is good; the starts due wake the loop in a shutdown
 * too; a shutdown asks only whether a frame was shown; a first frame's file is any file) judged by the same facts, each
 * seen to differ. Exit 0: every check as expected.
 */
#include <stdio.h>
#include <string.h>
#include "trial.h"

static int bad;
static void ck(int ok, const char *what)
{
	printf("[%s] %s\n", ok ? "ok" : "bad", what);
	bad += !ok;
}

/* the launcher's ends, "m" no monitor, "b" a screen it cannot use, "f" any other: the first verdict, and in *at after how
 * many ends; a restart asked right after it has nothing to add */
static int status_of(char c) { return c == 'm' ? LAUNCHER_NO_MONITOR : c == 'b' ? LAUNCHER_SCREEN_UNUSABLE : 1; }
static enum trial_act ends(enum trial_kind k, const char *s, int *at)
{
	struct trial t = { .kind = k };
	for (*at = 1; *s; s++, ++*at) {
		const enum trial_act a = trial_end(&t, status_of(*s));
		if (a != TRIAL_WAIT)
			return trial_closing(&t, 1, 1, 0) == TRIAL_WAIT ? a : TRIAL_WAIT;  /* once a boot */
	}
	return TRIAL_WAIT;
}
/* a trial after these ends; *gave: how often its try was given back, -1: another verdict came */
static struct trial after(enum trial_kind k, const char *s, int *gave)
{
	struct trial t = { .kind = k };
	for (*gave = 0; *s; s++) {
		const enum trial_act a = trial_end(&t, status_of(*s));
		*gave = a == TRIAL_WAIT || *gave < 0 ? *gave : a == TRIAL_AGAIN ? *gave + 1 : -1;
	}
	return t;
}
/* the ends of a launcher every `ms`: after how many of them PID 1 gives up, 0: never in n. old: every status counts */
static int given_up(const char *s, int n, int ms, int old)
{
	struct give_up g = { 0 };
	const int len = (int)strlen(s);
	for (int i = 0; i < n; i++)
		if (trial_gives_up(&g, old ? 1 : status_of(s[i % len]), 1000 + (int64_t)i * ms))
			return i + 1;
	return 0;
}
/* the rule of before for no monitor: the third settles the start */
static enum trial_act end_before(struct trial *t) { return ++t->no_monitor >= TRIAL_ENDS ? trial_settled(t, TRIAL_AGAIN) : TRIAL_WAIT; }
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

/* the file a launcher of this pid leaves with its first frame */
static void says(const char *path, int pid)
{
	FILE *f = fopen(path, "w");
	if (f) {
		fprintf(f, "%d\n", pid);
		fclose(f);
	}
}
/* a shutdown's answer after this many failures of the launcher */
static enum trial_act closing(enum trial_kind k, int fails, int restart, int started, int shown)
{
	struct trial t = { .kind = k };
	while (fails--)
		(void)trial_end(&t, 1);
	return trial_closing(&t, restart, started, shown);
}
static enum trial_act closing_before(int shown) { return shown ? TRIAL_GOOD : TRIAL_AGAIN; }

int main(void)
{
	int at, gave;
	struct trial t;

	/* the launcher's ends */
	ck(ends(TRIAL_COUNTED, "fff", &at) == TRIAL_ENDED && at == 3, "three failures: recorded, the board restarted");
	ck(ends(TRIAL_COUNTED, "ff", &at) == TRIAL_WAIT, "two: not yet");
	ck(ends(TRIAL_COUNTED, "mmm", &at) == TRIAL_AGAIN && at == 3, "no monitor three times: the try given back, no restart");
	ck(ends(TRIAL_COUNTED, "bbb", &at) == TRIAL_AGAIN && at == 3 && ends(TRIAL_COUNTED, "bbmbb", &at) == TRIAL_WAIT,
	   "a screen it cannot use, three times in a row: the same");
	ck(ends(TRIAL_COUNTED, "mfmmf", &at) == TRIAL_WAIT, "no monitor among two failures: neither");
	ck(ends(TRIAL_COUNTED, "mfmmff", &at) == TRIAL_ENDED && at == 6, "no monitor does not hide three failures");
	ck(ends(TRIAL_ALONE, "ffffff", &at) == TRIAL_WAIT, "nothing to go back to: no restart for failures");
	ck(ends(TRIAL_ALONE, "mmm", &at) == TRIAL_AGAIN, "nothing to go back to, no monitor: the try given back");
	ck(ends(TRIAL_NONE, "fffmmm", &at) == TRIAL_WAIT && ends(TRIAL_MOVE, "fffmmm", &at) == TRIAL_WAIT,
	   "a good system and the old layout: PID 1's give-up alone");
	ck(ends(TRIAL_COUNTED, "mmm", &at) != ends(TRIAL_COUNTED, "fff", &at),
	   "control: with every end a failure, three starts without a monitor would discard the system");

	ck(trial_blind(LAUNCHER_NO_MONITOR) && trial_blind(LAUNCHER_SCREEN_UNUSABLE) &&
	   strcmp(trial_blind(LAUNCHER_NO_MONITOR), trial_blind(LAUNCHER_SCREEN_UNUSABLE)),
	   "no monitor and a screen the launcher cannot use: no evidence, each with its own words");
	ck(!trial_blind(0) && !trial_blind(1) && !trial_blind(126) && !trial_blind(127) && !trial_blind(-1),
	   "control: any other end, a signal too, is a failure");

	/* no monitor for as long as it takes, then one */
	char late[1201];
	memset(late, 'm', sizeof(late) - 1);
	late[sizeof(late) - 1] = 0;
	ck(!given_up("m", 1200, TRIAL_MONITOR_MS, 0) && !given_up("m", 1200, 10, 0), "no monitor for an hour: PID 1 never gives up");
	ck(given_up("m", 1200, TRIAL_MONITOR_MS, 1) == GIVE_UP_N, "control: with that end counted it gives up at the third");
	ck(given_up("f", 9, 1000, 0) == GIVE_UP_N && given_up("b", 9, 1000, 0) == GIVE_UP_N && given_up("mf", 9, 1000, 0) == 6 &&
	   !given_up("f", 9, GIVE_UP_MS / 2 + 1, 0), "any other end is counted as before, also with no monitor between them");
	t = after(TRIAL_COUNTED, late, &gave);
	ck(gave == 1 && t.kind == TRIAL_COUNTED && trial_look(&t, TRIAL_UP_MS - 1, 1) == TRIAL_WAIT &&
	   trial_look(&t, TRIAL_UP_MS, 1) == TRIAL_GOOD && t.kind == TRIAL_NONE,
	   "no monitor for an hour: the try given back once; then a monitor, a frame and 60 s: good");
	t = after(TRIAL_ALONE, late, &gave);
	ck(gave == 1 && trial_look(&t, TRIAL_UP_MS, 1) == TRIAL_GOOD, "the same with nothing to go back to");
	t = after(TRIAL_COUNTED, late, &gave);
	ck(trial_look(&t, TRIAL_UP_MS, 0) == TRIAL_HUNG, "then a launcher that draws nothing in its own 60 s: hung");
	t = after(TRIAL_COUNTED, "mmmmff", &gave);
	ck(gave == 1 && trial_end(&t, 1) == TRIAL_ENDED, "then three failures: recorded, the board restarted");
	t = after(TRIAL_COUNTED, "mmmmf", &gave);
	ck(trial_closing(&t, 1, 1, 1) == TRIAL_ENDED, "then one failure and a restart asked: recorded");
	t = after(TRIAL_COUNTED, "mmmm", &gave);
	ck(trial_closing(&t, 0, 1, 0) == TRIAL_WAIT && t.kind == TRIAL_NONE, "a power-off asked while it waits: nothing more to write");
	t = after(TRIAL_COUNTED, "mmmm", &gave);
	ck(trial_closing(&t, 0, 1, 1) == TRIAL_GOOD, "a power-off asked with the late monitor's frame shown: good");
	t = after(TRIAL_COUNTED, "fmmmmmm", &gave);
	ck(gave == 0 && trial_closing(&t, 1, 1, 0) == TRIAL_ENDED, "a failure, then no monitor: nothing given back, the failure counts");
	t = after(TRIAL_COUNTED, "mmmmmbb", &gave);
	ck(gave == 1 && t.kind == TRIAL_COUNTED && trial_end(&t, LAUNCHER_SCREEN_UNUSABLE) == TRIAL_AGAIN && t.kind == TRIAL_NONE,
	   "then a screen it cannot use: its own three in a row");
	t = (struct trial){ .kind = TRIAL_COUNTED };
	ck((end_before(&t), end_before(&t), end_before(&t)) == TRIAL_AGAIN && trial_look(&t, TRIAL_UP_MS, 1) == TRIAL_WAIT &&
	   trial_look(&t, TRIAL_UP_MS, 0) == TRIAL_WAIT, "control: settled at the third, a late monitor proves nothing, good or bad");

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
	ck(trial_closing(&t, 1, 1, 1) == TRIAL_GOOD, "asked with the first frame shown: good");
	t = (struct trial){ .kind = TRIAL_COUNTED };
	ck(trial_closing(&t, 1, 1, 0) == TRIAL_AGAIN && trial_closing(&t, 1, 1, 0) == TRIAL_WAIT, "without it: the try given back, once");
	t = (struct trial){ .kind = TRIAL_MOVE };
	ck(trial_closing(&t, 1, 1, 1) == TRIAL_WAIT, "the old layout: not moved in a shutdown");
	ck(closing(TRIAL_COUNTED, 1, 0, 1, 1) == TRIAL_ENDED && closing(TRIAL_COUNTED, 1, 1, 1, 1) == TRIAL_ENDED &&
	   closing(TRIAL_COUNTED, 2, 0, 1, 0) == TRIAL_ENDED && closing(TRIAL_ALONE, 1, 1, 1, 1) == TRIAL_ENDED,
	   "asked after a failure of the launcher: not good, nothing given back, whatever the next one has shown");
	ck(closing_before(1) != closing(TRIAL_COUNTED, 1, 0, 1, 1) && closing_before(0) != closing(TRIAL_COUNTED, 1, 0, 1, 0),
	   "control: by the frame alone it was good, or the try given back");
	t = (struct trial){ .kind = TRIAL_COUNTED };
	ck(trial_end(&t, LAUNCHER_NO_MONITOR) == TRIAL_WAIT && trial_closing(&t, 1, 1, 0) == TRIAL_AGAIN, "asked after a start with no monitor: given back");
	ck(closing(TRIAL_COUNTED, 0, 1, 0, 0) == TRIAL_SPENT && closing(TRIAL_ALONE, 0, 1, 0, 0) == TRIAL_SPENT,
	   "a restart before the launcher was started: the try is used");
	ck(closing(TRIAL_COUNTED, 0, 0, 0, 0) == TRIAL_AGAIN && closing(TRIAL_COUNTED, 0, 1, 1, 0) == TRIAL_AGAIN,
	   "a power-off then, or a restart once it was started: given back");
	int before = 0, now_ = 0;       /* a bring-up that restarts by itself, 3 tries, at most 20 starts looked at */
	for (int left = 3; left > 0 && before < 20; before++)
		left -= closing_before(0) != TRIAL_AGAIN;
	for (int left = 3; left > 0 && now_ < 20; now_++)
		left -= closing(TRIAL_COUNTED, 0, 1, 0, 0) != TRIAL_AGAIN;
	ck(now_ == 3 && before == 20, "a bring-up that restarts by itself: 3 starts (control: with the try given back it never ends)");
	t = (struct trial){ .kind = TRIAL_COUNTED };
	(void)(trial_end(&t, 1) + trial_end(&t, 1) + trial_end(&t, 1));
	ck(trial_closing(&t, 1, 1, 0) == TRIAL_WAIT, "PID 1's own restart after a failure gives nothing back");

	/* whose first frame: one launcher showed it and ended, the next, with this pid or the same one again, did not */
	char path[] = "/tmp/trial_shown_XXXXXX";
	const int fd = mkstemp(path);
	if (fd < 0)
		return 2;
	close(fd);
	trial_starts(path);
	ck(!trial_shown(path, 100), "a launcher that said nothing: no first frame");
	says(path, 100);
	ck(trial_shown(path, 100) && !trial_shown(path, 0), "its own word: shown, and only while it runs");
	const int stale = !access(path, F_OK), other = trial_shown(path, 101), same = trial_shown(path, 100);
	trial_starts(path);
	ck(!other && !trial_shown(path, 101) && !trial_shown(path, 100), "the next launcher showed nothing: the earlier one's frame is not its own");
	ck(stale, "control: any file there would make it so");
	ck(same, "control: without the file removed before each start, a pid used again would too");
	says(path, 100);                /* written late, by the launcher that ended */
	ck(!trial_shown(path, 101), "control of the pid: a file written after the start by another one is not believed");
	trial_starts(path);
	struct trial st = { .kind = TRIAL_COUNTED };
	(void)trial_end(&st, 1);
	ck(trial_look(&st, TRIAL_UP_MS, trial_shown(path, 101)) == TRIAL_HUNG, "and after its 60 s it is hung, not good");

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
