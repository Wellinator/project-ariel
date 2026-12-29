/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > Storage > Installation Location (sdk/CONTRACT-package-installer.md section 4): where packages are installed, as
 * the struct pkg_place that pkg_queue.h takes. The state only: no drawing. Header-only, CPU only; shell/pkg_place_test.
 *
 *   choices   in Storage's order: Console storage, the internal SSD when it is mounted, each USB drive by its slot. A live disk's ARIEL-GAMES
 *             is one of these drives, always the last slot (usr/lib/arielos/usb-mount): pkg_loc_view.games. NTFS is left out, and so is a
 *             drive whose first sector could not be read, which could not be remembered
 *   can       no for a drive that usb-write would refuse: marked as not closed (its header, "the drive is not marked dirty"), or a read-only
 *             device; and for the SSD once ext1-write left its BLOCKED file. ext1-write's other refusals are known only when it is asked
 *   setting   "install-location" beside the HUD's files, one line: "location console", "location ext1", "location exfat 1A2B3C4D",
 *             "location fat 1A2B3C4D". A USB drive is its volume: the file system and its serial, the UUID blkid shows. Console storage and
 *             the SSD are their places: whichever disk is in the console. No file, or one that is not one of these lines, whole, is the default.
 *             One that cannot be read chooses nothing: what it says is not known, so `now` is `missing`, PKG_LOC_UNREAD, until one is chosen
 *   writing   pkg_loc_set writes it on the menu's thread, two fsyncs on the system's own disk, as the HUD's settings are: a drive is not waited for
 *   default   ARIEL-GAMES on a live disk that has it, else Console storage. The init's step 2 (usr/lib/arielos/bringup) writes the system
 *             disk's name to /run/ariel/system-disk; ARIEL-GAMES is a partition of that disk in the last slot. An installed system has none
 *             there. Nor has a live disk that is too small or older than that layout: its titles are in /user/app, so Console storage
 *   absent    the setting stays, `now` is `missing` and nothing takes its place. The same volume in any slot is found again. A drive that
 *             stops answering is `not-answering`; so is `missing` while a drive that was never read does not answer, as it may be the one
 *   twins     two drives with one serial (a disk copied block by block) cannot be told apart by the setting. The one chosen since the start
 *             stays the location while it is mounted. One only found (after a start, or plugged in again) is it while it is alone: once two
 *             were seen, none is: `missing`, until one is chosen again.
 *             A FAT volume with no serial (0) is the location only until it is unmounted
 *   reading   one job (slow_io.h) a second, as drive_space.h: the room, the mount's identity (pkg_place.id) and, once for each mount, the
 *             device's first sector: a hard disk can sleep. Once more when a mount that was read-write is read-only again: usb-write is over,
 *             and may have left the drive marked. Not while it is read-write: the mark is then the write's own. A drive can be replaced with
 *             no change in mountinfo's id and device: the identity tells, and all that is kept of a drive was read with the one identity.
 *             `known` is false until each storage there was read or stopped answering: `missing` is not to be shown then
 *   the SSD   ext1-write takes it off and puts it back, at its begin and at its end. While the launcher keeps off it (ssd_guard.h) or its
 *             ariel_copy goes (pkg_loc.run), it is as it was
 *   next jobs a job of the queue has its own copy of the place: a change is for those asked for after it
 */
#ifndef ARIEL_LAUNCHER_PKG_PLACE_H
#define ARIEL_LAUNCHER_PKG_PLACE_H

#include <linux/fs.h>
#include <sys/ioctl.h>
#include "drive_space.h"
#include "pkg_queue.h"
#include "place.h"
#include "report_run.h"

#define PKG_LOC_FILE  "install-location"
#define PKG_LOC_MAX   (SLOW_N + 1)
#define PKG_LOC_GAMES 7                 /* usb-mount: "The system disk's ARIEL-GAMES always at /mnt/usb7" */
#define PKG_LOC_GONE  "The drive for installations"    /* its name while it is not there: its number may be another's now */
#define PKG_LOC_UNREAD "The chosen location"    /* the setting could not be read: it may be any of them */

/* the tests' controls (pkg_loc.ctl), each a rule left out; 0 in the launcher */
enum {
	PKG_LCTL_NTFS = 1u << 0,        /* NTFS offered */
	PKG_LCTL_SLOT = 1u << 1,        /* the drive in the slot of the one chosen taken for it */
	PKG_LCTL_CUT = 1u << 2,         /* a line that is not whole taken */
	PKG_LCTL_TORN = 1u << 3,        /* the file written in its place */
	PKG_LCTL_LIVE = 1u << 4,        /* the default is Console storage on a live disk too */
	PKG_LCTL_GAMES = 1u << 5,       /* any drive in the last slot is ARIEL-GAMES */
	PKG_LCTL_ELSE = 1u << 6,        /* the default in the place of a drive that is not there */
	PKG_LCTL_SILENT = 1u << 7,      /* a drive that does not answer shown as one that does */
	PKG_LCTL_TWIN = 1u << 8,        /* the first of two with one serial taken */
	PKG_LCTL_LATE = 1u << 9,        /* what was read of a mount used for the next one there */
	PKG_LCTL_LOCKED = 1u << 10,     /* can: always yes */
	PKG_LCTL_KNOWN = 1u << 11,      /* `known` before all was read */
	PKG_LCTL_ID = 1u << 12,         /* pkg_place.id left out */
	PKG_LCTL_CLOSED = 1u << 13,     /* the SSD gone while a delete works on it */
	PKG_LCTL_UNSAVED = 1u << 14,    /* one that could not be written said to be set */
	PKG_LCTL_FAT32 = 1u << 15,      /* a FAT32's serial looked for where FAT16 has it */
	PKG_LCTL_SWAP = 1u << 16,       /* the first sector kept when the mount's identity is another */
	PKG_LCTL_MIDDLE = 1u << 17,     /* the identity not looked at again after the reads */
	PKG_LCTL_DEVICE = 1u << 18,     /* the device not compared with the mount's */
	PKG_LCTL_AWAKE = 1u << 19,      /* a drive that cannot be written read every second */
	PKG_LCTL_ONCE = 1u << 20,       /* not read again after a write */
	PKG_LCTL_OWN = 1u << 21,        /* read while it is written: the write's own mark taken */
	PKG_LCTL_FOUND = 1u << 22,      /* one only found stays when its twin comes */
	PKG_LCTL_ERROR = 1u << 23,      /* the default when the setting cannot be read */
	PKG_LCTL_RUN = 1u << 24,        /* the SSD gone while ariel_copy mounts it anew */
	PKG_LCTL_EMPTY = 1u << 25,      /* the folder under it, read meanwhile, taken for it */
	PKG_LCTL_BEGAN = 1u << 26,      /* the mark of a write that began as the drive was read kept */
};

enum pkg_loc_kind { PKG_LOC_DEFAULT, PKG_LOC_CONSOLE, PKG_LOC_SSD, PKG_LOC_EXFAT, PKG_LOC_FAT, PKG_LOC_NOT_READ };
struct pkg_loc_want { enum pkg_loc_kind kind; uint32_t serial; };       /* serial: a USB drive's */

struct pkg_loc_view {
	bool known;
	unsigned n;
	struct pkg_place choice[PKG_LOC_MAX];
	int at, games;                  /* the location's and ARIEL-GAMES' number in choice; -1: not there */
	struct pkg_place now;           /* the location, for pkg_queue_add */
	bool unread;                    /* the setting is there and could not be read: no place is chosen, and no drive is missing */
};
struct pkg_loc_of {                     /* a storage as it was read */
	unsigned gen;                   /* its mount (slow_store.gen) */
	bool read, sector;              /* its room and identity; its first sector too */
	bool locked;                    /* it cannot be written */
	bool rw;                        /* a drive: it was mounted read-write */
	uint32_t serial;
	uint64_t id;
	unsigned long long free;
	char fs[8];                     /* Console storage's */
};
struct pkg_loc_job {
	struct slow_job j;
	unsigned mask, ctl;
	struct pkg_loc_of s[PKG_LOC_MAX];       /* [SLOW_N]: Console storage */
	char dev[SLOW_N][SLOW_DEV];
};
struct pkg_loc {
	struct slow_task task;
	char dir[PATH_MAX];             /* the settings' folder */
	char disk[64];                  /* the system disk ("sda"; "": not told) */
	struct pkg_loc_of s[PKG_LOC_MAX];
	uint64_t when;                  /* the last job's start */
	struct pkg_loc_want want;       /* the setting */
	uint64_t held;                  /* the mount that is the volume wanted (0: none yet), */
	int slot;                       /* and where it was (the control's) */
	bool chosen;                    /* it is the one pkg_loc_set was given; false: only found by its serial */
	bool twins;                     /* two volumes with its serial were seen */
	const struct copy_run *run;     /* the launcher's ariel_copy */
	bool ssd;                       /* the SSD was mounted when the launcher's own work there began */
	struct pkg_loc_view view;
	const struct wgpf_io *write;    /* a test's calls (NULL) */
	unsigned ctl;
};

/* ---- the setting's file ---- */

static inline int pkg_loc_line(const struct pkg_loc_want *w, char *out, size_t n)
{
	if (w->kind == PKG_LOC_CONSOLE || w->kind == PKG_LOC_SSD)
		return snprintf(out, n, "location %s\n", w->kind == PKG_LOC_SSD ? "ext1" : "console");
	return snprintf(out, n, "location %s %08X\n", w->kind == PKG_LOC_FAT ? "fat" : "exfat", (unsigned)w->serial);
}
static inline struct pkg_loc_want pkg_loc_load(const char *dir, unsigned ctl)
{
	struct pkg_loc_want w = { PKG_LOC_DEFAULT, 0 };
	char path[PATH_MAX], b[64], line[64], word[8] = "";
	unsigned serial = 0;
	wgpf_path(path, sizeof path, dir, PKG_LOC_FILE);
	const ssize_t n = wgpf_read_file(path, b, sizeof b - 1);
	if (n < 0) {
		if (errno != ENOENT && !(ctl & PKG_LCTL_ERROR)) {
			printf("[location] %s: %s: no location until one is chosen\n", path, strerror(errno));
			w.kind = PKG_LOC_NOT_READ;
		}
		return w;
	}
	b[n] = 0;
	const int got = sscanf(b, "location %7s %8x", word, &serial);
	const enum pkg_loc_kind k = !strcmp(word, "console") ? PKG_LOC_CONSOLE : !strcmp(word, "ext1") ? PKG_LOC_SSD : got != 2 ? PKG_LOC_DEFAULT :
	                            !strcmp(word, "exfat") ? PKG_LOC_EXFAT : !strcmp(word, "fat") ? PKG_LOC_FAT : PKG_LOC_DEFAULT;
	if (k != PKG_LOC_DEFAULT) {
		w = (struct pkg_loc_want){ k, k >= PKG_LOC_EXFAT ? serial : 0 };
		/* what this program would have written, to the byte */
		if ((pkg_loc_line(&w, line, sizeof line) == (int)n && !memcmp(line, b, (size_t)n)) || ctl & PKG_LCTL_CUT)
			return w;
	}
	printf("[location] %s is not a location: the default\n", path);
	return (struct pkg_loc_want){ PKG_LOC_DEFAULT, 0 };
}
static inline int pkg_loc_save(const struct pkg_loc *l, const struct pkg_loc_want *w)
{
	char b[64], part[PATH_MAX], why[PATH_MAX + 96];
	const int n = pkg_loc_line(w, b, sizeof b);
	snprintf(part, sizeof part, "%s", l->dir);
	for (char *p = part + 1; *p; p++)
		if (*p == '/') {
			*p = 0;
			mkdir(part, 0755);
			*p = '/';
		}
	mkdir(part, 0755);
	if (l->ctl & PKG_LCTL_TORN) {
		wgpf_path(part, sizeof part, l->dir, PKG_LOC_FILE);
		const int fd = open(part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
		const bool ok = write(fd, b, (size_t)n / 2) > 0 && !l->write->fsync_fn(fd) && write(fd, b + n / 2, (size_t)(n - n / 2)) > 0;
		return close(fd) || !ok ? -1 : 0;
	}
	const int rc = wgpf_write_durable(l->dir, PKG_LOC_FILE, (const wgpv_u8 *)b, (size_t)n, l->write, why, sizeof why);
	printf("[location] %.*s: %s%s\n", n - 1, b, rc ? "NOT saved: " : "saved", rc ? why : "");
	return rc;
}

/* ---- the job ---- */

/* The first sector of a USB drive's device, past the cache as usb-write reads it. exFAT: vol_serial at byte 100 and vol_flags at 106, VOLUME_DIRTY 2
 * (fs/exfat/exfat_raw.h, struct boot_sector). FAT: fat_length at 22, 0 for FAT32; from byte 64 there, else 36: state at 1, FAT_STATE_DIRTY
 * 1, signature at 2, vol_id at 3 (include/uapi/linux/msdos_fs.h, struct fat_boot_sector). FAT12 and 16 have a vol_id only with signature 0x28 or 0x29
 * (util-linux 2.40.4 libblkid/src/superblocks/vfat.c:340). All of Linux 6.18.62, little endian.
 * true: marked as being written, or not closed by what wrote it last. s->locked is the device's own read-only flag alone.
 * on: the device the mount is of (stat's st_dev); dev, a name of a moment ago, can be another's by now: then nothing is taken, s->id is 0 */
static inline bool pkg_loc_sector(struct pkg_loc_of *s, const char *dev, dev_t on, bool fat, unsigned ctl)
{
	struct stat st;
	_Alignas(4096) unsigned char b[4096];
	int ro = 0;
	const int fd = open(dev, O_RDONLY | O_DIRECT | O_NONBLOCK | O_CLOEXEC);
	const ssize_t n = fd < 0 ? -1 : pread(fd, b, sizeof b, 0);
	if (n < 512) {
		slow_failed(n < 0 ? errno : EIO);
		if (fd >= 0)
			close(fd);
		return false;
	}
	const bool other = !fstat(fd, &st) && S_ISBLK(st.st_mode) && st.st_rdev != on && !(ctl & PKG_LCTL_DEVICE);
	if (ioctl(fd, BLKROGET, &ro))           /* not a device (a test's file) */
		ro = 0;
	close(fd);
	if (other) {
		s->id = 0;
		return false;
	}
	const unsigned at = !fat ? 100 : b[22] | b[23] || ctl & PKG_LCTL_FAT32 ? 36 + 3 : 64 + 3;
	const bool none = at == 36 + 3 && b[at - 1] != 0x28 && b[at - 1] != 0x29;
	s->serial = none ? 0 : b[at] | (uint32_t)b[at + 1] << 8 | (uint32_t)b[at + 2] << 16 | (uint32_t)b[at + 3] << 24;
	s->locked = ro;
	s->sector = true;
	return fat ? b[at - 2] & 1 : b[106] & 2;
}
/* The drive at p, whose mount was id before v was asked: its first sector when it is to be read. false: another one came meanwhile */
static inline bool pkg_loc_usb(struct pkg_loc_of *s, const char *p, const char *dev, uint64_t id, struct statfs *v, unsigned ctl)
{
	struct stat st;
	bool rw = !(v->f_flags & ST_RDONLY), marked = false;
	if (id != s->id && !(ctl & PKG_LCTL_SWAP))
		s->sector = s->locked = s->rw = false;
	s->id = id;
	if (!s->sector || (s->rw && !rw && !(ctl & PKG_LCTL_ONCE)) || (s->locked && ctl & PKG_LCTL_AWAKE) || (rw && ctl & PKG_LCTL_OWN)) {
		s->sector = false;
		if (stat(p, &st))
			slow_failed(errno);
		else
			marked = pkg_loc_sector(s, dev, st.st_dev, !strcmp(s->fs, "FAT"), ctl);
		/* while it is written the mark is that write's own, one that began since v included: it says nothing, and is read again after it */
		if (marked && !rw && !(ctl & PKG_LCTL_BEGAN) && !statfs(p, v))
			rw = !(v->f_flags & ST_RDONLY);
		s->locked |= marked && (!rw || ctl & PKG_LCTL_OWN);
	}
	s->rw = rw;
	return s->id && (copy_mount_of(p) == s->id || ctl & PKG_LCTL_MIDDLE);
}
static inline void pkg_loc_console(struct pkg_loc_of *s, const char *root)
{
	char app[sizeof((struct slow_set *)0)->root + 16], real[PATH_MAX], text[16384], type[16];
	struct statvfs v;
	snprintf(app, sizeof app, "%s/user/app", root);
	if (slow_at(app) && !statvfs(app, &v))
		s->free = (unsigned long long)v.f_bavail * v.f_frsize;
	FILE *const f = fopen("/proc/mounts", "re");
	const size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
	if (f)
		fclose(f);
	text[n] = 0;
	if (realpath(app, real)) {
		set_mount_type(text, real, type, sizeof type);
		snprintf(s->fs, sizeof s->fs, "%.7s", type);
	}
	s->read = true;
}
static inline void pkg_loc_run(struct slow_job *j)
{
	struct pkg_loc_job *const o = (struct pkg_loc_job *)j;
	const char *const root = j->set->root;
	char p[sizeof j->set->root + 40];
	pkg_loc_console(&o->s[SLOW_N], root);
	slow_off();
	for (int k = 0; k < SLOW_N && !slow_over(); k++) {
		struct pkg_loc_of *const s = &o->s[k];
		struct statfs v;
		if (!(o->mask >> k & 1u))
			continue;
		if (k == SLOW_SSD)
			snprintf(p, sizeof p, "%s/mnt/ext1", root);
		else
			snprintf(p, sizeof p, "%s/mnt/usb%d", root, k);
		errno = 0;
		const uint64_t id = k == SLOW_SSD ? 0 : copy_mount_of(p);
		if (slow_at(p) && !statfs(p, &v)) {
			s->free = (unsigned long long)v.f_bavail * (unsigned long long)v.f_frsize;
			if (k == SLOW_SSD)
				s->read = (s->id = copy_fs_id(&v)) != 0;
			else
				s->read = pkg_loc_usb(s, p, o->dev[k], id, &v, o->ctl);
		} else
			slow_failed(errno);
		slow_off();
	}
	snprintf(p, sizeof p, "%s/run/ariel/ext1-write.blocked", root);       /* not on the SSD: looked at while it is worked on too */
	o->s[SLOW_SSD].locked = !access(p, F_OK);
}
static inline void pkg_loc_drop(struct slow_job *j) { free(j); }

/* ---- the choices and the location ---- */

#define PKG_LOC_NOWHERE (-2)            /* no storage: SLOW_NONE is Console storage, as pkg_target_key has it */

/* storage k is one where packages may go, by its mount's type */
static inline bool pkg_loc_takes(const struct pkg_loc *l, const struct slow_io *io, int k)
{
	const char *const fs = set_fs_name(io->s[k].type);
	return io->s[k].mounted && (k == SLOW_SSD || (fs && (strcmp(fs, "NTFS") || l->ctl & PKG_LCTL_NTFS)));
}
/* the launcher's own work may take the SSD off and put it back now: a delete there, or any run of ariel_copy (a move's source and what a sweep
 * finds may be there too, and it says so only once it goes) */
static inline bool pkg_loc_works(const struct pkg_loc *l, const struct slow_io *io)
{
	return (atomic_load(&io->set.closed) >> SLOW_SSD & 1u && !(l->ctl & PKG_LCTL_CLOSED)) ||
	       (l->run && l->run->at == COPY_RUNNING && !(l->ctl & PKG_LCTL_RUN));
}
/* what is known of storage k is of the mount there now; of the SSD while the launcher works there, as it was */
static inline bool pkg_loc_read(const struct pkg_loc *l, const struct slow_io *io, int k)
{
	if (k == SLOW_SSD && l->s[k].read && l->ssd && pkg_loc_works(l, io))
		return true;
	return l->s[k].read && pkg_loc_takes(l, io, k) && (l->s[k].gen == io->s[k].gen || l->ctl & PKG_LCTL_LATE);
}
static inline bool pkg_loc_silent(const struct pkg_loc *l, const struct slow_io *io, int k)
{
	return slow_silent(io, k) && !(l->ctl & PKG_LCTL_SILENT);
}
/* ARIEL-GAMES of the disk the system runs from is mounted */
static inline bool pkg_loc_live(const struct pkg_loc *l, const struct slow_io *io)
{
	const struct slow_store *const s = &io->s[PKG_LOC_GAMES];
	return s->mounted && (report_part_of(s->dev, l->disk) || l->ctl & PKG_LCTL_GAMES);
}
static inline void pkg_loc_place(const struct pkg_loc *l, const struct slow_io *io, int k, struct pkg_place *p)
{
	const struct pkg_loc_of *const s = &l->s[k == SLOW_NONE ? SLOW_N : k];
	const char *const fs = k == SLOW_NONE ? s->fs : k == SLOW_SSD ? io->s[k].type : set_fs_name(io->s[k].type);
	if (k == SLOW_NONE)
		snprintf(p->name, sizeof p->name, "Console storage"), snprintf(p->target, sizeof p->target, "console");
	else if (k == SLOW_SSD)
		snprintf(p->name, sizeof p->name, SET_SSD_NAME), snprintf(p->target, sizeof p->target, "ext1");
	else
		slow_name(k, p->name, sizeof p->name), snprintf(p->target, sizeof p->target, "usb%d", k);
	snprintf(p->fs, sizeof p->fs, "%.7s", fs ? fs : "");
	p->free = s->free;
	p->id = l->ctl & PKG_LCTL_ID ? 0 : s->id;
	p->can = pkg_loc_silent(l, io, k) ? PKG_PLACE_NOT_ANSWERING : s->locked && !(l->ctl & PKG_LCTL_LOCKED) ? PKG_PLACE_READ_ONLY : PKG_PLACE_YES;
}
static inline void pkg_loc_add(struct pkg_loc *l, const struct slow_io *io, int k)
{
	pkg_loc_place(l, io, k, &l->view.choice[l->view.n++]);
}
static inline struct pkg_loc_want pkg_loc_want_of(const struct pkg_loc *l, const struct slow_io *io, int k)
{
	if (k == SLOW_NONE || k == SLOW_SSD)
		return (struct pkg_loc_want){ k == SLOW_SSD ? PKG_LOC_SSD : PKG_LOC_CONSOLE, 0 };
	return (struct pkg_loc_want){ strcmp(io->s[k].type, "vfat") ? PKG_LOC_EXFAT : PKG_LOC_FAT, l->s[k].serial };
}
/* the slot of the volume wanted. all: every drive there was read */
static inline int pkg_loc_find(struct pkg_loc *l, const struct slow_io *io, bool all)
{
	int held = PKG_LOC_NOWHERE, one = PKG_LOC_NOWHERE;
	unsigned n = 0;
	if (l->ctl & PKG_LCTL_SLOT && l->held)
		return l->slot;
	for (int k = 0; k < SLOW_SSD; k++) {
		if (!pkg_loc_read(l, io, k) || !l->s[k].sector)
			continue;
		const struct pkg_loc_want w = pkg_loc_want_of(l, io, k);
		if (w.kind != l->want.kind || w.serial != l->want.serial)
			continue;
		if (!n++)
			one = k;
		if (l->s[k].id == l->held)
			held = k;
	}
	if (l->ctl & PKG_LCTL_TWIN)
		return one;
	l->twins |= n > 1;
	if (n > 1 && !l->chosen && !(l->ctl & PKG_LCTL_FOUND))
		held = PKG_LOC_NOWHERE, l->held = 0;
	if (held >= 0 || l->twins || !l->want.serial || !all || !n)
		return held;
	l->held = l->s[one].id;
	l->slot = one;
	l->chosen = false;
	return one;
}

/* the view from what is known now; true: it changed */
static inline bool pkg_loc_make(struct pkg_loc *l, const struct slow_io *io)
{
	const struct pkg_loc_view was = l->view;
	struct pkg_loc_view *const v = &l->view;
	unsigned hung = 0;                      /* not answering, and never read since they were mounted */
	int k = SLOW_NONE;
	const bool works = pkg_loc_works(l, io);
	l->ssd = io->s[SLOW_SSD].mounted || (works && l->ssd);
	memset(v, 0, sizeof *v);
	v->known = l->s[SLOW_N].read;
	v->unread = l->want.kind == PKG_LOC_NOT_READ;
	v->at = v->games = -1;
	pkg_loc_add(l, io, SLOW_NONE);
	if (pkg_loc_read(l, io, SLOW_SSD))
		pkg_loc_add(l, io, SLOW_SSD);
	for (int i = 0; i < SLOW_N; i++)
		if (!pkg_loc_read(l, io, i)) {
			const bool silent = slow_silent(io, i);
			hung |= pkg_loc_takes(l, io, i) && silent ? 1u << i : 0;
			v->known &= !(pkg_loc_takes(l, io, i) || (i == SLOW_SSD && works && l->ssd)) || silent;
		} else if (i != SLOW_SSD && l->s[i].sector) {
			if (i == PKG_LOC_GAMES && pkg_loc_live(l, io))
				v->games = (int)v->n;
			pkg_loc_add(l, io, i);
		}
	if (l->want.kind == PKG_LOC_SSD)
		k = SLOW_SSD;
	else if (l->want.kind == PKG_LOC_DEFAULT)
		k = pkg_loc_live(l, io) && !(l->ctl & PKG_LCTL_LIVE) ? PKG_LOC_GAMES : SLOW_NONE;
	else if (l->want.kind == PKG_LOC_NOT_READ)
		k = PKG_LOC_NOWHERE;
	else if (l->want.kind != PKG_LOC_CONSOLE)
		k = pkg_loc_find(l, io, v->known);
	v->known |= (l->ctl & PKG_LCTL_KNOWN) != 0;
	for (unsigned i = 0; i < v->n; i++)
		if (pkg_target_key(v->choice[i].target) == k)
			v->at = (int)i;
	if (v->at < 0 && l->ctl & PKG_LCTL_ELSE)
		v->at = 0;
	if (v->at >= 0)
		v->now = v->choice[v->at];
	else {
		if (k == PKG_LOC_NOWHERE)
			snprintf(v->now.name, sizeof v->now.name, "%s", l->want.kind == PKG_LOC_NOT_READ ? PKG_LOC_UNREAD : PKG_LOC_GONE);
		else
			pkg_loc_place(l, io, k, &v->now);
		v->now.free = v->now.id = 0;
		v->now.can = l->want.kind != PKG_LOC_NOT_READ && hung & (k == PKG_LOC_NOWHERE ? (1u << SLOW_SSD) - 1 : 1u << k) ? PKG_PLACE_NOT_ANSWERING : PKG_PLACE_MISSING;
	}
	return memcmp(&was, v, sizeof was) != 0;
}

/* ---- what the launcher calls ---- */

/* Once, after slow_open. root: the system root, as slow_open's; dir: the folder of the user's settings (the HUD's); run: the launcher's
 * ariel_copy, the one the queue shares, looked at from then on */
static inline void pkg_loc_open(struct pkg_loc *l, const struct slow_io *io, const char *root, const char *dir, const struct copy_run *run, unsigned ctl)
{
	char p[PATH_MAX];
	memset(l, 0, sizeof *l);
	l->ctl = ctl;
	l->run = run;
	snprintf(l->dir, sizeof l->dir, "%s", dir);
	report_under(root, "/run/ariel/system-disk", p, sizeof p);
	wgpf_read_line(p, l->disk, sizeof l->disk);
	l->want = pkg_loc_load(dir, ctl);
	pkg_loc_make(l, io);
}

/* Once a turn, after slow_turn. true: the view changed */
static inline bool pkg_loc_turn(struct pkg_loc *l, struct slow_io *io, uint64_t now)
{
	struct pkg_loc_job *o = (struct pkg_loc_job *)slow_take(&l->task);
	if (slow_lost(&l->task))
		l->when = 0;
	const bool works = l->ssd && l->s[SLOW_SSD].read && pkg_loc_works(l, io) && !(l->ctl & PKG_LCTL_EMPTY);
	for (int k = 0; o && k <= SLOW_N; k++)
		/* the SSD off, its folder is the system's: only what is put back is it */
		if (o->s[k].read && (k != SLOW_SSD || !works || o->s[k].id == l->s[k].id))
			l->s[k] = o->s[k];      /* of another mount by now: pkg_loc_read */
	if (o) {
		l->s[SLOW_SSD].locked = o->s[SLOW_SSD].locked;
		slow_ask_all(io, o->j.failed);
		pkg_loc_drop(&o->j);
	}
	const bool changed = pkg_loc_make(l, io);
	const unsigned shut = atomic_load(&io->set.silent) | atomic_load(&io->set.closed);
	unsigned mask = 0;
	bool first = false;
	for (int k = 0; k < SLOW_N; k++)
		/* the SSD the launcher works on: once for each time it is mounted, a call there could keep it from being taken off */
		if (pkg_loc_takes(l, io, k) && !(shut >> k & 1u) && (k != SLOW_SSD || !works || l->s[k].gen != io->s[k].gen)) {
			mask |= 1u << k;
			first |= !pkg_loc_read(l, io, k);
		}
	if (l->task.j || (l->when && now - l->when < (first ? SPACE_EVERY_NS / 50 : SPACE_EVERY_NS)) || !(o = calloc(1, sizeof *o)))
		return changed;
	l->when = now;
	o->j.run = pkg_loc_run;
	o->j.drop = pkg_loc_drop;
	o->mask = mask, o->ctl = l->ctl;
	for (int k = 0; k < SLOW_N; k++) {
		if (pkg_loc_read(l, io, k))
			o->s[k] = l->s[k];
		o->s[k].read = false;
		o->s[k].gen = io->s[k].gen;
		snprintf(o->s[k].fs, sizeof o->s[k].fs, "%s", !strcmp(io->s[k].type, "vfat") ? "FAT" : "");
		snprintf(o->dev[k], sizeof o->dev[k], "%s", io->s[k].dev);
	}
	slow_start(io, &l->task, &o->j);
	return changed;
}

/* The person's choice, one of view.choice as it was drawn. PKG_R_NONE: it is the location, for the next jobs, and written. Else nothing changed:
 * PKG_R_LOCATION it is gone or does not answer, PKG_R_READ_ONLY, PKG_R_IO not written: the location is what the file says now, and none when it
 * cannot be read either */
static inline enum pkg_reason pkg_loc_set(struct pkg_loc *l, const struct slow_io *io, struct pkg_place p)
{
	const int k = pkg_target_key(p.target);
	pkg_loc_make(l, io);
	for (unsigned i = 0; i < l->view.n; i++) {
		const struct pkg_place *const c = &l->view.choice[i];
		if (strcmp(c->target, p.target) || c->id != p.id)
			continue;
		if (c->can != PKG_PLACE_YES)
			return c->can == PKG_PLACE_READ_ONLY ? PKG_R_READ_ONLY : PKG_R_LOCATION;
		const struct pkg_loc_want w = pkg_loc_want_of(l, io, k);
		if (pkg_loc_save(l, &w) && !(l->ctl & PKG_LCTL_UNSAVED)) {
			l->want = pkg_loc_load(l->dir, l->ctl);         /* what the next start will read */
			pkg_loc_make(l, io);
			return PKG_R_IO;
		}
		l->want = w;
		l->held = l->view.choice[i].id;
		l->slot = k;
		l->chosen = true;
		l->twins = false;
		pkg_loc_make(l, io);
		return PKG_R_NONE;
	}
	return PKG_R_LOCATION;
}

#endif /* ARIEL_LAUNCHER_PKG_PLACE_H */
