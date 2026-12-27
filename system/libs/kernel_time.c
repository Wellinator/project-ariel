// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel / libScePosix: the errno cell and the clocks
 * (research/libkernel-spec/time_process.md; written in call order).
 *
 * __error: the title's libc.prx and Ariel's libkernel share one per-thread int holding FreeBSD
 * numbers, never glibc's errno (Ariel's own glibc calls would overwrite it with Linux numbers). It
 * lives in Ariel's per-thread area at the bottom of the loader's only TLS block (process.h), the
 * first of the two placements the spec leaves open (the other, a pthread key, costs a call per
 * access and libc.prx calls __error often).
 *
 * The POSIX entries return -1 and set that errno; the sce entries return 0x80020000 | errno.
 * Clock ids are FreeBSD's (time_process.md, "Clock ids"; AnyPS5 6c1efc7
 * core/libs/tests/GuestFreebsdClocks.cpp:16-29) and always translated: Linux CLOCK_MONOTONIC is 1.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <sys/resource.h>
#include <string.h>
#include <time.h>

#include "process.h"

#define BSD_EFAULT      14
#define BSD_EINVAL      22

int *__error(void)
{
	/* no ARIEL_CALL: libc.prx calls it constantly */
	return &ariel_thread()->errno_bsd;
}

static int posix_fail(int e)
{
	ariel_thread()->errno_bsd = e;
	return -1;
}

static int sce(int e) { return e ? (int)(0x80020000u | (unsigned)e) : 0; }

struct ps5_timespec { int64_t tv_sec, tv_nsec; };
struct ps5_timeval { int64_t tv_sec, tv_usec; };
struct ps5_timezone { int32_t tz_minuteswest, tz_dsttime; };

static void from_tv(struct ps5_timespec *tp, int64_t sec, int64_t usec)
{
	tp->tv_sec = sec + usec / 1000000;
	tp->tv_nsec = usec % 1000000 * 1000;
}

/* clock_gettime's model (time_process.md, clock_gettime; AnyPS5 Time.cpp:485-599): a FreeBSD
 * errno, 0 ok */
static int read_clock(int id, struct ps5_timespec *tp)
{
	if (!tp)
		return BSD_EFAULT;
	clockid_t c;
	switch (id) {
	case 0: case 9: c = CLOCK_REALTIME; break;                       /* REALTIME, _PRECISE */
	case 10: case 13: c = CLOCK_REALTIME_COARSE; break;              /* _FAST, SECOND */
	case 4: case 5: case 7: case 11: c = CLOCK_MONOTONIC; break;     /* MONOTONIC, UPTIME, _PRECISE */
	case 8: case 12: c = CLOCK_MONOTONIC; break;                     /* the FAST ids: open question */
	case 14: c = CLOCK_THREAD_CPUTIME_ID; break;
	case 15: c = CLOCK_PROCESS_CPUTIME_ID; break;
	case 1: case 2: {                                                /* VIRTUAL, PROF */
		struct rusage ru;
		getrusage(RUSAGE_SELF, &ru);
		int64_t us = ru.ru_utime.tv_sec * 1000000 + ru.ru_utime.tv_usec;
		if (id == 2)
			us += ru.ru_stime.tv_sec * 1000000 + ru.ru_stime.tv_usec;
		from_tv(tp, 0, us);
		return 0;
	}
	default:
		/* a CPU-clock id (bit 31 | a thread id, pthread_getcpuclockid): that thread's CPU time
		 * (batch3.md); a thread that is gone, or another id, EINVAL */
		if (((unsigned)id & 0x80000000u) && !ariel_thread_cpu_clock(id & 0x7fffffff, &c))
			break;
		printf("[warn] clock_gettime: clock id %#x not supported%s; EINVAL\n", (unsigned)id,
		       (unsigned)id & 0x80000000u ? " (a CPU clock of no running thread)" : "");
		return BSD_EINVAL;
	}
	struct timespec t;
	if (clock_gettime(c, &t))
		return BSD_EINVAL;
	tp->tv_sec = t.tv_sec;
	tp->tv_nsec = id == 13 ? 0 : t.tv_nsec;  /* SECOND: whole seconds (AnyPS5, FreeBSD) */
	return 0;
}

int ariel_clock_gettime(int id, struct ps5_timespec *tp)
{
	ARIEL_CALL_HOT("%d, %p", id, (void *)tp);
	int e = read_clock(id, tp);
	return e ? posix_fail(e) : 0;
}

int sceKernelClockGettime(int id, struct ps5_timespec *tp)
{
	ARIEL_CALL_HOT("%d, %p", id, (void *)tp);
	return sce(read_clock(id, tp));
}

static int read_tod(struct ps5_timeval *tv)
{
	if (!tv)
		return BSD_EFAULT;
	struct timespec t;
	clock_gettime(CLOCK_REALTIME, &t);
	tv->tv_sec = t.tv_sec;
	tv->tv_usec = t.tv_nsec / 1000;
	return 0;
}

int ariel_gettimeofday(struct ps5_timeval *tv, struct ps5_timezone *tz)
{
	ARIEL_CALL_HOT("%p, %p", (void *)tv, (void *)tz);
	if (tv && read_tod(tv))
		return posix_fail(BSD_EFAULT);
	if (tz)
		tz->tz_minuteswest = 0, tz->tz_dsttime = 0;     /* all zeros (AnyPS5 Time.cpp:604-628) */
	return 0;
}

int sceKernelGettimeofday(struct ps5_timeval *tv)
{
	ARIEL_CALL_HOT("%p", (void *)tv);
	return sce(read_tod(tv));
}

/* ---- process time and sleeps (time_process.md) ---- */

/* the process's start, taken before main (both sources count from process start) */
static uint64_t g_start_ns, g_start_tsc;
static uint64_t g_tsc_hz;
static pthread_once_t g_tsc_once = PTHREAD_ONCE_INIT;

static uint64_t now_ns(clockid_t c)
{
	struct timespec t;
	clock_gettime(c, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static uint64_t rdtsc(void) { return __builtin_ia32_rdtsc(); }

__attribute__((constructor)) static void time_start(void)
{
	g_start_ns = now_ns(CLOCK_MONOTONIC);
	g_start_tsc = rdtsc();
}

/* one TSC frequency for the process: TSC ticks against CLOCK_MONOTONIC_RAW over 20 ms, as AnyPS5
 * calibrates (Time.cpp:858-874; it also pins the CPU: Zen 2's TSC is invariant and synchronised,
 * so Ariel does not); rounded to 1 kHz. The PS5's own value is not in the sources. */
static void tsc_calibrate(void)
{
	uint64_t n0 = now_ns(CLOCK_MONOTONIC_RAW), t0 = rdtsc();
	struct timespec d = { 0, 20 * 1000 * 1000 };
	while (clock_nanosleep(CLOCK_MONOTONIC, 0, &d, &d) == EINTR)
		;
	uint64_t n1 = now_ns(CLOCK_MONOTONIC_RAW), t1 = rdtsc();
	g_tsc_hz = (uint64_t)((double)(t1 - t0) * 1e9 / (double)(n1 - n0) / 1000.0 + 0.5) * 1000;
	printf("[time] TSC frequency measured: %llu Hz (over %.3f ms)\n", (unsigned long long)g_tsc_hz,
	       (double)(n1 - n0) / 1e6);
}

uint64_t sceKernelGetProcessTimeCounterFrequency(void)
{
	ARIEL_CALL_HOT("");
	pthread_once(&g_tsc_once, tsc_calibrate);
	return g_tsc_hz;
}

uint64_t sceKernelGetProcessTimeCounter(void)
{
	/* no ARIEL_CALL: a frame-timing call */
	return rdtsc() - g_start_tsc;
}

uint64_t ariel_process_start_us(void)
{
	return g_start_ns / 1000;
}

uint64_t sceKernelGetProcessTime(void)
{
	return (now_ns(CLOCK_MONOTONIC) - g_start_ns) / 1000;
}

static void sleep_ns(uint64_t ns)
{
	struct timespec d = { (time_t)(ns / 1000000000ull), (long)(ns % 1000000000ull) };
	while (clock_nanosleep(CLOCK_MONOTONIC, 0, &d, &d) == EINTR)
		;
}

/* the sce sleeps: cancellation points checked before and after only, never woken (threads-cancel.md;
 * AnyPS5 Time.cpp:361-369, 394-396, 905) */
static void sleep_checked(uint64_t ns, const char *point)
{
	ariel_cancel_check(point);
	sleep_ns(ns);
	ariel_cancel_check(point);
}

int sceKernelUsleep(unsigned int us)
{
	ARIEL_CALL_HOT("%u", us);
	sleep_checked((uint64_t)us * 1000, "sceKernelUsleep");
	return 0;
}

/* usleep (AnyPS5 Time/Time.cpp:406-409, batch3.md): the whole time (the PS5's useconds_t is 32
 * bits), 0. A cancellation point a cancel wakes, whatever the length (research/clean-room/pthread.md,
 * decision 1) */
int ariel_usleep(unsigned int us)
{
	ARIEL_CALL_HOT("%u", us);
	ariel_cancel_sleep((uint64_t)us * 1000, "usleep");
	return 0;
}

/* sleep (Hb, Hc): the whole time, 0 (AnyPS5 5e58891 Pthread/Posix/Thread.cpp:522-536); a
 * cancellation point a cancel wakes, as usleep above */
unsigned ariel_sleep(unsigned seconds)
{
	ARIEL_CALL("%u", seconds);
	ariel_cancel_sleep((uint64_t)seconds * 1000000000ull, "sleep");
	return 0;
}

/* sce form: the whole time, rmtp untouched (AnyPS5 Time.cpp:390-393); a cancellation point checked
 * before and after only; null request EFAULT, tv_nsec outside 0..999999999 EINVAL */
int sceKernelNanosleep(const struct ps5_timespec *rq, struct ps5_timespec *rm)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)rq, (void *)rm);
	if (!rq)
		return sce(BSD_EFAULT);
	if (rq->tv_nsec < 0 || rq->tv_nsec > 999999999)
		return sce(BSD_EINVAL);
	if (rq->tv_sec > 0 || rq->tv_nsec > 0)
		sleep_checked((uint64_t)(rq->tv_sec > 0 ? rq->tv_sec : 0) * 1000000000ull + (uint64_t)rq->tv_nsec,
			      "sceKernelNanosleep");
	else
		ariel_cancel_check("sceKernelNanosleep");   /* SleepUntilComplete(0) checks (Time.cpp:361-365) */
	return 0;
}

/* POSIX form (nanosleep and _nanosleep): -1 and errno (EFAULT 14, EINVAL 22); a negative tv_sec
 * returns at once and the sleep is capped at INT32_MAX / 2 s; rmtp untouched (AnyPS5
 * Time.cpp:369-412). A cancellation point a cancel wakes, whatever the length
 * (research/clean-room/pthread.md, decision 1); as in the source a signal does not end it early (no
 * EINTR) */
int ariel_nanosleep(const struct ps5_timespec *rq, struct ps5_timespec *rm)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)rq, (void *)rm);
	(void)rm;
	if (!rq)
		return posix_fail(BSD_EFAULT);
	if (rq->tv_nsec < 0 || rq->tv_nsec > 999999999)
		return posix_fail(BSD_EINVAL);
	if (rq->tv_sec < 0)
		return 0;
	int64_t sec = rq->tv_sec > INT32_MAX / 2 ? INT32_MAX / 2 : rq->tv_sec;
	ariel_cancel_sleep((uint64_t)sec * 1000000000ull + (uint64_t)rq->tv_nsec, "nanosleep");
	return 0;
}

/* ---- fixed-value process flags (time_process.md) ---- */

/* sceKernelGetOperationMode: mode 2, submode 0 (AnyPS5 System/src/Process.cpp:1278-1283; not in
 * Kyty). The meaning of the values is not in the sources (open). */
void sceKernelGetOperationMode(int *mode, int *submode)
{
	ARIEL_CALL("%p, %p", (void *)mode, (void *)submode);
	if (!mode || !submode) {
		printf("[warn] %s: a null output; nothing written\n", __func__);
		return;
	}
	*mode = 2;
	*submode = 0;
}

/* sceKernelIsTrinityMode: 0 (AnyPS5 Process.cpp:1270-1272; not in Kyty) */
int sceKernelIsTrinityMode(void)
{
	ARIEL_CALL("");
	return 0;
}

/* sceKernelHasTrinityMode: 0, a title running on the base console (not the PS5 Pro "Trinity" mode).
 * NID yu17wG8L5FI (ps5rs/aerolib NID database); title F calls it during start-up. */
int sceKernelHasTrinityMode(void)
{
	ARIEL_CALL("");
	return 0;
}

/* sceKernelIsAuthenticTrinity: 0, the hardware is not a PS5 Pro (NID X0HkB92+NRE). */
int sceKernelIsAuthenticTrinity(void)
{
	ARIEL_CALL("");
	return 0;
}

/* getargc / getargv: the process's command line. The loader starts every title as eboot.bin with
 * no arguments (system/loader/ariel_run.c's params block). title F imports both. */
static char *g_ariel_argv[] = { (char *)"eboot.bin", NULL };
int getargc(void)
{
	ARIEL_CALL("");
	return 1;
}
char **getargv(void)
{
	ARIEL_CALL("");
	return g_ariel_argv;
}

/* sceKernelSetGPO: the bits are kept (for a later sceKernelGetGPI) and logged when they change
 * (AnyPS5 Process.cpp:171, 944-950; Kyty LibKernel.cpp:437-442 prints them) */
static uint32_t g_gpo;
void sceKernelSetGPO(uint32_t bits)
{
	ARIEL_CALL_HOT("%#x", bits);
	uint32_t old = __atomic_exchange_n(&g_gpo, bits, __ATOMIC_RELAXED);
	if (old != bits)
		printf("[gpo] %#x -> %#x\n", old, bits);
}

/* sceKernelGetGPI: the general-purpose input bits, the counterpart of sceKernelSetGPO's outputs; what
 * they read on a PS5 is not in the sources. shadPS4 4788f0b kernel.cpp:230-234 answers 0 ("stubbed on
 * non-devkit consoles"), AnyPS5 1891347 Process.cpp:1092-1094 the bits last given to SetGPO (0 until
 * then; unverified on a retail console, its docs/dev/debt/changes/feat-libkernel-sys-get-gpi.md:7).
 * Ariel answers the 0 both give while no output bit is set; after a SetGPO with bits the two differ
 * and the run stops by name (libkernel-spec/time_process.md, sceKernelGetGPI) */
uint64_t sceKernelGetGPI(void)
{
	ARIEL_CALL_HOT("");
	if (__atomic_load_n(&g_gpo, __ATOMIC_RELAXED))
		ariel_stop("sceKernelGetGPI after sceKernelSetGPO set bits: shadPS4 answers 0, AnyPS5 the bits; "
			   "the console is not measured (not supported yet)\n");
	return 0;
}

/* ---- batch 2 (research/import-coverage/status.md) ---- */

/* the raw TSC and its frequency (AnyPS5 Time/Time.cpp:854-877: the host's rdtsc, the rate measured
 * once): the process time counter's source and rate, without the start subtracted */
uint64_t sceKernelReadTsc(void)
{
	/* no ARIEL_CALL: a frame-timing call */
	return rdtsc();
}

uint64_t sceKernelGetTscFrequency(void)
{
	return sceKernelGetProcessTimeCounterFrequency();
}

/* the whole time, 0 (AnyPS5 Time.cpp:880-884, 905; Kyty Pthread.cpp:2443); a cancellation point
 * checked before and after only */
unsigned sceKernelSleep(unsigned seconds)
{
	ARIEL_CALL("%u", seconds);
	sleep_checked((uint64_t)seconds * 1000000000ull, "sceKernelSleep");
	return 0;
}

/* getrusage: who -1 children (all zeros), 0 the process, 1 the calling thread; another who EINVAL,
 * a null pointer EFAULT, as -1 and the title's errno (AnyPS5 System/src/Process.cpp:1074-1100).
 * FreeBSD's struct rusage (0x90 bytes: two timevals, then 14 longs from maxrss to nivcsw,
 * AnyPS5 include/Api.hpp:63) has the layout of Linux x86-64's, field for field; Linux's own
 * figures are copied (maxrss in KiB on both) */
struct ps5_rusage { struct ps5_timeval utime, stime; int64_t l[14]; };
_Static_assert(sizeof(struct ps5_rusage) == 0x90, "FreeBSD's struct rusage");
_Static_assert(sizeof(struct rusage) == 0x90, "Linux x86-64's struct rusage");

int ariel_getrusage(int who, struct ps5_rusage *ru)
{
	ARIEL_CALL("%d, %p", who, (void *)ru);
	if (who != -1 && who != 0 && who != 1)
		return posix_fail(BSD_EINVAL);
	if (!ru)
		return posix_fail(BSD_EFAULT);
	memset(ru, 0, sizeof *ru);
	if (who == -1)
		return 0;
	struct rusage r;
	if (getrusage(who == 0 ? RUSAGE_SELF : RUSAGE_THREAD, &r))
		return posix_fail(BSD_EINVAL);
	memcpy(ru, &r, sizeof *ru);
	return 0;
}
