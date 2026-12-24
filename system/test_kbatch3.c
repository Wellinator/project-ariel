// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of import-coverage batch 3's libkernel calls that need no GPU
 * (research/libkernel-spec/batch3.md): the debug text and notification, the system version, the
 * identity calls, kill and system, getrlimit, sysconf, sysctl and sysctlbyname, sigaction and the
 * signal sets, getcontext / setcontext, _umtx_op's waits and wakes, the barriers and
 * pthread_mutex_timedlock, the dl* names. The file names are in test_files; the memory names need
 * the board's device (the headless runs). Run by `make -C system check`. Exit 0 = every
 * expectation held and the control failed as it must.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/resource.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"
#include "test_no_cancel.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_status(const char *msg) { printf("%s", msg); }
void ariel_stop(const char *why) { printf("[stop] %s", why); _exit(7); }
int ariel_thread_cpu_clock(int tid, clockid_t *out) { (void)tid, (void)out; return -1; }
/* kernel_module.c's loader calls: nothing loads here, nothing is exported */
int ariel_load_runtime(const char *p, size_t a, const void *ap, int *r) { (void)p, (void)a, (void)ap, (void)r; return -1; }
int ariel_app0_path(const char *p, char *o, size_t n) { (void)p, (void)o, (void)n; return -1; }
bool ariel_lib_has_library(const char *l) { return !strcmp(l, "libSceTest"); }
uint64_t ariel_lib_lookup(const char *l, const char *n) { (void)l, (void)n; return 0; }
uint64_t ariel_lib_lookup_nid(const char *n) { return !strcmp(n, "NIDNIDNIDNI") ? 0x1234 : 0; }
uint64_t ariel_module_dlsym(int h, const char *n) { (void)h, (void)n; return 0; }
void ariel_nid(const char *name, char out[ARIEL_NID_BYTES])
{
	snprintf(out, ARIEL_NID_BYTES, "%s", !strcmp(name, "known") ? "NIDNIDNIDNI" : "XXXXXXXXXXX");
}

int sceKernelDebugOutText(int, const char *);
int sceKernelSendNotificationRequest(int, const void *, size_t, int);
struct sw_version { uint64_t size; char string[0x1C]; uint32_t version; };
int sceKernelGetSystemSwVersion(struct sw_version *);
int ariel_getuid(void), ariel_geteuid(void), ariel_getgid(void), ariel_getegid(void), ariel_issetugid(void);
int ariel_getpid(void);
int ariel_kill(int, int);
int ariel_system(const char *);
struct ps5_rlimit { int64_t cur, max; };
int ariel_getrlimit(int, struct ps5_rlimit *);
int64_t ariel_sysconf(int);
int ariel_sysctl(const int *, unsigned, void *, size_t *, const void *, size_t);
int ariel_sysctlbyname(const char *, void *, size_t *, const void *, size_t);
struct ps5_sigaction { uintptr_t handler; int32_t flags; uint32_t mask[4]; };
int ariel_sigaction(int, const struct ps5_sigaction *, struct ps5_sigaction *);
void *ariel_signal(int, void *);
int ariel_sigemptyset(uint32_t *), ariel_sigfillset(uint32_t *), ariel_sigdelset(uint32_t *, int);
int ariel_sigaddset(uint32_t *, int);
struct ps5_stack { void *sp; size_t size; int flags; };
int ariel_sigaltstack(const struct ps5_stack *, struct ps5_stack *);
int ariel_raise(int);
int ariel_getcontext(void *);
int ariel_setcontext(const void *);
int ariel_umtx_op(void *, int, uint64_t, void *, void *);
int ariel_pthread_mutex_init(void **, const void *);
int ariel_pthread_mutex_lock(void **);
int ariel_pthread_mutex_unlock(void **);
struct ps5_timespec { int64_t tv_sec, tv_nsec; };
int ariel_pthread_mutex_timedlock(void **, const struct ps5_timespec *);
int ariel_pthread_barrier_init(void **, const void *, unsigned);
int ariel_pthread_barrier_wait(void **);
int ariel_pthread_barrier_destroy(void **);
void *ariel_dlopen(const char *, int);
void *ariel_dlsym(void *, const char *);
int ariel_dlclose(void *);
char *ariel_dlerror(void);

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

static int err(void) { return ariel_thread()->errno_bsd; }

/* a dl* call in a child: 1 when it stopped the run (ariel_stop exits 7) printing `text` */
enum dl_case { DL_TRACE, DL_NOLOAD, DL_NEXT, DL_SELF, DL_LAZY };
static int dl_stops(enum dl_case c, const char *text)
{
	int fds[2];
	if (pipe(fds))
		return -1;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		close(fds[0]);
		dup2(fds[1], 1);
		if (c == DL_TRACE)
			ariel_dlopen("/system/common/lib/libSceTest.sprx", 2 | 0x200);
		else if (c == DL_NOLOAD)
			ariel_dlopen("/system/common/lib/libSceTest.sprx", 2 | 0x2000);
		else if (c == DL_NEXT)
			ariel_dlsym((void *)(intptr_t)-1, "known");
		else if (c == DL_SELF)
			ariel_dlsym((void *)(intptr_t)-3, "known");
		else
			ariel_dlopen("/system/common/lib/libSceTest.sprx", 1);
		fflush(stdout);
		_exit(0);
	}
	close(fds[1]);
	char out[4096];
	size_t got = 0;
	ssize_t k;
	while (got < sizeof out - 1 && (k = read(fds[0], out + got, sizeof out - 1 - got)) > 0)
		got += (size_t)k;
	out[got] = 0;
	close(fds[0]);
	int st = -1;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) && WEXITSTATUS(st) == 7 && strstr(out, text) != NULL;
}

/* a notification request with the run log's lines it wrote captured in `log` */
static int notify_logged(int device, const void *req, size_t size, int flags, char *log, size_t n)
{
	fflush(stdout);
	int saved = dup(1);
	FILE *f = tmpfile();
	if (saved < 0 || !f) {
		snprintf(log, n, "(no capture)");
		return sceKernelSendNotificationRequest(device, req, size, flags);
	}
	dup2(fileno(f), 1);
	int rc = sceKernelSendNotificationRequest(device, req, size, flags);
	fflush(stdout);
	dup2(saved, 1);
	close(saved);
	rewind(f);
	size_t k = fread(log, 1, n - 1, f);
	log[k] = 0;
	fclose(f);
	return rc;
}

#define S(e) ((int)(0x80020000u | (e)))

/* ---- context: offsets of FreeBSD's ucontext (kernel_context.c) ---- */
#define UC_SIZE 0x370
#define MC 0x10
#define MC_RDI (MC + 0x08)
#define MC_RBX (MC + 0x40)
#define MC_RBP (MC + 0x48)
#define MC_RIP (MC + 0xa0)
#define MC_RSP (MC + 0xb8)
#define MC_LEN (MC + 0xc8)

static uint8_t g_main_uc[UC_SIZE] __attribute__((aligned(16)));
static uint8_t g_side_uc[UC_SIZE] __attribute__((aligned(16)));
static uint8_t g_side_stack[64 << 10] __attribute__((aligned(16)));
static volatile int g_side_ran;
static volatile uint64_t g_side_arg;

static void put64(uint8_t *uc, unsigned off, uint64_t v) { memcpy(uc + off, &v, 8); }
static uint64_t get64(const uint8_t *uc, unsigned off) { uint64_t v; memcpy(&v, uc + off, 8); return v; }

static void side(uint64_t arg)
{
	g_side_arg = arg;
	g_side_ran++;
	ariel_setcontext(g_main_uc);
	printf("[bad] setcontext returned\n");
	_exit(3);
}

int sceCoredumpRegisterCoredumpHandler(uint64_t, size_t, uint64_t);
int sceCoredumpSetUserDataType(int32_t);
int64_t sceCoredumpWriteUserData(const void *, size_t);
int sceCoredumpWriteUserString(uint32_t, const char *, int);
int sceCoredumpUnregisterCoredumpHandler(void);
int sceRazorCpuJobManagerDispatch(const char *, uint16_t, uint16_t, uint16_t, uint16_t, uint64_t, uint64_t);
int sceRazorCpuJobManagerJob(uint16_t, uint16_t, uint16_t, uint16_t);
int sceRazorCpuJobManagerSequence(const char *, uint16_t, uint16_t, uint16_t);
int _sceUlobjmgrRegisterObject(uint64_t, int32_t, uint32_t *);
int _sceUlobjmgrUnregisterObject(uint32_t);

#define UC_LINK    0x330
#define UC_SS_SP   0x338
#define UC_SS_SIZE 0x340
void ariel_makecontext(void *, void (*)(void), int, ...);
static volatile int g_co_ran;
static volatile uint64_t g_co_args[6];
static volatile uintptr_t g_co_frame;

static void co_entry(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f)
{
	g_co_ran++;
	g_co_args[0] = a, g_co_args[1] = b, g_co_args[2] = c;
	g_co_args[3] = d, g_co_args[4] = e, g_co_args[5] = f;
	g_co_frame = (uintptr_t)__builtin_frame_address(0);
}

static void test_context(void)
{
	/* a resume: getcontext returns twice, the second time after setcontext */
	volatile int passes = 0;
	volatile double kept = 1.5;
	expect("getcontext", ariel_getcontext(g_main_uc), 0);
	passes++;
	if (passes == 1) {
		expect("len 0x320", get64(g_main_uc, MC_LEN), 0x320);
		expect("rflags CF clear", get64(g_main_uc, MC + 0xb0) & 1, 0);
		kept = 2.5;
		ariel_setcontext(g_main_uc);
		printf("[bad] setcontext returned\n");
		g_bad++;
	}
	expect("resumed once", passes, 2);
	expect("a stack value seen after the resume", kept == 2.5, 1);

	/* a switch to a fresh stack and back: rip, rsp and rdi from the context */
	passes = 0;
	expect("getcontext main", ariel_getcontext(g_main_uc), 0);
	passes++;
	if (passes == 1) {
		memcpy(g_side_uc, g_main_uc, UC_SIZE);
		uint64_t top = ((uint64_t)(uintptr_t)(g_side_stack + sizeof g_side_stack) & ~15ull) - 8;
		put64(g_side_uc, MC_RIP, (uint64_t)(uintptr_t)side);
		put64(g_side_uc, MC_RSP, top);          /* as after a call: rsp + 8 is 16-aligned */
		put64(g_side_uc, MC_RDI, 0xC0FFEEull);
		ariel_setcontext(g_side_uc);
		g_bad++;
	}
	expect("the side context ran once", g_side_ran, 1);
	expect("its argument came in rdi", g_side_arg, 0xC0FFEE);

	/* checks */
	expect("getcontext null -1", ariel_getcontext(NULL), -1);
	expect("getcontext null EINVAL", err(), 22);
	uint8_t bad[UC_SIZE] __attribute__((aligned(16)));
	memcpy(bad, g_main_uc, UC_SIZE);
	put64(bad, MC_LEN, 0x300);
	expect("setcontext wrong len EINVAL", ariel_setcontext(bad) == -1 && err() == 22, 1);
	expect("setcontext null EINVAL", ariel_setcontext(NULL) == -1 && err() == 22, 1);

	/* makecontext (libSceLibcInternal, batch 3b): six arguments on the new stack, an ABI-aligned
	 * entry, the return resumes uc_link */
	passes = 0;
	expect("getcontext before makecontext", ariel_getcontext(g_main_uc), 0);
	passes++;
	if (passes == 1) {
		memcpy(g_side_uc, g_main_uc, UC_SIZE);
		put64(g_side_uc, UC_LINK, (uint64_t)(uintptr_t)g_main_uc);
		put64(g_side_uc, UC_SS_SP, (uint64_t)(uintptr_t)g_side_stack);
		put64(g_side_uc, UC_SS_SIZE, sizeof g_side_stack);
		ariel_makecontext(g_side_uc, (void (*)(void))co_entry, 6, 11ull, 22ull, 33ull, 44ull, 55ull, 66ull);
		ariel_setcontext(g_side_uc);
		printf("[bad] setcontext of a made context returned\n");
		g_bad++;
	}
	expect("the made context ran once and came back by uc_link", g_co_ran == 1 && passes == 2, 1);
	expect("its six arguments", g_co_args[0] == 11 && g_co_args[1] == 22 && g_co_args[2] == 33 &&
	       g_co_args[3] == 44 && g_co_args[4] == 55 && g_co_args[5] == 66, 1);
	expect("its frame 16-byte aligned (entered as by a call)", g_co_frame & 15, 0);
	expect("it ran on the given stack", g_co_frame > (uintptr_t)g_side_stack &&
	       g_co_frame < (uintptr_t)(g_side_stack + sizeof g_side_stack), 1);
	/* the refusals: argc 7, a small stack, a null stack clear len; a wrong len is left as it is */
	memcpy(g_side_uc, g_main_uc, UC_SIZE);
	put64(g_side_uc, UC_SS_SP, (uint64_t)(uintptr_t)g_side_stack);
	put64(g_side_uc, UC_SS_SIZE, sizeof g_side_stack);
	ariel_makecontext(g_side_uc, (void (*)(void))co_entry, 7);
	expect("makecontext argc 7 clears len", get64(g_side_uc, MC_LEN), 0);
	put64(g_side_uc, MC_LEN, 0x320);
	put64(g_side_uc, UC_SS_SIZE, 2047);
	ariel_makecontext(g_side_uc, (void (*)(void))co_entry, 0);
	expect("makecontext 2047-byte stack clears len", get64(g_side_uc, MC_LEN), 0);
	put64(g_side_uc, MC_LEN, 0x320);
	put64(g_side_uc, UC_SS_SIZE, sizeof g_side_stack);
	put64(g_side_uc, UC_SS_SP, 0);
	ariel_makecontext(g_side_uc, (void (*)(void))co_entry, 0);
	expect("makecontext null stack clears len", get64(g_side_uc, MC_LEN), 0);
	expect("so setcontext refuses it", ariel_setcontext(g_side_uc) == -1 && err() == 22, 1);
	put64(g_side_uc, MC_LEN, 0x300);
	put64(g_side_uc, UC_SS_SP, (uint64_t)(uintptr_t)g_side_stack);
	uint64_t rip_before = get64(g_side_uc, MC_RIP);
	ariel_makecontext(g_side_uc, (void (*)(void))co_entry, 0);
	expect("makecontext wrong len: nothing written", get64(g_side_uc, MC_LEN) == 0x300 &&
	       get64(g_side_uc, MC_RIP) == rip_before, 1);
	/* no uc_link: the process ends with status 0 when the function returns */
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		memcpy(g_side_uc, g_main_uc, UC_SIZE);
		put64(g_side_uc, UC_LINK, 0);
		put64(g_side_uc, UC_SS_SP, (uint64_t)(uintptr_t)g_side_stack);
		put64(g_side_uc, UC_SS_SIZE, sizeof g_side_stack);
		ariel_makecontext(g_side_uc, (void (*)(void))co_entry, 0);
		ariel_setcontext(g_side_uc);
		_exit(5);
	}
	int status = -1;
	waitpid(pid, &status, 0);
	expect("no uc_link: exit status 0", WIFEXITED(status) && WEXITSTATUS(status) == 0, 1);
}

/* ---- makecontext's rules (research/clean-room/lot5.md section 5), also alone: `test_kbatch3 makecontext`
 * ---- Each context is entered in a child, which leaves what it saw in a page both processes share. */
struct made_seen {
	volatile int ran;
	volatile uint64_t arg[6];
	volatile uintptr_t frame;
};
static struct made_seen *g_seen;
static uint8_t g_made_stack[20480 + 16] __attribute__((aligned(16)));
enum { MADE_CAME_BACK = 41, MADE_IN_ENTRY = 42, MADE_NOT_ENTERED = 43 };

static void made_note(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f)
{
	const uint64_t arg[6] = { a, b, c, d, e, f };
	for (int i = 0; i < 6; i++)
		g_seen->arg[i] = arg[i];
	g_seen->frame = (uintptr_t)__builtin_frame_address(0);
	g_seen->ran++;
}

/* for a stack too small for Ariel's own calls: it never returns to them */
static void made_leave(void) { g_seen->ran++; _exit(MADE_IN_ENTRY); }

/* a fresh context on the test's stack, of `size` bytes, to be made */
static void made_prepare(uint8_t *uc, uint64_t size, const void *link)
{
	ariel_getcontext(uc);
	put64(uc, UC_LINK, (uint64_t)(uintptr_t)link);
	put64(uc, UC_SS_SP, (uint64_t)(uintptr_t)g_made_stack);
	put64(uc, UC_SS_SIZE, size);
}

/* enter a context made for `fn` with argc arguments; link: 0 none, 1 back here, 2 one that setcontext
 * refuses. The child's wait status */
static int made_enter(void (*fn)(void), uint64_t size, int argc, int link)
{
	memset(g_seen, 0, sizeof *g_seen);
	memset(g_made_stack, 0xB3, sizeof g_made_stack);        /* an unwritten argument is seen */
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		static uint8_t home[UC_SIZE] __attribute__((aligned(16))), made[UC_SIZE] __attribute__((aligned(16)));
		static uint8_t broken[UC_SIZE] __attribute__((aligned(16)));    /* its length is 0 */
		static volatile int second;
		ariel_getcontext(home);
		if (second)
			_exit(MADE_CAME_BACK);
		second = 1;
		made_prepare(made, size, link == 0 ? NULL : link == 1 ? home : broken);
		ariel_makecontext(made, fn, argc, 0x1111000000000001ull, 0x2222000000000002ull, 0x3333000000000003ull,
				  0x4444000000000004ull, 0x5555000000000005ull, 0x6666000000000006ull);
		ariel_setcontext(made);
		_exit(MADE_NOT_ENTERED);
	}
	int st = -1;
	waitpid(pid, &st, 0);
	return st;
}

static int made_exit(int st) { return WIFEXITED(st) ? WEXITSTATUS(st) : -WTERMSIG(st); }

static void test_makecontext(void)
{
	g_seen = mmap(NULL, sizeof *g_seen, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_seen == MAP_FAILED) {
		expect("makecontext: the shared page", 0, 1);
		return;
	}
	void (*note)(void) = (void (*)(void))made_note;

	/* stacks whose end is aligned and is not; the entry is aligned on each, inside it */
	static const uint64_t k_size[] = { 20480, 20481, 20488, 20495 };
	for (size_t i = 0; i < sizeof k_size / sizeof k_size[0]; i++) {
		int st = made_enter(note, k_size[i], 6, 1);
		expect("makecontext: the link resumes", made_exit(st), MADE_CAME_BACK);
		expect("makecontext: entered once", g_seen->ran, 1);
		expect("makecontext: the entry is 16-byte aligned", g_seen->frame & 15, 0);
		expect("makecontext: on the given stack", g_seen->frame > (uintptr_t)g_made_stack &&
		       g_seen->frame < (uintptr_t)g_made_stack + k_size[i], 1);
	}
	expect("makecontext: arguments one to five", g_seen->arg[0] == 0x1111000000000001ull &&
	       g_seen->arg[1] == 0x2222000000000002ull && g_seen->arg[2] == 0x3333000000000003ull &&
	       g_seen->arg[3] == 0x4444000000000004ull && g_seen->arg[4] == 0x5555000000000005ull, 1);
	expect("makecontext: the sixth argument", (long long)g_seen->arg[5], 0x6666000000000006ll);
	made_enter(note, 20480, 2, 1);
	expect("makecontext: argc 2: two arguments", g_seen->arg[0] == 0x1111000000000001ull &&
	       g_seen->arg[1] == 0x2222000000000002ull, 1);
	expect("makecontext: argc 2: the others 0", (long long)(g_seen->arg[2] | g_seen->arg[3] | g_seen->arg[4] |
	       g_seen->arg[5]), 0);

	expect("makecontext: no link: exit status 0", made_exit(made_enter(note, 20480, 0, 0)), 0);
	expect("makecontext: ... after it ran", g_seen->ran, 1);
	expect("makecontext: a link setcontext refuses: abort", made_exit(made_enter(note, 20480, 0, 2)), -SIGABRT);
	expect("makecontext: a stack of 2048 is enough", made_exit(made_enter(made_leave, 2048, 0, 1)), MADE_IN_ENTRY);

	/* what a made context keeps: the mask, the FPU state and what follows it, the link and the stack */
	static uint8_t before[UC_SIZE] __attribute__((aligned(16))), after[UC_SIZE] __attribute__((aligned(16)));
	made_prepare(before, 20480, before);
	memset(before, 0x5E, 16);
	put64(before, MC_RBX, 0x7B7B7B7B7B7B7B7Bull);
	put64(before, MC_RBP, 0x6D6D6D6D6D6D6D6Dull);
	memcpy(after, before, UC_SIZE);
	ariel_makecontext(after, note, 1, 9ull);
	expect("makecontext: rbp zeroed", (long long)get64(after, MC_RBP), 0);
	expect("makecontext: rbx is the entry's rsp", (long long)get64(after, MC_RBX),
	       (long long)get64(after, MC_RSP));
	expect("makecontext: the signal mask kept", memcmp(after, before, MC), 0);
	expect("makecontext: the FPU state kept", memcmp(after + MC + 0xe0, before + MC + 0xe0, 0x320 - 0xe0), 0);
	expect("makecontext: the link and the stack kept", memcmp(after + UC_LINK, before + UC_LINK, UC_SIZE - UC_LINK), 0);
	expect("makecontext: the length kept on success", (long long)get64(after, MC_LEN), 0x320);

	/* argc below 0: only the length changes, and setcontext then refuses */
	memcpy(after, before, UC_SIZE);
	ariel_makecontext(after, note, -1);
	expect("makecontext: argc -1 clears the length", (long long)get64(after, MC_LEN), 0);
	put64(after, MC_LEN, 0x320);
	expect("makecontext: argc -1 changes nothing else", memcmp(after, before, UC_SIZE), 0);
	ariel_makecontext(NULL, note, 0);               /* a null context: nothing, and no fault */
	munmap(g_seen, sizeof *g_seen);
}

/* a register round trip: rbx as getcontext saved it equals rbx at its return; a context whose
 * saved rbx was changed resumes with exactly the changed value (rbx is read right after the call,
 * before the compiler can reuse it). The control compares the resumed rbx with the unchanged one */
static volatile uint64_t g_rbx_first, g_rbx_saved, g_rbx_resumed;
static void rbx_round_trip(void)
{
	volatile int passes = 0;
	uint64_t rbx;
	ariel_getcontext(g_main_uc);
	__asm__ volatile("mov %%rbx, %0" : "=r"(rbx));
	passes++;
	if (passes == 1) {
		g_rbx_first = rbx;
		g_rbx_saved = get64(g_main_uc, MC_RBX);
		put64(g_main_uc, MC_RBX, g_rbx_saved ^ 0x5A5A);
		ariel_setcontext(g_main_uc);
	}
	g_rbx_resumed = rbx;
}

/* ---- _umtx_op ---- */
static uint32_t g_word;
static volatile int g_waiting;
static void *umtx_waiter(void *a)
{
	(void)a;
	g_waiting = 1;
	int r = ariel_umtx_op(&g_word, 15, 0, NULL, NULL);
	return (void *)(intptr_t)(r == 0 && g_word == 1);
}

static uint32_t g_word2;
static int g_waiting2;
static void *umtx_waiter2(void *a)
{
	(void)a;
	struct { int64_t sec, nsec; } limit = { 2, 0 };
	__atomic_add_fetch(&g_waiting2, 1, __ATOMIC_SEQ_CST);
	int r = ariel_umtx_op(&g_word2, 15, 0, (void *)(uintptr_t)16, &limit);
	return (void *)(intptr_t)(r == 0 ? 0 : err());
}

static void test_umtx(void)
{
	g_word = 7;
	expect("WAIT_UINT on a differing value: 0 at once", ariel_umtx_op(&g_word, 11, 6, NULL, NULL), 0);
	struct { int64_t sec, nsec; } rel = { 0, 20 * 1000000 };
	struct timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	int r = ariel_umtx_op(&g_word, 11, 7, (void *)(uintptr_t)16, &rel);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	long ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000;
	expect("relative 20 ms timeout ETIMEDOUT", r == -1 && err() == 60, 1);
	expect("waited at least 19 ms", ms >= 19, 1);
	/* size 0 with a time: a struct timespec, as FreeBSD's libthr passes it (research/clean-room/
	 * kernel_sync.md 6, decided 2026-12-20) */
	struct { int64_t sec, nsec; } zero = { 0, 0 }, big_rel = { 0, 1 };
	expect("size 0 zero timespec: ETIMEDOUT at once", ariel_umtx_op(&g_word, 15, 7, NULL, &zero) == -1 &&
	       err() == 60, 1);
	expect("zero timeout on a differing value: 0", ariel_umtx_op(&g_word, 15, 6, NULL, &zero), 0);
	/* a u32-of-microseconds reading would see tv_sec's low half (0) and time out at once */
	clock_gettime(CLOCK_MONOTONIC, &t0);
	r = ariel_umtx_op(&g_word, 15, 7, NULL, &rel);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000;
	expect("size 0, timespec 20 ms: ETIMEDOUT after >= 19 ms", r == -1 && err() == 60 && ms >= 19, 1);
	/* an unaligned word is accepted (decided 2026-12-20) */
	static uint8_t raw[16] __attribute__((aligned(8)));
	uint32_t seven = 7;
	memcpy(raw + 1, &seven, 4);
	expect("unaligned WAIT_UINT, differing value: 0", ariel_umtx_op(raw + 1, 11, 6, NULL, NULL), 0);
	expect("unaligned WAIT_UINT, zero timeout: ETIMEDOUT", ariel_umtx_op(raw + 1, 11, 7, NULL, &zero) == -1 &&
	       err() == 60, 1);
	expect("WAIT_UINT with val above 32 bits never matches: 0",
	       ariel_umtx_op(&g_word, 11, 7 | 1ull << 32, (void *)(uintptr_t)16, &big_rel), 0);
	/* struct _umtx_time (24 bytes: flags at 16, clock id at 20); absolute when flags & 1 */
	struct { int64_t sec, nsec; uint32_t flags, clockid; } abs_past = { 1, 0, 1, 4 }, abs_bad = { 1, 0, 1, 99 };
	clock_gettime(CLOCK_MONOTONIC, &t0);
	expect("absolute _umtx_time in the past: ETIMEDOUT",
	       ariel_umtx_op(&g_word, 11, 7, (void *)(uintptr_t)24, &abs_past) == -1 && err() == 60, 1);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000;
	expect("... at once", ms < 10, 1);
	struct { int64_t sec, nsec; uint32_t flags, clockid; } rel24 = { 0, 20 * 1000000, 0, 4 };
	clock_gettime(CLOCK_MONOTONIC, &t0);
	r = ariel_umtx_op(&g_word, 11, 7, (void *)(uintptr_t)24, &rel24);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000;
	expect("relative _umtx_time 20 ms: ETIMEDOUT after >= 19 ms", r == -1 && err() == 60 && ms >= 19, 1);
	expect("absolute, unknown clock id EINVAL", ariel_umtx_op(&g_word, 11, 7, (void *)(uintptr_t)24, &abs_bad) ==
	       -1 && err() == 22, 1);
	struct { int64_t sec, nsec; } negt = { -1, 0 };
	expect("bad timespec before the object: EINVAL, not EFAULT",
	       ariel_umtx_op(NULL, 11, 7, (void *)(uintptr_t)16, &negt) == -1 && err() == 22, 1);
	expect("NWAKE_PRIVATE val 0, null array: 0", ariel_umtx_op(NULL, 21, 0, NULL, NULL), 0);
	expect("NWAKE_PRIVATE val 1, null array: EFAULT", ariel_umtx_op(NULL, 21, 1, NULL, NULL) == -1 && err() == 14, 1);
	void *nobody[2] = { &g_word, NULL };
	expect("NWAKE_PRIVATE on addresses nobody waits on: 0", ariel_umtx_op(nobody, 21, 2, NULL, NULL), 0);
	struct { int64_t sec, nsec; } badt = { 0, 1000000000 };
	expect("unnormalised timespec EINVAL", ariel_umtx_op(&g_word, 11, 7, (void *)(uintptr_t)16, &badt) == -1 &&
	       err() == 22, 1);
	expect("null object EFAULT", ariel_umtx_op(NULL, 11, 0, NULL, NULL) == -1 && err() == 14, 1);
	expect("WAKE null EFAULT", ariel_umtx_op(NULL, 3, 1, NULL, NULL) == -1 && err() == 14, 1);
	expect("WAKE_PRIVATE null 0", ariel_umtx_op(NULL, 16, 1, NULL, NULL), 0);
	expect("op 1 EOPNOTSUPP", ariel_umtx_op(&g_word, 1, 0, NULL, NULL) == -1 && err() == 45, 1);
	expect("op 28 EINVAL (outside the table)", ariel_umtx_op(&g_word, 28, 0, NULL, NULL) == -1 && err() == 22, 1);
	expect("op -1 EINVAL", ariel_umtx_op(&g_word, -1, 0, NULL, NULL) == -1 && err() == 22, 1);
	/* op 27 (the console's, unknown meaning) and an unmodelled FreeBSD op stop the run, naming it
	 * (decided 2026-12-20): a child process, ariel_stop's exit 7 above */
	static const int stop_ops[] = { 27, 5 };
	for (unsigned i = 0; i < sizeof stop_ops / sizeof stop_ops[0]; i++) {
		fflush(stdout);
		pid_t pid = fork();
		if (pid == 0) {
			ariel_umtx_op(&g_word, stop_ops[i], 0, NULL, NULL);
			_exit(0);
		}
		int status = -1;
		waitpid(pid, &status, 0);
		char what[64];
		snprintf(what, sizeof what, "op %d stops the run", stop_ops[i]);
		expect(what, WIFEXITED(status) && WEXITSTATUS(status) == 7, 1);
	}
	uint64_t big = 5;
	expect("64-bit WAIT compares all 64 bits", ariel_umtx_op(&big, 2, 5 | 1ull << 40, NULL, NULL), 0);
	g_word = 0;
	pthread_t t;
	pthread_create(&t, NULL, umtx_waiter, NULL);
	while (!g_waiting)
		usleep(1000);
	usleep(20000);
	__atomic_store_n(&g_word, 1, __ATOMIC_SEQ_CST);
	expect("WAKE_PRIVATE", ariel_umtx_op(&g_word, 16, 1, NULL, NULL), 0);
	void *ok;
	pthread_join(t, &ok);
	expect("the waiter woke and saw the store", (intptr_t)ok, 1);

	/* WAKE with val above INT32_MAX wakes every waiter (decided 2026-12-20): two waiters with a
	 * 2 s limit both return 0 (a truncated count of 0 would wake one, the other times out) */
	g_word2 = 0;
	g_waiting2 = 0;
	pthread_t w1, w2;
	pthread_create(&w1, NULL, umtx_waiter2, NULL);
	pthread_create(&w2, NULL, umtx_waiter2, NULL);
	while (__atomic_load_n(&g_waiting2, __ATOMIC_SEQ_CST) < 2)
		usleep(1000);
	usleep(20000);
	expect("WAKE val 2^32", ariel_umtx_op(&g_word2, 3, 1ull << 32, NULL, NULL), 0);
	void *r1, *r2;
	pthread_join(w1, &r1);
	pthread_join(w2, &r2);
	expect("WAKE above INT32_MAX woke both waiters", (intptr_t)r1 == 0 && (intptr_t)r2 == 0, 1);
}

/* ---- barriers, timed lock ---- */
static void *g_barrier;
static int g_serial;
static void *barrier_thread(void *a)
{
	(void)a;
	if (ariel_pthread_barrier_wait(&g_barrier) == -1)
		__atomic_fetch_add(&g_serial, 1, __ATOMIC_RELAXED);
	return NULL;
}

static void *barrier_lone(void *a)
{
	(void)a;
	return (void *)(intptr_t)ariel_pthread_barrier_wait(&g_barrier);
}

static void *g_mutex;
static volatile int g_locked;
static void *hold_mutex(void *a)
{
	(void)a;
	ariel_pthread_mutex_lock(&g_mutex);
	g_locked = 1;
	while (g_locked != 2)
		usleep(1000);
	ariel_pthread_mutex_unlock(&g_mutex);
	return NULL;
}

static void test_sync(void)
{
	expect("barrier count 0 EINVAL", ariel_pthread_barrier_init(&g_barrier, NULL, 0), 22);
	expect("barrier init", ariel_pthread_barrier_init(&g_barrier, NULL, 3), 0);
	for (int round = 0; round < 2; round++) {
		pthread_t t[3];
		g_serial = 0;
		for (int i = 0; i < 3; i++)
			pthread_create(&t[i], NULL, barrier_thread, NULL);
		for (int i = 0; i < 3; i++)
			pthread_join(t[i], NULL);
		expect("one serial thread per generation", g_serial, 1);
	}
	expect("barrier destroy", ariel_pthread_barrier_destroy(&g_barrier), 0);
	expect("slot cleared", g_barrier == NULL, 1);
	expect("wait on a destroyed slot EINVAL", ariel_pthread_barrier_wait(&g_barrier), 22);
	/* destroy while a thread waits: EBUSY, the barrier unchanged (FreeBSD thr_barrier.c) */
	expect("barrier init 2", ariel_pthread_barrier_init(&g_barrier, NULL, 2), 0);
	pthread_t bw;
	void *bwr = NULL;
	pthread_create(&bw, NULL, barrier_lone, NULL);
	usleep(50000);                  /* inside the wait by now */
	expect("destroy with a thread waiting EBUSY", ariel_pthread_barrier_destroy(&g_barrier), 16);
	expect("  the slot kept", g_barrier != NULL, 1);
	int bme = ariel_pthread_barrier_wait(&g_barrier);
	pthread_join(bw, &bwr);
	expect("  the round still completes: one serial thread per generation", (bme == -1) + ((intptr_t)bwr == -1), 1);
	expect("destroy after the round", ariel_pthread_barrier_destroy(&g_barrier), 0);

	expect("mutex init", ariel_pthread_mutex_init(&g_mutex, NULL), 0);
	struct timespec now;
	clock_gettime(CLOCK_REALTIME, &now);
	struct ps5_timespec past = { now.tv_sec - 1, 0 };
	expect("timedlock a free mutex with a past deadline", ariel_pthread_mutex_timedlock(&g_mutex, &past), 0);
	ariel_pthread_mutex_unlock(&g_mutex);
	pthread_t t;
	pthread_create(&t, NULL, hold_mutex, NULL);
	while (g_locked != 1)
		usleep(1000);
	clock_gettime(CLOCK_REALTIME, &now);
	struct ps5_timespec soon = { now.tv_sec, now.tv_nsec + 30000000 };
	if (soon.tv_nsec >= 1000000000)
		soon.tv_sec++, soon.tv_nsec -= 1000000000;
	expect("timedlock a held mutex ETIMEDOUT", ariel_pthread_mutex_timedlock(&g_mutex, &soon), 60);
	struct ps5_timespec badt = { now.tv_sec, 1000000000 };
	expect("timedlock invalid time EINVAL", ariel_pthread_mutex_timedlock(&g_mutex, &badt), 22);
	g_locked = 2;
	pthread_join(t, NULL);
	expect("timedlock null time is a lock", ariel_pthread_mutex_timedlock(&g_mutex, NULL), 0);
	ariel_pthread_mutex_unlock(&g_mutex);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	/* `test_kbatch3 makecontext`: its rules alone (the MAKECONTEXT_MUTATION builds) */
	test_makecontext();
	if (argc > 1 && !strcmp(argv[1], "makecontext")) {
		printf("[kbatch3] %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}

	/* the register round trip, and its control: the resumed rbx must not be the unchanged one */
	rbx_round_trip();
	expect("getcontext saved rbx as it was", g_rbx_saved, g_rbx_first);
	expect("setcontext loaded the changed rbx", g_rbx_resumed, g_rbx_first ^ 0x5A5A);
	int control_ok = !expect("control (must fail): the resumed rbx is the unchanged one", g_rbx_resumed,
				 g_rbx_first);
	g_bad -= control_ok;

	/* debug text, notification, version */
	expect("DebugOutText", sceKernelDebugOutText(0, "hello from the test\n"), 0);
	expect("DebugOutText channel -1 EINVAL", sceKernelDebugOutText(-1, "x"), S(22));
	expect("DebugOutText null EFAULT", sceKernelDebugOutText(0, NULL), S(14));
	static uint8_t note[3120];
	memset(note, 0, sizeof note);
	strcpy((char *)note + 45, "a notification");
	/* the console's libkernel checks nothing of the request (decision N1-B): every one is accepted,
	 * the text at byte 45 logged, else the request's size */
	char log[512];
	expect("notification", notify_logged(0, note, sizeof note, 0, log, sizeof log), 0);
	expect("  its text logged", strstr(log, "a notification") != NULL, 1);
	/* 100 bytes still hold the text and its NUL (bytes 45-59): the text is logged */
	expect("notification size 100 accepted", notify_logged(0, note, 100, 0, log, sizeof log), 0);
	expect("  its text logged", strstr(log, "a notification") != NULL, 1);
	expect("notification null EFAULT", sceKernelSendNotificationRequest(0, NULL, sizeof note, 0), S(14));
	expect("notification device 1 accepted", sceKernelSendNotificationRequest(1, note, sizeof note, 0), 0);
	note[0] = 3;
	expect("notification type 3 accepted", sceKernelSendNotificationRequest(0, note, sizeof note, 0), 0);
	note[0] = 5;
	expect("notification of 40 bytes accepted", notify_logged(0, note, 40, 0, log, sizeof log), 0);
	expect("  the log names its size, no text", strstr(log, " 40 bytes") && !strstr(log, "a notification"), 1);
	memset(note + 45, 'x', sizeof note - 45);
	expect("notification without a NUL accepted", notify_logged(0, note, sizeof note, 0, log, sizeof log), 0);
	expect("  the log names its size, no text", strstr(log, " 3120 bytes") && !strstr(log, "xxxx"), 1);
	struct sw_version v;
	memset(&v, 0xAA, sizeof v);
	expect("system version", sceKernelGetSystemSwVersion(&v), 0);
	expect("version string", strcmp(v.string, "01.000.000"), 0);
	expect("version number", v.version, 0x01000000);
	expect("system version null 0", sceKernelGetSystemSwVersion(NULL), 0);

	/* identity, kill, system */
	expect("ids 0", ariel_getuid() | ariel_geteuid() | ariel_getgid() | ariel_getegid() | ariel_issetugid(), 0);
	expect("kill self 0", ariel_kill(ariel_getpid(), 0), 0);
	expect("kill other ESRCH", ariel_kill(ariel_getpid() + 1, 0) == -1 && err() == 3, 1);
	expect("kill signal 129 EINVAL", ariel_kill(0, 129) == -1 && err() == 22, 1);
	expect("system(NULL) 1", ariel_system(NULL), 1);
	expect("system(cmd) 127 << 8", ariel_system("ls"), 127 << 8);

	/* getrlimit, sysconf */
	struct ps5_rlimit rl;
	expect("RLIMIT_STACK", ariel_getrlimit(3, &rl) == 0 && rl.cur == 0x200000 && rl.max == 0x200000, 1);
	expect("RLIMIT_NPROC", ariel_getrlimit(7, &rl) == 0 && rl.cur == 1604, 1);
	expect("RLIMIT_CPU infinite", ariel_getrlimit(0, &rl) == 0 && rl.cur == INT64_MAX, 1);
	expect("RLIMIT_NOFILE positive", ariel_getrlimit(8, &rl) == 0 && rl.cur > 0, 1);
	expect("resource 15 EINVAL", ariel_getrlimit(15, &rl) == -1 && err() == 22, 1);
	expect("null limit EFAULT", ariel_getrlimit(3, NULL) == -1 && err() == 14, 1);
	ariel_thread()->errno_bsd = 77;
	expect("_SC_PAGESIZE 16 KiB", ariel_sysconf(47), 16384);
	expect("errno left alone", err(), 77);
	expect("_SC_CLK_TCK 128", ariel_sysconf(3), 128);
	expect("_SC_ARG_MAX", ariel_sysconf(1), 262144);
	expect("table: name 6", ariel_sysconf(6), 1);
	expect("table: name 93", ariel_sysconf(93), 16384);
	expect("_SC_NPROCESSORS_ONLN positive", ariel_sysconf(58) > 0, 1);
	expect("name 27 ENOENT", ariel_sysconf(27) == -1 && err() == 2, 1);
	expect("unknown name EINVAL", ariel_sysconf(9999) == -1 && err() == 22, 1);
	/* the console's values where FreeBSD 11.4's differ (decisions S1 a-h) */
	expect("S1-a COLL_WEIGHTS_MAX 0", ariel_sysconf(13), 0);
	expect("S1-b AIO_LISTIO_MAX 16", ariel_sysconf(42), 16);
	expect("S1-c SEM_NSEMS_MAX 30", ariel_sysconf(49), 30);
	ariel_thread()->errno_bsd = 0;
	expect("S1-d GETGR_R_SIZE_MAX EINVAL", ariel_sysconf(70) == -1 && err() == 22, 1);
	ariel_thread()->errno_bsd = 0;
	expect("S1-d GETPW_R_SIZE_MAX EINVAL", ariel_sysconf(71) == -1 && err() == 22, 1);
	ariel_thread()->errno_bsd = 77;
	expect("S1-e THREAD_PROCESS_SHARED -1", ariel_sysconf(90), -1);
	expect("  errno left alone", err(), 77);
	expect("S1-g ATEXIT_MAX 64", ariel_sysconf(107), 64);
	expect("S1-h CPUSET_SIZE 8", ariel_sysconf(122), 8);
	expect("AIO_PRIO_DELTA_MAX 0 (a value, not EINVAL)", ariel_sysconf(44), 0);
	expect("  errno left alone", err(), 77);
	expect("FILE_LOCKING (69) EINVAL", ariel_sysconf(69) == -1 && err() == 22, 1);
	/* RLIMIT_DATA the console's (R1); RLIMIT_NOFILE the host's soft limit as both (R2), the same
	 * soft limit _SC_OPEN_MAX answers. S2 (-1 with errno unchanged for an infinite soft limit) is
	 * not tested: the host does not let a process make RLIMIT_NOFILE infinite */
	expect("R1 RLIMIT_DATA 32 GiB", ariel_getrlimit(2, &rl) == 0 && rl.cur == 0x800000000 && rl.max == 0x800000000, 1);
	struct rlimit host_nofile, lowered;
	getrlimit(RLIMIT_NOFILE, &host_nofile);
	expect("_SC_STREAM_MAX at most 32767", ariel_sysconf(26),
	       host_nofile.rlim_cur > 32767 ? 32767 : (long long)host_nofile.rlim_cur);
	/* the soft limit lowered below the hard one (a container often has soft = hard), so an answer
	 * taken from the hard limit is seen; restored after */
	lowered = host_nofile;
	lowered.rlim_cur = host_nofile.rlim_max > 1000 ? 1000 : host_nofile.rlim_max - 1;
	expect("  host soft limit lowered below the hard", setrlimit(RLIMIT_NOFILE, &lowered) == 0 &&
	       lowered.rlim_cur < host_nofile.rlim_max, 1);
	expect("R2 RLIMIT_NOFILE soft = hard = the host's soft",
	       ariel_getrlimit(8, &rl) == 0 && rl.cur == (int64_t)lowered.rlim_cur && rl.max == rl.cur, 1);
	expect("_SC_OPEN_MAX = RLIMIT_NOFILE", ariel_sysconf(5), rl.cur);
	expect("_SC_STREAM_MAX = the lowered soft limit", ariel_sysconf(26), rl.cur);
	setrlimit(RLIMIT_NOFILE, &host_nofile);
	expect("_SC_CHILD_MAX = RLIMIT_NPROC", ariel_sysconf(2), 1604);

	/* sysctl, sysctlbyname */
	int mib[4] = { 6, 7 };
	int iv = 0;
	size_t len = sizeof iv;
	expect("hw.pagesize", ariel_sysctl(mib, 2, &iv, &len, NULL, 0) == 0 && iv == 16384 && len == 4, 1);
	expect("hw.pagesize write EPERM", ariel_sysctl(mib, 2, NULL, NULL, &iv, 4) == -1 && err() == 1, 1);
	char s[64];
	len = sizeof s;
	mib[0] = 1, mib[1] = 1;
	expect("kern.ostype", ariel_sysctl(mib, 2, s, &len, NULL, 0) == 0 && !strcmp(s, "FreeBSD") && len == 8, 1);
	len = 0;
	expect("size query", ariel_sysctl(mib, 2, NULL, &len, NULL, 0) == 0 && len == 8, 1);
	len = 3;
	expect("short buffer ENOMEM", ariel_sysctl(mib, 2, s, &len, NULL, 0) == -1 && err() == 12 && len == 3, 1);
	mib[1] = 6;
	expect("1.6 absent ENOENT", ariel_sysctl(mib, 2, s, &len, NULL, 0) == -1 && err() == 2, 1);
	expect("one-level name EINVAL", ariel_sysctl(mib, 1, s, &len, NULL, 0) == -1 && err() == 22, 1);
	mib[0] = 1, mib[1] = 14, mib[2] = 12, mib[3] = -1;
	len = sizeof s;
	expect("kern.proc.pathname", ariel_sysctl(mib, 4, s, &len, NULL, 0) == 0 && !strcmp(s, "/app0/eboot.bin"), 1);
	mib[3] = ariel_getpid() + 1;
	expect("pathname of another pid ESRCH", ariel_sysctl(mib, 4, s, &len, NULL, 0) == -1 && err() == 3, 1);
	mib[0] = 50, mib[1] = 1;
	expect("top-level 50 ENOENT", ariel_sysctl(mib, 2, s, &len, NULL, 0) == -1 && err() == 2, 1);
	len = sizeof iv;
	expect("by name kern.osreldate", ariel_sysctlbyname("kern.osreldate", &iv, &len, NULL, 0) == 0 && iv == 900000, 1);
	len = sizeof iv;
	expect("by name, trailing dot", ariel_sysctlbyname("kern.osreldate.", &iv, &len, NULL, 0), 0);
	expect("by name, a node EINVAL", ariel_sysctlbyname("hw", &iv, &len, NULL, 0) == -1 && err() == 22, 1);
	expect("by name kern.cp_time ENOENT", ariel_sysctlbyname("kern.cp_time", s, &len, NULL, 0) == -1 &&
	       err() == 2, 1);
	expect("by name null EFAULT", ariel_sysctlbyname(NULL, s, &len, NULL, 0) == -1 && err() == 14, 1);

	/* ENOTDIR below every answered leaf, not only kern's (K7) */
	mib[0] = 6, mib[1] = 7, mib[2] = 0;
	len = sizeof iv;
	expect("K7 below hw.pagesize ENOTDIR", ariel_sysctl(mib, 3, &iv, &len, NULL, 0) == -1 && err() == 20, 1);
	mib[0] = 2, mib[1] = 2;
	expect("K7 below vm.loadavg ENOTDIR", ariel_sysctl(mib, 3, s, &len, NULL, 0) == -1 && err() == 20, 1);
	mib[0] = 1, mib[1] = 1;
	expect("below kern.ostype ENOTDIR", ariel_sysctl(mib, 3, s, &len, NULL, 0) == -1 && err() == 20, 1);
	/* a name of MAXPATHLEN bytes ENAMETOOLONG (B1); one byte less is only unknown */
	static char longname[1025];
	memset(longname, 'k', 1024);
	expect("B1 1024-byte name ENAMETOOLONG", ariel_sysctlbyname(longname, s, &len, NULL, 0) == -1 && err() == 63, 1);
	longname[1023] = 0;
	expect("  1023 bytes ENOENT", ariel_sysctlbyname(longname, s, &len, NULL, 0) == -1 && err() == 2, 1);
	/* hw.physmem and hw.realmem absent, by name and by MIB, buffer and length untouched (K6) */
	expect("K6 hw.physmem by name ENOENT", ariel_sysctlbyname("hw.physmem", s, &len, NULL, 0) == -1 && err() == 2, 1);
	expect("K6 hw.realmem by name ENOENT", ariel_sysctlbyname("hw.realmem", s, &len, NULL, 0) == -1 && err() == 2, 1);
	int64_t big = 0x5555;
	len = sizeof big;
	mib[0] = 6, mib[1] = 5;
	expect("K6 hw.physmem by MIB ENOENT", ariel_sysctl(mib, 2, &big, &len, NULL, 0) == -1 && err() == 2, 1);
	mib[1] = 12;
	expect("K6 hw.realmem by MIB ENOENT", ariel_sysctl(mib, 2, &big, &len, NULL, 0) == -1 && err() == 2, 1);
	expect("  buffer and length untouched", big == 0x5555 && len == sizeof big, 1);
	/* kern.proc.pid: only this process's pid, -1 ESRCH; by name (no pid level) EINVAL */
	static uint8_t kp[1100];
	mib[0] = 1, mib[1] = 14, mib[2] = 1, mib[3] = -1;
	len = sizeof kp;
	expect("kern.proc.pid -1 ESRCH", ariel_sysctl(mib, 4, kp, &len, NULL, 0) == -1 && err() == 3, 1);
	expect("kern.proc.pid by name EINVAL", ariel_sysctlbyname("kern.proc.pid", kp, &len, NULL, 0) == -1 && err() == 22, 1);
	expect("kern.proc.pathname by name EINVAL",
	       ariel_sysctlbyname("kern.proc.pathname", s, &len, NULL, 0) == -1 && err() == 22, 1);
	/* the kinfo_proc record (FreeBSD 11.4 sys/sys/user.h, amd64 size 1088) */
	memset(kp, 0xAA, sizeof kp);
	mib[3] = ariel_getpid();
	len = sizeof kp;
	expect("kern.proc.pid self", ariel_sysctl(mib, 4, kp, &len, NULL, 0) == 0 && len == 1088, 1);
	int32_t k32;
	int64_t k64;
	memcpy(&k32, kp + 0, 4);
	expect("  ki_structsize 1088", k32, 1088);
	memcpy(&k32, kp + 72, 4);
	expect("  ki_pid at 72", k32, ariel_getpid());
	memcpy(&k32, kp + 76, 4);
	expect("  ki_ppid at 76", k32, getppid());
	memcpy(&k64, kp + 368, 8);
	expect("  ki_flag 0 (P_TRACED clear)", k64, 0);
	expect("  ki_comm at 447", strcmp((char *)kp + 447, "eboot.bin"), 0);
	expect("  the rest 0", kp[100] | kp[500] | kp[1087], 0);
	expect("  nothing past the record", kp[1088], 0xAA);
	len = 0;
	expect("kern.proc.proc by name, size query: one record",
	       ariel_sysctlbyname("kern.proc.proc", NULL, &len, NULL, 0) == 0 && len == 1088, 1);
	/* vm.loadavg: 24 bytes, fscale 2048 at 16 */
	uint8_t la[32];
	memset(la, 0xAA, sizeof la);
	len = sizeof la;
	mib[0] = 2, mib[1] = 2;
	expect("vm.loadavg size 24", ariel_sysctl(mib, 2, la, &len, NULL, 0) == 0 && len == 24, 1);
	memcpy(&k64, la + 16, 8);
	expect("  fscale 2048", k64, 2048);
	/* kern.arandom: at most 256 bytes a read */
	static uint8_t rnd[300];
	len = sizeof rnd;
	mib[0] = 1, mib[1] = 37;
	expect("kern.arandom capped at 256", ariel_sysctl(mib, 2, rnd, &len, NULL, 0) == 0 && len == 256, 1);
	len = sizeof rnd;
	expect("  size query 256", ariel_sysctl(mib, 2, NULL, &len, NULL, 0) == 0 && len == 256, 1);
	len = 16;
	expect("  16 asked, 16", ariel_sysctl(mib, 2, rnd, &len, NULL, 0) == 0 && len == 16, 1);
	/* kern.version (K1), kern.boottime steady, hw.model 47 characters */
	len = sizeof s;
	expect("kern.version is Ariel's", ariel_sysctlbyname("kern.version", s, &len, NULL, 0) == 0 &&
	       !strncmp(s, "Project Ariel", 13), 1);
	int64_t bt1[2], bt2[2];
	len = sizeof bt1;
	ariel_sysctlbyname("kern.boottime", bt1, &len, NULL, 0);
	len = sizeof bt2;
	expect("kern.boottime 16 bytes, unchanged", ariel_sysctlbyname("kern.boottime", bt2, &len, NULL, 0) == 0 &&
	       len == 16 && bt1[0] == bt2[0] && bt1[1] == bt2[1] && bt1[0] > 0, 1);
	len = sizeof s;
	expect("hw.model 47 characters", ariel_sysctlbyname("hw.model", s, &len, NULL, 0) == 0 && len == 48 &&
	       !strncmp(s, "100-000001020 ", 14), 1);
	len = sizeof iv;
	expect("hw.ncpu = _SC_NPROCESSORS_ONLN", ariel_sysctlbyname("hw.ncpu", &iv, &len, NULL, 0) == 0 &&
	       iv == ariel_sysconf(58), 1);

	/* signals */
	uint32_t set[4];
	expect("sigfillset", ariel_sigfillset(set) == 0 && set[0] == ~0u && set[3] == ~0u, 1);
	expect("sigdelset 33", ariel_sigdelset(set, 33), 0);
	expect("bit 0 of word 1 cleared", set[1], 0xFFFFFFFEu);
	expect("sigdelset 129 EINVAL", ariel_sigdelset(set, 129) == -1 && err() == 22, 1);
	expect("sigemptyset", ariel_sigemptyset(set) == 0 && !set[0] && !set[1] && !set[2] && !set[3], 1);
	expect("sigemptyset null EFAULT", ariel_sigemptyset(NULL) == -1 && err() == 14, 1);
	expect("sigaddset 1", ariel_sigaddset(set, 1), 0);
	expect("sigaddset 128 (FreeBSD's last)", ariel_sigaddset(set, 128), 0);
	expect("bits 0 of word 0 and 31 of word 3", set[0] == 1u && !set[1] && !set[2] && set[3] == 0x80000000u, 1);
	expect("sigaddset 0 EINVAL", ariel_sigaddset(set, 0) == -1 && err() == 22, 1);
	expect("sigaddset 129 EINVAL", ariel_sigaddset(set, 129) == -1 && err() == 22, 1);
	expect("sigaddset null EFAULT", ariel_sigaddset(NULL, 2) == -1 && err() == 14, 1);
	/* sigaltstack (FreeBSD kern_sigaltstack, AnyPS5 Signals.cpp:758): a per-thread record */
	static char alt[4096];
	struct ps5_stack ss, os = { (void *)1, 1, 99 };
	expect("sigaltstack: a thread starts disabled", ariel_sigaltstack(NULL, &os) == 0 && os.flags == 4 &&
	       !os.sp && !os.size, 1);
	ss = (struct ps5_stack){ alt, 2047, 0 };
	expect("sigaltstack: 2047 bytes ENOMEM", ariel_sigaltstack(&ss, NULL) == -1 && err() == 12, 1);
	ss = (struct ps5_stack){ alt, sizeof alt, 1 };
	expect("sigaltstack: flag SS_ONSTACK EINVAL", ariel_sigaltstack(&ss, NULL) == -1 && err() == 22, 1);
	ss = (struct ps5_stack){ alt, 2048, 0 };
	expect("sigaltstack: 2048 taken", ariel_sigaltstack(&ss, &os) == 0 && os.flags == 4, 1);
	ss = (struct ps5_stack){ NULL, 0, 4 };
	expect("sigaltstack: disable, the old one back with flags 0", ariel_sigaltstack(&ss, &os) == 0 &&
	       os.sp == alt && os.size == 2048 && os.flags == 0, 1);
	expect("sigaltstack: disabled keeps the address and size", ariel_sigaltstack(NULL, &os) == 0 &&
	       os.sp == alt && os.size == 2048 && os.flags == 4, 1);
	/* raise (AnyPS5 Signals.cpp:710): 0 and ignored signals answer 0; the rest end the run */
	expect("raise 0", ariel_raise(0), 0);
	expect("raise 129 EINVAL", ariel_raise(129) == -1 && err() == 22, 1);
	expect("raise SIGCHLD 20 (ignored by default) 0", ariel_raise(20), 0);
	expect("raise SIGURG 16 (ignored by default) 0", ariel_raise(16), 0);
	ariel_signal(13, (void *)1);
	expect("raise SIGPIPE under SIG_IGN 0", ariel_raise(13), 0);
	ariel_signal(13, NULL);
	fflush(stdout);
	pid_t rp = fork();
	if (rp == 0) {
		freopen("/dev/null", "w", stdout);
		ariel_raise(6);
		_exit(0);
	}
	int rs = -1;
	waitpid(rp, &rs, 0);
	expect("raise SIGABRT (SIG_DFL) ends the run", WIFEXITED(rs) && WEXITSTATUS(rs) == 7, 1);
	/* control: glibc's raise(SIGABRT) kills the host process by the signal, no report: the check
	 * above refuses it */
	rp = fork();
	if (rp == 0) {
		signal(SIGABRT, SIG_DFL);
		struct rlimit nocore = { 0, 0 };
		setrlimit(RLIMIT_CORE, &nocore);
		raise(SIGABRT);
		_exit(0);
	}
	waitpid(rp, &rs, 0);
	expect("control: glibc's raise(SIGABRT) is not an ended run", WIFEXITED(rs) && WEXITSTATUS(rs) == 7, 0);
	/* control: Linux's sigaltstack forgets the address and size on SS_DISABLE, so a host
	 * stand-in fails the "keeps" check above (run on a thread of its own: the test's stacks) */
	static char halt[65536];
	stack_t hss = { .ss_sp = halt, .ss_size = sizeof halt, .ss_flags = 0 }, hold, hnow;
	sigaltstack(&hss, &hold);
	hss.ss_flags = SS_DISABLE;
	sigaltstack(&hss, NULL);
	sigaltstack(NULL, &hnow);
	expect("control: Linux forgets the disabled stack", hnow.ss_sp == halt && hnow.ss_size == sizeof halt, 0);
	sigaltstack(&hold, NULL);
	/* control: glibc's sigaddset refuses 100 (its 64 signals), so the 128 check sees a stand-in */
	sigset_t hs;
	sigemptyset(&hs);
	expect("control: glibc's sigaddset(100) refused", sigaddset(&hs, 100), -1);
	struct ps5_sigaction a = { 0x1000, 0x40, { 1, 0, 0, 0 } }, o;
	expect("sigaction install", ariel_sigaction(10, &a, &o), 0);
	expect("old was SIG_DFL", o.handler, 0);
	expect("read back", ariel_sigaction(10, NULL, &o) == 0 && o.handler == 0x1000 && o.flags == 0x40 &&
	       o.mask[0] == 1, 1);
	expect("signal() returns sigaction's handler", (long long)(uintptr_t)ariel_signal(10, (void *)0x2000), 0x1000);
	expect("signal() installs SA_RESTART", ariel_sigaction(10, NULL, &o) == 0 && o.flags == 2, 1);
	a.flags = 0x80;
	expect("undefined flag EINVAL", ariel_sigaction(10, &a, NULL) == -1 && err() == 22, 1);
	a.flags = 0;
	expect("SIGKILL with a handler EINVAL", ariel_sigaction(9, &a, NULL) == -1 && err() == 22, 1);
	expect("signal 0 EINVAL", ariel_sigaction(0, NULL, &o) == -1 && err() == 22, 1);

	test_context();
	test_umtx();
	test_sync();

	/* dl* (research/clean-room/kernel_module.md 2.2 to 2.5) */
	expect("dlopen of a module that does not load NULL", ariel_dlopen("/app0/x.prx", 2) == NULL, 1);
	expect("dlopen(\"\") NULL", ariel_dlopen("", 2) == NULL, 1);
	expect("dlerror message", ariel_dlerror() != NULL, 1);
	expect("dlerror cleared", ariel_dlerror() == NULL, 1);
	void *self = ariel_dlopen(NULL, 2);
	expect("dlopen(NULL) a handle", self != NULL, 1);
	expect("dlsym default scope", (long long)(uintptr_t)ariel_dlsym(self, "known"), 0x1234);
	expect("dlsym RTLD_DEFAULT", (long long)(uintptr_t)ariel_dlsym((void *)(intptr_t)-2, "known"), 0x1234);
	expect("dlsym(NULL, ...) is the default scope", (long long)(uintptr_t)ariel_dlsym(NULL, "known"), 0x1234);
	expect("dlsym unknown NULL", ariel_dlsym(self, "unknown") == NULL && ariel_dlerror() != NULL, 1);
	expect("dlsym bad handle NULL", ariel_dlsym((void *)0x1234, "known") == NULL && ariel_dlerror() != NULL, 1);
	void *lib = ariel_dlopen("/system/common/lib/libSceTest.sprx", 1 | 0x100);
	expect("dlopen a system library", lib != NULL, 1);
	expect("dlclose it", ariel_dlclose(lib), 0);
	expect("dlopen a missing system library NULL", ariel_dlopen("/system/common/lib/libSceNone.sprx", 2) == NULL, 1);
	expect("dlclose bad handle -1", ariel_dlclose((void *)0x99), -1);
	expect("dlclose(dlopen(NULL))", ariel_dlclose(self), 0);
	/* the texts: FreeBSD rtld's words where known, Ariel's own otherwise (2.5) */
	const char *m;
	ariel_dlsym((void *)0x1234, "known");
	m = ariel_dlerror();
	expect("dlerror text: unknown handle", m && !strcmp(m, "Invalid shared object handle"), 1);
	ariel_dlclose((void *)0x99);
	m = ariel_dlerror();
	expect("dlerror text: dlclose of an unknown handle", m && !strcmp(m, "Invalid shared object handle"), 1);
	ariel_dlsym(self, "unknown");
	m = ariel_dlerror();
	expect("dlerror text: unknown symbol", m && !strcmp(m, "Undefined symbol"), 1);
	ariel_dlsym(self, "");
	m = ariel_dlerror();
	expect("dlerror text: no symbol name", m && !strcmp(m, "dlsym: no symbol name"), 1);
	ariel_dlopen("", 2);
	m = ariel_dlerror();
	expect("dlerror text: empty path", m && !strcmp(m, "dlopen: empty path"), 1);
	ariel_dlopen("/system/common/lib/libSceNone.sprx", 2);
	m = ariel_dlerror();
	expect("dlerror text: a module that does not load", m && !strcmp(m, "dlopen: cannot load the module"), 1);
	expect("dlsym success leaves dlerror empty", ariel_dlsym(self, "known") != NULL && ariel_dlerror() == NULL, 1);
	/* no mode is refused (FreeBSD release/11.0.0 rtld.c, decision 1 of 2026-12-20) */
	expect("dlopen mode 0 accepted", ariel_dlopen("/system/common/lib/libSceTest.sprx", 0) != NULL, 1);
	expect("dlopen mode 3 accepted", ariel_dlopen("/system/common/lib/libSceTest.sprx", 3) != NULL, 1);
	expect("dlopen an undefined bit (0x4 | 0x10000) accepted",
	       ariel_dlopen("/system/common/lib/libSceTest.sprx", 2 | 0x4 | 0x10000) != NULL, 1);
	expect("dlopen RTLD_NODELETE accepted", ariel_dlopen("/system/common/lib/libSceTest.sprx", 2 | 0x1000) != NULL, 1);
	expect("dlopen(NULL) twice: one handle", ariel_dlopen(NULL, 1) == self, 1);
	/* one module, one handle, counted (POSIX dlopen / dlclose): sceKernelLoadStartModule gives a new
	 * sce handle on every load of a system library, more loads than the 255 slots */
	const char *rc_path = "/system/common/lib/libSceTest.prx";
	void *rc = ariel_dlopen(rc_path, 2);
	int same = rc != NULL;
	for (int i = 1; i < 300; i++)
		same &= ariel_dlopen(rc_path, 2) == rc;
	expect("dlopen of one system library 300 times: one handle", same, 1);
	for (int i = 1; i < 300; i++)
		ariel_dlclose(rc);
	ariel_dlerror();
	ariel_dlsym(rc, "known");   /* the stub library exports nothing: the answer names the symbol */
	m = ariel_dlerror();
	expect("dlclose of 299 of 300 opens: dlsym answers for the module, not an invalid handle",
	       m && !strcmp(m, "Undefined symbol"), 1);
	expect("the last dlclose 0", ariel_dlclose(rc), 0);
	expect("dlclose after the last -1", ariel_dlclose(rc), -1);
	/* the named stops, each in a child */
	expect("dlopen RTLD_TRACE stops by name", dl_stops(DL_TRACE, "[stop] dlopen: RTLD_TRACE is not modelled"), 1);
	expect("dlopen RTLD_NOLOAD stops by name", dl_stops(DL_NOLOAD, "[stop] dlopen: RTLD_NOLOAD is not modelled"), 1);
	expect("dlsym RTLD_NEXT stops by name", dl_stops(DL_NEXT, "[stop] dlsym(RTLD_NEXT, \"known\")"), 1);
	expect("dlsym RTLD_SELF stops by name", dl_stops(DL_SELF, "[stop] dlsym(RTLD_SELF, \"known\")"), 1);
	/* control: a child that does not stop is not counted as a stop */
	expect("control: RTLD_LAZY seen as a stop", dl_stops(DL_LAZY, "[stop]"), 0);

	/* libSceCoredump (title C): the handler recorded, the writes outside a handler */
	expect("coredump unregister with none registered", sceCoredumpUnregisterCoredumpHandler(), (int)0x81180001u);
	expect("coredump register null handler", sceCoredumpRegisterCoredumpHandler(0, 0x4000, 0), (int)0x81180000u);
	expect("coredump register stack 0x3fff", sceCoredumpRegisterCoredumpHandler(0x1000, 0x3fff, 0), (int)0x81180000u);
	expect("coredump register stack 0x20000000", sceCoredumpRegisterCoredumpHandler(0x1000, 0x20000000, 0), (int)0x81180000u);
	expect("coredump register", sceCoredumpRegisterCoredumpHandler(0x1000, 0x4000, 7), 0);
	expect("coredump register again", sceCoredumpRegisterCoredumpHandler(0x2000, 0x4000, 7), (int)0x81180002u);
	/* title E's unregister: the handler forgotten, so another one is taken (a defect that keeps it
	 * is seen by the register after it, 0x81180002) */
	expect("coredump unregister", sceCoredumpUnregisterCoredumpHandler(), 0);
	expect("coredump unregister again", sceCoredumpUnregisterCoredumpHandler(), (int)0x81180001u);
	expect("coredump register after unregister", sceCoredumpRegisterCoredumpHandler(0x2000, 0x4000, 8), 0);
	expect("coredump register after unregister, again", sceCoredumpRegisterCoredumpHandler(0x3000, 0x4000, 9),
	       (int)0x81180002u);
	expect("coredump user data type", sceCoredumpSetUserDataType(3), 0);
	expect("coredump write data outside a handler", sceCoredumpWriteUserData("x", 1), (int)0x81180003u);
	expect("coredump write null data", sceCoredumpWriteUserData(NULL, 1), (int)0x81180000u);
	expect("coredump write data over INT32_MAX", sceCoredumpWriteUserData("x", (size_t)INT32_MAX + 1), (int)0x81180000u);
	expect("coredump write string", sceCoredumpWriteUserString(15, "build 1", 7), 0);
	expect("coredump write string index 16", sceCoredumpWriteUserString(16, "x", 1), (int)0x81180000u);
	expect("coredump write string len 257", sceCoredumpWriteUserString(0, "x", 257), (int)0x81180000u);
	expect("coredump write string null", sceCoredumpWriteUserString(0, NULL, 1), (int)0x81180000u);

	/* the job manager's libSceRazorCpu markers (no profiler: 0) and ulobjmgr (no registry: id 0) */
	expect("razor dispatch", sceRazorCpuJobManagerDispatch("job", 1, 2, 3, 4, 5, 6), 0);
	expect("razor job", sceRazorCpuJobManagerJob(1, 2, 3, 4), 0);
	expect("razor sequence", sceRazorCpuJobManagerSequence("seq", 1, 2, 3), 0);
	uint32_t obj_id = 0xdeadbeef;
	expect("ulobjmgr register object 0", _sceUlobjmgrRegisterObject(0, 1, &obj_id), 22);
	expect("ulobjmgr register kind 0", _sceUlobjmgrRegisterObject(0x1000, 0, &obj_id), 22);
	expect("ulobjmgr register null id", _sceUlobjmgrRegisterObject(0x1000, 1, NULL), 22);
	expect("ulobjmgr register: id untouched on an error", obj_id, 0xdeadbeef);
	expect("ulobjmgr register", _sceUlobjmgrRegisterObject(0x1000, 1, &obj_id), 0);
	expect("ulobjmgr register: id 0", obj_id, 0);
	expect("ulobjmgr unregister 0x3fff", _sceUlobjmgrUnregisterObject(0x3fff), 0);
	expect("ulobjmgr unregister 0x4000", _sceUlobjmgrUnregisterObject(0x4000), 22);

	printf("[kbatch3] %d expectations, %d wrong; control %s\n", g_checks, g_bad,
	       control_ok ? "failed as it must" : "DID NOT FAIL");
	return g_bad || !control_ok ? 1 : 0;
}
