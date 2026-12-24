// SPDX-License-Identifier: MIT
/*
 * Project Ariel - what libSceNpUniversalDataSystem (np_uds.c) hands libSceNpTrophy2
 * (np_trophy2.c): a posted _UnlockTrophy as a direct unlock, and every other posted event with its
 * properties as paths, for the title's statistics rules. The contract and the meaning of each
 * field: research/clean-room/np.md, sections 3.3 and 5. Everything passed is valid only during the
 * call; both functions take any thread (libSceNpTrophy2 serialises its own state).
 */
#ifndef ARIEL_NP_TROPHY2_H
#define ARIEL_NP_TROPHY2_H

#include <stdint.h>

/* one property of an event: its path without "$." ("a.b" for key b of an object at key a; an
 * array is one value, never entered) */
enum { TROPHY2_PROP_OTHER, TROPHY2_PROP_UNSIGNED, TROPHY2_PROP_STRING };
struct trophy2_property {
	const char *path;
	int kind;               /* UNSIGNED: an Int32, UInt32, Int64 or UInt64 of 0 or more; STRING */
	uint64_t value;         /* UNSIGNED */
	const char *str;        /* STRING: its text */
	const char *text;       /* the value in EventToString's text form, for the log */
};

void ariel_trophy2_post_unlock(int32_t user, uint32_t label, int32_t trophy_id);
void ariel_trophy2_post_event(int32_t user, uint32_t label, const char *name,
			      const struct trophy2_property *props, unsigned n);

#endif
