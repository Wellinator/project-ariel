// SPDX-License-Identifier: MIT
/* Project Ariel - the title loader: traps for imports nothing provides (trap.h). */
#define _GNU_SOURCE
#include "trap.h"
#include "process.h"

#include "ariel/title_end.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <ucontext.h>
#include <unistd.h>

#define STUB_BYTES 32u
#define GUARD_BYTES 64u

struct trap_entry {
	char lib[64];
	char nid[16];
};

static struct trap_entry *g_func, *g_data;
static unsigned g_nfunc, g_ndata, g_maxfunc, g_maxdata;
static uint8_t *g_stubs, *g_guard;
static bool g_final;            /* trap_finalize ran: the stubs are read-execute, every one written */
static int g_trap_exit = TRAP_EXIT, g_fault_exit = FAULT_EXIT;

/* the names table (NID, library, name), system/libs/nid_names.tsv */
struct nid_name {
	char nid[16], lib[48], name[80];
};
static struct nid_name *g_names;
static unsigned g_nnames;

/* the loaded modules, to describe an address as module+offset */
static const char *g_mod_name[64];
static uint64_t g_mod_base[64], g_mod_span[64];
static unsigned g_nmod;

static const char *name_of(const char *lib, const char *nid)
{
	for (unsigned i = 0; i < g_nnames; i++)
		if (!strcmp(g_names[i].nid, nid) && !strcmp(g_names[i].lib, lib))
			return g_names[i].name;
	return "(name not known)";
}

static void describe(uint64_t a, char *out, size_t n)
{
	for (unsigned i = 0; i < __atomic_load_n(&g_nmod, __ATOMIC_ACQUIRE); i++)
		if (a >= g_mod_base[i] && a < g_mod_base[i] + g_mod_span[i]) {
			snprintf(out, n, "%s+%#llx", g_mod_name[i], (unsigned long long)(a - g_mod_base[i]));
			return;
		}
	snprintf(out, n, "%#llx (outside the title)", (unsigned long long)a);
}

/* ---- a running thread's code position (ariel-run's stall report) ----
 * SIGPROF to one thread: its handler takes RIP from the signal context and follows the RBP chain
 * while each frame lies inside the thread's stack (title code built with frame pointers gives its
 * callers; without them the chain stops early). SA_RESTART, and only threads the kernel reports
 * running are sampled, so a blocked call is rarely interrupted (the state can change between the
 * read and the signal; SA_RESTART does not restart epoll_wait, select or sigtimedwait: signal(7)). */
#define SAMPLE_MAX 8
static volatile uint64_t g_sample[SAMPLE_MAX];
static volatile int g_sample_n;
static volatile uintptr_t g_sample_lo, g_sample_hi;
static volatile sig_atomic_t g_sample_done;
#define STACK_WORDS 2048                /* 16 KiB from the stack pointer up */
static volatile uint64_t g_stack[STACK_WORDS];
static volatile size_t g_stack_n;
/* the general registers at the sample, in g_reg_name's order (ariel-run --profile) */
static const char *const g_reg_name[16] = { "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rbp", "rsp",
					    "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15" };
static const int g_reg_index[16] = { REG_RAX, REG_RBX, REG_RCX, REG_RDX, REG_RSI, REG_RDI, REG_RBP, REG_RSP,
				     REG_R8, REG_R9, REG_R10, REG_R11, REG_R12, REG_R13, REG_R14, REG_R15 };
static volatile uint64_t g_regs[16];
/* the innermost Ariel function of a sampled main thread (ariel-run --profile, process.h
 * g_ariel_call_main_tp), else NULL */
static const char *volatile g_sample_call;

static void on_sample(int sig, siginfo_t *si, void *ctx)
{
	(void)sig;
	(void)si;
	const mcontext_t *mc = &((ucontext_t *)ctx)->uc_mcontext;
	int n = 0;
	g_sample[n++] = (uint64_t)mc->gregs[REG_RIP];
	/* a leaf (glibc's strcmp, memcpy) pushes no frame: its caller's return address is at [rsp]
	 * (a hint: in a non-leaf function that word may be a local) */
	uintptr_t sp0 = (uintptr_t)mc->gregs[REG_RSP];
	if (sp0 >= g_sample_lo && sp0 + 8 <= g_sample_hi)
		g_sample[n++] = *(const uintptr_t *)sp0;
	uintptr_t fp = (uintptr_t)mc->gregs[REG_RBP];
	while (n < SAMPLE_MAX && fp >= g_sample_lo && fp + 16 <= g_sample_hi && !(fp & 7)) {
		const uintptr_t *f = (const uintptr_t *)fp;
		g_sample[n++] = f[1];
		if (f[0] <= fp)
			break;
		fp = f[0];
	}
	g_sample_n = n;
	for (int r = 0; r < 16; r++)
		g_regs[r] = (uint64_t)mc->gregs[g_reg_index[r]];
	/* the top of the stack: a callee without frame pointers (glibc, Ariel) hides its title caller
	 * from the chain, but the return address is still a word on the stack */
	uintptr_t sp = (uintptr_t)mc->gregs[REG_RSP];
	size_t words = 0;
	if (sp >= g_sample_lo && sp < g_sample_hi) {
		words = (g_sample_hi - sp) / 8;
		if (words > STACK_WORDS)
			words = STACK_WORDS;
		memcpy((void *)g_stack, (const void *)sp, words * 8);
	}
	g_stack_n = words;
	void *mtp = __atomic_load_n(&g_ariel_call_main_tp, __ATOMIC_RELAXED);
	const struct ariel_call_stat *c = mtp && mtp == __builtin_thread_pointer() ?
		__atomic_load_n(&g_ariel_call_main_cur, __ATOMIC_RELAXED) : NULL;
	g_sample_call = c ? c->name : NULL;
	g_sample_done = 1;
}

static bool in_title(uint64_t a)
{
	for (unsigned i = 0; i < __atomic_load_n(&g_nmod, __ATOMIC_ACQUIRE); i++)
		if (a >= g_mod_base[i] && a < g_mod_base[i] + g_mod_span[i])
			return true;
	return false;
}

/* an address: module+offset in the title, else the host's symbol (dladdr: glibc, and Ariel's own
 * functions, ariel-run being linked -rdynamic), else the bare address */
static void describe_any(uint64_t a, char *out, size_t n)
{
	Dl_info di;
	if (in_title(a)) {
		describe(a, out, n);
	} else if (dladdr((void *)(uintptr_t)a, &di) && di.dli_sname) {
		snprintf(out, n, "%s+%#llx", di.dli_sname, (unsigned long long)(a - (uint64_t)(uintptr_t)di.dli_saddr));
	} else if (dladdr((void *)(uintptr_t)a, &di) && di.dli_fname) {
		const char *base = strrchr(di.dli_fname, '/');
		snprintf(out, n, "%s+%#llx", base ? base + 1 : di.dli_fname,
			 (unsigned long long)(a - (uint64_t)(uintptr_t)di.dli_fbase));
	} else {
		snprintf(out, n, "%#llx", (unsigned long long)a);
	}
}

/* the thread's position, described ("eboot.bin+0x..." or an address outside the title), into
 * out; 0, or -1 when the handler did not answer within 50 ms */
static int sample(pthread_t host, uintptr_t stack_lo, uintptr_t stack_hi, char *out, size_t n, bool regs)
{
	static bool installed;
	if (!installed) {
		struct sigaction sa;
		memset(&sa, 0, sizeof sa);
		sa.sa_sigaction = on_sample;
		/* on the alternate stack: the thread may stand on a fiber's context of 2 KiB (libs/fiber.c);
		 * the handler reads the interrupted registers from ctx, never its own stack. Every signal
		 * waits until it is done: a raised exception (kernel_exception.c, no SA_ONSTACK) taken inside
		 * it would run the title's handler on the alternate stack and show it a stack pointer in there,
		 * wrong for a title's garbage collector. SIGSEGV and SIGBUS stay open: the handler reads the
		 * thread's stack, and a fault raised while blocked ends the process with no report */
		sa.sa_flags = SA_SIGINFO | SA_RESTART | SA_ONSTACK;
		sigfillset(&sa.sa_mask);
		sigdelset(&sa.sa_mask, SIGSEGV);
		sigdelset(&sa.sa_mask, SIGBUS);
		sigaction(SIGPROF, &sa, NULL);
		installed = true;
	}
	g_sample_lo = stack_lo;
	g_sample_hi = stack_hi;
	g_sample_done = 0;
	if (pthread_kill(host, SIGPROF))
		return -1;
	for (int i = 0; i < 50 && !g_sample_done; i++) {
		struct timespec ts = { 0, 1000000 };
		nanosleep(&ts, NULL);
	}
	if (!g_sample_done)
		return -1;
	size_t len = 0;
	out[0] = 0;
	for (int i = 0; i < g_sample_n && len + 2 < n; i++) {
		char d[160];
		describe_any(g_sample[i], d, sizeof d);
		len += (size_t)snprintf(out + len, n - len, "%s%s", i == 1 ? " ([rsp] " : i ? " < " : "", d);
		if (i == 1)
			len += (size_t)snprintf(out + len, n - len, ")");
	}
	/* the first title code addresses on the stack, nearest first: probable callers (a stale word
	 * can also match: a hint, not a backtrace) */
	int found = 0;
	for (size_t i = 0; i < g_stack_n && found < 4 && len + 2 < n; i++)
		if (in_title(g_stack[i])) {
			char d[160];
			describe(g_stack[i], d, sizeof d);
			len += (size_t)snprintf(out + len, n - len, "%s%s", found ? ", " : "; title addresses on the stack: ", d);
			found++;
		}
	/* the general registers (a loop's index or bound, read by hand against the code) */
	for (int r = 0; regs && r < 16 && len + 2 < n; r++)
		len += (size_t)snprintf(out + len, n - len, "%s%s=%#llx", r ? " " : "; registers ", g_reg_name[r],
					(unsigned long long)g_regs[r]);
	return 0;
}

int trap_sample(pthread_t host, uintptr_t stack_lo, uintptr_t stack_hi, char *out, size_t n)
{
	return sample(host, stack_lo, stack_hi, out, n, false);
}

int trap_sample_regs(pthread_t host, uintptr_t stack_lo, uintptr_t stack_hi, char *out, size_t n)
{
	return sample(host, stack_lo, stack_hi, out, n, true);
}

/* ariel-run --profile's main-thread samples: one short key per sample, so equal places count
 * together: the code position (title code: module+offset; a host function: its symbol without
 * the offset, so a loop inside it is one place; else module+offset or the address), and outside
 * the title the nearest title address on the stack (" < eboot.bin+0x..."; a hint, as in sample);
 * *call: the innermost Ariel function when the sampled thread is the main thread (else NULL) */
int trap_sample_site(pthread_t host, uintptr_t stack_lo, uintptr_t stack_hi, char *out, size_t n, const char **call)
{
	char full[2600];
	*call = NULL;
	if (sample(host, stack_lo, stack_hi, full, sizeof full, false))
		return -1;
	*call = g_sample_call;
	uint64_t pc = g_sample[0];
	Dl_info di;
	if (!in_title(pc) && dladdr((void *)(uintptr_t)pc, &di) && di.dli_sname)
		snprintf(out, n, "%s", di.dli_sname);
	else
		describe_any(pc, out, n);
	if (in_title(pc))
		return 0;
	for (size_t i = 0; i < g_stack_n; i++)
		if (in_title(g_stack[i])) {
			char d[160];
			describe(g_stack[i], d, sizeof d);
			size_t len = strlen(out);
			snprintf(out + len, n - len, " < %s", d);
			break;
		}
	return 0;
}

/* ariel-run --log: stdout is the full log, this descriptor the author's terminal (-1: none) */
int g_status_fd = -1;

/* ---- the end record for the launcher (ariel/title_end.h, sdk/PROPOSAL-title-end-notice.md) ---- */
static int g_end_fd = -1;
static int g_end_done;

void trap_end_init(void)
{
	const char *v = getenv(ARIEL_END_FD_ENV);
	if (!v || !*v)
		return;
	char *e;
	long fd = strtol(v, &e, 10);
	if (*e || fd < 0 || fd > 65535 || fcntl((int)fd, F_GETFD) < 0)
		return;
	fcntl((int)fd, F_SETFD, FD_CLOEXEC);    /* the title's own children do not inherit it */
	g_end_fd = (int)fd;
	unsetenv(ARIEL_END_FD_ENV);             /* not the title's to see */
}

/* the first end only (a second thread's trap after it writes nothing); write(2) of a prepared
 * buffer, called from the signal handlers too */
void trap_end(unsigned code, const char *subject, const char *detail)
{
	if (g_end_fd < 0 || __atomic_exchange_n(&g_end_done, 1, __ATOMIC_ACQ_REL))
		return;
	char rec[ARIEL_END_RECORD_MAX];
	const size_t n = ariel_end_format(rec, sizeof rec, code, subject, detail);
	if (n)
		(void)!write(g_end_fd, rec, n);
}

/* weak: test_trap links this file without kernel_direct.c */
void ariel_direct_log_flush_signal(void) __attribute__((weak));

/* the lines the memory code kept under its lock on this thread, written before an exit's own (a
 * fault inside a memory call, pool_zero_reused's memset, would drop them) */
static void flush_memory_log(void)
{
	if (ariel_direct_log_flush_signal)
		ariel_direct_log_flush_signal();
}

static void say(const char *msg)
{
	(void)!write(1, msg, strlen(msg));
	if (g_status_fd >= 0)
		(void)!write(g_status_fd, msg, strlen(msg));
}

static const char *g_note;      /* trap.h trap_note */

void trap_note(const char *text)
{
	__atomic_store_n(&g_note, text, __ATOMIC_RELEASE);
}

void trap_note_say(void)         /* async-signal safe */
{
	const char *t = __atomic_load_n(&g_note, __ATOMIC_ACQUIRE);
	const int fd[2] = { 1, g_status_fd };
	/* a long note (hundreds of options) can take more than one write */
	for (unsigned i = 0; t && i < 2; i++)
		for (size_t n = fd[i] >= 0 ? strlen(t) : 0, at = 0; at < n;) {
			const ssize_t w = write(fd[i], t + at, n - at);
			if (w > 0)
				at += (size_t)w;
			else if (!w || errno != EINTR)
				break;
		}
}

/* a line for the log and, with --log, for the terminal too (async-signal safe) */
void ariel_status(const char *msg)
{
	fflush(stdout);
	say(msg);
}

/* the calling thread, for a stop or a fault line: a title thread by its PS5 name, one of Ariel's
 * own (no PS5 object) by its host name (prctl, a system call: async-signal safe) */
static void thread_desc(char *out, size_t n)
{
	const char *name = ariel_thread_name();
	if (name) {
		snprintf(out, n, "title thread \"%s\"", name);
		return;
	}
	char host[17] = "";
	prctl(PR_GET_NAME, host, 0, 0, 0);
	snprintf(out, n, "Ariel's thread \"%s\"", host);
}

/* a stop ends the process from this thread: no raised exception (SIGUSR1, kernel_exception.c) may
 * run the title's handler, which parks the thread, inside the report; sigprocmask is async-signal
 * safe (man 7 signal-safety) */
static void block_all(void)
{
	sigset_t all;
	sigfillset(&all);
	sigprocmask(SIG_BLOCK, &all, NULL);
}

/* Fix A (research/teardown-freeze.md, section 6): every stop, fault exit and title exit first lets
 * the GPU buffers already handed over be carried out (a buffer held on the CPU still gets its
 * write-backs and is handed over), so no exit leaves a job on a ring that can never finish (run 15:
 * graphics #1361 waiting for the held compute #1205); one line says what it did. 3 s as the import
 * trap and the run's end: a held exchange ends in milliseconds while the workers run, and 3 s after
 * job_stop's 2 s and the stop dump's 2.5 s and one chunk (agc_dump.c, at a cut or fence stop) stays
 * under the kernel's 10 s gfx timeout. The process is marked ending first (every
 * buffer's gates open before its submission); on a submission worker its own queue's buffers are not
 * carried out, its own last submission's fence is waited for with what is left of the bound; the
 * queues' lock only by trylock (ariel_agc_submit_settle_stop), so this is safe from the fault handler
 * and under the lock. The title's other threads keep running meanwhile (at most the bound): a second
 * stop may interleave its report; the first end record (trap_end) is the one kept. Fix B (agc_submit.c
 * settle_kernel): a job of the title still unsignaled on a ring after the settle (a job hung on the
 * GPU: title D's tess3) keeps the process, and so its VM, until the kernel has timed it out and reset
 * its queue (10 s job timeout + 2 s, re-armed once after a reset while another fence stays open,
 * then the exit regardless; 100 ms more after a reset), a second [settle] line; the fault handler
 * waits the same way (the wait is atomic loads, system calls and the fence ioctl). The stop's worst
 * case: 3 s + 24 s (+ 0.1 s). */
#define STOP_SETTLE_NS 3000000000ull
void ariel_stop_settle(void)
{
	char line[1024];
	trap_note_say();
	ariel_agc_submit_settle_stop(STOP_SETTLE_NS, line, sizeof line);
	say(line);
}

static void trap_handler(uint32_t idx)
{
	block_all();
	flush_memory_log();
	const struct trap_entry *e = idx < __atomic_load_n(&g_nfunc, __ATOMIC_ACQUIRE) ? &g_func[idx] : NULL;
	char msg[512], at[160], who[64];
	describe((uint64_t)(uintptr_t)__builtin_return_address(0), at, sizeof at);
	thread_desc(who, sizeof who);
	snprintf(msg, sizeof msg, "[trap] the title called %s:%s %s from %s; nothing provides it yet (%s)\n",
		 e ? e->lib : "?", e ? e->nid : "?", e ? name_of(e->lib, e->nid) : "", at, who);
	say(msg);
	char subj[160];
	snprintf(subj, sizeof subj, "%s %s", e ? e->lib : "?", e ? name_of(e->lib, e->nid) : "?");
	trap_end(ARIEL_END_MISSING_FUNC, subj, msg);
	trap_note_say();
	/* the GPU buffers the title queued before it: carried out (or stopped) before the exit */
	unsigned left = ariel_agc_submit_settle(3000000000ull);
	if (left) {
		snprintf(msg, sizeof msg, "[trap] %u queued GPU buffer(s) not carried out (waited 3 s at most)\n", left);
		say(msg);
	}
	ariel_agc_submit_report_queues();       /* W4-a: the held buffers, every queue's state */
	if (left)
		ariel_agc_submit_report_pending();  /* each buffer left: its waits and writes */
	_exit(g_trap_exit);
}

static void on_fault(int sig, siginfo_t *si, void *ctx)
{
	uint8_t *a = si->si_addr;
	uint64_t rip = (uint64_t)((ucontext_t *)ctx)->uc_mcontext.gregs[REG_RIP];
	char msg[384], at[160];
	ariel_agc_submit_open_gates();          /* no GPU left at a gate (agc_submit.c, C2) */
	flush_memory_log();
	describe(rip, at, sizeof at);
	if (sig == SIGSEGV && g_guard && a >= g_guard && a < g_guard + (size_t)g_maxdata * GUARD_BYTES) {
		unsigned i = (unsigned)((a - g_guard) / GUARD_BYTES);
		unsigned nd = __atomic_load_n(&g_ndata, __ATOMIC_ACQUIRE);
		snprintf(msg, sizeof msg, "[trap] the title touched the data import %s:%s %s at %s; nothing provides it yet\n",
			 i < nd ? g_data[i].lib : "?", i < nd ? g_data[i].nid : "?",
			 i < nd ? name_of(g_data[i].lib, g_data[i].nid) : "", at);
		say(msg);
		char subj[160];
		snprintf(subj, sizeof subj, "%s %s", i < nd ? g_data[i].lib : "?",
			 i < nd ? name_of(g_data[i].lib, g_data[i].nid) : "?");
		trap_end(ARIEL_END_MISSING_DATA, subj, msg);
		ariel_stop_settle();
		_exit(g_trap_exit);
	}
	char who[64];
	thread_desc(who, sizeof who);
	snprintf(msg, sizeof msg, "[fault] %s at %s, address %p, in %s\n",
		 sig == SIGSEGV ? "SIGSEGV" : sig == SIGILL ? "SIGILL" : sig == SIGBUS ? "SIGBUS" :
		 sig == SIGFPE ? "SIGFPE" : sig == SIGTRAP ? "SIGTRAP" : "signal", at, (void *)a, who);
	say(msg);
	char subj[192];
	snprintf(subj, sizeof subj, "%s at %s",
		 sig == SIGSEGV ? "SIGSEGV" : sig == SIGILL ? "SIGILL" : sig == SIGBUS ? "SIGBUS" :
		 sig == SIGFPE ? "SIGFPE" : sig == SIGTRAP ? "SIGTRAP" : "signal", at);
	trap_end(ARIEL_END_FAULT, subj, msg);
	/* the title's own handler for this fault (kernel_exception.c), in FreeBSD numbers
	 * (sys/sys/signal.h: SIGILL 4, SIGTRAP 5, SIGFPE 8, SIGBUS 10, SIGSEGV 11): recorded, not
	 * delivered yet, so the run ends here where the console would run it */
	int bsd = sig == SIGSEGV ? 11 : sig == SIGBUS ? 10 : sig == SIGILL ? 4 : sig == SIGFPE ? 8 :
		  sig == SIGTRAP ? 5 : 0;
	if (bsd && ariel_exception_handler(bsd)) {
		snprintf(msg, sizeof msg, "[fault] the title installed a handler for signal %d; fault "
			 "delivery is not supplied yet, so the run ends here\n", bsd);
		say(msg);
	}
	ariel_stop_settle();
	_exit(g_fault_exit);
}

void ariel_stop(const char *why)
{
	block_all();
	flush_memory_log();
	char at[160], msg[640], who[64];
	describe((uint64_t)(uintptr_t)__builtin_return_address(0), at, sizeof at);
	thread_desc(who, sizeof who);
	snprintf(msg, sizeof msg, "[trap] Ariel stops the run (called from %s, in %s): %s", at, who, why);
	say(msg);
	ariel_agc_submit_report_queues();       /* W4-a: the held buffers, every queue's state */
	ariel_agc_submit_report_pending();      /* each pending buffer's waits and writes */
	trap_end(ARIEL_END_STOPPED, why, msg);
	ariel_agc_submit_open_gates();          /* no GPU left at a gate (agc_submit.c, C2) */
	ariel_stop_settle();
	_exit(g_trap_exit);
}

/* the close handler (trap.h): async-signal-safe, the gate stores and one flag; the summary and the
 * exit are the watch thread's (they print and take locks a title thread may hold) */
static volatile sig_atomic_t g_term;

static void on_term(int sig)
{
	ariel_agc_submit_exiting();
	if (!g_term)
		g_term = sig;
}

int trap_term_init(void)
{
	struct sigaction sa = { 0 };
	sa.sa_handler = on_term;
	sa.sa_flags = SA_RESTART | SA_ONSTACK;  /* the title's own system calls go on; on_sample's stack */
	sigfillset(&sa.sa_mask);
	return sigaction(SIGTERM, &sa, NULL) || sigaction(SIGINT, &sa, NULL) || sigaction(SIGHUP, &sa, NULL) ? -1 : 0;
}

int trap_term_signal(void)
{
	return g_term;
}

void trap_set_exits(int trap_exit, int fault_exit)
{
	g_trap_exit = trap_exit;
	g_fault_exit = fault_exit;
}

int trap_load_names(const char *tsv)
{
	FILE *f = fopen(tsv, "r");
	if (!f)
		return -1;
	unsigned cap = 0;
	char line[256];
	while (fgets(line, sizeof line, f)) {
		if (g_nnames == cap) {
			cap = cap ? cap * 2 : 1024;
			struct nid_name *t = realloc(g_names, cap * sizeof *t);
			if (!t)
				break;
			g_names = t;
		}
		struct nid_name *e = &g_names[g_nnames];
		if (sscanf(line, "%15[^\t]\t%47[^\t]\t%79[^\t\r\n]", e->nid, e->lib, e->name) == 3)
			g_nnames++;
	}
	fclose(f);
	return (int)g_nnames;
}

/* The tables below grow while title threads run (a module loaded at run time binds its imports
 * here, under the loader's load lock) and are read without a lock by those threads, the trap
 * handler and the fault handler: an entry is written first, then its count with a release store,
 * read with an acquire load (C3, docs/REVIEW-2026-11-12/audits-c1-c3.md). */
void trap_add_module(const char *name, uint64_t base, uint64_t span)
{
	unsigned n = g_nmod;
	if (n < 64) {
		g_mod_name[n] = name, g_mod_base[n] = base, g_mod_span[n] = span;
		__atomic_store_n(&g_nmod, n + 1, __ATOMIC_RELEASE);
	}
}

int trap_init(unsigned max_func, unsigned max_data)
{
	g_maxfunc = max_func ? max_func : 1;
	g_maxdata = max_data ? max_data : 1;
	g_func = calloc(g_maxfunc, sizeof *g_func);
	g_data = calloc(g_maxdata, sizeof *g_data);
	g_stubs = mmap(NULL, (size_t)g_maxfunc * STUB_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	g_guard = mmap(NULL, (size_t)g_maxdata * GUARD_BYTES, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (!g_func || !g_data || g_stubs == MAP_FAILED || g_guard == MAP_FAILED) {
		fprintf(stderr, "[error] trap tables\n");
		return -1;
	}
	/* Every stub written now: its code depends on its index and the handler only. A stub written
	 * after trap_finalize had to make its page read-write, taking execute away from the other
	 * stubs on that page while another title thread could be calling one (a false fault, C3). */
	uint64_t h = (uint64_t)(uintptr_t)trap_handler;
	for (unsigned i = 0; i < g_maxfunc; i++) {
		uint8_t *s = g_stubs + (size_t)i * STUB_BYTES;
		s[0] = 0xbf;                            /* mov edi, imm32 */
		memcpy(s + 1, &i, 4);
		s[5] = 0x48, s[6] = 0xb8;               /* movabs rax, imm64 */
		memcpy(s + 7, &h, 8);
		s[15] = 0xff, s[16] = 0xe0;             /* jmp rax */
		memset(s + 17, 0xcc, STUB_BYTES - 17);  /* int3 */
	}
	return 0;
}

static unsigned find(const struct trap_entry *t, unsigned n, const char *lib, const char *nid)
{
	for (unsigned i = 0; i < n; i++)
		if (!strcmp(t[i].nid, nid) && !strcmp(t[i].lib, lib))
			return i;
	return n;
}

uint64_t trap_func(const char *lib, const char *nid)
{
	unsigned i = find(g_func, g_nfunc, lib, nid);
	if (i == g_nfunc) {
		if (g_nfunc == g_maxfunc)
			return 0;
		snprintf(g_func[i].lib, sizeof g_func[i].lib, "%s", lib);
		snprintf(g_func[i].nid, sizeof g_func[i].nid, "%s", nid);
		__atomic_store_n(&g_nfunc, i + 1, __ATOMIC_RELEASE);
	}
	return (uint64_t)(uintptr_t)(g_stubs + (size_t)i * STUB_BYTES);
}

uint64_t trap_data(const char *lib, const char *nid)
{
	unsigned i = find(g_data, g_ndata, lib, nid);
	if (i == g_ndata) {
		if (g_ndata == g_maxdata)
			return 0;
		snprintf(g_data[i].lib, sizeof g_data[i].lib, "%s", lib);
		snprintf(g_data[i].nid, sizeof g_data[i].nid, "%s", nid);
		__atomic_store_n(&g_ndata, i + 1, __ATOMIC_RELEASE);
	}
	return (uint64_t)(uintptr_t)(g_guard + (size_t)i * GUARD_BYTES);
}

int trap_finalize(void)
{
	if (mprotect(g_stubs, (size_t)g_maxfunc * STUB_BYTES, PROT_READ | PROT_EXEC)) {
		perror("[error] trap stubs mprotect");
		return -1;
	}
	g_final = true;
	/* On the thread's alternate stack (process.h, ariel_altstack_on: a stack overflow is reported
	 * too) with every signal blocked while it reports (a raised exception must not park the
	 * thread inside the report). SIGFPE (a divide by zero) and SIGTRAP (an int3) end the run
	 * with the same report (C4). */
	struct sigaction sa = { 0 };
	sa.sa_sigaction = on_fault;
	sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
	sigfillset(&sa.sa_mask);
	sigaction(SIGSEGV, &sa, NULL);
	sigaction(SIGILL, &sa, NULL);
	sigaction(SIGBUS, &sa, NULL);
	sigaction(SIGFPE, &sa, NULL);
	sigaction(SIGTRAP, &sa, NULL);
	return 0;
}

bool trap_contains(uint64_t a)
{
	uint64_t s = (uint64_t)(uintptr_t)g_stubs, g = (uint64_t)(uintptr_t)g_guard;
	return (a >= s && a < s + (uint64_t)__atomic_load_n(&g_nfunc, __ATOMIC_ACQUIRE) * STUB_BYTES) ||
	       (a >= g && a < g + (uint64_t)__atomic_load_n(&g_ndata, __ATOMIC_ACQUIRE) * GUARD_BYTES);
}

void trap_summary(void)
{
	/* distinct trapped imports per library, functions and data */
	char seen[64][64];
	unsigned nf[64] = { 0 }, nd[64] = { 0 }, nl = 0;
	for (unsigned pass = 0; pass < 2; pass++) {
		const struct trap_entry *t = pass ? g_data : g_func;
		unsigned n = pass ? g_ndata : g_nfunc;
		for (unsigned i = 0; i < n; i++) {
			unsigned k = 0;
			while (k < nl && strcmp(seen[k], t[i].lib))
				k++;
			if (k == nl) {
				if (nl == 64)
					continue;
				snprintf(seen[nl++], sizeof seen[0], "%s", t[i].lib);
			}
			(pass ? nd : nf)[k]++;
		}
	}
	printf("[traps] %u distinct functions and %u data objects nothing provides yet, by library:\n", g_nfunc, g_ndata);
	for (unsigned k = 0; k < nl; k++)
		printf("  %4u + %3u  %s\n", nf[k], nd[k], seen[k]);
}

unsigned trap_nfunc(void) { return g_nfunc; }
unsigned trap_ndata(void) { return g_ndata; }
