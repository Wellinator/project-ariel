/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's per-title options the user chooses, kept in one file (rules and state only: no
 * drawing, no label text; the rows that show and change them are the UI track's, sdk/PROPOSAL-frame-rate-cap.md
 * "Amendment 1"). Header-only, used by the launcher and shell/title_opts_test.c.
 *
 * The one option so far: the frame-rate cap (sdk/PROPOSAL-frame-rate-cap.md 2A, 3A, 4A): 0 off (the default), 1 a
 * flip at most every 2 vblanks, 2 every 3; a library title's own, kept by its title id.
 *
 * Where it lives (2A): ONE file of Ariel's beside the PS5's app.db (launcher/appdb.h),
 * <root>/system_data/priv/mms/ariel-title-options; the PS5 keeps its per-title system state in that folder
 * (sdk/PROPOSAL-appdb.md; launcher/played.h's header). <root> is the launcher's library root (system/libs/root_rule.h,
 * "" for the image's ARIEL_ROOT=/). Only the default library reads and writes it: under --games / --no-games the
 * options live in memory only, so a test writes nothing outside its own folder (as app.db, launcher.c).
 *
 * The form: text, one line per title and option, "<titleId> <option> <value>\n", one space between the three
 * (here "PPSA01234 flip_rate_cap 1"). A missing file, or no line for a title, is 0 (off). A value that is not
 * exactly 0, 1 or 2 reads as 0. Two lines for one title and option: the later one counts, and a set keeps only
 * the first, rewritten. Every other line (another option, a line this launcher does not know) is kept as it is
 * on each rewrite: the same file holds the title's Patches ("PPSA01234 render-size 1080p", launcher/title_tune.h).
 * The text has no size of its own; TOPTS_CAP only guards against a damaged file, which would be read whole into
 * memory: a larger one is read up to its last whole line and never rewritten (a set holds in memory only).
 *
 * Writing (launcher/played.h's rules): read once at the launcher's start and kept in memory; written whole when a
 * value is set, to "<file>.tmp", flushed to the disk (fsync) and renamed over the file (a reader never sees half
 * of one; a power cut leaves the old file or the new one; on failure the .tmp is removed); its folders made
 * first, owned by the user under sudo, as the .tmp is.
 *
 * The UI track's API (the state; the rows and their labels are the UI's):
 *   title_opts_rate_cap(o, id)            the stored cap of a title (0 for none, a NULL or "" id: titles.conf)
 *   title_opts_set_rate_cap(o, id, v, ..) stores v (0..2) for the title and saves the file
 *   title_opts_publish_rate_cap(ring, v)  the running title's cap at its next flip (its status page's word)
 * The launcher's own: title_opts_load (at its start), title_opts_start_cap and title_opts_game_argv (a title's
 * command line at its start).
 */
#ifndef ARIEL_LAUNCHER_TITLE_OPTIONS_H
#define ARIEL_LAUNCHER_TITLE_OPTIONS_H

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include "../../system/libs/frame_ring.h"

#define TOPTS_FILE      "/system_data/priv/mms/ariel-title-options"
#ifndef TOPTS_CAP
#define TOPTS_CAP       (16u << 20)     /* the file's text at most: some 400,000 lines */
#endif
#define TOPTS_RATE_CAP  "flip_rate_cap"
#define TOPTS_RATE_MAX  2u              /* the console's limit: sceVideoOutSetFlipRate's rates 0..2 */

/* title_tune_test's control: a build without it (the file's bytes may then reach the disk after its new name) */
#ifndef TOPTS_SYNC
#define TOPTS_SYNC(f)   fsync(fileno(f))
#endif

struct title_opts {                     /* all zero before its first load */
	bool disk;                      /* a file behind it (the default library); false: memory only, on purpose with path
	                                 * "", else because the file could not be read and must not be written over */
	bool frozen;                    /* the file was larger than TOPTS_CAP: never rewritten */
	bool pending;                   /* changed in memory, to be saved soon (launcher/title_tune.h); any save clears it */
	bool unsaved;                   /* the last save of the file failed (never set with path "") */
	bool sudo;
	uid_t uid;
	gid_t gid;
	char path[4096];
	size_t len;                     /* text's bytes, whole lines each ending in '\n' */
	size_t cap;                     /* text's room */
	char *text;                     /* NULL: none yet */
};

static inline void title_opts_path(char *out, size_t n, const char *root)
{
	snprintf(out, n, "%s" TOPTS_FILE, root);
}

/* A title id fit for the file: not empty, no space, no line break. */
static inline bool topts_id_ok(const char *id)
{
	return id && id[0] && !strpbrk(id, " \n\r");
}

/* The line [a, e) (without its '\n') is "<id> <opt> <value>": the value's start, else NULL. */
static inline const char *topts_match(const char *a, const char *e, const char *id, const char *opt)
{
	const size_t il = strlen(id), ol = strlen(opt);
	if ((size_t)(e - a) < il + ol + 2 || memcmp(a, id, il) || a[il] != ' ' || memcmp(a + il + 1, opt, ol) ||
	    a[il + 1 + ol] != ' ')
		return NULL;
	return a + il + ol + 2;
}

/* The next line of the text from *at, as [a, e) without its '\n'. false: no more. */
static inline bool topts_line(const struct title_opts *o, size_t *at, const char **a, const char **e)
{
	if (*at >= o->len)
		return false;
	*a = o->text + *at;
	const char *nl = memchr(*a, '\n', o->len - *at);
	*e = nl ? nl : o->text + o->len;
	*at = (size_t)(*e - o->text) + 1;
	return true;
}

/* Text being made, in memory that grows. */
struct topts_buf { char *p; size_t n, cap; bool failed; };
static inline void topts_put(struct topts_buf *b, const char *s, size_t n)
{
	if (!n)
		return;
	if (!b->failed && b->n + n > b->cap) {
		size_t cap = b->cap ? b->cap : 4096;
		while (cap < b->n + n)
			cap *= 2;
		char *t = realloc(b->p, cap);
		if (t)
			b->p = t, b->cap = cap;
		else
			b->failed = true;
	}
	if (b->failed)
		return;
	memcpy(b->p + b->n, s, n);
	b->n += n;
}
/* The options' text is b's from here. false, and nothing changed: out of memory, or past TOPTS_CAP. */
static inline bool topts_adopt(struct title_opts *o, struct topts_buf *b)
{
	if (b->failed || b->n >= TOPTS_CAP) {
		free(b->p);
		return false;
	}
	free(o->text);
	o->text = b->p;
	o->len = b->n;
	o->cap = b->cap;
	return true;
}

/* The options of root's file (root NULL: none, memory only). A missing file: none, 0. 0, or -1 (read error: none,
 * memory only); why in note. sudo, uid, gid: the owner of the folders and the file a save makes. */
static inline int title_opts_load(struct title_opts *o, const char *root, bool sudo, uid_t uid, gid_t gid, char *note,
                                  size_t notesz)
{
	o->disk = o->frozen = o->unsaved = o->pending = false;
	o->sudo = sudo;
	o->uid = uid;
	o->gid = gid;
	o->len = 0;
	o->path[0] = 0;
	if (!root) {
		snprintf(note, notesz, "no file (not the default library): in memory only");
		return 0;
	}
	title_opts_path(o->path, sizeof o->path, root);
	o->disk = true;
	FILE *f = fopen(o->path, "rb");
	if (!f) {
		const int e = errno;
		snprintf(note, notesz, "%s: %s", o->path, e == ENOENT ? "none yet: every option off" : strerror(e));
		if (e == ENOENT)
			return 0;
		o->disk = false;
		return -1;
	}
	struct topts_buf b = { 0 };
	char part[16384];
	for (size_t k; b.n < TOPTS_CAP && !b.failed && (k = fread(part, 1, sizeof part, f)) > 0;)
		topts_put(&b, part, k);
	const bool err = b.failed || ferror(f);
	fclose(f);
	if (!err && b.n && b.n < TOPTS_CAP && b.p[b.n - 1] != '\n')
		topts_put(&b, "\n", 1);
	if (b.n >= TOPTS_CAP) {                 /* larger: up to its last whole line, never rewritten */
		b.n = TOPTS_CAP - 1;
		while (b.n && b.p[b.n - 1] != '\n')
			b.n--;
		o->frozen = true;
	}
	if (err || b.failed) {
		snprintf(note, notesz, "%s: not read (%s): every option off, in memory only", o->path,
		         b.failed ? "out of memory" : "read error");
		free(b.p);
		o->disk = false;
		return -1;
	}
	topts_adopt(o, &b);
	unsigned lines = 0;
	for (size_t i = 0; i < o->len; i++)
		lines += o->text[i] == '\n';
	snprintf(note, notesz, "%s: %u lines%s", o->path, lines,
	         o->frozen ? " (too large: read up to there, never rewritten)" : "");
	return 0;
}

/* The stored value of a title's option (the later line of two), its start and length, else NULL. */
static inline const char *topts_value(const struct title_opts *o, const char *id, const char *opt, size_t *vl)
{
	const char *found = NULL, *a, *e;
	for (size_t at = 0; topts_line(o, &at, &a, &e);) {
		const char *v = topts_match(a, e, id, opt);
		if (v) {
			found = v;
			*vl = (size_t)(e - v);
		}
	}
	return found;
}

/* A title's frame-rate cap: 0, 1 or 2; 0 with no line, a value not exactly 0..2, a NULL or "" id (a titles.conf
 * line, a library title with no id). */
static inline unsigned title_opts_rate_cap(const struct title_opts *o, const char *id)
{
	size_t vl = 0;
	const char *v = topts_id_ok(id) ? topts_value(o, id, TOPTS_RATE_CAP, &vl) : NULL;
	return v && vl == 1 && v[0] >= '0' && v[0] <= '0' + (int)TOPTS_RATE_MAX ? (unsigned)(v[0] - '0') : 0u;
}

/* text to the file path: its folders made (each one made here owned by o's uid:gid under sudo), "<path>.tmp"
 * written, flushed (fsync) and renamed over it. 0, or -1 and why in note (the .tmp removed). */
static inline int topts_write(const struct title_opts *o, const char *path, const char *text, size_t len, char *note,
                              size_t notesz)
{
	char dir[4096], tmp[4200];
	snprintf(dir, sizeof dir, "%s", path);
	for (char *s = dir + 1; (s = strchr(s, '/')); s++) {    /* mkdir -p of the file's folder */
		*s = 0;
		if (mkdir(dir, 0755) == 0 && o->sudo && chown(dir, o->uid, o->gid)) {}
		*s = '/';
	}
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	FILE *f = fopen(tmp, "wb");
	bool ok = f != NULL;
	if (ok && len)
		ok = fwrite(text, 1, len, f) == len;
	if (ok && (fflush(f) || TOPTS_SYNC(f)))
		ok = false;
	if (f && fclose(f))
		ok = false;
	int own = 0;
	if (ok && o->sudo && chown(tmp, o->uid, o->gid))
		own = errno;
	if (!ok || rename(tmp, path)) {
		const int e = errno;
		snprintf(note, notesz, "%s: %s: %s", path, f ? "writing or renaming its .tmp" : "creating its .tmp",
		         strerror(e));
		unlink(tmp);
		return -1;
	}
	const int k = snprintf(note, notesz, "%s saved%s%s", path, own ? " (its owner not set: " : "", own ? strerror(own) : "");
	if (own && k > 0 && (size_t)k < notesz)
		snprintf(note + k, notesz - (size_t)k, ")");
	return 0;
}

/* The options to their file (topts_write). 0, or -1 and why in note. */
static inline int title_opts_save(struct title_opts *o, char *note, size_t notesz)
{
	o->pending = false;
	if (!o->disk && !o->path[0]) {
		snprintf(note, notesz, "in memory only (not the default library)");
		return -1;
	}
	o->unsaved = true;
	if (!o->disk) {
		snprintf(note, notesz, "%s could not be read at the start: not rewritten, in memory only", o->path);
		return -1;
	}
	if (o->frozen) {
		snprintf(note, notesz, "the file is too large: not rewritten, in memory only");
		return -1;
	}
	if (topts_write(o, o->path, o->text, o->len, note, notesz))
		return -1;
	o->unsaved = false;
	return 0;
}

/* Sets a title's option in memory: its first line rewritten, later ones of the same title and option dropped,
 * else a line added at the end; value NULL: no line of it left. false when the id is not fit, the text would pass
 * TOPTS_CAP or there is no memory. */
static inline bool topts_set(struct title_opts *o, const char *id, const char *opt, const char *value)
{
	if (!topts_id_ok(id))
		return false;
	char line[2048];        /* the longest: launcher/title_tune.h's TUNE_FOR */
	const int ll = value ? snprintf(line, sizeof line, "%s %s %s\n", id, opt, value) : 0;
	if (ll < 0 || (size_t)ll >= sizeof line)
		return false;
	struct topts_buf b = { 0 };
	bool done = false;
	const char *a, *e;
	for (size_t at = 0; topts_line(o, &at, &a, &e);)
		if (!topts_match(a, e, id, opt)) {
			topts_put(&b, a, (size_t)(e - a));
			topts_put(&b, "\n", 1);
		} else if (!done) {
			topts_put(&b, line, (size_t)ll);
			done = true;
		}
	if (!done)
		topts_put(&b, line, (size_t)ll);
	return topts_adopt(o, &b);
}

/* Stores a title's frame-rate cap (v above 2 stored as 0) and saves the file. 0, or -1 and why in note: the id is
 * not fit (nothing stored), or the file could not be written (the value holds in memory for this run). */
static inline int title_opts_set_rate_cap(struct title_opts *o, const char *id, unsigned v, char *note, size_t notesz)
{
	const char val[2] = { (char)('0' + (v <= TOPTS_RATE_MAX ? v : 0u)), 0 };
	if (!topts_set(o, id, TOPTS_RATE_CAP, val)) {
		snprintf(note, notesz, "the title id \"%s\" cannot be stored", id ? id : "");
		return -1;
	}
	return title_opts_save(o, note, notesz);
}

/* The running title's cap into its status page (ring NULL: no page, nothing): the runtime's flip worker reads it
 * at its next turn (sdk/PROPOSAL-frame-rate-cap.md 3A, 4A). */
static inline void title_opts_publish_rate_cap(struct ariel_frame_ring *ring, unsigned v)
{
	if (ring)
		ariel_system_rate_cap_set(ring, v <= TOPTS_RATE_MAX ? v : 0u);
}

/* The cap a title starts with: a library title's stored one; 0 for a titles.conf line (no id, nothing stored). */
static inline unsigned title_opts_start_cap(const struct title_opts *o, bool game, const char *id)
{
	return game ? title_opts_rate_cap(o, id) : 0u;
}

/* The extra words a library title's command takes: the folder, and "--flip-rate-cap N" before it with a cap. */
static inline int title_opts_game_words(unsigned cap)
{
	return 1 + (cap >= 1 && cap <= TOPTS_RATE_MAX ? 2 : 0);
}

/* A library title's command line (titles.conf "game = <command>", sdk/PROPOSAL-frame-rate-cap.md 3A): after the
 * command's argc words in argv, "--flip-rate-cap N" when cap is 1 or 2 (nothing for 0), then the folder dir, then
 * NULL. argv holds max entries. The new argc, or -1 when they do not fit (argv unchanged). */
static inline int title_opts_game_argv(char **argv, int argc, int max, unsigned cap, char *dir)
{
	static char *const rate[] = { "0", "1", "2" };
	if (argc < 0 || argc + title_opts_game_words(cap) + 1 > max)
		return -1;
	if (cap >= 1 && cap <= TOPTS_RATE_MAX) {
		argv[argc++] = (char *)"--flip-rate-cap";
		argv[argc++] = rate[cap];
	}
	argv[argc++] = dir;
	argv[argc] = NULL;
	return argc;
}

#endif /* ARIEL_LAUNCHER_TITLE_OPTIONS_H */
