// SPDX-License-Identifier: MIT
/* Project Ariel - the update manifest, arielos-update.txt, read and judged. No I/O: the bytes come
 * in, an answer goes out (shell/ariel_system_update.c fetches them, update_manifest_test.c tests it).
 * The format's only definition is the comment above cmd_manifest in os/release.sh; what is
 * refused here is what that comment says a reader refuses, each refusal one UM_NO() below.
 *
 * Where the comment leaves the reading to the reader: a daily tag's date must be one of the calendar
 * ("YYYY-MM-DD" is a date); the tag "v<version>" is the letter and this manifest's own version;
 * a size or a data version of 0 has the stated form, so the manifest is not refused for it. */
#ifndef ARIEL_UPDATE_MANIFEST_H
#define ARIEL_UPDATE_MANIFEST_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define UM_MAX       4096u              /* a longer manifest is refused */
#define UM_FIRST     "arielos-update 1\n"
#define UM_SIZE_MAX  2147483647u
#define UM_PART_MAX  65535u             /* each part of a version, and data-version */
#define UM_DATA      1u                 /* the data version this system works with (proposal, point 6) */
#define UM_VER_LEN   24                 /* "65535.65535.65535-dev" and its end */

struct um_version { uint32_t x, y, z; bool dev; };

struct um_manifest {
	char version[UM_VER_LEN], min[UM_VER_LEN], tag[UM_VER_LEN + 1], commit[41], file[40], sha256[65];
	struct um_version v, min_v;
	uint32_t size, data_version;
};

/* The refusals. The unit test turns one off at a time (UM_CONTROLS, never in the image's program)
 * and requires that rule's samples, and no others, to stop getting the answer they must get. */
enum um_rule { UM_R_NONE, UM_R_LONG, UM_R_BYTE, UM_R_LF, UM_R_FIRST, UM_R_KEY, UM_R_VALUE, UM_R_TWICE,
	       UM_R_MISSING, UM_R_VERSION, UM_R_TAG, UM_R_COMMIT, UM_R_FILE, UM_R_SIZE, UM_R_SHA,
	       UM_R_DATA, UM_R_MIN, UM_RULES };
#ifdef UM_CONTROLS
static enum um_rule um_off;
#define UM_NO(rule, cond, why) do { if ((cond) && um_off != (rule)) return (why); } while (0)
#else
#define UM_NO(rule, cond, why) do { if (cond) return (why); } while (0)
#endif

/* decimal digits only, no leading zero, at most max */
static inline bool um_number(const char *s, size_t n, uint32_t max, uint32_t *out)
{
	uint64_t v = 0;
	if (!n || n > 10 || (n > 1 && s[0] == '0'))
		return false;
	for (size_t i = 0; i < n; i++) {
		if (s[i] < '0' || s[i] > '9')
			return false;
		v = v * 10 + (uint64_t)(s[i] - '0');
	}
	if (v > max)
		return false;
	*out = (uint32_t)v;
	return true;
}

/* x.y.z, or with dev_ok x.y.z-dev too */
static inline bool um_version(const char *s, size_t n, bool dev_ok, struct um_version *out)
{
	struct um_version v = { 0 };
	uint32_t *part[3] = { &v.x, &v.y, &v.z };
	if (dev_ok && n > 4 && !memcmp(s + n - 4, "-dev", 4)) {
		v.dev = true;
		n -= 4;
	}
	for (int i = 0; i < 3; i++) {
		const char *dot = i < 2 ? memchr(s, '.', n) : s + n;
		if (!dot || !um_number(s, (size_t)(dot - s), UM_PART_MAX, part[i]))
			return false;
		if (i < 2) {
			n -= (size_t)(dot - s) + 1;
			s = dot + 1;
		}
	}
	*out = v;
	return true;
}

/* <0, 0, >0: by x, y, z as numbers; x.y.z-dev just before x.y.z */
static inline int um_compare(const struct um_version *a, const struct um_version *b)
{
	if (a->x != b->x)
		return a->x < b->x ? -1 : 1;
	if (a->y != b->y)
		return a->y < b->y ? -1 : 1;
	if (a->z != b->z)
		return a->z < b->z ? -1 : 1;
	return (int)b->dev - (int)a->dev;
}

/* daily-YYYY-MM-DD, a date of the calendar */
static inline bool um_daily(const char *s, size_t n)
{
	static const int days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	int f[3] = { 0 }, k = 0;
	if (n != 16 || memcmp(s, "daily-", 6) || s[10] != '-' || s[13] != '-')
		return false;
	for (size_t i = 6; i < n; i++) {
		if (i == 10 || i == 13) {
			k++;
			continue;
		}
		if (s[i] < '0' || s[i] > '9')
			return false;
		f[k] = f[k] * 10 + (s[i] - '0');
	}
	if (f[1] < 1 || f[1] > 12 || f[2] < 1)
		return false;
	const bool leap = (f[0] % 4 == 0 && f[0] % 100 != 0) || f[0] % 400 == 0;
	return f[2] <= days[f[1] - 1] + (f[1] == 2 && leap);
}

/* a release's tag, v<version> or daily-YYYY-MM-DD (the helper's --tag, which goes into a URL) */
static inline bool um_tag(const char *s, size_t n)
{
	struct um_version v;
	return um_daily(s, n) || (n > 1 && s[0] == 'v' && um_version(s + 1, n - 1, true, &v));
}

static inline bool um_hex(const char *s, size_t n, size_t want)
{
	if (n != want)
		return false;
	for (size_t i = 0; i < n; i++)
		if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f')))
			return false;
	return true;
}

/* the value into a field; false (the field empty) when it is longer than any right one */
static inline bool um_keep(char *out, size_t cap, const char *s, size_t n)
{
	out[0] = 0;
	if (n >= cap)
		return false;
	memcpy(out, s, n);
	out[n] = 0;
	return true;
}

/* NULL and *m filled, or why the whole manifest is refused */
static inline const char *um_parse(const char *p, size_t n, struct um_manifest *m)
{
	enum { VERSION, TAG, COMMIT, NAME, SIZE, SHA256, DATA, MIN, KEYS };
	static const char *const key[KEYS] = { "version", "tag", "commit", "file", "size", "sha256",
					       "data-version", "min-version" };
	const char *val[KEYS] = { 0 };
	size_t len[KEYS] = { 0 };
	memset(m, 0, sizeof(*m));
	UM_NO(UM_R_LONG, n > UM_MAX, "over 4096 bytes");
	for (size_t i = 0; i < n; i++)
		UM_NO(UM_R_BYTE, p[i] != '\n' && (p[i] < 0x20 || p[i] > 0x7e), "a byte that is not printable ASCII");
	UM_NO(UM_R_LF, n && p[n - 1] != '\n', "no line feed at the end");
	const size_t first = sizeof(UM_FIRST) - 1;
	UM_NO(UM_R_FIRST, n < first || memcmp(p, UM_FIRST, first), "its first line is not \"arielos-update 1\"");
	const char *const end = p + n;
	const char *line = memchr(p, '\n', n);
	line = line ? line + 1 : end;
	while (line < end) {
		const char *stop = memchr(line, '\n', (size_t)(end - line));
		if (!stop)
			stop = end;             /* only under the control */
		const char *const sp = memchr(line, ' ', (size_t)(stop - line));
		UM_NO(UM_R_KEY, stop == line || sp == line, "a line with no key");
		UM_NO(UM_R_VALUE, !sp || sp + 1 == stop, "a line with no value");
		const size_t kn = (size_t)((sp ? sp : stop) - line);
		UM_NO(UM_R_TWICE, kn == 14 && !memcmp(line, "arielos-update", 14), "a key there twice");
		for (int k = 0; k < KEYS; k++) {
			if (strlen(key[k]) != kn || memcmp(key[k], line, kn))
				continue;
			UM_NO(UM_R_TWICE, val[k], "a key there twice");
			val[k] = sp ? sp + 1 : stop;
			len[k] = (size_t)(stop - val[k]);
		}
		line = stop < end ? stop + 1 : end;
	}
	for (int k = 0; k < KEYS; k++) {
		UM_NO(UM_R_MISSING, !val[k], "a key missing");
		if (!val[k])
			val[k] = "";            /* only under the control */
	}
	UM_NO(UM_R_VERSION, !um_version(val[VERSION], len[VERSION], true, &m->v) ||
	      !um_keep(m->version, sizeof(m->version), val[VERSION], len[VERSION]), "version is not x.y.z or x.y.z-dev");
	const bool own = len[TAG] == len[VERSION] + 1 && val[TAG][0] == 'v' &&
			 !memcmp(val[TAG] + 1, val[VERSION], len[VERSION]);
	UM_NO(UM_R_TAG, !(own || um_daily(val[TAG], len[TAG])) ||
	      !um_keep(m->tag, sizeof(m->tag), val[TAG], len[TAG]), "tag is not v<version> or daily-YYYY-MM-DD");
	UM_NO(UM_R_COMMIT, !um_hex(val[COMMIT], len[COMMIT], 40) ||
	      !um_keep(m->commit, sizeof(m->commit), val[COMMIT], len[COMMIT]), "commit is not 40 hexadecimal digits");
	char want[sizeof(m->file)];
	snprintf(want, sizeof(want), "arielos-%s.efi", m->version);
	UM_NO(UM_R_FILE, len[NAME] != strlen(want) || memcmp(val[NAME], want, len[NAME]) ||
	      !um_keep(m->file, sizeof(m->file), val[NAME], len[NAME]), "file is not arielos-<version>.efi");
	UM_NO(UM_R_SIZE, !um_number(val[SIZE], len[SIZE], UM_SIZE_MAX, &m->size), "size is not a number of bytes up to 2147483647");
	UM_NO(UM_R_SHA, !um_hex(val[SHA256], len[SHA256], 64) ||
	      !um_keep(m->sha256, sizeof(m->sha256), val[SHA256], len[SHA256]), "sha256 is not 64 hexadecimal digits");
	UM_NO(UM_R_DATA, !um_number(val[DATA], len[DATA], UM_PART_MAX, &m->data_version), "data-version is not a number up to 65535");
	UM_NO(UM_R_MIN, !um_version(val[MIN], len[MIN], false, &m->min_v) ||
	      !um_keep(m->min, sizeof(m->min), val[MIN], len[MIN]), "min-version is not x.y.z");
	return NULL;
}

/* What the manifest means for a system of version ours. A version that is not higher is "none"
 * whatever else it says; one this system cannot take is never an update. */
enum um_answer { UM_NONE, UM_UPDATE, UM_DATA_VERSION, UM_MIN_VERSION };
static inline enum um_answer um_judge(const struct um_manifest *m, const struct um_version *ours)
{
	if (um_compare(&m->v, ours) <= 0)
		return UM_NONE;
	if (m->data_version != UM_DATA)
		return UM_DATA_VERSION;
	if (um_compare(ours, &m->min_v) < 0)
		return UM_MIN_VERSION;
	return UM_UPDATE;
}

#endif
