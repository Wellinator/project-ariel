// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceLibcInternal / libSceLibcInternalExt: the functions the title's libc.prx
 * and executable import from libc's internal libraries, which the shipped libc.prx does not export
 * (tests/loader/README/steps-1-3.md step 3). Written in call order (step 4).
 *
 * - sceLibcHeapGetTraceInfo(info): fills a 32-byte struct {u64 size (must be 32); u32; u32;
 *   u64 *mspace_atomic_id_mask; u64 *mstate_table} with pointers to the heap-tracing state, here
 *   empty (no tracing). AnyPS5 6c1efc7 core/libs/prx/libc/src/HeapDiagnostics.cpp:26-35, 61-69
 *   (offsets 16 / 24 asserted; unknown2 cleared; the table 65 entries); Kyty 4733b7e
 *   source/emulator/src/Libs/LibC.cpp:125-147 (the same struct; a table of 64). Ariel keeps 65.
 */
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_arp.h>
#include <netinet/in.h>
#include <netpacket/packet.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

#include "process.h"

struct heap_trace_info {
	uint64_t size;
	uint32_t unknown1, unknown2;
	uint64_t *mspace_atomic_id_mask;
	uint64_t *mstate_table;
};
_Static_assert(sizeof(struct heap_trace_info) == 32, "AnyPS5 HeapDiagnostics.cpp");
_Static_assert(offsetof(struct heap_trace_info, mspace_atomic_id_mask) == 16, "AnyPS5 HeapDiagnostics.cpp");
_Static_assert(offsetof(struct heap_trace_info, mstate_table) == 24, "AnyPS5 HeapDiagnostics.cpp");

static uint64_t g_mspace_atomic_id_mask;
static uint64_t g_mstate_table[65];

void sceLibcHeapGetTraceInfo(struct heap_trace_info *info)
{
	ARIEL_CALL("%p", (void *)info);
	if (!info || info->size != sizeof *info) {
		printf("[warn] %s: size %llu, expected 32; nothing written\n", __func__,
		       info ? (unsigned long long)info->size : 0ull);
		return;
	}
	info->unknown2 = 0;
	info->mspace_atomic_id_mask = &g_mspace_atomic_id_mask;
	info->mstate_table = g_mstate_table;
}

/*
 * The two diagnostics a real libc.prx (titles A, B, C) reports through libSceLibcInternalExt
 * (research/libkernel-spec/libc-ext.md; NIDs the names hashed):
 * - sceLibcInternalBacktraceForGame(name) (EHsF2i9FXPM): title A's libc.prx calls it four times
 *   (+0x6691, +0x7de6, +0xe89e, +0xef70), each right after printing "[%s] Please use
 *   SCE_LIBC_INIT_MALLOC_MANAGED_SIZE() before ..." with the same argument, the mspace's name at
 *   mspace+0x3b0, and ignores the result. The console prints a backtrace (format not known);
 *   Ariel prints one line with the name and the caller (AnyPS5 6c1efc7
 *   core/libs/prx/libc/src/HeapDiagnostics.cpp:71-74 does the same).
 * - sceLibcInternalHeapErrorReportForGame(mspace, block, error) (al3JzFI9MQ0): title A's libc.prx
 *   calls it when its check of a heap block fails, then traps on purpose. The text is the one a
 *   payload saw on a PS5 13.60 (a third party's report, rank 4; research/clean-room/lot5.md
 *   section 3): the mspace's name, a reason for error 1 only (38 other values gave none), the ids.
 *   The number after the name has one emulator behind it (rank 6). The block is never read, as there.
 *   A null mspace faults on the console; here one [warn] line names it and the call returns, since
 *   the caller traps right after.
 */
int scePthreadGetthreadid(void) __attribute__((weak));
int ariel_getpid(void) __attribute__((weak));

/* where an mspace keeps its name and the number printed after it; the name ends before the number */
#define MSPACE_NAME      0x3B0
#define MSPACE_NUMBER    0x3F4
#define MSPACE_NAME_ROOM (MSPACE_NUMBER - MSPACE_NAME)

/* LIBCI_MUTATION (test builds only, system/Makefile): 0 in every real build. Each value breaks one rule
 * and system/test_libc_internal.c must fail in the check that names it: 1 a reason for every error,
 * 2 the number printed when it is 0, 3 the name not bounded, 4 utime's two times exchanged. */
#ifndef LIBCI_MUTATION
#define LIBCI_MUTATION 0
#endif

void sceLibcInternalBacktraceForGame(const char *name)
{
	ARIEL_CALL("%p", (const void *)name);
	printf("[libc] backtrace of heap \"%s\" requested from %p (no backtrace printed)\n",
	       name ? name : "", __builtin_return_address(0));
}

void sceLibcInternalHeapErrorReportForGame(void *mspace, void *block, uint32_t error)
{
	ARIEL_CALL("%p, %p, %#x", mspace, block, error);
	void *caller = __builtin_return_address(0);
	if (!mspace) {
		printf("[warn] %s: a null mspace (block %p, error %#x, from %p): nothing to report\n", __func__,
		       block, error, caller);
		return;
	}
	const char *name = (const char *)mspace + MSPACE_NAME;
	int room = LIBCI_MUTATION == 3 ? -1 : MSPACE_NAME_ROOM;      /* a negative precision: no bound */
	uint32_t number;
	memcpy(&number, (const char *)mspace + MSPACE_NUMBER, sizeof number);
	char tag[16] = "";
	if (number || LIBCI_MUTATION == 2)
		snprintf(tag, sizeof tag, " (%2u)", number);
	const char *reason = error == 1 || LIBCI_MUTATION == 1 ?
		"[SceLibc] -- Error reason --\n[SceLibc] segment out of range.\n" : "";
	/* one printf, so that another thread's output cannot come between the lines */
	printf("[SceLibc] A heap error is detected.\n"
	       "[SceLibc] -- Mspace Name --\n"
	       "[SceLibc] %.*s%s\n"
	       "%s"
	       "[SceLibc] pid:<0x%x> tid:<0x%x>\n"
	       "[libc] heap error %#x: mspace %p, block %p, reported from %p\n",
	       room, name, tag, reason, ariel_getpid ? (unsigned)ariel_getpid() : 0u,
	       scePthreadGetthreadid ? (unsigned)scePthreadGetthreadid() : 0u, error, mspace, block, caller);
}

/*
 * The standard streams and the linking marker of libSceLibcInternal (title H's executable; the
 * marker also titles A's and C's modules). The PS5's libSceLibcInternal is a system library; in
 * Ariel a second instance of the title's libc.prx serves it (ariel_run.c), and that libc.prx
 * exports the three FILE objects (_Stdin 1TDo-ImqkJc, _Stdout 2sWzhYqFH4E, _Stderr H8AprKeZtNg,
 * 0x1c8 bytes each) but not the pointers to them. So the pointers are Ariel's, aimed by the
 * loader at that instance's objects (ariel_libc_internal_streams), the FILEs its own fprintf and
 * fflush know:
 * - __stdinp / __stdoutp / __stderrp (bgAcsbcEznc, zqJhBxAKfsc, as8Od-tH1BI): FILE *, AnyPS5
 *   6c1efc7 core/libs/prx/libc/src/StandardStreams.cpp:85-87 (__stdoutp = &_Stdout, __stderrp =
 *   &_Stderr; its __stdinp is its own host stream, here _Stdin);
 * - Need_sceLibcInternal (ZT4ODD2Ts9o): int 1, AnyPS5 core/libs/prx/libSceLibcInternal/Export.cpp:990
 *   (the libc.prx's Need_sceLibc, P330P3dFF68, is a 4-byte object too).
 * The NIDs: the names hashed (nid.c), each matching the title's import.
 */
void *ariel_stdinp, *ariel_stdoutp, *ariel_stderrp;
int ariel_Need_sceLibcInternal = 1;

void ariel_libc_internal_streams(void *in, void *out, void *err)
{
	ariel_stdinp = in;
	ariel_stdoutp = out;
	ariel_stderrp = err;
}

/*
 * __srget(fp): FreeBSD's getc() slow path, which H's executable imports from libSceLibcInternal
 * (yDnwZsMnX0Q, the name hashed). AnyPS5 6c1efc7 core/libs/prx/libc/src/StandardStreams.cpp:170
 * answers it with fgetc(fp); Ariel does the same with the fgetc of the libc.prx instance that
 * serves libSceLibcInternal (the loader finds its export, ariel_libc_internal_fgetc), so the FILE
 * is that libc's own. Without that export the run stops naming it.
 */
static int (*g_fgetc)(void *);

void ariel_libc_internal_fgetc(void *fn)
{
	g_fgetc = (int (*)(void *))fn;
}

int ariel_srget(void *fp)
{
	ARIEL_CALL_HOT("%p", fp);
	if (!g_fgetc)
		ariel_stop("__srget: the libc.prx serving libSceLibcInternal exports no fgetc\n");
	return g_fgetc(fp);
}

/* ---- title H's libSceLibcInternal functions (research/libkernel-spec/batch3.md, "Batch 3b") ----
 * Sources, evidence level 3 (read, not copied): AnyPS5 6c1efc7 core/libs/prx/libc/src/ and
 * core/libs/prx/libSceLibcInternal/, the file and line at each function. The names are hashed to
 * the NIDs of H's imports (nid_table.c). errno is the title's (FreeBSD numbers). Paths go through
 * Ariel's libkernel (kernel_file.c), so the title sees its own mounts, never the host's tree. */

#define BSD_ENOENT        2
#define BSD_EBADF         9
#define BSD_ENOMEM        12
#define BSD_EFAULT        14
#define BSD_ENOTDIR       20
#define BSD_EINVAL        22
#define BSD_ENAMETOOLONG  63
#define PATH_MAX_PS5      1024

static void set_errno(int e) { ariel_thread()->errno_bsd = e; }

void *ariel_app_malloc(size_t n);
int ariel_open(const char *path, int flags, int mode);
int ariel_close(int d);
int sceKernelGetdents(int d, char *buf, int nbytes);

/* basename (research/clean-room/libc.md section 10): FreeBSD 11.0's result (basename(3),
 * lib/libc/gen/basename.c, rank 3) in a 1024-byte buffer the call owns, one per thread (rank 6;
 * no __thread in the loader: a pthread key) */
static pthread_key_t g_basename_key;
static pthread_once_t g_basename_once = PTHREAD_ONCE_INIT;
static void basename_key_make(void) { pthread_key_create(&g_basename_key, free); }

char *ariel_basename(const char *path)
{
	ARIEL_CALL("\"%s\"", path ? path : "(null)");
	pthread_once(&g_basename_once, basename_key_make);
	char *out = pthread_getspecific(g_basename_key);
	if (!out) {
		out = malloc(PATH_MAX_PS5);
		if (!out) {
			set_errno(BSD_ENOMEM);
			return NULL;
		}
		pthread_setspecific(g_basename_key, out);
	}
	if (!path || !*path) {
		strcpy(out, ".");
		return out;
	}
	size_t end = strlen(path);
	while (end > 1 && path[end - 1] == '/')
		end--;
	if (end == 1 && path[0] == '/') {
		strcpy(out, "/");
		return out;
	}
	size_t start = end;
	while (start > 0 && path[start - 1] != '/')
		start--;
	size_t len = end - start;
	if (len >= PATH_MAX_PS5) {
		set_errno(BSD_ENAMETOOLONG);
		return NULL;
	}
	memcpy(out, path + start, len);
	out[len] = 0;
	return out;
}

/* memrchr(s, c, n): the last byte equal to (unsigned char)c in the first n, or NULL (AnyPS5
 * Strings.cpp:473) */
void *ariel_memrchr(const void *s, int c, size_t n)
{
	ARIEL_CALL_HOT("%p, %#x, %zu", s, c, n);
	const unsigned char *p = s;
	while (n--)
		if (p[n] == (unsigned char)c)
			return (void *)(p + n);
	return NULL;
}

/* ---- the environment: getenv / setenv / unsetenv (AnyPS5 Environment.cpp:60-104) ----
 * The process starts with an empty environment (the host's is never shown). Each entry is one
 * "name=value" string; a value that does not fit makes a new entry and the old one stays inactive:
 * its memory is kept, as in AnyPS5, for a title still reading what getenv gave it. A null or empty name or
 * one with '=' EINVAL (getenv: NULL, the others: -1); setenv with a null value EINVAL. */
static pthread_mutex_t g_env_lock = PTHREAD_MUTEX_INITIALIZER;
static struct env_entry { char *s; size_t cap; bool active; } *g_env;
static size_t g_env_n, g_env_cap;

static bool env_name_ok(const char *name) { return name && *name && !strchr(name, '='); }

static struct env_entry *env_find(const char *name, bool only_active)
{
	size_t l = strlen(name);
	for (size_t i = g_env_n; i-- > 0;)
		if ((g_env[i].active || !only_active) && !strncmp(g_env[i].s, name, l) && g_env[i].s[l] == '=')
			return &g_env[i];
	return NULL;
}

char *ariel_getenv(const char *name)
{
	ARIEL_CALL("\"%s\"", name ? name : "(null)");
	if (!env_name_ok(name)) {
		set_errno(BSD_EINVAL);
		return NULL;
	}
	pthread_mutex_lock(&g_env_lock);
	struct env_entry *e = env_find(name, true);
	char *v = e ? e->s + strlen(name) + 1 : NULL;
	pthread_mutex_unlock(&g_env_lock);
	return v;
}

int ariel_setenv(const char *name, const char *value, int overwrite)
{
	ARIEL_CALL("\"%s\", \"%s\", %d", name ? name : "(null)", value ? value : "(null)", overwrite);
	if (!env_name_ok(name) || !value) {
		set_errno(BSD_EINVAL);
		return -1;
	}
	size_t nl = strlen(name), vl = strlen(value);
	int r = 0;
	pthread_mutex_lock(&g_env_lock);
	struct env_entry *e = env_find(name, false);
	if (e && e->active && !overwrite)
		goto out;
	if (e && e->cap >= vl) {
		memmove(e->s + nl + 1, value, vl + 1);
		e->active = true;
		goto out;
	}
	if (g_env_n == g_env_cap) {
		size_t cap = g_env_cap ? g_env_cap * 2 : 16;
		struct env_entry *t = realloc(g_env, cap * sizeof *t);
		if (!t) {
			r = -BSD_ENOMEM;
			goto out;
		}
		g_env = t;
		g_env_cap = cap;
		e = NULL;       /* the array moved: find the old entry again below */
	}
	char *s = malloc(nl + vl + 2);
	if (!s) {
		r = -BSD_ENOMEM;
		goto out;
	}
	memcpy(s, name, nl);
	s[nl] = '=';
	memcpy(s + nl + 1, value, vl + 1);
	struct env_entry *old = env_find(name, true);
	if (old)
		old->active = false;
	g_env[g_env_n++] = (struct env_entry){ s, vl, true };
out:
	pthread_mutex_unlock(&g_env_lock);
	if (r) {
		set_errno(-r);
		return -1;
	}
	return 0;
}

int ariel_unsetenv(const char *name)
{
	ARIEL_CALL("\"%s\"", name ? name : "(null)");
	if (!env_name_ok(name)) {
		set_errno(BSD_EINVAL);
		return -1;
	}
	size_t l = strlen(name);
	pthread_mutex_lock(&g_env_lock);
	for (size_t i = 0; i < g_env_n; i++)
		if (!strncmp(g_env[i].s, name, l) && g_env[i].s[l] == '=')
			g_env[i].active = false;
	pthread_mutex_unlock(&g_env_lock);
	return 0;
}

/* gethostname(name, len): AnyPS5 Hostname.cpp:8-17: the host name is "" (an offline console
 * reports none); a null name returns 0 with nothing written; len 0 ENAMETOOLONG */
int ariel_gethostname(char *name, size_t len)
{
	ARIEL_CALL("%p, %zu", (void *)name, len);
	if (!name)
		return 0;
	if (len < 1) {
		set_errno(BSD_ENAMETOOLONG);
		return -1;
	}
	name[0] = 0;
	return 0;
}

/* syslog(priority, format, ...): the message goes to Ariel's log as "[syslog] <priority>: text"
 * (AnyPS5 Syslog.cpp:120-150 formats it and writes it to its log). **Deviation:** "%m" (the errno
 * text) is written as "errno N"; openlog / setlogmask are not imported by any title, so every
 * priority is written. The title's errno is kept. */
void ariel_syslog(int priority, const char *format, ...)
{
	ARIEL_CALL("%#x, \"%s\"", priority, format ? format : "(null)");
	int saved = ariel_thread()->errno_bsd;
	char fmt[1024], msg[2048];
	size_t o = 0;
	for (const char *c = format ? format : ""; *c && o + 16 < sizeof fmt; c++) {
		if (c[0] == '%' && c[1] == 'm') {
			o += (size_t)snprintf(fmt + o, sizeof fmt - o, "errno %d", saved);
			c++;
		} else if (c[0] == '%' && c[1] == '%') {
			fmt[o++] = '%';
			fmt[o++] = '%';
			c++;
		} else {
			fmt[o++] = *c;
		}
	}
	fmt[o] = 0;
	va_list ap;
	va_start(ap, format);
	vsnprintf(msg, sizeof msg, fmt, ap);
	va_end(ap);
	printf("[syslog] %d: %s%s", priority & 7, msg, *msg && msg[strlen(msg) - 1] == '\n' ? "" : "\n");
	ariel_thread()->errno_bsd = saved;
}

/* utime(path, times): utime(3) is utimes(2) in whole seconds, or with null for "now"; the answer and
 * the title's errno are ariel_utimes's (kernel_file.c), which leaves errno alone on success. */
struct ps5_utimbuf { int64_t actime, modtime; };
struct ps5_timeval_u { int64_t tv_sec, tv_usec; };
int ariel_utimes(const char *path, const struct ps5_timeval_u *tv);

int ariel_utime(const char *path, const struct ps5_utimbuf *times)
{
	ARIEL_CALL("\"%s\", %p", path ? path : "(null)", (const void *)times);
	if (!times)
		return ariel_utimes(path, NULL);
	const struct ps5_timeval_u access = { .tv_sec = times->actime }, change = { .tv_sec = times->modtime };
	return ariel_utimes(path, LIBCI_MUTATION == 4 ? (const struct ps5_timeval_u[]){ change, access }
						      : (const struct ps5_timeval_u[]){ access, change });
}

/* ---- directory streams: opendir / readdir / closedir ----
 * AnyPS5 libc/src/Directory.cpp:326-381 (the checks), libc/include/GuestDirectory.hpp:7-15 (the
 * entry: u32 d_fileno, u16 d_reclen, u8 d_type, u8 d_namlen, char d_name[256], 264 bytes, the
 * records sceKernelGetdents writes). A DIR is Ariel's (the title only holds the pointer): the
 * descriptor from Ariel's open(O_DIRECTORY), a buffer of getdents records and the entry readdir
 * returns (valid until the next readdir on that stream). opendir: null EFAULT, empty ENOENT, the
 * open's errno otherwise (ENOTDIR for a file). readdir: null EBADF; at the end NULL with errno
 * unchanged. closedir: null EBADF, -1. */
#define BSD_O_DIRECTORY 0x20000
#define BSD_O_CLOEXEC   0x100000

struct ps5_dirent {
	uint32_t d_fileno;
	uint16_t d_reclen;
	uint8_t d_type, d_namlen;
	char d_name[256];
};
_Static_assert(sizeof(struct ps5_dirent) == 264, "AnyPS5 GuestDirectory.hpp");

struct ariel_dir {
	int fd, pos, len;
	char buf[4096];
	struct ps5_dirent ent;
};

void *ariel_opendir(const char *path)
{
	ARIEL_CALL("\"%s\"", path ? path : "(null)");
	if (!path) {
		set_errno(BSD_EFAULT);
		return NULL;
	}
	if (!*path) {
		set_errno(BSD_ENOENT);
		return NULL;
	}
	struct ariel_dir *d = calloc(1, sizeof *d);
	if (!d) {
		set_errno(BSD_ENOMEM);
		return NULL;
	}
	d->fd = ariel_open(path, BSD_O_DIRECTORY | BSD_O_CLOEXEC, 0);
	if (d->fd < 0) {
		free(d);
		return NULL;    /* errno set by open */
	}
	return d;
}

struct ps5_dirent *ariel_readdir(void *dir)
{
	ARIEL_CALL_HOT("%p", dir);
	struct ariel_dir *d = dir;
	if (!d) {
		set_errno(BSD_EBADF);
		return NULL;
	}
	if (d->pos >= d->len) {
		int r = sceKernelGetdents(d->fd, d->buf, (int)sizeof d->buf);
		if (r < 0) {
			set_errno(r & 0xffff);
			return NULL;
		}
		d->pos = 0;
		d->len = r;
		if (!r)
			return NULL;
	}
	const char *rec = d->buf + d->pos;
	uint16_t rl;
	memcpy(&rl, rec + 4, sizeof rl);
	if (rl < 8 || d->pos + rl > d->len) {   /* not a record getdents writes */
		set_errno(BSD_EINVAL);
		return NULL;
	}
	memset(&d->ent, 0, sizeof d->ent);
	memcpy(&d->ent, rec, rl < sizeof d->ent ? rl : sizeof d->ent);
	d->pos += rl;
	return &d->ent;
}

int ariel_closedir(void *dir)
{
	ARIEL_CALL("%p", dir);
	struct ariel_dir *d = dir;
	if (!d) {
		set_errno(BSD_EBADF);
		return -1;
	}
	int r = ariel_close(d->fd);
	free(d);
	return r;
}

/* ---- realpath(path, resolved): AnyPS5 libc/src/RealPath.cpp:115-249 ----
 * Null EINVAL, empty ENOENT; a relative path starts at "/" (Ariel has no chdir: the process's
 * current folder is the root, as AnyPS5's at start). Each component in turn: "." skipped, ".."
 * drops the last one (not above "/"), the rest appended and checked by Ariel's stat (it must
 * exist: ENOENT; one that is followed by more must be a folder: ENOTDIR); 1024 bytes or more
 * ENAMETOOLONG. A null resolved buffer: 1024 bytes from the title's heap (the title frees it).
 * **Deviation:** links are not expanded; the title's namespace has none (its mounts are folders). */
struct ps5_stat_r {
	uint32_t st_dev, st_ino;
	uint16_t st_mode, st_nlink;
	uint32_t st_uid, st_gid, st_rdev;
	int64_t ts[6];
	int64_t st_size, st_blocks;
	uint32_t st_blksize, st_flags, st_gen;
	int32_t st_lspare;
	int64_t birth[2];
};
_Static_assert(sizeof(struct ps5_stat_r) == 120, "FreeBSD struct stat (kernel_file.c)");
int ariel_stat(const char *path, struct ps5_stat_r *sb);

char *ariel_realpath(const char *path, char *resolved)
{
	ARIEL_CALL("\"%s\", %p", path ? path : "(null)", (void *)resolved);
	if (!path) {
		set_errno(BSD_EINVAL);
		return NULL;
	}
	if (!*path) {
		set_errno(BSD_ENOENT);
		return NULL;
	}
	if (strlen(path) >= PATH_MAX_PS5) {
		set_errno(BSD_ENAMETOOLONG);
		return NULL;
	}
	char out[PATH_MAX_PS5] = "/";
	size_t n = 1;
	for (const char *c = path; *c;) {
		while (*c == '/')
			c++;
		size_t l = strcspn(c, "/");
		if (!l)
			break;
		bool more = false;
		for (const char *t = c + l; *t; t++)
			if (*t != '/') {
				more = true;
				break;
			}
		if (l == 1 && c[0] == '.') {
			c += l;
			continue;
		}
		if (l == 2 && c[0] == '.' && c[1] == '.') {
			while (n > 1 && out[n - 1] != '/')
				n--;
			if (n > 1)
				n--;
			out[n] = 0;
			c += l;
			continue;
		}
		size_t need = n + (n > 1) + l;
		if (need >= PATH_MAX_PS5) {
			set_errno(BSD_ENAMETOOLONG);
			return NULL;
		}
		if (n > 1)
			out[n++] = '/';
		memcpy(out + n, c, l);
		n += l;
		out[n] = 0;
		struct ps5_stat_r sb;
		if (ariel_stat(out, &sb))
			return NULL;    /* errno set by stat */
		if (more && (sb.st_mode & 0170000) != 0040000) {
			set_errno(BSD_ENOTDIR);
			return NULL;
		}
		c += l;
	}
	if (!resolved) {
		resolved = ariel_app_malloc(PATH_MAX_PS5);
		if (!resolved) {
			set_errno(BSD_ENOMEM);
			return NULL;
		}
	}
	memcpy(resolved, out, n + 1);
	return resolved;
}

/* ---- getifaddrs / freeifaddrs (research/clean-room/libc.md section 9) ----
 *
 * The board's own interfaces (the network is real, docs/DECISIONS.md 2026-11-10) in FreeBSD's
 * layouts. Each interface gives its link entry first, then its addresses (FreeBSD
 * lib/libc/net/getifaddrs.c's order, rank 3); interfaces in the order the host names them first,
 * addresses in the host's order. Deviation (recorded in the spec): the board's interface names,
 * not a console's. The whole list is one block of Ariel's host heap, freed by freeifaddrs. */

/* FreeBSD 11.0 (LP64, rank 3): include/ifaddrs.h, netinet/in.h, netinet6/in6.h, net/if_dl.h,
 * net/if.h */
struct bsd_ifaddrs {
	struct bsd_ifaddrs *next;
	char *name;
	uint32_t flags;
	void *addr, *netmask, *dstaddr, *data;
};
struct bsd_sockaddr_in { uint8_t len, family; uint16_t port; uint8_t addr[4]; uint8_t zero[8]; };
struct bsd_sockaddr_in6 { uint8_t len, family; uint16_t port; uint32_t flowinfo; uint8_t addr[16]; uint32_t scope_id; };
struct bsd_sockaddr_dl { uint8_t len, family; uint16_t index; uint8_t type, nlen, alen, slen; char data[46]; };
struct bsd_if_data {
	uint8_t type, physical, addrlen, hdrlen, link_state, vhid;
	uint16_t datalen;
	uint32_t mtu, metric;
	uint64_t baudrate;
	uint64_t ipackets, ierrors, opackets, oerrors, collisions, ibytes, obytes, imcasts, omcasts,
		iqdrops, oqdrops, noproto, hwassist, epoch;
	uint64_t lastchange[2];         /* struct timeval */
};
_Static_assert(sizeof(struct bsd_ifaddrs) == 56 && offsetof(struct bsd_ifaddrs, flags) == 16 &&
	       offsetof(struct bsd_ifaddrs, data) == 48, "FreeBSD struct ifaddrs");
_Static_assert(sizeof(struct bsd_sockaddr_in) == 16 && sizeof(struct bsd_sockaddr_in6) == 28 &&
	       offsetof(struct bsd_sockaddr_in6, scope_id) == 24, "FreeBSD sockaddr_in / sockaddr_in6");
_Static_assert(sizeof(struct bsd_sockaddr_dl) == 54, "FreeBSD sockaddr_dl");
_Static_assert(sizeof(struct bsd_if_data) == 152 && offsetof(struct bsd_if_data, mtu) == 8 &&
	       offsetof(struct bsd_if_data, ipackets) == 24 && offsetof(struct bsd_if_data, oqdrops) == 104 &&
	       offsetof(struct bsd_if_data, lastchange) == 136, "FreeBSD struct if_data");

#define BSD_AF_INET             2       /* FreeBSD sys/sys/socket.h */
#define BSD_AF_LINK             18
#define BSD_AF_INET6            28
#define BSD_IFNAMSIZ            16      /* net/if.h */
#define BSD_IFF_MULTICAST       0x8000
#define BSD_IFT_OTHER           0x01    /* net/if_types.h */
#define BSD_IFT_ETHER           0x06
#define BSD_IFT_PPP             0x17
#define BSD_IFT_LOOP            0x18
#define BSD_LINK_STATE_DOWN     1       /* net/if.h */
#define BSD_LINK_STATE_UP       2
#define BSD_ETHER_HDR_LEN       14      /* net/ethernet.h */
#define LINUX_IFF_LOWER_UP      0x10000 /* Linux include/uapi/linux/if.h: the carrier */

/* the bits with one value on both systems (Linux include/uapi/linux/if.h, FreeBSD net/if.h) */
#define IFF_SHARED (IFF_UP | IFF_BROADCAST | IFF_LOOPBACK | IFF_POINTOPOINT | IFF_RUNNING | IFF_NOARP | \
		    IFF_PROMISC | IFF_ALLMULTI)

int bsd_errno(int linux_errno);

/* test inputs (spec section 11): a host list and a sysfs root in place of the host's */
const struct ifaddrs *ariel_libc_ifaddrs;
const char *ariel_libc_sysfs = "/sys/class/net";

/* the room one entry may take: the entry, its name, then either a sockaddr_dl and an if_data or
 * up to three addresses, every item on 8 bytes */
#define IFA_ROOM (sizeof(struct bsd_ifaddrs) + BSD_IFNAMSIZ + sizeof(struct bsd_if_data) + 56)

static size_t round8(size_t n) { return (n + 7) & ~(size_t)7; }

static void ifa_stop(const char *name, const char *what)
{
	char why[160];
	snprintf(why, sizeof why, "getifaddrs: interface \"%.40s\": %s\n", name, what);
	ariel_stop(why);
}

/* a decimal value from <sysfs>/<name>/<leaf>; false when the file is missing or holds none */
static bool sysfs_value(const char *name, const char *leaf, long long *out)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s/%s", ariel_libc_sysfs, name, leaf);
	FILE *f = fopen(path, "r");
	if (!f)
		return false;
	bool ok = fscanf(f, "%lld", out) == 1;
	fclose(f);
	return ok;
}

static uint64_t sysfs_counter(const char *name, const char *counter)
{
	char leaf[64];
	long long v = 0;
	snprintf(leaf, sizeof leaf, "statistics/%s", counter);
	return sysfs_value(name, leaf, &v) && v > 0 ? (uint64_t)v : 0;
}

static bool ifa_wanted(const struct ifaddrs *h)
{
	if (!h->ifa_name || !h->ifa_addr)
		return false;
	int fam = h->ifa_addr->sa_family;
	return fam == AF_PACKET || fam == AF_INET || fam == AF_INET6;
}

static uint32_t ifa_flags_bsd(unsigned linux_flags)
{
	return (linux_flags & IFF_SHARED) | (linux_flags & IFF_MULTICAST ? BSD_IFF_MULTICAST : 0);
}

/* an AF_INET / AF_INET6 address in FreeBSD's form at 'at'; the bytes used (8-aligned) */
static size_t put_in4(uint8_t *at, uint32_t addr_be)
{
	struct bsd_sockaddr_in *o = (struct bsd_sockaddr_in *)at;
	o->len = sizeof *o;
	o->family = BSD_AF_INET;
	memcpy(o->addr, &addr_be, 4);
	return round8(sizeof *o);
}

static size_t put_inet(uint8_t *at, const struct sockaddr *sa)
{
	if (sa->sa_family == AF_INET)
		return put_in4(at, ((const struct sockaddr_in *)sa)->sin_addr.s_addr);
	const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)sa;
	struct bsd_sockaddr_in6 *o = (struct bsd_sockaddr_in6 *)at;
	o->len = sizeof *o;
	o->family = BSD_AF_INET6;
	memcpy(o->addr, &in6->sin6_addr, 16);
	o->scope_id = in6->sin6_scope_id;
	return round8(sizeof *o);
}

/* the link entry's sockaddr_dl and if_data, from the host's AF_PACKET entry and sysfs */
static void fill_link(struct bsd_ifaddrs *e, uint8_t *at, const struct ifaddrs *h)
{
	const struct sockaddr_ll *ll = (const struct sockaddr_ll *)h->ifa_addr;
	uint8_t type = ll->sll_hatype == ARPHRD_ETHER ? BSD_IFT_ETHER :
		       ll->sll_hatype == ARPHRD_LOOPBACK ? BSD_IFT_LOOP :
		       ll->sll_hatype == ARPHRD_PPP ? BSD_IFT_PPP : BSD_IFT_OTHER;
	/* FreeBSD's loopback has no hardware address; sockaddr_ll holds at most 8 bytes */
	uint8_t alen = type == BSD_IFT_LOOP ? 0 : ll->sll_halen < 8 ? ll->sll_halen : 8;
	size_t nlen = strlen(h->ifa_name);

	struct bsd_sockaddr_dl *dl = (struct bsd_sockaddr_dl *)at;
	/* FreeBSD sys/net/if.c 720-724: 8 + IFNAMSIZ + the address, at least the struct, on 8 bytes */
	size_t dlen = 8 + BSD_IFNAMSIZ + alen;
	if (dlen < sizeof *dl)
		dlen = sizeof *dl;
	dlen = round8(dlen);
	dl->len = (uint8_t)dlen;
	dl->family = BSD_AF_LINK;
	dl->index = (uint16_t)ll->sll_ifindex;
	dl->type = type;
	dl->nlen = (uint8_t)nlen;
	dl->alen = alen;
	memcpy(dl->data, h->ifa_name, nlen);
	memcpy(dl->data + nlen, ll->sll_addr, alen);
	e->addr = dl;

	struct bsd_if_data *d = (struct bsd_if_data *)(at + dlen);
	long long mtu = 0, speed = 0;
	if (!sysfs_value(h->ifa_name, "mtu", &mtu))
		ifa_stop(h->ifa_name, "no MTU in sysfs");
	d->type = type;
	d->addrlen = alen;
	d->hdrlen = type == BSD_IFT_ETHER ? BSD_ETHER_HDR_LEN : 0;
	d->link_state = h->ifa_flags & LINUX_IFF_LOWER_UP ? BSD_LINK_STATE_UP : BSD_LINK_STATE_DOWN;
	d->datalen = sizeof *d;
	d->mtu = (uint32_t)mtu;
	if (sysfs_value(h->ifa_name, "speed", &speed) && speed > 0)
		d->baudrate = (uint64_t)speed * 1000000ull;
	/* Linux Documentation/ABI/testing/sysfs-class-net-statistics; a missing file 0 (spec 12 item 8) */
	const char *name = h->ifa_name;
	d->ipackets = sysfs_counter(name, "rx_packets");
	d->ierrors = sysfs_counter(name, "rx_errors");
	d->opackets = sysfs_counter(name, "tx_packets");
	d->oerrors = sysfs_counter(name, "tx_errors");
	d->collisions = sysfs_counter(name, "collisions");
	d->ibytes = sysfs_counter(name, "rx_bytes");
	d->obytes = sysfs_counter(name, "tx_bytes");
	d->imcasts = sysfs_counter(name, "multicast");
	d->iqdrops = sysfs_counter(name, "rx_dropped");
	d->oqdrops = sysfs_counter(name, "tx_dropped");
	e->data = d;
}

/* an address entry: the address, its mask, and the destination (a point-to-point peer, or for
 * IPv4 on a broadcast interface the host's broadcast, else every host bit of the mask set:
 * FreeBSD sys/netinet/in.c 424-436) */
static void fill_address(struct bsd_ifaddrs *e, uint8_t *at, const struct ifaddrs *h)
{
	int fam = h->ifa_addr->sa_family;
	e->addr = at;
	at += put_inet(at, h->ifa_addr);
	e->netmask = at;
	at += put_inet(at, h->ifa_netmask);
	const struct sockaddr *peer = h->ifa_ifu.ifu_dstaddr;     /* Linux: the peer or the broadcast */
	bool peer_ok = peer && peer->sa_family == fam;
	if (h->ifa_flags & IFF_POINTOPOINT) {
		if (peer_ok) {
			e->dstaddr = at;
			put_inet(at, peer);
		}
	} else if (fam == AF_INET && (h->ifa_flags & IFF_BROADCAST)) {
		e->dstaddr = at;
		if (peer_ok)
			put_inet(at, peer);
		else
			put_in4(at, ((const struct sockaddr_in *)h->ifa_addr)->sin_addr.s_addr |
				    ~((const struct sockaddr_in *)h->ifa_netmask)->sin_addr.s_addr);
	}
}

int ariel_getifaddrs(struct bsd_ifaddrs **list)
{
	ARIEL_CALL("%p", (void *)list);
	if (!list) {
		set_errno(BSD_EFAULT);
		return -1;
	}
	int host_errno = errno;
	struct ifaddrs *mine = NULL;
	const struct ifaddrs *host = ariel_libc_ifaddrs;
	if (!host) {
		if (getifaddrs(&mine)) {
			set_errno(bsd_errno(errno));    /* spec 12 item 10 */
			errno = host_errno;
			return -1;
		}
		host = mine;
	}

	/* the host's entries checked first: the cases Linux cannot produce stop the run */
	size_t count = 0;
	for (const struct ifaddrs *h = host; h; h = h->ifa_next) {
		if (!ifa_wanted(h))
			continue;
		count++;
		if (strlen(h->ifa_name) >= BSD_IFNAMSIZ)
			ifa_stop(h->ifa_name, "a name of 16 bytes or more");
		if (h->ifa_addr->sa_family != AF_PACKET) {
			if (!h->ifa_netmask || h->ifa_netmask->sa_family != h->ifa_addr->sa_family)
				ifa_stop(h->ifa_name, "an address with no netmask");
			continue;
		}
		if ((unsigned)((const struct sockaddr_ll *)h->ifa_addr)->sll_ifindex > 0xFFFF)
			ifa_stop(h->ifa_name, "an interface index past 16 bits");
		for (const struct ifaddrs *o = host; o != h; o = o->ifa_next)
			if (ifa_wanted(o) && o->ifa_addr->sa_family == AF_PACKET && !strcmp(o->ifa_name, h->ifa_name))
				ifa_stop(h->ifa_name, "two link entries");
	}
	*list = NULL;
	if (!count) {
		if (mine)
			freeifaddrs(mine);
		errno = host_errno;
		return 0;
	}
	uint8_t *block = calloc(count, IFA_ROOM);
	if (!block) {
		if (mine)
			freeifaddrs(mine);
		set_errno(BSD_ENOMEM);
		errno = host_errno;
		return -1;
	}

	struct bsd_ifaddrs **tail = list;
	size_t slot = 0;
	for (const struct ifaddrs *first = host; first; first = first->ifa_next) {
		if (!ifa_wanted(first))
			continue;
		bool seen = false;
		for (const struct ifaddrs *o = host; o != first && !seen; o = o->ifa_next)
			seen = ifa_wanted(o) && !strcmp(o->ifa_name, first->ifa_name);
		if (seen)
			continue;
		/* a new interface: its link entry (pass 0), then its addresses (pass 1) */
		for (int pass = 0; pass < 2; pass++)
			for (const struct ifaddrs *h = first; h; h = h->ifa_next) {
				if (!ifa_wanted(h) || strcmp(h->ifa_name, first->ifa_name) ||
				    (h->ifa_addr->sa_family == AF_PACKET) != (pass == 0))
					continue;
				uint8_t *at = block + slot++ * IFA_ROOM;
				struct bsd_ifaddrs *e = (struct bsd_ifaddrs *)at;
				at += sizeof *e;
				e->name = (char *)at;
				strcpy(e->name, h->ifa_name);
				at += BSD_IFNAMSIZ;
				e->flags = ifa_flags_bsd(h->ifa_flags);
				if (pass == 0)
					fill_link(e, at, h);
				else
					fill_address(e, at, h);
				*tail = e;
				tail = &e->next;
			}
	}
	if (mine)
		freeifaddrs(mine);
	errno = host_errno;
	return 0;
}

void ariel_freeifaddrs(struct bsd_ifaddrs *list)
{
	ARIEL_CALL("%p", (void *)list);
	free(list);
}
