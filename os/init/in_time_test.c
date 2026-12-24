/* SPDX-License-Identifier: MIT */
/*
 * ArielOS - os/init/in_time.h on the PC: calls that return, one that never does, and the deadline of them together. The call
 * that never returns ignores every signal but SIGKILL (a child of the shutdown is never sent one).
 *
 *   cc -o in_time_test os/init/in_time_test.c && ./in_time_test
 *
 * Control: the same waited for with no deadline of its own (waitpid without WNOHANG, as umount(2) in PID 1 was) is still
 * waiting when an alarm ends it. Exit 0: every check as expected.
 */
#include <signal.h>
#include <stdio.h>
#include "in_time.h"

static int quick(const void *a) { return *(const int *)a; }
static int never(const void *a)
{
	(void)a;
	for (;;)
		pause();
	return 0;
}
static int bad;
static void ck(int ok, const char *what)
{
	printf("[%s] %s\n", ok ? "ok" : "bad", what);
	bad += !ok;
}

int main(void)
{
	static const int zero = 0, busy = 16;
	struct in_time j[3];
	int64_t t = in_time_ms();
	in_time_start(&j[0], quick, &zero);
	in_time_start(&j[1], quick, &busy);
	ck(in_time_wait(j, 2, 2000) == 0 && j[0].rc == 0 && j[1].rc == 16, "two calls that return: their codes (0, an errno)");
	ck(in_time_ms() - t < 1000, "waited for no longer than they take");
	t = in_time_ms();
	in_time_start(&j[0], never, NULL);
	in_time_start(&j[1], quick, &zero);
	in_time_start(&j[2], never, NULL);
	const pid_t left = j[0].pid, left2 = j[2].pid;
	const unsigned n = in_time_wait(j, 3, 400);
	const int64_t took = in_time_ms() - t;
	ck(n == 2 && j[0].rc == IN_TIME_STUCK && j[1].rc == 0 && j[2].rc == IN_TIME_STUCK, "two that never return, one that does: which ones");
	ck(took >= 400 && took < 900, "together they cost one deadline");
	/* the control, in a child that an alarm ends */
	const pid_t c = fork();
	if (!c) {
		alarm(1);
		struct in_time k;
		in_time_start(&k, never, NULL);
		waitpid(k.pid, NULL, 0);
		_exit(0);
	}
	int st = 0;
	waitpid(c, &st, 0);
	ck(WIFSIGNALED(st) && WTERMSIG(st) == SIGALRM, "control: waited for with no deadline, it never ends");
	kill(left, SIGKILL);
	kill(left2, SIGKILL);
	printf("in_time_test: %d bad\n", bad);
	return bad != 0;
}
