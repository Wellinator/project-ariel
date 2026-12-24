// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel / libScePosix: the title's signal mask (_sigprocmask, sigprocmask,
 * pthread_sigmask). Sources, evidence level 3: AnyPS5 6c1efc7
 * core/libs/prx/libkernel/System/src/Signals.cpp (read, not copied); FreeBSD numbering. Not in Kyty.
 *
 * The model:
 * - The mask is the title's FreeBSD signal set (128 bits, four 32-bit words; signal n is bit
 *   (n - 1) % 32 of word (n - 1) / 32, Signals.cpp:92-94), one per thread, kept by Ariel in the
 *   thread's struct ariel_thread. It is never applied to the Linux mask: the title's signals are
 *   FreeBSD signals that Ariel would generate itself (AnyPS5 models them in user space the same
 *   way), and the Linux mask must keep the host signal of sceKernelRaiseException and the
 *   loader's fault signals deliverable. Nothing generates a title signal yet, so the mask is
 *   recorded and reported.
 * - how: 1 SIG_BLOCK, 2 SIG_UNBLOCK, 3 SIG_SETMASK (Signals.cpp:64-66); another value with a set is
 *   EINVAL; a null set only reports (Signals.cpp:595). SIGKILL 9 and SIGSTOP 17 are never blocked
 *   (:35-37).
 * - A new thread starts with its creator's mask (POSIX; AnyPS5 Thread.cpp:904, 1152 copies it),
 *   set by pthread_thread.c.
 * - _sigprocmask and sigprocmask return 0, or -1 with the title's errno; pthread_sigmask returns the
 *   errno and leaves errno alone (Signals.cpp:739-758).
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process.h"

#define BSD_EINVAL 22
#define UNBLOCKABLE ((1u << (9 - 1)) | (1u << (17 - 1)))

static int mask_change(int how, const uint32_t *set, uint32_t *old)
{
	uint32_t *m = ariel_thread()->sigmask;
	if (set && (how < 1 || how > 3))
		return BSD_EINVAL;
	uint32_t prev[4];
	memcpy(prev, m, sizeof prev);
	if (set) {
		for (int w = 0; w < 4; w++) {
			uint32_t b = set[w] & (w == 0 ? ~UNBLOCKABLE : ~0u);
			m[w] = how == 1 ? m[w] | b : how == 2 ? m[w] & ~set[w] : b;
		}
	}
	if (old)
		memcpy(old, prev, sizeof prev);
	return 0;
}

int _sigprocmask(int how, const uint32_t *set, uint32_t *old)
{
	ARIEL_CALL_HOT("%d, %p, %p", how, (const void *)set, (void *)old);
	int e = mask_change(how, set, old);
	if (e) {
		ariel_thread()->errno_bsd = e;
		return -1;
	}
	return 0;
}

int ariel_sigprocmask(int how, const uint32_t *set, uint32_t *old)
{
	return _sigprocmask(how, set, old);
}

int ariel_pthread_sigmask(int how, const uint32_t *set, uint32_t *old)
{
	ARIEL_CALL_HOT("%d, %p, %p", how, (const void *)set, (void *)old);
	return mask_change(how, set, old);
}

/* signal(sig, handler) (AnyPS5 System/src/Signals.cpp:644-660): a FreeBSD signal number 1..128;
 * outside it, or SIGKILL 9 / SIGSTOP 17 given a handler, EINVAL and SIG_ERR (-1). The previous
 * handler is returned, SIG_DFL (0) at first. Like the mask, the handler is recorded only: nothing
 * generates a title signal yet */
#define BSD_NSIG 128
#define BSD_EFAULT 14
#define SA_RESTART_BSD 0x2
#define SA_DEFINED 0x7f         /* SA_ONSTACK .. SA_SIGINFO (Signals.cpp:44) */

/* FreeBSD's struct sigaction (AnyPS5 libkernel/include/Api.hpp:94-98): the handler (or
 * sa_sigaction), sa_flags, the 128-bit sa_mask; 32 bytes */
struct ps5_sigaction {
	uintptr_t handler;
	int32_t flags;
	uint32_t mask[4];
};
_Static_assert(sizeof(struct ps5_sigaction) == 32, "FreeBSD struct sigaction");

static struct ps5_sigaction g_action[BSD_NSIG + 1];
static pthread_mutex_t g_action_lk = PTHREAD_MUTEX_INITIALIZER;

/* signal() installs {handler, SA_RESTART, empty mask}: AnyPS5 adds SA_RESTART unless the signal is
 * in siginterrupt's set (Signals.cpp:649), which nothing fills here */
void *ariel_signal(int sig, void *handler)
{
	ARIEL_CALL("%d, %p", sig, handler);
	if (sig < 1 || sig > BSD_NSIG || ((sig == 9 || sig == 17) && handler)) {
		ariel_thread()->errno_bsd = BSD_EINVAL;
		return (void *)(intptr_t)-1;
	}
	pthread_mutex_lock(&g_action_lk);
	void *prev = (void *)g_action[sig].handler;
	g_action[sig] = (struct ps5_sigaction){ (uintptr_t)handler, SA_RESTART_BSD, { 0, 0, 0, 0 } };
	pthread_mutex_unlock(&g_action_lk);
	return prev;
}

/* sigaction(sig, act, oact) (AnyPS5 System/src/Signals.cpp:656-674): sig outside 1..128 EINVAL;
 * a catching handler (> 1, not SIG_DFL 0 / SIG_IGN 1) with a flag outside 0x7f EINVAL; SIGKILL or
 * SIGSTOP given anything but SIG_DFL EINVAL; the old action is copied out after the new one is
 * installed. Recorded only, as signal() */
int ariel_sigaction(int sig, const struct ps5_sigaction *act, struct ps5_sigaction *oact)
{
	ARIEL_CALL("%d, %p, %p", sig, (const void *)act, (void *)oact);
	struct ps5_sigaction a;
	if (act)
		a = *act;
	int e = 0;
	if (sig < 1 || sig > BSD_NSIG)
		e = BSD_EINVAL;
	else if (act && a.handler > 1 && (a.flags & ~SA_DEFINED))
		e = BSD_EINVAL;
	else if (act && (sig == 9 || sig == 17) && a.handler != 0)
		e = BSD_EINVAL;
	if (e) {
		ariel_thread()->errno_bsd = e;
		return -1;
	}
	pthread_mutex_lock(&g_action_lk);
	struct ps5_sigaction old = g_action[sig];
	if (act)
		g_action[sig] = a;
	pthread_mutex_unlock(&g_action_lk);
	if (oact)
		*oact = old;
	return 0;
}

/* raise(sig) (Hc, after an uncaught exception): AnyPS5 5e58891 libkernel/System/src/Signals.cpp:
 * 96-98, 710-735 (level 3), FreeBSD's dispositions. 0 answers 0; outside 1..128 EINVAL; ignored
 * (SIG_IGN, or SIG_DFL on a signal FreeBSD ignores by default: 16 URG, 19 CONT, 20 CHLD, 23 IO,
 * 28 WINCH, 29 INFO) answers 0 with nothing done, as on the console. Every other case ends the run
 * naming it: SIG_DFL on the rest ends the process on the console too (terminate, or stop for 17,
 * 18, 21, 22, whose stop is not modelled); a blocked signal would stay pending for a later
 * unblock, and a caught one would run the title's handler, neither of which Ariel delivers yet
 * (docs/PS5-ALIGNMENT.md) */
static int ignored_by_default(int sig)
{
	return sig == 16 || sig == 19 || sig == 20 || sig == 23 || sig == 28 || sig == 29;
}

int ariel_raise(int sig)
{
	ARIEL_CALL("%d", sig);
	if (sig == 0)
		return 0;
	if (sig < 1 || sig > BSD_NSIG) {
		ariel_thread()->errno_bsd = BSD_EINVAL;
		return -1;
	}
	pthread_mutex_lock(&g_action_lk);
	uint64_t h = g_action[sig].handler;
	pthread_mutex_unlock(&g_action_lk);
	if (h == 1 || (h == 0 && ignored_by_default(sig)))
		return 0;
	const uint32_t *m = ariel_thread()->sigmask;
	char why[160];
	if (m[(sig - 1) >> 5] & (1u << ((sig - 1) & 31)))
		snprintf(why, sizeof why, "raise(%d): the signal is blocked; a pending signal is not "
			 "delivered later (not modelled)\n", sig);
	else if (h > 1)
		snprintf(why, sizeof why, "raise(%d): the title's handler %#llx is not delivered "
			 "(not modelled)\n", sig, (unsigned long long)h);
	else if (sig == 17 || sig == 18 || sig == 21 || sig == 22)
		snprintf(why, sizeof why, "raise(%d): the default action stops the process (not "
			 "modelled)\n", sig);
	else
		snprintf(why, sizeof why, "raise(%d): the default action ends the process%s\n", sig,
			 sig == 6 ? " (SIGABRT: abort)" : "");
	ariel_stop(why);
	return -1;
}

/* the set operations (AnyPS5 System/src/SignalSets.cpp:35-58): a null set EFAULT (AnyPS5's guest
 * copy fails); sigdelset's signal outside 1..128 EINVAL */
static int set_fail(int e)
{
	ariel_thread()->errno_bsd = e;
	return -1;
}

int ariel_sigemptyset(uint32_t *set)
{
	ARIEL_CALL_HOT("%p", (void *)set);
	if (!set)
		return set_fail(BSD_EFAULT);
	memset(set, 0, 16);
	return 0;
}

int ariel_sigfillset(uint32_t *set)
{
	ARIEL_CALL_HOT("%p", (void *)set);
	if (!set)
		return set_fail(BSD_EFAULT);
	memset(set, 0xff, 16);
	return 0;
}

int ariel_sigdelset(uint32_t *set, int sig)
{
	ARIEL_CALL_HOT("%p, %d", (void *)set, sig);
	if (sig < 1 || sig > BSD_NSIG)
		return set_fail(BSD_EINVAL);
	if (!set)
		return set_fail(BSD_EFAULT);
	set[(sig - 1) >> 5] &= ~(1u << ((sig - 1) & 31));
	return 0;
}

/* sigaltstack: the per-thread record of the title's alternate signal stack. FreeBSD 11.0
 * sys/kern/kern_sig.c kern_sigaltstack (the console's kernel family) and AnyPS5 5e58891
 * libkernel/System/src/Signals.cpp:618-620, 758-773 (level 3): a flag other than SS_DISABLE (4)
 * EINVAL, a size under MINSIGSTKSZ 2048 (FreeBSD sys/x86/include/_limits.h __MINSIGSTKSZ 512 * 4)
 * ENOMEM, disabling keeps the stack's address and size; the old record comes back with flags
 * SS_DISABLE or 0. FreeBSD's EPERM and SS_ONSTACK (the thread running on that stack) never apply:
 * nothing delivers a signal to the title yet (docs/PS5-ALIGNMENT.md), so the stack is recorded
 * for that delivery and never used. Either pointer may be null. */
struct ps5_stack {
	void *sp;
	size_t size;
	int flags;
};
_Static_assert(sizeof(struct ps5_stack) == 24, "FreeBSD's stack_t on amd64");
#define BSD_SS_DISABLE      4
#define BSD_MINSIGSTKSZ 2048
#define BSD_ENOMEM      12

int ariel_sigaltstack(const struct ps5_stack *ss, struct ps5_stack *oss)
{
	ARIEL_CALL("%p, %p", (const void *)ss, (void *)oss);
	struct ariel_thread *t = ariel_thread();
	struct ps5_stack old = { t->altstack_sp, t->altstack_size, t->altstack_on ? 0 : BSD_SS_DISABLE };
	if (ss) {
		struct ps5_stack n = *ss;
		if (n.flags & ~BSD_SS_DISABLE)
			return set_fail(BSD_EINVAL);
		if (n.flags & BSD_SS_DISABLE) {
			t->altstack_on = 0;
		} else {
			if (n.size < BSD_MINSIGSTKSZ)
				return set_fail(BSD_ENOMEM);
			t->altstack_sp = n.sp;
			t->altstack_size = n.size;
			t->altstack_on = 1;
		}
	}
	if (oss)
		*oss = old;
	return 0;
}

/* sigaddset: the same checks as sigdelset (AnyPS5 5e58891 System/src/SignalSets.cpp:46-53;
 * FreeBSD's 128 signals, so glibc's, which refuses 65 and up, is not used) */
int ariel_sigaddset(uint32_t *set, int sig)
{
	ARIEL_CALL_HOT("%p, %d", (void *)set, sig);
	if (sig < 1 || sig > BSD_NSIG)
		return set_fail(BSD_EINVAL);
	if (!set)
		return set_fail(BSD_EFAULT);
	set[(sig - 1) >> 5] |= 1u << ((sig - 1) & 31);
	return 0;
}
