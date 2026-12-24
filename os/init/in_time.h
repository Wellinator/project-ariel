/* SPDX-License-Identifier: MIT */
/*
 * ArielOS - a call that may never return, made by a child of PID 1 so that PID 1 goes on. Used by os/init/init.c's
 * shutdown and tested by os/init/in_time_test.c.
 *
 * A drive that stopped answering holds every call on it (umount(2), sync(2), the kernel's own device shutdown) in state D,
 * which SIGKILL does not end. The child waits there; PID 1 waits for the child until its deadline and then leaves it.
 */
#ifndef ARIEL_INIT_IN_TIME_H
#define ARIEL_INIT_IN_TIME_H

#include <stdint.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define IN_TIME_STUCK (-1)      /* it had not returned at the deadline */

struct in_time {
	pid_t pid;              /* 0: ended */
	int rc;                 /* f's return, 0..255; IN_TIME_STUCK until it ends */
};

static inline int64_t in_time_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* f(arg) in a child. No fork: it is called here (as before this file: it may not return). */
static inline void in_time_start(struct in_time *j, int (*f)(const void *), const void *arg)
{
	j->rc = IN_TIME_STUCK;
	j->pid = fork();
	if (j->pid == 0)
		_exit(f(arg) & 255);
	if (j->pid < 0) {
		j->pid = 0;
		j->rc = f(arg);
	}
}

/* The jobs waited for together, at most ms; the count that did not end (their rc IN_TIME_STUCK). */
static inline unsigned in_time_wait(struct in_time *j, unsigned n, int ms)
{
	const int64_t end = in_time_ms() + ms;
	for (;;) {
		unsigned left = 0;
		for (unsigned i = 0; i < n; i++) {
			int st = 0;
			if (j[i].pid && waitpid(j[i].pid, &st, WNOHANG) == j[i].pid) {
				j[i].pid = 0;
				j[i].rc = WIFEXITED(st) ? WEXITSTATUS(st) : 255;
			}
			left += j[i].pid != 0;
		}
		if (!left || in_time_ms() >= end)
			return left;
		nanosleep(&(struct timespec){ 0, 10000000 }, NULL);
	}
}

#endif
