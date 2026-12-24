/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - where a run's time goes, by Ariel function (the ARIEL_CALL timers, process.h).
 *
 * The [run] summary's table: the functions with the most wall-clock time inside them, each with
 * its calls, the average and the longest call. The time is TSC ticks, converted with a rate
 * measured here against CLOCK_MONOTONIC over 20 ms (Zen 2's TSC runs at a constant rate).
 */
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "process.h"

static uint64_t mono_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

/* TSC ticks per nanosecond (measured once) */
static double ticks_per_ns(void)
{
	static double rate;
	if (rate > 0)
		return rate;
	uint64_t n0 = mono_ns(), t0 = __builtin_ia32_rdtsc();
	struct timespec d = { 0, 20000000 };
	while (nanosleep(&d, &d))
		;
	uint64_t n1 = mono_ns(), t1 = __builtin_ia32_rdtsc();
	rate = n1 > n0 ? (double)(t1 - t0) / (double)(n1 - n0) : 1.0;
	return rate;
}

bool ariel_call_time_get(const char *name, uint64_t *n, uint64_t *ns, uint64_t *max_ns)
{
	double r = ticks_per_ns();
	for (struct ariel_call_stat *s = __atomic_load_n(&g_ariel_call_stats, __ATOMIC_ACQUIRE); s; s = s->next)
		if (s->name && !strcmp(s->name, name)) {
			*n = __atomic_load_n(&s->n, __ATOMIC_RELAXED);
			*ns = (uint64_t)(__atomic_load_n(&s->ticks, __ATOMIC_RELAXED) / r);
			*max_ns = (uint64_t)(__atomic_load_n(&s->max, __ATOMIC_RELAXED) / r);
			return true;
		}
	return false;
}

struct row { const char *name; uint64_t n, ticks, max; };

static int by_ticks(const void *a, const void *b)
{
	const struct row *x = a, *y = b;
	return x->ticks < y->ticks ? 1 : x->ticks > y->ticks ? -1 : strcmp(x->name, y->name);
}

void ariel_call_time_report(void)
{
	if (!ariel_call_timed()) {
		printf("[run] time inside Ariel's functions: not measured (ariel-run --profile or ARIEL_CALL_TIME=1)\n");
		return;
	}
	double r = ticks_per_ns();
	unsigned count = 0;
	for (struct ariel_call_stat *s = __atomic_load_n(&g_ariel_call_stats, __ATOMIC_ACQUIRE); s; s = s->next)
		count++;
	struct row *rows = calloc(count ? count : 1, sizeof *rows);
	if (!rows)
		return;
	unsigned k = 0;
	uint64_t all = 0;
	for (struct ariel_call_stat *s = __atomic_load_n(&g_ariel_call_stats, __ATOMIC_ACQUIRE); s && k < count;
	     s = s->next, k++) {
		rows[k] = (struct row){ s->name, __atomic_load_n(&s->n, __ATOMIC_RELAXED),
					__atomic_load_n(&s->ticks, __ATOMIC_RELAXED),
					__atomic_load_n(&s->max, __ATOMIC_RELAXED) };
		all += rows[k].ticks;
	}
	qsort(rows, k, sizeof *rows, by_ticks);
	printf("[run] time inside Ariel's functions (wall clock from call to return, all threads, waits and "
	       "nested calls included): %u function(s), %.3f s in all; the %u with the most:\n", k, all / r / 1e9,
	       k < ARIEL_CALL_TOP ? k : ARIEL_CALL_TOP);
	for (unsigned i = 0; i < k && i < ARIEL_CALL_TOP; i++)
		printf("[run]   %-56s %9" PRIu64 " call(s) %9.3f s, %9.1f us on average, longest %9.3f ms\n",
		       rows[i].name, rows[i].n, rows[i].ticks / r / 1e9,
		       rows[i].n ? rows[i].ticks / r / 1e3 / rows[i].n : 0.0, rows[i].max / r / 1e6);
	free(rows);
}


/* ariel-run --profile: the same table for the interval since the previous call (the first call: since
 * the start); each stat's iv_n / iv_ticks (main_iv_n / main_iv_ticks for the main thread's own
 * figures) remember the values seen here (only this thread writes them). As in the summary, a call
 * is counted when it starts and its time added when it returns: a row's calls are the calls begun
 * in the interval, its time that of the calls that returned in it, so a long call begun earlier
 * shows in the interval it returns in with 0 calls. */
static void interval(const char *prefix, unsigned top, bool main_only)
{
	double r = ticks_per_ns();
	unsigned count = 0;
	for (struct ariel_call_stat *s = __atomic_load_n(&g_ariel_call_stats, __ATOMIC_ACQUIRE); s; s = s->next)
		count++;
	struct row *rows = calloc(count ? count : 1, sizeof *rows);
	if (!rows)
		return;
	unsigned k = 0;
	uint64_t all = 0;
	for (struct ariel_call_stat *s = __atomic_load_n(&g_ariel_call_stats, __ATOMIC_ACQUIRE); s && count;
	     s = s->next, count--) {
		uint64_t *seen_n = main_only ? &s->main_iv_n : &s->iv_n, *seen_t = main_only ? &s->main_iv_ticks : &s->iv_ticks;
		uint64_t n = __atomic_load_n(main_only ? &s->main_n : &s->n, __ATOMIC_RELAXED);
		uint64_t t = __atomic_load_n(main_only ? &s->main_ticks : &s->ticks, __ATOMIC_RELAXED);
		uint64_t dn = n - *seen_n, dt = t - *seen_t;
		*seen_n = n, *seen_t = t;
		if (!dn && !dt)
			continue;
		rows[k++] = (struct row){ s->name, dn, dt, 0 };
		all += dt;
	}
	qsort(rows, k, sizeof *rows, by_ticks);
	printf("%s%s in this interval: %.3f s in all, %u function(s) with calls begun or "
	       "returned (calls: begun in it; time: of the calls that returned in it); the %u with the most:\n",
	       prefix, main_only ? "the main thread's own time inside Ariel's functions" : "time inside Ariel's functions",
	       all / r / 1e9, k, k < top ? k : top);
	for (unsigned i = 0; i < k && i < top; i++)
		if (rows[i].n)
			printf("%s  %-56s %9" PRIu64 " call(s) %9.3f s, %9.1f us on average\n", prefix, rows[i].name,
			       rows[i].n, rows[i].ticks / r / 1e9, rows[i].ticks / r / 1e3 / rows[i].n);
		else
			printf("%s  %-56s %9" PRIu64 " call(s) %9.3f s, of calls begun earlier\n", prefix, rows[i].name,
			       rows[i].n, rows[i].ticks / r / 1e9);
	free(rows);
}

void ariel_call_time_interval(const char *prefix, unsigned top)
{
	interval(prefix, top, false);
}

void ariel_call_time_interval_main(const char *prefix, unsigned top)
{
	if (__atomic_load_n(&g_ariel_call_main_tp, __ATOMIC_RELAXED))
		interval(prefix, top, true);
}
