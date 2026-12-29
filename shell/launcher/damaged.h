/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the damaged titles: folders in a title's place that cannot be played, for Settings > Storage's lists
 * (DESIGN.md "Storage", A storage's titles), where they can be deleted. Never in Home or the Library. Header-only, CPU
 * only: used by the launcher and shell/copy_run_test.
 *
 * Where, and what says a folder is a title's: ariel_copy's own rules for a delete (shell/ariel_copy.c in_place and
 * title_evidence), so that none is listed that it would refuse for its files:
 *   - a real folder directly in <root>/user/app, or directly in a homebrew or etaHEN/games root, or in manual.lst: an
 *     eboot.bin or a sce_sys folder is enough, but not a sce_sys with a param.sfo and no param.json (a save);
 *   - one folder below any other root (two with scan_depth 2, under a folder that is no title itself): both.
 * No dot name, no link, and no folder that holds a registration root. The roots are the registration's
 * (launcher/register.h), its defaults included whatever the configuration, as ariel_copy reads them.
 * Listed when the library does not have it (by device and inode) and it has no eboot.bin, no param.json, a param.json
 * that cannot be read, or no title id in it. A whole title that the library does not show (a second copy of one, or one
 * still being registered) is not damaged, and is not listed.
 *
 * The walk runs on its own thread, one at a time, as a title's size does (launcher/dirsize.h), and only while Settings >
 * Storage is on the screen: at its opening, and again when the library, the drives or a copy changed what is there
 * (dmg_due). It is a job (launcher/slow_io.h): a storage that does not answer is left out (not_read: what was listed there
 * stays), a walk stuck on one is left behind. Never at the launcher's start, while a title is open or while ariel_copy works; a title's start stops one
 * under way (dmg_stop) at its next folder.
 */
#ifndef ARIEL_LAUNCHER_DAMAGED_H
#define ARIEL_LAUNCHER_DAMAGED_H

#include <dirent.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <time.h>
#include "library.h"
#include "register.h"
#include "slow_io.h"

#define DMG_MAX   32            /* listed at most */
#define DMG_LIB   64            /* the library's folders compared */

enum { DMG_CTL_ONE_MARK = 1u << 0, DMG_CTL_WITH_LIBRARY = 1u << 1, DMG_CTL_NO_STOP = 1u << 2, DMG_CTL_ANY_TIME = 1u << 3,
       DMG_CTL_HOLDS_ROOT = 1u << 4 };
struct dmg_item {
	char dir[512];                  /* the folder on the host, links resolved */
	char why[24];                   /* "No eboot.bin", ... (settings.h set_game bad) */
	unsigned state;                 /* its size, the launcher's (enum size_state): kept across walks by dir */
	unsigned long long size, largest;
	struct copy_place at;           /* that folder as it was looked at (launcher/place.h) */
};
struct dmg_scan {
	struct slow_task task;
	bool busy;                      /* started and not yet handed by dmg_poll */
	atomic_bool stop;
	unsigned not_read;              /* the storages the last walk could not read (bit k: slow_at.h) */
	struct reg_cfg cfg;             /* its own copies: the thread reads nothing of the launcher's */
	char lib[DMG_LIB][512];
	unsigned nlib;
	unsigned ctl;
	unsigned n;
	struct dmg_item item[DMG_MAX];
	struct { dev_t dev; ino_t ino; } libid[DMG_LIB];
	char root[2 * REG_MAX_ROOTS][PATH_MAX];         /* the roots there now, resolved */
	unsigned nroot;
};

/* A game's name from its folder's param.json; false: it has none that can be read. */
static inline bool dmg_param(const char *folder, struct param_info *pi)
{
	char p[PATH_MAX + 32], err[160];
	size_t len = 0;
	snprintf(p, sizeof p, "%s/sce_sys/param.json", folder);
	char *js = lib_read(p, 1u << 20, &len);
	const bool ok = js && !param_parse(js, len, pi, err, sizeof err);
	free(js);
	return ok;
}
static inline bool dmg_name_of(const char *folder, char *out, size_t n)
{
	struct param_info pi;
	const char *nm = dmg_param(folder, &pi) ? param_name(&pi) : NULL;
	if (!nm || !nm[0])
		return false;
	snprintf(out, n, "%s", nm);
	return true;
}

static inline bool dmg_is(const char *folder, const char *name, bool dir)
{
	char p[PATH_MAX + 64];
	struct stat st;
	snprintf(p, sizeof p, "%s/%s", folder, name);
	return slow_at(p) && !lstat(p, &st) && !S_ISDIR(st.st_mode) == !dir;
}

/* Why a folder cannot be played, or NULL (it can, or nothing says it is a title). one: one mark is enough. */
static inline const char *dmg_why(const char *folder, bool one)
{
	const bool eboot = dmg_is(folder, title_exe_name(folder), false), sys = dmg_is(folder, "sce_sys", true);
	const bool save = dmg_is(folder, "sce_sys/param.sfo", false) && !dmg_is(folder, "sce_sys/param.json", false);
	if (!(eboot && sys) && !(one && (eboot || (sys && !save))))
		return NULL;
	char p[PATH_MAX + 32];
	struct param_info pi;
	snprintf(p, sizeof p, "%s/%s", folder, title_exe_name(folder));
	if (!reg_is_file(p))
		return "No eboot.bin";
	snprintf(p, sizeof p, "%s/sce_sys/param.json", folder);
	if (!reg_is_file(p))
		return "No param.json";
	if (!dmg_param(folder, &pi))
		return "Damaged param.json";
	return reg_title_id_ok(pi.title_id) ? NULL : "No title ID";
}

static inline bool dmg_stopped(const struct dmg_scan *d)
{
	return (atomic_load(&d->stop) || slow_over()) && !(d->ctl & DMG_CTL_NO_STOP);
}

/* One folder in a title's place, taken when it is damaged. */
static inline void dmg_one(struct dmg_scan *d, const char *folder, bool one)
{
	char real[PATH_MAX];
	struct stat st;
	struct copy_place at, now;
	if (dmg_stopped(d) || d->n >= DMG_MAX || !slow_at(folder) || lstat(folder, &st) || !S_ISDIR(st.st_mode))
		return;
	copy_place_of(folder, &at);
	errno = 0;
	const char *why = dmg_why(folder, one || (d->ctl & DMG_CTL_ONE_MARK));
	if (slow_failed(errno))                 /* its drive failed meanwhile: nothing is known of it */
		return;
	if (!why || !realpath(folder, real) || strlen(real) >= sizeof d->item[0].dir)
		return;
	for (unsigned k = 0; k < d->nlib && !(d->ctl & DMG_CTL_WITH_LIBRARY); k++)
		if (d->libid[k].ino == st.st_ino && d->libid[k].dev == st.st_dev)
			return;
	for (unsigned k = 0; k < d->nroot && !(d->ctl & DMG_CTL_HOLDS_ROOT); k++)
		if (reg_under(d->root[k], real))
			return;
	for (unsigned k = 0; k < d->n; k++)     /* a root inside another: seen already */
		if (!strcmp(d->item[k].dir, real))
			return;
	copy_place_of(folder, &now);
	if (!copy_place_same(&at, &now))        /* its drive changed meanwhile: another walk follows (launcher.c storage_refresh) */
		return;
	struct dmg_item *i = &d->item[d->n++];
	memset(i, 0, sizeof *i);
	snprintf(i->dir, sizeof i->dir, "%s", real);
	snprintf(i->why, sizeof i->why, "%s", why);
	i->at = at;
}

/* The folders of dir, depth levels down, but not inside a title. */
static inline void dmg_below(struct dmg_scan *d, const char *dir, bool one, unsigned depth)
{
	DIR *o = slow_opendir(dir);
	if (!o)
		return;
	for (struct dirent *e; !dmg_stopped(d) && (e = readdir(o));) {
		char p[PATH_MAX], real[PATH_MAX];
		struct stat st;
		if (e->d_name[0] == '.' || (size_t)snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= sizeof p ||
		    lstat(p, &st) || !S_ISDIR(st.st_mode))
			continue;
		dmg_one(d, p, one);
		struct param_info pi;
		if (depth > 1 && realpath(p, real) && !(dmg_param(p, &pi) && pi.title_id[0]))
			dmg_below(d, p, false, depth - 1);
	}
	closedir(o);
	slow_off();
}

/* A root as ariel_copy judges it: directly in <storage>/homebrew or /etaHEN/games one mark is enough. */
static inline bool dmg_games_root(const char *console)
{
	const char *rel = reg_under(console, "/data") ? console + 5 : strlen(console) >= 9 ? console + 9 : "";
	return !strcmp(rel, "/homebrew") || !strcmp(rel, "/etaHEN/games");
}

static inline void dmg_walk(struct dmg_scan *d)
{
	char p[PATH_MAX];
	struct stat st;
	struct reg_cfg *def = calloc(1, sizeof *def);
	if (!def)
		return;
	reg_default_roots(def);
	d->n = d->nroot = 0;
	unsigned nl = 0;
	for (unsigned k = 0; k < d->nlib; k++)
		if (slow_at(d->lib[k]) && !stat(d->lib[k], &st)) {
			d->libid[nl].dev = st.st_dev;
			d->libid[nl++].ino = st.st_ino;
		}
	d->nlib = nl;
	const struct reg_cfg *const from[2] = { &d->cfg, def };
	for (unsigned c = 0; c < 2; c++)
		for (unsigned r = 0; r < from[c]->nroots; r++) {
			reg_host(&d->cfg, from[c]->roots[r], p, sizeof p);
			if (slow_at(p) && realpath(p, d->root[d->nroot]))
				d->nroot++;
		}
	snprintf(p, sizeof p, "%s/user/app", d->cfg.root);
	dmg_below(d, p, true, 1);
	for (unsigned c = 0; c < 2; c++)
		for (unsigned r = 0; r < from[c]->nroots; r++) {
			reg_host(&d->cfg, from[c]->roots[r], p, sizeof p);
			dmg_below(d, p, dmg_games_root(from[c]->roots[r]), c ? 1 : d->cfg.depth);
		}
	for (unsigned m = 0; m < d->cfg.nmanual; m++) {
		reg_host(&d->cfg, d->cfg.manual[m], p, sizeof p);
		dmg_one(d, p, true);
	}
	free(def);
}

struct dmg_job { struct slow_job j; struct dmg_scan s; };
static inline void dmg_run(struct slow_job *j) { dmg_walk(&((struct dmg_job *)j)->s); }
static inline void dmg_drop(struct slow_job *j) { free(j); }

/* Starts a walk (cfg: the registration's; the library's folders are d->lib, set by the caller), on its own copy of what it
 * needs. false: one is running, or no thread. */
static inline bool dmg_start(struct slow_io *io, struct dmg_scan *d, const struct reg_cfg *cfg)
{
	struct dmg_job *j = d->busy ? NULL : calloc(1, sizeof *j);
	if (!j)
		return false;
	j->j.run = dmg_run;
	j->j.drop = dmg_drop;
	j->s.cfg = *cfg;
	j->s.ctl = d->ctl;
	j->s.nlib = d->nlib;
	memcpy(j->s.lib, d->lib, sizeof d->lib);
	atomic_store(&d->stop, false);
	return d->busy = slow_start(io, &d->task, &j->j);
}
/* The walk under way told to end, and waited for at most wait_ms (0: not at all). */
static inline void dmg_stop(struct dmg_scan *d, unsigned wait_ms)
{
	if (!d->busy)
		return;
	atomic_store(&d->stop, true);
	if (d->task.j && !(d->ctl & DMG_CTL_NO_STOP))
		atomic_store(&d->task.j->stop, true);
	for (unsigned k = 0; k < wait_ms && d->task.j && atomic_load(&d->task.j->state) == SLOW_RUN; k++)
		nanosleep(&(struct timespec){ 0, 1000000 }, NULL);
}
/* true once a walk has ended or was left behind; *whole: not stopped on its way (its items are all there is, but for the
 * storages of not_read). */
static inline bool dmg_poll(struct dmg_scan *d, bool *whole)
{
	struct dmg_job *j = d->busy ? (struct dmg_job *)slow_take(&d->task) : NULL;
	const bool lost = slow_lost(&d->task);
	if (!j && !(d->busy && lost))
		return false;
	d->busy = false;
	*whole = j && !atomic_load(&d->stop);
	if (j) {
		d->n = j->s.n;
		memcpy(d->item, j->s.item, sizeof d->item);
		d->not_read = j->j.refused | j->j.failed;
		dmg_drop(&j->j);
	}
	return true;
}

/* Whether a walk starts this turn. shown: Settings > Storage is on the screen; stale: nothing walked since it opened, or
 * the library, the drives or a copy changed since; title: one is open (behind Home too); copying: ariel_copy works. */
static inline bool dmg_due(bool shown, bool stale, bool title, bool copying, bool busy, unsigned ctl)
{
	return shown && stale && !busy && ((!title && !copying) || (ctl & DMG_CTL_ANY_TIME));
}

#endif /* ARIEL_LAUNCHER_DAMAGED_H */
