/* SPDX-License-Identifier: MIT */
/*
 * PID 1's reading of the launcher log's pipe while ariel-logd is not running
 * (sdk/PROPOSAL-launcher-log.md; os/init/init.c step 4b). In a header of its own so the offline
 * test (os/logd/test_logd.c, check d) runs this very code as its stand-in for PID 1.
 *
 * What is in the pipe, at most 16 reads of 64 KiB per call (fd non-blocking), appended to path
 * with ariel-logd's rotation: a block that would take the file past `rotate` bytes starts a new
 * one, the old renamed to path1 (rename(2) replaces the older one); so each file stays at most
 * `rotate` and ariel-logd, back, appends after it. A failed open or write drops the block and
 * counts it in *dropped; the count goes into the file as one "[log] N bytes lost" line once a
 * write works again. Never blocks on the pipe; the file is a tmpfs write.
 */
#ifndef ARIEL_LOG_DRAIN_H
#define ARIEL_LOG_DRAIN_H

#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static void log_drain(int fd, const char *path, const char *path1, off_t rotate, unsigned long long *dropped)
{
	static char buf[65536];
	int f = -1;
	off_t size = 0;
	struct stat st;
	ssize_t r;
	for (int i = 0; i < 16 && (r = read(fd, buf, sizeof(buf))) > 0; i++) {
		if (f < 0) {
			f = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
			size = f >= 0 && fstat(f, &st) == 0 ? st.st_size : 0;
		}
		if (f >= 0 && rotate && size > 0 && size + r > rotate) {
			close(f);
			rename(path, path1);
			f = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644);
			size = 0;
		}
		if (f >= 0 && *dropped) {
			char line[160];
			int n = snprintf(line, sizeof(line), "\n[log] %llu bytes lost (PID 1 could not write %.100s)\n",
			                 *dropped, path);
			if (n > 0 && write(f, line, (size_t)n) == n) {
				size += n;
				*dropped = 0;
			}
		}
		ssize_t w = f >= 0 ? write(f, buf, (size_t)r) : -1;
		if (w > 0)
			size += w;
		if (w < r)
			*dropped += (unsigned long long)(r - (w > 0 ? w : 0));
	}
	if (f >= 0)
		close(f);
}

#endif
