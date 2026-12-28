// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/fiber.c (libSceFiber) against
 * research/clean-room/title-i-fiber.md; the groups are the rows of its section 7. Linked with
 * pthread_thread.c and what that needs, for the stack a stop is made on and for scePthreadExit. Run by
 * `make -C system check`. With group names it runs only those. Exit 0 = every expectation held.
 *
 * Every fiber's context lies between two filled guards, checked at its end. A group whose failure is a
 * crash or a hang runs in a child process with an alarm.
 */
#define _GNU_SOURCE
#include <execinfo.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

/* the context a stop must not be made on (group stops) */
static uint8_t *g_ctx_lo, *g_ctx_hi;
void ariel_stop(const char *why)
{
	uint8_t *here = __builtin_frame_address(0);
	printf("[stop%s] %s", here >= g_ctx_lo && here < g_ctx_hi ? " on a context" : "", why);
	fflush(stdout);
	_exit(9);
}

typedef void (*entry_fn)(uint64_t, uint64_t);
int _sceFiberInitializeImpl(void *, const char *, entry_fn, uint64_t, void *, uint64_t, const void *, uint32_t);
int sceFiberFinalize(void *);
int sceFiberRun(void *, uint64_t, uint64_t *);
int sceFiberSwitch(void *, uint64_t, uint64_t *);
int sceFiberReturnToThread(uint64_t, uint64_t *);
void ariel_call_on_stack(void (*fn)(void *), void *arg, void *top);
int scePthreadCreate(void **, void **, void *(*)(void *), void *, const char *);
int scePthreadJoin(void *, void **);
__attribute__((noreturn)) void scePthreadExit(void *);
int scePthreadKeyCreate(int *, void (*)(void *));
int scePthreadSetspecific(int, const void *);
int scePthreadCancel(void *);

#define E_NULL  ((int)0x80590001u)
#define E_ALIGN ((int)0x80590002u)
#define E_RANGE ((int)0x80590003u)
#define E_INVAL ((int)0x80590004u)
#define E_PERM  ((int)0x80590005u)
#define E_STATE ((int)0x80590006u)
#define BUILD_I 0x01000000u             /* the build word title I passes */
#define MIB (1u << 20)

static int g_checks, g_bad;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* ---- a fiber object of 0x100 bytes and a context, each between guards of 0xa5; none cleared ---- */
#define GUARD 4096
#define FILL 0xa5
struct box {
	uint8_t *mem, *ctx, *obj;
	size_t size;
};
static struct box box_new(size_t size)
{
	struct box b = { .size = size };
	size_t all = GUARD + size + GUARD + 0x100 + GUARD;
	if (posix_memalign((void **)&b.mem, 64, all))
		abort();
	memset(b.mem, FILL, all);
	b.ctx = b.mem + GUARD;
	b.obj = b.ctx + size + GUARD;
	return b;
}
static bool filled(const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (p[i] != FILL)
			return false;
	return true;
}
static void box_end(const char *what, struct box *b)
{
	char s[160];
	snprintf(s, sizeof s, "%s: nothing written outside the context and the object's 0x100 bytes", what);
	expect(s, filled(b->mem, GUARD) && filled(b->ctx + b->size, GUARD) && filled(b->obj + 0x100, GUARD), 1);
	free(b->mem);
}
static void init(struct box *b, const char *name, entry_fn e, uint64_t arg)
{
	expect("Initialize", _sceFiberInitializeImpl(b->obj, name, e, arg, b->ctx, b->size, NULL, BUILD_I), 0);
}

/* fn in a child with its output kept; the exit code, -1 when a signal ended it (the alarm too) */
static int in_child(void (*fn)(void), char *out, size_t n)
{
	int p[2], st = 0;
	if (pipe(p))
		return -1;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		dup2(p[1], 1);
		close(p[0]);
		close(p[1]);
		alarm(60);
		fn();
		fflush(stdout);
		_exit(g_bad ? 1 : 0);
	}
	close(p[1]);
	size_t len = 0;
	ssize_t r;
	char sink[4096];
	while ((r = read(p[0], sink, sizeof sink)) > 0)
		for (ssize_t i = 0; i < r; i++)
			if (len + 1 < n)
				out[len++] = sink[i];
	out[len] = 0;
	close(p[0]);
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* ---- 8. the stack used, on the process's first calls: entries in assembly that write nothing below
 * their stack pointer, so what changed there is the call's ---- */
uint64_t g_probe_sp, g_probe_to;
void probe_switch(uint64_t, uint64_t), probe_return(uint64_t, uint64_t);
void probe_run(void *fiber);
void probe_exit(uint64_t, uint64_t), probe_cancel(uint64_t, uint64_t);
#define PROBE(name, sp, args, fn) \
	".globl " name "\n.type " name ", @function\n" name ":\n" sp args "	call " fn "\n	ud2\n.size " name ", .-" name "\n"
#define PROBE_SP "	subq $8, %rsp\n	movq %rsp, g_probe_sp(%rip)\n"
__asm__(".pushsection .text\n"
	PROBE("probe_switch", PROBE_SP, "	movq g_probe_to(%rip), %rdi\n	xorl %esi, %esi\n	xorl %edx, %edx\n",
	      "sceFiberSwitch")
	PROBE("probe_return", PROBE_SP, "	xorl %edi, %edi\n	xorl %esi, %esi\n", "sceFiberReturnToThread")
	PROBE("probe_exit", PROBE_SP, "	movl $0x77, %edi\n", "scePthreadExit")
	PROBE("probe_cancel", PROBE_SP, "	movl $1000, %edi\n", "ariel_usleep")
	".globl probe_run\n.type probe_run, @function\nprobe_run:\n" PROBE_SP
	"	xorl %esi, %esi\n	xorl %edx, %edx\n	call sceFiberRun\n	addq $8, %rsp\n	ret\n"
	".size probe_run, .-probe_run\n.popsection\n");

/* bytes used below the return address the probe's call pushed */
static long below(const uint8_t *lo)
{
	const uint8_t *p = lo;
	while (*p == FILL)
		p++;
	return (long)((const uint8_t *)(uintptr_t)g_probe_sp - 8 - p);
}

static long g_use_switch, g_use_return, g_use_run[2];
static void after_switch(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	g_use_switch = below((const uint8_t *)(uintptr_t)a + 8);
	sceFiberReturnToThread(0, NULL);
}
static void t_stack(void)
{
	struct box root = box_new(2048), cls = box_new(MIB), ret = box_new(2048);
	init(&root, "root", probe_switch, 0);
	init(&cls, "class", after_switch, (uint64_t)(uintptr_t)root.ctx);
	g_probe_to = (uint64_t)(uintptr_t)cls.obj;
	expect("stack: Run", sceFiberRun(root.obj, 0, NULL), 0);
	init(&ret, "ret", probe_return, 0);
	expect("stack: Run", sceFiberRun(ret.obj, 0, NULL), 0);
	g_use_return = below(ret.ctx + 8);
	/* Run on a stack of this test's: its first logged call here, then one past the log */
	enum { RUN_STACK = 256u << 10 };
	uint8_t *st = aligned_alloc(64, RUN_STACK);
	for (int i = 0; i < 2; i++) {
		for (unsigned k = 0; i && k < ARIEL_CALL_LOGGED; k++) {
			init(&ret, "ret", probe_return, 0);
			sceFiberRun(ret.obj, 0, NULL);
		}
		init(&ret, "ret", probe_return, 0);
		memset(st, FILL, RUN_STACK);
		ariel_call_on_stack(probe_run, ret.obj, st + RUN_STACK - 64);
		/* probe_return wrote g_probe_sp again; probe_run's own is known */
		g_probe_sp = (uint64_t)(uintptr_t)(st + RUN_STACK - 64 - 8 - 8);
		g_use_run[i] = below(st);
	}
	free(st);
	printf("[fiber] stack below the return address: Switch %ld, ReturnToThread %ld (budget 256); Run %ld logged, "
	       "%ld not logged\n", g_use_switch, g_use_return, g_use_run[0], g_use_run[1]);
	expect("stack: Switch within 256 bytes on its first call", g_use_switch > 0 && g_use_switch <= 256, 1);
	expect("stack: ReturnToThread within 256 bytes on its first call", g_use_return > 0 && g_use_return <= 256, 1);
	box_end("stack, root", &root);
	box_end("stack, class", &cls);
	box_end("stack, return", &ret);
}

/* ---- 1. the errors ---- */
static void nothing(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	for (;;)
		sceFiberReturnToThread(0, NULL);
}
static struct box g_err, g_err2;        /* used inside a fiber by err_entry */
static uint64_t g_word;
static void same(const char *what, int got, int want, struct box *b, const uint8_t *was)
{
	char s[160];
	expect(what, got, want);
	snprintf(s, sizeof s, "%s: the object, the context and the result word unchanged", what);
	expect(s, !memcmp(was, b->mem, GUARD + b->size + GUARD + 0x100 + GUARD) && g_word == 77, 1);
}
static void err_entry(uint64_t self, uint64_t x)
{
	(void)x;
	size_t all = GUARD + g_err.size + GUARD + 0x100 + GUARD;
	uint8_t *was = malloc(all);
	memcpy(was, g_err.mem, all);
	struct ariel_fiber_run *run = ariel_thread()->fiber;
	same("Run in a fiber", sceFiberRun(g_err.obj, 0, &g_word), E_PERM, &g_err, was);
	same("Run in a fiber of itself: the thread before the state", sceFiberRun((void *)(uintptr_t)self, 0, &g_word),
	     E_PERM, &g_err, was);
	same("Run in a fiber of no fiber: the mark before the thread", sceFiberRun(g_err2.ctx, 0, &g_word), E_INVAL,
	     &g_err, was);
	same("Switch to the caller itself", sceFiberSwitch((void *)(uintptr_t)self, 0, &g_word), E_STATE, &g_err, was);
	same("Switch to NULL", sceFiberSwitch(NULL, 0, &g_word), E_NULL, &g_err, was);
	same("Switch to a misaligned object", sceFiberSwitch(g_err.obj + 4, 0, &g_word), E_ALIGN, &g_err, was);
	same("Switch to no fiber", sceFiberSwitch(g_err2.ctx, 0, &g_word), E_INVAL, &g_err, was);
	same("Finalize while running", sceFiberFinalize((void *)(uintptr_t)self), E_STATE, &g_err, was);
	expect("Finalize of the other fiber", sceFiberFinalize(g_err.obj), 0);
	memcpy(was, g_err.mem, all);
	same("Switch to a finalized fiber", sceFiberSwitch(g_err.obj, 0, &g_word), E_STATE, &g_err, was);
	expect("the running fiber is the same after the errors", ariel_thread()->fiber == run, 1);
	free(was);
	for (;;)
		sceFiberReturnToThread(0, NULL);
}
static void t_errors(void)
{
	struct box b = box_new(4096);
	size_t all = GUARD + b.size + GUARD + 0x100 + GUARD;
	uint8_t *was = malloc(all);
	memcpy(was, b.mem, all);
	g_word = 77;
	_Alignas(8) uint32_t opt[32] = { 0 };
	const struct {
		const char *what;
		void *f;
		const char *name;
		entry_fn e;
		void *ctx;
		uint64_t size;
		const void *opt;
		int want;
	} r[] = {
		{ "Initialize: NULL fiber", NULL, "n", nothing, b.ctx, 4096, NULL, E_NULL },
		{ "Initialize: NULL name", b.obj, NULL, nothing, b.ctx, 4096, NULL, E_NULL },
		{ "Initialize: NULL entry", b.obj, "n", NULL, b.ctx, 4096, NULL, E_NULL },
		{ "Initialize: NULL name before a misaligned fiber", b.obj + 4, NULL, nothing, b.ctx, 4096, NULL, E_NULL },
		{ "Initialize: misaligned fiber", b.obj + 4, "n", nothing, b.ctx, 4096, NULL, E_ALIGN },
		{ "Initialize: misaligned context", b.obj, "n", nothing, b.ctx + 8, 4096, NULL, E_ALIGN },
		{ "Initialize: misaligned context before the range", b.obj, "n", nothing, b.ctx + 8, 256, NULL, E_ALIGN },
		{ "Initialize: misaligned option", b.obj, "n", nothing, b.ctx, 4096, (uint8_t *)opt + 4, E_ALIGN },
		{ "Initialize: misaligned option before the range", b.obj, "n", nothing, b.ctx, 256, (uint8_t *)opt + 4, E_ALIGN },
		{ "Initialize: size 496", b.obj, "n", nothing, b.ctx, 496, NULL, E_RANGE },
		{ "Initialize: size 500, the range before the multiple of 16", b.obj, "n", nothing, b.ctx, 500, NULL, E_RANGE },
		{ "Initialize: size 496 without a context, the range first", b.obj, "n", nothing, NULL, 496, NULL, E_RANGE },
		{ "Initialize: size 520", b.obj, "n", nothing, b.ctx, 520, NULL, E_INVAL },
		{ "Initialize: size without a context", b.obj, "n", nothing, NULL, 4096, NULL, E_INVAL },
		{ "Initialize: context without a size", b.obj, "n", nothing, b.ctx, 0, NULL, E_INVAL },
		{ "Initialize: option without its magic", b.obj, "n", nothing, b.ctx, 4096, opt, E_INVAL },
	};
	for (unsigned i = 0; i < sizeof r / sizeof r[0]; i++)
		same(r[i].what, _sceFiberInitializeImpl(r[i].f, r[i].name, r[i].e, 1, r[i].ctx, r[i].size, r[i].opt, BUILD_I),
		     r[i].want, &b, was);
	same("Finalize: NULL", sceFiberFinalize(NULL), E_NULL, &b, was);
	same("Finalize: misaligned", sceFiberFinalize(b.obj + 4), E_ALIGN, &b, was);
	same("Finalize: no fiber", sceFiberFinalize(b.obj), E_INVAL, &b, was);
	same("Run: NULL", sceFiberRun(NULL, 0, &g_word), E_NULL, &b, was);
	same("Run: misaligned", sceFiberRun(b.obj + 4, 0, &g_word), E_ALIGN, &b, was);
	same("Run: no fiber", sceFiberRun(b.obj, 0, &g_word), E_INVAL, &b, was);
	same("Switch outside a fiber: no fiber first", sceFiberSwitch(b.obj, 0, &g_word), E_INVAL, &b, was);
	same("ReturnToThread outside a fiber", sceFiberReturnToThread(1, &g_word), E_PERM, &b, was);

	expect("Initialize: size 512, the least", _sceFiberInitializeImpl(b.obj, "a name longer than thirty-one characters",
	       nothing, 0, b.ctx, 512, NULL, BUILD_I), 0);
	expect("Initialize: the name cut at 31 characters",
	       memmem(b.obj, 0x100, "a name longer than thirty-one c", 32) != NULL, 1);
	expect("Initialize writes only the check word in the context", filled(b.ctx + 8, 4096 - 8), 1);
	expect("... and leaves the end of the object's 0x100 bytes alone", b.obj[0xff], FILL);
	expect("a context of 512 bytes runs", sceFiberRun(b.obj, 0, NULL), 0);
	init(&b, "b", nothing, 0);
	memcpy(was, b.mem, all);
	same("Switch outside a fiber", sceFiberSwitch(b.obj, 0, &g_word), E_PERM, &b, was);
	expect("Finalize of a fiber never started", sceFiberFinalize(b.obj), 0);
	memcpy(was, b.mem, all);
	same("Run of a finalized fiber", sceFiberRun(b.obj, 0, &g_word), E_STATE, &b, was);
	same("Finalize twice", sceFiberFinalize(b.obj), E_STATE, &b, was);
	expect("Initialize: no context, size 0", _sceFiberInitializeImpl(b.obj, "n", nothing, 0, NULL, 0, NULL, BUILD_I), 0);

	struct box run = box_new(65536);
	g_err = box_new(4096);
	g_err2 = box_new(4096);
	init(&g_err, "other", nothing, 0);
	init(&run, "running", err_entry, (uint64_t)(uintptr_t)run.obj);
	expect("Run of the fiber that makes errors", sceFiberRun(run.obj, 0, NULL), 0);
	expect("the thread is in no fiber after Run", ariel_thread()->fiber == NULL, 1);
	free(was);
	box_end("errors", &b);
	box_end("errors, running", &run);
	box_end("errors, other", &g_err);
	box_end("errors, no fiber", &g_err2);
}

/* ---- 2. title I's sequence ---- */
static struct box g_root, g_class;
static int g_frames, g_restarts;
static uint64_t g_seen_run;
static void class_entry(uint64_t self, uint64_t run)
{
	(void)self, (void)run;
	g_restarts++;
	for (;;) {
		char line[64];
		snprintf(line, sizeof line, "%f", 1.5 * ++g_frames);    /* deep use of its 1 MiB */
		if (sceFiberSwitch(g_root.obj, 0, NULL))
			_exit(3);
	}
}
static void root_entry(uint64_t target, uint64_t run)
{
	for (;;) {
		g_seen_run = run;
		sceFiberSwitch((void *)(uintptr_t)target, 0, NULL);
		sceFiberReturnToThread(0, NULL);
	}
}
static void t_sequence(void)
{
	enum { ROUNDS = 1000 };
	g_root = box_new(2048);
	g_class = box_new(MIB);
	int bad = 0;
	init(&g_class, "class", class_entry, 0);
	for (int i = 0; i < ROUNDS; i++) {
		if (i % 100 == 50) {            /* restarted in the middle of its work */
			bad += sceFiberFinalize(g_class.obj) != 0;
			bad += _sceFiberInitializeImpl(g_class.obj, "class", class_entry, 0, g_class.ctx, MIB, NULL, BUILD_I) != 0;
		}
		bad += _sceFiberInitializeImpl(g_root.obj, "root", root_entry, (uint64_t)(uintptr_t)g_class.obj, g_root.ctx, 2048,
					       NULL, BUILD_I) != 0;
		bad += sceFiberRun(g_root.obj, 1000u + (unsigned)i, NULL) != 0;
		bad += g_seen_run != 1000u + (unsigned)i || g_frames != i + 1;
		expect("sequence: Finalize of the suspended root", sceFiberFinalize(g_root.obj), 0);
	}
	expect("sequence: calls or frames wrong in 1000 rounds", bad, 0);
	expect("sequence: the class fiber started once and restarted 10 times", g_restarts, 11);
	box_end("sequence, root", &g_root);
	box_end("sequence, class", &g_class);
}

/* ---- 3. the values ---- */
static struct box g_a, g_b, g_c;
static uint64_t g_v[12];
static void val_a(uint64_t init_arg, uint64_t run)
{
	g_v[0] = init_arg;
	g_v[1] = run;
	sceFiberSwitch(g_b.obj, 0x21, &g_v[2]);         /* resumed by the second Run */
	sceFiberReturnToThread(0x41, &g_v[6]);          /* resumed by C's Switch */
	sceFiberReturnToThread(0x42, NULL);
}
static void val_b(uint64_t init_arg, uint64_t run)
{
	g_v[3] = init_arg;
	g_v[4] = run;
	sceFiberSwitch(g_c.obj, 0x22, NULL);
	sceFiberReturnToThread(0, NULL);
}
static void val_c(uint64_t init_arg, uint64_t run)
{
	(void)init_arg;
	g_v[5] = run;
	sceFiberReturnToThread(0x40, &g_v[7]);          /* the third fiber of the chain returns */
	sceFiberSwitch(g_a.obj, 0x23, NULL);
}
static void t_values(void)
{
	uint64_t ret = 0;
	g_a = box_new(16384), g_b = box_new(16384), g_c = box_new(16384);
	init(&g_a, "a", val_a, 0x1111222233334444);
	init(&g_b, "b", val_b, 0x5555666677778888);
	init(&g_c, "c", val_c, 0);
	expect("values: Run", sceFiberRun(g_a.obj, 0x99990000aaaabbbb, &ret), 0);
	expect("values: Run's result, from the third fiber of a chain", (long long)ret, 0x40);
	expect("values: argOnInitialize at the entry", (long long)g_v[0], 0x1111222233334444);
	expect("values: argOnRun of Run at the entry", (long long)g_v[1], (long long)0x99990000aaaabbbb);
	expect("values: argOnInitialize of a fiber started by a Switch", (long long)g_v[3], 0x5555666677778888);
	expect("values: argOnRunTo at the entry", (long long)g_v[4], 0x21);
	expect("values: argOnRunTo at the third entry", (long long)g_v[5], 0x22);
	expect("values: Run again", sceFiberRun(g_a.obj, 0x31, &ret), 0);
	expect("values: a resumed Switch gets the Run's value", (long long)g_v[2], 0x31);
	expect("values: the second Run's result", (long long)ret, 0x41);
	expect("values: Run of the third fiber", sceFiberRun(g_c.obj, 0x32, NULL), 0);
	expect("values: a resumed ReturnToThread gets the Run's value", (long long)g_v[7], 0x32);
	expect("values: a resumed ReturnToThread gets the Switch's value", (long long)g_v[6], 0x23);
	box_end("values, a", &g_a);
	box_end("values, b", &g_b);
	box_end("values, c", &g_c);
}

/* ---- 4. the registers: fn(a, b, c) with seed + 1 to seed + 6 in rbx, rbp, r12 to r15 and seed at
 * [rsp]; the result's low half is fn's, bits 32 to 38 the ones that changed ---- */
uint64_t reg_call(int (*fn)(), uint64_t a, uint64_t b, uint64_t c, uint64_t seed);
#define REG_CHECK(reg, k) \
	"	leaq " #k "(%rcx), %r8\n	xorl %r9d, %r9d\n	cmpq %r8, %" reg "\n	setne %r9b\n" \
	"	shlq $32 + " #k ", %r9\n	orq %r9, %rax\n"
__asm__(".pushsection .text\n.globl reg_call\n.type reg_call, @function\nreg_call:\n"
	"	pushq %rbp\n	pushq %rbx\n	pushq %r12\n	pushq %r13\n	pushq %r14\n	pushq %r15\n"
	"	pushq %r8\n	pushq %r8\n	subq $8, %rsp\n	movq %r8, (%rsp)\n"
	"	movq %rdi, %rax\n	movq %rsi, %rdi\n	movq %rdx, %rsi\n	movq %rcx, %rdx\n"
	"	leaq 1(%r8), %rbx\n	leaq 2(%r8), %rbp\n	leaq 3(%r8), %r12\n"
	"	leaq 4(%r8), %r13\n	leaq 5(%r8), %r14\n	leaq 6(%r8), %r15\n"
	"	call *%rax\n	movl %eax, %eax\n	movq 8(%rsp), %rcx\n"
	REG_CHECK("rbx", 1) REG_CHECK("rbp", 2) REG_CHECK("r12", 3) REG_CHECK("r13", 4) REG_CHECK("r14", 5)
	REG_CHECK("r15", 6)
	"	movq (%rsp), %rcx\n	cmpq %rcx, 16(%rsp)\n	setne %r9b\n	movzbl %r9b, %r9d\n	shlq $32, %r9\n	orq %r9, %rax\n"
	"	addq $24, %rsp\n"
	"	popq %r15\n	popq %r14\n	popq %r13\n	popq %r12\n	popq %rbx\n	popq %rbp\n	ret\n"
	".size reg_call, .-reg_call\n.popsection\n");

static int g_reg_bad, g_reg_calls;
static void reg_note(uint64_t r) { g_reg_calls++; g_reg_bad += r != 0; }
static void reg_one(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	for (uint64_t i = 0;; i++) {
		reg_note(reg_call((int (*)())sceFiberSwitch, (uint64_t)(uintptr_t)g_b.obj, 0, 0, 0x1111000000000000 + i * 16));
		reg_note(reg_call((int (*)())sceFiberReturnToThread, 0, 0, 0, 0x2222000000000000 + i * 16));
	}
}
static void reg_two(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	for (uint64_t i = 0;; i++)
		reg_note(reg_call((int (*)())sceFiberSwitch, (uint64_t)(uintptr_t)g_a.obj, 0, 0, 0x3333000000000000 + i * 16));
}
static int clobber_rbx(void) { __asm__ volatile("xorl %%ebx, %%ebx" : : : "memory"); return 0; }
static void t_registers(void)
{
	g_a = box_new(65536), g_b = box_new(65536);
	init(&g_a, "one", reg_one, 0);
	init(&g_b, "two", reg_two, 0);
	for (uint64_t i = 0; i < 100; i++)
		reg_note(reg_call((int (*)())sceFiberRun, (uint64_t)(uintptr_t)g_a.obj, i, 0, 0x4444000000000000 + i * 16));
	expect("registers: rbx, rbp, r12 to r15 and rsp kept by every call", g_reg_bad, 0);
	expect("registers: the calls that came back", g_reg_calls, 100 + 100 + 99 + 99);
	expect("registers, control: a function that clears rbx is seen", (long long)reg_call((int (*)())clobber_rbx, 0, 0, 0,
	       0x55550000), 1ll << 33);
	box_end("registers, one", &g_a);
	box_end("registers, two", &g_b);
}

/* ---- 5. the control words ---- */
static uint32_t mxcsr_get(void) { uint32_t v; __asm__ volatile("stmxcsr %0" : "=m"(v)); return v & 0xffc0; }
static void mxcsr_set(uint32_t v) { __asm__ volatile("ldmxcsr %0" : : "m"(v)); }
static uint16_t cw_get(void) { uint16_t v; __asm__ volatile("fnstcw %0" : "=m"(v)); return v; }
static void cw_set(uint16_t v) { __asm__ volatile("fldcw %0" : : "m"(v)); }
static void fpu(const char *what, uint32_t mxcsr, uint16_t cw)
{
	char s[128];
	snprintf(s, sizeof s, "control words: MXCSR %s", what);
	expect(s, mxcsr_get(), mxcsr);
	snprintf(s, sizeof s, "control words: x87 %s", what);
	expect(s, cw_get(), cw);
}
/* MXCSR: 0x1f80 all masked; 0x2000 round down, 0x4000 up, 0x8040 FTZ and DAZ. x87: 0x037f all masked,
 * 64-bit precision; 0x027f 53 bits, 0x007f 24 bits, 0x0b7f round up, 0x037b divide by zero not masked */
#define THREAD_MXCSR 0x3f80u
#define THREAD_CW 0x027fu
static void fpu_one(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	fpu("inherited from the thread at the first entry", THREAD_MXCSR, THREAD_CW);
	mxcsr_set(0x9fc0), cw_set(0x007f);
	sceFiberSwitch(g_b.obj, 0, NULL);
	fpu("the first fiber's own after a Switch", 0x9fc0, 0x007f);
	sceFiberReturnToThread(0, NULL);
	fpu("the first fiber's own after a ReturnToThread", 0x9fc0, 0x007f);
	cw_set(0x037b);                                 /* divide by zero not masked */
	sceFiberReturnToThread(0, NULL);
	__asm__ volatile("fld1\n\tfstp %%st(0)\n\tfwait" : : : "st");   /* a flag left by the thread would fault here */
	sceFiberReturnToThread(0, NULL);
}
static void fpu_two(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	fpu("inherited from the fiber that switched", 0x9fc0, 0x007f);
	mxcsr_set(0x5f80), cw_set(0x0b7f);
	sceFiberSwitch(g_a.obj, 0, NULL);
}
static void fpu_new(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	fpu("set for a build word of 0x03500000", 0x9fc0, 0x037f);
	sceFiberReturnToThread(0, NULL);
}
static void t_control_words(void)
{
	g_a = box_new(65536), g_b = box_new(65536), g_c = box_new(65536);
	init(&g_a, "one", fpu_one, 0);
	init(&g_b, "two", fpu_two, 0);
	expect("Initialize, build 0x03500000",
	       _sceFiberInitializeImpl(g_c.obj, "new", fpu_new, 0, g_c.ctx, g_c.size, NULL, 0x03500000), 0);
	uint32_t m = mxcsr_get();
	uint16_t c = cw_get();
	mxcsr_set(THREAD_MXCSR), cw_set(THREAD_CW);
	expect("control words: Run", sceFiberRun(g_a.obj, 0, NULL), 0);
	fpu("the thread's own after Run", THREAD_MXCSR, THREAD_CW);
	expect("control words: Run", sceFiberRun(g_a.obj, 0, NULL), 0);
	fpu("the thread's own after a second Run", THREAD_MXCSR, THREAD_CW);
	expect("control words: Run", sceFiberRun(g_c.obj, 0, NULL), 0);
	fpu("the thread's own after the new build's fiber", THREAD_MXCSR, THREAD_CW);
	/* the x87 divide-by-zero flag raised here, masked, then a fiber where it is not */
	__asm__ volatile("fld1\n\tfldz\n\tfdivrp %%st, %%st(1)\n\tfstp %%st(0)" : : : "st", "st(1)");
	expect("control words: Run with an x87 flag raised", sceFiberRun(g_a.obj, 0, NULL), 0);
	mxcsr_set(m), cw_set(c);
	box_end("control words, one", &g_a);
	box_end("control words, two", &g_b);
	box_end("control words, new", &g_c);
}

/* ---- 6. the entry ---- */
uint64_t g_entry_sp, g_entry_bp;
void entry_probe(uint64_t, uint64_t);
__asm__(".pushsection .text\n.globl entry_probe\n.type entry_probe, @function\nentry_probe:\n"
	"	movq %rsp, g_entry_sp(%rip)\n	movq %rbp, g_entry_bp(%rip)\n	jmp entry_c\n"
	".size entry_probe, .-entry_probe\n.popsection\n");
__attribute__((used)) void entry_c(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	char s[64];
	for (int i = 0; i < 3; i++) {
		snprintf(s, sizeof s, "%f %Lf", 2.25, 0.5L);
		expect("entry: a double and a long double formatted", strcmp(s, "2.250000 0.500000"), 0);
	}
	void *walk[64];
	int n = backtrace(walk, 64);
	expect("entry: a stack walk ends", n > 0 && n < 8, 1);
	sceFiberReturnToThread(0, NULL);
}
static void t_entry(void)
{
	struct box b = box_new(MIB);
	init(&b, "entry", entry_probe, 0);
	expect("entry: Run", sceFiberRun(b.obj, 0, NULL), 0);
	expect("entry: rsp is 8 below a multiple of 16", g_entry_sp & 15, 8);
	expect("entry: rsp is at the context's highest address", (long long)((uintptr_t)b.ctx + b.size - g_entry_sp), 8);
	expect("entry: rbp is 0", (long long)g_entry_bp, 0);
	expect("entry: %f works on the thread after Run", snprintf(NULL, 0, "%f", 3.5), 8);
	box_end("entry", &b);
}

/* ---- 7. two threads and one fiber ---- */
static pthread_barrier_t g_bar;
static struct box g_shared;
static _Atomic int g_losers;
static volatile uint64_t g_turns;       /* written by the one fiber only, whatever thread it is on */
enum { RACE_ROUNDS = 5000, TURNS = 30000 };
static _Atomic int g_won[RACE_ROUNDS], g_race_other;
static void race_entry(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	for (;;) {
		while (!atomic_load(&g_losers))         /* kept running until the other thread was refused */
			__builtin_ia32_pause();
		sceFiberReturnToThread(0, NULL);
	}
}
static void *t_racer(void *p)
{
	for (int i = 0; i < RACE_ROUNDS; i++) {
		if (p)
			atomic_store(&g_losers, 0);
		pthread_barrier_wait(&g_bar);
		int r = sceFiberRun(g_shared.obj, 0, NULL);
		if (r == 0)
			atomic_fetch_add(&g_won[i], 1);
		else if (r != E_STATE)
			atomic_fetch_add(&g_race_other, 1);
		atomic_store(&g_losers, 1);
		pthread_barrier_wait(&g_bar);
	}
	return NULL;
}
static void two_threads(void *(*fn)(void *))
{
	pthread_t t[2];
	pthread_barrier_init(&g_bar, NULL, 2);
	for (intptr_t i = 0; i < 2; i++)
		if (pthread_create(&t[i], NULL, fn, (void *)i))
			abort();
	for (int i = 0; i < 2; i++)
		pthread_join(t[i], NULL);
}
static void race_child(void)
{
	g_shared = box_new(65536);
	init(&g_shared, "shared", race_entry, 0);
	two_threads(t_racer);
	int wrong = atomic_load(&g_race_other);
	for (int i = 0; i < RACE_ROUNDS; i++)
		wrong += atomic_load(&g_won[i]) != 1;
	expect("race child: rounds without exactly one winner", wrong, 0);
	box_end("race child", &g_shared);
}

/* a fiber passed between two threads as fast as it is offered: each thread's root switches to it as
 * soon as the other's is off it, and it switches back to the root that called */
static struct box g_roots[2];
/* one turn's Switch, from one of two depths in turn: a stale stack pointer is then a wrong one */
static __attribute__((noipa)) uint64_t turn(uint64_t from, uint64_t mine, int deeper)
{
	volatile uint64_t pad[32];
	for (unsigned i = 0; i < 32; i++)
		pad[i] = mine + i;
	if (deeper)
		from = turn(from, mine, 0);
	else if (sceFiberSwitch((void *)(uintptr_t)from, 0, &from))
		_exit(5);
	for (unsigned i = 0; i < 32; i++)
		if (pad[i] != mine + i || g_turns != mine)
			_exit(4);
	return from;
}
static void turn_entry(uint64_t a, uint64_t from)
{
	(void)a;
	for (uint64_t mine = 1;; mine++) {
		g_turns++;
		if (g_turns != mine)
			_exit(4);
		from = turn(from, mine, mine & 1);
	}
}
static void turn_root(uint64_t self, uint64_t b)
{
	(void)b;
	for (int i = 0; i < TURNS; i++) {
		int r;
		while ((r = sceFiberSwitch(g_shared.obj, self, NULL)) == E_STATE)
			;
		if (r)
			_exit(6);
	}
	sceFiberReturnToThread(0, NULL);
}
static void *t_turns(void *p)
{
	struct box *b = &g_roots[(intptr_t)p];
	pthread_barrier_wait(&g_bar);
	if (sceFiberRun(b->obj, 0, NULL))
		_exit(7);
	return NULL;
}
static void leave_child(void)
{
	g_shared = box_new(65536);
	init(&g_shared, "shared", turn_entry, 0);
	for (int i = 0; i < 2; i++) {
		g_roots[i] = box_new(65536);
		init(&g_roots[i], "root", turn_root, (uint64_t)(uintptr_t)g_roots[i].obj);
	}
	two_threads(t_turns);
	expect("leave child: the fiber's turns", (long long)g_turns, 2 * TURNS);
	box_end("leave child", &g_shared);
}
static void in_child_ok(const char *what, void (*fn)(void))
{
	char out[4096];
	int r = in_child(fn, out, sizeof out);
	expect(what, r, 0);
	for (char *l = strtok(out, "\n"); l; l = strtok(NULL, "\n"))
		if (!strncmp(l, "[bad]", 5))
			printf("  child: %s\n", l + 6);
		else if (!strncmp(l, "[fiber]", 7))
			printf("%s\n", l);
}
static void t_states(void)
{
	in_child_ok("states: two threads that run one fiber at once, one wins each round", race_child);
	in_child_ok("states: a fiber is offered only once it has left its stack", leave_child);
}

/* ---- 9. another thread ---- */
static struct ariel_thread *g_td[2];
static int g_err_no[2];
static uint64_t g_other_ret;
static int g_other_rc;
/* noipa: the compiler would see a constant for the thread and keep the first call's; the library's
 * ariel_thread() is in another file */
static __attribute__((noipa)) struct ariel_thread *thread_now(void) { return ariel_thread(); }
static void moved(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	g_td[0] = thread_now();
	g_err_no[0] = thread_now()->errno_bsd;
	sceFiberReturnToThread(1, NULL);
	g_td[1] = thread_now();
	g_err_no[1] = thread_now()->errno_bsd;
	sceFiberReturnToThread(2, NULL);
}
static void *t_other(void *p)
{
	ariel_thread()->errno_bsd = 22;
	g_other_rc = sceFiberRun(p, 0, &g_other_ret);
	expect("another thread: the second Run is its own thread's", ariel_thread()->fiber == NULL, 1);
	return (void *)ariel_thread();
}
static void other_child(void)
{
	struct box b = box_new(65536);
	uint64_t ret = 0;
	pthread_t t;
	void *td = NULL;
	ariel_thread()->errno_bsd = 11;
	init(&b, "moved", moved, 0);
	expect("another thread: Run on the first", sceFiberRun(b.obj, 0, &ret), 0);
	expect("another thread: the first Run's value", (long long)ret, 1);
	if (pthread_create(&t, NULL, t_other, b.obj))
		abort();
	pthread_join(t, &td);
	expect("another thread: Run on the second", g_other_rc, 0);
	expect("another thread: the second Run's value", (long long)g_other_ret, 2);
	expect("another thread: the fiber saw the first thread's data", g_td[0] == ariel_thread() && g_err_no[0] == 11, 1);
	expect("another thread: then the second's", g_td[1] == td && g_err_no[1] == 22, 1);
	expect("another thread: the first is in no fiber", ariel_thread()->fiber == NULL, 1);
	box_end("another thread", &b);
}
static void t_other_thread(void)
{
	in_child_ok("another thread: a fiber suspended on one thread and resumed on the other", other_child);
}

/* ---- 10. the named stops ---- */
static void stop_box(const char *name, entry_fn e, size_t size)
{
	g_a = box_new(size);
	g_ctx_lo = g_a.ctx, g_ctx_hi = g_a.ctx + size;
	init(&g_a, name, e, 0);
}
static void smash_and(uint64_t a, uint64_t run)
{
	(void)a;
	g_a.ctx[0] ^= 1;
	if (run)
		sceFiberSwitch(g_b.obj, 0, NULL);
	sceFiberReturnToThread(0, NULL);
}
static void returns(uint64_t a, uint64_t b) { (void)a, (void)b; }
static void to_b(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	sceFiberSwitch(g_b.obj, 0, NULL);
}
static void stop_word_return(void)
{
	stop_box("Smashed", smash_and, 2048);
	sceFiberRun(g_a.obj, 0, NULL);
}
static void stop_word_switch(void)
{
	stop_box("Smashed", smash_and, 2048);
	g_b = box_new(2048);
	init(&g_b, "b", nothing, 0);
	sceFiberRun(g_a.obj, 1, NULL);
}
static void stop_entry_returns(void)
{
	stop_box("Returner", returns, 512);
	sceFiberRun(g_a.obj, 0, NULL);
}
static void bare(struct box *b)
{
	*b = box_new(16);
	expect("Initialize", _sceFiberInitializeImpl(b->obj, "Bare", nothing, 0, NULL, 0, NULL, BUILD_I), 0);
}
static void stop_bare_run(void)
{
	bare(&g_a);
	sceFiberRun(g_a.obj, 0, NULL);
}
static void stop_bare_switch(void)
{
	stop_box("root", to_b, 2048);
	bare(&g_b);
	sceFiberRun(g_a.obj, 0, NULL);
}
static void stop_option(void)
{
	_Alignas(8) uint32_t opt[32] = { 0xbb40e64d };
	g_a = box_new(2048);
	_sceFiberInitializeImpl(g_a.obj, "Optional", nothing, 0, g_a.ctx, 2048, opt, BUILD_I);
}
static void t_stops(void)
{
	static const struct { const char *what; void (*fn)(void); const char *name, *why; } s[] = {
		{ "stops: a changed check word at ReturnToThread", stop_word_return, "\"Smashed\"", "check word" },
		{ "stops: a changed check word at Switch", stop_word_switch, "\"Smashed\"", "check word" },
		{ "stops: an entry that returns", stop_entry_returns, "\"Returner\"", "entry function returned" },
		{ "stops: a fiber without a context at Run", stop_bare_run, "\"Bare\"", "without a context" },
		{ "stops: a fiber without a context at Switch", stop_bare_switch, "\"Bare\"", "without a context" },
		{ "stops: an option block", stop_option, "\"Optional\"", "sceFiberOptParam" },
	};
	for (unsigned i = 0; i < sizeof s / sizeof s[0]; i++) {
		char out[4096], w[128];
		expect(s[i].what, in_child(s[i].fn, out, sizeof out), 9);
		const char *l = strstr(out, "[stop] ");         /* not "[stop on a context]" */
		snprintf(w, sizeof w, "%s: one line names it, off the context", s[i].what);
		expect(w, l && strstr(l, s[i].name) && strstr(l, s[i].why), 1);
	}
}

/* ---- 11. scePthreadExit inside a fiber ---- */
static int g_key, g_key_runs;
static void key_dtor(void *v) { g_key_runs += v == (void *)5; }
static void exits(uint64_t a, uint64_t b)
{
	(void)a, (void)b;
	scePthreadSetspecific(g_key, (void *)5);
	scePthreadExit((void *)0x77);
}
static void *t_exits(void *obj)
{
	sceFiberRun(obj, 0, NULL);
	return (void *)1;
}
/* what the thread's end uses of the context it happens on, with a title's destructor that does next to
 * nothing: the figure and the limit declared in fiber.c. A cancel is pending before Run and acted on in
 * the fiber's usleep */
enum { EXIT_LIMIT = 4096 };
static void *t_cancelled(void *obj)
{
	scePthreadCancel(ariel_thread()->self);
	return t_exits(obj);
}
static void *t_exits_keyed(void *obj)
{
	scePthreadSetspecific(g_key, (void *)5);
	return t_exits(obj);
}
static void exit_stack_child(void)
{
	static const struct { const char *name; entry_fn e; void *(*fn)(void *); intptr_t v; } s[] = {
		{ "scePthreadExit", probe_exit, t_exits_keyed, 0x77 },
		{ "a cancel in usleep", probe_cancel, t_cancelled, 1 },
	};
	scePthreadKeyCreate(&g_key, key_dtor);
	for (unsigned i = 0; i < 2; i++) {
		struct box b = box_new(65536);
		void *t = NULL, *v = NULL;
		init(&b, "ends", s[i].e, 0);
		expect("exit stack: the thread", scePthreadCreate(&t, NULL, s[i].fn, b.obj, "Ender"), 0);
		expect("exit stack: the join", scePthreadJoin(t, &v), 0);
		expect("exit stack: the value", (long long)(intptr_t)v, s[i].v);
		long used = below(b.ctx + 8);
		printf("[fiber] stack below the return address, a thread's end in a fiber: %s %ld (limit %d)\n", s[i].name,
		       used, EXIT_LIMIT);
		expect("exit stack: within the limit declared", used > 0 && used <= EXIT_LIMIT, 1);
		box_end("exit stack", &b);
	}
	expect("exit stack: the key's destructor ran", g_key_runs, 1);
}
static void t_exit(void)
{
	in_child_ok("exit: the stack a thread's end uses", exit_stack_child);
	struct box b = box_new(65536);
	void *t = NULL, *v = NULL;
	init(&b, "exits", exits, 0);
	expect("exit: the key", scePthreadKeyCreate(&g_key, key_dtor), 0);
	expect("exit: the thread", scePthreadCreate(&t, NULL, t_exits, b.obj, "Exiter"), 0);
	expect("exit: the join", scePthreadJoin(t, &v), 0);
	expect("exit: the value", (long long)(intptr_t)v, 0x77);
	expect("exit: the key's destructor ran", g_key_runs, 1);
	expect("exit: the fiber stays running", sceFiberFinalize(b.obj), E_STATE);
	box_end("exit", &b);
}

static const struct { const char *name; void (*fn)(void); } g_groups[] = {
	{ "stack", t_stack },           /* first: the process's first calls */
	{ "errors", t_errors }, { "sequence", t_sequence }, { "values", t_values }, { "registers", t_registers },
	{ "control-words", t_control_words }, { "entry", t_entry }, { "states", t_states },
	{ "other-thread", t_other_thread }, { "stops", t_stops }, { "exit", t_exit },
};
int main(int argc, char **argv)
{
	enum { N = sizeof g_groups / sizeof g_groups[0] };
	setvbuf(stdout, NULL, _IOLBF, 0);
	for (int a = 1; a < argc; a++) {
		unsigned i = 0;
		while (i < N && strcmp(argv[a], g_groups[i].name))
			i++;
		if (i == N) {
			printf("[bad] no group %s\n", argv[a]);
			return 2;
		}
	}
	for (unsigned i = 0; i < N; i++) {
		bool on = argc < 2;
		for (int a = 1; a < argc; a++)
			on |= !strcmp(argv[a], g_groups[i].name);
		if (on)
			g_groups[i].fn();
	}
	printf("[fiber] %d expectations, %d wrong\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
