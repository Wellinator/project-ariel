// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the WGP map's file helpers, shared by its two writers so they cannot drift
 * apart (sdk/PROPOSAL-cu-map-boot.md, "Step 3 as built", point 1: "the durable write moves into it
 * and wgp-boot uses the same code, so there is one writer"):
 *  - wgp-boot (os/init/wgp_boot.h, before `modprobe amdgpu`): the tried mark, the counter, the
 *    demotion and the gates promote / clear-counter / end-oneshot;
 *  - the launcher's map library (system/libs/wgp_map.h): apply, restore factory, cancel, and the
 *    health record.
 * Header only, POSIX calls, no allocation. Host-tested through both callers' tests
 * (system/test_wgp_boot.c, system/test_wgp_map.c).
 *
 * What is here (moved unchanged from wgp_boot.h, amendment 1, points 2 and 6):
 *  - wgpf_read_file / wgpf_read_line: a file's bytes, a text file's first line;
 *  - wgpf_write_durable: a small file written so a power cut leaves either the old or the new
 *    bytes: <name>.tmp written, fsync'ed (checked), closed, renamed over <name>, the folder
 *    fsync'ed, the file read back and compared; any failure unlinks the temporary file;
 *  - wgpf_placeholder / wgpf_board_id: the board id, the CRC-32 (wgp_var.h's wgpv_crc32) of DMI
 *    product_uuid, else board_serial, a placeholder skipped, else eth0's MAC address.
 * The file names (wgp-map, wgp-health in the data folder; wgp-source in /run/ariel) are here too.
 *
 * Control hook: WGPF_MUTATION_PLACEHOLDER (set by wgp_boot.h for its control 4) takes an all-zero
 * or all-F id as the board's.
 */
#ifndef ARIEL_WGP_FILE_H
#define ARIEL_WGP_FILE_H

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "wgp_var.h"

/* Messages (a failure's why) are cut to their buffers on purpose; every path is a fixed folder plus
 * a short name, far below PATH_MAX. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-truncation"

#define WGPF_MAP_NAME "wgp-map"       /* in the data folder, /system_data/priv/arielos */
#define WGPF_HEALTH_NAME "wgp-health" /* in the data folder (wgp_map.h's record) */
#define WGPF_SOURCE_NAME "wgp-source" /* in /run/ariel, written by wgp-boot */
#define WGPF_MAX_FILE 128u            /* the largest record wgpf_write_durable takes */

/* The durable write's calls, replaced by the tests to make them fail. NULL: fsync, rename. */
struct wgpf_io {
	int (*fsync_fn)(int fd);
	int (*rename_fn)(const char *from, const char *to);
};

static inline void wgpf_path(char *out, size_t n, const char *dir, const char *name)
{
	snprintf(out, n, "%s/%s", dir, name);
}

/* Reads at most n bytes of a file; returns the count, or -1 (errno kept). */
static inline ssize_t wgpf_read_file(const char *path, void *buf, size_t n)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	size_t got = 0;

	if (fd < 0)
		return -1;
	while (got < n) {
		ssize_t r = read(fd, (char *)buf + got, n - got);

		if (r < 0 && errno == EINTR)
			continue;
		if (r < 0) {
			int e = errno;

			close(fd);
			errno = e;
			return -1;
		}
		if (r == 0)
			break;
		got += (size_t)r;
	}
	close(fd);
	return (ssize_t)got;
}

/* A text file's first line, trimmed of surrounding blanks; "" when absent. */
static inline void wgpf_read_line(const char *path, char *out, size_t n)
{
	ssize_t r = wgpf_read_file(path, out, n - 1);
	char *s, *e;

	if (r < 0)
		r = 0;
	out[r] = 0;
	e = strchr(out, '\n');
	if (e)
		*e = 0;
	for (s = out; *s && isspace((unsigned char)*s); s++)
		;
	memmove(out, s, strlen(s) + 1);
	for (e = out + strlen(out); e > out && isspace((unsigned char)e[-1]); e--)
		e[-1] = 0;
}

/*
 * n bytes (1..WGPF_MAX_FILE) to dir/name durably: name.tmp written, fsync'ed (checked), closed,
 * renamed over name, the folder fsync'ed, the file read back and compared. 0 ok; -1 any failure
 * (why says which), the temporary file unlinked (what the stick kept after a cut: board case
 * V3b). io may be NULL.
 */
static inline int wgpf_write_durable(const char *dir, const char *name, const wgpv_u8 *bytes,
				     size_t n, const struct wgpf_io *io, char *why, size_t wn)
{
	char path[PATH_MAX], tmp[PATH_MAX + 8];
	wgpv_u8 back[WGPF_MAX_FILE * 2];
	size_t off = 0;
	ssize_t r;
	int fd, dfd;

	if (n == 0 || n > WGPF_MAX_FILE) {
		snprintf(why, wn, "%s: %zu bytes, not 1..%u", name, n, WGPF_MAX_FILE);
		return -1;
	}
	wgpf_path(path, sizeof path, dir, name);
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
	if (fd < 0) {
		snprintf(why, wn, "open %s: %s", tmp, strerror(errno));
		return -1;
	}
	while (off < n) {
		ssize_t w = write(fd, bytes + off, n - off);

		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0) {
			snprintf(why, wn, "write %s: %s", tmp, w < 0 ? strerror(errno) : "short");
			goto fail_fd;
		}
		off += (size_t)w;
	}
	if ((io && io->fsync_fn ? io->fsync_fn(fd) : fsync(fd)) != 0) {
		snprintf(why, wn, "fsync %s: %s", tmp, strerror(errno));
		goto fail_fd;
	}
	if (close(fd) != 0) {
		snprintf(why, wn, "close %s: %s", tmp, strerror(errno));
		goto fail;
	}
	if ((io && io->rename_fn ? io->rename_fn(tmp, path) : rename(tmp, path)) != 0) {
		snprintf(why, wn, "rename %s: %s", tmp, strerror(errno));
		goto fail;
	}
	dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dfd < 0 || (io && io->fsync_fn ? io->fsync_fn(dfd) : fsync(dfd)) != 0) {
		snprintf(why, wn, "fsync %s: %s", dir, strerror(errno));
		if (dfd >= 0)
			close(dfd);
		goto fail;
	}
	close(dfd);
	r = wgpf_read_file(path, back, sizeof back);
	if (r != (ssize_t)n || memcmp(back, bytes, n) != 0) {
		snprintf(why, wn, "read-back of %s: %zd bytes, %s", path, r,
			 r == (ssize_t)n ? "not equal" : "wrong length");
		goto fail;
	}
	return 0;
fail_fd:
	close(fd);
fail:
	unlink(tmp);
	return -1;
}

/*
 * A DMI string that identifies no board: empty, all one character of 0 / F / blank / '-' (an
 * all-00h or all-FFh UUID: SMBIOS DSP0134, "System UUID", means not present / not set), or a text
 * firmware puts in unset fields. Which of these the BC-250 shows is the board's to tell (amendment
 * 1, board case V1); the list is the usual set of unset-field texts, matched without case.
 */
static inline int wgpf_placeholder(const char *s)
{
	static const char *const texts[] = {
		"default string", "to be filled by o.e.m.", "to be filled by oem", "not specified",
		"not applicable", "not available", "none", "n/a", "na", "unknown", "system serial number",
		"base board serial number", "serial number", "0123456789", "123456789", "1234567890",
		"default", "oem", "o.e.m.", "empty",
		/* Reported as a common AMI default product_uuid, not verified; excluded so DMI falls
		 * back to board_serial / the MAC (the review of 2026-12-14; board case V1 reads the
		 * BC-250's own values). */
		"03000200-0400-0500-0006-000700080009"
	};
	size_t i, n = strlen(s);
	int all = 1;

	if (n == 0)
		return 1;
#ifdef WGPF_MUTATION_PLACEHOLDER /* wgp_boot.h's control 4: an all-zero (or all-F) id taken */
	all = 0;
#else
	for (i = 0; i < n; i++) {
		char c = (char)toupper((unsigned char)s[i]);

		if (c != '0' && c != '-' && c != ' ' && c != ':')
			all = 0;
	}
	if (!all) {
		all = 1;
		for (i = 0; i < n; i++) {
			char c = (char)toupper((unsigned char)s[i]);

			if (c != 'F' && c != '-' && c != ' ' && c != ':')
				all = 0;
		}
	}
#endif
	if (all)
		return 1;
	for (i = 0; i < sizeof texts / sizeof texts[0]; i++)
		if (!strcasecmp(s, texts[i]))
			return 1;
	return 0;
}

/* The board id under the sysfs root sys ("/sys"). Returns 1 and the id, with *from the field's
 * name; 0: none found (*from "none"). */
static inline int wgpf_board_id(const char *sys, wgpv_u32 *id, const char **from)
{
	static const char *const fields[] = { "class/dmi/id/product_uuid", "class/dmi/id/board_serial",
					      "class/net/eth0/address" };
	static const char *const names[] = { "product_uuid", "board_serial", "eth0" };
	char path[PATH_MAX], v[256];
	size_t i;

	for (i = 0; i < 3; i++) {
		wgpf_path(path, sizeof path, sys, fields[i]);
		wgpf_read_line(path, v, sizeof v);
		if (wgpf_placeholder(v))
			continue;
		*id = wgpv_crc32((const wgpv_u8 *)v, (wgpv_u32)strlen(v));
		*from = names[i];
		return 1;
	}
	*from = "none";
	return 0;
}

#pragma GCC diagnostic pop

#endif /* ARIEL_WGP_FILE_H */
