/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's words to PID 1 (system/libs/launcher_start.h): "no monitor" and "a screen I cannot use"
 * as exit statuses of their own, and "my first frame reached the screen". No drawing.
 */
#ifndef ARIEL_LAUNCHER_ON_SCREEN_H
#define ARIEL_LAUNCHER_ON_SCREEN_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#include <xf86drmMode.h>

#include "../../system/libs/launcher_start.h"

/* After ariel_display_open() failed: is it because no monitor is connected? Only when the card has connectors and every one
 * says "disconnected". A card with no connector, a connector that cannot be read or does not know, and a connected monitor
 * with no mode or no CRTC are failures of the system: false. The state is the one ariel_display_open()'s own probe left
 * (drmModeGetConnectorCurrent does not probe again). */
static inline bool on_screen_no_monitor(int fd)
{
	drmModeRes *res = drmModeGetResources(fd);
	bool none = res && res->count_connectors > 0;
	for (int i = 0; none && i < res->count_connectors; i++) {
		drmModeConnector *c = drmModeGetConnectorCurrent(fd, res->connectors[i]);
		none = c && c->connection == DRM_MODE_DISCONNECTED;
		drmModeFreeConnector(c);
	}
	drmModeFreeResources(res);
	return none;
}

/* The covers are made before the screen is known. made: their side; needed: the side the screen's grid takes (library.h
 * lib_geom_for). 0, or the exit status. */
static inline int on_screen_unusable(unsigned made, unsigned needed)
{
	return made == needed ? 0 : LAUNCHER_SCREEN_UNUSABLE;
}

/* Each turn of the loop: once `flips` (the flips delivered) is not 0, the file, whole under its name, once. *said: done, or
 * tried and not possible (no /run/ariel: not started by PID 1). */
static inline void on_screen_say(uint64_t flips, bool *said, const char *path)
{
	char tmp[128];
	if (*said || !flips)
		return;
	*said = true;
	snprintf(tmp, sizeof tmp, "%s.new", path);
	FILE *f = fopen(tmp, "w");
	if (!f)
		return;
	const bool ok = fprintf(f, "%d\n", (int)getpid()) > 0;
	if (fclose(f) || !ok || rename(tmp, path))
		unlink(tmp);
}

#endif
