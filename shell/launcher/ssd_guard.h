/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher keeps off the internal SSD while a delete, or a package's install (pkg_wire.h), works there. Header-only, CPU only; used by
 * launcher.c and shell/copy_run_test (both define _GNU_SOURCE).
 *
 * ext1-write takes /mnt/ext1 off at its begin and again at its end, puts it back read only, and any file or folder open
 * there makes the unmount fail (EBUSY). At the begin the delete is only refused; at the end it leaves its BLOCKED file, and
 * no write reaches the SSD until a restart (os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/ext1-write).
 *
 * So before such a run (ssd_clear) every reader is told to stop, and the run starts on the first turn that none is left,
 * never waiting for one: the sizes' walk (dirsize.h), the damaged titles' (damaged.h), the question's list
 * (copy_nested.h) and the pictures behind the titles (backdrop.h). From then to the run's end (ssd_busy) none starts, the
 * library and the folders games are registered from are not read, nor are Storage's facts, the error report of a title
 * that ran from the SSD is not saved, and a title there does not start (ssd_play_refused). The start's sweep of an
 * interrupted run opens the SSD too when something was left there: with an SSD mounted it is treated as a delete there.
 *
 * The controls: COPY_WCTL_SSD_* (launcher/copy_run.h).
 */
#ifndef ARIEL_LAUNCHER_SSD_GUARD_H
#define ARIEL_LAUNCHER_SSD_GUARD_H

#include "backdrop.h"
#include "copy_nested.h"
#include "damaged.h"
#include "dirsize.h"

struct ssd_win {
	bool on;                        /* the run, or the answer that waits, writes on the internal SSD */
	bool clearing;                  /* the readers are told to stop, the run not started yet */
	bool sweep;                     /* it is the start's sweep */
	bool install;                   /* it is a package's install */
};
struct ssd_readers {
	struct dirsize *sizes;
	struct dmg_scan *damaged;
	struct copy_nest *nested;
	struct backdrop_worker *pictures;       /* NULL: not started */
	struct slow_io *io;             /* every job of the launcher (slow_io.h; NULL: a test's, none) */
};

/* Nothing may look at the SSD now. */
static inline bool ssd_busy(const struct ssd_win *w, const struct copy_run *r, unsigned wctl)
{
	return w->on && (w->clearing || r->at == COPY_RUNNING) && !(wctl & COPY_WCTL_SSD_OPEN);
}

/* A run on the SSD is due: the readers told to stop. true: none is left, it may start (the caller ends the clearing). */
static inline bool ssd_clear(struct ssd_win *w, const struct ssd_readers *r, const char *mp, unsigned wctl)
{
	w->clearing = true;
	if (r->io)
		slow_shut(r->io, SLOW_SSD, true);
	dirsize_stop(r->sizes, 0);
	dmg_stop(r->damaged, 0);
	/* the jobs that are on the SSD; one that waits for a drive that does not answer holds nothing up here */
	bool clear = !r->io || !slow_any_on(r->io, SLOW_SSD);
	if (!(wctl & COPY_WCTL_SSD_READERS))
		clear &= copy_nest_gone(r->nested) && !copy_nest_left_on(r->nested, SLOW_SSD);
	if (r->pictures)
		clear &= !backdrop_hold(r->pictures, mp);
	return clear;
}

/* Play of a title in folder dir, refused while the SSD is busy when it is there, with the toast's text. name: the title
 * being deleted or installed; paused: ariel_copy is stopped by a title kept open. */
static inline bool ssd_play_refused(const struct ssd_win *w, const struct copy_run *r, bool paused, const char *mp,
                                    const char *name, const char *dir, char *out, size_t n, unsigned wctl)
{
	out[0] = 0;
	if (!ssd_busy(w, r, wctl) || !back_on_mount(mp, dir))
		return false;
	if (w->sweep)
		snprintf(out, n, COPY_SWEEP_TOAST);
	else if (w->install)
		snprintf(out, n, "%.90s is installing on the internal SSD: %s", name, paused ? "close the open title first" : "try again when it ends");
	else
		snprintf(out, n, "%.90s is being deleted from the internal SSD: %s", name, paused ? "close the open title first"
		                                                                                   : "try again in a moment");
	return true;
}

#endif /* ARIEL_LAUNCHER_SSD_GUARD_H */
