// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel / libScePosix: files, as specified in research/libkernel-spec/files.md
 * (sources there, evidence level 3: AnyPS5 6c1efc7 and Kyty 4733b7e, read as references; no code
 * copied). Written in the order title A calls them.
 *
 * - Descriptors are Linux's own (files-model.md, "Descriptors"): the PS5's are kernel integers too.
 * - Errors: the sce names return 0x80020000 | the FreeBSD errno, the POSIX names -1 with that errno
 *   in the title's errno cell (__error, kernel_time.c). A Linux errno is translated by its symbol,
 *   never by number (bsd_errno below; the FreeBSD values from AnyPS5
 *   core/libs/prx/libkernel/KernelErrors.hpp:8-105); an unmapped one is logged once and becomes EIO.
 * - Descriptors 1 and 2 are the loader's own stdout / stderr, so the title's printf lands in the
 *   run log (files-posix.md, _write).
 * - Paths (files-model.md, "Path model"): a fixed mount table. /app0 is the title's folder (the one given
 *   to ariel-run), read only: a create, write or truncate open there is EROFS (the spec's proposal;
 *   the PS5's code is not in the sources); /mnt/sandbox/<own title id>_000/app0 is the same folder
 *   (sandbox_alias; the folders above it answer stat as read-only folders, sandbox_parent). /dev/null, /dev/random, /dev/urandom are Linux's. Any
 *   other prefix, and a relative path, answers ENOENT and is logged with its name (/temp0 and
 *   /savedata<N> are mounted by their libraries, app_content.c and savedata.c). /data, and
 *   /download0 when the title declares download data, are writable folders in the system root
 *   (sdk/PROPOSAL-storage-layout.md: $ARIEL_ROOT, default ~/ariel-lab/root, holding the console's
 *   tree): /data is <root>/data, one mount shared by every title as the console's /data is (5A);
 *   /download0 is <root>/user/download/<title id> (Ariel's name, the console's place is a gap).
 *   Made at the first file call when the title has sce_sys/param.json or param.sfo (AnyPS5
 *   AppMetadata.cpp:99-122). The longest path is 1023
 *   bytes and the longest component 255, ENAMETOOLONG beyond either; '\' reads as '/'. Lookup
 *   inside a mount: exact first, then an ASCII case-insensitive match per component (logged when it
 *   fires; an ambiguous match is ENOENT), always through openat2(RESOLVE_BENEATH) on the mount root
 *   so '..' cannot leave it (AnyPS5 General.cpp:277-294, 385-406).
 * - Open flags are FreeBSD's (AnyPS5 FileFlags.hpp:6-20): each named bit becomes the Linux symbol
 *   of the same name; O_DIRECT is dropped with a log line; an unknown bit, access mode 3 or
 *   O_CREAT|O_EXCL|O_DIRECTORY is EINVAL.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <stdbool.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <pthread.h>
#include <pwd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "process.h"
#include "root_rule.h"
#include "title_id_rule.h"

int bsd_errno(int linux_errno);

int bsd_errno(int e)
{
	switch (e) {
	case EPERM: return 1;
	case ENOENT: return 2;
	case EINTR: return 4;
	case EIO: return 5;
	case EBADF: return 9;
	case EDEADLK: return 11;
	case EACCES: return 13;
	case EFAULT: return 14;
	case EEXIST: return 17;
	case EXDEV: return 18;
	case ENOTDIR: return 20;
	case EISDIR: return 21;
	case EINVAL: return 22;
	case ENOSPC: return 28;
	case ESPIPE: return 29;
	case EROFS: return 30;
	case EMLINK: return 31;
	case EPIPE: return 32;
	case EAGAIN: return 35;
	/* the network's (FreeBSD sys/sys/errno.h:61-174; batch 2c, kernel_socket.c) */
	case ENOMEM: return 12;
	case ENFILE: return 23;
	case EMFILE: return 24;
	case ENOTTY: return 25;
	case EINPROGRESS: return 36;
	case EALREADY: return 37;
	case ENOTSOCK: return 38;
	case EDESTADDRREQ: return 39;
	case EMSGSIZE: return 40;
	case EPROTOTYPE: return 41;
	case ENOPROTOOPT: return 42;
	case EPROTONOSUPPORT: return 43;
	case ESOCKTNOSUPPORT: return 44;
	case EOPNOTSUPP: return 45;
	case EPFNOSUPPORT: return 46;
	case EAFNOSUPPORT: return 47;
	case EADDRINUSE: return 48;
	case EADDRNOTAVAIL: return 49;
	case ENETDOWN: return 50;
	case ENETUNREACH: return 51;
	case ENETRESET: return 52;
	case ECONNABORTED: return 53;
	case ECONNRESET: return 54;
	case ENOBUFS: return 55;
	case EISCONN: return 56;
	case ENOTCONN: return 57;
	case ESHUTDOWN: return 58;
	case ETOOMANYREFS: return 59;
	case ETIMEDOUT: return 60;
	case ECONNREFUSED: return 61;
	case EHOSTDOWN: return 64;
	case EHOSTUNREACH: return 65;
	case EPROTO: return 92;
	case ELOOP: return 62;
	case ENAMETOOLONG: return 63;
	case ENOTEMPTY: return 66;
	case EDQUOT: return 69;
	case EOVERFLOW: return 84;
	default: {
		static int logged;
		if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
			printf("[warn] files: Linux errno %d has no FreeBSD mapping here; reported as EIO\n", e);
		return 5;
	}
	}
}

#define BSD_EFAULT 14
#define BSD_EINVAL 22

static int64_t sce_fail(int e) { return (int64_t)(int32_t)(0x80020000u | (unsigned)e); }

/* the shared body: a FreeBSD errno (negative) or the count */
static int64_t do_write(int d, const void *buf, size_t n)
{
	if (n > INT64_MAX)
		return -BSD_EINVAL;
	if (!buf && n)
		return -BSD_EFAULT;
	ssize_t r = write(d, buf, n);
	return r < 0 ? -bsd_errno(errno) : r;
}

/* sceKernelWrite (files-sce.md; AnyPS5 Open.cpp:450-467, Kyty FileSystem.cpp:475-521) */
int64_t sceKernelWrite(int d, const void *buf, size_t n)
{
	ARIEL_CALL_HOT("%d, %p, %#zx", d, buf, n);
	int64_t r = do_write(d, buf, n);
	return r < 0 ? sce_fail((int)-r) : r;
}

/* _write (files-posix.md; AnyPS5 Stdio.cpp:1253-1259; libc.prx's stdout / stderr hook) */
int64_t ariel_write(int d, const void *buf, size_t n)
{
	ARIEL_CALL_HOT("%d, %p, %#zx", d, buf, n);
	int64_t r = do_write(d, buf, n);
	if (r < 0) {
		ariel_thread()->errno_bsd = (int)-r;
		return -1;
	}
	return r;
}

/* ---- paths and open ---- */

#define BSD_ENOENT        2
#define BSD_EPERM         1
#define BSD_EROFS         30
#define BSD_ENAMETOOLONG  63
#define PATH_MAX_PS5      1024
#define NAME_MAX_PS5      255

/* FreeBSD open flags (AnyPS5 FileFlags.hpp:6-20, DescriptorControl.cpp:73) */
#define F_ACCMODE    0x3
#define F_NONBLOCK   0x4
#define F_APPEND     0x8
#define F_SYNC       0x80
#define F_NOFOLLOW   0x100
#define F_CREAT      0x200
#define F_TRUNC      0x400
#define F_EXCL       0x800
#define F_DSYNC      0x1000
#define F_DIRECT     0x10000
#define F_DIRECTORY  0x20000
#define F_CLOEXEC    0x100000
#define F_KNOWN      (F_ACCMODE | F_NONBLOCK | F_APPEND | F_SYNC | F_NOFOLLOW | F_CREAT | F_TRUNC | F_EXCL | \
		      F_DSYNC | F_DIRECT | F_DIRECTORY | F_CLOEXEC)

static int linux_flags(int f, int *out)
{
	if ((f & ~F_KNOWN) || (f & F_ACCMODE) == 3 ||
	    (f & (F_CREAT | F_EXCL | F_DIRECTORY)) == (F_CREAT | F_EXCL | F_DIRECTORY)) {
		printf("[file] open flags %#x refused (unknown bits %#x, or an invalid combination)\n", f, f & ~F_KNOWN);
		return -BSD_EINVAL;
	}
	int l = f & F_ACCMODE;      /* 0 / 1 / 2 on both systems */
	if (f & F_NONBLOCK) l |= O_NONBLOCK;
	if (f & F_APPEND) l |= O_APPEND;
	if (f & F_SYNC) l |= O_SYNC;
	if (f & F_NOFOLLOW) l |= O_NOFOLLOW;
	if (f & F_CREAT) l |= O_CREAT;
	if (f & F_TRUNC) l |= O_TRUNC;
	if (f & F_EXCL) l |= O_EXCL;
	if (f & F_DSYNC) l |= O_DSYNC;
	if (f & F_DIRECTORY) l |= O_DIRECTORY;
	if (f & F_CLOEXEC) l |= O_CLOEXEC;
	if (f & F_DIRECT) {
		static int logged;
		if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
			printf("[file] O_DIRECT dropped (AnyPS5 drops it; Linux adds alignment rules)\n");
	}
	*out = l;
	return 0;
}

static int g_app0_fd = -1;
static pthread_once_t g_mount_once = PTHREAD_ONCE_INIT;

/* the writable mounts: the title's own folders outside the dump (files-model.md, "Path model") */
/* /temp0 is made and mounted only by sceAppContentTemporaryDataMount2 (app_content.c) */
/* /savedata<N> (N < ARIEL_SAVE_MOUNTS) are mounted and unmounted by libSceSaveData (savedata.c) */
enum { WM_DATA, WM_DOWNLOAD0, WM_TEMP0, WM_SAVE0, WM_COUNT = WM_SAVE0 + ARIEL_SAVE_MOUNTS };
static struct { char name[16]; int fd; char host[PATH_MAX_PS5 * 2]; } g_wm[WM_COUNT] = {
	{ "/data", -1, "" }, { "/download0", -1, "" }, { "/temp0", -1, "" } };

__attribute__((constructor)) static void save_mounts_closed(void)
{
	for (int i = WM_SAVE0; i < WM_COUNT; i++) {
		snprintf(g_wm[i].name, sizeof g_wm[i].name, "/savedata%d", i - WM_SAVE0);
		g_wm[i].fd = -1;
	}
}
static char g_title_id[ARIEL_TITLE_ID_MAX];               /* param.json's titleId, "" without parameters */

/* the system root (sdk/PROPOSAL-storage-layout.md, option 1A): $ARIEL_ROOT when it is an absolute
 * path, else <home>/ariel-lab/root; it holds the console's top level (user/, system_data/, data/).
 * <home> is the owner's: under sudo (euid 0 with SUDO_UID, sudo(8)'s variable) the home of that
 * user from the password database, not root's $HOME, so the launcher (run with sudo) and a headless
 * run see one tree. Under sudo, what Ariel makes in the tree is given to SUDO_UID:SUDO_GID. */
static char g_root[PATH_MAX_PS5];
static pthread_once_t g_root_once = PTHREAD_ONCE_INIT;
static int g_own = 0;
static uid_t g_own_uid;
static gid_t g_own_gid;

/* the rule itself: root_rule.h, shared with the launcher's default library */
int ariel_root_resolve(const char *root_env, const char *home, const char *sudo_uid,
		       const char *sudo_gid, uid_t euid, char *out, size_t n, uid_t *own_uid, gid_t *own_gid)
{
	return ariel_root_rule(root_env, home, sudo_uid, sudo_gid, euid, out, n, own_uid, own_gid);
}

static void root_init(void)
{
	g_own = ariel_root_resolve(getenv("ARIEL_ROOT"), getenv("HOME"), getenv("SUDO_UID"),
				   getenv("SUDO_GID"), geteuid(), g_root, sizeof g_root, &g_own_uid, &g_own_gid);
	if (g_own)
		printf("[file] the system root %s: run with sudo, what Ariel makes there goes to %u:%u\n",
		       g_root, (unsigned)g_own_uid, (unsigned)g_own_gid);
}
const char *ariel_root(void)
{
	pthread_once(&g_root_once, root_init);
	return g_root;
}

/* under sudo: a file or folder Ariel made (or opened to create) in the tree goes to the owner */
void ariel_root_own_fd(int fd)
{
	pthread_once(&g_root_once, root_init);
	if (g_own && fd >= 0 && fchown(fd, g_own_uid, g_own_gid))
		printf("[file] chown of fd %d to %u: %s\n", fd, (unsigned)g_own_uid, strerror(errno));
}
static void own_path(const char *path)
{
	pthread_once(&g_root_once, root_init);
	if (g_own && chown(path, g_own_uid, g_own_gid))
		printf("[file] chown \"%s\" to %u: %s\n", path, (unsigned)g_own_uid, strerror(errno));
}

/* the Linux path of a path of the console's own tree (option 2A): "/user/home/10000000/x" ->
 * "<root>/user/home/10000000/x"; 0, or -1 when it is not absolute or does not fit */
int ariel_root_path(char *out, size_t n, const char *console_path)
{
	if (!console_path || console_path[0] != '/')
		return -1;
	int l = snprintf(out, n, "%s%s", ariel_root(), console_path);
	return l < 0 || (size_t)l >= n ? -1 : 0;
}
static char g_param_json[65536];          /* sce_sys/param.json, "" without one */

/* a top-level string or number member of sce_sys/param.json: title_id_rule.h ariel_param_member
 * (shared with the launcher) */
#define param_member ariel_param_member

static int mkdir_p(const char *path)
{
	char t[PATH_MAX_PS5 * 2];
	snprintf(t, sizeof t, "%s", path);
	for (char *c = t + 1; *c; c++)
		if (*c == '/') {
			*c = 0;
			if (mkdir(t, 0755)) {
				if (errno != EEXIST)
					return -1;
			} else {
				own_path(t);
			}
			*c = '/';
		}
	if (mkdir(t, 0755))
		return errno != EEXIST ? -1 : 0;
	own_path(t);
	return 0;
}

/* /data/homebrew (sdk/PROPOSAL-homebrew-install.md, option 1A): the default install folder of the
 * homebrew stores and the first scan root of ShadowMountPlus (title H store.hpp:31,102;
 * ShadowMountPlus include/sm_paths.h:29), which ShadowMountPlus does not make. Made once beside
 * /data, mode 0777 (title H makes its installed files 0777), the root's owner under sudo; an
 * existing folder is left as it is. */
static void homebrew_root_init(const char *data_host)
{
	char p[PATH_MAX_PS5 * 2 + 16];
	snprintf(p, sizeof p, "%s/homebrew", data_host);
	if (!mkdir(p, 0777)) {
		chmod(p, 0777);         /* past the umask */
		own_path(p);
		printf("[file] /data/homebrew made (the homebrew install folder)\n");
	} else if (errno != EEXIST) {
		printf("[file] /data/homebrew: %s\n", strerror(errno));
	}
}

static void writable_mounts_init(void)
{
	char p[PATH_MAX_PS5 * 2], id[ARIEL_TITLE_ID_MAX] = "", dl[32] = "";
	char *json = g_param_json;
	snprintf(p, sizeof p, "%s/sce_sys/param.json", g_ariel.app0_dir);
	FILE *f = fopen(p, "r");
	if (f) {
		size_t n = fread(json, 1, sizeof g_param_json - 1, f);
		json[n] = 0;
		fclose(f);
	} else {
		snprintf(p, sizeof p, "%s/sce_sys/param.sfo", g_ariel.app0_dir);
		if (access(p, R_OK)) {
			printf("[file] no sce_sys/param.json or param.sfo: no /data (AnyPS5 makes none either)\n");
			return;
		}
	}
	/* titleId, "unknown-title" when missing, holding a '/' or starting with '.' (title_id_rule.h, the
	 * launcher's rule for the saves' folder too) */
	ariel_title_id_json(json, id);
	snprintf(g_title_id, sizeof g_title_id, "%s", id);
	bool download = !param_member(json, "downloadDataSize", dl, sizeof dl) && strtod(dl, NULL) > 0;
	for (int i = 0; i < WM_TEMP0; i++) {
		if (i == WM_DOWNLOAD0 && !download)
			continue;
		char console[128];
		snprintf(console, sizeof console, i == WM_DATA ? "/data" : "/user/download/%s", id);
		if (ariel_root_path(p, sizeof p, console))
			continue;
		snprintf(g_wm[i].host, sizeof g_wm[i].host, "%s", p);
		if (!mkdir_p(p))
			g_wm[i].fd = open(p, O_PATH | O_DIRECTORY | O_CLOEXEC);
		printf("[file] %s -> %s%s (writable)\n", g_wm[i].name, p, g_wm[i].fd < 0 ? " (cannot make)" : "");
		if (i == WM_DATA && g_wm[i].fd >= 0)
			homebrew_root_init(p);
	}
}

static void mount_init(void)
{
	if (g_ariel.app0_dir)
		g_app0_fd = open(g_ariel.app0_dir, O_PATH | O_DIRECTORY | O_CLOEXEC);
	printf("[file] /app0 -> %s%s\n", g_ariel.app0_dir ? g_ariel.app0_dir : "(none)", g_app0_fd < 0 ? " (cannot open)" : "");
	if (g_app0_fd >= 0)
		writable_mounts_init();
}

/* the root descriptor of a writable mount and the relative part ("." for the root), or -1 */
static int writable_rel(const char *p, const char **rel)
{
	for (int i = 0; i < WM_COUNT; i++) {
		size_t l = strlen(g_wm[i].name);
		int fd = __atomic_load_n(&g_wm[i].fd, __ATOMIC_ACQUIRE);       /* a save mount may change */
		if (fd < 0 || strncmp(p, g_wm[i].name, l) || (p[l] && p[l] != '/'))
			continue;
		const char *r = p + l;
		while (*r == '/')
			r++;
		*rel = *r ? r : ".";
		return fd;
	}
	return -1;
}

static long openat2_beneath(int dirfd, const char *rel, int flags, int mode)
{
	struct open_how how = { .flags = (uint64_t)flags, .mode = (uint64_t)((flags & O_CREAT) ? mode : 0),
				.resolve = RESOLVE_BENEATH };
	return syscall(SYS_openat2, dirfd, rel, &how, sizeof how);
}

/* the case-insensitive fallback: rebuild rel component by component against the folder's names */
static int fold_case(int rootfd, const char *rel, char *out, size_t outsz)
{
	char tmp[PATH_MAX_PS5];
	snprintf(tmp, sizeof tmp, "%s", rel);
	out[0] = 0;
	for (char *save, *c = strtok_r(tmp, "/", &save); c; c = strtok_r(NULL, "/", &save)) {
		long dfd = openat2_beneath(rootfd, out[0] ? out : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC, 0);
		if (dfd < 0)
			return -1;
		DIR *d = fdopendir((int)dfd);
		if (!d) {
			close((int)dfd);
			return -1;
		}
		char found[NAME_MAX_PS5 + 1] = "";
		int hits = 0;
		for (struct dirent *e; (e = readdir(d));)
			if (!strcmp(e->d_name, c)) {
				snprintf(found, sizeof found, "%s", e->d_name);
				hits = 1;
				break;
			} else if (!strcasecmp(e->d_name, c)) {
				snprintf(found, sizeof found, "%s", e->d_name);
				hits++;
			}
		closedir(d);
		if (hits != 1) {
			errno = ENOENT;
			return -1;
		}
		size_t l = strlen(out);
		snprintf(out + l, outsz - l, "%s%s", l ? "/" : "", found);
	}
	return 0;
}

static void sandbox_alias(char *p);

/* /app0/<rel> (or the same under the /mnt/sandbox alias) -> the Linux path of an existing entry
 * (exact, then case-insensitive), for sceKernelLoadStartModule; 0 or a negative FreeBSD errno */
int ariel_app0_path(const char *asked, char *out, size_t outsz)
{
	pthread_once(&g_mount_once, mount_init);
	if (!asked)
		return -BSD_EFAULT;
	if (strlen(asked) >= PATH_MAX_PS5)
		return -BSD_ENOENT;
	char path[PATH_MAX_PS5];
	snprintf(path, sizeof path, "%s", asked);
	sandbox_alias(path);
	if (strncmp(path, "/app0/", 6) || g_app0_fd < 0)
		return -BSD_ENOENT;
	const char *rel = path + 6;
	char folded[PATH_MAX_PS5];
	long fd = openat2_beneath(g_app0_fd, rel, O_PATH | O_CLOEXEC, 0);
	if (fd < 0) {
		if (fold_case(g_app0_fd, rel, folded, sizeof folded))
			return -BSD_ENOENT;
		rel = folded;
		printf("[file] \"%s\" found as \"/app0/%s\" (case-insensitive match)\n", path, rel);
	} else {
		close((int)fd);
	}
	snprintf(out, outsz, "%s/%s", g_ariel.app0_dir, rel);
	return 0;
}

/* The title's own package under /mnt/sandbox (sdk/PROPOSAL-install.md, 1D corrected; files-model.md,
 * "Path model"). Sources: title H names "/mnt/sandbox/<own id>_000/app0" for its own id (rank 4),
 * AnyPS5 AppMetadata.cpp:62-65,85-97 aliases it (rank 6). Exact names, the own id only (param.json's
 * titleId; none or "unknown-title" = no alias). */
static const char g_sb_pre[] = "/mnt/sandbox/";

/* the length of "/mnt/sandbox/<own id>_000" when p starts with it, else 0 */
static size_t sandbox_own(const char *p)
{
	size_t lp = sizeof g_sb_pre - 1, li = strlen(g_title_id);
	if (!li || !strcmp(g_title_id, "unknown-title") || strncmp(p, g_sb_pre, lp) ||
	    strncmp(p + lp, g_title_id, li) || strncmp(p + lp + li, "_000", 4))
		return 0;
	return lp + li + 4;
}

/* "/mnt/sandbox/<own id>_000/app0[/...]" is rewritten in place to "/app0[/...]", so every call gives
 * it /app0's rules (read only, EROFS for a write). Each use is logged with both paths. The result is
 * never longer than the input. */
static void sandbox_alias(char *p)
{
	size_t l = sandbox_own(p);
	if (!l || strncmp(p + l, "/app0", 5))
		return;
	const char *rest = p + l + 5;
	if (*rest && *rest != '/')
		return;
	printf("[file] \"%s\" is the title's own package under /mnt/sandbox: read as \"/app0%s\"\n", p, rest);
	memmove(p + 5, rest, strlen(rest) + 1);
	memcpy(p, "/app0", 5);
}

/* The folders the alias passes through, "/mnt", "/mnt/sandbox", "/mnt/sandbox/<own id>_000" (trailing
 * slashes allowed): on FreeBSD a path resolves only through folders the kernel can look up, so they
 * exist for stat / lstat / access, read only, with /app0's attributes (no source gives their own).
 * Listing or opening them stays ENOENT (unknown; the PROPOSAL's open point). */
static bool sandbox_parent(const char *p)
{
	size_t n = strlen(p);
	while (n > 1 && p[n - 1] == '/')
		n--;
	if (!g_title_id[0] || !strcmp(g_title_id, "unknown-title"))
		return false;
	size_t own = sandbox_own(p);
	return (n == 4 && !strncmp(p, "/mnt", 4)) || (n == 12 && !strncmp(p, "/mnt/sandbox", 12)) ||
	       (own && n == own);
}

/* the path checks every call shares: null EFAULT, empty ENOENT, the length limits, '\\' as '/';
 * the normalised copy in p (PATH_MAX_PS5 bytes) */
static int normalize(const char *path, char *p)
{
	pthread_once(&g_mount_once, mount_init);
	if (!path)
		return -BSD_EFAULT;
	if (!path[0])
		return -BSD_ENOENT;
	size_t n = strnlen(path, PATH_MAX_PS5);
	if (n >= PATH_MAX_PS5)
		return -BSD_ENAMETOOLONG;
	for (size_t i = 0; i <= n; i++)
		p[i] = path[i] == '\\' ? '/' : path[i];
	for (const char *c = p; *c;) {      /* component length */
		size_t l = strcspn(c, "/");
		if (l > NAME_MAX_PS5)
			return -BSD_ENAMETOOLONG;
		c += l + (c[l] == '/');
	}
	sandbox_alias(p);
	return 0;
}

static bool is_dev(const char *p)
{
	return !strcmp(p, "/dev/null") || !strcmp(p, "/dev/random") || !strcmp(p, "/dev/urandom");
}

/* the relative part under /app0 ("." for the root), or NULL when the path is not under /app0 */
static const char *app0_rel(const char *p)
{
	if (strncmp(p, "/app0", 5) || (p[5] && p[5] != '/'))
		return NULL;
	const char *rel = p + 5;
	while (*rel == '/')
		rel++;
	return *rel ? rel : ".";
}

/* openat2 under /app0 with the case-insensitive fallback */
static long app0_openat(const char *p, const char *rel, int lf, int mode)
{
	long fd = openat2_beneath(g_app0_fd, rel, lf, mode);
	if (fd < 0 && errno == ENOENT) {
		char folded[PATH_MAX_PS5];
		if (!fold_case(g_app0_fd, rel, folded, sizeof folded)) {
			printf("[file] \"%s\" found as \"/app0/%s\" (case-insensitive match)\n", p, folded);
			fd = openat2_beneath(g_app0_fd, folded, lf, mode);
		} else if (errno != EMFILE && errno != ENFILE) {  /* no descriptor to look with is not "no file" */
			errno = ENOENT;
		}
	}
	return fd;
}

/* descriptors opened under /app0 (stat: read only). A number's mark is cleared before the number is
 * given back (every close of a do_open descriptor goes through do_close or ariel_file_close_ro), so
 * a free number never carries one, whatever opens it next: a device, a socket, a pipe. A duplicate
 * is the same open file (dup(2)) and takes its source's mark (ariel_file_duplicated) */
static _Atomic unsigned char g_fd_app0[65536];

static void set_app0_mark(int fd, bool on)
{
	if (fd >= 0 && fd < (int)sizeof g_fd_app0)
		g_fd_app0[fd] = on;
}

/* kernel_socket.c (fcntl's duplications): `to` is now the open file of `from` */
void ariel_file_duplicated(int from, int to)
{
	set_app0_mark(to, from >= 0 && from < (int)sizeof g_fd_app0 && g_fd_app0[from]);
}

/* resolve and open; a FreeBSD errno (negative) or the Linux descriptor */
/* the files the title opened so far and the last one (ariel-run's live status) */
static pthread_mutex_t g_open_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned g_opens;
static char g_last_open[256];

static void opened(const char *p)
{
	pthread_mutex_lock(&g_open_lock);
	g_opens++;
	snprintf(g_last_open, sizeof g_last_open, "%.255s", p);
	pthread_mutex_unlock(&g_open_lock);
}

unsigned ariel_file_opens(char *last, size_t n)
{
	pthread_mutex_lock(&g_open_lock);
	unsigned c = g_opens;
	snprintf(last, n, "%s", g_last_open);
	pthread_mutex_unlock(&g_open_lock);
	return c;
}

static int do_open(const char *path, int flags, int mode)
{
	char p[PATH_MAX_PS5];
	int e = normalize(path, p);
	if (e)
		return e;
	int lf;
	e = linux_flags(flags, &lf);
	if (e)
		return e;
	if (is_dev(p)) {
		int fd = open(p, strcmp(p, "/dev/null") ? (lf & ~(O_ACCMODE | O_CREAT | O_TRUNC)) | O_RDONLY : lf, mode);
		return fd < 0 ? -bsd_errno(errno) : fd;
	}
	const char *rel = app0_rel(p), *wrel;
	int wfd = writable_rel(p, &wrel);
	if (wfd >= 0) {
		long fd = openat2_beneath(wfd, wrel, lf, mode);
		int b = fd < 0 ? bsd_errno(errno) : 0;
		if (fd >= 0 && (lf & O_CREAT))
			ariel_root_own_fd((int)fd);
		printf("[file] open \"%s\" flags %#x -> %s%ld\n", p, flags, fd < 0 ? "FreeBSD errno " : "fd ", fd < 0 ? (long)b : fd);
		if (fd >= 0)
			opened(p);
		return fd < 0 ? -b : (int)fd;
	}
	if (!rel) {
		printf("[file] open \"%s\": no mount for this path (ENOENT)\n", p);
		return -BSD_ENOENT;
	}
	if ((flags & F_ACCMODE) || (flags & (F_CREAT | F_TRUNC))) {
		printf("[file] open \"%s\" flags %#x: a write under /app0, refused (EROFS)\n", p, flags);
		return -BSD_EROFS;
	}
	if (g_app0_fd < 0)
		return -BSD_ENOENT;
	long fd = app0_openat(p, rel, lf, mode);
	if (fd < 0) {
		int b = bsd_errno(errno);
		printf("[file] open \"%s\" flags %#x: Linux errno %d -> %d\n", p, flags, errno, b);
		return -b;
	}
	printf("[file] open \"%s\" flags %#x -> fd %ld\n", p, flags, fd);
	opened(p);
	set_app0_mark((int)fd, true);
	return (int)fd;
}

/* kernel_apr.c, share.c: open a title path read only through the same mounts; the Linux descriptor or
 * a negative FreeBSD errno. It is closed with ariel_file_close_ro, never close(2) */
int ariel_file_open_ro(const char *path)
{
	return do_open(path, 0, 0);
}

/* kernel_apr.c: whether a descriptor of ariel_file_open_ro is a file under /app0 */
bool ariel_file_is_app0(int fd)
{
	return fd >= 0 && fd < (int)sizeof g_fd_app0 && g_fd_app0[fd];
}

/* kernel_apr.c: open again, by its Linux path, a file ariel_file_open_ro has opened before (app0: what
 * ariel_file_is_app0 answered then); the descriptor or a negative Linux errno. Not logged and not
 * counted: the title opens nothing here. O_NONBLOCK: a FIFO now in the file's place must not hang the
 * open; a regular file ignores it (open(2)) */
int ariel_file_open_host_ro(const char *host, bool app0)
{
	int fd = open(host, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	if (fd < 0)
		return -errno;
	set_app0_mark(fd, app0);
	return fd;
}

void ariel_file_close_ro(int fd)
{
	set_app0_mark(fd, false);
	close(fd);
}

int sceKernelOpen(const char *path, int flags, uint16_t mode)
{
	ARIEL_CALL("\"%s\", %#x, %#o", path ? path : "(null)", flags, mode);
	int r = do_open(path, flags, mode);
	return r < 0 ? (int)sce_fail(-r) : r;
}

static int posix_int(int r)
{
	if (r < 0) {
		ariel_thread()->errno_bsd = -r;
		return -1;
	}
	return r;
}

/* open and _open (one function, files-posix.md): the mode is used only with O_CREAT (SysV passes the
 * third argument in a register whether or not the variadic caller gave one) */
int ariel_open(const char *path, int flags, int mode)
{
	ARIEL_CALL("\"%s\", %#x, %#o", path ? path : "(null)", flags, (flags & F_CREAT) ? mode : 0);
	return posix_int(do_open(path, flags, (flags & F_CREAT) ? mode : 0));
}

/* ---- close and read ---- */

static int do_close(int d)
{
	if (d >= 0 && d <= 2)
		return -BSD_EPERM;
	/* its read / write events go first, as the reference's close (Stdio.cpp:964, before the host
	 * close), so a number the host reuses at once never loses a new event (title-e-lot2.md) */
	ariel_equeue_descriptor_closed(d);
	set_app0_mark(d, false);        /* before the number is free: another thread may get it at once */
	if (close(d))
		return -bsd_errno(errno);
	return 0;
}

int sceKernelClose(int d)
{
	ARIEL_CALL_HOT("%d", d);
	int r = do_close(d);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

int ariel_close(int d)
{
	ARIEL_CALL_HOT("%d", d);
	return posix_int(do_close(d));
}

static int64_t do_read(int d, void *buf, size_t n)
{
	if (n > INT64_MAX)
		return -BSD_EINVAL;
	if (!buf && n)
		return fcntl(d, F_GETFD) < 0 ? -9 /* EBADF */ : -BSD_EFAULT;
	ssize_t r = read(d, buf, n);
	return r < 0 ? -bsd_errno(errno) : r;
}

int64_t sceKernelRead(int d, void *buf, size_t n)
{
	ARIEL_CALL_HOT("%d, %p, %#zx", d, buf, n);
	int64_t r = do_read(d, buf, n);
	return r < 0 ? sce_fail((int)-r) : r;
}

int64_t ariel_read(int d, void *buf, size_t n)
{
	ARIEL_CALL_HOT("%d, %p, %#zx", d, buf, n);
	int64_t r = do_read(d, buf, n);
	if (r < 0) {
		ariel_thread()->errno_bsd = (int)-r;
		return -1;
	}
	return r;
}

/* sceKernelPread (AnyPS5 6c1efc7 File/src/Stdio.cpp:1765-1775): a read at an offset that leaves the
 * file position alone; a negative offset EINVAL, a null buffer with bytes EFAULT
 * (PositionedArgumentError), a directory EISDIR (the host's pread answers EISDIR itself) */
int64_t sceKernelPread(int d, void *buf, size_t n, int64_t off)
{
	ARIEL_CALL_HOT("%d, %p, %#zx, %lld", d, buf, n, (long long)off);
	int e = 0;
	if (n > INT64_MAX || off < 0)
		e = BSD_EINVAL;
	else if (!buf && n)
		e = fcntl(d, F_GETFD) < 0 ? 9 /* EBADF */ : BSD_EFAULT;
	if (e)
		return sce_fail(e);
	ssize_t r = pread(d, buf, n, (off_t)off);
	return r < 0 ? sce_fail(bsd_errno(errno)) : r;
}

/* ---- lseek ---- */

static int64_t do_lseek(int d, int64_t off, int whence)
{
	if (whence < 0 || whence > 2)       /* SEEK_SET / CUR / END: the same 0-2 on Linux */
		return -BSD_EINVAL;
	off_t r = lseek(d, (off_t)off, whence);
	return r < 0 ? -bsd_errno(errno) : (int64_t)r;
}

int64_t sceKernelLseek(int d, int64_t off, int whence)
{
	ARIEL_CALL_HOT("%d, %lld, %d", d, (long long)off, whence);
	int64_t r = do_lseek(d, off, whence);
	return r < 0 ? sce_fail((int)-r) : r;
}

int64_t ariel_lseek(int d, int64_t off, int whence)
{
	ARIEL_CALL_HOT("%d, %lld, %d", d, (long long)off, whence);
	int64_t r = do_lseek(d, off, whence);
	if (r < 0) {
		ariel_thread()->errno_bsd = (int)-r;
		return -1;
	}
	return r;
}

/* ---- stat ---- */

/* FreeBSD amd64 struct stat, pre-ino64 (files-model.md "stat layout"; AnyPS5 SceTypes.hpp:212-230, Kyty
 * FileSystem.h:15-36; the offsets by natural alignment, asserted here) */
struct ps5_ts { int64_t tv_sec, tv_nsec; };
struct ps5_stat {
	uint32_t st_dev, st_ino;
	uint16_t st_mode, st_nlink;
	uint32_t st_uid, st_gid, st_rdev;
	struct ps5_ts st_atim, st_mtim, st_ctim;
	int64_t st_size, st_blocks;
	uint32_t st_blksize, st_flags, st_gen;
	int32_t st_lspare;
	struct ps5_ts st_birthtim;
};
_Static_assert(__builtin_offsetof(struct ps5_stat, st_atim) == 0x18, "files-model.md stat layout");
_Static_assert(__builtin_offsetof(struct ps5_stat, st_size) == 0x48, "files-model.md stat layout");
_Static_assert(__builtin_offsetof(struct ps5_stat, st_blksize) == 0x58, "files-model.md stat layout");
_Static_assert(__builtin_offsetof(struct ps5_stat, st_birthtim) == 0x68, "files-model.md stat layout");
_Static_assert(sizeof(struct ps5_stat) == 0x78, "files-model.md stat layout");

/* Linux stat to FreeBSD's pre-ino64 layout above: 32-bit dev / ino / rdev, 16-bit nlink, times
 * with nanoseconds, ctime as the birth time; under /app0 the write bits cleared (0444 / 0555 with
 * the type, files-model.md). st_blksize 0x10000 for every directory is Ariel's own choice
 * (research/clean-room/kernel_file.md C6: a third party's PS4 report; it only sizes a title's
 * listing buffer, any value of at least one record works; a PS5 measurement replaces it). */
static void to_ps5(const struct stat *s, struct ps5_stat *o, bool app0)
{
	memset(o, 0, sizeof *o);
	o->st_dev = (uint32_t)s->st_dev;
	o->st_ino = (uint32_t)s->st_ino;
	o->st_mode = (uint16_t)s->st_mode;
	if (app0)
		o->st_mode = (uint16_t)((s->st_mode & S_IFMT) | (S_ISDIR(s->st_mode) ? 0555 : 0444));
	o->st_nlink = (uint16_t)s->st_nlink;
	o->st_uid = s->st_uid;
	o->st_gid = s->st_gid;
	o->st_rdev = (uint32_t)s->st_rdev;
	o->st_atim = (struct ps5_ts){ s->st_atim.tv_sec, s->st_atim.tv_nsec };
	o->st_mtim = (struct ps5_ts){ s->st_mtim.tv_sec, s->st_mtim.tv_nsec };
	o->st_ctim = (struct ps5_ts){ s->st_ctim.tv_sec, s->st_ctim.tv_nsec };
	o->st_birthtim = o->st_ctim;
	o->st_size = s->st_size;
	o->st_blocks = s->st_blocks;
	o->st_blksize = S_ISDIR(s->st_mode) ? 0x10000u : (uint32_t)s->st_blksize;
}

static int do_fstat(int d, struct ps5_stat *sb)
{
	struct stat s;
	if (fstat(d, &s))
		return -bsd_errno(errno);
	if (!sb)
		return -BSD_EFAULT;
	to_ps5(&s, sb, d >= 0 && d < (int)sizeof g_fd_app0 && g_fd_app0[d]);
	return 0;
}

/* kernel_apr.c (sceKernelAprGetFileStat): the same structure for a descriptor it holds, no call
 * logged; 0, or a FreeBSD errno with *out left alone */
int ariel_file_stat_fd(int fd, struct ps5_stat *out)
{
	struct ps5_stat st;
	int r = do_fstat(fd, &st);
	if (r < 0)
		return -r;
	*out = st;
	return 0;
}

int sceKernelFstat(int d, struct ps5_stat *sb)
{
	ARIEL_CALL_HOT("%d, %p", d, (void *)sb);
	int r = do_fstat(d, sb);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

/* fstat (libScePosix; Il2cppUserAssemblies.prx imports it): EBADF before EFAULT, -1 + errno
 * (AnyPS5 Stdio.cpp:1101-1115) */
int ariel_fstat(int d, struct ps5_stat *sb)
{
	ARIEL_CALL_HOT("%d, %p", d, (void *)sb);
	return posix_int(do_fstat(d, sb));
}

/* follow false: lstat, a symbolic link itself (O_PATH | O_NOFOLLOW opens the link, fstat reads it) */
static int do_stat_follow(const char *path, struct ps5_stat *sb, bool follow)
{
	char p[PATH_MAX_PS5];
	int e = normalize(path, p);
	if (e)
		return e;
	struct stat s;
	const char *rel = app0_rel(p), *wrel;
	int wfd = writable_rel(p, &wrel);
	int of = O_PATH | O_CLOEXEC | (follow ? 0 : O_NOFOLLOW);
	if (wfd >= 0) {
		long fd = openat2_beneath(wfd, wrel, of, 0);
		if (fd < 0)
			return -bsd_errno(errno);
		int r = fstat((int)fd, &s);
		close((int)fd);
		if (r)
			return -bsd_errno(errno);
	} else if (is_dev(p)) {
		if (follow ? stat(p, &s) : lstat(p, &s))
			return -bsd_errno(errno);
	} else if (rel && g_app0_fd >= 0) {
		long fd = app0_openat(p, rel, of, 0);
		if (fd < 0)
			return -bsd_errno(errno);
		int r = fstat((int)fd, &s);
		close((int)fd);
		if (r)
			return -bsd_errno(errno);
	} else if (g_app0_fd >= 0 && sandbox_parent(p)) {
		if (fstat(g_app0_fd, &s))        /* /app0's attributes (sandbox_parent) */
			return -bsd_errno(errno);
		printf("[file] stat \"%s\": a folder the /mnt/sandbox alias passes through (/app0's attributes)\n", p);
	} else {
		printf("[file] stat \"%s\": no mount for this path (ENOENT)\n", p);
		return -BSD_ENOENT;
	}
	if (!sb)
		return -BSD_EFAULT;
	to_ps5(&s, sb, rel != NULL || sandbox_parent(p));
	return 0;
}

static int do_stat(const char *path, struct ps5_stat *sb)
{
	return do_stat_follow(path, sb, true);
}

int sceKernelStat(const char *path, struct ps5_stat *sb)
{
	ARIEL_CALL_HOT("\"%s\", %p", path ? path : "(null)", (void *)sb);
	int r = do_stat(path, sb);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

/* stat: a null sb is EFAULT before the path is read (AnyPS5 Stdio.cpp:1263-1269) */
int ariel_stat(const char *path, struct ps5_stat *sb)
{
	ARIEL_CALL_HOT("\"%s\", %p", path ? path : "(null)", (void *)sb);
	return posix_int(sb ? do_stat(path, sb) : -BSD_EFAULT);
}

/* ---- directory listing (files-sce.md: sceKernelGetdents, sceKernelGetdirentries) ---- */

/* FreeBSD's pre-ino64 struct dirent as both sources write it (AnyPS5 6c1efc7 File/src/Stdio.cpp:
 * 1492-1547, Kyty 4733b7e Kernel/FileSystem.cpp:867-927): u32 d_fileno, u16 d_reclen, u8 d_type,
 * u8 d_namlen, the name and a 0. AnyPS5's records are packed to 4 bytes, Kyty's are 512; Ariel
 * takes AnyPS5's (the newer, PS5 one; which the console writes is not known). DT_ values are the
 * same numbers on both systems (DT_DIR 4, DT_REG 8, DT_LNK 10). */
#define DIRENT_HDR 8

/* Clean-room rewrite from research/clean-room/kernel_file.md section 3.1 (FreeBSD 11
 * sys/sys/dirent.h, ufs_readdir, kern_getdirentries; Linux getdents64(2), lseek(2)). */

/* one Linux record as getdents64(2) documents it */
struct host_dirent64 {
	uint64_t ino;
	int64_t next;             /* the position after this entry */
	uint16_t reclen;
	uint8_t type;
	char name[];
};

/* a mode's file type as a DT_ value: FreeBSD's DT_ numbers are the S_IFMT bits shifted by 12
 * (sys/sys/dirent.h IFTODT), the same on Linux */
static uint8_t dt_of_mode(mode_t m)
{
	return (uint8_t)((m & S_IFMT) >> 12);
}

/* the type reported for one entry of directory d (spec 3.1 "Fields"): the host's when it gives one,
 * else the entry's own (not following a link); under /app0 a link reads as its target's type, a
 * dangling one stays DT_LNK */
static uint8_t listed_type(int d, const char *name, uint8_t host_type)
{
	uint8_t t = host_type;
	struct stat s;
	if (t == DT_UNKNOWN && !fstatat(d, name, &s, AT_SYMLINK_NOFOLLOW))
		t = dt_of_mode(s.st_mode);
	if (t == DT_LNK && d < (int)sizeof g_fd_app0 && g_fd_app0[d] && !fstatat(d, name, &s, 0))
		t = dt_of_mode(s.st_mode);
	return t;
}

/* the record size for a name of n bytes: the header, the name and its NUL, rounded up to 4
 * (FreeBSD _GENERIC_DIRSIZ) */
static int ps5_reclen(size_t n)
{
	return (int)((DIRENT_HDR + n + 1 + 3) & ~(size_t)3);
}

/* The listing behind sceKernelGetdirentries, sceKernelGetdents and getdents: the byte count, 0 at
 * the end, or a negative FreeBSD errno. Checks in FreeBSD's order (decision D1 (a)): the descriptor
 * (EBADF) and that it is a directory (EINVAL), then the size (EINVAL) and the buffer (EFAULT). Only
 * entries copied whole move the position; on an error it stays where it was and *basep is left
 * alone. */
static int do_getdirentries(int d, char *buf, int nbytes, int64_t *basep)
{
	struct stat ds;
	if (fstat(d, &ds))
		return -bsd_errno(errno);
	if (!S_ISDIR(ds.st_mode))
		return -BSD_EINVAL;
	if (nbytes <= 0)
		return -BSD_EINVAL;
	if (!buf)
		return -BSD_EFAULT;
	off_t start = lseek(d, 0, SEEK_CUR);
	if (start < 0)
		return -bsd_errno(errno);

	_Alignas(8) char host[8192];
	int out = 0, err = 0;
	off_t resume = start;          /* the position after the last entry copied */
	bool full = false;
	while (!full) {
		long got = syscall(SYS_getdents64, d, host, sizeof host);
		if (got < 0) {
			err = bsd_errno(errno);
			break;
		}
		if (got == 0)
			break;
		for (long o = 0; o < got;) {
			const struct host_dirent64 *e = (const void *)(host + o);
			o += e->reclen;
			size_t n = strlen(e->name);
			if (n > NAME_MAX_PS5) {
				if (!out)
					err = BSD_ENAMETOOLONG;
				full = true;
				break;
			}
			int rl = ps5_reclen(n);
			if (rl > nbytes - out) {
				if (!out)
					err = BSD_EINVAL;
				full = true;
				break;
			}
			char *r = buf + out;
			uint32_t fileno = (uint32_t)e->ino;        /* stat's st_ino truncation */
			uint16_t reclen = (uint16_t)rl;
			memcpy(r, &fileno, 4);
			memcpy(r + 4, &reclen, 2);
			r[6] = (char)listed_type(d, e->name, e->type);
			r[7] = (char)n;
			memcpy(r + DIRENT_HDR, e->name, n);
			memset(r + DIRENT_HDR + n, 0, (size_t)rl - DIRENT_HDR - n);
			out += rl;
			resume = (off_t)e->next;
		}
	}
	/* getdents64 reads ahead: put the position back on the first entry not returned */
	if (lseek(d, out ? resume : start, SEEK_SET) < 0 && !err)
		err = bsd_errno(errno);
	if (!out && err)
		return -err;
	if (basep)
		*basep = (int64_t)start;
	return out;
}

int sceKernelGetdirentries(int d, char *buf, int nbytes, int64_t *basep)
{
	ARIEL_CALL_HOT("%d, %p, %d, %p", d, (void *)buf, nbytes, (void *)basep);
	int r = do_getdirentries(d, buf, nbytes, basep);
	return r < 0 ? (int)sce_fail(-r) : r;
}

/* AnyPS5 Stdio.cpp:1549-1551, Kyty FileSystem.cpp:929-934: getdirentries without the base */
int sceKernelGetdents(int d, char *buf, int nbytes)
{
	ARIEL_CALL_HOT("%d, %p, %d", d, (void *)buf, nbytes);
	int r = do_getdirentries(d, buf, nbytes, NULL);
	return r < 0 ? (int)sce_fail(-r) : r;
}

/* getdents, the POSIX row (Hb, Hc): sceKernelGetdents with -1 and the title's errno for a failure
 * (AnyPS5 5e58891 libkernel/File/src/Stdio.cpp:1654-1656, PosixResult :618-620; level 3) */
int ariel_getdents(int d, char *buf, int nbytes)
{
	ARIEL_CALL_HOT("%d, %p, %d", d, (void *)buf, nbytes);
	return posix_int(do_getdirentries(d, buf, nbytes, NULL));
}

/* ---- changes to the tree: unlink, rmdir, rename, truncate, chmod, utimes (files.md) ---- */

#define BSD_EBUSY   16
#define BSD_EXDEV   18

/* The parent of a path in a writable mount, opened beneath the mount root, and the last name.
 * Under /app0 EROFS (as mkdir), no mount ENOENT, the mount root itself EBUSY (FreeBSD's answer for
 * a mount point; not in the sources), a last component "." or ".." EINVAL (AnyPS5 RenameDot.hpp).
 * Trailing slashes are dropped. Returns the parent fd (the caller closes it), or a -errno. */
static int parent_of(const char *op, const char *path, char *p, char *name, int *root_out)
{
	int e = normalize(path, p);
	if (e)
		return e;
	size_t n = strlen(p);
	while (n > 1 && p[n - 1] == '/')
		p[--n] = 0;
	const char *rel;
	int root = writable_rel(p, &rel);
	if (root < 0) {
		if (app0_rel(p)) {
			printf("[file] %s \"%s\": under /app0, refused (EROFS)\n", op, p);
			return -BSD_EROFS;
		}
		printf("[file] %s \"%s\": no mount for this path (ENOENT)\n", op, p);
		return -BSD_ENOENT;
	}
	if (!strcmp(rel, "."))
		return -BSD_EBUSY;
	char parent[PATH_MAX_PS5];
	snprintf(parent, sizeof parent, "%s", rel);
	char *slash = strrchr(parent, '/');
	if (slash) {
		*slash = 0;
		snprintf(name, NAME_MAX_PS5 + 1, "%.255s", slash + 1);
	} else {
		snprintf(name, NAME_MAX_PS5 + 1, "%.255s", parent);
		snprintf(parent, sizeof parent, ".");
	}
	if (!strcmp(name, ".") || !strcmp(name, ".."))
		return -BSD_EINVAL;
	if (root_out)
		*root_out = root;
	long dfd = openat2_beneath(root, parent, O_PATH | O_DIRECTORY | O_CLOEXEC, 0);
	return dfd < 0 ? -bsd_errno(errno) : (int)dfd;
}

/* unlink: a directory EPERM (Linux EISDIR; FreeBSD's answer, both sources, files.md) */
static int do_unlink(const char *path)
{
	char p[PATH_MAX_PS5], name[NAME_MAX_PS5 + 1];
	int dfd = parent_of("unlink", path, p, name, NULL);
	if (dfd < 0)
		return dfd;
	int r = unlinkat(dfd, name, 0), err = errno;
	close(dfd);
	printf("[file] unlink \"%s\" -> %s\n", p, r ? strerror(err) : "removed");
	if (r)
		return err == EISDIR ? -BSD_EPERM : -bsd_errno(err);
	return 0;
}

int sceKernelUnlink(const char *path)
{
	ARIEL_CALL("\"%s\"", path ? path : "(null)");
	int r = do_unlink(path);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

int ariel_unlink(const char *path)
{
	ARIEL_CALL("\"%s\"", path ? path : "(null)");
	return posix_int(do_unlink(path));
}

/* rmdir: not empty ENOTEMPTY (Linux ENOTEMPTY or EEXIST), a link or a file ENOTDIR */
static int do_rmdir(const char *path)
{
	char p[PATH_MAX_PS5], name[NAME_MAX_PS5 + 1];
	int dfd = parent_of("rmdir", path, p, name, NULL);
	if (dfd < 0)
		return dfd;
	int r = unlinkat(dfd, name, AT_REMOVEDIR), err = errno;
	close(dfd);
	printf("[file] rmdir \"%s\" -> %s\n", p, r ? strerror(err) : "removed");
	if (r)
		return err == EEXIST ? -66 /* ENOTEMPTY */ : -bsd_errno(err);
	return 0;
}

int sceKernelRmdir(const char *path)
{
	ARIEL_CALL("\"%s\"", path ? path : "(null)");
	int r = do_rmdir(path);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

int ariel_rmdir(const char *path)
{
	ARIEL_CALL("\"%s\"", path ? path : "(null)");
	return posix_int(do_rmdir(path));
}

/* rename: both paths in writable mounts; two different mounts EXDEV (the folders share one host
 * file system, so the check is Ariel's: the console's mounts are separate file systems) */
static int do_rename(const char *from, const char *to)
{
	char pf[PATH_MAX_PS5], pt[PATH_MAX_PS5], nf[NAME_MAX_PS5 + 1], nt[NAME_MAX_PS5 + 1];
	int rf = -1, rt = -1;
	int df = parent_of("rename", from, pf, nf, &rf);
	if (df < 0)
		return df;
	int dt = parent_of("rename", to, pt, nt, &rt);
	if (dt < 0) {
		close(df);
		return dt;
	}
	int r = -1, err = EXDEV;
	if (rf == rt) {
		r = renameat(df, nf, dt, nt);
		err = errno;
	}
	close(df);
	close(dt);
	printf("[file] rename \"%s\" -> \"%s\": %s\n", pf, pt, r ? strerror(err) : "done");
	return r ? -bsd_errno(err) : 0;
}

/* sceKernelRename: a null source EFAULT first (AnyPS5 Stdio.cpp:1886-1890) */
int sceKernelRename(const char *from, const char *to)
{
	ARIEL_CALL("\"%s\", \"%s\"", from ? from : "(null)", to ? to : "(null)");
	int r = do_rename(from, to);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

int ariel_rename(const char *from, const char *to)
{
	ARIEL_CALL("\"%s\", \"%s\"", from ? from : "(null)", to ? to : "(null)");
	return posix_int(do_rename(from, to));
}

/* truncate by path: a negative length EINVAL, a directory EISDIR (AnyPS5 Stdio.cpp:1986-2014) */
static int do_truncate(const char *path, int64_t len)
{
	if (len < 0)
		return -BSD_EINVAL;
	char p[PATH_MAX_PS5], name[NAME_MAX_PS5 + 1];
	int dfd = parent_of("truncate", path, p, name, NULL);
	if (dfd < 0)
		return dfd;
	int fd = openat(dfd, name, O_WRONLY | O_CLOEXEC), err = errno;
	close(dfd);
	if (fd < 0)
		return -bsd_errno(err);
	int r = ftruncate(fd, (off_t)len);
	err = errno;
	close(fd);
	return r ? -bsd_errno(err) : 0;
}

int sceKernelTruncate(const char *path, int64_t len)
{
	ARIEL_CALL("\"%s\", %lld", path ? path : "(null)", (long long)len);
	int r = do_truncate(path, len);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

static int do_chmod(const char *path, int mode)
{
	char p[PATH_MAX_PS5], name[NAME_MAX_PS5 + 1];
	int dfd = parent_of("chmod", path, p, name, NULL);
	if (dfd < 0)
		return dfd;
	int r = fchmodat(dfd, name, (mode_t)(mode & 07777), 0), err = errno;
	close(dfd);
	return r ? -bsd_errno(err) : 0;
}

int sceKernelChmod(const char *path, uint16_t mode)
{
	ARIEL_CALL("\"%s\", %#o", path ? path : "(null)", mode);
	int r = do_chmod(path, mode);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

int ariel_chmod(const char *path, int mode)
{
	ARIEL_CALL("\"%s\", %#o", path ? path : "(null)", mode);
	return posix_int(do_chmod(path, mode));
}

/* FreeBSD struct timeval {int64 tv_sec; int64 tv_usec} (AnyPS5 SceTypes.hpp:48-51); null = now;
 * tv_usec outside 0..999999 EINVAL (Stdio.cpp:1975-1984) */
struct ps5_timeval { int64_t tv_sec, tv_usec; };

static int to_timespecs(const struct ps5_timeval *tv, struct timespec ts[2])
{
	for (int i = 0; i < 2; i++) {
		if (tv[i].tv_usec < 0 || tv[i].tv_usec > 999999)
			return -BSD_EINVAL;
		ts[i].tv_sec = (time_t)tv[i].tv_sec;
		ts[i].tv_nsec = (long)(tv[i].tv_usec * 1000);
	}
	return 0;
}

static int do_utimes(const char *path, const struct ps5_timeval *tv)
{
	struct timespec ts[2];
	if (tv) {
		int e = to_timespecs(tv, ts);
		if (e)
			return e;
	}
	char p[PATH_MAX_PS5], name[NAME_MAX_PS5 + 1];
	int dfd = parent_of("utimes", path, p, name, NULL);
	if (dfd < 0)
		return dfd;
	int r = utimensat(dfd, name, tv ? ts : NULL, 0), err = errno;
	close(dfd);
	return r ? -bsd_errno(err) : 0;
}

int sceKernelUtimes(const char *path, const struct ps5_timeval *tv)
{
	ARIEL_CALL("\"%s\", %p", path ? path : "(null)", (const void *)tv);
	int r = do_utimes(path, tv);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

/* truncate, the POSIX row (Hb, Hc): sceKernelTruncate's checks, -1 and the errno (AnyPS5 5e58891
 * Stdio.cpp:2117-2123) */
int ariel_truncate(const char *path, int64_t len)
{
	ARIEL_CALL("\"%s\", %lld", path ? path : "(null)", (long long)len);
	return posix_int(do_truncate(path, len));
}

int ariel_utimes(const char *path, const struct ps5_timeval *tv)
{
	ARIEL_CALL("\"%s\", %p", path ? path : "(null)", (const void *)tv);
	return posix_int(do_utimes(path, tv));
}

/* ---- the same on an open descriptor: ftruncate, fsync, fchmod, futimes, pwrite ---- */

static bool fd_app0(int d)
{
	return d >= 0 && d < (int)sizeof g_fd_app0 && g_fd_app0[d];
}

/* ftruncate: a negative length, a directory or a socket EINVAL (AnyPS5 Stdio.cpp:1121-1143) */
static int do_ftruncate(int d, int64_t len)
{
	struct stat s;
	if (fstat(d, &s))
		return -bsd_errno(errno);
	if (len < 0 || S_ISDIR(s.st_mode) || S_ISSOCK(s.st_mode))
		return -BSD_EINVAL;
	return ftruncate(d, (off_t)len) ? -bsd_errno(errno) : 0;
}

int sceKernelFtruncate(int d, int64_t len)
{
	ARIEL_CALL("%d, %lld", d, (long long)len);
	int r = do_ftruncate(d, len);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

int ariel_ftruncate(int d, int64_t len)
{
	ARIEL_CALL("%d, %lld", d, (long long)len);
	return posix_int(do_ftruncate(d, len));
}

/* fsync: a socket EINVAL (AnyPS5 Stdio.cpp:1329-1339; Linux answers EINVAL itself) */
static int do_fsync(int d)
{
	return fsync(d) ? -bsd_errno(errno) : 0;
}

int sceKernelFsync(int d)
{
	ARIEL_CALL_HOT("%d", d);
	int r = do_fsync(d);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

/* fdatasync (libkernel 30Rh4ixbKy4): fsync's checks and error mapping over the host's
 * fdatasync(2) (AnyPS5-6c1efc7 Stdio.cpp:1341-1353: a socket or a kqueue EINVAL, then ::fdatasync
 * and the errno as an SCE code; FreeBSD fdatasync(2): the file's data and the metadata needed to
 * read it back). Linux answers EINVAL for a socket and EBADF for a closed descriptor itself. */
int sceKernelFdatasync(int d)
{
	ARIEL_CALL_HOT("%d", d);
	return fdatasync(d) ? (int)sce_fail(bsd_errno(errno)) : 0;
}

int ariel_fsync(int d)
{
	ARIEL_CALL_HOT("%d", d);
	return posix_int(do_fsync(d));
}

/* fchmod: mode & 07777; a descriptor opened under /app0 EROFS (files-model.md), a socket EINVAL */
static int do_fchmod(int d, int mode)
{
	struct stat s;
	if (fstat(d, &s))
		return -bsd_errno(errno);
	if (S_ISSOCK(s.st_mode) || S_ISFIFO(s.st_mode))
		return -BSD_EINVAL;
	if (fd_app0(d))
		return -BSD_EROFS;
	return fchmod(d, (mode_t)(mode & 07777)) ? -bsd_errno(errno) : 0;
}

int sceKernelFchmod(int d, uint16_t mode)
{
	ARIEL_CALL("%d, %#o", d, mode);
	int r = do_fchmod(d, mode);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

int ariel_fchmod(int d, int mode)
{
	ARIEL_CALL("%d, %#o", d, mode);
	return posix_int(do_fchmod(d, mode));
}

/* futimes (libScePosix): utimes on a descriptor; under /app0 EROFS */
int ariel_futimes(int d, const struct ps5_timeval *tv)
{
	ARIEL_CALL("%d, %p", d, (const void *)tv);
	struct timespec ts[2];
	int e = tv ? to_timespecs(tv, ts) : 0;
	if (!e && fcntl(d, F_GETFD) < 0)
		e = -bsd_errno(errno);
	if (!e && fd_app0(d))
		e = -BSD_EROFS;
	if (!e && futimens(d, tv ? ts : NULL))
		e = -bsd_errno(errno);
	return posix_int(e);
}

/* sceKernelPwrite (files-sce.md: pread's checks; AnyPS5 Stdio.cpp:1777-1785) */
int64_t sceKernelPwrite(int d, const void *buf, size_t n, int64_t off)
{
	ARIEL_CALL_HOT("%d, %p, %#zx, %lld", d, buf, n, (long long)off);
	int e = 0;
	if (n > INT64_MAX || off < 0)
		e = BSD_EINVAL;
	else if (!buf && n)
		e = fcntl(d, F_GETFD) < 0 ? 9 /* EBADF */ : BSD_EFAULT;
	if (e)
		return sce_fail(e);
	ssize_t r = pwrite(d, buf, n, (off_t)off);
	return r < 0 ? sce_fail(bsd_errno(errno)) : r;
}

/* ---- flock (clean-room rewrite from research/clean-room/kernel_file.md section 3.2; FreeBSD 11
 * sys_flock in sys/kern/kern_descrip.c and lf_setlock in sys/kern/kern_lockf.c; Linux flock(2),
 * proc(5) "/proc/[pid]/fdinfo") ---- */

/* FreeBSD sys/sys/fcntl.h (the same numbers on Linux) */
#define BSD_LOCK_SH 1
#define BSD_LOCK_EX 2
#define BSD_LOCK_NB 4
#define BSD_LOCK_UN 8
#define BSD_EBADF 9
#define BSD_EINTR 4
#define BSD_EWOULDBLOCK 35
#define BSD_EOPNOTSUPP 45

/* Every non-sleeping change Ariel makes to a flock lock goes under this mutex, so another title
 * thread's non-blocking flock or unlock never runs inside the gap of a failed non-blocking upgrade
 * (Linux drops the shared lock, Ariel takes it back). A sleeping request waits in the host without
 * the mutex, so it can win that gap (see do_flock). */
static pthread_mutex_t g_flock_mutex = PTHREAD_MUTEX_INITIALIZER;

static void flock_stop(int d, int op, const char *what)
{
	char why[256];
	snprintf(why, sizeof why, "flock(%d, %#x): %s\n", d, op, what);
	ariel_stop(why);
}

/* Does this open file description hold a shared flock lock? Linux lists the locks of a
 * description in /proc/self/fdinfo/<d>, one "lock:" line each in /proc/locks' format
 * ("FLOCK ADVISORY READ" for a shared one). Unreadable: a named stop, never a guess. */
static bool description_holds_shared(int d, int op)
{
	char path[64], line[256], what[160];
	snprintf(path, sizeof path, "/proc/self/fdinfo/%d", d);
	FILE *f = fopen(path, "re");
	if (!f) {
		snprintf(what, sizeof what, "%s cannot be opened (%s), the description's lock is unknown",
			 path, strerror(errno));
		flock_stop(d, op, what);
		return false;
	}
	bool shared = false;
	while (!shared && fgets(line, sizeof line, f))
		shared = !strncmp(line, "lock:", 5) && strstr(line, "FLOCK") && strstr(line, " READ ");
	bool bad = ferror(f);
	fclose(f);
	if (bad) {
		snprintf(what, sizeof what, "%s cannot be read, the description's lock is unknown", path);
		flock_stop(d, op, what);
	}
	return shared;
}

static int do_flock(int d, int op)
{
	struct stat s;
	if (fstat(d, &s))
		return -bsd_errno(errno);                 /* not open: EBADF */
	if (S_ISFIFO(s.st_mode) || S_ISSOCK(s.st_mode))
		return -BSD_EOPNOTSUPP;                   /* FreeBSD: f_type != DTYPE_VNODE */
	int host;
	if (op & BSD_LOCK_UN)
		host = LOCK_UN;                           /* FreeBSD looks at LOCK_UN first */
	else if (op & BSD_LOCK_EX)
		host = LOCK_EX;
	else if (op & BSD_LOCK_SH)
		host = LOCK_SH;
	else
		return -BSD_EBADF;                        /* FreeBSD's answer for no operation */
	bool nb = host != LOCK_UN && (op & BSD_LOCK_NB);

	if (host == LOCK_UN || nb) {
		pthread_mutex_lock(&g_flock_mutex);
		bool restore = nb && host == LOCK_EX && description_holds_shared(d, op);
		int r = flock(d, host | (nb ? LOCK_NB : 0)), e = errno;
		bool lost = r && e == EWOULDBLOCK && restore && flock(d, LOCK_SH | LOCK_NB);
		pthread_mutex_unlock(&g_flock_mutex);
		if (lost) {
			/* Between Linux dropping the shared lock and Ariel taking it back, another holder
			 * took the file: a title thread sleeping in a blocking flock (it waits without the
			 * mutex), a close, or another process. FreeBSD would have kept the lock; waiting for
			 * it here could deadlock a non-blocking caller, so the run stops by name. */
			flock_stop(d, op, "a failed non-blocking upgrade lost the description's shared lock "
				   "(another holder took the file before it could be taken back)");
		}
		if (!r)
			return 0;
		if (e == EWOULDBLOCK)
			return -BSD_EWOULDBLOCK;
		errno = e;
	} else {
		/* a sleeping request: FreeBSD releases the caller's shared lock before it sleeps, as
		 * Linux's conversion does */
		if (!flock(d, host))
			return 0;
		if (errno == EINTR)
			return -BSD_EINTR;                    /* FreeBSD's wait ends with EINTR on a signal */
	}
	char what[128];
	snprintf(what, sizeof what, "host failure %s, no FreeBSD answer known", strerror(errno));
	flock_stop(d, op, what);
	return -BSD_EBADF;
}

/* flock (libkernel 9eMlfusH4sU): 0, or -1 with the FreeBSD errno */
int ariel_flock(int d, int op)
{
	ARIEL_CALL("%d, %#x", d, op);
	return posix_int(do_flock(d, op));
}

/* pwrite, the POSIX row (Hb, Hc): sceKernelPwrite's checks and write, -1 with the errno, as pread
 * (AnyPS5 5e58891 Stdio.cpp:1291-1300) */
int64_t ariel_pwrite(int d, const void *buf, size_t n, int64_t off)
{
	int64_t r = sceKernelPwrite(d, buf, n, off);
	if (r < 0) {
		ariel_thread()->errno_bsd = (int)(r & 0xffff);
		return -1;
	}
	return r;
}

/* ---- mkdir (files.md: sceKernelMkdir, mkdir) ---- */

#define BSD_EEXIST 17

/* an existing path EEXIST, a missing parent ENOENT (ENOTDIR behind a file), trailing slashes
 * ignored; /app0 EROFS; mode & 07777 as files.md proposes (both sources drop mode in this call;
 * whether the PS5 honours it is open) */
static int do_mkdir(const char *path, int mode)
{
	char p[PATH_MAX_PS5];
	int e = normalize(path, p);
	if (e)
		return e;
	size_t n = strlen(p);
	while (n > 1 && p[n - 1] == '/')
		p[--n] = 0;
	const char *rel;
	int root = writable_rel(p, &rel);
	if (root < 0) {
		if (app0_rel(p)) {
			printf("[file] mkdir \"%s\": under /app0, refused (EROFS)\n", p);
			return -BSD_EROFS;
		}
		if (is_dev(p) || !strcmp(p, "/dev"))
			return -BSD_EEXIST;
		printf("[file] mkdir \"%s\": no mount for this path (ENOENT)\n", p);
		return -BSD_ENOENT;
	}
	if (!strcmp(rel, "."))
		return -BSD_EEXIST;             /* the mount root itself */
	char parent[PATH_MAX_PS5];
	snprintf(parent, sizeof parent, "%s", rel);
	char *slash = strrchr(parent, '/');
	const char *name = rel;
	if (slash) {
		*slash = 0;
		name = rel + (slash - parent) + 1;
	} else {
		snprintf(parent, sizeof parent, ".");
	}
	long dfd = openat2_beneath(root, parent, O_PATH | O_DIRECTORY | O_CLOEXEC, 0);
	if (dfd < 0)
		return -bsd_errno(errno);
	int r = mkdirat((int)dfd, name, (mode_t)(mode & 07777));
	int err = errno;
	if (!r && g_own && fchownat((int)dfd, name, g_own_uid, g_own_gid, AT_SYMLINK_NOFOLLOW))
		printf("[file] chown of \"%s\" to %u: %s\n", p, (unsigned)g_own_uid, strerror(errno));
	close((int)dfd);
	printf("[file] mkdir \"%s\" mode %#o -> %s\n", p, mode & 07777, r ? strerror(err) : "made");
	return r ? -bsd_errno(err) : 0;
}

int sceKernelMkdir(const char *path, uint16_t mode)
{
	ARIEL_CALL("\"%s\", %#o", path ? path : "(null)", mode);
	int r = do_mkdir(path, mode);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

int ariel_mkdir(const char *path, uint16_t mode)
{
	ARIEL_CALL("\"%s\", %#o", path ? path : "(null)", mode);
	return posix_int(do_mkdir(path, mode));
}

/* ---- for the other libraries: param.json, the writable mounts (app_content.c) ---- */

#include <ftw.h>

/* a param.json member (sce_sys/param.json of /app0); 0 found, -1 not */
int ariel_param_string(const char *key, char *out, size_t outsz)
{
	pthread_once(&g_mount_once, mount_init);
	return param_member(g_param_json, key, out, outsz);
}

/* the Linux folder behind a mounted writable mount ("/data", "/download0", "/temp0"), or NULL */
const char *ariel_mount_host(const char *name)
{
	pthread_once(&g_mount_once, mount_init);
	for (int i = 0; i < WM_COUNT; i++)
		if (!strcmp(g_wm[i].name, name))
			return g_wm[i].fd >= 0 ? g_wm[i].host : NULL;
	return NULL;
}

static int rm_entry(const char *path, const struct stat *sb, int flag, struct FTW *ftw)
{
	(void)sb;
	(void)flag;
	return ftw->level > 0 ? remove(path) : 0;   /* the folder itself stays */
}

/* empty a mounted writable folder, keeping the folder; 0 or -1 */
static int clear_folder(const char *host)
{
	return nftw(host, rm_entry, 16, FTW_DEPTH | FTW_PHYS);
}

/* the title id of param.json (the name of its folders in the root), or NULL when the dump has no
 * parameters */
const char *ariel_title_id(void)
{
	pthread_once(&g_mount_once, mount_init);
	return g_title_id[0] ? g_title_id : NULL;
}

int ariel_mkdir_p(const char *path)
{
	return mkdir_p(path);
}

/* /temp0: <root>/user/temp/<title id> (sdk/PROPOSAL-storage-layout.md 5A, Ariel's name), made and
 * mounted, emptied first when format (option 1); 0, or -1 when the title has no id (no
 * param.json) or it cannot be made */
int ariel_temp0_mount(bool format)
{
	pthread_once(&g_mount_once, mount_init);
	char console[128];
	snprintf(console, sizeof console, "/user/temp/%s", g_title_id);
	if (!g_title_id[0] || ariel_root_path(g_wm[WM_TEMP0].host, sizeof g_wm[WM_TEMP0].host, console))
		return -1;
	struct stat st;
	if (mkdir_p(g_wm[WM_TEMP0].host) || stat(g_wm[WM_TEMP0].host, &st))
		return -1;
	if (format && clear_folder(g_wm[WM_TEMP0].host))
		return -1;
	/* the descriptor is set last and published as ariel_save_mount's is, since /temp0 can be
	 * unmounted and mounted again while other threads look paths up; a mount that loses a race
	 * to another closes its own */
	if (__atomic_load_n(&g_wm[WM_TEMP0].fd, __ATOMIC_ACQUIRE) < 0) {
		int fd = open(g_wm[WM_TEMP0].host, O_PATH | O_DIRECTORY | O_CLOEXEC);
		int none = -1;
		if (fd >= 0 && !__atomic_compare_exchange_n(&g_wm[WM_TEMP0].fd, &none, fd, false,
							    __ATOMIC_RELEASE, __ATOMIC_ACQUIRE))
			close(fd);
	}
	int fd = __atomic_load_n(&g_wm[WM_TEMP0].fd, __ATOMIC_ACQUIRE);
	printf("[file] /temp0 -> %s (writable%s)\n", g_wm[WM_TEMP0].host, format ? ", formatted" : "");
	return fd < 0 ? -1 : 0;
}

/* /savedata<slot> -> the Linux folder `host` (it must exist): 0, or -1 (slot out of range, already
 * mounted, the folder cannot be opened). The descriptor is set last, so a lookup on another thread
 * sees the mount whole or not at all. */
int ariel_save_mount(unsigned slot, const char *host)
{
	pthread_once(&g_mount_once, mount_init);
	if (slot >= ARIEL_SAVE_MOUNTS || g_wm[WM_SAVE0 + slot].fd >= 0)
		return -1;
	snprintf(g_wm[WM_SAVE0 + slot].host, sizeof g_wm[WM_SAVE0 + slot].host, "%s", host);
	int fd = open(host, O_PATH | O_DIRECTORY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	__atomic_store_n(&g_wm[WM_SAVE0 + slot].fd, fd, __ATOMIC_RELEASE);
	printf("[file] %s -> %s (writable)\n", g_wm[WM_SAVE0 + slot].name, host);
	return 0;
}

/* the mount gone; files the title still has open stay usable (their descriptors are its own) */
void ariel_save_umount(unsigned slot)
{
	if (slot >= ARIEL_SAVE_MOUNTS)
		return;
	int fd = __atomic_exchange_n(&g_wm[WM_SAVE0 + slot].fd, -1, __ATOMIC_ACQ_REL);
	if (fd >= 0) {
		close(fd);
		printf("[file] %s unmounted\n", g_wm[WM_SAVE0 + slot].name);
	}
}

int ariel_temp0_format(void)
{
	const char *h = ariel_mount_host("/temp0");
	return h ? clear_folder(h) : -1;
}

/* /temp0 unmounted: its paths answer ENOENT until the next mount; the folder and its files stay,
 * and files the title still has open stay usable (AnyPS5 5e58891 libSceAppContent
 * Export.cpp:392-402 and its note docs/dev/debt/libSceAppContent.md:37) */
void ariel_temp0_umount(void)
{
	int fd = __atomic_exchange_n(&g_wm[WM_TEMP0].fd, -1, __ATOMIC_ACQ_REL);
	if (fd >= 0) {
		close(fd);
		printf("[file] /temp0 unmounted\n");
	}
}

/* ---- batch 3 (research/libkernel-spec/batch3.md): title H's file names ---- */

/* lstat (AnyPS5 6c1efc7 File/src/Stdio.cpp:1271-1282): stat without following a final symbolic
 * link; a null sb EFAULT first */
int ariel_lstat(const char *path, struct ps5_stat *sb)
{
	ARIEL_CALL_HOT("\"%s\", %p", path ? path : "(null)", (void *)sb);
	return posix_int(sb ? do_stat_follow(path, sb, false) : -BSD_EFAULT);
}

/* access(path, mode) (AnyPS5 libc/src/Filesystem.cpp:43-56, the host's access on the resolved
 * path): mode outside 0..7 EINVAL, null EFAULT, "" ENOENT, then the path as stat finds it. Ariel's
 * model, as getuid answers: the title is user 0, so read and write pass and execute needs an x bit
 * (or a directory); a write check under /app0 is EROFS, as an open for writing there is */
int ariel_access(const char *path, int mode)
{
	ARIEL_CALL_HOT("\"%s\", %#x", path ? path : "(null)", mode);
	if (mode < 0 || (mode & ~7))
		return posix_int(-BSD_EINVAL);
	if (!path)
		return posix_int(-BSD_EFAULT);
	if (!*path)
		return posix_int(-BSD_ENOENT);
	struct ps5_stat sb;
	int r = do_stat(path, &sb);
	if (r < 0)
		return posix_int(r);
	char p[PATH_MAX_PS5];
	if ((mode & 2) && !normalize(path, p) && (app0_rel(p) || sandbox_parent(p)))
		return posix_int(-BSD_EROFS);
	if ((mode & 1) && !S_ISDIR(sb.st_mode) && !(sb.st_mode & 0111))
		return posix_int(-13 /* EACCES */);
	return 0;
}

/* ---- sceKernelCheckReachability (clean-room rewrite from research/clean-room/kernel_file.md
 * section 3.3) ---- */

#define REACH_MAX 255          /* the call's own path limit (spec C5) */
#define BSD_ENOTDIR 20

/* the lexical form built so far: "/" followed by names joined with '/'; lex[0] is always '/' */
struct lexical {
	char lex[REACH_MAX + 2];
	size_t len;                /* 1 for "/" alone */
	int names;
};

/* stat of the lexical form, which must be an existing directory: 0, the lookup's own errno (spec
 * C4: Ariel passes it through, no filter), or ENOTDIR */
static int lexical_is_directory(const struct lexical *l)
{
	struct ps5_stat sb;
	int r = do_stat(l->lex, &sb);
	if (r < 0)
		return r;
	return S_ISDIR(sb.st_mode) ? 0 : -BSD_ENOTDIR;
}

static int do_check_reachability(const char *path)
{
	if (!path)
		return -BSD_EINVAL;
	if (!path[0])
		return -BSD_ENOENT;
	size_t n = strnlen(path, REACH_MAX + 1);
	if (n > REACH_MAX)
		return -BSD_ENAMETOOLONG;

	struct lexical l = { .lex = "/", .len = 1, .names = 0 };
	const char *last = NULL;           /* the last non-empty name */
	size_t last_len = 0;
	size_t i = 0;
	while (i < n) {
		size_t j = i;
		while (j < n && path[j] != '/' && path[j] != '\\')
			j++;
		const char *name = path + i;
		size_t len = j - i;
		i = j + 1;
		if (!len)
			continue;
		last = name, last_len = len;
		if (len == 1 && name[0] == '.')
			continue;
		if (len == 2 && name[0] == '.' && name[1] == '.') {
			if (!l.names)
				continue;              /* a ".." at the root is dropped */
			int e = lexical_is_directory(&l);
			if (e)
				return e;
			char *slash = strrchr(l.lex, '/');
			l.len = slash == l.lex ? 1 : (size_t)(slash - l.lex);
			l.lex[l.len] = 0;
			l.names--;
			continue;
		}
		if (l.names)
			l.lex[l.len++] = '/';
		memcpy(l.lex + l.len, name, len);
		l.len += len;
		l.lex[l.len] = 0;
		l.names++;
	}

	bool last_dot = last && last_len == 1 && last[0] == '.';
	bool last_dotdot = last && last_len == 2 && last[0] == '.' && last[1] == '.';
	bool trailing_slash = path[n - 1] == '/' || path[n - 1] == '\\';
	struct ps5_stat sb;
	if (l.names && last_dot) {
		int e = lexical_is_directory(&l);
		if (e)
			return e;
	}
	if (l.names && (trailing_slash || last_dot || last_dotdot) && !do_stat(l.lex, &sb) &&
	    !S_ISDIR(sb.st_mode))
		return -BSD_ENOTDIR;
	return do_stat(l.lex, &sb) ? -BSD_ENOENT : 0;
}

int sceKernelCheckReachability(const char *path)
{
	ARIEL_CALL_HOT("\"%s\"", path ? path : "(null)");
	int r = do_check_reachability(path);
	return r < 0 ? (int)sce_fail(-r) : 0;
}

/* sceKernelSync() (AnyPS5 5e58891 System/src/Process.cpp:984-986): the reference writes to disk
 * every path the title wrote (libc/src/General.cpp:765-801, SyncWrittenPaths). The title's files
 * are the host's, so the host's sync(2) does the same: it writes every filesystem's dirty data,
 * the title's writes among them. No result */
void sceKernelSync(void)
{
	ARIEL_CALL("");
	sync();
}

/* int sceKernelWriteThrottlingStatus(uint64_t status[4]), library libkernel_write_throttling
 * (research/libkernel-spec/write-throttling.md; AnyPS5 5e58891 File/src/Stdio.cpp:1438-1443, its
 * note docs/dev/debt/libkernel.md:216): Ariel's storage has no write budget, so the status reads
 * "no throttling": the first qword UINT32_MAX, the other three 0. A null status EINVAL (measured
 * by AnyPS5's note on a PS5 payload process, 11.60). An unmapped pointer is not detected (Ariel's
 * convention) */
int sceKernelWriteThrottlingStatus(uint64_t *status)
{
	ARIEL_CALL("%p", (void *)status);
	if (!status)
		return (int)sce_fail(BSD_EINVAL);
	status[0] = UINT32_MAX;
	status[1] = status[2] = status[3] = 0;
	return 0;
}

/* pread (Stdio.cpp:1199-1212): sceKernelPread's checks and read, -1 with the errno */
int64_t ariel_pread(int d, void *buf, size_t n, int64_t off)
{
	int64_t r = sceKernelPread(d, buf, n, off);
	if (r < 0) {
		ariel_thread()->errno_bsd = (int)(r & 0xffff);
		return -1;
	}
	return r;
}

/* FreeBSD's struct statfs, version 0x20030518 (AnyPS5 File/include/KernelStatfs.hpp:5-33, 472
 * bytes) */
struct ps5_statfs {
	uint32_t f_version, f_type;
	uint64_t f_flags, f_bsize, f_iosize, f_blocks, f_bfree;
	int64_t f_bavail;
	uint64_t f_files;
	int64_t f_ffree;
	uint64_t f_syncwrites, f_asyncwrites, f_syncreads, f_asyncreads, f_spare[10];
	uint32_t f_namemax, f_owner;
	int32_t f_fsid[2];
	char f_charspare[80], f_fstypename[16], f_mntfromname[88], f_mntonname[88];
};
_Static_assert(sizeof(struct ps5_statfs) == 472, "KernelStatfs.hpp");

/* ---- _fstatfs (clean-room rewrite from research/clean-room/kernel_file.md section 3.4; FreeBSD 11
 * kern_fstatfs / kern_do_statfs in sys/kern/vfs_syscalls.c, devfs_statfs in
 * sys/fs/devfs/devfs_vfsops.c, sys/sys/mount.h; POSIX statvfs) ---- */

#define STATFS_VERSION 0x20030518u
#define MNT_RDONLY 0x1u
#define MNT_NOEXEC 0x4u
#define MNT_NOSUID 0x8u

static int do_fstatfs(int d, struct ps5_statfs *buf)
{
	struct stat s;
	if (fstat(d, &s))
		return -bsd_errno(errno);                 /* not open: EBADF */
	if (S_ISFIFO(s.st_mode) || S_ISSOCK(s.st_mode))
		return -BSD_EINVAL;                       /* no vnode behind it */
	struct ps5_statfs o;
	memset(&o, 0, sizeof o);
	o.f_version = STATFS_VERSION;
	o.f_namemax = NAME_MAX_PS5;
	if (S_ISCHR(s.st_mode)) {
		/* devfs: DEV_BSIZE blocks, two of them, nothing free (spec C2) */
		o.f_bsize = o.f_iosize = 512;
		o.f_blocks = 2;
	} else {
		struct statvfs v;
		if (fstatvfs(d, &v))
			return -bsd_errno(errno);
		/* FreeBSD's f_bsize is the fragment size, the unit of the counts (POSIX f_frsize); a host
		 * that reports none gets its block size there (Ariel's choice) */
		o.f_bsize = v.f_frsize ? v.f_frsize : v.f_bsize;
		o.f_iosize = v.f_bsize;
		o.f_blocks = v.f_blocks;
		o.f_bfree = v.f_bfree;
		o.f_bavail = (int64_t)v.f_bavail;
		o.f_files = v.f_files;
		o.f_ffree = (int64_t)v.f_favail;
		o.f_namemax = (uint32_t)v.f_namemax;
		if ((v.f_flag & ST_RDONLY) || fd_app0(d))
			o.f_flags |= MNT_RDONLY;
		if (v.f_flag & ST_NOSUID)
			o.f_flags |= MNT_NOSUID;
		if (v.f_flag & ST_NOEXEC)
			o.f_flags |= MNT_NOEXEC;
	}
	if (!buf)
		return -BSD_EFAULT;                       /* FreeBSD copies out last */
	memcpy(buf, &o, sizeof o);
	return 0;
}

/* _fstatfs (libkernel 17Mfe1B3X6U): 0, or -1 with the FreeBSD errno */
int ariel_fstatfs(int d, struct ps5_statfs *buf)
{
	ARIEL_CALL("%d, %p", d, (void *)buf);
	return posix_int(do_fstatfs(d, buf));
}

/* pipe(fds) (Stdio.cpp:722-737): the host's pipe, both ends the title's descriptors; null EFAULT.
 * **Deviation:** a FreeBSD pipe is bidirectional, a Linux one is not (AnyPS5 has the same) */
int ariel_pipe(int *fds)
{
	ARIEL_CALL("%p", (void *)fds);
	if (!fds)
		return posix_int(-BSD_EFAULT);
	int h[2];
	if (pipe(h))
		return posix_int(-bsd_errno(errno));
	fds[0] = h[0], fds[1] = h[1];
	return 0;
}

/* tcgetattr / tcsetattr: the console's titles have no terminal: a bad descriptor EBADF (FreeBSD 11
 * kern_ioctl looks the descriptor up first, sys/kern/sys_generic.c), any open one ENOTTY 25.
 * tcsetattr first checks its action (FreeBSD lib/libc/gen/termios.c: TCSASOFT 0x10 masked; TCSANOW
 * 0, TCSADRAIN 1, TCSAFLUSH 2, else EINVAL) and a null attributes pointer (EFAULT: sys_ioctl copies
 * an IOC_IN argument in before kern_ioctl). A socket hands the request to its protocol
 * (sys/kern/sys_socket.c): EADDRNOTAVAIL for an internet one, EOPNOTSUPP for a local one
 * (kernel_socket.c) */
int ariel_socket_terminal_error(int d);

/* clean-room rewrite from research/clean-room/kernel_file.md section 3.5 (FreeBSD 11 kern_ioctl and
 * sys_ioctl, sys/kern/sys_socket.c, lib/libc/gen/termios.c) */

#define BSD_ENOTTY 25
#define TCSASOFT 0x10
#define TCSAFLUSH 2            /* TCSANOW 0, TCSADRAIN 1, TCSAFLUSH 2 */

/* what a terminal request on d answers: EBADF when it is not open, the socket's own errno, else
 * ENOTTY (a negative errno; there is no terminal to succeed on) */
static int no_terminal(int d)
{
	if (fcntl(d, F_GETFD) < 0)
		return -BSD_EBADF;
	int e = ariel_socket_terminal_error(d);
	return e ? -e : -BSD_ENOTTY;
}

/* tcgetattr: an IOC_OUT request, so no argument is checked and nothing is written */
int ariel_tcgetattr(int d, void *attr)
{
	ARIEL_CALL("%d, %p", d, attr);
	return posix_int(no_terminal(d));
}

/* tcsetattr: the action (libc's switch, TCSASOFT ignored), then the attributes pointer (copied in
 * before the descriptor is looked up), then the descriptor */
int ariel_tcsetattr(int d, int action, const void *attr)
{
	ARIEL_CALL("%d, %d, %p", d, action, attr);
	if (action < 0 || (action & ~TCSASOFT) > TCSAFLUSH)
		return posix_int(-BSD_EINVAL);
	if (!attr)
		return posix_int(-BSD_EFAULT);
	return posix_int(no_terminal(d));
}
