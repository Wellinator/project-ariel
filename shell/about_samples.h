/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the About page's samples for the UI's CPU tests (shell/about_test, shell/ui_layout_test): the
 * values of the UI track's stand-in (launcher/about_standin.h, deleted 2026-12-20) filled into main's struct
 * (launcher/about.h), sample true. The tests check the drawing against these values; the image's data is read by
 * about.h's about_data_read and checked by shell/about_data_test. The paths are relative to the repository root
 * (the tests run there): LICENSE (MIT) and shell/font/OFL.txt, long and short texts for the reader, NOT the listed
 * projects' licences.
 */
#ifndef ARIEL_SHELL_ABOUT_SAMPLES_H
#define ARIEL_SHELL_ABOUT_SAMPLES_H

#include <stdio.h>
#include <string.h>

#include "launcher/about.h"

static inline void about_data_samples(struct about_data *d)
{
	static const struct { const char *name, *licence, *path; } sample[] = {
		{ "Linux kernel", "GPL-2.0", "shell/font/OFL.txt" },
		{ "BusyBox", "GPL-2.0", "shell/font/OFL.txt" },
		{ "Mesa", "MIT", "LICENSE" },
		{ "Noto Sans", "Apache-2.0", "shell/font/OFL.txt" },
		{ "stb_truetype", "MIT / Public domain", "LICENSE" },
	};
	memset(d, 0, sizeof *d);
	d->sample = true;
	snprintf(d->version, sizeof d->version, "0.4 (3a4b5c6d)");
	snprintf(d->contrib[0].name, sizeof d->contrib[0].name, "Wellinator");    /* main's list (about.h) today */
	snprintf(d->contrib[0].role, sizeof d->contrib[0].role, "Creator");
	d->ncontrib = 1;
	snprintf(d->repo, sizeof d->repo, "github.com/Wellinator/project-ariel");
	for (unsigned k = 0; k < sizeof sample / sizeof sample[0] && k < ABOUT_PROJECTS_MAX; k++) {
		struct about_project *p = &d->proj[d->nproj++];
		snprintf(p->name, sizeof p->name, "%s", sample[k].name);
		snprintf(p->licence, sizeof p->licence, "%s", sample[k].licence);
		snprintf(p->path, sizeof p->path, "%s", sample[k].path);
	}
}

#endif /* ARIEL_SHELL_ABOUT_SAMPLES_H */
