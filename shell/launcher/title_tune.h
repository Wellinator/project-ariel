/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a title's Patches: the rows of its option file (system/loader/option_file.h) with the user's stored
 * choices, and what a start is given (sdk/PROPOSAL-title-speed-options.md step 4; the contract with the UI track:
 * sdk/CONTRACT-title-options-ui.md). Header-only, state and rules: no drawing, no option file and no title is read
 * here. That is launcher/title_tune_look.h, which fills `at` from a job; a test of the UI needs only this header.
 *
 * Everything here is the menu thread's; there is no lock. A row is found by its index in constant time. The texts of a
 * row are valid until the next title_tune_turn: read the row again each turn, or when title_tune_gen changes.
 *
 * Stored: a line "<titleId> <option id> <value>" of launcher/title_options.h's file; the default has no line. A
 * change is in memory at once and in the file when it has rested for TUNE_REST_NS, or before at title_tune_flush: a held
 * left / right is a step every 120 ms, and each save waits for the disk (fsync). A power cut loses the changes of that
 * last second, never the file: it is replaced whole. An
 * option's id has no '_' (option_file.h), so Ariel's own lines of a title (flip_rate_cap, TUNE_TOLD, TUNE_FOR) are never one.
 *
 * An updated title (title_tune_updated) is one whose own files changed since choices last applied to it. TUNE_FOR keeps
 * what the title was then: its contentVersion and the hashes of the modules its option file named (tune_title.is),
 * written whenever there are rows and one of them is not at its default. What is there now is compared with it module by
 * module: only a contentVersion or a module known both times can tell a change. So another option file for the same
 * title changes nothing, and what cannot be known (nothing kept, no module in common) is no update.
 *
 * The last start: the runtime says once, in a memory file the title's process inherits, what became of each option it
 * was given (option_file.h, ARIEL_OPTION_FD). title_tune_turn reads it, a few turns after the start; it stays with the
 * title until its next start or another folder, in memory only. The values asked for are kept beside it as they were given,
 * by id or number: an option file read later may have other choices, or the same in another order.
 */
#ifndef ARIEL_LAUNCHER_TITLE_TUNE_H
#define ARIEL_LAUNCHER_TITLE_TUNE_H

#include "title_options.h"
#include "../../system/loader/option_file.h"

/* title_tune_test's controls (TITLE_TUNE_MUTATION): 1 the default stores a line; 2 a new name not followed; 3 a file's
 * times not judged; 4 no hash kept; 5 the hashes not judged; 6 a start is given the defaults too; 7 a rewrite drops
 * the other lines; 8 a vanished value kept; 9 the running value follows the stored one; 10 told once for all versions;
 * 11 the hash made on the menu thread; 12 "game" not judged; 14 every step saved;
 * 15 a contentVersion cut at a NUL (option_file.c's 22, built with it); 16 a row's texts freed before the next turn; 17
 * any look over an open title with no id; 18 the notice without choices; 19 a look's folder not compared; 20 a file that
 * changed while it was hashed taken; 21 a failed save not tried again; 22 a look lost to a silent drive not asked again; 23
 * a changed option file ignored; 24 contentVersion not part of the title's version; 25 no fsync (TOPTS_SYNC); 26 an option
 * file that changed taken for an updated title; 27 half an answer taken; 28 the last start's answer kept at the next; 29
 * the answer looked for once only; 30 a kept version with nothing in common taken for an update; 31 what the title was kept
 * with no choice; 32 of two answers for one row the better counts; 33 a change that cannot be kept, the file not read at the
 * start, not told; 34 one that is in memory only on purpose told; 35 a range not said to be one; 36 the first of them told at
 * each change. The last start's value (last_value): 37 the one stored now; 38 one that is gone taken for the default; 39 kept
 * as an index; 40 lost at the title's end; 41 kept at the next start; 42 of two answers for one row the later's; 43 the
 * answer's lines taken in the order asked */
#ifndef TITLE_TUNE_MUTATION
#define TITLE_TUNE_MUTATION 0
#endif
#define TUNE_BROKEN(n) (TITLE_TUNE_MUTATION == (n))

#define TUNE_TOLD       "patches_told"  /* the version of the title the user was told of (title_tune_updated) */
#define TUNE_FOR        "patches_for"   /* what the title was when choices last applied to it: a tune_title.is */
#define TUNE_IS_MODS    32u             /* the modules in it at most, the first by name */
#define TUNE_IS         (16u + TUNE_IS_MODS * 50u)
#define TUNE_SHA        65              /* a SHA-256 in hexadecimal digits, with the NUL */
#define TUNE_REST_NS    1000000000ull
#define TUNE_ID         64              /* a title id with the NUL (ARIEL_TITLE_ID_MAX) */

enum tune_state {
	TUNE_NONE,              /* no option file, or one that is refused: nothing to show */
	TUNE_LOOKING,           /* not known yet: the title's files are being looked at, or its storage does not answer */
	TUNE_OTHER,             /* an option file, but nothing in it for this version of the title */
	TUNE_KNOWN              /* the rows are there */
};

#define TUNE_LAST_UNKNOWN (-1)

/* A row as the UI gets it. */
struct title_tune_row {
	const char *id, *name, *about;
	const char *category;           /* "": none */
	bool picture;                   /* kind: false speed, true picture */
	bool live;                      /* applies: false at the next start, true at once */
	unsigned nvalues;               /* 2..256 */
	unsigned def, stored;           /* values, by index */
	int running;                    /* what the open title was started with; -1: it is not open */
	int last;                       /* the title's last start: 0 applied, else a code of enum optf_code, why not;
	                                 * TUNE_LAST_UNKNOWN: not asked for then (at its default), or not known */
	bool unsaved;                   /* the last save of the choices failed; they hold until the launcher ends */
	bool range;                     /* the values are the numbers low, low + step, ... high; else choices, and the three are 0 */
	uint32_t low, high, step;
	int last_value;                 /* the value `last` is about, by index: what the title was given then, whatever is stored
	                                 * now. -1: `last` is unknown, or the option has no such value (any more) */
};

struct tune_row {
	const struct optf_option *o;
	uint16_t def, stored, run;
	uint16_t told;                  /* 1 + the last start's code; 0: unknown */
	uint16_t tried;                 /* 1 + the value it is about; 0: unknown */
};

/* What a job found of a title. */
struct tune_data {
	struct optf_file f;             /* its writes left out */
	const struct optf_version *v;   /* NULL: none for this version of the title */
	uint32_t game;                  /* its contentVersion (title_options_game) */
	int *of;                        /* each option's row; -1: not for this version */
	struct tune_row *row;
	unsigned nrows;
	struct tune_data *next;         /* title_tune.gone */
};
struct tune_stat { int64_t size, mtime, ctime; };       /* ns; ctime: a file replaced with its old mtime kept */

struct tune_title {
	char id[TUNE_ID], dir[512];
	enum tune_state state;
	bool want;                      /* to be looked at */
	uint64_t again;                 /* not before */
	struct tune_stat file;          /* the option file read */
	char version[TUNE_SHA];         /* this version of the title (tune_version_text); "": not known */
	char is[TUNE_IS];               /* the title itself, whatever its option file says of it: "<contentVersion as a
	                                 * number>" and ",<name>:<hash>" for each module the file names, the first digits of
	                                 * the SHA-256 of its name (16) and of the module (32; "-": it is not there). "" */
	bool choices;                   /* TUNE_OTHER: the user has choices stored for it */
	struct optf_answer *answer;     /* its last start's, NULL: not known */
	unsigned nanswer;
	struct tune_line *tried;        /* what was asked for then, nanswer of them; the answer's order may be another */
	struct tune_data *d;            /* TUNE_KNOWN */
};

struct tune_hash { char *path; struct tune_stat st; char sha[TUNE_SHA]; };

struct title_tune {
	struct title_opts *o;
	struct tune_title *at;
	unsigned n, last;               /* last: the title found by the last call */
	unsigned gen;
	bool touched;                   /* changed since the last turn: the rest begins anew */
	uint64_t rest;                  /* the pending save not before */
	char failed[256];               /* why a save failed, until title_tune_save_failed gives it; "" */
	bool lost;                      /* told: the choices' file was not read at the start, so no change is kept */
	char files[4096];               /* the option files' folder */
	char hashes[4200];              /* the hashes' file; "": in memory only */
	struct tune_hash *hash;
	unsigned nhash;
	struct tune_data *gone;         /* no title's any more: freed at the next turn, a caller may hold its texts */
	struct {                        /* the answer to the last start, until it is read */
		bool on;
		int fd;
		char id[TUNE_ID];
		unsigned n;             /* the options asked for */
		struct tune_line *tried;        /* them: the title's end frees run's */
		int64_t size;           /* when it was last read */
	} answer;
	struct {                        /* the open title */
		bool open;              /* there is one, with an id or without */
		char id[TUNE_ID];       /* "": none, or one that has no Patches (titles.conf, no title id) */
		char *text, **word;     /* its --title-option words */
		unsigned nword;
	} run;
};

static inline struct tune_title *tune_find(const struct title_tune *t, const char *id)
{
	if (!id || !id[0])
		return NULL;
	if (t->last < t->n && !strcmp(t->at[t->last].id, id))
		return &t->at[t->last];
	for (unsigned i = 0; i < t->n; i++)
		if (!strcmp(t->at[i].id, id)) {
			((struct title_tune *)t)->last = i;
			return &t->at[i];
		}
	return NULL;
}

/* One word of an option line: a-z, 0-9 and '-' (option_file.h's ids; a range's value is digits). */
static inline bool tune_word(const char *a, const char *e)
{
	if (a >= e || e - a > (int)OPTF_MAX_ID)
		return false;
	for (; a < e; a++)
		if (!((*a >= 'a' && *a <= 'z') || (*a >= '0' && *a <= '9') || *a == '-'))
			return false;
	return true;
}
struct tune_line { char opt[OPTF_MAX_ID + 1], val[OPTF_MAX_ID + 1]; };
/* The line [a, e) is a choice of title id: its two words. */
static inline bool tune_choice(const char *a, const char *e, const char *id, struct tune_line *l)
{
	const size_t n = strlen(id);
	if ((size_t)(e - a) <= n || memcmp(a, id, n) || a[n] != ' ')
		return false;
	a += n + 1;
	const char *s = memchr(a, ' ', (size_t)(e - a));
	if (!s || !tune_word(a, s) || !tune_word(s + 1, e))
		return false;
	snprintf(l->opt, sizeof l->opt, "%.*s", (int)(s - a), a);
	snprintf(l->val, sizeof l->val, "%.*s", (int)(e - s - 1), s + 1);
	return true;
}

static inline unsigned tune_nvalues(const struct optf_option *o)
{
	return o->range ? (o->max - o->min) / o->step + 1 : o->nchoices;
}
static inline unsigned tune_index(const struct optf_option *o, uint32_t pick)
{
	return o->range ? (pick - o->min) / o->step : pick;
}
/* Value k as it is stored. */
static inline const char *tune_stored_text(const struct optf_option *o, unsigned k, char out[OPTF_MAX_ID + 1])
{
	if (o->range)
		snprintf(out, OPTF_MAX_ID + 1, "%u", o->min + k * o->step);
	else
		snprintf(out, OPTF_MAX_ID + 1, "%s", o->choice[k].id);
	return out;
}

/* ---- the UI's ---- */

/* Another number whenever a row, a state or an answer below may have changed. */
static inline unsigned title_tune_gen(const struct title_tune *t) { return t->gen; }

/* A title never asked for is TUNE_NONE. */
static inline enum tune_state title_tune_state(const struct title_tune *t, const char *id)
{
	const struct tune_title *e = tune_find(t, id);
	return e ? e->state : TUNE_NONE;
}

/* The rows of a title; 0 unless TUNE_KNOWN. */
static inline unsigned title_tune_count(const struct title_tune *t, const char *id)
{
	const struct tune_title *e = tune_find(t, id);
	return e && e->state == TUNE_KNOWN ? e->d->nrows : 0;
}

static inline struct tune_row *tune_row_at(const struct title_tune *t, const char *id, unsigned i)
{
	const struct tune_title *e = tune_find(t, id);
	return e && e->state == TUNE_KNOWN && i < e->d->nrows ? &e->d->row[i] : NULL;
}

/* false: there is no row i. */
static inline bool title_tune_row(const struct title_tune *t, const char *id, unsigned i, struct title_tune_row *r)
{
	const struct tune_row *w = tune_row_at(t, id, i);
	if (!w)
		return false;
	*r = (struct title_tune_row){ .id = w->o->id, .name = w->o->name, .about = w->o->about,
	        .category = w->o->category ? w->o->category : "", .picture = w->o->picture, .live = w->o->live,
	        .nvalues = tune_nvalues(w->o), .def = w->def, .stored = w->stored,
	        .running = strcmp(t->run.id, id) ? -1 : TUNE_BROKEN(9) ? w->stored : w->run,
	        .last = (int)w->told - 1, .unsaved = t->o->unsaved, .range = w->o->range && !TUNE_BROKEN(35),
	        .last_value = TUNE_BROKEN(40) && strcmp(t->run.id, id) ? -1 : TUNE_BROKEN(37) && w->tried ? w->stored : (int)w->tried - 1,
	        .low = w->o->range ? w->o->min : 0, .high = w->o->range ? w->o->max : 0, .step = w->o->range ? w->o->step : 0 };
	return true;
}

/* The text of row i's value k in out: the choice's name, or a range's number. false (out ""): there is none. */
static inline bool title_tune_value(const struct title_tune *t, const char *id, unsigned i, unsigned k,
                                    char out[OPTF_MAX_NAME + 1])
{
	const struct tune_row *w = tune_row_at(t, id, i);
	out[0] = 0;
	if (!w || k >= tune_nvalues(w->o))
		return false;
	if (w->o->range)
		snprintf(out, OPTF_MAX_NAME + 1, "%u", w->o->min + k * w->o->step);
	else
		snprintf(out, OPTF_MAX_NAME + 1, "%s", w->o->choice[k].name);
	return true;
}

/* The changes to the file now: when the screen with the rows closes (the launcher does it when a title starts and at
 * its own end). One that failed is tried again. Nothing to write costs nothing. */
static inline void title_tune_flush(struct title_tune *t)
{
	char note[4400];
	if (!t->o || !t->o->disk || !(t->o->pending || (t->o->unsaved && !TUNE_BROKEN(21))))
		return;
	const int rc = title_opts_save(t->o, note, sizeof note);
	printf("[options] the choices: %s%s\n", rc ? "NOT saved (held for this run): " : "", note);
	fflush(stdout);
	snprintf(t->failed, sizeof t->failed, "%.255s", rc ? note : "");
	t->gen++;
}

/* Why the last save failed, once in out: for a pop-up. false: none failed since the last call. A file of choices that could
 * not be read at the start is never written over: the first change is told, the later ones are not. In memory only on
 * purpose (--games) is no failure. */
static inline bool title_tune_save_failed(struct title_tune *t, char *out, size_t n)
{
	snprintf(out, n, "%s", t->failed);
	t->failed[0] = 0;
	return out[0] != 0;
}

/* What is stored of a title (tune_title.is, l characters) against what it is now. 1: it changed; 0: it did not, as far
 * as both tell; -1: they have nothing in common to compare. */
static inline int tune_differs(const char *was, size_t l, const char *is)
{
	const char *const end = was + l;
	const size_t gw = (size_t)((const char *)(memchr(was, ',', l) ? memchr(was, ',', l) : end) - was), gi = strcspn(is, ",");
	int same = TUNE_BROKEN(30) ? 1 : -1;
	if (gw && was[0] != '-' && is[0] != '-') {      /* '-': no contentVersion */
		if (gw != gi || memcmp(was, is, gw))
			return 1;
		same = 0;
	}
	for (const char *a = was + gw; a < end;) {      /* ",<16>:<hash>" */
		const char *z = memchr(a + 1, ',', (size_t)(end - a - 1));
		z = z ? z : end;
		char key[19];
		if (z - a < 19)
			break;
		memcpy(key, a, 18);
		key[18] = 0;
		const char *m = strstr(is, key);
		if (m) {
			const size_t n = strcspn(m + 1, ",") + 1;
			if (n != (size_t)(z - a) || memcmp(m, a, n))
				return 1;
			same = 0;
		}
		a = z;
	}
	return same;
}
/* A row of e is not at its default: the title is remembered as it is now. true: the text changed. */
static inline bool tune_applies(struct title_tune *t, const struct tune_title *e)
{
	size_t vl = 0;
	bool any = false;
	for (unsigned i = 0; i < e->d->nrows && !any; i++)
		any = e->d->row[i].stored != e->d->row[i].def || TUNE_BROKEN(31);
	const char *v = any && e->is[0] ? topts_value(t->o, e->id, TUNE_FOR, &vl) : NULL;
	if (!any || !e->is[0] || (v && vl == strlen(e->is) && !memcmp(v, e->is, vl)))
		return false;
	return topts_set(t->o, e->id, TUNE_FOR, e->is);
}

/* Row i set to value k; saved a moment later (above). 1: changed; 0: nothing to change, or no such row or value; -1: no
 * memory for it, the row unchanged. */
static inline int title_tune_set(struct title_tune *t, const char *id, unsigned i, unsigned k)
{
	struct tune_row *w = tune_row_at(t, id, i);
	char v[OPTF_MAX_ID + 1];
	if (!w || k >= tune_nvalues(w->o) || k == w->stored)
		return 0;
	if (!topts_set(t->o, id, w->o->id, k == w->def && !TUNE_BROKEN(1) ? NULL : tune_stored_text(w->o, k, v)))
		return -1;
	w->stored = (uint16_t)k;
	if (k != w->def)
		tune_applies(t, tune_find(t, id));
	t->gen++;
	t->o->pending = t->touched = t->o->disk;
	if (!t->o->disk && (t->o->path[0] || TUNE_BROKEN(34)) && (!t->lost || TUNE_BROKEN(36)) && !TUNE_BROKEN(33)) {
		char note[4400];
		t->lost = true;
		title_opts_save(t->o, note, sizeof note);
		printf("[options] the choices: NOT saved (held for this run): %s\n", note);
		fflush(stdout);
		snprintf(t->failed, sizeof t->failed, "%.255s", note);
	}
	if (TUNE_BROKEN(14))
		title_tune_flush(t);
	return 1;
}

/* One value on (dir 1) or back (-1); past an end: the other one (wrap), or nothing. As title_tune_set. */
static inline int title_tune_step(struct title_tune *t, const char *id, unsigned i, int dir, bool wrap)
{
	const struct tune_row *w = tune_row_at(t, id, i);
	const unsigned last = w ? tune_nvalues(w->o) - 1 : 0;
	unsigned k = w ? w->stored : 0;
	if (dir > 0)
		k = k < last ? k + 1 : wrap ? 0 : k;
	else if (dir < 0)
		k = k ? k - 1 : wrap ? last : k;
	return title_tune_set(t, id, i, k);
}

/* Row i back to its default. As title_tune_set. */
static inline int title_tune_default(struct title_tune *t, const char *id, unsigned i)
{
	const struct tune_row *w = tune_row_at(t, id, i);
	return title_tune_set(t, id, i, w ? w->def : 0);
}

/* The title itself changed since the user's choices last applied to it, and nothing of its option file is for what it is
 * now: 1 to be said, 2 said before for this version, 0 no, or it cannot be known. */
static inline int title_tune_updated(const struct title_tune *t, const char *id)
{
	const struct tune_title *e = tune_find(t, id);
	if (!e || e->state != TUNE_OTHER || (!e->choices && !TUNE_BROKEN(18)) || !e->is[0])
		return 0;
	size_t vl = 0;
	const char *v = topts_value(t->o, id, TUNE_FOR, &vl);
	if ((!v || tune_differs(v, vl, e->is) != 1) && !TUNE_BROKEN(26))
		return 0;
	v = topts_value(t->o, id, TUNE_TOLD, &vl);
	return v && (tune_differs(v, vl, e->is) != 1 || TUNE_BROKEN(10)) ? 2 : 1;
}
/* It was said: kept in the options' file, for this version only. 0, or -1 and why in note (kept in memory). */
static inline int title_tune_updated_said(struct title_tune *t, const char *id, char *note, size_t n)
{
	snprintf(note, n, "nothing to keep");
	if (title_tune_updated(t, id) != 1)
		return 0;
	if (!topts_set(t->o, id, TUNE_TOLD, tune_find(t, id)->is)) {
		snprintf(note, n, "no room for the line");
		return -1;
	}
	t->gen++;
	return title_opts_save(t->o, note, n) && t->o->path[0] ? -1 : 0;
}

/* ---- a title's start ---- */

static inline void title_tune_ended(struct title_tune *t)
{
	if (t->run.open)
		t->gen++;
	free(t->run.text);
	free(t->run.word);
	memset(&t->run, 0, sizeof t->run);
}

struct tune_raw { struct tune_line l; size_t at; };
static inline int tune_raw_cmp(const void *a, const void *b)
{
	const struct tune_raw *x = a, *y = b;
	const int c = strcmp(x->l.opt, y->l.opt);
	return c ? c : (x->at > y->at) - (x->at < y->at);
}

/* The answer to a start is not waited for any more. */
static inline void tune_answer_close(struct title_tune *t)
{
	if (t->answer.on)
		close(t->answer.fd);
	free(t->answer.tried);
	memset(&t->answer, 0, sizeof t->answer);
}
/* What is known of the title's last start: forgotten. */
static inline void tune_answer_forget(struct tune_title *e)
{
	free(e->answer);
	free(e->tried);
	e->answer = NULL;
	e->tried = NULL;
	e->nanswer = 0;
	for (unsigned i = 0; e->d && i < e->d->nrows; i++) {
		e->d->row[i].told = 0;
		if (!TUNE_BROKEN(41))
			e->d->row[i].tried = 0;
	}
}

/* Title id ("": one with no Patches, a titles.conf program) is about to start: t->run.word are the words before its folder, "--title-option" and "<id>=<value>"
 * for each choice that is not the default, none without one. Rows not known (TUNE_LOOKING, a start right after the
 * launcher's; TUNE_OTHER; no file): the stored lines as they are, the later of two; the runtime judges them itself
 * and says in the log what it did not apply. What is not in the file yet is saved first. The number of words, or -1: out of memory (none). */
static inline int title_tune_start(struct title_tune *t, const char *id)
{
	title_tune_ended(t);
	title_tune_flush(t);
	tune_answer_close(t);
	t->run.open = true;
	t->gen++;
	if (!topts_id_ok(id))
		return 0;
	struct tune_title *e = tune_find(t, id);
	if (e && !TUNE_BROKEN(28))
		tune_answer_forget(e);
	struct topts_buf b = { 0 };
	unsigned n = 0;
	char v[OPTF_MAX_ID + 1];
	if (e && e->state == TUNE_KNOWN) {
		for (unsigned i = 0; i < e->d->nrows; i++) {
			struct tune_row *w = &e->d->row[i];
			w->run = w->stored;
			if (w->stored == w->def && !TUNE_BROKEN(6))
				continue;
			tune_stored_text(w->o, w->stored, v);
			topts_put(&b, w->o->id, strlen(w->o->id));
			topts_put(&b, "=", 1);
			topts_put(&b, v, strlen(v) + 1);
			n++;
		}
	} else {
		struct topts_buf r = { 0 };
		struct tune_raw x;
		memset(&x, 0, sizeof x);
		const char *a, *z;
		for (size_t at = 0; topts_line(t->o, &at, &a, &z);)
			if (tune_choice(a, z, id, &x.l)) {
				x.at = at;
				topts_put(&r, (const char *)&x, sizeof x);
			}
		struct tune_raw *l = (struct tune_raw *)(void *)r.p;
		const size_t nl = r.n / sizeof *l;
		if (nl)
			qsort(l, nl, sizeof *l, tune_raw_cmp);
		for (size_t i = 0; i < nl; i++) {
			if (i + 1 < nl && !strcmp(l[i].l.opt, l[i + 1].l.opt))
				continue;
			topts_put(&b, l[i].l.opt, strlen(l[i].l.opt));
			topts_put(&b, "=", 1);
			topts_put(&b, l[i].l.val, strlen(l[i].l.val) + 1);
			n++;
		}
		b.failed |= r.failed;
		free(r.p);
	}
	char **w = b.failed || !n ? NULL : malloc(2 * (size_t)n * sizeof *w);
	const bool ok = !b.failed && (!n || w);
	if (!ok) {
		free(b.p);
		return -1;
	}
	snprintf(t->run.id, sizeof t->run.id, "%s", id);
	t->run.text = b.p;
	t->run.word = w;
	t->run.nword = 2 * n;
	char *s = b.p;
	for (unsigned i = 0; i < n; i++, s += strlen(s) + 1) {
		w[2 * i] = (char *)"--title-option";
		w[2 * i + 1] = s;
	}
	return (int)t->run.nword;
}

#endif /* ARIEL_LAUNCHER_TITLE_TUNE_H */
