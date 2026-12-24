/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the USB drives' reading state (launcher/usb_state.h) fed by the homebrew roots' scans
 * (launcher/register.h): the launcher's wiring, sdk/PROPOSAL-usb-state.md step 2. Header-only, main's; used by
 * launcher.c and shell/usb_reg_test (which drives these same calls on a temporary root).
 *
 * The order (usb_state.h's header):
 *   usb_reg_open     at the start, before the start's full scan: the tracker opened on the system root, each root
 *                    under /mnt/usb<N> named, a first read (a drive mounted before the launcher is armed, not fresh)
 *   usb_reg_full     after a full scan the launcher runs itself (reg_scan: the start's, a copy's reload), its count
 *   usb_reg_read     each turn on the system screens, before the scheduler's step: the state for the sign, and the
 *                    roots of a drive newly mounted made due now (3A: reg_sched_change immediate; register.h's
 *                    stability check of each folder still holds)
 *   usb_reg_step     the scheduler's step (register.h reg_live_step), the scan it ran told (its root, or the full
 *                    resync) with the count it registered; also while a title is in front (reg_title_turn), where
 *                    no read runs: a scan of a drive not yet read counts for nothing, and the first read back on the
 *                    system screens sees the drive fresh
 *   usb_reg_counted  the library's titles per drive (launcher.c storage_refresh's st_dev count), after the library
 *                    is read again; usb_track_awaits_count tells the launcher to count now
 *
 * Controls (shell/usb_reg_test), struct usb_reg ctl: USB_REG_CTL_NO_FRESH (3A not wired: the fresh drive's roots
 * left to the scheduler's wait and the full resync), USB_REG_CTL_NO_ROOT_DONE (a root scan's end not told: only the
 * full resync ends a drive's SCANNING).
 */
#ifndef ARIEL_LAUNCHER_USB_REG_H
#define ARIEL_LAUNCHER_USB_REG_H

#include "register.h"
#include "usb_state.h"

#define USB_REG_CTL_NO_FRESH     1u
#define USB_REG_CTL_NO_ROOT_DONE 2u

struct usb_reg {
	struct usb_track t;
	bool on;                        /* the default library with its scheduler: the state followed */
	unsigned ctl;                   /* the USB_REG_CTL_* controls; 0 normally */
};

/* root: the system root on the host (register.h's reg_cfg root, "/" on the board); track_ctl: usb_state.h's controls */
static inline void usb_reg_open(struct usb_reg *u, const struct reg_cfg *c, const char *root, uint64_t now, unsigned ctl,
                                unsigned track_ctl)
{
	usb_track_open(&u->t, root, track_ctl);
	u->on = true;
	u->ctl = ctl;
	for (unsigned r = 0; r < c->nroots; r++)
		usb_track_root(&u->t, r, c->roots[r]);
	struct usb_state s;
	usb_state_read(&u->t, now, &s);
}

static inline void usb_reg_close(struct usb_reg *u)
{
	if (u->on)
		usb_track_close(&u->t);
	u->on = false;
}

static inline void usb_reg_full(struct usb_reg *u, int n)
{
	if (u->on)
		usb_track_full_done(&u->t, n);
}

/* l: the scheduler (NULL: none, no scan to make due) */
static inline void usb_reg_read(struct usb_reg *u, struct reg_live *l, uint64_t now, struct usb_state *s)
{
	if (!u->on) {
		memset(s, 0, sizeof *s);
		return;
	}
	usb_state_read(&u->t, now, s);
	unsigned fresh = usb_track_take_fresh(&u->t);
	if (!l || (u->ctl & USB_REG_CTL_NO_FRESH))
		fresh = 0;
	for (unsigned k = 0; k < USB_SLOTS; k++)
		for (unsigned r = 0; (fresh >> k & 1u) && r < l->c->nroots && r < 64; r++)
			if (u->t.roots[k] >> r & 1u)
				reg_sched_change(&l->s, l->c, r, now, true);
}

static inline enum reg_due usb_reg_step(struct usb_reg *u, struct reg_live *l, uint64_t now, bool title_active,
                                        bool verbose, struct reg_res *res)
{
	const enum reg_due d = reg_live_step(l, now, title_active, verbose, res);
	if (!u->on)
		return d;
	if (d == REG_DUE_FULL)
		usb_track_full_done(&u->t, res->n);
	else if (d == REG_DUE_ROOT && !(u->ctl & USB_REG_CTL_NO_ROOT_DONE))
		usb_track_root_done(&u->t, l->root, res->n);
	return d;
}

/* The scans run on a thread of their own (launcher/lib_look.h): the drives as one began (usb_reg_seen), and its end
 * (usb_reg_ended), told only of the drives that were there then, by their arrival's token, and that it could read
 * (not_read: the storages it could not, bit k for /mnt/usb<k>). The others stay SCANNING until a scan of theirs. */
struct usb_seen { bool on[USB_SLOTS]; char token[USB_SLOTS][USB_TOKEN_MAX]; };
static inline void usb_reg_seen(const struct usb_reg *u, struct usb_seen *s)
{
	memset(s, 0, sizeof *s);
	for (unsigned k = 0; u->on && k < USB_SLOTS; k++) {
		s->on[k] = u->t.s[k].file == USB_FILE_MOUNTED;
		memcpy(s->token[k], u->t.s[k].token, sizeof s->token[k]);
	}
}
static inline void usb_reg_ended(struct usb_reg *u, enum reg_due d, unsigned root, int n, const struct usb_seen *s,
                                 unsigned not_read)
{
	if (!u->on || d == REG_DUE_NONE)
		return;
	u->t.skip = 0;
	for (unsigned k = 0; k < USB_SLOTS; k++)
		if (!s->on[k] || strcmp(s->token[k], u->t.s[k].token) || (not_read >> k & 1u))
			u->t.skip |= 1u << k;
	if (d == REG_DUE_FULL)
		usb_track_full_done(&u->t, n);
	else if (!(u->ctl & USB_REG_CTL_NO_ROOT_DONE))
		usb_track_root_done(&u->t, root, n);
	u->t.skip = 0;
}

static inline void usb_reg_counted(struct usb_reg *u, const unsigned titles[USB_SLOTS])
{
	if (u->on)
		usb_track_counted(&u->t, titles);
}

static inline bool usb_reg_awaits_count(const struct usb_reg *u)
{
	return u->on && usb_track_awaits_count(&u->t);
}

#endif /* ARIEL_LAUNCHER_USB_REG_H */
