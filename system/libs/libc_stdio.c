// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceLibcInternal for a title whose libc.prx is a stub (sdk/PROPOSAL-libc-internal.md,
 * option A, approved 2026-11-09), batch "libc 2": stdio on Ariel's FILE objects, the printf family,
 * strerror, time, setjmp / longjmp, exit / atexit / abort, _init_env, getprogname, __isthreaded.
 * Spec: research/libkernel-spec/libc2.md. The loader binds these rows only for a stub libc.prx
 * (libc_core.c, batch "libc 1", has the heap and the thin functions).
 *
 * Sources: FreeBSD 11.0 (release/11.0.0): include/stdio.h:115-183 (struct __sFILE, the __S flags),
 * :478-519 (the getc / feof / ferror / clearerr / fileno macros, taken only when __isthreaded is
 * 0), lib/libc/stdio/flags.c (__sflags), lib/libc/stdio/remove.c, sys/x86/include/setjmp.h:37
 * (_JBLEN 12), lib/libc/amd64/gen/setjmp.S (setjmp / __longjmp), contrib/tzcode/stdtime/
 * localtime.c:107 (gmtime's zone "UTC"). AnyPS5 6c1efc7 (level 3, read, not copied):
 * core/libs/prx/libc/src/StandardStreams.cpp:88 (__isthreaded 1), libc/src/Process.cpp:157-262 (exit, _Exit, abort, atexit),
 * libc/src/LocaleSupport.cpp:1283 (_init_env), libSceLibcInternal/Export.cpp:992 (getprogname).
 *
 * The FILE: the PS5's size (0x1c8, H's libc.prx _Stdout), FreeBSD's __sFILE members where FreeBSD
 * puts them (_p, _r, _w, _flags, _file: the ones its macros read), and behind them Ariel's own:
 * a glibc stream made by fopencookie over the title's descriptor (Ariel's libkernel, kernel_file.c,
 * so the title sees its mounts), which does the buffering, the conversions and the locking. _r
 * stays 0 so FreeBSD's inline getc always takes __srget; _flags carries __SEOF / __SERR / the
 * access bits after every call, so FreeBSD's feof / ferror / clearerr / fileno macros read true
 * values even with __isthreaded 0.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "process.h"

#define BSD_EBADF       9
#define BSD_ENOMEM      12
#define BSD_EINVAL      22
#define BSD_ERANGE      34
#define BSD_EAGAIN      35
#define BSD_EOVERFLOW   84

/* FreeBSD include/stdio.h:167-183 */
#define S_RD            0x0004
#define S_WR            0x0008
#define S_RW            0x0010
#define S_EOF           0x0020
#define S_ERR           0x0040

/* FreeBSD sys/fcntl.h, the numbers Ariel's open takes (kernel_file.c F_*) */
#define BO_RDONLY       0x0
#define BO_WRONLY       0x1
#define BO_RDWR         0x2
#define BO_APPEND       0x8
#define BO_CREAT        0x200
#define BO_TRUNC        0x400
#define BO_EXCL         0x800

int ariel_open(const char *path, int flags, int mode);
int ariel_close(int d);
int64_t ariel_read(int d, void *buf, size_t n);
int64_t ariel_write(int d, const void *buf, size_t n);
int64_t ariel_lseek(int d, int64_t off, int whence);
int ariel_unlink(const char *path);
int ariel_rmdir(const char *path);
void *ariel_heap_malloc(size_t n);
void ariel_free(void *ptr);
void ariel_status(const char *msg);
int _sigprocmask(int how, const uint32_t *set, uint32_t *old);
extern const char *ariel_progname;

static void set_errno(int e) { ariel_thread()->errno_bsd = e; }

/* glibc's own errno (not the cookie's: those save and restore it) in FreeBSD's numbers */
static int bsd_of_host(int e)
{
	switch (e) {
	case EOVERFLOW: return BSD_EOVERFLOW;
	case EAGAIN: return BSD_EAGAIN;
	default: return e <= 34 ? e : BSD_EINVAL;      /* 1..34 are the same numbers on both */
	}
}

/* ---- the FILE ---- */

#define FILE_MAGIC      0x41726965f11e0001ull
/* a standard stream left free by fclose or a failed freopen: FreeBSD's __sF entries are static
 * and a free one (_flags 0) is still a FILE the calls answer for (fflush.c:75-76 0; fclose.c:126-129
 * EBADF; freopen.c:136-139 reopens it; reads and writes EBADF through __srefill / __swsetup) */
#define FILE_FREE       0x41726965f11e0002ull

struct afile {
	/* FreeBSD's struct __sFILE head (include/stdio.h:116-120), at its offsets */
	unsigned char *_p;
	int _r;
	int _w;
	short _flags;
	short _file;
	unsigned char bsd_rest[0x138 - 0x14];   /* the rest of __sFILE (0x138 bytes on amd64), unused */
	/* Ariel's */
	uint64_t magic;
	FILE *g;                /* the glibc stream over the descriptor */
	struct afile *next;     /* the open list (exit and fflush(NULL) flush it) */
	int on_heap;
	unsigned char pad[0x1c8 - 0x154];
};
_Static_assert(offsetof(struct afile, _flags) == 0x10 && offsetof(struct afile, _file) == 0x12,
	       "FreeBSD __sFILE head");
_Static_assert(sizeof(struct afile) == 0x1c8, "the PS5's FILE size (H's libc.prx _Stdout)");

static struct afile g_std[3];
static struct afile *g_open;
static pthread_mutex_t g_open_lock = PTHREAD_MUTEX_INITIALIZER;

/* the cookie functions keep glibc's errno as glibc left it: the title's errno is set by Ariel's
 * libkernel call itself */
static ssize_t ck_read(void *c, char *buf, size_t n)
{
	int e = errno;
	int64_t r = ariel_read(((struct afile *)c)->_file, buf, n);
	errno = e;
	return r < 0 ? -1 : (ssize_t)r;
}

static ssize_t ck_write(void *c, const char *buf, size_t n)
{
	int e = errno;
	int64_t r = ariel_write(((struct afile *)c)->_file, buf, n);
	errno = e;
	return r < 0 ? -1 : (ssize_t)r;
}

static int ck_seek(void *c, off64_t *pos, int whence)
{
	int e = errno;
	int64_t r = ariel_lseek(((struct afile *)c)->_file, *pos, whence);       /* SEEK_* same on both */
	errno = e;
	if (r < 0)
		return -1;
	*pos = r;
	return 0;
}

static int ck_close(void *c)
{
	struct afile *f = c;
	if (f->_file >= 0 && f->_file <= 2)     /* the standard descriptors stay (kernel_file.c EPERM) */
		return 0;
	int e = errno;
	int r = ariel_close(f->_file);
	errno = e;
	return r;
}

static const cookie_io_functions_t g_cookie = { ck_read, ck_write, ck_seek, ck_close };

/* FreeBSD lib/libc/stdio/flags.c __sflags: the __S access bits and the open flags of a mode;
 * 0 for a bad mode (EINVAL). 'e' (close-on-exec) and 'v' are accepted and ignored (Ariel's titles
 * never exec). gmode: the glibc mode with the same access (the descriptor already has the open
 * flags) */
static int sflags(const char *mode, int *oflags, const char **gmode)
{
	int ret, m, o;
	char kind = mode ? *mode++ : 0;
	switch (kind) {
	case 'r': ret = S_RD, m = BO_RDONLY, o = 0; break;
	case 'w': ret = S_WR, m = BO_WRONLY, o = BO_CREAT | BO_TRUNC; break;
	case 'a': ret = S_WR, m = BO_WRONLY, o = BO_CREAT | BO_APPEND; break;
	default:
		set_errno(BSD_EINVAL);
		return 0;
	}
	bool plus = false;
	for (;; mode++) {
		if (*mode == 'b' || *mode == 'e' || *mode == 'v')
			continue;
		if (*mode == '+') {
			ret = S_RW, m = BO_RDWR, plus = true;
			continue;
		}
		if (*mode == 'x') {
			o |= BO_EXCL;
			continue;
		}
		break;
	}
	if ((o & BO_EXCL) && m == BO_RDONLY) {
		set_errno(BSD_EINVAL);
		return 0;
	}
	*oflags = m | o;
	*gmode = kind == 'r' ? (plus ? "r+" : "r") : kind == 'w' ? (plus ? "r+" : "w") : (plus ? "a+" : "a");
	return ret;
}

static void sync_flags(struct afile *f)
{
	short fl = (short)(f->_flags & ~(S_EOF | S_ERR));
	if (f->g) {
		if (feof_unlocked(f->g))
			fl |= S_EOF;
		if (ferror_unlocked(f->g))
			fl |= S_ERR;
	}
	f->_flags = fl;
	f->_r = 0;
	f->_w = 0;
}

static bool afile_wrap(struct afile *f, int fd, int access, const char *gmode)
{
	f->_p = NULL;
	f->_r = f->_w = 0;
	f->_file = (short)fd;
	f->_flags = (short)access;
	f->magic = FILE_MAGIC;
	f->g = fopencookie(f, gmode, g_cookie);
	if (!f->g) {
		f->magic = 0;
		f->_flags = 0;
		return false;
	}
	return true;
}

static void open_link(struct afile *f)
{
	pthread_mutex_lock(&g_open_lock);
	f->next = g_open;
	g_open = f;
	pthread_mutex_unlock(&g_open_lock);
}

static void open_unlink(struct afile *f)
{
	pthread_mutex_lock(&g_open_lock);
	for (struct afile **pp = &g_open; *pp; pp = &(*pp)->next)
		if (*pp == f) {
			*pp = f->next;
			break;
		}
	pthread_mutex_unlock(&g_open_lock);
}

/* a pointer that is not an open FILE of Ariel's stops the run naming the call (the heap's rule,
 * libc1.md) */
static struct afile *afile_of(void *fp, const char *fn)
{
	struct afile *f = fp;
	if (!f || f->magic != FILE_MAGIC || !f->g) {
		char msg[160];
		snprintf(msg, sizeof msg, "%s: %p is not an open FILE of Ariel's libSceLibcInternal\n", fn, fp);
		ariel_stop(msg);
	}
	return f;
}

/* the calls whose answer on a free FILE is read in FreeBSD (FILE_FREE above) also take a free
 * standard stream; its _flags are 0, so can() refuses it with EBADF and __SERR, and f->g is NULL */
static struct afile *afile_or_free(void *fp, const char *fn)
{
	struct afile *f = fp;
	if (f && f->magic == FILE_FREE)
		return f;
	return afile_of(fp, fn);
}

/* a FILE closed for good: a standard stream stays as a free FILE, a heap one goes */
static void afile_release(struct afile *f)
{
	f->g = NULL;
	f->_flags = 0;          /* FreeBSD: a free FILE has _flags 0 */
	if (f->on_heap) {
		f->magic = 0;
		ariel_free(f);
	} else {
		f->magic = FILE_FREE;
	}
}

/* FreeBSD __srefill / prepwrite: a stream without the access EBADF, __SERR */
static bool can(struct afile *f, int access)
{
	if (f->_flags & (access | S_RW))
		return true;
	set_errno(BSD_EBADF);
	f->_flags |= S_ERR;
	return false;
}

static int stdio_srget(void *fp);

/* the standard streams: FreeBSD's __sF (findfp.c: stdin read, stdout write, stderr write
 * unbuffered); stdout line-buffered (Ariel's choice: it is the run's log) */
void ariel_libc_stdio_init(void)
{
	static const char *const gm[3] = { "r", "a", "a" };
	static const int acc[3] = { S_RD, S_WR, S_WR };
	static const int buf[3] = { _IOFBF, _IOLBF, _IONBF };
	for (int i = 0; i < 3; i++)
		if (!g_std[i].g && afile_wrap(&g_std[i], i, acc[i], gm[i])) {
			setvbuf(g_std[i].g, NULL, buf[i], 0);
			open_link(&g_std[i]);
		}
	ariel_libc_internal_streams(&g_std[0], &g_std[1], &g_std[2]);
	ariel_libc_internal_fgetc((void *)(uintptr_t)stdio_srget);    /* __srget, libc_internal.c */
}

/* ---- open and close ---- */

static struct afile *afile_new(int fd, int access, const char *gmode)
{
	struct afile *f = ariel_heap_malloc(sizeof *f);    /* the title's heap, as FreeBSD's __sfp */
	if (!f) {
		set_errno(BSD_ENOMEM);
		return NULL;
	}
	memset(f, 0, sizeof *f);
	if (!afile_wrap(f, fd, access, gmode)) {
		ariel_free(f);
		set_errno(BSD_ENOMEM);
		return NULL;
	}
	f->on_heap = 1;
	open_link(f);
	return f;
}

void *ariel_fopen(const char *path, const char *mode)
{
	ARIEL_CALL("\"%s\", \"%s\"", path ? path : "(null)", mode ? mode : "(null)");
	int oflags;
	const char *gmode;
	int access = sflags(mode, &oflags, &gmode);
	if (!access)
		return NULL;
	int fd = ariel_open(path, oflags, 0666);        /* DEFFILEMODE, FreeBSD fopen.c */
	if (fd < 0)
		return NULL;
	struct afile *f = afile_new(fd, access, gmode);
	if (!f)
		ariel_close(fd);
	return f;
}

/* fdopen: the descriptor's own open flags are not checked against the mode (FreeBSD's fcntl
 * check is not reproduced) */
void *ariel_fdopen(int fd, const char *mode)
{
	ARIEL_CALL("%d, \"%s\"", fd, mode ? mode : "(null)");
	int oflags;
	const char *gmode;
	int access = sflags(mode, &oflags, &gmode);
	if (!access)
		return NULL;
	if (fd < 0 || fd > SHRT_MAX) {
		set_errno(BSD_EBADF);
		return NULL;
	}
	return afile_new(fd, access, gmode);
}

int ariel_fclose(void *fp)
{
	ARIEL_CALL("%p", fp);
	struct afile *f = afile_or_free(fp, __func__);
	if (f->magic == FILE_FREE) {    /* "not open!" (FreeBSD fclose.c:126-129) */
		set_errno(BSD_EBADF);
		return EOF;
	}
	open_unlink(f);
	/* the descriptor's read / write events go before the stream closes it, standard ones too
	 * (AnyPS5 5e58891 libc/include/FileStream.hpp:479-481 ClosingDescriptor, Open.cpp:365-366) */
	ariel_equeue_descriptor_closed(f->_file);
	errno = 0;
	int r = fclose(f->g);
	if (r && errno)
		set_errno(bsd_of_host(errno));
	afile_release(f);
	return r ? EOF : 0;
}

/* freopen: the stream closed (its descriptor too, unless a standard one) and reopened in place;
 * a null path reopens the same descriptor with the new mode */
void *ariel_freopen(const char *path, const char *mode, void *fp)
{
	ARIEL_CALL("\"%s\", \"%s\", %p", path ? path : "(null)", mode ? mode : "(null)", fp);
	struct afile *f = afile_or_free(fp, __func__);
	int oflags, fd = f->_file;
	const char *gmode;
	int access = sflags(mode, &oflags, &gmode);
	if (f->magic == FILE_FREE) {
		/* a free stream is reopened, nothing to close (FreeBSD freopen.c:136-139); without a
		 * path there is no descriptor to reopen: EBADF (Ariel's reading, not checked) */
		if (!path) {
			set_errno(BSD_EBADF);
			return NULL;
		}
		if (!access || (fd = ariel_open(path, oflags, 0666)) < 0)
			return NULL;
	} else if (path) {
		open_unlink(f);
		fflush(f->g);
		/* the old descriptor's events go before it closes (FileStream.hpp:300) */
		ariel_equeue_descriptor_closed(f->_file);
		fclose(f->g);
		f->g = NULL;
		if (!access || (fd = ariel_open(path, oflags, 0666)) < 0)
			goto fail;
	} else {
		open_unlink(f);
		fflush(f->g);
		int keep = f->_file;
		f->_file = -1;          /* the cookie's close leaves the descriptor */
		fclose(f->g);
		f->g = NULL;
		f->_file = (short)keep;
		if (!access)
			goto fail;
	}
	if (!afile_wrap(f, fd, access, gmode)) {
		set_errno(BSD_ENOMEM);
		goto fail;
	}
	open_link(f);
	return f;
fail:
	afile_release(f);       /* "set it free" (FreeBSD freopen.c:192-198) */
	return NULL;
}

/* FreeBSD remove.c: rmdir for a directory, unlink otherwise; here unlink first and rmdir when the
 * path is a directory (EISDIR from Ariel's unlink, or EPERM as FreeBSD's unlink gives) */
int ariel_remove(const char *path)
{
	ARIEL_CALL("\"%s\"", path ? path : "(null)");
	int r = ariel_unlink(path);
	int e = ariel_thread()->errno_bsd;
	if (r < 0 && (e == 21 || e == 1))
		r = ariel_rmdir(path);
	return r;
}

/* ---- reads ---- */

int ariel_fgetc(void *fp)
{
	ARIEL_CALL_HOT("%p", fp);
	struct afile *f = afile_or_free(fp, __func__);
	if (!can(f, S_RD))
		return EOF;
	int c = fgetc(f->g);
	sync_flags(f);
	return c;
}

int ariel_getc(void *fp)
{
	return ariel_fgetc(fp);
}

/* ungetc (Hb, Hc): a free stream EBADF and EOF; on a stream not open for reading EOF, no flag and
 * no errno (FreeBSD ungetc.c; AnyPS5 5e58891 libc/src/StandardStreams.cpp:255-264); otherwise
 * glibc's pushback, which clears the end-of-file flag as FreeBSD's */
int ariel_ungetc(int c, void *fp)
{
	ARIEL_CALL_HOT("%d, %p", c, fp);
	struct afile *f = afile_or_free(fp, __func__);
	if (!f->g) {
		set_errno(BSD_EBADF);
		return EOF;
	}
	if (c != EOF && !(f->_flags & (S_RD | S_RW)))
		return EOF;
	int r = ungetc(c, f->g);
	sync_flags(f);
	return r;
}

/* __srget for Ariel's FILE: FreeBSD's inline getc decremented _r below 0; it goes back to 0 */
static int stdio_srget(void *fp)
{
	struct afile *f = afile_or_free(fp, "__srget");
	f->_r = 0;
	return ariel_fgetc(fp);
}

char *ariel_fgets(char *s, int n, void *fp)
{
	ARIEL_CALL_HOT("%p, %d, %p", (void *)s, n, fp);
	struct afile *f = afile_or_free(fp, __func__);
	if (!can(f, S_RD))
		return NULL;
	char *r = fgets(s, n, f->g);
	sync_flags(f);
	return r;
}

size_t ariel_fread(void *buf, size_t size, size_t n, void *fp)
{
	ARIEL_CALL_HOT("%p, %zu, %zu, %p", buf, size, n, fp);
	struct afile *f = afile_or_free(fp, __func__);
	if (!size || !n)
		return 0;
	if (!can(f, S_RD))
		return 0;
	size_t r = fread(buf, size, n, f->g);
	sync_flags(f);
	return r;
}

/* ---- writes ---- */

int ariel_fputc(int c, void *fp)
{
	ARIEL_CALL_HOT("%d, %p", c, fp);
	struct afile *f = afile_or_free(fp, __func__);
	if (!can(f, S_WR))
		return EOF;
	int r = fputc(c, f->g);
	sync_flags(f);
	return r;
}

int ariel_putchar(int c)
{
	return ariel_fputc(c, &g_std[1]);
}

int ariel_fputs(const char *s, void *fp)
{
	ARIEL_CALL_HOT("%p, %p", (const void *)s, fp);
	struct afile *f = afile_or_free(fp, __func__);
	if (!can(f, S_WR))
		return EOF;
	int r = fputs(s, f->g);
	sync_flags(f);
	return r == EOF ? EOF : 0;      /* FreeBSD fputs returns 0 on success */
}

int ariel_puts(const char *s)
{
	ARIEL_CALL_HOT("%p", (const void *)s);
	struct afile *f = afile_or_free(&g_std[1], __func__);
	if (!can(f, S_WR))
		return EOF;
	int r = fputs(s, f->g);
	if (r != EOF)
		r = fputc('\n', f->g);
	sync_flags(f);
	return r == EOF ? EOF : '\n';   /* FreeBSD puts.c: '\n' on success */
}

size_t ariel_fwrite(const void *buf, size_t size, size_t n, void *fp)
{
	ARIEL_CALL_HOT("%p, %zu, %zu, %p", buf, size, n, fp);
	struct afile *f = afile_or_free(fp, __func__);
	if (!size || !n)
		return 0;
	if (!can(f, S_WR))
		return 0;
	size_t r = fwrite(buf, size, n, f->g);
	sync_flags(f);
	return r;
}

int ariel_vfprintf(void *fp, const char *fmt, va_list ap)
{
	ARIEL_CALL_HOT("%p, %p", fp, (const void *)fmt);
	struct afile *f = afile_or_free(fp, __func__);
	if (!can(f, S_WR))
		return EOF;
	errno = 0;
	int r = vfprintf(f->g, fmt, ap);
	if (r < 0 && errno)
		set_errno(bsd_of_host(errno));
	sync_flags(f);
	return r;
}

int ariel_fprintf(void *fp, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int r = ariel_vfprintf(fp, fmt, ap);
	va_end(ap);
	return r;
}

int ariel_printf(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int r = ariel_vfprintf(&g_std[1], fmt, ap);
	va_end(ap);
	return r;
}

/* ---- position, buffering, state ---- */

int ariel_fflush(void *fp)
{
	ARIEL_CALL_HOT("%p", fp);
	if (!fp) {
		int r = 0;
		pthread_mutex_lock(&g_open_lock);
		for (struct afile *f = g_open; f; f = f->next)
			if ((f->_flags & (S_WR | S_RW)) && fflush(f->g))
				r = EOF;
		pthread_mutex_unlock(&g_open_lock);
		return r;
	}
	struct afile *f = afile_or_free(fp, __func__);
	if (!f->g)              /* a free stream: neither __SWR nor __SRW, 0 (FreeBSD fflush.c:75-76) */
		return 0;
	int r = fflush(f->g);
	sync_flags(f);
	return r ? EOF : 0;
}

int ariel_setvbuf(void *fp, char *buf, int mode, size_t size)
{
	ARIEL_CALL("%p, %p, %d, %zu", fp, (void *)buf, mode, size);
	struct afile *f = afile_of(fp, __func__);
	return setvbuf(f->g, buf, mode, size) ? EOF : 0;   /* _IOFBF 0, _IOLBF 1, _IONBF 2 on both */
}

int ariel_fseeko(void *fp, int64_t off, int whence)
{
	ARIEL_CALL_HOT("%p, %lld, %d", fp, (long long)off, whence);
	struct afile *f = afile_of(fp, __func__);
	int before = ariel_thread()->errno_bsd;
	errno = 0;
	int r = fseeko(f->g, off, whence);
	if (r && errno && ariel_thread()->errno_bsd == before)
		set_errno(bsd_of_host(errno));
	sync_flags(f);
	return r ? -1 : 0;
}

int ariel_fseek(void *fp, long off, int whence)
{
	return ariel_fseeko(fp, off, whence);
}

void ariel_clearerr(void *fp);

/* rewind (Hb, Hc): fseeko to 0, the errno kept when it succeeds, the error and end-of-file flags
 * cleared either way (AnyPS5 5e58891 libc/src/FileAndHeap.cpp:880-884; FreeBSD rewind.c) */
void ariel_rewind(void *fp)
{
	int saved = ariel_thread()->errno_bsd;
	if (ariel_fseeko(fp, 0, SEEK_SET) == 0)
		set_errno(saved);
	ariel_clearerr(fp);
}

int64_t ariel_ftello(void *fp)
{
	ARIEL_CALL_HOT("%p", fp);
	struct afile *f = afile_of(fp, __func__);
	int before = ariel_thread()->errno_bsd;
	errno = 0;
	int64_t r = ftello(f->g);
	if (r < 0 && errno && ariel_thread()->errno_bsd == before)
		set_errno(bsd_of_host(errno));
	return r < 0 ? -1 : r;
}

long ariel_ftell(void *fp)
{
	return (long)ariel_ftello(fp);
}

int ariel_feof(void *fp)
{
	struct afile *f = afile_or_free(fp, __func__);
	if (f->g)               /* a free stream's flags are only its own (an EBADF's __SERR) */
		sync_flags(f);
	return (f->_flags & S_EOF) != 0;
}

int ariel_ferror(void *fp)
{
	struct afile *f = afile_or_free(fp, __func__);
	if (!(f->_flags & S_ERR))       /* an EBADF of can() lives only in _flags */
		sync_flags(f);
	return (f->_flags & S_ERR) != 0;
}

void ariel_clearerr(void *fp)
{
	struct afile *f = afile_or_free(fp, __func__);
	if (f->g)
		clearerr(f->g);
	f->_flags &= ~(S_EOF | S_ERR);
}

int ariel_fileno(void *fp)
{
	return afile_of(fp, __func__)->_file;
}

/* ---- the printf family's allocating members, sscanf ---- */

/* vasprintf / asprintf: the string in the title's heap (it frees it with free); on failure *out
 * NULL, -1, ENOMEM (FreeBSD vasprintf.c) */
int ariel_vasprintf(char **out, const char *fmt, va_list ap)
{
	va_list cp;
	va_copy(cp, ap);
	int n = vsnprintf(NULL, 0, fmt, cp);
	va_end(cp);
	char *s = n < 0 ? NULL : ariel_heap_malloc((size_t)n + 1);
	if (!s) {
		*out = NULL;
		set_errno(n < 0 ? BSD_EINVAL : BSD_ENOMEM);
		return -1;
	}
	vsnprintf(s, (size_t)n + 1, fmt, ap);
	*out = s;
	return n;
}

int ariel_asprintf(char **out, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int r = ariel_vasprintf(out, fmt, ap);
	va_end(ap);
	return r;
}

/* sscanf by C99's rules (%a a float, as FreeBSD's), not glibc's GNU one (%as an allocation) */
int __isoc99_vsscanf(const char *s, const char *fmt, va_list ap);

int __isoc99_vfscanf(FILE *g, const char *fmt, va_list ap);

/* A wide conversion (%ls, %lc, %l[, %S, %C) stores the PS5's 16-bit wchar_t (AnyPS5 5e58891
 * core/libs/tests/GuestWideStreamScan.cpp:101, char16_t results; level 3); glibc would store 32-bit
 * units into the title's buffer, so such a format stops the run naming the call (lot hb1,
 * research/libkernel-spec/libc-hb1.md) instead of writing past it. */
static void scan_narrow_only(const char *fmt, const char *fn)
{
	for (const char *p = fmt; *p; p++) {
		if (*p != '%')
			continue;
		p++;
		if (*p == '%')
			continue;
		if (*p == '*')
			p++;
		while (*p >= '0' && *p <= '9')
			p++;
		if (*p == '$') {        /* a positional %n$ */
			p++;
			if (*p == '*')
				p++;
			while (*p >= '0' && *p <= '9')
				p++;
		}
		bool l = false;
		if (*p == 'l' && p[1] != 'l')
			l = true;
		while (*p && strchr("hljztLq", *p))
			p++;
		if (!*p)
			break;
		if ((l && (*p == 's' || *p == 'c' || *p == '[')) || *p == 'S' || *p == 'C') {
			char msg[200];
			snprintf(msg, sizeof msg, "%s: the wide conversion %%%s%c (16-bit wchar_t on the PS5) is not implemented\n",
				 fn, l ? "l" : "", *p);
			ariel_stop(msg);
		}
		if (*p == '[') {        /* skip the scan set: a ']' first is a member */
			p++;
			if (*p == '^')
				p++;
			if (*p == ']')
				p++;
			while (*p && *p != ']')
				p++;
			if (!*p)
				break;
		}
	}
}

int ariel_sscanf(const char *s, const char *fmt, ...)
{
	scan_narrow_only(fmt, "sscanf");
	va_list ap;
	va_start(ap, fmt);
	int r = __isoc99_vsscanf(s, fmt, ap);
	va_end(ap);
	return r;
}

/* vsscanf (Hb, Hc): sscanf with the title's va_list (the SysV one on both) */
int ariel_vsscanf(const char *s, const char *fmt, va_list ap)
{
	scan_narrow_only(fmt, "vsscanf");
	return __isoc99_vsscanf(s, fmt, ap);
}

/* getcwd (Hb, Hc): Ariel has no chdir and a relative path answers ENOENT (kernel_file.c), so the
 * working directory is the root, where AnyPS5's starts (5e58891 libc/src/General.cpp:328,
 * 982-1001): "/"; a buffer of size 0 EINVAL, too small ERANGE (34), a null buffer one from the
 * title's heap of the needed size */
char *ariel_getcwd(char *buf, size_t size)
{
	ARIEL_CALL("%p, %zu", (void *)buf, size);
	if (buf && size == 0) {
		set_errno(BSD_EINVAL);
		return NULL;
	}
	if (buf && size < 2) {
		set_errno(34);
		return NULL;
	}
	if (!buf && !(buf = ariel_heap_malloc(2))) {
		set_errno(BSD_ENOMEM);
		return NULL;
	}
	memcpy(buf, "/", 2);
	return buf;
}

/* fscanf: glibc's C99 scanner on the stream (as sscanf), the access checked first (FreeBSD
 * __srefill: EBADF and __SERR, AnyPS5 5e58891 core/libs/tests/FileStreams.cpp:420-422) */
int ariel_fscanf(void *fp, const char *fmt, ...)
{
	ARIEL_CALL_HOT("%p, %p", fp, (const void *)fmt);
	struct afile *f = afile_of(fp, __func__);
	scan_narrow_only(fmt, "fscanf");
	if (!can(f, S_RD))
		return EOF;
	va_list ap;
	va_start(ap, fmt);
	errno = 0;
	int r = __isoc99_vfscanf(f->g, fmt, ap);
	va_end(ap);
	if (r == EOF && errno)
		set_errno(bsd_of_host(errno));
	sync_flags(f);
	return r;
}

/* setbuf: setvbuf with FreeBSD's BUFSIZ 1024 (include/stdio.h; the title's buffer has that
 * size, glibc's BUFSIZ is 8192) when a buffer is given, unbuffered when not (AnyPS5 5e58891
 * core/libs/prx/libc/src/StandardStreams.cpp:344-346) */
void ariel_setbuf(void *fp, char *buf)
{
	ariel_setvbuf(fp, buf, buf ? _IOFBF : _IONBF, buf ? 1024 : 0);
}

/* ---- strerror / strerror_r (research/clean-room/libc.md section 10) ----
 *
 * The console's texts (rank 6): 0 "No error"; 1..94 FreeBSD's, except 30; every other number,
 * 95 and 96 included, "error_code=0x%08x". The texts 1..94 are FreeBSD 11.0's
 * lib/libc/gen/errlst.c (sys_errlist), under this notice:
 *
 * Copyright (c) 1982, 1985, 1993
 *	The Regents of the University of California.  All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 4. Neither the name of the University nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */
static const char *const k_errlst[] = {
	[0] = "No error",       /* the console's (FreeBSD: "No error: 0") */
	[1] = "Operation not permitted",
	[2] = "No such file or directory",
	[3] = "No such process",
	[4] = "Interrupted system call",
	[5] = "Input/output error",
	[6] = "Device not configured",
	[7] = "Argument list too long",
	[8] = "Exec format error",
	[9] = "Bad file descriptor",
	[10] = "No child processes",
	[11] = "Resource deadlock avoided",
	[12] = "Cannot allocate memory",
	[13] = "Permission denied",
	[14] = "Bad address",
	[15] = "Block device required",
	[16] = "Device busy",
	[17] = "File exists",
	[18] = "Cross-device link",
	[19] = "Operation not supported by device",
	[20] = "Not a directory",
	[21] = "Is a directory",
	[22] = "Invalid argument",
	[23] = "Too many open files in system",
	[24] = "Too many open files",
	[25] = "Inappropriate ioctl for device",
	[26] = "Text file busy",
	[27] = "File too large",
	[28] = "No space left on device",
	[29] = "Illegal seek",
	[30] = "Read-only filesystem",  /* the console's (FreeBSD: "Read-only file system"), spec 12 item 2 */
	[31] = "Too many links",
	[32] = "Broken pipe",
	[33] = "Numerical argument out of domain",
	[34] = "Result too large",
	[35] = "Resource temporarily unavailable",
	[36] = "Operation now in progress",
	[37] = "Operation already in progress",
	[38] = "Socket operation on non-socket",
	[39] = "Destination address required",
	[40] = "Message too long",
	[41] = "Protocol wrong type for socket",
	[42] = "Protocol not available",
	[43] = "Protocol not supported",
	[44] = "Socket type not supported",
	[45] = "Operation not supported",
	[46] = "Protocol family not supported",
	[47] = "Address family not supported by protocol family",
	[48] = "Address already in use",
	[49] = "Can't assign requested address",
	[50] = "Network is down",
	[51] = "Network is unreachable",
	[52] = "Network dropped connection on reset",
	[53] = "Software caused connection abort",
	[54] = "Connection reset by peer",
	[55] = "No buffer space available",
	[56] = "Socket is already connected",
	[57] = "Socket is not connected",
	[58] = "Can't send after socket shutdown",
	[59] = "Too many references: can't splice",
	[60] = "Operation timed out",
	[61] = "Connection refused",
	[62] = "Too many levels of symbolic links",
	[63] = "File name too long",
	[64] = "Host is down",
	[65] = "No route to host",
	[66] = "Directory not empty",
	[67] = "Too many processes",
	[68] = "Too many users",
	[69] = "Disc quota exceeded",
	[70] = "Stale NFS file handle",
	[71] = "Too many levels of remote in path",
	[72] = "RPC struct is bad",
	[73] = "RPC version wrong",
	[74] = "RPC prog. not avail",
	[75] = "Program version wrong",
	[76] = "Bad procedure for program",
	[77] = "No locks available",
	[78] = "Function not implemented",
	[79] = "Inappropriate file type or format",
	[80] = "Authentication error",
	[81] = "Need authenticator",
	[82] = "Identifier removed",
	[83] = "No message of desired type",
	[84] = "Value too large to be stored in data type",
	[85] = "Operation canceled",
	[86] = "Illegal byte sequence",
	[87] = "Attribute not found",
	[88] = "Programming error",
	[89] = "Bad message",
	[90] = "Multihop attempted",
	[91] = "Link has been severed",
	[92] = "Protocol error",
	[93] = "Capabilities insufficient",
	[94] = "Not permitted in capability mode",
};

/* the text of e into buf (size len > 0), cut to len - 1 bytes and terminated */
static void error_text(int e, char *buf, size_t len)
{
	if (e >= 0 && (size_t)e < sizeof k_errlst / sizeof k_errlst[0])
		snprintf(buf, len, "%s", k_errlst[e]);
	else
		snprintf(buf, len, "error_code=0x%08x", (unsigned)e);
}

/* a per-thread buffer (no __thread in ariel-run: docs, make check) */
static pthread_key_t g_tls_key;
static pthread_once_t g_tls_once = PTHREAD_ONCE_INIT;
struct per_thread { char err[128]; struct tm local, gm; };
static void tls_make(void) { pthread_key_create(&g_tls_key, free); }
static struct per_thread *per_thread(void)
{
	pthread_once(&g_tls_once, tls_make);
	struct per_thread *t = pthread_getspecific(g_tls_key);
	if (!t) {
		t = calloc(1, sizeof *t);
		if (!t)
			ariel_stop("libSceLibcInternal: no memory for a thread's strerror / localtime buffer\n");
		pthread_setspecific(g_tls_key, t);
	}
	return t;
}

/* strerror: the text in this thread's 128-byte buffer; errno untouched */
char *ariel_strerror(int e)
{
	char *buf = per_thread()->err;
	error_text(e, buf, sizeof per_thread()->err);
	return buf;
}

/* strerror_r (rank 6): below 23 bytes ERANGE and nothing written; a null buffer is written through
 * on the console, so the run stops; otherwise the text cut to fit and 0, even when cut; the
 * title's errno is never changed */
int ariel_strerror_r(int e, char *buf, size_t len)
{
	if (len < 23)
		return BSD_ERANGE;
	if (!buf) {
		char why[96];
		snprintf(why, sizeof why, "strerror_r(%d, NULL, %zu): the console writes through the null buffer\n", e, len);
		ariel_stop(why);
		return BSD_EINVAL;
	}
	error_text(e, buf, len);
	return 0;
}

/* ---- time: struct tm has the same members and offsets on FreeBSD and glibc (tm_gmtoff at 40,
 * tm_zone at 48); the zone is the process's, as kernel_tz.c's ---- */
_Static_assert(offsetof(struct tm, tm_gmtoff) == 40 && offsetof(struct tm, tm_zone) == 48, "struct tm");

struct tm *ariel_localtime(const time_t *t)
{
	struct tm *tm = &per_thread()->local;
	if (!localtime_r(t, tm)) {
		set_errno(BSD_EOVERFLOW);
		return NULL;
	}
	return tm;
}

/* gmtime: FreeBSD's zone name "UTC" (contrib/tzcode/stdtime/localtime.c:107; glibc says "GMT") */
struct tm *ariel_gmtime(const time_t *t)
{
	struct tm *tm = &per_thread()->gm;
	if (!gmtime_r(t, tm)) {
		set_errno(BSD_EOVERFLOW);
		return NULL;
	}
	tm->tm_zone = "UTC";
	return tm;
}

time_t ariel_mktime(struct tm *tm)
{
	errno = 0;
	time_t r = mktime(tm);
	if (r == (time_t)-1 && errno)
		set_errno(bsd_of_host(errno));
	return r;
}

/* ---- setjmp / longjmp: FreeBSD's lib/libc/amd64/gen/setjmp.S, the same jmp_buf (_JBLEN 12
 * longs): 0 the return address, 1 rbx, 2 rsp, 3 rbp, 4-7 r12-r15, 8 the x87 control word and
 * mxcsr, 9-10 the signal mask (Ariel's _sigprocmask, kernel_signal.c) ---- */
__asm__(".text\n"
	".globl ariel_setjmp\n"
	".type ariel_setjmp, @function\n"
	"ariel_setjmp:\n"
	"	pushq %rdi\n"
	"	movq %rdi, %rcx\n"
	"	movq $1, %rdi\n"                       /* SIG_BLOCK */
	"	movq $0, %rsi\n"
	"	leaq 72(%rcx), %rdx\n"
	"	call _sigprocmask@PLT\n"
	"	popq %rdi\n"
	"	movq %rdi, %rcx\n"
	"	movq 0(%rsp), %rdx\n"
	"	movq %rdx, 0(%rcx)\n"
	"	movq %rbx, 8(%rcx)\n"
	"	movq %rsp, 16(%rcx)\n"
	"	movq %rbp, 24(%rcx)\n"
	"	movq %r12, 32(%rcx)\n"
	"	movq %r13, 40(%rcx)\n"
	"	movq %r14, 48(%rcx)\n"
	"	movq %r15, 56(%rcx)\n"
	"	fnstcw 64(%rcx)\n"
	"	stmxcsr 68(%rcx)\n"
	"	xorq %rax, %rax\n"
	"	ret\n"
	".size ariel_setjmp, . - ariel_setjmp\n"
	".globl ariel_longjmp\n"
	".type ariel_longjmp, @function\n"
	"ariel_longjmp:\n"
	"	pushq %rdi\n"
	"	pushq %rsi\n"
	"	movq %rdi, %rdx\n"
	"	movq $3, %rdi\n"                       /* SIG_SETMASK */
	"	leaq 72(%rdx), %rsi\n"
	"	movq $0, %rdx\n"
	"	subq $8, %rsp\n"
	"	call _sigprocmask@PLT\n"
	"	addq $8, %rsp\n"
	"	popq %rsi\n"
	"	popq %rdi\n"
	"	movq %rdi, %rdx\n"
	"	stmxcsr -4(%rsp)\n"                    /* mxcsr back, its exception flags kept */
	"	movl 68(%rdx), %eax\n"
	"	andl $0xffffffc0, %eax\n"
	"	movl -4(%rsp), %edi\n"
	"	andl $0x3f, %edi\n"
	"	xorl %eax, %edi\n"
	"	movl %edi, -4(%rsp)\n"
	"	ldmxcsr -4(%rsp)\n"
	"	movq %rsi, %rax\n"
	"	movq 0(%rdx), %rcx\n"
	"	movq 8(%rdx), %rbx\n"
	"	movq 16(%rdx), %rsp\n"
	"	movq 24(%rdx), %rbp\n"
	"	movq 32(%rdx), %r12\n"
	"	movq 40(%rdx), %r13\n"
	"	movq 48(%rdx), %r14\n"
	"	movq 56(%rdx), %r15\n"
	"	fldcw 64(%rdx)\n"
	"	testq %rax, %rax\n"
	"	jnz 1f\n"
	"	incq %rax\n"
	"1:	movq %rcx, 0(%rsp)\n"
	"	ret\n"
	".size ariel_longjmp, . - ariel_longjmp\n");

/* ---- exit, atexit, abort ---- */

struct exit_fn { void (*fn)(void *); void *arg; bool plain; };
static struct exit_fn *g_exit_fns;
static size_t g_exit_n, g_exit_cap;
static pthread_mutex_t g_exit_lock = PTHREAD_MUTEX_INITIALIZER;

static int exit_add(void (*fn)(void *), void *arg, bool plain)
{
	pthread_mutex_lock(&g_exit_lock);
	if (g_exit_n == g_exit_cap) {
		size_t cap = g_exit_cap ? g_exit_cap * 2 : 64;
		struct exit_fn *n = realloc(g_exit_fns, cap * sizeof *n);
		if (!n) {
			pthread_mutex_unlock(&g_exit_lock);
			return -1;
		}
		g_exit_fns = n, g_exit_cap = cap;
	}
	g_exit_fns[g_exit_n++] = (struct exit_fn){ fn, arg, plain };
	pthread_mutex_unlock(&g_exit_lock);
	return 0;
}

/* __cxa_atexit(fn, arg, dso): 0, or -1 when no room (FreeBSD atexit.c); the dso is not kept
 * (no __cxa_finalize is imported) */
int ariel_cxa_atexit(void (*fn)(void *), void *arg, void *dso)
{
	ARIEL_CALL("%p, %p, %p", (void *)(uintptr_t)fn, arg, dso);
	return exit_add(fn, arg, false);
}

/* atexit(fn): a null function 0 and nothing kept (AnyPS5 Process.cpp:252) */
int ariel_atexit(void (*fn)(void))
{
	ARIEL_CALL("%p", (void *)(uintptr_t)fn);
	return fn ? exit_add((void (*)(void *))(uintptr_t)fn, NULL, true) : 0;
}

/* trap.c (fix A, research/teardown-freeze.md): the GPU buffers already handed over carried out
 * before the exit, at most 3 s; weak: this file's tests do not link trap.c */
void ariel_stop_settle(void) __attribute__((weak));

/* exit(code): the handlers last-registered first (one registered while they run runs too), every
 * stream flushed, then the run ends with the code (AnyPS5 Process.cpp:189-221) */
void ariel_libc_exit(int code)
{
	ARIEL_CALL("%d", code);
	for (;;) {
		pthread_mutex_lock(&g_exit_lock);
		if (!g_exit_n) {
			pthread_mutex_unlock(&g_exit_lock);
			break;
		}
		struct exit_fn e = g_exit_fns[--g_exit_n];
		pthread_mutex_unlock(&g_exit_lock);
		if (e.plain)
			((void (*)(void))(uintptr_t)e.fn)();
		else
			e.fn(e.arg);
	}
	ariel_fflush(NULL);
	char msg[96];
	snprintf(msg, sizeof msg, "[exit] the title called exit(%d); the run ends\n", code);
	ariel_status(msg);
	if (ariel_stop_settle)
		ariel_stop_settle();
	_exit(code);
}

/* _Exit(code): no handlers, no flush (FreeBSD: _exit) */
void ariel_Exit(int code)
{
	char msg[96];
	snprintf(msg, sizeof msg, "[exit] the title called _Exit(%d); the run ends\n", code);
	ariel_status(msg);
	if (ariel_stop_settle)
		ariel_stop_settle();
	_exit(code);
}

/* abort(): the streams flushed (AnyPS5 Process.cpp:227-238), the run stopped naming the caller */
void ariel_abort(void)
{
	void *from = __builtin_return_address(0);
	ariel_fflush(NULL);
	char msg[96];
	snprintf(msg, sizeof msg, "abort: the title called abort() from %p\n", from);
	ariel_stop(msg);
}

/* ---- the rest ---- */

/* _init_env: AnyPS5 sets up the heap there (LocaleSupport.cpp:1283); Ariel's grows on the first
 * allocation (libc_core.c), so nothing is left to do */
void ariel_init_env(void)
{
	ARIEL_CALL("");
}

/* getprogname: libkernel's __progname, "eboot.bin" (kernel_process.c; AnyPS5 Export.cpp:992) */
const char *ariel_getprogname(void)
{
	return ariel_progname;
}

/* __isthreaded: 1, so FreeBSD's stdio macros call the functions (AnyPS5 StandardStreams.cpp:88) */
int ariel_isthreaded = 1;
