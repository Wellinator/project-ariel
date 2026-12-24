// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of the ARIEL_CALL timers and log cap (libs/process.h) and their
 * report (libs/call_time.c). Run by `make -C system check`. Exit 0 = every expectation held and
 * the controls failed as they must.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %lld, want %lld\n", what, got, want);
		g_bad++;
	}
}
static void expect_in(const char *what, unsigned long long got, unsigned long long lo, unsigned long long hi)
{
	g_checks++;
	if (got < lo || got > hi) {
		printf("[bad] %s: got %llu, want %llu to %llu\n", what, got, lo, hi);
		g_bad++;
	}
}

static void sleep_ms(long ms)
{
	struct timespec d = { ms / 1000, (ms % 1000) * 1000000 };
	while (nanosleep(&d, &d))
		;
}

/* the delay injected inside a call */
#define SLOW_MS 20
static void slow_call(int i)
{
	ARIEL_CALL("%d", i);
	sleep_ms(SLOW_MS);
}
static void fast_call(int i)
{
	ARIEL_CALL("%d", i);
	(void)i;
}
static void hot_call(int i)
{
	ARIEL_CALL_HOT("%d", i);
	(void)i;
}
static void threaded_call(void)
{
	ARIEL_CALL_HOT("");
}
/* a call long enough to span two of ariel_call_time_interval's intervals */
#define SPAN_MS 200
static void span_call(void)
{
	ARIEL_CALL("");
	sleep_ms(SPAN_MS);
}
static void *span_thread(void *arg)
{
	(void)arg;
	span_call();
	return NULL;
}

/* nested calls on the main thread: the innermost function seen inside each, and after the inner
 * one returned */
static const struct ariel_call_stat *g_cur_outer, *g_cur_inner, *g_cur_back;
static __attribute__((noinline)) void inner_call(void)
{
	ARIEL_CALL("");
	g_cur_inner = g_ariel_call_main_cur;
}
static __attribute__((noinline)) void outer_call(void)
{
	ARIEL_CALL("");
	g_cur_outer = g_ariel_call_main_cur;
	inner_call();
	g_cur_back = g_ariel_call_main_cur;
}

static void *worker(void *arg)
{
	for (int i = 0; i < 1000; i++)
		threaded_call();
	return arg;
}

/* the lines a block of calls writes to stdout, counted by prefix */
static unsigned g_lines, g_capped;
static void count_lines(const char *path, const char *call, const char *cap)
{
	FILE *f = fopen(path, "r");
	char line[256];
	g_lines = g_capped = 0;
	while (f && fgets(line, sizeof line, f)) {
		if (!strncmp(line, call, strlen(call)))
			g_lines++;
		if (strstr(line, cap))
			g_capped++;
	}
	if (f)
		fclose(f);
}


/* ariel_call_time_interval's text, captured from stdout: its header's function count, its rows, and
 * one function's calls and seconds in the interval (-1: no row) */
#define IV_PREFIX "[iv] "
static char g_iv[8192];
static unsigned g_iv_funcs, g_iv_rows;
static void interval_of(void (*fn)(const char *prefix, unsigned top))
{
	char path[] = "/tmp/test_call_time_iv.XXXXXX";
	int fd = mkstemp(path);
	fflush(stdout);
	int saved = dup(1);
	dup2(fd, 1);
	fn(IV_PREFIX, 10);
	fflush(stdout);
	dup2(saved, 1);
	close(saved);
	lseek(fd, 0, SEEK_SET);
	ssize_t r = read(fd, g_iv, sizeof g_iv - 1);
	g_iv[r > 0 ? r : 0] = 0;
	close(fd);
	unlink(path);
	g_iv_funcs = ~0u, g_iv_rows = 0;
	const char *h = strstr(g_iv, " s in all, ");
	if (h)
		sscanf(h + strlen(" s in all, "), "%u function(s) with calls", &g_iv_funcs);
	for (const char *l = g_iv; *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : l + strlen(l))
		if (!strncmp(l, IV_PREFIX "  ", strlen(IV_PREFIX "  ")))
			g_iv_rows++;
}
static void interval(void)
{
	interval_of(ariel_call_time_interval);
}
static void interval_main(void)
{
	interval_of(ariel_call_time_interval_main);
}
static long long iv_calls(const char *name, double *sec)
{
	for (const char *l = g_iv; *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : l + strlen(l)) {
		char got[64];
		unsigned long long n;
		double s;
		if (!strncmp(l, IV_PREFIX "  ", strlen(IV_PREFIX "  ")) &&
		    sscanf(l + strlen(IV_PREFIX "  "), "%63s %llu call(s) %lf s", got, &n, &s) == 3 && !strcmp(got, name)) {
			if (sec)
				*sec = s;
			return (long long)n;
		}
	}
	return -1;
}
static struct ariel_call_stat *stat_of(const char *name)
{
	for (struct ariel_call_stat *s = g_ariel_call_stats; s; s = s->next)
		if (!strcmp(s->name, name))
			return s;
	return NULL;
}

/* the timing off (the default): a hot function and a plain one called past their caps */
static void off_hot_call(int i)
{
	ARIEL_CALL_HOT("%d", i);
}
static void off_call(int i)
{
	ARIEL_CALL("%d", i);
}

int main(void)
{
	uint64_t n, ns, max;

	/* the timing off, the default (g_ariel_call_timing 0): the first calls are still logged, then a
	 * call writes nothing shared: the count stops one past the cap, no time, no calls' total.
	 * Control (make check): test_call_time_m1, every call counted and timed as before, fails */
	expect("off: the timing is off by default", g_ariel_call_timing, 0);
	char opath[] = "/tmp/test_call_time.XXXXXX";
	int ofd = mkstemp(opath);
	fflush(stdout);
	int osaved = dup(1);
	dup2(ofd, 1);
	for (int i = 0; i < 1000; i++)
		off_hot_call(i);
	for (int i = 0; i < 300; i++)
		off_call(i);
	fflush(stdout);
	dup2(osaved, 1);
	close(osaved);
	close(ofd);
	count_lines(opath, "[call] off_hot_call(", "off_hot_call: ");
	expect("off: hot, 4 lines logged", g_lines, ARIEL_HOT_LOGGED);
	count_lines(opath, "[call] off_call(", "off_call: 256 calls logged, the rest only counted");
	expect("off: plain, 256 lines logged", g_lines, ARIEL_CALL_LOGGED);
	expect("off: plain, one notice of the cap", g_capped, 1);
	unlink(opath);
	expect("off: hot, found", ariel_call_time_get("off_hot_call", &n, &ns, &max), 1);
	expect("off: hot, the count stopped one past the cap", (long long)n, ARIEL_HOT_LOGGED + 1);
	expect("off: hot, no time", (long long)ns, 0);
	expect("off: plain, found", ariel_call_time_get("off_call", &n, &ns, &max), 1);
	expect("off: plain, the count stopped one past the cap", (long long)n, ARIEL_CALL_LOGGED + 1);
	expect("off: plain, no time", (long long)ns, 0);
	expect("off: no calls' total", g_ariel.calls, 0);
	__atomic_store_n(&g_ariel_call_timing, 1, __ATOMIC_RELAXED);   /* the rest: the timing on */

	expect("no figures before the first call", ariel_call_time_get("slow_call", &n, &ns, &max), 0);

	/* the injected delay: 3 calls of 20 ms each; nanosleep never returns early, so 60 ms is a floor;
	 * the ceiling (300 ms) is the container's scheduling, not a precision claim */
	for (int i = 0; i < 3; i++)
		slow_call(i);
	expect("slow: found", ariel_call_time_get("slow_call", &n, &ns, &max), 1);
	expect("slow: 3 calls", (long long)n, 3);
	expect_in("slow: total ns (3 x 20 ms)", ns, 3ull * SLOW_MS * 1000000 * 99 / 100, 300000000ull);
	expect_in("slow: longest ns (20 ms)", max, SLOW_MS * 1000000ull * 99 / 100, 100000000ull);

	/* the log cap: 300 calls of a plain ARIEL_CALL write 256 lines and one notice; 10 hot calls
	 * write 4 and no notice */
	char path[] = "/tmp/test_call_time.XXXXXX";
	int fd = mkstemp(path);
	fflush(stdout);
	int saved = dup(1);
	dup2(fd, 1);
	for (int i = 0; i < 300; i++)
		fast_call(i);
	for (int i = 0; i < 10; i++)
		hot_call(i);
	fflush(stdout);
	dup2(saved, 1);
	close(saved);
	close(fd);
	count_lines(path, "[call] fast_call(", "fast_call: 256 calls logged, the rest only counted");
	expect("fast: 256 lines logged", g_lines, ARIEL_CALL_LOGGED);
	expect("fast: one notice of the cap", g_capped, 1);
	count_lines(path, "[call] hot_call(", "hot_call: ");
	expect("hot: 4 lines logged", g_lines, ARIEL_HOT_LOGGED);
	expect("hot: no notice", g_capped, 0);
	unlink(path);
	expect("fast: found", ariel_call_time_get("fast_call", &n, &ns, &max), 1);
	expect("fast: 300 calls counted", (long long)n, 300);
	expect("calls into Ariel counted", g_ariel.calls, 3 + 300 + 10);

	/* control (must fail): a delay between two calls, outside them, is not counted in either */
	uint64_t before = 0, n0;
	ariel_call_time_get("fast_call", &n0, &before, &max);
	fast_call(0);
	sleep_ms(30);
	fast_call(1);
	ariel_call_time_get("fast_call", &n, &ns, &max);
	g_checks++;
	if (ns - before >= 30000000ull) {
		printf("[bad] control: the 30 ms between two calls was counted inside them (%llu ns)\n",
		       (unsigned long long)(ns - before));
		g_bad++;
	} else {
		printf("[calltime] control (must fail): the 30 ms between two calls inside them: not seen (%llu ns)\n",
		       (unsigned long long)(ns - before));
	}

	/* control (must fail): the injected delay is the slow function's, never the fast one's */
	g_checks++;
	if (ns >= SLOW_MS * 1000000ull) {
		printf("[bad] control: the fast function holds %llu ns\n", (unsigned long long)ns);
		g_bad++;
	} else {
		printf("[calltime] control (must fail): the slow calls' time in the fast function: not seen\n");
	}

	/* four threads at once: every call counted (the counters are atomic) */
	pthread_t t[4];
	for (int i = 0; i < 4; i++)
		pthread_create(&t[i], NULL, worker, NULL);
	for (int i = 0; i < 4; i++)
		pthread_join(t[i], NULL);
	ariel_call_time_get("threaded_call", &n, &ns, &max);
	expect("4 threads x 1000 calls", (long long)n, 4000);


	/* ariel_call_time_interval: the first interval shows every call made so far (slow 3, fast 302,
	 * hot 10, threaded 4000, and the timing-off checks' two functions, counted to one past their
	 * caps), the slow calls' 60 ms included */
	double sec = 0;
	interval();
	expect("interval 1: 6 functions with calls", g_iv_funcs, 6);
	expect("interval 1: 6 rows", g_iv_rows, 6);
	expect("interval 1: slow 3 calls", iv_calls("slow_call", &sec), 3);
	expect_in("interval 1: slow ms (3 x 20 ms)", (unsigned long long)(sec * 1000 + 0.5), 3 * SLOW_MS - 1, 300);
	expect("interval 1: fast 302 calls", iv_calls("fast_call", NULL), 302);
	expect("interval 1: hot 10 calls", iv_calls("hot_call", NULL), 10);
	expect("interval 1: threaded 4000 calls", iv_calls("threaded_call", NULL), 4000);
	/* a second interval with no call: no function row */
	interval();
	expect("interval 2: no function with calls", g_iv_funcs, 0);
	expect("interval 2: no rows", g_iv_rows, 0);
	/* new calls: only their delta */
	for (int i = 0; i < 5; i++)
		fast_call(i);
	interval();
	expect("interval 3: 1 function with calls", g_iv_funcs, 1);
	expect("interval 3: fast 5 calls (the delta)", iv_calls("fast_call", NULL), 5);
	expect("interval 3: slow not shown", iv_calls("slow_call", NULL), -1);
	interval();
	expect("interval 4: nothing new", g_iv_rows, 0);

	/* control (must fail): the remembered values planted back to zero (as if never updated) must
	 * show again in a quiet interval, and the delta checks must see the totals instead */
	for (struct ariel_call_stat *s = g_ariel_call_stats; s; s = s->next)
		s->iv_n = s->iv_ticks = 0;
	interval();
	g_checks++;
	if (g_iv_rows == 0 || iv_calls("fast_call", NULL) == 5) {
		printf("[bad] control: values not remembered, yet %u rows and fast %lld calls\n", g_iv_rows,
		       iv_calls("fast_call", NULL));
		g_bad++;
	} else {
		printf("[calltime] control (must fail): interval values not remembered: seen (%u rows, fast %lld calls, "
		       "not 5)\n", g_iv_rows, iv_calls("fast_call", NULL));
	}
	/* a call that spans two intervals: begun in one (1 call, no time yet), returned in the next
	 * (0 calls, its time) */
	interval();
	pthread_t sp;
	pthread_create(&sp, NULL, span_thread, NULL);
	sleep_ms(SPAN_MS / 4);
	interval();
	sec = -1;
	expect("span begun: 1 call", iv_calls("span_call", &sec), 1);
	expect("span begun: no time yet", (long long)(sec * 1000 + 0.5), 0);
	pthread_join(sp, NULL);
	interval();
	sec = -1;
	expect("span returned: 0 calls", iv_calls("span_call", &sec), 0);
	expect_in("span returned: its time (ms)", (unsigned long long)(sec * 1000 + 0.5), SPAN_MS - 1, SPAN_MS + 200);
	/* control (must fail): the returned call's time dropped as the first version did (remembered
	 * without a row): the check above must not find its time */
	pthread_create(&sp, NULL, span_thread, NULL);
	sleep_ms(SPAN_MS / 4);
	interval();
	pthread_join(sp, NULL);
	struct ariel_call_stat *ss = stat_of("span_call");
	if (ss)
		ss->iv_n = ss->n, ss->iv_ticks = ss->ticks;
	interval();
	sec = -1;
	long long seen = iv_calls("span_call", &sec);
	g_checks++;
	if (!ss || (seen == 0 && sec * 1000 + 0.5 >= SPAN_MS - 1)) {
		printf("[bad] control: a dropped spanning call's time still found\n");
		g_bad++;
	} else {
		printf("[calltime] control (must fail): a spanning call's time dropped: seen (row %lld)\n", seen);
	}

	/* the main thread's own figures (ariel-run --profile, g_ariel_call_main_tp): off by default,
	 * nothing counted apart and no table */
	struct ariel_call_stat *fs = stat_of("fast_call");
	expect("main off: fast_call has no main calls", fs ? (long long)fs->main_n : -1, 0);
	expect("main off: no innermost call", g_ariel_call_main_cur == NULL, 1);
	interval_main();
	expect("main off: no table", g_iv_funcs == ~0u && g_iv_rows == 0, 1);
	/* on, this thread the main one: its calls alone, not the workers' */
	__atomic_store_n(&g_ariel_call_main_tp, __builtin_thread_pointer(), __ATOMIC_RELAXED);
	interval_main();
	expect("main on, before any call: no rows", g_iv_rows, 0);
	interval();
	for (int i = 0; i < 7; i++)
		fast_call(i);
	for (int i = 0; i < 2; i++)
		slow_call(i);
	for (int i = 0; i < 4; i++)
		pthread_create(&t[i], NULL, worker, NULL);
	for (int i = 0; i < 4; i++)
		pthread_join(t[i], NULL);
	interval_main();
	expect("main: 2 functions", g_iv_funcs, 2);
	expect("main: fast 7 calls", iv_calls("fast_call", NULL), 7);
	sec = 0;
	expect("main: slow 2 calls", iv_calls("slow_call", &sec), 2);
	expect_in("main: slow ms (2 x 20 ms)", (unsigned long long)(sec * 1000 + 0.5), 2 * SLOW_MS - 1, 300);
	expect("main: the workers' calls not counted", iv_calls("threaded_call", NULL), -1);
	interval();
	expect("all threads: the workers' 4000 calls", iv_calls("threaded_call", NULL), 4000);
	expect("all threads: fast 7 calls", iv_calls("fast_call", NULL), 7);
	interval_main();
	expect("main: a quiet interval, no rows", g_iv_rows, 0);
	/* control (must fail): the workers' calls planted as the main thread's (a version that counts
	 * every thread) must show in the main table, so the check above sees that defect */
	struct ariel_call_stat *ts = stat_of("threaded_call");
	if (ts)
		ts->main_n += 4000;
	interval_main();
	g_checks++;
	if (iv_calls("threaded_call", NULL) == -1) {
		printf("[bad] control: the workers' calls planted as the main thread's not seen\n");
		g_bad++;
	} else {
		printf("[calltime] control (must fail): the workers' calls counted as the main thread's: seen (%lld)\n",
		       iv_calls("threaded_call", NULL));
	}
	/* the innermost call: nested calls set it and restore the outer one at each return */
	outer_call();
	expect("main: inside outer, outer is the innermost", g_cur_outer == stat_of("outer_call"), 1);
	expect("main: inside inner, inner is the innermost", g_cur_inner == stat_of("inner_call"), 1);
	expect("main: inner returned, outer again", g_cur_back == stat_of("outer_call"), 1);
	expect("main: both returned, none", g_ariel_call_main_cur == NULL, 1);
	/* off again: no more main counts */
	__atomic_store_n(&g_ariel_call_main_tp, NULL, __ATOMIC_RELAXED);
	uint64_t mn = fs ? fs->main_n : 0;
	fast_call(0);
	expect("main off again: fast_call's main count unchanged", fs ? (long long)(fs->main_n - mn) : -1, 0);

	ariel_call_time_report();
	printf("[calltime] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
