/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a title by its identity, across a library read again. Header-only, CPU only; used by launcher.c and
 * shell/slow_drive_test.
 *
 * The library's array is filled again when it changes, so an index or a pointer into it kept from before may be another
 * title's, or nobody's. What outlives a read keeps its own copy of the title and finds its place again: the selection
 * and the "Last played" mark (launcher.c library_adopt), and the title open behind Home (title_follow_open).
 */
#ifndef ARIEL_LAUNCHER_TITLE_FOLLOW_H
#define ARIEL_LAUNCHER_TITLE_FOLLOW_H

#include "home.h"
#include "home_open.h"

/* index of the title named like old (its folder for a library title, else its name), or -1 */
static inline int title_find(const struct title *t, int nt, const struct title *old)
{
	for (int i = 0; i < nt; i++)
		if (old->game ? t[i].game && !strcmp(t[i].dir, old->dir) : !t[i].game && !strcmp(t[i].name, old->name))
			return i;
	return -1;
}

/* own: the open title's own copy. Its index in the library now (home_open.h HO_NOT_LISTED: gone); own takes its slot in
 * the new atlas, or none, so that nothing draws another title's icon for it. Its name stays the one it started with. */
static inline unsigned title_follow_open(struct title *own, const struct title *t, int nt)
{
	const int at = title_find(t, nt, own);
	own->tile = at >= 0 ? t[at].tile : -1;
	return ho_index(at);
}

#endif /* ARIEL_LAUNCHER_TITLE_FOLLOW_H */
