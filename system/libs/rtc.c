// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceRtc, the PS5's real-time clock library (research/libSceRtc-spec.md).
 * Functions are added as the titles reach them (lot 3: titles A and C, at the end).
 *
 * A tick is a count of microseconds since 0001-01-01 00:00:00 UTC (AnyPS5 6c1efc7
 * core/libs/prx/libSceRtc/Export.cpp: TICKS_PER_SECOND 1000000, UNIX_EPOCH_DAYS 719162, the days
 * from 0001-01-01 to 1970-01-01 in the proleptic Gregorian calendar). Level 3, not measured.
 */
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include "process.h"

#define RTC_ERROR_INVALID_POINTER ((int)0x80B50002)   /* AnyPS5 Export.cpp:19 */

#define RTC_TICKS_PER_SECOND 1000000ull
#define RTC_UNIX_EPOCH_DAYS  719162ull
#define RTC_UNIX_EPOCH_TICK  (RTC_UNIX_EPOCH_DAYS * 86400ull * RTC_TICKS_PER_SECOND)

/* the current UTC time as a tick: the system's wall clock (CLOCK_REALTIME), as AnyPS5 reads its
 * host's system clock; the console reads its own clock 0 (AnyPS5's note, from firmware 13.60) */
uint64_t ariel_rtc_current_tick(void)
{
	struct timespec t;
	clock_gettime(CLOCK_REALTIME, &t);
	return RTC_UNIX_EPOCH_TICK + (uint64_t)t.tv_sec * RTC_TICKS_PER_SECOND + (uint64_t)t.tv_nsec / 1000;
}

/* sceRtcGetCurrentTick(SceRtcTick *tick): a null pointer answers 0x80B50002 (AnyPS5). */
int sceRtcGetCurrentTick(uint64_t *tick)
{
	ARIEL_CALL_HOT("%p", (void *)tick);
	if (!tick)
		return RTC_ERROR_INVALID_POINTER;
	*tick = ariel_rtc_current_tick();
	return 0;
}

/* 0x80B50001: the answer of the network tick getters when the kernel's clock is unsupported
 * (errno 5). No source names it (AnyPS5 1891347 Export.cpp:22-31 names 0x80B50002 onward
 * only); the name is Ariel's, from its observed meaning (research/libSceRtc-spec.md,
 * "sceRtcGetCurrentNetworkTick"). */
#define RTC_ERROR_NETWORK_CLOCK_UNAVAILABLE ((int)0x80B50001)

/* sceRtcGetCurrentNetworkTick(SceRtcTick *tick): the network-synchronised clock (kernel clock
 * 0x10, AnyPS5 1891347 docs/dev/debt/libSceRtc.md:17). Ariel has no network time service (PSN
 * offline, docs/PS5-ALIGNMENT.md), so it answers as a PS5 with no network setup did: a null
 * pointer 0x80B50002, else 0x80B50001 (measured on firmware 11.60, payload process,
 * docs/dev/debt/changes/e-docs-rtc-network-ticks-measured.md:3, :5). Nothing is written: whether
 * the console writes the tick on that error is not known. Class B. Title F (eboot.bin va 0x704a085)
 * falls back to sceRtcGetCurrentTick on any non-zero answer. */
int sceRtcGetCurrentNetworkTick(uint64_t *tick)
{
	ARIEL_CALL_HOT("%p", (void *)tick);
	if (!tick)
		return RTC_ERROR_INVALID_POINTER;
	return RTC_ERROR_NETWORK_CLOCK_UNAVAILABLE;
}

/*
 * Lot 3: dates, ticks, local time and RFC 3339 text, written from the clean-room specification
 * research/clean-room/rtc.md (2026-12-21, its section numbers below; decisions R1-R4 taken as
 * recommended) and public documents: the proleptic Gregorian calendar, H. Hinnant's public-domain
 * "chrono-Compatible Low-Level Date Algorithms" (days_from_civil / civil_from_days), RFC 3339
 * section 5.6. Local time goes through libkernel's own conversions (kernel_tz.c, spec R1), so the
 * whole system has one zone rule: glibc's TZ, else /etc/localtime, the offset at the instant.
 */
#include <stdbool.h>
#include <string.h>

/* libkernel (kernel_tz.c): the block and the last argument are optional, passed as NULL here */
int sceKernelConvertUtcToLocaltime(int64_t utc, int64_t *local, void *tz, int32_t *dst);
int sceKernelConvertLocaltimeToUtc(int64_t local, int64_t reserved, int64_t *utc, void *tz, int32_t *dst);

/* the error codes (spec 4; two emulators agree, rank 5) */
#define RTC_ERROR_INVALID_VALUE       ((int)0x80B50003)
#define RTC_ERROR_BAD_PARSE           ((int)0x80B50007)
#define RTC_ERROR_INVALID_YEAR        ((int)0x80B50008)
#define RTC_ERROR_INVALID_MONTH       ((int)0x80B50009)
#define RTC_ERROR_INVALID_DAY         ((int)0x80B5000A)
#define RTC_ERROR_INVALID_HOUR        ((int)0x80B5000B)
#define RTC_ERROR_INVALID_MINUTE      ((int)0x80B5000C)
#define RTC_ERROR_INVALID_SECOND      ((int)0x80B5000D)
#define RTC_ERROR_INVALID_MICROSECOND ((int)0x80B5000E)

#define RTC_TICKS_PER_DAY      (86400ull * RTC_TICKS_PER_SECOND)
/* the days of years 1..9999 (calendar arithmetic, spec 2): the first tick past them is year 10000 */
#define RTC_DAYS_TO_10000      3652059ull
#define RTC_LAST_TICK          (RTC_DAYS_TO_10000 * RTC_TICKS_PER_DAY - 1)
#define RTC_UNIX_EPOCH_SECONDS ((int64_t)(RTC_UNIX_EPOCH_DAYS * 86400ull))

/* SceRtcDateTime, the title's 16 bytes (spec 2) */
struct rtc_date {
	uint16_t year, month, day, hour, minute, second;
	uint32_t microsecond;
};
_Static_assert(sizeof(struct rtc_date) == 16, "SceRtcDateTime");

/* --- the calendar (proleptic Gregorian, spec 2) --- */

static bool is_leap(int64_t y)
{
	return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

static unsigned days_in_month(int64_t y, unsigned m)
{
	static const uint8_t len[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	return len[m - 1] + (m == 2 && is_leap(y));
}

/* the day number of y-m-d counted from 0001-01-01 = 0: Hinnant's days_from_civil (days from
 * 1970-01-01) moved by 1970-01-01's own number, 719162 (spec 2) */
static int64_t day_number(int64_t y, unsigned m, unsigned d)
{
	y -= m <= 2;
	int64_t era = (y >= 0 ? y : y - 399) / 400;
	unsigned yoe = (unsigned)(y - era * 400);
	unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
	unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + (int64_t)doe - 719468 + (int64_t)RTC_UNIX_EPOCH_DAYS;
}

/* the inverse: Hinnant's civil_from_days on a day number counted from 0001-01-01 */
static void civil_date(int64_t n, int64_t *y, unsigned *m, unsigned *d)
{
	int64_t z = n - (int64_t)RTC_UNIX_EPOCH_DAYS + 719468;
	int64_t era = (z >= 0 ? z : z - 146096) / 146097;
	unsigned doe = (unsigned)(z - era * 146097);
	unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	unsigned mp = (5 * doy + 2) / 153;
	*d = doy - (153 * mp + 2) / 5 + 1;
	*m = mp < 10 ? mp + 3 : mp - 9;
	*y = (int64_t)yoe + era * 400 + (*m <= 2);
}

/* the date check (spec 2): the first failing rule answers, in the console's order */
static int check_date(const struct rtc_date *t)
{
	if (t->year < 1 || t->year > 9999)
		return RTC_ERROR_INVALID_YEAR;
	if (t->month < 1 || t->month > 12)
		return RTC_ERROR_INVALID_MONTH;
	if (t->day < 1 || t->day > days_in_month(t->year, t->month))
		return RTC_ERROR_INVALID_DAY;
	if (t->hour > 23)
		return RTC_ERROR_INVALID_HOUR;
	if (t->minute > 59)
		return RTC_ERROR_INVALID_MINUTE;
	if (t->second > 59)
		return RTC_ERROR_INVALID_SECOND;
	if (t->microsecond > 999999)
		return RTC_ERROR_INVALID_MICROSECOND;
	return 0;
}

/* the tick of a date that passed check_date */
static uint64_t tick_of(const struct rtc_date *t)
{
	uint64_t secs = ((uint64_t)t->hour * 60 + t->minute) * 60 + t->second;
	return (uint64_t)day_number(t->year, t->month, t->day) * RTC_TICKS_PER_DAY +
	       secs * RTC_TICKS_PER_SECOND + t->microsecond;
}

/* the date of any tick; the structure keeps the low 16 bits of the year (spec 3, sceRtcSetTick) */
static void date_of(uint64_t tick, struct rtc_date *t)
{
	int64_t y;
	unsigned m, d;
	uint64_t in_day = tick % RTC_TICKS_PER_DAY, secs = in_day / RTC_TICKS_PER_SECOND;
	civil_date((int64_t)(tick / RTC_TICKS_PER_DAY), &y, &m, &d);
	t->year = (uint16_t)y;
	t->month = (uint16_t)m;
	t->day = (uint16_t)d;
	t->hour = (uint16_t)(secs / 3600);
	t->minute = (uint16_t)(secs / 60 % 60);
	t->second = (uint16_t)(secs % 60);
	t->microsecond = (uint32_t)(in_day % RTC_TICKS_PER_SECOND);
}

/* --- local time (spec R1: libkernel's conversions, in whole seconds) --- */

/* the Unix second a tick falls in (rounded down, also before 1970) */
static int64_t unix_second(uint64_t tick)
{
	return (int64_t)(tick / RTC_TICKS_PER_SECOND) - RTC_UNIX_EPOCH_SECONDS;
}

/* the tick moved by `delta` seconds, the microseconds unchanged; INVALID_VALUE outside 0 .. the
 * last tick of 9999, nothing written then (spec 3) */
static int moved(uint64_t tick, int64_t delta, uint64_t *out)
{
	uint64_t mag = (uint64_t)(delta < 0 ? -delta : delta) * RTC_TICKS_PER_SECOND;
	if (delta < 0 ? mag > tick : mag > RTC_LAST_TICK - tick)
		return RTC_ERROR_INVALID_VALUE;
	*out = delta < 0 ? tick - mag : tick + mag;
	return 0;
}

/* UTC tick -> local tick: the zone's offset at that instant */
static int to_local(uint64_t utc, uint64_t *local)
{
	if (utc > RTC_LAST_TICK)
		return RTC_ERROR_INVALID_VALUE;
	int64_t s = unix_second(utc), l = s;
	sceKernelConvertUtcToLocaltime(s, &l, NULL, NULL);
	return moved(utc, l - s, local);
}

/* local tick -> UTC tick: the offset at the resulting UTC instant; a repeated or skipped local
 * time follows libkernel's rule (RFC 5545 section 3.3.5, kernel_tz.md T3) */
static int to_utc(uint64_t local, uint64_t *utc)
{
	if (local > RTC_LAST_TICK)
		return RTC_ERROR_INVALID_VALUE;
	int64_t s = unix_second(local), u = s;
	sceKernelConvertLocaltimeToUtc(s, 0, &u, NULL, NULL);
	return moved(local, u - s, utc);
}

/* --- the exports (spec 3) --- */

int sceRtcIsLeapYear(int year)
{
	ARIEL_CALL_HOT("%d", year);
	if (year < 1)
		return RTC_ERROR_INVALID_YEAR;
	return is_leap(year);
}

/* month, then year, then day (the measured order, spec 3); 0 Sunday .. 6 Saturday, counted from
 * 0001-01-01, a Monday */
int sceRtcGetDayOfWeek(int year, int month, int day)
{
	ARIEL_CALL_HOT("%d, %d, %d", year, month, day);
	if (month < 1 || month > 12)
		return RTC_ERROR_INVALID_MONTH;
	if (year < 1 || year > 9999)
		return RTC_ERROR_INVALID_YEAR;
	if (day < 1 || (unsigned)day > days_in_month(year, (unsigned)month))
		return RTC_ERROR_INVALID_DAY;
	return (int)((day_number(year, (unsigned)month, (unsigned)day) + 1) % 7);
}

int sceRtcGetTickResolution(void)
{
	ARIEL_CALL("");
	return (int)RTC_TICKS_PER_SECOND;
}

int sceRtcGetTick(const struct rtc_date *time, uint64_t *tick)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)time, (void *)tick);
	if (!time || !tick)
		return RTC_ERROR_INVALID_POINTER;
	int rc = check_date(time);
	if (rc)
		return rc;
	*tick = tick_of(time);
	return 0;
}

int sceRtcSetTick(struct rtc_date *time, const uint64_t *tick)
{
	ARIEL_CALL_HOT("%p, %p", (void *)time, (const void *)tick);
	if (!time || !tick)
		return RTC_ERROR_INVALID_POINTER;
	date_of(*tick, time);
	return 0;
}

/* whole seconds since 1970 in 64 bits; a valid date before 1970 writes 0 and answers
 * INVALID_YEAR (spec R3) */
int sceRtcGetTime_t(const struct rtc_date *time, int64_t *seconds)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)time, (void *)seconds);
	if (!time || !seconds)
		return RTC_ERROR_INVALID_POINTER;
	int rc = check_date(time);
	if (rc)
		return rc;
	uint64_t tick = tick_of(time);
	if (tick < RTC_UNIX_EPOCH_TICK) {
		*seconds = 0;
		return RTC_ERROR_INVALID_YEAR;
	}
	*seconds = unix_second(tick);
	return 0;
}

int sceRtcGetCurrentClockLocalTime(struct rtc_date *time)
{
	ARIEL_CALL_HOT("%p", (void *)time);
	if (!time)
		return RTC_ERROR_INVALID_POINTER;
	uint64_t local;
	int rc = to_local(ariel_rtc_current_tick(), &local);
	if (rc)
		return rc;
	date_of(local, time);
	return 0;
}

/* sceRtcGetCurrentClock(time, time_zone_minutes): the current UTC tick moved by the given zone
 * offset in minutes (AnyPS5 Export.cpp:539-546; a null pointer INVALID_POINTER, a tick outside
 * 1..9999 after the shift INVALID_VALUE; title F's first libSceRtc call, NID 8lfvnRMqwEM). */
int sceRtcGetCurrentClock(struct rtc_date *time, int time_zone_minutes)
{
	ARIEL_CALL_HOT("%p, %d", (void *)time, time_zone_minutes);
	if (!time)
		return RTC_ERROR_INVALID_POINTER;
	uint64_t tick = ariel_rtc_current_tick();
	if (tick > RTC_LAST_TICK)
		return RTC_ERROR_INVALID_VALUE;
	const int64_t unit = 60ll * (int64_t)RTC_TICKS_PER_SECOND;
	int64_t count = time_zone_minutes;
	if (count != 0 && (count > INT64_MAX / unit || count < INT64_MIN / unit))
		return RTC_ERROR_INVALID_VALUE;
	int64_t delta = count * unit;
	if (delta < 0 ? tick < (uint64_t)(-(delta + 1)) + 1 : RTC_LAST_TICK - tick < (uint64_t)delta)
		return RTC_ERROR_INVALID_VALUE;
	tick = (uint64_t)((int64_t)tick + delta);
	date_of(tick, time);
	return 0;
}

/* sceRtcSetTime_t(time, seconds): the date of whole seconds since 1970-01-01 00:00:00 UTC, as
 * AnyPS5 Export.cpp:602-614 (negative seconds INVALID_VALUE before the null check; the tick
 * wraps as the 64-bit product does). NID bDEVVP4bTjQ. */
int sceRtcSetTime_t(struct rtc_date *time, int64_t seconds)
{
	ARIEL_CALL_HOT("%p, %lld", (void *)time, (long long)seconds);
	if (seconds < 0)
		return RTC_ERROR_INVALID_VALUE;
	if (!time)
		return RTC_ERROR_INVALID_POINTER;
	uint64_t tick = RTC_UNIX_EPOCH_TICK + (uint64_t)seconds * RTC_TICKS_PER_SECOND;
	date_of(tick, time);
	return 0;
}

int sceRtcConvertUtcToLocalTime(const uint64_t *utc, uint64_t *local)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)utc, (void *)local);
	if (!utc || !local)
		return RTC_ERROR_INVALID_POINTER;
	return to_local(*utc, local);
}

int sceRtcConvertLocalTimeToUtc(const uint64_t *local, uint64_t *utc)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)local, (void *)utc);
	if (!local || !utc)
		return RTC_ERROR_INVALID_POINTER;
	return to_utc(*local, utc);
}

/* YYYY-MM-DDThh:mm:ss.ff, then Z or the zone as +-hh:mm: at most 29 bytes with the NUL (spec 3).
 * The year is checked as the console checks it, on its 16-bit field (spec R2). */
int sceRtcFormatRFC3339(char *text, const uint64_t *utc, int zone_minutes)
{
	ARIEL_CALL("%p, %p, %d", (void *)text, (const void *)utc, zone_minutes);
	if (!text)
		return RTC_ERROR_INVALID_POINTER;
	uint64_t tick = utc ? *utc : ariel_rtc_current_tick();
	if (zone_minutes < -1439 || zone_minutes > 1439)
		return RTC_ERROR_INVALID_VALUE;
	int zone_abs = zone_minutes < 0 ? -zone_minutes : zone_minutes;
	uint64_t shift = (uint64_t)zone_abs * 60 * RTC_TICKS_PER_SECOND;
	if (zone_minutes < 0 ? shift > tick : shift > UINT64_MAX - tick)
		return RTC_ERROR_INVALID_VALUE;
	tick = zone_minutes < 0 ? tick - shift : tick + shift;
	struct rtc_date t;
	date_of(tick, &t);
	if (t.year < 1 || t.year > 9999)
		return RTC_ERROR_INVALID_YEAR;
	char out[32];
	int n = snprintf(out, sizeof out, "%04u-%02u-%02uT%02u:%02u:%02u.%02u", t.year, t.month, t.day,
			 t.hour, t.minute, t.second, t.microsecond / 10000);
	if (zone_minutes == 0)
		snprintf(out + n, sizeof out - (size_t)n, "Z");
	else
		snprintf(out + n, sizeof out - (size_t)n, "%c%02d:%02d", zone_minutes < 0 ? '-' : '+',
			 zone_abs / 60, zone_abs % 60);
	memcpy(text, out, strlen(out) + 1);
	return 0;
}

/* exactly `count` decimal digits at the cursor, or false */
static bool take_digits(const char **p, int count, unsigned *value)
{
	unsigned v = 0;
	for (int i = 0; i < count; i++) {
		char c = (*p)[i];
		if (c < '0' || c > '9')
			return false;
		v = v * 10 + (unsigned)(c - '0');
	}
	*p += count;
	*value = v;
	return true;
}

/* one of two characters at the cursor, or false */
static bool take_char(const char **p, char a, char b)
{
	if (**p != a && **p != b)
		return false;
	(*p)++;
	return true;
}

/* RFC 3339 section 5.6 date-time, read from the start, with spec 3's leniencies: no digit after
 * the dot, digits past the sixth ignored, the offset's range unchecked (spec 4 items 2-3) */
int sceRtcParseRFC3339(uint64_t *utc, const char *text)
{
	ARIEL_CALL("%p, %p", (void *)utc, (const void *)text);
	if (!utc || !text)
		return RTC_ERROR_INVALID_POINTER;
	const char *p = text;
	unsigned y, mo, d, h, mi, s, oh = 0, om = 0;
	if (!(take_digits(&p, 4, &y) && take_char(&p, '-', '-') && take_digits(&p, 2, &mo) &&
	      take_char(&p, '-', '-') && take_digits(&p, 2, &d) && take_char(&p, 'T', 't') &&
	      take_digits(&p, 2, &h) && take_char(&p, ':', ':') && take_digits(&p, 2, &mi) &&
	      take_char(&p, ':', ':') && take_digits(&p, 2, &s)))
		return RTC_ERROR_BAD_PARSE;
	uint32_t us = 0;
	if (take_char(&p, '.', '.')) {
		/* the first six digits are the microseconds, a missing one counts as 0 */
		uint32_t place = 100000;
		for (; *p >= '0' && *p <= '9'; p++) {
			us += (uint32_t)(*p - '0') * place;
			place /= 10;
		}
	}
	int64_t east_minutes = 0;
	if (!take_char(&p, 'Z', 'z')) {
		if (*p != '+' && *p != '-')
			return RTC_ERROR_BAD_PARSE;
		int sign = *p++ == '-' ? -1 : 1;
		if (!(take_digits(&p, 2, &oh) && take_char(&p, ':', ':') && take_digits(&p, 2, &om)))
			return RTC_ERROR_BAD_PARSE;
		east_minutes = sign * (int64_t)(oh * 60 + om);
	}
	/* subtracted modulo 2^64 (spec 3: a negative result wraps) */
	uint64_t east = (uint64_t)east_minutes * 60 * RTC_TICKS_PER_SECOND;
	struct rtc_date t = { (uint16_t)y, (uint16_t)mo, (uint16_t)d, (uint16_t)h, (uint16_t)mi, (uint16_t)s, us };
	int rc = check_date(&t);
	if (rc == RTC_ERROR_INVALID_SECOND && s == 60) {
		/* a leap second: success, the date not stored, the tick still moved (spec 3, rank 4) */
		*utc -= east;
		return 0;
	}
	if (rc)
		return rc;
	*utc = tick_of(&t) - east;
	return 0;
}
