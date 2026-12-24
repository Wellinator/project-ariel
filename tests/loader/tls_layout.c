// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Part III: where glibc puts the loader's own TLS block (sdk/PROPOSAL-title-loader.md,
 * option 3A, step 2).
 *
 *   tls_layout [--control second-var]
 *
 * The claim to check: in TLS variant II (x86-64), %fs:0 holds the thread pointer itself, and the
 * executable's TLS block ends at the thread pointer (offset round(size, align) below it). If this
 * program's only TLS is one aligned block of B bytes, then [tp - B, tp) is that block in every
 * thread, and a title's main-module block of S <= B bytes, which its code reaches at tp - S, is the
 * block's top S bytes: no code patch, no %fs switching.
 *
 * Checks, in the main thread and in a new thread: %fs:0 == the thread pointer (the address %fs
 * points to, read back through %fs:0 itself); &block[B] == tp; a value written through
 * tp - 0xe8 (title A's TLS size) is read back at block[B - 0xe8]; each thread sees its own block.
 *
 * Control: built with -DARIEL_TLS_SECOND (tls_layout_control), the block is followed by 4 KiB of
 * other TLS in one object, so by construction it no longer ends at the end of the executable's
 * TLS; the check must see that. (Two earlier controls, a separate variable defined before or after
 * the block, did not move it: the toolchain does not keep definition order in the TLS segment.)
 *
 * Exit: 0 the claim holds (or, for the control, the check saw the moved block), 3 it does not.
 */
#define _GNU_SOURCE
#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define BLOCK (64u << 10)
#define TITLE_A_TLS 0xe8u

#ifndef ARIEL_TLS_SECOND
static __thread uint8_t block[BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
#else
/* the block followed by 4 KiB of other TLS in one object: by construction the block no longer
 * ends at the end of the executable's TLS */
static __thread struct {
	uint8_t block[BLOCK];
	uint8_t tail[4096];
} both __attribute__((aligned(64), tls_model("local-exec")));
#define block (both.block)
#endif

struct seen {
	uintptr_t tp, fs0, end;
	int through_tp;
};

static void probe(struct seen *s, uint8_t mark)
{
	uintptr_t fs0;
	__asm__ volatile("mov %%fs:0, %0" : "=r"(fs0));
	s->fs0 = fs0;
	s->tp = (uintptr_t)__builtin_thread_pointer();
	s->end = (uintptr_t)&block[BLOCK];
	/* what a title's local-exec code does: tp - its block size, then its offsets */
	volatile uint8_t *t = (volatile uint8_t *)(fs0 - TITLE_A_TLS);
	t[0] = mark;
	s->through_tp = block[BLOCK - TITLE_A_TLS] == mark;
}

static void *thread_main(void *arg)
{
	probe(arg, 0x5a);
	return NULL;
}

static int judge(const char *who, const struct seen *s)
{
	int ok = s->fs0 == s->tp && s->end == s->tp && s->through_tp;
	printf("[%s] tp %#" PRIxPTR ", %%fs:0 %#" PRIxPTR " (%s), block end %#" PRIxPTR " (%s), "
	       "write at tp - 0x%x read at block[B - 0x%x]: %s\n", who, s->tp, s->fs0,
	       s->fs0 == s->tp ? "= tp" : "NOT tp", s->end, s->end == s->tp ? "= tp" : "NOT tp",
	       TITLE_A_TLS, TITLE_A_TLS, s->through_tp ? "same byte" : "DIFFERENT");
	return ok;
}

int main(int argc, char **argv)
{
	(void)argc; (void)argv;
	struct seen m, t;
	probe(&m, 0xa5);
	pthread_t th;
	if (pthread_create(&th, NULL, thread_main, &t) || pthread_join(th, NULL))
		return 1;
	int ok = judge("main", &m) & judge("thread", &t);
	ok &= m.tp != t.tp;
	printf("[threads] %s blocks\n", m.tp != t.tp ? "separate" : "THE SAME");
#ifdef ARIEL_TLS_SECOND
	printf("[control] second TLS variable defined: the claim %s\n", ok ? "STILL HOLDS (control not seen)" :
	       "fails, the check sees the moved block");
	return ok ? 3 : 0;
#else
	printf(ok ? "[ok] the executable's TLS block ends at the thread pointer in every thread\n"
		  : "[fail] the layout is not the claimed one\n");
	return ok ? 0 : 3;
#endif
}
