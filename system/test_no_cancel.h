// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the cancellation hooks of libs/pthread_thread.c (process.h) for a test that does
 * not link it: no thread there is a PS5 thread, so no cancel is ever pending (the calls on a thread
 * Ariel did not start, as pthread_thread.c answers them), and no handle names a live thread. Included
 * once, by the test's main file.
 */
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

struct ariel_wait;
bool ariel_cancel_wait_begin(struct ariel_wait *w) { (void)w; return false; }
bool ariel_cancel_wait_end(struct ariel_wait *w) { (void)w; return false; }
struct ps5_thread;
bool ariel_thread_is_live(struct ps5_thread *t) { (void)t; return false; }
void ariel_cancel_check(const char *point) { (void)point; }
void ariel_cancel_exit(const char *point)
{
	printf("[bad] a cancel acted on in %s without a PS5 thread\n", point);
	fflush(stdout);
	_exit(1);
}
void ariel_cancel_sleep(uint64_t ns, const char *point)
{
	(void)point;
	struct timespec d = { (time_t)(ns / 1000000000ull), (long)(ns % 1000000000ull) };
	while (clock_nanosleep(CLOCK_MONOTONIC, 0, &d, &d) == EINTR)
		;
}
