/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the room on the USB drives and the internal SSD, asked off the menu thread (slow_io.h). Header-only, CPU
 * only; used by launcher.c and shell/slow_drive_test.
 *
 * statvfs(3) of each mount, once a second while drives are there and at once when one is mounted, in one job. An answer is
 * of one mount (slow_store.gen): never shown for the next one in its slot. A drive's row appears with its first answer
 * or once it is not answering; until then, a frame or two, it is not listed.
 */
#ifndef ARIEL_LAUNCHER_DRIVE_SPACE_H
#define ARIEL_LAUNCHER_DRIVE_SPACE_H

#include <sys/statvfs.h>
#include "settings.h"
#include "slow_io.h"

#define SPACE_EVERY_NS 1000000000ull

struct space_of { unsigned gen; bool known; unsigned long long free, total; };
struct space_job { struct slow_job j; unsigned mask; struct space_of s[SLOW_N]; };
struct drive_space {
	struct slow_task task;
	struct space_of s[SLOW_N];
	uint64_t at;                    /* the last job's start */
};

static inline void space_run(struct slow_job *j)
{
	struct space_job *o = (struct space_job *)j;
	for (int k = 0; k < SLOW_N && !slow_over(); k++) {
		char mp[sizeof j->set->root + 16];
		struct statvfs v;
		if (!(o->mask >> k & 1u))
			continue;
		if (k == SLOW_SSD)
			snprintf(mp, sizeof mp, "%s/mnt/ext1", j->set->root);
		else
			snprintf(mp, sizeof mp, "%s/mnt/usb%d", j->set->root, k);
		errno = 0;
		if (slow_at(mp) && !statvfs(mp, &v)) {
			o->s[k].known = true;
			o->s[k].free = (unsigned long long)v.f_bavail * v.f_frsize;
			o->s[k].total = (unsigned long long)v.f_blocks * v.f_frsize;
		} else
			slow_failed(errno);
		slow_off();
	}
}
static inline void space_drop(struct slow_job *j) { free(j); }

/* Once a turn. true: a storage's room is known now that was not (the rows are to be made again at once). */
static inline bool space_turn(struct drive_space *d, struct slow_io *io, uint64_t now)
{
	bool fresh = false;
	struct space_job *o = (struct space_job *)slow_take(&d->task);
	if (slow_lost(&d->task))
		d->at = 0;
	for (int k = 0; o && k < SLOW_N; k++)
		if ((o->mask >> k & 1u) && o->s[k].known && o->s[k].gen == io->s[k].gen) {
			fresh |= !d->s[k].known || d->s[k].gen != o->s[k].gen;
			d->s[k] = o->s[k];
		}
	if (o) {
		slow_ask_all(io, o->j.failed);
		space_drop(&o->j);
	}
	const unsigned shut = atomic_load(&io->set.silent) | atomic_load(&io->set.closed);
	unsigned mask = 0;
	bool first = false;
	for (int k = 0; k < SLOW_N; k++)
		if (io->s[k].mounted && !(shut >> k & 1u)) {
			mask |= 1u << k;
			first |= d->s[k].gen != io->s[k].gen;
		}
	if (d->task.j || !mask || (d->at && now - d->at < (first ? SPACE_EVERY_NS / 50 : SPACE_EVERY_NS)))
		return fresh;
	if (!(o = calloc(1, sizeof *o)))
		return fresh;
	d->at = now;
	o->j.run = space_run;
	o->j.drop = space_drop;
	o->mask = mask;
	for (int k = 0; k < SLOW_N; k++)
		o->s[k].gen = io->s[k].gen;
	slow_start(io, &d->task, &o->j);
	return fresh;
}

static inline bool space_known(const struct drive_space *d, const struct slow_io *io, int k)
{
	return k >= 0 && k < SLOW_N && d->s[k].known && d->s[k].gen == io->s[k].gen;
}

/* The drives of Storage (settings.h) from what is known: text, /proc/mounts'. No drive is touched. */
static inline void space_facts(const struct drive_space *d, const struct slow_io *io, const char *text, struct sys_facts *f)
{
	set_drives_parse(text, f);
	f->silent = 0;
	unsigned n = 0;
	for (unsigned i = 0; i < f->ndrives; i++) {
		struct set_drive v = f->drive[i];
		const int k = (int)v.slot;
		const bool silent = slow_silent(io, k);
		if (!space_known(d, io, k) && !silent)
			continue;
		if (space_known(d, io, k)) {
			v.free = d->s[k].free;
			v.total = d->s[k].total;
		}
		if (silent)
			f->silent |= 1u << (1 + k);
		f->drive[n++] = v;
	}
	f->ndrives = n;
	f->ssd_at.free = f->ssd_at.total = 0;
	if (space_known(d, io, SLOW_SSD)) {
		f->ssd_at.free = d->s[SLOW_SSD].free;
		f->ssd_at.total = d->s[SLOW_SSD].total;
	} else if (!slow_silent(io, SLOW_SSD) && !(atomic_load(&io->set.closed) >> SLOW_SSD & 1u))
		f->ssd = false;
	if (f->ssd && slow_silent(io, SLOW_SSD))
		f->silent |= 1u << SET_SSD;
}
static inline void space_facts_now(const struct drive_space *d, const struct slow_io *io, struct sys_facts *f)
{
	static char text[16384];
	FILE *p = fopen("/proc/mounts", "r");
	const size_t n = p ? fread(text, 1, sizeof text - 1, p) : 0;
	if (p)
		fclose(p);
	text[n] = 0;
	space_facts(d, io, text, f);
}

/* The storage id of Settings (0 the console's, 1 + slot a drive's, SET_SSD) of a title's folder, by its path and its link's
 * text (slow_key); SET_STORES: a storage that is not mounted. */
_Static_assert(SET_SSD == 1 + SLOW_SSD, "settings.h's storage ids are slow_at.h's, the console first");
static inline unsigned space_store_of(const struct slow_io *io, const char *dir)
{
	const int k = slow_key(&io->set, dir);
	return k == SLOW_NONE ? 0 : io->s[k].mounted ? (unsigned)k + 1 : SET_STORES;
}

/* "USB drive 1 is not answering" (k: slow_at.h's), as a sentence begins. */
static inline void space_silent_text(int k, char *out, size_t n)
{
	char name[32];
	slow_name(k, name, sizeof name);
	if (k == SLOW_SSD)
		name[0] = 'T';
	snprintf(out, n, "%s is not answering", name);
}
static inline void space_play_text(int k, const char *title, char *out, size_t n)
{
	char name[32];
	snprintf(out, n, "%.90s cannot start: %s is not answering", title, slow_name(k, name, sizeof name));
}
/* Play of the title in dir refused, its storage does not answer, with the toast's text. */
static inline bool space_play_refused(const struct slow_io *io, const char *dir, const char *title, char *out, size_t n)
{
	const int k = slow_key(&io->set, dir);
	out[0] = 0;
	if (!slow_silent(io, k))
		return false;
	space_play_text(k, title, out, n);
	return true;
}

#endif /* ARIEL_LAUNCHER_DRIVE_SPACE_H */
