/* SPDX-License-Identifier: MIT */
/*
 * A mounted package used as a title uses it, against the folder it was made from (pkg-mount-test.sh; never in the image).
 * "calls" is for pkg-check too (image-install-test.sh, shell/copy_test.sh).
 *
 *   pkg-try map <file> <source file>          private maps, readable and executable; one written to: only its own copy changes
 *   pkg-try readers <folder> <source> <n> <reads>    n threads, reads of any place and length in any file
 *   pkg-try bad <file> <source file>          4 KiB at a time: "<right> <EIO> <wrong>", counted in pages
 *   pkg-try speed <file> <n> seq|rand         n readers, a part of the file each: MB/s, or reads a second of 4 KiB
 *   pkg-try calls <pid>                       makes that process try system calls, as if its code had been taken over: which of
 *                                             them the kernel did not refuse with EPERM; brk must work
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static struct { char *name; int a, b; uint64_t size; } f[4096];
static unsigned nf;
static size_t skip;
static const char *other;
static int reads, readers, rnd;
static uint64_t length;

static int see(const char *p, const struct stat *st, int kind, struct FTW *w)
{
	(void)w;
	char q[4096];
	if (kind != FTW_F || !st->st_size || nf == 4096)
		return 0;
	snprintf(q, sizeof q, "%s%s", other, p + skip);
	f[nf].name = strdup(p), f[nf].size = (uint64_t)st->st_size;
	f[nf].a = open(p, O_RDONLY), f[nf].b = open(q, O_RDONLY);
	nf += f[nf].a >= 0 && f[nf].b >= 0;
	return 0;
}
static void *reader(void *arg)
{
	unsigned s = (unsigned)(uintptr_t)arg;
	uint8_t *const x = malloc(1 << 20), *const y = malloc(1 << 20);
	for (int i = 0; i < reads; i++) {
		const unsigned k = (unsigned)rand_r(&s) % nf;
		const uint64_t at = (uint64_t)rand_r(&s) % f[k].size;
		const size_t n = 1 + (size_t)rand_r(&s) % (i % 8 ? 9000 : 1 << 20);
		const ssize_t a = pread(f[k].a, x, n, (off_t)at), b = pread(f[k].b, y, n, (off_t)at);
		if (a != b || a <= 0 || memcmp(x, y, (size_t)a)) {
			printf("%s at %llu: %zd %zd %s\n", f[k].name, (unsigned long long)at, a, b, strerror(errno));
			return (void *)1;
		}
	}
	return NULL;
}
/* The process stands in a system call: its instruction is run again with another number, then with its own. Bad arguments
 * where they do not matter, so that a call the filter lets through gives another error, or changes nothing. */
static long call(pid_t p, const struct user_regs_struct *was, long nr, long a, long b, long c, long d)
{
	struct user_regs_struct r = *was;
	int how;
	r.rip -= 2, r.orig_rax = -1ull, r.rax = (unsigned long long)nr;
	r.rdi = (unsigned long long)a, r.rsi = (unsigned long long)b, r.rdx = (unsigned long long)c, r.r10 = (unsigned long long)d;
	r.r8 = -1ull, r.r9 = 0;
	if (ptrace(PTRACE_SETREGS, p, 0, &r))
		return -1000;
	for (int i = 0; i < 2; i++)             /* its entry, its end */
		if (ptrace(PTRACE_SYSCALL, p, 0, 0) || waitpid(p, &how, __WALL) != p || !WIFSTOPPED(how))
			return -1001;
	return ptrace(PTRACE_GETREGS, p, 0, &r) ? -1002 : (long)r.rax;
}
static int calls(pid_t p)
{
	const struct { const char *name; long nr, a, b, c, d; } t[] = {
		{ "open", SYS_open, 0, 0, 0, 0 }, { "openat", SYS_openat, AT_FDCWD, 0, 0, 0 }, { "openat2", SYS_openat2, AT_FDCWD, 0, 0, 0 },
		{ "execve", SYS_execve, 0, 0, 0, 0 }, { "execveat", SYS_execveat, -1, 0, 0, 0 }, { "clone3", SYS_clone3, 0, 0, 0, 0 },
		{ "socket", SYS_socket, -1, 0, 0, 0 }, { "kill", SYS_kill, p, 0, 0, 0 }, { "ptrace", SYS_ptrace, -1, 0, 0, 0 },
		{ "unlinkat", SYS_unlinkat, AT_FDCWD, 0, 0, 0 }, { "memfd_create", SYS_memfd_create, 0, 0, 0, 0 },
		{ "ftruncate", SYS_ftruncate, 100, 0, 0, 0 }, { "ioctl", SYS_ioctl, -1, 0, 0, 0 },
		{ "mmap executable", SYS_mmap, 0, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS },
		{ "mprotect executable", SYS_mprotect, 0, 0, PROT_READ | PROT_EXEC, 0 },
	};
	struct user_regs_struct was;
	int how, bad = 0;
	if (ptrace(PTRACE_SEIZE, p, 0, PTRACE_O_TRACESYSGOOD) || ptrace(PTRACE_INTERRUPT, p, 0, 0) || waitpid(p, &how, __WALL) != p ||
	    ptrace(PTRACE_GETREGS, p, 0, &was) || (ptrace(PTRACE_PEEKTEXT, p, was.rip - 2, 0) & 0xFFFF) != 0x050F)
		return printf("the process cannot be driven: %s\n", strerror(errno)), 1;
	if (call(p, &was, SYS_brk, 0, 0, 0, 0) <= 0)    /* both programs' filters let it through: the driving works */
		bad = printf("brk does not work\n");
	for (unsigned i = 0; i < sizeof t / sizeof *t; i++) {
		const long got = call(p, &was, t[i].nr, t[i].a, t[i].b, t[i].c, t[i].d);
		if (got != -EPERM)
			bad = printf("%s: %ld\n", t[i].name, got);
	}
	was.rip -= 2, was.rax = was.orig_rax;   /* the call it was in, from its start */
	ptrace(PTRACE_SETREGS, p, 0, &was), ptrace(PTRACE_DETACH, p, 0, 0);
	return bad != 0;
}
static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
static void *timed(void *arg)
{
	const unsigned k = (unsigned)(uintptr_t)arg;
	unsigned s = k + 1;
	uint8_t *const b = malloc(1 << 20);
	const uint64_t part = length / (unsigned)readers;
	if (rnd) {
		for (int i = 0; i < reads; i++)
			if (pread(f[0].a, b, 4096, (off_t)((((uint64_t)rand_r(&s) << 20 ^ (uint64_t)rand_r(&s)) % (length / 4096)) * 4096)) != 4096)
				return (void *)1;
		return NULL;
	}
	for (uint64_t at = k * part; at < (k + 1) * part; at += 1 << 20)
		if (pread(f[0].a, b, 1 << 20, (off_t)at) <= 0)
			return (void *)1;
	return NULL;
}

int main(int argc, char **argv)
{
	pthread_t t[64];
	void *r;
	int bad = 0;
	if (argc == 4 && !strcmp(argv[1], "map")) {
		const int a = open(argv[2], O_RDONLY), b = open(argv[3], O_RDONLY);
		struct stat st;
		if (a < 0 || b < 0 || fstat(b, &st))
			return 1;
		const size_t n = (size_t)st.st_size;
		uint8_t *const x = mmap(NULL, n, PROT_READ | PROT_EXEC, MAP_PRIVATE, a, 0), *const y = mmap(NULL, n, PROT_READ, MAP_PRIVATE, b, 0);
		uint8_t *const w = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE, a, 0);
		if (x == MAP_FAILED || y == MAP_FAILED || w == MAP_FAILED || memcmp(x, y, n))
			return 1;
		w[n / 2] ^= 1;
		return x[n / 2] != y[n / 2] || w[n / 2] == y[n / 2] || mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, a, 0) != MAP_FAILED;
	}
	if (argc == 4 && !strcmp(argv[1], "bad")) {
		const int a = open(argv[2], O_RDONLY), b = open(argv[3], O_RDONLY);
		unsigned right = 0, eio = 0, wrong = 0;
		uint8_t x[4096], y[4096];
		for (off_t at = 0;; at += 4096) {
			const ssize_t n = pread(b, y, sizeof y, at), m = pread(a, x, sizeof x, at);
			if (n <= 0)
				break;
			if (m < 0 && errno == EIO)
				eio++;
			else
				m == n && !memcmp(x, y, (size_t)n) ? right++ : wrong++;
		}
		printf("%u %u %u\n", right, eio, wrong);
		return 0;
	}
	if (argc == 6 && !strcmp(argv[1], "readers")) {
		skip = strlen(argv[2]), other = argv[3], readers = atoi(argv[4]), reads = atoi(argv[5]);
		setrlimit(RLIMIT_NOFILE, &(struct rlimit){ 4096, 4096 });       /* every file stays open, twice */
		if (nftw(argv[2], see, 16, FTW_PHYS) || !nf || readers > 64)
			return 1;
		for (int i = 0; i < readers; i++)
			pthread_create(&t[i], NULL, reader, (void *)(uintptr_t)(i + 1));
		for (int i = 0; i < readers; i++)
			pthread_join(t[i], &r), bad |= r != NULL;
		return bad;
	}
	if (argc == 3 && !strcmp(argv[1], "calls"))
		return calls(atoi(argv[2]));
	if (argc == 5 && !strcmp(argv[1], "speed")) {
		struct stat st;
		f[0].a = open(argv[2], O_RDONLY), readers = atoi(argv[3]), rnd = !strcmp(argv[4], "rand"), reads = 2000 / readers;
		if (f[0].a < 0 || fstat(f[0].a, &st) || readers < 1 || readers > 64)
			return 1;
		length = (uint64_t)st.st_size;
		if (rnd)
			posix_fadvise(f[0].a, 0, 0, POSIX_FADV_RANDOM);
		const double from = now();
		for (int i = 0; i < readers; i++)
			pthread_create(&t[i], NULL, timed, (void *)(uintptr_t)i);
		for (int i = 0; i < readers; i++)
			pthread_join(t[i], &r), bad |= r != NULL;
		const double s = now() - from;
		if (bad)
			printf("failed: ");
		rnd ? printf("%.0f reads/s\n", reads * readers / s) : printf("%.0f MB/s\n", (double)length / 1e6 / s);
		return bad;
	}
	return 2;
}
