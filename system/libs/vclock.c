/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the virtual clock behind clock_seam.h (built with ARIEL_VCLOCK, test builds only).
 *
 * Until vclock_install() every clk_* call is the real POSIX call, as in production. After it:
 *
 * - Time is a number, `now`, that only this file moves. It starts at the installed value.
 * - Every thread the clock knows is registered: the installing thread, and each thread started by
 *   clk_thread_create(). A registered thread holds the baton (it runs), waits for it in the ready
 *   queue, or is parked: a sleep (clk_sleep_until / _ns / _us: a deadline, no condition variable),
 *   a condition wait (clk_cond_wait: no deadline; clk_cond_timedwait: a deadline) or a join
 *   (clk_thread_join: until that thread ends). Each park records its condition variable, its
 *   deadline, a park sequence number and its call site.
 * - The baton: at most one registered thread runs its own code at a time. The holder gives the
 *   baton up only inside a park or by ending; clk_cond_signal / broadcast and clk_thread_create do
 *   not yield (as the real calls: the caller runs on to its next park). A freed baton goes to the
 *   head of the ready queue, a FIFO of wake events: a new thread is queued when it is created, a
 *   broadcast's wakees in their park order, a join's waiters when the thread ends, a deadline's
 *   waiter when it fires. A signal wakes every waiter of the condition variable (it is a
 *   broadcast here): allowed because every waiter through the seam re-checks its predicate in a
 *   loop (videoout.c's three signal sites wake the flip worker, whose waits sit in
 *   `while (!fq->n || fq->hold)`). A waiter leaves the seam only when woken or fired and holding
 *   the baton (no spurious wakeup gets out); a condition wait takes its mutex back AFTER the baton.
 * - Time moves only when the baton is free and the ready queue empty: `now` jumps to the earliest
 *   deadline (ties by park sequence) and that one waiter is fired and given the baton. A timed
 *   condition wait fired by its deadline returns ETIMEDOUT, a woken one 0. A deadline already
 *   reached returns at once (a sleep without parking, a timed wait with ETIMEDOUT), as the real
 *   calls do, and the caller keeps the baton.
 *
 * What is guaranteed: for a program whose registered threads interact only through the seam and
 * through mutexes not held across a park, and whose unregistered threads wake no registered one,
 * the sequence of seam calls, their virtual times and the order of every park, wake and fire are
 * the same on every run, whatever the host scheduler does (a thread blocked in anything real - a
 * mutex, I/O, a stall - keeps the baton, so nothing else runs and time does not move). Not
 * ordered: a wake or a thread start from an unregistered thread (it lands in the queue when the
 * host runs it), and what real I/O returns.
 *
 * Therefore a registered thread must never wait for real for another registered thread's
 * progress (a raw usleep / real-clock poll, a spin on a flag, a pipe read, a raw condition
 * variable, a raw pthread_join): the other thread cannot run while the waiter holds the baton,
 * so this is a deadlock, ended by the "stuck" abort, not merely an unordered run. Fakes that a
 * library calls must also wait through the seam (a fake's real sleep holds the baton while the
 * library measures its bound in virtual time, which does not move). And an unregistered thread
 * must never be the only source of a wake: when every registered thread is parked with no
 * deadline the clock aborts at once as "virtual deadlock", without waiting for it.
 *
 * Mutexes: a woken waiter holds no mutex while it waits for the baton (it takes its own back after
 * the baton), and a new thread holds none, so the holder can block for real on a mutex only if a
 * thread holds it across a park. Then the holder never comes back to the seam and the watchdog
 * aborts as "stuck"; vclock_watch_mutex() catches it at the park instead (a test on the virtual
 * clock should watch every mutex of the library it judges).
 *
 * What aborts (the registered threads, their state, call site and deadline printed on stderr):
 * every registered thread parked with no deadline ("virtual deadlock"); the baton held, or a
 * thread waiting for it, with no seam call for 30 real seconds ("stuck", vclock_limits); a deadline
 * more than 300 virtual seconds after the install ("runaway", vclock_limits); a park from a thread
 * the clock does not know; a park holding a watched mutex (also one locked before a fork, by the
 * forking thread's TID in the parent); more than VMAX threads; a count below zero. The abort is
 * made with the clock's lock held, from the thread that found it: nothing runs after it.
 *
 * Cancellation: a parked thread cannot be cancelled (cancellation is disabled during the park);
 * a thread that ends by pthread_exit or cancellation while running is ended like a return.
 *
 * fork: the child keeps `now` and only the forking thread (holding the baton if it was
 * registered); the ready queue is emptied; its watchdog starts at its first park.
 *
 * VCLOCK_MUTATION (test_vclock's controls, never in a real build): 1 a woken waiter takes its
 * mutex before it is queued for the baton, so time can move before it runs; 2 every waiter of the
 * earliest deadline fired at once; 3 no reset in a fork's child; 4 a broadcast's wakees run without
 * the baton (concurrently; time still waits for them); 5 a sleep rounded down to microseconds.
 */
#define _GNU_SOURCE
#ifndef ARIEL_VCLOCK
#error "vclock.c is the virtual clock: built with ARIEL_VCLOCK only"
#endif
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "clock_seam.h"

#ifndef VCLOCK_MUTATION
#define VCLOCK_MUTATION 0
#endif

#define VMAX 64
#define WATCH_MAX 8
#define FORK_TIDS 8

enum { V_FREE, V_RUN, V_READY, V_PARK };
enum { K_SLEEP, K_COND, K_JOIN };

struct vthr {
	int state;
	unsigned gen;           /* bumped at each allocation: a stale slot pointer is seen */
	int tid_set;            /* the id is set by the creator right after pthread_create */
	pthread_t tid;
	pthread_cond_t wake;    /* this thread's own (real) wait for the baton */
	int kind;
	pthread_cond_t *cv;
	int has_deadline;
	uint64_t deadline, seq;
	pthread_t join_tid;
	const char *file;
	int line;
	int woken, fired;
	int loose;              /* VCLOCK_MUTATION 4: running without the baton */
};

static struct vthr g_t[VMAX];
static struct vthr *g_q[VMAX];          /* the ready queue, FIFO */
static int g_qn;
static struct vthr *g_holder;           /* the baton; NULL = free */
static int g_loose;                     /* VCLOCK_MUTATION 4 */
static pthread_mutex_t g_vm = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_dog_cv = PTHREAD_COND_INITIALIZER;
static int g_installed;                 /* read without the lock: atomic */
static uint64_t g_now;                  /* written under g_vm, read atomically */
static uint64_t g_start, g_seq, g_activity;
static int g_dog_started, g_atfork_done;
static uint64_t g_stuck_ns = 30000000000ull, g_runaway_ns = 300000000000ull;
static pthread_mutex_t *g_watch[WATCH_MAX];
static int g_nwatch;
/* the forking thread's TIDs in its parents: a watched mutex it locked before a fork names one */
static pthread_t g_fork_self;
static pid_t g_fork_tids[FORK_TIDS];
static int g_nfork_tids;
static pid_t g_prepare_tid;

static uint64_t real_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static int installed(void)
{
	return __atomic_load_n(&g_installed, __ATOMIC_ACQUIRE);
}

static const char *kind_name(int kind)
{
	return kind == K_SLEEP ? "sleep" : kind == K_COND ? "condition wait" : "join";
}

/* the report and abort(), g_vm held: nothing registered runs after it */
static void die(const char *what)
{
	uint64_t now = __atomic_load_n(&g_now, __ATOMIC_RELAXED);
	fprintf(stderr, "[vclock] %s (virtual now +%llu ns after the install, %d ready)\n", what,
		(unsigned long long)(now - g_start), g_qn);
	for (int i = 0; i < VMAX; i++) {
		const struct vthr *r = &g_t[i];
		if (r->state == V_FREE)
			continue;
		if (r->state == V_RUN) {
			fprintf(stderr, "[vclock]   thread %d: %s\n", i, r == g_holder ? "running, holds the baton" :
				r->loose ? "running without the baton" : "running");
		} else if (r->state == V_READY) {
			int pos = 0;
			for (int k = 0; k < g_qn; k++)
				if (g_q[k] == r)
					pos = k + 1;
			fprintf(stderr, "[vclock]   thread %d: ready (queue position %d)\n", i, pos);
		} else if (r->has_deadline) {
			fprintf(stderr, "[vclock]   thread %d: parked%s, %s at %s:%d, deadline +%llu ns\n", i,
				r->woken ? ", woken" : "", kind_name(r->kind), r->file, r->line,
				(unsigned long long)(r->deadline - g_start));
		} else {
			fprintf(stderr, "[vclock]   thread %d: parked%s, %s at %s:%d, deadline none\n", i,
				r->woken ? ", woken" : "", kind_name(r->kind), r->file, r->line);
		}
	}
	fflush(stderr);
	abort();
}

static struct vthr *find_self(void)
{
	pthread_t me = pthread_self();
	for (int i = 0; i < VMAX; i++)
		if (g_t[i].state != V_FREE && g_t[i].tid_set && pthread_equal(g_t[i].tid, me))
			return &g_t[i];
	return NULL;
}

static struct vthr *alloc_slot(void)
{
	for (int i = 0; i < VMAX; i++)
		if (g_t[i].state == V_FREE) {
			struct vthr *r = &g_t[i];
			r->state = V_RUN;
			r->gen++;
			r->tid_set = 0;
			r->woken = r->fired = r->loose = 0;
			r->cv = NULL;
			r->has_deadline = 0;
			r->file = NULL;
			r->line = 0;
			return r;
		}
	die("more registered threads than the virtual clock holds (VMAX)");
	return NULL;
}

static void enqueue(struct vthr *r)
{
	if (g_qn >= VMAX)
		die("the ready queue overflowed");
	r->state = V_READY;
	g_q[g_qn++] = r;
}

static void unqueue(struct vthr *r)
{
	for (int k = 0; k < g_qn; k++)
		if (g_q[k] == r) {
			memmove(&g_q[k], &g_q[k + 1], (size_t)(g_qn - k - 1) * sizeof g_q[0]);
			g_qn--;
			return;
		}
}

static void loose_end(void)
{
	if (--g_loose < 0)
		die("count underflow (threads running without the baton)");
}

/* g_vm held: something changed (the watchdog's measure) */
static void activity(void)
{
	g_activity++;
}

/*
 * g_vm held. The baton free: to the head of the ready queue; with none ready (and, in mutation 4,
 * nobody running loose) time moves to the earliest deadline and that waiter gets the baton.
 */
static void dispatch(void)
{
	if (g_holder)
		return;
	if (!g_qn) {
		if (g_loose)
			return;
		struct vthr *best = NULL;
		int parked = 0;
		for (int i = 0; i < VMAX; i++) {
			struct vthr *r = &g_t[i];
			if (r->state != V_PARK || r->woken || r->fired)
				continue;
			parked++;
			if (r->has_deadline && (!best || r->deadline < best->deadline ||
						(r->deadline == best->deadline && r->seq < best->seq)))
				best = r;
		}
		if (!best) {
			if (parked)
				die("virtual deadlock: every registered thread parked with no deadline");
			return;
		}
		uint64_t now = __atomic_load_n(&g_now, __ATOMIC_RELAXED);
		if (best->deadline > now) {
			if (best->deadline - g_start > g_runaway_ns)
				die("runaway: the next deadline is past the virtual time limit after the install");
			__atomic_store_n(&g_now, best->deadline, __ATOMIC_RELEASE);
		}
#if VCLOCK_MUTATION == 2
		/* every waiter of that deadline fired at once, in park order */
		uint64_t dl = best->deadline;
		for (;;) {
			struct vthr *next = NULL;
			for (int i = 0; i < VMAX; i++) {
				struct vthr *r = &g_t[i];
				if (r->state == V_PARK && !r->woken && !r->fired && r->has_deadline && r->deadline == dl &&
				    (!next || r->seq < next->seq))
					next = r;
			}
			if (!next)
				break;
			next->fired = 1;
			enqueue(next);
		}
#else
		best->fired = 1;
		enqueue(best);
#endif
	}
	struct vthr *r = g_q[0];
	unqueue(r);
	r->state = V_RUN;
	g_holder = r;
	activity();
	pthread_cond_signal(&r->wake);
}

/* the watchdog: the baton held, or a thread waiting for it, with no seam call for the limit */
static void *watchdog(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&g_vm);
	uint64_t seen = g_activity, since = real_ns();
	for (;;) {
		uint64_t t = real_ns() + 100000000ull;
		struct timespec ts = { (time_t)(t / 1000000000ull), (long)(t % 1000000000ull) };
		pthread_cond_clockwait(&g_dog_cv, &g_vm, CLOCK_MONOTONIC, &ts);
		uint64_t rn = real_ns();
		if (g_activity != seen) {
			seen = g_activity;
			since = rn;
		} else if ((g_holder || g_qn || g_loose) && rn - since >= g_stuck_ns) {
			die("stuck: no seam call within the real time limit while a registered thread runs (it may "
			    "be blocked for real, e.g. on a mutex another registered thread holds across a park: "
			    "watch such mutexes with vclock_watch_mutex; or woken by a wake that bypassed the seam)");
		}
	}
	return NULL;
}

/* g_vm held */
static void ensure_watchdog(void)
{
	if (g_dog_started)
		return;
	pthread_t t;
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&t, &a, watchdog, NULL))
		die("the watchdog thread could not start");
	pthread_attr_destroy(&a);
	g_dog_started = 1;
}

static void fork_prepare(void)
{
	pthread_mutex_lock(&g_vm);
	g_prepare_tid = (pid_t)syscall(SYS_gettid);
}

static void fork_parent(void)
{
	pthread_mutex_unlock(&g_vm);
}

/* the child: only the forking thread is left; its watchdog starts at the first park */
static void fork_child(void)
{
#if VCLOCK_MUTATION != 3
	struct vthr *self = find_self();
	for (int i = 0; i < VMAX; i++) {
		if (&g_t[i] != self)
			g_t[i].state = V_FREE;
		pthread_cond_init(&g_t[i].wake, NULL);
	}
	pthread_cond_init(&g_dog_cv, NULL);
	g_qn = 0;
	g_loose = 0;
	g_holder = self;
	if (self) {
		self->state = V_RUN;
		self->loose = 0;
	}
	g_dog_started = 0;
	if (!pthread_equal(g_fork_self, pthread_self()))
		g_nfork_tids = 0;
	g_fork_self = pthread_self();
	if (g_nfork_tids < FORK_TIDS)
		g_fork_tids[g_nfork_tids++] = g_prepare_tid;
	activity();
#endif
	pthread_mutex_unlock(&g_vm);
}

void vclock_install(uint64_t start_ns)
{
	pthread_mutex_lock(&g_vm);
	if (g_installed)
		die("vclock_install called twice");
	struct vthr *r = alloc_slot();
	r->tid = pthread_self();
	r->tid_set = 1;
	g_holder = r;
	g_start = start_ns;
	__atomic_store_n(&g_now, start_ns, __ATOMIC_RELEASE);
	if (!g_atfork_done) {
		pthread_atfork(fork_prepare, fork_parent, fork_child);
		g_atfork_done = 1;
	}
	ensure_watchdog();
	__atomic_store_n(&g_installed, 1, __ATOMIC_RELEASE);
	pthread_mutex_unlock(&g_vm);
}

void vclock_limits(uint64_t stuck_real_ms, uint64_t runaway_ns)
{
	pthread_mutex_lock(&g_vm);
	g_stuck_ns = stuck_real_ms ? stuck_real_ms * 1000000ull : 30000000000ull;
	g_runaway_ns = runaway_ns ? runaway_ns : 300000000000ull;
	pthread_mutex_unlock(&g_vm);
}

void vclock_watch_mutex(pthread_mutex_t *m)
{
	pthread_mutex_lock(&g_vm);
	if (g_nwatch >= WATCH_MAX)
		die("more watched mutexes than the virtual clock holds (WATCH_MAX)");
	g_watch[g_nwatch++] = m;
	pthread_mutex_unlock(&g_vm);
}

/* g_vm held: does the calling thread own m (glibc records the owner's TID in every mutex type)? */
static int owns(pthread_mutex_t *m)
{
	pid_t owner = m->__data.__owner;
	if (!owner)
		return 0;
	if (owner == (pid_t)syscall(SYS_gettid))
		return 1;
	if (pthread_equal(g_fork_self, pthread_self()))
		for (int i = 0; i < g_nfork_tids; i++)
			if (owner == g_fork_tids[i])
				return 1;
	return 0;
}

/*
 * The park: g_vm taken, the record written, the baton given up (and handed on), the caller's
 * mutex released (under g_vm, so a wake after the caller's predicate check finds the record),
 * then a wait on the thread's own condition variable until it is woken or fired and holds the
 * baton. Returns 1 when fired by the deadline, 0 when woken. The caller's mutex is taken back
 * after the baton and held on return.
 */
static int park(int kind, pthread_cond_t *cv, pthread_mutex_t *m, int has_deadline, uint64_t deadline,
		pthread_t join_tid, const char *file, int line)
{
	pthread_mutex_lock(&g_vm);
	struct vthr *r = find_self();
	if (!r) {
		fprintf(stderr, "[vclock] a %s at %s:%d from a thread the virtual clock does not know "
			"(start it with clk_thread_create)\n", kind_name(kind), file, line);
		die("a park from an unregistered thread");
	}
	for (int i = 0; i < g_nwatch; i++)
		if (g_watch[i] != m && owns(g_watch[i])) {
			fprintf(stderr, "[vclock] a %s at %s:%d holding watched mutex %p\n", kind_name(kind), file, line,
				(void *)g_watch[i]);
			die("a park holding a watched mutex");
		}
	if (kind == K_JOIN) {
		int alive = 0;
		for (int i = 0; i < VMAX; i++)
			if (g_t[i].state != V_FREE && g_t[i].tid_set && pthread_equal(g_t[i].tid, join_tid))
				alive = 1;
		if (!alive) {
			pthread_mutex_unlock(&g_vm);
			return 0;
		}
	}
	if (r == g_holder) {
		g_holder = NULL;
	} else if (r->loose) {
		r->loose = 0;
		loose_end();
	} else {
		fprintf(stderr, "[vclock] a %s at %s:%d from a thread that does not hold the baton\n",
			kind_name(kind), file, line);
		die("a park without the baton");
	}
	r->kind = kind;
	r->cv = cv;
	r->has_deadline = has_deadline;
	r->deadline = deadline;
	r->join_tid = join_tid;
	r->file = file;
	r->line = line;
	r->woken = r->fired = 0;
	r->seq = ++g_seq;
	r->state = V_PARK;
	ensure_watchdog();
	activity();
	if (m)
		pthread_mutex_unlock(m);
	dispatch();
	int old;
	pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &old);
	for (;;) {
		if (g_holder == r)
			break;
#if VCLOCK_MUTATION == 1 || VCLOCK_MUTATION == 4
		if (r->state == V_PARK && r->woken)
			break;          /* the mutants: out before the baton */
#endif
		pthread_cond_wait(&r->wake, &g_vm);
	}
	int fired = r->fired;
	r->cv = NULL;
	r->has_deadline = 0;
#if VCLOCK_MUTATION == 1
	if (g_holder != r) {
		/* the mutex first, then queued: time may move meanwhile */
		pthread_mutex_unlock(&g_vm);
		if (m)
			pthread_mutex_lock(m);
		pthread_mutex_lock(&g_vm);
		enqueue(r);
		activity();
		dispatch();
		while (g_holder != r)
			pthread_cond_wait(&r->wake, &g_vm);
		pthread_mutex_unlock(&g_vm);
		pthread_setcancelstate(old, NULL);
		return fired;
	}
#elif VCLOCK_MUTATION == 4
	if (g_holder != r) {
		r->state = V_RUN;
		pthread_mutex_unlock(&g_vm);
		pthread_setcancelstate(old, NULL);
		if (m)
			pthread_mutex_lock(m);
		return fired;
	}
#endif
	r->state = V_RUN;
	pthread_mutex_unlock(&g_vm);
	pthread_setcancelstate(old, NULL);
	if (m)
		pthread_mutex_lock(m);  /* after the baton: no mutex is held while waiting for it */
	return fired;
}

static void park_until(uint64_t abs_ns, const char *file, int line)
{
	if (abs_ns <= __atomic_load_n(&g_now, __ATOMIC_ACQUIRE))
		return;
	pthread_t none;
	memset(&none, 0, sizeof none);
	park(K_SLEEP, NULL, NULL, 1, abs_ns, none, file, line);
}

uint64_t clk_now_ns(void)
{
	if (installed())
		return __atomic_load_n(&g_now, __ATOMIC_ACQUIRE);
	return real_ns();
}

uint64_t clk_tsc(void)
{
	if (installed())
		return (uint64_t)((unsigned __int128)__atomic_load_n(&g_now, __ATOMIC_ACQUIRE) * CLK_VTSC_HZ /
				  1000000000ull);
	return __builtin_ia32_rdtsc();
}

void clk_sleep_until_at(uint64_t abs_ns, const char *file, int line)
{
	if (installed()) {
		park_until(abs_ns, file, line);
		return;
	}
	struct timespec ts = { (time_t)(abs_ns / 1000000000ull), (long)(abs_ns % 1000000000ull) };
	while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL))
		;
}

void clk_sleep_ns_at(uint64_t ns, const char *file, int line)
{
	if (installed()) {
#if VCLOCK_MUTATION == 5
		ns = ns / 1000u * 1000u;
#endif
		park_until(__atomic_load_n(&g_now, __ATOMIC_ACQUIRE) + ns, file, line);
		return;
	}
	struct timespec ts = { (time_t)(ns / 1000000000ull), (long)(ns % 1000000000ull) };
	nanosleep(&ts, NULL);
}

void clk_sleep_us_at(useconds_t us, const char *file, int line)
{
	if (installed()) {
		park_until(__atomic_load_n(&g_now, __ATOMIC_ACQUIRE) + (uint64_t)us * 1000ull, file, line);
		return;
	}
	usleep(us);
}

int clk_cond_wait_at(pthread_cond_t *cv, pthread_mutex_t *m, const char *file, int line)
{
	if (!installed())
		return pthread_cond_wait(cv, m);
	pthread_t none;
	memset(&none, 0, sizeof none);
	park(K_COND, cv, m, 0, 0, none, file, line);
	return 0;
}

int clk_cond_timedwait_at(pthread_cond_t *cv, pthread_mutex_t *m, uint64_t abs_ns, const char *file, int line)
{
	if (!installed()) {
		struct timespec ts = { (time_t)(abs_ns / 1000000000ull), (long)(abs_ns % 1000000000ull) };
		return pthread_cond_timedwait(cv, m, &ts);
	}
	if (abs_ns <= __atomic_load_n(&g_now, __ATOMIC_ACQUIRE))
		return ETIMEDOUT;
	pthread_t none;
	memset(&none, 0, sizeof none);
	return park(K_COND, cv, m, 1, abs_ns, none, file, line) ? ETIMEDOUT : 0;
}

/* g_vm held: the condition variable's waiters (K_COND) or the thread's joiners (K_JOIN) woken and
 * queued for the baton in their park order */
static void wake_in_park_order(int kind, pthread_cond_t *cv, pthread_t join_tid)
{
	for (;;) {
		struct vthr *next = NULL;
		for (int i = 0; i < VMAX; i++) {
			struct vthr *r = &g_t[i];
			if (r->state != V_PARK || r->kind != kind || r->woken || r->fired)
				continue;
			if (kind == K_COND ? r->cv != cv : !pthread_equal(r->join_tid, join_tid))
				continue;
			if (!next || r->seq < next->seq)
				next = r;
		}
		if (!next)
			return;
		next->woken = 1;
#if VCLOCK_MUTATION == 1 || VCLOCK_MUTATION == 4
		if (kind == K_COND) {
#if VCLOCK_MUTATION == 4
			next->loose = 1;                    /* counted: time waits for it */
			g_loose++;
#endif
			pthread_cond_signal(&next->wake);   /* the mutants: not queued for the baton */
			continue;
		}
#endif
		enqueue(next);
	}
}

/* every waiter of cv woken and queued for the baton in park order (a signal is a broadcast here) */
int clk_cond_broadcast(pthread_cond_t *cv)
{
	if (!installed())
		return pthread_cond_broadcast(cv);
	pthread_mutex_lock(&g_vm);
	pthread_t none;
	memset(&none, 0, sizeof none);
	wake_in_park_order(K_COND, cv, none);
	activity();
	dispatch();     /* only when the caller holds no baton (an unregistered waker) */
	pthread_mutex_unlock(&g_vm);
	return 0;
}

int clk_cond_signal(pthread_cond_t *cv)
{
	if (!installed())
		return pthread_cond_signal(cv);
	return clk_cond_broadcast(cv);
}

struct vstart {
	void *(*fn)(void *);
	void *arg;
	struct vthr *r;
};

/* a registered thread's end: its joiners queued, its slot freed, the baton handed on */
static void vthread_end(void *p)
{
	struct vthr *r = p;
	pthread_mutex_lock(&g_vm);
	wake_in_park_order(K_JOIN, NULL, r->tid);
	if (g_holder == r)
		g_holder = NULL;
	else if (r->loose)
		loose_end();
	r->state = V_FREE;
	r->tid_set = 0;
	r->loose = 0;
	activity();
	dispatch();
	pthread_mutex_unlock(&g_vm);
}

static void *vthread_start(void *p)
{
	struct vstart s = *(struct vstart *)p;
	free(p);
	pthread_mutex_lock(&g_vm);
	s.r->tid = pthread_self();
	s.r->tid_set = 1;
	while (g_holder != s.r)
		pthread_cond_wait(&s.r->wake, &g_vm);
	pthread_mutex_unlock(&g_vm);
	void *ret;
	pthread_cleanup_push(vthread_end, s.r);
	ret = s.fn(s.arg);
	pthread_cleanup_pop(1);
	return ret;
}

/* the new thread queued for the baton at its creation; the creator runs on (no yield) */
int clk_thread_create(pthread_t *t, const pthread_attr_t *attr, void *(*fn)(void *), void *arg)
{
	if (!installed())
		return pthread_create(t, attr, fn, arg);
	struct vstart *s = malloc(sizeof *s);
	if (!s)
		return EAGAIN;
	pthread_mutex_lock(&g_vm);
	struct vthr *r = alloc_slot();
	enqueue(r);
	activity();
	unsigned gen = r->gen;
	pthread_mutex_unlock(&g_vm);
	s->fn = fn;
	s->arg = arg;
	s->r = r;
	int rc = pthread_create(t, attr, vthread_start, s);
	pthread_mutex_lock(&g_vm);
	if (!rc) {
		/* the id known before the creator returns: a registered thread can join it only after the
		 * creator's next park, so a join never misses it */
		if (r->gen == gen && r->state != V_FREE && !r->tid_set) {
			r->tid = *t;
			r->tid_set = 1;
		}
		dispatch();     /* only when the creator holds no baton (an unregistered creator) */
	} else {
		free(s);
		unqueue(r);
		r->state = V_FREE;
		activity();
	}
	pthread_mutex_unlock(&g_vm);
	return rc;
}

/* a join parks until the thread ended (its end queues the joiner), then the real join reaps it */
int clk_thread_join_at(pthread_t t, void **ret, const char *file, int line)
{
	if (installed())
		park(K_JOIN, NULL, NULL, 0, 0, t, file, line);
	return pthread_join(t, ret);
}
