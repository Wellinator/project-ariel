// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: event queues and user events, as specified in
 * research/libkernel-spec/sync.md ("Event queues"; sources there, evidence level 3: AnyPS5 6c1efc7
 * core/libs/prx/libkernel/Equeue/Equeue.cpp and src/EventAccessors.cpp, Kyty 4733b7e
 * source/emulator/src/Kernel/EventQueue.cpp; read, not copied).
 *
 * The model: FreeBSD's kqueue held in user space. A queue holds events keyed by (ident, filter);
 * a producer triggers one; sceKernelWaitEqueue copies the triggered, enabled events out in the
 * queue's list order and then, by each event's flags, deletes it (EV_ONESHOT), disables and resets
 * it (EV_DISPATCH), resets it (EV_CLEAR) or leaves it triggered (level). The handle is a 64-bit
 * counter from 1 (AnyPS5 Equeue.cpp:75, 699), checked against the live queues: an unknown or
 * deleted handle answers EBADF. A deleted queue wakes its waiters, which return EBADF; it is freed
 * by the last reference. Ariel's own producers (VideoOut flips, GPU events) use the ariel_equeue_*
 * calls in process.h, under the same lock.
 *
 * Every function returns 0 or 0x80020000 | the FreeBSD errno and does not set errno. Each entry
 * point is a deferred section (kernel_exception.c); the wait opens it while it blocks.
 *
 * EQUEUE_MUTATION (test builds only, system/Makefile): 0 in every real build. 1..16 each break one
 * rule of the descriptor events, so system/test_equeue.c can show that it sees a broken library.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/inet_diag.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <linux/sock_diag.h>
#include <linux/sockios.h>
#include <linux/unix_diag.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "process.h"
#include "clock_seam.h"

#ifndef EQUEUE_MUTATION
#define EQUEUE_MUTATION 0
#endif

/* the clock seam only (clock_seam.h): no raw time read, sleep, wait, wake or thread start below */
#pragma GCC poison usleep nanosleep clock_nanosleep clock_gettime pthread_cond_timedwait pthread_cond_wait pthread_cond_signal pthread_cond_broadcast pthread_create

#define BSD_ENOENT      2
#define BSD_EBADF       9
#define BSD_ENOMEM      12
#define BSD_EFAULT      14
#define BSD_EINVAL      22
#define BSD_ETIMEDOUT   60

#define EV_ADD          0x1
#define EV_ONESHOT      0x10
#define EV_CLEAR        0x20
#define EV_DISPATCH     0x80
#define EV_EOF          0x8000          /* AnyPS5 Equeue/Equeue.hpp:41; sync.md "Flags" */
#define EVFILT_READ     (-1)            /* AnyPS5 Equeue/Equeue.hpp:21-22; sync.md "Filters" */
#define EVFILT_WRITE    (-2)
#define EVFILT_USER     (-11)

static int sce(int e) { return e ? (int)(0x80020000u | (unsigned)e) : 0; }

#define kevent_ps5 ariel_kevent    /* KernelEvent (sync.md, "Event record"), process.h */
_Static_assert(sizeof(struct kevent_ps5) == 32, "KernelEvent");
_Static_assert(__builtin_offsetof(struct kevent_ps5, data) == 16, "data");

struct eq_event {
	struct kevent_ps5 ev;
	bool triggered, enabled;
	unsigned opts;                  /* ARIEL_EQ_* (Ariel's producers) */
	/* a descriptor event (sceKernelAddReadEvent / AddWriteEvent): asked at every wait whether the
	 * descriptor is ready; fills data and the EV_EOF flag. NULL for every other event */
	bool (*ready)(struct kevent_ps5 *ev);
	struct eq_event *next;
};

struct equeue {
	uint64_t handle;
	char name[32];
	pthread_mutex_t m;
#ifdef ARIEL_VCLOCK
	pthread_cond_t cv;              /* CLOCK_MONOTONIC */
#else
	struct ariel_waitq sleepers;
#endif
	struct eq_event *events;        /* list order = report order */
	bool closed;
	int refs;                       /* under g_reg */
	struct equeue *next;
};

static pthread_mutex_t g_reg = PTHREAD_MUTEX_INITIALIZER;
static struct equeue *g_queues;
static uint64_t g_next = 1;

static struct equeue *eq_get(uint64_t h)
{
	struct equeue *found = NULL;
	pthread_mutex_lock(&g_reg);
	for (struct equeue *q = g_queues; q; q = q->next)
		if (q->handle == h && h) {
			found = q;
			q->refs++;
			break;
		}
	pthread_mutex_unlock(&g_reg);
	return found;
}

static void eq_put(struct equeue *q)
{
	pthread_mutex_lock(&g_reg);
	bool last = --q->refs == 0 && q->closed;
	pthread_mutex_unlock(&g_reg);
	if (last) {
		for (struct eq_event *e = q->events, *n; e; e = n) {
			n = e->next;
			free(e);
		}
#ifdef ARIEL_VCLOCK
		pthread_cond_destroy(&q->cv);
#endif
		pthread_mutex_destroy(&q->m);
		free(q);
	}
}

/* The sleep of a wait and the wake of every waiter, q->m held. The waits are process.h's ("Waits"), so a
 * title's handler can end the thread in one (eq_abandon); on the virtual clock (test_vclock and
 * the tests like it) they go through the clock seam's condition variable, which that clock runs on. */
#ifdef ARIEL_VCLOCK
static void eq_wake(struct equeue *q) { clk_cond_broadcast(&q->cv); }
static int eq_sleep(struct equeue *q, bool timed, uint64_t until)
{
	int depth = ariel_defer_open();
	int e = timed ? clk_cond_timedwait(&q->cv, &q->m, until) : clk_cond_wait(&q->cv, &q->m);
	ariel_defer_close(depth);
	return e;
}
#else
static void eq_wake(struct equeue *q) { ariel_waitq_wake_all(&q->sleepers); }
static void eq_abandon(struct ariel_wait *w)
{
	struct equeue *q = w->obj;
	pthread_mutex_lock(&q->m);
	ariel_waitq_remove(&q->sleepers, w);
	pthread_mutex_unlock(&q->m);
	eq_put(q);                      /* the wait's own reference */
}
static int eq_sleep(struct equeue *q, bool timed, uint64_t until)
{
	struct timespec dl = { (time_t)(until / 1000000000u), (long)(until % 1000000000u) };
	struct ariel_wait w;
	ariel_wait_enter(&w, q, eq_abandon);
	ariel_waitq_add(&q->sleepers, &w, NULL);
	int e = ariel_wait_sleep(&w, &q->m, CLOCK_MONOTONIC, timed ? &dl : NULL);
	ariel_waitq_remove(&q->sleepers, &w);
	ariel_wait_leave(&w);
	return e;
}
#endif

static struct eq_event *find(struct equeue *q, uintptr_t ident, int16_t filter, struct eq_event ***link)
{
	for (struct eq_event **pp = &q->events; *pp; pp = &(*pp)->next)
		if ((*pp)->ev.ident == ident && (*pp)->ev.filter == filter) {
			if (link)
				*link = pp;
			return *pp;
		}
	return NULL;
}

/* ===================================== Ariel's producers ===================================== */

int ariel_equeue_add(uint64_t eq, uintptr_t ident, int16_t filter, uint16_t flags, void *udata)
{
	return ariel_equeue_add_opts(eq, ident, filter, flags, udata, 0);
}

static int eq_add(uint64_t eq, uintptr_t ident, int16_t filter, uint16_t flags, void *udata, unsigned opts,
		  bool (*ready)(struct kevent_ps5 *ev));

int ariel_equeue_add_opts(uint64_t eq, uintptr_t ident, int16_t filter, uint16_t flags, void *udata,
			  unsigned opts)
{
	return eq_add(eq, ident, filter, flags, udata, opts, NULL);
}

static int eq_add(uint64_t eq, uintptr_t ident, int16_t filter, uint16_t flags, void *udata, unsigned opts,
		  bool (*ready)(struct kevent_ps5 *ev))
{
	struct equeue *q = eq_get(eq);
	if (!q)
		return sce(BSD_EBADF);
	int r = 0;
	pthread_mutex_lock(&q->m);
	struct eq_event *e = find(q, ident, filter, NULL);
	if (!e) {                       /* appended: the list order is the order of adding */
		e = calloc(1, sizeof *e);
		if (!e) {
			r = sce(BSD_ENOMEM);
			goto out;
		}
		struct eq_event **pp = &q->events;
		while (*pp)
			pp = &(*pp)->next;
		*pp = e;
	}
	/* adding an existing (ident, filter) updates it in place (AnyPS5 AddEvent, Equeue.cpp:497-539) */
	e->ev.ident = ident;
	e->ev.filter = filter;
	e->ev.flags = flags | EV_ADD;
	e->ev.fflags = 0;
	e->ev.data = 0;
	e->ev.udata = udata;
	e->triggered = false;
	e->enabled = true;
	e->opts = opts;
	e->ready = ready;
	if (ready && EQUEUE_MUTATION != 14)     /* a waiter already blocked asks the new descriptor too */
		eq_wake(q);
out:
	pthread_mutex_unlock(&q->m);
	eq_put(q);
	return r;
}

int ariel_equeue_trigger(uint64_t eq, uintptr_t ident, int16_t filter, uint32_t fflags, intptr_t data,
			 bool set_udata, void *udata)
{
	struct equeue *q = eq_get(eq);
	if (!q)
		return sce(BSD_EBADF);
	pthread_mutex_lock(&q->m);
	struct eq_event *e = find(q, ident, filter, NULL);
	int r = e ? 0 : sce(BSD_ENOENT);
	if (e && e->enabled) {
		e->triggered = true;
		e->ev.fflags = fflags;
		e->ev.data = data;
		if (set_udata)
			e->ev.udata = udata;
		eq_wake(q);
	}
	pthread_mutex_unlock(&q->m);
	eq_put(q);
	return r;
}

int ariel_equeue_trigger_fn(uint64_t eq, uintptr_t ident, int16_t filter,
			    void (*fn)(struct ariel_kevent *ev, bool pending, void *arg), void *arg)
{
	struct equeue *q = eq_get(eq);
	if (!q)
		return sce(BSD_EBADF);
	pthread_mutex_lock(&q->m);
	struct eq_event *e = find(q, ident, filter, NULL);
	int r = e ? 0 : sce(BSD_ENOENT);
	if (e && e->enabled) {
		fn(&e->ev, e->triggered, arg);
		e->triggered = true;
		eq_wake(q);
	}
	pthread_mutex_unlock(&q->m);
	eq_put(q);
	return r;
}

int ariel_equeue_remove(uint64_t eq, uintptr_t ident, int16_t filter)
{
	struct equeue *q = eq_get(eq);
	if (!q)
		return sce(BSD_EBADF);
	pthread_mutex_lock(&q->m);
	struct eq_event **link = NULL, *e = find(q, ident, filter, &link);
	if (e && !(EQUEUE_MUTATION == 12 && e->ready)) {
		*link = e->next;
		free(e);
	}
	pthread_mutex_unlock(&q->m);
	eq_put(q);
	return e ? 0 : sce(BSD_ENOENT);
}

bool ariel_equeue_valid(uint64_t eq)
{
	struct equeue *q = eq_get(eq);
	if (q)
		eq_put(q);
	return q != NULL;
}

/* ===================================== the title's calls ===================================== */

static int k_CreateEqueue(uint64_t *out, const char *name)
{
	ARIEL_CALL("%p, \"%s\"", (void *)out, name ? name : "(null)");
	if (!out || !name)
		return sce(BSD_EINVAL);
	struct equeue *q = calloc(1, sizeof *q);
	if (!q)
		return sce(BSD_ENOMEM);
	pthread_mutex_init(&q->m, NULL);
#ifdef ARIEL_VCLOCK
	pthread_condattr_t ca;
	pthread_condattr_init(&ca);
	pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
	pthread_cond_init(&q->cv, &ca);
	pthread_condattr_destroy(&ca);
#endif
	snprintf(q->name, sizeof q->name, "%s", name);
	pthread_mutex_lock(&g_reg);
	q->handle = g_next++;
	q->next = g_queues;
	g_queues = q;
	pthread_mutex_unlock(&g_reg);
	*out = q->handle;
	return 0;
}

static int k_DeleteEqueue(uint64_t eq)
{
	ARIEL_CALL("%#llx", (unsigned long long)eq);
	struct equeue *q = eq_get(eq);
	if (!q)
		return sce(BSD_EBADF);
	/* closed is written under both locks: eq_put reads it under g_reg, the waiters under q->m
	 * (lock order g_reg -> q->m; nothing takes g_reg while holding a queue's lock) */
	pthread_mutex_lock(&g_reg);
	for (struct equeue **pp = &g_queues; *pp; pp = &(*pp)->next)
		if (*pp == q) {
			*pp = q->next;
			break;
		}
	pthread_mutex_lock(&q->m);
	q->closed = true;
	eq_wake(q);
	pthread_mutex_unlock(&q->m);
	pthread_mutex_unlock(&g_reg);
	eq_put(q);                      /* the waiters hold their own references */
	return 0;
}

#ifdef ARIEL_VCLOCK
/* the test's (a test on the virtual clock, vclock.c): g_reg watched (eq 0), or queue eq's own mutex
 * (a watched queue must not be deleted: the clock keeps its mutex's address) */
void ariel_equeue_vclock_watch(uint64_t eq)
{
	if (!eq) {
		vclock_watch_mutex(&g_reg);
		return;
	}
	struct equeue *q = eq_get(eq);
	if (q) {
		vclock_watch_mutex(&q->m);
		eq_put(q);
	}
}
#endif

/* CLOCK_MONOTONIC nanoseconds, usec from now */
static uint64_t deadline_after(unsigned usec)
{
	return clk_now_ns() + (uint64_t)usec * 1000u;
}

/* While a queue holds an enabled descriptor event, its wait wakes this often to ask the descriptors
 * again: no producer signals a descriptor's readiness (FreeBSD's kqueue is woken by the descriptor
 * itself; Ariel's host queries are polled). Ariel's own value (research/clean-room/kernel_equeue_aio.md,
 * section 4, item 1): a 60 Hz frame is 16 667 us; a tenth of it is 1 667 us, so a period of 1 000 us
 * keeps the added latency (at most one period) to 6 % of a frame, out of a title's per-frame check,
 * for 1 000 wake-ups a second per blocked waiter, each a few non-blocking syscalls per event. An
 * estimate, not measured: about 5 us per wake-up, so under 1 % of one core. A host poll / epoll
 * wake instead: docs/OPTIMIZATION-BACKLOG.md. */
#define FD_REPOLL_US 1000u

/* under q->m */
static bool has_descriptor_event(const struct equeue *q)
{
	for (const struct eq_event *e = q->events; e; e = e->next)
		if (e->ready && e->enabled)
			return true;
	return false;
}

/* under q->m: copy out up to num triggered events and apply each one's flags */
static int collect(struct equeue *q, struct kevent_ps5 *ev, int num)
{
	int n = 0;
	for (struct eq_event **pp = &q->events; *pp && n < num;) {
		struct eq_event *e = *pp;
		if (e->ready && e->enabled)     /* a descriptor event: level, asked again at every wait */
			e->triggered = e->ready(&e->ev);
		if (!e->triggered || !e->enabled) {
			pp = &e->next;
			continue;
		}
		ev[n++] = e->ev;
		if (e->ev.flags & EV_ONESHOT) {
			*pp = e->next;
			free(e);
			continue;
		}
		if ((e->ev.flags & (EV_DISPATCH | EV_CLEAR)) || (e->opts & ARIEL_EQ_RESET_ON_REPORT)) {
			e->triggered = false;
			e->ev.fflags = 0;
			e->ev.data = 0;
			if (e->ev.flags & EV_DISPATCH)
				e->enabled = false;
		}
		pp = &e->next;
	}
	return n;
}

static int k_WaitEqueue(uint64_t eq, struct kevent_ps5 *ev, int num, int *out, const unsigned *timo)
{
	ARIEL_CALL_HOT("%#llx, %p, %d, %p, %s%u", (unsigned long long)eq, (void *)ev, num, (void *)out,
		       timo ? "" : "forever ", timo ? *timo : 0);
	struct equeue *q = eq_get(eq);
	if (!q)
		return sce(BSD_EBADF);
	int r = 0;
	if (!ev)
		r = sce(BSD_EFAULT);
	else if (num < 1 || !out)
		r = sce(BSD_EINVAL);
	if (r) {
		eq_put(q);
		return r;
	}
	uint64_t dl = 0;
	if (timo && *timo)
		dl = deadline_after(*timo);
	pthread_mutex_lock(&q->m);
	int n = 0;
	for (;;) {
		if (q->closed) {
			r = sce(BSD_EBADF);
			break;
		}
		n = collect(q, ev, num);
		if (n || (timo && *timo == 0))
			break;
		/* a descriptor's readiness reaches no trigger: with a descriptor event in the queue the
		 * wait wakes every FD_REPOLL_US to ask again (its derivation at the macro) */
		uint64_t until = dl;
		bool step = false;
		if (has_descriptor_event(q)) {
			uint64_t s = deadline_after(FD_REPOLL_US);
			if (!timo || s < dl) {
				until = s;
				step = true;
			}
		}
		int w = eq_sleep(q, timo || step, until);
		if (w && timo && !step) {       /* timed out: one last look */
			if (!q->closed)
				n = collect(q, ev, num);
			break;
		}
	}
	pthread_mutex_unlock(&q->m);
	eq_put(q);
	if (r)
		return r;
	*out = n;
	return n ? 0 : sce(BSD_ETIMEDOUT);
}

static int k_AddUserEventEdge(uint64_t eq, int id)
{
	ARIEL_CALL("%#llx, %d", (unsigned long long)eq, id);
	return ariel_equeue_add(eq, (uintptr_t)(intptr_t)id, EVFILT_USER, EV_ADD | EV_CLEAR, NULL);
}

/* the argument goes to both data and udata (AnyPS5 Equeue.cpp:541-569; sync.md "Open") */
static int k_TriggerUserEvent(uint64_t eq, int id, void *udata)
{
	ARIEL_CALL_HOT("%#llx, %d, %p", (unsigned long long)eq, id, udata);
	return ariel_equeue_trigger(eq, (uintptr_t)(intptr_t)id, EVFILT_USER, 0, (intptr_t)udata, true, udata);
}

static int k_DeleteUserEvent(uint64_t eq, int id)
{
	ARIEL_CALL("%#llx, %d", (unsigned long long)eq, id);
	return ariel_equeue_remove(eq, (uintptr_t)(intptr_t)id, EVFILT_USER);
}

/* the accessors: a null event answers 0 (sync.md: AnyPS5 throws, Kyty returns 0) */
int sceKernelGetEventFilter(const struct kevent_ps5 *ev)
{
	ARIEL_CALL_HOT("%p", (const void *)ev);
	return ev ? ev->filter : 0;
}

uintptr_t sceKernelGetEventId(const struct kevent_ps5 *ev)
{
	ARIEL_CALL_HOT("%p", (const void *)ev);
	return ev ? ev->ident : 0;
}

int sceKernelCreateEqueue(uint64_t *out, const char *name)
{
	ariel_defer_begin();
	int r = k_CreateEqueue(out, name);
	ariel_defer_end();
	return r;
}
int sceKernelDeleteEqueue(uint64_t eq)
{
	ariel_defer_begin();
	int r = k_DeleteEqueue(eq);
	ariel_defer_end();
	return r;
}
int sceKernelWaitEqueue(uint64_t eq, struct kevent_ps5 *ev, int num, int *out, const unsigned *timo)
{
	ariel_defer_begin();
	int r = k_WaitEqueue(eq, ev, num, out, timo);
	ariel_defer_end();
	return r;
}
int sceKernelAddUserEventEdge(uint64_t eq, int id)
{
	ariel_defer_begin();
	int r = k_AddUserEventEdge(eq, id);
	ariel_defer_end();
	return r;
}
int sceKernelTriggerUserEvent(uint64_t eq, int id, void *udata)
{
	ariel_defer_begin();
	int r = k_TriggerUserEvent(eq, id, udata);
	ariel_defer_end();
	return r;
}
int sceKernelDeleteUserEvent(uint64_t eq, int id)
{
	ariel_defer_begin();
	int r = k_DeleteUserEvent(eq, id);
	ariel_defer_end();
	return r;
}

/* ---- batch 2 (research/import-coverage/status.md) ---- */

/* sceKernelAddUserEvent: the level-triggered user event, EV_ADD without EV_CLEAR (AnyPS5
 * Equeue/Equeue.cpp:752-760; the Edge form adds EV_CLEAR, :772). EBADF for a bad queue */
int sceKernelAddUserEvent(uint64_t eq, int id)
{
	ariel_defer_begin();
	ARIEL_CALL("%#llx, %d", (unsigned long long)eq, id);
	int r = ariel_equeue_add(eq, (uintptr_t)(intptr_t)id, EVFILT_USER, EV_ADD, NULL);
	ariel_defer_end();
	return r;
}

/* the event's data field (AnyPS5 Equeue/src/EventAccessors.cpp:19-22; Kyty the same); a null
 * event is 0 here, as the other accessors answer */
intptr_t sceKernelGetEventData(const struct kevent_ps5 *ev)
{
	ARIEL_CALL_HOT("%p", (const void *)ev);
	return ev ? ev->data : 0;
}

/* sceKernelAddAmprEvent(eq, id, udata): filter EVFILT_AMPR (-25), EV_ADD | EV_CLEAR, the given
 * udata; a null queue and any failure of the add answer 0 (AnyPS5 Equeue.cpp:845-860). What
 * triggers it is libSceAmpr's WriteKernelEventQueue record, run by the APR worker (kernel_apr.c) */
#define EVFILT_AMPR (-25)
int sceKernelAddAmprEvent(uint64_t eq, int id, void *udata)
{
	ariel_defer_begin();
	ARIEL_CALL("%#llx, %d, %p", (unsigned long long)eq, id, udata);
	if (eq && ariel_equeue_add(eq, (uintptr_t)(intptr_t)id, EVFILT_AMPR, EV_ADD | EV_CLEAR, udata))
		printf("[warn] sceKernelAddAmprEvent: queue %#llx refused the event; 0 as the console answers\n",
		       (unsigned long long)eq);
	ariel_defer_end();
	return 0;
}

/* sceKernelDeleteAmprEvent(eq, id): removes the queue's EVFILT_AMPR event of that id and answers 0;
 * a null queue, a queue that is not live and an id with no event answer 0 too (AnyPS5 1891347
 * Equeue.cpp:963-970: the delete's own result is not returned; libkernel-spec/apr.md, "Title F") */
int sceKernelDeleteAmprEvent(uint64_t eq, int id)
{
	ariel_defer_begin();
	ARIEL_CALL("%#llx, %d", (unsigned long long)eq, id);
	if (eq)
		(void)ariel_equeue_remove(eq, (uintptr_t)(intptr_t)id, EVFILT_AMPR);
	ariel_defer_end();
	return 0;
}

/* ---- title E, lot 2 (research/libkernel-spec/title-e-lot2.md) ---- */

/* sceKernelGetEventUserData: the event's udata (AnyPS5 5e58891 Equeue/src/EventAccessors.cpp:43-45);
 * a null event has no answer in the reference (it throws, :10-14; GuestEqueueEvents.cpp:550): a
 * named stop. (Ariel's older accessors answer 0 for a null event: title-e-lot2.md, "Open") */
void *sceKernelGetEventUserData(const struct kevent_ps5 *ev)
{
	ARIEL_CALL_HOT("%p", (const void *)ev);
	if (!ev) {
		ariel_stop("sceKernelGetEventUserData: a null event (the reference throws, AnyPS5 "
			   "EventAccessors.cpp:10-14; not supported)\n");
		return NULL;                    /* not reached: ariel_stop ends the run */
	}
	return EQUEUE_MUTATION == 13 ? (void *)ev->data : ev->udata;
}

/* ================================== descriptor events ==================================
 *
 * sceKernelAddReadEvent / sceKernelAddWriteEvent watch one of the title's descriptors
 * (research/clean-room/kernel_equeue_aio.md, 3.1). The event is level-triggered (EV_ADD without
 * EV_CLEAR, FreeBSD kqueue(2)): it holds no state of its own; at every wait the core calls the
 * readiness callback picked here by the descriptor's kind, which asks the host and writes the
 * record's data, its EV_EOF bit and its fflags (the core's contract: under the queue's mutex, no
 * blocking call, no queue call, no g_reg). The filters followed, FreeBSD releng/11.4:
 *   regular file, READ   data = size - position, ready when nonzero   (vfs_subr.c filt_vfsread)
 *   regular file, WRITE  data 0, always ready                         (vfs_subr.c filt_vfswrite)
 *   pipe read end, READ  data = bytes buffered, EV_EOF with no writer  (sys_pipe.c filt_piperead)
 *   listening socket     data = connections waiting                   (uipc_socket.c filt_solisten)
 *   other socket, READ   data = bytes to read, EV_EOF when it can receive no more (filt_soread)
 *   socket, WRITE        data = free send space, EV_EOF when it can send no more  (filt_sowrite)
 * Every other kind is a named stop (no console answer for it in Ariel's host model).
 */

/* kernel_file.c's Linux -> FreeBSD errno map; weak, so the tests that link this file without
 * kernel_file.c still link (none of them reaches a socket error at EV_EOF) */
int bsd_errno(int linux_errno) __attribute__((weak));

static void fd_eof_bit(struct kevent_ps5 *ev, bool eof)
{
	if (eof)
		ev->flags |= EV_EOF;
	else
		ev->flags &= (uint16_t)~EV_EOF;
}

/* not ready, nothing to report (the descriptor is no longer of the kind the event was added for) */
static bool fd_gone(struct kevent_ps5 *ev)
{
	ev->data = 0;
	ev->fflags = 0;
	fd_eof_bit(ev, false);
	return false;
}

static bool sock_int(int fd, int level, int name, int *v)
{
	socklen_t l = sizeof *v;
	return getsockopt(fd, level, name, v, &l) == 0;
}

/* a host query failed on a descriptor still of the right kind: no console answer exists */
static void fd_query_failed(const struct kevent_ps5 *ev, const char *what)
{
	char why[200];
	snprintf(why, sizeof why, "sceKernelWaitEqueue: descriptor %d's %s event: the host's %s failed "
		 "(errno %d); no console answer for it\n", (int)ev->ident,
		 ev->filter == EVFILT_READ ? "READ" : "WRITE", what, errno);
	ariel_stop(why);
}

/* ---- regular files ---- */

static bool ev_file_read(struct kevent_ps5 *ev)
{
	int fd = (int)ev->ident;
	struct stat st;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode))
		return fd_gone(ev);
	off_t pos = lseek(fd, 0, SEEK_CUR);
	if (pos < 0)                    /* size or position unknown: not ready (spec 3.1) */
		return fd_gone(ev);
	/* signed: a position past the end is ready with a negative count (filt_vfsread) */
	ev->data = (intptr_t)(st.st_size - (EQUEUE_MUTATION == 4 ? 0 : pos));
	ev->fflags = 0;
	fd_eof_bit(ev, false);
	return EQUEUE_MUTATION == 5 ? ev->data > 0 : ev->data != 0;
}

static bool ev_file_write(struct kevent_ps5 *ev)
{
	struct stat st;
	bool file = fstat((int)ev->ident, &st) == 0 && S_ISREG(st.st_mode);
	fd_gone(ev);                    /* data 0, no EV_EOF (filt_vfswrite) */
	if (EQUEUE_MUTATION == 6 && file)
		ev->data = (intptr_t)st.st_size;
	return file;
}

/* ---- the read end of a pipe or FIFO ---- */

static bool ev_pipe_read(struct kevent_ps5 *ev)
{
	int fd = (int)ev->ident;
	struct stat st;
	int mode = -1;
	if (fstat(fd, &st) || !S_ISFIFO(st.st_mode) || (mode = fcntl(fd, F_GETFL)) < 0 ||
	    (mode & O_ACCMODE) == O_WRONLY)
		return fd_gone(ev);
	int buffered = 0;
	if (ioctl(fd, FIONREAD, &buffered) < 0) {
		fd_query_failed(ev, "FIONREAD");
		return fd_gone(ev);
	}
	/* no writer left: Linux's poll reports POLLHUP on the read end (poll(2)) */
	struct pollfd p = { .fd = fd, .events = POLLIN };
	if (poll(&p, 1, 0) < 0) {
		fd_query_failed(ev, "poll");
		return fd_gone(ev);
	}
	bool eof = (p.revents & POLLHUP) != 0;
	/* at EOF still the bytes not yet read (filt_piperead) */
	ev->data = EQUEUE_MUTATION == 3 && eof ? 0 : buffered;
	ev->fflags = 0;
	fd_eof_bit(ev, eof && EQUEUE_MUTATION != 2);
	return buffered > 0 || eof || EQUEUE_MUTATION == 1;
}

/* ---- sockets: shut for reading by the title ----
 * FreeBSD's soshutdown(SHUT_RD) runs sorflush, which drops the receive buffer and marks the socket
 * unable to receive, so its READ event reads data 0 and EV_EOF at once. Linux keeps the bytes, so
 * Ariel keeps its own marks. FreeBSD marks the socket object, seen through every descriptor of it
 * (a dup too): a mark names the socket by its host inode, and keeps one descriptor of it only to
 * know when the socket is gone (spec 3.1, "Socket shut for reading by the title"). */

struct rd_shut_mark {
	int fd;                         /* a descriptor that refers to the socket */
	dev_t dev;
	ino_t ino;
};
static pthread_mutex_t g_rdshut_lk = PTHREAD_MUTEX_INITIALIZER;   /* a leaf lock */
static struct rd_shut_mark *g_rdshut;
static size_t g_rdshut_n, g_rdshut_cap;

static bool fd_is(int fd, dev_t dev, ino_t ino)
{
	struct stat st;
	return fstat(fd, &st) == 0 && st.st_dev == dev && st.st_ino == ino;
}

static bool rd_shut(dev_t dev, ino_t ino)
{
	bool shut = false;
	pthread_mutex_lock(&g_rdshut_lk);
	for (size_t i = 0; i < g_rdshut_n && !shut; i++)
		shut = g_rdshut[i].dev == dev && g_rdshut[i].ino == ino && fd_is(g_rdshut[i].fd, dev, ino);
	pthread_mutex_unlock(&g_rdshut_lk);
	return shut;
}

void ariel_equeue_receive_shut(int fd)
{
	struct stat st;
	if (EQUEUE_MUTATION == 9 || fd < 0 || fstat(fd, &st) || !S_ISSOCK(st.st_mode))
		return;
	pthread_mutex_lock(&g_rdshut_lk);
	size_t i = 0;
	while (i < g_rdshut_n && g_rdshut[i].fd != fd)
		i++;
	if (i == g_rdshut_n) {
		if (g_rdshut_n == g_rdshut_cap) {
			size_t cap = g_rdshut_cap ? 2 * g_rdshut_cap : 8;
			struct rd_shut_mark *grown = realloc(g_rdshut, cap * sizeof *grown);
			if (!grown) {
				pthread_mutex_unlock(&g_rdshut_lk);
				ariel_stop("shutdown: no memory to record a socket shut for reading\n");
				return;
			}
			g_rdshut = grown;
			g_rdshut_cap = cap;
		}
		g_rdshut_n++;
	}
	g_rdshut[i] = (struct rd_shut_mark){ fd, st.st_dev, st.st_ino };
	pthread_mutex_unlock(&g_rdshut_lk);
}

/* another open descriptor of the same socket than `fd`, or -1 (Linux's /proc/self/fd, proc(5)) */
static int other_descriptor_of(int fd, dev_t dev, ino_t ino)
{
	DIR *d = opendir("/proc/self/fd");
	if (!d)
		return -1;
	int found = -1, self = dirfd(d);
	for (struct dirent *de; found < 0 && (de = readdir(d));) {
		char *end;
		long n = strtol(de->d_name, &end, 10);
		if (end == de->d_name || *end || n < 0 || n > INT32_MAX || n == fd || n == self)
			continue;
		if (fd_is((int)n, dev, ino))
			found = (int)n;
	}
	closedir(d);
	return found;
}

/* the descriptor `fd` no longer refers to its socket: its marks move to another descriptor of the
 * socket, or go with the socket */
static void rd_shut_forget(int fd)
{
	pthread_mutex_lock(&g_rdshut_lk);
	for (size_t i = 0; i < g_rdshut_n;) {
		if (g_rdshut[i].fd != fd) {
			i++;
			continue;
		}
		int other = other_descriptor_of(fd, g_rdshut[i].dev, g_rdshut[i].ino);
		if (other >= 0)
			g_rdshut[i++].fd = other;
		else
			g_rdshut[i] = g_rdshut[--g_rdshut_n];
	}
	pthread_mutex_unlock(&g_rdshut_lk);
}

/* ---- sockets: readiness ---- */

/* EV_EOF, and with it fflags = the socket's pending error as a FreeBSD errno, 0 with none
 * (filt_soread / filt_sowrite: kn_fflags = so_error; spec section 4, item 5). Linux has no read of
 * the pending error that leaves it pending (getsockopt SO_ERROR clears it, socket(7)), so it is
 * read only when EV_EOF is reported with the host flagging an error (POLLERR), and the value is
 * kept in the record while the EOF holds. A deviation from FreeBSD: the title's next call on that
 * socket no longer sees the error the event reported. */
static void sock_eof(struct kevent_ps5 *ev, int fd, bool eof, bool pending_error)
{
	if (!eof) {
		ev->fflags = 0;
		fd_eof_bit(ev, false);
		return;
	}
	int e = 0;
	if (pending_error && sock_int(fd, SOL_SOCKET, SO_ERROR, &e) && e) {
		if (!bsd_errno) {
			ariel_stop("sceKernelWaitEqueue: a socket error at EV_EOF and no errno map linked "
				   "(kernel_file.c's bsd_errno)\n");
			return;
		}
		ev->fflags = (uint32_t)bsd_errno(e);
	}
	fd_eof_bit(ev, true);
}

/* Linux's sock_diag(7) for AF_UNIX: the socket of inode `ino` asked with UDIAG_SHOW_RQLEN; for a
 * listener udiag_rqueue is the number of connections not yet accepted, -1 when the host does not
 * answer. One request on a netlink socket of its own (the kernel queues the answer before send
 * returns, so the receive does not wait) */
static long unix_listener_waiting(ino_t ino)
{
	int s = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_SOCK_DIAG);
	if (s < 0)
		return -1;
	struct {
		struct nlmsghdr nh;
		struct unix_diag_req rq;
	} ask = {
		.nh = { .nlmsg_len = sizeof ask, .nlmsg_type = SOCK_DIAG_BY_FAMILY, .nlmsg_flags = NLM_F_REQUEST },
		.rq = { .sdiag_family = AF_UNIX, .udiag_states = 1u << TCP_LISTEN, .udiag_ino = (uint32_t)ino,
			.udiag_show = UDIAG_SHOW_RQLEN, .udiag_cookie = { INET_DIAG_NOCOOKIE, INET_DIAG_NOCOOKIE } },
	};
	union {
		struct nlmsghdr nh;
		char bytes[1024];
	} answer;
	long waiting = -1;
	if (send(s, &ask, sizeof ask, 0) == (ssize_t)sizeof ask) {
		ssize_t got = recv(s, &answer, sizeof answer, MSG_DONTWAIT);
		int len = got > 0 ? (int)got : 0;
		for (struct nlmsghdr *h = &answer.nh; NLMSG_OK(h, len) && h->nlmsg_type == SOCK_DIAG_BY_FAMILY;
		     h = NLMSG_NEXT(h, len)) {
			const struct unix_diag_msg *m = NLMSG_DATA(h);
			if (m->udiag_ino != (uint32_t)ino)
				continue;
			int alen = (int)h->nlmsg_len - (int)NLMSG_LENGTH(sizeof *m);
			for (struct rtattr *a = (struct rtattr *)(void *)(m + 1); RTA_OK(a, alen); a = RTA_NEXT(a, alen))
				if (a->rta_type == UNIX_DIAG_RQLEN && RTA_PAYLOAD(a) >= sizeof(struct unix_diag_rqlen))
					waiting = (long)((const struct unix_diag_rqlen *)RTA_DATA(a))->udiag_rqueue;
		}
	}
	close(s);
	return waiting;
}

/* connections waiting on a listener (FreeBSD so_qlen), or -1 when the host does not say */
static long listener_waiting(int fd, int family, ino_t ino)
{
	if (family == AF_INET || family == AF_INET6) {
		/* Linux's TCP_INFO on a listener: tcpi_unacked is its accept queue's length (tcp(7);
		 * the kernel's tcp_get_info, sk_ack_backlog) */
		struct tcp_info ti;
		socklen_t l = sizeof ti;
		if (getsockopt(fd, IPPROTO_TCP, TCP_INFO, &ti, &l) == 0 &&
		    l >= offsetof(struct tcp_info, tcpi_sacked) && ti.tcpi_state == TCP_LISTEN)
			return (long)ti.tcpi_unacked;
		return -1;
	}
	if (family == AF_UNIX)
		return unix_listener_waiting(ino);
	return -1;
}

/* test hook (test_equeue): true makes every listener count unavailable, as on a host kernel without
 * sock_diag; never set by Ariel itself */
bool ariel_equeue_test_no_count;
static atomic_bool g_count_gap_logged;

static bool ev_sock_read(struct kevent_ps5 *ev)
{
	int fd = (int)ev->ident;
	struct stat st;
	int listening = 0, family = 0;
	if (fstat(fd, &st) || !S_ISSOCK(st.st_mode) || !sock_int(fd, SOL_SOCKET, SO_ACCEPTCONN, &listening) ||
	    !sock_int(fd, SOL_SOCKET, SO_DOMAIN, &family))
		return fd_gone(ev);
	if (listening) {                /* filt_solisten: the receive buffer and its shut do not apply */
		long waiting = ariel_equeue_test_no_count ? -1 : listener_waiting(fd, family, st.st_ino);
		if (waiting < 0) {
			/* the host cannot count (a kernel without CONFIG_UNIX_DIAG, as the board image's, or a
			 * family with no count): readiness stays correct, from poll (Linux raises POLLIN on a
			 * listener with a connection to accept, poll(2)); data is the lowest count known
			 * true, 1 when ready, 0 when not. A recorded gap (spec section 4, item 6; section 7) */
			struct pollfd lp = { .fd = fd, .events = POLLIN };
			if (poll(&lp, 1, 0) < 0) {
				fd_query_failed(ev, "poll");
				return fd_gone(ev);
			}
			if (!atomic_exchange(&g_count_gap_logged, true))
				printf("[warn] sceKernelWaitEqueue: the host cannot count the connections waiting "
				       "on listener %d (family %d); its READ event reads data 1 when any wait "
				       "(a recorded gap; logged once)\n", fd, family);
			fd_gone(ev);
			ev->data = (lp.revents & POLLIN) ? 1 : 0;
			return ev->data > 0;
		}
		fd_gone(ev);
		ev->data = EQUEUE_MUTATION == 7 && waiting > 0 ? 1 : waiting;
		return waiting > 0;
	}
	struct pollfd p = { .fd = fd, .events = POLLIN | POLLRDHUP };
	int avail = 0;
	if (poll(&p, 1, 0) < 0) {
		fd_query_failed(ev, "poll");
		return fd_gone(ev);
	}
	if (ioctl(fd, FIONREAD, &avail) < 0) {
		fd_query_failed(ev, "FIONREAD");
		return fd_gone(ev);
	}
	bool shut = rd_shut(st.st_dev, st.st_ino);
	/* the read side can receive no more: Linux's POLLRDHUP (poll(2): the peer closed or shut its
	 * write side, or this socket's read side was shut), or the title's own shut above */
	bool eof = shut || (p.revents & POLLRDHUP);
	bool err = (p.revents & POLLERR) != 0;
	/* bytes waiting (filt_soread: sbavail). On a datagram socket Linux's FIONREAD answers the next
	 * datagram's size where FreeBSD counts the whole receive buffer: a recorded deviation (spec
	 * section 4, item 11). After the title's own shut: 0, the bytes dropped as sorflush drops them */
	ev->data = shut ? 0 : avail;
	sock_eof(ev, fd, eof, err);
	if (EQUEUE_MUTATION == 10 && !shut)
		fd_eof_bit(ev, false);
	if (EQUEUE_MUTATION == 11 && eof && !shut && !err)
		ev->fflags = 1;
	/* the receive low watermark is FreeBSD's default, 1 byte (size 0 and 1 set no other); a
	 * pending error alone makes it ready without EV_EOF (filt_soread, "temporary udp error") */
	return eof || err || ev->data >= 1;
}

/* the socket can send no more (FreeBSD's SBS_CANTSENDMORE). TCP: its state after this side's FIN
 * (tcp(7) TCP_INFO tcpi_state), or closed after it was connected (a reset or both FINs: the read
 * side is shut too); other sockets: POLLHUP, which Linux raises when both directions are shut.
 * A deviation: a non-TCP socket shut for writing only (SHUT_WR) is not seen as EV_EOF; its WRITE
 * event stays ready with its free space, and the write itself fails as FreeBSD's would */
static bool sock_send_shut(int fd, int family, int type, short revents)
{
	if ((family == AF_INET || family == AF_INET6) && type == SOCK_STREAM) {
		struct tcp_info ti;
		socklen_t l = sizeof ti;
		if (getsockopt(fd, IPPROTO_TCP, TCP_INFO, &ti, &l) || l < 1)
			return false;
		switch (ti.tcpi_state) {
		case TCP_FIN_WAIT1:
		case TCP_FIN_WAIT2:
		case TCP_TIME_WAIT:
		case TCP_LAST_ACK:
		case TCP_CLOSING:
			return true;
		case TCP_CLOSE:
			return (revents & POLLRDHUP) != 0;
		default:
			return false;
		}
	}
	return (revents & POLLHUP) != 0;
}

static bool ev_sock_write(struct kevent_ps5 *ev)
{
	int fd = (int)ev->ident;
	struct stat st;
	int family = 0, type = 0, sndbuf = 0, queued = 0;
	if (fstat(fd, &st) || !S_ISSOCK(st.st_mode) || !sock_int(fd, SOL_SOCKET, SO_DOMAIN, &family) ||
	    !sock_int(fd, SOL_SOCKET, SO_TYPE, &type) || !sock_int(fd, SOL_SOCKET, SO_SNDBUF, &sndbuf))
		return fd_gone(ev);
	struct pollfd p = { .fd = fd, .events = POLLOUT | POLLRDHUP };
	if (poll(&p, 1, 0) < 0) {
		fd_query_failed(ev, "poll");
		return fd_gone(ev);
	}
	if (ioctl(fd, SIOCOUTQ, &queued) < 0) {
		fd_query_failed(ev, "SIOCOUTQ");
		return fd_gone(ev);
	}
	bool eof = sock_send_shut(fd, family, type, p.revents);
	bool err = (p.revents & POLLERR) != 0;
	/* free space in the send buffer (filt_sowrite: sbspace): the host's send buffer size less the
	 * bytes it still holds (SIOCOUTQ, tcp(7) / unix(7)) */
	ev->data = sndbuf > queued && EQUEUE_MUTATION != 8 ? sndbuf - queued : 0;
	if (EQUEUE_MUTATION == 16 && ev->data)
		ev->data = 1;
	sock_eof(ev, fd, eof, err);
	if (eof || err)
		return true;
	if (type == SOCK_STREAM || type == SOCK_SEQPACKET) {    /* connection-oriented: connected? */
		struct sockaddr_storage peer;
		socklen_t pl = sizeof peer;
		if (getpeername(fd, (struct sockaddr *)&peer, &pl))
			return false;
	}
	/* the send low watermark: the host's own judgment of writable (POLLOUT) */
	return (p.revents & POLLOUT) != 0;
}

/* ---- closing ---- */

/* FreeBSD's knote_fdclose: a closed descriptor's events leave every queue (READ and WRITE; other
 * filters with the same ident are not descriptor events and stay); its shut mark goes too */
void ariel_equeue_descriptor_closed(int fd)
{
	if (fd < 0 || EQUEUE_MUTATION == 15)
		return;
	pthread_mutex_lock(&g_reg);             /* lock order: g_reg, then a queue's mutex */
	for (struct equeue *q = g_queues; q; q = q->next) {
		pthread_mutex_lock(&q->m);
		for (struct eq_event **pp = &q->events; *pp;) {
			struct eq_event *e = *pp;
			if (e->ev.ident == (uintptr_t)fd && (e->ev.filter == EVFILT_READ || e->ev.filter == EVFILT_WRITE)) {
				*pp = e->next;
				free(e);
			} else {
				pp = &e->next;
			}
		}
		pthread_mutex_unlock(&q->m);
	}
	pthread_mutex_unlock(&g_reg);
	rd_shut_forget(fd);
}

/* ---- adding ---- */

/* the add's answers (spec 3.1, "Answers"; section 4, item 4): a queue that is not live EBADF,
 * looked up first as FreeBSD's kevent looks up the kqueue before it registers a change
 * (kern_event.c kern_kevent_fp, kqueue_register); a descriptor that is not open EBADF whatever the
 * size; an open descriptor of a kind Ariel does not support, or a size > 1 on a socket or a regular
 * file, a named stop; else the event added with EV_ADD and udata (re-adding replaces it in place) */
static int fd_watch(const char *fn, uint64_t eq, int fd, size_t size, void *udata, int16_t filter)
{
	if (!ariel_equeue_valid(eq))
		return sce(BSD_EBADF);
	struct stat st;
	if (fd < 0 || fstat(fd, &st))
		return sce(BSD_EBADF);
	bool reading = filter == EVFILT_READ;
	bool (*ready)(struct kevent_ps5 *ev) = NULL;
	const char *why = NULL;
	if (fd <= 2) {
		why = "one of the host's standard streams (Ariel's choice: descriptors 0-2 are not watched)";
	} else if (S_ISREG(st.st_mode)) {
		ready = reading ? ev_file_read : ev_file_write;
		if (size > 1)
			why = "a regular file with size > 1 (no source gives a watermark's effect)";
	} else if (S_ISSOCK(st.st_mode)) {
		ready = reading ? ev_sock_read : ev_sock_write;
		if (size > 1)
			why = "a socket with size > 1 (no source gives a watermark's effect)";
	} else if (S_ISFIFO(st.st_mode)) {
		int mode = fcntl(fd, F_GETFL);
		if (!reading)
			why = "a pipe or FIFO (its WRITE event is not supported)";
		else if (mode < 0 || (mode & O_ACCMODE) == O_WRONLY)
			why = "a pipe's write end (no READ event on it)";
		else
			ready = ev_pipe_read;   /* any size: filt_piperead reads no watermark */
	} else {
		why = "of a kind Ariel does not watch (a character device, a directory, ...)";
	}
	if (why) {
		char msg[256];
		snprintf(msg, sizeof msg, "%s: descriptor %d is %s; not supported "
			 "(research/clean-room/kernel_equeue_aio.md, 3.1)\n", fn, fd, why);
		ariel_stop(msg);
		return sce(BSD_EBADF);          /* not reached: ariel_stop ends the run */
	}
	return eq_add(eq, (uintptr_t)fd, filter, 0, udata, 0, ready);
}

int sceKernelAddReadEvent(uint64_t eq, int fd, size_t size, void *udata)
{
	ariel_defer_begin();
	ARIEL_CALL("%#llx, %d, %#zx, %p", (unsigned long long)eq, fd, size, udata);
	int r = fd_watch("sceKernelAddReadEvent", eq, fd, size, udata, EVFILT_READ);
	ariel_defer_end();
	return r;
}

int sceKernelAddWriteEvent(uint64_t eq, int fd, size_t size, void *udata)
{
	ariel_defer_begin();
	ARIEL_CALL("%#llx, %d, %#zx, %p", (unsigned long long)eq, fd, size, udata);
	int r = fd_watch("sceKernelAddWriteEvent", eq, fd, size, udata, EVFILT_WRITE);
	ariel_defer_end();
	return r;
}

/* the delete of (fd, filter): EBADF for a bad queue, ENOENT when not added (Equeue.cpp:919-921,
 * 927-929: EqueueDeleteEvent, 682-688) */
int sceKernelDeleteReadEvent(uint64_t eq, int fd)
{
	ariel_defer_begin();
	ARIEL_CALL("%#llx, %d", (unsigned long long)eq, fd);
	int r = ariel_equeue_remove(eq, (uintptr_t)(intptr_t)fd, EVFILT_READ);
	ariel_defer_end();
	return r;
}

int sceKernelDeleteWriteEvent(uint64_t eq, int fd)
{
	ariel_defer_begin();
	ARIEL_CALL("%#llx, %d", (unsigned long long)eq, fd);
	int r = ariel_equeue_remove(eq, (uintptr_t)(intptr_t)fd, EVFILT_WRITE);
	ariel_defer_end();
	return r;
}
