/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a plain zip writer (sdk/PROPOSAL-error-reports.md, option 2A), header-only, used
 * by shell/ariel_report.c. The format is PKWARE's APPNOTE.TXT (version 6.3.x):
 *   4.3.7   the local file header       signature 0x04034b50, then the file's data
 *   4.3.12  the central directory       one file header each, signature 0x02014b50
 *   4.3.16  the end of central directory record, signature 0x06054b50
 *   4.4.3   version needed: 2.0 (20) for deflate; 4.4.4 general purpose flags, bit 11 the
 *           language encoding flag (the name is UTF-8), set only when a name has a byte >= 0x80;
 *   4.4.5   compression method 8, deflate (raw RFC 1951 data: zlib's deflateInit2 with
 *           windowBits -15, zlib.h); 4.4.6 the MS-DOS date and time (no time zone in the format:
 *           this writer gives UTC); 4.4.7 the CRC-32 (zlib's crc32()).
 * All fields little-endian. No data descriptor (4.3.9): each file is deflated in memory first, so
 * its sizes and CRC are in its local header. No Zip64: a file or the archive past 0xffffffff bytes,
 * or more than 0xffff files, is refused (the report's caps keep it far below). No folder entries
 * (the names' '/' make the folders; Windows' Explorer and Python's zipfile read them so).
 *
 *   struct zipw z; zipw_open(&z, fd, utc_time);
 *   zipw_add(&z, "folder/report.txt", data, len);     (0 ok, -1 with z.err)
 *   zipw_finish(&z);                                   the central directory and its end
 *   zipw_free(&z);
 * The descriptor is the caller's (it fsyncs and closes it). Memory: one file's deflate output at a
 * time (deflateBound of its length) and the names.
 *
 * Test controls (shell/report_test.sh), compiled in only with -DZIPW_CONTROLS (the test's
 * ariel_report_ctl, never the image's program): z.fault ZIPW_FAULT_CRC stores every CRC with its
 * low bit flipped, ZIPW_FAULT_CDIR the central directory's offset one byte off in its end record,
 * ZIPW_FAULT_LDATE the local headers' date one day on, ZIPW_FAULT_MONTH every header's month one on.
 */
#ifndef ARIEL_SHELL_ZIPW_H
#define ARIEL_SHELL_ZIPW_H

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#define ZIPW_FAULT_CRC  1u
#define ZIPW_FAULT_CDIR 2u
#define ZIPW_FAULT_LDATE 4u             /* the local headers' date one day on (the central one right) */
#define ZIPW_FAULT_MONTH 8u             /* every header's month one on (12 wraps to 1) */
#define ZIPW_MAX_NAME   512

struct zipw_ent {
	char name[ZIPW_MAX_NAME];
	uint32_t crc, csize, usize, off;
	uint16_t flags;
};

struct zipw {
	int fd;
	uint64_t off;                   /* bytes written so far */
	struct zipw_ent *ents;
	unsigned n, cap;
	uint16_t dos_time, dos_date;
	unsigned fault;                 /* ZIPW_FAULT_*: only with -DZIPW_CONTROLS */
	char err[200];
};

static inline void zipw_le16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void zipw_le32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static inline int zipw_write(struct zipw *z, const void *buf, size_t len)
{
	const uint8_t *p = buf;
	if (z->off + len > 0xffffffffull) {
		snprintf(z->err, sizeof z->err, "the archive would pass 4 GiB (no Zip64)");
		return -1;
	}
	while (len) {
		const ssize_t w = write(z->fd, p, len);
		if (w < 0 && errno == EINTR)
			continue;
		if (w <= 0) {
			snprintf(z->err, sizeof z->err, "write: %s", w < 0 ? strerror(errno) : "nothing written");
			return -1;
		}
		p += w;
		len -= (size_t)w;
		z->off += (uint64_t)w;
	}
	return 0;
}

/* 4.4.6: date = (year - 1980) << 9 | month << 5 | day; time = hour << 11 | minute << 5 | second / 2 */
static inline int zipw_open(struct zipw *z, int fd, time_t utc)
{
	memset(z, 0, sizeof *z);
	z->fd = fd;
	struct tm tm;
	if (!gmtime_r(&utc, &tm) || tm.tm_year < 80 || tm.tm_year > 207) {
		snprintf(z->err, sizeof z->err, "a time outside the MS-DOS range (1980-2107)");
		return -1;
	}
	z->dos_date = (uint16_t)((tm.tm_year - 80) << 9 | (tm.tm_mon + 1) << 5 | tm.tm_mday);
	z->dos_time = (uint16_t)(tm.tm_hour << 11 | tm.tm_min << 5 | tm.tm_sec / 2);
	return 0;
}

static inline bool zipw_ctl(const struct zipw *z, unsigned f)
{
#ifdef ZIPW_CONTROLS
	return (z->fault & f) != 0;
#else
	(void)z, (void)f;
	return false;
#endif
}

/* The headers' date (the month control applied) */
static inline uint16_t zipw_date(const struct zipw *z)
{
	if (!zipw_ctl(z, ZIPW_FAULT_MONTH))
		return z->dos_date;
	const unsigned m = (z->dos_date >> 5 & 15u) % 12u + 1u;
	return (uint16_t)((z->dos_date & ~(15u << 5)) | m << 5);
}

/* A name the format allows and no reader can take outside its folder. APPNOTE 4.4.17.1: a relative
 * path, no drive or device letter, no leading slash, forward slashes only. This writer's rule on top
 * (no source gives it; the "zip slip" of readers that join names to a folder): no part empty, "."
 * or "..", no ':' (a drive letter or a Windows stream), no control character (< 0x20, 0x7f).
 * NULL when allowed, else the reason. */
static inline const char *zipw_name_bad(const char *name)
{
	if (!name[0])
		return "empty";
	if (name[0] == '/')
		return "a leading '/'";
	for (const char *p = name; *p; p++) {
		const unsigned char c = (unsigned char)*p;
		if (c == '\\')
			return "a backslash";
		if (c == ':')
			return "a ':'";
		if (c < 0x20 || c == 0x7f)
			return "a control character";
	}
	for (const char *p = name; ; ) {
		const char *e = strchr(p, '/');
		const size_t l = e ? (size_t)(e - p) : strlen(p);
		if (!l)
			return "an empty path part";
		if ((l == 1 && p[0] == '.') || (l == 2 && p[0] == '.' && p[1] == '.'))
			return "a '.' or '..' path part";
		if (!e)
			return NULL;
		p = e + 1;
	}
}

static inline int zipw_add(struct zipw *z, const char *name, const void *data, size_t len)
{
	const size_t nl = strlen(name);
	if (!nl || nl >= ZIPW_MAX_NAME) {
		snprintf(z->err, sizeof z->err, "a bad name length (%zu)", nl);
		return -1;
	}
	const char *why = zipw_name_bad(name);
	if (why) {
		int at = snprintf(z->err, sizeof z->err, "a name refused (%s, APPNOTE 4.4.17.1): ", why);
		for (size_t i = 0; i < nl && at + 1 < (int)sizeof z->err; i++)    /* shown on one line */
			z->err[at++] = (unsigned char)name[i] < 0x20 || name[i] == 0x7f ? '?' : name[i];
		z->err[at] = 0;
		return -1;
	}
	if (len > 0xffffffffull || z->n >= 0xffffu) {
		snprintf(z->err, sizeof z->err, "%s: past the format's limits without Zip64", name);
		return -1;
	}
	if (z->n == z->cap) {
		const unsigned nc = z->cap ? z->cap * 2u : 16u;
		struct zipw_ent *e = realloc(z->ents, nc * sizeof *e);
		if (!e) {
			snprintf(z->err, sizeof z->err, "out of memory");
			return -1;
		}
		z->ents = e;
		z->cap = nc;
	}
	z_stream s;
	memset(&s, 0, sizeof s);
	/* raw deflate: windowBits -15 (zlib.h, deflateInit2), level 6, memLevel 8 (zlib's defaults) */
	if (deflateInit2(&s, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
		snprintf(z->err, sizeof z->err, "deflateInit2 failed");
		return -1;
	}
	const uLong bound = deflateBound(&s, (uLong)len);
	uint8_t *out = malloc(bound ? bound : 1);
	if (!out) {
		deflateEnd(&s);
		snprintf(z->err, sizeof z->err, "out of memory (%lu bytes)", (unsigned long)bound);
		return -1;
	}
	s.next_in = (Bytef *)(uintptr_t)data;
	s.avail_in = (uInt)len;
	s.next_out = out;
	s.avail_out = (uInt)bound;
	const int dr = deflate(&s, Z_FINISH);
	const uLong csize = s.total_out;
	deflateEnd(&s);
	if (dr != Z_STREAM_END) {
		free(out);
		snprintf(z->err, sizeof z->err, "%s: deflate %d", name, dr);
		return -1;
	}
	struct zipw_ent *e = &z->ents[z->n];
	memcpy(e->name, name, nl + 1);
	e->crc = (uint32_t)crc32(crc32(0L, Z_NULL, 0), data, (uInt)len);
#ifdef ZIPW_CONTROLS
	if (z->fault & ZIPW_FAULT_CRC)
		e->crc ^= 1u;
#endif
	e->csize = (uint32_t)csize;
	e->usize = (uint32_t)len;
	e->off = (uint32_t)z->off;
	e->flags = 0;
	for (size_t i = 0; i < nl; i++)
		if ((unsigned char)name[i] >= 0x80)
			e->flags = 1u << 11;            /* 4.4.4 bit 11: the name is UTF-8 */
	uint8_t h[30];
	zipw_le32(h + 0, 0x04034b50u);          /* 4.3.7 local file header signature */
	zipw_le16(h + 4, 20);                   /* version needed to extract: 2.0 */
	zipw_le16(h + 6, e->flags);
	zipw_le16(h + 8, 8);                    /* deflate */
	zipw_le16(h + 10, z->dos_time);
	zipw_le16(h + 12, (uint16_t)(zipw_date(z) + (zipw_ctl(z, ZIPW_FAULT_LDATE) ? 1u : 0u)));
	zipw_le32(h + 14, e->crc);
	zipw_le32(h + 18, e->csize);
	zipw_le32(h + 22, e->usize);
	zipw_le16(h + 26, (uint16_t)nl);
	zipw_le16(h + 28, 0);                   /* extra field length */
	const int r = zipw_write(z, h, sizeof h) || zipw_write(z, name, nl) || zipw_write(z, out, csize) ? -1 : 0;
	free(out);
	if (!r)
		z->n++;
	return r;
}

static inline int zipw_finish(struct zipw *z)
{
	const uint64_t cd = z->off;
	for (unsigned i = 0; i < z->n; i++) {
		const struct zipw_ent *e = &z->ents[i];
		const size_t nl = strlen(e->name);
		uint8_t h[46];
		zipw_le32(h + 0, 0x02014b50u);  /* 4.3.12 central file header signature */
		zipw_le16(h + 4, 20);           /* version made by: MS-DOS (0), 2.0 */
		zipw_le16(h + 6, 20);           /* version needed to extract */
		zipw_le16(h + 8, e->flags);
		zipw_le16(h + 10, 8);
		zipw_le16(h + 12, z->dos_time);
		zipw_le16(h + 14, zipw_date(z));
		zipw_le32(h + 16, e->crc);
		zipw_le32(h + 20, e->csize);
		zipw_le32(h + 24, e->usize);
		zipw_le16(h + 28, (uint16_t)nl);
		zipw_le16(h + 30, 0);           /* extra field length */
		zipw_le16(h + 32, 0);           /* file comment length */
		zipw_le16(h + 34, 0);           /* disk number start */
		zipw_le16(h + 36, 0);           /* internal file attributes */
		zipw_le32(h + 38, 0);           /* external file attributes: a plain file */
		zipw_le32(h + 42, e->off);      /* relative offset of the local header */
		if (zipw_write(z, h, sizeof h) || zipw_write(z, e->name, nl))
			return -1;
	}
	uint32_t cd_off = (uint32_t)cd;
#ifdef ZIPW_CONTROLS
	if (z->fault & ZIPW_FAULT_CDIR)
		cd_off += 1u;
#endif
	uint8_t h[22];
	zipw_le32(h + 0, 0x06054b50u);          /* 4.3.16 end of central directory signature */
	zipw_le16(h + 4, 0);                    /* number of this disk */
	zipw_le16(h + 6, 0);                    /* the disk with the central directory */
	zipw_le16(h + 8, (uint16_t)z->n);       /* entries on this disk */
	zipw_le16(h + 10, (uint16_t)z->n);      /* entries in all */
	zipw_le32(h + 12, (uint32_t)(z->off - cd));
	zipw_le32(h + 16, cd_off);
	zipw_le16(h + 20, 0);                   /* comment length */
	return zipw_write(z, h, sizeof h);
}

static inline void zipw_free(struct zipw *z)
{
	free(z->ents);
	z->ents = NULL;
	z->n = z->cap = 0;
}

#endif /* ARIEL_SHELL_ZIPW_H */
