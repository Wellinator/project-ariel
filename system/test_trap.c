// SPDX-License-Identifier: MIT
/*
 * Project Ariel - CPU test of loader/trap.c (no board): a trap stub bound after trap_finalize, as
 * a module loaded at run time binds its imports while the title's threads run (C3,
 * docs/REVIEW-2026-11-12/audits-c1-c3.md, "C3, done").
 *
 *   1. after trap_finalize, a new function trap changes no page protection: the stubs keep
 *      execute (mprotect is interposed and counted on the stub region). Before: the new stub's
 *      page went read-write, so a title thread calling another stub on that page faulted.
 *   2. the stub bound after the finalize, and one bound before, each name their own import when
 *      called (a child; the trap handler exits 7 and prints the line).
 * Each check failed against the code before the fixes where a check can (run first, session 83).
 *
 * The fault handler (C4, docs/REVIEW-2026-11-12/audits-c4-c6.md, "C4, done"), each case in a child:
 *   3. a divide by zero (SIGFPE) is reported and exits 8; before: no handler, the process died by
 *      the signal with no line. The line names the thread and the title's own handler for that
 *      signal, recorded but not delivered.
 *   4. a stack overflow, on the main thread and on another thread, each with its alternate stack,
 *      is reported and exits 8; before: the handler ran on the overflowed stack and the kernel
 *      killed the process with no line.
 *   5. the fault handler blocks every signal while it reports (a raised exception, SIGUSR1, must
 *      not run the title's handler, which parks the thread, inside the report) and runs on the
 *      alternate stack (sigaction read back); SIGFPE and SIGTRAP are handled.
 *   6. a trap and ariel_stop name the thread: a title thread by its PS5 name, one of Ariel's own
 *      by its host name.
 * Run first against the code before the fixes (session 84): the checks of 3-6 failed there.
 *
 * The end record for the launcher (sdk/PROPOSAL-title-end-notice.md, ariel/title_end.h):
 *   7. a missing function, a missing data import, ariel_stop and a fault each write one record
 *      with their code (AR-201, 202, 203, 301), subject and log line to ARIEL_END_FD; the variable
 *      is hidden from the title; only the first end is written. Controls: without the variable
 *      no record; the parser refuses a log line and a record with no LF.
 *
 * The system closes the title (M1, sdk/PROPOSAL-home-menu-over-title.md):
 *   8. SIGTERM and SIGINT run the close handler: the GPU's gates opened at once, the first signal
 *      kept for ariel-run's watch thread. Control: with no handler SIGTERM kills the child.
 *   9. a trap, a stop and a fault write the memory log's kept lines (ariel_direct_log_flush_signal,
 *      a stand-in here) before their own line. Control: with nothing kept the check fails.
 *
 * Fix A (research/teardown-freeze.md, section 6):
 *  10. ariel_stop, a fault and a missing data import each settle the GPU queues once
 *      (ariel_agc_submit_settle_stop, a stand-in here that counts its calls in shared memory and
 *      gives one "[settle]" line) after their own line and before the exit, with the 3 s bound; the
 *      settle line is written. Control: a stop with the stand-in told to give no line fails the
 *      line check (it sees the line, or misses it). What the settle itself does is test_agc_submit's.
 *      The note (trap_note: the title's options) is written by each end too, once; without one, nothing.
 *
 * Small stacks (research/clean-room/title-i-fiber.md, D9):
 *  11. the sampler's and the close handler's signals leave the interrupted stack alone: a thread on a
 *      filled buffer of 2 KiB (a fiber's context in title I) takes both, and only its own part of the
 *      buffer changes. Control: with no alternate stack the same check fails.
 *  12. an exception raised on a thread while the sampler samples it (kernel_exception.c, the real one):
 *      the title's handler is given a stack pointer of the thread's own stack and runs there, never on
 *      the alternate stack. Control: the sampler's signal mask emptied, as it was, and the same check
 *      sees both in the alternate stack.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include "ariel/title_end.h"
#include "process.h"
#include "trap.h"

struct ariel_process g_ariel;
unsigned ariel_agc_submit_settle(uint64_t timeout_ns) { (void)timeout_ns; return 0; }
void ariel_agc_submit_open_gates(void) {}
void ariel_agc_submit_report_queues(void) {}
void ariel_agc_submit_report_pending(void) {}
/* fix A: the stop's settle, a stand-in; its calls and the bound it was given, in memory shared with
 * the children (main maps it) */
static volatile uint64_t *g_settle;     /* [0] calls, [1] the last bound (ns) */
static bool g_settle_quiet;             /* the control: no line */
unsigned ariel_agc_submit_settle_stop(uint64_t timeout_ns, char *line, size_t n)
{
	if (g_settle) {
		g_settle[0]++;
		g_settle[1] = timeout_ns;
	}
	snprintf(line, n, "%s", g_settle_quiet ? "" : "[settle] the stand-in settled\n");
	return 0;
}
static volatile int g_exiting_calls;    /* the close handler's call into agc_submit.c (M1) */
static uint64_t g_data_slot;            /* a data import's guard address (touch_data) */
static void touch_data(void) { (void)*(volatile int *)(uintptr_t)g_data_slot; }
void ariel_agc_submit_exiting(void) { g_exiting_calls++; }

/* the thread's PS5 name (pthread_thread.c) and the title's handlers (kernel_exception.c) */
static const char *g_name = "TestMain";
const char *ariel_thread_name(void) { return g_name; }
static void title_handler(int sig, void *uc) { (void)sig; (void)uc; }
int sceKernelInstallExceptionHandler(int signum, void *handler);
int sceKernelRaiseException(struct ps5_thread *t, int signum);
/* what kernel_exception.c needs of the loader and of pthread_thread.c; a thread's handle is its host id */
static __thread uint8_t g_area[ARIEL_THREAD_AREA] __attribute__((aligned(64)));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_area; }
int ariel_thread_kill(struct ps5_thread *t, int hostsig) { return pthread_kill((pthread_t)(uintptr_t)t, hostsig); }

/* every mprotect of this process, counted when it takes execute away from a stub page */
static uintptr_t g_stub_lo, g_stub_hi;
static bool g_watch;
static unsigned g_noexec;
int mprotect(void *addr, size_t len, int prot)
{
	uintptr_t a = (uintptr_t)addr;
	if (g_watch && a < g_stub_hi && g_stub_lo < a + len && !(prot & PROT_EXEC))
		g_noexec++;
	return (int)syscall(SYS_mprotect, addr, len, prot);
}

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* calls the stub in a child; its trap line (stdout through a pipe) into out; the exit code */
static int call_stub(uint64_t stub, char *out, size_t n)
{
	int p[2];
	if (pipe(p))
		return -1;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		dup2(p[1], 1);
		((void (*)(void))(uintptr_t)stub)();
		_exit(0);
	}
	close(p[1]);
	ssize_t r = read(p[0], out, n - 1);
	out[r > 0 ? r : 0] = 0;
	close(p[0]);
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* runs fn in a child; its stdout into out; the exit code, or -1 when a signal killed it */
static int in_child(void (*fn)(void), char *out, size_t n)
{
	int p[2];
	if (pipe(p))
		return -1;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		dup2(p[1], 1);
		fn();
		_exit(0);
	}
	close(p[1]);
	size_t len = 0;
	ssize_t r;
	while (len + 1 < n && (r = read(p[0], out + len, n - 1 - len)) > 0)
		len += (size_t)r;
	out[len] = 0;
	close(p[0]);
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static volatile int g_zero;
static void divide(void)
{
	volatile int x = 7 / g_zero;
	(void)x;
}

static __attribute__((noinline)) int deep(int n)
{
	volatile char pad[4096];
	pad[0] = (char)n;
	return n > 1000000000 ? n : deep(n + 1) + pad[0];      /* the bound only quiets the warning */
}
static void overflow_main(void)
{
	ariel_altstack_on();            /* as ariel_threads_init_main does for the title's main */
	deep(0);
}

static void *overflow_thread_fn(void *arg)
{
	(void)arg;
	ariel_altstack_on();            /* as thread_start does for every title thread */
	deep(0);
	return NULL;
}
static void overflow_thread(void)
{
	g_name = "Worker7";
	pthread_t t;
	pthread_attr_t a;
	pthread_attr_init(&a);
	pthread_attr_setstacksize(&a, 256u << 10);
	pthread_create(&t, &a, overflow_thread_fn, NULL);
	pthread_join(t, NULL);
}

static uint64_t g_stub;
static void call_trap(void)
{
	g_name = "Loader9";
	((void (*)(void))(uintptr_t)g_stub)();
}
static void stop_title(void)
{
	g_name = "Audio3";
	ariel_stop("a test stop\n");
}
static void stop_host(void)
{
	g_name = NULL;
	prctl(PR_SET_NAME, "ariel-test", 0, 0, 0);
	ariel_stop("a test stop\n");
}

/* the memory log's flush (kernel_direct.c ariel_direct_log_flush_signal, a weak reference in
 * trap.c): a stand-in that writes one kept line when g_kept */
static bool g_kept;
void ariel_direct_log_flush_signal(void)
{
	static const char m[] = "[memory] a kept line\n";
	if (g_kept)
		(void)!write(1, m, sizeof m - 1);
}

/* 9. a trap, a stop and a fault write the memory log's kept lines before their own. Control: with
 * nothing kept the order check fails (it sees the line, or misses it) */
static bool kept_first(const char *out, const char *own)
{
	const char *k = strstr(out, "[memory] a kept line\n"), *o = strstr(out, own);
	return k && o && k < o;
}

static void kept_checks(void)
{
	char line[1024];
	g_kept = true;
	expect("kept lines, a trap: the trap exit", in_child(call_trap, line, sizeof line), TRAP_EXIT);
	expect("... written before the [trap] line", kept_first(line, "[trap] the title called"), 1);
	expect("kept lines, a stop: the trap exit", in_child(stop_title, line, sizeof line), TRAP_EXIT);
	expect("... written before the stop's line", kept_first(line, "[trap] Ariel stops the run"), 1);
	expect("kept lines, a fault: the fault exit", in_child(divide, line, sizeof line), FAULT_EXIT);
	expect("... written before the [fault] line", kept_first(line, "[fault] SIGFPE"), 1);
	g_kept = false;
	expect("control: nothing kept, a stop: the trap exit", in_child(stop_title, line, sizeof line), TRAP_EXIT);
	expect("control (must fail): the order check sees no kept line", kept_first(line, "[trap] Ariel stops the run"), 0);
}

/* 10. fix A: every stop path settles once, after its own line, with the 3 s bound */
static bool settled_after(const char *out, const char *own)
{
	const char *o = strstr(out, own), *s = strstr(out, "[settle] the stand-in settled\n");
	return o && s && o < s && g_settle[0] == 1u && g_settle[1] == 3000000000ull;
}

static void settle_checks(void)
{
	char line[1024];
	g_settle[0] = g_settle[1] = 0;
	expect("settle, a stop: the trap exit", in_child(stop_title, line, sizeof line), TRAP_EXIT);
	expect("... settled once with the 3 s bound, its line after the stop's", settled_after(line,
	       "[trap] Ariel stops the run"), 1);
	g_settle[0] = g_settle[1] = 0;
	expect("settle, a fault: the fault exit", in_child(divide, line, sizeof line), FAULT_EXIT);
	expect("... settled once with the 3 s bound, its line after the fault's", settled_after(line, "[fault] SIGFPE"), 1);
	g_settle[0] = g_settle[1] = 0;
	g_data_slot = trap_data("libSceTestE", "EEEEEEEEEEE");
	expect("settle, a missing data import: the trap exit", in_child(touch_data, line, sizeof line), TRAP_EXIT);
	expect("... settled once with the 3 s bound, its line after the trap's", settled_after(line,
	       "[trap] the title touched the data import libSceTestE:EEEEEEEEEEE"), 1);
	g_settle[0] = g_settle[1] = 0;
	g_settle_quiet = true;
	expect("control: a stop whose settle gives no line: the trap exit", in_child(stop_title, line, sizeof line),
	       TRAP_EXIT);
	expect("control (must fail): the settle line check sees no line", settled_after(line,
	       "[trap] Ariel stops the run"), 0);
	g_settle_quiet = false;
}

/* the note of the run's end, once, in each kind of end */
static unsigned noted(void (*end)(void))
{
	char out[2048];
	unsigned n = 0;
	in_child(end, out, sizeof out);
	for (const char *p = out; (p = strstr(p, "[option] a made-up note\n")); p++)
		n++;
	return n;
}

static void note_checks(void)
{
	expect("note, none given: a stop writes none", noted(stop_title), 0);
	trap_note("[option] a made-up note\n");
	expect("note, a trap", noted(call_trap), 1);
	expect("note, a missing data import", noted(touch_data), 1);
	expect("note, a stop", noted(stop_title), 1);
	expect("note, a fault", noted(divide), 1);
	trap_note(NULL);
}

/* 11. the thread stands on g_small (its top 16 bytes its own) until g_leave */
static uint8_t g_small[2048] __attribute__((aligned(16)));
static volatile int g_standing, g_leave;
static bool g_no_altstack;
static void *small_stack_fn(void *arg)
{
	(void)arg;
	if (!g_no_altstack)
		ariel_altstack_on();
	__asm__ volatile("movq %%rsp, %%rbx\n\t"
			 "movq %0, %%rsp\n\t"
			 "movl $1, %1\n"
			 "1:	pause\n\t"
			 "cmpl $0, %2\n\t"
			 "je 1b\n\t"
			 "movq %%rbx, %%rsp"
			 : : "r"(g_small + sizeof g_small - 16), "m"(g_standing), "m"(g_leave) : "rbx", "cc", "memory");
	return NULL;
}
/* the exit code: 0 with the buffer as it was, 1 changed, 2 a signal not handled */
static void small_stack_child(void)
{
	char at[256];
	pthread_t t;
	memset(g_small, 0xa5, sizeof g_small);
	trap_term_init();
	pthread_create(&t, NULL, small_stack_fn, NULL);
	while (!g_standing)
		usleep(100);
	if (trap_sample(t, (uintptr_t)g_small, (uintptr_t)g_small + sizeof g_small, at, sizeof at))
		_exit(2);
	pthread_kill(t, SIGTERM);
	for (int i = 0; i < 2000 && !trap_term_signal(); i++)
		usleep(1000);
	if (trap_term_signal() != SIGTERM)
		_exit(2);
	g_leave = 1;
	pthread_join(t, NULL);
	for (size_t i = 0; i < sizeof g_small; i++)
		if (g_small[i] != 0xa5)
			_exit(1);
}
static void small_stack_checks(void)
{
	char line[1024];
	expect("small stack: a sample and SIGTERM leave it alone", in_child(small_stack_child, line, sizeof line), 0);
	g_no_altstack = true;
	expect("control (must fail): with no alternate stack the check sees the signals' frames",
	       in_child(small_stack_child, line, sizeof line), 1);
	g_no_altstack = false;
}

/* 12. one thread spins, sampled in a loop, while another raises exception 30 on it without a pause */
enum { RAISE_SAMPLES = 1000, RAISE_SAMPLES_MAX = 20000 };
static uintptr_t g_alt_lo, g_own_lo, g_own_hi;
static bool g_open_mask;                /* the control: the sampler's mask empty */
static volatile unsigned g_exc_runs, g_exc_rsp_alt, g_exc_frame_alt, g_exc_not_own;    /* the target's alone */
static volatile int g_raise_stop;
static void where_handler(int sig, void *uc)
{
	(void)sig;
	uintptr_t rsp = *(const uint64_t *)(const void *)((const uint8_t *)uc + 0xf8), fp = (uintptr_t)__builtin_frame_address(0);
	g_exc_runs++;
	g_exc_rsp_alt += rsp - g_alt_lo < ARIEL_ALTSTACK_BYTES;
	g_exc_frame_alt += fp - g_alt_lo < ARIEL_ALTSTACK_BYTES;
	g_exc_not_own += rsp < g_own_lo || rsp >= g_own_hi || fp < g_own_lo || fp >= g_own_hi;
}
static void *raised_fn(void *arg)
{
	pthread_attr_t a;
	void *base = NULL;
	size_t size = 0;
	if (pthread_getattr_np(pthread_self(), &a))
		return arg;
	pthread_attr_getstack(&a, &base, &size);
	pthread_attr_destroy(&a);
	g_own_lo = (uintptr_t)base, g_own_hi = g_own_lo + size;
	g_alt_lo = (uintptr_t)ariel_altstack_on();
	__atomic_store_n(&g_standing, 1, __ATOMIC_RELEASE);
	while (!g_leave)
		__builtin_ia32_pause();
	return arg;
}
static void *raiser_fn(void *t)
{
	while (!g_raise_stop)
		sceKernelRaiseException(t, 30);
	return NULL;
}
/* the exit code: 0 nothing in the alternate stack, 1 something, 2 the check did not run */
static void raised_child(void)
{
	char at[256];
	pthread_t t, r;
	if (sceKernelInstallExceptionHandler(30, (void *)where_handler) || pthread_create(&t, NULL, raised_fn, NULL))
		_exit(2);
	while (!__atomic_load_n(&g_standing, __ATOMIC_ACQUIRE))
		usleep(100);
	if (!g_alt_lo || trap_sample(t, g_own_lo, g_own_hi, at, sizeof at))    /* installs the sampler */
		_exit(2);
	if (g_open_mask) {
		struct sigaction sa;
		sigaction(SIGPROF, NULL, &sa);
		sigemptyset(&sa.sa_mask);
		sigaction(SIGPROF, &sa, NULL);
	}
	if (pthread_create(&r, NULL, raiser_fn, (void *)(uintptr_t)t))
		_exit(2);
	unsigned tried = 0, got = 0;
	while (tried < RAISE_SAMPLES || (g_open_mask && !g_exc_rsp_alt && tried < RAISE_SAMPLES_MAX)) {
		tried++;
		got += !trap_sample(t, g_own_lo, g_own_hi, at, sizeof at);
	}
	g_raise_stop = 1;
	pthread_join(r, NULL);
	g_leave = 1;
	pthread_join(t, NULL);
	printf("[raise] %u samples answered of %u, %u exceptions: rsp in the alternate stack %u, the handler's frame "
	       "there %u, outside the thread's own stack %u\n", got, tried, g_exc_runs, g_exc_rsp_alt, g_exc_frame_alt,
	       g_exc_not_own);
	fflush(stdout);
	if (got < tried / 2 || !g_exc_runs)
		_exit(2);
	_exit(g_exc_rsp_alt || g_exc_frame_alt || g_exc_not_own ? 1 : 0);
}
static void raised_checks(void)
{
	static char out[65536];
	const char *l;
	for (int control = 0; control < 2; control++) {
		g_open_mask = control;
		expect(control ? "control (must fail): with the sampler's mask empty the check sees the alternate stack" :
		       "raise: an exception during a sample is given the thread's own stack and runs on it",
		       in_child(raised_child, out, sizeof out), control);
		if ((l = strstr(out, "[raise]")))
			printf("[trap] %s%s", control ? "control, mask empty: " : "", l + 8);
	}
	g_open_mask = false;
}

static void fault_checks(void)
{
	char line[1024];
	expect("SIGFPE: the fault exit", in_child(divide, line, sizeof line), FAULT_EXIT);
	expect("... a [fault] SIGFPE line", strstr(line, "[fault] SIGFPE at ") != NULL, 1);
	expect("... names the thread", strstr(line, "title thread \"TestMain\"") != NULL, 1);
	expect("... names the title's handler for signal 8, not delivered",
	       strstr(line, "handler for signal 8") != NULL, 1);
	expect("main-thread overflow: the fault exit", in_child(overflow_main, line, sizeof line),
	       FAULT_EXIT);
	expect("... a [fault] SIGSEGV line", strstr(line, "[fault] SIGSEGV at ") != NULL, 1);
	expect("... no handler line for signal 11", strstr(line, "handler for signal") == NULL, 1);
	expect("thread overflow: the fault exit", in_child(overflow_thread, line, sizeof line),
	       FAULT_EXIT);
	expect("... names the thread", strstr(line, "title thread \"Worker7\"") != NULL, 1);

	struct sigaction sa;
	sigaction(SIGSEGV, NULL, &sa);
	expect("SIGSEGV handler on the alternate stack", (sa.sa_flags & SA_ONSTACK) != 0, 1);
	expect("SIGSEGV handler blocks SIGUSR1 (a raised exception)", sigismember(&sa.sa_mask, SIGUSR1),
	       1);
	sigaction(SIGFPE, NULL, &sa);
	expect("SIGFPE handled", (sa.sa_flags & SA_SIGINFO) != 0, 1);
	sigaction(SIGTRAP, NULL, &sa);
	expect("SIGTRAP handled", (sa.sa_flags & SA_SIGINFO) != 0, 1);

	g_stub = trap_func("libSceTestC", "CCCCCCCCCCC");
	expect("a trap: the trap exit", in_child(call_trap, line, sizeof line), TRAP_EXIT);
	expect("... names the thread", strstr(line, "title thread \"Loader9\"") != NULL, 1);
	expect("ariel_stop on a title thread: the trap exit", in_child(stop_title, line, sizeof line),
	       TRAP_EXIT);
	expect("... names the thread", strstr(line, "title thread \"Audio3\"") != NULL, 1);
	expect("ariel_stop on Ariel's own thread: the trap exit", in_child(stop_host, line, sizeof line),
	       TRAP_EXIT);
	expect("... names it by its host name", strstr(line, "\"ariel-test\"") != NULL, 1);
}

/* ---- 7. the end record (ariel/title_end.h, sdk/PROPOSAL-title-end-notice.md) ----
 * fn in a child with ARIEL_END_FD set to a pipe (or not, with_fd false); the record read back
 * into rec (empty when none) and the child's exit code */
static bool g_env_hidden;
static int end_child(void (*fn)(void), bool with_fd, char *rec, size_t n)
{
	int p[2], q[2];
	if (pipe(p) || pipe(q))
		return -1;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		close(p[0]);
		dup2(q[1], 1);                  /* the log lines, not judged here */
		char v[16];
		snprintf(v, sizeof v, "%d", p[1]);
		if (with_fd)
			setenv("ARIEL_END_FD", v, 1);
		else
			unsetenv("ARIEL_END_FD");
		trap_end_init();
		g_env_hidden = getenv("ARIEL_END_FD") == NULL;
		if (!g_env_hidden)
			_exit(99);
		fn();
		_exit(0);
	}
	close(p[1]);
	close(q[1]);
	size_t len = 0;
	ssize_t r;
	while (len + 1 < n && (r = read(p[0], rec + len, n - 1 - len)) > 0)
		len += (size_t)r;
	rec[len] = 0;
	char sink[4096];
	while (read(q[0], sink, sizeof sink) > 0)
		;
	close(p[0]);
	close(q[0]);
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void two_ends(void)
{
	trap_end(203, "the first", "first detail");
	trap_end(301, "the second", "second detail");
}

static void end_checks(void)
{
	char rec[1024];
	struct ariel_end e;
	expect("end record, a missing function: the trap exit", end_child(call_trap, true, rec, sizeof rec), TRAP_EXIT);
	expect("... one record", ariel_end_parse(rec, &e), 0);
	expect("... AR-201", e.code, ARIEL_END_MISSING_FUNC);
	expect("... the subject is the library and the name", strcmp(e.subject, "libSceTestC (name not known)"), 0);
	expect("... the detail is the log's [trap] line", strstr(e.detail, "[trap] the title called libSceTestC:") != NULL,
	       1);
	expect("... one line only", (long long)(strchr(rec, '\n') - rec + 1), (long long)strlen(rec));

	g_data_slot = trap_data("libSceTestD", "DDDDDDDDDDD");
	expect("end record, a missing data import: the trap exit", end_child(touch_data, true, rec, sizeof rec),
	       TRAP_EXIT);
	expect("... AR-202", ariel_end_parse(rec, &e) == 0 ? (long long)e.code : -1, ARIEL_END_MISSING_DATA);
	expect("... the subject", strncmp(e.subject, "libSceTestD ", 12), 0);

	expect("end record, ariel_stop: the trap exit", end_child(stop_title, true, rec, sizeof rec), TRAP_EXIT);
	expect("... AR-203", ariel_end_parse(rec, &e) == 0 ? (long long)e.code : -1, ARIEL_END_STOPPED);
	expect("... the subject is the reason, its LF cut", strcmp(e.subject, "a test stop"), 0);

	expect("end record, a fault: the fault exit", end_child(divide, true, rec, sizeof rec), FAULT_EXIT);
	expect("... AR-301", ariel_end_parse(rec, &e) == 0 ? (long long)e.code : -1, ARIEL_END_FAULT);
	expect("... the subject names the signal and the place", strncmp(e.subject, "SIGFPE at ", 10), 0);

	expect("end record: the first end only", end_child(two_ends, true, rec, sizeof rec), 0);
	expect("... AR-203, not the second", ariel_end_parse(rec, &e) == 0 ? (long long)e.code : -1, 203);
	expect("... one record in the pipe", strstr(rec, "AR-301") == NULL, 1);

	/* control: the same trap without the variable writes nothing */
	expect("control, no ARIEL_END_FD: the trap exit", end_child(call_trap, false, rec, sizeof rec), TRAP_EXIT);
	expect("... no record", (long long)strlen(rec), 0);
	/* control: the parser refuses what is not a record */
	expect("control, the parser refuses a log line", ariel_end_parse("[trap] the title called x\n", &e), -1);
	expect("control, the parser refuses a record with no LF", ariel_end_parse("AR-201\tx\ty", &e), -1);

	/* the format: a TAB or LF in a field becomes a space; an overlong detail is cut, its LF kept */
	char big[2000];
	memset(big, 'x', sizeof big - 1);
	big[sizeof big - 1] = 0;
	char out[ARIEL_END_RECORD_MAX];
	size_t n = ariel_end_format(out, sizeof out, 201, "a\tb", big);
	expect("format: cut to the record size", (long long)n, ARIEL_END_RECORD_MAX - 1);
	expect("... ends with LF", out[n - 1], '\n');
	expect("... parses", ariel_end_parse(out, &e), 0);
	expect("... the TAB in the subject a space", strcmp(e.subject, "a b"), 0);
	expect("every code has a summary", ariel_end_lookup(101) && ariel_end_lookup(102) && ariel_end_lookup(103) &&
	       ariel_end_lookup(201) && ariel_end_lookup(202) && ariel_end_lookup(203) && ariel_end_lookup(301) &&
	       ariel_end_lookup(302) && ariel_end_lookup(303) && ariel_end_lookup(304), 1);
	expect("an unknown code has none", ariel_end_lookup(999) == NULL, 1);
}

/* 8. the system closes the title (M1): SIGTERM, then SIGINT, delivered to a child with the handler
 * installed; the child prints what it saw. The handler opens the gates at once (one call into
 * agc_submit.c per signal), keeps the first signal for the watch thread, restarts the title's
 * system calls and blocks every signal while it runs (sigaction read back). */
static void term_child(void)
{
	if (trap_term_init())
		_exit(2);
	struct sigaction sa;
	sigaction(SIGTERM, NULL, &sa);
	sigset_t all;
	sigfillset(&all);
	int masked = 1;
	for (int s = 1; s < 32; s++)
		if (s != SIGKILL && s != SIGSTOP && sigismember(&all, s) && !sigismember(&sa.sa_mask, s))
			masked = 0;
	int before = trap_term_signal();
	kill(getpid(), SIGTERM);
	int calls1 = g_exiting_calls, sig1 = trap_term_signal();
	kill(getpid(), SIGINT);
	printf("before %d calls %d sig %d calls %d sig %d restart %d masked %d\n", before, calls1, sig1, g_exiting_calls,
	       trap_term_signal(), (sa.sa_flags & SA_RESTART) != 0, masked);
	fflush(stdout);
}
static void term_child_no_handler(void)
{
	kill(getpid(), SIGTERM);
	printf("alive\n");
}

static void term_checks(void)
{
	char out[512];
	expect("M1 close: the child lives through SIGTERM and SIGINT", in_child(term_child, out, sizeof out), 0);
	expect("... no signal before, SIGTERM opens the gates once and is kept, SIGINT opens them again and the "
	       "first stays; SA_RESTART; every signal blocked in the handler",
	       strcmp(out, "before 0 calls 1 sig 15 calls 2 sig 15 restart 1 masked 1\n"), 0);
	if (strcmp(out, "before 0 calls 1 sig 15 calls 2 sig 15 restart 1 masked 1\n"))
		printf("[bad]   the child said: %s", out);
	/* control: without the handler the same SIGTERM ends the child at once (no line, no exit) */
	expect("M1 control: with no handler SIGTERM kills the child", in_child(term_child_no_handler, out, sizeof out), -1);
	expect("... before its line", (long long)strlen(out), 0);
}

/* 8. trap_sample_regs (ariel-run --profile): a running thread's registers at the sample. The
 * thread spins in a loop that holds known values in r13 and r15 (as a title's loop holds its
 * index and bound) until g_spin_stop is set. */
static volatile int g_spin_stop, g_spin_ready;
static void *spin_thread(void *arg)
{
	(void)arg;
	g_spin_ready = 1;
	__asm__ volatile("movabs $0x1234abcd5678, %%r13\n\t"
			 "mov $0x42, %%r15\n\t"
			 "1: pause\n\t"
			 "cmpl $0, %0\n\t"
			 "je 1b"
			 : : "m"(g_spin_stop) : "r13", "r15", "memory", "cc");
	return NULL;
}

static void sample_checks(void)
{
	pthread_t t;
	expect("sample: the spinning thread starts", pthread_create(&t, NULL, spin_thread, NULL), 0);
	while (!g_spin_ready)
		;
	struct timespec d = { 0, 20000000 };
	nanosleep(&d, NULL);
	pthread_attr_t a;
	void *base = NULL;
	size_t size = 0;
	if (!pthread_getattr_np(t, &a)) {
		pthread_attr_getstack(&a, &base, &size);
		pthread_attr_destroy(&a);
	}
	char out[1600] = "";
	uintptr_t lo = (uintptr_t)base, hi = lo + size;
	expect("sample_regs: answered", trap_sample_regs(t, lo, hi, out, sizeof out), 0);
	expect("sample_regs: r13 as the loop holds it", strstr(out, "r13=0x1234abcd5678") != NULL, 1);
	expect("sample_regs: r15 as the loop holds it", strlen(out) >= 9 && !strcmp(out + strlen(out) - 9, " r15=0x42"), 1);
	expect("sample_regs: 16 registers", strstr(out, "; registers rax=") != NULL && strstr(out, " r15=") != NULL, 1);
	/* control (must fail): a value the loop never holds is not found, so the checks above see a
	 * wrong register */
	g_checks++;
	if (strstr(out, "r13=0x1111 ") || !strstr(out, "r13=")) {
		printf("[bad] control: sample_regs shows a value never held\n");
		g_bad++;
	} else {
		printf("[trap] control (must fail): a value never held in r13: not seen\n");
	}
	char plain[1600] = "";
	expect("sample (plain): answered", trap_sample(t, lo, hi, plain, sizeof plain), 0);
	expect("sample (plain): no registers (the stall report unchanged)", strstr(plain, "registers") == NULL, 1);
	g_spin_stop = 1;
	pthread_join(t, NULL);
}

/* 9. trap_sample_site (ariel-run --profile's main-thread samples): a short key per sample. A host
 * function's place is its symbol without the offset, followed by the nearest title address on the
 * stack; title code is module+offset. The "title" here is a fake module laid over this file's own
 * functions (trap_add_module; registered last, as the table keeps its entries). */
static volatile int g_site_stop;
/* an Ariel function (ARIEL_CALL; exported, so dladdr names it, test_trap being linked -rdynamic as
 * ariel-run is) that spins until g_site_stop */
__attribute__((noinline)) void ariel_spin_call(void);
__attribute__((noinline)) void ariel_spin_call(void)
{
	ARIEL_CALL("");
	g_spin_ready = 1;
	while (!g_site_stop)
		__asm__ volatile("pause" ::: "memory");
}
/* the "title" thread: the main thread of process.h's profile figures, calling into "Ariel" */
static void *caller_thread(void *arg)
{
	__atomic_store_n(&g_ariel_call_timing, 1, __ATOMIC_RELAXED);   /* as ariel-run --profile */
	__atomic_store_n(&g_ariel_call_main_tp, __builtin_thread_pointer(), __ATOMIC_RELAXED);
	ariel_spin_call();
	return arg;
}

/* the key's host part: a symbol with no "+0x" offset, then " < " and the module named */
static bool host_site_ok(const char *site, const char *module)
{
	const char *lt = strstr(site, " < ");
	char want[64];
	snprintf(want, sizeof want, " < %s+0x", module);
	return lt && lt > site && !memmem(site, (size_t)(lt - site), "+0x", 3) && !strncmp(lt, want, strlen(want));
}

static void site_checks(void)
{
	pthread_attr_t a;
	void *base = NULL;
	size_t size = 0;
	char site[400] = "", plain[1600] = "";
	/* a thread inside an Ariel function, called from "title" code (the fake module ends before the
	 * Ariel function if the compiler placed it just after) */
	uint64_t bt = (uint64_t)(uintptr_t)caller_thread, af = (uint64_t)(uintptr_t)ariel_spin_call;
	trap_add_module("fake-title.bin", bt, af > bt && af - bt < 256 ? af - bt : 256);
	g_spin_ready = 0;
	pthread_t t;
	expect("site: the calling thread starts", pthread_create(&t, NULL, caller_thread, NULL), 0);
	while (!g_spin_ready)
		;
	struct timespec d = { 0, 20000000 };
	nanosleep(&d, NULL);
	if (!pthread_getattr_np(t, &a)) {
		pthread_attr_getstack(&a, &base, &size);
		pthread_attr_destroy(&a);
	}
	uintptr_t lo = (uintptr_t)base, hi = lo + size;
	const char *call = NULL;
	expect("site (host): answered", trap_sample_site(t, lo, hi, site, sizeof site, &call), 0);
	expect("site (host): the symbol with no offset, then the title caller", host_site_ok(site, "fake-title.bin"), 1);
	if (!host_site_ok(site, "fake-title.bin"))
		printf("[bad]   site: %s\n", site);
	expect("site (host): the symbol is the Ariel function's", !strncmp(site, "ariel_spin_call < ", 18), 1);
	expect("site (host): the main thread's Ariel function", call && !strcmp(call, "ariel_spin_call"), 1);
	/* control (must fail): the plain sample's first place keeps its offset, so the check above
	 * sees an unstripped key */
	expect("site (control): plain sample answered", trap_sample(t, lo, hi, plain, sizeof plain), 0);
	char *sp = strchr(plain, ' ');
	if (sp)
		*sp = 0;
	strncat(plain, " < fake-title.bin+0x0", sizeof plain - strlen(plain) - 1);
	g_checks++;
	if (host_site_ok(plain, "fake-title.bin")) {
		printf("[bad] control: a key with the offset passed the check (%s)\n", plain);
		g_bad++;
	} else {
		printf("[trap] control (must fail): a key with the offset (%s): seen\n", plain);
	}
	g_site_stop = 1;
	pthread_join(t, NULL);
	expect("site: the Ariel call unwound (no innermost call left)", g_ariel_call_main_cur == NULL, 1);
	__atomic_store_n(&g_ariel_call_main_tp, NULL, __ATOMIC_RELAXED);
	/* title code: module+offset, nothing after it */
	trap_add_module("fake-spin.bin", (uint64_t)(uintptr_t)spin_thread, 256);
	g_spin_stop = 0, g_spin_ready = 0;
	expect("site: the spinning thread starts", pthread_create(&t, NULL, spin_thread, NULL), 0);
	while (!g_spin_ready)
		;
	nanosleep(&d, NULL);
	if (!pthread_getattr_np(t, &a)) {
		pthread_attr_getstack(&a, &base, &size);
		pthread_attr_destroy(&a);
	}
	lo = (uintptr_t)base, hi = lo + size;
	expect("site (title): answered", trap_sample_site(t, lo, hi, site, sizeof site, &call), 0);
	expect("site (title): module+offset alone", !strncmp(site, "fake-spin.bin+0x", 16) && !strstr(site, " < "), 1);
	/* this thread is not the main one: no Ariel function, though the calling thread named one */
	expect("site (title): no Ariel function for a thread that is not the main one", call == NULL, 1);
	if (strncmp(site, "fake-spin.bin+0x", 16))
		printf("[bad]   site: %s\n", site);
	g_spin_stop = 1;
	pthread_join(t, NULL);
}

int main(void)
{
	expect("trap_init", trap_init(256, 16), 0);
	expect("a title's handler for signal 8", sceKernelInstallExceptionHandler(8, (void *)title_handler), 0);
	uint64_t s0 = trap_func("libSceTestA", "AAAAAAAAAAA");
	expect("a trap before the finalize", s0 != 0, 1);
	g_stub_lo = (uintptr_t)s0, g_stub_hi = g_stub_lo + 256 * 32;
	expect("trap_finalize", trap_finalize(), 0);
	g_watch = true;
	uint64_t s1 = trap_func("libSceTestB", "BBBBBBBBBBB");
	g_watch = false;
	expect("a trap after the finalize", s1 != 0, 1);
	expect("the same import gives the same stub", trap_func("libSceTestA", "AAAAAAAAAAA") == s0, 1);
	expect("no stub page lost execute after the finalize", g_noexec, 0);
	expect("two function traps", trap_nfunc(), 2);

	char line[512];
	expect("the stub bound after the finalize: the trap exit", call_stub(s1, line, sizeof line), TRAP_EXIT);
	expect("... names its own import", strstr(line, "libSceTestB:BBBBBBBBBBB") != NULL, 1);
	expect("the stub bound before: the trap exit", call_stub(s0, line, sizeof line), TRAP_EXIT);
	expect("... names its own import", strstr(line, "libSceTestA:AAAAAAAAAAA") != NULL, 1);

	fault_checks();
	small_stack_checks();
	raised_checks();
	end_checks();
	term_checks();
	sample_checks();
	kept_checks();
	g_settle = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	expect("the settle stand-in's shared page", g_settle != MAP_FAILED, 1);
	if (g_settle != MAP_FAILED) {
		settle_checks();
		note_checks();
	}
	site_checks();     /* last: its fake modules stay in the table */

	printf("[trap] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 3 : 0;
}
