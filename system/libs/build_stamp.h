/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - which commit the board runs (the board only moves forward, docs/DECISIONS.md
 * 2026-12-17, step A), header-only so ariel-run's log (loader/ariel_run.c, its first line) and the
 * stop dump's stop.txt (agc_dump.c, its second line) say it by one rule:
 *
 *   image <c>, ariel-run <r>
 *
 * <c>: /etc/arielos-commit, the image's `git describe --always --dirty` (written by the build,
 * os/br2-external/board/arielos/commit-stamp.sh); without the file "unknown (no
 * /etc/arielos-commit)" (an image built before the stamp, the dev container), a file that is not
 * one describe name "unknown (<path>: not a commit name)". Never a value of our own.
 * <r>, the commit of this program:
 *   - the image's ariel-run (ARIEL_STAMP_SYSRUN): "<h> (hot swap, /tmp/ariel-hot-commit)" when
 *     `ariel hot` swapped it (tools/ariel.py writes that stamp with the swap and removes it with
 *     --restore), else "the image's";
 *   - another one (`ariel test`'s ~/ariel-lab/src/system/ariel-run, a host build): the first word of
 *     the tree's .ariel-commit beside its system/ folder (tools/ariel.py deploy_stamp: "<commit> @
 *     <time> from <PC>"), "<d> (<path>)"; without it "unknown (<the program's path>)".
 * A describe name: 1 to 64 of [0-9A-Za-z._-] (tools/ariel.py's and os/build.sh's rule), the first
 * whole first line (the first word of .ariel-commit's). Each file is read once per call (at most
 * ARIEL_STAMP_READ bytes).
 *
 *   ariel_stamp_name(path, word, name)    0 and the name (word: the first word, else the whole first
 *                                         line), else ENOENT, EINVAL (not a name) or errno
 *   ariel_stamp_line(out, n, image, hot, sysrun, exe)   the line, no newline; exe NULL: /proc/self/exe
 *   ariel_stamp_line_now(out, n)          the line from the paths below
 * Its tests: system/test_build_stamp.c (each case and its control).
 */
#ifndef ARIEL_BUILD_STAMP_H
#define ARIEL_BUILD_STAMP_H

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define ARIEL_STAMP_IMAGE  "/etc/arielos-commit"
#define ARIEL_STAMP_HOT    "/tmp/ariel-hot-commit"
#define ARIEL_STAMP_SYSRUN "/system/ariel/system/ariel-run"   /* ariel-run.mk ARIEL_RUN_DEST */
#define ARIEL_STAMP_MAX    64
#define ARIEL_STAMP_READ   256
#define ARIEL_STAMP_LINE   1088   /* "image " and ", ariel-run " around two parts of at most 511 */

static inline int ariel_stamp_char(char c)
{
	return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '.' || c == '_' ||
	       c == '-';
}

static inline int ariel_stamp_name(const char *path, int word, char name[ARIEL_STAMP_MAX + 1])
{
	char buf[ARIEL_STAMP_READ];
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return errno;
	ssize_t r = read(fd, buf, sizeof buf - 1);
	int e = errno;
	close(fd);
	if (r < 0)
		return e;
	buf[r] = 0;
	size_t k = 0;
	while (k < (size_t)r && ariel_stamp_char(buf[k]))
		k++;
	if (k == 0 || k > ARIEL_STAMP_MAX || (buf[k] && buf[k] != '\n' && !(word && buf[k] == ' ')))
		return EINVAL;
	memcpy(name, buf, k);
	name[k] = 0;
	return 0;
}

static inline void ariel_stamp_why(char *out, size_t n, const char *path, int rc)
{
	if (rc == ENOENT)
		snprintf(out, n, "unknown (no %.400s)", path);
	else if (rc == EINVAL)
		snprintf(out, n, "unknown (%.400s: not a commit name)", path);
	else
		snprintf(out, n, "unknown (%.400s: %.60s)", path, strerror(rc));
}

static inline void ariel_stamp_line(char *out, size_t n, const char *image, const char *hot, const char *sysrun,
				    const char *exe)
{
	char name[ARIEL_STAMP_MAX + 1], img[512], run[512], self[512];
	int rc = ariel_stamp_name(image, 0, name);
	if (rc)
		ariel_stamp_why(img, sizeof img, image, rc);
	else
		snprintf(img, sizeof img, "%s", name);
	if (!exe) {
		ssize_t k = readlink("/proc/self/exe", self, sizeof self - 1);
		self[k > 0 ? k : 0] = 0;
		exe = self;
	}
	if (!strcmp(exe, sysrun)) {
		rc = ariel_stamp_name(hot, 0, name);
		if (!rc)
			snprintf(run, sizeof run, "%s (hot swap, %.400s)", name, hot);
		else if (rc == ENOENT)
			snprintf(run, sizeof run, "the image's");
		else
			ariel_stamp_why(run, sizeof run, hot, rc);
	} else {
		/* <tree>/system/ariel-run: <tree>/.ariel-commit */
		char tree[600];
		snprintf(tree, sizeof tree, "%s", exe);
		char *s = strrchr(tree, '/');
		if (s)
			*s = 0;
		s = strrchr(tree, '/');
		rc = ENOENT;
		if (s && *exe) {
			snprintf(s, sizeof tree - (size_t)(s - tree), "/.ariel-commit");
			rc = ariel_stamp_name(tree, 1, name);
		}
		if (!rc)
			snprintf(run, sizeof run, "%s (%.400s)", name, tree);
		else
			snprintf(run, sizeof run, "unknown (%.400s)", *exe ? exe : "the program's path not read");
	}
	snprintf(out, n, "image %s, ariel-run %s", img, run);
}

static inline void ariel_stamp_line_now(char *out, size_t n)
{
	ariel_stamp_line(out, n, ARIEL_STAMP_IMAGE, ARIEL_STAMP_HOT, ARIEL_STAMP_SYSRUN, NULL);
}

#endif
