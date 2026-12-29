/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - what a title's folder starts from: its eboot.bin, or, for a title installed as a disk image
 * (sdk/PROPOSAL-pkg-install.md 2C, step P4a-3), the image kept whole, app.exfat, with the image's sce_sys files beside it
 * for the library. The PS5 keeps an installed title the same way: /user/app/<title id>/app.pkg, its metadata apart
 * (research/storage-layout-spec.md section 2). ariel_copy's "install" makes such a folder; launcher/title_image.h mounts
 * the image when the title starts. Header-only: every reader of a title's folder takes the name from here.
 */
#ifndef ARIEL_LAUNCHER_TITLE_EXE_H
#define ARIEL_LAUNCHER_TITLE_EXE_H

#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <sys/stat.h>
#include "slow_at.h"

#define TITLE_EXE   "eboot.bin"
#define TITLE_IMAGE "app.exfat"

/* The name to look for in folder: TITLE_IMAGE only when it is there and an eboot.bin is known not to be. A storage that
 * fails gives TITLE_EXE, so the caller's own look at it meets the same failure. */
static inline const char *title_exe_name(const char *folder)
{
	char p[PATH_MAX + 16];
	struct stat st;
	snprintf(p, sizeof p, "%.*s/" TITLE_EXE, PATH_MAX, folder);
	if (!slow_at(p) || !lstat(p, &st) || errno != ENOENT)
		return TITLE_EXE;
	snprintf(p, sizeof p, "%.*s/" TITLE_IMAGE, PATH_MAX, folder);
	return slow_at(p) && !stat(p, &st) && S_ISREG(st.st_mode) ? TITLE_IMAGE : TITLE_EXE;
}

#endif /* ARIEL_LAUNCHER_TITLE_EXE_H */
