/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - what a title's folder starts from: its eboot.bin, or, for a title kept as one file and mounted while it runs
 * (sdk/PROPOSAL-pkg-install.md 2C), that file: a package, app.pkg (step P4c), or an exFAT disk image, app.exfat (P4a-3), with
 * the sce_sys files the library reads beside it. The PS5 keeps an installed title the same way: /user/app/<title id>/app.pkg,
 * its metadata apart (research/storage-layout-spec.md section 2). ariel_copy's "install" makes such a folder;
 * launcher/title_image.h mounts the file when the title starts. Header-only: every reader of a title's folder takes the name
 * from here.
 *
 * The first one there is the title: eboot.bin, app.pkg, app.exfat. ariel_copy never makes a folder with two of them.
 */
#ifndef ARIEL_LAUNCHER_TITLE_EXE_H
#define ARIEL_LAUNCHER_TITLE_EXE_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "slow_at.h"

#define TITLE_EXE      "eboot.bin"
#define TITLE_PACKAGE  "app.pkg"
#define TITLE_IMAGE    "app.exfat"
#define TITLE_PASSCODE "app.passcode"   /* beside a package that the community's own passcode does not open: 32 characters */

/* The name to look for in folder: TITLE_PACKAGE or TITLE_IMAGE only when it is there and what comes before it is known not
 * to be. A storage that fails gives TITLE_EXE, so the caller's own look at it meets the same failure. */
static inline const char *title_exe_name(const char *folder)
{
	static const char *const whole[] = { TITLE_PACKAGE, TITLE_IMAGE };
	char p[PATH_MAX + 16];
	struct stat st;
	snprintf(p, sizeof p, "%.*s/" TITLE_EXE, PATH_MAX, folder);
	if (!slow_at(p) || !lstat(p, &st) || errno != ENOENT)
		return TITLE_EXE;
	for (unsigned i = 0; i < 2; i++) {
		snprintf(p, sizeof p, "%.*s/%s", PATH_MAX, folder, whole[i]);
		if (!slow_at(p))
			return TITLE_EXE;
		if (!stat(p, &st)) {
			if (S_ISREG(st.st_mode))
				return whole[i];
		} else if (errno != ENOENT) {
			return TITLE_EXE;
		}
	}
	return TITLE_EXE;
}

/* The first four bytes of the title's one file, whichever of the two names it has: what it is follows from them, not from
 * its name, as image-mount decides. false: a plain folder, or a file that cannot be read. */
static inline bool title_magic(const char *folder, char b[4])
{
	char p[PATH_MAX + 16];
	const char *const file = title_exe_name(folder);
	if (!strcmp(file, TITLE_EXE))
		return false;
	snprintf(p, sizeof p, "%.*s/%s", PATH_MAX, folder, file);
	const int fd = open(p, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	const bool ok = fd >= 0 && read(fd, b, 4) == 4;
	if (fd >= 0)
		close(fd);
	return ok;
}

/* The title cannot run yet: it is a PS4 package ("\x7fCNT": research/pkg-install.md section 3). It is
 * installed and listed (sdk/PROPOSAL-pkg-install.md, "6. Updates, add-ons and PS4"). */
static inline bool title_is_ps4(const char *folder)
{
	char b[4];
	return title_magic(folder, b) && !memcmp(b, "\x7f" "CNT", 4);
}

/* what a notice calls that file: a package begins "\x7fCNT", "\x7fFIH" or "\x7fLIH"; one that cannot be read, by its name */
static inline const char *title_file_word(const char *folder)
{
	char b[4];
	return (title_magic(folder, b) ? b[0] == 0x7F : !strcmp(title_exe_name(folder), TITLE_PACKAGE)) ? "package" : "disk image";
}

#endif /* ARIEL_LAUNCHER_TITLE_EXE_H */
