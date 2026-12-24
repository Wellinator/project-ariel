/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - notify_test: the launcher's notification store and pop-up queue
 * (launcher/notify.h; sdk/PROPOSAL-notifications.md step 1). CPU only, a made-up clock.
 *
 * Checks:
 *   1. two posts 1 s apart: the first pops up at once for 2400 ms, the second waits and pops up at
 *      its end (2400 ms after the first post), for its own 2400 ms; nothing lost, both kept;
 *   2. a key: "Reading USB" then, under the same key while it is up, "3 titles": one entry, the
 *      pop-up redrawn in place with the new text and its time started again; a key whose entry was
 *      seen pops up again at the queue's end; a key whose entry still waits keeps its place;
 *   3. the bound: 65 posts keep 64, the first one (the oldest) gone, the 65th kept, the list's
 *      order newest first; the one popped up now is never the one dropped;
 *   4. seen: an entry is seen only after its whole time, not before;
 *   5. the bound drops by time: a seen keyed entry posted again (its id the lowest, its time the
 *      newest) is kept and still waits when the next post finds the store full; the oldest by time
 *      not up goes instead;
 *   6. an entry dropped while it waits leaves the queue: every pop-up of a full store's queue has
 *      its entry (a text), 64 pop-ups in all, and then nothing is busy;
 *   7. the source and title lines: kept as posted, cut to their bounds, replaced by a keyed update
 *      in place, "" for NULL (the system).
 * Every check runs the store at DISPLAY_MS, 2400 ms: Display Time's shortest choice (notif_draw.h
 * nb_display_ms_choices), so the times below stay those of the toast before the banner. The launcher's
 * own time, NOTIF_DISPLAY_MS (4 s, Display Time's default), is checked by shell/copy_show_test 5.
 * Controls, each must be seen failing its check: NOTIF_CTL_REPLACE fails 1 (the toast before: the
 * second post erases the first); NOTIF_CTL_NO_KEY fails 2 (two entries); NOTIF_CTL_DROP_NEW fails 3
 * (the newest dropped); NOTIF_CTL_NO_SEEN fails 4; NOTIF_CTL_DROP_BY_ID fails 5 (the re-posted key
 * dropped); NOTIF_CTL_KEEP_QUEUED fails 6 (a blank pop-up); NOTIF_CTL_KEEP_LINES fails 7.
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "launcher/notify.h"

#define MS 1000000ull
#define DISPLAY_MS 2400u                /* Display Time's shortest choice (notif_draw.h) */
#define T0 (1000ull * 1000 * MS)        /* an arbitrary start, far from 0 */

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	if (!ok)
		fails++;
}

static bool shown_is(struct notif_store *s, const char *text)
{
	const char *t = notif_shown(s);
	return text ? t && !strcmp(t, text) : !t;
}

/* 1 */
static bool queue_holds(unsigned ctl, char *why, size_t n)
{
	static struct notif_store s;
	notif_init(&s, DISPLAY_MS);
	s.ctl = ctl;
	notif_post(&s, NOTIF_T_COPIES, NOTIF_RESULT, 0, NULL, NULL, "Copied A", T0);
	const bool a0 = shown_is(&s, "Copied A");
	notif_post(&s, NOTIF_T_REPORTS, NOTIF_RESULT, 0, NULL, NULL, "Saved B", T0 + 1000 * MS);
	notif_turn(&s, T0 + 1000 * MS);
	const bool a1 = shown_is(&s, "Copied A");                       /* still the first */
	notif_turn(&s, T0 + 2399 * MS);
	const bool a2 = shown_is(&s, "Copied A");
	notif_turn(&s, T0 + 2400 * MS);
	const bool b0 = shown_is(&s, "Saved B");                        /* the second at the first's end */
	notif_turn(&s, T0 + 4799 * MS);
	const bool b1 = shown_is(&s, "Saved B");
	notif_turn(&s, T0 + 4800 * MS);
	const bool none = shown_is(&s, NULL) && !notif_busy(&s);
	const bool kept = notif_count(&s) == 2;
	snprintf(why, n, "first at once %d, kept up 1 s and 2.399 s later %d %d, the second at 2.4 s %d and to 4.799 s "
	         "%d, none at 4.8 s %d, both kept %d (%u)", a0, a1, a2, b0, b1, none, kept, notif_count(&s));
	return a0 && a1 && a2 && b0 && b1 && none && kept;
}

/* 2 */
static bool key_updates(unsigned ctl, char *why, size_t n)
{
	static struct notif_store s;
	notif_init(&s, DISPLAY_MS);
	s.ctl = ctl;
	const uint32_t id1 = notif_post(&s, NOTIF_T_STORAGE, NOTIF_PROGRESS, 7, NULL, NULL, "Reading USB", T0);
	const uint32_t id2 = notif_post(&s, NOTIF_T_STORAGE, NOTIF_RESULT, 7, NULL, NULL, "3 titles", T0 + 1000 * MS);
	const bool one = id1 == id2 && notif_count(&s) == 1;
	const bool inplace = shown_is(&s, "3 titles");
	notif_turn(&s, T0 + 3399 * MS);                                  /* its time again from 1 s: up to 3.4 s */
	const bool again = shown_is(&s, "3 titles");
	notif_turn(&s, T0 + 3400 * MS);
	const bool gone = shown_is(&s, NULL);
	notif_post(&s, NOTIF_T_STORAGE, NOTIF_RESULT, 7, NULL, NULL, "Couldn't read", T0 + 4000 * MS);    /* seen: pops up again */
	const bool requeued = shown_is(&s, "Couldn't read") && notif_count(&s) == 1;
	notif_post(&s, NOTIF_T_COPIES, NOTIF_RESULT, 9, NULL, NULL, "Copy 1", T0 + 4100 * MS);            /* waits behind it */
	notif_post(&s, NOTIF_T_COPIES, NOTIF_RESULT, 0, NULL, NULL, "Other", T0 + 4200 * MS);
	notif_post(&s, NOTIF_T_COPIES, NOTIF_RESULT, 9, NULL, NULL, "Copy 2", T0 + 4300 * MS);            /* keeps its place */
	notif_turn(&s, T0 + 6400 * MS);
	const bool place = shown_is(&s, "Copy 2");
	notif_turn(&s, T0 + 8800 * MS);
	const bool then = shown_is(&s, "Other");
	snprintf(why, n, "one entry %d (%u), redrawn in place %d, its time again %d, gone %d, a seen key again %d, a "
	         "waiting key keeps its place %d, then the other %d", one, notif_count(&s), inplace, again, gone, requeued,
	         place, then);
	return one && inplace && again && gone && requeued && place && then;
}

/* 3 */
static bool bound_holds(unsigned ctl, char *why, size_t n)
{
	static struct notif_store s;
	notif_init(&s, DISPLAY_MS);
	s.ctl = ctl;
	char t[32];
	for (unsigned i = 1; i <= NOTIF_MAX + 1; i++) {
		snprintf(t, sizeof t, "post %u", i);
		notif_post(&s, NOTIF_T_SYSTEM, NOTIF_INFO, 0, NULL, NULL, t, T0 + i * MS);
	}
	const bool count = notif_count(&s) == NOTIF_MAX;
	const struct notif *newest = notif_at(&s, 0), *oldest = notif_at(&s, NOTIF_MAX - 1);
	const bool order = newest && !strcmp(newest->text, "post 65") && oldest && !strcmp(oldest->text, "post 1");
	/* post 1 is the one up now: the oldest not up (post 2) was dropped */
	bool two = false;
	for (unsigned i = 0; i < NOTIF_MAX; i++) {
		const struct notif *e = notif_at(&s, i);
		two |= e && !strcmp(e->text, "post 2");
	}
	const bool up = shown_is(&s, "post 1");
	snprintf(why, n, "%u kept, newest \"%s\", oldest \"%s\", post 2 dropped %d, post 1 still up %d", notif_count(&s),
	         newest ? newest->text : "-", oldest ? oldest->text : "-", !two, up);
	return count && order && !two && up;
}

/* 4 */
static bool seen_after(unsigned ctl, char *why, size_t n)
{
	static struct notif_store s;
	notif_init(&s, DISPLAY_MS);
	s.ctl = ctl;
	notif_post(&s, NOTIF_T_SETTINGS, NOTIF_ERROR, 0, NULL, NULL, "Not saved", T0);
	notif_turn(&s, T0 + 2399 * MS);
	const bool before = !notif_at(&s, 0)->seen;
	notif_turn(&s, T0 + 2400 * MS);
	const bool after = notif_at(&s, 0)->seen;
	snprintf(why, n, "not seen before its end %d, seen at it %d", before, after);
	return before && after;
}

static bool has_text(struct notif_store *s, const char *text)
{
	for (unsigned i = 0; i < notif_count(s); i++)
		if (!strcmp(notif_at(s, i)->text, text))
			return true;
	return false;
}

/* 5 */
static bool drop_by_time(unsigned ctl, char *why, size_t n)
{
	static struct notif_store s;
	notif_init(&s, DISPLAY_MS);
	s.ctl = ctl;
	const uint32_t k = notif_post(&s, NOTIF_T_STORAGE, NOTIF_RESULT, 7, NULL, NULL, "USB 1", T0);   /* id 1 */
	notif_turn(&s, T0 + 2400 * MS);                                                                   /* seen */
	char t[32];
	for (unsigned i = 1; i < NOTIF_MAX; i++) {                       /* 63 more: the store full, "post 1" up */
		snprintf(t, sizeof t, "post %u", i);
		notif_post(&s, NOTIF_T_SYSTEM, NOTIF_INFO, 0, NULL, NULL, t, T0 + (3000 + i) * MS);
	}
	notif_post(&s, NOTIF_T_STORAGE, NOTIF_RESULT, 7, NULL, NULL, "USB 2", T0 + 4000 * MS);   /* seen: waits again */
	notif_post(&s, NOTIF_T_SYSTEM, NOTIF_INFO, 0, NULL, NULL, "last", T0 + 5000 * MS);       /* full: one goes */
	const bool kept = has_text(&s, "USB 2") && notif_queued_(&s, k);
	const bool oldest = !has_text(&s, "post 2") && has_text(&s, "post 1") && has_text(&s, "last");
	snprintf(why, n, "the re-posted key kept and waiting %d, post 2 (the oldest not up) dropped, post 1 (up) and the "
	         "last kept %d, %u kept", kept, oldest, notif_count(&s));
	return kept && oldest && notif_count(&s) == NOTIF_MAX;
}

/* 6 */
static bool drop_unqueues(unsigned ctl, char *why, size_t n)
{
	static struct notif_store s;
	notif_init(&s, DISPLAY_MS);
	s.ctl = ctl;
	char t[32];
	for (unsigned i = 1; i <= NOTIF_MAX + 1; i++) {                  /* post 2 dropped while it waits */
		snprintf(t, sizeof t, "post %u", i);
		notif_post(&s, NOTIF_T_SYSTEM, NOTIF_INFO, 0, NULL, NULL, t, T0 + i * MS);
	}
	unsigned pops = 0, blank = 0;
	uint64_t now = T0;
	for (unsigned r = 0; r < 2 * NOTIF_MAX && notif_busy(&s); r++) {
		if (s.cur) {
			pops++;
			blank += notif_shown(&s) == NULL;
		}
		now = s.until;
		notif_turn(&s, now);
	}
	const bool idle = !notif_busy(&s);
	snprintf(why, n, "%u pop-ups, %u blank, idle at the end %d", pops, blank, idle);
	return pops == NOTIF_MAX && !blank && idle;
}

/* 7 */
static bool lines_kept(unsigned ctl, char *why, size_t n)
{
	static struct notif_store s;
	notif_init(&s, DISPLAY_MS);
	s.ctl = ctl;
	char longt[NOTIF_TITLE_MAX + 20];
	memset(longt, 'T', sizeof longt - 1);
	longt[sizeof longt - 1] = 0;
	notif_post(&s, NOTIF_T_COPIES, NOTIF_PROGRESS, 3, NULL, notif_type_name(NOTIF_T_COPIES), "Copying", T0);
	const struct notif *e = notif_shown_entry(&s);
	const bool sys = e && !e->source[0] && !strcmp(e->title, "Downloads and Copies");
	notif_post(&s, NOTIF_T_TITLE, NOTIF_RESULT, 3, "PPSA01234", longt, "Done", T0 + 100 * MS);
	e = notif_shown_entry(&s);
	const bool upd = e && !strcmp(e->source, "PPSA01234") && strlen(e->title) == NOTIF_TITLE_MAX - 1 &&
	                 !strcmp(e->text, "Done") && notif_count(&s) == 1;
	snprintf(why, n, "the system's: source \"\" and the type's name %d; updated in place: source \"%s\", title cut to "
	         "%zu bytes, text \"%s\" %d", sys, e ? e->source : "-", e ? strlen(e->title) : 0, e ? e->text : "-", upd);
	return sys && upd;
}

int main(void)
{
	char why[800];
	printf("== notify_test: launcher/notify.h\n");
	bool ok = queue_holds(0, why, sizeof why);
	printf("        %s\n", why);
	expect(ok, "1. two posts: both pop up, one after the other, none replaced");
	ok = key_updates(0, why, sizeof why);
	printf("        %s\n", why);
	expect(ok, "2. a key: one entry updated in place; seen pops up again; waiting keeps its place");
	ok = bound_holds(0, why, sizeof why);
	printf("        %s\n", why);
	expect(ok, "3. the bound: 64 kept, the oldest not up dropped, newest first");
	ok = seen_after(0, why, sizeof why);
	printf("        %s\n", why);
	expect(ok, "4. seen only after its whole time");
	ok = drop_by_time(0, why, sizeof why);
	printf("        %s\n", why);
	expect(ok, "5. the bound drops the oldest by time, not a re-posted key's low id");
	ok = drop_unqueues(0, why, sizeof why);
	printf("        %s\n", why);
	expect(ok, "6. an entry dropped while waiting leaves the queue: no blank pop-up");
	ok = lines_kept(0, why, sizeof why);
	printf("        %s\n", why);
	expect(ok, "7. source and title kept, cut, updated in place");

	printf("== controls (each check must fail)\n");
	ok = !queue_holds(NOTIF_CTL_REPLACE, why, sizeof why);
	printf("        with NOTIF_CTL_REPLACE: %s\n", why);
	expect(ok, "control: check 1 sees the second post replace the first");
	ok = !key_updates(NOTIF_CTL_NO_KEY, why, sizeof why);
	printf("        with NOTIF_CTL_NO_KEY: %s\n", why);
	expect(ok, "control: check 2 sees keys ignored");
	ok = !bound_holds(NOTIF_CTL_DROP_NEW, why, sizeof why);
	printf("        with NOTIF_CTL_DROP_NEW: %s\n", why);
	expect(ok, "control: check 3 sees the newest dropped");
	ok = !seen_after(NOTIF_CTL_NO_SEEN, why, sizeof why);
	printf("        with NOTIF_CTL_NO_SEEN: %s\n", why);
	expect(ok, "control: check 4 sees an entry never seen");
	ok = !drop_by_time(NOTIF_CTL_DROP_BY_ID, why, sizeof why);
	printf("        with NOTIF_CTL_DROP_BY_ID: %s\n", why);
	expect(ok, "control: check 5 sees the re-posted key dropped");
	ok = !drop_unqueues(NOTIF_CTL_KEEP_QUEUED, why, sizeof why);
	printf("        with NOTIF_CTL_KEEP_QUEUED: %s\n", why);
	expect(ok, "control: check 6 sees a blank pop-up");
	ok = !lines_kept(NOTIF_CTL_KEEP_LINES, why, sizeof why);
	printf("        with NOTIF_CTL_KEEP_LINES: %s\n", why);
	expect(ok, "control: check 7 sees the old lines kept");

	printf("%s %d failure(s)\n", fails ? "[FAIL]" : "[ok]", fails);
	return fails ? 1 : 0;
}
