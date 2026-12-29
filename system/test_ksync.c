// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/kernel_sync.c (event flags, semaphores) against
 * research/clean-room/kernel_sync.md (sections 2-5 and its decisions of 2026-12-20; each
 * expectation names what it checks). pthread_thread.c is linked for the PS5 threads the
 * priority-ordered waits need. `test_ksync exit`: only the exception handler that ends its thread
 * inside a wait (scePthreadExit from the handler), stays there or waits itself, for every wait of
 * process.h's ("Waits"; the libraries are linked for it), which the ARIEL_WAIT_MUTATION controls run;
 * `test_ksync exit <name> [case]`: one object (g_kind[].id) or one of the other parts (g_part[]) alone,
 * and of it one case (the names given to only_case) alone.
 * Run by `make -C system check`. Exit 0 = every expectation held and the control failed as it must.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(9);
}

typedef void *handle;
int sceKernelCreateEventFlag(handle *, const char *, uint32_t, uint64_t, const void *);
int sceKernelDeleteEventFlag(handle);
int sceKernelSetEventFlag(handle, uint64_t);
int sceKernelClearEventFlag(handle, uint64_t);
int sceKernelCancelEventFlag(handle, uint64_t, int *);
int sceKernelPollEventFlag(handle, uint64_t, uint32_t, uint64_t *);
int sceKernelWaitEventFlag(handle, uint64_t, uint32_t, uint64_t *, unsigned *);
int sceKernelCreateSema(handle *, const char *, uint32_t, int, int, void *);
int sceKernelDeleteSema(handle);
int sceKernelSignalSema(handle, int);
int sceKernelPollSema(handle, int);
int sceKernelWaitSema(handle, int, unsigned *);
int sceKernelCancelSema(handle, int, int *);
int scePthreadAttrInit(handle *);
int scePthreadAttrDestroy(handle *);
int scePthreadAttrSetinheritsched(handle *, int);
struct sp { int prio; };
int scePthreadAttrSetschedparam(handle *, const struct sp *);
int scePthreadCreate(handle *, handle *, void *(*)(void *), void *, const char *);
int scePthreadJoin(handle, void **);
handle scePthreadSelf(void);
int sceKernelInstallExceptionHandler(int, void *);
int sceKernelRemoveExceptionHandler(int);
int sceKernelRaiseException(handle, int);
void scePthreadExit(void *) __attribute__((noreturn));
int scePthreadCancel(handle);
int scePthreadAttrSetstack(handle *, void *, size_t);
int scePthreadAttrGet(handle, handle *);
int scePthreadGetname(handle, char *);
int scePthreadSetprio(handle, int);
int sceKernelIsStack(void *, void **, void **);
int scePthreadMutexInit(handle *, handle *, const char *);
int scePthreadMutexLock(handle *);
int scePthreadMutexUnlock(handle *);
int scePthreadMutexDestroy(handle *);
int scePthreadCondInit(handle *, handle *, const char *);
int scePthreadCondDestroy(handle *);
int scePthreadCondSignal(handle *);
int scePthreadCondSignalto(handle *, handle);
int scePthreadCondWait(handle *, handle *);
int scePthreadCondTimedwait(handle *, handle *, unsigned);
int scePthreadRwlockInit(handle *, handle *, const char *);
int scePthreadRwlockDestroy(handle *);
int scePthreadRwlockRdlock(handle *);
int scePthreadRwlockWrlock(handle *);
int scePthreadRwlockUnlock(handle *);
int ariel_pthread_barrier_init(handle *, const void *, unsigned);
int ariel_pthread_barrier_wait(handle *);
int ariel_pthread_barrier_destroy(handle *);
int ariel_sem_init(void *, int, unsigned);
int ariel_sem_destroy(void *);
int ariel_sem_wait(void *);
int ariel_sem_timedwait(void *, const struct timespec *);
int ariel_sem_post(void *);
int ariel_sem_getvalue(void *, int *);
int sceKernelSyncOnAddressWait(uint32_t *, uint32_t, unsigned *, const char *);
int sceKernelSyncOnAddressWake(void *, int32_t);
int sceKernelCreateEqueue(uint64_t *, const char *);
int sceKernelDeleteEqueue(uint64_t);
int sceKernelWaitEqueue(uint64_t, struct ariel_kevent *, int, int *, const unsigned *);
int sceKernelAddUserEventEdge(uint64_t, int);
int sceKernelTriggerUserEvent(uint64_t, int, void *);

#define S_EPERM ((int)0x80020001u)
#define S_ESRCH ((int)0x80020003u)
#define S_EACCES ((int)0x8002000Du)
#define S_EBUSY ((int)0x80020010u)
#define S_EINVAL ((int)0x80020016u)
#define S_ETIMEDOUT ((int)0x8002003Cu)
#define S_ENAMETOOLONG ((int)0x8002003Fu)
#define S_ECANCELED ((int)0x80020055u)

#define AND 0x01u
#define OR 0x02u
#define CLEAR_ALL 0x10u
#define CLEAR_PAT 0x20u

static int g_bad, g_checks;
static atomic_uint g_beat;              /* the exit tests' watchdog: something moved */

static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	atomic_fetch_add(&g_beat, 1);
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

static double now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* a waiter thread: what it waited for and what it got */
struct job {
	handle h;
	uint64_t bits;
	uint32_t mode;
	int need;
	volatile int done;
	int ret;
	uint64_t result;
	char tag;
};
static char g_order[8];
static volatile int g_norder;

static void *evf_waiter(void *p)
{
	struct job *j = p;
	j->result = 0xDEAD;
	j->ret = sceKernelWaitEventFlag(j->h, j->bits, j->mode, &j->result, NULL);
	j->done = 1;
	return NULL;
}

static void *sema_waiter(void *p)
{
	struct job *j = p;
	j->ret = sceKernelWaitSema(j->h, j->need, NULL);
	if (!j->ret)
		g_order[__atomic_fetch_add(&g_norder, 1, __ATOMIC_SEQ_CST)] = j->tag;
	j->done = 1;
	return NULL;
}

static void settle(void) { usleep(30000); }     /* let a thread reach its wait */

/* ---- exceptions: what the handler saw ---- */
static volatile int g_exc_runs;
static handle g_exc_self;
static uint64_t g_exc_rsp, g_exc_rsp_bsd_offset;
static int g_exc_sig;
static handle g_exc_sema;               /* the handler signals it (a library call from the handler) */
static void exc_handler(int sig, void *uc)
{
	g_exc_sig = sig;
	g_exc_self = scePthreadSelf();
	g_exc_rsp = *(uint64_t *)((uint8_t *)uc + 0xf8);                /* where PS5Util.prx reads it */
	g_exc_rsp_bsd_offset = *(uint64_t *)((uint8_t *)uc + 0x10 + 0xb8);  /* FreeBSD's own ucontext */
	if (g_exc_sema)
		sceKernelSignalSema(g_exc_sema, 1);
	__atomic_add_fetch(&g_exc_runs, 1, __ATOMIC_SEQ_CST);
}

static volatile int g_spin_stop;
static volatile uintptr_t g_spin_sp_lo, g_spin_sp_hi;
static void *t_spin(void *arg)
{
	volatile int here = 0;
	g_spin_sp_hi = (uintptr_t)&here + 4096;
	g_spin_sp_lo = (uintptr_t)&here - (64u << 10);
	while (!g_spin_stop)
		;
	return NULL;
}

static volatile int g_defer_phase, g_defer_runs_inside;
static void *t_defer(void *arg)
{
	ariel_defer_begin();            /* as inside one of Ariel's locked sections */
	g_defer_phase = 1;
	while (g_defer_phase != 2)
		;
	usleep(20000);
	g_defer_runs_inside = g_exc_runs;
	ariel_defer_end();              /* the pending exception is raised here */
	g_defer_phase = 3;
	return NULL;
}

static void *t_blocked(void *arg)
{
	return (void *)(intptr_t)sceKernelWaitSema(arg, 1, NULL);
}

/* ---- a handler that ends its thread inside a wait ---- */

enum kind { K_SEMA, K_EVF, K_SEMT, K_ADDR, K_COND, K_RW, K_BARRIER, K_EQUEUE, K_MUTEX, K_JOIN, K_SLEEP, KINDS };
static const struct { const char *name, *id; } g_kind[KINDS] = {
	{ "semaphore", "sema" }, { "event flag", "evf" }, { "sem_wait", "sem" }, { "address", "addr" },
	{ "cond", "cond" }, { "rwlock", "rw" }, { "barrier", "barrier" }, { "event queue", "equeue" },
	{ "mutex", "mutex" }, { "join", "join" }, { "sleep", "sleep" } };
static struct {
	handle h, mtx, target;
	uint64_t eq;
	uint64_t sem[2];
	uint32_t word;
} g_x;
static char g_step[96] = "start";
static void step(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(g_step, sizeof g_step, fmt, ap);
	va_end(ap);
}
static atomic_int g_park, g_parked, g_go;       /* the handler stops here before it goes on (g_parked: how many) */
static atomic_int g_return;                     /* it returns, and does not end its thread */
static atomic_int g_nest = KINDS;               /* then it waits itself, on the object it interrupted, and returns */
static atomic_int g_in_wait;                    /* it interrupted a wait */
static atomic_int g_nested_rc;                  /* that wait's answer + 1 */
static volatile int g_target_go;
static int xwait(enum kind k, bool writer);

static const char *g_case;                      /* NULL: every case */
static bool only_case(const char *name) { return !g_case || !strcmp(g_case, name); }

static void exit_handler(int sig, void *uc)
{
	(void)sig, (void)uc;
	atomic_store(&g_in_wait, ariel_thread()->waiting != NULL);
	if (atomic_load(&g_park)) {
		atomic_fetch_add(&g_parked, 1);
		while (!atomic_load(&g_go))
			usleep(200);
	}
	if (atomic_load(&g_nest) != KINDS) {
		atomic_store(&g_nested_rc, xwait((enum kind)atomic_load(&g_nest), false) + 1);
		return;
	}
	if (atomic_load(&g_return))
		return;
	scePthreadExit((void *)7);
}

static void handler_mode(bool park, bool returns, enum kind nest)
{
	atomic_store(&g_park, park);
	atomic_store(&g_return, returns);
	atomic_store(&g_nest, nest);
	atomic_store(&g_nested_rc, 0);
	atomic_store(&g_parked, 0);
	atomic_store(&g_go, 0);
}

static void wait_parked(int n)
{
	while (atomic_load(&g_parked) < n)
		usleep(200);
}

/* expect, named by the step */
static int expect_step(const char *what, long long got, long long want)
{
	char line[200];
	snprintf(line, sizeof line, "%s: %s", g_step, what);
	return expect(line, got, want);
}

/* the process ends at the first wrong answer: an object may hold a record of dead memory */
static void stop_if_bad(void)
{
	if (!g_bad)
		return;
	printf("[ksync] exit: stopped at the first fault\n");
	fflush(stdout);
	_exit(1);
}

/* a thread that ends inside its wait runs on a stack of the test's, unreadable once it is joined (a
 * title may free it): whoever still follows its record faults here */
static void on_fault(int sig, siginfo_t *si, void *uc)
{
	(void)sig, (void)uc;
	printf("[bad] %s: an access to %p, memory of a thread that has ended\n", g_step, si->si_addr);
	fflush(stdout);
	_exit(1);
}

/* the wait returned nothing for 10 s: named, and the run ends (a thread asleep for good cannot be
 * joined) */
static void *watchdog(void *arg)
{
	(void)arg;
	for (unsigned last = atomic_load(&g_beat), still = 0;;) {
		usleep(100000);
		unsigned now = atomic_load(&g_beat);
		still = now == last ? still + 1 : 0;
		last = now;
		if (still == 100) {
			printf("[bad] %s: stuck\n", g_step);
			fflush(stdout);
			_exit(1);
		}
	}
}

struct xthread {
	enum kind k;
	bool writer;
	bool idle;                      /* on the test's own CPU, and only when nothing else wants it */
	int prio;                       /* its PS5 priority; 0: as created */
	atomic_int started, done;
	int rc;
	handle h;
	void *stack;
};
#define XSTACK (256u << 10)
static int g_cpu;

static int xwait(enum kind k, bool writer)
{
	struct ariel_kevent ev[1];
	int n = 0, rc = -1;
	switch (k) {
	case K_SEMA: return sceKernelWaitSema(g_x.h, 1, NULL);
	case K_EVF: return sceKernelWaitEventFlag(g_x.h, 1, OR | CLEAR_PAT, NULL, NULL);
	case K_SEMT: return ariel_sem_wait(g_x.sem);
	case K_ADDR: return sceKernelSyncOnAddressWait(&g_x.word, 0, NULL, "x");
	case K_COND:
		scePthreadMutexLock(&g_x.mtx);
		rc = scePthreadCondWait(&g_x.h, &g_x.mtx);
		scePthreadMutexUnlock(&g_x.mtx);
		return rc;
	case K_RW:
		rc = writer ? scePthreadRwlockWrlock(&g_x.h) : scePthreadRwlockRdlock(&g_x.h);
		scePthreadRwlockUnlock(&g_x.h);
		return rc;
	case K_BARRIER: return ariel_pthread_barrier_wait(&g_x.h);
	case K_EQUEUE: return sceKernelWaitEqueue(g_x.eq, ev, 1, &n, NULL);
	case K_MUTEX:
		rc = scePthreadMutexLock(&g_x.mtx);
		scePthreadMutexUnlock(&g_x.mtx);
		return rc;
	case K_JOIN: return scePthreadJoin(g_x.target, NULL);
	case K_SLEEP: ariel_cancel_sleep(20000000000ull, "sleep"); return rc;
	default: return rc;
	}
}

static void on_cpu(int cpu)
{
	cpu_set_t set;
	CPU_ZERO(&set);
	CPU_SET(cpu, &set);
	expect("one CPU", sched_setaffinity(0, sizeof set, &set), 0);
}

static void *t_xwait(void *arg)
{
	struct xthread *x = arg;
	if (x->idle) {
		on_cpu(g_cpu);
		expect("SCHED_IDLE", sched_setscheduler(0, SCHED_IDLE, &(struct sched_param){ 0 }), 0);
	}
	if (x->prio)
		expect("exit: priority", scePthreadSetprio(scePthreadSelf(), x->prio), 0);
	atomic_store(&x->started, 1);
	x->rc = xwait(x->k, x->writer);
	atomic_store(&x->done, 1);
	return NULL;
}

static void *t_target(void *arg)
{
	while (!g_target_go)
		usleep(1000);
	return arg;
}

static void *t_nothing(void *arg) { return arg; }

static void xthread_start(struct xthread *x)
{
	handle at = NULL;
	x->stack = mmap(NULL, XSTACK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	expect("exit: a stack", scePthreadAttrInit(&at) | scePthreadAttrSetstack(&at, x->stack, XSTACK), 0);
	expect("exit: create", scePthreadCreate(&x->h, &at, t_xwait, x, "x"), 0);
	scePthreadAttrDestroy(&at);
	while (!atomic_load(&x->started))
		usleep(200);
	settle();
}

/* joined, and its stack gone */
static void *xthread_join(struct xthread *x)
{
	void *rv = NULL;
	expect("exit: join", scePthreadJoin(x->h, &rv), 0);
	mprotect(x->stack, XSTACK, PROT_NONE);
	return rv;
}

/* the thread's wait returned 0 within 2 s */
static void got_it(struct xthread *x, const char *who)
{
	char what[160];
	snprintf(what, sizeof what, "%s: %s", g_step, who);
	for (int i = 0; i < 2000 && !atomic_load(&x->done); i++)
		usleep(1000);
	if (expect(what, atomic_load(&x->done), 1))
		expect(what, x->rc, 0);
	stop_if_bad();
}

static void object_make(enum kind k)
{
	int made = 0;
	memset(&g_x, 0, sizeof g_x);
	g_target_go = 0;
	switch (k) {
	case K_SEMA: made = sceKernelCreateSema(&g_x.h, "x", 1, 0, 1, NULL); break;
	case K_EVF: made = sceKernelCreateEventFlag(&g_x.h, "x", 0x21, 0, NULL); break;
	case K_SEMT: made = ariel_sem_init(g_x.sem, 0, 0); break;
	case K_COND: made = scePthreadCondInit(&g_x.h, NULL, "x"); break;
	case K_RW:
		made = scePthreadRwlockInit(&g_x.h, NULL, "x");
		made |= scePthreadRwlockRdlock(&g_x.h);         /* the writer waits, the reader behind it */
		break;
	case K_BARRIER: made = ariel_pthread_barrier_init(&g_x.h, NULL, 3); break;
	case K_EQUEUE: made = sceKernelCreateEqueue(&g_x.eq, "x") | sceKernelAddUserEventEdge(g_x.eq, 1); break;
	case K_MUTEX: made = scePthreadMutexLock(&g_x.mtx); break;
	case K_JOIN: made = scePthreadCreate(&g_x.target, NULL, t_target, NULL, "xt"); break;
	default: break;
	}
	expect("exit: the object made", made, 0);
}

/* the object gives one waiter what it waits for */
static void object_give(enum kind k)
{
	int want = 0, got = 0;
	switch (k) {
	case K_SEMA: got = sceKernelSignalSema(g_x.h, 1); break;
	case K_EVF: got = sceKernelSetEventFlag(g_x.h, 1); break;
	case K_SEMT: got = ariel_sem_post(g_x.sem); break;
	case K_ADDR: got = sceKernelSyncOnAddressWake(&g_x.word, 1), want = 1; break;
	case K_COND: got = scePthreadCondSignal(&g_x.h); break;
	case K_BARRIER: got = ariel_pthread_barrier_wait(&g_x.h), want = -1; break;
	case K_EQUEUE: got = sceKernelTriggerUserEvent(g_x.eq, 1, NULL); break;
	case K_MUTEX: got = scePthreadMutexUnlock(&g_x.mtx); break;
	case K_JOIN: g_target_go = 1; break;
	default: break;
	}
	expect("exit: the object's own call", got, want);
}

/* nobody is left in the object, and it can be destroyed */
static void object_clean(enum kind k)
{
	char what[160];
	int v = -1;
	uint32_t index = (uint32_t)g_x.sem[0];
	snprintf(what, sizeof what, "%s: left clean", g_step);
	switch (k) {
	case K_SEMA:
		expect(what, sceKernelCancelSema(g_x.h, 0, &v) | v, 0);
		expect(what, sceKernelDeleteSema(g_x.h), 0);
		break;
	case K_EVF:
		expect(what, sceKernelCancelEventFlag(g_x.h, 0, &v) | v, 0);
		expect(what, sceKernelDeleteEventFlag(g_x.h), 0);
		break;
	case K_SEMT:
		expect(what, ariel_sem_getvalue(g_x.sem, &v) | v, 0);
		expect(what, ariel_sem_destroy(g_x.sem), 0);
		/* an object with a thread still counted in it is never used again */
		expect(what, ariel_sem_init(g_x.sem, 0, 0), 0);
		expect(what, (uint32_t)g_x.sem[0], index);
		expect(what, ariel_sem_destroy(g_x.sem), 0);
		break;
	case K_ADDR: expect(what, sceKernelSyncOnAddressWake(&g_x.word, 1), 0); break;
	case K_COND: expect(what, scePthreadCondDestroy(&g_x.h), 0); break;
	case K_RW:
		expect(what, scePthreadRwlockUnlock(&g_x.h), 0);
		expect(what, scePthreadRwlockDestroy(&g_x.h), 0);
		break;
	case K_BARRIER: expect(what, ariel_pthread_barrier_destroy(&g_x.h), 0); break;
	case K_EQUEUE: expect(what, sceKernelDeleteEqueue(g_x.eq), 0); break;
	case K_MUTEX: expect(what, scePthreadMutexDestroy(&g_x.mtx), 0); break;
	default: break;
	}
	stop_if_bad();
	step("between two cases");
}

/* one thread asleep in the wait, a live one behind it; the first one's handler ends it; then the
 * object gives the live one what it waits for, once, and can be destroyed. granted: the first one,
 * alone, is given it while its handler runs; the live one comes then, and gets it when that thread
 * ends (a semaphore: at once, the count was never the first one's) */
static void exit_case(enum kind k, bool granted)
{
	step("exit: %s%s", g_kind[k].name, granted ? ", given in the handler" : "");
	handler_mode(granted, false, KINDS);
	object_make(k);
	struct xthread gone = { .k = k, .writer = true }, live = { .k = k };
	bool late = granted || k == K_JOIN;     /* a second joiner is refused while the first waits */
	xthread_start(&gone);
	if (!late && k != K_SLEEP)
		xthread_start(&live);
	expect("exit: raise", sceKernelRaiseException(gone.h, 30), 0);
	if (granted) {
		wait_parked(1);
		object_give(k);
		xthread_start(&live);
		if (k == K_SEMA)
			got_it(&live, "the live waiter gets it with the first still in its handler");
		else
			expect("exit: the live waiter waits", atomic_load(&live.done), 0);
		atomic_store(&g_go, 1);
	}
	expect("exit: the ended thread's value is the handler's", (intptr_t)xthread_join(&gone), 7);
	expect("exit: its wait did not return", atomic_load(&gone.done), 0);
	if (k == K_JOIN)
		xthread_start(&live);
	if (!granted)
		object_give(k);
	if (k != K_SLEEP) {
		got_it(&live, "the live waiter gets it");
		xthread_join(&live);
	}
	object_clean(k);
}

/* the first thread stays in its handler: what the object gives goes to the one asleep behind it, and
 * the first one waits on when its handler returns */
static void parked_case(enum kind k)
{
	step("parked: %s", g_kind[k].name);
	handler_mode(true, true, KINDS);
	object_make(k);
	struct xthread first = { .k = k }, live = { .k = k };
	xthread_start(&first);
	xthread_start(&live);
	expect("parked: raise", sceKernelRaiseException(first.h, 30), 0);
	wait_parked(1);
	object_give(k);
	got_it(&live, "the waiter behind gets it");
	atomic_store(&g_go, 1);
	settle();
	expect("parked: the first waits on", atomic_load(&first.done), 0);
	object_give(k);
	got_it(&first, "the first gets the next");
	/* given with nobody else there: not lost to it */
	struct xthread alone = { .k = k };
	handler_mode(true, true, KINDS);
	xthread_start(&alone);
	expect("parked: raise", sceKernelRaiseException(alone.h, 30), 0);
	wait_parked(1);
	object_give(k);
	atomic_store(&g_go, 1);
	got_it(&alone, "alone, it gets it when its handler returns");
	xthread_join(&first);
	xthread_join(&live);
	xthread_join(&alone);
	object_clean(k);
}

/* the handler waits on the very object it interrupted: it gets the first, the interrupted wait the next */
static void nested_same_case(enum kind k)
{
	step("nested: %s, the same object", g_kind[k].name);
	handler_mode(false, true, k);
	object_make(k);
	struct xthread w = { .k = k };
	xthread_start(&w);
	expect("nested: raise", sceKernelRaiseException(w.h, 30), 0);
	settle();
	object_give(k);
	for (int i = 0; i < 2000 && !atomic_load(&g_nested_rc); i++)
		usleep(1000);
	expect("nested: the same object: the handler's wait gets it", atomic_load(&g_nested_rc), 1);
	stop_if_bad();
	settle();
	expect("nested: the same object: the interrupted wait goes on", atomic_load(&w.done), 0);
	object_give(k);
	got_it(&w, "the interrupted wait gets the next");
	xthread_join(&w);
	object_clean(k);
}

/* the first thread is given the wake while it is asleep, and the raise reaches it before it has run:
 * its handler starts with that wake in hand. It shares the test's CPU under SCHED_IDLE, which never
 * takes the CPU from the test, so both calls are made before it runs; a round in which it ran all the
 * same (its wait returned) counts for nothing. The mutex: the handler ends the thread, which passes on
 * glibc's wake; the lock is free, and only that wake can tell the live one. sem_t and the semaphore: the
 * handler stays, and the live one gets the post at once. cancel (sem_t): a cancel instead of the raise; the thread ends
 * without the count, and the live one gets it. */
#define WOKEN_HITS 5
#define WOKEN_ROUNDS 100
static void woken_case(enum kind k, bool cancel)
{
	cpu_set_t before;
	int hits = 0, rounds = 0;
	sched_getaffinity(0, sizeof before, &before);
	g_cpu = sched_getcpu();
	for (; hits < WOKEN_HITS && rounds < WOKEN_ROUNDS; rounds++) {
		step("exit: %s, woken first%s", g_kind[k].name, cancel ? ", then cancelled" : "");
		handler_mode(k != K_MUTEX, false, KINDS);
		object_make(k);
		struct xthread first = { .k = k, .idle = true }, live = { .k = k };
		xthread_start(&first);
		xthread_start(&live);
		on_cpu(g_cpu);
		object_give(k);
		if (cancel)
			scePthreadCancel(first.h);
		else
			sceKernelRaiseException(first.h, 30);
		sched_setaffinity(0, sizeof before, &before);
		if (cancel) {
			if (xthread_join(&first) == (void *)1 && !atomic_load(&first.done))
				hits++;
			else
				object_give(k);
			got_it(&live, "the live waiter gets it");
		} else if (k == K_MUTEX) {
			hits += xthread_join(&first) == (void *)7 && !atomic_load(&first.done);
			got_it(&live, "the live waiter gets it");
		} else {
			while (!atomic_load(&g_parked) && !atomic_load(&first.done))
				usleep(200);
			if (atomic_load(&first.done)) {
				object_give(k);
			} else if (atomic_load(&g_in_wait)) {
				hits++;
			} else {        /* no hit: its wait returned with the post, or had not begun and the live one gets it */
				for (int i = 0; i < 2000 && !atomic_load(&live.done); i++)
					usleep(1000);
				if (!atomic_load(&live.done))
					object_give(k);
			}
			got_it(&live, "the live waiter gets it");
			atomic_store(&g_go, 1);
			xthread_join(&first);
		}
		xthread_join(&live);
		object_clean(k);
	}
	printf("[ksync] woken first: %s%s: %d of %d rounds\n", g_kind[k].name, cancel ? ", cancelled" : "", hits, rounds);
	expect("exit: woken first: enough rounds", hits, WOKEN_HITS);
}

/* the first one's wait is over and it is still there: the next one is its own */
static void first_goes_on(enum kind k, struct xthread *first)
{
	settle();
	expect_step("the first waits on", atomic_load(&first->done), 0);
	stop_if_bad();
	object_give(k);
	got_it(first, "the first gets the next");
	xthread_join(first);
}

/* given while the only waiter is in its handler, and wanted before that handler returns: by a wait of the
 * handler's own (nested), or by a thread that comes later and that the handler would wait for */
static void late_case(enum kind k, bool nested)
{
	step("late: %s, given in the handler, then %s", g_kind[k].name, nested ? "a wait in it" : "a later thread");
	handler_mode(true, true, nested ? k : KINDS);
	object_make(k);
	struct xthread first = { .k = k }, later = { .k = k };
	xthread_start(&first);
	expect("late: raise", sceKernelRaiseException(first.h, 30), 0);
	wait_parked(1);
	object_give(k);
	if (nested) {
		atomic_store(&g_go, 1);
		for (int i = 0; i < 2000 && !atomic_load(&g_nested_rc); i++)
			usleep(1000);
		expect_step("the handler's wait gets it", atomic_load(&g_nested_rc), 1);
		stop_if_bad();
	} else {
		xthread_start(&later);
		got_it(&later, "the later thread gets it");
		xthread_join(&later);
		atomic_store(&g_go, 1);
	}
	first_goes_on(k, &first);
	object_clean(k);
}

/* its handler has returned: asleep again, the first is served in its place, before the one behind it */
static void returned_case(enum kind k)
{
	step("returned: %s", g_kind[k].name);
	handler_mode(false, true, KINDS);
	object_make(k);
	struct xthread first = { .k = k }, next = { .k = k };
	xthread_start(&first);
	xthread_start(&next);
	expect("returned: raise", sceKernelRaiseException(first.h, 30), 0);
	settle();
	object_give(k);
	got_it(&first, "the first gets it");
	expect_step("the next waits", atomic_load(&next.done), 0);
	object_give(k);
	got_it(&next, "the next gets the next");
	xthread_join(&first);
	xthread_join(&next);
	object_clean(k);
}

/* a semaphore's token is given to the first thread just before the raise, as in woken_case, and is back in
 * the count, the thread in its place, when the handler runs */
enum given { GIVEN_NESTED, GIVEN_QUEUE, GIVEN_PRIO, GIVEN_MAX };
static void given_case(enum given how)
{
	static const char *const name[] = { "then a wait in the handler", "its place in the queue",
					    "its place by priority", "two signals, max 1" };
	cpu_set_t before;
	int hits = 0, rounds = 0;
	bool queue = how == GIVEN_QUEUE || how == GIVEN_PRIO;
	sched_getaffinity(0, sizeof before, &before);
	g_cpu = sched_getcpu();
	for (; hits < WOKEN_HITS && rounds < WOKEN_ROUNDS; rounds++) {
		step("given: semaphore, %s", name[how]);
		handler_mode(true, true, how == GIVEN_NESTED ? K_SEMA : KINDS);
		object_make(K_SEMA);
		struct xthread first = { .idle = true }, next = { 0 }, last = { 0 };
		if (how == GIVEN_PRIO) {        /* they come in the reverse order */
			expect("given: delete", sceKernelDeleteSema(g_x.h), 0);
			expect("given: by priority", sceKernelCreateSema(&g_x.h, "x", 2, 0, 1, NULL), 0);
			first.prio = 300, next.prio = 400, last.prio = 600;
			xthread_start(&last);
			xthread_start(&next);
		}
		xthread_start(&first);
		if (how == GIVEN_QUEUE) {
			xthread_start(&next);
			xthread_start(&last);
		}
		on_cpu(g_cpu);
		object_give(K_SEMA);
		int second = how == GIVEN_MAX ? sceKernelSignalSema(g_x.h, 1) : 0;
		sceKernelRaiseException(first.h, 30);
		sched_setaffinity(0, sizeof before, &before);
		while (!atomic_load(&g_parked) && !atomic_load(&first.done))
			usleep(200);
		if (!atomic_load(&g_parked) || !atomic_load(&g_in_wait)) {      /* it ran before the raise */
			atomic_store(&g_nest, KINDS);
			atomic_store(&g_go, 1);
			xthread_join(&first);
			expect("given: cancel", sceKernelCancelSema(g_x.h, 0, NULL), 0);
			if (queue)
				xthread_join(&next), xthread_join(&last);
			object_clean(K_SEMA);
			continue;
		}
		hits++;
		if (queue) {
			got_it(&next, "the next in the queue gets it");
			expect_step("the last waits", atomic_load(&last.done), 0);
		}
		if (how == GIVEN_MAX) {
			expect_step("the second signal", second, 0);
			expect_step("a third is over the maximum", sceKernelSignalSema(g_x.h, 1), S_EINVAL);
			expect_step("one token", sceKernelPollSema(g_x.h, 1), 0);
			expect_step("the other", sceKernelPollSema(g_x.h, 1), 0);
			expect_step("no more", sceKernelPollSema(g_x.h, 1), S_EBUSY);
			stop_if_bad();
		}
		atomic_store(&g_go, 1);
		if (how == GIVEN_NESTED) {
			for (int i = 0; i < 2000 && !atomic_load(&g_nested_rc); i++)
				usleep(1000);
			expect_step("the handler's wait gets it", atomic_load(&g_nested_rc), 1);
			stop_if_bad();
		}
		first_goes_on(K_SEMA, &first);
		if (queue) {
			expect_step("the last still waits", atomic_load(&last.done), 0);
			object_give(K_SEMA);
			got_it(&last, "the last gets its own");
			xthread_join(&next);
			xthread_join(&last);
		}
		object_clean(K_SEMA);
	}
	printf("[ksync] given: semaphore, %s: %d of %d rounds\n", name[how], hits, rounds);
	expect("given: enough rounds", hits, WOKEN_HITS);
}

/* a semaphore of max 3 whose only waiter stays in its handler for longer than its timeout, while `gives`
 * tokens come and one more call is made; then it returns, waits on, and `more` tokens come */
enum act { A_NONE, A_CANCEL, A_DELETE, A_POLL, A_MAX };
struct need { handle sem; int need; unsigned us, *to; atomic_int done; int rc; };
static void *t_need(void *arg)
{
	struct need *n = arg;
	n->rc = sceKernelWaitSema(n->sem, n->need, n->to);
	atomic_store(&n->done, 1);
	return NULL;
}

static void away_case(void)
{
	static const struct { const char *what; int need; bool timed; int gives; enum act act; int more, rc, left; } c[] = {
		{ "a timeout, the token there", 1, true, 1, A_NONE, 0, 0, 0 },
		{ "a timeout, no token", 1, true, 0, A_NONE, 0, S_ETIMEDOUT, 0 },
		{ "a timeout, two tokens of three", 3, true, 2, A_NONE, 0, S_ETIMEDOUT, 2 },
		{ "two tokens of three, then the third", 3, false, 2, A_NONE, 1, 0, 0 },
		{ "a Poll takes it", 1, false, 1, A_POLL, 1, 0, 0 },
		{ "a Cancel", 1, false, 1, A_CANCEL, 0, S_ECANCELED, 0 },
		{ "a Delete", 1, false, 1, A_DELETE, 0, S_EACCES, 0 },
		{ "the maximum", 1, false, 3, A_MAX, 0, 0, 2 } };
	for (unsigned i = 0; i < sizeof c / sizeof *c; i++) {
		struct need n = { .need = c[i].need, .us = 80000 };
		handle t = NULL;
		int v = -1, left = 0;
		step("away: semaphore, %s", c[i].what);
		handler_mode(true, true, KINDS);
		n.to = c[i].timed ? &n.us : NULL;
		expect("away: create", sceKernelCreateSema(&n.sem, "a", 1, 0, 3, NULL), 0);
		expect("away: thread", scePthreadCreate(&t, NULL, t_need, &n, "a"), 0);
		settle();
		expect("away: raise", sceKernelRaiseException(t, 30), 0);
		wait_parked(1);
		for (int g = 0; g < c[i].gives; g++)
			expect("away: signal", sceKernelSignalSema(n.sem, 1), 0);
		if (c[i].act == A_POLL)
			expect_step("poll", sceKernelPollSema(n.sem, 1), 0);
		else if (c[i].act == A_MAX)
			expect_step("a signal more", sceKernelSignalSema(n.sem, 1), S_EINVAL);
		else if (c[i].act == A_CANCEL)
			expect_step("cancel, one waiter", sceKernelCancelSema(n.sem, 0, &v) | (v - 1), 0);
		else if (c[i].act == A_DELETE)
			expect_step("delete", sceKernelDeleteSema(n.sem), 0);
		usleep(100000);
		atomic_store(&g_go, 1);
		if (c[i].more) {
			settle();
			expect_step("it waits on", atomic_load(&n.done), 0);
			expect("away: signal", sceKernelSignalSema(n.sem, c[i].more), 0);
		}
		for (int ms = 0; ms < 2000 && !atomic_load(&n.done); ms++)
			usleep(1000);
		expect_step("its wait ended", atomic_load(&n.done), 1);
		stop_if_bad();
		expect("away: join", scePthreadJoin(t, NULL), 0);
		expect_step("its answer", n.rc, c[i].rc);
		expect_step("the time left", n.us, c[i].timed ? 0 : 80000);
		if (c[i].act != A_DELETE) {
			while (left < 9 && !sceKernelPollSema(n.sem, 1))
				left++;
			expect_step("the tokens left", left, c[i].left);
			expect("away: delete", sceKernelDeleteSema(n.sem), 0);
		}
		stop_if_bad();
	}
	step("between two cases");
}

/* an event flag's grant is given back when its thread ends, less what the object lost since. A
 * semaphore's token was never taken: a Poll gets it in the handler, and what is there stays */
static void grants_case(void)
{
	static const struct { enum kind k; int how; const char *what; int left; } c[] = {
		{ K_SEMA, 0, "semaphore, nothing since", 0 }, { K_SEMA, 1, "semaphore, a Cancel since", S_EBUSY },
		{ K_EVF, 0, "event flag, nothing since", 0 }, { K_EVF, 1, "event flag, a Cancel since", S_EBUSY },
		{ K_EVF, 2, "event flag, a Clear since", S_EBUSY },
		{ K_EVF, 3, "event flag, a Clear that keeps the bit", 0 } };
	for (unsigned i = 0; i < sizeof c / sizeof *c; i++) {
		bool sema = c[i].k == K_SEMA;
		uint64_t r;
		step("grants: %s", c[i].what);
		handler_mode(true, false, KINDS);
		object_make(c[i].k);
		struct xthread gone = { .k = c[i].k };
		xthread_start(&gone);
		expect("grants: raise", sceKernelRaiseException(gone.h, 30), 0);
		wait_parked(1);
		object_give(c[i].k);
		if (sema) {
			expect("grants: in the count", sceKernelPollSema(g_x.h, 1), 0);
			expect("grants: once", sceKernelPollSema(g_x.h, 1), S_EBUSY);
			object_give(c[i].k);
		} else {
			expect("grants: taken", sceKernelPollEventFlag(g_x.h, 1, OR, &r), S_EBUSY);
		}
		if (c[i].how == 1)
			expect("grants: cancel", sema ? sceKernelCancelSema(g_x.h, 0, NULL) : sceKernelCancelEventFlag(g_x.h, 2, NULL), 0);
		else if (c[i].how)
			expect("grants: clear", sceKernelClearEventFlag(g_x.h, c[i].how == 3 ? 1 : 0), 0);
		atomic_store(&g_go, 1);
		expect("grants: ended", (intptr_t)xthread_join(&gone), 7);
		expect(g_step, sema ? sceKernelPollSema(g_x.h, 1) : sceKernelPollEventFlag(g_x.h, 1, OR, &r), c[i].left);
		object_clean(c[i].k);
	}
}

/* the raise at any moment of the calls that take the thread registry's lock and a thread's own, none of
 * them a wait. Either the handler ends its thread, or three threads are stopped in it together, as a
 * collector stops the world: a lock held there stops this thread's next raise or create for good */
#define LOCKS_MS 1500.0
#define LOCKS_THREADS 3
struct locks { bool signalto; atomic_int loops; int unbalanced; };
static handle g_lcond, g_llive, g_ldead;

static void locks_calls(bool signalto, handle *attr)
{
	char name[32];
	void *lo, *hi;
	if (signalto) {
		scePthreadCondSignalto(&g_lcond, g_llive);              /* EPERM: it does not wait there */
		scePthreadCondSignalto(&g_lcond, (handle)&g_bad);       /* ESRCH */
		return;
	}
	scePthreadGetname(g_llive, name);
	scePthreadSetprio(g_llive, 700);
	scePthreadAttrGet(g_llive, attr);
	scePthreadCancel(g_ldead);                                      /* ESRCH, with the thread's lock taken */
	scePthreadJoin(g_ldead, NULL);                                  /* the same */
	sceKernelIsStack(name, &lo, &hi);
}

static void *t_locks(void *arg)
{
	struct locks *l = arg;
	handle attr = NULL;
	scePthreadAttrInit(&attr);
	for (;;) {
		locks_calls(l->signalto, &attr);
		l->unbalanced += ariel_thread()->defer != 0;
		atomic_fetch_add(&l->loops, 1);
	}
	return NULL;
}

static void locks_case(void)
{
	handle attr = NULL;
	unsigned seed = 1;
	g_target_go = 0;
	expect("locks: cond", scePthreadCondInit(&g_lcond, NULL, "l"), 0);
	expect("locks: a finished thread", scePthreadCreate(&g_ldead, NULL, t_nothing, NULL, "ld"), 0);
	expect("locks: joined", scePthreadJoin(g_ldead, NULL), 0);
	expect("locks: a live thread", scePthreadCreate(&g_llive, NULL, t_target, NULL, "ll"), 0);
	expect("locks: attr", scePthreadAttrInit(&attr), 0);
	/* the first calls of each function are logged: an exit inside printf would keep stdout's lock */
	for (int i = 0; i <= ARIEL_CALL_LOGGED; i++)
		locks_calls(false, &attr), locks_calls(true, &attr);
	static const char *const name[4] = { "signalto-exit", "signalto-park", "registry-exit", "registry-park" };
	for (int k = 0; k < 4; k++) {
		if (!only_case(name[k]))
			continue;
		bool park = k & 1, signalto = k < 2;
		int n = park ? LOCKS_THREADS : 1, raises = 0, bad = 0, unbalanced = 0;
		step("locks: %s, a handler that %s", signalto ? "Signalto" : "the registry's calls",
		     park ? "stays, three threads" : "ends its thread");
		for (double end = now_ms() + LOCKS_MS; now_ms() < end; raises += n) {
			struct locks l[LOCKS_THREADS] = { 0 };
			handle h[LOCKS_THREADS];
			handler_mode(park, false, KINDS);
			for (int i = 0; i < n; i++) {
				l[i].signalto = signalto;
				bad += scePthreadCreate(&h[i], NULL, t_locks, &l[i], "l") != 0;
			}
			for (int i = 0; i < n; i++)
				while (atomic_load(&l[i].loops) < 3)
					sched_yield();
			for (volatile int d = rand_r(&seed) % 20000; d > 0; d--)
				;
			for (int i = 0; i < n; i++)
				bad += sceKernelRaiseException(h[i], 30) != 0;
			if (park)
				wait_parked(n);
			atomic_store(&g_go, 1);
			for (int i = 0; i < n; i++) {
				void *rv = NULL;
				bad += scePthreadJoin(h[i], &rv) != 0 || rv != (void *)7;
				unbalanced += l[i].unbalanced;
			}
			atomic_fetch_add(&g_beat, 1);
		}
		printf("[ksync] %s: %d raises\n", g_step, raises);
		expect("locks: every raise and join", bad, 0);
		expect("locks: the deferral balanced", unbalanced, 0);
		expect("locks: enough of them", raises > 30, 1);
	}
	g_target_go = 1;
	expect("locks: join", scePthreadJoin(g_llive, NULL), 0);
	expect("locks: cond destroyed", scePthreadCondDestroy(&g_lcond), 0);
	scePthreadAttrDestroy(&attr);
	step("between two cases");
}

/* a handler that waits itself (a cancellation point) and returns: the wait it interrupted goes on,
 * and a cancel still ends it */
static uint64_t g_nested_sem[2];
static void nested_handler(int sig, void *uc)
{
	(void)sig, (void)uc;
	atomic_store(&g_nested_rc, ariel_sem_wait(g_nested_sem) + 1);
}

static void nested_case(void)
{
	step("nested: a wait in the handler");
	memset(&g_x, 0, sizeof g_x);
	expect("nested: cond", scePthreadCondInit(&g_x.h, NULL, "x"), 0);
	expect("nested: sem", ariel_sem_init(g_nested_sem, 0, 0), 0);
	struct xthread w = { .k = K_COND };
	void *rv = NULL;
	atomic_store(&g_nested_rc, 0);
	xthread_start(&w);
	expect("nested: raise", sceKernelRaiseException(w.h, 30), 0);
	settle();
	expect("nested: post", ariel_sem_post(g_nested_sem), 0);
	settle();
	expect("nested: the handler's own wait returned 0", atomic_load(&g_nested_rc), 1);
	expect("nested: the interrupted wait goes on", atomic_load(&w.done), 0);
	expect("nested: cancel", scePthreadCancel(w.h), 0);
	expect("nested: join", scePthreadJoin(w.h, &rv), 0);
	expect("nested: ended by the cancel", (intptr_t)rv, 1);
	expect("nested: the sem destroyed", ariel_sem_destroy(g_nested_sem), 0);
	expect("nested: the cond destroyed", scePthreadCondDestroy(&g_x.h), 0);
}

/* the raise at any moment of short timed waits, a new thread each time */
#define RANDOM_MS 5000.0
#define RANDOM_LANES 4
struct lane { enum kind k; pthread_t t; unsigned seed; unsigned long exits; int bad; };
struct shorts { enum kind k; handle mtx; atomic_int loops; };
static handle g_rcond, g_rsema;
static uint64_t g_rsem[2];

static int short_wait(struct shorts *w, unsigned us)
{
	if (w->k == K_COND)
		return scePthreadCondTimedwait(&g_rcond, &w->mtx, us);
	if (w->k == K_SEMA)
		return sceKernelWaitSema(g_rsema, 1, &us);
	struct timespec t;
	clock_gettime(CLOCK_REALTIME, &t);
	t.tv_nsec += us * 1000;
	if (t.tv_nsec >= 1000000000)
		t.tv_sec++, t.tv_nsec -= 1000000000;
	return ariel_sem_timedwait(g_rsem, &t);
}

static void *t_shorts(void *arg)
{
	struct shorts *w = arg;
	scePthreadMutexLock(&w->mtx);
	for (unsigned i = 0;; i++) {
		short_wait(w, 1 + i % 32);
		atomic_fetch_add(&w->loops, 1);
	}
	return NULL;
}

static void *t_lane(void *arg)
{
	struct lane *l = arg;
	for (double end = now_ms() + RANDOM_MS; now_ms() < end;) {
		struct shorts w = { .k = l->k };
		handle h = NULL;
		void *rv = NULL;
		l->bad += scePthreadCreate(&h, NULL, t_shorts, &w, "r") != 0;
		while (!atomic_load(&w.loops))
			sched_yield();
		for (volatile int n = rand_r(&l->seed) % 20000; n > 0; n--)
			;
		l->bad += sceKernelRaiseException(h, 30) != 0;
		l->bad += scePthreadJoin(h, &rv) != 0 || rv != (void *)7;
		l->exits++;
		atomic_fetch_add(&g_beat, 1);
	}
	return NULL;
}

static void random_case(void)
{
	static struct lane l[RANDOM_LANES] = { { .k = K_COND }, { .k = K_COND }, { .k = K_SEMA }, { .k = K_SEMT } };
	unsigned long exits = 0;
	int bad = 0, v = -1;
	step("random: a raise at any moment of a short wait");
	handler_mode(false, false, KINDS);
	expect("random: cond", scePthreadCondInit(&g_rcond, NULL, "r"), 0);
	expect("random: sema", sceKernelCreateSema(&g_rsema, "r", 1, 0, 1, NULL), 0);
	expect("random: sem", ariel_sem_init(g_rsem, 0, 0), 0);
	/* the first calls of each function are logged: an exit inside printf would keep stdout's lock */
	for (int k = 0; k < 2 * ARIEL_HOT_LOGGED; k++)
		for (int i = 0; i < RANDOM_LANES; i++) {
			struct shorts w = { .k = l[i].k };
			scePthreadMutexLock(&w.mtx);
			short_wait(&w, 1);
			scePthreadMutexUnlock(&w.mtx);
		}
	for (int i = 0; i < RANDOM_LANES; i++) {
		l[i].seed = 1 + i;
		pthread_create(&l[i].t, NULL, t_lane, &l[i]);
	}
	for (int i = 0; i < RANDOM_LANES; i++) {
		pthread_join(l[i].t, NULL);
		exits += l[i].exits;
		bad += l[i].bad;
	}
	printf("[ksync] random: %lu threads ended inside waits of 1 to 32 us (cond %lu, semaphore %lu, sem_t %lu)\n",
	       exits, l[0].exits + l[1].exits, l[2].exits, l[3].exits);
	expect("random: every raise and join", bad, 0);
	expect("random: enough of them", exits > 1000, 1);
	expect("random: the cond is free", scePthreadCondDestroy(&g_rcond), 0);
	expect("random: the semaphore has no waiter", sceKernelCancelSema(g_rsema, 0, &v) | v, 0);
	expect("random: the semaphore deleted", sceKernelDeleteSema(g_rsema), 0);
	expect("random: the sem destroyed", ariel_sem_destroy(g_rsem), 0);
}

static void nested_part(void)
{
	expect("nested: remove", sceKernelRemoveExceptionHandler(30), 0);
	expect("nested: install", sceKernelInstallExceptionHandler(30, (void *)nested_handler), 0);
	nested_case();
	expect("nested: remove", sceKernelRemoveExceptionHandler(30), 0);
	expect("nested: install", sceKernelInstallExceptionHandler(30, (void *)exit_handler), 0);
}

static void object_tests(enum kind k)
{
	if (only_case("exit"))
		exit_case(k, false);
	if (only_case("granted") && (k == K_SEMA || k == K_EVF || k == K_ADDR))
		exit_case(k, true);
	if (only_case("parked") && (k <= K_ADDR || k == K_EQUEUE))
		parked_case(k);
	if (only_case("nested") && k <= K_ADDR)
		nested_same_case(k);
	if (only_case("returned") && k <= K_ADDR)
		returned_case(k);
	if (only_case("late-nested") && (k == K_SEMA || k == K_SEMT))
		late_case(k, true);
	if (only_case("late-thread") && (k == K_SEMA || k == K_SEMT))
		late_case(k, false);
	static const char *const given[] = { "given-nested", "given-queue", "given-prio", "given-max" };
	for (int how = GIVEN_NESTED; k == K_SEMA && how <= GIVEN_MAX; how++)
		if (only_case(given[how]))
			given_case((enum given)how);
	if (only_case("away") && k == K_SEMA)
		away_case();
	if (only_case("woken") && (k == K_SEMA || k == K_SEMT || k == K_MUTEX))
		woken_case(k, false);
	if (only_case("cancelled") && k == K_SEMT)
		woken_case(k, true);
}

static const struct { const char *id; void (*run)(void); } g_part[] = {
	{ "grants", grants_case }, { "locks", locks_case }, { "random", random_case }, { "nested", nested_part } };

/* only: one object or part, NULL for all; false = no such name */
static bool exit_tests(const char *only)
{
	bool found = false;
	pthread_t dog;
	struct sigaction sa = { .sa_sigaction = on_fault, .sa_flags = SA_SIGINFO }, old;
	sigaction(SIGSEGV, &sa, &old);
	pthread_create(&dog, NULL, watchdog, NULL);
	expect("exit: install", sceKernelInstallExceptionHandler(30, (void *)exit_handler), 0);
	for (int k = 0; k < KINDS; k++)
		if (!only || !strcmp(only, g_kind[k].id))
			found = true, object_tests((enum kind)k);
	for (unsigned i = 0; i < sizeof g_part / sizeof *g_part; i++)
		if (!only || !strcmp(only, g_part[i].id))
			found = true, g_part[i].run();
	expect("exit: remove", sceKernelRemoveExceptionHandler(30), 0);
	expect("exit: the main thread's deferral balanced", ariel_thread()->defer, 0);
	pthread_cancel(dog);
	pthread_join(dog, NULL);
	sigaction(SIGSEGV, &old, NULL);
	return found;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (ariel_threads_init_main())
		return 1;
	if (argc > 1 && !strcmp(argv[1], "exit")) {
		g_case = argc > 3 ? argv[3] : NULL;
		if (!exit_tests(argc > 2 ? argv[2] : NULL)) {
			printf("[bad] exit: no object or part named %s\n", argv[2]);
			return 2;
		}
		printf("[ksync] exit: %d expectations, %d wrong\n", g_checks, g_bad);
		return g_bad != 0;
	}
	handle f = NULL, g = NULL, s = NULL;
	uint64_t r = 0;
	unsigned to = 0;
	pthread_t t1, t2;

	/* ---- event flags: creation (kernel_sync.md 3, "Create") ---- */
	expect("evf create null name EINVAL", sceKernelCreateEventFlag(&f, NULL, 0x20, 0, NULL), S_EINVAL);
	expect("evf create SINGLE|MULTI EINVAL", sceKernelCreateEventFlag(&f, "x", 0x30, 0, NULL), S_EINVAL);
	expect("evf create FIFO|PRIO EINVAL", sceKernelCreateEventFlag(&f, "x", 0x23, 0, NULL), S_EINVAL);
	expect("evf create unknown bit EINVAL", sceKernelCreateEventFlag(&f, "x", 0x220, 0, NULL), S_EINVAL);
	expect("evf create 32-byte name ENAMETOOLONG",
	       sceKernelCreateEventFlag(&f, "0123456789abcdef0123456789abcdef", 0x20, 0, NULL), S_ENAMETOOLONG);
	expect("evf create attr 0 (single)", sceKernelCreateEventFlag(&g, "single", 0, 0, NULL), 0);
	expect("evf create MULTI, 31-byte name, init 1",
	       sceKernelCreateEventFlag(&f, "0123456789abcdef0123456789abcde", 0x21, 0x1, NULL), 0);
	/* the attribute is checked before the name length (measured order) */
	handle tmp = NULL;
	expect("evf attr 0x40 + 32-byte name: EINVAL first",
	       sceKernelCreateEventFlag(&tmp, "0123456789abcdef0123456789abcdef", 0x40, 0, NULL), S_EINVAL);
	expect("evf attr 0x100 + 32-byte name: ENAMETOOLONG",
	       sceKernelCreateEventFlag(&tmp, "0123456789abcdef0123456789abcdef", 0x100, 0, NULL), S_ENAMETOOLONG);
	expect("evf create null handle EINVAL", sceKernelCreateEventFlag(NULL, "x", 0x20, 0, NULL), S_EINVAL);
	expect("evf SHARED accepted", sceKernelCreateEventFlag(&tmp, "shared", 0x121, 0, NULL), 0);
	expect("an event flag is not a semaphore: ESRCH", sceKernelPollSema(tmp, 1), S_ESRCH);
	expect("delete the SHARED flag", sceKernelDeleteEventFlag(tmp), 0);
	expect("null handle ESRCH", sceKernelSetEventFlag(NULL, 1), S_ESRCH);

	/* EINVAL leaves *result_pat and *timeout untouched */
	r = 0x1234;
	to = 777;
	expect("wait bits 0 EINVAL", sceKernelWaitEventFlag(f, 0, OR, &r, &to), S_EINVAL);
	expect("EINVAL: result untouched", (long long)r, 0x1234);
	expect("EINVAL: time untouched", to, 777);
	expect("poll mode 0x31 EINVAL", sceKernelPollEventFlag(f, 1, 0x31, &r), S_EINVAL);
	expect("poll EINVAL: result untouched", (long long)r, 0x1234);

	/* ---- poll, AND / OR, clear modes ---- */
	expect("poll AND 3 on 1: EBUSY", sceKernelPollEventFlag(f, 0x3, AND, &r), S_EBUSY);
	expect("EBUSY reports the pattern", (long long)r, 0x1);
	expect("set 2", sceKernelSetEventFlag(f, 0x2), 0);
	expect("poll AND 3 CLEAR_PAT", sceKernelPollEventFlag(f, 0x3, AND | CLEAR_PAT, &r), 0);
	expect("result = the pattern before the clear", (long long)r, 0x3);
	expect("CLEAR_PAT emptied it", (sceKernelPollEventFlag(f, 0x3, OR, &r), (long long)r), 0);
	expect("bits 0 EINVAL", sceKernelPollEventFlag(f, 0, OR, &r), S_EINVAL);
	expect("mode 0 EINVAL", sceKernelPollEventFlag(f, 1, 0, &r), S_EINVAL);
	expect("mode AND|OR EINVAL", sceKernelPollEventFlag(f, 1, 3, &r), S_EINVAL);
	expect("mode both clears EINVAL", sceKernelPollEventFlag(f, 1, OR | 0x30, &r), S_EINVAL);
	expect("wait mode 0 EINVAL", sceKernelWaitEventFlag(f, 1, 0, &r, NULL), S_EINVAL);
	expect("set 0xf0", sceKernelSetEventFlag(f, 0xF0), 0);
	expect("poll OR 0x0f... CLEAR_ALL", sceKernelPollEventFlag(f, 0x10, OR | CLEAR_ALL, &r), 0);
	expect("CLEAR_ALL left 0", (sceKernelPollEventFlag(f, ~0ull, OR, &r), (long long)r), 0);

	/* ---- clear keeps the bits given (kernel_sync.md 3, "Clear") ---- */
	sceKernelSetEventFlag(f, 0xF0);
	expect("clear(0x30)", sceKernelClearEventFlag(f, 0x30), 0);
	expect("clear kept 0x30", (sceKernelPollEventFlag(f, ~0ull, OR, &r), (long long)r), 0x30);
	/* control: the inverse reading (clear removes the bits given) must be seen as wrong */
	int control_ok = !expect("control (must fail): clear removed 0x30", (long long)r, 0xC0);
	g_bad -= control_ok ? 1 : 0;
	sceKernelClearEventFlag(f, 0);

	/* ---- timeout: ETIMEDOUT, time left 0, the pattern reported ---- */
	sceKernelSetEventFlag(f, 0x4);
	to = 20000;
	double t0 = now_ms();
	expect("wait 0x100 for 20 ms: ETIMEDOUT", sceKernelWaitEventFlag(f, 0x100, OR, &r, &to), S_ETIMEDOUT);
	expect("waited >= 20 ms", now_ms() - t0 >= 19.5, 1);
	expect("time left 0", to, 0);
	expect("ETIMEDOUT reports the pattern", (long long)r, 0x4);
	to = 1000000;
	expect("wait satisfied at once", sceKernelWaitEventFlag(f, 0x4, OR | CLEAR_ALL, &r, &to), 0);
	expect("time left untouched-ish (> 0.9 s)", to > 900000, 1);

	/* ---- set-time ordering: the first CLEAR_ALL waiter consumes, the second keeps waiting ---- */
	struct job a = { .h = f, .bits = 0x1, .mode = OR | CLEAR_ALL }, b = a;
	pthread_create(&t1, NULL, evf_waiter, &a);
	settle();
	pthread_create(&t2, NULL, evf_waiter, &b);
	settle();
	expect("set 1 (two waiters)", sceKernelSetEventFlag(f, 0x1), 0);
	settle();
	expect("first waiter released", a.done && a.ret == 0, 1);
	expect("first waiter's result 1", (long long)a.result, 0x1);
	expect("second still waiting (bits consumed at set time)", b.done, 0);
	expect("set 1 again", sceKernelSetEventFlag(f, 0x1), 0);
	pthread_join(t1, NULL);
	pthread_join(t2, NULL);
	expect("second released by the second set", b.ret, 0);

	/* ---- cancel: waiters ECANCELED with the cancel's value as their result (kernel_sync.md 7
	 * item 1, decided 2026-12-20), pattern = the given one ---- */
	struct job c = { .h = f, .bits = 0x8000, .mode = AND };
	pthread_create(&t1, NULL, evf_waiter, &c);
	settle();
	int n = -1;
	expect("cancel(5)", sceKernelCancelEventFlag(f, 0x5, &n), 0);
	pthread_join(t1, NULL);
	expect("cancel counted 1 waiter", n, 1);
	expect("waiter ECANCELED", c.ret, S_ECANCELED);
	expect("ECANCELED result = the cancel's set value", (long long)c.result, 0x5);
	expect("pattern = 5 after cancel", (sceKernelPollEventFlag(f, ~0ull, OR, &r), (long long)r), 0x5);

	/* ---- single-waiter flag: a second waiter EPERM ---- */
	struct job d = { .h = g, .bits = 0x1, .mode = OR };
	pthread_create(&t1, NULL, evf_waiter, &d);
	settle();
	r = 0x77;
	expect("single flag, second waiter EPERM", sceKernelWaitEventFlag(g, 0x1, OR, &r, NULL), S_EPERM);
	expect("EPERM leaves the result (decided 2026-12-20)", (long long)r, 0x77);
	expect("poll on it EPERM too", sceKernelPollEventFlag(g, 0x1, OR, &r), S_EPERM);

	/* ---- delete with a waiter: EACCES, then the handle is gone ---- */
	expect("delete with a waiter", sceKernelDeleteEventFlag(g), 0);
	pthread_join(t1, NULL);
	expect("waiter EACCES", d.ret, S_EACCES);
	expect("set after delete ESRCH", sceKernelSetEventFlag(g, 1), S_ESRCH);
	expect("delete twice ESRCH", sceKernelDeleteEventFlag(g), S_ESRCH);
	handle garbage = (handle)&g_bad;
	expect("garbage handle ESRCH", sceKernelWaitEventFlag(garbage, 1, OR, &r, NULL), S_ESRCH);
	expect("poll after delete ESRCH", sceKernelPollEventFlag(g, 1, OR, &r), S_ESRCH);
	expect("delete f", sceKernelDeleteEventFlag(f), 0);

	/* ---- semaphores: creation (kernel_sync.md 4, "Create") ---- */
	expect("sema init > max EINVAL", sceKernelCreateSema(&s, "s", 1, 4, 3, NULL), S_EINVAL);
	expect("sema max 0 EINVAL", sceKernelCreateSema(&s, "s", 1, 0, 0, NULL), S_EINVAL);
	expect("sema attr 3 EINVAL", sceKernelCreateSema(&s, "s", 3, 0, 1, NULL), S_EINVAL);
	expect("sema attr 4 EINVAL", sceKernelCreateSema(&s, "s", 4, 0, 1, NULL), S_EINVAL);
	expect("sema null name EINVAL", sceKernelCreateSema(&s, NULL, 1, 0, 1, NULL), S_EINVAL);
	expect("sema null handle EINVAL", sceKernelCreateSema(NULL, "s", 1, 0, 1, NULL), S_EINVAL);
	expect("sema attr 0x103 EINVAL (decided 2026-12-20)", sceKernelCreateSema(&s, "s", 0x103, 0, 1, NULL), S_EINVAL);
	expect("sema negative init EINVAL", sceKernelCreateSema(&s, "s", 1, -1, 1, NULL), S_EINVAL);
	expect("sema attr 0x100 accepted", sceKernelCreateSema(&s, "s", 0x100, 0, 1, NULL), 0);
	expect("a semaphore is not an event flag: ESRCH", sceKernelSetEventFlag(s, 1), S_ESRCH);
	expect("delete the 0x100 sema", sceKernelDeleteSema(s), 0);
	expect("sema delete twice ESRCH", sceKernelDeleteSema(s), S_ESRCH);
	expect("poll a deleted sema ESRCH", sceKernelPollSema(s, 1), S_ESRCH);
	expect("sema create 1/3 (attr 0x101)", sceKernelCreateSema(&s, "s", 0x101, 1, 3, NULL), 0);
	expect("poll 1", sceKernelPollSema(s, 1), 0);
	expect("poll 1 again EBUSY", sceKernelPollSema(s, 1), S_EBUSY);
	expect("signal 3", sceKernelSignalSema(s, 3), 0);
	expect("signal past max EINVAL", sceKernelSignalSema(s, 1), S_EINVAL);
	expect("signal 0 EINVAL", sceKernelSignalSema(s, 0), S_EINVAL);
	expect("wait need 4 > max EINVAL", sceKernelWaitSema(s, 4, NULL), S_EINVAL);
	expect("wait need 0 EINVAL", sceKernelWaitSema(s, 0, NULL), S_EINVAL);
	to = 555;
	expect("wait need -1 EINVAL", sceKernelWaitSema(s, -1, &to), S_EINVAL);
	expect("sema EINVAL: time untouched", to, 555);
	expect("poll need 4 > max EINVAL", sceKernelPollSema(s, 4), S_EINVAL);
	to = 1000000;
	expect("wait 1 at once", sceKernelWaitSema(s, 1, &to), 0);
	expect("sema at once: time untouched", to, 1000000);
	expect("give it back", sceKernelSignalSema(s, 1), 0);
	expect("wait 3 at once", sceKernelWaitSema(s, 3, NULL), 0);
	to = 20000;
	t0 = now_ms();
	expect("wait 1 for 20 ms: ETIMEDOUT", sceKernelWaitSema(s, 1, &to), S_ETIMEDOUT);
	expect("sema waited >= 20 ms", now_ms() - t0 >= 19.5, 1);
	expect("sema time left 0", to, 0);

	/* ---- a waiter needing more is skipped, not blocking later ones (kernel_sync.md 4, "Signal") ---- */
	struct job sa = { .h = s, .need = 2, .tag = 'A' }, sb = { .h = s, .need = 1, .tag = 'B' };
	g_norder = 0;
	pthread_create(&t1, NULL, sema_waiter, &sa);
	settle();
	pthread_create(&t2, NULL, sema_waiter, &sb);
	settle();
	expect("signal 1 (A needs 2, B needs 1)", sceKernelSignalSema(s, 1), 0);
	settle();
	expect("B released past A", sb.done && !sa.done, 1);
	expect("signal 2", sceKernelSignalSema(s, 2), 0);
	pthread_join(t1, NULL);
	pthread_join(t2, NULL);
	expect("A released", sa.ret, 0);
	expect("order B then A", g_order[0] == 'B' && g_order[1] == 'A', 1);

	/* ---- cancel: waiters ECANCELED, count back to init (-1) ---- */
	struct job sc = { .h = s, .need = 1 };
	pthread_create(&t1, NULL, sema_waiter, &sc);
	settle();
	n = -1;
	expect("cancel sema", sceKernelCancelSema(s, -1, &n), 0);
	pthread_join(t1, NULL);
	expect("cancel counted 1", n, 1);
	expect("sema waiter ECANCELED", sc.ret, S_ECANCELED);
	expect("count back to init 1", sceKernelPollSema(s, 1) == 0 && sceKernelPollSema(s, 1) == S_EBUSY, 1);
	expect("cancel past max EINVAL", sceKernelCancelSema(s, 4, NULL), S_EINVAL);

	/* ---- delete with a waiter: EACCES; then ESRCH ---- */
	struct job sd = { .h = s, .need = 1 };
	pthread_create(&t1, NULL, sema_waiter, &sd);
	settle();
	expect("sema delete with a waiter", sceKernelDeleteSema(s), 0);
	pthread_join(t1, NULL);
	expect("sema waiter EACCES", sd.ret, S_EACCES);
	expect("signal after delete ESRCH", sceKernelSignalSema(s, 1), S_ESRCH);

	/* ---- priority order (attr 0x02): the PS5 priority, lower number first ---- */
	expect("sema create prio 0/2", sceKernelCreateSema(&s, "p", 0x02, 0, 2, NULL), 0);
	handle at = NULL, lo = NULL, hi = NULL;
	struct job pl = { .h = s, .need = 1, .tag = 'L' }, ph = { .h = s, .need = 1, .tag = 'H' };
	scePthreadAttrInit(&at);
	scePthreadAttrSetinheritsched(&at, 0);
	scePthreadAttrSetschedparam(&at, &(struct sp){ 700 });
	g_norder = 0;
	expect("create waiter prio 700 (first)", scePthreadCreate(&lo, &at, sema_waiter, &pl, "lo"), 0);
	settle();
	scePthreadAttrSetschedparam(&at, &(struct sp){ 300 });
	expect("create waiter prio 300 (second)", scePthreadCreate(&hi, &at, sema_waiter, &ph, "hi"), 0);
	settle();
	expect("signal 1 (prio)", sceKernelSignalSema(s, 1), 0);
	settle();
	expect("prio 300 released first", ph.done && !pl.done, 1);
	sceKernelSignalSema(s, 1);
	scePthreadJoin(lo, NULL);
	scePthreadJoin(hi, NULL);
	expect("order H then L", g_order[0] == 'H' && g_order[1] == 'L', 1);

	/* event flag TH_PRIO (0x02): the same rule (kernel_sync.md 7 item 6, decided 2026-12-20) */
	handle pf = NULL;
	expect("evf create MULTI|PRIO", sceKernelCreateEventFlag(&pf, "pf", 0x22, 0, NULL), 0);
	struct job el = { .h = pf, .bits = 0x1, .mode = OR | CLEAR_ALL }, eh = el;
	scePthreadAttrSetschedparam(&at, &(struct sp){ 700 });
	expect("evf waiter prio 700 (first)", scePthreadCreate(&lo, &at, evf_waiter, &el, "elo"), 0);
	settle();
	scePthreadAttrSetschedparam(&at, &(struct sp){ 300 });
	expect("evf waiter prio 300 (second)", scePthreadCreate(&hi, &at, evf_waiter, &eh, "ehi"), 0);
	settle();
	expect("evf set 1 (prio)", sceKernelSetEventFlag(pf, 0x1), 0);
	settle();
	expect("evf prio 300 released first", eh.done && !el.done, 1);
	sceKernelSetEventFlag(pf, 0x1);
	scePthreadJoin(lo, NULL);
	scePthreadJoin(hi, NULL);
	expect("evf prio 700 released by the second set", el.ret, 0);
	expect("evf delete pf", sceKernelDeleteEventFlag(pf), 0);
	scePthreadAttrDestroy(&at);
	expect("sema delete", sceKernelDeleteSema(s), 0);

	/* ---- many live objects: no fixed limit (ENOMEM only from a failed allocation); each one
	 * still works and every handle stays valid while the table grows ---- */
	enum { MANY = 9000 };                   /* above the 8192 of the first version */
	static handle many[MANY];
	int made = 0, works = 0, gone = 0;
	for (int i = 0; i < MANY; i++)
		made += (i & 1 ? sceKernelCreateEventFlag(&many[i], "m", 0x20, 0, NULL)
			       : sceKernelCreateSema(&many[i], "m", 0, 0, 1, NULL)) == 0;
	expect("9000 objects created", made, MANY);
	for (int i = 0; i < MANY; i++) {
		if (i & 1)
			works += sceKernelSetEventFlag(many[i], 1ull << (i % 64)) == 0 &&
				 sceKernelPollEventFlag(many[i], ~0ull, OR, &r) == 0 && r == 1ull << (i % 64);
		else
			works += sceKernelSignalSema(many[i], 1) == 0 && sceKernelPollSema(many[i], 1) == 0 &&
				 sceKernelPollSema(many[i], 1) == S_EBUSY;
	}
	expect("each of the 9000 works (its own state)", works, MANY);
	for (int i = 0; i < MANY; i++)
		gone += (i & 1 ? sceKernelDeleteEventFlag(many[i]) : sceKernelDeleteSema(many[i])) == 0;
	expect("all 9000 deleted", gone, MANY);
	expect("a deleted one of them ESRCH", sceKernelSignalSema(many[MANY - 2], 1), S_ESRCH);

	/* ---- exceptions (kernel_exception.c's header; kernel_sync.md 5, "Exceptions") ---- */
	expect("install signal 2 EINVAL", sceKernelInstallExceptionHandler(2, (void *)exc_handler), S_EINVAL);
	expect("install null EINVAL", sceKernelInstallExceptionHandler(30, NULL), S_EINVAL);
	expect("install 30", sceKernelInstallExceptionHandler(30, (void *)exc_handler), 0);
	expect("install 30 again EAGAIN", sceKernelInstallExceptionHandler(30, (void *)exc_handler), (int)0x80020023u);
	handle sp = NULL;
	expect("create spinner", scePthreadCreate(&sp, NULL, t_spin, NULL, "spin"), 0);
	settle();
	expect("raise 29 EINVAL", sceKernelRaiseException(sp, 29), S_EINVAL);
	expect("raise 30 on a running thread", sceKernelRaiseException(sp, 30), 0);
	for (int i = 0; i < 200 && !g_exc_runs; i++)
		usleep(1000);
	expect("handler ran once", g_exc_runs, 1);
	expect("handler got signal 30", g_exc_sig, 30);
	expect("handler ran on the target thread", g_exc_self == sp, 1);
	expect("ctx+0xf8 = the interrupted rsp (inside the target's stack)",
	       g_exc_rsp > g_spin_sp_lo && g_exc_rsp < g_spin_sp_hi, 1);
	/* control: FreeBSD's own ucontext offset (mcontext at +0x10) is not where the rsp is */
	int exc_control_ok = !expect("control (must fail): rsp at FreeBSD's +0xc8",
				     g_exc_rsp_bsd_offset > g_spin_sp_lo && g_exc_rsp_bsd_offset < g_spin_sp_hi, 1);
	g_bad -= exc_control_ok ? 1 : 0;
	control_ok &= exc_control_ok;
	g_spin_stop = 1;
	scePthreadJoin(sp, NULL);
	expect("raise on a joined thread ESRCH", sceKernelRaiseException(sp, 30), S_ESRCH);

	/* deferral: inside a locked section the handler waits for the section's end */
	handle dt = NULL;
	int before = g_exc_runs;
	expect("create deferring thread", scePthreadCreate(&dt, NULL, t_defer, NULL, "defer"), 0);
	while (g_defer_phase != 1)
		usleep(1000);
	expect("raise inside the section", sceKernelRaiseException(dt, 30), 0);
	g_defer_phase = 2;
	scePthreadJoin(dt, NULL);
	expect("not run inside the section", g_defer_runs_inside, before);
	expect("run when the section ended", g_exc_runs, before + 1);

	/* a thread blocked in sceKernelWaitSema can be stopped, and the handler may call the library */
	handle blk = NULL, ws = NULL;
	expect("sema for the blocked thread", sceKernelCreateSema(&ws, "blk", 1, 0, 1, NULL), 0);
	expect("sema the handler signals", sceKernelCreateSema(&g_exc_sema, "hs", 1, 0, 1, NULL), 0);
	expect("create blocked thread", scePthreadCreate(&blk, NULL, t_blocked, ws, "blocked"), 0);
	settle();
	before = g_exc_runs;
	expect("raise on the blocked thread", sceKernelRaiseException(blk, 30), 0);
	to = 1000000;
	expect("the handler signalled from inside the wait", sceKernelWaitSema(g_exc_sema, 1, &to), 0);
	expect("handler ran", g_exc_runs, before + 1);
	expect("blocked thread still waiting", sceKernelSignalSema(ws, 1), 0);
	void *wr = (void *)1;
	scePthreadJoin(blk, &wr);
	expect("its wait then returned 0 (SA_RESTART, the wait went on)", (intptr_t)wr, 0);
	expect("remove 30", sceKernelRemoveExceptionHandler(30), 0);
	expect("remove 2 EINVAL", sceKernelRemoveExceptionHandler(2), S_EINVAL);
	exit_tests(NULL);

	printf("[ksync] %d expectations, %d wrong; control %s\n", g_checks - 1, g_bad,
	       control_ok ? "failed as it must" : "DID NOT FAIL");
	return g_bad || !control_ok;
}
