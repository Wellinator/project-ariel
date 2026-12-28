// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel / libkernel_sync_on_address: wait and wake on an address, as specified
 * in research/libkernel-spec/sync.md (sceKernelSyncOnAddressWait / Wait32 / Wait64 / Wake; sources
 * there, evidence level 3: AnyPS5 6c1efc7 core/libs/prx/libkernel/SyncOnAddress/src/
 * SyncOnAddress.cpp; read, not copied). Title A's libc.prx imports the four from libkernel, its
 * PS5Util.prx Wait and Wake from libkernel_sync_on_address: one function each, both rows.
 *
 * One process-wide table of waiters keyed by the address alone (any width), hashed into buckets of
 * a mutex and a FIFO list. The value is compared under the bucket mutex, which every waker takes,
 * so a wake cannot fall between the check and the sleep. Each waiter sleeps on its own record
 * (process.h, "Waits") and returns 0 only after a waker picked it: no spurious wakes. FreeBSD takes a
 * thread off the sleep queue before its handler runs, so a wake reaches another waiter
 * (sys/kern/subr_sleepqueue.c, sleepq_catch_signals): here a waiter that runs a title's handler is
 * picked only when no other is left on the address (it keeps its place, so no wake is lost to it), and
 * one that the handler ends leaves the table and passes on a wake it had been picked for. Unaligned
 * addresses work (the value is read with memcpy), and the 64-bit form compares all 64 bits, which a
 * Linux futex cannot. Timeouts: a pointer to microseconds, null = forever, in/out (the time left,
 * 0 after a timeout); *timeout == 0 is ETIMEDOUT at once. Errors are 0x80020000 | FreeBSD errno:
 * EAGAIN 35 (the value differs), ETIMEDOUT 60, EFAULT 14 (null address).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "process.h"

#define SCE_EFAULT      ((int)0x8002000Eu)
#define SCE_EAGAIN      ((int)0x80020023u)
#define SCE_ETIMEDOUT   ((int)0x8002003Cu)
#define NBUCKETS        256

struct waiter {
	struct ariel_wait w;            /* first */
	const void *addr;
	bool woken;
	bool away;                      /* it runs a title's handler */
};

struct bucket {
	pthread_mutex_t lk;
	struct ariel_waitq q;
};

static struct bucket g_buckets[NBUCKETS];
static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static void init_buckets(void)
{
	for (unsigned i = 0; i < NBUCKETS; i++)
		pthread_mutex_init(&g_buckets[i].lk, NULL);
}

static struct bucket *bucket_of(const void *a)
{
	uint64_t h = (uint64_t)(uintptr_t)a * 0x9E3779B97F4A7C15ull;
	return &g_buckets[h >> 56];
}

static uint64_t now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

/* wakes up to want waiters on addr in arrival order, those asleep before those in a title's handler;
 * b->lk held; returns how many */
static int wake_on(struct bucket *b, const void *addr, int want)
{
	int woken = 0;
	for (int away = 0; away < 2; away++)
		for (struct waiter *p = (struct waiter *)b->q.first, *next; p && woken < want; p = next) {
			next = (struct waiter *)p->w.next;
			if (p->addr != addr || p->away != away)
				continue;
			ariel_waitq_remove(&b->q, &p->w);
			p->woken = true;
			ariel_wait_wake(&p->w);
			woken++;
		}
	return woken;
}

static void wait_interrupted(struct ariel_wait *aw)
{
	struct bucket *b = aw->obj;
	pthread_mutex_lock(&b->lk);
	((struct waiter *)aw)->away = true;
	__atomic_store_n(&aw->word, 1, __ATOMIC_RELEASE);       /* its sleep ends when the handler returns */
	pthread_mutex_unlock(&b->lk);
}

static void wait_abandon(struct ariel_wait *aw)
{
	struct waiter *w = (struct waiter *)aw;
	struct bucket *b = aw->obj;
	pthread_mutex_lock(&b->lk);
	ariel_waitq_remove(&b->q, aw);
	if (w->woken)
		wake_on(b, w->addr, 1);
	pthread_mutex_unlock(&b->lk);
}

static int wait_on(const void *addr, uint64_t expected, unsigned width, unsigned *timeout)
{
	if (timeout && *timeout == 0)
		return SCE_ETIMEDOUT;
	if (!addr)
		return SCE_EFAULT;
	ariel_defer_begin();
	pthread_once(&g_once, init_buckets);
	struct bucket *b = bucket_of(addr);
	pthread_mutex_lock(&b->lk);
	uint64_t v = 0;
	memcpy(&v, addr, width);
	if (v != expected) {
		pthread_mutex_unlock(&b->lk);
		ariel_defer_end();
		return SCE_EAGAIN;
	}
	struct waiter w = { .addr = addr };
	ariel_wait_enter(&w.w, b, wait_abandon);
	w.w.interrupted = wait_interrupted;
	ariel_waitq_add(&b->q, &w.w, NULL);
	uint64_t start = now_us(), limit = timeout ? *timeout : 0;
	struct timespec dl;
	if (timeout) {
		clock_gettime(CLOCK_MONOTONIC, &dl);
		dl.tv_sec += (time_t)(limit / 1000000u);
		dl.tv_nsec += (long)(limit % 1000000u) * 1000;
		if (dl.tv_nsec >= 1000000000L)
			dl.tv_sec++, dl.tv_nsec -= 1000000000L;
	}
	int rc = 0;
	while (!w.woken) {
		int e = ariel_wait_sleep(&w.w, &b->lk, CLOCK_MONOTONIC, timeout ? &dl : NULL);
		w.away = false;
		if (e == ETIMEDOUT && !w.woken) {
			ariel_waitq_remove(&b->q, &w.w);
			rc = SCE_ETIMEDOUT;
			break;
		}
	}
	pthread_mutex_unlock(&b->lk);
	ariel_wait_leave(&w.w);
	ariel_defer_end();
	if (timeout) {
		uint64_t spent = now_us() - start;
		*timeout = rc ? 0 : (unsigned)(spent >= limit ? 0 : limit - spent);
	}
	return rc;
}

int sceKernelSyncOnAddressWait(uint32_t *addr, uint32_t expected, unsigned *timeout, const char *name)
{
	ARIEL_CALL_HOT("%p, %#x, %p (%u), \"%s\"", (void *)addr, expected, (void *)timeout, timeout ? *timeout : 0,
		       name ? name : "");
	return wait_on(addr, expected, 4, timeout);
}

int sceKernelSyncOnAddressWait32(uint32_t *addr, uint32_t expected, unsigned *timeout, const char *name)
{
	return sceKernelSyncOnAddressWait(addr, expected, timeout, name);
}

int sceKernelSyncOnAddressWait64(uint64_t *addr, uint64_t expected, unsigned *timeout, const char *name)
{
	ARIEL_CALL_HOT("%p, %#llx, %p (%u), \"%s\"", (void *)addr, (unsigned long long)expected, (void *)timeout,
		       timeout ? *timeout : 0, name ? name : "");
	return wait_on(addr, expected, 8, timeout);
}

/* wakes up to count waiters in arrival order, at least one even for count <= 0 (AnyPS5's rule,
 * sync.md open); returns how many */
int sceKernelSyncOnAddressWake(void *addr, int32_t count)
{
	ARIEL_CALL_HOT("%p, %d", addr, count);
	ariel_defer_begin();
	pthread_once(&g_once, init_buckets);
	struct bucket *b = bucket_of(addr);
	pthread_mutex_lock(&b->lk);
	int woken = wake_on(b, addr, count <= 0 ? 1 : count);
	pthread_mutex_unlock(&b->lk);
	ariel_defer_end();
	return woken;
}

int ariel_clock_gettime(int id, void *tp);

/* ---- _umtx_op (libkernel 04AjkP0jO9U): FreeBSD's _umtx_op(2) as the console exports it.
 * Specification: research/clean-room/kernel_sync.md section 6 and the decisions of 2026-12-20 at
 * its end. Facts: FreeBSD 11.0.0 sys/sys/umtx.h (operation numbers, UMTX_ABSTIME), sys/sys/_umtx.h
 * (struct _umtx_time), sys/kern/kern_umtx.c (sys__umtx_op, do_wait, umtx_copyin_umtx_time,
 * umtx_key_get, __umtx_op_nwake_private) and lib/libthr/thread/thr_umtx.c (a size of 0 with a
 * timespec pointer). Result: 0, or -1 with the title's errno (FreeBSD numbers). Waits and wakes
 * go through the address table above, so a _umtx_op waiter and a sceKernelSyncOnAddress* waiter
 * on one address see each other's wakes (one process: FreeBSD's private and shared keys name the
 * same word). Unaligned words are accepted (decided 2026-12-20; the table reads with memcpy). */

enum {
	UMTX_OP_WAIT = 2,               /* the native long: 64 bits on amd64 */
	UMTX_OP_WAKE = 3,
	UMTX_OP_WAIT_UINT = 11,         /* a 32-bit word */
	UMTX_OP_WAIT_UINT_PRIVATE = 15,
	UMTX_OP_WAKE_PRIVATE = 16,
	UMTX_OP_NWAKE_PRIVATE = 21,
	UMTX_OP_LAST = 26,              /* UMTX_OP_ROBUST_LISTS: FreeBSD 11's table ends here */
	UMTX_OP_CONSOLE_27 = 27,        /* the console answers it (fw 13.40), meaning unknown */
};
#define UMTX_ABSTIME            0x01u
#define BSD_EFAULT              14
#define BSD_EINVAL              22
#define BSD_EOPNOTSUPP          45
#define BSD_ETIMEDOUT           60
#define NS_PER_S                1000000000ull

/* sys/sys/_umtx.h struct _umtx_time: a timespec, then _flags (offset 16) and _clockid (20) */
struct umtx_time_arg {
	int64_t tv_sec, tv_nsec;
	uint32_t flags, clockid;
};

static int umtx_fail(int bsd_errno)
{
	ariel_thread()->errno_bsd = bsd_errno;
	return -1;
}

static uint64_t mono_ns(void)
{
	struct timespec m;
	clock_gettime(CLOCK_MONOTONIC, &m);
	return (uint64_t)m.tv_sec * NS_PER_S + (uint64_t)m.tv_nsec;
}

/* the wait's limit as a CLOCK_MONOTONIC deadline in ns, *forever when uaddr2 is null; 0 or a
 * FreeBSD errno. Nothing is written back to the caller's time. */
static int umtx_deadline(void *size_arg, const void *tp, bool *forever, uint64_t *deadline)
{
	*forever = true;
	if (!tp)
		return 0;
	struct umtx_time_arg t = { 0 };
	size_t size = (size_t)(uintptr_t)size_arg;
	bool full = size > 2 * sizeof(int64_t);         /* larger than a timespec: a _umtx_time */
	memcpy(&t, tp, full ? sizeof t : 2 * sizeof(int64_t));
	if (t.tv_sec < 0 || t.tv_nsec < 0 || t.tv_nsec >= (int64_t)NS_PER_S)
		return BSD_EINVAL;
	uint64_t now = mono_ns(), span;
	if (full && (t.flags & UMTX_ABSTIME)) {
		struct { int64_t tv_sec, tv_nsec; } c;
		if (ariel_clock_gettime((int)t.clockid, &c))
			return BSD_EINVAL;      /* an unknown clock id (decided 2026-12-20) */
		int64_t s = t.tv_sec - c.tv_sec, ns = t.tv_nsec - c.tv_nsec;
		if (ns < 0)
			s--, ns += (int64_t)NS_PER_S;
		span = s < 0 ? 0 : (uint64_t)s * NS_PER_S + (uint64_t)ns;
	} else {
		span = (uint64_t)t.tv_sec * NS_PER_S + (uint64_t)t.tv_nsec;
	}
	*forever = false;
	*deadline = span > UINT64_MAX - now ? UINT64_MAX : now + span;
	return 0;
}

static int umtx_wait(const void *obj, uint64_t val, unsigned width, void *size_arg, const void *tp)
{
	bool forever;
	uint64_t deadline = 0;
	int e = umtx_deadline(size_arg, tp, &forever, &deadline);       /* the time before the object */
	if (e)
		return umtx_fail(e);
	if (!obj)
		return umtx_fail(BSD_EFAULT);
	if (width == 4 && val > UINT32_MAX)
		return 0;               /* the word, widened, can never equal it: "different" */
	for (;;) {
		unsigned us = 0, *limit = NULL;
		if (!forever) {
			uint64_t now = mono_ns();
			if (now >= deadline) {
				/* no time left: the value alone decides between 0 and ETIMEDOUT */
				uint64_t cur = 0;
				memcpy(&cur, obj, width);
				return cur == val ? umtx_fail(BSD_ETIMEDOUT) : 0;
			}
			uint64_t left = (deadline - now + 999) / 1000;
			us = left > UINT32_MAX ? UINT32_MAX : (unsigned)left;
			limit = &us;
		}
		int r = wait_on(obj, val, width, limit);
		if (r == SCE_ETIMEDOUT)
			continue;       /* a slice of a longer wait, or the deadline: decided above */
		if (r == SCE_EFAULT)
			return umtx_fail(BSD_EFAULT);
		return 0;               /* woken, or the value differs */
	}
}

int ariel_umtx_op(void *obj, int op, uint64_t val, void *uaddr1, void *uaddr2)
{
	ARIEL_CALL_HOT("%p, %d, %#llx, %p, %p", obj, op, (unsigned long long)val, uaddr1, uaddr2);
	switch (op) {
	case 0:
	case 1:
		return umtx_fail(BSD_EOPNOTSUPP);       /* RESERVED0 / 1: __umtx_op_unimpl */
	case UMTX_OP_WAIT:
		return umtx_wait(obj, val, 8, uaddr1, uaddr2);
	case UMTX_OP_WAIT_UINT:
	case UMTX_OP_WAIT_UINT_PRIVATE:
		return umtx_wait(obj, val, 4, uaddr1, uaddr2);
	case UMTX_OP_WAKE:
	case UMTX_OP_WAKE_PRIVATE:
		/* address 0: a shared key cannot be looked up (EFAULT), a private one needs no lookup */
		if (!obj)
			return op == UMTX_OP_WAKE ? umtx_fail(BSD_EFAULT) : 0;
		/* val <= 0 still wakes one (the table's rule, as FreeBSD's umtxq_signal_queue); above
		 * INT32_MAX every waiter (decided 2026-12-20). Returns 0, not the count. */
		sceKernelSyncOnAddressWake(obj, val > INT32_MAX ? INT32_MAX : (int32_t)val);
		return 0;
	case UMTX_OP_NWAKE_PRIVATE: {
		int n = (int)val;
		if (n <= 0)
			return 0;
		if (!obj)
			return umtx_fail(BSD_EFAULT);
		for (int i = 0; i < n; i++) {   /* each address: all its waiters */
			void *a;
			memcpy(&a, (const char *)obj + (size_t)i * sizeof a, sizeof a);
			if (a)
				sceKernelSyncOnAddressWake(a, INT32_MAX);
		}
		return 0;
	}
	default:
		break;
	}
	if ((op > 1 && op <= UMTX_OP_LAST) || op == UMTX_OP_CONSOLE_27) {
		/* a real operation with no model and no source for its answer: the run stops, naming it */
		char why[128];
		snprintf(why, sizeof why, "_umtx_op: operation %d is not supplied (object %p, val %#llx)\n", op, obj,
			 (unsigned long long)val);
		ariel_stop(why);
		return umtx_fail(BSD_EINVAL);   /* not reached: ariel_stop ends the run */
	}
	return umtx_fail(BSD_EINVAL);           /* outside the table, negative operations included */
}

/* the 8- and 16-bit forms: the same wait at their width (AnyPS5 SyncOnAddress/src/
 * SyncOnAddress.cpp:788-810, one template over the load width) */
int sceKernelSyncOnAddressWait8(uint8_t *addr, uint8_t expected, unsigned *timeout, const char *name)
{
	ARIEL_CALL_HOT("%p, %#x, %p (%u), \"%s\"", (void *)addr, expected, (void *)timeout, timeout ? *timeout : 0,
		       name ? name : "");
	return wait_on(addr, expected, 1, timeout);
}

int sceKernelSyncOnAddressWait16(uint16_t *addr, uint16_t expected, unsigned *timeout, const char *name)
{
	ARIEL_CALL_HOT("%p, %#x, %p (%u), \"%s\"", (void *)addr, expected, (void *)timeout, timeout ? *timeout : 0,
		       name ? name : "");
	return wait_on(addr, expected, 2, timeout);
}
