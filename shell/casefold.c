/* copy_test.sh's stand-in for a FAT or exFAT drive (LD_PRELOAD): below the folder CASEFOLD names, a
 * name that is not there is looked for ignoring case, and realpath keeps the caller's spelling, as the
 * kernel does on those file systems (fs/fat/namei_vfat.c vfat_ci_compare, Linux 6.18.62). Only the calls
 * ariel_copy makes with a path. The real file system is run by hand (shell/README.md, "ariel_copy"). */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#define REAL(name) ((__typeof__(&name))dlsym(RTLD_NEXT, #name))
#define SIZE (2 * PATH_MAX)

static bool there(const char *path)
{
	return !syscall(SYS_faccessat2, AT_FDCWD, path, F_OK, AT_SYMLINK_NOFOLLOW);
}

/* the path with each name below CASEFOLD spelled as on the disk; any other path as it is */
static const char *fold(int at, const char *path, char *out)
{
	const char *top = getenv("CASEFOLD");
	char full[SIZE], link[64];
	if (!top || !path[0])
		return path;
	if (path[0] == '/') {
		snprintf(full, sizeof(full), "%s", path);
	} else {
		if (at == AT_FDCWD)
			return path;
		snprintf(link, sizeof(link), "/proc/self/fd/%d", at);
		const ssize_t n = syscall(SYS_readlink, link, full, PATH_MAX);
		if (n <= 0)
			return path;
		snprintf(full + n, sizeof(full) - (size_t)n, "/%s", path);
	}
	const size_t n = strlen(top);
	if (strncmp(full, top, n) || full[n] != '/' || there(full))
		return path;
	size_t len = (size_t)snprintf(out, SIZE, "%s", top);
	for (char *save, *name = strtok_r(full + n, "/", &save); name; name = strtok_r(NULL, "/", &save)) {
		DIR *d;
		const size_t was = len;
		len += (size_t)snprintf(out + len, SIZE - len, "/%s", name);
		if (there(out))
			continue;
		out[was] = 0;
		d = REAL(opendir)(out);
		const char *as = name;
		for (struct dirent *e; d && (e = readdir(d));)
			if (!strcasecmp(e->d_name, name)) {
				as = e->d_name;
				break;
			}
		len = was + (size_t)snprintf(out + was, SIZE - was, "/%s", as);
		if (d)
			closedir(d);
	}
	return out;
}

char *realpath(const char *path, char *res)
{
	char buf[SIZE];
	const char *p = fold(AT_FDCWD, path, buf);
	char *r = REAL(realpath)(p, res);
	if (r && p != path && !strcasecmp(r, path))
		memcpy(r, path, strlen(path));
	return r;
}

int open(const char *path, int flags, ...)
{
	char buf[SIZE];
	va_list ap;
	va_start(ap, flags);
	const mode_t mode = va_arg(ap, mode_t);
	va_end(ap);
	return (int)syscall(SYS_openat, AT_FDCWD, fold(AT_FDCWD, path, buf), flags, mode);
}

int openat(int at, const char *path, int flags, ...)
{
	char buf[SIZE];
	va_list ap;
	va_start(ap, flags);
	const mode_t mode = va_arg(ap, mode_t);
	va_end(ap);
	return (int)syscall(SYS_openat, at, fold(at, path, buf), flags, mode);
}

DIR *opendir(const char *path)
{
	char buf[SIZE];
	return REAL(opendir)(fold(AT_FDCWD, path, buf));
}

int stat(const char *path, struct stat *st)
{
	char buf[SIZE];
	return REAL(stat)(fold(AT_FDCWD, path, buf), st);
}

int lstat(const char *path, struct stat *st)
{
	char buf[SIZE];
	return REAL(lstat)(fold(AT_FDCWD, path, buf), st);
}

int fstatat(int at, const char *path, struct stat *st, int flags)
{
	char buf[SIZE];
	return REAL(fstatat)(at, fold(at, path, buf), st, flags);
}

int access(const char *path, int mode)
{
	char buf[SIZE];
	return REAL(access)(fold(AT_FDCWD, path, buf), mode);
}

int renameat(int from, const char *a, int to, const char *b)
{
	char buf[SIZE];
	return REAL(renameat)(from, fold(from, a, buf), to, b);
}

int nftw(const char *path, __nftw_func_t fn, int fds, int flags)
{
	char buf[SIZE];
	return REAL(nftw)(fold(AT_FDCWD, path, buf), fn, fds, flags);
}
