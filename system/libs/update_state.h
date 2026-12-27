/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - "the previous system came back": what the boot left about it, its message, and the record that it was
 * told (sdk/PROPOSAL-system-update.md, points 3 and 4, step 5). No drawing. Used by the launcher
 * (shell/launcher/update_run.h); test: shell/update_run_test.
 *
 * /run/ariel/system-returned, written by usr/lib/arielos/system-boot at every start of the previous system, until another
 * update replaces the one that failed (os/README/boot-system.md, "A start on trial"):
 *     version=<its version, or unknown>
 *     system=<version>-<the first 12 digits of its SHA-256>
 *     why=launcher-ended | launcher-hung | no-start | unknown
 * A file with no system is not taken. A why that is missing or is another word is `unknown`.
 *
 * The user is told once per event, not at every start: the launcher keeps "returned <system> <why>" in
 * <data folder>/update-returned (<root>/system_data/priv/arielos, where the user's settings are), written as they are
 * (wgp_file.h). One line, no CRC: one that is missing or damaged only has the message told again. The same system
 * installed and failed again is a new event with the same words, so the record is removed when an update is installed from
 * the screen, and at a start with no system-returned (a new system on trial that reaches its launcher).
 * Written and removed on threads (update_run.h): each takes a number when it is asked for (ups_said_ask), and ups_said_do
 * lets one run at a time and leaves out one that is not the last asked for, so a late write cannot undo a removal.
 * Not told again: the same file put back with ariel-update over SSH which then never reaches its launcher.
 *
 * Controls (ctl; 0 in the launcher): UPS_CTL_ONE_TEXT (every why worded as launcher-ended), UPS_CTL_EVERY_START (the record
 * not looked at), UPS_CTL_ANY_SYSTEM (a record of another system taken as this one's), UPS_CTL_ANY_ORDER (an older
 * request done too).
 */
#ifndef ARIEL_UPDATE_STATE_H
#define ARIEL_UPDATE_STATE_H

#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "wgp_file.h"

#define UPS_RETURNED  "/run/ariel/system-returned"
#define UPS_SAID_NAME "update-returned"

enum { UPS_CTL_ONE_TEXT = 1u << 0, UPS_CTL_EVERY_START = 1u << 1, UPS_CTL_ANY_SYSTEM = 1u << 2, UPS_CTL_ANY_ORDER = 1u << 3 };

enum ups_why { UPS_WHY_UNKNOWN, UPS_WHY_ENDED, UPS_WHY_HUNG, UPS_WHY_NO_START, UPS_WHYS };
static const char *const ups_why_word[UPS_WHYS] = { "unknown", "launcher-ended", "launcher-hung", "no-start" };

struct ups_returned {
	bool there;
	char version[41];               /* system-slots ss_version: 40 at most; "unknown" when a file name did not say it */
	char system[54];                /* <version>-<12 digits> */
	enum ups_why why;
};

/* path's event into *e; there false: none */
static inline void ups_returned_read(const char *path, struct ups_returned *e)
{
	char b[512], v[64] = "", s[64] = "", w[32] = "";
	memset(e, 0, sizeof *e);
	const ssize_t n = wgpf_read_file(path, b, sizeof b - 1);
	b[n > 0 ? n : 0] = 0;
	for (char *l = b; l && *l;) {
		char *end = strchr(l, '\n');
		if (end)
			*end++ = 0;
		sscanf(l, "version=%63[0-9A-Za-z._-]", v);
		sscanf(l, "system=%63[0-9A-Za-z._-]", s);
		sscanf(l, "why=%31[a-z-]", w);
		l = end;
	}
	if (!s[0] || strlen(s) >= sizeof e->system)
		return;
	e->there = true;
	snprintf(e->system, sizeof e->system, "%.53s", s);
	snprintf(e->version, sizeof e->version, "%.40s", v[0] && strlen(v) < sizeof e->version ? v : "unknown");
	for (unsigned k = 0; k < UPS_WHYS; k++)
		if (!strcmp(w, ups_why_word[k]))
			e->why = (enum ups_why)k;
}

/* The message, for a user of a console: what happened, and that nothing of theirs was lost. */
static inline void ups_returned_text(const struct ups_returned *e, char *out, size_t n, unsigned ctl)
{
	static const char *const what[UPS_WHYS] = {
		[UPS_WHY_UNKNOWN]  = "did not work, and the reason is not known",
		[UPS_WHY_ENDED]    = "stopped working while it was starting",
		[UPS_WHY_HUNG]     = "started but did not respond",
		[UPS_WHY_NO_START] = "did not start",
	};
	const bool named = strcmp(e->version, "unknown") != 0;
	snprintf(out, n, "%s%s %s. The previous version is back. Your games and saves are still there.",
	         named ? "ArielOS " : "The new version of ArielOS", named ? e->version : "",
	         what[(ctl & UPS_CTL_ONE_TEXT) ? UPS_WHY_ENDED : e->why]);
}

static inline void ups_said_line(const struct ups_returned *e, char *out, size_t n)
{
	snprintf(out, n, "returned %s %s", e->system, ups_why_word[e->why]);
}

/* whether the event is there and was not told yet */
static inline bool ups_returned_due(const struct ups_returned *e, const char *data_dir, unsigned ctl)
{
	char path[PATH_MAX], had[128], want[128];
	if (!e->there)
		return false;
	if (ctl & UPS_CTL_EVERY_START)
		return true;
	wgpf_path(path, sizeof path, data_dir, UPS_SAID_NAME);
	wgpf_read_line(path, had, sizeof had);
	ups_said_line(e, want, sizeof want);
	return (ctl & UPS_CTL_ANY_SYSTEM) ? !had[0] : strcmp(had, want) != 0;
}

/* It was told. 0, or -1 with why: it is told again at the next start. It waits for the disk: not on the menu's thread. */
static inline int ups_said_save(const struct ups_returned *e, const char *data_dir, char *why, size_t wn)
{
	char line[WGPF_MAX_FILE], part[PATH_MAX + 2];
	ups_said_line(e, line, sizeof line - 1);
	strcat(line, "\n");
	snprintf(part, sizeof part, "%s/", data_dir);           /* the folder made if missing, as uset_save does */
	for (char *p = part + 1; *p; p++)
		if (*p == '/') {
			*p = 0;
			mkdir(part, 0755);
			*p = '/';
		}
	return wgpf_write_durable(data_dir, UPS_SAID_NAME, (const wgpv_u8 *)line, strlen(line), NULL, why, wn);
}

static inline void ups_said_forget(const char *data_dir)
{
	char path[PATH_MAX];
	wgpf_path(path, sizeof path, data_dir, UPS_SAID_NAME);
	unlink(path);
}

static pthread_mutex_t ups_said_mu = PTHREAD_MUTEX_INITIALIZER;
static atomic_uint ups_said_last;
static inline unsigned ups_said_ask(void) { return atomic_fetch_add(&ups_said_last, 1) + 1; }

/* Request `ask`: the record of e written, or removed when e is NULL. It waits for the disk. 0, also when left out; -1 as
 * ups_said_save. */
static inline int ups_said_do(unsigned ask, const struct ups_returned *e, const char *data_dir, char *why, size_t wn, unsigned ctl)
{
	int rc = 0;
	pthread_mutex_lock(&ups_said_mu);
	if (ask == atomic_load(&ups_said_last) || (ctl & UPS_CTL_ANY_ORDER)) {
		if (e)
			rc = ups_said_save(e, data_dir, why, wn);
		else
			ups_said_forget(data_dir);
	}
	pthread_mutex_unlock(&ups_said_mu);
	return rc;
}

#endif
