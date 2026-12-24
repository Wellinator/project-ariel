// SPDX-License-Identifier: MIT
/* copy_test.sh's fsync counter (LD_PRELOAD): every fsync and fdatasync the program makes is
 * appended to the file named by FSYNC_COUNT_LOG, one line each, "file" for a regular file and
 * "dir" for anything else, then passed on. sdk/PROPOSAL-title-copy.md Amendment 1, C1A: the copy
 * fsyncs no file, only folders (a drive's staging folder, the target's folder after a move). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void note(int fd)
{
	const char *path = getenv("FSYNC_COUNT_LOG");
	struct stat st;
	if (!path || fstat(fd, &st))
		return;
	const int out = open(path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0644);
	if (out < 0)
		return;
	const char *what = S_ISREG(st.st_mode) ? "file" : "dir";
	if (write(out, what, strlen(what)) < 0 || write(out, "\n", 1) < 0) {
		/* a lost line shows as a count that differs */
	}
	close(out);
}

int fsync(int fd)
{
	static int (*real)(int);
	if (!real)
		real = (int (*)(int))dlsym(RTLD_NEXT, "fsync");
	note(fd);
	return real(fd);
}

int fdatasync(int fd)
{
	static int (*real)(int);
	if (!real)
		real = (int (*)(int))dlsym(RTLD_NEXT, "fdatasync");
	note(fd);
	return real(fd);
}
