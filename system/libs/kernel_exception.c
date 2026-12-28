// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel / libkernel_unity: exception handlers installed by the title and the
 * exception one thread raises on another (sceKernelInstallExceptionHandler,
 * sceKernelRemoveExceptionHandler, sceKernelRaiseException). Sources, evidence level 3: AnyPS5
 * 6c1efc7 core/libs/prx/libkernel/System/src/Exception.cpp (read, not copied); FreeBSD
 * sys/x86/include/ucontext.h and sys/sys/_ucontext.h for the register block. Not in Kyty.
 *
 * What a title does with it (title A, PS5Util.prx, observed): a garbage collector's
 * stop-the-world. It installs a handler for signal 30, then raises 30 on each thread to stop; the
 * handler, running on that thread, reads the interrupted stack pointer from the context it is
 * given (PS5Util.prx+0x21b loads ctx+0xf8) and parks the thread (its semaphores).
 *
 * The model:
 * - Signals a handler may be installed for: 1, 4, 8, 10, 11, 30 (AnyPS5 Exception.cpp:115); a
 *   second install for the same signal is EAGAIN, a null handler or another signal EINVAL
 *   (:1430-1438). Only 30 can be raised (:1456-1457); an unknown or finished thread is ESRCH.
 * - The handler is called on the target thread as handler(signum, ucontext *) with the PS5
 *   ucontext: 64 bytes (signal mask + reserved) and then the mcontext, whose first fields are
 *   FreeBSD's amd64 mcontext_t up to mc_ownedfp (ucontext.h:106-151), so mc_rsp is at +0xf8 as the
 *   title reads it; the tail (LBR / aux words, then a 832-byte FP area) follows AnyPS5's reading
 *   (Exception.cpp:53-111), the FXSAVE image in its first 512 bytes. Registers the handler changes
 *   are written back before the thread resumes (AnyPS5 does the same, :1125-1146).
 * - On Linux the raise is a host signal (ARIEL_RAISE_SIGNAL, SIGUSR1 as AnyPS5's Linux path,
 *   :1095) sent to the target's glibc thread with pthread_kill; SA_RESTART, so an interrupted
 *   blocking call resumes.
 * - Deferral: while a thread holds a lock inside one of Ariel's libraries it must not run the
 *   title's handler (the handler may call the same library and wait on that lock forever). Those
 *   sections are bracketed by ariel_defer_begin/end (process.h); a signal arriving inside is
 *   recorded and raised again when the outermost section ends. Waits open the bracket
 *   (ariel_defer_open/close) while they sleep so a blocked thread can still be stopped, as on the
 *   console. The handler may also end the thread (scePthreadExit): the waits of process.h ("Waits")
 *   hold no lock at that moment and are undone by the thread's exit work. Before the handler runs, the
 *   wait it interrupts is told (its `interrupted`), so a wake meant for one thread goes to one that is
 *   asleep. AnyPS5 defers the same way (TimedWait.cpp:455-490). Covered so far: kernel_sync.c (event
 *   flags, semaphores), pthread_sync.c (the objects; not the attributes' registries), pthread_thread.c
 *   (every section under the registry's lock or a thread's), sync_on_address.c, kernel_equeue.c (the
 *   title's own equeue calls; not the events other libraries add, trigger or close), kernel_apr.c (its
 *   submit and wait), agc_shader.c (the shader dump) and kernel_direct.c (every section under its memory lock g_mem,
 *   since 2026-12-02: allocation, maps, releases, reservations, queries, the quarantine's drain).
 *   Not covered: the C library's own locks (the heap's in the create and destroy calls, stdout's in
 *   the log lines), where a handler that ends the thread would leave them locked; and a thread's first
 *   and last moments, before its entry is called and after it returned, where a handler must not end it.
 *   kernel_apr.c opens its wait with its lock still held, inside a glibc condition wait, so a
 *   handler may not end the thread there.
 *   The other libraries' locks are open (TODO/part3-queue-history-optional.md).
 * - Faults (4, 8, 10, 11): the handler is recorded; delivery is not supplied yet, a fault still
 *   ends the run through the loader's fault report (trap.c), which names the handler it did not
 *   run (ariel_exception_handler, C4).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>

#include "process.h"

#define SCE_ESRCH  ((int)0x80020003u)
#define SCE_EINVAL ((int)0x80020016u)
#define SCE_EAGAIN ((int)0x80020023u)

#define SIG_RAISED 30

struct ps5_mcontext {
	uint64_t onstack, rdi, rsi, rdx, rcx, r8, r9, rax, rbx, rbp, r10, r11, r12, r13, r14, r15;
	uint32_t trapno;
	uint16_t fs, gs;
	uint64_t addr;
	uint32_t flags;
	uint16_t es, ds;
	uint64_t err, rip, cs, rflags, rsp, ss;
	uint64_t len, fpformat, ownedfp;
	uint64_t lbrfrom, lbrto, aux1, aux2;    /* AnyPS5's reading from here on */
	uint64_t fpstate[104];
	uint64_t fsbase, gsbase;
	uint64_t spare[6];
};

struct ps5_ucontext {
	uint32_t sigmask[4];
	int32_t reserved[12];
	struct ps5_mcontext mc;
	struct ps5_ucontext *link;
	void *ss_sp;
	uint64_t ss_size;
	int32_t ss_flags, ss_align;
	int32_t flags;
	int32_t spare[4];
	int32_t tail[3];
} __attribute__((aligned(16)));

_Static_assert(offsetof(struct ps5_mcontext, rsp) == 0xb8, "mc_rsp as FreeBSD's mcontext_t");
_Static_assert(offsetof(struct ps5_ucontext, mc) == 0x40, "mcontext at +0x40");
_Static_assert(offsetof(struct ps5_ucontext, mc) + offsetof(struct ps5_mcontext, rsp) == 0xf8,
	       "the stack pointer where PS5Util.prx reads it");

typedef void (*ps5_exc_handler)(int signum, void *ucontext);

static ps5_exc_handler g_handler[32];

static bool allowed(int s) { return s == 1 || s == 4 || s == 8 || s == 10 || s == 11 || s == 30; }

static void from_host(const mcontext_t *h, struct ps5_mcontext *m)
{
	const greg_t *g = h->gregs;
	m->rdi = g[REG_RDI], m->rsi = g[REG_RSI], m->rdx = g[REG_RDX], m->rcx = g[REG_RCX];
	m->r8 = g[REG_R8], m->r9 = g[REG_R9], m->rax = g[REG_RAX], m->rbx = g[REG_RBX];
	m->rbp = g[REG_RBP], m->r10 = g[REG_R10], m->r11 = g[REG_R11], m->r12 = g[REG_R12];
	m->r13 = g[REG_R13], m->r14 = g[REG_R14], m->r15 = g[REG_R15];
	m->rip = g[REG_RIP], m->rsp = g[REG_RSP], m->rflags = g[REG_EFL];
	m->cs = (uint64_t)g[REG_CSGSFS] & 0xFFFF;
	m->len = sizeof *m;
	if (h->fpregs)
		memcpy(m->fpstate, h->fpregs, 512);     /* FXSAVE image */
}

static void to_host(const struct ps5_mcontext *m, mcontext_t *h)
{
	greg_t *g = h->gregs;
	g[REG_RDI] = (greg_t)m->rdi, g[REG_RSI] = (greg_t)m->rsi, g[REG_RDX] = (greg_t)m->rdx;
	g[REG_RCX] = (greg_t)m->rcx, g[REG_R8] = (greg_t)m->r8, g[REG_R9] = (greg_t)m->r9;
	g[REG_RAX] = (greg_t)m->rax, g[REG_RBX] = (greg_t)m->rbx, g[REG_RBP] = (greg_t)m->rbp;
	g[REG_R10] = (greg_t)m->r10, g[REG_R11] = (greg_t)m->r11, g[REG_R12] = (greg_t)m->r12;
	g[REG_R13] = (greg_t)m->r13, g[REG_R14] = (greg_t)m->r14, g[REG_R15] = (greg_t)m->r15;
	g[REG_RIP] = (greg_t)m->rip, g[REG_RSP] = (greg_t)m->rsp, g[REG_EFL] = (greg_t)m->rflags;
	if (h->fpregs)
		memcpy(h->fpregs, m->fpstate, 512);
}

static void say(const char *s)
{
	ssize_t r = write(STDOUT_FILENO, s, strlen(s));
	(void)r;
}

static void on_raise(int sig, siginfo_t *si, void *ucv)
{
	struct ariel_thread *at = ariel_thread();
	if (__atomic_load_n(&at->defer, __ATOMIC_RELAXED)) {
		__atomic_store_n(&at->pending, 1, __ATOMIC_RELAXED);
		return;
	}
	ps5_exc_handler h = __atomic_load_n(&g_handler[SIG_RAISED], __ATOMIC_ACQUIRE);
	if (!h) {
		say("[exception] signal 30 arrived after its handler was removed; ignored\n");
		return;
	}
	int saved_errno = errno, saved_bsd = at->errno_bsd;
	ucontext_t *uc = ucv;
	struct ps5_ucontext pc;
	memset(&pc, 0, sizeof pc);
	from_host(&uc->uc_mcontext, &pc.mc);
	/* the raise is open: in a wait of process.h's the thread is in its sleep, no lock held */
	struct ariel_wait *w = __atomic_load_n(&at->waiting, __ATOMIC_RELAXED);
	if (w && w->interrupted) {
		ariel_defer_begin();
		w->interrupted(w);
		ariel_defer_end();
	}
	h(SIG_RAISED, &pc);
	to_host(&pc.mc, &uc->uc_mcontext);
	at->errno_bsd = saved_bsd;
	errno = saved_errno;
}

static void install_once(void)
{
	struct sigaction sa = { 0 };
	sa.sa_sigaction = on_raise;
	sa.sa_flags = SA_SIGINFO | SA_RESTART;
	sigemptyset(&sa.sa_mask);
	if (sigaction(ARIEL_RAISE_SIGNAL, &sa, NULL))
		ariel_stop("exception: cannot install the host signal handler\n");
}

static void install_host_signal(void)
{
	static pthread_once_t once = PTHREAD_ONCE_INIT;
	pthread_once(&once, install_once);
}

int sceKernelInstallExceptionHandler(int signum, void *handler)
{
	ARIEL_CALL("%d, %p", signum, handler);
	if (!allowed(signum) || !handler)
		return SCE_EINVAL;
	ps5_exc_handler expected = NULL;
	if (!__atomic_compare_exchange_n(&g_handler[signum], &expected, (ps5_exc_handler)handler, false,
					 __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
		return SCE_EAGAIN;
	if (signum == SIG_RAISED)
		install_host_signal();
	else
		printf("[exception] handler for signal %d recorded; fault delivery is not supplied yet "
		       "(a fault still ends the run)\n", signum);
	return 0;
}

void *ariel_exception_handler(int bsd_signum)
{
	return bsd_signum > 0 && bsd_signum < 32 ? (void *)__atomic_load_n(&g_handler[bsd_signum], __ATOMIC_ACQUIRE)
						 : NULL;
}

int sceKernelRemoveExceptionHandler(int signum)
{
	ARIEL_CALL("%d", signum);
	if (!allowed(signum))
		return SCE_EINVAL;
	__atomic_store_n(&g_handler[signum], NULL, __ATOMIC_RELEASE);
	return 0;
}

int ariel_thread_kill(struct ps5_thread *t, int hostsig);       /* pthread_thread.c */

int sceKernelRaiseException(struct ps5_thread *t, int signum)
{
	ARIEL_CALL_HOT("%p, %d", (void *)t, signum);
	if (signum != SIG_RAISED)
		return SCE_EINVAL;
	if (!__atomic_load_n(&g_handler[SIG_RAISED], __ATOMIC_ACQUIRE))
		ariel_stop("exception: sceKernelRaiseException(30) with no handler installed "
			   "(AnyPS5 aborts; the console's answer is not known)\n");
	install_host_signal();
	/* the raiser's own copy of the signal must not land while it holds the target's lock */
	sigset_t block, old;
	sigemptyset(&block);
	sigaddset(&block, ARIEL_RAISE_SIGNAL);
	pthread_sigmask(SIG_BLOCK, &block, &old);
	int r = ariel_thread_kill(t, ARIEL_RAISE_SIGNAL);
	pthread_sigmask(SIG_SETMASK, &old, NULL);
	return r ? SCE_ESRCH : 0;
}
