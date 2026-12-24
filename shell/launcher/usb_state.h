/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the USB drives' reading state, for the launcher's USB sign and its result toasts (launcher/usb_sign.h;
 * sdk/PROPOSAL-usb-state.md, approved 2026-12-19: 1A, 2A, 3A). Header-only, main's; it replaces the UI track's stand-in
 * (launcher/usb_state_standin.h) with the same names: USB_SLOTS, enum usb_phase, struct usb_drive, struct usb_state,
 * usb_state_read().
 *
 * Where each phase comes from:
 *   SEEN, MOUNTING, FAILED  usr/lib/arielos/usb-mount's slot files (1A): <root>/run/ariel/usb/slot<N>, four lines (the
 *                           phase SEEN | MOUNTING | MOUNTED | FAILED, the name, the reason, the arrival's token), each
 *                           written whole (a new file renamed over the old one); no file is NONE. Read again only when
 *                           the folder changes (inotify on the folder, or on its parent while it does not exist yet);
 *                           with no watch at all, read every turn. A token other than the one last seen is another
 *                           drive (swapped into the slot between two reads, e.g. while a title is in front and the
 *                           launcher's loop does not run): the slot starts anew, a MOUNTED one fresh and SCANNING with
 *                           its own count, and its phase gets a new change_ns even when it is the same phase.
 *   SCANNING, DONE          the launcher's (2A): a slot whose file says MOUNTED is SCANNING until every root under its
 *                           /mnt/usb<N> (the roots the launcher names with usb_track_root) was scanned after the mount
 *                           was seen (usb_track_root_done, usb_track_full_done), and then until the launcher reports the
 *                           library's titles per drive (usb_track_counted: the Storage page's count by the drive's
 *                           st_dev, launcher.c storage_refresh); then DONE with that count. Not the scans' newly
 *                           registered count: a drive plugged in again says its titles, not "No titles" (2B, the
 *                           control USB_STATE_CTL_REGISTERED).
 *   the immediate scan      a slot newly MOUNTED since the last read is returned once by usb_track_take_fresh (3A): the
 *                           launcher scans its roots at once (register.h reg_sched_change, immediate = true) instead of
 *                           after stability_wait_seconds (the control USB_STATE_CTL_WAIT keeps the wait, 3B). The
 *                           folders inside still go through register.h's stability check.
 *   change_ns               the caller's clock (CLOCK_MONOTONIC ns, ariel_now_ns) at the read that first showed the
 *                           phase: the script needs no clock.
 *
 * The launcher's order (step 2 wires it): usb_track_open and usb_track_root for each root, then a first
 * usb_state_read before its start's full scan, usb_track_full_done after it and usb_track_counted after its first
 * Storage count, so a drive mounted before the launcher (the system disk's ARIEL-GAMES at every boot) is DONE at the
 * first turn the sign sees (no toast: usb_sign.h). A slot already MOUNTED at the first read is not "fresh" (the
 * start's full scan covers it). Then each turn: usb_state_read (before the scheduler's step, so a scan reported after
 * it began after the read), usb_track_take_fresh, the scan's end reported, the count reported after the library is
 * read again.
 *
 * Controls (shell/usb_state_test), struct usb_track ctl: USB_STATE_CTL_REGISTERED (DONE's titles = the scans' newly
 * registered count, 2B), USB_STATE_CTL_WAIT (no immediate scan: the 10 s wait kept, 3B), USB_STATE_CTL_EARLY_COUNT (a
 * count reported before the drive's scans ended taken: the library of before the mount), USB_STATE_CTL_NO_REREAD (the
 * folder's changes ignored after the first read), USB_STATE_CTL_NO_TOKEN (the arrival's token ignored).
 */
#ifndef ARIEL_LAUNCHER_USB_STATE_H
#define ARIEL_LAUNCHER_USB_STATE_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <unistd.h>

#define USB_SLOTS       8               /* /mnt/usb0..7 (usr/lib/arielos/usb-mount) */
#define USB_NAME_MAX    64
#define USB_REASON_MAX  64
#define USB_PATH        512
#define USB_LINE        512             /* a slot file's line: an NTFS label is up to 128 UTF-16 units */
#define USB_TOKEN_MAX   64              /* the arrival's token: a UUID, 36 characters */

enum usb_phase { USB_PHASE_NONE, USB_PHASE_SEEN, USB_PHASE_MOUNTING, USB_PHASE_SCANNING, USB_PHASE_DONE,
	         USB_PHASE_FAILED };

struct usb_drive {
	enum usb_phase phase;
	char name[USB_NAME_MAX];        /* the volume label, else "USB drive <N+1>" (usb-mount) */
	unsigned titles;                /* DONE: the library's titles on the drive */
	char reason[USB_REASON_MAX];    /* FAILED: usb-mount's reason */
	uint64_t change_ns;             /* when the phase was first seen (the caller's clock) */
};

struct usb_state {
	struct usb_drive drive[USB_SLOTS];
};

/* the slot file's first line */
enum usb_file { USB_FILE_NONE, USB_FILE_SEEN, USB_FILE_MOUNTING, USB_FILE_MOUNTED, USB_FILE_FAILED };

#define USB_STATE_CTL_REGISTERED  1u    /* control 2B: DONE's titles = the scans' newly registered count */
#define USB_STATE_CTL_WAIT        2u    /* control 3B: a fresh mount never asks for an immediate scan */
#define USB_STATE_CTL_EARLY_COUNT 4u    /* control: a count reported before the drive's scans ended taken */
#define USB_STATE_CTL_NO_REREAD   8u    /* control: the folder's changes ignored after the first read */
#define USB_STATE_CTL_NO_TOKEN    16u   /* control: the arrival's token ignored (a swap between two reads unseen) */

#define USB_IN_DIR    (IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_DELETE_SELF | \
                       IN_MOVE_SELF | IN_ONLYDIR)
#define USB_IN_PARENT (IN_CREATE | IN_MOVED_TO | IN_ONLYDIR)

struct usb_slot {
	enum usb_file file;             /* the file at the last read */
	char name[USB_NAME_MAX];
	char reason[USB_REASON_MAX];
	enum usb_phase phase;           /* what is shown */
	uint64_t change_ns;
	uint64_t pending;               /* MOUNTED: its roots (bits) not yet scanned since the mount was seen */
	bool counted;                   /* the count taken after its scans: DONE */
	bool fresh;                     /* newly MOUNTED: its immediate scan not yet asked for (3A) */
	unsigned titles;
	unsigned registered;            /* the scans' newly registered count since the mount (a log's, and 2B's) */
	char token[USB_TOKEN_MAX];      /* the arrival's token last seen ("" with no file) */
	bool renew;                     /* another arrival: change_ns taken anew at the next read even if the phase is
	                                 * the same (a FAILED drive replaced by another FAILED one has its own result) */
};

struct usb_track {
	unsigned ctl;                   /* the USB_STATE_CTL_* controls; 0 normally */
	char dir[USB_PATH];             /* <root>/run/ariel/usb */
	int fd;                         /* inotify; -1: no watch, the files read every turn */
	int wd;                         /* the folder's watch, or its parent's (on_parent); -1 none */
	bool on_parent;
	bool dirty;                     /* the files to read again */
	bool started;                   /* the first read done */
	unsigned skip;                  /* bit k: a scan's end says nothing of slot k (launcher/usb_reg.h usb_reg_ended) */
	uint64_t roots[USB_SLOTS];      /* each slot's roots: bit r for the launcher's root index r (< 64) */
	struct usb_slot s[USB_SLOTS];
};

/* The slot of a console path under /mnt/usb<N> (the path itself or below it), -1 for any other. */
static inline int usb_root_slot(const char *p)
{
	if (strncmp(p, "/mnt/usb", 8) || p[8] < '0' || p[8] >= '0' + USB_SLOTS || (p[9] && p[9] != '/'))
		return -1;
	return p[8] - '0';
}

/* the folder's watch, else its parent's (the folder made later), else none */
static inline void usb_watch_set(struct usb_track *t)
{
	if (t->fd < 0)
		return;
	for (int pass = 0; pass < 2; pass++) {
		const int wd = inotify_add_watch(t->fd, t->dir, USB_IN_DIR);
		if (wd >= 0) {
			if (t->wd >= 0 && t->wd != wd && t->on_parent)
				inotify_rm_watch(t->fd, t->wd);
			t->wd = wd;
			t->on_parent = false;
			return;
		}
		if (pass)
			break;
		char parent[USB_PATH];
		snprintf(parent, sizeof parent, "%s", t->dir);
		char *slash = strrchr(parent, '/');
		if (!slash || slash == parent)
			break;
		*slash = 0;
		const int pw = inotify_add_watch(t->fd, parent, USB_IN_PARENT);
		if (pw < 0)
			break;
		t->wd = pw;
		t->on_parent = true;
		/* and the folder once more: made between the two calls, no event would tell */
	}
	if (!t->on_parent)
		t->wd = -1;
}

/* root: the system root on the host ("" or "/" for "/"; a test's folder); ctl 0 or the controls. */
static inline void usb_track_open(struct usb_track *t, const char *root, unsigned ctl)
{
	memset(t, 0, sizeof *t);
	t->ctl = ctl;
	snprintf(t->dir, sizeof t->dir, "%s/run/ariel/usb", strcmp(root, "/") ? root : "");
	t->wd = -1;
	t->dirty = true;
	t->fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (t->fd < 0)
		printf("[usb] no folder watch (inotify: %s): the drives' state read every turn\n", strerror(errno));
	usb_watch_set(t);
}

static inline void usb_track_close(struct usb_track *t)
{
	if (t->fd >= 0)
		close(t->fd);
	t->fd = -1;
}

/* The launcher's root r (its configuration's index, < 64) at console path p: a root under /mnt/usb<N> is one of that
 * drive's, to be scanned before it is DONE. The slot, or -1 (not a drive's). */
static inline int usb_track_root(struct usb_track *t, unsigned r, const char *p)
{
	const int k = usb_root_slot(p);
	if (k < 0 || r >= 64)
		return -1;
	t->roots[k] |= 1ull << r;
	return k;
}

/* the changes since the last turn: t->dirty when the files are to be read again */
static inline void usb_watch_drain(struct usb_track *t)
{
	if (t->fd < 0 || t->wd < 0) {
		t->dirty = true;                /* no watch: every turn */
		return;
	}
	char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
	bool reset = false;
	for (;;) {
		const ssize_t len = read(t->fd, buf, sizeof buf);
		if (len <= 0)
			break;
		for (const char *p = buf; p < buf + len;) {
			const struct inotify_event *e = (const void *)p;
			p += sizeof *e + e->len;
			t->dirty = true;
			if (t->on_parent || (e->mask & (IN_IGNORED | IN_DELETE_SELF | IN_MOVE_SELF | IN_Q_OVERFLOW)))
				reset = true;
		}
	}
	if (reset)
		usb_watch_set(t);
}

/* s copied to out (n bytes with its end), cut at a UTF-8 character's start, never inside one */
static inline void usb_copy_utf8(char *out, size_t n, const char *s)
{
	size_t l = strlen(s);
	if (l >= n) {
		l = n - 1;
		while (l > 0 && ((unsigned char)s[l] & 0xC0) == 0x80)
			l--;
	}
	memcpy(out, s, l);
	out[l] = 0;
}

/* One slot file: its phase (NONE: no file, or a first line that is no phase), its name, reason and token ("" for NONE). */
static inline enum usb_file usb_file_read(const char *path, char *name, size_t nn, char *reason, size_t rn,
                                          char *token, size_t tn)
{
	name[0] = reason[0] = token[0] = 0;
	FILE *f = fopen(path, "r");
	if (!f)
		return USB_FILE_NONE;
	char line[4][USB_LINE] = { { 0 } };
	for (unsigned i = 0; i < 4 && fgets(line[i], sizeof line[i], f); i++)
		line[i][strcspn(line[i], "\n")] = 0;
	fclose(f);
	static const char *const word[] = { "", "SEEN", "MOUNTING", "MOUNTED", "FAILED" };
	enum usb_file ph = USB_FILE_NONE;
	for (unsigned i = USB_FILE_SEEN; i <= USB_FILE_FAILED; i++)
		if (!strcmp(line[0], word[i]))
			ph = (enum usb_file)i;
	if (ph != USB_FILE_NONE) {
		usb_copy_utf8(name, nn, line[1]);
		usb_copy_utf8(reason, rn, line[2]);
		usb_copy_utf8(token, tn, line[3]);
	}
	return ph;
}

/* the files read again: a slot newly MOUNTED is armed (its roots pending, fresh after the first read) */
static inline void usb_track_reread(struct usb_track *t)
{
	for (unsigned k = 0; k < USB_SLOTS; k++) {
		struct usb_slot *s = &t->s[k];
		char path[USB_PATH + 16];
		snprintf(path, sizeof path, "%s/slot%u", t->dir, k);
		const enum usb_file was = s->file;
		char token[USB_TOKEN_MAX];
		s->file = usb_file_read(path, s->name, sizeof s->name, s->reason, sizeof s->reason, token, sizeof token);
		/* another arrival (a drive swapped into the slot between two reads, a title in front): all anew */
		const bool other = strcmp(token, s->token) && !(t->ctl & USB_STATE_CTL_NO_TOKEN);
		if (other) {
			memcpy(s->token, token, sizeof s->token);
			s->renew = true;
		}
		if (s->file == USB_FILE_MOUNTED && (was != USB_FILE_MOUNTED || !t->started || other)) {
			s->pending = t->roots[k];
			s->counted = false;
			s->registered = 0;
			s->titles = 0;
			s->fresh = t->started && !(t->ctl & USB_STATE_CTL_WAIT);
		} else if (s->file != USB_FILE_MOUNTED) {
			s->pending = 0;
			s->counted = false;
			s->fresh = false;
		}
	}
}

/* One turn at now (ns): the folder's changes, the files read again when they changed, *out the state. */
static inline void usb_state_read(struct usb_track *t, uint64_t now, struct usb_state *out)
{
	usb_watch_drain(t);
	if (t->dirty && (!t->started || !(t->ctl & USB_STATE_CTL_NO_REREAD)))
		usb_track_reread(t);
	t->dirty = false;
	t->started = true;
	memset(out, 0, sizeof *out);
	for (unsigned k = 0; k < USB_SLOTS; k++) {
		struct usb_slot *s = &t->s[k];
		static const enum usb_phase shown[] = { USB_PHASE_NONE, USB_PHASE_SEEN, USB_PHASE_MOUNTING,
		                                        USB_PHASE_SCANNING, USB_PHASE_FAILED };
		enum usb_phase p = shown[s->file];
		if (p == USB_PHASE_SCANNING && s->counted)
			p = USB_PHASE_DONE;
		if (p != s->phase || s->renew) {
			s->phase = p;
			s->change_ns = now;
			s->renew = false;
		}
		struct usb_drive *d = &out->drive[k];
		d->phase = p;
		d->change_ns = s->change_ns;
		if (p != USB_PHASE_NONE) {
			snprintf(d->name, sizeof d->name, "%s", s->name);
			if (p == USB_PHASE_FAILED)
				snprintf(d->reason, sizeof d->reason, "%s", s->reason);
			if (p == USB_PHASE_DONE)
				d->titles = s->titles;
		}
	}
}

/* 3A: the slots newly mounted since the last call (bit k for /mnt/usb<k>), each returned once; the launcher scans
 * their roots (t->roots[k]) at once. */
static inline unsigned usb_track_take_fresh(struct usb_track *t)
{
	unsigned m = 0;
	for (unsigned k = 0; k < USB_SLOTS; k++)
		if (t->s[k].fresh) {
			t->s[k].fresh = false;
			m |= 1u << k;
		}
	return m;
}

/* The scan of the launcher's root r ended (register.h reg_scan_root), nreg titles newly registered by it. */
static inline void usb_track_root_done(struct usb_track *t, unsigned r, int nreg)
{
	if (r >= 64)
		return;
	for (unsigned k = 0; k < USB_SLOTS; k++)
		if (t->s[k].file == USB_FILE_MOUNTED && (t->roots[k] & (1ull << r)) && !(t->skip >> k & 1u)) {
			t->s[k].pending &= ~(1ull << r);
			t->s[k].registered += nreg > 0 ? (unsigned)nreg : 0;
		}
}

/* A full resync ended (register.h reg_scan: every root), nreg titles newly registered by it. */
static inline void usb_track_full_done(struct usb_track *t, int nreg)
{
	for (unsigned k = 0; k < USB_SLOTS; k++)
		if (t->s[k].file == USB_FILE_MOUNTED && !(t->skip >> k & 1u)) {
			if (t->s[k].pending)
				t->s[k].registered += nreg > 0 ? (unsigned)nreg : 0;
			t->s[k].pending = 0;
		}
}

/* A mounted slot whose scans all ended waits for the library's count (the launcher counts its storage now rather than
 * at its once-a-second refresh). */
static inline bool usb_track_awaits_count(const struct usb_track *t)
{
	for (unsigned k = 0; k < USB_SLOTS; k++)
		if (t->s[k].file == USB_FILE_MOUNTED && !t->s[k].counted && !t->s[k].pending)
			return true;
	return false;
}

/* The library's titles on each drive now (titles[k] for /mnt/usb<k>: launcher.c storage_refresh's count by st_dev),
 * reported after the library is read again: a mounted slot whose scans all ended takes it and is DONE at the next
 * read. */
static inline void usb_track_counted(struct usb_track *t, const unsigned titles[USB_SLOTS])
{
	for (unsigned k = 0; k < USB_SLOTS; k++) {
		struct usb_slot *s = &t->s[k];
		if (s->file != USB_FILE_MOUNTED || s->counted || (s->pending && !(t->ctl & USB_STATE_CTL_EARLY_COUNT)))
			continue;
		s->titles = (t->ctl & USB_STATE_CTL_REGISTERED) ? s->registered : titles[k];
		s->counted = true;
	}
}

#endif /* ARIEL_LAUNCHER_USB_STATE_H */
