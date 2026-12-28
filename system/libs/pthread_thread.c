// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel / libScePosix / libSceLibcInternalExt: threads (creation, join,
 * detach, exit, the attribute object, priority, affinity, names, yield), the thread-exit destructor
 * hooks libc.prx calls, and __tls_get_addr, as specified in
 * research/libkernel-spec/threads_lifecycle_tls-model.md (sources there, evidence level 3: AnyPS5 6c1efc7
 * and Kyty 4733b7e, read as references; no code copied).
 *
 * The model (threads_lifecycle_tls-model.md, "Cross-cutting facts"):
 * - A PS5 thread is a glibc thread plus an Ariel object (struct ps5_thread): handle, name (31 bytes),
 *   PS5 priority / policy / inherit / affinity, stack, return value, join state, the thread_local
 *   destructor list and the per-module TLS blocks. Handles and attribute objects are validated
 *   against registries of the objects Ariel made (ESRCH / EINVAL for anything else); joined
 *   threads stay registered so a stale handle answers ESRCH instead of reading freed memory.
 * - Priority and policy are recorded and reported, not applied (Linux real-time policies need
 *   privileges, and the numbers differ). Affinity is applied: PS5 bit i = Linux CPU i, ANDed with
 *   the CPUs this process may use; an empty result keeps the old mask.
 * - Every sce* function returns 0 or 0x80020000 | FreeBSD errno; the POSIX names the bare errno.
 * - The stack: glibc maps it (with its guard page) at the title's size plus Ariel's margin
 *   (ARIEL_STACK_MARGIN, open question 2: Ariel's and glibc's paths run on title threads) plus the
 *   static TLS glibc carves from the same mapping (TLS_RESERVE: the loader's 2 MiB block and
 *   glibc's own). The stack the title is told about is its own size below the start routine.
 *   A title-supplied stack (pthread_attr_setstack; threads-hb2.md option A, the FreeBSD model) is
 *   used as it is: the glibc thread starts on a small host stack (its TCB, the loader's TLS block,
 *   the start routine) and switches to the top of the title's buffer for the entry and the exit
 *   work (ariel_call_on_stack); the stack reported is exactly the title's buffer.
 * - The start routine sets the thread's Ariel object, copies the executable's .tdata to
 *   tp - round(memsz, align) and zeroes the rest before any title code (option 3A), sets the x87
 *   control word 0x037f (AnyPS5 Thread.cpp:66,902), names the Linux thread (15 bytes, a truncated
 *   copy), records the return point for scePthreadExit, and calls the entry.
 * - Exit work, in order (AnyPS5 Thread.cpp:819-839; Kyty Pthread.cpp:1913-1927): libc's thread-dtors
 *   callback (_sceKernelSetThreadDtors), the thread_local destructor list Ariel keeps
 *   (_sceLibcInternalThreadAtexit), the key destructors (pthread_sync.c), then the return value is
 *   published and joiners are woken, then the thread's dynamic TLS blocks are freed.
 *   scePthreadExit runs it and jumps to the start routine, which returns normally: no glibc
 *   forced unwind through the title's frames (open question 3).
 * - Cancellation (research/clean-room/pthread.md 3.4, 3.5; FreeBSD libthr's deferred model): a cancel
 *   is pending from scePthreadCancel on and acted on at the target's next cancellation point, which
 *   ends the thread exactly as scePthreadExit(PTHREAD_CANCELED); a target blocked at a point that
 *   can be woken (cond wait, join, sem_wait, the POSIX sleeps) leaves it promptly. From the start of
 *   the exit work no cancel acts on the thread any more. scePthreadJoin is a cancellation point
 *   after its error checks (FreeBSD thr_join.c's order).
 * - Module TLS (__tls_get_addr): module 1 is the executable, at tp - round(memsz, align); module
 *   n > 1 gets a block per thread on first use (memsz at the module's alignment, .tdata copied, the
 *   rest zero). Module 0 or an id without TLS stops the run naming it.
 * Nothing here uses __thread (option 3A): per-thread state is struct ariel_thread (process.h).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "process.h"

/* FreeBSD errno values (threads_lifecycle_tls-model.md, "Error codes") */
#define BSD_ESRCH         3
#define BSD_EDEADLK       11
#define BSD_ENOMEM        12
#define BSD_EINVAL        22
#define BSD_EAGAIN        35
#define BSD_EOPNOTSUPP    45
#define BSD_ENAMETOOLONG  63

static int sce(int e) { return e ? (int)(0x80020000u | (unsigned)e) : 0; }

/* the PS5 numbers (threads_lifecycle_tls-model.md, "PS5 thread attributes") */
#define PRIO_DEFAULT      700
#define PRIO_MIN          256           /* highest priority */
#define PRIO_MAX          767
#define POLICY_FIFO       1
#define POLICY_RR         3
#define INHERIT_EXPLICIT  0
#define INHERIT_SCHED     4
#define SCOPE_PROCESS     0             /* AnyPS5 P/include/Pthread.hpp:107-108 */
#define SCOPE_SYSTEM      2             /* the default (Pthread.hpp:130) */
#define CPUMASK_AVAILABLE 0x1FFFull
#define STACK_MIN         16384u
#define STACK_DEFAULT     (64u << 10)   /* the console's default (AnyPS5 note, measured) */
#define GUARD_DEFAULT     0x1000u
#define NAME_BYTES        32            /* 31 + NUL */
#define X87_CW            0x037f

#define ARIEL_STACK_MARGIN (256u << 10) /* open question 2: to be measured */
#define TLS_RESERVE        (ARIEL_TLS_BLOCK + (64u << 10))

static bool prio_ok_set(int prio)       /* scePthreadSetprio: the low 16 bits */
{
	unsigned l = (unsigned)prio & 0xFFFFu;
	return (l >= 256 && l <= 767) || (l >= 896 && l <= 959);
}

/* ================================ objects and registries ================================ */

struct ps5_attr {
	size_t stacksize, guardsize;
	void *stackaddr;                /* set by scePthreadAttrSetstack or filled by scePthreadAttrGet */
	int detach, prio, policy, inherit;
	int scope;                      /* 0 process, 2 system; recorded (Ariel's threads are host threads) */
	bool stack_given;               /* the title gave its own stack (pthread_attr_setstack) */
	int solosched;                  /* 0 or 16, recorded (Ariel has no solo scheduling) */
	uint64_t mask;
	bool mask_explicit;
	struct ps5_attr *next;
};

struct tls_dtor {
	void (*fn)(void *);
	void *obj, *dso;
	struct tls_dtor *next;          /* older */
};

enum { T_RUNNING, T_FINISHED };

struct ps5_thread {
	char name[NAME_BYTES];
	int tid;                        /* scePthreadGetthreadid: FreeBSD's lwp id range (see next_tid) */
	int ltid;                       /* the Linux thread id (ariel-run's thread samples), 0 before it runs */
	int prio, policy, inherit;
	uint64_t mask;
	void *stackaddr;
	size_t stacksize, guardsize;
	bool title_stack;               /* stackaddr / stacksize are the title's own buffer */
	void *(*entry)(void *);
	void *arg;
	pthread_t host;
	bool is_main;
	pthread_mutex_t lk;             /* join state; held by the creator until the handle is published */
	struct ariel_wait *joiner;      /* the thread asleep in scePthreadJoin on this one (one at most) */
	int state;
	bool detached, joining, joined;
	void *retval;
	void *exit_point[5];   /* __builtin_setjmp's buffer: five words (GCC, "Nonlocal Gotos") */
	uint32_t sigmask[4];            /* the creator's signal mask, the new thread's first (kernel_signal.c) */
	struct tls_dtor *dtors;         /* newest first */
	void *dtv[ARIEL_MAX_MODULES + 1];
	/* cancellation (research/clean-room/pthread.md 3.4, 5): all under cancel_lk, a leaf lock (no
	 * other lock is taken while it is held) */
	pthread_mutex_t cancel_lk;
	struct ariel_wait *cancel_wait; /* the wait the thread is in at a cancellation point, or NULL */
	uint32_t cancel_epoch;          /* counts begin / end calls: the canceller's acknowledgement, a futex */
	bool cancel_watched;            /* a canceller sleeps on cancel_epoch */
	bool cancel_pending;            /* scePthreadCancel was called */
	bool cancel_closed;             /* the exit work began: no cancel acts any more */
	struct ps5_thread *next;
};

static pthread_mutex_t g_reg = PTHREAD_MUTEX_INITIALIZER;
static struct ps5_thread *g_threads;
static struct ps5_attr *g_attrs;
static cpu_set_t g_usable;              /* the CPUs this process may run on */

/* Thread ids: FreeBSD numbers threads from NO_PID = PID_MAX + 1 = 100000 up (sys/sys/proc.h:975-977;
 * tid_alloc returns tid + NO_PID, sys/kern/kern_thread.c:256), and NO_PID itself is thread0's
 * (THREAD0_TID). Ariel gives the main thread NO_PID + 1 and counts up, never reusing an id in a run
 * (FreeBSD reuses freed ids; the PS5 system's own threads take ids too, so a title never sees these
 * exact numbers on the console). */
#define NO_PID 100000
static atomic_int g_next_tid = NO_PID + 1;
static bool g_usable_read;

/* The registry's lock and a thread's lk, always with the raise deferred: a title's handler run while
 * this thread holds one would keep it from every other thread, the next raise included
 * (ariel_thread_kill takes both), for as long as it runs, and for good if it ends the thread. */
static void held_lock(pthread_mutex_t *m)
{
	ariel_defer_begin();
	pthread_mutex_lock(m);
}

static void held_unlock(pthread_mutex_t *m)
{
	pthread_mutex_unlock(m);
	ariel_defer_end();
}

static bool thread_known(const struct ps5_thread *t)
{
	if (!t)
		return false;
	held_lock(&g_reg);
	struct ps5_thread *p = g_threads;
	while (p && p != t)
		p = p->next;
	held_unlock(&g_reg);
	return p != NULL;
}

/* a known thread that has not finished */
static bool thread_live(struct ps5_thread *t)
{
	if (!thread_known(t))
		return false;
	held_lock(&t->lk);
	bool live = t->state == T_RUNNING && !t->joined;
	held_unlock(&t->lk);
	return live;
}

bool ariel_thread_is_live(struct ps5_thread *t) { return thread_live(t); }

static struct ps5_attr *attr_of(struct ps5_attr *const *slot)
{
	if (!slot || !*slot)
		return NULL;
	held_lock(&g_reg);
	struct ps5_attr *p = g_attrs;
	while (p && p != *slot)
		p = p->next;
	held_unlock(&g_reg);
	return p;
}

static void attr_defaults(struct ps5_attr *a)
{
	a->stacksize = STACK_DEFAULT;
	a->guardsize = GUARD_DEFAULT;
	a->stackaddr = NULL;
	a->detach = 0;
	a->prio = PRIO_DEFAULT;
	a->policy = POLICY_FIFO;
	a->inherit = INHERIT_SCHED;
	a->solosched = 0;
	a->scope = SCOPE_SYSTEM;
	a->stack_given = false;
	a->mask = CPUMASK_AVAILABLE;
	a->mask_explicit = false;
}

static struct ps5_thread *self_obj(void) { return ariel_thread()->self; }

/* ================================ cancellation ================================ */

/* research/clean-room/pthread.md (3.4, 3.5, 5). The cancel state is always enabled (no title imports
 * scePthreadSetcancelstate) and no cleanup handler can be pushed, so acting on a cancel is
 * scePthreadExit(PS5_PTHREAD_CANCELED) exactly. A waiter registers its wait's record
 * (ariel_cancel_wait_begin, with the wait's own lock held); scePthreadCancel wakes that record without
 * the wait's lock, so it never needs a lock the target holds, and returns once the waiter has been
 * through begin / end once more, which it does as soon as it wakes. The wake is kept in the record's
 * word, so one that lands just before the sleep is not lost. The record is valid while the canceller
 * writes it: the waiter can only leave its registration under cancel_lk, before the record dies. A wait
 * made by a title's handler inside another wait registers over it, and its end puts the outer one back.
 * cancel_lk is only ever held with the raise deferred: a handler that ends its thread (cancel_close)
 * never finds it held by that same thread.
 * PTHREAD_CANCEL_MUTATION (test builds only, system/Makefile): 0 in every real build. 1: a pending
 * cancel is never acted on; 2: scePthreadCancel marks the target but does not wake it. */
#ifndef PTHREAD_CANCEL_MUTATION
#define PTHREAD_CANCEL_MUTATION 0
#endif
#define PS5_PTHREAD_CANCELED   ((void *)1)          /* PTHREAD_CANCELED, FreeBSD include/pthread.h */

__attribute__((noreturn)) void scePthreadExit(void *value);

static void cancel_record_init(struct ps5_thread *t)
{
	pthread_mutex_init(&t->cancel_lk, NULL);
	t->cancel_wait = NULL;
	t->cancel_watched = false;
	t->cancel_epoch = 0;
	t->cancel_pending = false;
	t->cancel_closed = false;
}

/* a cancel is pending and may still act; cancel_lk held */
static bool cancel_due_locked(const struct ps5_thread *t)
{
	if (PTHREAD_CANCEL_MUTATION == 1)
		return false;
	return t->cancel_pending && !t->cancel_closed;
}

static bool cancel_due(struct ps5_thread *t)
{
	ariel_defer_begin();
	pthread_mutex_lock(&t->cancel_lk);
	bool due = cancel_due_locked(t);
	pthread_mutex_unlock(&t->cancel_lk);
	ariel_defer_end();
	return due;
}

/* the thread went through begin, end or its exit's start; cancel_lk held */
static void cancel_moved(struct ps5_thread *t)
{
	__atomic_store_n(&t->cancel_epoch, t->cancel_epoch + 1, __ATOMIC_RELEASE);
	if (t->cancel_watched) {
		t->cancel_watched = false;
		ariel_futex_wake(&t->cancel_epoch, INT_MAX);
	}
}

/* the exiting mark: first thing in the exit work (FreeBSD _pthread_exit_mask sets no_cancel first) */
static void cancel_close(struct ps5_thread *t)
{
	pthread_mutex_lock(&t->cancel_lk);
	t->cancel_closed = true;
	t->cancel_wait = NULL;
	cancel_moved(t);
	pthread_mutex_unlock(&t->cancel_lk);
}

void ariel_cancel_exit(const char *point)
{
	struct ps5_thread *t = self_obj();
	printf("[thread] %p \"%s\" ends by cancellation in %s\n", (void *)t, t ? t->name : "", point);
	scePthreadExit(PS5_PTHREAD_CANCELED);
}

void ariel_cancel_check(const char *point)
{
	struct ps5_thread *t = self_obj();
	if (t && cancel_due(t))
		ariel_cancel_exit(point);
}

/* Called again while registered (a waiter that woke and waits once more), it re-checks: false keeps
 * the registration, true drops it. */
bool ariel_cancel_wait_begin(struct ariel_wait *w)
{
	struct ps5_thread *t = self_obj();
	if (!t)
		return false;
	pthread_mutex_lock(&t->cancel_lk);
	bool due = cancel_due_locked(t);
	if (due && t->cancel_wait == w) {
		t->cancel_wait = w->cancel_outer;
	} else if (!due && !t->cancel_closed && t->cancel_wait != w) {
		w->cancel_outer = t->cancel_wait;
		t->cancel_wait = w;
	}
	cancel_moved(t);
	pthread_mutex_unlock(&t->cancel_lk);
	return due;
}

bool ariel_cancel_wait_end(struct ariel_wait *w)
{
	struct ps5_thread *t = self_obj();
	if (!t)
		return false;
	pthread_mutex_lock(&t->cancel_lk);
	bool due = cancel_due_locked(t);
	if (t->cancel_wait == w) {
		t->cancel_wait = w->cancel_outer;
		if (due && t->cancel_wait)      /* the interrupted wait acts on it once the handler returns */
			__atomic_store_n(&t->cancel_wait->word, 1, __ATOMIC_RELEASE);
	}
	cancel_moved(t);
	pthread_mutex_unlock(&t->cancel_lk);
	return due;
}

/* scePthreadCancel's wake; cancel_lk held, the raise deferred except while it sleeps. Ends as soon as
 * the target is in no registered wait, or has called begin / end since (it woke and saw the pending
 * cancel), or began its exit work. A thread that cancels itself from a handler does not wait for
 * itself: its wait looks when the handler returns. */
static void cancel_wake(struct ps5_thread *t)
{
	uint32_t epoch = t->cancel_epoch;
	if (t->cancel_wait)
		ariel_wait_wake(t->cancel_wait);
	while (t != self_obj() && t->cancel_wait && t->cancel_epoch == epoch) {
		t->cancel_watched = true;
		pthread_mutex_unlock(&t->cancel_lk);
		int depth = ariel_defer_open();
		ariel_futex_wait(&t->cancel_epoch, epoch, CLOCK_MONOTONIC, NULL);
		ariel_defer_close(depth);
		pthread_mutex_lock(&t->cancel_lk);
	}
}

static void nap_abandon(struct ariel_wait *w) { (void)w; }

/* the POSIX sleeps (FreeBSD thr_syscalls.c __thr_nanosleep: a cancellation point around the whole
 * sleep, of any length): monotonic time, signals do not shorten it */
void ariel_cancel_sleep(uint64_t ns, const char *point)
{
	struct timespec dl;
	clock_gettime(CLOCK_MONOTONIC, &dl);
	dl.tv_sec += (time_t)(ns / 1000000000ull);
	dl.tv_nsec += (long)(ns % 1000000000ull);
	if (dl.tv_nsec >= 1000000000L)
		dl.tv_sec++, dl.tv_nsec -= 1000000000L;
	struct ps5_thread *t = self_obj();
	if (!t) {
		while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &dl, NULL) == EINTR)
			;
		return;
	}
	struct ariel_wait w;
	ariel_defer_begin();
	ariel_wait_enter(&w, NULL, nap_abandon);
	bool due;
	while (!(due = ariel_cancel_wait_begin(&w)))
		if (ariel_wait_sleep(&w, NULL, CLOCK_MONOTONIC, &dl) == ETIMEDOUT) {
			due = ariel_cancel_wait_end(&w);
			break;
		}
	ariel_wait_leave(&w);
	ariel_defer_end();
	if (due)
		ariel_cancel_exit(point);
}

/* PS5 mask -> Linux CPUs this process may use; false if the result is empty */
static bool map_mask(uint64_t mask, cpu_set_t *out)
{
	if (!g_usable_read) {
		CPU_ZERO(&g_usable);
		if (sched_getaffinity(0, sizeof g_usable, &g_usable))
			for (int i = 0; i < 64; i++)
				CPU_SET(i, &g_usable);
		g_usable_read = true;
	}
	CPU_ZERO(out);
	for (int i = 0; i < 64; i++)
		if ((mask >> i & 1) && CPU_ISSET(i, &g_usable))
			CPU_SET(i, out);
	return CPU_COUNT(out) > 0;
}

static void linux_name(struct ps5_thread *t)
{
	char n[16] = { 0 };     /* Linux keeps 15 bytes + NUL: a truncated copy */
	memcpy(n, t->name, sizeof n - 1);
	pthread_setname_np(t->host, n);
}

/* ================================ title TLS ================================ */

void ariel_title_tls_init(void)
{
	uint8_t *tp = __builtin_thread_pointer();
	const struct ariel_module *exe = &g_ariel.mods[1];
	uint8_t *dst = tp - g_ariel.title_tls_size;
	memset(dst, 0, g_ariel.title_tls_size);
	if (exe->tls_filesz)
		memcpy(dst, exe->tls_image, exe->tls_filesz);
}

void *ariel_tls_get_addr(const uint64_t *index)
{
	ARIEL_CALL_HOT("%p {%llu, %#llx}", (const void *)index, index ? (unsigned long long)index[0] : 0ull,
		       index ? (unsigned long long)index[1] : 0ull);
	char why[160];
	uint64_t id = index ? index[0] : 0, off = index ? index[1] : 0;
	if (id == 1)
		return (uint8_t *)__builtin_thread_pointer() - g_ariel.title_tls_size + off;
	const struct ariel_module *m = id >= 2 && id <= ariel_nmods() ? &g_ariel.mods[id] : NULL;
	struct ps5_thread *t = self_obj();
	if (!m || !m->tls_memsz || !t) {
		snprintf(why, sizeof why, "__tls_get_addr: module %llu %s\n", (unsigned long long)id,
			 !t ? "asked on a thread Ariel did not start" : "has no TLS block (module 0 or unknown)");
		ariel_stop(why);
	}
	if (!t->dtv[id]) {
		size_t align = m->tls_align > 16 ? m->tls_align : 16;
		size_t size = (m->tls_memsz + align - 1) / align * align;
		uint8_t *b = aligned_alloc(align, size);
		if (!b) {
			snprintf(why, sizeof why, "__tls_get_addr: no memory for module %llu's block\n", (unsigned long long)id);
			ariel_stop(why);
		}
		memset(b, 0, size);
		memcpy(b, m->tls_image, m->tls_filesz);
		t->dtv[id] = b;
	}
	return (uint8_t *)t->dtv[id] + off;
}

/* ================================ thread_local destructors ================================ */

int _sceLibcInternalThreadAtexit(void (*fn)(void *), void *obj, void *dso)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)fn, obj, dso);
	struct ps5_thread *t = self_obj();
	struct tls_dtor *d = malloc(sizeof *d);
	if (!t || !d) {
		free(d);
		printf("[warn] %s: %s; destructor not registered\n", __func__, t ? "no memory" : "no PS5 thread object");
		return -1;
	}
	d->fn = fn, d->obj = obj, d->dso = dso;
	d->next = t->dtors;
	t->dtors = d;
	return 0;
}

static void run_dtor_list(struct ps5_thread *t)
{
	struct tls_dtor *d;
	while (t && (d = t->dtors)) {
		t->dtors = d->next;
		void (*fn)(void *) = d->fn;
		void *obj = d->obj;
		free(d);
		if (fn)
			fn(obj);
	}
}

void _sceLibcInternalThreadDtors(void)
{
	ARIEL_CALL("");
	run_dtor_list(self_obj());
}

static unsigned module_of(const void *p)
{
	uintptr_t a = (uintptr_t)p;
	for (unsigned id = 1; id <= ariel_nmods(); id++) {
		const struct ariel_module *m = &g_ariel.mods[id];
		if (m->base && a >= (uintptr_t)m->base && a < (uintptr_t)m->base + m->span)
			return id;
	}
	return 0;
}

int _sceLibcInternalForceTlsDestructor(int handle)
{
	ARIEL_CALL("%d", handle);
	struct ps5_thread *t = self_obj();
	for (int pass = 0; t && pass < 4; pass++) {
		bool found = false;
		for (struct tls_dtor **pp = &t->dtors; *pp;) {
			struct tls_dtor *d = *pp;
			if (handle <= 0 || module_of(d->dso) != (unsigned)handle) {
				pp = &d->next;
				continue;
			}
			*pp = d->next;
			void (*fn)(void *) = d->fn;
			void *obj = d->obj, *dso = d->dso;
			free(d);
			/* called only if the dso word still points to itself (AnyPS5 Export.cpp:906-929) */
			if (fn && *(void *const *)dso == dso)
				fn(obj);
			found = true;
			pp = &t->dtors;         /* the destructor may have changed the list */
		}
		if (!found)
			break;
	}
	return 0;
}

int _sceKernelRtldThreadAtexitIncrement(const void *dso)
{
	ARIEL_CALL_HOT("%p", dso);
	return module_of(dso) ? 0 : -1;
}

int _sceKernelRtldThreadAtexitDecrement(const void *dso)
{
	ARIEL_CALL_HOT("%p", dso);
	return 0;
}

void ariel_pthread_cxa_finalize(void *arg)
{
	ARIEL_CALL("%p", arg);
	/* no-op: Ariel never unloads a module while the title runs */
}

/* ================================ attributes ================================ */

int scePthreadAttrInit(struct ps5_attr **slot)
{
	ARIEL_CALL_HOT("%p", (void *)slot);
	if (!slot)
		return sce(BSD_EINVAL);
	struct ps5_attr *a = calloc(1, sizeof *a);
	if (!a)
		return sce(BSD_ENOMEM);
	attr_defaults(a);
	held_lock(&g_reg);
	a->next = g_attrs;
	g_attrs = a;
	held_unlock(&g_reg);
	*slot = a;
	return 0;
}

int scePthreadAttrDestroy(struct ps5_attr **slot)
{
	ARIEL_CALL_HOT("%p", (void *)slot);
	struct ps5_attr *a = attr_of(slot);
	if (!a)
		return sce(BSD_EINVAL);
	held_lock(&g_reg);
	for (struct ps5_attr **pp = &g_attrs; *pp; pp = &(*pp)->next)
		if (*pp == a) {
			*pp = a->next;
			break;
		}
	held_unlock(&g_reg);
	free(a);
	*slot = NULL;
	return 0;
}

#define ATTR_OR_EINVAL(a, slot) \
	struct ps5_attr *a = attr_of(slot); \
	if (!a) \
		return sce(BSD_EINVAL)

int scePthreadAttrSetstacksize(struct ps5_attr **slot, size_t size)
{
	ARIEL_CALL_HOT("%p, %#zx", (void *)slot, size);
	ATTR_OR_EINVAL(a, slot);
	if (size < STACK_MIN)
		return sce(BSD_EINVAL);
	a->stacksize = size;
	return 0;
}

int scePthreadAttrSetdetachstate(struct ps5_attr **slot, int state)
{
	ARIEL_CALL_HOT("%p, %d", (void *)slot, state);
	ATTR_OR_EINVAL(a, slot);
	if (state != 0 && state != 1)
		return sce(BSD_EINVAL);
	a->detach = state;
	return 0;
}

int scePthreadAttrGetdetachstate(struct ps5_attr **slot, int *state)
{
	ARIEL_CALL_HOT("%p, %p", (void *)slot, (void *)state);
	ATTR_OR_EINVAL(a, slot);
	if (!state)
		return sce(BSD_EINVAL);
	*state = a->detach;
	return 0;
}

int scePthreadAttrSetinheritsched(struct ps5_attr **slot, int inherit)
{
	ARIEL_CALL_HOT("%p, %d", (void *)slot, inherit);
	ATTR_OR_EINVAL(a, slot);
	if (inherit != INHERIT_EXPLICIT && inherit != INHERIT_SCHED)
		return sce(BSD_EOPNOTSUPP);
	a->inherit = inherit;
	return 0;
}

/* solo scheduling: 0 off, 16 on, anything else EOPNOTSUPP (AnyPS5 P/src/Attr.cpp:227-235). The
 * value is recorded; what "solo" changes in the PS5's scheduler is not in the sources, and Ariel's
 * threads are host threads */
int scePthreadAttrSetsolosched(struct ps5_attr **slot, int solosched)
{
	ARIEL_CALL_HOT("%p, %d", (void *)slot, solosched);
	ATTR_OR_EINVAL(a, slot);
	if (solosched != 0 && solosched != 16)
		return sce(BSD_EOPNOTSUPP);
	a->solosched = solosched;
	return 0;
}

struct sched_param_ps5 { int prio; };

int scePthreadAttrSetschedparam(struct ps5_attr **slot, const struct sched_param_ps5 *p)
{
	ARIEL_CALL_HOT("%p, %d", (void *)slot, p ? p->prio : -1);
	ATTR_OR_EINVAL(a, slot);
	if (!p || p->prio < PRIO_MIN || p->prio > PRIO_MAX)
		return sce(BSD_EOPNOTSUPP);
	a->prio = p->prio;
	return 0;
}

int scePthreadAttrGetschedparam(struct ps5_attr **slot, struct sched_param_ps5 *p)
{
	ARIEL_CALL_HOT("%p, %p", (void *)slot, (void *)p);
	ATTR_OR_EINVAL(a, slot);
	if (!p)
		return sce(BSD_EINVAL);
	p->prio = a->prio;
	return 0;
}

int scePthreadAttrSetschedpolicy(struct ps5_attr **slot, int policy)
{
	ARIEL_CALL_HOT("%p, %d", (void *)slot, policy);
	ATTR_OR_EINVAL(a, slot);
	if (policy != POLICY_FIFO && policy != POLICY_RR)
		return sce(BSD_EOPNOTSUPP);
	a->policy = policy;
	return 0;
}

int scePthreadAttrSetaffinity(struct ps5_attr **slot, uint64_t mask)
{
	ARIEL_CALL_HOT("%p, %#llx", (void *)slot, (unsigned long long)mask);
	ATTR_OR_EINVAL(a, slot);
	a->mask = mask;
	a->mask_explicit = true;
	return 0;
}

int scePthreadAttrGetaffinity(struct ps5_attr **slot, uint64_t *mask)
{
	ARIEL_CALL_HOT("%p, %p", (void *)slot, (void *)mask);
	ATTR_OR_EINVAL(a, slot);
	if (!mask)
		return sce(BSD_EINVAL);
	*mask = a->mask;
	return 0;
}

/* the stack and guard getters (AnyPS5 P/src/Attr.cpp:111-116,149-153,182-192; Kyty
 * Pthread.cpp:992,1086-1132): the attribute's fields as set or as scePthreadAttrGet filled them;
 * the address is the stack's lowest byte, NULL until scePthreadAttrGet */
int scePthreadAttrGetstackaddr(struct ps5_attr **slot, void **addr)
{
	ARIEL_CALL_HOT("%p, %p", (void *)slot, (void *)addr);
	ATTR_OR_EINVAL(a, slot);
	if (!addr)
		return sce(BSD_EINVAL);
	*addr = a->stackaddr;
	return 0;
}

int scePthreadAttrGetstacksize(struct ps5_attr **slot, size_t *size)
{
	ARIEL_CALL_HOT("%p, %p", (void *)slot, (void *)size);
	ATTR_OR_EINVAL(a, slot);
	if (!size)
		return sce(BSD_EINVAL);
	*size = a->stacksize;
	return 0;
}

int scePthreadAttrGetstack(struct ps5_attr **slot, void **addr, size_t *size)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)slot, (void *)addr, (void *)size);
	ATTR_OR_EINVAL(a, slot);
	if (!addr || !size)
		return sce(BSD_EINVAL);
	*addr = a->stackaddr;
	*size = a->stacksize;
	return 0;
}

/* PTHREAD_TITLE_STACK_MUTATION 1 (test builds only): a thread on a title-supplied stack keeps the attribute's guard size */
#ifndef PTHREAD_TITLE_STACK_MUTATION
#define PTHREAD_TITLE_STACK_MUTATION 0
#endif

int scePthreadAttrGetguardsize(struct ps5_attr **slot, size_t *size)
{
	ARIEL_CALL_HOT("%p, %p", (void *)slot, (void *)size);
	ATTR_OR_EINVAL(a, slot);
	if (!size)
		return sce(BSD_EINVAL);
	*size = a->guardsize;
	return 0;
}

/* ---- lot hb2 (research/libkernel-spec/threads-hb2.md) ---- */

int scePthreadAttrGetinheritsched(struct ps5_attr **slot, int *inherit)
{
	ARIEL_CALL_HOT("%p, %p", (void *)slot, (void *)inherit);
	ATTR_OR_EINVAL(a, slot);
	if (!inherit)
		return sce(BSD_EINVAL);
	*inherit = a->inherit;
	return 0;
}

int scePthreadAttrGetschedpolicy(struct ps5_attr **slot, int *policy)
{
	ARIEL_CALL_HOT("%p, %p", (void *)slot, (void *)policy);
	ATTR_OR_EINVAL(a, slot);
	if (!policy)
		return sce(BSD_EINVAL);
	*policy = a->policy;
	return 0;
}

/* the contention scope (AnyPS5 P/Posix/Attr.cpp:87-91, 160-165): 0 process or 2 system, anything
 * else EINVAL; recorded only, every Ariel thread is a host thread (system scope) */
int scePthreadAttrGetscope(struct ps5_attr **slot, int *scope)
{
	ARIEL_CALL_HOT("%p, %p", (void *)slot, (void *)scope);
	ATTR_OR_EINVAL(a, slot);
	if (!scope)
		return sce(BSD_EINVAL);
	*scope = a->scope;
	return 0;
}

int scePthreadAttrSetscope(struct ps5_attr **slot, int scope)
{
	ARIEL_CALL_HOT("%p, %d", (void *)slot, scope);
	ATTR_OR_EINVAL(a, slot);
	if (scope != SCOPE_PROCESS && scope != SCOPE_SYSTEM)
		return sce(BSD_EINVAL);
	a->scope = scope;
	return 0;
}

/* the title's own stack (AnyPS5 P/src/Attr.cpp:237-242, P/Posix/Attr.cpp:174-177): a null address
 * or fewer than 16384 bytes EINVAL; the address (the lowest byte) and size are recorded and read
 * back by the getters; a thread created with it runs on that buffer (scePthreadCreate). FreeBSD
 * release/11.0.0 lib/libthr/thread/thr_attr.c:509-528 is the same call with a smaller minimum
 * (research/clean-room/title-i-libkernel.md section 1) */
int scePthreadAttrSetstack(struct ps5_attr **slot, void *addr, size_t size)
{
	ARIEL_CALL_HOT("%p, %p, %#zx", (void *)slot, addr, size);
	ATTR_OR_EINVAL(a, slot);
	if (!addr || size < STACK_MIN)
		return sce(BSD_EINVAL);
	a->stackaddr = addr;
	a->stacksize = size;
	a->stack_given = true;
	return 0;
}

int scePthreadAttrGet(struct ps5_thread *t, struct ps5_attr **slot)
{
	ARIEL_CALL_HOT("%p, %p", (void *)t, (void *)slot);
	if (!t)
		return sce(BSD_EINVAL);
	ATTR_OR_EINVAL(a, slot);
	if (!thread_live(t))
		return sce(BSD_ESRCH);
	held_lock(&t->lk);
	a->stackaddr = t->stackaddr;
	a->stacksize = t->stacksize;
	a->guardsize = t->guardsize;
	a->detach = t->detached;
	a->prio = t->prio;
	a->policy = t->policy;
	a->inherit = t->inherit;
	a->mask = t->mask;
	a->mask_explicit = true;
	a->stack_given = false;         /* a report of the thread's stack, not a stack to reuse */
	held_unlock(&t->lk);
	return 0;
}

/* ================================ threads ================================ */

/* the exit work, on the thread's own stack (the title's code runs in it) */
static void thread_exit_work(struct ps5_thread *t, void *retval)
{
	struct ariel_thread *me = ariel_thread();
	ariel_defer_begin();
	cancel_close(t);                /* from here no cancel acts, in the destructors neither */
	while (me->waiting) {           /* the waits a title's handler left for good (process.h, "Waits") */
		struct ariel_wait *w = me->waiting;
		me->waiting = w->outer;
		if (ARIEL_WAIT_MUTATION != 2)
			w->abandon(w);
	}
	ariel_defer_end();
	if (g_ariel.thread_dtors)
		((void (*)(void))g_ariel.thread_dtors)();
	run_dtor_list(t);
	ariel_keys_run_destructors();
	t->retval = retval;             /* read by joiners only after the publication below */
}

/* the return value published and joiners woken: only once the thread is off a title-supplied
 * stack, since a joiner may free that memory as soon as the join returns */
static void thread_publish(struct ps5_thread *t)
{
	held_lock(&t->lk);
	t->state = T_FINISHED;
	if (t->joiner)
		ariel_wait_wake(t->joiner);
	held_unlock(&t->lk);
	for (unsigned id = 2; id <= ARIEL_MAX_MODULES; id++) {
		free(t->dtv[id]);
		t->dtv[id] = NULL;
	}
}

/* the entry and the exit work; scePthreadExit jumps back here, on the same stack */
static void thread_body(void *p)
{
	struct ps5_thread *t = p;
	if (!__builtin_setjmp(t->exit_point))
		thread_exit_work(t, t->entry(t->arg));
}

/* ariel_call_on_stack(fn, arg, top): fn(arg) with rsp at top (rounded down to 16 bytes), then
 * back on the caller's stack. rbp holds the caller's rsp across the call (callee-saved, so fn and
 * the title's code keep it); the unwind information says so, so a walk from fn's frames continues
 * into the caller as it does on a thread without a title stack. x86-64 System V. */
void ariel_call_on_stack(void (*fn)(void *), void *arg, void *top);
__asm__(
	".pushsection .text\n"
	".globl ariel_call_on_stack\n"
	".type ariel_call_on_stack, @function\n"
	"ariel_call_on_stack:\n"
	"	.cfi_startproc\n"
	"	pushq %rbp\n"
	"	.cfi_def_cfa_offset 16\n"
	"	.cfi_offset %rbp, -16\n"
	"	movq %rsp, %rbp\n"
	"	.cfi_def_cfa_register %rbp\n"
	"	andq $-16, %rdx\n"
	"	movq %rdx, %rsp\n"
	"	movq %rdi, %rax\n"
	"	movq %rsi, %rdi\n"
	"	callq *%rax\n"
	"	movq %rbp, %rsp\n"
	"	popq %rbp\n"
	"	.cfi_def_cfa %rsp, 8\n"
	"	ret\n"
	"	.cfi_endproc\n"
	".size ariel_call_on_stack, .-ariel_call_on_stack\n"
	".popsection\n");

static void *thread_start(void *p)
{
	struct ps5_thread *t = p;
	/* the creator holds lk until the handle and the host id are published */
	held_lock(&t->lk);
	held_unlock(&t->lk);
	ariel_thread()->self = t;
	t->ltid = (int)gettid();
	ariel_thread()->errno_bsd = 0;
	memcpy(ariel_thread()->sigmask, t->sigmask, sizeof t->sigmask);
	if ((uint8_t *)ariel_thread() + ARIEL_TLS_BLOCK != (uint8_t *)__builtin_thread_pointer())
		ariel_stop("thread start: the loader's TLS block does not end at the thread pointer\n");
	ariel_title_tls_init();
	const uint16_t cw = X87_CW;
	__asm__ volatile("fldcw %0" : : "m"(cw));
	/* the stack the title is told about: its own buffer, or its own size below this frame */
	if (!t->title_stack) {
		uintptr_t top = (uintptr_t)__builtin_frame_address(0) & ~(uintptr_t)0xF;
		t->stackaddr = (void *)(top - t->stacksize);
	}
	linux_name(t);
	/* the fault report's stack (process.h): a title thread's overflow is reported by name (C4) */
	void *alt = ariel_altstack_on();
	if (!alt)
		printf("[warn] thread \"%s\": no alternate stack; an overflow here ends without a report\n",
		       t->name);
	if (t->title_stack)
		ariel_call_on_stack(thread_body, t, (uint8_t *)t->stackaddr + t->stacksize);
	else
		thread_body(t);
	thread_publish(t);
	ariel_altstack_off(alt);
	return NULL;
}

int scePthreadCreate(struct ps5_thread **out, struct ps5_attr **attr, void *(*entry)(void *), void *arg,
		     const char *name)
{
	ARIEL_CALL("%p, %p, %p, %p, \"%s\"", (void *)out, (void *)attr, (void *)entry, arg, name ? name : "");
	if (name && strlen(name) >= NAME_BYTES) {
		if (out)
			*out = NULL;
		return sce(BSD_ENAMETOOLONG);
	}
	if (!out || !entry) {
		printf("[warn] %s: a null %s (it crashed the console, AnyPS5 note); EINVAL\n", __func__,
		       out ? "entry" : "handle pointer");
		return sce(BSD_EINVAL);
	}
	struct ps5_attr def, *a = &def;
	attr_defaults(&def);
	if (attr && *attr && !(a = attr_of(attr)))
		return sce(BSD_EINVAL);
	struct ps5_thread *self = self_obj();
	struct ps5_thread *t = calloc(1, sizeof *t);
	if (!t)
		return sce(BSD_ENOMEM);
	snprintf(t->name, sizeof t->name, "%s", name ? name : "");
	t->tid = atomic_fetch_add(&g_next_tid, 1);
	memcpy(t->sigmask, ariel_thread()->sigmask, sizeof t->sigmask);
	t->inherit = a->inherit;
	t->prio = a->inherit == INHERIT_SCHED && self ? self->prio : a->prio;
	t->policy = a->inherit == INHERIT_SCHED && self ? self->policy : a->policy;
	t->mask = a->mask_explicit || !self ? a->mask : self->mask;
	t->stacksize = a->stacksize;
	t->guardsize = a->guardsize;
	if (a->stack_given) {           /* the title's buffer, no guard page (FreeBSD's THR_STACK_USER) */
		t->title_stack = true;
		t->stackaddr = a->stackaddr;
		if (PTHREAD_TITLE_STACK_MUTATION != 1)
			t->guardsize = 0;
	}
	t->detached = a->detach;
	t->entry = entry;
	t->arg = arg;
	t->state = T_RUNNING;
	pthread_mutex_init(&t->lk, NULL);
	cancel_record_init(t);

	pthread_attr_t pa;
	pthread_attr_init(&pa);
	long page = sysconf(_SC_PAGESIZE);
	size_t ss = (t->stacksize + (size_t)page - 1) / (size_t)page * (size_t)page;
	if (t->title_stack)
		ss = 0;                 /* the host stack carries only the start routine and the TLS */
	pthread_attr_setstacksize(&pa, ss + ARIEL_STACK_MARGIN + TLS_RESERVE);
	pthread_attr_setdetachstate(&pa, t->detached ? PTHREAD_CREATE_DETACHED : PTHREAD_CREATE_JOINABLE);
	cpu_set_t cpus;
	if (map_mask(t->mask, &cpus))
		pthread_attr_setaffinity_np(&pa, sizeof cpus, &cpus);
	else
		printf("[warn] %s: mask %#llx has no CPU this process may use; not applied\n", __func__,
		       (unsigned long long)t->mask);

	held_lock(&g_reg);
	t->next = g_threads;
	g_threads = t;
	held_unlock(&g_reg);
	*out = t;
	held_lock(&t->lk);
	int e = pthread_create(&t->host, &pa, thread_start, t);
	held_unlock(&t->lk);
	pthread_attr_destroy(&pa);
	if (e) {
		held_lock(&g_reg);
		for (struct ps5_thread **pp = &g_threads; *pp; pp = &(*pp)->next)
			if (*pp == t) {
				*pp = t->next;
				break;
			}
		held_unlock(&g_reg);
		free(t);
		*out = NULL;
		printf("[thread] \"%s\": pthread_create failed (Linux errno %d)\n", name ? name : "", e);
		return sce(e == EAGAIN ? BSD_EAGAIN : e == ENOMEM ? BSD_ENOMEM : e == EPERM ? 1 : BSD_EINVAL);
	}
	printf("[thread] %p \"%s\" created: entry %p, prio %d policy %d (recorded), mask %#llx, stack %#zx%s, %s\n",
	       (void *)t, t->name, (void *)entry, t->prio, t->policy, (unsigned long long)t->mask, t->stacksize,
	       t->title_stack ? " (the title's own)" : "", t->detached ? "detached" : "joinable");
	return 0;
}

int ariel_threads_init_main(void)
{
	struct ps5_thread *t = calloc(1, sizeof *t);
	if (!t)
		return -1;
	snprintf(t->name, sizeof t->name, "main");      /* Ariel's choice; the PS5's is not in the sources */
	t->tid = atomic_fetch_add(&g_next_tid, 1);
	t->prio = PRIO_DEFAULT;
	t->policy = POLICY_FIFO;
	t->inherit = INHERIT_SCHED;
	t->mask = CPUMASK_AVAILABLE;
	t->guardsize = GUARD_DEFAULT;
	t->host = pthread_self();
	t->is_main = true;
	t->state = T_RUNNING;
	pthread_mutex_init(&t->lk, NULL);
	cancel_record_init(t);
	pthread_attr_t pa;
	if (!pthread_getattr_np(pthread_self(), &pa)) {
		pthread_attr_getstack(&pa, &t->stackaddr, &t->stacksize);
		pthread_attr_destroy(&pa);
	}
	held_lock(&g_reg);
	t->next = g_threads;
	g_threads = t;
	held_unlock(&g_reg);
	ariel_thread()->self = t;
	t->ltid = (int)gettid();
	if (!ariel_altstack_on())       /* kept to the run's end; the fault report's stack (C4) */
		printf("[warn] main thread: no alternate stack; an overflow ends without a report\n");
	return 0;
}

/* the calling thread's PS5 name, NULL on a thread the title did not create; read by the fault
 * report (trap.c), so no lock: the name is a fixed array, a rename racing it at worst mixes two
 * names */
const char *ariel_thread_name(void)
{
	struct ps5_thread *t = ariel_thread()->self;
	return t ? t->name : NULL;
}

/* ariel-run's thread samples: each running thread's name, Linux id, host handle and stack, under
 * the registry's lock (the callback must not create or end threads) */
void ariel_threads_each(void (*cb)(void *arg, const char *name, int ltid, pthread_t host, uintptr_t stack_lo,
				   uintptr_t stack_hi), void *arg)
{
	held_lock(&g_reg);
	for (struct ps5_thread *t = g_threads; t; t = t->next)
		if (t->state == T_RUNNING && t->ltid)
			cb(arg, t->is_main ? "(main)" : t->name, t->ltid, t->host, (uintptr_t)t->stackaddr,
			   (uintptr_t)t->stackaddr + t->stacksize);
	held_unlock(&g_reg);
}

/* trap.c (fix A, research/teardown-freeze.md): the GPU buffers already handed over carried out
 * before the exit, at most 3 s; weak: this file's tests do not link trap.c */
void ariel_stop_settle(void) __attribute__((weak));

void scePthreadExit(void *value)
{
	ARIEL_CALL("%p", value);
	struct ps5_thread *t = self_obj();
	if (!t || t->is_main) {
		/* open: what scePthreadExit on the main thread does on the PS5 */
		printf("[exit] scePthreadExit(%p) on the %s; the run ends here\n", value,
		       t ? "main thread" : "a thread Ariel did not start");
		fflush(stdout);
		if (ariel_stop_settle)
			ariel_stop_settle();
		_exit(0);
	}
	thread_exit_work(t, value);
	/* the compiler's own jump, not longjmp: glibc's runs the clean-up of every wait it leaves, and that
	 * of a glibc condition wait (a title's handler can exit inside one of a library whose waits are not
	 * process.h's) takes the wait's lock again, which a thread that ends would then hold for good
	 * (measured, glibc 2.43) */
	__builtin_longjmp(t->exit_point, 1);
}

/* research/clean-room/pthread.md 3.3, the order of FreeBSD thr_join.c join_common: every error is
 * answered before the cancellation point, so a join that fails never acts on a cancel. A cancel
 * acted on while waiting, or a title's handler that ends the joiner there, leaves t joinable by anyone
 * (FreeBSD's backout_join). A cancel that arrives when t has already finished does not stop the join;
 * it stays pending for the next point. */
static void join_abandon(struct ariel_wait *w)
{
	struct ps5_thread *t = w->obj;
	held_lock(&t->lk);
	t->joining = false;
	t->joiner = NULL;
	held_unlock(&t->lk);
}

/* 0, a FreeBSD errno, or -1: act on a cancel */
static int join_wait(struct ps5_thread *t, void **rv)
{
	if (!thread_known(t))
		return BSD_ESRCH;
	if (t == self_obj())
		return BSD_EDEADLK;
	held_lock(&t->lk);
	int e = t->detached ? BSD_EINVAL : t->joined ? BSD_ESRCH : t->joining ? BSD_EOPNOTSUPP : 0;
	if (e) {
		held_unlock(&t->lk);
		return e;
	}
	struct ariel_wait w;
	ariel_wait_enter(&w, t, join_abandon);
	t->joining = true;
	t->joiner = &w;
	bool cancelled = ariel_cancel_wait_begin(&w);
	while (!cancelled && t->state != T_FINISHED) {
		ariel_wait_sleep(&w, &t->lk, CLOCK_MONOTONIC, NULL);
		if (t->state != T_FINISHED)
			cancelled = ariel_cancel_wait_begin(&w);
	}
	if (!cancelled)
		ariel_cancel_wait_end(&w);
	t->joining = false;
	t->joiner = NULL;
	t->joined = !cancelled;
	*rv = t->retval;
	held_unlock(&t->lk);
	ariel_wait_leave(&w);
	return cancelled ? -1 : 0;
}

int scePthreadJoin(struct ps5_thread *t, void **value)
{
	ARIEL_CALL("%p, %p", (void *)t, (void *)value);
	if (!t)
		return sce(BSD_EINVAL);
	void *rv = NULL;
	ariel_defer_begin();
	int e = join_wait(t, &rv);
	ariel_defer_end();
	if (e < 0)
		ariel_cancel_exit("scePthreadJoin");
	if (e)
		return sce(e);
	/* the host thread's own end, a moment away. Not deferred: that thread can be in a title's handler,
	 * stopped until this one is stopped too. A handler that ends this thread here leaves t joined, as it
	 * is, and the host thread's small record unclaimed */
	if (!t->is_main)
		pthread_join(t->host, NULL);
	if (value)
		*value = rv;
	return 0;
}

int scePthreadDetach(struct ps5_thread *t)
{
	ARIEL_CALL("%p", (void *)t);
	if (!t)
		return sce(BSD_EINVAL);
	if (!thread_known(t))
		return sce(BSD_ESRCH);
	held_lock(&t->lk);
	int e = t->joined ? BSD_ESRCH : t->detached || t->joining ? BSD_EINVAL : 0;
	if (!e)
		t->detached = true;
	held_unlock(&t->lk);
	if (!e && !t->is_main)
		pthread_detach(t->host);
	return sce(e);
}

/* research/clean-room/pthread.md 3.4 (FreeBSD thr_cancel.c _pthread_cancel): EINVAL for NULL, ESRCH
 * for a handle Ariel did not make and for a thread FreeBSD would have reclaimed (joined, or detached
 * and finished); otherwise 0. The cancel is recorded on a thread that has not begun its exit work
 * (a finished or exiting thread: no effect) and a target blocked in a registered wait is woken.
 * Returns without waiting for the target to end. */
int scePthreadCancel(struct ps5_thread *t)
{
	ARIEL_CALL("%p", (void *)t);
	if (!t)
		return sce(BSD_EINVAL);
	if (!thread_known(t))
		return sce(BSD_ESRCH);
	held_lock(&t->lk);
	bool reclaimed = t->joined || (t->detached && t->state == T_FINISHED);
	bool finished = t->state == T_FINISHED;
	held_unlock(&t->lk);
	if (reclaimed)
		return sce(BSD_ESRCH);
	ariel_defer_begin();
	pthread_mutex_lock(&t->cancel_lk);
	bool recorded = !t->cancel_closed;
	t->cancel_pending |= recorded;
	pthread_mutex_unlock(&t->cancel_lk);
	ariel_defer_end();
	printf("[thread] cancel %p \"%s\": pending (%s)\n", (void *)t, t->name,
	       recorded ? "running" : finished ? "finished, no effect" : "exiting, no effect");
	if (recorded && PTHREAD_CANCEL_MUTATION != 2) {
		ariel_defer_begin();
		pthread_mutex_lock(&t->cancel_lk);
		cancel_wake(t);
		pthread_mutex_unlock(&t->cancel_lk);
		ariel_defer_end();
	}
	return 0;
}

struct ps5_thread *scePthreadSelf(void)
{
	ARIEL_CALL_HOT("");
	return self_obj();
}

int scePthreadEqual(struct ps5_thread *a, struct ps5_thread *b)
{
	ARIEL_CALL_HOT("%p, %p", (void *)a, (void *)b);
	return a == b;
}

int scePthreadGetname(struct ps5_thread *t, char *name)
{
	ARIEL_CALL("%p, %p", (void *)t, (void *)name);
	if (!t || !name)
		return sce(BSD_EINVAL);
	if (!thread_known(t))
		return sce(BSD_ESRCH);
	held_lock(&t->lk);
	memcpy(name, t->name, NAME_BYTES);
	held_unlock(&t->lk);
	return 0;
}

int scePthreadRename(struct ps5_thread *t, const char *name)
{
	ARIEL_CALL("%p, \"%s\"", (void *)t, name ? name : "(null)");
	if (!t || !name)
		return sce(BSD_EINVAL);
	if (!thread_known(t))
		return sce(BSD_ESRCH);
	if (strlen(name) >= NAME_BYTES)
		return sce(BSD_ENAMETOOLONG);   /* as creation (open for the sce form) */
	held_lock(&t->lk);
	snprintf(t->name, sizeof t->name, "%s", name);
	bool running = t->state == T_RUNNING;
	held_unlock(&t->lk);
	if (running)
		linux_name(t);
	return 0;
}

int scePthreadGetschedparam(struct ps5_thread *t, int *policy, struct sched_param_ps5 *p)
{
	ARIEL_CALL("%p, %p, %p", (void *)t, (void *)policy, (void *)p);
	if (!t || !policy || !p)
		return sce(BSD_EINVAL);
	if (!thread_live(t))
		return sce(BSD_ESRCH);
	*policy = t->policy;
	p->prio = t->prio;
	return 0;
}

int scePthreadSetprio(struct ps5_thread *t, int prio)
{
	ARIEL_CALL("%p, %d", (void *)t, prio);
	if (!t)
		return sce(BSD_EINVAL);
	if (!thread_live(t))
		return sce(BSD_ESRCH);
	if (!prio_ok_set(prio)) {
		ariel_thread()->errno_bsd = BSD_EINVAL;
		return sce(BSD_EINVAL);
	}
	t->prio = prio;
	return 0;
}

int scePthreadSetschedparam(struct ps5_thread *t, int policy, const struct sched_param_ps5 *p)
{
	ARIEL_CALL("%p, %d, %d", (void *)t, policy, p ? p->prio : -1);
	if (!p || (policy != POLICY_FIFO && policy != POLICY_RR) || !prio_ok_set(p->prio))
		return sce(BSD_EINVAL);
	if (!t)
		return sce(BSD_EINVAL);
	if (!thread_live(t))
		return sce(BSD_ESRCH);
	t->policy = policy;
	t->prio = p->prio;
	return 0;
}

int scePthreadSetaffinity(struct ps5_thread *t, uint64_t mask)
{
	ARIEL_CALL("%p, %#llx", (void *)t, (unsigned long long)mask);
	if (!t || !mask)
		return sce(BSD_EINVAL);
	if (!thread_live(t))
		return sce(BSD_ESRCH);
	cpu_set_t cpus;
	if (!map_mask(mask, &cpus)) {
		printf("[warn] %s: mask %#llx has no CPU this process may use; the old mask stays\n", __func__,
		       (unsigned long long)mask);
		return 0;
	}
	t->mask = mask;
	pthread_setaffinity_np(t->host, sizeof cpus, &cpus);
	return 0;
}

/* sceKernelRaiseException's delivery (kernel_exception.c): the host signal to a live thread's glibc
 * thread, under its lock so it cannot finish in between (AnyPS5 Exception.cpp:1316-1323 holds the
 * join mutex the same way). 0, or -1 for a thread Ariel does not know or that has finished. */
int ariel_thread_kill(struct ps5_thread *t, int hostsig)
{
	if (!t || !thread_known(t))
		return -1;
	held_lock(&t->lk);
	int r = t->state == T_RUNNING && !t->joined ? pthread_kill(t->host, hostsig) : -1;
	held_unlock(&t->lk);
	return r ? -1 : 0;
}

/* sceKernelIsStack(addr, &start, &end) (AnyPS5 6c1efc7 DirectMemory/Export.cpp:507-519): an address
 * inside a live thread's stack gives that stack's lowest and one-past-highest addresses (the stack
 * as scePthreadAttrGet reports it); a mapped address that is no stack gives 0 and 0; an unmapped one
 * is EACCES. Either output may be null. Mapped = msync accepts its page (ENOMEM marks a hole). */
int sceKernelIsStack(void *addr, void **start, void **end)
{
	ARIEL_CALL_HOT("%p, %p, %p", addr, (void *)start, (void *)end);
	uintptr_t a = (uintptr_t)addr, lo = 0, hi = 0;
	held_lock(&g_reg);
	for (struct ps5_thread *t = g_threads; t; t = t->next) {
		uintptr_t s = (uintptr_t)t->stackaddr;
		if (s && t->state == T_RUNNING && a >= s && a - s < t->stacksize) {
			lo = s;
			hi = s + t->stacksize;
			break;
		}
	}
	held_unlock(&g_reg);
	if (!lo) {
		long page = sysconf(_SC_PAGESIZE);
		if (msync((void *)(a & ~(uintptr_t)(page - 1)), 1, MS_ASYNC) && errno == ENOMEM)
			return (int)0x8002000Du;        /* EACCES */
	}
	if (start)
		*start = (void *)lo;
	if (end)
		*end = (void *)hi;
	return 0;
}

/* the calling thread's id (AnyPS5 P/src/Thread.cpp:1496-1498: the thread object's id) */
int scePthreadGetthreadid(void)
{
	ARIEL_CALL_HOT("");
	struct ps5_thread *t = self_obj();
	return t ? t->tid : -1;
}

void scePthreadYield(void)
{
	ARIEL_CALL_HOT("");
	sched_yield();
}

/* ================================ POSIX names (libScePosix) ================================ */

int ariel_pthread_create(struct ps5_thread **out, struct ps5_attr **attr, void *(*entry)(void *), void *arg)
{
	return scePthreadCreate(out, attr, entry, arg, NULL) & 0xFFFF;
}

int ariel_pthread_join(struct ps5_thread *t, void **value)
{
	return scePthreadJoin(t, value) & 0xFFFF;
}

int ariel_pthread_detach(struct ps5_thread *t)
{
	return scePthreadDetach(t) & 0xFFFF;
}

/* the named create, exit and the schedule pair: the sce call with its result as the bare errno
 * (AnyPS5 P/Posix/Thread.cpp:235-244, 262-265, 499-502; Common.hpp:19-21) */
int ariel_pthread_create_name_np(struct ps5_thread **out, struct ps5_attr **attr, void *(*entry)(void *),
				 void *arg, const char *name)
{
	return scePthreadCreate(out, attr, entry, arg, name) & 0xFFFF;
}

void ariel_pthread_exit(void *value)
{
	scePthreadExit(value);
}

int ariel_pthread_getschedparam(struct ps5_thread *t, int *policy, struct sched_param_ps5 *p)
{
	return scePthreadGetschedparam(t, policy, p) & 0xFFFF;
}

int ariel_pthread_setschedparam(struct ps5_thread *t, int policy, const struct sched_param_ps5 *p)
{
	return scePthreadSetschedparam(t, policy, p) & 0xFFFF;
}

int ariel_pthread_attr_setsolosched_np(struct ps5_attr **slot, int solosched)
{
	return scePthreadAttrSetsolosched(slot, solosched) & 0xFFFF;
}

/* the thread's affinity mask as set (AnyPS5 P/src/Thread.cpp:1469-1475): EINVAL for a null
 * argument, ESRCH for a thread that is gone */
int scePthreadGetaffinity(struct ps5_thread *t, uint64_t *mask)
{
	ARIEL_CALL("%p, %p", (void *)t, (void *)mask);
	if (!t || !mask)
		return sce(BSD_EINVAL);
	if (!thread_live(t))
		return sce(BSD_ESRCH);
	*mask = t->mask;
	return 0;
}

/* the POSIX attribute calls share the sce object and checks (AnyPS5 P/Posix/Attr.cpp:17-20,98-101,144-147
 * map the sce result to the bare errno) */
int ariel_pthread_attr_init(struct ps5_attr **slot)
{
	return scePthreadAttrInit(slot) & 0xFFFF;
}

int ariel_pthread_attr_destroy(struct ps5_attr **slot)
{
	return scePthreadAttrDestroy(slot) & 0xFFFF;
}

int ariel_pthread_attr_setstacksize(struct ps5_attr **slot, size_t size)
{
	return scePthreadAttrSetstacksize(slot, size) & 0xFFFF;
}

struct ps5_thread *ariel_pthread_self(void)
{
	return scePthreadSelf();
}

/* ---- batch 3 (research/libkernel-spec/batch3.md) ---- */

/* pthread_attr_setdetachstate (AnyPS5 P/Posix/Attr.cpp:101-105): the sce call's checks, the bare
 * errno */
int ariel_pthread_attr_setdetachstate(struct ps5_attr **slot, int state)
{
	return scePthreadAttrSetdetachstate(slot, state) & 0xFFFF;
}

/* pthread_set_name_np(t, name) (P/Posix/Thread.cpp:452-455): scePthreadRename with "" for a null
 * name; returns nothing, so its errors are dropped */
void ariel_pthread_set_name_np(struct ps5_thread *t, const char *name)
{
	scePthreadRename(t, name ? name : "");
}

/* pthread_getcpuclockid(t, *id) (P/Posix/Thread.cpp:469-475, Pthread.hpp:100): a null thread
 * EINVAL, a null output EFAULT; the id is FreeBSD's CPU-clock form, bit 31 | the thread's number.
 * AnyPS5 numbers its threads from its own counter; Ariel uses the thread id scePthreadGetthreadid
 * gives, so clock_gettime (kernel_time.c) finds the thread back by it */
#define CPU_CLOCK_BIT 0x80000000u
int ariel_pthread_getcpuclockid(struct ps5_thread *t, int *id)
{
	ARIEL_CALL("%p, %p", (void *)t, (void *)id);
	if (!t)
		return BSD_EINVAL;
	if (!id)
		return 14;      /* EFAULT */
	*id = (int)(CPU_CLOCK_BIT | (uint32_t)t->tid);
	return 0;
}

/* for clock_gettime: the Linux CPU clock of the running thread whose id is tid; -1 if none */
int ariel_thread_cpu_clock(int tid, clockid_t *out)
{
	int r = -1;
	held_lock(&g_reg);
	for (struct ps5_thread *t = g_threads; t; t = t->next)
		if (t->tid == tid && t->state == T_RUNNING) {
			r = pthread_getcpuclockid(t->host, out) ? -1 : 0;
			break;
		}
	held_unlock(&g_reg);
	return r;
}

int ariel_pthread_equal(struct ps5_thread *a, struct ps5_thread *b)
{
	return a == b;
}

int ariel_sched_yield(void)
{
	ARIEL_CALL_HOT("");
	sched_yield();
	return 0;
}

/* ---- lot hb2 (research/libkernel-spec/threads-hb2.md): the POSIX names. Each is the sce call
 * with its result as the bare errno (AnyPS5 P/Posix/Attr.cpp:56-180, Common.hpp:19-21); the
 * checks are the same (LoadAttribute: a null or unknown attribute EINVAL; a null output EINVAL) */
int ariel_pthread_attr_getdetachstate(struct ps5_attr **s, int *v)
{ return scePthreadAttrGetdetachstate(s, v) & 0xFFFF; }
int ariel_pthread_attr_getinheritsched(struct ps5_attr **s, int *v)
{ return scePthreadAttrGetinheritsched(s, v) & 0xFFFF; }
int ariel_pthread_attr_getschedparam(struct ps5_attr **s, struct sched_param_ps5 *p)
{ return scePthreadAttrGetschedparam(s, p) & 0xFFFF; }
int ariel_pthread_attr_getschedpolicy(struct ps5_attr **s, int *v)
{ return scePthreadAttrGetschedpolicy(s, v) & 0xFFFF; }
int ariel_pthread_attr_getscope(struct ps5_attr **s, int *v)
{ return scePthreadAttrGetscope(s, v) & 0xFFFF; }
int ariel_pthread_attr_getstackaddr(struct ps5_attr **s, void **v)
{ return scePthreadAttrGetstackaddr(s, v) & 0xFFFF; }
int ariel_pthread_attr_getstacksize(struct ps5_attr **s, size_t *v)
{ return scePthreadAttrGetstacksize(s, v) & 0xFFFF; }
int ariel_pthread_attr_setinheritsched(struct ps5_attr **s, int v)
{ return scePthreadAttrSetinheritsched(s, v) & 0xFFFF; }
/* the POSIX policy and priority setters have their own checks (Attr.cpp:142-160): the policy
 * 1..3 (2, FreeBSD's SCHED_OTHER, accepted, unlike scePthreadAttrSetschedpolicy), the priority
 * range 256..767 only under FIFO (1) or RR (3), a null parameter ENOTSUP */
int ariel_pthread_attr_setschedparam(struct ps5_attr **slot, const struct sched_param_ps5 *p)
{
	ARIEL_CALL_HOT("%p, %d", (void *)slot, p ? p->prio : -1);
	struct ps5_attr *a = attr_of(slot);
	if (!a)
		return BSD_EINVAL;
	if (!p)
		return BSD_EOPNOTSUPP;
	if ((a->policy == POLICY_FIFO || a->policy == POLICY_RR) && (p->prio < PRIO_MIN || p->prio > PRIO_MAX))
		return BSD_EOPNOTSUPP;
	a->prio = p->prio;
	return 0;
}

int ariel_pthread_attr_setschedpolicy(struct ps5_attr **slot, int policy)
{
	ARIEL_CALL_HOT("%p, %d", (void *)slot, policy);
	struct ps5_attr *a = attr_of(slot);
	if (!a)
		return BSD_EINVAL;
	if (policy < POLICY_FIFO || policy > POLICY_RR)
		return BSD_EOPNOTSUPP;
	a->policy = policy;
	return 0;
}
int ariel_pthread_attr_setscope(struct ps5_attr **s, int v)
{ return scePthreadAttrSetscope(s, v) & 0xFFFF; }
int ariel_pthread_attr_setstack(struct ps5_attr **s, void *addr, size_t size)
{ return scePthreadAttrSetstack(s, addr, size) & 0xFFFF; }

/* sched_get_priority_min / _max (AnyPS5 System/src/Process.cpp:253-255, 993-1007): 256 and 767 for
 * policy 1 (FIFO) or 3 (RR); any other policy -1 with errno EINVAL */
int ariel_sched_get_priority_min(int policy)
{
	ARIEL_CALL_HOT("%d", policy);
	if (policy != POLICY_FIFO && policy != POLICY_RR) {
		ariel_thread()->errno_bsd = BSD_EINVAL;
		return -1;
	}
	return PRIO_MIN;
}

int ariel_sched_get_priority_max(int policy)
{
	ARIEL_CALL_HOT("%d", policy);
	if (policy != POLICY_FIFO && policy != POLICY_RR) {
		ariel_thread()->errno_bsd = BSD_EINVAL;
		return -1;
	}
	return PRIO_MAX;
}

/* pthread_setcanceltype (AnyPS5 P/src/Thread.cpp:1604-1615, P/Posix/Thread.cpp:497-499;
 * Cancel.hpp:11-12: 0 deferred, 2 asynchronous): any other type EINVAL; the old type written when
 * asked; the type kept per thread (struct ariel_thread, 0 at start). The type is recorded and
 * changes nothing: AnyPS5 has no asynchronous interruption, a cancel is acted on only at the
 * cancellation points (threads-cancel.md, open question 2) */
#define CANCEL_DEFERRED     0
#define CANCEL_ASYNCHRONOUS 2
int ariel_pthread_setcanceltype(int type, int *old_type)
{
	ARIEL_CALL_HOT("%d, %p", type, (void *)old_type);
	if (type != CANCEL_DEFERRED && type != CANCEL_ASYNCHRONOUS)
		return BSD_EINVAL;
	struct ariel_thread *at = ariel_thread();
	if (old_type)
		*old_type = at->cancel_type;
	at->cancel_type = type;
	return 0;
}
