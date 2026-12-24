/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - why a title ended: Ariel's internal error codes and the end record a title's
 * runner (system/loader, ariel-run) hands to the launcher (sdk/PROPOSAL-title-end-notice.md, 1A,
 * 3B; the table with its meaning and where each code is set: docs/ERROR-CODES.md).
 *
 * The launcher opens a pipe and passes its write end in ARIEL_END_FD, as it passes the lease in
 * ARIEL_DISPLAY_FD (device.h). At an abnormal end ariel-run writes one record, once, and exits
 * with its usual code: the bench's exit codes do not change. A normal end (the title's exit
 * handler, --run-for elapsed, the PS button) writes nothing. A run without the variable writes
 * nothing.
 *
 * The record is one line: "AR-<code>" TAB <subject> TAB <detail> LF. The subject is short (what
 * stopped: "libSceNet sceNetSocket", "SIGSEGV at eboot.bin+0x1234"), the detail the log's own
 * line. Neither holds a TAB or a LF (ariel_end_format replaces them by spaces).
 *
 * Codes are three digits: the hundreds give the class (1 the title could not be loaded, 2 Ariel
 * stopped it, 3 it crashed or ended by itself the wrong way). A code never changes its meaning;
 * new causes get new codes.
 */
#ifndef ARIEL_TITLE_END_H
#define ARIEL_TITLE_END_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ARIEL_END_FD_ENV "ARIEL_END_FD"
#define ARIEL_END_RECORD_MAX 768        /* one record, LF included */

enum ariel_end_code {
	ARIEL_END_LOAD_REFUSED   = 101,         /* ariel-run exit 1: setup or format refused */
	ARIEL_END_LOAD_CHECK     = 102,         /* exit 3: a load check failed */
	ARIEL_END_LOAD_RELOC     = 103,         /* exit 4: an unsupported relocation */
	ARIEL_END_MISSING_FUNC   = 201,         /* a function import nothing provides was called */
	ARIEL_END_MISSING_DATA   = 202,         /* a data import nothing provides was touched */
	ARIEL_END_STOPPED        = 203,         /* ariel_stop: Ariel cannot go on (the reason given) */
	ARIEL_END_FAULT          = 301,         /* SIGSEGV / SIGILL / SIGBUS / SIGFPE / SIGTRAP */
	ARIEL_END_ENTRY_RETURNED = 302,         /* exit 5: the title's entry returned */
	ARIEL_END_SIGNAL         = 303,         /* the launcher: killed by a signal, not by Home */
	ARIEL_END_EXIT_STATUS    = 304,         /* the launcher: a nonzero exit with no record */
};

struct ariel_end_info {
	unsigned code;
	const char *summary;            /* the notice's first line (EN-US) */
};

static const struct ariel_end_info ariel_end_table[] = {
	{ ARIEL_END_LOAD_REFUSED, "The title could not be loaded" },
	{ ARIEL_END_LOAD_CHECK, "The title failed a load check" },
	{ ARIEL_END_LOAD_RELOC, "The title needs a relocation Ariel does not support" },
	{ ARIEL_END_MISSING_FUNC, "The title called a function Ariel does not have yet" },
	{ ARIEL_END_MISSING_DATA, "The title used data Ariel does not have yet" },
	{ ARIEL_END_STOPPED, "Ariel stopped the title" },
	{ ARIEL_END_FAULT, "The title crashed" },
	{ ARIEL_END_ENTRY_RETURNED, "The title ended unexpectedly" },
	{ ARIEL_END_SIGNAL, "The title was ended by a signal" },
	{ ARIEL_END_EXIT_STATUS, "The title ended with an error" },
};

/* The table's entry for a code, or NULL. */
static inline const struct ariel_end_info *ariel_end_lookup(unsigned code)
{
	for (size_t i = 0; i < sizeof ariel_end_table / sizeof ariel_end_table[0]; i++)
		if (ariel_end_table[i].code == code)
			return &ariel_end_table[i];
	return NULL;
}

/* copies s into out (at most n - 1 bytes and a NUL), TAB / CR / LF as spaces, a trailing space cut */
static inline void ariel_end_clean(char *out, size_t n, const char *s)
{
	size_t k = 0;
	for (; s && *s && k + 1 < n; s++)
		out[k++] = (*s == '\t' || *s == '\n' || *s == '\r') ? ' ' : *s;
	while (k && out[k - 1] == ' ')
		k--;
	out[k] = 0;
}

/* The record for (code, subject, detail) into out; its length, LF included. */
static inline size_t ariel_end_format(char *out, size_t n, unsigned code, const char *subject, const char *detail)
{
	char s[160], d[ARIEL_END_RECORD_MAX];
	ariel_end_clean(s, sizeof s, subject);
	ariel_end_clean(d, sizeof d, detail);
	int r = snprintf(out, n, "AR-%03u\t%s\t%s\n", code, s, d);
	if (r < 0)
		return 0;
	if ((size_t)r >= n) {           /* cut: the LF kept */
		out[n - 2] = '\n';
		return n - 1;
	}
	return (size_t)r;
}

struct ariel_end {
	unsigned code;                  /* 0: no record */
	char subject[160];
	char detail[ARIEL_END_RECORD_MAX];
};

/* Parses one record (the bytes read from the pipe, NUL-terminated). 0, or -1 when it is not one. */
static inline int ariel_end_parse(const char *rec, struct ariel_end *e)
{
	memset(e, 0, sizeof *e);
	if (strncmp(rec, "AR-", 3))
		return -1;
	char *end;
	unsigned long c = strtoul(rec + 3, &end, 10);
	if (end != rec + 6 || *end != '\t' || c < 100 || c > 999)
		return -1;
	const char *s = end + 1, *t = strchr(s, '\t');
	if (!t)
		return -1;
	const char *lf = strchr(t + 1, '\n');
	if (!lf)
		return -1;
	size_t sl = (size_t)(t - s), dl = (size_t)(lf - (t + 1));
	if (sl >= sizeof e->subject)
		sl = sizeof e->subject - 1;
	if (dl >= sizeof e->detail)
		dl = sizeof e->detail - 1;
	memcpy(e->subject, s, sl);
	memcpy(e->detail, t + 1, dl);
	e->code = (unsigned)c;
	return 0;
}

#endif /* ARIEL_TITLE_END_H */
