// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel / libScePosix: pthread synchronisation objects (mutexes and their
 * attributes, condition variables, read/write locks, thread-specific data keys, once), as
 * specified in research/libkernel-spec/threads_sync_objects.md (sources there, evidence level 3:
 * AnyPS5 6c1efc7 and Kyty 4733b7e, read as references; no code copied).
 *
 * The model (threads_sync_objects.md, "Cross-cutting facts"):
 * - The title owns an 8-byte slot; the handle stored there is a pointer to an Ariel object
 *   (glibc malloc). A zero slot is a static initializer (ERRORCHECK mutex, default cond, rwlock);
 *   a mutex slot of 1 is the adaptive static initializer. Both are created on first use with a
 *   compare-and-swap on the slot. Destroy writes the sentinel: mutex 2, cond 1, rwlock 1.
 * - Every function is written once, returning a FreeBSD errno (0 = ok); the scePthread* name returns
 *   0 or 0x80020000 | errno, the POSIX pthread_* name the bare errno, and neither sets errno. A
 *   glibc result is never passed through: Linux numbers differ (EDEADLK 35, EAGAIN 11,
 *   ETIMEDOUT 110); map_linux() converts each case.
 * - Mutexes: a glibc NORMAL mutex underneath (PTHREAD_PRIO_INHERIT for protocol 1); Ariel keeps the
 *   PS5 type, owner and recursion count, so a relock, an unlock by a non-owner and a cond wait on a
 *   recursive mutex behave as modelled whatever glibc's type semantics. ADAPTIVE (4) is an
 *   error-checking mutex that spins before blocking (AnyPS5's reading; open question 1).
 * - Timeouts: the sce timed calls take relative microseconds, waited against a CLOCK_MONOTONIC
 *   deadline; the POSIX ones an absolute timespec (guest clock 0 realtime, 4 monotonic).
 * - Read/write locks are Ariel's own (writer preference, recursive reads allowed): glibc's default
 *   rwlock prefers readers and its writer-preferring kind deadlocks recursive readers. "This
 *   thread holds a read lock" is one count per thread over every rwlock (struct ariel_thread's
 *   rdlock_count), as AnyPS5's and FreeBSD libthr's; the lock itself only counts its readers, in
 *   FreeBSD's urwlock state word, so a read lock and a read unlock are one compare-and-swap each.
 * - Keys: glibc keys, numbered glibc key + 1 (0 is never a valid key), at most 256 (FreeBSD's
 *   PTHREAD_KEYS_MAX; research/clean-room/pthread.md, decision 2), with Ariel's own used-bit per
 *   key. The destructors are Ariel's (ariel_keys_run_destructors, from the PS5 thread's exit work
 *   in pthread_thread.c), not glibc's.
 * - Once: Ariel's own state machine on the title's int32 (0 never, 2 running, 1 done) with futexes;
 *   glibc's pthread_once encodes its state differently.
 * Thread identity is glibc's pthread_self(): the thread pointer the title runs on is the
 * loader's (option 3A), and the title's threads will be glibc threads Ariel starts.
 * - Every sleep on an object of this file is process.h's ("Waits"), and every stretch that holds an
 *   object's lock is inside ariel_defer_begin/end, so a title's exception handler can end its thread
 *   in any of them. The title's mutexes are glibc's (mutex_block).
 * Nothing here uses __thread (option 3A: the loader's only TLS is the title's block).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <search.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "process.h"

/* FreeBSD errno values (threads_sync_objects.md, "Error convention") */
#define BSD_EPERM       1
#define BSD_ESRCH       3
#define BSD_EDEADLK     11
#define BSD_ENOMEM      12
#define BSD_EBUSY       16
#define BSD_EINVAL      22
#define BSD_EAGAIN      35
#define BSD_ETIMEDOUT   60
#define BSD_EOVERFLOW   84

static int sce(int e) { return e ? (int)(0x80020000u | (unsigned)e) : 0; }

/* a glibc result in Linux numbering -> the FreeBSD errno */
static int map_linux(int e)
{
	switch (e) {
	case 0: return 0;
	case EPERM: return BSD_EPERM;
	case EDEADLK: return BSD_EDEADLK;
	case ENOMEM: return BSD_ENOMEM;
	case EBUSY: return BSD_EBUSY;
	case EINVAL: return BSD_EINVAL;
	case EAGAIN: return BSD_EAGAIN;
	case ETIMEDOUT: return BSD_ETIMEDOUT;
	default:
		printf("[warn] pthread_sync: unmapped glibc result %d, reported as EINVAL\n", e);
		return BSD_EINVAL;
	}
}

static struct timespec mono_deadline(unsigned usec)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	t.tv_sec += usec / 1000000u;
	t.tv_nsec += (long)(usec % 1000000u) * 1000;
	if (t.tv_nsec >= 1000000000L)
		t.tv_sec++, t.tv_nsec -= 1000000000L;
	return t;
}

/* a POSIX absolute time (KernelTimespec {int64 tv_sec; int64 tv_nsec}) */
struct ps5_timespec { int64_t tv_sec, tv_nsec; };

static int abs_time(const struct ps5_timespec *a, struct timespec *t)
{
	if (!a || a->tv_sec < 0 || a->tv_nsec < 0 || a->tv_nsec >= 1000000000L)
		return BSD_EINVAL;
	t->tv_sec = (time_t)a->tv_sec;
	t->tv_nsec = (long)a->tv_nsec;
	return 0;
}

/* resolve a slot: the object, or create it from a static initializer; destroyed -> NULL */
typedef void *(*create_fn)(uintptr_t initializer);

static void *resolve(void **slot, uintptr_t destroyed, uintptr_t max_static, create_fn create,
		     void (*drop)(void *))
{
	_Atomic(uintptr_t) *s = (_Atomic(uintptr_t) *)slot;
	for (;;) {
		uintptr_t v = atomic_load_explicit(s, memory_order_acquire);
		if (v == destroyed)
			return NULL;
		if (v > max_static)
			return (void *)v;
		ariel_defer_begin();    /* the heap's lock */
		void *o = create(v);
		bool ours = o && atomic_compare_exchange_strong_explicit(s, &v, (uintptr_t)o, memory_order_acq_rel,
									 memory_order_acquire);
		if (o && !ours)
			drop(o);        /* another thread created it first */
		ariel_defer_end();
		if (ours || !o)
			return o;
	}
}

/* ================================ mutex attributes ================================ */

#define MTX_ERRORCHECK  1
#define MTX_RECURSIVE   2
#define MTX_NORMAL      3
#define MTX_ADAPTIVE    4
#define ADAPTIVE_SPINS  2000    /* FreeBSD lib/libthr/thread/thr_mutex.c MUTEX_ADAPTIVE_SPINS */

struct ariel_mutexattr { int type, protocol; };

static int mutexattr_init(struct ariel_mutexattr **attr)
{
	if (!attr)
		return BSD_EINVAL;
	struct ariel_mutexattr *a = malloc(sizeof *a);
	if (!a)
		return BSD_ENOMEM;
	a->type = MTX_ERRORCHECK;
	a->protocol = 0;
	*attr = a;
	return 0;
}

static int mutexattr_destroy(struct ariel_mutexattr **attr)
{
	if (!attr || !*attr)
		return BSD_EINVAL;
	free(*attr);
	*attr = NULL;
	return 0;
}

static int mutexattr_settype(struct ariel_mutexattr **attr, int type)
{
	if (!attr || !*attr || type < MTX_ERRORCHECK || type > MTX_ADAPTIVE)
		return BSD_EINVAL;
	(*attr)->type = type;
	return 0;
}

static int mutexattr_setprotocol(struct ariel_mutexattr **attr, int protocol)
{
	if (!attr || !*attr || protocol < 0 || protocol > 2)
		return BSD_EINVAL;
	(*attr)->protocol = protocol;
	return 0;
}

int scePthreadMutexattrInit(struct ariel_mutexattr **attr)
{ ARIEL_CALL_HOT("%p", (void *)attr); return sce(mutexattr_init(attr)); }
int scePthreadMutexattrDestroy(struct ariel_mutexattr **attr)
{ ARIEL_CALL_HOT("%p", (void *)attr); return sce(mutexattr_destroy(attr)); }
int scePthreadMutexattrSettype(struct ariel_mutexattr **attr, int type)
{ ARIEL_CALL_HOT("%p, %d", (void *)attr, type); return sce(mutexattr_settype(attr, type)); }
int scePthreadMutexattrSetprotocol(struct ariel_mutexattr **attr, int protocol)
{ ARIEL_CALL_HOT("%p, %d", (void *)attr, protocol); return sce(mutexattr_setprotocol(attr, protocol)); }
int ariel_pthread_mutexattr_init(struct ariel_mutexattr **attr)
{ ARIEL_CALL_HOT("%p", (void *)attr); return mutexattr_init(attr); }
int ariel_pthread_mutexattr_destroy(struct ariel_mutexattr **attr)
{ ARIEL_CALL_HOT("%p", (void *)attr); return mutexattr_destroy(attr); }
int ariel_pthread_mutexattr_settype(struct ariel_mutexattr **attr, int type)
{ ARIEL_CALL_HOT("%p, %d", (void *)attr, type); return mutexattr_settype(attr, type); }
int ariel_pthread_mutexattr_setprotocol(struct ariel_mutexattr **attr, int protocol)
{ ARIEL_CALL_HOT("%p, %d", (void *)attr, protocol); return mutexattr_setprotocol(attr, protocol); }

/* ===================================== mutexes ===================================== */

#define MTX_STATIC_ADAPTIVE     1u      /* slot value: the adaptive static initializer */
#define MTX_DESTROYED           2u      /* slot value after destroy */

struct ariel_mutex {
	pthread_mutex_t m;              /* glibc NORMAL (or PI); held once whatever the count */
	int type, protocol;
	_Atomic(pthread_t) owner;       /* 0 = none */
	unsigned count;                 /* recursion depth, owner only */
	char name[32];
};

static struct ariel_mutex *mutex_new(int type, int protocol, const char *name)
{
	struct ariel_mutex *x = calloc(1, sizeof *x);
	if (!x)
		return NULL;
	pthread_mutexattr_t ga;
	pthread_mutexattr_init(&ga);
	pthread_mutexattr_settype(&ga, PTHREAD_MUTEX_NORMAL);
	if (protocol == 1)
		pthread_mutexattr_setprotocol(&ga, PTHREAD_PRIO_INHERIT);
	int e = pthread_mutex_init(&x->m, &ga);
	pthread_mutexattr_destroy(&ga);
	if (e) {
		free(x);
		return NULL;
	}
	x->type = type;
	x->protocol = protocol;
	if (name)
		strncpy(x->name, name, sizeof x->name - 1);
	return x;
}

static void *mutex_create_static(uintptr_t init)
{
	return mutex_new(init == MTX_STATIC_ADAPTIVE ? MTX_ADAPTIVE : MTX_ERRORCHECK, 0, NULL);
}

static void mutex_free(void *o)
{
	struct ariel_mutex *x = o;
	pthread_mutex_destroy(&x->m);
	free(x);
}

static struct ariel_mutex *mutex_get(struct ariel_mutex **slot)
{
	return resolve((void **)slot, MTX_DESTROYED, MTX_STATIC_ADAPTIVE, mutex_create_static, mutex_free);
}

static int mutex_init(struct ariel_mutex **slot, struct ariel_mutexattr *const *attr, const char *name)
{
	if (!slot)
		return BSD_EINVAL;
	int type = MTX_ERRORCHECK, protocol = 0;
	if (attr && *attr)
		type = (*attr)->type, protocol = (*attr)->protocol;
	if (protocol == 2)
		printf("[warn] mutex %s: PRIO_PROTECT recorded, not applied on Linux\n", name ? name : "?");
	struct ariel_mutex *x = mutex_new(type, protocol, name);
	if (!x)
		return BSD_ENOMEM;
	*slot = x;      /* overwrites whatever was there, as modelled */
	return 0;
}

static int mutex_destroy(struct ariel_mutex **slot)
{
	if (!slot)
		return BSD_EINVAL;
	_Atomic(uintptr_t) *s = (_Atomic(uintptr_t) *)slot;
	uintptr_t v = atomic_load_explicit(s, memory_order_acquire);
	if (v == MTX_DESTROYED)
		return BSD_EINVAL;
	if (v > MTX_DESTROYED) {
		struct ariel_mutex *x = (struct ariel_mutex *)v;
		if (atomic_load_explicit(&x->owner, memory_order_acquire))
			return BSD_EBUSY;
		mutex_free(x);
	}
	atomic_store_explicit(s, MTX_DESTROYED, memory_order_release);
	return 0;
}

/* the owner-side checks shared by lock, trylock and timedlock: 0 = acquired by recursion,
 * -1 = go and take the glibc lock, else the errno */
static int mutex_relock(struct ariel_mutex *x, pthread_t self, int on_self)
{
	if (atomic_load_explicit(&x->owner, memory_order_relaxed) != self)
		return -1;
	if (x->type == MTX_RECURSIVE) {
		if (x->count == UINT_MAX)
			return BSD_EAGAIN;
		x->count++;
		return 0;
	}
	return on_self;
}

static void mutex_took(struct ariel_mutex *x, pthread_t self)
{
	atomic_store_explicit(&x->owner, self, memory_order_relaxed);
	x->count = 1;
}

/* The glibc lock of a mutex found taken; dl (CLOCK_MONOTONIC) NULL: no deadline. A title's handler may
 * end the thread here. glibc's lock keeps no record of who sleeps on it, but an unlock wakes one
 * sleeper only: a thread that ends just after it was the one woken passes the wake on, or the other
 * sleepers would stay asleep on a free lock (glibc's lock is its futex word). A priority-inheritance
 * lock is handed over by the kernel. A handler that ends the thread between the lock and the owner's
 * mark leaves the mutex locked for good, as a thread that ends holding it does. */
static void mutex_abandon(struct ariel_wait *w)
{
	struct ariel_mutex *x = w->obj;
	if (x->protocol != 1)
		ariel_futex_wake((uint32_t *)&x->m.__data.__lock, 1);
}

static int mutex_block(struct ariel_mutex *x, const struct timespec *dl)
{
	struct ariel_wait w;
	ariel_wait_enter(&w, x, mutex_abandon);
	int e = dl ? pthread_mutex_clocklock(&x->m, CLOCK_MONOTONIC, dl) : pthread_mutex_lock(&x->m);
	ariel_wait_leave(&w);
	return e;
}

static int mutex_lock(struct ariel_mutex **slot)
{
	if (!slot)
		return BSD_EINVAL;
	struct ariel_mutex *x = mutex_get(slot);
	if (!x)
		return BSD_EINVAL;
	pthread_t self = pthread_self();
	int r = mutex_relock(x, self, BSD_EDEADLK);
	if (r >= 0) {
		if (r == BSD_EDEADLK && x->type == MTX_NORMAL) {
			/* a NORMAL self-relock deadlocks on FreeBSD; AnyPS5 treats it as fatal. Made
			 * visible instead of hanging the run. */
			printf("[fatal] scePthreadMutexLock: a NORMAL mutex (%s) relocked by its owner\n", x->name);
			fflush(stdout);
			abort();
		}
		return r;
	}
	if (x->type == MTX_ADAPTIVE)
		for (int i = 0; i < ADAPTIVE_SPINS; i++)
			if (!pthread_mutex_trylock(&x->m))
				goto took;
	int e = pthread_mutex_trylock(&x->m) ? mutex_block(x, NULL) : 0;
	if (e)
		return map_linux(e);
took:
	mutex_took(x, self);
	return 0;
}

static int mutex_trylock(struct ariel_mutex **slot)
{
	if (!slot)
		return BSD_EINVAL;
	struct ariel_mutex *x = mutex_get(slot);
	if (!x)
		return BSD_EINVAL;
	pthread_t self = pthread_self();
	int r = mutex_relock(x, self, BSD_EBUSY);
	if (r >= 0)
		return r;
	int e = pthread_mutex_trylock(&x->m);
	if (e)
		return map_linux(e);
	mutex_took(x, self);
	return 0;
}

static int mutex_timedlock(struct ariel_mutex **slot, unsigned usec)
{
	if (!slot)
		return BSD_EINVAL;
	struct timespec dl = mono_deadline(usec);
	struct ariel_mutex *x = mutex_get(slot);
	if (!x)
		return BSD_EINVAL;
	pthread_t self = pthread_self();
	int r = mutex_relock(x, self, BSD_ETIMEDOUT);
	if (r == BSD_ETIMEDOUT) {
		/* a non-recursive owner relocking sleeps the whole timeout (AnyPS5's model;
		 * open question 4) */
		while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &dl, NULL) == EINTR)
			;
		return r;
	}
	if (r >= 0)
		return r;
	int e = pthread_mutex_trylock(&x->m) ? mutex_block(x, &dl) : 0;
	if (e)
		return map_linux(e);
	mutex_took(x, self);
	return 0;
}

static int mutex_unlock(struct ariel_mutex **slot)
{
	if (!slot)
		return BSD_EINVAL;
	uintptr_t v = atomic_load_explicit((_Atomic(uintptr_t) *)slot, memory_order_acquire);
	if (v == MTX_DESTROYED)
		return BSD_EINVAL;
	if (v <= MTX_STATIC_ADAPTIVE)
		return BSD_EPERM;       /* never locked, so not owned */
	struct ariel_mutex *x = (struct ariel_mutex *)v;
	if (atomic_load_explicit(&x->owner, memory_order_relaxed) != pthread_self())
		return BSD_EPERM;
	if (--x->count)
		return 0;
	atomic_store_explicit(&x->owner, (pthread_t)0, memory_order_relaxed);
	return map_linux(pthread_mutex_unlock(&x->m));
}

int scePthreadMutexInit(struct ariel_mutex **m, struct ariel_mutexattr *const *a, const char *name)
{ ARIEL_CALL_HOT("%p, %p, \"%s\"", (void *)m, (void *)a, name ? name : ""); return sce(mutex_init(m, a, name)); }
int scePthreadMutexDestroy(struct ariel_mutex **m)
{ ARIEL_CALL_HOT("%p", (void *)m); return sce(mutex_destroy(m)); }
int scePthreadMutexLock(struct ariel_mutex **m)
{ ARIEL_CALL_HOT("%p", (void *)m); return sce(mutex_lock(m)); }
int scePthreadMutexTrylock(struct ariel_mutex **m)
{ ARIEL_CALL_HOT("%p", (void *)m); return sce(mutex_trylock(m)); }
int scePthreadMutexTimedlock(struct ariel_mutex **m, unsigned usec)
{ ARIEL_CALL_HOT("%p, %u", (void *)m, usec); return sce(mutex_timedlock(m, usec)); }
int scePthreadMutexUnlock(struct ariel_mutex **m)
{ ARIEL_CALL_HOT("%p", (void *)m); return sce(mutex_unlock(m)); }

int ariel_pthread_mutex_init(struct ariel_mutex **m, struct ariel_mutexattr *const *a)
{ ARIEL_CALL_HOT("%p, %p", (void *)m, (void *)a); return mutex_init(m, a, NULL); }
int ariel_pthread_mutex_destroy(struct ariel_mutex **m)
{
	ARIEL_CALL_HOT("%p", (void *)m);
	if (!m)
		return BSD_EINVAL;
	if ((uintptr_t)*m <= MTX_STATIC_ADAPTIVE) {     /* a never-used static mutex: just zeroed */
		*m = NULL;
		return 0;
	}
	return mutex_destroy(m);
}
int ariel_pthread_mutex_lock(struct ariel_mutex **m)
{ ARIEL_CALL_HOT("%p", (void *)m); return mutex_lock(m); }
int ariel_pthread_mutex_trylock(struct ariel_mutex **m)
{ ARIEL_CALL_HOT("%p", (void *)m); return mutex_trylock(m); }
int ariel_pthread_mutex_unlock(struct ariel_mutex **m)
{ ARIEL_CALL_HOT("%p", (void *)m); return mutex_unlock(m); }

/* pthread_mutex_timedlock(m, abstime) (batch 3; AnyPS5 P/Posix/Mutex.cpp:76-83): a null abstime
 * is a plain lock; a free mutex is taken at once (trylock, so a past deadline still takes it);
 * else the absolute CLOCK_REALTIME time becomes the microseconds left (an invalid time EINVAL)
 * and the sce timed lock waits that long (ETIMEDOUT). The deadline is not re-read against the
 * realtime clock while waiting (AnyPS5 the same) */
int ariel_pthread_mutex_timedlock(struct ariel_mutex **m, const struct ps5_timespec *abstime)
{
	ARIEL_CALL_HOT("%p, %p", (void *)m, (const void *)abstime);
	if (!abstime)
		return mutex_lock(m);
	if (mutex_trylock(m) == 0)
		return 0;
	struct timespec dl, now;
	if (abs_time(abstime, &dl))
		return BSD_EINVAL;
	clock_gettime(CLOCK_REALTIME, &now);
	int64_t us = ((int64_t)dl.tv_sec - now.tv_sec) * 1000000 + (dl.tv_nsec - now.tv_nsec + 999) / 1000;
	if (us < 0)
		us = 0;
	if (us > UINT_MAX)
		us = UINT_MAX;
	return mutex_timedlock(m, (unsigned)us);
}

/* ================================ barriers (batch 3) ================================ */

/* research/clean-room/pthread.md 3.1, FreeBSD's semantics (lib/libthr/thread/thr_barrier.c): the
 * title's pthread_barrier_t is one pointer (sys/sys/_pthreadtypes.h), here to an Ariel object; the
 * attribute is not read (one process). A round releases when its count-th thread arrives; that
 * thread gets PTHREAD_BARRIER_SERIAL_THREAD, the others 0. Rounds are numbered, so a thread that
 * arrives for the next round is never released by the previous one. Not a cancellation point. A thread
 * that a title's handler ends inside the wait still counts as arrived, as on FreeBSD (its round
 * completes with the others), but destroy does not wait for it to leave.
 * BARRIER_MUTATION (test builds only, system/Makefile): 1 = every released thread answers serial. */
#ifndef BARRIER_MUTATION
#define BARRIER_MUTATION 0
#endif
#define PS5_BARRIER_SERIAL_THREAD (-1)  /* PTHREAD_BARRIER_SERIAL_THREAD, FreeBSD include/pthread.h */

struct ps5_barrier {
	pthread_mutex_t lk;
	struct ariel_waitq sleepers;    /* woken when a round completes */
	struct ariel_wait *destroyer;   /* woken when the last released thread has left wait */
	unsigned need;                  /* the count given to init */
	unsigned arrived;               /* in the current round */
	unsigned ended;                 /* of those, the threads that ended inside wait */
	uint64_t rounds;                /* rounds completed */
	unsigned leaving;               /* released threads not yet out of wait */
};

int ariel_pthread_barrier_init(struct ps5_barrier **slot, const void *attr, unsigned count)
{
	ARIEL_CALL("%p, %p, %u", (void *)slot, attr, count);
	(void)attr;
	if (!slot || count == 0 || count > INT_MAX)
		return BSD_EINVAL;
	struct ps5_barrier *b = calloc(1, sizeof *b);
	if (!b)
		return BSD_ENOMEM;
	pthread_mutex_init(&b->lk, NULL);
	b->need = count;
	*slot = b;                      /* a slot already holding a barrier is overwritten (FreeBSD) */
	return 0;
}

struct barrier_waiter {
	struct ariel_wait w;
	uint64_t round;
};

/* one released thread is out; b->lk held */
static void barrier_left(struct ps5_barrier *b)
{
	if (--b->leaving == 0 && b->destroyer)
		ariel_wait_wake(b->destroyer);
}

static void barrier_abandon(struct ariel_wait *aw)
{
	struct barrier_waiter *w = (struct barrier_waiter *)aw;
	struct ps5_barrier *b = aw->obj;
	pthread_mutex_lock(&b->lk);
	ariel_waitq_remove(&b->sleepers, &w->w);
	if (b->rounds == w->round)
		b->ended++;
	else
		barrier_left(b);
	pthread_mutex_unlock(&b->lk);
}

int ariel_pthread_barrier_wait(struct ps5_barrier **slot)
{
	ARIEL_CALL_HOT("%p", (void *)slot);
	struct ps5_barrier *b = slot ? *slot : NULL;
	if (!b)
		return BSD_EINVAL;
	ariel_defer_begin();
	pthread_mutex_lock(&b->lk);
	if (++b->arrived == b->need) {
		b->rounds++;
		b->leaving += b->need - 1 - b->ended;
		b->arrived = b->ended = 0;
		ariel_waitq_wake_all(&b->sleepers);
		pthread_mutex_unlock(&b->lk);
		ariel_defer_end();
		return PS5_BARRIER_SERIAL_THREAD;
	}
	struct barrier_waiter w = { .round = b->rounds };
	ariel_wait_enter(&w.w, b, barrier_abandon);
	ariel_waitq_add(&b->sleepers, &w.w, NULL);
	while (b->rounds == w.round)
		ariel_wait_sleep(&w.w, &b->lk, CLOCK_MONOTONIC, NULL);
	ariel_waitq_remove(&b->sleepers, &w.w);
	barrier_left(b);
	pthread_mutex_unlock(&b->lk);
	ariel_wait_leave(&w.w);
	ariel_defer_end();
	return BARRIER_MUTATION == 1 ? PS5_BARRIER_SERIAL_THREAD : 0;
}

static void barrier_destroy_abandon(struct ariel_wait *w)
{
	struct ps5_barrier *b = w->obj;
	pthread_mutex_lock(&b->lk);
	b->destroyer = NULL;
	pthread_mutex_unlock(&b->lk);
}

/* EBUSY while a round has waiters, or while another destroy is under way (FreeBSD); otherwise waits
 * for the threads of the last round still inside wait, then frees the object and clears the slot */
int ariel_pthread_barrier_destroy(struct ps5_barrier **slot)
{
	ARIEL_CALL("%p", (void *)slot);
	struct ps5_barrier *b = slot ? *slot : NULL;
	if (!b)
		return BSD_EINVAL;
	ariel_defer_begin();
	pthread_mutex_lock(&b->lk);
	if (b->arrived || b->destroyer) {
		pthread_mutex_unlock(&b->lk);
		ariel_defer_end();
		return BSD_EBUSY;
	}
	struct ariel_wait w;
	ariel_wait_enter(&w, b, barrier_destroy_abandon);
	b->destroyer = &w;
	while (b->leaving)
		ariel_wait_sleep(&w, &b->lk, CLOCK_MONOTONIC, NULL);
	*slot = NULL;
	pthread_mutex_unlock(&b->lk);
	ariel_wait_leave(&w);
	pthread_mutex_destroy(&b->lk);
	free(b);
	ariel_defer_end();
	return 0;
}

/* ================================ condition variables ================================ */

#define COND_DESTROYED  1u

/* Each waiter sleeps on a record of its own (struct cond_waiter, on its stack), linked in the cond's
 * list, so a wakeup is given to one chosen thread: Signal the first in the list (arrival order;
 * FreeBSD's order is a tunable, thr_sleepq.c:133-136), Broadcast each of them,
 * scePthreadCondSignalto the named one (research/clean-room/title-i-libkernel.md, section 2). The
 * model is FreeBSD release/11.0.0's user-space wait queue (lib/libthr/thread/thr_cond.c
 * cond_wait_user, thr_sleepq.c): the waker takes the waiter off the queue, and being off the queue
 * is what "woken" means; a waiter that gives up (a cancel, then the deadline, in that order,
 * thr_cond.c cond_wait_user's loop) takes itself off.
 *
 * Invariants, all under the cond's own lock lk:
 * (a) A record is in the list exactly while its thread waits with no outcome. It enters before the
 *     title's mutex is released, and leaves in the same hold of lk that settles the outcome.
 * (b) The outcome is settled once: woken by a waker (w->woken set, off the list), or given up by the
 *     waiter itself, which looks at w->woken first. So a wakeup is never given to a thread that timed
 *     out or was cancelled, and a thread that was given one returns 0.
 * (c) The waiter leaves its wait only with lk held and w->woken set or its record unlinked by itself.
 *     A waker finds a record only through the list and wakes it before it releases lk, so it never
 *     touches a record whose thread has gone on; nobody but the canceller touches the record without lk.
 * (d) The canceller (pthread_thread.c cancel_wake) wakes the record only while the registration
 *     stands, under the thread's cancel_lk; the waiter ends its registration (ariel_cancel_wait_end,
 *     or a begin that answered true) before the record dies.
 * (e) Lock order: the title's mutex, then lk, then cancel_lk. No path takes the title's mutex with
 *     lk held, and the liveness query of Signalto (the registry's and the thread's locks) comes
 *     before lk. scePthreadCancel never needs lk, nor a mutex its caller may hold.
 * (f) The raise is deferred while lk or cancel_lk is held, and open while the waiter sleeps or blocks
 *     on the title's mutex.
 * Interleavings:
 * 1. A waker holds the title's mutex while a thread goes to wait. The waiter takes lk before it
 *    releases that mutex and is in the list by then (a); the waker that gets the mutex and then lk
 *    finds it, whether it is asleep yet or not: a wake sent before the sleep stays in the record's
 *    word. No lost wakeup.
 * 2. The deadline passes while a waker works. Waker first in lk: w->woken is set, and the waiter,
 *    whose sleep answers ETIMEDOUT, sees it first and returns 0. Waiter first: it is off the
 *    list, the wait is ETIMEDOUT, Signal goes to the next one and Signalto answers EPERM, also while
 *    the waiter still waits for the title's mutex.
 * 3. A cancel and a wakeup. Woken first (in lk): the wait returns 0 and the cancel stays pending for
 *    the thread's next cancellation point (FreeBSD thr_cond.c:182-188: a cancelled thread got no
 *    wakeup, and a cancel never loses one). Cancel first: the waiter unlinks itself and ends holding
 *    the title's mutex; it had no wakeup, so there is none to pass on. scePthreadCancel returns once
 *    the waiter has been through begin / end, which it does with lk held, so a Signalto after it
 *    finds the waiter gone.
 * 4. A cancel lands between a waiter's begin and its sleep: its wake stays in the record's word, the
 *    sleep ends at once; the waiter calls begin again after every wakeup that settled nothing.
 * 5. Two wakers: the first unlinks the record, so the second never counts it as a waiter (Signal
 *    takes another one, Signalto answers EPERM), whether the woken thread has run or not.
 * 6. Broadcast gives a wakeup to the threads in the list when it holds lk; one that arrives later
 *    waits for the next.
 * 7. The woken thread destroys the cond while the waker is still in Signal: it cannot return from
 *    its wait before the waker releases lk, the waker's last access; "waiters" stays as it was, from
 *    before the wait until the title's mutex is held again, so destroy answers EBUSY as before.
 * 8. A title's exception handler interrupts the wait and calls scePthreadExit: by (f) the thread then
 *    holds neither lk nor cancel_lk, and the exit work takes its records off their lists
 *    (cond_abandon) before its stack goes, so no waker touches dead memory. Handlers nest, so a
 *    thread's records are a chain (process.h, "Waits"). A wakeup given before the exit is spent.
 *    A handler that jumps out of the wait and lets the thread go on is not handled (POSIX
 *    leaves that undefined).
 *
 * COND_MUTATION (test_threads' controls, never in a build Ariel runs): 1 Signalto wakes every
 * waiter, 2 Signalto wakes the first waiter whoever was named, 3 an unknown thread is answered as one
 * that does not wait (EPERM), 4 a woken thread counts as waiting until it runs, 5 a woken thread with
 * a cancel pending passes its wakeup on and ends, 6 a waiter that timed out stays in the list until
 * it has the title's mutex, 7 a thread that exits inside a wait leaves its record there.
 * COND_TEST_HOOKS (test_threads only): cond_test_wakes counts the wakeups given, each of which must
 * become one wait that returns 0; cond_test_hook() is called on a woken thread, lk held, before it
 * ends its cancel registration, so a test can cancel it there (interleaving 3). */
#ifndef COND_MUTATION
#define COND_MUTATION 0
#endif
#ifdef COND_TEST_HOOKS
atomic_ulong cond_test_wakes;
void (*cond_test_hook)(void);
#define COND_WAKE_GIVEN() atomic_fetch_add(&cond_test_wakes, 1)
#define COND_WOKEN_HOOK() do { if (cond_test_hook) cond_test_hook(); } while (0)
#else
#define COND_WOKEN_HOOK() ((void)0)
#define COND_WAKE_GIVEN() ((void)0)
#endif

struct cond_waiter {
	struct ariel_wait w;            /* first */
	const struct ps5_thread *self;  /* the title's handle; NULL on a thread Ariel did not start */
	bool woken;
};

struct ariel_cond {
	pthread_mutex_t lk;
	struct ariel_waitq sleepers;    /* the threads that wait, oldest first */
	int clock;                      /* the PS5 clock id: 0 realtime, 4 monotonic */
	atomic_int waiters;             /* threads inside cond_wait, the woken ones too (destroy's EBUSY) */
};

static void *cond_create(uintptr_t init)
{
	struct ariel_cond *c = calloc(1, sizeof *c);
	if (c)
		pthread_mutex_init(&c->lk, NULL);
	return c;
}

static void cond_free(void *o)
{
	struct ariel_cond *c = o;
	pthread_mutex_destroy(&c->lk);
	free(c);
}

/* give w its wakeup; lk held, w in the list. The wake is the last access to *w */
static void cond_wake(struct ariel_cond *c, struct cond_waiter *w)
{
	if (COND_MUTATION != 4)
		ariel_waitq_remove(&c->sleepers, &w->w);
	w->woken = true;
	COND_WAKE_GIVEN();
	ariel_wait_wake(&w->w);
}

static struct ariel_cond *cond_get(struct ariel_cond **slot)
{
	/* a zero slot is the static initializer; 1 is the destroyed sentinel, so 0 is the only
	 * static value (max_static 0) */
	_Atomic(uintptr_t) *s = (_Atomic(uintptr_t) *)slot;
	if (atomic_load_explicit(s, memory_order_acquire) == COND_DESTROYED)
		return NULL;
	return resolve((void **)slot, COND_DESTROYED, 0, cond_create, cond_free);
}

/* the condattr object: only the clock (AnyPS5 P/src/Cond.cpp:203-221: a private object holding the
 * clock id, 0 realtime at init); the handle is an Ariel pointer validated against the ones it made */
struct ariel_condattr {
	int clock;
	struct ariel_condattr *next;
};

static pthread_mutex_t g_condattr_lk = PTHREAD_MUTEX_INITIALIZER;
static struct ariel_condattr *g_condattrs;

static struct ariel_condattr *condattr_of(struct ariel_condattr *const *slot)
{
	if (!slot || !*slot)
		return NULL;
	struct ariel_condattr *found = NULL;
	pthread_mutex_lock(&g_condattr_lk);
	for (struct ariel_condattr *a = g_condattrs; a; a = a->next)
		if (a == *slot) {
			found = a;
			break;
		}
	pthread_mutex_unlock(&g_condattr_lk);
	return found;
}

static int condattr_init(struct ariel_condattr **slot)
{
	if (!slot)
		return BSD_EINVAL;
	struct ariel_condattr *a = calloc(1, sizeof *a);
	if (!a)
		return BSD_ENOMEM;
	pthread_mutex_lock(&g_condattr_lk);
	a->next = g_condattrs;
	g_condattrs = a;
	pthread_mutex_unlock(&g_condattr_lk);
	*slot = a;
	return 0;
}

static int condattr_destroy(struct ariel_condattr **slot)
{
	struct ariel_condattr *a = condattr_of(slot);
	if (!a)
		return BSD_EINVAL;
	pthread_mutex_lock(&g_condattr_lk);
	for (struct ariel_condattr **pp = &g_condattrs; *pp; pp = &(*pp)->next)
		if (*pp == a) {
			*pp = a->next;
			break;
		}
	pthread_mutex_unlock(&g_condattr_lk);
	free(a);
	*slot = NULL;
	return 0;
}

/* the clock (AnyPS5 P/src/Cond.cpp:220-227): 0 realtime, 1 virtual, 2 profiling, 4 monotonic, any
 * other id EINVAL. A cond made with 4 waits its POSIX deadlines on CLOCK_MONOTONIC, every other id
 * on CLOCK_REALTIME (1 and 2 count process CPU time, not a clock a wait can end on; not modelled) */
static int condattr_setclock(struct ariel_condattr **slot, int clock)
{
	struct ariel_condattr *a = condattr_of(slot);
	if (!a)
		return BSD_EINVAL;
	if (clock != 0 && clock != 1 && clock != 2 && clock != 4)
		return BSD_EINVAL;
	a->clock = clock;
	return 0;
}

int scePthreadCondattrInit(struct ariel_condattr **a)
{ ARIEL_CALL_HOT("%p", (void *)a); return sce(condattr_init(a)); }
int scePthreadCondattrDestroy(struct ariel_condattr **a)
{ ARIEL_CALL_HOT("%p", (void *)a); return sce(condattr_destroy(a)); }
int scePthreadCondattrSetclock(struct ariel_condattr **a, int clock)
{ ARIEL_CALL_HOT("%p, %d", (void *)a, clock); return sce(condattr_setclock(a, clock)); }

/* lot hb2 (research/libkernel-spec/threads-hb2.md): the POSIX names, the bare errno (AnyPS5
 * P/Posix/Cond.cpp:66-77) */
int ariel_pthread_condattr_init(struct ariel_condattr **a)
{ ARIEL_CALL_HOT("%p", (void *)a); return condattr_init(a); }
int ariel_pthread_condattr_destroy(struct ariel_condattr **a)
{ ARIEL_CALL_HOT("%p", (void *)a); return condattr_destroy(a); }
int ariel_pthread_condattr_setclock(struct ariel_condattr **a, int clock)
{ ARIEL_CALL_HOT("%p, %d", (void *)a, clock); return condattr_setclock(a, clock); }

static int cond_init(struct ariel_cond **slot, void *const *attr)
{
	if (!slot)
		return BSD_EINVAL;
	int clock = 0;
	if (attr && *attr) {
		struct ariel_condattr *a = condattr_of((struct ariel_condattr *const *)attr);
		if (!a)
			return BSD_EINVAL;
		clock = a->clock;
	}
	struct ariel_cond *c = cond_create(0);
	if (!c)
		return BSD_ENOMEM;
	c->clock = clock;
	*slot = c;
	return 0;
}

static int cond_destroy(struct ariel_cond **slot)
{
	if (!slot)
		return BSD_EINVAL;
	_Atomic(uintptr_t) *s = (_Atomic(uintptr_t) *)slot;
	uintptr_t v = atomic_load_explicit(s, memory_order_acquire);
	if (v == COND_DESTROYED)
		return BSD_EINVAL;
	if (v) {
		struct ariel_cond *c = (struct ariel_cond *)v;
		if (atomic_load(&c->waiters))
			return BSD_EBUSY;       /* FreeBSD semantics, not checked in a source (open question 3) */
		cond_free(c);
	}
	atomic_store_explicit(s, COND_DESTROYED, memory_order_release);
	return 0;
}

static int cond_signal(struct ariel_cond **slot, int all)
{
	if (!slot)
		return BSD_EINVAL;
	struct ariel_cond *c = cond_get(slot);
	if (!c)
		return BSD_EINVAL;
	ariel_defer_begin();
	pthread_mutex_lock(&c->lk);
	for (struct ariel_wait *w = c->sleepers.first, *next; w; w = all ? next : NULL) {
		next = w->next;
		cond_wake(c, (struct cond_waiter *)w);
	}
	pthread_mutex_unlock(&c->lk);
	ariel_defer_end();
	return 0;
}

/* scePthreadCondSignalto (research/clean-room/title-i-libkernel.md 2.1; no FreeBSD counterpart): the
 * cond is judged first, then the thread (NULL EINVAL, measured on a PS5 13.60; unknown or finished
 * ESRCH, FreeBSD thr_list.c _thr_find_thread without dead threads), then whether it waits on this
 * cond now (EPERM, measured). A thread that ends after the liveness query is simply not found. */
static int cond_signalto(struct ariel_cond **slot, struct ps5_thread *thread)
{
	if (!slot)
		return BSD_EINVAL;
	struct ariel_cond *c = cond_get(slot);
	if (!c || !thread)
		return BSD_EINVAL;
	if (!ariel_thread_is_live(thread))
		return COND_MUTATION == 3 ? BSD_EPERM : BSD_ESRCH;
	ariel_defer_begin();
	pthread_mutex_lock(&c->lk);
	struct cond_waiter *w = (struct cond_waiter *)c->sleepers.first;
	while (w && w->self != thread)
		w = (struct cond_waiter *)w->w.next;
	if (COND_MUTATION == 2 && w)
		w = (struct cond_waiter *)c->sleepers.first;
	int e = w ? 0 : BSD_EPERM;
	if (w)
		cond_wake(c, w);
	while (COND_MUTATION == 1 && w && c->sleepers.first)
		cond_wake(c, (struct cond_waiter *)c->sleepers.first);
	pthread_mutex_unlock(&c->lk);
	ariel_defer_end();
	return e;
}

/* the exit work, on a thread that ends inside its wait (interleaving 8) */
static void cond_abandon(struct ariel_wait *w)
{
	struct ariel_cond *c = w->obj;
	if (COND_MUTATION == 7)
		return;
	pthread_mutex_lock(&c->lk);
	ariel_waitq_remove(&c->sleepers, w);
	pthread_mutex_unlock(&c->lk);
	atomic_fetch_sub(&c->waiters, 1);
}

/* the wait, the raise deferred: 0, a FreeBSD errno, or -1: act on a cancel */
static int cond_wait_deferred(struct ariel_cond **cslot, struct ariel_mutex **mslot, clockid_t clock,
			      const struct timespec *dl)
{
	struct ariel_cond *c = cond_get(cslot);
	if (!c)
		return BSD_EINVAL;
	uintptr_t v = atomic_load_explicit((_Atomic(uintptr_t) *)mslot, memory_order_acquire);
	if (v == MTX_DESTROYED)
		return BSD_EINVAL;
	if (v <= MTX_STATIC_ADAPTIVE)
		return BSD_EPERM;
	struct ariel_mutex *x = (struct ariel_mutex *)v;
	pthread_t self = pthread_self();
	if (atomic_load_explicit(&x->owner, memory_order_relaxed) != self)
		return BSD_EPERM;
	/* released at every recursion level for the wait, restored after */
	unsigned count = x->count;
	x->count = 0;
	atomic_store_explicit(&x->owner, (pthread_t)0, memory_order_relaxed);
	struct cond_waiter w = { .self = ariel_thread()->self };
	atomic_fetch_add(&c->waiters, 1);
	ariel_wait_enter(&w.w, c, cond_abandon);
	pthread_mutex_lock(&c->lk);
	ariel_waitq_add(&c->sleepers, &w.w, NULL);
	pthread_mutex_unlock(&x->m);
	int e = 0;
	bool cancel = ariel_cancel_wait_begin(&w.w);
	while (!cancel && !e) {
		int r = ariel_wait_sleep(&w.w, &c->lk, clock, dl);
		if (w.woken) {                  /* first: a wakeup given is never lost (2, 3) */
			COND_WOKEN_HOOK();
			break;
		}
		cancel = ariel_cancel_wait_begin(&w.w);
		if (!cancel)
			e = r;                  /* ETIMEDOUT; 0 = nothing settled, sleep again */
	}
	if (!cancel) {
		bool due = ariel_cancel_wait_end(&w.w); /* one that arrived too late stays pending */
		if (COND_MUTATION == 5 && due && w.woken) {
			cancel = true;
			if (c->sleepers.first)
				cond_wake(c, (struct cond_waiter *)c->sleepers.first);
		}
	}
	if (COND_MUTATION != 6 || !e)
		ariel_waitq_remove(&c->sleepers, &w.w); /* gave up; a woken one is off the list already */
	pthread_mutex_unlock(&c->lk);
	if (pthread_mutex_trylock(&x->m)) {
		int depth = ariel_defer_open(); /* another thread can hold it for as long as it likes */
		mutex_block(x, NULL);
		ariel_defer_close(depth);
	}
	atomic_store_explicit(&x->owner, self, memory_order_relaxed);
	x->count = count;
	if (COND_MUTATION == 6 && e) {
		pthread_mutex_lock(&c->lk);
		ariel_waitq_remove(&c->sleepers, &w.w);
		pthread_mutex_unlock(&c->lk);
	}
	ariel_wait_leave(&w.w);
	atomic_fetch_sub(&c->waiters, 1);
	return cancel ? -1 : map_linux(e);
}

/* dl NULL: no deadline. A cancellation point (research/clean-room/pthread.md 3.5): a cancel that finds
 * the thread with no wakeup ends the wait at once, and the thread exits holding the title's mutex */
static int cond_wait(struct ariel_cond **cslot, struct ariel_mutex **mslot, clockid_t clock,
		     const struct timespec *dl, const char *point)
{
	if (!cslot || !mslot)
		return BSD_EINVAL;
	ariel_defer_begin();
	int e = cond_wait_deferred(cslot, mslot, clock, dl);
	ariel_defer_end();
	if (e < 0)
		ariel_cancel_exit(point);
	return e;
}

int scePthreadCondInit(struct ariel_cond **c, void *const *a, const char *name)
{ ARIEL_CALL_HOT("%p, %p, \"%s\"", (void *)c, (void *)a, name ? name : ""); return sce(cond_init(c, a)); }
int scePthreadCondDestroy(struct ariel_cond **c)
{ ARIEL_CALL_HOT("%p", (void *)c); return sce(cond_destroy(c)); }
int scePthreadCondSignal(struct ariel_cond **c)
{ ARIEL_CALL_HOT("%p", (void *)c); return sce(cond_signal(c, 0)); }
int scePthreadCondSignalto(struct ariel_cond **c, struct ps5_thread *thread)
{ ARIEL_CALL_HOT("%p, %p", (void *)c, (void *)thread); return sce(cond_signalto(c, thread)); }
int scePthreadCondBroadcast(struct ariel_cond **c)
{ ARIEL_CALL_HOT("%p", (void *)c); return sce(cond_signal(c, 1)); }
int scePthreadCondWait(struct ariel_cond **c, struct ariel_mutex **m)
{ ARIEL_CALL_HOT("%p, %p", (void *)c, (void *)m); return sce(cond_wait(c, m, 0, NULL, "scePthreadCondWait")); }
int scePthreadCondTimedwait(struct ariel_cond **c, struct ariel_mutex **m, unsigned usec)
{
	ARIEL_CALL_HOT("%p, %p, %u", (void *)c, (void *)m, usec);
	struct timespec dl = mono_deadline(usec);   /* monotonic whatever the cond's clock (AnyPS5) */
	return sce(cond_wait(c, m, CLOCK_MONOTONIC, &dl, "scePthreadCondTimedwait"));
}

int ariel_pthread_cond_init(struct ariel_cond **c, void *const *a)
{ ARIEL_CALL_HOT("%p, %p", (void *)c, (void *)a); return cond_init(c, a); }
int ariel_pthread_cond_destroy(struct ariel_cond **c)
{ ARIEL_CALL_HOT("%p", (void *)c); return cond_destroy(c); }
int ariel_pthread_cond_signal(struct ariel_cond **c)
{ ARIEL_CALL_HOT("%p", (void *)c); return cond_signal(c, 0); }
int ariel_pthread_cond_broadcast(struct ariel_cond **c)
{ ARIEL_CALL_HOT("%p", (void *)c); return cond_signal(c, 1); }
int ariel_pthread_cond_wait(struct ariel_cond **c, struct ariel_mutex **m)
{ ARIEL_CALL_HOT("%p, %p", (void *)c, (void *)m); return cond_wait(c, m, 0, NULL, "pthread_cond_wait"); }
int ariel_pthread_cond_timedwait(struct ariel_cond **c, struct ariel_mutex **m, const struct ps5_timespec *abstime)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)c, (void *)m, (const void *)abstime);
	struct timespec dl;
	int e = abs_time(abstime, &dl);
	if (e)
		return e;
	if (!c)
		return BSD_EINVAL;
	struct ariel_cond *cc = cond_get(c);
	if (!cc)
		return BSD_EINVAL;
	/* absolute on the cond's own clock: guest 4 monotonic, else realtime */
	return cond_wait(c, m, cc->clock == 4 ? CLOCK_MONOTONIC : CLOCK_REALTIME, &dl, "pthread_cond_timedwait");
}

/* ================================== read/write locks ================================== */

#define RW_DESTROYED    1u

/* The lock's state is one 32-bit word, FreeBSD release/11.0.0 libthr's urwlock layout
 * (sys/sys/umtx.h:59-63): bit 31 a writer owns it, bit 30 writers wait, bits 0-28 the read locks
 * held. URWLOCK_READ_WAITERS (bit 29) is not used: a reader that waits is always on the slow path
 * below and is woken by the writer's unlock or give-up, both on that path too.
 *
 * The lock knows how many reads are held, not by whom (AnyPS5 5e58891 P/include/Pthread.hpp:74-76;
 * the urwlock count above). Who "already holds a read" is the calling thread's rdlock_count, one
 * count over all rwlocks (AnyPS5 P/src/Rwlock.cpp:48 readLocksHeld; FreeBSD thr_rwlock.c:153-169,
 * 177, 198, 349 curthread->rdlock_count, with the reason in its comment: not to track every holder).
 *
 * Reader path (FreeBSD thr_umtx.h:184-205 _thr_rwlock_tryrdlock, 242-269 _thr_rwlock_unlock): a
 * read lock is one compare-and-swap of count + 1 when no writer owns the lock and, unless the thread
 * already holds a read, no writer waits; a read unlock is one compare-and-swap of count - 1. Only
 * the read unlock that takes the count to 0 while a writer waits takes r->lk, to wake it.
 * Everything else (a reader refused by the fast path, every writer, every write unlock) runs under
 * r->lk, its waits in r->sleepers. Invariants:
 * (a) WRITE_OWNER and WRITE_WAITERS change only under r->lk; only the reader count changes outside.
 * (b) WRITE_WAITERS is set while waiting_writers > 0 (set by the writer under r->lk before it reads
 *     the count; cleared by the last waiting writer when it gets the lock, in the same
 *     compare-and-swap that sets WRITE_OWNER, or gives up).
 * (c) WRITE_OWNER is set by a compare-and-swap that sees the count 0, and a reader enters only by a
 *     compare-and-swap that sees WRITE_OWNER clear: on one word, the two exclude each other.
 * Interleavings that could lose a wakeup:
 * 1. A writer waits for the count to reach 0 while the last reader leaves. The writer sets
 *    WRITE_WAITERS (an atomic read-modify-write) and then reads the word, all under r->lk; the
 *    reader's decrement is a compare-and-swap on the same word. Decrement first: the writer reads
 *    count 0 and takes the lock without waiting. WRITE_WAITERS first: the decrement's compare-and-swap
 *    returns a word with WRITE_WAITERS set and count 1, so the reader takes r->lk, which it gets
 *    only once the writer gave it up to sleep, its record in r->sleepers, and wakes everyone
 *    there (a wake sent before the sleep stays in the record). A writer that sees count > 0 is
 *    therefore always woken by the last decrement.
 * 2. A reader waits behind a writer (owner or waiting). It found WRITE_OWNER or WRITE_WAITERS set
 *    under r->lk; both are cleared only under r->lk (a), by the write unlock (broadcast) or by a
 *    writer giving up (broadcast), or WRITE_WAITERS by a writer that takes the lock (then
 *    WRITE_OWNER holds the reader, and the later unlock broadcasts). The reader re-checks under
 *    r->lk before it sleeps, so a change cannot fall between its check and its sleep.
 * 3. A fast-path reader races a writer's compare-and-swap of WRITE_OWNER: (c), one of the two
 *    compare-and-swaps fails and retries from the new word (the reader then sees WRITE_OWNER and
 *    goes to the slow path, or the writer sees count > 0 and waits as in 1).
 * 4. A trywrlock sets WRITE_WAITERS for an instant (it counts as a waiting writer, as before): a
 *    reader refused meanwhile goes to the slow path, waits for r->lk, and finds the bit cleared
 *    with the broadcast that the refused trywrlock sends. A read unlock that saw the bit broadcasts
 *    to nobody: harmless.
 * 5. The last reader leaves the count at 0 with WRITE_WAITERS set and is preempted before it takes
 *    r->lk to wake the writer. The writer can be woken another way meanwhile (a trywrlock that gets
 *    in and unlocks, its own timeout), take and release the lock, and another thread can then find
 *    the lock free and destroy it: the reader would then lock freed memory. FreeBSD has no such
 *    window, its wakeup is a kernel call by address (thr_umtx.h:268 __thr_rwlock_unlock). Here the
 *    reader raises r->wakers before the compare-and-swap that may need the wake (one that leaves 0
 *    with WRITE_WAITERS set) and lowers it after r->lk is released; rw_destroy, once it finds the
 *    lock free, waits for r->wakers to reach 0 before it frees the object. Waiting rather than
 *    answering EBUSY keeps destroy's answers as before: the lock is free, the wake in flight needs
 *    only r->lk, which destroy no longer holds, so the wait is short and bounded. The increment is
 *    seen by destroy: it precedes the release compare-and-swap, and every later change of the word
 *    is a read-modify-write, so destroy's read of a free word (under r->lk) carries it.
 * 6. A title's handler ends a thread asleep here: the exit work (rw_abandon) takes its record out and,
 *    for a writer, does what a writer giving up does. The read locks it holds stay held, and
 *    r->wakers is raised only with the raise deferred, so destroy never waits for a dead thread.
 * RW_MUTATION (test_sync's controls, never in a build Ariel runs): 1 the fast and slow read paths
 * ignore WRITE_OWNER, 2 the last read unlock does not wake a waiting writer, 3 a writer reads the
 * word before it sets WRITE_WAITERS (interleaving 1 reversed), 4 destroy does not wait for r->wakers
 * (interleaving 5), 5 an attribute's destroy leaves the old value in the slot, 6 it answers 0 for a
 * value that is no live attribute. RW_TEST_HOOKS (test_sync only): rw_test_hook(where) is called at 1, after a read
 * unlock's compare-and-swap, and 2, where a writer has set WRITE_WAITERS and reads the word (with
 * mutation 3, after the read and before the bit), so a test can hold a thread in those windows;
 * rw_test_keep keeps a destroyed object's memory (so mutation 4's late reader locks memory that is
 * still mapped) */
#ifdef RW_TEST_HOOKS
void (*rw_test_hook)(int where);
int rw_test_keep;
#define RW_HOOK(w) do { if (rw_test_hook) rw_test_hook(w); } while (0)
#else
#define RW_HOOK(w) ((void)0)
#endif
#define RW_WRITE_OWNER          0x80000000u     /* URWLOCK_WRITE_OWNER */
#define RW_WRITE_WAITERS        0x40000000u     /* URWLOCK_WRITE_WAITERS */
#define RW_MAX_READERS          0x1fffffffu     /* URWLOCK_MAX_READERS */
#define RW_READERS(s)           ((s) & RW_MAX_READERS)

struct ariel_rwlock {
	_Atomic uint32_t state;         /* WRITE_OWNER | WRITE_WAITERS | read locks held, all threads */
	_Atomic uintptr_t writer;       /* the owning pthread_t, 0 = none; written only by its owner */
	pthread_mutex_t lk;             /* the slow path: writers, waits, wakeups */
	struct ariel_waitq sleepers;    /* all woken at every change, each looks again */
	unsigned waiting_writers;       /* under lk */
	_Atomic unsigned wakers;        /* read unlocks between the last decrement and its wake (5) */
};

static void *rw_create(uintptr_t init)
{
	struct ariel_rwlock *r = calloc(1, sizeof *r);
	if (!r)
		return NULL;
	pthread_mutex_init(&r->lk, NULL);
	return r;
}

static void rw_free(void *o)
{
	struct ariel_rwlock *r = o;
	pthread_mutex_destroy(&r->lk);
#ifdef RW_TEST_HOOKS
	if (rw_test_keep)
		return;
#endif
	free(r);
}

static struct ariel_rwlock *rw_get(struct ariel_rwlock **slot)
{
	if (atomic_load_explicit((_Atomic(uintptr_t) *)slot, memory_order_acquire) == RW_DESTROYED)
		return NULL;
	return resolve((void **)slot, RW_DESTROYED, 0, rw_create, rw_free);
}

/* one read lock by compare-and-swap (FreeBSD thr_umtx.h:184-205): 0 taken, EBUSY a writer owns
 * the lock or (the caller holding no read) waits, EAGAIN the count is full (:196-198) */
static int rw_try_read(struct ariel_rwlock *r, int held)
{
	/* a thread holding a read lock, on this rwlock or another, passes a waiting writer
	 * (AnyPS5 P/src/Rwlock.cpp:50-52; FreeBSD thr_rwlock.c:153-169 URWLOCK_PREFER_READER) */
	uint32_t refuse = held ? RW_WRITE_OWNER : RW_WRITE_OWNER | RW_WRITE_WAITERS;
#if RW_MUTATION == 1
	refuse &= ~RW_WRITE_OWNER;
#endif
	uint32_t s = atomic_load_explicit(&r->state, memory_order_relaxed);
	while (!(s & refuse)) {
		if (RW_READERS(s) == RW_MAX_READERS)
			return BSD_EAGAIN;
		if (atomic_compare_exchange_weak_explicit(&r->state, &s, s + 1, memory_order_acquire,
							  memory_order_relaxed))
			return 0;
	}
	return BSD_EBUSY;
}

struct rw_waiter {
	struct ariel_wait w;            /* first */
	bool write;
};

/* a writer that gives up lets readers in; r->lk held */
static void rw_writer_gave_up(struct ariel_rwlock *r)
{
	if (!--r->waiting_writers)
		atomic_fetch_and(&r->state, ~RW_WRITE_WAITERS);
	ariel_waitq_wake_all(&r->sleepers);
}

static void rw_abandon(struct ariel_wait *w)
{
	struct ariel_rwlock *r = w->obj;
	pthread_mutex_lock(&r->lk);
	ariel_waitq_remove(&r->sleepers, w);
	if (((struct rw_waiter *)w)->write)
		rw_writer_gave_up(r);
	pthread_mutex_unlock(&r->lk);
}

/* mode: 0 block, 1 try, 2 deadline */
static int rw_lock(struct ariel_rwlock **slot, int write, int mode, unsigned usec)
{
	if (!slot)
		return BSD_EINVAL;
	struct timespec dl = { 0, 0 };
	if (mode == 2)
		dl = mono_deadline(usec);
	struct ariel_rwlock *r = rw_get(slot);
	if (!r)
		return BSD_EINVAL;
	uintptr_t self = (uintptr_t)pthread_self();
	/* only this thread writes its own id there, so the answer needs no lock */
	if (atomic_load_explicit(&r->writer, memory_order_relaxed) == self) {
		if (mode == 1)
			return BSD_EBUSY;
		if (mode == 2) {        /* sleep the whole timeout (AnyPS5's model; open question 4) */
			while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &dl, NULL) == EINTR)
				;
			return BSD_ETIMEDOUT;
		}
		return BSD_EDEADLK;
	}
	const struct timespec *until = mode == 2 ? &dl : NULL;
	struct rw_waiter w = { .write = write };
	int e = 0;
	if (!write) {
		/* the count is the thread's own: nothing of it is shared between two readers that wait
		 * side by side (the 2026-11-22 commit's defect, two threads on one entry of a per-lock table) */
		int *held = &ariel_thread()->rdlock_count;
		e = rw_try_read(r, *held);
		if (e == BSD_EBUSY && mode != 1) {
			ariel_defer_begin();
			ariel_wait_enter(&w.w, r, rw_abandon);
			pthread_mutex_lock(&r->lk);
			ariel_waitq_add(&r->sleepers, &w.w, NULL);
			while ((e = rw_try_read(r, *held)) == BSD_EBUSY)
				if (ariel_wait_sleep(&w.w, &r->lk, CLOCK_MONOTONIC, until)) {
					e = BSD_ETIMEDOUT;
					break;
				}
			ariel_waitq_remove(&r->sleepers, &w.w);
			pthread_mutex_unlock(&r->lk);
			ariel_wait_leave(&w.w);
			ariel_defer_end();
		}
		if (!e)         /* AnyPS5 P/src/Rwlock.cpp:58-62 */
			++*held;
		return e;
	}
	ariel_defer_begin();
	ariel_wait_enter(&w.w, r, rw_abandon);
	pthread_mutex_lock(&r->lk);
	ariel_waitq_add(&r->sleepers, &w.w, NULL);
	r->waiting_writers++;
#if RW_MUTATION != 3
	atomic_fetch_or(&r->state, RW_WRITE_WAITERS);  /* before the count is read: interleaving 1 */
	RW_HOOK(2);
#endif
	for (int first = 1;; first = 0) {
		uint32_t s = atomic_load(&r->state);
#if RW_MUTATION == 3
		if (first) {
			RW_HOOK(2);
			atomic_fetch_or(&r->state, RW_WRITE_WAITERS);
		}
#else
		(void)first;
#endif
		if (!(s & RW_WRITE_OWNER) && !RW_READERS(s)) {
			uint32_t n = s | RW_WRITE_OWNER;
			if (r->waiting_writers == 1)
				n &= ~RW_WRITE_WAITERS;
			if (atomic_compare_exchange_strong(&r->state, &s, n))
				break;
			continue;       /* a reader passed (it held a read) or left meanwhile */
		}
		if (mode == 1) { e = BSD_EBUSY; break; }
		if (ariel_wait_sleep(&w.w, &r->lk, CLOCK_MONOTONIC, until)) { e = BSD_ETIMEDOUT; break; }
	}
	ariel_waitq_remove(&r->sleepers, &w.w);
	if (!e) {
		r->waiting_writers--;
		atomic_store_explicit(&r->writer, self, memory_order_relaxed);
	} else {
		rw_writer_gave_up(r);
	}
	pthread_mutex_unlock(&r->lk);
	ariel_wait_leave(&w.w);
	ariel_defer_end();
	return e;
}

/* The caller's write lock, else one read lock, whoever took it: the lock does not know its
 * readers, so a thread that holds no read releases another's (AnyPS5 5e58891
 * P/src/Rwlock.cpp:165-179, the same in 6c1efc7 :157-171; FreeBSD release/11.0.0
 * thr_rwlock.c:340-349 and thr_umtx.h:243-268 answer the same). EPERM: another thread holds the
 * write lock, or no read is held. The caller's own count goes down when it is not already 0
 * (AnyPS5's guard; FreeBSD decrements it without one). A read is given back by one
 * compare-and-swap; the one that leaves the count at 0 with a writer waiting wakes it under r->lk
 * (interleaving 1 above; FreeBSD's unlock takes its slow path at count 1 with waiters, thr_umtx.h
 * :257-268, and the kernel wakes them) */
static int rw_unlock(struct ariel_rwlock **slot)
{
	if (!slot)
		return BSD_EINVAL;
	uintptr_t v = atomic_load_explicit((_Atomic(uintptr_t) *)slot, memory_order_acquire);
	if (v == RW_DESTROYED)
		return BSD_EINVAL;
	if (!v)
		return BSD_EPERM;
	struct ariel_rwlock *r = (struct ariel_rwlock *)v;
	uintptr_t self = (uintptr_t)pthread_self();
	if (atomic_load_explicit(&r->writer, memory_order_relaxed) == self) {
		ariel_defer_begin();
		pthread_mutex_lock(&r->lk);
		atomic_store_explicit(&r->writer, 0, memory_order_relaxed);
		atomic_fetch_and(&r->state, ~RW_WRITE_OWNER);
		ariel_waitq_wake_all(&r->sleepers);
		pthread_mutex_unlock(&r->lk);
		ariel_defer_end();
		return 0;
	}
	uint32_t s = atomic_load_explicit(&r->state, memory_order_relaxed);
	int wake;
	for (;;) {
		if ((s & RW_WRITE_OWNER) || !RW_READERS(s))
			return BSD_EPERM;
		/* the compare-and-swap succeeds only on this very word, so the guess is exact */
		wake = RW_READERS(s) == 1 && (s & RW_WRITE_WAITERS);
		if (wake) {
			ariel_defer_begin();
			atomic_fetch_add(&r->wakers, 1);        /* interleaving 5 */
		}
		if (atomic_compare_exchange_weak_explicit(&r->state, &s, s - 1, memory_order_release,
							  memory_order_relaxed))
			break;
		if (wake) {
			atomic_fetch_sub(&r->wakers, 1);
			ariel_defer_end();
		}
	}
	RW_HOOK(1);
	int *held = &ariel_thread()->rdlock_count;
	if (*held)
		--*held;
	if (wake) {
#if RW_MUTATION != 2
		pthread_mutex_lock(&r->lk);
		ariel_waitq_wake_all(&r->sleepers);
		pthread_mutex_unlock(&r->lk);
#endif
		atomic_fetch_sub_explicit(&r->wakers, 1, memory_order_release);  /* r is not touched after */
		ariel_defer_end();
	}
	return 0;
}

static int rw_init(struct ariel_rwlock **slot)
{
	if (!slot)
		return BSD_EINVAL;
	struct ariel_rwlock *r = rw_create(0);
	if (!r)
		return BSD_ENOMEM;
	*slot = r;
	return 0;
}

static int rw_destroy(struct ariel_rwlock **slot)
{
	if (!slot)
		return BSD_EINVAL;
	_Atomic(uintptr_t) *s = (_Atomic(uintptr_t) *)slot;
	uintptr_t v = atomic_load_explicit(s, memory_order_acquire);
	if (v == RW_DESTROYED)
		return BSD_EINVAL;
	if (v) {
		struct ariel_rwlock *r = (struct ariel_rwlock *)v;
		ariel_defer_begin();
		pthread_mutex_lock(&r->lk);
		uint32_t st = atomic_load(&r->state);
		int busy = (st & RW_WRITE_OWNER) || RW_READERS(st) || r->waiting_writers;
		pthread_mutex_unlock(&r->lk);
		ariel_defer_end();
		if (busy)
			return BSD_EBUSY;       /* Ariel's own: AnyPS5 and FreeBSD 11.0 answer 0 (open question 3) */
#if RW_MUTATION != 4
		while (atomic_load_explicit(&r->wakers, memory_order_acquire))
			sched_yield();  /* a last reader's wake in flight (interleaving 5) */
#endif
		rw_free(r);
	}
	atomic_store_explicit(s, RW_DESTROYED, memory_order_release);
	return 0;
}

int scePthreadRwlockInit(struct ariel_rwlock **r, void *const *a, const char *name)
{ ARIEL_CALL_HOT("%p, %p, \"%s\"", (void *)r, (void *)a, name ? name : ""); return sce(rw_init(r)); }
int scePthreadRwlockDestroy(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return sce(rw_destroy(r)); }
int scePthreadRwlockRdlock(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return sce(rw_lock(r, 0, 0, 0)); }
int scePthreadRwlockWrlock(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return sce(rw_lock(r, 1, 0, 0)); }
int scePthreadRwlockTryrdlock(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return sce(rw_lock(r, 0, 1, 0)); }
int scePthreadRwlockTrywrlock(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return sce(rw_lock(r, 1, 1, 0)); }
int scePthreadRwlockTimedrdlock(struct ariel_rwlock **r, unsigned usec)
{ ARIEL_CALL_HOT("%p, %u", (void *)r, usec); return sce(rw_lock(r, 0, 2, usec)); }
int scePthreadRwlockTimedwrlock(struct ariel_rwlock **r, unsigned usec)
{ ARIEL_CALL_HOT("%p, %u", (void *)r, usec); return sce(rw_lock(r, 1, 2, usec)); }
int scePthreadRwlockUnlock(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return sce(rw_unlock(r)); }
int ariel_pthread_rwlock_rdlock(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return rw_lock(r, 0, 0, 0); }
int ariel_pthread_rwlock_wrlock(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return rw_lock(r, 1, 0, 0); }
int ariel_pthread_rwlock_unlock(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return rw_unlock(r); }
/* init / destroy / trywrlock: the sce calls with the bare errno (AnyPS5 P/Posix/Rwlock.cpp:43-51,
 * 139-142); destroying a never-used lock answers 0 there and here */
int ariel_pthread_rwlock_init(struct ariel_rwlock **r, void *const *a)
{ ARIEL_CALL_HOT("%p, %p", (void *)r, (void *)a); return rw_init(r); }
int ariel_pthread_rwlock_destroy(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return rw_destroy(r); }
int ariel_pthread_rwlock_trywrlock(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return rw_lock(r, 1, 1, 0); }
/* tryrdlock (title E's UI middleware, libScePosix): scePthreadRwlockTryrdlock with the bare errno
 * (AnyPS5 5e58891 P/Posix/Rwlock.cpp:146-149); a zero slot is created first, EBUSY 16 under a
 * writer (the caller itself included) or a waiting one (P/src/Rwlock.cpp:108-114), unless the
 * caller already holds a read lock, on any rwlock (:48-52). Ariel's own, as the other read paths:
 * EINVAL for a null pointer */
int ariel_pthread_rwlock_tryrdlock(struct ariel_rwlock **r)
{ ARIEL_CALL_HOT("%p", (void *)r); return rw_lock(r, 0, 1, 0); }

/* the rwlock attribute (title I; research/clean-room/title-i-rwlockattr.md). One field, as FreeBSD
 * release/11.0.0 lib/libthr/thread/thr_private.h:334-336; no setter is implemented, so it is always
 * the default and rw_init needs nothing from it. The live handles are the keys of a search tree:
 * destroy takes the slot's value out of it, and a value that is not there is refused unread */
struct ariel_rwlockattr { int pshared; };       /* 0 = private */

static pthread_mutex_t g_rwattr_lk = PTHREAD_MUTEX_INITIALIZER;
static void *g_rwattr_live;     /* tsearch's root, under g_rwattr_lk */

static int rwattr_cmp(const void *a, const void *b)
{
	return ((uintptr_t)a > (uintptr_t)b) - ((uintptr_t)a < (uintptr_t)b);
}

/* thr_rwlockattr.c:67-81; the slot's old value is not read */
static int rwattr_init(struct ariel_rwlockattr **slot)
{
	if (!slot)
		return BSD_EINVAL;
	ariel_defer_begin();
	struct ariel_rwlockattr *a = calloc(1, sizeof *a);
	pthread_mutex_lock(&g_rwattr_lk);
	bool kept = a && tsearch(a, &g_rwattr_live, rwattr_cmp);
	pthread_mutex_unlock(&g_rwattr_lk);
	if (kept)
		*slot = a;
	else
		free(a);
	ariel_defer_end();
	return kept ? 0 : BSD_ENOMEM;
}

/* thr_rwlockattr.c:44-57 (null slot, null handle: EINVAL). Ariel's choices, where FreeBSD would free
 * a bad pointer: the slot is zeroed, and a value that is no live attribute is EINVAL, left as it is */
static int rwattr_destroy(struct ariel_rwlockattr **slot)
{
	if (!slot || !*slot)
		return BSD_EINVAL;
	struct ariel_rwlockattr *a = *slot;
	ariel_defer_begin();
	pthread_mutex_lock(&g_rwattr_lk);
	bool live = tdelete(a, &g_rwattr_live, rwattr_cmp) != NULL;
	pthread_mutex_unlock(&g_rwattr_lk);
	if (live) {
#if RW_MUTATION != 5
		*slot = NULL;
#endif
		free(a);
	}
	ariel_defer_end();
#if RW_MUTATION == 6
	return 0;
#endif
	return live ? 0 : BSD_EINVAL;
}

int scePthreadRwlockattrInit(struct ariel_rwlockattr **a)
{ ARIEL_CALL_HOT("%p", (void *)a); return sce(rwattr_init(a)); }
int scePthreadRwlockattrDestroy(struct ariel_rwlockattr **a)
{ ARIEL_CALL_HOT("%p", (void *)a); return sce(rwattr_destroy(a)); }

/* ============================ thread-specific data keys ============================ */

/* PTHREAD_KEYS_MAX, FreeBSD include/pthread.h (research/clean-room/pthread.md, decision 2) */
#define KEYS_MAX        256

static atomic_bool g_key_used[KEYS_MAX + 1];    /* by PS5 key number (glibc key + 1) */
static atomic_int g_key_highest;
/* The destructors are Ariel's, not glibc's: the exit order puts the key destructors after the
 * thread_local destructors and before the return value is published
 * (threads_lifecycle_tls-model.md, "Thread exit order"), and glibc would run them only after the start
 * routine returns. ariel_keys_run_destructors() runs them from the PS5 thread's exit work. */
static void (*_Atomic g_key_dtor[KEYS_MAX + 1])(void *);

static int key_create(int *key, void (*dtor)(void *))
{
	if (!key)
		return BSD_EINVAL;
	pthread_key_t k;
	int e = pthread_key_create(&k, NULL);
	if (e)
		return map_linux(e);
	if (k + 1 > KEYS_MAX) {
		pthread_key_delete(k);
		return BSD_EAGAIN;
	}
	atomic_store(&g_key_dtor[k + 1], dtor);
	atomic_store(&g_key_used[k + 1], true);
	int hi = atomic_load(&g_key_highest);
	while ((int)k + 1 > hi && !atomic_compare_exchange_weak(&g_key_highest, &hi, (int)k + 1))
		;
	*key = (int)k + 1;
	return 0;
}

static int key_valid(int key) { return key >= 1 && key <= KEYS_MAX && atomic_load(&g_key_used[key]); }

static int key_delete(int key)
{
	if (!key_valid(key))
		return BSD_EINVAL;
	atomic_store(&g_key_used[key], false);
	atomic_store(&g_key_dtor[key], NULL);
	return map_linux(pthread_key_delete((pthread_key_t)(key - 1)));
}

static int key_set(int key, const void *v)
{
	if (!key_valid(key))
		return BSD_EINVAL;
	return map_linux(pthread_setspecific((pthread_key_t)(key - 1), v));
}

static void *key_get(int key)
{
	return key_valid(key) ? pthread_getspecific((pthread_key_t)(key - 1)) : NULL;
}

/* FreeBSD and glibc both repeat up to 4 passes (PTHREAD_DESTRUCTOR_ITERATIONS) while a destructor
 * left a value behind; each value is cleared before its destructor is called */
#define KEY_DTOR_PASSES 4
void ariel_keys_run_destructors(void)
{
	for (int pass = 0; pass < KEY_DTOR_PASSES; pass++) {
		bool ran = false;
		int hi = atomic_load(&g_key_highest);
		for (int key = 1; key <= hi; key++) {
			void (*dtor)(void *) = atomic_load(&g_key_dtor[key]);
			if (!dtor || !atomic_load(&g_key_used[key]))
				continue;
			void *v = pthread_getspecific((pthread_key_t)(key - 1));
			if (!v)
				continue;
			pthread_setspecific((pthread_key_t)(key - 1), NULL);
			dtor(v);
			ran = true;
		}
		if (!ran)
			break;
	}
}

int scePthreadKeyCreate(int *key, void (*dtor)(void *))
{
	ARIEL_CALL_HOT("%p, %p", (void *)key, (void *)dtor);
	int e = key_create(key, dtor);
	if (!e)
		printf("[tsd] key %d created (highest so far %d)\n", *key, atomic_load(&g_key_highest));
	return sce(e);
}
int scePthreadKeyDelete(int key)
{ ARIEL_CALL_HOT("%d", key); return sce(key_delete(key)); }
int scePthreadSetspecific(int key, const void *v)
{ ARIEL_CALL_HOT("%d, %p", key, v); return sce(key_set(key, v)); }
void *scePthreadGetspecific(int key)
{ ARIEL_CALL_HOT("%d", key); return key_get(key); }
int ariel_pthread_key_create(int *key, void (*dtor)(void *))
{
	ARIEL_CALL_HOT("%p, %p", (void *)key, (void *)dtor);
	int e = key_create(key, dtor);
	if (!e)
		printf("[tsd] key %d created (highest so far %d)\n", *key, atomic_load(&g_key_highest));
	return e;
}
int ariel_pthread_key_delete(int key)
{ ARIEL_CALL_HOT("%d", key); return key_delete(key); }
int ariel_pthread_setspecific(int key, const void *v)
{ ARIEL_CALL_HOT("%d, %p", key, v); return key_set(key, v); }
void *ariel_pthread_getspecific(int key)
{ ARIEL_CALL_HOT("%d", key); return key_get(key); }

/* ======================================= once ======================================= */

#define ONCE_NEVER      0
#define ONCE_DONE       1
#define ONCE_RUNNING    2

int scePthreadOnce(int32_t *once, void (*init)(void))
{
	ARIEL_CALL_HOT("%p, %p", (void *)once, (void *)init);
	if (!once || !init)
		return sce(BSD_EINVAL);
	_Atomic(int32_t) *w = (_Atomic(int32_t) *)once;
	for (;;) {
		int32_t s = atomic_load_explicit(w, memory_order_acquire);
		if (s == ONCE_DONE)
			return 0;
		if (s == ONCE_NEVER) {
			if (!atomic_compare_exchange_strong_explicit(w, &s, ONCE_RUNNING, memory_order_acquire,
								    memory_order_acquire))
				continue;
			init();
			atomic_store_explicit(w, ONCE_DONE, memory_order_release);
			syscall(SYS_futex, once, FUTEX_WAKE_PRIVATE, INT_MAX, NULL, NULL, 0);
			return 0;
		}
		if (s != ONCE_RUNNING) {
			printf("[warn] scePthreadOnce: state %d is none of 0/1/2\n", s);
			return sce(BSD_EINVAL);
		}
		syscall(SYS_futex, once, FUTEX_WAIT_PRIVATE, ONCE_RUNNING, NULL, NULL, 0);
	}
}

/* the POSIX name: the same states, EINVAL as the bare 22 (AnyPS5 P/Posix/Once.cpp:26-33) */
int ariel_pthread_once(int32_t *once, void (*init)(void))
{
	return scePthreadOnce(once, init) & 0xFFFF;
}

/* ================================ POSIX semaphores ================================ */

/* Unnamed semaphores, research/clean-room/pthread.md 3.2, FreeBSD's semantics (lib/libc/gen/sem_new.c):
 * 0, or -1 with the title's errno (FreeBSD numbers), errno untouched on success.
 * The title's sem_t: its size on the PS5 has no source (FreeBSD 11's is 16 bytes), so Ariel writes
 * bytes 0..7 only and never touches the rest (decision 3). Those 8 bytes are a ticket, not a
 * pointer: the low 32 bits the index of a semaphore object in Ariel's table (from 1), the high 32
 * bits the object's generation at init (never 0). Every call checks both against the table, so a
 * zero slot, a destroyed one or any other value is EINVAL and Ariel never follows an address the
 * title wrote. Objects are never freed: a destroyed one goes back to a free list and a later init
 * gives it a new generation, unless threads were still blocked in it (then it is kept as it is, and
 * they stay blocked). */
#define PS5_SEM_VALUE_MAX 0x7fffffffu   /* SEM_VALUE_MAX = __INT_MAX, FreeBSD include/semaphore.h */
#define SEM_PAGE_OBJS     1024u         /* implementer's choice: up to 1024 * 1024 - 1 at once */
#define SEM_PAGES         1024u

struct ps5_sem {
	pthread_mutex_t lk;
	struct ariel_waitq sleepers;    /* a post wakes the first one asleep that no other post has woken */
	uint32_t gen;                   /* the live ticket's generation; 0 while not in use */
	uint32_t count;
	unsigned blocked;               /* threads inside sem_wait / sem_timedwait's wait */
	uint32_t next_free;             /* free-list link (an index, 0 = end) */
};

static struct ps5_sem *_Atomic g_sem_page[SEM_PAGES];
static pthread_mutex_t g_sem_table_lk = PTHREAD_MUTEX_INITIALIZER;     /* the table's growth and free list */
static uint32_t g_sem_free;             /* first free index, 0 = none */
static uint32_t g_sem_top = 1;          /* the next index never used (0 is never a ticket) */
static uint32_t g_sem_gen;              /* the last generation handed out */

static int sem_error(int e)
{
	ariel_thread()->errno_bsd = e;
	return -1;
}

static struct ps5_sem *sem_at(uint32_t idx)
{
	if (!idx || idx >= SEM_PAGE_OBJS * SEM_PAGES)
		return NULL;
	struct ps5_sem *page = atomic_load_explicit(&g_sem_page[idx / SEM_PAGE_OBJS], memory_order_acquire);
	return page ? &page[idx % SEM_PAGE_OBJS] : NULL;
}

static void sem_unlock(struct ps5_sem *s)
{
	pthread_mutex_unlock(&s->lk);
	ariel_defer_end();
}

/* the live object the title's sem_t names, locked and the raise deferred (until sem_unlock); NULL if
 * none */
static struct ps5_sem *sem_lock(void *sem, uint32_t *idx_out)
{
	if (!sem)
		return NULL;
	uint64_t ticket;
	memcpy(&ticket, sem, sizeof ticket);
	uint32_t idx = (uint32_t)ticket, gen = (uint32_t)(ticket >> 32);
	struct ps5_sem *s = gen ? sem_at(idx) : NULL;
	if (!s)
		return NULL;
	ariel_defer_begin();
	pthread_mutex_lock(&s->lk);
	if (s->gen != gen) {
		sem_unlock(s);
		return NULL;
	}
	if (idx_out)
		*idx_out = idx;
	return s;
}

/* a free index with a fresh generation, or 0 when the table is full or out of memory */
static uint32_t sem_claim(uint32_t *gen)
{
	ariel_defer_begin();
	pthread_mutex_lock(&g_sem_table_lk);
	uint32_t idx = g_sem_free;
	if (idx) {
		g_sem_free = sem_at(idx)->next_free;
	} else if (g_sem_top < SEM_PAGE_OBJS * SEM_PAGES) {
		uint32_t p = g_sem_top / SEM_PAGE_OBJS;
		if (!atomic_load_explicit(&g_sem_page[p], memory_order_relaxed)) {
			struct ps5_sem *page = calloc(SEM_PAGE_OBJS, sizeof *page);
			if (page)
				for (uint32_t i = 0; i < SEM_PAGE_OBJS; i++)
					pthread_mutex_init(&page[i].lk, NULL);
			atomic_store_explicit(&g_sem_page[p], page, memory_order_release);
		}
		if (atomic_load_explicit(&g_sem_page[p], memory_order_relaxed))
			idx = g_sem_top++;
	}
	if (++g_sem_gen == 0)
		g_sem_gen = 1;
	*gen = g_sem_gen;
	pthread_mutex_unlock(&g_sem_table_lk);
	ariel_defer_end();
	return idx;
}

static void sem_release(uint32_t idx)
{
	ariel_defer_begin();
	pthread_mutex_lock(&g_sem_table_lk);
	sem_at(idx)->next_free = g_sem_free;
	g_sem_free = idx;
	pthread_mutex_unlock(&g_sem_table_lk);
	ariel_defer_end();
}

int ariel_sem_init(void *sem, int pshared, unsigned value)
{
	ARIEL_CALL_HOT("%p, %d, %u", sem, pshared, value);
	(void)pshared;                  /* one process: every semaphore is private to it */
	if (!sem || value > PS5_SEM_VALUE_MAX)
		return sem_error(BSD_EINVAL);
	uint32_t gen, idx = sem_claim(&gen);
	if (!idx)
		return sem_error(BSD_ENOMEM);
	struct ps5_sem *s = sem_at(idx);
	ariel_defer_begin();
	pthread_mutex_lock(&s->lk);
	s->gen = gen;
	s->count = value;
	s->blocked = 0;
	sem_unlock(s);
	uint64_t ticket = (uint64_t)gen << 32 | idx;
	memcpy(sem, &ticket, sizeof ticket);
	return 0;
}

int ariel_sem_destroy(void *sem)
{
	ARIEL_CALL_HOT("%p", sem);
	uint32_t idx;
	struct ps5_sem *s = sem_lock(sem, &idx);
	if (!s)
		return sem_error(BSD_EINVAL);
	s->gen = 0;
	unsigned blocked = s->blocked;
	sem_unlock(s);
	memset(sem, 0, sizeof(uint64_t));
	if (blocked)
		printf("[warn] sem_destroy %p: %u thread(s) still waiting; they stay blocked (POSIX: undefined)\n",
		       sem, blocked);
	else
		sem_release(idx);
	return 0;
}

/* sem_wait and sem_timedwait (timed: abstime on the realtime clock, NULL = no deadline). The order:
 * validity, the cancellation point, a count already there, the time's check, the wait (FreeBSD
 * _sem_clockwait_np). A thread cancelled in the wait, or ended there by a title's handler, takes no
 * count; a post it may have been woken by goes on to another waiter (sem_leave). So does a post given to
 * a thread that a title's handler interrupts (sem_interrupted), and none is given to it while the handler
 * runs: the count stays for whoever looks first, that thread too when its handler returns.
 * SEM_TEST_HOOKS (test_threads only): sem_test_hook() is called on a cancelled waiter, its decision
 * made, with the semaphore's lock released, so a test can post there: the state of a post that
 * arrives while the waiter is being cancelled (a count there when it acts on the cancel). */
#ifdef SEM_TEST_HOOKS
void (*sem_test_hook)(void);
#endif
struct sem_waiter {
	struct ariel_wait w;            /* first */
	bool posted;                    /* a post woke it, and it has not looked since */
	bool away;                      /* it runs a title's handler: not asleep, it looks when it is back */
};

/* a count is there: wake the first waiter asleep that no post has woken yet; s->lk held */
static void sem_wake_one(struct ps5_sem *s)
{
	struct sem_waiter *w = (struct sem_waiter *)s->sleepers.first;
	while (w && (w->posted || w->away))
		w = (struct sem_waiter *)w->w.next;
	if (w) {
		w->posted = true;
		ariel_wait_wake(&w->w);
	}
}

/* the waiter is out; with no count taken, one that is there goes on to another; s->lk held */
static void sem_leave(struct ps5_sem *s, struct sem_waiter *w, bool took)
{
	ariel_waitq_remove(&s->sleepers, &w->w);
	s->blocked--;
	if (!took && s->count)
		sem_wake_one(s);
}

static void sem_interrupted(struct ariel_wait *aw)
{
	struct sem_waiter *w = (struct sem_waiter *)aw;
	struct ps5_sem *s = aw->obj;
	pthread_mutex_lock(&s->lk);
	w->away = true;
	__atomic_store_n(&aw->word, 1, __ATOMIC_RELEASE);       /* its sleep ends when the handler returns */
	if (w->posted && s->count)
		sem_wake_one(s);
	pthread_mutex_unlock(&s->lk);
}

static void sem_abandon(struct ariel_wait *w)
{
	struct ps5_sem *s = w->obj;
	pthread_mutex_lock(&s->lk);
	sem_leave(s, (struct sem_waiter *)w, false);
	pthread_mutex_unlock(&s->lk);
}

static int sem_wait_common(void *sem, bool timed, const struct ps5_timespec *abstime, const char *point)
{
	struct ps5_sem *s = sem_lock(sem, NULL);
	if (!s)
		return sem_error(BSD_EINVAL);
	int e = 0;
	struct timespec dl = { 0, 0 };
	struct sem_waiter w = { .posted = false };
	ariel_wait_enter(&w.w, s, sem_abandon);
	w.w.interrupted = sem_interrupted;
	ariel_waitq_add(&s->sleepers, &w.w, NULL);
	s->blocked++;
	bool cancelled = ariel_cancel_wait_begin(&w.w);
	if (!cancelled && !s->count && timed && abstime) {
		if (abstime->tv_nsec < 0 || abstime->tv_nsec > 999999999)
			e = BSD_EINVAL;
		else if (abstime->tv_sec >= 0)
			dl = (struct timespec){ (time_t)abstime->tv_sec, (long)abstime->tv_nsec };
	}
	while (!cancelled && !e && !s->count) {
		w.posted = false;
		int r = ariel_wait_sleep(&w.w, &s->lk, CLOCK_REALTIME, timed && abstime ? &dl : NULL);
		w.away = false;
		cancelled = ariel_cancel_wait_begin(&w.w);
		if (!cancelled && r == ETIMEDOUT && !s->count)
			e = BSD_ETIMEDOUT;
	}
	if (!cancelled)
		ariel_cancel_wait_end(&w.w);    /* decided: a cancel arriving now waits for the next point */
#ifdef SEM_TEST_HOOKS
	if (cancelled && sem_test_hook) {
		pthread_mutex_unlock(&s->lk);
		sem_test_hook();
		pthread_mutex_lock(&s->lk);
	}
#endif
	bool took = !cancelled && !e;
	if (took)
		s->count--;
	sem_leave(s, &w, took);
	ariel_wait_leave(&w.w);
	sem_unlock(s);
	if (cancelled)
		ariel_cancel_exit(point);
	return e ? sem_error(e) : 0;
}

int ariel_sem_wait(void *sem)
{
	ARIEL_CALL_HOT("%p", sem);
	return sem_wait_common(sem, false, NULL, "sem_wait");
}

/* a null time: no deadline (research/clean-room/pthread.md, decision 4) */
int ariel_sem_timedwait(void *sem, const struct ps5_timespec *abstime)
{
	ARIEL_CALL_HOT("%p, %p", sem, (const void *)abstime);
	return sem_wait_common(sem, true, abstime, "sem_timedwait");
}

/* not a cancellation point (FreeBSD; POSIX) */
int ariel_sem_trywait(void *sem)
{
	ARIEL_CALL_HOT("%p", sem);
	struct ps5_sem *s = sem_lock(sem, NULL);
	if (!s)
		return sem_error(BSD_EINVAL);
	bool took = s->count > 0;
	if (took)
		s->count--;
	sem_unlock(s);
	return took ? 0 : sem_error(BSD_EAGAIN);
}

int ariel_sem_post(void *sem)
{
	ARIEL_CALL_HOT("%p", sem);
	struct ps5_sem *s = sem_lock(sem, NULL);
	if (!s)
		return sem_error(BSD_EINVAL);
	if (s->count >= PS5_SEM_VALUE_MAX) {
		sem_unlock(s);
		return sem_error(BSD_EOVERFLOW);
	}
	s->count++;
	sem_wake_one(s);
	sem_unlock(s);
	return 0;
}

/* the count, never negative (FreeBSD USEM_COUNT: waiters are not counted); a null output EINVAL
 * (decision 4) */
int ariel_sem_getvalue(void *sem, int *value)
{
	ARIEL_CALL_HOT("%p, %p", sem, (void *)value);
	if (!value)
		return sem_error(BSD_EINVAL);
	struct ps5_sem *s = sem_lock(sem, NULL);
	if (!s)
		return sem_error(BSD_EINVAL);
	*value = (int)s->count;
	sem_unlock(s);
	return 0;
}
