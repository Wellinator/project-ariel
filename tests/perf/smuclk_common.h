/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - power track, S6: the debugfs reader that smuclk_test.c and pm_sample.c share
 * (research/bc250-power-telemetry-reading.md sections 2, 8 and 9). Moved out of
 * tests/perf/smuclk_test.c with every function body unchanged but one: read_one() takes its
 * stamps from a struct stamp_src (smuclk_test the GPU's TSC, pm_sample CLOCK_MONOTONIC) instead
 * of a struct ariel_device, so this header needs no device; "static" became "static inline".
 *
 *   find_file()   the file check (section 2): every match of <root>/dri/STAR/<base> resolved with
 *                 realpath(); refused (4) unless exactly one distinct real path remains;
 *   read_one()    one read = one send: stamp, open O_RDONLY, read until read() returns 0 (never
 *                 seeking back: single_open(), include/linux/seq_file.h lines 207-219,
 *                 fs/seq_file.c lines 557-560, 171-298), close, stamp, the strict parse;
 *   parse_line()  exactly "<name> 0x<8 lowercase hex digits> ret <decimal int>\n" (the patch's
 *                 cyan_skillfish_msg_show(): seq_printf(m, "%s 0x%08x ret %d\n", ...));
 *   parse_int_exact()  a decimal int as %d prints it.
 *
 * The files are os/br2-external/patches/linux/0002-drm-amd-pm-cyan_skillfish-debugfs-gfxclk-
 * messages.patch's amdgpu_smu_gfxclk_freq (GetGfxclkFrequency, 0x37) and amdgpu_smu_gfxclk_query
 * (QueryGfxclk, 0x0F); smuclk_test.c's top comment has the rest.
 */
#ifndef ARIEL_PERF_SMUCLK_COMMON_H
#define ARIEL_PERF_SMUCLK_COMMON_H

#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <inttypes.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DEBUGFS_ROOT  "/sys/kernel/debug"
#define CONTENT_MAX   4096u     /* the line is at most 15 + 11 + 5 + 11 + 1 = 43 bytes; more than this is malformed */

struct file_kind {
	const char *opt;        /* --file */
	const char *base;       /* the debugfs file name */
	const char *line_name;  /* the name the patch prints */
};

static const struct file_kind kinds[] = {
	{ "freq", "amdgpu_smu_gfxclk_freq", "GetGfxFrequency" },
	{ "query", "amdgpu_smu_gfxclk_query", "QueryGfxclk" },
};

/* The one real path of <root>/dri/STAR/<base>. 0 ok, 4 refused (reported). */
static inline int find_file(const char *root, const char *base, char *out, size_t n)
{
	char pat[PATH_MAX];
	if ((size_t)snprintf(pat, sizeof pat, "%s/dri/*/%s", root, base) >= sizeof pat) {
		fprintf(stderr, "[error] refused: the debugfs root is too long\n");
		return 4;
	}
	glob_t g;
	int gr = glob(pat, 0, NULL, &g);
	if (gr == GLOB_NOMATCH || (gr == 0 && !g.gl_pathc)) {
		fprintf(stderr, "[error] refused: no %s (debugfs not mounted, or a kernel without patch 0002)\n", pat);
		if (gr == 0)
			globfree(&g);
		return 4;
	}
	if (gr) {
		fprintf(stderr, "[error] refused: glob %s failed (%d)\n", pat, gr);
		return 4;
	}
	char first[PATH_MAX] = "";
	unsigned distinct = 0;
	int rc = 0;
	for (size_t i = 0; i < g.gl_pathc; i++) {
		char rp[PATH_MAX];
		if (!realpath(g.gl_pathv[i], rp)) {
			fprintf(stderr, "[error] refused: realpath %s: %s\n", g.gl_pathv[i], strerror(errno));
			rc = 4;
			break;
		}
		printf("[file] %s -> %s\n", g.gl_pathv[i], rp);
		if (!distinct) {
			snprintf(first, sizeof first, "%s", rp);
			distinct = 1;
		} else if (strcmp(first, rp)) {
			fprintf(stderr, "[error] refused: more than one real path (%s, %s): which device is it?\n", first, rp);
			rc = 4;
			break;
		}
	}
	globfree(&g);
	if (rc)
		return rc;
	snprintf(out, n, "%s", first);
	return 0;
}

/* A decimal int as %d prints it: an optional '-', then digits without a leading zero (0 alone). */
static inline bool parse_int_exact(const char *s, size_t n, int *out)
{
	size_t i = 0;
	bool neg = false;
	if (i < n && s[i] == '-') {
		neg = true;
		i++;
	}
	if (i >= n || n - i > 10 || (s[i] == '0' && n - i > 1) || (neg && s[i] == '0'))
		return false;
	int64_t v = 0;
	for (; i < n; i++) {
		if (s[i] < '0' || s[i] > '9')
			return false;
		v = v * 10 + (s[i] - '0');
	}
	if (neg)
		v = -v;
	if (v < INT_MIN || v > INT_MAX)
		return false;
	*out = (int)v;
	return true;
}

/* The whole content: exactly "<name> 0x%08x ret %d\n". */
static inline bool parse_line(const char *c, size_t n, const char *name, uint32_t *value, int *ret)
{
	size_t ln = strlen(name), p = 0;
	if (n < ln + 3 + 8 + 5 + 1 + 1 || memcmp(c, name, ln) || memcmp(c + ln, " 0x", 3))
		return false;
	p = ln + 3;
	uint32_t v = 0;
	for (unsigned k = 0; k < 8; k++, p++) {
		char ch = c[p];
		unsigned d = ch >= '0' && ch <= '9' ? (unsigned)(ch - '0') : ch >= 'a' && ch <= 'f' ? (unsigned)(ch - 'a' + 10) : 16;
		if (d > 15)
			return false;
		v = v << 4 | d;
	}
	if (memcmp(c + p, " ret ", 5))
		return false;
	p += 5;
	if (c[n - 1] != '\n' || n - 1 <= p || memchr(c, '\n', n - 1))
		return false;
	if (!parse_int_exact(c + p, n - 1 - p, ret))
		return false;
	*value = v;
	return true;
}

/*
 * Where read_one()'s two stamps come from. fn NULL: no clock (stamps 0, smuclk_test --no-device).
 * fn returns 0 ok, non-zero failed (reported by fn). unit and ticks_per_us only label the [time]
 * line: smuclk_test "TSC" and 100 (the 100 MHz GOLDEN_TSC), pm_sample "CLOCK_MONOTONIC ns" and 1000.
 */
struct stamp_src {
	int (*fn)(void *ctx, uint64_t *t);
	void *ctx;
	const char *unit;
	double ticks_per_us;
};

struct rec {
	uint64_t ta, tb;
	uint32_t v;
	int32_t ret;
};

/*
 * One read: ta, open O_RDONLY, read to EOF (never seeking back), close, tb, the strict parse.
 * print: --once's lines ([read], [time], [value]); otherwise those lines only for a read that is
 * malformed or has ret != 0. Returns 0 ok (*r filled), 1 a stamp, the open or the read failed
 * (*r not filled: no record), 6 malformed (*r: v 0, ret INT32_MIN), 7 ret != 0 (*r filled). Every
 * failure is reported on stderr. content / len (each may be NULL): the bytes read, for 0, 6 and 7
 * (a static buffer, valid until the next call).
 */
static inline int read_one(const char *path, const struct file_kind *k, const struct stamp_src *s, bool print,
			   struct rec *r, const char **content, size_t *len)
{
	static char buf[CONTENT_MAX + 1];
	size_t n = 0;
	uint64_t ta = 0, tb = 0;
	if (s->fn && s->fn(s->ctx, &ta))
		return 1;
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		fprintf(stderr, "[error] open %s: %s\n", path, strerror(errno));
		return 1;
	}
	bool read_err = false;
	int e = 0;
	for (;;) {
		ssize_t got = read(fd, buf + n, sizeof buf - n);
		if (got < 0 && errno == EINTR)
			continue;
		if (got < 0) {
			read_err = true;
			e = errno;
			break;
		}
		if (!got)
			break;
		n += (size_t)got;
		if (n == sizeof buf)    /* longer than any line: malformed; stop reading (never seek back) */
			break;
	}
	close(fd);
	if (s->fn && s->fn(s->ctx, &tb))
		return 1;
	if (read_err) {
		fprintf(stderr, "[error] read %s: %s (after %zu bytes)\n", path, strerror(e), n);
		return 1;
	}
	if (content)
		*content = buf;
	if (len)
		*len = n;
	uint32_t value = 0;
	int ret = 0;
	bool ok = n <= CONTENT_MAX && parse_line(buf, n, k->line_name, &value, &ret);
	if (print || !ok || ret) {
		printf("[read] %zu bytes: '%.*s'\n", n, (int)(n && buf[n - 1] == '\n' ? n - 1 : n), buf);
		printf("[time] ta %" PRIu64 " tb %" PRIu64 " (%s), tb - ta %.2f us\n", ta, tb, s->unit,
		       (tb - ta) / s->ticks_per_us);
	}
	r->ta = ta;
	r->tb = tb;
	if (!ok) {
		fprintf(stderr, "[ERROR] malformed: the content is not exactly one line '%s 0x<8 hex> ret <int>'\n",
			k->line_name);
		r->v = 0;
		r->ret = INT32_MIN;
		return 6;
	}
	r->v = value;
	r->ret = ret;
	if (print || ret)
		printf("[value] %s: value 0x%08x (%u) ret %d\n", k->line_name, value, value, ret);
	if (ret) {
		fprintf(stderr, "[ERROR] the send's status is %d, not 0\n", ret);
		return 7;
	}
	return 0;
}

#endif
