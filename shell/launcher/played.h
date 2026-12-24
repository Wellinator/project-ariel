/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's record of the last time each title was played, and the Home row's
 * order made from it (DESIGN.md: "a row of titles with the last played first"; the prototype,
 * shell/design/home.html: "ordered by the last time played (never played last)", titleEnded():
 * "Closed ... it becomes the last one played, first in the row"). Header-only, used by the
 * launcher and shell/played_test.c; it knows nothing of struct title (launcher/home.h): the
 * caller gives each title's key.
 *
 * Since step 2 of sdk/PROPOSAL-appdb.md (2026-12-10; the author's instruction gave this step to main, this file was
 * the UI track's) the launcher keeps its record and reads the Home row's order in the PS5's app.db
 * (launcher/appdb.h) and no longer uses this file's order, note or save. What stays used: the parser of the old
 * text record (played_parse, PLAYED_MAX, PLAYED_KEY, played_path), which appdb_import reads once to import
 * ariel-played and rename it, and played_pos (a title's place in an order). The rest is kept as written, with
 * shell/played_test; the text below describes the record as it was.
 *
 * Where it lives (the author's decision, 2026-12-10): ONE system file,
 * <root>/system_data/priv/mms/ariel-played. The PS5 keeps its list of apps in one database in that
 * folder, /system_data/priv/mms/app.db (rank 4, ps5-pkg-manager 914311f; sdk/PROPOSAL-storage-layout.md
 * "Facts"); what exactly it stores about the last play is not known (a gap, docs/PS5-ALIGNMENT.md).
 * The file's name and form are Ariel's: it is not app.db. /system_data is persistent on ArielOS
 * (os/README/storage.md). Only the default library reads or writes it: under --games / --no-games
 * the record stays empty, so a test writes nothing outside its own folder (as the backdrop's copies,
 * launcher/backdrop.h back_disk).
 *
 * The form: text, one line per title, "<seconds> <key>\n": the wall clock (CLOCK_REALTIME, time())
 * when the title ended, in decimal, one space, then the key to the end of the line. A key is the
 * title id (param.json's titleId) for a library title, "conf:<name>" for a titles.conf line (the name
 * may hold spaces). The lines are in the order the titles ended, the last line the latest end: that
 * order, not the times, makes the Home row (two ends in the same second, or a wall clock set back
 * between two ends, the review of 2026-12-10, still put the title that ended last first); the time is
 * kept as the fact of when it ended. A line that is not this (no digits, no space, an empty key, a key
 * longer than PLAYED_KEY - 1 bytes, a time past PLAYED_TIME_MAX) is skipped and counted; a missing
 * file is an empty record; a key seen twice keeps its later line (its time and place). Entries of
 * titles not in the library now (a drive pulled) are kept. At most PLAYED_MAX entries: past it the
 * earliest ends are dropped (256: the library's LIB_MAX_TITLES titles fit with room for those away
 * on a drive; the file stays under 64 KiB). A file larger than the reader's buffer is cut at its last
 * whole line and the cut is printed (only a file written by hand can be).
 *
 * Writing: read once at start and kept in memory; written again when a title ends, whole, to
 * "<file>.tmp" and renamed over the file (a reader never sees half of one; on failure the .tmp is
 * removed), its folders made first (owned by the user under sudo, as backdrop.h does), the data flushed
 * to the disk (fsync) before the rename so a power cut leaves the old record or the new one. An
 * owner that could not be set is said in the save's note.
 */
#ifndef ARIEL_LAUNCHER_PLAYED_H
#define ARIEL_LAUNCHER_PLAYED_H

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define PLAYED_MAX      256
#define PLAYED_KEY      160             /* "conf:" + a titles.conf name (struct title.name, 128 bytes) fits */
#define PLAYED_TIME_MAX 253402300799LL  /* 9999-12-31 23:59:59 UTC: a larger number is not a time */
#define PLAYED_FILE     "/system_data/priv/mms/ariel-played"

/* Controls of shell/played_test only (ctl of the _ functions); 0 in the launcher. */
enum {
	PLAYED_CTL_ASCENDING = 1u << 0,         /* the order: the oldest play first */
	PLAYED_CTL_IGNORE    = 1u << 1,         /* the order: the record ignored (the library's order) */
	PLAYED_CTL_NO_CAP    = 1u << 2,         /* note: nothing dropped past PLAYED_MAX (the entry not kept) */
	PLAYED_CTL_LOOSE     = 1u << 3,         /* parse: a line without its space taken whole as a key */
	PLAYED_CTL_BY_TIME   = 1u << 4,         /* the order: by the times, ties in the library's order (the defect the
	                                         * review of 2026-12-10 found) */
};

struct played_entry {               /* e[0] the earliest end, e[n - 1] the latest */
	long long t;                    /* seconds since the epoch (CLOCK_REALTIME) */
	char key[PLAYED_KEY];
};

struct played {
	struct played_entry e[PLAYED_MAX];
	unsigned n;
	unsigned bad;                   /* lines skipped by the last parse */
	unsigned dropped;               /* entries dropped past PLAYED_MAX (parse and note) */
	size_t cut;                     /* bytes of a too large file not read (load) */
};

/* The record's path under the runtime's root ("" for "/", as the image's ARIEL_ROOT=/; no "//"). */
static inline void played_path(char *out, size_t n, const char *root)
{
	snprintf(out, n, "%s" PLAYED_FILE, root);
}

/* A title's key: its title id for a library title (game), "conf:<name>" for a titles.conf line. false (out "")
 * when it has none (a library title without an id) or it does not fit: such a title is not recorded. */
static inline bool played_key(bool game, const char *id, const char *name, char *out, size_t n)
{
	const int k = game ? snprintf(out, n, "%s", id) : snprintf(out, n, "conf:%s", name);
	if (k <= 0 || (size_t)k >= n || strchr(out, '\n')) {
		if (n)
			out[0] = 0;
		return false;
	}
	return true;
}

static inline int played_find(const struct played *p, const char *key)
{
	for (unsigned i = 0; i < p->n; i++)
		if (!strcmp(p->e[i].key, key))
			return (int)i;
	return -1;
}

/* key ended at t: the latest end, its entry moved to the end of the record with the time t (an earlier one too: the
 * time of its last end, whatever the wall clock says), or a new entry there; past PLAYED_MAX the earliest end goes. */
static inline void played_note_(struct played *p, const char *key, long long t, unsigned ctl)
{
	if (!key[0] || strlen(key) >= PLAYED_KEY)
		return;
	const int i = played_find(p, key);
	if (i >= 0) {
		memmove(&p->e[i], &p->e[i + 1], sizeof p->e[0] * (p->n - 1 - (unsigned)i));
		p->n--;
	} else if (p->n == PLAYED_MAX) {
		if (ctl & PLAYED_CTL_NO_CAP)
			return;
		memmove(&p->e[0], &p->e[1], sizeof p->e[0] * (p->n - 1));
		p->n--;
		p->dropped++;
	}
	p->e[p->n].t = t;
	snprintf(p->e[p->n].key, PLAYED_KEY, "%s", key);
	p->n++;
}

static inline void played_note(struct played *p, const char *key, long long t)
{
	played_note_(p, key, t, 0);
}

/* One line (without its '\n'): true and its time and key, or false (malformed). */
static inline bool played_line_(const char *s, size_t len, long long *t, char *key, unsigned ctl)
{
	size_t i = 0;
	long long v = 0;
	while (i < len && s[i] >= '0' && s[i] <= '9') {
		v = v * 10 + (s[i] - '0');
		if (v > PLAYED_TIME_MAX)
			return false;
		i++;
	}
	if (ctl & PLAYED_CTL_LOOSE) {           /* the control: no digits or no space, the line taken as a key */
		if (!i || i >= len || s[i] != ' ')
			i = (size_t)-1;
	} else if (!i || i >= len || s[i] != ' ') {
		return false;
	}
	const size_t k0 = i + 1, kl = len - k0;
	if (!kl || kl >= PLAYED_KEY || memchr(s + k0, 0, kl))
		return false;
	memcpy(key, s + k0, kl);
	key[kl] = 0;
	*t = i == (size_t)-1 ? 0 : v;
	return true;
}

/* The record from the file's text (len bytes; a last line without '\n' counts). */
static inline void played_parse_(struct played *p, const char *text, size_t len, unsigned ctl)
{
	memset(p, 0, sizeof *p);
	size_t a = 0;
	while (a < len) {
		const char *nl = memchr(text + a, '\n', len - a);
		const size_t e = nl ? (size_t)(nl - text) : len;
		long long t;
		char key[PLAYED_KEY];
		if (e > a && text[e - 1] == '\r')       /* a CRLF file: a malformed line all the same */
			p->bad++;
		else if (e == a) {}                     /* an empty line: nothing, not counted */
		else if (!played_line_(text + a, e - a, &t, key, ctl))
			p->bad++;
		else
			played_note_(p, key, t, ctl);   /* in the file's order: a key again keeps its later line */
		a = e + 1;
	}
}

static inline void played_parse(struct played *p, const char *text, size_t len)
{
	played_parse_(p, text, len, 0);
}

/* The record from path (a missing file: empty, 0). 0, or -1 (read error: empty, why in note); one "[played]" line
 * printed either way. */
static inline int played_load(struct played *p, const char *path)
{
	memset(p, 0, sizeof *p);
	FILE *f = fopen(path, "rb");
	if (!f) {
		const int e = errno;
		printf("[played] %s: %s: the Home row in the library's order\n", path,
		       e == ENOENT ? "none yet" : strerror(e));
		return e == ENOENT ? 0 : -1;
	}
	enum { CAP = PLAYED_MAX * (PLAYED_KEY + 24) * 2 };
	char *buf = malloc(CAP);
	size_t len = buf ? fread(buf, 1, CAP, f) : 0, cut = 0;
	const bool err = !buf || ferror(f);
	if (!err && len == CAP && fgetc(f) != EOF) {    /* larger than the buffer: cut at the last whole line */
		size_t keep = len;
		while (keep && buf[keep - 1] != '\n')
			keep--;
		struct stat st;
		cut = !fstat(fileno(f), &st) && (size_t)st.st_size > keep ? (size_t)st.st_size - keep : len - keep + 1;
		len = keep;
	}
	fclose(f);
	if (err) {
		free(buf);
		printf("[played] %s: not read (%s): the Home row in the library's order\n", path,
		       buf ? "read error" : "out of memory");
		return -1;
	}
	played_parse(p, buf, len);
	free(buf);
	p->cut = cut;
	printf("[played] %s: %u titles played, %u malformed lines skipped, %u dropped past %u", path, p->n, p->bad,
	       p->dropped, PLAYED_MAX);
	if (cut)
		printf(", %zu bytes past %zu not read", cut, len);
	printf("\n");
	return 0;
}

/* The record to path: its folders made (each one made here owned by uid:gid under sudo), "<path>.tmp" written and
 * renamed over path. 0, or -1 and why in note (the .tmp removed). */
static inline int played_save(const struct played *p, const char *path, bool sudo, uid_t uid, gid_t gid, char *note,
                              size_t notesz)
{
	char dir[4096], tmp[4200];
	if (snprintf(dir, sizeof dir, "%s", path) >= (int)sizeof dir) {
		snprintf(note, notesz, "path too long");
		return -1;
	}
	for (char *s = dir + 1; (s = strchr(s, '/')); s++) {    /* mkdir -p of the file's folder */
		*s = 0;
		if (mkdir(dir, 0755) == 0 && sudo && chown(dir, uid, gid)) {}
		*s = '/';
	}
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	FILE *f = fopen(tmp, "wb");
	bool ok = f != NULL;
	for (unsigned i = 0; ok && i < p->n; i++)
		ok = fprintf(f, "%lld %s\n", p->e[i].t, p->e[i].key) > 0;
	if (ok && (fflush(f) || fsync(fileno(f))))
		ok = false;
	if (f && fclose(f))
		ok = false;
	int own = 0;
	if (ok && sudo && chown(tmp, uid, gid))
		own = errno;
	if (!ok || rename(tmp, path)) {
		const int e = errno;
		snprintf(note, notesz, "%s: %s", f ? "writing or renaming its .tmp" : "creating its .tmp", strerror(e));
		unlink(tmp);
		return -1;
	}
	if (own)
		snprintf(note, notesz, "%u titles (its owner not set: %s)", p->n, strerror(own));
	else
		snprintf(note, notesz, "%u titles", p->n);
	return 0;
}

/* The Home row's order: ord[pos] = the title index shown at row position pos, for nt titles whose keys are keys[i]
 * (NULL or "": never recorded). Recorded titles first, the latest end first (the record's order, not its times);
 * the titles never played after them in the library's order (index order: its titles by name, then titles.conf's
 * lines). */
static inline void played_order_(const struct played *p, const char *const *keys, unsigned nt, unsigned *ord,
                                 unsigned ctl)
{
	enum { NONE = -1 };
	for (unsigned i = 0; i < nt; i++)
		ord[i] = i;
	if (ctl & PLAYED_CTL_IGNORE)
		return;
	/* each title's place in the record, higher the later end (NONE: never played); an insertion sort, stable
	 * (nt <= a few hundred, once per run's end) */
	long long tk[nt ? nt : 1];
	for (unsigned i = 0; i < nt; i++) {
		const int k = keys[i] && keys[i][0] ? played_find(p, keys[i]) : NONE;
		tk[i] = k >= 0 && (ctl & PLAYED_CTL_BY_TIME) ? p->e[k].t : k;
	}
	for (unsigned i = 1; i < nt; i++) {
		const unsigned v = ord[i];
		unsigned j = i;
		for (; j > 0; j--) {
			const long long a = tk[ord[j - 1]], b = tk[v];
			const bool before = (ctl & PLAYED_CTL_ASCENDING) ? (b != NONE && (a == NONE || b < a))
			                                                 : b > a;  /* NONE (-1) below every place */
			if (!before)
				break;
			ord[j] = ord[j - 1];
		}
		ord[j] = v;
	}
}

static inline void played_order(const struct played *p, const char *const *keys, unsigned nt, unsigned *ord)
{
	played_order_(p, keys, nt, ord, 0);
}

/* Title ti's position in ord (nt entries); 0 when it is not there. */
static inline unsigned played_pos(const unsigned *ord, unsigned nt, unsigned ti)
{
	for (unsigned i = 0; i < nt; i++)
		if (ord[i] == ti)
			return i;
	return 0;
}

#endif /* ARIEL_LAUNCHER_PLAYED_H */
