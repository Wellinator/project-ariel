/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the list of the Package Installer: the packages of a source, in order, each with its state
 * (sdk/CONTRACT-package-installer.md sections 2, 3, 6 and 9; sdk/PROPOSAL-pkg-install.md 4A). The state only: no drawing, no
 * queue, no install. Header-only, CPU only; shell/pkg_list_test.
 *
 *   sources   each mounted USB drive's top folder, then the console's /data/pkg. Not their subfolders. Taken: regular files
 *             named *.pkg or *.exfat in any case, not hidden ones (".x.pkg") and no links, PKG_ROWS at most
 *   turn      pkg_list_turn, once a turn of the menu's loop while the page is open, after slow_turn. It touches no file: one
 *             job at a time (slow_io.h) reads the shown source's folder, every PKG_EVERY_NS, or looks at one file
 *             (pkg_look.h), the first in the list that was not. A file already looked at is looked at again only when its
 *             size, its time or its inode is another, and then, as a file that comes while the page is open, once they stand still between two reads
 *             of the folder: one being copied is `reading`
 *   failed    a file that could not be read (PKG_R_IO), or whose look slow_io.h left behind, or whose icon could not be read again: looked
 *             at once more each time the page opens (the first turn after pkg_list_stop), after the files that did not fail
 *   damaged   a file the folder names and whose fstatat fails, others' not: the drive is good. Its row stays as it was; with none, it is
 *             left out: its size, and that it is a file, are not known. Every file's fails: the drive's trouble, the rows are those of before
 *   a drive   gone or another in its place (slow_store.gen): its source and rows are gone in the same turn, and what a job found
 *             there is not used. One that does not answer keeps its rows (slow_silent says so); nothing is started there
 *   another   source shown: its first job waits for the one under way, which is told to end. One stuck in the kernel is waited for
 *             until slow_io.h leaves it behind, SLOW_LIMIT_NS (15 s): `known` is false meanwhile, or the rows are those of last time
 *   deletion  each row says which file it is (pkg_was), read with the folder: a deletion takes that one alone. The file of one that runs is
 *             not looked at (pkg_list_leave, which pkg_queue.h calls): a file deleted while it is open keeps its drive from being closed
 *   counts    the folder of each source not shown is read once each time the page opens, when nothing is left to look at in the shown one: how many
 *             files it has that a row would be made for, none looked at. With the page closed (pkg_list_closed_turn) every
 *             source is, once from when its drive came: for the banner of a drive just plugged in
 *   held      the rows of every source, also with the page closed (pkg_list_stop), so that it opens as it was, until pkg_list_free:
 *             before a title starts. The icons (side^2 x 4 bytes each, 64 MiB at most) of the shown source alone, and none once the page
 *             is closed; shown again, each package is looked at again for its icon, and its row stays as it is
 */
#ifndef ARIEL_LAUNCHER_PKG_LIST_H
#define ARIEL_LAUNCHER_PKG_LIST_H

#include <sys/stat.h>
#include "pkg_look.h"
#include "place.h"
#include "slow_io.h"

#define PKG_ROWS     256u
#define PKG_EVERY_NS 2000000000ull
#define PKG_COUNT_NS 30000000000ull     /* a count that failed is made again after this */
#define PKG_ICON_SIDE 256u
#define PKG_FILE     766u               /* a name: NAME_MAX, but vfat, exfat and ntfs give 255 UTF-16 units, up to 3 bytes each in UTF-8 */
#define PKG_SOURCES  (SLOW_SSD + 1)     /* 0 .. 7: /mnt/usb<k>; PKG_CONSOLE */
#define PKG_CONSOLE  SLOW_SSD           /* the internal SSD is no source */

_Static_assert(PKG_LOOK_MS * 1000000ull < SLOW_LIMIT_NS, "a package's time ends before its drive's");

enum pkg_state { PKG_ST_READING, PKG_ST_READY, PKG_ST_REFUSED, PKG_ST_INSTALLED, PKG_ST_QUEUED, PKG_ST_INSTALLING };

struct pkg_stamp { unsigned long long size; long long s, ns; };
/* a file as the folder's read found it: its folder's mount (place.h; 0: not known), its inode (0: not compared, FAT and exFAT), its stamp */
struct pkg_was { uint64_t mnt, ino; struct pkg_stamp st; };
struct pkg_row {
	char file[PKG_FILE], name[PARAM_STR], title_id[16], version[16];
	unsigned long long size;
	unsigned char platform, kind, state, reason;    /* pkg_look.h's; the queue gives the last two states */
	bool locked;
	int io;                         /* PKG_R_IO: errno; 0: pkg-check failed, or the look did not end */
	int icon;                       /* the picture's number (pkg_list_icon), never given twice; -1: none (yet), or not now */
	unsigned place;                 /* PKG_ST_QUEUED: 1 is the next */
	/* how its last job failed (pkg_queue_mark); reason 0: none did. location: the job's; needed, free: PKG_R_NO_SPACE's */
	struct pkg_last { unsigned char reason; bool maybe, remove; int io; char location[48]; unsigned long long needed, free; } last;
	struct pkg_was was;             /* for pkg_queue_delete */
};
/* what is drawn; good until the next call that is not pkg_list_icon */
struct pkg_view {
	unsigned nsource, source;       /* the sources there now, the one shown */
	unsigned char at[PKG_SOURCES];  /* each source: a USB drive's number (slow_name has its name), or PKG_CONSOLE */
	struct pkg_count { bool known, more; unsigned n; } count[PKG_SOURCES];  /* as at[]: its packages, refused ones too; not known: not read, or not lately */
	unsigned nrow;
	const struct pkg_row *row;      /* in the list's order */
	unsigned reading;               /* rows not looked at yet */
	bool known;                     /* the folder was read: with nrow 0, there is no package. false: not yet, up to 15 s after another was shown */
	bool unread;                    /* its last read failed, or no package's file in it could be read: the rows are those of before; tried again */
	bool more;                      /* it has more than PKG_ROWS packages, the rest is not shown */
};

struct pkg_file { char file[PKG_FILE]; struct pkg_stamp st; uint64_t ino; bool bad; };         /* bad: its fstatat failed, no st */
struct pkg_ent {
	struct pkg_row r;
	struct pkg_stamp st;
	bool looked, still;             /* still: as it was in the folder's read before this one, or there in the first */
	bool here;                      /* in the folder's last read */
	char id[64];                    /* r.title_id whole */
	uint8_t *icon;
	bool again;                     /* its icon was let go: to be looked at for it alone */
	bool failed;                    /* its last look did: again when the page opens, after the others */
};
struct pkg_source { unsigned gen; bool there, known, unread, more, counted; unsigned n; struct pkg_ent *e; uint64_t at, tried; };   /* tried: counted then, or a count of it failed */

struct pkg_job {
	struct slow_job j;
	int k;
	unsigned gen;
	struct pkg_look_cfg cfg;
	bool count;                     /* the folder read for its count alone */
	bool look, done;                /* look: one file; else the folder. done: the answer is of use */
	bool moved;                     /* look: it is not as it was listed */
	bool failed;                    /* the folder: it, or every file in it, could not be read */
	bool more;
	uint64_t mnt;                   /* the folder's mount */
	unsigned n;
	struct pkg_file *f;             /* the folder's files; look: the one, as it was listed */
	struct pkg_looked o;
};
struct pkg_list {
	struct pkg_look_cfg cfg;                                /* the caller's, before the first turn; its side then PKG_ICON_SIDE at most */
	bool (*installed)(const void *ctx, const char *id);     /* a title of this id is in the library; NULL: none is */
	const void *ctx;
	int k;                          /* the shown source */
	struct pkg_source s[PKG_SOURCES];
	struct slow_task task;
	char under[PKG_FILE];           /* the file the last job looks at, in source under_k; "": it reads a folder. The job left behind is not ours to ask */
	int under_k;
	char leave[PKG_FILE];           /* this file of source leave_k is not to be looked at; "": none */
	int leave_k;
	int count_k;                    /* the source the last job counts; -1: it does something else */
	bool closed;                    /* pkg_list_stop was called, and no turn since */
	int icons;                      /* the pictures' numbers given */
	struct pkg_row row[PKG_ROWS];
	struct pkg_view v;
};

/* ---- the job ---- */

static inline struct pkg_stamp pkg_stamp_of(const struct stat *st)
{
	return (struct pkg_stamp){ (unsigned long long)st->st_size, st->st_mtim.tv_sec, st->st_mtim.tv_nsec };
}
static inline bool pkg_same(struct pkg_stamp a, struct pkg_stamp b) { return a.size == b.size && a.s == b.s && a.ns == b.ns; }

static inline bool pkg_named(const char *f)
{
	int (*const same)(const char *, const char *) = pkg_ctl & PKG_CTL_CASE ? strcmp : strcasecmp;
	const char *const dot = strrchr(f, '.');
	return dot && f[0] != '.' && (!same(dot, ".pkg") || !same(dot, ".exfat"));
}

static inline void pkg_folder_run(struct pkg_job *o, const char *dir)
{
	const bool links = pkg_ctl & PKG_CTL_LINKS;
	errno = 0;
	const int fd = slow_at(dir) ? open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC | (links ? 0 : O_NOFOLLOW)) : -1;
	DIR *const d = fd < 0 ? NULL : fdopendir(fd);
	if (!d) {
		if (fd >= 0)
			close(fd);
		o->done = slow_absent(errno);   /* no such folder: no package */
		o->failed = slow_failed(errno);
		return;
	}
	struct statfs fs;
	const bool ino = !fstatfs(fd, &fs) && !COPY_PLACE_NO_INO(fs.f_type);
	o->mnt = copy_mount_at(fd, "", AT_EMPTY_PATH);
	int bad = 0;                    /* the errno of a file's fstatat */
	bool good = false;              /* another's did not fail */
	for (;;) {
		struct stat st;
		errno = 0;
		const struct dirent *const e = slow_over() ? NULL : readdir(d);
		if (!e)
			break;
		slow_beat();
		const char *const name = e->d_name;     /* may be longer than d_name's own 256 (readdir(3)) */
		const size_t l = strlen(name);
		if (!pkg_named(name) || l >= PKG_FILE)
			continue;
		const bool fails = fstatat(fd, name, &st, links ? 0 : AT_SYMLINK_NOFOLLOW);
		if (fails) {
			if (slow_absent(errno))
				continue;
			bad = errno, errno = 0;         /* readdir's is told apart below */
		} else {
			good = true;
			if (!S_ISREG(st.st_mode))
				continue;
		}
		if ((o->more = o->n == PKG_ROWS))
			break;
		struct pkg_file *const f = &o->f[o->n++];
		memcpy(f->file, name, l + 1);
		if (!(f->bad = fails))
			f->st = pkg_stamp_of(&st), f->ino = ino ? st.st_ino : 0;
	}
	const int end = errno;
	o->failed = slow_failed(end ? end : good && !(pkg_ctl & PKG_CTL_BAD) ? 0 : bad);
	o->done = !slow_over() && !o->failed;
	closedir(d);
}
static inline void pkg_look_run(struct pkg_job *o, const char *dir)
{
	char p[PATH_MAX];
	struct stat st;
	if ((size_t)snprintf(p, sizeof p, "%s/%s", dir, o->f->file) >= sizeof p || !slow_at(p))
		return;
	errno = 0;
	const int fd = open(p, O_RDONLY | (pkg_ctl & PKG_CTL_LINKS ? 0 : O_NOFOLLOW) | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
	if (fd < 0 || fstat(fd, &st)) {
		o->o.reason = PKG_R_IO, o->o.io = errno;
		snprintf(o->o.why, sizeof o->o.why, "it could not be opened");
		slow_failed(o->o.io);
	} else if (!S_ISREG(st.st_mode) || !pkg_same(pkg_stamp_of(&st), o->f->st)) {
		o->moved = true;
	} else {
		pkg_look(&o->o, fd, o->f->file, &o->cfg);
	}
	o->done = !o->moved && !slow_over();
	if (fd >= 0)
		close(fd);
}
static inline void pkg_job_run(struct slow_job *j)
{
	struct pkg_job *const o = (struct pkg_job *)j;
	char dir[sizeof j->set->root + 16];
	if (o->k == PKG_CONSOLE)
		snprintf(dir, sizeof dir, "%s/data/pkg", j->set->root);
	else
		snprintf(dir, sizeof dir, "%s/mnt/usb%d", j->set->root, o->k);
	(o->look ? pkg_look_run : pkg_folder_run)(o, dir);
}
static inline void pkg_job_drop(struct slow_job *j)
{
	struct pkg_job *const o = (struct pkg_job *)j;
	free(o->o.icon), free(o->f), free(o);
}

/* ---- the rows ---- */

static inline void pkg_source_clear(struct pkg_source *s)
{
	for (unsigned i = 0; i < s->n; i++)
		free(s->e[i].icon);
	free(s->e);
	*s = (struct pkg_source){ .gen = s->gen, .there = s->there };
}
static inline void pkg_icons_drop(struct pkg_source *s)
{
	for (unsigned i = 0; i < s->n; i++)
		if (s->e[i].icon) {
			free(s->e[i].icon);
			s->e[i].icon = NULL, s->e[i].r.icon = -1, s->e[i].again = true;
		}
}
static inline struct pkg_ent *pkg_ent_of(const struct pkg_source *s, const char *file)
{
	for (unsigned i = 0; i < s->n; i++)
		if (!strcmp(s->e[i].r.file, file))
			return &s->e[i];
	return NULL;
}
/* by name, case ignored as in the library (lib_cmp: A to Z alone), then by file */
static inline int pkg_ent_cmp(const void *a, const void *b)
{
	const struct pkg_row *const x = &((const struct pkg_ent *)a)->r, *const y = &((const struct pkg_ent *)b)->r;
	const int c = pkg_ctl & PKG_CTL_ORDER ? strcmp(x->name, y->name) : strcasecmp(x->name, y->name);
	return c ? c : strcmp(x->file, y->file);
}
static inline void pkg_source_sort(struct pkg_source *s)
{
	if (s->n)
		qsort(s->e, s->n, sizeof *s->e, pkg_ent_cmp);
}
static inline void pkg_ent_new(struct pkg_ent *e, const struct pkg_file *f, uint64_t mnt, bool still)
{
	free(e->icon);
	*e = (struct pkg_ent){ .st = f->st, .still = still, .here = true };
	memcpy(e->r.file, f->file, sizeof e->r.file);
	pkg_text(e->r.name, sizeof e->r.name, f->file);
	e->r.size = f->st.size;
	e->r.was = (struct pkg_was){ mnt, f->ino, f->st };
	e->r.icon = -1;
}

static inline void pkg_folder_take(struct pkg_source *s, const struct pkg_job *o)
{
	unsigned n = 0;
	struct pkg_ent *const e = realloc(s->e, (s->n + o->n + 1) * sizeof *e);
	if (!e)
		return;
	s->e = e;
	for (unsigned i = 0; i < s->n; i++)
		e[i].here = false;
	for (unsigned i = 0; i < o->n; i++) {
		struct pkg_ent *x = pkg_ent_of(s, o->f[i].file);
		if (!x) {
			if (o->f[i].bad)
				continue;
			x = &e[s->n++];
			memset(x, 0, sizeof *x);
			pkg_ent_new(x, &o->f[i], o->mnt, !s->known || pkg_ctl & PKG_CTL_GROWING);
		} else if (!o->f[i].bad && (!pkg_same(x->st, o->f[i].st) || (x->r.was.ino != o->f[i].ino && !(pkg_ctl & PKG_CTL_INODE)) || pkg_ctl & PKG_CTL_AGAIN)) {
			pkg_ent_new(x, &o->f[i], o->mnt, pkg_ctl & (PKG_CTL_GROWING | PKG_CTL_AGAIN));
		} else {
			x->here = x->still = true;
		}
	}
	for (unsigned i = 0; i < s->n; i++)
		if (e[i].here)
			e[n++] = e[i];
		else
			free(e[i].icon);
	s->n = n;
	s->known = true, s->unread = false;
	s->more = o->more;
	pkg_source_sort(s);
}
static inline void pkg_look_take(struct pkg_list *l, struct pkg_source *s, struct pkg_job *o)
{
	struct pkg_ent *const e = pkg_ent_of(s, o->f->file);
	if (!e)
		return;
	if (o->moved)
		e->still = false;               /* the folder's next read tells */
	if (!o->done)
		return;
	const struct pkg_looked *const k = &o->o;
	const bool shown = s == &l->s[l->k], seen = e->looked;
	e->looked = true;
	e->again = k->icon && !shown;
	e->failed = seen ? !k->icon && !(pkg_ctl & PKG_CTL_ICON) : k->reason == PKG_R_IO;
	if (k->icon && shown) {
		free(e->icon);                  /* the page opened again before the last look was taken: its picture is still there */
		e->icon = k->icon, e->r.icon = l->icons++;
		o->o.icon = NULL;
	}
	if (seen)                               /* looked at for its icon alone */
		return;
	if (k->name[0])
		memcpy(e->r.name, k->name, sizeof e->r.name);
	memcpy(e->id, k->id, sizeof e->id);
	pkg_text(e->r.title_id, sizeof e->r.title_id, k->id);
	memcpy(e->r.version, k->version, sizeof e->r.version);
	e->r.platform = k->platform, e->r.kind = k->kind, e->r.reason = k->reason;
	e->r.io = k->reason == PKG_R_IO ? k->io : 0;
	e->r.locked = k->reason == PKG_R_STORE || k->reason == PKG_R_ENCRYPTED || (pkg_ctl & PKG_CTL_LOCK && k->reason);
	pkg_source_sort(s);
	if (k->reason)
		printf("[packages] refused: %s: %s\n", pkg_reason_word[k->reason], k->why);
}
/* the look was left behind: its file is not the next one again */
static inline void pkg_look_lost(struct pkg_list *l)
{
	struct pkg_ent *const e = l->under[0] && !(pkg_ctl & PKG_CTL_STALL) ? pkg_ent_of(&l->s[l->under_k], l->under) : NULL;
	if (!e)                                 /* its drive went, and the rows with it */
		return;
	e->failed = true, e->again = false;
	if (e->looked)                          /* looked at for its icon alone */
		return;
	e->looked = true, e->r.reason = PKG_R_IO;
	printf("[packages] refused: %s: its look did not end\n", pkg_reason_word[PKG_R_IO]);
}

/* ---- the menu's side ---- */

static inline void pkg_view_make(struct pkg_list *l)
{
	struct pkg_source *const s = &l->s[l->k];
	struct pkg_view *const v = &l->v;
	*v = (struct pkg_view){ .row = l->row, .known = s->known, .unread = s->unread, .more = s->more };
	for (int k = 0; k < PKG_SOURCES; k++)
		if (l->s[k].there) {
			if (k == l->k)
				v->source = v->nsource;
			v->count[v->nsource] = (struct pkg_count){ l->s[k].known && !l->s[k].unread, l->s[k].more, l->s[k].n };
			v->at[v->nsource++] = (unsigned char)k;
		}
	for (; v->nrow < s->n; v->nrow++) {
		struct pkg_ent *const e = &s->e[v->nrow];
		const bool can = !e->r.reason || pkg_ctl & PKG_CTL_INSTALLED;
		e->r.state = !e->looked ? PKG_ST_READING : can && e->id[0] && l->installed && l->installed(l->ctx, e->id) ? PKG_ST_INSTALLED :
		             e->r.reason ? PKG_ST_REFUSED : PKG_ST_READY;
		v->reading += !e->looked;
		l->row[v->nrow] = e->r;
	}
}

/* the source of the view's index i is shown from the next turn */
static inline void pkg_list_show(struct pkg_list *l, unsigned i)
{
	if (i >= l->v.nsource || l->v.at[i] == l->k)
		return;
	pkg_icons_drop(&l->s[l->k]);
	l->k = l->v.at[i];
	for (int k = 0; k < PKG_SOURCES; k++)           /* a count told to end for it is made after it */
		l->s[k].tried = 0;
}
static inline void pkg_job_stop(struct pkg_list *l)
{
	if (l->task.j)
		atomic_store(&l->task.j->stop, true);
}
/* a look at that file goes, so it is open */
static inline bool pkg_list_reads(const struct pkg_list *l, int k, const char *file)
{
	return l->task.j && atomic_load(&l->task.j->state) == SLOW_RUN && l->under_k == k && !strcmp(l->under, file);
}
/* no look at that file begins until file is NULL; its source's folder is then read at once */
static inline void pkg_list_leave(struct pkg_list *l, int k, const char *file)
{
	if (!file && l->leave[0])
		l->s[l->leave_k].at = 0;
	snprintf(l->leave, sizeof l->leave, "%s", file ? file : "");
	l->leave_k = k;
}
/* the page was closed: the job ends as soon as it can (what it made stays in it until the next turn), the rows are kept */
static inline void pkg_list_stop(struct pkg_list *l)
{
	pkg_job_stop(l);
	pkg_icons_drop(&l->s[l->k]);
	l->closed = true;
}
/* the page opens again: what could not be read may be read now */
static inline void pkg_opened(struct pkg_list *l)
{
	l->closed = false;
	for (int k = 0; k < PKG_SOURCES; k++) {
		l->s[k].counted = false, l->s[k].tried = 0;
		for (unsigned i = 0; i < l->s[k].n; i++) {
			struct pkg_ent *const e = &l->s[k].e[i];
			if (e->looked && e->r.reason == PKG_R_IO)
				e->looked = false, e->r.reason = 0, e->r.io = 0;
			else if (e->looked && e->failed)
				e->again = true;
		}
	}
}
static inline void pkg_list_free(struct pkg_list *l)
{
	pkg_list_stop(l);
	for (int k = 0; k < PKG_SOURCES; k++)
		pkg_source_clear(&l->s[k]);
	pkg_view_make(l);
}

/* a look at e, one of the shown source's, or a read of source k's folder */
static inline void pkg_job_start(struct pkg_list *l, struct slow_io *io, int k, const struct pkg_ent *e, bool count)
{
	struct pkg_job *const o = calloc(1, sizeof *o);
	if (!o || !(o->f = calloc(e ? 1 : PKG_ROWS, sizeof *o->f))) {
		free(o);
		return;
	}
	o->j.run = pkg_job_run, o->j.drop = pkg_job_drop;
	o->k = k, o->gen = l->s[k].gen;
	o->count = count;
	l->count_k = count ? k : -1;
	o->cfg = l->cfg;
	l->under[0] = 0;
	if (e) {
		memcpy(l->under, e->r.file, sizeof l->under);
		l->under_k = l->k;
		o->look = true;
		memcpy(o->f->file, e->r.file, sizeof o->f->file);
		o->f->st = e->st;
	}
	slow_start(io, &l->task, &o->j);
}

/* the sources there now, and what the job that ended found */
static inline void pkg_list_take(struct pkg_list *l, struct slow_io *io)
{
	for (int k = 0; k < PKG_SOURCES; k++) {
		struct pkg_source *const s = &l->s[k];
		const bool there = k == PKG_CONSOLE || io->s[k].mounted;
		const unsigned gen = k == PKG_CONSOLE ? 0 : io->s[k].gen;
		if (s->there == there && s->gen == gen)
			continue;
		s->there = there, s->gen = gen;
		pkg_source_clear(s);
	}
	for (int k = 0; !l->s[l->k].there; k++)         /* the console's is always there */
		if (l->s[k].there)
			l->k = k;
	struct pkg_job *const o = (struct pkg_job *)slow_take(&l->task);
	if (slow_lost(&l->task)) {                      /* its drive stopped or went */
		if (l->count_k >= 0)
			l->s[l->count_k].counted = (pkg_ctl & PKG_CTL_ONCE) != 0;
		else
			pkg_look_lost(l);
	}
	if (o) {
		slow_ask_all(io, o->j.failed);
		struct pkg_source *const of = &l->s[o->k];
		if (of->gen == o->gen || pkg_ctl & PKG_CTL_LATE) {
			if (o->look)
				pkg_look_take(l, of, o);
			else if (o->done)
				pkg_folder_take(of, o);
			else if (o->failed)
				of->unread = true;
			if (o->count && !o->done)       /* told to end, or it failed: again, but not at once */
				of->counted = (pkg_ctl & PKG_CTL_ONCE) != 0;
		}
		pkg_job_drop(&o->j);
	}
}
/* the folder of a source not counted yet is read; shown: the page is open, and the shown one's is read by itself */
static inline void pkg_count_next(struct pkg_list *l, struct slow_io *io, bool shown)
{
	const unsigned shut = atomic_load(&io->set.silent) | atomic_load(&io->set.closed);
	for (int k = 0; k < PKG_SOURCES && !(pkg_ctl & PKG_CTL_COUNT); k++) {
		struct pkg_source *const c = &l->s[k];
		const bool had = c->counted || (c->tried && slow_now() - c->tried < PKG_COUNT_NS);
		if ((shown && k == l->k) || !c->there || (had && !(pkg_ctl & PKG_CTL_RECOUNT)) || (k != PKG_CONSOLE && shut >> k & 1u))
			continue;
		c->counted = true, c->tried = slow_now();
		pkg_job_start(l, io, k, NULL, true);
		break;
	}
}

/* Once a turn while the page is open. l->v is what to draw after it. */
static inline const struct pkg_view *pkg_list_turn(struct pkg_list *l, struct slow_io *io, uint64_t now)
{
	const unsigned shut = atomic_load(&io->set.silent) | atomic_load(&io->set.closed);
	if (l->cfg.side > PKG_ICON_SIDE)
		l->cfg.side = PKG_ICON_SIDE;
	if (l->closed && pkg_ctl & PKG_CTL_ENDED)
		pkg_opened(l);
	pkg_list_take(l, io);
	struct pkg_source *const s = &l->s[l->k];
	if (l->closed)                                  /* after the job that ended while it was closed: if it failed, it is tried again too */
		pkg_opened(l);
	pkg_view_make(l);
	if (l->task.j) {
		const struct pkg_job *const other = (struct pkg_job *)l->task.j;
		if (other->k != l->k && (!other->count || (!s->known && (!s->unread || pkg_ctl & PKG_CTL_RESTART))))   /* another source's: not waited for longer than it must */
			pkg_job_stop(l);
		return &l->v;
	}
	if (l->k != PKG_CONSOLE && shut >> l->k & 1u && !(pkg_ctl & PKG_CTL_SILENT))
		return &l->v;
	if (!s->at || now - s->at >= PKG_EVERY_NS) {
		s->at = now ? now : 1;
		pkg_job_start(l, io, l->k, NULL, false);
		return &l->v;
	}
	const struct pkg_ent *e = NULL;                 /* one not looked at, else one that is to have its icon again; then those that failed */
	for (unsigned i = 0, best = 4; i < s->n; i++) {
		const struct pkg_ent *const x = &s->e[i];
		const unsigned rank = (x->failed && !(pkg_ctl & PKG_CTL_FIRST) ? 2 : 0) + x->looked;
		const bool leave = l->leave_k == l->k && !strcmp(x->r.file, l->leave) && !(pkg_ctl & PKG_CTL_LEAVE);
		if (x->still && (!x->looked || x->again) && rank < best && !leave)
			e = x, best = rank;
	}
	if (e) {
		pkg_job_start(l, io, l->k, e, false);
		return &l->v;
	}
	pkg_count_next(l, io, true);
	return &l->v;
}
/* Once a turn while the page is closed, in place of pkg_list_turn: each source's folder is read once from when it is there, for the view's `count`.
 * Nothing in it is looked at. Not while a title runs (pkg_list_free) */
static inline const struct pkg_view *pkg_list_closed_turn(struct pkg_list *l, struct slow_io *io)
{
	l->closed = true;
	pkg_list_take(l, io);
	pkg_icons_drop(&l->s[l->k]);            /* of a look that ended as the page closed */
	pkg_view_make(l);
	if (!l->task.j)
		pkg_count_next(l, io, false);
	return &l->v;
}

/* picture `icon`, cfg.side squared RGBA8; NULL: its row is gone, or its source is not shown now */
static inline const uint8_t *pkg_list_icon(const struct pkg_list *l, int icon)
{
	for (int k = 0; icon >= 0 && k < PKG_SOURCES; k++)
		for (unsigned i = 0; i < l->s[k].n; i++)
			if (l->s[k].e[i].r.icon == icon)
				return l->s[k].e[i].icon;
	return NULL;
}

/* The focus: it follows its file when the rows move. */
struct pkg_focus { char file[PKG_FILE]; int k; unsigned row; };
static inline void pkg_focus_set(struct pkg_focus *f, const struct pkg_view *v, unsigned row)
{
	f->k = v->at[v->source];
	f->row = v->nrow ? row < v->nrow ? row : v->nrow - 1 : 0;
	snprintf(f->file, sizeof f->file, "%s", v->nrow ? v->row[f->row].file : "");
}
/* after each turn: its row now. Its file gone: the row that took its place, the last one at most; another source: the first */
static inline unsigned pkg_focus_turn(struct pkg_focus *f, const struct pkg_view *v)
{
	const bool same = f->k == v->at[v->source];
	for (unsigned i = 0; same && i < v->nrow && !(pkg_ctl & PKG_CTL_FOCUS); i++)
		if (!strcmp(v->row[i].file, f->file)) {
			f->row = i;
			return i;
		}
	pkg_focus_set(f, v, same ? f->row : 0);
	return f->row;
}

#endif /* ARIEL_LAUNCHER_PKG_LIST_H */
