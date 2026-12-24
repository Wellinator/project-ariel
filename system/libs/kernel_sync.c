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
 * - Each object has its own mutex, a condition variable on CLOCK_MONOTONIC, and an ordered queue
 *   of waiters. A waiter is a record on the waiting thread's own stack. Whoever changes the
 *   object (set, signal, cancel, delete) decides each waiter's outcome under the object's lock
 *   and marks it done; the waiter only reads its outcome. So the release order is the queue
 *   order at that moment, independent of the host's wake order (spec 3 "Set", 4 "Signal").
 * - Lifetime: the table holds one reference, every call and every blocked waiter one more; the
 *   memory goes with the last reference, so delete returns at once without a use-after-free.
 * - Queue order: arrival, or, for the priority attribute (0x02 for both kinds), the waiting
 *   thread's PS5 priority at the moment it starts to wait, the lower number first, arrival among
 *   equals (spec 4 "WaitSema"; event flags the same, decided 2026-12-20).
 * - Exceptions: every stretch holding a lock of this file is inside ariel_defer_begin/end, and a
 *   blocked wait opens the bracket (ariel_defer_open/close) so the thread can still take a raised
 *   exception (spec 5, kernel_exception.c's header).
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
	struct waiter *next;
	int prio;               /* the queue key under the priority attribute */
	bool done;              /* the outcome below is final (set under the object's lock) */
	int rc;                 /* 0, ETIMEDOUT, ECANCELED or EACCES */
	uint64_t bits;          /* event flag: the waited pattern, its mode, the pattern reported */
	uint32_t mode;
	uint64_t seen;
	int need;               /* semaphore: the tokens wanted */
};

struct ksobj {
	enum kind kind;
	uint32_t attr;
	int refs;               /* atomic: the table's, each call's, each blocked waiter's */
	bool gone;              /* deleted: answers ESRCH from now on */
	pthread_mutex_t lk;
	pthread_cond_t cv;      /* CLOCK_MONOTONIC */
	struct waiter *head;    /* the queue, in service order */
	int nwaiting;
	uint64_t pattern;       /* event flag */
	int count, max, init;   /* semaphore */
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
		pthread_cond_destroy(&o->cv);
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
	pthread_condattr_t ca;
	pthread_condattr_init(&ca);
	pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
	pthread_cond_init(&o->cv, &ca);
	pthread_condattr_destroy(&ca);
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
	ariel_defer_end();
	return by_priority ? self_priority() : 0;
}

static void queue_add(struct ksobj *o, struct waiter *w, bool by_priority)
{
	struct waiter **at = &o->head;
	if (by_priority)
		while (*at && (*at)->prio <= w->prio)
			at = &(*at)->next;
	else
		while (*at)
			at = &(*at)->next;
	w->next = *at;
	*at = w;
	o->nwaiting++;
}

static void queue_remove(struct ksobj *o, struct waiter *w)
{
	for (struct waiter **at = &o->head; *at; at = &(*at)->next)
		if (*at == w) {
			*at = w->next;
			o->nwaiting--;
			return;
		}
}

/* ends every queued wait with rc; event-flag waiters report seen */
static int queue_flush(struct ksobj *o, int rc, uint64_t seen)
{
	int n = 0;
	for (struct waiter *w = o->head, *next; w; w = next) {
		next = w->next;
		w->done = true;
		w->rc = rc;
		w->seen = seen;
		n++;
	}
	o->head = NULL;
	o->nwaiting = 0;
	pthread_cond_broadcast(&o->cv);
	return n;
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

/* blocks on the object (its lock held, bracket entered) until another thread decides the
 * waiter's outcome or the time runs out; the thread stays interruptible meanwhile. On a timeout
 * the waiter leaves the queue itself; *timeout (if given) gets the time left. */
static void block(struct ksobj *o, struct waiter *w, unsigned *timeout)
{
	struct timespec dl;
	if (timeout)
		deadline_in(&dl, *timeout);
	while (!w->done) {
		int depth = ariel_defer_open();
		int e = timeout ? pthread_cond_timedwait(&o->cv, &o->lk, &dl) : pthread_cond_wait(&o->cv, &o->lk);
		ariel_defer_close(depth);
		if (e == ETIMEDOUT && !w->done) {
			queue_remove(o, w);
			w->done = true;
			w->rc = KS_ETIMEDOUT;
			w->seen = o->pattern;
		}
	}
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
	/* the waiters in queue order, each tested against the pattern its predecessors left */
	bool any = false;
	for (struct waiter **at = &o->head; *at;) {
		struct waiter *w = *at;
		if (!evf_met(o->pattern, w->bits, w->mode)) {
			at = &w->next;
			continue;
		}
		w->seen = evf_take(o, w->bits, w->mode);
		w->rc = KS_OK;
		w->done = true;
		*at = w->next;
		o->nwaiting--;
		any = true;
	}
	if (any)
		pthread_cond_broadcast(&o->cv);
	return obj_leave(o, KS_OK);
}

int sceKernelClearEventFlag(void *h, uint64_t keep)
{
	ARIEL_CALL_HOT("%p, %#llx", h, (unsigned long long)keep);
	struct ksobj *o = obj_enter(h, KIND_EVF);
	if (!o)
		return KS_ESRCH;
	o->pattern &= keep;                     /* the bits given are the ones kept */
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
	queue_add(o, &w, (o->attr & EVF_TH_PRIO) != 0);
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

int sceKernelSignalSema(void *h, int count)
{
	ARIEL_CALL_HOT("%p, %d", h, count);
	struct ksobj *o = obj_enter(h, KIND_SEMA);
	if (!o)
		return KS_ESRCH;
	if (count <= 0 || count > o->max - o->count)
		return obj_leave(o, KS_EINVAL);
	o->count += count;
	/* in queue order; a waiter needing more than is left is passed over and stays */
	bool any = false;
	for (struct waiter **at = &o->head; *at && o->count > 0;) {
		struct waiter *w = *at;
		if (w->need > o->count) {
			at = &w->next;
			continue;
		}
		o->count -= w->need;
		w->rc = KS_OK;
		w->done = true;
		*at = w->next;
		o->nwaiting--;
		any = true;
	}
	if (any)
		pthread_cond_broadcast(&o->cv);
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
	queue_add(o, &w, (o->attr & SEMA_PRIO) != 0);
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
	queue_flush(o, KS_ECANCELED, 0);        /* no tokens for the cancelled */
	o->count = count < 0 ? o->init : count;
	return obj_leave(o, KS_OK);
}
