// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/pthread_thread.c (with libs/pthread_sync.c for the keys)
 * against research/libkernel-spec/threads_lifecycle_tls.md (each expectation names what it checks).
 * Run by `make -C system check`. Exit 0 = every expectation held and the control failed as it must.
 *
 * The test stands in for the loader: one TLS block of ARIEL_TLS_BLOCK bytes ending at the thread
 * pointer (the program's only TLS), a fake executable whose PT_TLS image is EXE_FILESZ bytes of
 * .tdata in EXE_MEMSZ, and a fake module 2 with its own TLS image.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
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
int scePthreadAttrInit(handle *);
int scePthreadAttrDestroy(handle *);
int scePthreadAttrSetstacksize(handle *, size_t);
int scePthreadAttrSetdetachstate(handle *, int);
int scePthreadAttrGetdetachstate(handle *, int *);
int scePthreadAttrSetinheritsched(handle *, int);
struct sp { int prio; };
int scePthreadAttrSetschedparam(handle *, const struct sp *);
int scePthreadAttrGetschedparam(handle *, struct sp *);
int scePthreadAttrSetschedpolicy(handle *, int);
int scePthreadAttrSetaffinity(handle *, uint64_t);
int scePthreadAttrGetaffinity(handle *, uint64_t *);
int scePthreadAttrGet(handle, handle *);
int scePthreadAttrGetstackaddr(handle *, void **);
int scePthreadAttrGetstacksize(handle *, size_t *);
int scePthreadAttrGetstack(handle *, void **, size_t *);
int scePthreadAttrGetguardsize(handle *, size_t *);
int scePthreadGetthreadid(void);
int ariel_pthread_detach(handle);
int ariel_pthread_attr_init(handle *);
int ariel_pthread_attr_destroy(handle *);
int ariel_pthread_attr_setstacksize(handle *, size_t);
int _sigprocmask(int, const uint32_t *, uint32_t *);
int sceKernelIsStack(void *, void **, void **);
int ariel_pthread_sigmask(int, const uint32_t *, uint32_t *);
int scePthreadCreate(handle *, handle *, void *(*)(void *), void *, const char *);
int scePthreadJoin(handle, void **);
int scePthreadDetach(handle);
__attribute__((noreturn)) void scePthreadExit(void *);
/* fix A (research/teardown-freeze.md): the stop's settle, trap.c's, reached by the library through a
 * weak reference; a stand-in that counts its calls in memory shared with the forked children */
static volatile unsigned *g_settled;
void ariel_stop_settle(void)
{
	if (g_settled)
		(*g_settled)++;
}
handle scePthreadSelf(void);
int scePthreadEqual(handle, handle);
int scePthreadGetname(handle, char *);
int scePthreadRename(handle, const char *);
int scePthreadGetschedparam(handle, int *, struct sp *);
int scePthreadSetprio(handle, int);
int scePthreadSetschedparam(handle, int, const struct sp *);
int scePthreadSetaffinity(handle, uint64_t);
int ariel_pthread_create(handle *, handle *, void *(*)(void *), void *);
int ariel_pthread_join(handle, void **);
void *ariel_tls_get_addr(const uint64_t *);
int _sceLibcInternalThreadAtexit(void (*)(void *), void *, void *);
void _sceLibcInternalThreadDtors(void);
int _sceLibcInternalForceTlsDestructor(int);
int _sceKernelRtldThreadAtexitIncrement(const void *);
int scePthreadKeyCreate(int *, void (*)(void *));
/* lot hb2 */
int ariel_pthread_attr_getdetachstate(handle *, int *);
int ariel_pthread_attr_getinheritsched(handle *, int *);
int ariel_pthread_attr_getschedparam(handle *, struct sp *);
int ariel_pthread_attr_getschedpolicy(handle *, int *);
int ariel_pthread_attr_getscope(handle *, int *);
int ariel_pthread_attr_getstackaddr(handle *, void **);
int ariel_pthread_attr_getstacksize(handle *, size_t *);
int ariel_pthread_attr_setinheritsched(handle *, int);
int ariel_pthread_attr_setschedparam(handle *, const struct sp *);
int ariel_pthread_attr_setschedpolicy(handle *, int);
int ariel_pthread_attr_setscope(handle *, int);
int ariel_pthread_attr_setstack(handle *, void *, size_t);
int ariel_sched_get_priority_min(int);
int ariel_sched_get_priority_max(int);
int ariel_pthread_setcanceltype(int, int *);
int scePthreadSetspecific(int, const void *);

#define S_ESRCH ((int)0x80020003u)
#define S_EDEADLK ((int)0x8002000Bu)
#define S_EINVAL ((int)0x80020016u)
#define S_EOPNOTSUPP ((int)0x8002002Du)
#define S_ENAMETOOLONG ((int)0x8002003Fu)

static int g_bad, g_checks;

static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

/* a title-supplied stack: the buffer with sentinels on both sides */
#define TS_SIZE 65536
#define TS_PAD 256
static struct {
	uint8_t below[TS_PAD];
	uint8_t stack[TS_SIZE];
	uint8_t above[TS_PAD];
} g_ts __attribute__((aligned(64)));
static uint8_t *const g_title_stack = g_ts.stack;

static int g_cancel_seen;
static void *t_canceltype(void *a)
{
	(void)a;
	int old = -1;
	ariel_pthread_setcanceltype(0, &old);
	g_cancel_seen = old;            /* a new thread starts deferred, whatever main set */
	return NULL;
}

/* the fake executable and module 2 */
#define EXE_FILESZ 8
#define EXE_MEMSZ 40
#define EXE_ALIGN 8
#define EXE_TLS_SIZE 40         /* round(memsz, align) */
#define MOD_FILESZ 4
#define MOD_MEMSZ 24
static uint8_t g_exe_image[4096] __attribute__((aligned(16)));
static uint8_t g_mod_image[4096] __attribute__((aligned(16)));
static const uint8_t TDATA[EXE_FILESZ] = { 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8 };
static const uint8_t MDATA[MOD_FILESZ] = { 0x5A, 0x5B, 0x5C, 0x5D };

static uint8_t *title_tls(void) { return (uint8_t *)__builtin_thread_pointer() - EXE_TLS_SIZE; }

/* what a title thread sees; filled by the thread, judged by main */
struct seen {
	int tdata_ok, tbss_zero;
	void *mod1_addr, *mod1_want;
	int mod2_image_ok;
	void *mod2_addr;
	handle self;
	int errno_start;
	uint16_t cw;
	int altstack_on;        /* the fault report's alternate stack set on the thread (C4) */
};

static void look(struct seen *s)
{
	uint8_t *t = title_tls();
	s->tdata_ok = !memcmp(t, TDATA, EXE_FILESZ);
	s->tbss_zero = 1;
	for (int i = EXE_FILESZ; i < EXE_MEMSZ; i++)
		s->tbss_zero &= t[i] == 0;
	uint64_t i1[2] = { 1, 4 }, i2[2] = { 2, 0 };
	s->mod1_addr = ariel_tls_get_addr(i1);
	s->mod1_want = t + 4;
	uint8_t *m = ariel_tls_get_addr(i2);
	s->mod2_addr = m;
	s->mod2_image_ok = !memcmp(m, MDATA, MOD_FILESZ) && m[MOD_FILESZ] == 0 && m[MOD_MEMSZ - 1] == 0;
	m[0] = 0xEE;    /* this thread's copy only */
	s->self = scePthreadSelf();
	s->errno_start = ariel_thread()->errno_bsd;
	__asm__ volatile("fnstcw %0" : "=m"(s->cw));
	stack_t ss;
	s->altstack_on = !sigaltstack(NULL, &ss) && !(ss.ss_flags & SS_DISABLE) &&
			 ss.ss_size == ARIEL_ALTSTACK_BYTES;
	/* dirty the title's TLS: the next thread must start clean */
	t[EXE_FILESZ] = 0x77;
}

static void *t_look(void *arg)
{
	look(arg);
	return (void *)0x1234;
}

/* exit order: libc's callback, the thread_local list, the key destructors, then the join sees it */
static char g_order[16];
static int g_norder;
static void note(char c) { g_order[g_norder++] = c; }
static void libc_dtors_cb(void) { note('C'); }
static void tl_dtor(void *o) { note(*(char *)o); }
static void key_dtor(void *o) { note('K'); }
static int g_key;
static char g_tl1 = '1', g_tl2 = '2';

static void deep_exit(int depth)
{
	if (depth == 0)
		scePthreadExit((void *)0xBEEF);
	if (depth < 0)
		return;
	deep_exit(depth - 1);
	note('X');      /* never reached */
	__asm__ volatile("" ::: "memory");      /* keep the frames: no tail call */
}

static void *t_exit(void *arg)
{
	_sceLibcInternalThreadAtexit(tl_dtor, &g_tl1, g_mod_image + 16);
	_sceLibcInternalThreadAtexit(tl_dtor, &g_tl2, g_mod_image + 16);
	scePthreadSetspecific(g_key, (void *)1);
	deep_exit(5);
	note('Y');
	return NULL;
}

static volatile int g_release, g_joiner_started;
static void *t_wait(void *arg)
{
	while (!g_release)
		usleep(1000);
	return arg;
}

static handle g_target;
static void *t_joiner(void *arg)
{
	void *v = NULL;
	g_joiner_started = 1;
	int r = scePthreadJoin(g_target, &v);
	return (void *)(intptr_t)(r ? r : (int)(intptr_t)v);
}

static uint64_t g_affinity_seen;
static void *t_affinity(void *arg)
{
	cpu_set_t c;
	pthread_getaffinity_np(pthread_self(), sizeof c, &c);
	g_affinity_seen = 0;
	for (int i = 0; i < 64; i++)
		if (CPU_ISSET(i, &c))
			g_affinity_seen |= 1ull << i;
	return NULL;
}

/* the stack bounds a GC asks for (IL2CPP: scePthreadAttrGet on itself, then the stack getters) */
struct stack_seen {
	int isstack;
	void *is_lo, *is_hi;
	int get, getaddr, getsize;
	uintptr_t local, lo;
	size_t size;
	int tid;
};
static void *t_stack(void *arg)
{
	struct stack_seen *s = arg;
	volatile int here = 0;
	handle a = NULL;
	scePthreadAttrInit(&a);
	s->get = scePthreadAttrGet(scePthreadSelf(), &a);
	void *lo = NULL;
	s->getaddr = scePthreadAttrGetstackaddr(&a, &lo);
	s->getsize = scePthreadAttrGetstacksize(&a, &s->size);
	s->lo = (uintptr_t)lo;
	s->local = (uintptr_t)&here;
	s->tid = scePthreadGetthreadid();
	s->isstack = sceKernelIsStack((void *)&here, &s->is_lo, &s->is_hi);
	scePthreadAttrDestroy(&a);
	return NULL;
}

/* the signal mask a new thread starts with */
static uint32_t g_child_mask[4];
static void *t_mask(void *arg)
{
	_sigprocmask(1, NULL, g_child_mask);
	return NULL;
}

/* ForceTlsDestructor: the dso word must point to itself */
static void *g_dso_in_mod2;
static int g_forced;
static void forced_dtor(void *o) { g_forced++; }

/* a thread on a title-supplied stack (threads-hb2.md option A) */
struct ts_seen {
	uintptr_t frame;                /* an address in the thread's first frame */
	void *is_lo, *is_hi;            /* sceKernelIsStack on a local */
	void *ag_addr;                  /* scePthreadAttrGet's stack */
	size_t ag_size;
	int tls_ok;                     /* the title's .tdata seen at tp - size */
};
static struct ts_seen g_tss;
static int g_ts_dtor;
static void ts_dtor(void *o) { (void)o; g_ts_dtor++; }

static void *t_on_stack(void *a)
{
	volatile int local = 0;
	g_tss.frame = (uintptr_t)&local;
	sceKernelIsStack((void *)&local, &g_tss.is_lo, &g_tss.is_hi);
	handle ag = NULL;
	scePthreadAttrInit(&ag);
	scePthreadAttrGet(scePthreadSelf(), &ag);
	scePthreadAttrGetstack(&ag, &g_tss.ag_addr, &g_tss.ag_size);
	scePthreadAttrDestroy(&ag);
	g_tss.tls_ok = !memcmp((uint8_t *)__builtin_thread_pointer() - EXE_TLS_SIZE, TDATA, EXE_FILESZ);
	_sceLibcInternalThreadAtexit(ts_dtor, NULL, g_exe_image + 16);
	if (a)
		scePthreadExit((void *)(intptr_t)0x5151);
	return (void *)(intptr_t)0x4242;
}

/* ================== thread cancellation (research/libkernel-spec/threads-cancel.md) ==================
 * Each target thread sets a key whose destructor marks its slot: the destructors run once in the
 * exit work, after a cancel too, so "ended" is seen without a join (a target the library failed to
 * cancel stays blocked, and the test reports it after a bounded wait instead of hanging). A
 * watchdog thread ends the run with a [bad] line if anything hangs past CANCEL_WATCHDOG_S. */
int scePthreadCancel(handle);
int scePthreadMutexLock(handle *);
int scePthreadMutexUnlock(handle *);
int scePthreadCondWait(handle *, handle *);
int scePthreadCondBroadcast(handle *);
int ariel_sem_init(void *, int, unsigned);
int ariel_sem_wait(void *);
int ariel_sem_trywait(void *);
int ariel_sem_post(void *);
int ariel_usleep(unsigned);
int sceKernelUsleep(unsigned);
struct ps5_ts { int64_t tv_sec, tv_nsec; };
int ariel_nanosleep(const struct ps5_ts *, struct ps5_ts *);

#define CANCELED 1                      /* PTHREAD_CANCELED, (void *)1 (AnyPS5 Cancel.hpp:13) */
#define CANCEL_WAIT_MS 2000             /* a cancelled blocked thread ends within this */
#define CANCEL_WATCHDOG_S 60

struct cslot {
	atomic_int ready, ended, dtor_runs, after;      /* after: code past the cancellation point ran */
	handle *unlock_on_exit;         /* a mutex the destructor unlocks (0 = it was held) */
	int unlock_result;
	int rc;                         /* the self-cancel's return */
	void *arg;                      /* the semaphore t_csem waits on */
	uint64_t ended_ns;
};
static int g_ckey;
static void cancel_dtor(void *v)
{
	struct cslot *s = v;
	if (s->unlock_on_exit)
		s->unlock_result = scePthreadMutexUnlock(s->unlock_on_exit);
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	s->ended_ns = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
	atomic_fetch_add(&s->dtor_runs, 1);
	atomic_store(&s->ended, 1);
}
static uint64_t now_ns(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
static void wait_ready(struct cslot *s)
{
	while (!atomic_load(&s->ready))
		usleep(1000);
	usleep(50000);          /* inside its cancellation point by now */
}
/* 1 when the thread ended within ms */
static int wait_ended(struct cslot *s, int ms)
{
	for (int i = 0; i < ms && !atomic_load(&s->ended); i++)
		usleep(1000);
	return atomic_load(&s->ended);
}
/* the thread's join value, or -1 when it did not end (never joined then: it would block) */
static long long ended_value(const char *what, handle h, struct cslot *s)
{
	if (!expect(what, wait_ended(s, CANCEL_WAIT_MS), 1))
		return -1;
	void *v = (void *)-1;
	scePthreadJoin(h, &v);
	return (long long)(intptr_t)v;
}

static handle g_cm, g_cc;               /* the cond test's mutex and cond (static initializers) */
static atomic_int g_cgo;
static void *t_cwait(void *a)
{
	struct cslot *s = a;
	scePthreadSetspecific(g_ckey, s);
	scePthreadMutexLock(&g_cm);
	atomic_store(&s->ready, 1);
	while (!atomic_load(&g_cgo))
		scePthreadCondWait(&g_cc, &g_cm);
	atomic_store(&s->after, 1);
	scePthreadMutexUnlock(&g_cm);
	return (void *)3;
}

static handle g_jtarget;
static void *t_cjoin(void *a)
{
	struct cslot *s = a;
	scePthreadSetspecific(g_ckey, s);
	atomic_store(&s->ready, 1);
	scePthreadJoin(g_jtarget, NULL);
	atomic_store(&s->after, 1);
	return NULL;
}

static uint64_t g_sem_a[2], g_sem_b[2], g_sem_c[2], g_sem_d[2];  /* the title's sem_t: Ariel writes its first 8 bytes */

/* pthread_sync.c's SEM_TEST_HOOKS hook: a cancelled sem_wait stops here, its lock released, until
 * the test has posted (a post that arrives while the waiter is being cancelled) */
extern void (*sem_test_hook)(void);
static atomic_int g_hook_at, g_hook_go;
static void hold_cancelled_waiter(void)
{
	atomic_store(&g_hook_at, 1);
	for (int i = 0; i < CANCEL_WAIT_MS && !atomic_load(&g_hook_go); i++)
		usleep(1000);
}
static void *t_csem(void *a)
{
	struct cslot *s = a;
	scePthreadSetspecific(g_ckey, s);
	atomic_store(&s->ready, 1);
	ariel_sem_wait(s->arg);
	atomic_store(&s->after, 1);
	return (void *)4;
}

static void *t_cusleep(void *a)
{
	struct cslot *s = a;
	scePthreadSetspecific(g_ckey, s);
	atomic_store(&s->ready, 1);
	ariel_usleep(10000000);
	atomic_store(&s->after, 1);
	return NULL;
}

static void *t_cnanosleep(void *a)
{
	struct cslot *s = a;
	scePthreadSetspecific(g_ckey, s);
	atomic_store(&s->ready, 1);
	struct ps5_ts rq = { 10, 0 };
	ariel_nanosleep(&rq, NULL);
	atomic_store(&s->after, 1);
	return NULL;
}

static void *t_ckusleep(void *a)
{
	struct cslot *s = a;
	scePthreadSetspecific(g_ckey, s);
	atomic_store(&s->ready, 1);
	sceKernelUsleep(200000);
	atomic_store(&s->after, 1);
	return NULL;
}

static atomic_int g_spin_stop;
static void *t_cspin(void *a)
{
	struct cslot *s = a;
	scePthreadSetspecific(g_ckey, s);
	atomic_store(&s->ready, 1);
	while (!atomic_load(&g_spin_stop))
		;
	ariel_usleep(500);              /* at most 1 ms: checked before and after */
	atomic_store(&s->after, 1);
	return NULL;
}

static handle g_sm, g_sc;
static void *t_cself(void *a)
{
	struct cslot *s = a;
	scePthreadSetspecific(g_ckey, s);
	s->rc = scePthreadCancel(scePthreadSelf());
	atomic_store(&s->ready, 1);     /* still running after its own cancel */
	scePthreadMutexLock(&g_sm);
	scePthreadCondWait(&g_sc, &g_sm);
	atomic_store(&s->after, 1);
	scePthreadMutexUnlock(&g_sm);
	return NULL;
}

int sceKernelNanosleep(const struct ps5_ts *, struct ps5_ts *);
static void *t_cnano0(void *a)
{
	struct cslot *s = a;
	scePthreadSetspecific(g_ckey, s);
	s->rc = scePthreadCancel(scePthreadSelf());
	struct ps5_ts zero = { 0, 0 };
	sceKernelNanosleep(&zero, NULL);
	atomic_store(&s->after, 1);
	return NULL;
}

static void *t_creturn(void *a)
{
	struct cslot *s = a;
	scePthreadSetspecific(g_ckey, s);
	return (void *)7;
}

/* a second joiner with its own cancel pending (research/clean-room/pthread.md 3.3, FreeBSD's order):
 * the join answers EOPNOTSUPP before its cancellation point, so the thread runs on to the next one */
static handle g_j2target;
static void *t_cjoin2(void *a)
{
	struct cslot *s = a;
	scePthreadSetspecific(g_ckey, s);
	scePthreadCancel(scePthreadSelf());
	s->rc = scePthreadJoin(g_j2target, NULL);
	atomic_store(&s->after, 1);     /* ran past the failed join */
	ariel_usleep(1000);             /* the next cancellation point: ends here */
	atomic_store(&s->ready, 2);
	return NULL;
}

/* a key destructor that waits on a cond inside the exit work; a cancel then has no effect on it
 * (research/clean-room/pthread.md 3.4, "once exiting, never again") */
static handle g_xm, g_xc;
static atomic_int g_x_in, g_x_go, g_x_done;
static int g_xkey;
static void exit_wait_dtor(void *v)
{
	(void)v;
	scePthreadMutexLock(&g_xm);
	atomic_store(&g_x_in, 1);
	while (!atomic_load(&g_x_go))
		scePthreadCondWait(&g_xc, &g_xm);
	scePthreadMutexUnlock(&g_xm);
	atomic_store(&g_x_done, 1);
}
static void *t_cexitwait(void *a)
{
	(void)a;
	scePthreadSetspecific(g_xkey, &g_xkey);
	return (void *)9;
}

static void *cancel_watchdog(void *a)
{
	(void)a;
	sleep(CANCEL_WATCHDOG_S);
	printf("[bad] cancellation tests still running after %d s (a hang)\n", CANCEL_WATCHDOG_S);
	fflush(stdout);
	_exit(1);
}

static void cancel_tests(void)
{
	pthread_t wd;
	pthread_create(&wd, NULL, cancel_watchdog, NULL);
	pthread_detach(wd);
	g_ariel.thread_dtors = NULL;    /* the exit-order note buffer is the lifecycle tests' */
	expect("cancel: key", scePthreadKeyCreate(&g_ckey, cancel_dtor), 0);
	handle h = NULL, h2 = NULL;
	void *v = NULL;

	/* the return codes (PT:1478-1493) */
	expect("cancel NULL: EINVAL", scePthreadCancel(NULL), S_EINVAL);
	handle garbage = (handle)(uintptr_t)0xDEADBEEF0ull;
	expect("cancel unknown handle: ESRCH", scePthreadCancel(garbage), S_ESRCH);
	struct cslot fin = { 0 };
	expect("create (returns 7)", scePthreadCreate(&h, NULL, t_creturn, &fin, "c-ret"), 0);
	expect("  finished", wait_ended(&fin, CANCEL_WAIT_MS), 1);
	usleep(20000);                  /* past the publication of its value */
	expect("cancel finished, not joined: 0", scePthreadCancel(h), 0);
	expect("  join value is its own return 7, not 1", (scePthreadJoin(h, &v), (intptr_t)v), 7);
	expect("cancel a joined thread: ESRCH", scePthreadCancel(h), S_ESRCH);
	/* detached and finished: the last reference gone in AnyPS5 (Thread.cpp:984-995, 1131, 1390-1395) */
	struct cslot dfin = { 0 };
	expect("create (detached, returns 7)", scePthreadCreate(&h, NULL, t_creturn, &dfin, "c-dret"), 0);
	expect("  detach", scePthreadDetach(h), 0);
	expect("  finished", wait_ended(&dfin, CANCEL_WAIT_MS), 1);
	usleep(20000);
	expect("cancel detached and finished: ESRCH", scePthreadCancel(h), S_ESRCH);
	/* sceKernelNanosleep {0, 0} is still checked (SleepUntilComplete(0), Time.cpp:361-365) */
	struct cslot nz = { 0 };
	expect("create (self-cancel, nanosleep 0)", scePthreadCreate(&h, NULL, t_cnano0, &nz, "c-nano0"), 0);
	expect("  joins with 1", ended_value("  nanosleep-0 ended", h, &nz), CANCELED);
	expect("  nothing past sceKernelNanosleep(0) ran", atomic_load(&nz.after), 0);

	/* cond wait (Cond.cpp:122-127, 152): ends at once, holding the mutex; the canceller holds the
	 * same mutex while it cancels; another waiter on the cond still works */
	struct cslot ca = { 0 }, cb = { 0 };
	ca.unlock_on_exit = &g_cm;
	ca.unlock_result = -1;
	expect("create (cond waiter A)", scePthreadCreate(&h, NULL, t_cwait, &ca, "c-condA"), 0);
	wait_ready(&ca);
	expect("create (cond waiter B)", scePthreadCreate(&h2, NULL, t_cwait, &cb, "c-condB"), 0);
	wait_ready(&cb);
	scePthreadMutexLock(&g_cm);
	expect("cancel A in scePthreadCondWait: 0", scePthreadCancel(h), 0);
	scePthreadMutexUnlock(&g_cm);
	expect("  A joins with 1", ended_value("  A ended", h, &ca), CANCELED);
	expect("  A held the mutex at exit (its destructor unlocked it)", ca.unlock_result, 0);
	expect("  A ran nothing past the wait", atomic_load(&ca.after), 0);
	expect("  A's key destructor ran once", atomic_load(&ca.dtor_runs), 1);
	expect("  B still waiting", atomic_load(&cb.ended), 0);
	scePthreadMutexLock(&g_cm);
	atomic_store(&g_cgo, 1);
	scePthreadCondBroadcast(&g_cc);
	scePthreadMutexUnlock(&g_cm);
	expect("  B woken by the title: its own value 3", ended_value("  B ended", h2, &cb), 3);

	/* join (PT:1346-1353): the joining mark cleared, so the target can be joined again */
	struct cslot jw = { 0 }, jj = { 0 };
	expect("sem init a", ariel_sem_init(g_sem_a, 0, 0), 0);
	expect("sem init b", ariel_sem_init(g_sem_b, 0, 0), 0);
	jw.arg = g_sem_b;
	expect("create (join target, in sem_wait)", scePthreadCreate(&g_jtarget, NULL, t_csem, &jw, "c-jtarget"), 0);
	wait_ready(&jw);
	expect("create (joiner)", scePthreadCreate(&h, NULL, t_cjoin, &jj, "c-joiner"), 0);
	wait_ready(&jj);
	uint64_t t0 = now_ns();
	expect("cancel the joiner in scePthreadJoin: 0", scePthreadCancel(h), 0);
	expect("  joiner joins with 1", ended_value("  joiner ended", h, &jj), CANCELED);
	expect("  within the bound", (now_ns() - t0) < CANCEL_WAIT_MS * 1000000ull, 1);
	expect("  its key destructor ran once", atomic_load(&jj.dtor_runs), 1);
	expect("  the target still runs", atomic_load(&jw.ended), 0);
	expect("  post sem b", ariel_sem_post(g_sem_b), 0);
	expect("  the target joins again (mark cleared): its own value 4", ended_value("  target ended", g_jtarget, &jw), 4);

	/* sem_wait (Sem.cpp:104-115): the count stays for the next taker */
	struct cslot sw = { 0 };
	sw.arg = g_sem_a;
	expect("create (sem_wait)", scePthreadCreate(&h, NULL, t_csem, &sw, "c-sem"), 0);
	wait_ready(&sw);
	expect("cancel in sem_wait: 0", scePthreadCancel(h), 0);
	expect("  joins with 1", ended_value("  sem waiter ended", h, &sw), CANCELED);
	expect("  sem post", ariel_sem_post(g_sem_a), 0);
	expect("  the count is still there (trywait 0)", ariel_sem_trywait(g_sem_a), 0);

	/* sem_wait: a post that lands while the waiter is being cancelled (forced by the hook) is not
	 * taken by it (research/clean-room/pthread.md 3.2) */
	struct cslot sr = { 0 };
	sr.arg = g_sem_d;
	expect("sem init d", ariel_sem_init(g_sem_d, 0, 0), 0);
	expect("create (sem_wait, post during its cancel)", scePthreadCreate(&h, NULL, t_csem, &sr, "c-semrace"), 0);
	wait_ready(&sr);
	sem_test_hook = hold_cancelled_waiter;
	expect("cancel in sem_wait: 0", scePthreadCancel(h), 0);
	for (int i = 0; i < CANCEL_WAIT_MS && !atomic_load(&g_hook_at); i++)
		usleep(1000);
	expect("  the waiter is acting on the cancel", atomic_load(&g_hook_at), 1);
	if (!atomic_load(&g_hook_at))
		atomic_store(&g_hook_go, 1);    /* never held (a broken library): the post must not block it */
	expect("  post during the cancel", ariel_sem_post(g_sem_d), 0);
	atomic_store(&g_hook_go, 1);
	expect("  joins with 1", ended_value("  racing sem waiter ended", h, &sr), CANCELED);
	sem_test_hook = NULL;
	expect("  the cancelled waiter took no count (trywait 0)", ariel_sem_trywait(g_sem_d), 0);

	/* usleep and nanosleep above 1 ms are woken (Time.cpp:342-359) */
	struct cslot us = { 0 }, ns = { 0 };
	expect("create (usleep 10 s)", scePthreadCreate(&h, NULL, t_cusleep, &us, "c-usleep"), 0);
	wait_ready(&us);
	t0 = now_ns();
	expect("cancel in usleep: 0", scePthreadCancel(h), 0);
	expect("  joins with 1", ended_value("  usleep ended", h, &us), CANCELED);
	expect("  woken, well before 10 s", (us.ended_ns - t0) < CANCEL_WAIT_MS * 1000000ull, 1);
	expect("create (nanosleep 10 s)", scePthreadCreate(&h, NULL, t_cnanosleep, &ns, "c-nanosleep"), 0);
	wait_ready(&ns);
	t0 = now_ns();
	expect("cancel in nanosleep: 0", scePthreadCancel(h), 0);
	expect("  joins with 1", ended_value("  nanosleep ended", h, &ns), CANCELED);
	expect("  woken, well before 10 s", (ns.ended_ns - t0) < CANCEL_WAIT_MS * 1000000ull, 1);

	/* sceKernelUsleep: not woken, the cancel acted on right after it (Time.cpp:361-369). The
	 * thread is cancelled 50 ms into a 200 ms sleep: it must end no sooner than 100 ms later
	 * (150 ms left, 50 ms of scheduling slack) */
	struct cslot ku = { 0 };
	expect("create (sceKernelUsleep 200 ms)", scePthreadCreate(&h, NULL, t_ckusleep, &ku, "c-kusleep"), 0);
	wait_ready(&ku);
	t0 = now_ns();
	expect("cancel in sceKernelUsleep: 0", scePthreadCancel(h), 0);
	expect("  joins with 1", ended_value("  sceKernelUsleep ended", h, &ku), CANCELED);
	expect("  not woken (ended >= 100 ms after the cancel)", (ku.ended_ns - t0) >= 100000000ull, 1);
	expect("  nothing past the sleep ran", atomic_load(&ku.after), 0);

	/* no cancellation point, no effect: a spinning thread runs on until it reaches one */
	struct cslot sp = { 0 };
	expect("create (spinning)", scePthreadCreate(&h, NULL, t_cspin, &sp, "c-spin"), 0);
	wait_ready(&sp);
	expect("cancel a spinning thread: 0", scePthreadCancel(h), 0);
	usleep(100000);
	expect("  still running 100 ms later", atomic_load(&sp.ended), 0);
	atomic_store(&g_spin_stop, 1);
	expect("  ends at its usleep(500) with 1", ended_value("  spinner ended", h, &sp), CANCELED);
	expect("  nothing past the usleep ran", atomic_load(&sp.after), 0);

	/* self-cancel: 0, acted on at the next cancellation point (a cond wait) */
	struct cslot sc = { 0 };
	sc.unlock_on_exit = &g_sm;
	sc.unlock_result = -1;
	expect("create (self-cancel)", scePthreadCreate(&h, NULL, t_cself, &sc, "c-self"), 0);
	expect("  joins with 1", ended_value("  self-cancelled ended", h, &sc), CANCELED);
	expect("  ran on after its own cancel", atomic_load(&sc.ready), 1);
	expect("  scePthreadCancel(self): 0", sc.rc, 0);
	expect("  held the mutex at exit (its destructor unlocked it)", sc.unlock_result, 0);
	expect("  nothing past the wait ran", atomic_load(&sc.after), 0);
	expect("  its key destructor ran once", atomic_load(&sc.dtor_runs), 1);

	/* every key destructor ran exactly once */
	expect("key destructors once each",
	       atomic_load(&us.dtor_runs) + atomic_load(&ns.dtor_runs) + atomic_load(&ku.dtor_runs) +
		       atomic_load(&sp.dtor_runs) + atomic_load(&sw.dtor_runs) + atomic_load(&fin.dtor_runs) +
		       atomic_load(&jw.dtor_runs) + atomic_load(&cb.dtor_runs), 8);

	/* a second joiner with a cancel pending: EOPNOTSUPP, runs on, ends at its next point */
	struct cslot xt = { 0 }, xj = { 0 }, x2 = { 0 };
	xt.arg = g_sem_c;
	expect("sem init c", ariel_sem_init(g_sem_c, 0, 0), 0);
	expect("create (join target 2, in sem_wait)", scePthreadCreate(&g_j2target, NULL, t_csem, &xt, "c-j2target"), 0);
	wait_ready(&xt);
	g_jtarget = g_j2target;
	expect("create (first joiner)", scePthreadCreate(&h, NULL, t_cjoin, &xj, "c-joiner1"), 0);
	wait_ready(&xj);
	x2.rc = -1;
	expect("create (second joiner, self-cancelled)", scePthreadCreate(&h2, NULL, t_cjoin2, &x2, "c-joiner2"), 0);
	expect("  joins with 1", ended_value("  second joiner ended", h2, &x2), CANCELED);
	expect("  its join answered EOPNOTSUPP", x2.rc, S_EOPNOTSUPP);
	expect("  it ran on past the failed join", atomic_load(&x2.after), 1);
	expect("  nothing past its usleep ran", atomic_load(&x2.ready), 0);
	expect("  the first joiner still waits", atomic_load(&xj.ended), 0);
	expect("  post sem c", ariel_sem_post(g_sem_c), 0);
	expect("  the first joiner ends: its own value 0", ended_value("  first joiner ended", h, &xj), 0);
	expect("  the target ended: its own value 4", atomic_load(&xt.ended), 1);

	/* a cancel of a thread blocked in a cond wait inside its own exit work */
	expect("cancel: key 2", scePthreadKeyCreate(&g_xkey, exit_wait_dtor), 0);
	handle hx = NULL;
	expect("create (destructor waits)", scePthreadCreate(&hx, NULL, t_cexitwait, NULL, "c-exitwait"), 0);
	for (int i = 0; i < CANCEL_WAIT_MS && !atomic_load(&g_x_in); i++)
		usleep(1000);
	usleep(50000);                  /* inside the destructor's cond wait by now */
	expect("  the destructor is waiting", atomic_load(&g_x_in), 1);
	expect("cancel a thread in its exit work: 0 (returns)", scePthreadCancel(hx), 0);
	usleep(100000);
	expect("  the destructor still waits (not ended early)", atomic_load(&g_x_done), 0);
	scePthreadMutexLock(&g_xm);
	atomic_store(&g_x_go, 1);
	scePthreadCondBroadcast(&g_xc);
	scePthreadMutexUnlock(&g_xm);
	void *xv = NULL;
	expect("  joins", scePthreadJoin(hx, &xv), 0);
	expect("  the destructor finished", atomic_load(&g_x_done), 1);
	expect("  its own value 9, not 1", (intptr_t)xv, 9);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	/* the loader's part: modules and the main thread */
	memcpy(g_exe_image + 64, TDATA, EXE_FILESZ);
	memcpy(g_mod_image + 64, MDATA, MOD_FILESZ);
	g_ariel.mods[1] = (struct ariel_module){ .name = "exe", .base = g_exe_image, .span = sizeof g_exe_image,
						 .tls_image = g_exe_image + 64, .tls_filesz = EXE_FILESZ,
						 .tls_memsz = EXE_MEMSZ, .tls_align = EXE_ALIGN };
	g_ariel.mods[2] = (struct ariel_module){ .name = "mod", .base = g_mod_image, .span = sizeof g_mod_image,
						 .tls_image = g_mod_image + 64, .tls_filesz = MOD_FILESZ,
						 .tls_memsz = MOD_MEMSZ, .tls_align = 16 };
	g_ariel.nmods = 2;
	g_ariel.title_tls_size = EXE_TLS_SIZE;
	g_ariel.thread_dtors = (void *)libc_dtors_cb;
	if ((uint8_t *)g_block + ARIEL_TLS_BLOCK != (uint8_t *)__builtin_thread_pointer()) {
		printf("[fail] the test's TLS block does not end at the thread pointer\n");
		return 1;
	}
	ariel_title_tls_init();
	if (ariel_threads_init_main())
		return 1;
	handle main_h = scePthreadSelf();
	/* `test_threads cancel`: the cancellation tests alone (the library controls run them) */
	if (argc > 1 && !strcmp(argv[1], "cancel")) {
		cancel_tests();
		printf("[threads] cancel: %d expectations, %d wrong\n", g_checks, g_bad);
		return g_bad != 0;
	}

	/* control: expect() must see the .tdata read 8 bytes off (tp - size - 8) */
	int control_ok = !expect("control (must fail)", !memcmp(title_tls() - 8, TDATA, EXE_FILESZ), 1);
	g_bad -= !control_ok ? 0 : 1;

	/* attributes: defaults and setters (Summary table) */
	handle a = NULL;
	int ds = -1;
	struct sp p = { 0 };
	uint64_t mask = 0;
	expect("attr init", scePthreadAttrInit(&a), 0);
	expect("default detach", (scePthreadAttrGetdetachstate(&a, &ds), ds), 0);
	expect("default prio 700", (scePthreadAttrGetschedparam(&a, &p), p.prio), 700);
	expect("default mask 0x1fff", (long long)(scePthreadAttrGetaffinity(&a, &mask), mask), 0x1FFF);
	expect("stacksize 16383 EINVAL", scePthreadAttrSetstacksize(&a, 16383), S_EINVAL);
	expect("stacksize 16384", scePthreadAttrSetstacksize(&a, 16384), 0);
	size_t sz = 0, gs = 0;
	void *sa = (void *)1;
	expect("getstacksize = set", (long long)(scePthreadAttrGetstacksize(&a, &sz), sz), 16384);
	expect("getstackaddr before AttrGet: NULL", (intptr_t)(scePthreadAttrGetstackaddr(&a, &sa), sa), 0);
	expect("getguardsize default 0x1000", (long long)(scePthreadAttrGetguardsize(&a, &gs), gs), 0x1000);
	expect("getstack pair", (sa = (void *)1, scePthreadAttrGetstack(&a, &sa, &sz) * 2 + (sa != NULL)), 0);
	expect("getstackaddr null EINVAL", scePthreadAttrGetstackaddr(&a, NULL), S_EINVAL);
	expect("getstacksize null EINVAL", scePthreadAttrGetstacksize(&a, NULL), S_EINVAL);
	expect("getstack null size EINVAL", scePthreadAttrGetstack(&a, &sa, NULL), S_EINVAL);
	expect("detachstate 2 EINVAL", scePthreadAttrSetdetachstate(&a, 2), S_EINVAL);
	expect("inherit 1 ENOTSUP", scePthreadAttrSetinheritsched(&a, 1), S_EOPNOTSUPP);
	expect("prio 255 ENOTSUP", scePthreadAttrSetschedparam(&a, &(struct sp){ 255 }), S_EOPNOTSUPP);
	expect("prio 768 ENOTSUP", scePthreadAttrSetschedparam(&a, &(struct sp){ 768 }), S_EOPNOTSUPP);
	expect("null param ENOTSUP", scePthreadAttrSetschedparam(&a, NULL), S_EOPNOTSUPP);
	expect("policy 2 ENOTSUP", scePthreadAttrSetschedpolicy(&a, 2), S_EOPNOTSUPP);
	expect("getdetachstate null EINVAL", scePthreadAttrGetdetachstate(&a, NULL), S_EINVAL);
	expect("attr destroy", scePthreadAttrDestroy(&a), 0);
	expect("destroy clears the slot", (intptr_t)a, 0);
	expect("destroy null slot EINVAL", scePthreadAttrDestroy(&a), S_EINVAL);
	handle garbage = (handle)(uintptr_t)0xDEADBEEF0ull;
	expect("destroy garbage EINVAL", scePthreadAttrDestroy(&garbage), S_EINVAL);
	expect("setter on garbage EINVAL", scePthreadAttrSetdetachstate(&garbage, 0), S_EINVAL);
	expect("getstackaddr on garbage EINVAL", scePthreadAttrGetstackaddr(&garbage, &sa), S_EINVAL);
	expect("getstacksize on garbage EINVAL", scePthreadAttrGetstacksize(&garbage, &sz), S_EINVAL);

	/* POSIX attribute names: same object, bare errno (AnyPS5 P/Posix/Attr.cpp:17-20,98-101,144-147) */
	handle pa = NULL;
	expect("POSIX attr init", ariel_pthread_attr_init(&pa), 0);
	expect("POSIX setstacksize 16383: bare EINVAL 22", ariel_pthread_attr_setstacksize(&pa, 16383), 22);
	expect("POSIX setstacksize 1 MiB", ariel_pthread_attr_setstacksize(&pa, 1 << 20), 0);
	expect("seen by the sce getter", (long long)(scePthreadAttrGetstacksize(&pa, &sz), sz), 1 << 20);
	expect("POSIX attr destroy", ariel_pthread_attr_destroy(&pa), 0);
	expect("POSIX attr destroy again: bare EINVAL 22", ariel_pthread_attr_destroy(&pa), 22);
	expect("POSIX attr init null: bare EINVAL 22", ariel_pthread_attr_init(NULL), 22);

	/* lot hb2 (threads-hb2.md): the POSIX attribute getters and setters, bare errno (AnyPS5
	 * P/Posix/Attr.cpp:56-180) */
	handle h = NULL;
	int iv = -1;
	struct sp hp = { 0 };
	void *hv = (void *)1;
	expect("hb2 attr init", ariel_pthread_attr_init(&h), 0);
	expect("getdetachstate default 0", (ariel_pthread_attr_getdetachstate(&h, &iv), iv), 0);
	expect("getinheritsched default 4", (ariel_pthread_attr_getinheritsched(&h, &iv), iv), 4);
	expect("getschedparam default 700", (ariel_pthread_attr_getschedparam(&h, &hp), hp.prio), 700);
	expect("getschedpolicy default 1 (FIFO)", (ariel_pthread_attr_getschedpolicy(&h, &iv), iv), 1);
	expect("getscope default 2 (system)", (ariel_pthread_attr_getscope(&h, &iv), iv), 2);
	expect("getstackaddr default NULL", (intptr_t)(ariel_pthread_attr_getstackaddr(&h, &hv), hv), 0);
	expect("getstacksize default 64 KiB", (long long)(ariel_pthread_attr_getstacksize(&h, &sz), sz), 65536);
	expect("getdetachstate null out 22", ariel_pthread_attr_getdetachstate(&h, NULL), 22);
	expect("getinheritsched null out 22", ariel_pthread_attr_getinheritsched(&h, NULL), 22);
	expect("getschedparam null out 22", ariel_pthread_attr_getschedparam(&h, NULL), 22);
	expect("getschedpolicy null out 22", ariel_pthread_attr_getschedpolicy(&h, NULL), 22);
	expect("getscope null out 22", ariel_pthread_attr_getscope(&h, NULL), 22);
	expect("getstackaddr null out 22", ariel_pthread_attr_getstackaddr(&h, NULL), 22);
	expect("getstacksize null out 22", ariel_pthread_attr_getstacksize(&h, NULL), 22);
	expect("getscope null attr 22", ariel_pthread_attr_getscope(NULL, &iv), 22);
	expect("getscope garbage attr 22", ariel_pthread_attr_getscope(&garbage, &iv), 22);
	expect("setinheritsched 0", ariel_pthread_attr_setinheritsched(&h, 0), 0);
	expect("  read back 0", (ariel_pthread_attr_getinheritsched(&h, &iv), iv), 0);
	expect("setinheritsched 1: ENOTSUP 45", ariel_pthread_attr_setinheritsched(&h, 1), 45);
	expect("setschedpolicy 3 (RR)", ariel_pthread_attr_setschedpolicy(&h, 3), 0);
	expect("  read back 3", (ariel_pthread_attr_getschedpolicy(&h, &iv), iv), 3);
	expect("setschedpolicy 0: 45", ariel_pthread_attr_setschedpolicy(&h, 0), 45);
	expect("setschedpolicy 4: 45", ariel_pthread_attr_setschedpolicy(&h, 4), 45);
	expect("setschedpolicy 2 (SCHED_OTHER) accepted", ariel_pthread_attr_setschedpolicy(&h, 2), 0);
	expect("  under 2 any priority: 100", ariel_pthread_attr_setschedparam(&h, &(struct sp){ 100 }), 0);
	expect("  read back 100", (ariel_pthread_attr_getschedparam(&h, &hp), hp.prio), 100);
	expect("  the sce setter still refuses 2", scePthreadAttrSetschedpolicy(&h, 2), S_EOPNOTSUPP);
	expect("setschedpolicy 3 again", ariel_pthread_attr_setschedpolicy(&h, 3), 0);
	expect("setschedparam 256", ariel_pthread_attr_setschedparam(&h, &(struct sp){ 256 }), 0);
	expect("  read back 256", (ariel_pthread_attr_getschedparam(&h, &hp), hp.prio), 256);
	expect("setschedparam 767", ariel_pthread_attr_setschedparam(&h, &(struct sp){ 767 }), 0);
	expect("setschedparam 255: 45", ariel_pthread_attr_setschedparam(&h, &(struct sp){ 255 }), 45);
	expect("setschedparam 768: 45", ariel_pthread_attr_setschedparam(&h, &(struct sp){ 768 }), 45);
	expect("setschedparam null: 45", ariel_pthread_attr_setschedparam(&h, NULL), 45);
	expect("  kept 767", (ariel_pthread_attr_getschedparam(&h, &hp), hp.prio), 767);
	expect("setscope 0", ariel_pthread_attr_setscope(&h, 0), 0);
	expect("  read back 0", (ariel_pthread_attr_getscope(&h, &iv), iv), 0);
	expect("setscope 1: EINVAL 22", ariel_pthread_attr_setscope(&h, 1), 22);
	expect("setscope 2", ariel_pthread_attr_setscope(&h, 2), 0);
	expect("setstack null addr: 22", ariel_pthread_attr_setstack(&h, NULL, 65536), 22);
	expect("setstack 16383 bytes: 22", ariel_pthread_attr_setstack(&h, g_title_stack, 16383), 22);
	expect("  not recorded", (intptr_t)(ariel_pthread_attr_getstackaddr(&h, &hv), hv), 0);
	expect("setstack 16384 bytes", ariel_pthread_attr_setstack(&h, g_title_stack, 16384), 0);
	expect("  getstackaddr = the given low byte",
	       (intptr_t)(ariel_pthread_attr_getstackaddr(&h, &hv), hv), (intptr_t)g_title_stack);
	expect("  getstacksize = the given size",
	       (long long)(ariel_pthread_attr_getstacksize(&h, &sz), sz), 16384);
	expect("setstack on garbage: 22", ariel_pthread_attr_setstack(&garbage, g_title_stack, 65536), 22);
	expect("hb2 attr destroy", ariel_pthread_attr_destroy(&h), 0);
	/* a thread on the title's buffer (option A): it runs inside it, reports it, writes nothing
	 * outside it, returns and exits through scePthreadExit, runs its thread_local destructor */
	memset(g_ts.below, 0xB5, TS_PAD);
	memset(g_ts.above, 0xA5, TS_PAD);
	handle tsa = NULL, tst = NULL;
	void *tsr = NULL;
	expect("title stack: attr", ariel_pthread_attr_init(&tsa), 0);
	expect("title stack: setstack 64 KiB", ariel_pthread_attr_setstack(&tsa, g_title_stack, TS_SIZE), 0);
	for (int pass = 0; pass < 2; pass++) {
		memset(&g_tss, 0, sizeof g_tss);
		g_ts_dtor = 0;
		expect("title stack: create", scePthreadCreate(&tst, &tsa, t_on_stack, (void *)(intptr_t)pass,
							     pass ? "own-stack-exit" : "own-stack"), 0);
		expect("title stack: join", scePthreadJoin(tst, &tsr), 0);
		expect(pass ? "  scePthreadExit's value" : "  the entry's return value", (intptr_t)tsr,
		       pass ? 0x5151 : 0x4242);
		expect("  its frame inside the buffer",
		       g_tss.frame >= (uintptr_t)g_title_stack && g_tss.frame < (uintptr_t)g_title_stack + TS_SIZE, 1);
		expect("  sceKernelIsStack low = the buffer", (intptr_t)g_tss.is_lo, (intptr_t)g_title_stack);
		expect("  sceKernelIsStack high = its end", (intptr_t)g_tss.is_hi, (intptr_t)(g_title_stack + TS_SIZE));
		expect("  scePthreadAttrGet's stack = the buffer", (intptr_t)g_tss.ag_addr, (intptr_t)g_title_stack);
		expect("  scePthreadAttrGet's size = the buffer's", (long long)g_tss.ag_size, TS_SIZE);
		expect("  the title's TLS seen", g_tss.tls_ok, 1);
		expect("  thread_local destructor ran", g_ts_dtor, 1);
		int below_ok = 1, above_ok = 1;
		for (int i = 0; i < TS_PAD; i++) {
			below_ok &= g_ts.below[i] == 0xB5;
			above_ok &= g_ts.above[i] == 0xA5;
		}
		expect("  nothing written below the buffer", below_ok, 1);
		expect("  nothing written above the buffer", above_ok, 1);
	}
	/* control 3: the same thread without the buffer runs on Ariel's stack; the frame-inside check
	 * must see it */
	memset(&g_tss, 0, sizeof g_tss);
	expect("control 3: create without the buffer", scePthreadCreate(&tst, NULL, t_on_stack, NULL, "host-stack"), 0);
	expect("control 3: join", scePthreadJoin(tst, NULL), 0);
	g_checks++;
	int control3_ok = !(g_tss.frame >= (uintptr_t)g_title_stack && g_tss.frame < (uintptr_t)g_title_stack + TS_SIZE);
	if (!control3_ok)
		printf("[bad] control 3 did not fail: a thread without the buffer ran inside it\n");
	g_bad += !control3_ok;
	expect("title stack: attr destroy", ariel_pthread_attr_destroy(&tsa), 0);

	/* sched_get_priority_min / _max (System/src/Process.cpp:993-1007): -1 and errno EINVAL */
	expect("priority min FIFO 256", ariel_sched_get_priority_min(1), 256);
	expect("priority max RR 767", ariel_sched_get_priority_max(3), 767);
	ariel_thread()->errno_bsd = 0;
	expect("priority min policy 2: -1", ariel_sched_get_priority_min(2), -1);
	expect("  errno EINVAL 22", ariel_thread()->errno_bsd, 22);
	ariel_thread()->errno_bsd = 0;
	expect("priority max policy 0: -1", ariel_sched_get_priority_max(0), -1);
	expect("  errno EINVAL 22", ariel_thread()->errno_bsd, 22);

	/* pthread_setcanceltype (P/src/Thread.cpp:1604-1615): 0 / 2, the old type, per thread */
	int ct = -1;
	expect("canceltype 2", ariel_pthread_setcanceltype(2, &ct), 0);
	expect("  old type 0 (deferred at start)", ct, 0);
	expect("canceltype 0, old 2", (ariel_pthread_setcanceltype(0, &ct), ct), 2);
	expect("canceltype 1: EINVAL 22", ariel_pthread_setcanceltype(1, &ct), 22);
	expect("canceltype null old", ariel_pthread_setcanceltype(2, NULL), 0);
	expect("  kept 2", (ariel_pthread_setcanceltype(2, &ct), ct), 2);
	handle tc = NULL;
	g_cancel_seen = -1;
	expect("create (canceltype)", scePthreadCreate(&tc, NULL, t_canceltype, NULL, "cancel"), 0);
	expect("join (canceltype)", scePthreadJoin(tc, NULL), 0);
	expect("a new thread starts deferred", g_cancel_seen, 0);
	ariel_pthread_setcanceltype(0, NULL);

	/* control 2: glibc's own attribute default scope is PTHREAD_SCOPE_SYSTEM = 0 on Linux, the
	 * PS5's process scope; passed through, the default-scope check above must see it */
	pthread_attr_t ga;
	int gscope = -1;
	pthread_attr_init(&ga);
	pthread_attr_getscope(&ga, &gscope);
	pthread_attr_destroy(&ga);
	g_checks++;
	int control2_ok = gscope != 2;  /* the default-scope check above would fail on it */
	if (!control2_ok)
		printf("[bad] control 2 did not fail (glibc scope %d)\n", gscope);
	g_bad += !control2_ok;

	/* thread ids: FreeBSD's range, main first (NO_PID + 1), unique */
	int main_tid = scePthreadGetthreadid();
	expect("main thread id = NO_PID + 1", main_tid, 100001);

	/* the stack a thread reports: its own frame inside [addr, addr + size), size as created */
	handle st = NULL, st2 = NULL;
	struct stack_seen ss = { 0 }, ss2 = { 0 };
	expect("attr init (stack)", scePthreadAttrInit(&pa), 0);
	expect("attr stacksize 256 KiB", scePthreadAttrSetstacksize(&pa, 256u << 10), 0);
	expect("create (stack)", scePthreadCreate(&st, &pa, t_stack, &ss, "stack"), 0);
	expect("join (stack)", scePthreadJoin(st, NULL), 0);
	expect("create (stack, default)", scePthreadCreate(&st2, NULL, t_stack, &ss2, "stack2"), 0);
	expect("join (stack, default)", scePthreadJoin(st2, NULL), 0);
	expect("attr destroy (stack)", scePthreadAttrDestroy(&pa), 0);
	expect("AttrGet on self", ss.get, 0);
	expect("getstackaddr after AttrGet", ss.getaddr, 0);
	expect("getstacksize after AttrGet", ss.getsize, 0);
	expect("reported size = the attribute's", (long long)ss.size, 256 << 10);
	expect("default thread: size 64 KiB", (long long)ss2.size, 64 << 10);
	expect("local inside [addr, addr + size)", ss.local >= ss.lo && ss.local < ss.lo + ss.size, 1);
	expect("default thread: local inside", ss2.local >= ss2.lo && ss2.local < ss2.lo + ss2.size, 1);
	/* the window check rejects a window one stack too high (it sees a wrong address) */
	expect("window one stack up rejects it", ss.local >= ss.lo + ss.size && ss.local < ss.lo + 2 * ss.size, 0);
	expect("thread ids above main and distinct", ss.tid > main_tid && ss2.tid > ss.tid, 1);
	expect("POSIX detach on joined: bare ESRCH 3", ariel_pthread_detach(st), 3);

	/* sceKernelIsStack (AnyPS5 DirectMemory/Export.cpp:507-519) */
	expect("isstack on the thread's own frame", ss.isstack, 0);
	expect("isstack bounds = the reported stack", (uintptr_t)ss.is_lo == ss.lo &&
	       (uintptr_t)ss.is_hi == ss.lo + ss.size, 1);
	void *ilo = (void *)1, *ihi = (void *)1;
	static int not_stack;
	expect("isstack on data: 0", sceKernelIsStack(&not_stack, &ilo, &ihi), 0);
	expect("isstack on data: bounds 0", ilo == NULL && ihi == NULL, 1);
	expect("isstack on an unmapped page EACCES", sceKernelIsStack((void *)0x1000, NULL, NULL), (int)0x8002000Du);
	volatile int mine = 0;
	expect("isstack on main's stack", sceKernelIsStack((void *)&mine, &ilo, &ihi) == 0 &&
	       (uintptr_t)&mine >= (uintptr_t)ilo && (uintptr_t)&mine < (uintptr_t)ihi, 1);

	/* the signal mask (kernel_signal.c; AnyPS5 Signals.cpp:35-37, 64-66, 594-636) */
	uint32_t m0[4] = { 0 }, set[4] = { (1u << 13) | (1u << 8) | (1u << 16), 0, 1u << 3, 0 }, cur[4];
	expect("sigprocmask query", _sigprocmask(0, NULL, m0), 0);
	expect("starts empty", m0[0] | m0[1] | m0[2] | m0[3], 0);
	expect("block 14, 9, 17 and 68", _sigprocmask(1, set, NULL), 0);
	_sigprocmask(1, NULL, cur);
	expect("14 blocked, SIGKILL 9 and SIGSTOP 17 not", cur[0], 1u << 13);
	expect("signal 68 in word 2", cur[2], 1u << 3);
	ariel_thread()->errno_bsd = 0;
	expect("how 4 with a set: -1", _sigprocmask(4, set, NULL), -1);
	expect("... errno EINVAL 22", ariel_thread()->errno_bsd, 22);
	expect("pthread_sigmask how 0: bare 22", ariel_pthread_sigmask(0, set, NULL), 22);
	handle mt = NULL;
	expect("create (mask)", scePthreadCreate(&mt, NULL, t_mask, NULL, "mask"), 0);
	expect("join (mask)", scePthreadJoin(mt, NULL), 0);
	expect("new thread inherits the mask", g_child_mask[0] == (1u << 13) && g_child_mask[2] == (1u << 3), 1);
	uint32_t un[4] = { 1u << 13, 0, 0, 0 };
	expect("unblock 14 (pthread_sigmask)", ariel_pthread_sigmask(2, un, NULL), 0);
	_sigprocmask(1, NULL, cur);
	expect("14 unblocked, 68 kept", cur[0] == 0 && cur[2] == (1u << 3), 1);
	expect("setmask empty", _sigprocmask(3, m0, NULL), 0);

	/* creation: name length, TLS, x87, handle, return value */
	handle t = (handle)1;
	expect("name of 32 bytes ENAMETOOLONG", scePthreadCreate(&t, NULL, t_look, NULL,
		"0123456789abcdef0123456789abcdef"), S_ENAMETOOLONG);
	expect("ENAMETOOLONG writes 0", (intptr_t)t, 0);
	struct seen s1 = { 0 }, s2 = { 0 };
	void *rv = NULL;
	expect("create (defaults, 31-byte name)", scePthreadCreate(&t, NULL, t_look, &s1,
		"0123456789abcdef0123456789abcde"), 0);
	char nm[32] = { 0 };
	expect("31-byte name kept whole", (scePthreadGetname(t, nm), (long long)strlen(nm)), 31);
	expect("join", scePthreadJoin(t, &rv), 0);
	expect("return value", (intptr_t)rv, 0x1234);
	expect(".tdata copied at tp - round(memsz, align)", s1.tdata_ok, 1);
	expect(".tbss zero", s1.tbss_zero, 1);
	expect("__tls_get_addr module 1 = the executable's block", (intptr_t)s1.mod1_addr, (intptr_t)s1.mod1_want);
	expect("__tls_get_addr module 2: .tdata copied, rest zero", s1.mod2_image_ok, 1);
	expect("scePthreadSelf = the handle", (intptr_t)s1.self, (intptr_t)t);
	expect("errno starts 0", s1.errno_start, 0);
	expect("x87 control word 0x037f", s1.cw, 0x037f);
	expect("the fault report's alternate stack set (C4)", s1.altstack_on, 1);
	handle t2 = NULL;
	expect("POSIX create", ariel_pthread_create(&t2, NULL, t_look, &s2), 0);
	expect("POSIX join", ariel_pthread_join(t2, &rv), 0);
	expect("second thread: .tbss zero again", s2.tbss_zero, 1);
	expect("second thread: module 2 block fresh", s2.mod2_image_ok, 1);
	expect("join again ESRCH", scePthreadJoin(t, NULL), S_ESRCH);
	expect("POSIX join again: bare ESRCH 3", ariel_pthread_join(t, NULL), 3);
	expect("detach joined ESRCH", scePthreadDetach(t), S_ESRCH);
	expect("setprio on joined ESRCH", scePthreadSetprio(t, 700), S_ESRCH);
	expect("attrget on joined ESRCH", (scePthreadAttrInit(&a), scePthreadAttrGet(t, &a)), S_ESRCH);
	expect("join null EINVAL", scePthreadJoin(NULL, NULL), S_EINVAL);
	expect("join unknown ESRCH", scePthreadJoin((handle)&g_bad, NULL), S_ESRCH);
	expect("join self EDEADLK", scePthreadJoin(main_h, NULL), S_EDEADLK);

	/* exit: from a nested frame, after the exit work in order (Cross-cutting, exit order) */
	expect("key create", scePthreadKeyCreate(&g_key, key_dtor), 0);
	g_norder = 0;
	expect("create (exit)", scePthreadCreate(&t, NULL, t_exit, NULL, "exit"), 0);
	expect("join (exit)", scePthreadJoin(t, &rv), 0);
	expect("scePthreadExit value", (intptr_t)rv, 0xBEEF);
	g_order[g_norder] = 0;
	expect("exit order C,2,1,K (callback, newest thread_local first, keys)", !strcmp(g_order, "C21K"), 1);
	if (strcmp(g_order, "C21K"))
		printf("       order seen: \"%s\"\n", g_order);

	/* detach, concurrent join, attributes of a live thread */
	g_release = 0;
	expect("attr for explicit", scePthreadAttrSetinheritsched(&a, 0), 0);
	expect("attr prio 300", scePthreadAttrSetschedparam(&a, &(struct sp){ 300 }), 0);
	expect("create (wait, explicit 300)", scePthreadCreate(&t, &a, t_wait, (void *)7, "wait"), 0);
	handle b = NULL;
	expect("attr init 2", scePthreadAttrInit(&b), 0);
	expect("attrget live", scePthreadAttrGet(t, &b), 0);
	expect("attrget prio 300", (scePthreadAttrGetschedparam(&b, &p), p.prio), 300);
	int pol = 0;
	expect("getschedparam", scePthreadGetschedparam(t, &pol, &p), 0);
	expect("getschedparam policy 1", pol, 1);
	ariel_thread()->errno_bsd = 0;
	expect("setprio 1000 EINVAL", scePthreadSetprio(t, 1000), S_EINVAL);
	expect("setprio bad sets errno 22", ariel_thread()->errno_bsd, 22);
	expect("setprio 0x10000|300 (low 16 bits)", scePthreadSetprio(t, 0x10000 | 300), 0);
	expect("setprio 900", scePthreadSetprio(t, 900), 0);
	expect("setschedparam policy 2 EINVAL", scePthreadSetschedparam(t, 2, &(struct sp){ 400 }), S_EINVAL);
	expect("setschedparam 3/400", scePthreadSetschedparam(t, 3, &(struct sp){ 400 }), 0);
	expect("getschedparam after", (scePthreadGetschedparam(t, &pol, &p), pol * 1000 + p.prio), 3400);
	expect("rename 32 ENAMETOOLONG", scePthreadRename(t, "0123456789abcdef0123456789abcdef"), S_ENAMETOOLONG);
	expect("rename", scePthreadRename(t, "renamed"), 0);
	expect("getname", (scePthreadGetname(t, nm), !strcmp(nm, "renamed")), 1);
	expect("setaffinity 0 EINVAL", scePthreadSetaffinity(t, 0), S_EINVAL);
	expect("equal", scePthreadEqual(t, t) * 10 + scePthreadEqual(t, main_h), 10);
	g_target = t;
	handle j = NULL;
	expect("create (joiner)", scePthreadCreate(&j, NULL, t_joiner, NULL, "joiner"), 0);
	while (!g_joiner_started)
		usleep(1000);
	usleep(100000);         /* the joiner is inside scePthreadJoin by now */
	expect("second concurrent join EOPNOTSUPP", scePthreadJoin(t, NULL), S_EOPNOTSUPP);
	expect("detach while joined by another EINVAL", scePthreadDetach(t), S_EINVAL);
	g_release = 1;
	expect("joiner join", scePthreadJoin(j, &rv), 0);
	expect("joiner saw the value", (intptr_t)rv, 7);

	expect("create (detached later)", scePthreadCreate(&t, NULL, t_wait, NULL, "det"), 0);
	expect("detach", scePthreadDetach(t), 0);
	expect("detach twice EINVAL", scePthreadDetach(t), S_EINVAL);
	expect("join detached EINVAL", scePthreadJoin(t, NULL), S_EINVAL);

	/* affinity: an explicit mask applied to the Linux thread (bit 0 = CPU 0) */
	cpu_set_t c;
	sched_getaffinity(0, sizeof c, &c);
	if (CPU_ISSET(0, &c)) {
		expect("attr mask 1", scePthreadAttrSetaffinity(&b, 1), 0);
		expect("create (affinity)", scePthreadCreate(&t, &b, t_affinity, NULL, "aff"), 0);
		expect("join (affinity)", scePthreadJoin(t, NULL), 0);
		expect("Linux affinity = CPU 0", (long long)g_affinity_seen, 1);
	} else {
		printf("[note] CPU 0 is not usable here; the affinity check is skipped\n");
	}

	/* rtld hooks and the thread_local list on the main thread */
	int local = 0;
	expect("atexit increment inside a module", _sceKernelRtldThreadAtexitIncrement(g_mod_image + 8), 0);
	expect("atexit increment on the stack -1", _sceKernelRtldThreadAtexitIncrement(&local), -1);
	g_dso_in_mod2 = g_mod_image + 32;
	*(void **)g_dso_in_mod2 = g_dso_in_mod2;
	g_norder = 0;
	_sceLibcInternalThreadAtexit(tl_dtor, &g_tl1, g_exe_image + 32);
	_sceLibcInternalThreadAtexit(forced_dtor, NULL, g_dso_in_mod2);
	_sceLibcInternalThreadAtexit(forced_dtor, NULL, g_dso_in_mod2);
	expect("force module 2", _sceLibcInternalForceTlsDestructor(2), 0);
	expect("forced: both module-2 destructors", g_forced, 2);
	expect("forced: the other one not yet", g_norder, 0);
	_sceLibcInternalThreadDtors();
	expect("thread dtors runs the rest", g_norder == 1 && g_order[0] == '1', 1);

	expect("attr destroy b", scePthreadAttrDestroy(&b), 0);
	expect("attr destroy a", scePthreadAttrDestroy(&a), 0);
	/* fix A: scePthreadExit on the main thread ends the run after settling the GPU queues once;
	 * control: a bare _exit in the same child shape counts none */
	g_settled = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_settled == MAP_FAILED)
		g_settled = NULL;
	expect("the settle count's shared page", g_settled != NULL, 1);
	for (int bare = 0; bare < 2 && g_settled; bare++) {
		*g_settled = 0;
		fflush(stdout);
		pid_t pid = fork();
		if (pid == 0) {
			freopen("/dev/null", "w", stdout);
			if (bare)
				_exit(0);
			scePthreadExit((void *)0x77);
		}
		int st = 0;
		waitpid(pid, &st, 0);
		expect(bare ? "control: a bare _exit, the code" : "scePthreadExit on the main thread: the run ends (0)",
		       WIFEXITED(st) ? WEXITSTATUS(st) : -1, 0);
		expect(bare ? "control: a bare _exit settles nothing" : "scePthreadExit on the main thread settles once",
		       *g_settled, bare ? 0 : 1);
	}
	cancel_tests();
	printf("[threads] %d expectations, %d wrong; control %s\n", g_checks - 1, g_bad,
	       control_ok ? "failed as it must" : "DID NOT FAIL");
	return g_bad || !control_ok;
}
