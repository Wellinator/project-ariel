// SPDX-License-Identifier: MIT
/*
 * Project Ariel - research/clean-room/agc-defaults.tsv read by the tests themselves (test_agc.c,
 * test_agc_submit.c), so that what they expect does not pass through the generator that wrote the tables.
 */
#ifndef ARIEL_AGC_REGDEFS_TSV_H
#define ARIEL_AGC_REGDEFS_TSV_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct tsv_row {
	uint32_t bank, key, pair, offset, value;
	char tables[32];        /* ",v10p,v11p," */
	int initial;            /* in the initial context */
};

static struct tsv_row g_tsv[1024];
static unsigned g_tsv_n;

static inline int tsv_in(const struct tsv_row *r, const char *table)
{
	char want[8];
	snprintf(want, sizeof want, ",%s,", table);
	return strstr(r->tables, want) != NULL;
}

/* the rows read (0: no file, a line with too few fields, or too many lines) */
static unsigned tsv_load(void)
{
	FILE *f = fopen("../research/clean-room/agc-defaults.tsv", "r");
	char line[1024];
	g_tsv_n = 0;
	if (!f || !fgets(line, sizeof line, f)) {       /* the header line */
		if (f)
			fclose(f);
		return 0;
	}
	while (fgets(line, sizeof line, f)) {
		/* bank key type_name key_source tables pair register offset value class source initial_ctx reason */
		char *c[13], *at = line;
		unsigned n = 0;
		while (n < 13 && (c[n] = strsep(&at, "\t")))
			n++;
		if (n != 13 || g_tsv_n == sizeof g_tsv / sizeof g_tsv[0]) {
			g_tsv_n = 0;
			break;
		}
		struct tsv_row *r = &g_tsv[g_tsv_n++];
		r->bank = (uint32_t)strtoul(c[0], NULL, 0);
		r->key = (uint32_t)strtoul(c[1], NULL, 0);
		snprintf(r->tables, sizeof r->tables, ",%s,", c[4]);
		r->pair = (uint32_t)strtoul(c[5], NULL, 0);
		r->offset = (uint32_t)strtoul(c[7], NULL, 0);
		r->value = (uint32_t)strtoul(c[8], NULL, 0);
		r->initial = !strcmp(c[11], "yes");
	}
	fclose(f);
	return g_tsv_n;
}

#endif
