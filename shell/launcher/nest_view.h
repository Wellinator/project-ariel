/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - what a title's folder holds besides the title, as a Delete question says it (DESIGN.md "Storage",
 * The question; shell/ariel_copy.c "Other games inside"). Pure: no file is read here. launcher/copy_nested.h fills it
 * from "ariel_copy nested", launcher/settings.h keeps it with the facts (Delete is off until it is there) and
 * launcher/home.h fits its words into the question's lines.
 */
#ifndef ARIEL_LAUNCHER_NEST_VIEW_H
#define ARIEL_LAUNCHER_NEST_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define NEST_NAMES 24           /* names kept: more than the question's lines hold; the others are counted */

/* NONE: not looked at; READING: ariel_copy lists it; READY: listed; FAILED: ariel_copy would refuse the delete, or the
 * folder could not be read (why); WAITS: not looked at while the internal SSD's delete goes (launcher/ssd_guard.h) */
enum nest_at { NEST_NONE, NEST_READING, NEST_READY, NEST_FAILED, NEST_WAITS };
struct nest_view {
	enum nest_at at;
	char dir[512];                  /* the title's folder it is about: a question on another folder never takes it */
	bool root;                      /* the folder is one that games are registered from: all of it goes */
	unsigned found;                 /* the games inside (ariel_copy's count, also past the lines it prints) */
	unsigned nname;
	bool named;                     /* the last game listed is name[nname - 1]: a "name" line is its */
	char name[NEST_NAMES][128];     /* the first ones: the game's name, else its folder's */
	char why[120];                  /* FAILED: "its folder holds another game or a folder for games" */
};

/* It is the listing of this folder, done. */
static inline bool nest_ready(const struct nest_view *v, const char *dir)
{
	return v->at == NEST_READY && !strcmp(v->dir, dir);
}
static inline bool nest_failed(const struct nest_view *v, const char *dir)
{
	return v->at == NEST_FAILED && !strcmp(v->dir, dir);
}

static inline bool nest_waits(const struct nest_view *v, const char *dir)
{
	return v->at == NEST_WAITS && !strcmp(v->dir, dir);
}

/* ariel_copy's --with-nested for the delete the question answers: the games it named, 0 for a folder of games with none
 * inside, -1 with nothing to say (the option not given). */
static inline long nest_with(const struct nest_view *v)
{
	return v->root || v->found ? (long)v->found : -1;
}

/* What the question adds, naming the first `shown` games (none: their count alone); "" with nothing to add. */
static inline void nest_text(const struct nest_view *v, unsigned shown, char *out, size_t n)
{
	size_t l = 0;
	out[0] = 0;
	if (!v->root && !v->found)
		return;
#define NEST_PUT(...) do { if (l < n) l += (size_t)snprintf(out + l, n - l, __VA_ARGS__); } while (0)
	if (v->root)
		NEST_PUT("The whole games folder goes. ");
	if (shown > v->nname)
		shown = v->nname;
	if (shown > v->found)
		shown = v->found;
	const unsigned rest = v->found - shown;
	if (v->found) {
		NEST_PUT(v->root ? "It also holds" : "This folder also holds");
		if (shown)
			NEST_PUT(": ");
		for (unsigned k = 0; k < shown; k++)
			NEST_PUT("%s%s", k ? ", " : "", v->name[k]);
		if (rest && shown)
			NEST_PUT(" and %u more", rest);
		else if (rest)
			NEST_PUT(" %u more %s", rest, rest == 1 ? "game" : "games");
		NEST_PUT(". ");
	}
	NEST_PUT("Everything in it is deleted.");
#undef NEST_PUT
}

#endif /* ARIEL_LAUNCHER_NEST_VIEW_H */
