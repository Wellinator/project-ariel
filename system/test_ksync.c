// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/kernel_sync.c (event flags, semaphores) against
 * research/clean-room/kernel_sync.md (sections 2-5 and its decisions of 2026-12-20; each
 * expectation names what it checks). pthread_thread.c is linked for the PS5 threads the
 * priority-ordered waits need.
 * Run by `make -C system check`. Exit 0 = every expectation held and the control failed as it must.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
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

static int expect(const char *what, long long got, long long want)
{
	g_checks++;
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

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (ariel_threads_init_main())
		return 1;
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

	printf("[ksync] %d expectations, %d wrong; control %s\n", g_checks - 1, g_bad,
	       control_ok ? "failed as it must" : "DID NOT FAIL");
	return g_bad || !control_ok;
}
