// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceFiber: a function with its own stack, run by an ordinary thread until it
 * gives the thread up, as specified in research/clean-room/title-i-fiber.md (sources and evidence
 * levels there; its decisions D1 to D9 are the ones taken here).
 *
 * The fiber always runs on the title's own memory, its context, however small (D1), and the switch is
 * a user-mode one: no system call, no lock, no glibc. The kernel does not know fibers: the signal mask,
 * fs, the title's TLS, errno and the thread's identity stay the thread's.
 *
 * Stack. Title I's root fiber has a context of 2 KiB, of which 1624 bytes are left when it calls
 * sceFiberSwitch, and an overflow there silently damages the title's heap. So sceFiberSwitch and
 * sceFiberReturnToThread print nothing, call nothing in glibc and start no call timer. All they use
 * below the return address of the call to them, ariel_fiber_switch's 64 bytes included (test_fiber
 * "stack", gcc 16 -O2 -fno-omit-frame-pointer): sceFiberSwitch 104 bytes, sceFiberReturnToThread 88; the
 * budget is 256. sceFiberRun is on the thread's stack, and logs. A signal's frame comes on top of these.
 *
 * Limit: a thread's end inside a fiber. scePthreadExit, or a cancel acted on at a cancellation point, does
 * the thread's exit work on the fiber's context: Ariel's printf lines, the thread destructors, the key
 * destructors. Below the return address of the call that ends the thread it uses 1936 bytes for
 * scePthreadExit and 2160 for a cancel in usleep (test_fiber "exit"; the title's own destructors come on
 * top, and so does a signal's frame; the C library and the CPU may move the figures). Title I's root has
 * 1624 bytes left under its deepest call, so it would write below the context, in the title's heap, and
 * nothing reports it: the check word is looked at only when a fiber leaves by Switch or ReturnToThread.
 * Allow 4 KiB, the test's bound, and what the title's destructors use.
 *
 * Limit: a fiber that leaves from a title's exception handler (sceKernelRaiseException) that interrupted
 * a wait. The wait's record lies on the fiber's context and stays in the thread's chain (process.h,
 * "Waits") and in the object's queue. It is undone correctly only if the same thread resumes the fiber
 * and the wait ends. Resumed on another thread, or finalized and its context reused, the first thread's
 * chain or the queue points into memory that is no longer a record, and the thread's end or the next post
 * crashes (both seen). The raise signal also stays blocked on the thread that was left, and a thread that
 * resumes the fiber takes over the first one's alternate stack (sigreturn). Not detected; no title is
 * known to switch fibers in a handler.
 *
 * Named stops, each made on the thread's own stack: an entry function that returns, a changed check
 * word, a fiber without a context, a sceFiberOptParam block.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process.h"

/* the controls of `make check` (test_fiber_m1 to _m4), each a silent corruption in a title: 1 r15 not
 * saved, 2 the state taken with a load and a store, 3 the check word not looked at, 4 a fiber offered
 * to other threads before its stack pointer is saved and its stack left */
#ifndef FIBER_MUTATION
#define FIBER_MUTATION 0
#endif

/* section 3 */
#define FIBER_ERROR_NULL        ((int)0x80590001u)
#define FIBER_ERROR_ALIGNMENT   ((int)0x80590002u)
#define FIBER_ERROR_RANGE       ((int)0x80590003u)
#define FIBER_ERROR_INVALID     ((int)0x80590004u)
#define FIBER_ERROR_PERMISSION  ((int)0x80590005u)
#define FIBER_ERROR_STATE       ((int)0x80590006u)

#define FIBER_CONTEXT_MIN       512u            /* 3.1 row 4; title I asserts the same */
#define FIBER_NAME_BYTES        32              /* 3.1: 31 characters and the NUL */
#define FIBER_OPT_MAGIC         0xbb40e64du     /* 3.1 row 8 */
/* 4.3, D4: from this build word on, an entry starts with these two control words; before it, with
 * those the thread has */
#define FIBER_BUILD_OWN_FPU     0x03500000u
#define FIBER_MXCSR             0x9fc0u
#define FIBER_X87_CW            0x037fu

/* Ariel's own values (section 5): the two marks of an initialized fiber and the check word at the
 * context's lowest address, random numbers */
#define FIBER_MARK_HEAD         0x5d1f3ac8e7709b46ull
#define FIBER_MARK_TAIL         0xa94c06e2b358f17dull
#define FIBER_CHECK_WORD        0xc3e85b1794da602full

/* the state word; the assembly writes FIBER_IDLE. Idle: never started or suspended */
#define FIBER_IDLE      1
#define FIBER_RUNNING   2
#define FIBER_FINALIZED 3

/* what the switch keeps of the side that leaves: its stack pointer (the registers are on its stack)
 * and the state that offers it to others; the offsets are the assembly's */
struct fiber_side {
	uint64_t rsp;           /* 0: a fiber never started */
	uint32_t state;
};
_Static_assert(offsetof(struct fiber_side, rsp) == 0 && offsetof(struct fiber_side, state) == 8, "fiber_side");

/* the title's object, all of the library's record of a fiber: the title frees and reuses it without a
 * word to the library */
struct fiber {
	uint64_t head;
	struct fiber_side side;
	void (*entry)(uint64_t, uint64_t);
	uint64_t arg_init;
	uint8_t *context;
	uint64_t size;
	uint32_t build;
	char name[FIBER_NAME_BYTES];
	uint64_t tail;
};
_Static_assert(sizeof(struct fiber) <= 0x100, "the title reserves 0x100 bytes (section 5)");
_Static_assert(_Alignof(struct fiber) == 8, "the title aligns it to 8");

/* a thread inside sceFiberRun: on its own stack, ariel_thread()->fiber points here */
struct ariel_fiber_run {
	struct fiber_side thread;       /* the way back; its state is nobody's */
	struct fiber *current;          /* the fiber that runs */
};

/* ariel_fiber_switch(from, rsp, value): the callee-saved state (System V x86-64 ABI, 3.2.1: rbx, rbp,
 * r12 to r15, MXCSR's control bits, the x87 control word) pushed on the stack that leaves, that stack
 * left for the one at rsp, and there the same popped and value returned. from is offered to other
 * threads by the store of FIBER_IDLE, once its stack pointer is saved and its stack out of use: x86
 * stores are seen in order (Intel SDM vol. 3, "Memory Ordering"), so it is the release that the
 * taker's compare and exchange acquires. At every instruction rsp is in a stack with nothing live
 * below it, for a signal. fnclex: the x87 status word is not kept across a call (the same ABI
 * section), and a flag raised where it was masked would fault where it is not (SDM vol. 2, FLDCW).
 *
 * ariel_fiber_start: where a new fiber's first switch returns, on the frame of fiber_first_frame.
 * ariel_fiber_returned: the entry's return address, so what runs if it returns. Both end a stack walk:
 * their caller's address is undefined, and rbp is 0 at the entry. */
uint64_t ariel_fiber_switch(struct fiber_side *from, uint64_t rsp, uint64_t value);
void ariel_fiber_start(void);
extern const char ariel_fiber_returned[];
#define STR_(x) #x
#define STR(x) STR_(x)
__asm__(
	".pushsection .text\n"
	".globl ariel_fiber_switch\n"
	".type ariel_fiber_switch, @function\n"
	"ariel_fiber_switch:\n"
	"	.cfi_startproc\n"
	"	pushq %rbp\n"
	"	.cfi_adjust_cfa_offset 8\n"
	"	.cfi_rel_offset %rbp, 0\n"
	"	pushq %rbx\n"
	"	.cfi_adjust_cfa_offset 8\n"
	"	.cfi_rel_offset %rbx, 0\n"
	"	pushq %r12\n"
	"	.cfi_adjust_cfa_offset 8\n"
	"	.cfi_rel_offset %r12, 0\n"
	"	pushq %r13\n"
	"	.cfi_adjust_cfa_offset 8\n"
	"	.cfi_rel_offset %r13, 0\n"
	"	pushq %r14\n"
	"	.cfi_adjust_cfa_offset 8\n"
	"	.cfi_rel_offset %r14, 0\n"
#if FIBER_MUTATION == 1
	"	pushq $0\n"
#else
	"	pushq %r15\n"
#endif
	"	.cfi_adjust_cfa_offset 8\n"
	"	.cfi_rel_offset %r15, 0\n"
	"	subq $8, %rsp\n"
	"	.cfi_adjust_cfa_offset 8\n"
	"	stmxcsr (%rsp)\n"
	"	fnstcw 4(%rsp)\n"
#if FIBER_MUTATION == 4
	"	movl $" STR(FIBER_IDLE) ", 8(%rdi)\n"
	"	movl $300, %ecx\n"
	"1:	pause\n"
	"	decl %ecx\n"
	"	jnz 1b\n"
#endif
	"	movq %rsp, (%rdi)\n"
	"	movq %rsi, %rsp\n"
#if FIBER_MUTATION != 4
	"	movl $" STR(FIBER_IDLE) ", 8(%rdi)\n"
#endif
	"	ldmxcsr (%rsp)\n"
	"	fnclex\n"
	"	fldcw 4(%rsp)\n"
	"	addq $8, %rsp\n"
	"	.cfi_adjust_cfa_offset -8\n"
	"	popq %r15\n"
	"	.cfi_adjust_cfa_offset -8\n"
	"	.cfi_restore %r15\n"
	"	popq %r14\n"
	"	.cfi_adjust_cfa_offset -8\n"
	"	.cfi_restore %r14\n"
	"	popq %r13\n"
	"	.cfi_adjust_cfa_offset -8\n"
	"	.cfi_restore %r13\n"
	"	popq %r12\n"
	"	.cfi_adjust_cfa_offset -8\n"
	"	.cfi_restore %r12\n"
	"	popq %rbx\n"
	"	.cfi_adjust_cfa_offset -8\n"
	"	.cfi_restore %rbx\n"
	"	popq %rbp\n"
	"	.cfi_adjust_cfa_offset -8\n"
	"	.cfi_restore %rbp\n"
	"	movq %rdx, %rax\n"
	"	ret\n"
	"	.cfi_endproc\n"
	".size ariel_fiber_switch, .-ariel_fiber_switch\n"
	".globl ariel_fiber_start\n"
	".type ariel_fiber_start, @function\n"
	"ariel_fiber_start:\n"
	"	.cfi_startproc\n"
	"	.cfi_undefined %rip\n"
	"	movq %r12, %rdi\n"              /* argOnInitialize */
	"	movq %rax, %rsi\n"              /* the value of the Run or Switch that starts it */
	"	movq %rbx, %rax\n"              /* the entry */
	"	xorl %ebx, %ebx\n"
	"	xorl %r12d, %r12d\n"
	"	jmpq *%rax\n"
	"	.cfi_endproc\n"
	".size ariel_fiber_start, .-ariel_fiber_start\n"
	".type ariel_fiber_after_entry, @function\n"
	"ariel_fiber_after_entry:\n"
	"	.cfi_startproc\n"
	"	.cfi_undefined %rip\n"
	"	nop\n"                          /* a walk looks up the return address less 1 */
	".globl ariel_fiber_returned\n"
	"ariel_fiber_returned:\n"
	"	call ariel_fiber_entry_returned\n"
	"	ud2\n"
	"	.cfi_endproc\n"
	".size ariel_fiber_after_entry, .-ariel_fiber_after_entry\n"
	".popsection\n");

/* pthread_thread.c: fn(arg) on the stack that ends at top */
void ariel_call_on_stack(void (*fn)(void *), void *arg, void *top);

struct fiber_stop {
	const struct fiber *f;
	const char *why;
};
__attribute__((noinline, cold)) static void fiber_stop_work(void *p)
{
	const struct fiber_stop *s = p;
	char msg[256];
	snprintf(msg, sizeof msg, "libSceFiber: fiber \"%.*s\" (%p, context %p, %#llx bytes): %s\n", FIBER_NAME_BYTES - 1,
		 s->f->name, (const void *)s->f, (void *)s->f->context, (unsigned long long)s->f->size, s->why);
	ariel_stop(msg);
}
/* a named stop from inside a fiber: reported from the thread's own stack, below what sceFiberRun left
 * there (a context may hold 2 KiB, and may have overflowed) */
__attribute__((noreturn, noinline, cold)) static void fiber_stop(const struct ariel_fiber_run *run,
								 const struct fiber *f, const char *why)
{
	struct fiber_stop s = { f, why };
	ariel_call_on_stack(fiber_stop_work, &s, (void *)(uintptr_t)run->thread.rsp);
	__builtin_trap();
}

__attribute__((used, noreturn)) void ariel_fiber_entry_returned(void)
{
	const struct ariel_fiber_run *run = ariel_thread()->fiber;
	fiber_stop(run, run->current, "its entry function returned (what the console does then is not known)");
}

/* the checks every call on a fiber starts with, in their order (sections 3.2 to 3.4, rows 1 to 3) */
static int fiber_check(const struct fiber *f)
{
	if (!f)
		return FIBER_ERROR_NULL;
	if ((uintptr_t)f & 7)
		return FIBER_ERROR_ALIGNMENT;
	if (f->head != FIBER_MARK_HEAD || f->tail != FIBER_MARK_TAIL)
		return FIBER_ERROR_INVALID;
	return 0;
}

/* an idle fiber becomes `to`, by one thread only; false: it is running (or still leaving another
 * thread, D7) or finalized. The acquire pairs with the store in ariel_fiber_switch */
static bool fiber_take(struct fiber *f, uint32_t to)
{
	uint32_t idle = FIBER_IDLE;
#if FIBER_MUTATION == 2
	if (__atomic_load_n(&f->side.state, __ATOMIC_ACQUIRE) != idle)
		return false;
	for (int i = 0; i < 300; i++)
		__builtin_ia32_pause();
	__atomic_store_n(&f->side.state, to, __ATOMIC_RELEASE);
	return true;
#else
	return __atomic_compare_exchange_n(&f->side.state, &idle, to, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
#endif
}

/* the stack pointer to enter a fiber taken: the one it left with, or a new fiber's first frame, what
 * ariel_fiber_switch pops, built at the context's highest address. The entry then starts with rsp 8
 * below a multiple of 16, as after a call, and rbp 0 (4.3) */
static uint64_t fiber_enter_rsp(struct fiber *f)
{
	if (f->side.rsp)
		return f->side.rsp;
	uint32_t mxcsr = FIBER_MXCSR;
	uint16_t cw = FIBER_X87_CW;
	if (f->build < FIBER_BUILD_OWN_FPU) {
		mxcsr = __builtin_ia32_stmxcsr();
		__asm__ volatile("fnstcw %0" : "=m"(cw));
	}
	uint64_t *w = (uint64_t *)(void *)(f->context + f->size) - 9;
	w[0] = mxcsr | (uint64_t)cw << 32;
	w[1] = w[2] = w[3] = 0;                         /* r15, r14, r13 */
	w[4] = f->arg_init;                             /* r12 */
	w[5] = (uint64_t)(uintptr_t)f->entry;           /* rbx */
	w[6] = 0;                                       /* rbp */
	w[7] = (uint64_t)(uintptr_t)ariel_fiber_start;
	w[8] = (uint64_t)(uintptr_t)ariel_fiber_returned;
	return (uint64_t)(uintptr_t)w;
}

/* the fiber that leaves has not run over the end of its context (D5) */
static inline void fiber_check_word(const struct ariel_fiber_run *run)
{
	const struct fiber *f = run->current;
	if (FIBER_MUTATION != 3 && *(const uint64_t *)(const void *)f->context != FIBER_CHECK_WORD)
		fiber_stop(run, f, "the check word at the lowest address of its context changed: its stack overflowed, "
			   "or something wrote there");
}

static const char no_context[] = "run without a context, on its caller's stack: not supplied yet";

/* the calls that switch are counted with the others, but no call timer spans a switch (it ends at a
 * return, and a switch does not return in nesting order), and a call on a fiber's stack is not logged */
#define FIBER_COUNT(cap) ({ \
	static struct ariel_call_stat stat_; \
	ariel_call_begin(&stat_, __func__, (cap), ariel_call_timed()); })

int _sceFiberInitializeImpl(void *fiber, const char *name, void (*entry)(uint64_t, uint64_t), uint64_t argOnInitialize,
			    void *context, uint64_t contextSize, const void *optParam, uint32_t build)
{
	ARIEL_CALL("%p, \"%s\", %p, %#llx, %p, %#llx, %p, %#x", fiber, name ? name : "(null)", (void *)(uintptr_t)entry,
		   (unsigned long long)argOnInitialize, context, (unsigned long long)contextSize, optParam, build);
	/* 3.1, in its order (D2) */
	if (!fiber || !name || !entry)
		return FIBER_ERROR_NULL;
	if (((uintptr_t)fiber & 7) || ((uintptr_t)context & 15))
		return FIBER_ERROR_ALIGNMENT;
	if ((uintptr_t)optParam & 7)
		return FIBER_ERROR_ALIGNMENT;
	if (contextSize && contextSize < FIBER_CONTEXT_MIN)
		return FIBER_ERROR_RANGE;
	if (contextSize & 15)
		return FIBER_ERROR_INVALID;
	if (!context != !contextSize)
		return FIBER_ERROR_INVALID;
	if (optParam) {
		if (*(const uint32_t *)optParam != FIBER_OPT_MAGIC)
			return FIBER_ERROR_INVALID;
		char msg[160];
		snprintf(msg, sizeof msg, "_sceFiberInitializeImpl: fiber \"%.*s\" has a sceFiberOptParam block; what it "
			 "selects is not known\n", FIBER_NAME_BYTES - 1, name);
		ariel_stop(msg);        /* D8 */
	}
	/* the object's old contents mean nothing, a running fiber's included (D6) */
	struct fiber *f = fiber;
	f->side.rsp = 0;
	f->entry = entry;
	f->arg_init = argOnInitialize;
	f->context = context;
	f->size = contextSize;
	f->build = build;
	size_t n = strnlen(name, FIBER_NAME_BYTES - 1);
	memcpy(f->name, name, n);
	memset(f->name + n, 0, FIBER_NAME_BYTES - n);
	if (context)
		*(uint64_t *)context = FIBER_CHECK_WORD;
	f->head = FIBER_MARK_HEAD;
	f->tail = FIBER_MARK_TAIL;
	__atomic_store_n(&f->side.state, FIBER_IDLE, __ATOMIC_RELEASE);
	return 0;
}

/* a suspended fiber too: its frames are dropped, and its context is the title's again (3.2) */
int sceFiberFinalize(void *fiber)
{
	ARIEL_CALL("%p", fiber);
	int e = fiber_check(fiber);
	if (e)
		return e;
	return fiber_take(fiber, FIBER_FINALIZED) ? 0 : FIBER_ERROR_STATE;
}

int sceFiberRun(void *fiber, uint64_t argOnRun, uint64_t *argOnReturn)
{
	uint64_t nth = FIBER_COUNT(ARIEL_CALL_LOGGED);
	if (nth < ARIEL_CALL_LOGGED)
		printf("[call] %s(%p, %#llx, %p)\n", __func__, fiber, (unsigned long long)argOnRun, (void *)argOnReturn);
	else if (nth == ARIEL_CALL_LOGGED)
		printf("[call] %s: %u calls logged, the rest only counted\n", __func__, ARIEL_CALL_LOGGED);
	int e = fiber_check(fiber);
	if (e)
		return e;
	struct ariel_thread *t = ariel_thread();
	if (t->fiber)
		return FIBER_ERROR_PERMISSION;
	struct fiber *f = fiber;
	if (!fiber_take(f, FIBER_RUNNING))
		return FIBER_ERROR_STATE;
	if (!f->context)
		fiber_stop_work(&(struct fiber_stop){ f, no_context });         /* D3; still the thread's stack */
	struct ariel_fiber_run run = { .current = f };
	t->fiber = &run;
	uint64_t value = ariel_fiber_switch(&run.thread, fiber_enter_rsp(f), argOnRun);
	t->fiber = NULL;                /* still this thread's: run is on its own stack, no fiber moves it */
	if (argOnReturn)
		*argOnReturn = value;
	return 0;
}

/* On the caller's context: see "Stack" above. After the switch the caller may be on another thread, so
 * nothing read from the thread before it is used again */
int sceFiberSwitch(void *fiber, uint64_t argOnRunTo, uint64_t *argOnRun)
{
	(void)FIBER_COUNT(0);
	int e = fiber_check(fiber);
	if (e)
		return e;
	struct ariel_fiber_run *run = ariel_thread()->fiber;
	if (!run)
		return FIBER_ERROR_PERMISSION;
	struct fiber *f = fiber, *self = run->current;
	if (!fiber_take(f, FIBER_RUNNING))      /* the caller itself is running, so refused here */
		return FIBER_ERROR_STATE;
	fiber_check_word(run);
	if (!f->context)
		fiber_stop(run, f, no_context);
	uint64_t rsp = fiber_enter_rsp(f);
	run->current = f;
	uint64_t value = ariel_fiber_switch(&self->side, rsp, argOnRunTo);
	if (argOnRun)
		*argOnRun = value;
	return 0;
}

/* on the caller's context, as sceFiberSwitch */
int sceFiberReturnToThread(uint64_t argOnReturn, uint64_t *argOnRun)
{
	(void)FIBER_COUNT(0);
	struct ariel_fiber_run *run = ariel_thread()->fiber;
	if (!run)
		return FIBER_ERROR_PERMISSION;
	fiber_check_word(run);
	uint64_t value = ariel_fiber_switch(&run->current->side, run->thread.rsp, argOnReturn);
	if (argOnRun)
		*argOnRun = value;
	return 0;
}
