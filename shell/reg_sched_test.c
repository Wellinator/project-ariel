/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the scan scheduler of launcher/register.h (research/clean-room/register.md, section 2).
 *
 *   reg_sched_test           both parts
 *   reg_sched_test clock     the scheduler alone on a made-up clock: a case for each rule, asked one nanosecond
 *                            before and at the instant, then random events against a plain model
 *   reg_sched_test folders   reg_live_init / reg_live_step on real folders in a temporary directory (inotify, the
 *                            real clock), a wait of 1 s and the full scan an hour away
 *
 * Every check carries the key of its rule, printed as "FAIL [key]". The keys:
 *   wait 1, postpone 1 (further changes), immediate 2, under-title 3, root-again 4, interval 5, suspend 6,
 *   title-end 6, full-clears 7, full-again 7, oldest 8, range 9; model (all of them); folders
 * Controls: each REG_CTL_* switch of the scheduler must fail the keys it breaks (below, control()); the builds with
 * REG_SCHED_MUTATION (register.h) must fail theirs (the Makefile, check-reg-sched). Exit 0: all good, 1: not.
 */
#define _GNU_SOURCE
#include <ftw.h>
#include <limits.h>
#include <stdarg.h>
#include "launcher/register.h"

#define MS    UINT64_C(1000000)
#define SEC   (1000 * MS)
#define NONE  (-1)
#define FULL  (-2)              /* a root's own number otherwise */

enum key { K_WAIT, K_POSTPONE, K_IMMEDIATE, K_UNDER_TITLE, K_ROOT_AGAIN, K_INTERVAL, K_SUSPEND, K_TITLE_END,
           K_FULL_CLEARS, K_FULL_AGAIN, K_OLDEST, K_RANGE, K_MODEL, K_FOLDERS, K_CONTROL, KEYS };
static const char *const key_name[KEYS] = {
	"wait", "postpone", "immediate", "under-title", "root-again", "interval", "suspend", "title-end",
	"full-clears", "full-again", "oldest", "range", "model", "folders", "control",
};
static unsigned checks[KEYS], fails[KEYS];
static unsigned use_ctl;        /* the switches every scheduler below is started with */
static bool silent;             /* a control's pass: failures counted, not printed */

__attribute__((format(printf, 3, 4)))
static bool check(enum key k, bool ok, const char *fmt, ...)
{
	checks[k]++;
	if (ok)
		return true;
	fails[k]++;
	if (!silent) {
		va_list ap;
		va_start(ap, fmt);
		printf("FAIL [%s] ", key_name[k]);
		vprintf(fmt, ap);
		printf("\n");
		va_end(ap);
	}
	return false;
}

/* ---- the made-up clock ---- */

struct bench {
	struct reg_cfg c;
	struct reg_sched s;
	uint64_t t0;            /* the start; the cases count from it */
};

static void bench_open(struct bench *b, unsigned nroots, unsigned wait_s, unsigned interval_s)
{
	memset(&b->c, 0, sizeof b->c);
	b->c.nroots = nroots;
	b->c.wait_s = wait_s;
	b->c.interval_s = interval_s;
	b->t0 = 777 * SEC + 13;
	memset(&b->s, 0xa5, sizeof b->s);       /* the start owes nothing to what was there */
	reg_sched_init(&b->s, &b->c, b->t0, use_ctl);
}

static int answer(const struct bench *b, unsigned nroots, uint64_t now)
{
	unsigned r = 4242;
	const enum reg_due d = reg_sched_due(&b->s, nroots, now, &r);
	if (d == REG_DUE_ROOT)
		return (int)r;
	return d == REG_DUE_FULL ? FULL : NONE;
}

static const char *say(int a)
{
	static char buf[4][16];
	static unsigned turn;
	char *s = buf[turn++ % 4];
	snprintf(s, sizeof buf[0], a == NONE ? "nothing" : a == FULL ? "full" : "root %d", a);
	return s;
}

/* after: from the bench's start */
static void at(enum key k, const struct bench *b, uint64_t after, int want, const char *what)
{
	const int got = answer(b, b->c.nroots, b->t0 + after);
	check(k, got == want, "%s: at %.9f s %s due, not %s", what, after / 1e9, say(got), say(want));
}

/* nothing one nanosecond earlier, want at the instant */
static void from(enum key k, const struct bench *b, uint64_t after, int want, const char *what)
{
	at(k, b, after - 1, NONE, what);
	at(k, b, after, want, what);
}

static void change(struct bench *b, unsigned r, uint64_t after)
{
	reg_sched_change(&b->s, &b->c, r, b->t0 + after, false);
}

static void urgent(struct bench *b, unsigned r, uint64_t after)
{
	reg_sched_change(&b->s, &b->c, r, b->t0 + after, true);
}

static void title(struct bench *b, bool on, uint64_t after)
{
	reg_sched_title(&b->s, on, b->t0 + after);
}

static void full_done(struct bench *b, uint64_t after, bool unstable)
{
	reg_sched_full_done(&b->s, &b->c, b->t0 + after, unstable);
}

static void root_done(struct bench *b, unsigned r, uint64_t after, bool unstable)
{
	reg_sched_root_done(&b->s, &b->c, r, b->t0 + after, unstable);
}

static void rule_wait(void)
{
	struct bench b;
	bench_open(&b, 5, 7, 500);
	change(&b, 3, 20 * SEC);
	from(K_WAIT, &b, 27 * SEC, 3, "one change, wait 7 s");

	bench_open(&b, 5, 0, 500);
	at(K_WAIT, &b, 20 * SEC, NONE, "no change yet, wait 0");
	change(&b, 3, 20 * SEC);
	at(K_WAIT, &b, 20 * SEC, 3, "one change, wait 0");

	bench_open(&b, 5, 7, 500);
	change(&b, 1, 20 * SEC);
	change(&b, 1, 26 * SEC);
	from(K_POSTPONE, &b, 33 * SEC, 1, "a second change 1 s before the visit");

	bench_open(&b, 5, 7, 500);
	uint64_t t = 20 * SEC;
	for (unsigned i = 0; i < 60; i++, t += 1700 * MS) {
		change(&b, 2, t);
		at(K_POSTPONE, &b, t + 1699 * MS, NONE, "a store still writing");
	}
	from(K_POSTPONE, &b, t - 1700 * MS + 7 * SEC, 2, "the last of 60 changes");
}

static void rule_immediate(void)
{
	struct bench b;
	bench_open(&b, 4, 6, 500);
	at(K_IMMEDIATE, &b, 9 * SEC, NONE, "before the drive");
	urgent(&b, 2, 9 * SEC);
	at(K_IMMEDIATE, &b, 9 * SEC, 2, "an immediate change alone");

	bench_open(&b, 4, 6, 500);
	change(&b, 2, 9 * SEC);
	urgent(&b, 2, 11 * SEC);
	at(K_IMMEDIATE, &b, 11 * SEC, 2, "an immediate change after an ordinary one");

	bench_open(&b, 4, 6, 500);
	urgent(&b, 2, 9 * SEC);
	change(&b, 2, 9 * SEC + 1);
	from(K_IMMEDIATE, &b, 15 * SEC + 1, 2, "an ordinary change after an immediate one");

	bench_open(&b, 4, 6, 500);
	change(&b, 2, 8 * SEC);
	urgent(&b, 2, 10 * SEC);
	change(&b, 2, 12 * SEC);
	from(K_IMMEDIATE, &b, 18 * SEC, 2, "an immediate change between two ordinary ones");

	/* root 0 due at 10 s, root 1 at 11 s: told again at 13 s, root 0 is still the one due longest */
	bench_open(&b, 4, 6, 500);
	change(&b, 0, 4 * SEC);
	change(&b, 1, 5 * SEC);
	urgent(&b, 0, 13 * SEC);
	at(K_IMMEDIATE, &b, 13 * SEC, 0, "an immediate change to a root already overdue");
}

static void rule_roots(void)
{
	struct bench b;
	bench_open(&b, 3, 5, 12);
	title(&b, true, 1 * SEC);
	change(&b, 1, 40 * SEC);
	from(K_UNDER_TITLE, &b, 45 * SEC, 1, "a change while a title runs");
	root_done(&b, 1, 45 * SEC, false);
	urgent(&b, 2, 46 * SEC);
	at(K_UNDER_TITLE, &b, 46 * SEC, 2, "an immediate change while a title runs");

	bench_open(&b, 3, 5, 500);
	change(&b, 1, 10 * SEC);
	root_done(&b, 1, 16 * SEC, false);
	at(K_ROOT_AGAIN, &b, 16 * SEC, NONE, "a settled root just scanned");
	at(K_ROOT_AGAIN, &b, 499 * SEC, NONE, "a settled root long after");

	bench_open(&b, 3, 5, 500);
	change(&b, 1, 10 * SEC);
	root_done(&b, 1, 16 * SEC, true);
	from(K_ROOT_AGAIN, &b, 21 * SEC, 1, "a folder still changing");
	root_done(&b, 1, 22 * SEC, true);
	from(K_ROOT_AGAIN, &b, 27 * SEC, 1, "a folder still changing, twice");
	root_done(&b, 1, 27 * SEC, false);
	at(K_ROOT_AGAIN, &b, 400 * SEC, NONE, "a folder that settled");

	/* told at 10, 8 and 9 s, wait 5 s */
	bench_open(&b, 3, 5, 500);
	change(&b, 2, 8 * SEC);
	change(&b, 0, 9 * SEC);
	change(&b, 1, 10 * SEC);
	static const int order[] = { 2, 0, 1, NONE };
	for (unsigned i = 0; i < 4; i++) {
		at(K_OLDEST, &b, 30 * SEC, order[i], "three roots due");
		if (order[i] != NONE)
			root_done(&b, (unsigned)order[i], 30 * SEC, false);
	}
	change(&b, 1, 480 * SEC);
	at(K_OLDEST, &b, 500 * SEC, FULL, "the full scan and a root due before it");
}

static void rule_full(void)
{
	struct bench b;
	bench_open(&b, 3, 4, 9);
	uint64_t t = 9 * SEC;
	for (unsigned i = 0; i < 5; i++) {
		from(K_INTERVAL, &b, t, FULL, "the interval of 9 s");
		t += (100 + 350 * i) * MS;              /* the scan takes a while */
		full_done(&b, t, false);
		t += 9 * SEC;
	}
	/* a start again on a used state */
	change(&b, 1, 40 * SEC);
	title(&b, true, 40 * SEC);
	b.t0 += 60 * SEC;
	reg_sched_init(&b.s, &b.c, b.t0, use_ctl);
	from(K_INTERVAL, &b, 9 * SEC, FULL, "started again: no title, nothing pending");

	bench_open(&b, 3, 4, 9);
	for (unsigned r = 0; r < 3; r++)
		change(&b, r, (5 + r) * SEC);
	at(K_FULL_CLEARS, &b, 9 * SEC, FULL, "changes pending");
	full_done(&b, 9 * SEC, false);
	from(K_FULL_CLEARS, &b, 18 * SEC, FULL, "the changes a full scan covered");
	title(&b, true, 10 * SEC);
	at(K_FULL_CLEARS, &b, 90 * SEC, NONE, "the changes a full scan covered, under a title");

	bench_open(&b, 3, 4, 9);
	full_done(&b, 9 * SEC, true);
	from(K_FULL_AGAIN, &b, 13 * SEC, FULL, "still changing, wait 4 s under interval 9 s");
	full_done(&b, 13 * SEC, false);
	from(K_FULL_AGAIN, &b, 22 * SEC, FULL, "settled on the second look");
	bench_open(&b, 3, 11, 6);
	full_done(&b, 6 * SEC, true);
	from(K_FULL_AGAIN, &b, 12 * SEC, FULL, "still changing, wait 11 s over interval 6 s");
	bench_open(&b, 3, 0, 6);
	full_done(&b, 6 * SEC, true);
	at(K_FULL_AGAIN, &b, 6 * SEC, FULL, "still changing, wait 0");
}

static void rule_title(void)
{
	struct bench b;
	bench_open(&b, 3, 4, 9);
	for (uint64_t s = 2; s < 50; s++) {
		title(&b, true, s * SEC);
		at(K_SUSPEND, &b, s * SEC, NONE, "a title of 48 s, told each second");
	}
	title(&b, false, 50 * SEC);
	at(K_TITLE_END, &b, 50 * SEC, FULL, "the end of a title longer than the interval");
	full_done(&b, 50 * SEC, false);
	for (uint64_t s = 51; s < 59; s++) {
		title(&b, false, s * SEC);
		at(K_TITLE_END, &b, s * SEC, NONE, "no title, told each second");
	}
	from(K_TITLE_END, &b, 59 * SEC, FULL, "the interval after the title");

	bench_open(&b, 3, 4, 9);
	title(&b, true, 1 * SEC);
	title(&b, true, 2 * SEC);
	at(K_TITLE_END, &b, 3 * SEC - 1, NONE, "a title of 2 s still on");
	title(&b, false, 3 * SEC);
	at(K_TITLE_END, &b, 3 * SEC, FULL, "the end of a title shorter than the interval");

	bench_open(&b, 3, 4, 9);
	at(K_SUSPEND, &b, 10 * SEC, FULL, "overdue before the title");
	title(&b, true, 10 * SEC);
	at(K_SUSPEND, &b, 10 * SEC, NONE, "overdue when the title starts");
	full_done(&b, 11 * SEC, true);
	title(&b, true, 11 * SEC);
	at(K_SUSPEND, &b, 80 * SEC, NONE, "a full scan ended under the title");
}

static void rule_range(void)
{
	static const unsigned outside[] = { 3, 4, REG_MAX_ROOTS - 1, REG_MAX_ROOTS, REG_MAX_ROOTS + 1, UINT_MAX };
	struct bench b;
	bench_open(&b, 3, 4, 500);
	for (unsigned i = 0; i < sizeof outside / sizeof outside[0]; i++) {
		change(&b, outside[i], 5 * SEC);
		urgent(&b, outside[i], 5 * SEC);
		root_done(&b, outside[i], 5 * SEC, true);
	}
	at(K_RANGE, &b, 400 * SEC, NONE, "only roots that do not exist");
	change(&b, 2, 6 * SEC);
	for (unsigned i = 0; i < sizeof outside / sizeof outside[0]; i++)
		root_done(&b, outside[i], 7 * SEC, false);
	from(K_RANGE, &b, 10 * SEC, 2, "the last root that does");
	const int got = answer(&b, 2, b.t0 + 10 * SEC);
	check(K_RANGE, got == NONE, "root 2 pending, asked about 2 roots: %s due", say(got));

	bench_open(&b, REG_MAX_ROOTS, 4, 500);
	for (unsigned r = REG_MAX_ROOTS; r--;)
		change(&b, r, 5 * SEC);
	unsigned seen = 0;
	for (int a; seen <= REG_MAX_ROOTS && (a = answer(&b, REG_MAX_ROOTS, b.t0 + 9 * SEC)) >= 0; seen++)
		root_done(&b, (unsigned)a, 9 * SEC, false);
	check(K_RANGE, seen == REG_MAX_ROOTS, "every root changed: %u visits of %d", seen, REG_MAX_ROOTS);
}

/* The model: every event kept, the answer worked out from the whole list each time. */
enum what { E_CHANGE, E_URGENT, E_ON, E_OFF, E_FULL, E_ROOT };
struct event {
	enum what what;
	unsigned root;
	bool unstable;
	uint64_t t;
};
#define STEPS 250
struct history {
	struct event e[STEPS * 2];
	unsigned n;
};

/* when a root is due; UINT64_MAX: never */
static uint64_t model_root(const struct history *h, const struct reg_cfg *c, unsigned r)
{
	const uint64_t wait = c->wait_s * SEC;
	unsigned first = 0;             /* the events after the root's last scan */
	uint64_t due = UINT64_MAX;
	for (unsigned i = 0; i < h->n; i++)
		if (h->e[i].what == E_FULL || (h->e[i].what == E_ROOT && h->e[i].root == r)) {
			first = i + 1;
			due = h->e[i].what == E_ROOT && h->e[i].unstable ? h->e[i].t + wait : UINT64_MAX;
		}
	for (unsigned i = first; i < h->n; i++)         /* the latest ordinary change decides */
		if (h->e[i].what == E_CHANGE && h->e[i].root == r) {
			first = i + 1;
			due = h->e[i].t + wait;
		}
	for (unsigned i = first; i < h->n; i++)         /* unless an immediate one after it is sooner */
		if (h->e[i].what == E_URGENT && h->e[i].root == r && h->e[i].t < due)
			due = h->e[i].t;
	return due;
}

static uint64_t model_full(const struct history *h, const struct reg_cfg *c, uint64_t start)
{
	uint64_t due = start + c->interval_s * SEC;
	bool on = false;
	for (unsigned i = 0; i < h->n; i++) {
		const struct event *e = &h->e[i];
		if (e->what == E_ON)
			on = true;
		if (e->what == E_OFF) {
			on = false;
			due = e->t;
		}
		if (e->what == E_FULL)
			due = e->t + (e->unstable && c->wait_s < c->interval_s ? c->wait_s : c->interval_s) * SEC;
	}
	return on ? UINT64_MAX : due;
}

static bool agrees(const struct bench *b, const struct history *h, uint64_t now, unsigned seed)
{
	const int got = answer(b, b->c.nroots, now);
	uint64_t longest = UINT64_MAX;
	for (unsigned r = 0; r < b->c.nroots; r++) {
		const uint64_t due = model_root(h, &b->c, r);
		longest = due < longest ? due : longest;
	}
	bool ok;
	if (model_full(h, &b->c, b->t0) <= now)
		ok = got == FULL;
	else if (longest <= now)        /* of roots due since the same instant, any */
		ok = got >= 0 && model_root(h, &b->c, (unsigned)got) == longest;
	else
		ok = got == NONE;
	return check(K_MODEL, ok, "run %u, %u roots, wait %u s, interval %u s, %u events, at %.9f s: %s due, the model "
	             "disagrees", seed, b->c.nroots, b->c.wait_s, b->c.interval_s, h->n, (now - b->t0) / 1e9, say(got));
}

static uint64_t rng;
static unsigned pick(unsigned n)
{
	rng = rng * UINT64_C(6364136223846793005) + UINT64_C(1442695040888963407);
	return (unsigned)((rng >> 33) % n);
}

/* one run; false at its first disagreement */
static bool model_run(unsigned seed)
{
	static struct bench b;
	static struct history h;
	rng = seed * UINT64_C(2654435769) + 1;
	bench_open(&b, 1 + pick(seed % 4 ? 6 : REG_MAX_ROOTS), pick(13), 1 + pick(25));
	h.n = 0;
	bool on = false;
	uint64_t now = b.t0;
	for (unsigned i = 0; i < STEPS; i++) {
		/* whole seconds half of the time, so that instants meet */
		now += pick(2) ? pick(4) * SEC : pick(3000) * MS + pick(1000);
		struct event e = { .t = now, .root = pick(b.c.nroots), .unstable = pick(3) == 0 };
		const unsigned dice = pick(20);
		if (dice < 9) {
			e.what = E_CHANGE;
			reg_sched_change(&b.s, &b.c, e.root, now, false);
			h.e[h.n++] = e;
		} else if (dice < 12) {
			e.what = E_URGENT;
			reg_sched_change(&b.s, &b.c, e.root, now, true);
			h.e[h.n++] = e;
		} else if (dice < 14) {
			on = !on;
			e.what = on ? E_ON : E_OFF;
			h.e[h.n++] = e;
		}
		reg_sched_title(&b.s, on, now);
		if (!agrees(&b, &h, now, seed))
			return false;
		for (unsigned r = 0; r <= b.c.nroots; r++) {    /* and at each instant to come */
			const uint64_t due = r < b.c.nroots ? model_root(&h, &b.c, r) : model_full(&h, &b.c, b.t0);
			if (due != UINT64_MAX && due > now && (!agrees(&b, &h, due - 1, seed) || !agrees(&b, &h, due, seed)))
				return false;
		}
		const int a = answer(&b, b.c.nroots, now);
		if (a == NONE || pick(4) == 0)          /* a late turn now and then */
			continue;
		now += pick(300) * MS;                  /* the scan */
		e.t = now;
		e.what = a == FULL ? E_FULL : E_ROOT;
		e.root = a == FULL ? 0 : (unsigned)a;
		if (a == FULL)
			reg_sched_full_done(&b.s, &b.c, now, e.unstable);
		else
			reg_sched_root_done(&b.s, &b.c, e.root, now, e.unstable);
		h.e[h.n++] = e;
	}
	return true;
}

static void clock_cases(void)
{
	rule_wait();
	rule_immediate();
	rule_roots();
	rule_full();
	rule_title();
	rule_range();
}

/* the cases again with a switch on: each key named must fail */
static void control(unsigned ctl, const char *name, enum key a, enum key b)
{
	unsigned keep_checks[KEYS], keep_fails[KEYS];
	memcpy(keep_checks, checks, sizeof checks);
	memcpy(keep_fails, fails, sizeof fails);
	memset(fails, 0, sizeof fails);
	use_ctl = ctl;
	silent = true;
	clock_cases();
	use_ctl = 0;
	silent = false;
	const unsigned fa = fails[a], fb = fails[b];
	memcpy(checks, keep_checks, sizeof checks);
	memcpy(fails, keep_fails, sizeof fails);
	if (check(K_CONTROL, fa && fb, "%s: %u [%s] and %u [%s] checks failed, some of each must", name, fa, key_name[a],
	          fb, key_name[b]))
		printf("[ok] control %s: %u [%s], %u [%s] checks failed, as they must\n", name, fa, key_name[a], fb,
		       key_name[b]);
}

static void part_clock(void)
{
	clock_cases();
	unsigned bad = 0;
	for (unsigned seed = 0; seed < 600 && bad < 3; seed++)
		bad += !model_run(seed);
	control(REG_CTL_NO_EVENTS, "REG_CTL_NO_EVENTS", K_WAIT, K_IMMEDIATE);
	control(REG_CTL_NO_RETRY, "REG_CTL_NO_RETRY", K_ROOT_AGAIN, K_FULL_AGAIN);
	control(REG_CTL_NO_SUSPEND, "REG_CTL_NO_SUSPEND", K_SUSPEND, K_SUSPEND);
}

/* ---- real folders ---- */

#define LIMIT_S 20      /* a loaded machine's allowance; the time taken is printed */
static char top[64];    /* the temporary system root */

static uint64_t clock_ns(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * SEC + (uint64_t)ts.tv_nsec;
}

static const char *in_top(const char *p)
{
	static char buf[4][256];
	static unsigned turn;
	char *s = buf[turn++ % 4];
	snprintf(s, sizeof buf[0], "%s%s", top, p);
	return s;
}

static void must(bool ok, const char *what)
{
	if (ok)
		return;
	printf("FAIL [folders] %s: %s\n", what, strerror(errno));
	exit(1);
}

static void folder(const char *p)
{
	must(!mkdir(in_top(p), 0755), p);
}

static void file(const char *p, const char *text)
{
	FILE *f = fopen(in_top(p), "w");
	must(f && fputs(text, f) >= 0, p);
	must(!fclose(f), p);
}

/* a title written the way a store does, its eboot.bin last; the time just before that last file */
static uint64_t title_folder(const char *dir, const char *id)
{
	char p[160], js[64];
	folder(dir);
	snprintf(p, sizeof p, "%s/sce_sys", dir);
	folder(p);
	snprintf(p, sizeof p, "%s/sce_sys/param.json", dir);
	snprintf(js, sizeof js, "{\"titleId\":\"%s\"}", id);
	file(p, js);
	snprintf(p, sizeof p, "%s/eboot.bin", dir);
	const uint64_t t = clock_ns();
	file(p, "not a program");
	return t;
}

static bool linked(const char *id)
{
	char p[64];
	struct stat st;
	snprintf(p, sizeof p, "/user/app/%s", id);
	return !lstat(in_top(p), &st);
}

static int remove_one(const char *p, const struct stat *st, int kind, struct FTW *w)
{
	return remove(p);
}

static void remove_tree(const char *p)
{
	nftw(p, remove_one, 16, FTW_DEPTH | FTW_PHYS);
}

static void remove_top(void)
{
	if (top[0])
		remove_tree(top);
}

/* turns under a title until the app is linked or limit has passed; the turn's time, 0 when it never was */
static uint64_t until_linked(struct reg_live *l, const char *id, unsigned root, uint64_t limit)
{
	const uint64_t end = clock_ns() + limit;
	for (uint64_t now; (now = clock_ns()) < end; usleep(10000)) {
		struct reg_res res;
		const enum reg_due d = reg_live_step(l, now, true, false, &res);
		check(K_FOLDERS, d != REG_DUE_FULL, "a full scan under a title");
		if (!linked(id))
			continue;
		check(K_FOLDERS, d == REG_DUE_ROOT && l->root == root, "%s linked by another scan than root %u's", id, root);
		return now;
	}
	return 0;
}

static void installs(struct reg_live *l, const char *what, const char *dir, const char *id, unsigned root)
{
	const uint64_t wrote = title_folder(dir, id), got = until_linked(l, id, root, LIMIT_S * SEC);
	if (!check(K_FOLDERS, got, "%s: %s not linked in %d s", what, id, LIMIT_S))
		return;
	check(K_FOLDERS, got - wrote >= l->c->wait_s * SEC, "%s: %s linked after %.3f s, before the wait of %u s", what, id,
	      (got - wrote) / 1e9, l->c->wait_s);
	printf("[ok] %s: linked %.3f s after its last file (wait %u s, limit %d s)\n", what, (got - wrote) / 1e9,
	       l->c->wait_s, LIMIT_S);
}

/* the turn right after a root's folder went: that root scanned, its app's link dropped */
static void gone(struct reg_live *l, const char *what, const char *id, unsigned root)
{
	struct reg_res res;
	const uint64_t t = clock_ns();
	const enum reg_due d = reg_live_step(l, t, true, false, &res);
	if (check(K_FOLDERS, d == REG_DUE_ROOT && l->root == root && !linked(id),
	          "%s: the next turn: due %d, root %u, %s %s", what, (int)d, l->root, id,
	          linked(id) ? "still linked" : "dropped"))
		printf("[ok] %s: acted on by the next turn, %.3f ms\n", what, (clock_ns() - t) / 1e6);
}

static void part_folders(void)
{
	char name[] = "/tmp/reg_sched_XXXXXX";
	must(mkdtemp(name), "mkdtemp");
	snprintf(top, sizeof top, "%s", name);
	atexit(remove_top);
	static const char *const made[] = { "/user", "/user/app", "/data", "/data/shadowmount", "/data/near",
	                                    "/data/near/shelf", "/data/far", "/data/away" };
	for (unsigned i = 0; i < sizeof made / sizeof made[0]; i++)
		folder(made[i]);
	file("/data/shadowmount/config.ini", "scanpath=/data/near/shelf\nscanpath=/data/far/crate\n"
	     "scan_interval_seconds=3600\nstability_wait_seconds=1\n");
	static struct reg_cfg c;
	reg_config(&c, top, false, 0, 0);
	must(c.nroots == 2 && c.wait_s == 1 && c.interval_s == 3600, "the configuration");

	static struct reg_live l;
	reg_live_init(&l, &c, clock_ns(), 0);
	installs(&l, "an app under a title", "/data/near/shelf/first", "SHLF00001", 0);

	folder("/data/far/crate");
	installs(&l, "an app under a root made later", "/data/far/crate/second", "CRAT00002", 1);

	must(!rename(in_top("/data/near/shelf"), in_top("/data/away/shelf")), "rename");
	gone(&l, "a root moved away", "SHLF00001", 0);
	remove_tree(in_top("/data/far/crate"));
	gone(&l, "a root deleted", "CRAT00002", 1);

	struct reg_res res;
	const enum reg_due d = reg_live_step(&l, clock_ns(), false, false, &res);
	check(K_FOLDERS, d == REG_DUE_FULL, "the turn after the title ended: due %d, not a full scan", (int)d);
	close(l.w.fd);

	/* the watches' changes ignored: nothing links the app in three times the wait */
	folder("/data/near/shelf");
	reg_live_init(&l, &c, clock_ns(), REG_CTL_NO_EVENTS);
	title_folder("/data/near/shelf/third", "SHLF00003");
	if (check(K_CONTROL, !until_linked(&l, "SHLF00003", 0, 3 * SEC), "REG_CTL_NO_EVENTS on real folders: linked"))
		printf("[ok] control REG_CTL_NO_EVENTS on real folders: not linked in 3 s, as it must\n");
	close(l.w.fd);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	const char *part = argc > 1 ? argv[1] : "";
	const bool clock_only = !strcmp(part, "clock"), folders_only = !strcmp(part, "folders");
	if (argc > 2 || (*part && !clock_only && !folders_only)) {
		fprintf(stderr, "usage: reg_sched_test [clock | folders]\n");
		return 1;
	}
	if (!folders_only)
		part_clock();
	if (!clock_only)
		part_folders();
	unsigned total = 0, bad = 0;
	for (unsigned k = 0; k < KEYS; k++) {
		total += checks[k];
		bad += fails[k];
		if (checks[k])
			printf("%-12s %7u checks, %u failed\n", key_name[k], checks[k], fails[k]);
	}
	printf("reg_sched_test: %u checks, %u failure(s)\n", total, bad);
	return bad ? 1 : 0;
}
