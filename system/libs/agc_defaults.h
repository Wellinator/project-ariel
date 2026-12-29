// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the register-default groups behind libSceAgc's sceAgcGetRegisterDefaults2
 * (research/clean-room/agc-defaults.md). The data, agc_regdefs.c, is generated (tools/agc_regdefs.py).
 */
#ifndef ARIEL_AGC_DEFAULTS_H
#define ARIEL_AGC_DEFAULTS_H

#include <stdint.h>

struct agc_reg {                /* a register as the PS5's tables hold it: dword offset, value */
	uint32_t offset;
	uint32_t value;
};

struct agc_def_group {
	uint8_t space;          /* the bank in the type word: 0 context, 1 SH, 2 uconfig, 3 config */
	uint16_t index;         /* the group's slot in its bank's pointer table */
	uint32_t hash;          /* the type key the title looks up */
	uint16_t count;
	const struct agc_reg *regs;
};

extern const struct agc_def_group agc_defaults_v11_primary[], agc_defaults_v11_internal[];
extern const unsigned agc_defaults_v11_primary_count, agc_defaults_v11_internal_count;
extern const struct agc_def_group agc_defaults_v10_primary[], agc_defaults_v10_internal[];
extern const unsigned agc_defaults_v10_primary_count, agc_defaults_v10_internal_count;
extern const struct agc_def_group agc_defaults_v7_primary[], agc_defaults_v7_internal[];
extern const unsigned agc_defaults_v7_primary_count, agc_defaults_v7_internal_count;
/* version 8 (title H's sceAgcInit): only the internal groups, which the system sends; no title asks a
 * getter for version 8 (title H reads the unversioned table) */
extern const struct agc_def_group agc_defaults_v8_internal[];
extern const unsigned agc_defaults_v8_internal_count;

/* The data a version takes: titles B (10) and E (12) look up one set of keys, titles A, C, D and G
 * (13) another, title I (7) a third; 8 has internal groups only. 0: no data for the version (or -1, no sceAgcInit). */
static inline int agc_defaults_data(int version)
{
	switch (version) {
	case 7:
		return 7;
	case 8:
		return 8;
	case 10:
	case 12:
		return 10;
	case 11:
	case 13:
		return 11;
	default:
		return 0;
	}
}

/* The public groups a version's getter hands out; NULL when there is no such table. */
static inline const struct agc_def_group *agc_public_groups(int version, unsigned *n)
{
	switch (agc_defaults_data(version)) {
	case 7:
		*n = agc_defaults_v7_primary_count;
		return agc_defaults_v7_primary;
	case 10:
		*n = agc_defaults_v10_primary_count;
		return agc_defaults_v10_primary;
	case 11:
		*n = agc_defaults_v11_primary_count;
		return agc_defaults_v11_primary;
	default:
		*n = 0;
		return 0;
	}
}

/* The internal groups of the version a title passed to sceAgcInit; NULL when there is no data for it. */
static inline const struct agc_def_group *agc_internal_groups(int version, unsigned *n)
{
	switch (agc_defaults_data(version)) {
	case 7:
		*n = agc_defaults_v7_internal_count;
		return agc_defaults_v7_internal;
	case 8:
		*n = agc_defaults_v8_internal_count;
		return agc_defaults_v8_internal;
	case 10:
		*n = agc_defaults_v10_internal_count;
		return agc_defaults_v10_internal;
	case 11:
		*n = agc_defaults_v11_internal_count;
		return agc_defaults_v11_internal;
	default:
		*n = 0;
		return 0;
	}
}

#endif
