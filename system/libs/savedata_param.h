/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a save's parameters (SaveDataParam) and Ariel's own save metadata file, defined
 * once: libSceSaveData writes it (savedata.c), the save data dialog (savedata_dialog.c param_read)
 * and the launcher's save list (shell/launcher/save_list.h) read it through the helpers below
 * (research/clean-room/savedata.md, section 7 item F, decided 2026-12-21).
 *
 * The record. struct sd_param is the console's SaveDataParam, 0x530 bytes: title[128] @0,
 * subTitle[128] @0x80, detail[1024] @0x100, userParam u32 @0x500, pad @0x504, mtime i64 (seconds
 * since 1970) @0x508, reserved[32] @0x510 (research/clean-room/savedata.md section 2, "Records a
 * title shares", rank 5; title F allocates 0x530 per entry, rank 2).
 *
 * Where a save lives (sdk/PROPOSAL-storage-layout.md 4A): the folder
 *   <root>/user/home/<user id %08x>/savedata_prospero/<title id>/<dir name>/
 * Inside it, beside the title's own files, Ariel keeps the save's metadata in sce_sys/ as the
 * console's saves do (their icon is sce_sys/icon0.png):
 *   sce_sys/param.txt   the metadata file below (SD_META_FILE)
 *   sce_sys/icon0.png   the icon a title saved (SD_ICON_FILE), its bytes as given
 * A save-data memory area keeps the same metadata file in its own folder (savedata.c's comment).
 *
 * The metadata file: UTF-8 text, one "<key> <value>" per line, '\n' ending each line:
 *   ariel-savedata 1            the first line, exactly (the format and its version)
 *   blocks <decimal u64>        the save's declared size in 64 KiB blocks, when one was declared
 *   title <text>                \
 *   sub_title <text>             |
 *   detail <text>                |  the parameters, all five written together once a title gave any
 *   user_param <decimal u32>     |
 *   mtime <decimal i64>         /   seconds since 1970, the last parameter write
 *   reserved <64 hex digits>    the record's reserved bytes, only where a title's record is kept
 *                               whole (a memory area's parameters) and they are not all zero
 * A text is the field's bytes up to its first NUL (at most the field's size less one), every byte
 * below 0x20, 0x7f and '%' written as '%' and two upper-case hex digits; every other byte, the
 * space and UTF-8 included, as itself. Keys this version does not know are ignored; a key given
 * twice keeps the last value. A file that does not start with the first line, a text longer than
 * its field less one, an escape that is not two hex digits, an escaped NUL, a number that does not
 * parse or does not fit, or a file above SD_META_MAX bytes is not a metadata file.
 *
 *   sd_name_ok(name, len)           libSceSaveData's rule for a save's name (len bytes, no NUL among
 *                                   them): not empty, not "." or "..", no '/', '\\' or ':'
 *                                   (research/clean-room/savedata.md section 2, "Names", rank 5)
 *   sd_save_dir(out, n, root, user, title_id, name, len)
 *                                   the save's folder; root "" gives the console path. -1 for a
 *                                   refused name, an empty title id or one holding '/' or starting
 *                                   with '.', or a path that does not fit
 *   sd_meta_format(out, n, m)       the file's bytes for m (no NUL added); 0 when they do not fit
 *   sd_meta_parse(text, len, m)     m from the file's bytes: 0, or -1 (not a metadata file, m zero)
 *   sd_meta_read(save_dir, m)       m from <save_dir>/sce_sys/param.txt: 0; -1 no such regular
 *                                   file; -2 when it is unreadable or no metadata file (m zero
 *                                   on both)
 *   sd_save_has(root, user, title_id, name, len)
 *                                   the save's parameters are whole (a metadata file with all five)
 *
 * In m, has_param says the five parameter keys were all present (a save a title never gave
 * parameters has none: its record reads zero), has_blocks the blocks key; the record's pad is
 * always zero and its reserved bytes zero unless the reserved key gave them.
 */
#ifndef ARIEL_SAVEDATA_PARAM_H
#define ARIEL_SAVEDATA_PARAM_H

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct sd_param {               /* SaveDataParam, 1328 bytes */
	char title[128];
	char sub_title[128];
	char detail[1024];
	uint32_t user_param;
	int32_t pad;
	int64_t mtime;
	uint8_t reserved[32];
};
_Static_assert(sizeof(struct sd_param) == 1328, "SaveDataParam");
_Static_assert(offsetof(struct sd_param, user_param) == 0x500 && offsetof(struct sd_param, mtime) == 0x508 &&
	       offsetof(struct sd_param, reserved) == 0x510, "SaveDataParam offsets");

#define SD_META_DIR   "sce_sys"
#define SD_META_FILE  "sce_sys/param.txt"
#define SD_ICON_FILE  "sce_sys/icon0.png"
#define SD_META_MAGIC "ariel-savedata 1"
#define SD_META_MAX   16384u            /* bytes; the largest file this format makes is below 4 KiB */

struct sd_meta {
	struct sd_param p;
	uint64_t blocks;
	bool has_param;
	bool has_blocks;
};

static inline bool sd_name_ok(const char *name, size_t len)
{
	if (!name || !len || memchr(name, 0, len))
		return false;
	if ((len == 1 && name[0] == '.') || (len == 2 && name[0] == '.' && name[1] == '.'))
		return false;
	for (size_t i = 0; i < len; i++)
		if (name[i] == '/' || name[i] == '\\' || name[i] == ':')
			return false;
	return true;
}

static inline int sd_save_dir(char *out, size_t n, const char *root, int32_t user, const char *title_id,
			      const char *name, size_t len)
{
	if (!root || !title_id || !title_id[0] || title_id[0] == '.' || strchr(title_id, '/') || !sd_name_ok(name, len))
		return -1;
	const int w = snprintf(out, n, "%s/user/home/%08x/savedata_prospero/%s/%.*s", root, (unsigned)user, title_id,
			       (int)len, name);
	return w > 0 && (size_t)w < n ? 0 : -1;
}

/* ---- writing ---- */

/* append s (len bytes) at *at; false when it does not fit */
static inline bool sd_put_(char *out, size_t n, size_t *at, const char *s, size_t len)
{
	if (len > n - *at)
		return false;
	memcpy(out + *at, s, len);
	*at += len;
	return true;
}

static inline bool sd_put_text_(char *out, size_t n, size_t *at, const char *key, const char *field, size_t size)
{
	static const char hex[] = "0123456789ABCDEF";
	size_t len = strnlen(field, size);
	if (len > size - 1)
		len = size - 1;
	if (!sd_put_(out, n, at, key, strlen(key)) || !sd_put_(out, n, at, " ", 1))
		return false;
	for (size_t i = 0; i < len; i++) {
		const unsigned char b = (unsigned char)field[i];
		if (b < 0x20 || b == 0x7f || b == '%') {
			const char e[3] = { '%', hex[b >> 4], hex[b & 15] };
			if (!sd_put_(out, n, at, e, 3))
				return false;
		} else if (!sd_put_(out, n, at, (const char *)&b, 1)) {
			return false;
		}
	}
	return sd_put_(out, n, at, "\n", 1);
}

static inline size_t sd_meta_format(char *out, size_t n, const struct sd_meta *m)
{
	size_t at = 0;
	char line[128];
	if (!sd_put_(out, n, &at, SD_META_MAGIC "\n", sizeof SD_META_MAGIC))
		return 0;
	if (m->has_blocks) {
		snprintf(line, sizeof line, "blocks %llu\n", (unsigned long long)m->blocks);
		if (!sd_put_(out, n, &at, line, strlen(line)))
			return 0;
	}
	if (m->has_param) {
		if (!sd_put_text_(out, n, &at, "title", m->p.title, sizeof m->p.title) ||
		    !sd_put_text_(out, n, &at, "sub_title", m->p.sub_title, sizeof m->p.sub_title) ||
		    !sd_put_text_(out, n, &at, "detail", m->p.detail, sizeof m->p.detail))
			return 0;
		snprintf(line, sizeof line, "user_param %u\nmtime %lld\n", (unsigned)m->p.user_param,
			 (long long)m->p.mtime);
		if (!sd_put_(out, n, &at, line, strlen(line)))
			return 0;
		static const uint8_t zero[sizeof m->p.reserved];
		if (memcmp(m->p.reserved, zero, sizeof zero)) {
			static const char hex[] = "0123456789abcdef";
			char r[9 + 2 * sizeof zero + 1];
			memcpy(r, "reserved ", 9);
			for (size_t i = 0; i < sizeof zero; i++) {
				r[9 + 2 * i] = hex[m->p.reserved[i] >> 4];
				r[10 + 2 * i] = hex[m->p.reserved[i] & 15];
			}
			r[sizeof r - 1] = '\n';
			if (!sd_put_(out, n, &at, r, sizeof r))
				return 0;
		}
	}
	return at;
}

/* ---- reading ---- */

static inline int sd_hex_(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	return -1;
}

/* a text value into field (size bytes, the rest zero): 0, or -1 */
static inline int sd_get_text_(const char *v, size_t len, char *field, size_t size)
{
	size_t k = 0;
	memset(field, 0, size);
	for (size_t i = 0; i < len; i++) {
		unsigned char b = (unsigned char)v[i];
		if (b == '%') {
			if (i + 2 >= len)
				return -1;
			const int h = sd_hex_(v[i + 1]), l = sd_hex_(v[i + 2]);
			if (h < 0 || l < 0)
				return -1;
			b = (unsigned char)(h << 4 | l);
			i += 2;
			if (!b)
				return -1;
		}
		if (k + 1 >= size)
			return -1;
		field[k++] = (char)b;
	}
	return 0;
}

/* a decimal value: 0 and *out, or -1; neg allows a leading '-', max bounds the magnitude */
static inline int sd_get_num_(const char *v, size_t len, bool neg, uint64_t max, uint64_t *out, bool *minus)
{
	size_t i = 0;
	*minus = false;
	if (neg && len && v[0] == '-') {
		*minus = true;
		i = 1;
	}
	if (i >= len)
		return -1;
	uint64_t x = 0;
	for (; i < len; i++) {
		if (v[i] < '0' || v[i] > '9')
			return -1;
		const unsigned d = (unsigned)(v[i] - '0');
		if (x > (max - d) / 10)
			return -1;
		x = x * 10 + d;
	}
	*out = x;
	return 0;
}

static inline int sd_meta_parse(const char *t, size_t len, struct sd_meta *m)
{
	memset(m, 0, sizeof *m);
	const size_t ml = sizeof SD_META_MAGIC - 1;
	if (len > SD_META_MAX || len < ml || memcmp(t, SD_META_MAGIC, ml) || (len > ml && t[ml] != '\n'))
		goto bad;
	unsigned seen = 0;              /* bit per parameter key: title, sub_title, detail, user_param, mtime */
	size_t at = len > ml ? ml + 1 : ml;
	while (at < len) {
		const char *nl = memchr(t + at, '\n', len - at);
		const size_t end = nl ? (size_t)(nl - t) : len;
		const char *line = t + at, *sp = memchr(line, ' ', end - at);
		at = end + 1;
		if (line == t + end)
			continue;               /* an empty line */
		if (!sp)
			goto bad;
		const size_t kl = (size_t)(sp - line), vl = (size_t)(t + end - sp - 1);
		const char *v = sp + 1;
		uint64_t x;
		bool minus;
#define SD_KEY_(k) (kl == sizeof k - 1 && !memcmp(line, k, kl))
		if (SD_KEY_("blocks")) {
			if (sd_get_num_(v, vl, false, UINT64_MAX, &x, &minus))
				goto bad;
			m->blocks = x;
			m->has_blocks = true;
		} else if (SD_KEY_("title")) {
			if (sd_get_text_(v, vl, m->p.title, sizeof m->p.title))
				goto bad;
			seen |= 1;
		} else if (SD_KEY_("sub_title")) {
			if (sd_get_text_(v, vl, m->p.sub_title, sizeof m->p.sub_title))
				goto bad;
			seen |= 2;
		} else if (SD_KEY_("detail")) {
			if (sd_get_text_(v, vl, m->p.detail, sizeof m->p.detail))
				goto bad;
			seen |= 4;
		} else if (SD_KEY_("user_param")) {
			if (sd_get_num_(v, vl, false, UINT32_MAX, &x, &minus))
				goto bad;
			m->p.user_param = (uint32_t)x;
			seen |= 8;
		} else if (SD_KEY_("mtime")) {
			if (sd_get_num_(v, vl, true, (uint64_t)INT64_MAX, &x, &minus))
				goto bad;
			m->p.mtime = minus ? -(int64_t)x : (int64_t)x;
			seen |= 16;
		} else if (SD_KEY_("reserved")) {
			if (vl != 2 * sizeof m->p.reserved)
				goto bad;
			for (size_t i = 0; i < sizeof m->p.reserved; i++) {
				const int h = sd_hex_(v[2 * i]), l = sd_hex_(v[2 * i + 1]);
				if (h < 0 || l < 0)
					goto bad;
				m->p.reserved[i] = (uint8_t)(h << 4 | l);
			}
		}
#undef SD_KEY_
	}
	m->has_param = seen == 31;
	return 0;
bad:
	memset(m, 0, sizeof *m);
	return -1;
}

static inline int sd_meta_read(const char *save_dir, struct sd_meta *m)
{
	char path[4400];
	memset(m, 0, sizeof *m);
	const int w = snprintf(path, sizeof path, "%s/" SD_META_FILE, save_dir);
	if (w < 0 || (size_t)w >= sizeof path)
		return -1;
	const int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0)
		return errno == ENOENT || errno == ENOTDIR ? -1 : -2;
	struct stat st;
	const size_t cap = SD_META_MAX + 1;
	char *buf = NULL;
	size_t got = 0;
	int ret = -2;
	if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= 0 && (uint64_t)st.st_size <= SD_META_MAX &&
	    (buf = malloc(cap))) {
		for (;;) {
			const ssize_t r = read(fd, buf + got, cap - got);
			if (r < 0 && errno == EINTR)
				continue;
			if (r <= 0)
				break;
			got += (size_t)r;
		}
		if (got <= SD_META_MAX && !sd_meta_parse(buf, got, m))
			ret = 0;
	} else if (!fstat(fd, &st) && !S_ISREG(st.st_mode)) {
		ret = -1;
	}
	free(buf);
	close(fd);
	return ret;
}

static inline bool sd_save_has(const char *root, int32_t user, const char *title_id, const char *name, size_t len)
{
	char dir[4300];
	struct sd_meta m;
	return !sd_save_dir(dir, sizeof dir, root, user, title_id, name, len) && !sd_meta_read(dir, &m) && m.has_param;
}

#endif
