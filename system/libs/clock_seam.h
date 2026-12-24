/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the clock seam: every time read, sleep, condition-variable wait / wake and thread
 * start of the libraries that judge time (system/libs/videoout.c, system/libs/kernel_equeue.c)
 * goes through these calls, so a test build can run them on a virtual clock instead of the host's.
 *
 * Without ARIEL_VCLOCK (every build today) each call is exactly the POSIX call it replaces, static
 * inline: CLOCK_MONOTONIC in nanoseconds, the absolute clock_nanosleep loop retried on EINTR,
 * nanosleep / usleep, pthread_cond_*, pthread_create. Absolute times are CLOCK_MONOTONIC
 * nanoseconds; the condition variables waited on with clk_cond_timedwait() are the callers' own,
 * initialised with pthread_condattr_setclock(CLOCK_MONOTONIC) as before.
 *
 * With ARIEL_VCLOCK the same calls are only declared here; their virtual-clock bodies live in
 * system/libs/vclock.c (its rules: that file's header and tools/README.md, "The virtual clock").
 * Only test_vclock defines ARIEL_VCLOCK so far. Each parking call is then a macro that passes its
 * call site (__FILE__, __LINE__) to the watchdog's report.
 *
 * clk_tsc() is the time-stamp counter (videoout.c's vblank status): rdtsc in production; on the
 * virtual clock the virtual nanoseconds scaled to CLK_VTSC_HZ. clk_thread_join() is pthread_join
 * (on the virtual clock a join parks until the thread ends).
 *
 * Not through the seam yet (known sites for the virtual-clock step, review of the seam step):
 * videoout.c's sceKernelGetProcessTime / ...Counter / ...Frequency calls (kernel_time.c, the host
 * clock; a test on the virtual clock supplies them, and its counter frequency is CLK_VTSC_HZ);
 * the display backend's own millisecond waits (g_sops.dispatch, g_sops.flip with a budget); the
 * condition variables' init (pthread_condattr_setclock(CLOCK_MONOTONIC), not poisoned). A virtual
 * clock must not start near UINT64_MAX (kernel_equeue.c's deadline adds up to about 4.3e12 ns).
 *
 * The files that include this header poison the raw names right after their last #include: keep
 * every #include above that line.
 */
#ifndef ARIEL_CLOCK_SEAM_H
#define ARIEL_CLOCK_SEAM_H

#include <pthread.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>

#ifdef ARIEL_VCLOCK

/* the virtual clock's own controls (vclock.c): install once, in the thread that becomes its first
 * registered thread, before any thread it must count is started; the limits are the watchdog's
 * (0 keeps a default: 30 real seconds stuck, 300 virtual seconds after the install); a watched
 * mutex held across a park aborts */
void vclock_install(uint64_t start_ns);
void vclock_limits(uint64_t stuck_real_ms, uint64_t runaway_ns);
void vclock_watch_mutex(pthread_mutex_t *m);

/* the virtual time-stamp counter's rate: a fixed test value, not a measured one */
#define CLK_VTSC_HZ 1600000000ull

uint64_t clk_now_ns(void);
uint64_t clk_tsc(void);
void clk_sleep_until_at(uint64_t abs_ns, const char *file, int line);
void clk_sleep_ns_at(uint64_t ns, const char *file, int line);
void clk_sleep_us_at(useconds_t us, const char *file, int line);
int clk_cond_wait_at(pthread_cond_t *cv, pthread_mutex_t *m, const char *file, int line);
int clk_cond_timedwait_at(pthread_cond_t *cv, pthread_mutex_t *m, uint64_t abs_ns, const char *file, int line);
int clk_cond_signal(pthread_cond_t *cv);
int clk_cond_broadcast(pthread_cond_t *cv);
int clk_thread_create(pthread_t *t, const pthread_attr_t *attr, void *(*fn)(void *), void *arg);
int clk_thread_join_at(pthread_t t, void **ret, const char *file, int line);

#define clk_sleep_until(abs_ns)              clk_sleep_until_at((abs_ns), __FILE__, __LINE__)
#define clk_sleep_ns(ns)                     clk_sleep_ns_at((ns), __FILE__, __LINE__)
#define clk_sleep_us(us)                     clk_sleep_us_at((us), __FILE__, __LINE__)
#define clk_cond_wait(cv, m)                 clk_cond_wait_at((cv), (m), __FILE__, __LINE__)
#define clk_cond_timedwait(cv, m, abs_ns)    clk_cond_timedwait_at((cv), (m), (abs_ns), __FILE__, __LINE__)
#define clk_thread_join(t, ret)              clk_thread_join_at((t), (ret), __FILE__, __LINE__)

#else

/* the time-stamp counter, as read before the seam */
static inline uint64_t clk_tsc(void)
{
	return __builtin_ia32_rdtsc();
}

static inline int clk_thread_join(pthread_t t, void **ret)
{
	return pthread_join(t, ret);
}

/* CLOCK_MONOTONIC, in nanoseconds */
static inline uint64_t clk_now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/* until CLOCK_MONOTONIC reaches abs_ns; a signal's EINTR sleeps again to the same time */
static inline void clk_sleep_until(uint64_t abs_ns)
{
	struct timespec ts = { (time_t)(abs_ns / 1000000000ull), (long)(abs_ns % 1000000000ull) };
	while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL))
		;
}

/* a relative sleep (nanosleep: a signal ends it early, as before) */
static inline void clk_sleep_ns(uint64_t ns)
{
	struct timespec ts = { (time_t)(ns / 1000000000ull), (long)(ns % 1000000000ull) };
	nanosleep(&ts, NULL);
}

/* a relative sleep in microseconds (usleep: a signal ends it early, as before) */
static inline void clk_sleep_us(useconds_t us)
{
	usleep(us);
}

static inline int clk_cond_wait(pthread_cond_t *cv, pthread_mutex_t *m)
{
	return pthread_cond_wait(cv, m);
}

/* abs_ns on the condition variable's clock: CLOCK_MONOTONIC for every caller */
static inline int clk_cond_timedwait(pthread_cond_t *cv, pthread_mutex_t *m, uint64_t abs_ns)
{
	struct timespec ts = { (time_t)(abs_ns / 1000000000ull), (long)(abs_ns % 1000000000ull) };
	return pthread_cond_timedwait(cv, m, &ts);
}

static inline int clk_cond_signal(pthread_cond_t *cv)
{
	return pthread_cond_signal(cv);
}

static inline int clk_cond_broadcast(pthread_cond_t *cv)
{
	return pthread_cond_broadcast(cv);
}

static inline int clk_thread_create(pthread_t *t, const pthread_attr_t *attr, void *(*fn)(void *), void *arg)
{
	return pthread_create(t, attr, fn, arg);
}

#endif

#endif
