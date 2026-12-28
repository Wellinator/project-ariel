// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: event flags and counting semaphores (sceKernel*EventFlag,
 * sceKernel*Sema). Specification: research/clean-room/kernel_sync.md (sections 2-5 and the
 * decisions of 2026-12-20 at its end); every rule below names its paragraph there. Error codes
 * are 0x80020000 | FreeBSD errno (FreeBSD sys/sys/errno.h), returned, never put in errno.
 *
 * The model (Ariel's own design; the spec leaves all of it to the implementer):
 * - Objects live in one process-wide slot table. A handle is a small number (slot index + 1)
 *   with a generation above it, so a stale, deleted, foreign or garbage handle is recognised by
 *   a table lookup alone, never by touching memory through it (spec section 2, "Handles").
 * - Each object has its own mutex and an ordered queue of waiters. A waiter is a record on the
 *   waiting thread's own stack, with the futex it sleeps on (process.h, "Waits"). Whoever changes the
 *   object (set, signal, cancel, delete) decides each waiter's outcome under the object's lock
 *   and marks it done; the waiter only reads its outcome. So the release order is the queue
 *   order at that moment, independent of the host's wake order (spec 3 "Set", 4 "Signal").
 * - Lifetime: the table holds one reference, every call and every blocked waiter one more; the
 *   memory goes with the last reference, so delete returns at once without a use-after-free.
 * - Queue order: arrival, or, for the priority attribute (0x02 for both kinds), the waiting
 *   thread's PS5 priority at the moment it starts to wait, the lower number first, arrival among
 *   equals (spec 4 "WaitSema"; event flags the same, decided 2026-12-20).
 * - Exceptions: every stretch holding a lock of this file is inside ariel_defer_begin/end, and a
 *   blocked wait opens the bracket while it sleeps, no lock held, so the thread can still take a raised
 *   exception (spec 5, kernel_exception.c's header). A handler that ends the thread there
 *   (scePthreadExit) ends its wait (wait_abandon) and its record leaves the queue. FreeBSD takes a
 *   thread off the sleep queue before its handler runs (sys/kern/subr_sleepqueue.c,
 *   sleepq_catch_signals), so a wake goes to another waiter there. Here:
 *   - Semaphore: a waiter in a title's handler gets nothing. The tokens stay in the count for whoever
 *     looks first: a thread asleep, one that comes later, a wait made in that handler, or the waiter
 *     itself when the handler returns. Tokens given just before the interruption go back to the count
 *     and the waiter to its place in the queue (wait_interrupted), less what a Cancel took since. They
 *     may put the count above max (signals accepted meanwhile): every accepted token stays, and Signal
 *     answers EINVAL until the count is below max again.
 *   - Event flag: such a waiter is served after those asleep, or a set that is cleared again before the
 *     handler returns would be lost to it. If its thread ends there, the bits its clear mode took go
 *     back, less what a Clear or a Cancel has taken away since. Limit: with a clear mode, a pattern
 *     given to a waiter in a handler is not seen by a wait made in that handler, nor by a thread that
 *     comes later. What the console does is not known.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "process.h"

/* FreeBSD sys/sys/errno.h numbers, as 0x80020000 | errno (spec 2) */
#define KS_OK            0
#define KS_EPERM         ((int)0x80020001u)
#define KS_ESRCH         ((int)0x80020003u)
#define KS_ENOMEM        ((int)0x8002000Cu)
#define KS_EACCES        ((int)0x8002000Du)
#define KS_EBUSY         ((int)0x80020010u)
#define KS_EINVAL        ((int)0x80020016u)
#define KS_ETIMEDOUT     ((int)0x8002003Cu)
#define KS_ENAMETOOLONG  ((int)0x8002003Fu)
#define KS_ECANCELED     ((int)0x80020055u)

/* event-flag attributes and wait modes (spec 3) */
#define EVF_TH_FIFO      0x01u
#define EVF_TH_PRIO      0x02u
#define EVF_SINGLE       0x10u
#define EVF_MULTI        0x20u
#define EVF_SHARED       0x100u
#define EVF_ATTR_KNOWN   (EVF_TH_FIFO | EVF_TH_PRIO | EVF_SINGLE | EVF_MULTI | EVF_SHARED)
#define EVF_WAIT_AND     0x01u
#define EVF_WAIT_OR      0x02u
#define EVF_CLEAR_ALL    0x10u
#define EVF_CLEAR_PAT    0x20u
#define EVF_NAME_MAX     32u            /* strlen(name) >= 32: ENAMETOOLONG */

/* semaphore attributes (spec 4) */
#define SEMA_FIFO        0x01u
#define SEMA_PRIO        0x02u
#define SEMA_ATTR_KNOWN  (SEMA_FIFO | SEMA_PRIO | 0x100u)

/* the slot table (implementer's choice: its size, the handle encoding) */
#define SLOTS_FIRST      64u            /* the table grows by doubling; no fixed limit */
#define SLOT_BITS        32u            /* handle = generation << 32 | (slot + 1) */
#define SLOT_MASK        0xFFFFFFFFull
#define PRIO_NON_PS5     INT_MAX        /* a thread Ariel did not create as a PS5 thread: served last */

enum kind { KIND_EVF = 1, KIND_SEMA = 2 };

struct waiter {
	struct ariel_wait w;    /* first */
	int prio;               /* the queue key under the priority attribute, else 0 */
	uint64_t arrival;       /* the order among equals */
	bool done;              /* the outcome below is final (set under the object's lock) */
	bool away;              /* the thread runs a title's handler, it is not asleep */
	int rc;                 /* 0, ETIMEDOUT, ECANCELED or EACCES */
	uint64_t bits;          /* event flag: the waited pattern, its mode, the pattern reported */
	uint32_t mode;
	uint64_t seen;
	uint64_t took;          /* what the grant removed: the bits of the clear mode, the tokens */
	int need;               /* semaphore: the tokens wanted */
};

struct ksobj {
	enum kind kind;
	uint32_t attr;
	int refs;               /* atomic: the table's, each call's, each blocked waiter's */
	bool gone;              /* deleted: answers ESRCH from now on */
	pthread_mutex_t lk;
	struct ariel_waitq q;   /* the waiters with no outcome yet, in service order */
	struct ariel_waitq settled;     /* those with one, whose threads have not left the wait yet */
	int nwaiting;
	uint64_t arrivals;
	uint64_t pattern;       /* event flag */
	int64_t count;          /* semaphore; above max: wait_interrupted */
	int max, init;
	char name[EVF_NAME_MAX];        /* for the log only */
};

/* the table grows on demand (no fixed limit: ENOMEM only when an allocation fails). Every read
 * or write of slots[] happens under lk, so a resize never leaves a stale pointer behind. */
struct slot {
	struct ksobj *obj;
	uint64_t handle;
};
static struct {
	pthread_mutex_t lk;
	struct slot *slots;
	uint32_t cap, used;
	uint32_t gen;
	uint32_t cursor;
} g_tab = { .lk = PTHREAD_MUTEX_INITIALIZER };

/* pthread_thread.c (no header): the calling PS5 thread and its priority */
struct ps5_thread;
struct sched_param_ps5 { int prio; };
struct ps5_thread *scePthreadSelf(void);
int scePthreadGetschedparam(struct ps5_thread *t, int *policy, struct sched_param_ps5 *p);

/* ---- objects and handles ---- */

static void obj_unref(struct ksobj *o)
{
	if (__atomic_sub_fetch(&o->refs, 1, __ATOMIC_ACQ_REL) == 0) {
		pthread_mutex_destroy(&o->lk);
		free(o);
	}
}

static struct ksobj *obj_new(enum kind kind, uint32_t attr, const char *name)
{
	struct ksobj *o = calloc(1, sizeof *o);
	if (!o)
		return NULL;
	o->kind = kind;
	o->attr = attr;
	o->refs = 1;            /* the table's */
	pthread_mutex_init(&o->lk, NULL);
	snprintf(o->name, sizeof o->name, "%s", name);
	return o;
}

/* doubles the table (lk held); false when the allocation fails or the slot numbers run out */
static bool table_grow(void)
{
	uint32_t cap = g_tab.cap ? g_tab.cap * 2 : SLOTS_FIRST;
	if (cap <= g_tab.cap || cap >= SLOT_MASK)
		return false;
	struct slot *s = realloc(g_tab.slots, (size_t)cap * sizeof *s);
	if (!s)
		return false;
	memset(s + g_tab.cap, 0, (size_t)(cap - g_tab.cap) * sizeof *s);
	g_tab.cursor = g_tab.cap;               /* the first new slot is free */
	g_tab.slots = s;
	g_tab.cap = cap;
	return true;
}

/* enters the object in the table; its handle, or 0 when the table cannot grow */
static uint64_t obj_publish(struct ksobj *o)
{
	uint64_t h = 0;
	pthread_mutex_lock(&g_tab.lk);
	if (g_tab.used < g_tab.cap || table_grow()) {
		uint32_t i = g_tab.cursor;
		while (g_tab.slots[i].obj)      /* a free slot exists: used < cap */
			i = (i + 1) % g_tab.cap;
		g_tab.gen = g_tab.gen + 1 ? g_tab.gen + 1 : 1;
		h = (uint64_t)g_tab.gen << SLOT_BITS | (i + 1);
		g_tab.slots[i].obj = o;
		g_tab.slots[i].handle = h;
		g_tab.used++;
		g_tab.cursor = (i + 1) % g_tab.cap;
	}
	pthread_mutex_unlock(&g_tab.lk);
	return h;
}

/* the live object of that kind behind a handle, with a reference taken; NULL = ESRCH. Only the
 * handle's value is looked at (spec 2: a bogus handle must not be dereferenced). */
static struct ksobj *obj_get(const void *handle, enum kind kind)
{
	uint64_t h = (uint64_t)(uintptr_t)handle;
	uint64_t slot = h & SLOT_MASK;
	struct ksobj *o = NULL;
	pthread_mutex_lock(&g_tab.lk);
	if (slot != 0 && slot <= g_tab.cap) {
		struct slot *s = &g_tab.slots[slot - 1];
		if (s->handle == h && s->obj && s->obj->kind == kind) {
			o = s->obj;
			__atomic_add_fetch(&o->refs, 1, __ATOMIC_RELAXED);
		}
	}
	pthread_mutex_unlock(&g_tab.lk);
	return o;
}

/* takes the object out of the table (the caller holds its lock and a reference) */
static void obj_unpublish(const void *handle)
{
	uint64_t slot = (uint64_t)(uintptr_t)handle & SLOT_MASK;
	pthread_mutex_lock(&g_tab.lk);
	g_tab.slots[slot - 1].obj = NULL;
	g_tab.slots[slot - 1].handle = 0;
	g_tab.used--;
	pthread_mutex_unlock(&g_tab.lk);
}

/* every call: lock bracket entered, a reference and the object's lock held; NULL = ESRCH (no
 * lock, no bracket) */
static struct ksobj *obj_enter(const void *handle, enum kind kind)
{
	ariel_defer_begin();
	struct ksobj *o = obj_get(handle, kind);
	if (!o) {
		ariel_defer_end();
		return NULL;
	}
	pthread_mutex_lock(&o->lk);
	if (o->gone) {          /* deleted between the lookup and the lock */
		pthread_mutex_unlock(&o->lk);
		obj_unref(o);
		ariel_defer_end();
		return NULL;
	}
	return o;
}

static int obj_leave(struct ksobj *o, int rc)
{
	pthread_mutex_unlock(&o->lk);
	obj_unref(o);
	ariel_defer_end();
	return rc;
}

/* ---- the waiter queue ---- */

static int self_priority(void)
{
	int policy = 0;
	struct sched_param_ps5 p = { 0 };
	struct ps5_thread *t = scePthreadSelf();
	if (!t || scePthreadGetschedparam(t, &policy, &p))
		return PRIO_NON_PS5;
	return p.prio;
}

/* the queue key of the calling thread for this object: its PS5 priority when the object has the
 * priority attribute (attr is fixed at create), else 0. Read before the object's lock is taken:
 * the thread library has locks of its own. */
static int wait_priority(const void *h, enum kind kind, uint32_t prio_attr)
{
	ariel_defer_begin();
	struct ksobj *o = obj_get(h, kind);
	bool by_priority = o && (o->attr & prio_attr);
	if (o)
		obj_unref(o);
	int prio = by_priority ? self_priority() : 0;
	ariel_defer_end();
	return prio;
}

static struct waiter *waiter_at(struct ariel_wait *w) { return (struct waiter *)w; }

/* in its place by priority, then arrival: a new waiter, or one that gave its grant back */
static void queue_add(struct ksobj *o, struct waiter *w)
{
	struct ariel_wait *at = NULL;
	for (struct ariel_wait *p = o->q.last; p; at = p, p = p->prev) {
		struct waiter *b = waiter_at(p);
		if (b->prio < w->prio || (b->prio == w->prio && b->arrival < w->arrival))
			break;
	}
	ariel_waitq_add(&o->q, &w->w, at);
	o->nwaiting++;
}

static void queue_remove(struct ksobj *o, struct waiter *w)
{
	ariel_waitq_remove(&o->q, &w->w);
	o->nwaiting--;
}

/* a queued waiter's outcome: off the queue and woken */
static void settle(struct ksobj *o, struct waiter *w, int rc)
{
	queue_remove(o, w);
	ariel_waitq_add(&o->settled, &w->w, NULL);
	w->rc = rc;
	w->done = true;
	ariel_wait_wake(&w->w);
}

/* ends every queued wait with rc; event-flag waiters report seen */
static void queue_flush(struct ksobj *o, int rc, uint64_t seen)
{
	for (struct waiter *w = waiter_at(o->q.first), *next; w; w = next) {
		next = waiter_at(w->w.next);
		w->seen = seen;
		settle(o, w, rc);
	}
}

/* a Clear or a Cancel after a grant: only what it keeps can still go back to the object */
static void settled_keep(struct ksobj *o, uint64_t keep)
{
	for (struct ariel_wait *w = o->settled.first; w; w = w->next)
		waiter_at(w)->took &= keep;
}

static void deadline_in(struct timespec *dl, unsigned us)
{
	clock_gettime(CLOCK_MONOTONIC, dl);
	dl->tv_sec += us / 1000000u;
	dl->tv_nsec += (long)(us % 1000000u) * 1000;
	if (dl->tv_nsec >= 1000000000L)
		dl->tv_sec++, dl->tv_nsec -= 1000000000L;
}

static unsigned us_until(const struct timespec *dl)
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	int64_t ns = (int64_t)(dl->tv_sec - now.tv_sec) * 1000000000 + (dl->tv_nsec - now.tv_nsec);
	return ns <= 0 ? 0 : (unsigned)(ns / 1000);
}

static void evf_serve(struct ksobj *o);
static void sema_serve(struct ksobj *o);

/* the exit work: the thread ends inside its wait (a title's exception handler). The bits an event flag's
 * clear mode took for it go back; a semaphore's tokens already have (wait_interrupted) */
static void wait_abandon(struct ariel_wait *aw)
{
	struct waiter *w = (struct waiter *)aw;
	struct ksobj *o = aw->obj;
	pthread_mutex_lock(&o->lk);
	if (!w->done)
		queue_remove(o, w);
	else
		ariel_waitq_remove(&o->settled, aw);
	if (o->kind == KIND_EVF && w->took && !o->gone) {
		o->pattern |= w->took;
		evf_serve(o);
	}
	pthread_mutex_unlock(&o->lk);
	obj_unref(o);
}

/* a title's handler is about to run on the waiting thread. Tokens it was given and has not looked at go
 * back to the count, for those asleep first, and it waits again in its old place */
static void wait_interrupted(struct ariel_wait *aw)
{
	struct waiter *w = waiter_at(aw);
	struct ksobj *o = aw->obj;
	pthread_mutex_lock(&o->lk);
	w->away = true;
	__atomic_store_n(&aw->word, 1, __ATOMIC_RELEASE);       /* its sleep ends when the handler returns */
	if (o->kind == KIND_SEMA && w->done && w->took && !o->gone) {
		ariel_waitq_remove(&o->settled, aw);
		w->done = false;
		o->count += (int64_t)w->took;
		w->took = 0;
		queue_add(o, w);
		sema_serve(o);
	}
	pthread_mutex_unlock(&o->lk);
}

/* queues the waiter and blocks on the object (its lock held, bracket entered) until another thread
 * decides the waiter's outcome or the time runs out; the thread stays interruptible meanwhile. On a
 * timeout the waiter leaves the queue itself; *timeout (if given) gets the time left. */
static void block(struct ksobj *o, struct waiter *w, unsigned *timeout)
{
	struct timespec dl;
	if (timeout)
		deadline_in(&dl, *timeout);
	ariel_wait_enter(&w->w, o, wait_abandon);
	w->w.interrupted = wait_interrupted;
	w->arrival = o->arrivals++;
	queue_add(o, w);
	while (!w->done) {
		int e = ariel_wait_sleep(&w->w, &o->lk, CLOCK_MONOTONIC, timeout ? &dl : NULL);
		if (w->away) {
			w->away = false;
			if (o->kind == KIND_SEMA && !w->done)
				sema_serve(o);  /* the tokens left in the count meanwhile, before the timeout */
		}
		if (e == ETIMEDOUT && !w->done) {
			queue_remove(o, w);
			w->done = true;
			w->rc = KS_ETIMEDOUT;
			w->seen = o->pattern;
		}
	}
	ariel_waitq_remove(&o->settled, &w->w);
	ariel_wait_leave(&w->w);
	if (timeout)
		*timeout = w->rc == KS_ETIMEDOUT ? 0 : us_until(&dl);
}

/* ---- event flags (spec 3) ---- */

static bool evf_mode_valid(uint32_t mode)
{
	uint32_t how = mode & (EVF_WAIT_AND | EVF_WAIT_OR), clear = mode & (EVF_CLEAR_ALL | EVF_CLEAR_PAT);
	if (mode & ~(EVF_WAIT_AND | EVF_WAIT_OR | EVF_CLEAR_ALL | EVF_CLEAR_PAT))
		return false;
	return (how == EVF_WAIT_AND || how == EVF_WAIT_OR) && clear != (EVF_CLEAR_ALL | EVF_CLEAR_PAT);
}

static bool evf_met(uint64_t pattern, uint64_t bits, uint32_t mode)
{
	return (mode & EVF_WAIT_AND) ? (pattern & bits) == bits : (pattern & bits) != 0;
}

/* a met condition: the pattern before the clear, then the clear */
static uint64_t evf_take(struct ksobj *o, uint64_t bits, uint32_t mode)
{
	uint64_t before = o->pattern;
	if (mode & EVF_CLEAR_ALL)
		o->pattern = 0;
	else if (mode & EVF_CLEAR_PAT)
		o->pattern &= ~bits;
	return before;
}

/* the waiters in queue order, those asleep first, each tested against the pattern its predecessors left */
static void evf_serve(struct ksobj *o)
{
	for (int away = 0; away < 2; away++)
		for (struct waiter *w = waiter_at(o->q.first), *next; w; w = next) {
			next = waiter_at(w->w.next);
			if (w->away != away || !evf_met(o->pattern, w->bits, w->mode))
				continue;
			w->seen = evf_take(o, w->bits, w->mode);
			w->took = w->seen & ~o->pattern;
			settle(o, w, KS_OK);
		}
}

int sceKernelCreateEventFlag(void **out, const char *name, uint32_t attr, uint64_t init, const void *param)
{
	ARIEL_CALL("%p, \"%s\", %#x, %#llx, %p", (void *)out, name ? name : "(null)", attr,
		   (unsigned long long)init, param);
	if (!out || !name)
		return KS_EINVAL;
	/* the attribute is checked before the name's length (measured order, spec 3 "Create") */
	if ((attr & ~EVF_ATTR_KNOWN) || (attr & (EVF_SINGLE | EVF_MULTI)) == (EVF_SINGLE | EVF_MULTI) ||
	    (attr & (EVF_TH_FIFO | EVF_TH_PRIO)) == (EVF_TH_FIFO | EVF_TH_PRIO))
		return KS_EINVAL;
	if (strlen(name) >= EVF_NAME_MAX)
		return KS_ENAMETOOLONG;
	/* param: ignored (decided 2026-12-20) */
	if (attr & EVF_SHARED)
		printf("[note] sceKernelCreateEventFlag \"%s\": SHARED (0x100) recorded only, no open by name\n",
		       name);
	struct ksobj *o = obj_new(KIND_EVF, attr, name);
	if (!o)
		return KS_ENOMEM;
	o->pattern = init;
	uint64_t h = obj_publish(o);
	if (!h) {
		obj_unref(o);
		return KS_ENOMEM;
	}
	*out = (void *)(uintptr_t)h;
	return KS_OK;
}

int sceKernelDeleteEventFlag(void *h)
{
	ARIEL_CALL("%p", h);
	struct ksobj *o = obj_enter(h, KIND_EVF);
	if (!o)
		return KS_ESRCH;
	o->gone = true;
	obj_unpublish(h);
	queue_flush(o, KS_EACCES, 0);           /* blocked waiters: EACCES, result 0 */
	obj_unref(o);                           /* the table's reference */
	return obj_leave(o, KS_OK);
}

int sceKernelSetEventFlag(void *h, uint64_t bits)
{
	ARIEL_CALL_HOT("%p, %#llx", h, (unsigned long long)bits);
	struct ksobj *o = obj_enter(h, KIND_EVF);
	if (!o)
		return KS_ESRCH;
	o->pattern |= bits;
	evf_serve(o);
	return obj_leave(o, KS_OK);
}

int sceKernelClearEventFlag(void *h, uint64_t keep)
{
	ARIEL_CALL_HOT("%p, %#llx", h, (unsigned long long)keep);
	struct ksobj *o = obj_enter(h, KIND_EVF);
	if (!o)
		return KS_ESRCH;
	o->pattern &= keep;                     /* the bits given are the ones kept */
	settled_keep(o, keep);
	return obj_leave(o, KS_OK);
}

int sceKernelCancelEventFlag(void *h, uint64_t set, int *nwaiting)
{
	ARIEL_CALL("%p, %#llx, %p", h, (unsigned long long)set, (void *)nwaiting);
	struct ksobj *o = obj_enter(h, KIND_EVF);
	if (!o)
		return KS_ESRCH;
	if (nwaiting)
		*nwaiting = o->nwaiting;
	o->pattern = set;
	settled_keep(o, 0);
	queue_flush(o, KS_ECANCELED, set);      /* result: the cancel's set value (decided 2026-12-20) */
	return obj_leave(o, KS_OK);
}

/* the checks Poll and Wait share, in the measured order; KS_OK = go on */
static int evf_check(struct ksobj *o, uint64_t bits, uint32_t mode)
{
	if (bits == 0 || !evf_mode_valid(mode))
		return KS_EINVAL;               /* result and time untouched */
	if (!(o->attr & EVF_MULTI) && o->nwaiting > 0)
		return KS_EPERM;                /* result untouched (decided 2026-12-20) */
	return KS_OK;
}

int sceKernelPollEventFlag(void *h, uint64_t bits, uint32_t mode, uint64_t *result_pat)
{
	ARIEL_CALL_HOT("%p, %#llx, %#x, %p", h, (unsigned long long)bits, mode, (void *)result_pat);
	struct ksobj *o = obj_enter(h, KIND_EVF);
	if (!o)
		return KS_ESRCH;
	int rc = evf_check(o, bits, mode);
	if (rc)
		return obj_leave(o, rc);
	uint64_t seen;
	if (evf_met(o->pattern, bits, mode)) {
		seen = evf_take(o, bits, mode);
	} else {
		seen = o->pattern;
		rc = KS_EBUSY;
	}
	if (result_pat)
		*result_pat = seen;
	return obj_leave(o, rc);
}

int sceKernelWaitEventFlag(void *h, uint64_t bits, uint32_t mode, uint64_t *result_pat, unsigned *timeout)
{
	ARIEL_CALL_HOT("%p, %#llx, %#x, %p, %p (%u)", h, (unsigned long long)bits, mode, (void *)result_pat,
		       (void *)timeout, timeout ? *timeout : 0);
	int prio = wait_priority(h, KIND_EVF, EVF_TH_PRIO);
	struct ksobj *o = obj_enter(h, KIND_EVF);
	if (!o)
		return KS_ESRCH;
	int rc = evf_check(o, bits, mode);
	if (rc)
		return obj_leave(o, rc);
	if (evf_met(o->pattern, bits, mode)) {
		uint64_t seen = evf_take(o, bits, mode);
		if (result_pat)
			*result_pat = seen;
		return obj_leave(o, KS_OK);     /* *timeout untouched */
	}
	if (timeout && *timeout == 0) {
		if (result_pat)
			*result_pat = o->pattern;
		return obj_leave(o, KS_ETIMEDOUT);
	}
	struct waiter w = { .prio = prio, .bits = bits, .mode = mode };
	block(o, &w, timeout);
	if (result_pat)
		*result_pat = w.seen;
	return obj_leave(o, w.rc);
}

/* ---- semaphores (spec 4) ---- */

int sceKernelCreateSema(void **out, const char *name, uint32_t attr, int init, int max, void *opt)
{
	ARIEL_CALL("%p, \"%s\", %#x, %d, %d, %p", (void *)out, name ? name : "(null)", attr, init, max, opt);
	if (!out || !name)                      /* out null: the console faults, Ariel says EINVAL */
		return KS_EINVAL;
	if (init < 0 || max <= 0 || init > max)
		return KS_EINVAL;
	if ((attr & ~SEMA_ATTR_KNOWN) || (attr & (SEMA_FIFO | SEMA_PRIO)) == (SEMA_FIFO | SEMA_PRIO))
		return KS_EINVAL;               /* 0x100 itself is accepted and ignored */
	struct ksobj *o = obj_new(KIND_SEMA, attr, name);
	if (!o)
		return KS_ENOMEM;
	o->count = o->init = init;
	o->max = max;
	uint64_t h = obj_publish(o);
	if (!h) {
		obj_unref(o);
		return KS_ENOMEM;
	}
	*out = (void *)(uintptr_t)h;
	return KS_OK;
}

int sceKernelDeleteSema(void *h)
{
	ARIEL_CALL("%p", h);
	struct ksobj *o = obj_enter(h, KIND_SEMA);
	if (!o)
		return KS_ESRCH;
	o->gone = true;
	obj_unpublish(h);
	queue_flush(o, KS_EACCES, 0);
	obj_unref(o);                           /* the table's reference */
	return obj_leave(o, KS_OK);
}

/* in queue order, those asleep only (the tokens stay in the count for one in a title's handler); a waiter
 * needing more than is left is passed over and stays */
static void sema_serve(struct ksobj *o)
{
	for (struct waiter *w = waiter_at(o->q.first), *next; w && o->count > 0; w = next) {
		next = waiter_at(w->w.next);
		if (w->away || w->need > o->count)
			continue;
		o->count -= w->need;
		w->took = (uint64_t)w->need;
		settle(o, w, KS_OK);
	}
}

int sceKernelSignalSema(void *h, int count)
{
	ARIEL_CALL_HOT("%p, %d", h, count);
	struct ksobj *o = obj_enter(h, KIND_SEMA);
	if (!o)
		return KS_ESRCH;
	if (count <= 0 || count > o->max - o->count)
		return obj_leave(o, KS_EINVAL);
	o->count += count;
	sema_serve(o);
	return obj_leave(o, KS_OK);
}

int sceKernelPollSema(void *h, int need)
{
	ARIEL_CALL_HOT("%p, %d", h, need);
	struct ksobj *o = obj_enter(h, KIND_SEMA);
	if (!o)
		return KS_ESRCH;
	if (need <= 0 || need > o->max)
		return obj_leave(o, KS_EINVAL);
	if (o->count < need)
		return obj_leave(o, KS_EBUSY);
	o->count -= need;                       /* even with others queued */
	return obj_leave(o, KS_OK);
}

int sceKernelWaitSema(void *h, int need, unsigned *timeout)
{
	ARIEL_CALL_HOT("%p, %d, %p (%u)", h, need, (void *)timeout, timeout ? *timeout : 0);
	int prio = wait_priority(h, KIND_SEMA, SEMA_PRIO);
	struct ksobj *o = obj_enter(h, KIND_SEMA);
	if (!o)
		return KS_ESRCH;
	if (need <= 0 || need > o->max)
		return obj_leave(o, KS_EINVAL); /* *timeout untouched */
	if (o->count >= need) {
		o->count -= need;
		return obj_leave(o, KS_OK);     /* at once, even with others queued; *timeout untouched */
	}
	if (timeout && *timeout == 0)
		return obj_leave(o, KS_ETIMEDOUT);
	struct waiter w = { .prio = prio, .need = need };
	block(o, &w, timeout);
	return obj_leave(o, w.rc);
}

int sceKernelCancelSema(void *h, int count, int *nwaiting)
{
	ARIEL_CALL("%p, %d, %p", h, count, (void *)nwaiting);
	struct ksobj *o = obj_enter(h, KIND_SEMA);
	if (!o)
		return KS_ESRCH;
	if (count > o->max)                     /* decided 2026-12-20 */
		return obj_leave(o, KS_EINVAL);
	if (nwaiting)
		*nwaiting = o->nwaiting;
	settled_keep(o, 0);
	queue_flush(o, KS_ECANCELED, 0);        /* no tokens for the cancelled */
	o->count = count < 0 ? o->init : count;
	return obj_leave(o, KS_OK);
}
