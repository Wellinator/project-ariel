/* SPDX-License-Identifier: MIT */
/*
 * ArielOS - what a start proves about the system that runs (sdk/PROPOSAL-system-update.md, point 3): os/init/init.c's
 * step 4c without its processes and its clock, tested by os/init/trial_test.c.
 *
 * The bring-up leaves what there is to settle (usr/lib/arielos/system-boot): a counted start with a good system to go
 * back to (TRIAL_COUNTED) or with none (TRIAL_ALONE), or a disk of the old layout (TRIAL_MOVE). Each function answers
 * what PID 1 does now; an answer other than TRIAL_WAIT is the only one of this boot.
 */
#ifndef ARIEL_INIT_TRIAL_H
#define ARIEL_INIT_TRIAL_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "launcher_start.h"     /* system/libs */

#define TRIAL_UP_MS   60000     /* one start of the launcher, this long: judged by its first frame */
#define TRIAL_ENDS    3         /* its ends that are a verdict */
#define TRIAL_HOLD_MS 180000    /* a shutdown's wait for system-boot: up to 120 s for an ariel-update's end
                                 * (system-boot), then one copy of the system (21 s on the board's pendrive,
                                 * os/README/boot-system.md) */

enum trial_kind { TRIAL_NONE, TRIAL_MOVE, TRIAL_ALONE, TRIAL_COUNTED };

enum trial_act {
	TRIAL_WAIT,             /* nothing yet */
	TRIAL_GOOD,             /* the system is good: the counter goes, or the disk is moved */
	TRIAL_AGAIN,            /* no evidence: the try this start used is given back */
	TRIAL_ENDED,            /* the launcher ended TRIAL_ENDS times: recorded, the board restarted; or once before
	                         * a shutdown: recorded, and the shutdown goes on */
	TRIAL_HUNG,             /* no first frame in TRIAL_UP_MS: recorded, the board restarted */
	TRIAL_SPENT             /* a restart before the launcher was started: the try is used, nobody can say why */
};

struct trial {
	enum trial_kind kind;   /* TRIAL_NONE: nothing to settle, or settled */
	int fails;              /* the launcher's ends that say something about the system */
	int blind;              /* its last ends in a row that said "no screen I can use" */
};

static inline enum trial_act trial_settled(struct trial *t, enum trial_act a)
{
	t->kind = TRIAL_NONE;
	return a;
}

/* What the launcher's exit status says of the screen, for the log, when its end is no evidence about the system; NULL: its
 * end is a failure. status: WEXITSTATUS, or -1 for a signal. */
static inline const char *trial_blind(int status)
{
	return status == LAUNCHER_NO_MONITOR ? "no monitor connected" :
	       status == LAUNCHER_SCREEN_UNUSABLE ? "a screen the launcher cannot use" : NULL;
}

/* The launcher's first frame, by the file it leaves (LAUNCHER_SHOWN). Before each start the file goes, so that not even a
 * pid used again makes an earlier start's frame this one's; after it, only the pid that runs is believed. */
static inline void trial_starts(const char *path) { unlink(path); }
static inline int trial_shown(const char *path, int pid)
{
	char w[32];
	FILE *f = pid > 0 ? fopen(path, "re") : NULL;
	if (!f)
		return 0;
	const int got = fgets(w, sizeof(w), f) != NULL;
	fclose(f);
	return got && atoi(w) == pid;
}

/* The launcher ended by itself; blind: trial_blind() has a word for it. That is no evidence, so only TRIAL_ENDS of them in
 * a row end the matter: one among failures must not hide them, nor be taken for one. A system with nothing to go back to is never restarted for
 * its failures (PID 1's own give-up stops the launcher). */
static inline enum trial_act trial_end(struct trial *t, int blind)
{
	if (t->kind != TRIAL_ALONE && t->kind != TRIAL_COUNTED)
		return TRIAL_WAIT;
	if (blind)
		return ++t->blind >= TRIAL_ENDS ? trial_settled(t, TRIAL_AGAIN) : TRIAL_WAIT;
	t->blind = 0;
	return ++t->fails >= TRIAL_ENDS && t->kind == TRIAL_COUNTED ? trial_settled(t, TRIAL_ENDED) : TRIAL_WAIT;
}

/* The launcher has run ran_ms since its start; shown: its first frame reached the screen. */
static inline enum trial_act trial_look(struct trial *t, int64_t ran_ms, int shown)
{
	if (t->kind == TRIAL_NONE || ran_ms < TRIAL_UP_MS)
		return TRIAL_WAIT;
	if (shown)
		return trial_settled(t, TRIAL_GOOD);
	return t->kind == TRIAL_COUNTED ? trial_settled(t, TRIAL_HUNG) : TRIAL_WAIT;
}

/* A clean power-off or restart was asked for; started: the launcher was, in this boot; shown: the one that runs has shown
 * its first frame. A launcher that failed before is a failed start, whatever the next one shows in less than its 60 s. A
 * restart with no launcher yet may be the bring-up's own, which would do it for ever if it cost nothing; a power-off
 * cannot repeat by itself. The disk of the old layout is not moved then: the copy would hold the power-off, and the next
 * start does it. */
static inline enum trial_act trial_closing(struct trial *t, int restart, int started, int shown)
{
	if (t->kind != TRIAL_ALONE && t->kind != TRIAL_COUNTED)
		return TRIAL_WAIT;
	if (t->fails)
		return trial_settled(t, TRIAL_ENDED);
	if (restart && !started)
		return trial_settled(t, TRIAL_SPENT);
	return trial_settled(t, shown ? TRIAL_GOOD : TRIAL_AGAIN);
}

/* When PID 1's loop wakes next, at the latest at `next` (its watchdog feed). In a shutdown nothing is started any more, so
 * the starts due (launcher, logd; 0: none) are left out: one already past would wake the loop at once, for ever. */
struct trial_times {
	int64_t next, launcher, logd;
	int64_t started;        /* the running launcher's start, 0: none runs */
	int closing;            /* a shutdown was asked and the bring-up has ended */
	int64_t asked;          /* since when it waits for system-boot, 0: it does not */
};
static inline int64_t trial_wake(const struct trial *t, const struct trial_times *w, int64_t now)
{
	int64_t until = w->next;
	if (w->closing) {
		if (w->asked && w->asked + TRIAL_HOLD_MS < until)
			until = w->asked + TRIAL_HOLD_MS;
		return until;
	}
	if (w->launcher && w->launcher < until)
		until = w->launcher;
	if (w->logd && w->logd < until)
		until = w->logd;
	/* past TRIAL_UP_MS with no verdict (no frame, nothing to go back to): looked at again at each feed */
	if (t->kind != TRIAL_NONE && w->started && now < w->started + TRIAL_UP_MS && w->started + TRIAL_UP_MS < until)
		until = w->started + TRIAL_UP_MS;
	return until;
}

/* The shutdown goes on without system-boot's end. */
static inline int trial_held_enough(int64_t asked, int64_t now) { return now - asked >= TRIAL_HOLD_MS; }

#endif
