/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > System's About data, read from the image (sdk/PROPOSAL-about-data.md step 2, approved
 * 2026-12-19: point 6). Header-only, main's; it replaces the UI track's stand-in (launcher/about_standin.h) with the
 * same names: ABOUT_* sizes, struct about_project, struct about_data, about_data_read(). Read once at the launcher's
 * start (launcher.c); the UI only reads the struct (launcher/settings.h, launcher/about_screen.h, about_draw.h).
 *
 * Where each field comes from (<root> is "/" on the board; shell/about_data_test passes a fake root):
 *   sample      false: the image's data
 *   version     "<V> (<C>)": V the first line of <root>/etc/arielos-version (the overlay's file, "0.1.0-dev"), C the
 *               first line of <root>/etc/arielos-commit (os/br2-external/board/arielos/commit-stamp.sh: the tree's
 *               `git describe --always --dirty`, at most 64 characters); trailing spaces and line ends dropped. One
 *               of the two missing or empty: the other alone, without parentheses; both: "" (the row says "Not
 *               known"). Longer than ABOUT_VERSION_MAX - 1 bytes: the commit's END kept (git describe's -g<hash>
 *               and -dirty identify the build), "…" before it, from a character's start, the parentheses whole
 *               ("0.1.0-dev (…1962-g2a3b4c5d-dirty)"; the commit alone: "…<end>"); with no room for one character and
 *               "…", the version alone (itself cut at a character's start)
 *   contrib     the contributors, ABOUT_DATA_CONTRIBUTORS below in its order (the creator first), each a name and a
 *               role ("" for none; name and role cut at a character's start to their sizes): a constant list, the
 *               author's answer of 2026-12-22 ("list the contributors, today only me, marked as the creator"),
 *               replacing 2026-12-19's single created_by; a new contributor is one more { name, role } line there
 *   repo        "github.com/Wellinator/project-ariel": a constant, the author's answer of 2026-12-19
 *               (TODO/part1-phase7-ui-design-b.md, the About item). Both facts of the project, not of the board
 *   proj        <root>/usr/share/arielos/about/projects (os/br2-external/board/arielos/about-licences.sh; the format:
 *               os/README/packages.md, "The licence texts and the About list"): one entry a line, UTF-8,
 *               NAME<TAB>LICENCE<TAB>PATH, Ariel's own entries first, in the file's order.
 *                 - at most ABOUT_PROJECTS_MAX entries; more well-formed lines are cut, said in one log line
 *                 - a malformed line (not three tab-separated fields, a field empty, PATH not absolute) is skipped,
 *                   one log line each
 *                 - name and path cut at a character's start to their sizes (a cut path no longer names the file:
 *                   the reader then says the text could not be read; the image's paths are under 80 bytes)
 *                 - licence: Buildroot's LICENSE strings run up to 148 bytes (util-linux's), the row has 31. Longer
 *                   than ABOUT_LICENCE_MAX - 1 bytes, it is cut after the last whole item (items separated by ", ",
 *                   as written: a ", " inside parentheses separates items too) that fits with the ellipsis "…"
 *                   (U+2026, 3 bytes in UTF-8) after it; if not even the first item fits, the first item is cut at a
 *                   character's start and the ellipsis added (the author's decision of 2026-12-19, DECISIONS.md).
 *                   The full licence text is the file at PATH, unchanged.
 *               The list missing: no entries, one log line.
 *   PATH        the image's absolute path, stored as written (not prefixed with <root>): the reader opens it as is.
 *
 * Log lines start with "[about] " and go to the stream given (the launcher's stdout).
 *
 * Controls (shell/about_data_test, compiled with -DABOUT_DATA_CTL=...): ABOUT_DATA_CTL_CUT_BYTE (the licence cut at a byte, not
 * an item), ABOUT_DATA_CTL_NO_ELLIPSIS (cut with no "…"), ABOUT_DATA_CTL_NO_CAP (the 64 cap removed: the 65th entry is
 * counted, nproj 65, and the cut not logged; the entry itself goes to a scratch copy, never past the array),
 * ABOUT_DATA_CTL_SAMPLE (sample left true), ABOUT_DATA_CTL_BYTE_SAFE (name and path cut at a byte, a character split),
 * ABOUT_DATA_CTL_PAREN_CUT (the joined "<V> (<C>)" cut as a whole: a long commit loses its ")"), ABOUT_DATA_CTL_NUL_OK
 * (a NUL byte inside a list line not refused: the line read up to it), ABOUT_DATA_CTL_ROOM_LT (an item ending exactly
 * at the room left for the ellipsis taken as not fitting), ABOUT_DATA_CTL_NO_ROLE (the contributors' roles not copied),
 * ABOUT_DATA_CTL_APPEND (a second read appends to the contributors already there: ncontrib kept across the reset),
 * ABOUT_DATA_CTL_NO_NAME (the contributors' names not copied).
 */
#ifndef ARIEL_LAUNCHER_ABOUT_H
#define ARIEL_LAUNCHER_ABOUT_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ABOUT_PROJECTS_MAX      64
#define ABOUT_VERSION_MAX       64
#define ABOUT_CONTRIB_MAX       64
#define ABOUT_ROLE_MAX          32
#define ABOUT_REPO_MAX          128
#define ABOUT_NAME_MAX          64
#define ABOUT_LICENCE_MAX       32
#define ABOUT_PATH_MAX          256

/* The contributors, one { "name", "role" } each, in the order the About list shows them (the creator first); role ""
 * for none. Adding a contributor is adding a line here: nothing else changes (at most ABOUT_CONTRIB_MAX). */
#define ABOUT_DATA_CONTRIBUTORS \
	{ "Wellinator", "Creator" },
#define ABOUT_DATA_REPO              "github.com/Wellinator/project-ariel"
#define ABOUT_DATA_LIST              "usr/share/arielos/about/projects"
#define ABOUT_DATA_ELLIPSIS          "\xe2\x80\xa6"          /* U+2026 HORIZONTAL ELLIPSIS in UTF-8 */

#ifndef ABOUT_DATA_CTL
#define ABOUT_DATA_CTL 0u
#endif
#define ABOUT_DATA_CTL_CUT_BYTE      1u
#define ABOUT_DATA_CTL_NO_ELLIPSIS   2u
#define ABOUT_DATA_CTL_NO_CAP        4u
#define ABOUT_DATA_CTL_SAMPLE        8u
#define ABOUT_DATA_CTL_BYTE_SAFE     16u
#define ABOUT_DATA_CTL_PAREN_CUT     32u
#define ABOUT_DATA_CTL_NUL_OK        64u
#define ABOUT_DATA_CTL_ROOM_LT       128u
#define ABOUT_DATA_CTL_NO_ROLE       256u
#define ABOUT_DATA_CTL_APPEND        512u
#define ABOUT_DATA_CTL_NO_NAME       1024u

struct about_project {
	char name[ABOUT_NAME_MAX];
	char licence[ABOUT_LICENCE_MAX];
	char path[ABOUT_PATH_MAX];
};

struct about_contributor {
	char name[ABOUT_NAME_MAX];
	char role[ABOUT_ROLE_MAX];      /* "" for none */
};

struct about_data {
	bool sample;
	char version[ABOUT_VERSION_MAX];
	unsigned ncontrib;
	struct about_contributor contrib[ABOUT_CONTRIB_MAX];
	char repo[ABOUT_REPO_MAX];
	unsigned nproj;
	struct about_project proj[ABOUT_PROJECTS_MAX];
};

/* the longest prefix of s[0..len) of at most max bytes that ends at a character's start (UTF-8: never before a
 * continuation byte 10xxxxxx) */
static inline size_t about_utf8_fit(const char *s, size_t len, size_t max)
{
	if (len <= max)
		return len;
	size_t n = max;
	if (!(ABOUT_DATA_CTL & ABOUT_DATA_CTL_BYTE_SAFE))
		while (n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80)
			n--;
	return n;
}

/* s[0..len) into dst[size], cut at a character's start */
static inline void about_copy(char *dst, size_t size, const char *s, size_t len)
{
	size_t n = about_utf8_fit(s, len, size - 1);
	memcpy(dst, s, n);
	dst[n] = 0;
}

/* the licence's short name into dst[ABOUT_LICENCE_MAX]: whole, or cut after its last whole item that fits with the
 * ellipsis, or its first item cut with the ellipsis */
static inline void about_licence_cut(char *dst, const char *s)
{
	const size_t len = strlen(s), max = ABOUT_LICENCE_MAX - 1, el = sizeof ABOUT_DATA_ELLIPSIS - 1;
	if (len <= max) {
		memcpy(dst, s, len + 1);
		return;
	}
	const size_t room = max - ((ABOUT_DATA_CTL & ABOUT_DATA_CTL_NO_ELLIPSIS) ? 0 : el);
	size_t keep = 0;                        /* the end of the last whole item that fits */
	if (!(ABOUT_DATA_CTL & ABOUT_DATA_CTL_CUT_BYTE))
		for (const char *p = s; (p = strstr(p, ", ")) &&
		     ((ABOUT_DATA_CTL & ABOUT_DATA_CTL_ROOM_LT) ? (size_t)(p - s) < room : (size_t)(p - s) <= room); p += 2)
			keep = (size_t)(p - s);
	if (!keep)                              /* not even the first item: cut it at a character's start */
		keep = about_utf8_fit(s, len, room);
	memcpy(dst, s, keep);
	dst[keep] = 0;
	if (!(ABOUT_DATA_CTL & ABOUT_DATA_CTL_NO_ELLIPSIS))
		strcat(dst, ABOUT_DATA_ELLIPSIS);
}

/* <root>/<rel>'s first line, trailing spaces and line ends dropped, into dst[size] ("" when missing) */
static inline void about_first_line(const char *root, const char *rel, char *dst, size_t size)
{
	char path[512], line[256];
	snprintf(path, sizeof path, "%s/%s", root, rel);
	dst[0] = 0;
	FILE *f = fopen(path, "r");
	if (!f)
		return;
	if (fgets(line, sizeof line, f)) {
		size_t n = strcspn(line, "\r\n");
		while (n > 0 && (line[n - 1] == ' ' || line[n - 1] == '\t'))
			n--;
		about_copy(dst, size, line, n);
	}
	fclose(f);
}

/* one line of the list (len bytes, as getline read it) into p; false: malformed (a NUL byte inside it included) */
static inline bool about_parse(char *line, size_t len, struct about_project *p)
{
	if (!(ABOUT_DATA_CTL & ABOUT_DATA_CTL_NUL_OK) && memchr(line, 0, len))
		return false;
	line[strcspn(line, "\r\n")] = 0;
	char *t1 = strchr(line, '\t');
	char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
	if (!t1 || !t2 || strchr(t2 + 1, '\t'))
		return false;
	*t1 = *t2 = 0;
	const char *name = line, *lic = t1 + 1, *path = t2 + 1;
	if (!name[0] || !lic[0] || path[0] != '/')
		return false;
	about_copy(p->name, sizeof p->name, name, strlen(name));
	char full[ABOUT_LICENCE_MAX + 512];
	about_copy(full, sizeof full, lic, strlen(lic));
	about_licence_cut(p->licence, full);
	about_copy(p->path, sizeof p->path, path, strlen(path));
	return true;
}

/* The About data under root ("/" on the board), log lines to log (NULL: none). */
static inline void about_data_read_at(struct about_data *d, const char *root, FILE *log)
{
	const unsigned kept = (ABOUT_DATA_CTL & ABOUT_DATA_CTL_APPEND) && d->ncontrib < ABOUT_CONTRIB_MAX / 2 ? d->ncontrib
	                                                                                                       : 0;
	memset(d, 0, sizeof *d);
	d->ncontrib = kept;     /* 0: a read starts the list again (ABOUT_DATA_CTL_APPEND: the test's control keeps it) */
	d->sample = (ABOUT_DATA_CTL & ABOUT_DATA_CTL_SAMPLE) != 0;
	if (!root || !root[0] || !strcmp(root, "/"))
		root = "";
	/* the commit read whole (commit-stamp.sh: up to 64 characters), its end kept below */
	char v[ABOUT_VERSION_MAX], c[2 * ABOUT_VERSION_MAX], vc[4 * ABOUT_VERSION_MAX];
	about_first_line(root, "etc/arielos-version", v, sizeof v);
	about_first_line(root, "etc/arielos-commit", c, sizeof c);
	const size_t vl = strlen(v), cl = strlen(c), el = sizeof ABOUT_DATA_ELLIPSIS - 1;
	const size_t pre = v[0] ? vl + 3 : 0;   /* "<V> (" and ")" around the commit; none for the commit alone */
	if (c[0] && !(ABOUT_DATA_CTL & ABOUT_DATA_CTL_PAREN_CUT) && pre + cl > ABOUT_VERSION_MAX - 1) {
		/* too long for the row's 63 bytes: the commit's end kept (git describe's -g<hash> and -dirty identify the
		 * build), "…" before it, starting at a character's start, the parentheses whole; no room for one character
		 * and the ellipsis: the version alone */
		const size_t room = ABOUT_VERSION_MAX - 1 > pre ? ABOUT_VERSION_MAX - 1 - pre : 0;
		if (room > el) {
			size_t from = cl - (room - el);
			while (from < cl && ((unsigned char)c[from] & 0xc0) == 0x80)
				from++;
			if (v[0])
				snprintf(vc, sizeof vc, "%s (" ABOUT_DATA_ELLIPSIS "%s)", v, c + from);
			else
				snprintf(vc, sizeof vc, ABOUT_DATA_ELLIPSIS "%s", c + from);
		} else
			snprintf(vc, sizeof vc, "%s", v);
	} else if (v[0] && c[0])
		snprintf(vc, sizeof vc, "%s (%s)", v, c);
	else
		snprintf(vc, sizeof vc, "%s", v[0] ? v : c);
	about_copy(d->version, sizeof d->version, vc, strlen(vc));
	{
		static const struct { const char *name, *role; } who[] = { ABOUT_DATA_CONTRIBUTORS };
		_Static_assert(sizeof who / sizeof who[0] <= ABOUT_CONTRIB_MAX, "more contributors than ABOUT_CONTRIB_MAX");
		for (unsigned k = 0; k < sizeof who / sizeof who[0] && d->ncontrib < ABOUT_CONTRIB_MAX; k++) {
			struct about_contributor *p = &d->contrib[d->ncontrib++];
			if (!(ABOUT_DATA_CTL & ABOUT_DATA_CTL_NO_NAME))
				about_copy(p->name, sizeof p->name, who[k].name, strlen(who[k].name));
			if (!(ABOUT_DATA_CTL & ABOUT_DATA_CTL_NO_ROLE))
				about_copy(p->role, sizeof p->role, who[k].role, strlen(who[k].role));
		}
	}
	snprintf(d->repo, sizeof d->repo, "%s", ABOUT_DATA_REPO);

	char path[512];
	snprintf(path, sizeof path, "%s/%s", root, ABOUT_DATA_LIST);
	FILE *f = fopen(path, "r");
	if (!f) {
		if (log)
			fprintf(log, "[about] %s: not readable, no open-source entries\n", path);
		return;
	}
	char *line = NULL;
	size_t cap = 0;
	unsigned lineno = 0, over = 0;
	const unsigned max = (ABOUT_DATA_CTL & ABOUT_DATA_CTL_NO_CAP) ? ABOUT_PROJECTS_MAX + 1 : ABOUT_PROJECTS_MAX;
	struct about_project scratch;
	ssize_t got;
	while ((got = getline(&line, &cap, f)) >= 0) {
		lineno++;
		struct about_project *p = d->nproj < max && d->nproj < ABOUT_PROJECTS_MAX ? &d->proj[d->nproj] : &scratch;
		if (!about_parse(line, (size_t)got, p)) {
			if (log)
				fprintf(log, "[about] %s:%u: not NAME<TAB>LICENCE<TAB>/PATH, skipped\n", path, lineno);
			continue;
		}
		if (d->nproj < max)
			d->nproj++;
		else
			over++;
	}
	free(line);
	fclose(f);
	if (over && log)
		fprintf(log, "[about] %s: %u entries, the first %u kept, %u cut\n", path, d->nproj + over, d->nproj, over);
}

/* The launcher's call: the image's data under "/", log lines to stdout. */
static inline void about_data_read(struct about_data *d)
{
	about_data_read_at(d, "/", stdout);
}

#endif /* ARIEL_LAUNCHER_ABOUT_H */
