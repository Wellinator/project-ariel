// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: getcontext / setcontext, import-coverage batch 3
 * (research/libkernel-spec/batch3.md). Sources, evidence level 3: AnyPS5 6c1efc7
 * core/libs/prx/libkernel/System/src/UserContext.cpp and System/include/UserContext.hpp (the
 * structure's offsets, the validation; read, not copied); FreeBSD's amd64 ucontext_t / mcontext_t
 * (the console's kernel is FreeBSD's).
 *
 * The structures are FreeBSD amd64's: ucontext_t = {u32 sigmask[4]; mcontext_t (0x320 bytes, 16-byte
 * aligned) at 0x10; link @0x330; stack {sp, size, flags} @0x338; flags @0x350; 0x370 bytes}.
 * mcontext_t: onstack @0, rdi rsi rdx rcx r8 r9 rax rbx rbp r10 r11 r12 r13 r14 r15 @8..0x78,
 * trapno fs gs addr flags es ds err @0x80..0x98, rip @0xa0, cs, rflags, rsp, ss @0xa8..0xc0, len
 * @0xc8, fpformat @0xd0, ownedfp @0xd8, the 512-byte FXSAVE image @0xe0, fsbase gsbase xfpustate
 * xfpustate_len spare[4] @0x2e0..0x320.
 *
 * getcontext(ucp): the caller's registers as they are at the call, rip = the return address, rsp =
 * the caller's stack after the return, rflags without CF, rax 0 (resumed, getcontext returns 0;
 * rdx 0 as AnyPS5), the FPU state by fxsave; len 0x320, fpformat 0x10002 (_MC_FPFMT_XMM), ownedfp
 * 0x20001 (_MC_FPOWNED_FPU); the thread's signal mask; link / stack / flags left as they are (AnyPS5
 * writes up to link). A null ucp EINVAL.
 * setcontext(ucp): null EINVAL; len other than 0x320 or flags outside 7 EINVAL; the signal mask set;
 * the registers, rip and rsp loaded by iretq, which takes the stack switch and the jump in one
 * instruction without writing below the target rsp (the red zone of the code resumed). The FPU
 * state's MXCSR is masked with the CPU's MXCSR_MASK (fxrstor faults on reserved bits). rflags: only
 * the arithmetic flags and DF (0xCD5) come from the context; **deviation:** FreeBSD's sigreturn
 * takes PSL_USERCHANGE (0x254DD5, also TF, NT, RF, AC, ID), AnyPS5 the same; Ariel keeps the
 * current values of those. Does not return on success.
 * makecontext(ucp, start, argc, ...): FreeBSD's code (lib/libc/amd64/gen/makecontext.c, releng/11.4,
 * BSD 2-clause), with its notice, at the end of the file.
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "process.h"

#define BSD_EINVAL 22

struct ps5_mcontext {
	uint64_t onstack, rdi, rsi, rdx, rcx, r8, r9, rax, rbx, rbp, r10, r11, r12, r13, r14, r15;
	uint32_t trapno;
	uint16_t fs, gs;
	uint64_t addr;
	uint32_t flags;
	uint16_t es, ds;
	uint64_t err, rip, cs, rflags, rsp, ss, len, fpformat, ownedfp;
	uint8_t fpstate[512] __attribute__((aligned(16)));
	uint64_t fsbase, gsbase, xfpustate, xfpustate_len, spare[4];
};
_Static_assert(offsetof(struct ps5_mcontext, rip) == 0xa0, "mcontext rip");
_Static_assert(offsetof(struct ps5_mcontext, rsp) == 0xb8, "mcontext rsp");
_Static_assert(offsetof(struct ps5_mcontext, len) == 0xc8, "mcontext len");
_Static_assert(offsetof(struct ps5_mcontext, fpstate) == 0xe0, "mcontext fpstate");
_Static_assert(offsetof(struct ps5_mcontext, fsbase) == 0x2e0, "mcontext fsbase");
_Static_assert(sizeof(struct ps5_mcontext) == 0x320, "mcontext size");

struct ps5_ucontext {
	uint32_t sigmask[4];
	struct ps5_mcontext mc;
	struct ps5_ucontext *link;
	void *ss_sp;
	uint64_t ss_size;
	int32_t ss_flags, ss_align;
	int32_t flags;
	int32_t spare[4];
};
_Static_assert(offsetof(struct ps5_ucontext, mc) == 0x10, "ucontext mcontext");
_Static_assert(offsetof(struct ps5_ucontext, link) == 0x330, "ucontext link");
_Static_assert(offsetof(struct ps5_ucontext, flags) == 0x350, "ucontext flags");
_Static_assert(sizeof(struct ps5_ucontext) == 0x370, "ucontext size");

#define MC_LEN      0x320u
#define FPFMT_XMM   0x10002u
#define FPOWNED_FPU 0x20001u
#define RFLAGS_CTX  0xCD5u      /* CF PF AF ZF SF DF OF */

int _sigprocmask(int how, const uint32_t *set, uint32_t *old);

/* ariel_getcontext: the frame below is an mcontext image on the stack, 16-byte aligned so its
 * fxsave area is; the C half copies it out */
__attribute__((used)) static int getcontext_finish(struct ps5_ucontext *ucp, struct ps5_mcontext *f);

__asm__(".text\n"
	".globl ariel_getcontext\n"
	".type ariel_getcontext, @function\n"
	"ariel_getcontext:\n"
	"	pushfq\n"
	"	push %rbp\n"
	"	mov %rsp, %rbp\n"                     /* 0(%rbp) rbp, 8 rflags, 16 return, 24 caller rsp */
	"	sub $0x330, %rsp\n"
	"	and $-16, %rsp\n"
	"	mov %rdi, 0x08(%rsp)\n"
	"	mov %rsi, 0x10(%rsp)\n"
	"	movq $0, 0x18(%rsp)\n"
	"	mov %rcx, 0x20(%rsp)\n"
	"	mov %r8, 0x28(%rsp)\n"
	"	mov %r9, 0x30(%rsp)\n"
	"	movq $0, 0x38(%rsp)\n"
	"	mov %rbx, 0x40(%rsp)\n"
	"	mov 0(%rbp), %rax\n"
	"	mov %rax, 0x48(%rsp)\n"
	"	mov %r10, 0x50(%rsp)\n"
	"	mov %r11, 0x58(%rsp)\n"
	"	mov %r12, 0x60(%rsp)\n"
	"	mov %r13, 0x68(%rsp)\n"
	"	mov %r14, 0x70(%rsp)\n"
	"	mov %r15, 0x78(%rsp)\n"
	"	mov 16(%rbp), %rax\n"
	"	mov %rax, 0xa0(%rsp)\n"
	"	xor %eax, %eax\n"
	"	mov %cs, %ax\n"
	"	mov %rax, 0xa8(%rsp)\n"
	"	mov 8(%rbp), %rax\n"
	"	mov %rax, 0xb0(%rsp)\n"
	"	lea 24(%rbp), %rax\n"
	"	mov %rax, 0xb8(%rsp)\n"
	"	xor %eax, %eax\n"
	"	mov %ss, %ax\n"
	"	mov %rax, 0xc0(%rsp)\n"
	"	fxsave64 0xe0(%rsp)\n"
	"	mov %rsp, %rsi\n"
	"	call getcontext_finish\n"
	"	mov %rbp, %rsp\n"
	"	pop %rbp\n"
	"	add $8, %rsp\n"
	"	ret\n"
	".size ariel_getcontext, . - ariel_getcontext\n");

static int getcontext_finish(struct ps5_ucontext *ucp, struct ps5_mcontext *f)
{
	ARIEL_CALL("%p", (void *)ucp);
	if (!ucp) {
		ariel_thread()->errno_bsd = BSD_EINVAL;
		return -1;
	}
	f->onstack = 0;
	f->trapno = 0, f->fs = f->gs = 0, f->addr = 0, f->flags = 0, f->es = f->ds = 0, f->err = 0;
	f->rflags &= ~1ull;
	f->len = MC_LEN, f->fpformat = FPFMT_XMM, f->ownedfp = FPOWNED_FPU;
	f->fsbase = f->gsbase = f->xfpustate = f->xfpustate_len = 0;
	memset(f->spare, 0, sizeof f->spare);
	_sigprocmask(1, NULL, ucp->sigmask);
	memcpy(&ucp->mc, f, sizeof *f);
	return 0;
}

/* rdi: an mcontext image (16-byte aligned); builds the iretq frame on the current stack, loads the
 * FPU state and the registers, rdi last */
__asm__(".text\n"
	".type context_restore, @function\n"
	"context_restore:\n"
	"	xor %eax, %eax\n"
	"	mov %ss, %ax\n"
	"	push %rax\n"
	"	pushq 0xb8(%rdi)\n"
	"	pushfq\n"
	"	pop %rax\n"
	"	and $-0xCD6, %rax\n"
	"	mov 0xb0(%rdi), %rcx\n"
	"	and $0xCD5, %rcx\n"
	"	or %rcx, %rax\n"
	"	push %rax\n"
	"	xor %eax, %eax\n"
	"	mov %cs, %ax\n"
	"	push %rax\n"
	"	pushq 0xa0(%rdi)\n"
	"	fxrstor64 0xe0(%rdi)\n"
	"	mov 0x10(%rdi), %rsi\n"
	"	mov 0x18(%rdi), %rdx\n"
	"	mov 0x20(%rdi), %rcx\n"
	"	mov 0x28(%rdi), %r8\n"
	"	mov 0x30(%rdi), %r9\n"
	"	mov 0x38(%rdi), %rax\n"
	"	mov 0x40(%rdi), %rbx\n"
	"	mov 0x48(%rdi), %rbp\n"
	"	mov 0x50(%rdi), %r10\n"
	"	mov 0x58(%rdi), %r11\n"
	"	mov 0x60(%rdi), %r12\n"
	"	mov 0x68(%rdi), %r13\n"
	"	mov 0x70(%rdi), %r14\n"
	"	mov 0x78(%rdi), %r15\n"
	"	mov 0x08(%rdi), %rdi\n"
	"	iretq\n"
	".size context_restore, . - context_restore\n");
__attribute__((noreturn)) void context_restore(const struct ps5_mcontext *m);

static uint32_t mxcsr_mask(void)
{
	static uint32_t mask;
	if (!mask) {
		uint8_t img[512] __attribute__((aligned(16)));
		memset(img, 0, sizeof img);
		__asm__ volatile("fxsave64 %0" : "=m"(img));
		uint32_t m;
		memcpy(&m, img + 28, sizeof m);
		mask = m ? m : 0xffbf;          /* Intel SDM: a zero MXCSR_MASK means 0xFFBF */
	}
	return mask;
}

int ariel_setcontext(const struct ps5_ucontext *ucp)
{
	ARIEL_CALL("%p", (const void *)ucp);
	if (!ucp || ucp->mc.len != MC_LEN || (ucp->mc.flags & ~7u)) {
		ariel_thread()->errno_bsd = BSD_EINVAL;
		return -1;
	}
	struct ps5_mcontext m;
	memcpy(&m, &ucp->mc, sizeof m);
	uint32_t mx;
	memcpy(&mx, m.fpstate + 24, sizeof mx);
	mx &= mxcsr_mask();
	memcpy(m.fpstate + 24, &mx, sizeof mx);
	_sigprocmask(3, ucp->sigmask, NULL);
	context_restore(&m);
}

/* ---- makecontext (libSceLibcInternal, GipcbdDM5cI; research/clean-room/lot5.md section 5) ----
 * FreeBSD's lib/libc/amd64/gen/makecontext.c (releng/11.4), adapted: the structure's names, the calls
 * that resume and exit, and the mutations are Ariel's. Its notice stands in a comment of its own: the
 * image's licence list copies the text to the end of that comment. */
/*
 * Copyright (c) 2003 Marcel Moolenaar
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
/* The console's own version was never compared with it. Known deviation: a function that returns with
 * no link ends the process through ariel_exit, which is _exit: atexit functions do not run.
 *
 * MAKECONTEXT_MUTATION (test builds only, system/Makefile): 0 in every real build. Each value breaks
 * one rule and system/test_kbatch3.c must fail in the check that names it: 1 the entry stack 8 bytes
 * off, 2 the sixth argument lost, 3 the link ignored, 4 mc_len kept on a refusal. */
#ifndef MAKECONTEXT_MUTATION
#define MAKECONTEXT_MUTATION 0
#endif
#define BSD_MINSIGSTKSZ  2048u         /* amd64 */
#define MAKECONTEXT_ARGS 6

void ariel_exit(int code);

typedef void context_fn(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

/* what a made context enters: the function on the context's stack, then the link or the exit */
__attribute__((noreturn)) static void context_entry(struct ps5_ucontext *ucp, context_fn *func, uint64_t *args)
{
	func(args[0], args[1], args[2], args[3], args[4], args[5]);
	if (!ucp->link || MAKECONTEXT_MUTATION == 3)
		ariel_exit(0);
	else
		ariel_setcontext(ucp->link);
	abort();                                /* the link was refused */
}

void ariel_makecontext(struct ps5_ucontext *ucp, void (*start)(void), int argc, ...)
{
	ARIEL_CALL("%p, %p, %d", (void *)ucp, (void *)start, argc);
	if (!ucp || ucp->mc.len != MC_LEN)
		return;
	if (argc < 0 || argc > MAKECONTEXT_ARGS || !ucp->ss_sp || ucp->ss_size < BSD_MINSIGSTKSZ) {
		/* no way to answer: the context is spoilt, so that setcontext refuses it */
		if (MAKECONTEXT_MUTATION != 4)
			ucp->mc.len = 0;
		return;
	}

	/* the arguments at the aligned top; the word below them stands for the return address of a call,
	 * which gives context_entry the alignment the ABI promises */
	uint64_t top = ((uint64_t)(uintptr_t)ucp->ss_sp + ucp->ss_size) & ~15ull;
	uint64_t *args = (uint64_t *)(uintptr_t)top - MAKECONTEXT_ARGS;
	uint64_t *sp = args - (MAKECONTEXT_MUTATION == 1 ? 2 : 1);
	va_list ap;
	va_start(ap, argc);
	for (int i = 0; i < MAKECONTEXT_ARGS; i++)
		args[i] = i < argc ? va_arg(ap, uint64_t) : 0;
	va_end(ap);
	if (MAKECONTEXT_MUTATION == 2)
		args[5] = 0;

	ucp->mc.rdi = (uint64_t)(uintptr_t)ucp;
	ucp->mc.rsi = (uint64_t)(uintptr_t)start;
	ucp->mc.rdx = (uint64_t)(uintptr_t)args;
	ucp->mc.rbp = 0;
	ucp->mc.rbx = (uint64_t)(uintptr_t)sp;
	ucp->mc.rsp = (uint64_t)(uintptr_t)sp;
	ucp->mc.rip = (uint64_t)(uintptr_t)context_entry;
}
