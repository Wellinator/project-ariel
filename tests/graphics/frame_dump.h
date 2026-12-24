/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a sample's shown frame written to a file, in the format of the titles' frame dump
 * (ARIEL_FRAME_DUMP, system/libs/videoout.c ariel_videoout_frame_dump()), so tools/ariel.py
 * (Fetch-Frames) downloads it and tools/texc/frames_png.sh turns it into a PNG with no new tool.
 * Header-only, used by tests/graphics/tri_kms.c, tests/graphics/cube_kms.c and tests/perf/cubes_kms.c.
 *
 *   ARIEL_FRAME_DUMP=<dir>        the directory (it must exist); unset: nothing is written
 *   ARIEL_FRAME_DUMP_AT=<s,s,..>  the seconds after the first flip to write a frame at (default 5;
 *                                 at most FRAME_DUMP_MAX times)
 *
 * The samples' scanout buffers are linear B8G8R8A8 (XRGB8888), so a frame is written as it is in
 * memory: <pitch / 4> x <h> pixels, and one line in <dir>/frames.txt, the titles' fields:
 *   <file> <w> <h> linear <pitch in pixels> 0x8000000000000000 <bytes> <ms since the first flip>
 * 0x8000000000000000 is the B8G8R8A8 code texc --detile and videoout.c take for this layout
 * (ariel_videoout_drm_format(): DRM_FORMAT_XRGB8888).
 *
 * The copy reads the whole buffer from write-combined VRAM after the frame's checks and before
 * its flip, so the frame written is the frame shown, and that frame's flip comes late: a sample
 * that times its frames says which ones were dumped.
 */
#ifndef ARIEL_PHASE3_FRAME_DUMP_H
#define ARIEL_PHASE3_FRAME_DUMP_H

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FRAME_DUMP_MAX          16u
#define FRAME_DUMP_PF_B8G8R8A8  0x8000000000000000ull

struct frame_dump {
	const char *dir;                /* NULL: off */
	const char *name;               /* the file prefix: <name>-<ms>ms.bin */
	unsigned n, next;               /* times asked, the next one to write */
	uint64_t at_ms[FRAME_DUMP_MAX]; /* ascending */
	unsigned written;
};

static int frame_dump_cmp(const void *a, const void *b)
{
	const uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return x < y ? -1 : x > y;
}

/* From the environment. 0, or -1 (a bad ARIEL_FRAME_DUMP_AT: the reason printed). */
static inline int frame_dump_setup(struct frame_dump *fd, const char *name)
{
	memset(fd, 0, sizeof *fd);
	fd->name = name;
	fd->dir = getenv("ARIEL_FRAME_DUMP");
	if (!fd->dir || !fd->dir[0]) {
		fd->dir = NULL;
		return 0;
	}
	const char *at = getenv("ARIEL_FRAME_DUMP_AT");
	if (!at || !at[0])
		at = "5";
	for (const char *p = at; *p;) {
		char *end;
		const double s = strtod(p, &end);
		if (end == p || !(s >= 0) || s > 3600 || fd->n == FRAME_DUMP_MAX) {
			printf("[error] ARIEL_FRAME_DUMP_AT=%s: up to %u times in seconds (0..3600), comma separated\n", at,
			       FRAME_DUMP_MAX);
			return -1;
		}
		fd->at_ms[fd->n++] = (uint64_t)(s * 1000.0 + 0.5);
		p = *end == ',' ? end + 1 : end;
		if (*end && *end != ',') {
			printf("[error] ARIEL_FRAME_DUMP_AT=%s: unexpected '%c'\n", at, *end);
			return -1;
		}
	}
	qsort(fd->at_ms, fd->n, sizeof fd->at_ms[0], frame_dump_cmp);
	printf("[dump] ARIEL_FRAME_DUMP=%s: %u frame%s, the first at %" PRIu64 " ms after the first flip\n", fd->dir, fd->n,
	       fd->n == 1 ? "" : "s", fd->at_ms[0]);
	return 0;
}

/* True when the frame about to be flipped at 'ms' (since the first flip) is due. */
static inline bool frame_dump_due(const struct frame_dump *fd, uint64_t ms)
{
	return fd->dir && fd->next < fd->n && ms >= fd->at_ms[fd->next];
}

/* Writes the frame (a linear B8G8R8A8 buffer) and its frames.txt line; every time that is due by
 * 'ms' is used up, so a late frame is written once. The bytes written, or -1 (the reason printed;
 * the sample goes on). */
static inline long long frame_dump_write(struct frame_dump *fd, const volatile void *buf, unsigned w, unsigned h,
					 unsigned pitch_bytes, uint64_t ms)
{
	while (fd->next < fd->n && ms >= fd->at_ms[fd->next])
		fd->next++;
	const uint64_t len = (uint64_t)pitch_bytes * h;
	char path[4096], file[128];
	snprintf(file, sizeof file, "%s-%06" PRIu64 "ms.bin", fd->name, ms);
	if ((size_t)snprintf(path, sizeof path, "%s/%s", fd->dir, file) >= sizeof path)
		return -1;
	uint8_t *copy = malloc(len);
	if (!copy) {
		printf("[dump] %s: no memory for %" PRIu64 " bytes\n", path, len);
		return -1;
	}
	const volatile uint64_t *s = buf;   /* 8-byte reads: the buffer is VRAM, write-combined */
	uint64_t *d = (uint64_t *)copy;
	for (uint64_t i = 0; i < len / 8; i++)
		d[i] = s[i];
	int f = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	uint64_t done = 0;
	if (f >= 0) {
		while (done < len) {
			ssize_t k = write(f, copy + done, len - done);
			if (k <= 0)
				break;
			done += (uint64_t)k;
		}
		close(f);
	}
	free(copy);
	if (f < 0 || done != len) {
		printf("[dump] %s not written (errno %d, %" PRIu64 " of %" PRIu64 " bytes)\n", path, errno, done, len);
		return -1;
	}
	if ((size_t)snprintf(path, sizeof path, "%s/frames.txt", fd->dir) < sizeof path) {
		f = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
		if (f >= 0) {
			dprintf(f, "%s %u %u linear %u %#" PRIx64 " %" PRIu64 " %" PRIu64 "\n", file, w, h, pitch_bytes / 4,
				(uint64_t)FRAME_DUMP_PF_B8G8R8A8, len, ms);
			close(f);
		}
	}
	fd->written++;
	printf("[dump] %s/%s, %ux%u linear B8G8R8A8, %" PRIu64 " bytes at %" PRIu64 " ms\n", fd->dir, file, w, h, len, ms);
	return (long long)len;
}

#endif /* ARIEL_PHASE3_FRAME_DUMP_H */
