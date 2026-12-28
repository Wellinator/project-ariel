/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: a title's Patches (launcher/patches.h struct patch_src) from the title track's functions
 * over the option files (launcher/title_tune.h; sdk/CONTRACT-title-options-ui.md). Nothing is kept here: each call is
 * one of theirs, on the menu thread. Used by launcher.c and shell/patches_tune_test.c.
 *
 *   patches_tune_src()   the source over t (the launcher's g_tune)
 *   patches_closed()     every turn: the screen just closed, in the page or in the menu: the changes to the file now
 *   patches_told()       every turn: true when a pop-up is to say that a save failed: once, until a save succeeds
 *
 *   patches_updated()    a title that is to be told of as updated, its patches off with it: true once for each version
 *
 * Controls of patches_tune_test only (PATCHES_TUNE_MUTATION): 1 gen without the file's state, 2 a range shown as choices,
 * 3 stored and default changed over, 4 no memory taken as a change, 5 the screen's end not seen, 6 wrap ignored,
 * 7 an unknown last start shown as a refusal, 8 a refusal said of a value chosen since that start,
 * 9 every failed save told of, 10 an update not kept as told of.
 */
#ifndef ARIEL_LAUNCHER_PATCHES_TUNE_H
#define ARIEL_LAUNCHER_PATCHES_TUNE_H

#include "patches.h"
#include "title_tune.h"

#ifndef PATCHES_TUNE_MUTATION
#define PATCHES_TUNE_MUTATION 0
#endif
#define PTU_BROKEN(n) (PATCHES_TUNE_MUTATION == (n))

static unsigned ptu_count(void *c, const char *id) { return title_tune_count(c, id); }

/* `unsaved` is the whole file's, and the frame-rate cap's save changes it too without title_tune_gen */
static unsigned ptu_gen(void *c)
{
	const struct title_tune *t = c;
	return title_tune_gen(t) * 2u + (t->o->unsaved && !PTU_BROKEN(1));
}

/* The codes a player can do something with, or could wonder about (the contract's table); the others are one sentence. */
static enum patch_why ptu_why(int last)
{
	switch (last) {
	case TUNE_LAST_UNKNOWN:         return PTU_BROKEN(7) ? PATCH_WHY_OTHER : PATCH_NOT_KNOWN;
	case OPTF_OK:                   return PATCH_APPLIED;
	case OPTF_OPTIONS_OVERLAP:      return PATCH_WHY_BOTH;
	case OPTF_NOT_TESTED:
	case OPTF_GAME_VERSION:
	case OPTF_RELOCATION:
	case OPTF_LOADER_TABLE:
	case OPTF_OUTSIDE_MODULE:
	case OPTF_LIVE_SEGMENT:         return PATCH_WHY_FILES;
	default:                        return PATCH_WHY_OTHER;
	}
}

static bool ptu_row(void *c, const char *id, unsigned i, struct patch_row *o)
{
	struct title_tune_row r;
	if (!title_tune_row(c, id, i, &r))
		return false;
	/* `last` is of the value the title was started with, not of one chosen since, nor of the default (nothing to apply). That
	 * value stays in the row after the title's end, but a row read again after it has 0 there, whatever it was: so with
	 * the title ended a 0 is not known, and nothing is said */
	const unsigned run = tune_row_at(c, id, i)->run;
	const bool tried = (r.stored != r.def && run == r.stored && (run || r.running >= 0)) || PTU_BROKEN(8);
	*o = (struct patch_row){ .id = r.id, .name = r.name, .about = r.about, .cat = r.category, .picture = r.picture,
	                         .range = r.range && !PTU_BROKEN(2), .n = r.nvalues,
	                         .def = PTU_BROKEN(3) ? r.stored : r.def, .v = PTU_BROKEN(3) ? r.def : r.stored,
	                         .run = r.running, .live = r.live, .why = tried ? ptu_why(r.last) : PATCH_NOT_KNOWN,
	                         .unsaved = r.unsaved };
	return true;
}

static void ptu_value(void *c, const char *id, unsigned i, unsigned k, char *out, size_t n)
{
	char v[OPTF_MAX_NAME + 1];
	title_tune_value(c, id, i, k, v);
	snprintf(out, n, "%s", v);
}

static int ptu_step(void *c, const char *id, unsigned i, int dir, bool wrap, char *note, size_t n)
{
	const int rc = title_tune_step(c, id, i, dir, wrap && !PTU_BROKEN(6));
	snprintf(note, n, "%s", rc < 0 ? "no memory, or the choices' file is full" : "");
	return rc < 0 && !PTU_BROKEN(4) ? -1 : 0;
}

static inline struct patch_src patches_tune_src(struct title_tune *t)
{
	return (struct patch_src){ t, ptu_count, ptu_gen, ptu_row, ptu_value, ptu_step };
}

/* shown: a title's Patches are on the screen now, in either place; *was: the caller's, false at first. */
static inline void patches_closed(struct title_tune *t, bool *was, bool shown)
{
	if (*was && !shown && !PTU_BROKEN(5))
		title_tune_flush(t);
	*was = shown;
}

/* *told: the caller's, false at first. Each change, and each closing of the screen, tries the save again: the failures in a
 * row are one piece of news. A file not read at the start never is saved: once until the launcher ends. */
static inline bool patches_told(struct title_tune *t, bool *told)
{
	char why[sizeof t->failed];
	const bool failed = title_tune_save_failed(t, why, sizeof why);         /* why: in the log already */
	if (t->o->disk && !t->o->unsaved)
		*told = false;
	const bool say = failed && (!*told || PTU_BROKEN(9));
	*told |= failed;
	return say;
}

/* Kept as told of before it is said: one that cannot be kept (no room in the file) would be said at every turn. */
static inline bool patches_updated(struct title_tune *t, const char *id)
{
	char note[4400];
	if (title_tune_updated(t, id) != 1)
		return false;
	const int rc = PTU_BROKEN(10) ? 0 : title_tune_updated_said(t, id, note, sizeof note);
	if (rc)
		printf("[options] %s: that it was updated is NOT saved as told: %s\n", id, note);
	return PTU_BROKEN(10) || title_tune_updated(t, id) == 2;
}

#endif /* ARIEL_LAUNCHER_PATCHES_TUNE_H */
