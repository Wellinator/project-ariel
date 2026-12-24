// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/vclock.c, the virtual clock behind libs/clock_seam.h
 * (built with ARIEL_VCLOCK). Every scenario runs in a forked child (the parent never installs the
 * clock), its event log in shared memory and its stderr captured, so an abort is judged too.
 * Each check has a control that proves it can fail; VCLOCK_MUTATION 1..5 (the library broken on
 * purpose) are run by `make -C system check`, which requires each to fail its own check.
 * Only virtual values are printed, so two runs print the same lines.
 * Run by `make -C system check`. Exit 0 = every check held and every control failed as it must.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "clock_seam.h"

#define START 1000000000000ull          /* 1e12 ns: far below UINT64_MAX (clock_seam.h) */
#define MS    1000000ull

static int g_bad, g_checks;

static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %lld, want %lld\n", what, got, want);
	g_bad++;
	return 0;
}

static int expect_str(const char *what, const char *got, const char *want)
{
	g_checks++;
	if (!strcmp(got, want))
		return 1;
	printf("[bad] %s:\n--- got\n%s--- want\n%s---\n", what, got, want);
	g_bad++;
	return 0;
}

/* a control: the check's judgement on a run that must not pass it; `passed` must be 0 */
static void control(const char *what, int passed)
{
	g_checks++;
	if (passed) {
		printf("[bad] control: %s: the check did not see it\n", what);
		g_bad++;
	} else {
		printf("[vclock] control (must fail): %s: failed as it must\n", what);
	}
}

/* ---- the shared event log and the forked run ---- */

struct shared {
	pthread_mutex_t m;
	size_t len;
	char log[16384];
};
static struct shared *g_sh;

static void vlog(const char *fmt, ...)
{
	char line[256];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	pthread_mutex_lock(&g_sh->m);
	size_t n = strlen(line);
	if (g_sh->len + n + 2 < sizeof g_sh->log) {
		memcpy(g_sh->log + g_sh->len, line, n);
		g_sh->len += n;
		g_sh->log[g_sh->len++] = '\n';
		g_sh->log[g_sh->len] = 0;
	}
	pthread_mutex_unlock(&g_sh->m);
}

/* a real stall, not through the seam: the host scheduler's stall the virtual clock must not see */
static void real_stall_ms(unsigned ms)
{
	struct timespec ts = { (time_t)(ms / 1000u), (long)(ms % 1000u) * 1000000L };
	while (nanosleep(&ts, &ts) && errno == EINTR)
		;
}

static uint64_t real_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

struct run {
	int status;             /* waitpid's */
	int timed_out;
	char err[16384];
	char log[16384];
};

/* fn runs in a forked child, its stderr captured; killed after timeout_ms */
static void run_child(void (*fn)(int), int arg, unsigned timeout_ms, struct run *out)
{
	memset(out, 0, sizeof *out);
	g_sh->len = 0;
	g_sh->log[0] = 0;
	fflush(stdout);
	fflush(stderr);
	int p[2];
	if (pipe(p)) {
		perror("pipe");
		exit(2);
	}
	pid_t pid = fork();
	if (pid == 0) {
		close(p[0]);
		dup2(p[1], 2);
		close(p[1]);
		fn(arg);
		_exit(0);
	}
	close(p[1]);
	fcntl(p[0], F_SETFL, O_NONBLOCK);
	uint64_t t0 = real_ms();
	size_t n = 0;
	for (;;) {
		struct pollfd pf = { p[0], POLLIN, 0 };
		poll(&pf, 1, 50);
		ssize_t r = read(p[0], out->err + n, sizeof out->err - 1 - n);
		if (r > 0) {
			n += (size_t)r;
			continue;
		}
		if (r == 0 || n >= sizeof out->err - 1)
			break;
		if (real_ms() - t0 > timeout_ms) {
			kill(pid, SIGKILL);
			out->timed_out = 1;
			break;
		}
	}
	out->err[n] = 0;
	close(p[0]);
	waitpid(pid, &out->status, 0);
	memcpy(out->log, g_sh->log, g_sh->len + 1);
}

static int exited_ok(const struct run *r)
{
	return !r->timed_out && WIFEXITED(r->status) && WEXITSTATUS(r->status) == 0;
}

/* the watchdog judged: aborted, its message on stderr, and the call site named */
static int aborted_with(const struct run *r, const char *msg)
{
	return !r->timed_out && WIFSIGNALED(r->status) && WTERMSIG(r->status) == SIGABRT &&
	       strstr(r->err, msg) && strstr(r->err, "test_vclock.c:");
}

/* ---- 1. determinism under a real stall ---- */

static uint64_t g_t0;
static int g_stall;
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;
static int g_count;

static void ev(const char *what)
{
	vlog("%llu %s", (unsigned long long)(clk_now_ns() - g_t0), what);
}

static void *det_a(void *arg)
{
	(void)arg;
	for (int i = 1; i <= 10; i++) {
		clk_sleep_ns(3 * MS);
		if (g_stall && i == 2)
			real_stall_ms(300);     /* running: a pending deadline of B's (7 ms) must wait */
		char s[16];
		snprintf(s, sizeof s, "A%d", i);
		ev(s);
		pthread_mutex_lock(&g_m);
		g_count = i;
		clk_cond_broadcast(&g_cv);
		pthread_mutex_unlock(&g_m);
	}
	return NULL;
}

static void *det_b(void *arg)
{
	(void)arg;
	clk_sleep_ns(7 * MS);
	ev("B1");
	clk_sleep_ns(7 * MS);
	ev("B2");
	pthread_mutex_lock(&g_m);
	while (g_count < 8)
		clk_cond_wait(&g_cv, &g_m);
	int c = g_count;
	pthread_mutex_unlock(&g_m);
	char s[32];
	snprintf(s, sizeof s, "B handoff %d", c);
	ev(s);
	/* the same deadline as A's tenth tick; B parked first, so B fires first and A waits for it */
	clk_sleep_until(g_t0 + 30 * MS);
	if (g_stall)
		real_stall_ms(200);
	ev("B3");
	/* C woken now: it runs before A's tenth tick, the same deadline fired after B's */
	pthread_mutex_lock(&g_m);
	g_count = 100;
	clk_cond_broadcast(&g_cv);
	pthread_mutex_unlock(&g_m);
	return NULL;
}

static void *det_c(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&g_m);
	while (g_count < 100)
		clk_cond_wait(&g_cv, &g_m);
	pthread_mutex_unlock(&g_m);
	ev("C");
	return NULL;
}

/* arg: bit 0 = the real stalls, bit 1 = virtual */
static void child_det(int arg)
{
	g_stall = arg & 1;
	if (arg & 2)
		vclock_install(START);
	g_t0 = clk_now_ns();
	pthread_t a, b, c;
	clk_thread_create(&a, NULL, det_a, NULL);
	clk_thread_create(&b, NULL, det_b, NULL);
	clk_thread_create(&c, NULL, det_c, NULL);
	clk_thread_join(a, NULL);
	clk_thread_join(b, NULL);
	clk_thread_join(c, NULL);
	ev("end");
}

static const char *DET_GOLDEN =
	"3000000 A1\n6000000 A2\n7000000 B1\n9000000 A3\n12000000 A4\n14000000 B2\n15000000 A5\n"
	"18000000 A6\n21000000 A7\n24000000 A8\n24000000 B handoff 8\n27000000 A9\n30000000 B3\n"
	"30000000 C\n30000000 A10\n30000000 end\n";

static unsigned long long event_at(const char *log, const char *name)
{
	char key[32];
	snprintf(key, sizeof key, " %s\n", name);
	const char *p = strstr(log, key);
	if (!p)
		return 0;
	while (p > log && p[-1] != '\n')
		p--;
	return strtoull(p, NULL, 10);
}

static void check_determinism(void)
{
	struct run plain, stalled, real;
	run_child(child_det, 2, 20000, &plain);
	expect("1 determinism: the plain run exits 0", exited_ok(&plain), 1);
	expect_str("1 determinism: the plain run's log", plain.log, DET_GOLDEN);
	run_child(child_det, 3, 20000, &stalled);
	expect("1 determinism: the run with real stalls exits 0", exited_ok(&stalled), 1);
	expect_str("1 determinism: the log with 300 + 200 ms real stalls is the plain log", stalled.log, plain.log);
	/* control: the same scenario on the real clock; the stall shows and the log differs */
	run_child(child_det, 1, 20000, &real);
	control("1 the real clock's log with the stalls equals the golden one",
		exited_ok(&real) && !strcmp(real.log, DET_GOLDEN));
	expect("1 control's run shows the stall (A10 >= 300 ms on the real clock)",
	       exited_ok(&real) && event_at(real.log, "A10") >= 300 * MS, 1);
}

/* ---- 2. cond_timedwait: the timeout at the deadline, a wake at the waker's now ---- */

static void child_timeout(int virt)
{
	if (virt)
		vclock_install(START);
	g_t0 = clk_now_ns();
	pthread_mutex_lock(&g_m);
	int rc = clk_cond_timedwait(&g_cv, &g_m, g_t0 + 10 * MS);
	unsigned long long dt = clk_now_ns() - g_t0;
	pthread_mutex_unlock(&g_m);
	vlog("rc %d dt %llu", rc, dt);
}

static int g_go, g_r_has_m, g_no_signal;

/* not registered: it holds the waiter's mutex across a real stall right after the wake */
static void *raw_holder(void *arg)
{
	(void)arg;
	while (!__atomic_load_n(&g_go, __ATOMIC_ACQUIRE))
		real_stall_ms(1);
	pthread_mutex_lock(&g_m);
	__atomic_store_n(&g_r_has_m, 1, __ATOMIC_RELEASE);
	real_stall_ms(300);
	pthread_mutex_unlock(&g_m);
	return NULL;
}

static void *waker(void *arg)
{
	(void)arg;
	clk_sleep_ns(4 * MS);
	__atomic_store_n(&g_go, 1, __ATOMIC_RELEASE);
	while (!__atomic_load_n(&g_r_has_m, __ATOMIC_ACQUIRE))
		real_stall_ms(1);
	if (!g_no_signal)
		clk_cond_signal(&g_cv);
	for (int i = 0; i < 50; i++)    /* time the clock could move on if the wakee were not counted */
		clk_sleep_ns(1 * MS);
	return NULL;
}

static void child_wake(int no_signal)
{
	g_no_signal = no_signal;
	vclock_install(START);
	g_t0 = clk_now_ns();
	pthread_t w, r;
	pthread_create(&r, NULL, raw_holder, NULL);
	clk_thread_create(&w, NULL, waker, NULL);
	pthread_mutex_lock(&g_m);
	int rc = clk_cond_timedwait(&g_cv, &g_m, g_t0 + 100 * MS);
	unsigned long long dt = clk_now_ns() - g_t0;
	pthread_mutex_unlock(&g_m);
	vlog("rc %d dt %llu", rc, dt);
	clk_thread_join(w, NULL);
	pthread_join(r, NULL);
}

static void check_timedwait(void)
{
	struct run r;
	run_child(child_timeout, 1, 20000, &r);
	expect("2 timedwait: exits 0", exited_ok(&r), 1);
	expect_str("2 timedwait: ETIMEDOUT at exactly the deadline", r.log, "rc 110 dt 10000000\n");
	run_child(child_timeout, 0, 20000, &r);
	control("2 the real clock's timeout lands at exactly the deadline", !strcmp(r.log, "rc 110 dt 10000000\n"));
	run_child(child_wake, 0, 20000, &r);
	expect("2 wake: exits 0", exited_ok(&r), 1);
	expect_str("2 wake: 0 at the waker's virtual now (4 ms), its mutex held 300 ms real by another thread",
		   r.log, "rc 0 dt 4000000\n");
	if (!exited_ok(&r))
		printf("%s", r.err);
	run_child(child_wake, 1, 20000, &r);
	control("2 no wake sent, judged as a wake at 4 ms", !strcmp(r.log, "rc 0 dt 4000000\n"));
}

/* ---- 3. a virtual deadlock caught; 4. a raw wake caught as stuck ---- */

static pthread_mutex_t g_m2 = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv2 = PTHREAD_COND_INITIALIZER;
static int g_flag, g_done;

static void *wait_flag(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&g_m);
	while (!g_flag)
		clk_cond_wait(&g_cv, &g_m);
	pthread_mutex_unlock(&g_m);
	__atomic_store_n(&g_done, 1, __ATOMIC_RELEASE);
	return NULL;
}

/* arg 1: both threads wait forever; arg 0 (the control): main sets the flag and wakes */
static void child_deadlock(int lock_up)
{
	vclock_install(START);
	pthread_t t;
	clk_thread_create(&t, NULL, wait_flag, NULL);
	clk_sleep_ns(1 * MS);
	if (lock_up) {
		pthread_mutex_lock(&g_m2);
		for (;;)
			clk_cond_wait(&g_cv2, &g_m2);
	}
	pthread_mutex_lock(&g_m);
	g_flag = 1;
	clk_cond_signal(&g_cv);
	pthread_mutex_unlock(&g_m);
	clk_thread_join(t, NULL);
}

/* arg 1: the flag's wake bypasses the seam (a raw pthread_cond_signal); arg 0: through it */
static void child_raw_wake(int raw)
{
	vclock_install(START);
	vclock_limits(1500, 0);
	pthread_t t;
	clk_thread_create(&t, NULL, wait_flag, NULL);
	clk_sleep_ns(1 * MS);           /* the waiter parked by now: time moved only when it was */
	pthread_mutex_lock(&g_m);
	g_flag = 1;
	if (raw)
		pthread_cond_signal(&g_cv);
	else
		clk_cond_signal(&g_cv);
	pthread_mutex_unlock(&g_m);
	clk_sleep_ns(1 * MS);           /* the baton given up: a woken waiter runs and ends here */
	for (int i = 0; i < 1000 && !__atomic_load_n(&g_done, __ATOMIC_ACQUIRE); i++)
		real_stall_ms(10);      /* holding the baton, waiting in real time for a thread still parked */
	clk_thread_join(t, NULL);
}

static void check_watchdog(void)
{
	struct run r;
	run_child(child_deadlock, 1, 20000, &r);
	expect("3 deadlock: aborted with \"virtual deadlock\" and both call sites",
	       aborted_with(&r, "virtual deadlock") && strstr(r.err, "condition wait at test_vclock.c:") &&
	       strstr(r.err, "thread 1: parked"), 1);
	run_child(child_deadlock, 0, 20000, &r);
	control("3 the same threads with the wake sent, judged as a deadlock", aborted_with(&r, "virtual deadlock"));
	expect("3 control exits 0", exited_ok(&r), 1);
	run_child(child_raw_wake, 1, 20000, &r);
	expect("4 a raw wake: the waiter stays parked, aborted as \"stuck\"", aborted_with(&r, "stuck"), 1);
	run_child(child_raw_wake, 0, 20000, &r);
	control("4 the wake through the seam, judged as stuck", aborted_with(&r, "stuck"));
	expect("4 control exits 0", exited_ok(&r), 1);
}

/* ---- 5. fork: the child's clock continues from the parent's ---- */

static void *sleep2(void *arg)
{
	(void)arg;
	clk_sleep_ns(2 * MS);
	ev("gc thread");
	return NULL;
}

static void *log_u(void *arg)
{
	(void)arg;
	ev("U");
	return NULL;
}

static void child_fork(int unused)
{
	(void)unused;
	vclock_install(START);
	g_t0 = START;
	pthread_t t;
	clk_thread_create(&t, NULL, wait_flag, NULL);   /* parked across the fork: not in the child */
	clk_sleep_ns(5 * MS);
	ev("before fork");
	pthread_t u;
	clk_thread_create(&u, NULL, log_u, NULL);       /* ready, not yet run, at the fork */
	fflush(stderr);
	pid_t gc = fork();
	if (gc == 0) {
		pthread_t g;
		clk_thread_create(&g, NULL, sleep2, NULL);
		clk_sleep_ns(7 * MS);
		ev("gc main");
		clk_thread_join(g, NULL);
		_exit(0);
	}
	int st = 0, done = 0;
	for (int i = 0; i < 500 && !done; i++) {         /* 5 s real */
		if (waitpid(gc, &st, WNOHANG) == gc)
			done = 1;
		else
			real_stall_ms(10);
	}
	if (!done) {
		kill(gc, SIGKILL);
		waitpid(gc, &st, 0);
		vlog("gc did not finish in 5 s real");
	} else {
		vlog("gc exit %d", WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st));
	}
	clk_sleep_ns(1 * MS);
	ev("parent");
	pthread_mutex_lock(&g_m);
	g_flag = 1;
	clk_cond_signal(&g_cv);
	pthread_mutex_unlock(&g_m);
	clk_thread_join(t, NULL);
	clk_thread_join(u, NULL);
}

static void check_fork(void)
{
	struct run r;
	run_child(child_fork, 0, 20000, &r);
	expect("5 fork: exits 0", exited_ok(&r), 1);
	expect_str("5 fork: the child's sleeps and thread continue from the parent's virtual time", r.log,
		   "5000000 before fork\n7000000 gc thread\n12000000 gc main\ngc exit 0\n5000000 U\n6000000 parent\n");
}

/* ---- 6. runaway; 7. no virtual-time leak; 8. watched mutex; 9. unregistered park; 10. tsc ---- */

static void child_runaway(int limit)
{
	vclock_install(START);
	if (limit)
		vclock_limits(0, 1000 * MS);
	for (int i = 0; i < 20; i++)
		clk_sleep_ns(100 * MS);
}

static void child_leak(int virt)
{
	if (virt)
		vclock_install(START);
	unsigned n = virt ? 1000 : 50;
	uint64_t t0 = clk_now_ns();
	for (unsigned i = 0; i < n; i++)
		clk_sleep_ns(16666666);
	vlog("%llu", (unsigned long long)(clk_now_ns() - t0 - (uint64_t)n * 16666666ull));
}

static pthread_mutex_t g_wm = PTHREAD_MUTEX_INITIALIZER;

static void child_watch(int watch)
{
	vclock_install(START);
	if (watch)
		vclock_watch_mutex(&g_wm);
	pthread_mutex_lock(&g_wm);
	clk_sleep_ns(1 * MS);
	pthread_mutex_unlock(&g_wm);
}

/* arg 1: the watched mutex locked across the fork and the child sleeps holding it; 0: unlocked first */
static void child_watch_fork(int held)
{
	vclock_install(START);
	vclock_watch_mutex(&g_wm);
	pthread_mutex_lock(&g_wm);
	if (!held)
		pthread_mutex_unlock(&g_wm);
	fflush(stderr);
	pid_t gc = fork();
	if (gc == 0) {
		clk_sleep_ns(1 * MS);
		_exit(0);
	}
	int st = 0;
	waitpid(gc, &st, 0);
	vlog("gc %s", WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT ? "aborted" : WIFEXITED(st) && !WEXITSTATUS(st) ? "exit 0" : "other");
	if (held)
		pthread_mutex_unlock(&g_wm);
}

/* ---- 11. a tie after a broadcast: the wakees run one at a time, in their park order ---- */

#define TIE_N 6
static int g_tie_go;

static void *tie_waiter(void *arg)
{
	int i = (int)(intptr_t)arg;
	pthread_mutex_lock(&g_m);
	while (!g_tie_go)
		clk_cond_wait(&g_cv, &g_m);
	pthread_mutex_unlock(&g_m);
	if (g_stall && i == 0)
		real_stall_ms(200);     /* the first wakee stalled for real: the others must still wait */
	clk_sleep_ns(1 * MS);
	char s[16];
	snprintf(s, sizeof s, "W%d", i);
	ev(s);
	return NULL;
}

static void child_tie(int stall)
{
	g_stall = stall;
	vclock_install(START);
	g_t0 = START;
	pthread_t w[TIE_N];
	for (int i = 0; i < TIE_N; i++)
		clk_thread_create(&w[i], NULL, tie_waiter, (void *)(intptr_t)i);
	clk_sleep_ns(1 * MS);           /* every waiter parked on the condition variable, in order */
	pthread_mutex_lock(&g_m);
	g_tie_go = 1;
	clk_cond_broadcast(&g_cv);
	pthread_mutex_unlock(&g_m);
	for (int i = 0; i < TIE_N; i++)
		clk_thread_join(w[i], NULL);
	ev("end");
}

static const char *TIE_GOLDEN =
	"2000000 W0\n2000000 W1\n2000000 W2\n2000000 W3\n2000000 W4\n2000000 W5\n2000000 end\n";

static void check_tie(void)
{
	struct run r, s;
	run_child(child_tie, 0, 20000, &r);
	expect("11 tie: exits 0", exited_ok(&r), 1);
	expect_str("11 tie: 6 wakees of one broadcast, the same 1 ms sleep, fired in their park order", r.log,
		   TIE_GOLDEN);
	run_child(child_tie, 1, 20000, &s);
	expect("11 tie: the run with a 200 ms real stall in the first wakee exits 0", exited_ok(&s), 1);
	expect_str("11 tie: the log with the stall is the golden one", s.log, TIE_GOLDEN);
	control("11 the golden order judged against a log with the first wakee last",
		!strcmp("2000000 W1\n2000000 W2\n2000000 W3\n2000000 W4\n2000000 W5\n2000000 W0\n2000000 end\n",
			TIE_GOLDEN));
}

static void *sleeper(void *arg)
{
	(void)arg;
	clk_sleep_ns(1 * MS);
	return NULL;
}

static void child_unregistered(int raw)
{
	vclock_install(START);
	pthread_t t;
	if (raw) {
		pthread_create(&t, NULL, sleeper, NULL);
		pthread_join(t, NULL);
	} else {
		clk_thread_create(&t, NULL, sleeper, NULL);
		clk_thread_join(t, NULL);
	}
}

static void child_tsc(int virt)
{
	if (virt)
		vclock_install(START);
	clk_sleep_ns(5 * MS);
	uint64_t want = (uint64_t)((unsigned __int128)(START + 5 * MS) * CLK_VTSC_HZ / 1000000000ull);
	vlog("%s", clk_tsc() == want ? "tsc exact" : "tsc other");
}

static void check_rest(void)
{
	struct run r;
	run_child(child_runaway, 1, 20000, &r);
	expect("6 runaway: aborted with \"runaway\" past a 1 s virtual limit", aborted_with(&r, "runaway"), 1);
	run_child(child_runaway, 0, 20000, &r);
	control("6 2 virtual seconds under the default 300 s limit, judged as runaway", aborted_with(&r, "runaway"));
	expect("6 control exits 0", exited_ok(&r), 1);

	run_child(child_leak, 1, 20000, &r);
	expect("7 leak: exits 0", exited_ok(&r), 1);
	expect_str("7 leak: 1000 sleeps of 16666666 ns end at exactly start + 1000 * 16666666", r.log, "0\n");
	run_child(child_leak, 0, 20000, &r);
	control("7 50 sleeps on the real clock, judged as exact", !strcmp(r.log, "0\n"));

	run_child(child_watch, 1, 20000, &r);
	expect("8 watched mutex: a sleep holding it aborts naming the site",
	       aborted_with(&r, "a park holding a watched mutex"), 1);
	run_child(child_watch, 0, 20000, &r);
	control("8 the same sleep, the mutex not watched, judged as caught",
		aborted_with(&r, "a park holding a watched mutex"));
	expect("8 control exits 0", exited_ok(&r), 1);
	run_child(child_watch_fork, 1, 20000, &r);
	expect_str("8 fork: a fork's child sleeping with a watched mutex locked before the fork aborts", r.log,
		   "gc aborted\n");
	if (!strstr(r.err, "a park holding a watched mutex"))
		expect("8 fork: the child's abort names the watched mutex", 0, 1);
	run_child(child_watch_fork, 0, 20000, &r);
	control("8 fork: the mutex unlocked before the fork, judged as caught", !strcmp(r.log, "gc aborted\n"));
	expect_str("8 fork control: the child exits 0", r.log, "gc exit 0\n");

	run_child(child_unregistered, 1, 20000, &r);
	expect("9 unregistered: a sleep from a raw pthread_create'd thread aborts naming the site",
	       aborted_with(&r, "a park from an unregistered thread"), 1);
	run_child(child_unregistered, 0, 20000, &r);
	control("9 the same thread started by clk_thread_create, judged as unregistered",
		aborted_with(&r, "a park from an unregistered thread"));
	expect("9 control exits 0", exited_ok(&r), 1);

	run_child(child_tsc, 1, 20000, &r);
	expect_str("10 tsc: the virtual counter is virtual now at CLK_VTSC_HZ", r.log, "tsc exact\n");
	run_child(child_tsc, 0, 20000, &r);
	control("10 the real rdtsc, judged as the virtual counter", !strcmp(r.log, "tsc exact\n"));
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	g_sh = mmap(NULL, sizeof *g_sh, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_sh == MAP_FAILED) {
		perror("mmap");
		return 2;
	}
	pthread_mutexattr_t a;
	pthread_mutexattr_init(&a);
	pthread_mutexattr_setpshared(&a, PTHREAD_PROCESS_SHARED);
	pthread_mutex_init(&g_sh->m, &a);

	check_determinism();
	check_timedwait();
	check_watchdog();
	check_fork();
	check_rest();
	check_tie();
	printf("[vclock] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
