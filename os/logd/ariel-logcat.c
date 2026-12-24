/* SPDX-License-Identifier: MIT */
/*
 * ariel-logcat: the launcher log as ariel-logd serves it, to stdout until the end
 * (sdk/PROPOSAL-launcher-log.md 3A). The PC runs it over SSH (`ariel log`, tools/ariel.py).
 * In C because busybox sh has no way to connect to a Unix socket of its own, and the image uses
 * Buildroot's default busybox configuration (os/br2-external/configs/arielos_defconfig sets no
 * fragment), whose nc was not checked for a Unix-socket option: a few lines of libc rest on
 * nothing unchecked.
 *
 * Usage: ariel-logcat [SOCKET]   (default /run/ariel/log.sock)
 * Exit: 0 the server closed the stream, 1 no server or a read / write error, 2 usage.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "/run/ariel/log.sock";
	struct sockaddr_un a = { .sun_family = AF_UNIX };
	if (argc > 2 || strlen(path) >= sizeof(a.sun_path)) {
		fprintf(stderr, "usage: ariel-logcat [SOCKET]\n");
		return 2;
	}
	strcpy(a.sun_path, path);
	int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (s < 0 || connect(s, (struct sockaddr *)&a, sizeof(a))) {
		fprintf(stderr, "ariel-logcat: %s: %s (is ariel-logd running?)\n", path, strerror(errno));
		return 1;
	}
	static char buf[64 * 1024];
	for (;;) {
		ssize_t r = read(s, buf, sizeof(buf));
		if (r == 0)
			return 0;
		if (r < 0) {
			if (errno == EINTR)
				continue;
			fprintf(stderr, "ariel-logcat: read: %s\n", strerror(errno));
			return 1;
		}
		for (ssize_t off = 0; off < r;) {
			ssize_t w = write(1, buf + off, (size_t)(r - off));
			if (w < 0 && errno == EINTR)
				continue;
			if (w <= 0)
				return 1;       /* stdout gone (the SSH session ended): nothing left to do */
			off += w;
		}
	}
}
