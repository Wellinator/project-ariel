// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of batch "libc 2" (libs/libc_stdio.c, research/libkernel-spec/libc2.md):
 * a stub libc.prx's stdio on Ariel's FILE objects (here over host descriptors through stand-ins
 * of Ariel's libkernel calls), FreeBSD's __sFILE fields and getc macro, the printf family's
 * allocating members and sscanf, strerror, time, setjmp / longjmp on FreeBSD's jmp_buf, exit /
 * atexit / _Exit / abort, getprogname, __isthreaded. Two controls: glibc's strerror must fail the
 * console-text check, and glibc's fputc on a read-only stream must leave the title's errno short
 * of EBADF. Run by `make -C system check`. Exit 0 = every expectation held and both controls
 * failed as they must.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(9); }
void ariel_status(const char *msg) { fflush(stdout); fputs(msg, stdout); fflush(stdout); }
const char *ariel_progname = "eboot.bin";

int sceKernelMapNamedFlexibleMemory(void **addr, size_t len, int prot, int flags, const char *name)
{
	(void)prot, (void)flags, (void)name;
	void *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED)
		return (int)0x8002000c;
	*addr = p;
	return 0;
}

/* stand-ins of Ariel's libkernel (kernel_file.c): FreeBSD open flags, the title's errno */
static int fail(void) { ariel_thread()->errno_bsd = errno; return -1; }
int ariel_open(const char *path, int flags, int mode)
{
	int f = (flags & 3) | ((flags & 0x8) ? O_APPEND : 0) | ((flags & 0x200) ? O_CREAT : 0) |
		((flags & 0x400) ? O_TRUNC : 0) | ((flags & 0x800) ? O_EXCL : 0);
	int r = open(path, f, mode);
	return r < 0 ? fail() : r;
}
int ariel_close(int d) { return close(d) ? fail() : 0; }
/* kernel_equeue.c's stand-in: the descriptor a stream close dropped the events of, and whether it
 * was still open then (the reference drops them before the close, FileStream.hpp:300, 479-481) */
static int g_dropped = -1, g_dropped_open;
void ariel_equeue_descriptor_closed(int fd) { g_dropped = fd; g_dropped_open = fcntl(fd, F_GETFD) >= 0; }
int64_t ariel_read(int d, void *b, size_t n) { ssize_t r = read(d, b, n); return r < 0 ? fail() : r; }
int64_t ariel_write(int d, const void *b, size_t n) { ssize_t r = write(d, b, n); return r < 0 ? fail() : r; }
int64_t ariel_lseek(int d, int64_t o, int w) { off_t r = lseek(d, o, w); return r < 0 ? fail() : r; }
int ariel_unlink(const char *p) { return unlink(p) ? fail() : 0; }
int ariel_rmdir(const char *p) { return rmdir(p) ? fail() : 0; }

/* _sigprocmask: records the mask set and writes a known old mask */
static uint32_t g_mask_set[4];
static int g_mask_calls;
int _sigprocmask(int how, const uint32_t *set, uint32_t *old)
{
	g_mask_calls++;
	if (old)
		for (int i = 0; i < 4; i++)
			old[i] = 0x51600000u + (uint32_t)i;
	if (set && how == 3)
		memcpy(g_mask_set, set, sizeof g_mask_set);
	return 0;
}

static void *g_in, *g_out, *g_err;
static int (*g_srget)(void *);
void ariel_libc_internal_streams(void *in, void *out, void *err) { g_in = in, g_out = out, g_err = err; }
void ariel_libc_internal_fgetc(void *fn) { g_srget = (int (*)(void *))fn; }

/* libc_stdio.c */
void ariel_libc_stdio_init(void);
void *ariel_fopen(const char *, const char *);
void *ariel_fdopen(int, const char *);
int ariel_fclose(void *);
void *ariel_freopen(const char *, const char *, void *);
int ariel_remove(const char *);
int ariel_fgetc(void *);
int ariel_getc(void *);
char *ariel_fgets(char *, int, void *);
size_t ariel_fread(void *, size_t, size_t, void *);
int ariel_fputc(int, void *);
int ariel_fputs(const char *, void *);
int ariel_puts(const char *);
size_t ariel_fwrite(const void *, size_t, size_t, void *);
int ariel_fprintf(void *, const char *, ...);
int ariel_printf(const char *, ...);
int ariel_fflush(void *);
int ariel_setvbuf(void *, char *, int, size_t);
int ariel_fseek(void *, long, int);
int ariel_fseeko(void *, int64_t, int);
long ariel_ftell(void *);
int64_t ariel_ftello(void *);
int ariel_feof(void *);
int ariel_ferror(void *);
void ariel_clearerr(void *);
int ariel_fileno(void *);
int ariel_asprintf(char **, const char *, ...);
int ariel_sscanf(const char *, const char *, ...);
int ariel_ungetc(int, void *);                  /* lot hb5 */
void ariel_rewind(void *);
int ariel_vsscanf(const char *, const char *, va_list);
char *ariel_getcwd(char *, size_t);
static int vss(const char *s, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int r = ariel_vsscanf(s, fmt, ap);
	va_end(ap);
	return r;
}
int ariel_fscanf(void *, const char *, ...);   /* lot hb1 */
void ariel_setbuf(void *, char *);
char *ariel_strerror(int);
int ariel_strerror_r(int, char *, size_t);
struct tm *ariel_localtime(const time_t *);
struct tm *ariel_gmtime(const time_t *);
time_t ariel_mktime(struct tm *);
int ariel_setjmp(long jb[12]) __attribute__((returns_twice));
void ariel_longjmp(long jb[12], int v) __attribute__((noreturn));
int ariel_cxa_atexit(void (*)(void *), void *, void *);
int ariel_atexit(void (*)(void));
void ariel_libc_exit(int) __attribute__((noreturn));
void ariel_Exit(int) __attribute__((noreturn));
void ariel_abort(void) __attribute__((noreturn));
void ariel_init_env(void);
const char *ariel_getprogname(void);
extern int ariel_isthreaded;
size_t ariel_malloc_usable_size(const void *);
void ariel_free(void *);

/* FreeBSD's struct __sFILE head and __S flags (include/stdio.h:115-183) */
struct bsd_file { unsigned char *_p; int _r; int _w; short _flags; short _file; };
#define S_RD  0x0004
#define S_WR  0x0008
#define S_RW  0x0010
#define S_EOF 0x0020
#define S_ERR 0x0040
static struct bsd_file *B(void *f) { return f; }
/* FreeBSD include/stdio.h:478 __sgetc, with the title's __srget */
static int bsd_getc(void *fp) { struct bsd_file *p = fp; return --p->_r < 0 ? g_srget(fp) : (int)(*p->_p++); }

static int g_fail;
static void expect(const char *what, long long got, long long want)
{
	bool ok = got == want;
	printf("[%s] %s: %lld (expected %lld)\n", ok ? "ok" : "FAIL", what, got, want);
	g_fail += !ok;
}
static void expect_str(const char *what, const char *got, const char *want)
{
	bool ok = got && !strcmp(got, want);
	printf("[%s] %s: \"%s\" (expected \"%s\")\n", ok ? "ok" : "FAIL", what, got ? got : "(null)", want);
	g_fail += !ok;
}
static int errno_t_(void) { return ariel_thread()->errno_bsd; }

static char g_dir[64];
static char *path_of(const char *name)
{
	static char p[4][128];
	static int k;
	char *s = p[k++ & 3];
	snprintf(s, 128, "%s/%s", g_dir, name);
	return s;
}
static long host_size(const char *p) { struct stat st; return stat(p, &st) ? -1 : (long)st.st_size; }

/* runs fn in a child; its exit status, or 100 + the signal */
static int in_child(void (*fn)(void))
{
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		fn();
		_exit(99);
	}
	int st;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : 100 + WTERMSIG(st);
}

static void child_fscanf_wide(void)
{
	void *f = ariel_fopen(path_of("cfg.txt"), "r");
	uint16_t w[8];
	ariel_fscanf(f, "%7ls", w);
}
static void child_sscanf_wide(void)
{
	uint16_t w[8];
	ariel_sscanf("abc", "%*d%7S", w);
}

static char g_order[16];
static void on_exit_a(void) { strcat(g_order, "A"); }
static void on_exit_b(void *arg) { strcat(g_order, (const char *)arg); }
static void on_exit_report(void *arg)
{
	(void)arg;
	int fd = open(path_of("order"), O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd >= 0) {
		write(fd, g_order, strlen(g_order));
		close(fd);
	}
}
static void child_exit(void)
{
	void *f = ariel_fopen(path_of("exitflush"), "w");
	ariel_fputs("buffered", f);             /* never flushed by the child itself */
	ariel_cxa_atexit(on_exit_report, NULL, NULL);
	ariel_atexit(on_exit_a);
	ariel_cxa_atexit(on_exit_b, "B", NULL);
	ariel_atexit(NULL);
	ariel_libc_exit(7);
}
static void child_Exit(void)
{
	void *f = ariel_fopen(path_of("exitnoflush"), "w");
	ariel_fputs("lost", f);
	ariel_atexit(on_exit_a);
	ariel_Exit(5);
}
/* fix A (research/teardown-freeze.md): the stop's settle, trap.c's, reached by the library through a
 * weak reference; a stand-in that counts its calls in memory shared with the forked children */
static volatile unsigned *g_settled;
void ariel_stop_settle(void)
{
	if (g_settled)
		(*g_settled)++;
}
static void child_bare_exit(void) { _exit(7); }
static void child_abort(void) { ariel_abort(); }
static void child_badfile(void) { char junk[0x1c8] = { 0 }; ariel_fgetc(junk); }
static void child_strerror_null(void) { ariel_strerror_r(2, NULL, 64); }

/* a standard stream left free by a failed freopen (Hc's stdout to /app0, read-only): FreeBSD's
 * answers (fflush.c:75-76, fclose.c:126-129, freopen.c:136-139, __swsetup); exits with the
 * number of the first step that went wrong, 0 if none. In a child: stdout is reopened */
static void child_free_stdout(void)
{
	ariel_thread()->errno_bsd = 0;
	if (ariel_freopen(path_of("no/such/dir/log"), "a", g_out) != NULL)
		_exit(1);
	if (errno_t_() != 2)                            /* the open's ENOENT kept */
		_exit(2);
	if (ariel_fflush(g_out) != 0)
		_exit(3);
	ariel_thread()->errno_bsd = 0;
	if (ariel_fprintf(g_out, "lost %d", 1) != EOF || errno_t_() != 9)
		_exit(4);
	if (ariel_ferror(g_out) != 1)
		_exit(5);
	if (ariel_fputc('x', g_out) != EOF)
		_exit(6);
	ariel_thread()->errno_bsd = 0;
	if (ariel_fclose(g_out) != EOF || errno_t_() != 9)
		_exit(7);
	if (ariel_freopen(path_of("reopened.txt"), "w", g_out) != g_out)
		_exit(8);
	if (ariel_fprintf(g_out, "back") != 4 || ariel_fflush(g_out) != 0 || ariel_ferror(g_out) != 0)
		_exit(9 + 1);           /* 9 is ariel_stop's */
	if (host_size(path_of("reopened.txt")) != 4)
		_exit(11);
	_exit(0);
}

/* control 4: a call with no FreeBSD answer read on a free stream still stops the run */
static void child_free_stdout_seek(void)
{
	ariel_freopen(path_of("no/such/dir/log"), "a", g_out);
	ariel_fseek(g_out, 0, 0);
}

static long g_jb[12];
static volatile int g_jumps;
static __attribute__((noinline)) void jump_deep(int v) { ariel_longjmp(g_jb, v); }

int main(void)
{
	snprintf(g_dir, sizeof g_dir, "/tmp/test_stdio.%d", (int)getpid());
	mkdir(g_dir, 0755);

	/* the FILE layout and the standard streams */
	ariel_libc_stdio_init();
	expect("__stdinp / __stdoutp / __stderrp aimed", g_in && g_out && g_err && g_out != g_err, 1);
	expect("stdout's _file (FreeBSD offset 0x12)", B(g_out)->_file, 1);
	expect("stderr's _file", B(g_err)->_file, 2);
	expect("stdout's _flags has __SWR", (B(g_out)->_flags & S_WR) != 0, 1);
	expect("stdin's _flags has __SRD", (B(g_in)->_flags & S_RD) != 0, 1);
	expect("__isthreaded", ariel_isthreaded, 1);
	expect_str("getprogname", ariel_getprogname(), "eboot.bin");
	ariel_init_env();

	/* write, then read back */
	void *f = ariel_fopen(path_of("a.txt"), "w");
	expect("fopen w", f != NULL, 1);
	expect("fopen w: _flags __SWR", B(f)->_flags & (S_RD | S_WR | S_RW), S_WR);
	expect("fprintf", ariel_fprintf(f, "x=%d %s %.2f\n", 42, "str", 1.5), 14);
	expect("fputs returns 0", ariel_fputs("line2\n", f), 0);
	expect("fputc", ariel_fputc('Z', f), 'Z');
	expect("fwrite", (long long)ariel_fwrite("0123456789", 2, 5, f), 5);
	expect("ftell after writes", ariel_ftell(f), 14 + 6 + 1 + 10);
	expect("fileno is _file", ariel_fileno(f), B(f)->_file);
	expect("buffered: nothing on disk yet", host_size(path_of("a.txt")), 0);
	expect("fflush", ariel_fflush(f), 0);
	expect("flushed: on disk", host_size(path_of("a.txt")), 31);
	expect("fclose", ariel_fclose(f), 0);

	f = ariel_fopen(path_of("a.txt"), "r");
	char line[64];
	expect_str("fgets", ariel_fgets(line, sizeof line, f), "x=42 str 1.50\n");
	expect("fgetc", ariel_fgetc(f), 'l');
	expect("getc", ariel_getc(f), 'i');
	B(f)->_r = 0;
	expect("FreeBSD's getc macro through __srget", bsd_getc(f), 'n');
	expect("__srget put _r back to 0", B(f)->_r, 0);
	char rb[16] = { 0 };
	expect("fread", (long long)ariel_fread(rb, 1, 3, f), 3);
	expect_str("fread bytes", rb, "e2\n");
	expect("fseek SEEK_END -10", ariel_fseek(f, -10, SEEK_END), 0);
	expect("ftello", ariel_ftello(f), 21);
	memset(rb, 0, sizeof rb);
	expect("fread to the end, short", (long long)ariel_fread(rb, 1, 16, f), 10);
	expect("feof", ariel_feof(f), 1);
	expect("FreeBSD's __sfeof sees __SEOF", (B(f)->_flags & S_EOF) != 0, 1);
	ariel_clearerr(f);
	expect("clearerr: __SEOF clear", (B(f)->_flags & S_EOF) != 0, 0);
	expect("feof after clearerr", ariel_feof(f), 0);
	ariel_thread()->errno_bsd = 0;
	expect("fseek bad whence", ariel_fseek(f, 0, 7), -1);
	expect("fseek bad whence: EINVAL", errno_t_(), 22);
	ariel_fseeko(f, 0, SEEK_SET);

	/* lot hb5: ungetc, rewind, vsscanf, getcwd */
	expect("ungetc 'Q'", ariel_ungetc('Q', f), 'Q');
	expect("the pushed-back byte read first", ariel_fgetc(f), 'Q');
	expect("then the file's", ariel_fgetc(f), 'x');
	expect("ungetc EOF", ariel_ungetc(EOF, f), EOF);
	memset(rb, 0, sizeof rb);
	while (ariel_fread(rb, 1, sizeof rb, f) > 0) {
	}
	ariel_thread()->errno_bsd = 77;
	ariel_rewind(f);
	expect("rewind: the errno kept", errno_t_(), 77);
	expect("rewind: end-of-file cleared", ariel_feof(f), 0);
	expect("rewind: at 0", ariel_ftello(f), 0);
	int sa = 0;
	char sw[8] = { 0 };
	expect("vsscanf two items", vss("12 ab", "%d %7s", &sa, sw), 2);
	expect("vsscanf values", sa == 12 && !strcmp(sw, "ab"), 1);
	char cw[8];
	expect_str("getcwd: the root", ariel_getcwd(cw, sizeof cw), "/");
	ariel_thread()->errno_bsd = 0;
	expect("getcwd size 0: NULL, EINVAL", ariel_getcwd(cw, 0) == NULL && errno_t_() == 22, 1);
	expect("getcwd size 1: NULL, ERANGE", ariel_getcwd(cw, 1) == NULL && errno_t_() == 34, 1);
	char *cwh = ariel_getcwd(NULL, 0);
	expect("getcwd null buffer: the title's heap", cwh && !strcmp(cwh, "/"), 1);
	ariel_free(cwh);
	ariel_fseeko(f, 0, SEEK_SET);

	/* a write to a read-only stream: EBADF and __SERR (FreeBSD prepwrite) */
	ariel_thread()->errno_bsd = 0;
	expect("fputc on a read stream", ariel_fputc('q', f), EOF);
	expect("its errno EBADF", errno_t_(), 9);
	expect("its __SERR", (B(f)->_flags & S_ERR) != 0, 1);
	expect("ferror", ariel_ferror(f), 1);
	ariel_clearerr(f);
	expect("ferror after clearerr", ariel_ferror(f), 0);
	ariel_fclose(f);

	/* modes */
	ariel_thread()->errno_bsd = 0;
	expect("fopen bad mode", ariel_fopen(path_of("a.txt"), "q") == NULL, 1);
	expect("bad mode: EINVAL", errno_t_(), 22);
	ariel_thread()->errno_bsd = 0;
	expect("fopen rx refused", ariel_fopen(path_of("a.txt"), "rx") == NULL, 1);
	expect("rx: EINVAL", errno_t_(), 22);
	ariel_thread()->errno_bsd = 0;
	expect("fopen of a missing file", ariel_fopen(path_of("none"), "r") == NULL, 1);
	expect("missing: ENOENT", errno_t_(), 2);
	ariel_thread()->errno_bsd = 0;
	expect("fopen wx of an existing file", ariel_fopen(path_of("a.txt"), "wx") == NULL, 1);
	expect("wx: EEXIST", errno_t_(), 17);
	f = ariel_fopen(path_of("a.txt"), "a");
	expect("fopen a", f != NULL, 1);
	ariel_fputs("END", f);
	ariel_fflush(f);
	expect("append: at the end", host_size(path_of("a.txt")), 34);
	expect("append: ftell", ariel_ftell(f), 34);
	ariel_fclose(f);
	f = ariel_fopen(path_of("a.txt"), "r+b");
	expect("r+b: __SRW", B(f)->_flags & (S_RD | S_WR | S_RW), S_RW);
	ariel_fputs("Y", f);
	ariel_fseek(f, 0, SEEK_SET);
	expect("r+: read back the write", ariel_fgetc(f), 'Y');
	ariel_fclose(f);

	/* setvbuf unbuffered */
	f = ariel_fopen(path_of("nb.txt"), "w");
	expect("setvbuf _IONBF", ariel_setvbuf(f, NULL, _IONBF, 0), 0);
	ariel_fputs("abc", f);
	expect("unbuffered: on disk at once", host_size(path_of("nb.txt")), 3);
	ariel_fclose(f);

	/* fdopen, freopen, remove */
	int fd = ariel_open(path_of("nb.txt"), 0, 0);
	f = ariel_fdopen(fd, "r");
	expect("fdopen: _file", f ? ariel_fileno(f) : -1, fd);
	expect("fdopen: read", ariel_fgetc(f), 'a');
	f = ariel_freopen(path_of("a.txt"), "r", f);
	expect("freopen: same FILE readable", f ? ariel_fgetc(f) : -1, 'Y');
	expect("freopen: the old descriptor closed", fcntl(fd, F_GETFD) < 0 || ariel_fileno(f) == fd, 1);
	ariel_fclose(f);
	expect("remove a file", ariel_remove(path_of("nb.txt")), 0);
	expect("removed", host_size(path_of("nb.txt")), -1);
	mkdir(path_of("sub"), 0755);
	expect("remove a directory", ariel_remove(path_of("sub")), 0);
	ariel_thread()->errno_bsd = 0;
	expect("remove a missing path", ariel_remove(path_of("sub")), -1);
	expect("missing: ENOENT", errno_t_(), 2);

	/* stdout through Ariel's FILE */
	fflush(stdout);
	expect("printf to the title's stdout", ariel_printf("[stdio] printf %d\n", 7), 17);
	expect("puts returns newline", ariel_puts("[stdio] puts"), '\n');
	ariel_fflush(NULL);

	/* asprintf in the title's heap, sscanf by C99 */
	char *s = NULL;
	expect("asprintf", ariel_asprintf(&s, "%s-%04d", "id", 7), 7);
	expect_str("asprintf text", s, "id-0007");
	expect("asprintf: a block of the title's heap", ariel_malloc_usable_size(s) >= 8, 1);
	ariel_free(s);
	float fl = 0;
	int iv = 0;
	char word[16];
	expect("sscanf %a %d %s", ariel_sscanf("1.5 12 xyz", "%a %d %15s", &fl, &iv, word), 3);
	expect("sscanf values", fl == 1.5f && iv == 12 && !strcmp(word, "xyz"), 1);

	/* lot hb1: fscanf on Ariel's FILE, setbuf at FreeBSD's BUFSIZ */
	f = ariel_fopen(path_of("cfg.txt"), "w");
	ariel_fputs("key_up 72\nname doom1\n", f);
	ariel_fclose(f);
	f = ariel_fopen(path_of("cfg.txt"), "r");
	char key[16], val[16];
	int num = 0;
	expect("fscanf %s %d", ariel_fscanf(f, "%15s %d", key, &num), 2);
	expect("fscanf values", !strcmp(key, "key_up") && num == 72, 1);
	expect("fscanf %15s %15[^\\n]", ariel_fscanf(f, "%15s %15[^\n]", key, val), 2);
	expect("fscanf scan set", !strcmp(key, "name") && !strcmp(val, "doom1"), 1);
	expect("fscanf at the end: EOF", ariel_fscanf(f, "%d", &num), EOF);
	expect("fscanf at the end: feof", ariel_feof(f) != 0, 1);
	ariel_fclose(f);
	f = ariel_fopen(path_of("cfg.txt"), "a");
	ariel_thread()->errno_bsd = 0;
	expect("fscanf on a write-only stream: EOF", ariel_fscanf(f, "%d", &num), EOF);
	expect("fscanf on a write-only stream: EBADF", errno_t_(), 9);
	expect("fscanf on a write-only stream: ferror", ariel_ferror(f) != 0, 1);
	ariel_fclose(f);
	expect("fscanf %ls stops the run", in_child(child_fscanf_wide), 9);
	expect("sscanf %S stops the run", in_child(child_sscanf_wide), 9);

	static char sbuf[2048];
	memset(sbuf + 1024, 0x5a, 1024);
	f = ariel_fopen(path_of("sb.txt"), "w");
	ariel_setbuf(f, sbuf);
	char big[1500];
	memset(big, 'b', sizeof big);
	ariel_fwrite("x", 1, 1, f);
	expect("setbuf: buffered (nothing on disk yet)", host_size(path_of("sb.txt")), 0);
	ariel_fwrite(big, 1, sizeof big, f);
	bool tail_kept = true;
	for (int i = 1024; i < 2048; i++)
		tail_kept = tail_kept && sbuf[i] == 0x5a;
	expect("setbuf: nothing written past the 1024 bytes", tail_kept, 1);
	ariel_fclose(f);
	expect("setbuf: every byte on disk", host_size(path_of("sb.txt")), 1501);
	f = ariel_fopen(path_of("sb2.txt"), "w");
	ariel_setbuf(f, NULL);
	ariel_fputs("u", f);
	expect("setbuf NULL: unbuffered", host_size(path_of("sb2.txt")), 1);
	ariel_fclose(f);

	/* strerror: the console's text (research/clean-room/libc.md section 10) */
	expect_str("strerror 2", ariel_strerror(2), "No such file or directory");
	expect_str("strerror 0", ariel_strerror(0), "No error");
	expect_str("strerror 30", ariel_strerror(30), "Read-only filesystem");
	expect_str("strerror 84", ariel_strerror(84), "Value too large to be stored in data type");
	expect_str("strerror 95 (not named)", ariel_strerror(95), "error_code=0x0000005f");
	expect_str("strerror 152 (no text of its own, spec 12 item 1)", ariel_strerror(152), "error_code=0x00000098");
	expect_str("strerror -1", ariel_strerror(-1), "error_code=0xffffffff");
	expect_str("strerror 94 (the last named)", ariel_strerror(94), "Not permitted in capability mode");
	char eb[64];
	ariel_thread()->errno_bsd = 77;
	memset(eb, 0x78, sizeof eb);
	expect("strerror_r under 23 bytes", ariel_strerror_r(2, eb, 22), 34);
	expect("strerror_r under 23 bytes: nothing written", eb[0] == 0x78 && eb[21] == 0x78, 1);
	expect("strerror_r", ariel_strerror_r(2, eb, sizeof eb), 0);
	expect_str("strerror_r text", eb, "No such file or directory");
	expect("strerror_r cut", ariel_strerror_r(84, eb, 23), 0);
	expect_str("strerror_r cut text", eb, "Value too large to be ");
	expect("strerror_r keeps errno", errno_t_(), 77);

	/* time */
	setenv("TZ", "XYZ+3", 1);
	tzset();
	time_t t = 1700000000;  /* 2023-11-14 22:13:20 UTC */
	struct tm *g = ariel_gmtime(&t);
	expect("gmtime hour", g->tm_hour, 22);
	expect_str("gmtime zone (FreeBSD UTC)", g->tm_zone, "UTC");
	struct tm *l = ariel_localtime(&t);
	expect("localtime hour", l->tm_hour, 19);
	expect("localtime gmtoff", l->tm_gmtoff, -10800);
	expect_str("localtime zone", l->tm_zone, "XYZ");
	struct tm lt = *l;
	lt.tm_mday += 31;       /* normalised by mktime */
	expect("mktime", (long long)ariel_mktime(&lt), 1700000000LL + 31 * 86400);
	expect("mktime normalised month", lt.tm_mon, 11);
	char tb[64];
	strftime(tb, sizeof tb, "%Y-%m-%d %H:%M %Z", l);
	expect_str("strftime", tb, "2023-11-14 19:13 XYZ");

	/* setjmp / longjmp on FreeBSD's jmp_buf */
	volatile int kept = 11;
	g_mask_calls = 0;
	int v = ariel_setjmp(g_jb);
	if (v == 0) {
		expect("setjmp saved the mask (words 9-10)", (long long)(uint32_t)g_jb[9], 0x51600000);
		expect("setjmp: return address and rsp", g_jb[0] != 0 && g_jb[2] != 0, 1);
		kept = 12;
		jump_deep(5);
	}
	g_jumps++;
	if (v == 5) {
		expect("longjmp value", v, 5);
		expect("longjmp restored the mask", g_mask_set[0] == 0x51600000u && g_mask_set[3] == 0x51600003u, 1);
		expect("a volatile local after longjmp", kept, 12);
		if (ariel_setjmp(g_jb) == 0)
			jump_deep(0);
		else
			expect("longjmp(0) returns 1", 1, 1);
	}
	expect("_sigprocmask calls (2 setjmp, 2 longjmp)", g_mask_calls, 4);

	g_settled = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_settled == MAP_FAILED)
		g_settled = NULL;
	expect("the settle count's shared page", g_settled != NULL, 1);
	/* exit, _Exit, abort, bad pointers; exit and _Exit settle the GPU queues once (fix A), a bare
	 * _exit (the control) none */
	if (g_settled)
		*g_settled = 0;
	expect("exit: the code", in_child(child_exit), 7);
	expect("exit: settles once", g_settled ? (long long)*g_settled : -1, 1);
	int ofd = open(path_of("order"), O_RDONLY);
	char ord[16] = { 0 };
	if (ofd >= 0) {
		read(ofd, ord, sizeof ord - 1);
		close(ofd);
	}
	expect_str("exit: handlers last first", ord, "BA");
	expect("exit: streams flushed", host_size(path_of("exitflush")), 8);
	if (g_settled)
		*g_settled = 0;
	expect("_Exit: the code", in_child(child_Exit), 5);
	expect("_Exit: settles once", g_settled ? (long long)*g_settled : -1, 1);
	if (g_settled)
		*g_settled = 0;
	expect("control: a bare _exit, the code", in_child(child_bare_exit), 7);
	expect("control: a bare _exit settles nothing", g_settled ? (long long)*g_settled : -1, 0);
	expect("_Exit: nothing flushed", host_size(path_of("exitnoflush")), 0);
	expect("abort stops the run", in_child(child_abort), 9);
	expect("a FILE not Ariel's stops the run", in_child(child_badfile), 9);
	expect("strerror_r with a null buffer stops the run", in_child(child_strerror_null), 9);
	expect("a free stdout after a failed freopen: FreeBSD's answers (0 = every step)",
	       in_child(child_free_stdout), 0);

	/* controls */
	int seen = 0;
	const char *gl = strerror(30);
	if (strcmp(gl, "Read-only filesystem")) {
		printf("[control] glibc's strerror(30) \"%s\": the text check sees it\n", gl);
		seen++;
	} else {
		printf("[control] glibc's strerror(30) passed the console check: NOT SEEN\n");
	}
	FILE *hf = fopen(path_of("a.txt"), "r");
	ariel_thread()->errno_bsd = 0;
	if (hf && fputc('q', hf) == EOF && errno_t_() != 9) {
		printf("[control] glibc's fputc on a read stream: title errno %d, not EBADF: the check sees it\n",
		       errno_t_());
		seen++;
	} else {
		printf("[control] glibc's fputc on a read stream passed: NOT SEEN\n");
	}
	if (hf)
		fclose(hf);
	/* control 3 (lot hb1): glibc's setbuf on its own FILE takes its BUFSIZ (8192) and writes past
	 * a 1024-byte buffer, which the setbuf check sees */
	static char gbuf[2048];
	memset(gbuf + 1024, 0x5a, 1024);
	FILE *gf = fopen(path_of("gsb.txt"), "w");
	if (gf) {
		setbuf(gf, gbuf);
		char gbig[1500];
		memset(gbig, 'b', sizeof gbig);
		fwrite(gbig, 1, sizeof gbig, gf);
		bool gkept = true;
		for (int i = 1024; i < 2048; i++)
			gkept = gkept && gbuf[i] == 0x5a;
		fclose(gf);
		if (!gkept) {
			printf("[control] glibc's setbuf wrote past 1024 bytes: the check sees it\n");
			seen++;
		} else {
			printf("[control] glibc's setbuf kept within 1024 bytes: NOT SEEN\n");
		}
	}

	/* control 4: the free-stdout child would exit 9 had a call stopped the run, as fseek on the
	 * same free stream does */
	int c4 = in_child(child_free_stdout_seek);
	if (c4 == 9) {
		printf("[control] fseek on a free stdout stops the run (exit 9): a stop is seen\n");
		seen++;
	} else {
		printf("[control] fseek on a free stdout exited %d: NOT SEEN\n", c4);
	}

	/* control 5 (lot hb5): the host's getcwd answers the host's folder, not the title's root */
	char hcw[512];
	if (getcwd(hcw, sizeof hcw) && strcmp(hcw, "/") != 0) {
		printf("[control] the host's getcwd gives %s, not \"/\": the check sees it\n", hcw);
		seen++;
	} else {
		printf("[control] the host's getcwd gave \"/\": NOT SEEN\n");
	}

	/* a stream close drops its descriptor's read / write events first (title-e-lot2.md) */
	{
		void *ef = ariel_fopen(path_of("events.txt"), "w");
		int efd = ef ? ariel_fileno(ef) : -1;
		g_dropped = -1;
		expect("events: fclose", ariel_fclose(ef), 0);
		expect("events: fclose dropped its descriptor's events", g_dropped, efd);
		expect("events: before the descriptor closed", g_dropped_open, 1);
		ef = ariel_fopen(path_of("events.txt"), "r");
		efd = ef ? ariel_fileno(ef) : -1;
		g_dropped = -1;
		void *rf = ariel_freopen(path_of("events2.txt"), "w", ef);
		expect("events: freopen with a path", rf != NULL, 1);
		expect("events: freopen dropped the old descriptor's events", g_dropped, efd);
		expect("events: freopen: before the old descriptor closed", g_dropped_open, 1);
		/* control 6: a stream left open drops nothing, so the checks above see a missing call */
		g_dropped = -1;
		ariel_fflush(rf);
		if (g_dropped == -1) {
			printf("[control] a stream left open dropped no events: the check sees a missing call\n");
			seen++;
		} else {
			printf("[control] an fflush dropped events: NOT SEEN\n");
		}
		ariel_fclose(rf);
	}

	char cmd[160];
	snprintf(cmd, sizeof cmd, "rm -rf %s", g_dir);
	if (system(cmd)) {
	}
	printf("[test_stdio] %d failure(s), %d of 6 controls seen\n", g_fail, seen);
	return g_fail || seen != 6 ? 1 : 0;
}
