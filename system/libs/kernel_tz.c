// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: local time and UTC, sceKernelConvertUtcToLocaltime and
 * sceKernelConvertLocaltimeToUtc, written from the clean-room specification
 * research/clean-room/kernel_tz.md (2026-12-20; its section numbers below) and public documents:
 * glibc's localtime_r / tzset / tm_gmtoff / tm_isdst, POSIX TZ, RFC 5545 section 3.3.5.
 *
 * The zone (spec 2.3) is the process's zone as glibc reads it (TZ, else /etc/localtime), the one
 * Ariel's libc localtime and mktime use, so the two always agree; tzset() at every call makes a
 * change of TZ count from the next call. Ariel sees the zone only through localtime_r: a "span"
 * is a stretch of time with one UTC offset and one daylight flag. Its ends are found by probing a
 * day apart and bisecting to the second; its description (the block's fields, the last argument)
 * is worked out once. The few spans a title touches are kept, keyed by TZ, so a call in a known
 * span costs a tzset, a lock and a lookup (title A calls LocaltimeToUtc about 34,000 times in
 * 45 s, spec 2.2). A day-wide probe can miss a stretch shorter than a day: no zone's history has
 * one that a title would meet.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "process.h"

struct ps5_timesec {
	int64_t t;
	uint32_t west_sec;
	uint32_t dst_sec;
};
_Static_assert(sizeof(struct ps5_timesec) == 16, "KernelTimesec");

#define PROBE_STEP  86400LL                     /* one day */
#define LOOK_AHEAD  (400 * 86400LL)             /* how far past an instant a new span is checked */
#define ZONE_FLOOR  (-5364662400LL)             /* 1800-01-01 00:00 UTC: no zone history is searched before */
#define ZONE_CEIL   253402300800LL              /* 10000-01-01 00:00 UTC */
#define SPAN_CACHE  8
#define ZONE_KEY    256

/* what localtime_r says of one second */
struct tz_state {
	int32_t off;    /* seconds east of UTC, daylight included (tm_gmtoff) */
	bool dst;       /* tm_isdst > 0 */
};

struct span {
	int64_t from;           /* first second: a transition when `opened`, else the search's floor */
	int64_t until;          /* first second after: a transition when `closed`, else how far it was checked */
	bool opened, closed;
	struct tz_state st;
	int32_t std_east;       /* the zone's standard offset east (the block's west_sec, spec 2) */
	int32_t dst_now;        /* the daylight seconds in effect (the block's dst_sec) */
	int32_t recent_dst;     /* decision T2: the most recent daylight period's amount, 0 if none */
};

static struct {
	pthread_mutex_t lock;
	bool keyed;             /* the spans belong to the zone named by key / unset */
	bool unset;             /* TZ was not set (glibc reads /etc/localtime) */
	char key[ZONE_KEY];
	struct span spans[SPAN_CACHE];
	unsigned count, next;
} g_zone = { .lock = PTHREAD_MUTEX_INITIALIZER };

static bool probe(int64_t t, struct tz_state *st)
{
	time_t tt = (time_t)t;
	struct tm tm;
	if (!localtime_r(&tt, &tm))
		return false;
	st->off = (int32_t)tm.tm_gmtoff;
	st->dst = tm.tm_isdst > 0;
	return true;
}

static bool holds(int64_t t, struct tz_state s)
{
	struct tz_state x;
	return probe(t, &x) && x.off == s.off && x.dst == s.dst;
}

/* s holds at `in` and not at `out`, one transition between them: the first second of s's side
 * (out < in) or the first second past it (in < out) */
static int64_t bisect(int64_t in, int64_t out, struct tz_state s)
{
	while (in - out > 1 || out - in > 1) {
		int64_t mid = in < out ? in + (out - in) / 2 : out + (in - out) / 2;
		if (holds(mid, s))
			in = mid;
		else
			out = mid;
	}
	return in < out ? out : in;
}

/* the transition that opened s, searching back from t; false when s reaches the floor */
static bool search_back(int64_t t, struct tz_state s, int64_t *from)
{
	while (t > ZONE_FLOOR) {
		int64_t p = t - PROBE_STEP < ZONE_FLOOR ? ZONE_FLOOR : t - PROBE_STEP;
		if (!holds(p, s)) {
			*from = bisect(t, p, s);
			return true;
		}
		t = p;
	}
	*from = ZONE_FLOOR;
	return false;
}

/* the transition that ends s, searching on from t up to limit; false when s still holds there */
static bool search_ahead(int64_t t, int64_t limit, struct tz_state s, int64_t *until)
{
	while (t < limit) {
		int64_t p = limit - t < PROBE_STEP ? limit : t + PROBE_STEP;
		if (!holds(p, s)) {
			*until = bisect(t, p, s);
			return true;
		}
		t = p;
	}
	*until = limit;
	return false;
}

static int64_t ahead_limit(int64_t t)
{
	return t >= ZONE_CEIL - LOOK_AHEAD ? ZONE_CEIL : t + LOOK_AHEAD;
}

/* decision T2 for a standard span: walk back period by period to the latest daylight one; its
 * amount is its offset over the standard offset that followed it */
static int32_t latest_daylight(int64_t from, bool opened, struct tz_state after)
{
	while (opened) {
		struct tz_state before;
		if (!probe(from - 1, &before))
			return 0;
		if (before.dst)
			return before.off - after.off;
		after = before;
		opened = search_back(from - 1, before, &from);
	}
	return 0;
}

/* the block's offsets and the last argument. A daylight span's standard offset is the standard
 * offset next to it: the one after it, else the one before, else glibc's `timezone` */
static void describe(struct span *sp)
{
	if (!sp->st.dst) {
		sp->std_east = sp->st.off;
		sp->dst_now = 0;
		sp->recent_dst = latest_daylight(sp->from, sp->opened, sp->st);
		return;
	}
	struct tz_state x;
	if (sp->closed && probe(sp->until, &x) && !x.dst)
		sp->std_east = x.off;
	else if (sp->opened && probe(sp->from - 1, &x) && !x.dst)
		sp->std_east = x.off;
	else
		sp->std_east = (int32_t)-timezone;
	sp->dst_now = sp->st.off - sp->std_east;
	sp->recent_dst = sp->dst_now;
}

/* spec 2.3: an instant the host cannot convert is read as UTC */
static void utc_span(int64_t t, struct span *sp)
{
	memset(sp, 0, sizeof *sp);
	sp->from = t;
	sp->until = t == INT64_MAX ? t : t + 1;
}

/* an instant outside [ZONE_FLOOR, ZONE_CEIL): its own state, no transition searched */
static void far_span(int64_t t, struct span *sp)
{
	memset(sp, 0, sizeof *sp);
	if (!probe(t, &sp->st)) {
		utc_span(t, sp);
		return;
	}
	sp->from = t < ZONE_FLOOR ? INT64_MIN : ZONE_CEIL;
	sp->until = t < ZONE_FLOOR ? ZONE_FLOOR : INT64_MAX;
	describe(sp);
}

/* the zone the cached spans belong to, after tzset(); a new TZ empties the cache */
static void zone_check(void)
{
	const char *tz = getenv("TZ");
	if (g_zone.keyed && (tz == NULL) == g_zone.unset && (!tz || !strcmp(tz, g_zone.key)))
		return;
	g_zone.count = g_zone.next = 0;
	g_zone.unset = tz == NULL;
	g_zone.keyed = !tz || strlen(tz) < ZONE_KEY;    /* a longer TZ is not cached */
	if (tz && g_zone.keyed)
		strcpy(g_zone.key, tz);
}

static void zone_lock(void)
{
	tzset();
	pthread_mutex_lock(&g_zone.lock);
	zone_check();
}

static void zone_unlock(void)
{
	pthread_mutex_unlock(&g_zone.lock);
}

static void keep(const struct span *sp)
{
	if (!g_zone.keyed)
		return;
	g_zone.spans[g_zone.next] = *sp;
	g_zone.next = (g_zone.next + 1) % SPAN_CACHE;
	if (g_zone.count < SPAN_CACHE)
		g_zone.count++;
}

/* the span holding instant t (under the zone lock) */
static void span_at(int64_t t, struct span *out)
{
	if (t < ZONE_FLOOR || t >= ZONE_CEIL) {
		far_span(t, out);
		return;
	}
	for (unsigned i = 0; i < g_zone.count; i++) {
		const struct span *sp = &g_zone.spans[i];
		if (sp->from <= t && t < sp->until) {
			*out = *sp;
			return;
		}
	}
	struct tz_state s;
	if (!probe(t, &s)) {
		utc_span(t, out);
		return;
	}
	/* a kept span checked only part of the way ahead, in the same state: checked on to t */
	for (unsigned i = 0; i < g_zone.count; i++) {
		struct span *sp = &g_zone.spans[i];
		if (sp->closed || sp->until > t || sp->st.off != s.off || sp->st.dst != s.dst)
			continue;
		sp->closed = search_ahead(sp->until, ahead_limit(t), s, &sp->until);
		if (t < sp->until) {
			if (sp->st.dst)
				describe(sp);   /* its standard offset may now come from the span after it */
			*out = *sp;
			return;
		}
		break;
	}
	struct span sp = { .st = s };
	sp.opened = search_back(t, s, &sp.from);
	sp.closed = search_ahead(t, ahead_limit(t), s, &sp.until);
	describe(&sp);
	keep(&sp);
	*out = sp;
}

static void fill(const struct span *sp, struct ps5_timesec *tz, int32_t *dst)
{
	if (tz) {
		tz->t = sp->opened ? sp->from : 0;      /* decision T1: the last transition, 0 if none */
		tz->west_sec = (uint32_t)sp->std_east;
		tz->dst_sec = (uint32_t)sp->dst_now;
	}
	if (dst)
		*dst = sp->recent_dst;                  /* decision T2; 32 bits (O2) */
}

/* spec 2.1 */
int sceKernelConvertUtcToLocaltime(int64_t utc, int64_t *local, struct ps5_timesec *tz, int32_t *dst)
{
	ARIEL_CALL("%lld, %p, %p, %p", (long long)utc, (void *)local, (void *)tz, (void *)dst);
	struct span sp;
	zone_lock();
	span_at(utc, &sp);
	zone_unlock();
	int64_t l;
	if (__builtin_add_overflow(utc, (int64_t)sp.st.off, &l)) {
		utc_span(utc, &sp);
		l = utc;
	}
	if (local)
		*local = l;
	fill(&sp, tz, dst);
	return 0;
}

/* spec 2.2 and decision T3 (RFC 5545 section 3.3.5): a local time shown twice is its first
 * occurrence; one that is skipped is read with the offset in effect before the gap */
static void local_to_utc(int64_t local, int64_t *utc, struct span *at)
{
	struct span near, sp;
	span_at(local, &near);
	int64_t guess;
	if (__builtin_sub_overflow(local, (int64_t)near.st.off, &guess)) {
		utc_span(local, at);
		*utc = local;
		return;
	}
	span_at(guess, &sp);
	/* the span the guess falls in and its neighbours: every one in which `local` occurs */
	struct span cand[3];
	unsigned n = 0, before = 0;
	cand[n++] = sp;
	if (sp.opened)
		span_at(sp.from - 1, &cand[before = n++]);
	if (sp.closed)
		span_at(sp.until, &cand[n++]);
	bool found = false;
	int64_t best = 0;
	for (unsigned i = 0; i < n; i++) {
		int64_t v;
		if (__builtin_sub_overflow(local, (int64_t)cand[i].st.off, &v) || v < cand[i].from || v >= cand[i].until)
			continue;
		if (!found || v < best) {
			best = v;
			*at = cand[i];
			found = true;
		}
	}
	if (found) {
		*utc = best;
		return;
	}
	int32_t off = sp.st.off;
	if (before && local >= sp.from + cand[before].st.off && local < sp.from + sp.st.off)
		off = cand[before].st.off;      /* the gap opened by sp's first second */
	*utc = local - off;                 /* else the gap at sp's end: sp's own offset came before it */
	span_at(*utc, at);
}

int sceKernelConvertLocaltimeToUtc(int64_t local, int64_t reserved, int64_t *utc, struct ps5_timesec *tz, int32_t *dst)
{
	ARIEL_CALL("%lld, %lld, %p, %p, %p", (long long)local, (long long)reserved, (void *)utc, (void *)tz, (void *)dst);
	struct span sp;
	int64_t u;
	zone_lock();
	local_to_utc(local, &u, &sp);
	zone_unlock();
	if (utc)
		*utc = u;
	fill(&sp, tz, dst);
	return 0;
}
