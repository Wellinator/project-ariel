// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/rtc.c against research/libSceRtc-spec.md and, for the
 * lot-3 body, research/clean-room/rtc.md (section 6; local time through kernel_tz.c, R1). Run by
 * `make -C system check`. Exit 0 = every expectation held and the control failed as it must.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }
void ariel_status(const char *msg) { printf("%s", msg); }   /* kernel_process.c, linked for kernel_tz.c */

int sceRtcGetCurrentTick(uint64_t *tick);
int sceRtcIsLeapYear(int year);
int sceRtcGetDayOfWeek(int year, int month, int day);
int sceRtcGetTickResolution(void);
int sceRtcGetTick(const void *t, uint64_t *tick);
int sceRtcSetTick(void *t, const uint64_t *tick);
int sceRtcGetCurrentClockLocalTime(void *t);
int sceRtcFormatRFC3339(char *text, const uint64_t *utc, int zone);
int sceRtcParseRFC3339(uint64_t *utc, const char *text);
int sceRtcConvertUtcToLocalTime(const uint64_t *utc, uint64_t *local);
int sceRtcConvertLocalTimeToUtc(const uint64_t *local, uint64_t *utc);
int sceRtcGetTime_t(const void *t, int64_t *seconds);
int sceRtcGetCurrentNetworkTick(uint64_t *tick);

static int g_bad, g_checks;

/* the checks of sceRtcGetCurrentNetworkTick (title F) against an implementation; the faults
 * found, so the control can run the same checks on a defective stand-in */
static int network_tick_faults(int (*f)(uint64_t *), int count)
{
	int faults = 0;
	uint64_t nt = 0x5a5a5a5a5a5a5a5aull;
	if (count)
		g_checks += 3;
	if (f(NULL) != (int)0x80B50002)
		faults++;
	if (f(&nt) != (int)0x80B50001)
		faults++;
	if (nt != 0x5a5a5a5a5a5a5a5aull)
		faults++;
	return faults;
}

/* the defect the checks must see: a network clock that answers success with the current tick */
static int defective_network_tick(uint64_t *tick)
{
	if (!tick)
		return (int)0x80B50002;
	return sceRtcGetCurrentTick(tick);
}
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* days from 0001-01-01 to y-m-d, proleptic Gregorian, counted the long way (719162 for 1970-01-01:
 * calendar arithmetic) */
static long long days_to(int y, int m, int d)
{
	static const int mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	long long n = 0;
	for (int k = 1; k < y; k++)
		n += (k % 4 == 0 && (k % 100 != 0 || k % 400 == 0)) ? 366 : 365;
	for (int k = 1; k < m; k++)
		n += mdays[k - 1] + (k == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
	return n + d - 1;
}

/* ---- the calendar and sceRtcGetTime_t (research/clean-room/lot6-tests.md, section 7). Each checker takes
 * the call, so that it can also be run on a stand-in with one defect, and answers the rules that failed;
 * `report` makes each row an expectation of the run. The expected values come from glibc's timegm and
 * gmtime_r (proleptic Gregorian) or from days_to, never from a list ---- */
#define BAD_POINTER ((int)0x80B50002)
#define BAD_YEAR    ((int)0x80B50008)
#define BAD_MONTH   ((int)0x80B50009)
#define BAD_DAY     ((int)0x80B5000A)

static time_t midnight(int y, int m, int d)
{
	struct tm tm = { .tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d };
	return timegm(&tm);
}

enum { LEAP_COMMON = 1, LEAP_FOURTH = 2, LEAP_CENTURY = 4, LEAP_400 = 8, LEAP_REFUSED = 16 };
static int leap_faults(int (*f)(int), int report)
{
	int faults = 0;
	/* every year from the lowest valid one to past 9999: there is no upper bound */
	for (int y = 1; y <= 12500; y++) {
		int want = (midnight(y, 3, 1) - midnight(y, 2, 28)) / 86400 == 2;
		int kind = y % 400 == 0 ? LEAP_400 : y % 100 == 0 ? LEAP_CENTURY : y % 4 == 0 ? LEAP_FOURTH : LEAP_COMMON;
		if (f(y) != want) {
			if (report && !(faults & kind))
				printf("[rtc] leap year %d: %d, want %d\n", y, f(y), want);
			faults |= kind;
		}
	}
	static const int below[] = { 0, -1, -2000 };    /* the first below the limit, and two negative years */
	for (int k = 0; k < 3; k++) {
		if (f(below[k]) != BAD_YEAR)
			faults |= LEAP_REFUSED;
		if (report)
			expect("IsLeapYear below year 1", f(below[k]), BAD_YEAR);
	}
	return faults;
}
static int leap_julian(int y) { return y < 1 ? BAD_YEAR : y % 4 == 0; }

enum { WD_DAY = 1, WD_ORDER = 2, WD_MONTH = 4, WD_YEAR = 8, WD_DAY_RANGE = 16 };
static int weekday_faults(int (*f)(int, int, int), int report)
{
	int faults = 0, seen = 0;
	/* from the first day to the last, a step of 11 days: every weekday, every month, all years */
	const time_t last = midnight(9999, 12, 31);
	for (time_t s = midnight(1, 1, 1); s <= last; s += 11 * 86400) {
		struct tm tm;
		gmtime_r(&s, &tm);
		seen |= 1 << tm.tm_wday;
		faults |= f(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday) != tm.tm_wday ? WD_DAY : 0;
	}
	/* the ends of the range and of February; the oracle here is days_to, 0001-01-01 being a Monday */
	static const int date[][3] = { { 1, 1, 1 }, { 1, 12, 31 }, { 9999, 1, 1 }, { 9999, 12, 31 }, { 2048, 2, 28 },
				       { 2048, 2, 29 }, { 2048, 3, 1 }, { 2051, 2, 28 }, { 2051, 3, 1 } };
	for (unsigned k = 0; k < sizeof date / sizeof *date; k++) {
		int y = date[k][0], m = date[k][1], d = date[k][2], want = (int)((days_to(y, m, d) + 1) % 7);
		faults |= f(y, m, d) != want ? WD_DAY : 0;
		if (report)
			expect("GetDayOfWeek at an edge", f(y, m, d), want);
	}
	static const struct { const char *what; int y, m, d, want, kind; } refused[] = {
		{ "GetDayOfWeek month 0", 2033, 0, 14, BAD_MONTH, WD_MONTH },
		{ "GetDayOfWeek month 13", 2033, 13, 14, BAD_MONTH, WD_MONTH },
		{ "GetDayOfWeek month -5", 2033, -5, 14, BAD_MONTH, WD_MONTH },
		{ "GetDayOfWeek year 0", 0, 8, 14, BAD_YEAR, WD_YEAR },
		{ "GetDayOfWeek year 10000", 10000, 8, 14, BAD_YEAR, WD_YEAR },
		{ "GetDayOfWeek year -33", -33, 8, 14, BAD_YEAR, WD_YEAR },
		{ "GetDayOfWeek day 0", 2033, 8, 0, BAD_DAY, WD_DAY_RANGE },
		{ "GetDayOfWeek 32 August", 2033, 8, 32, BAD_DAY, WD_DAY_RANGE },
		{ "GetDayOfWeek 31 September", 2033, 9, 31, BAD_DAY, WD_DAY_RANGE },
		{ "GetDayOfWeek 29 February of a common year", 2051, 2, 29, BAD_DAY, WD_DAY_RANGE },
		{ "GetDayOfWeek 30 February of a leap year", 2048, 2, 30, BAD_DAY, WD_DAY_RANGE },
		{ "GetDayOfWeek month 0 of year 0: the month first", 0, 0, 14, BAD_MONTH, WD_ORDER },
		{ "GetDayOfWeek month 14 of year 12000, day 99: the month first", 12000, 14, 99, BAD_MONTH, WD_ORDER },
		{ "GetDayOfWeek day 0 of year 0: the year before the day", 0, 8, 0, BAD_YEAR, WD_YEAR },
		{ "GetDayOfWeek day 40 of year 10000: the year before the day", 10000, 8, 40, BAD_YEAR, WD_YEAR },
	};
	for (unsigned k = 0; k < sizeof refused / sizeof *refused; k++) {
		int r = f(refused[k].y, refused[k].m, refused[k].d);
		faults |= r != refused[k].want ? refused[k].kind : 0;
		if (report)
			expect(refused[k].what, r, refused[k].want);
	}
	if (report)
		expect("the sweep met every day of the week", seen, 0x7f);
	return faults;
}
static int weekday_from_monday(int y, int m, int d)
{
	int r = sceRtcGetDayOfWeek(y, m, d);
	return r < 0 ? r : (r + 6) % 7;
}
static int weekday_year_first(int y, int m, int d)
{
	return y < 1 || y > 9999 ? BAD_YEAR : sceRtcGetDayOfWeek(y, m, d);
}

/* the title's date structure, 16 bytes */
struct moment { uint16_t year, month, day, hour, minute, second; uint32_t us; };
static int64_t seconds_of(const struct moment *m)
{
	return (days_to(m->year, m->month, m->day) - days_to(1970, 1, 1)) * 86400ll + m->hour * 3600ll +
	       m->minute * 60ll + m->second;
}

enum { TT_SECONDS = 1, TT_WIDTH = 2, TT_NULL = 4, TT_BAD_DATE = 8, TT_EARLY = 16 };
static int time_t_faults(int (*f)(const void *, int64_t *), int report)
{
	int faults = 0;
	int64_t out;
	/* T1, T2: the answer is written over its own complement, so every bit of it must be written */
	static const struct { const char *what; struct moment m; int kind; } valid[] = {
		{ "GetTime_t: the epoch", { 1970, 1, 1, 0, 0, 0, 0 }, TT_SECONDS },
		{ "GetTime_t: one second after it", { 1970, 1, 1, 0, 0, 1, 0 }, TT_SECONDS },
		{ "GetTime_t: the epoch's last microsecond", { 1970, 1, 1, 0, 0, 0, 999999 }, TT_SECONDS },
		{ "GetTime_t: 1987", { 1987, 10, 5, 6, 7, 8, 250000 }, TT_SECONDS },
		{ "GetTime_t: a leap day", { 2020, 2, 29, 21, 40, 3, 1 }, TT_SECONDS },
		{ "GetTime_t: the largest microsecond does not round up", { 2031, 7, 31, 23, 59, 59, 999999 }, TT_SECONDS },
		/* 2^31 is passed in January 2038, 2^32 in February 2106 */
		{ "GetTime_t: past 31 bits, within 32", { 2071, 4, 18, 13, 2, 44, 0 }, TT_WIDTH },
		{ "GetTime_t: past 32 bits", { 2150, 11, 23, 5, 15, 25, 0 }, TT_WIDTH },
		{ "GetTime_t: the last second of 9999", { 9999, 12, 31, 23, 59, 59, 0 }, TT_WIDTH },
	};
	for (unsigned k = 0; k < sizeof valid / sizeof *valid; k++) {
		int64_t want = seconds_of(&valid[k].m);
		out = ~want;
		int r = f(&valid[k].m, &out);
		faults |= r || out != want ? valid[k].kind : 0;
		if (report) {
			expect(valid[k].what, r, 0);
			expect(valid[k].what, out, want);
		}
	}
	/* T3 (rank 6) */
	const int64_t preset = 0x5ca1ab1e0ddba11ll;
	out = preset;
	int n1 = f(NULL, &out), n2 = f(&valid[3].m, NULL), n3 = f(NULL, NULL);
	faults |= n1 != BAD_POINTER || n2 != BAD_POINTER || n3 != BAD_POINTER || out != preset ? TT_NULL : 0;
	if (report) {
		expect("GetTime_t: a null date", n1, BAD_POINTER);
		expect("GetTime_t: a null output", n2, BAD_POINTER);
		expect("GetTime_t: both null", n3, BAD_POINTER);
		expect("GetTime_t: a null date writes nothing", out, preset);
	}
	/* T4: the date check's own code, asked of sceRtcGetTick; nothing written (rank 6). The last two are
	 * before 1970 as well: the check comes first */
	static const struct { const char *what; struct moment m; } bad[] = {
		{ "GetTime_t: month 0", { 2025, 0, 10, 1, 2, 3, 4 } },
		{ "GetTime_t: 31 June", { 2025, 6, 31, 1, 2, 3, 4 } },
		{ "GetTime_t: minute 60", { 2025, 6, 10, 1, 60, 3, 4 } },
		{ "GetTime_t: second 60", { 2025, 6, 10, 1, 2, 60, 4 } },
		{ "GetTime_t: hour 24 in 1950", { 1950, 6, 10, 24, 0, 0, 0 } },
		{ "GetTime_t: 29 February 1900", { 1900, 2, 29, 0, 0, 0, 0 } },
	};
	for (unsigned k = 0; k < sizeof bad / sizeof *bad; k++) {
		uint64_t unused;
		int want = sceRtcGetTick(&bad[k].m, &unused);
		out = preset;
		int r = f(&bad[k].m, &out);
		faults |= !want || r != want || out != preset ? TT_BAD_DATE : 0;
		if (report) {
			expect(bad[k].what, want < 0 && r == want, 1);
			expect("GetTime_t: a bad date writes nothing", out, preset);
		}
	}
	/* T5 (rank 6): the project's decision of 2026-12-21 */
	static const struct { const char *what; struct moment m; } early[] = {
		{ "GetTime_t: one second before the epoch", { 1969, 12, 31, 23, 59, 59, 0 } },
		{ "GetTime_t: one microsecond before it", { 1969, 12, 31, 23, 59, 59, 999999 } },
		{ "GetTime_t: 1822", { 1822, 9, 7, 16, 30, 0, 0 } },
		{ "GetTime_t: the first instant of year 1", { 1, 1, 1, 0, 0, 0, 0 } },
	};
	for (unsigned k = 0; k < sizeof early / sizeof *early; k++) {
		out = ~0ll;
		int r = f(&early[k].m, &out);
		faults |= r != BAD_YEAR || out != 0 ? TT_EARLY : 0;
		if (report) {
			expect(early[k].what, r, BAD_YEAR);
			expect("GetTime_t: before 1970 writes 0", out, 0);
		}
	}
	return faults;
}
static int time_t_32_bits(const void *m, int64_t *s)
{
	int r = sceRtcGetTime_t(m, s);
	if (!r)
		*s = (int32_t)*s;
	return r;
}
static int time_t_rounds(const void *m, int64_t *s)
{
	int r = sceRtcGetTime_t(m, s);
	if (!r && ((const struct moment *)m)->us >= 500000)
		++*s;
	return r;
}
static int time_t_negative(const void *m, int64_t *s)
{
	int r = sceRtcGetTime_t(m, s);
	if (r != BAD_YEAR || *s)
		return r;
	*s = seconds_of(m);
	return 0;
}
static int time_t_writes(const void *m, int64_t *s)
{
	int r = sceRtcGetTime_t(m, s);
	if (r && m && s)
		*s = 0;
	return r;
}

int main(void)
{
	expect("null pointer", sceRtcGetCurrentTick(NULL), (int)0x80B50002);
	expect("1970-01-01 is day 719162", days_to(1970, 1, 1), 719162);

	struct timespec a, b;
	uint64_t tick = 0;
	clock_gettime(CLOCK_REALTIME, &a);
	expect("GetCurrentTick", sceRtcGetCurrentTick(&tick), 0);
	clock_gettime(CLOCK_REALTIME, &b);
	unsigned long long epoch = (unsigned long long)days_to(1970, 1, 1) * 86400ull * 1000000ull;
	unsigned long long lo = epoch + (unsigned long long)a.tv_sec * 1000000ull + a.tv_nsec / 1000;
	unsigned long long hi = epoch + (unsigned long long)b.tv_sec * 1000000ull + b.tv_nsec / 1000;
	expect("tick between the two wall-clock reads", tick >= lo && tick <= hi, 1);

	/* lot 3. The calendar: leap years, the day of the week (0 Sunday), the checks' order */
	expect("leap years: no kind of year wrong", leap_faults(sceRtcIsLeapYear, 1), 0);
	expect("days of the week: no kind of date wrong", weekday_faults(sceRtcGetDayOfWeek, 1), 0);
	expect("control (a leap year every fourth): seen", leap_faults(leap_julian, 0), LEAP_CENTURY);
	expect("control (a week from Monday): seen", weekday_faults(weekday_from_monday, 0), WD_DAY);
	expect("control (the year before the month): seen", weekday_faults(weekday_year_first, 0), WD_ORDER);
	expect("tick resolution", sceRtcGetTickResolution(), 1000000);

	/* date <-> tick, against the long count above */
	struct dt { uint16_t y, mo, d, h, mi, s; uint32_t us; };
	struct dt t = { 2026, 11, 9, 12, 34, 56, 789012 }, back;
	unsigned long long want = (unsigned long long)days_to(2026, 11, 9) * 86400000000ull +
				  (12ull * 3600 + 34 * 60 + 56) * 1000000ull + 789012;
	uint64_t tk = 0;
	expect("GetTick", sceRtcGetTick(&t, &tk), 0);
	expect("GetTick = the long count", (long long)tk, (long long)want);
	memset(&back, 0xee, sizeof back);
	expect("SetTick", sceRtcSetTick(&back, &tk), 0);
	expect("SetTick gives the date back", !memcmp(&back, &t, sizeof t), 1);
	uint64_t zero = 0;
	sceRtcSetTick(&back, &zero);
	expect("tick 0 = 0001-01-01 00:00", back.y == 1 && back.mo == 1 && back.d == 1 && back.h == 0, 1);
	expect("GetTick null tick", sceRtcGetTick(&t, NULL), (int)0x80B50002);
	struct dt bad = t;
	bad.h = 24;
	expect("GetTick hour 24: INVALID_HOUR", sceRtcGetTick(&bad, &tk), (int)0x80B5000B);

	/* the local clock in two zones: UTC+3 ("<+03>-3", POSIX's sign) and UTC */
	setenv("TZ", "<+03>-3", 1);
	struct dt lt;
	uint64_t u0 = 0, u1 = 0, ltk = 0;
	sceRtcGetCurrentTick(&u0);
	expect("local clock", sceRtcGetCurrentClockLocalTime((void *)&lt), 0);
	sceRtcGetCurrentTick(&u1);
	sceRtcGetTick(&lt, &ltk);
	expect("local clock at UTC+3: utc + 3 h", ltk >= u0 + 10800000000ull && ltk <= u1 + 10800000000ull, 1);
	setenv("TZ", "UTC0", 1);
	sceRtcGetCurrentTick(&u0);
	sceRtcGetCurrentClockLocalTime((void *)&lt);
	sceRtcGetCurrentTick(&u1);
	sceRtcGetTick(&lt, &ltk);
	expect("local clock at UTC: utc", ltk >= u0 && ltk <= u1, 1);
	expect("local clock null", sceRtcGetCurrentClockLocalTime(NULL), (int)0x80B50002);

	/* RFC 3339 text: two fraction digits, Z or the zone; the zone's range; out of 64 bits */
	char txt[40];
	memset(txt, 'x', sizeof txt);
	uint64_t w64 = want;
	expect("format Z", sceRtcFormatRFC3339(txt, &w64, 0) == 0 && !strcmp(txt, "2026-11-09T12:34:56.78Z"), 1);
	expect("format -03:00", sceRtcFormatRFC3339(txt, &w64, -180) == 0 && !strcmp(txt, "2026-11-09T09:34:56.78-03:00"), 1);
	expect("format zone 1440: INVALID_VALUE", sceRtcFormatRFC3339(txt, &w64, 1440), (int)0x80B50003);
	expect("format tick 0 at -00:01: INVALID_VALUE", sceRtcFormatRFC3339(txt, &zero, -1), (int)0x80B50003);
	expect("format null text", sceRtcFormatRFC3339(NULL, &w64, 0), (int)0x80B50002);
	expect("parse Z", sceRtcParseRFC3339(&tk, "2026-11-09T12:34:56.789012Z") == 0 && tk == want, 1);
	expect("parse -03:00 = 12:34:56.78 UTC",
	       sceRtcParseRFC3339(&tk, "2026-11-09t09:34:56.78-03:00") == 0 && tk == want - 9012, 1);
	expect("parse a 7th fraction digit adds nothing",
	       sceRtcParseRFC3339(&tk, "2026-11-09T12:34:56.7890129Z") == 0 && tk == want, 1);
	expect("parse without a zone: BAD_PARSE", sceRtcParseRFC3339(&tk, "2026-11-09T12:34:56"), (int)0x80B50007);
	expect("parse month 13: INVALID_MONTH", sceRtcParseRFC3339(&tk, "2026-13-09T12:34:56Z"), (int)0x80B50009);
	tk = 5000000000ull;
	expect("parse a leap second: 0, the tick less the offset only",
	       sceRtcParseRFC3339(&tk, "2016-12-31T23:59:60+00:01") == 0 && tk == 5000000000ull - 60000000ull, 1);
	expect("parse null", sceRtcParseRFC3339(NULL, "x"), (int)0x80B50002);

	/* GetTime_t (title E) */
	expect("GetTime_t: no rule broken", time_t_faults(sceRtcGetTime_t, 1), 0);
	expect("control (the answer cut to 32 bits): seen", time_t_faults(time_t_32_bits, 0), TT_WIDTH);
	expect("control (the microseconds rounded): seen", time_t_faults(time_t_rounds, 0) & TT_SECONDS, TT_SECONDS);
	expect("control (a negative count before 1970): seen", time_t_faults(time_t_negative, 0), TT_EARLY);
	expect("control (0 written for a bad date): seen", time_t_faults(time_t_writes, 0), TT_BAD_DATE);

	/* control: the local clock at UTC+3 expected at UTC - 3 h must fail */
	setenv("TZ", "<+03>-3", 1);
	sceRtcGetCurrentTick(&u0);
	sceRtcGetCurrentClockLocalTime((void *)&lt);
	sceRtcGetTick(&lt, &ltk);
	g_checks++;
	if (ltk >= u0 - 10800000000ull - 1000000ull && ltk <= u0 - 10800000000ull + 1000000ull) {
		printf("[bad] control: the zone's sign is not seen\n");
		g_bad++;
	} else {
		printf("[rtc] control (must fail): UTC - 3 h is not the local clock at UTC+3: seen\n");
	}

	/* a tick between UTC and the zone's local time (AnyPS5 5e58891 Export.cpp:550-570; title D,
	 * 2026-11-22). The instant: 2024-03-10 07:30:00 UTC, half an hour after the United States'
	 * clocks went from 02:00 EST to 03:00 EDT */
	const uint64_t hour = 3600000000ull, max_tick = 3652059ull * 86400ull * 1000000ull - 1;
	uint64_t inst = 0, lc = 0, bk = 0;
	expect("the instant's tick", sceRtcParseRFC3339(&inst, "2024-03-10T07:30:00Z"), 0);
	setenv("TZ", "<+03>-3", 1);
	expect("UTC to local at UTC+3", sceRtcConvertUtcToLocalTime(&inst, &lc), 0);
	expect("it is utc + 3 h", lc == inst + 3 * hour, 1);
	expect("local to UTC at UTC+3", sceRtcConvertLocalTimeToUtc(&lc, &bk), 0);
	expect("it is the instant again", bk == inst, 1);
	bk = lc;
	expect("local to UTC in place", sceRtcConvertLocalTimeToUtc(&bk, &bk) == 0 && bk == inst, 1);
	lc = 123;
	uint64_t past = max_tick + 1, low = hour, high = max_tick - hour;
	expect("a tick past 9999: INVALID_VALUE", sceRtcConvertUtcToLocalTime(&past, &lc), (int)0x80B50003);
	expect("the same the other way", sceRtcConvertLocalTimeToUtc(&past, &lc), (int)0x80B50003);
	expect("UTC+3 moves year 9999's last hour out: INVALID_VALUE", sceRtcConvertUtcToLocalTime(&high, &lc), (int)0x80B50003);
	expect("local 01:00 of year 1 at UTC+3 is before the first tick: INVALID_VALUE", sceRtcConvertLocalTimeToUtc(&low, &lc),
	       (int)0x80B50003);
	expect("the output untouched by the four refusals", lc == 123, 1);
	expect("null utc", sceRtcConvertUtcToLocalTime(NULL, &lc), (int)0x80B50002);
	expect("null local", sceRtcConvertUtcToLocalTime(&inst, NULL), (int)0x80B50002);
	expect("null the other way", sceRtcConvertLocalTimeToUtc(&inst, NULL), (int)0x80B50002);
	setenv("TZ", "UTC0", 1);
	expect("at UTC the tick is the same", sceRtcConvertUtcToLocalTime(&inst, &lc) == 0 && lc == inst, 1);
	setenv("TZ", "EST5EDT,M3.2.0,M11.1.0", 1);
	expect("UTC to local in daylight time", sceRtcConvertUtcToLocalTime(&inst, &lc), 0);
	expect("it is utc - 4 h (03:30 EDT)", lc == inst - 4 * hour, 1);
	expect("local to UTC right after the change", sceRtcConvertLocalTimeToUtc(&lc, &bk), 0);
	expect("it is the instant again (the offset of the UTC instant, not of the local tick)", bk == inst, 1);
	/* control: the offset read at the local tick as if it were UTC (03:30 UTC, still standard
	 * time, 5 h) gives another instant, so the check above sees a one-step conversion */
	uint64_t naive = 0, asutc = 0;
	sceRtcConvertUtcToLocalTime(&lc, &asutc);
	naive = lc + (lc - asutc);
	g_checks++;
	if (naive == inst) {
		printf("[bad] control: the one-step conversion gives the same instant here\n");
		g_bad++;
	} else {
		printf("[rtc] control (must fail): one step gives %lld s off the instant: seen\n",
		       (long long)(naive - inst) / 1000000);
	}
	/* a repeated and a skipped local hour follow libkernel's rule (research/clean-room/rtc.md R1,
	 * kernel_tz.md T3, RFC 5545 section 3.3.5): 2026-11-01 01:30 local occurs twice, the first
	 * (EDT) is 05:30 UTC; 2026-03-08 02:30 local never occurs, read with the offset before the
	 * gap (EST) it is 07:30 UTC */
	uint64_t rep = 0, rep_utc = 0, skip = 0, skip_utc = 0, w = 0;
	sceRtcParseRFC3339(&rep, "2026-11-01T01:30:00Z");
	sceRtcParseRFC3339(&skip, "2026-03-08T02:30:00Z");
	expect("repeated local hour", sceRtcConvertLocalTimeToUtc(&rep, &rep_utc), 0);
	sceRtcParseRFC3339(&w, "2026-11-01T05:30:00Z");
	expect("repeated 01:30 is its first occurrence, 05:30 UTC", (long long)rep_utc, (long long)w);
	expect("skipped local hour", sceRtcConvertLocalTimeToUtc(&skip, &skip_utc), 0);
	sceRtcParseRFC3339(&w, "2026-03-08T07:30:00Z");
	expect("skipped 02:30 read with the offset before the gap, 07:30 UTC", (long long)skip_utc, (long long)w);
	setenv("TZ", "UTC0", 1);

	/* RFC 3339 text at the edges (rtc.md section 6, rank-4 facts; R2: the year checked on its
	 * 16-bit field), and nothing written on any error */
	char edge[40];
	expect("format zone 840 at tick 0", sceRtcFormatRFC3339(edge, &zero, 840) == 0 &&
	       !strcmp(edge, "0001-01-01T14:00:00.00+14:00"), 1);
	memset(edge, 'x', sizeof edge);
	uint64_t y10000 = max_tick + 1, y65535 = (unsigned long long)days_to(65535, 6, 1) * 86400000000ull;
	uint64_t y65536 = (unsigned long long)days_to(65536, 1, 1) * 86400000000ull;
	uint64_t y65537 = (unsigned long long)days_to(65537, 1, 1) * 86400000000ull + 3000000ull;
	expect("format tick 0 at -12:00: INVALID_VALUE", sceRtcFormatRFC3339(edge, &zero, -720), (int)0x80B50003);
	expect("format year 10000: INVALID_YEAR", sceRtcFormatRFC3339(edge, &y10000, 0), (int)0x80B50008);
	expect("format year 65535: INVALID_YEAR", sceRtcFormatRFC3339(edge, &y65535, 0), (int)0x80B50008);
	expect("format year 65536: INVALID_YEAR", sceRtcFormatRFC3339(edge, &y65536, 0), (int)0x80B50008);
	expect("format zone 1440: INVALID_VALUE (again, on the guarded text)", sceRtcFormatRFC3339(edge, &w64, 1440),
	       (int)0x80B50003);
	uint64_t top = ~0ull;
	expect("format the last 64-bit tick at +00:01: INVALID_VALUE", sceRtcFormatRFC3339(edge, &top, 1), (int)0x80B50003);
	int untouched = 1;
	for (size_t i = 0; i < sizeof edge; i++)
		untouched &= edge[i] == 'x';
	expect("format: nothing written by the errors", untouched, 1);
	expect("format year 65537 as year 0001 (16-bit year)", sceRtcFormatRFC3339(edge, &y65537, 0) == 0 &&
	       !strcmp(edge, "0001-01-01T00:00:03.00Z"), 1);
	expect("month 13 before year 10000", sceRtcGetDayOfWeek(10000, 13, 1), (int)0x80B50009);

	/* the date check's edges (rtc.md section 2): the microsecond bound, the century leap rule */
	struct dt us_max = { 2026, 11, 9, 12, 34, 56, 999999 }, us_over = us_max;
	us_over.us = 1000000;
	expect("GetTick microsecond 999999 accepted", sceRtcGetTick(&us_max, &tk), 0);
	expect("GetTick microsecond 1000000: INVALID_MICROSECOND", sceRtcGetTick(&us_over, &tk), (int)0x80B5000E);
	struct dt feb1900 = { 1900, 2, 29, 0, 0, 0, 0 }, feb2000 = { 2000, 2, 29, 0, 0, 0, 0 };
	expect("GetTick 1900-02-29: INVALID_DAY", sceRtcGetTick(&feb1900, &tk), (int)0x80B5000A);
	expect("GetDayOfWeek 1900-02-29: INVALID_DAY", sceRtcGetDayOfWeek(1900, 2, 29), (int)0x80B5000A);
	expect("GetTick 2000-02-29 accepted", sceRtcGetTick(&feb2000, &tk), 0);
	expect("GetDayOfWeek 2000-02-29 a Tuesday", sceRtcGetDayOfWeek(2000, 2, 29), 2);

	/* a conversion landing exactly on the last tick of 9999 is inside the range */
	setenv("TZ", "<+03>-3", 1);
	uint64_t last_in = max_tick - 3 * hour, last_out = 0;
	expect("UTC+3 onto the last tick of 9999", sceRtcConvertUtcToLocalTime(&last_in, &last_out), 0);
	expect("it is the last tick", last_out == max_tick, 1);
	setenv("TZ", "UTC0", 1);

	/* control: the same bounds must reject a tick counted from 1970 (the Unix epoch) instead */
	unsigned long long unix_us = tick - epoch;
	g_checks++;
	if (unix_us >= lo && unix_us <= hi) {
		printf("[bad] control: a tick from the Unix epoch passed\n");
		g_bad++;
	} else {
		printf("[rtc] control (must fail): a tick from the Unix epoch is outside the bounds: seen\n");
	}
	/* GetCurrentNetworkTick (title F): no network clock offline: a null pointer 0x80B50002, else
	 * 0x80B50001 with the output untouched (research/libSceRtc-spec.md) */
	int nf = network_tick_faults(sceRtcGetCurrentNetworkTick, 1);
	if (nf) {
		printf("[bad] GetCurrentNetworkTick: %d of 3 checks failed\n", nf);
		g_bad += nf;
	}
	/* control: a stand-in that answers success with the current tick must show faults */
	int cf = network_tick_faults(defective_network_tick, 0);
	g_checks++;
	if (cf == 0) {
		printf("[bad] control: a network clock answering success passed\n");
		g_bad++;
	} else {
		printf("[rtc] control (must fail): a network clock answering success shows %d faults: seen\n", cf);
	}
	printf("[rtc] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
