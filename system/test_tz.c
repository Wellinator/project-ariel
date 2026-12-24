// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/kernel_tz.c (research/clean-room/kernel_tz.md,
 * sceKernelConvertLocaltimeToUtc / sceKernelConvertUtcToLocaltime) in POSIX TZ zones, which glibc
 * reads without tzdata. Run by `make -C system check`. Exit 0 = every expectation held and every
 * control failed as it must.
 *
 * Expected values by hand: EST5EDT,M3.2.0,M11.1.0 is UTC-5 standard, UTC-4 from the second Sunday
 * of March 02:00 to the first Sunday of November 02:00. 2026-01-15 12:00:00 UTC = 1768478400;
 * 2026-07-15 12:00:00 UTC = 1784116800; 2025-11-02 06:00 UTC = 1762063200 (summer time ended);
 * 2026-03-08 07:00 UTC = 1772953200 (it began); 2026-11-01 06:00 UTC = 1793512800 (it ended).
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_status(const char *msg) { printf("%s", msg); }
void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	_exit(7);
}

struct timesec { int64_t t; uint32_t west_sec; uint32_t dst_sec; };
int sceKernelConvertLocaltimeToUtc(int64_t local, int64_t reserved, int64_t *utc, struct timesec *tz, int32_t *dst);
int sceKernelConvertUtcToLocaltime(int64_t utc, int64_t *local, struct timesec *tz, int32_t *dst);
int sceKernelUuidCreate(uint32_t *uuid);
int ariel_getpid(void);
void ariel_exit(int code);
/* fix A (research/teardown-freeze.md): the stop's settle, trap.c's, reached by the library through a
 * weak reference; a stand-in that counts its calls in memory shared with the forked children */
static volatile unsigned *g_settled;
void ariel_stop_settle(void)
{
	if (g_settled)
		(*g_settled)++;
}

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %lld, want %lld\n", what, got, want);
		g_bad++;
	}
}

static uint64_t now_ns(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

int main(void)
{
	const int64_t jan = 1768478400, jul = 1784116800;
	setenv("TZ", "EST5EDT,M3.2.0,M11.1.0", 1);
	int64_t v = 0;
	struct timesec ts;
	int32_t dst = -1;

	/* winter: UTC-5, no daylight in effect. The block's time is the latest transition of the zone
	 * that is not after the instant (decision T1, console note); the last argument the amount of the zone's
	 * most recent daylight period, 3600, in both calls (decision T2) */
	const int64_t fall25 = 1762063200, spring26 = 1772953200, fall26 = 1793512800;
	expect("utc->local, January", (sceKernelConvertUtcToLocaltime(jan, &v, &ts, &dst), v), jan - 5 * 3600);
	expect("  standard offset east-positive", (int32_t)ts.west_sec, -5 * 3600);
	expect("  daylight in effect 0", ts.dst_sec, 0);
	expect("  dst out = the latest daylight amount", dst, 3600);
	expect("  t = the last transition", ts.t, fall25);
	expect("local->utc, January", (sceKernelConvertLocaltimeToUtc(jan - 5 * 3600, 0, &v, &ts, &dst), v), jan);
	expect("  dst out = the zone's amount", dst, 3600);
	expect("  t = the last transition, local->utc", ts.t, fall25);

	/* summer: UTC-4 */
	expect("utc->local, July", (sceKernelConvertUtcToLocaltime(jul, &v, &ts, &dst), v), jul - 4 * 3600);
	expect("  daylight in effect", ts.dst_sec, 3600);
	expect("  standard offset unchanged", (int32_t)ts.west_sec, -5 * 3600);
	expect("  t = the July block's transition", ts.t, spring26);
	expect("local->utc, July", (sceKernelConvertLocaltimeToUtc(jul - 4 * 3600, 0, &v, NULL, &dst), v), jul);

	/* decision T3, RFC 5545 section 3.3.5. A skipped local time, 2026-03-08 02:30, is read with the
	 * offset before the gap (EST): 07:30 UTC, which is 03:30 EDT */
	const int64_t mar8 = spring26 - 7 * 3600, nov1 = fall26 - 6 * 3600;   /* the days' 00:00 UTC */
	expect("skipped 02:30 -> 07:30 UTC", (sceKernelConvertLocaltimeToUtc(mar8 + 9000, 0, &v, &ts, NULL), v),
	       mar8 + 27000);
	expect("  its block: daylight in effect", ts.dst_sec, 3600);
	/* a repeated local time, 2026-11-01 01:30, is its first occurrence (EDT): 05:30 UTC */
	expect("repeated 01:30 -> 05:30 UTC", (sceKernelConvertLocaltimeToUtc(nov1 + 5400, 0, &v, &ts, NULL), v),
	       nov1 + 19800);

	/* a round trip every 6 hours over a year: both directions agree except at 2026-11-01 06:00 UTC
	 * (1793512800), 01:00 EST, an hour that local time shows twice; LocaltimeToUtc reads it as its
	 * first occurrence (EDT), an hour earlier (RFC 5545 section 3.3.5, decision T3) */
	int bad_trips = 0;
	int64_t bad_at = 0, bad_u = 0;
	for (int64_t t = jan; t < jan + 366 * 86400; t += 6 * 3600) {
		int64_t l, u;
		sceKernelConvertUtcToLocaltime(t, &l, NULL, NULL);
		sceKernelConvertLocaltimeToUtc(l, 0, &u, NULL, NULL);
		if (u != t)
			bad_trips++, bad_at = t, bad_u = u;
	}
	expect("round trips UTC -> local -> UTC: one miss", bad_trips, 1);
	expect("  at the repeated hour", bad_at, 1793512800);
	expect("  read as its first occurrence", bad_at - bad_u, 3600);

	/* null outputs skipped */
	expect("all outputs null", sceKernelConvertLocaltimeToUtc(jan, 0, NULL, NULL, NULL), 0);

	/* UTC itself: no offset, no daylight anywhere */
	setenv("TZ", "UTC0", 1);
	expect("UTC zone: local = utc", (sceKernelConvertUtcToLocaltime(jul, &v, NULL, &dst), v), jul);
	expect("UTC zone: no daylight amount", (sceKernelConvertLocaltimeToUtc(jul, 0, &v, NULL, &dst), dst), 0);
	ts.t = -1;
	expect("UTC zone: no transition, t 0", (sceKernelConvertUtcToLocaltime(jul, &v, &ts, NULL), ts.t), 0);

	/* the cost (spec 2.2: title A calls LocaltimeToUtc about 34,000 times in 45 s; the old code
	 * cost 145 us a call on the board). Measured, not judged: the first call in a new zone (its
	 * spans searched), then 34,000 calls over one local day against as many host localtime_r */
	setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
	uint64_t t0 = now_ns();
	sceKernelConvertLocaltimeToUtc(jan, 0, &v, &ts, &dst);
	uint64_t first = now_ns() - t0;
	enum { CALLS = 34000 };
	volatile int64_t sink = 0;
	t0 = now_ns();
	for (int i = 0; i < CALLS; i++) {
		sceKernelConvertLocaltimeToUtc(jan + (i * 7919) % 86400, 0, &v, &ts, &dst);
		sink += v;
	}
	uint64_t ours = now_ns() - t0;
	t0 = now_ns();
	for (int i = 0; i < CALLS; i++) {
		time_t tt = (time_t)(jan + (i * 7919) % 86400);
		struct tm tm;
		localtime_r(&tt, &tm);
		sink += tm.tm_gmtoff;
	}
	uint64_t host = now_ns() - t0;
	printf("[tz] cost: first call in a new zone %llu us; %d calls %llu ns each (host localtime_r %llu ns)\n",
	       (unsigned long long)(first / 1000), CALLS, (unsigned long long)(ours / CALLS),
	       (unsigned long long)(host / CALLS));
	(void)sink;

	/* sceKernelUuidCreate (libs/kernel_process.c): version 4 and the variant bits, two calls differ */
	uint32_t u1[4] = { 0 }, u2[4] = { 0 };
	expect("uuid null EINVAL", sceKernelUuidCreate(NULL), (int)0x80020016u);
	expect("uuid 1", sceKernelUuidCreate(u1), 0);
	expect("uuid 2", sceKernelUuidCreate(u2), 0);
	expect("uuid version 4 (word 1 top nibble)", (u1[1] >> 28) == 4 && (u2[1] >> 28) == 4, 1);
	expect("uuid variant 10 (word 2 low byte top bits)", (u1[2] & 0xc0) == 0x80 && (u2[2] & 0xc0) == 0x80, 1);
	expect("two uuids differ", memcmp(u1, u2, sizeof u1) != 0, 1);
	expect("getpid is the process id", ariel_getpid(), getpid());

	/* control: the July conversion expected with the winter offset must fail */
	int before = g_bad;
	printf("[tz] control (must fail):\n");
	setenv("TZ", "EST5EDT,M3.2.0,M11.1.0", 1);
	expect("control: July at UTC-5", (sceKernelConvertUtcToLocaltime(jul, &v, NULL, NULL), v), jul - 5 * 3600);
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[tz] control failed as it must\n");
	} else {
		printf("[bad] control not seen\n");
		g_bad = before + 1;
	}
	g_settled = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_settled == MAP_FAILED)
		g_settled = NULL;
	/* fix A: _exit(code) settles the GPU queues once before the run ends. Control: a bare _exit in the
	 * same child shape counts none, so the count is the settle's */
	for (int bare = 0; bare < 2 && g_settled; bare++) {
		*g_settled = 0;
		fflush(stdout);
		pid_t pid = fork();
		if (pid == 0) {
			freopen("/dev/null", "w", stdout);
			if (bare)
				_exit(6);
			ariel_exit(6);
		}
		int st = 0;
		waitpid(pid, &st, 0);
		expect(bare ? "control: a bare _exit, the code" : "ariel_exit: the code", WIFEXITED(st) ? WEXITSTATUS(st) : -1, 6);
		expect(bare ? "control: a bare _exit settles nothing" : "ariel_exit settles once before the exit", *g_settled,
		       bare ? 0 : 1);
	}
	expect("the settle count's shared page", g_settled != NULL, 1);
	printf("[tz] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
