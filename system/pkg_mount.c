/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - pkg-mount: a community package mounted read only while its title runs (sdk/PROPOSAL-pkg-install.md 2C,
 * step P4b). usr/lib/arielos/image-mount runs it for a file that is a package.
 *
 *   pkg-mount <package> <name>      mounts it at /mnt/sandbox/pfsmnt/<name>-app0; the caller made that folder's parent
 *
 * The PS5 mounts an installed title's package image there. Linux has no driver for that file system, so this program answers
 * the kernel's requests itself, on /dev/fuse, with the kernel's own protocol (linux/fuse.h, protocol 7; read with
 * fs/fuse/ of 6.18.62). What the image holds and every check on it: libs/pkg_image.h, pkg_files.h, pkg_entries.h.
 *
 * Two processes. The parent is root and never looks inside the package; the server reads it, with every right given up
 * before its first byte:
 *   parent  opens the package, /dev/fuse, the lock and the log; starts the server; waits for its verdict; makes the file
 *           system with no place in the tree yet (fsopen, fsmount); has it answer; puts it in its place (move_mount); ends
 *   server  its own user, no capability, no new privileges, and only the system calls of allow(): it can read what it
 *           holds open and answer the kernel, nothing else. It ends when the file system is unmounted
 * Killed before move_mount, the parent takes the file system with it, and the server ends: nothing is left. After it, the mount
 * is complete. The server holds a lock on /run/ariel/pkg-mount/<name>, its pid inside, until it ends: who unmounts waits for
 * that lock (image-mount, PID 1), and a mount whose lock is free has lost its server. Root kills the pid it reads there, so
 * the server's descriptor of that file only reads: it cannot name another process.
 *
 * Exit 0: mounted and answering. Else one line on stderr, "image-mount: <verdict>: <reason>", nothing mounted: 2 not a package
 * Ariel knows, 3 cut or damaged, 1 the rest. The verdicts: the proposal's state contract.
 *
 * The files never change, so the kernel keeps names, sizes and bytes as long as it likes, and asks no open and no close.
 * A block that does not match its digest fails the read that needs it (EIO) and is logged once, by its number.
 */
#define _GNU_SOURCE
#include "libs/pkg_entries.h"
#include "libs/pkg_files.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/capability.h>
#include <linux/filter.h>
#include <linux/fuse.h>
#include <linux/seccomp.h>
#include <malloc.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <grp.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TOP        "/mnt/sandbox/pfsmnt"
#define RUN        "/run/ariel/pkg-mount"
#define LOG        "/run/ariel/init.log"
#define FS_NAME    "ariel-pkg"           /* /proc/mounts: type fuse.ariel-pkg */
#define SERVER_ID  990                   /* the image's user and group ariel-pkg (ariel-run.mk, ARIEL_RUN_USERS) */
#define THREADS    4
#define LARGEST    (512u << 10)          /* one read request: two PS5 blocks */
#define AHEAD_KB   2048u                 /* the kernel's readahead: four requests, one for each thread */
#define REQUEST    0x4000u               /* longer than any request a read only file system gets (FUSE_MIN_READ_BUFFER 8192) */
#define ADDRESSES  (512ull << 20)        /* the server's address space: a package that asks for more is refused */
#define FOREVER    (UINT32_MAX / 2)      /* seconds a name or a size stays good */
#define OVER       (UINT64_C(1) << 32)   /* node numbers: 1 the root, a file's number in the package + 2, OVER + an extra one */
#define NODES      (PKG_ENTRIES_MAX * 2 + 1)
#define LOGGED     32

/* What the package has outside its image, shown in sce_sys: files, and the folders they need. */
struct node {
	uint64_t parent;
	bool folder;
	uint32_t size;
	uint64_t at;                     /* in the package's file */
	const char *name;
	uint32_t len;
};

struct verdict { int code; uint64_t memory, bytes; char text[400]; };

static struct {
	int package, fuse, log, tell, go;
	struct pkg_src src;
	struct pkg_image *image;
	struct pkg_files *files;
	struct pkg_entry entry[PKG_ENTRIES_MAX];
	struct node node[NODES];
	uint32_t nodes;
	uint64_t mtime, blocks;
	sem_t started, open, serve;
	pthread_mutex_t lock;
	struct { unsigned why, outer; uint64_t at; } said[LOGGED];
	unsigned nsaid;
} S;

/* one line in the boot's log, which goes into an error report: never the file, the title or a name inside it */
static void say(int log, const char *f, ...)
{
	char b[512];
	va_list a;
	const int n = snprintf(b, sizeof b, "ARIEL-IMAGE: ");
	va_start(a, f);
	const int m = vsnprintf(b + n, sizeof b - (size_t)n - 1, f, a);
	va_end(a);
	size_t len = (size_t)n + (m < 0 ? 0 : (size_t)m);
	if (len > sizeof b - 2)
		len = sizeof b - 2;
	b[len++] = '\n';
	if (log >= 0 && write(log, b, len) < 0)
		return;
}

/* ---- the server: what it shows ---- */

static bool is_node(uint64_t id) { return id >= OVER && id - OVER < S.nodes; }
static uint32_t file_of(uint64_t id) { return id == FUSE_ROOT_ID ? pkg_files_root(S.files) : id - 2 < PKG_FILES_NONE ? (uint32_t)(id - 2) : PKG_FILES_NONE; }
static uint64_t id_of(uint32_t e) { return e == pkg_files_root(S.files) ? FUSE_ROOT_ID : (uint64_t)e + 2; }

static bool attr(uint64_t id, struct fuse_attr *a)
{
	struct pkg_files_stat st;
	bool folder;
	*a = (struct fuse_attr){ .ino = id };
	if (is_node(id))
		folder = S.node[id - OVER].folder, a->size = S.node[id - OVER].size;
	else if (pkg_files_stat(S.files, file_of(id), &st))
		folder = st.folder, a->size = st.size;
	else
		return false;
	a->blocks = (a->size + 511) / 512;
	a->mtime = a->atime = a->ctime = S.mtime;
	a->mode = (folder ? S_IFDIR : S_IFREG) | 0755;       /* root's, as the exFAT image's files */
	a->nlink = folder ? 2 : 1;
	a->blksize = PKG_BLOCK;
	return true;
}

/* the image's file wins; an extra one only where it has none. 0: no such name */
static uint64_t lookup(uint64_t folder, const char *name)
{
	const size_t len = strlen(name);
	if (!is_node(folder)) {
		char path[2048];                 /* made from its end: pkg_files.c refuses a path over 1023 bytes */
		size_t at = sizeof path - 1;
		struct pkg_files_stat st;
		if (len > PKG_NAME_MAX)
			return 0;
		path[at] = 0;
		memcpy(path + (at -= len), name, len);
		for (uint32_t e = file_of(folder); e != pkg_files_root(S.files); e = st.parent) {
			const char *const up = pkg_files_name(S.files, e);
			const size_t n = strlen(up);
			if (!pkg_files_stat(S.files, e, &st) || n + 1 > at)
				return 0;
			path[--at] = '/';
			memcpy(path + (at -= n), up, n);
		}
		bool folded;
		const uint32_t e = pkg_files_find(S.files, path + at, &folded);
		if (e != PKG_FILES_NONE && !folded)     /* /app0 folds the case itself (libs/kernel_file.c) */
			return id_of(e);
	}
	for (uint32_t i = 0; i < S.nodes; i++)
		if (S.node[i].parent == folder && S.node[i].len == len && !memcmp(S.node[i].name, name, len))
			return OVER + i;
	return 0;
}

/* the container's entries as files of sce_sys, with the folders they need; one whose place is taken is left out */
static void add_entries(uint32_t n)
{
	for (uint32_t i = 0; i < n; i++) {
		const struct pkg_entry *const t = &S.entry[i];
		uint64_t at = FUSE_ROOT_ID;
		const char *part = "sce_sys", *next = t->name;
		for (;;) {
			char name[PKG_NAME_MAX + 1];
			const size_t len = strcspn(part, "/");
			struct fuse_attr a;
			memcpy(name, part, len), name[len] = 0;
			const uint64_t have = lookup(at, name);
			if (have ? !next || !attr(have, &a) || !S_ISDIR(a.mode) : S.nodes == NODES)
				break;
			if (have) {
				at = have;
			} else {
				S.node[S.nodes] = (struct node){ .parent = at, .folder = next, .size = next ? 0 : t->size, .at = t->at, .name = part, .len = (uint32_t)len };
				at = OVER + S.nodes++;
			}
			if (!next)
				break;
			part = next;
			next = strchr(part, '/');
			next = next ? next + 1 : NULL;
		}
	}
}

/* ---- the server: its answers ---- */

static void answer(uint64_t unique, int error, const void *p, size_t n)
{
	const struct fuse_out_header h = { .len = (uint32_t)(sizeof h + n), .error = -error, .unique = unique };
	const struct iovec v[2] = { { (void *)&h, sizeof h }, { (void *)p, n } };
	/* refused when the asker was killed meanwhile or the mount is gone: nobody is left to tell, the next read says which */
	if (writev(S.fuse, v, n ? 2 : 1) < 0)
		return;
}

static void read_failed(const struct pkgf_err *e)
{
	pthread_mutex_lock(&S.lock);
	bool new = S.nsaid < LOGGED;
	for (unsigned i = 0; i < S.nsaid && new; i++)
		new = S.said[i].why != e->why || S.said[i].outer != e->outer.why || S.said[i].at != (e->why == PKGF_OUTER ? e->outer.at : e->at);
	if (new) {
		S.said[S.nsaid].why = e->why, S.said[S.nsaid].outer = e->outer.why;
		S.said[S.nsaid++].at = e->why == PKGF_OUTER ? e->outer.at : e->at;
	}
	const bool last = new && S.nsaid == LOGGED;
	pthread_mutex_unlock(&S.lock);
	const char *const code = e->why == PKGF_OUTER ? pkg_why_code(e->outer.why) : e->why == PKGF_KRAKEN ? kraken_why_code(e->kraken) : pkgf_why_code(e->why);
	const char *const text = e->why == PKGF_OUTER ? pkg_why_text(e->outer.why) : e->why == PKGF_KRAKEN ? kraken_why_text(e->kraken) : pkgf_why_text(e->why);
	if (new)
		say(S.log, "a read of the mounted package fails: %s, %s (at %#llx)%s", code, text,
		    (unsigned long long)(e->why == PKGF_OUTER ? e->outer.at : e->at), last ? "; no more of these lines" : "");
}

static void do_read(const struct fuse_in_header *h, const struct fuse_read_in *in, struct pkg_files_reader *rd, uint8_t *b)
{
	const size_t want = in->size < LARGEST ? in->size : LARGEST;
	struct pkgf_err e = { .why = PKGF_OUTER };
	int64_t got;
	if (is_node(h->nodeid)) {
		const struct node *const t = &S.node[h->nodeid - OVER];
		const uint64_t left = in->offset < t->size ? t->size - in->offset : 0;
		got = (int64_t)(want < left ? want : left);
		const int r = got ? S.src.read(S.src.ctx, t->at + in->offset, b, (size_t)got) : 0;
		if (r)
			got = -1, e.outer = (struct pkg_err){ .why = PKG_IO, .at = t->at, .sys = r };
	} else {
		got = pkg_files_read(rd, file_of(h->nodeid), in->offset, b, want, &e);
	}
	if (got < 0) {
		read_failed(&e);
		answer(h->unique, EIO, NULL, 0);
	} else {
		answer(h->unique, 0, b, (size_t)got);
	}
}

static bool put_name(uint8_t *b, size_t room, size_t *at, uint64_t id, uint64_t next, const char *name, size_t len, bool folder)
{
	const struct fuse_dirent d = { .ino = id, .off = next, .namelen = (uint32_t)len, .type = folder ? DT_DIR : DT_REG };
	const size_t size = FUSE_DIRENT_ALIGN(FUSE_NAME_OFFSET + len);
	if (size > room - *at)
		return false;
	memset(b + *at + size - 8, 0, 8);
	memcpy(b + *at, &d, FUSE_NAME_OFFSET);
	memcpy(b + *at + FUSE_NAME_OFFSET, name, len);
	*at += size;
	return true;
}
static void do_readdir(const struct fuse_in_header *h, const struct fuse_read_in *in, uint8_t *b)
{
	const size_t room = in->size < LARGEST ? in->size : LARGEST;
	struct pkg_files_stat st = { 0 }, c;
	uint64_t up = FUSE_ROOT_ID, i = in->offset;
	size_t at = 0;
	if (is_node(h->nodeid)) {
		up = S.node[h->nodeid - OVER].parent;
	} else {
		if (!pkg_files_stat(S.files, file_of(h->nodeid), &st) || !st.folder) {
			answer(h->unique, ENOTDIR, NULL, 0);
			return;
		}
		if (h->nodeid != FUSE_ROOT_ID)
			up = id_of(st.parent);
	}
	for (; i < 2 && put_name(b, room, &at, i ? up : h->nodeid, i + 1, "..", i + 1, true); i++)
		;
	for (; i >= 2 && i - 2 < st.count; i++) {
		const uint32_t e = st.first + (uint32_t)(i - 2);
		const char *const name = pkg_files_name(S.files, e);
		if (!pkg_files_stat(S.files, e, &c) || !put_name(b, room, &at, id_of(e), i + 1, name, strlen(name), c.folder))
			break;
	}
	for (; i >= 2 + (uint64_t)st.count && i - 2 - st.count < S.nodes; i++) {
		const struct node *const t = &S.node[i - 2 - st.count];
		if (t->parent == h->nodeid && !put_name(b, room, &at, OVER + (i - 2 - st.count), i + 1, t->name, t->len, t->folder))
			break;
	}
	answer(h->unique, 0, b, at);
}

static void do_init(const struct fuse_in_header *h, const struct fuse_init_in *in)
{
	struct fuse_init_out o = {
		.major = FUSE_KERNEL_VERSION, .minor = FUSE_KERNEL_MINOR_VERSION, .max_readahead = AHEAD_KB << 10,
		.flags = in->flags & (FUSE_ASYNC_READ | FUSE_MAX_PAGES | FUSE_NO_OPEN_SUPPORT | FUSE_NO_OPENDIR_SUPPORT | FUSE_PARALLEL_DIROPS),
		.max_background = 4 * THREADS, .congestion_threshold = 3 * THREADS, .max_write = 4096, .time_gran = 1,
		.max_pages = LARGEST / 4096,
	};
	if (in->major != FUSE_KERNEL_VERSION || in->minor < 31)      /* 31: the newest answer used here; the image's kernel has 7.45 */
		answer(h->unique, EPROTO, NULL, 0);
	else
		answer(h->unique, 0, &o, sizeof o);
}

/* one request; n: its bytes, a zero after them */
static void request(uint8_t *in, size_t n, struct pkg_files_reader *rd, uint8_t *b)
{
	const struct fuse_in_header *const h = (const void *)in;
	const void *const body = in + sizeof *h;
	const size_t left = n - sizeof *h;
	switch (h->opcode) {
	case FUSE_INIT:
		if (left < offsetof(struct fuse_init_in, flags2))
			break;
		do_init(h, body);
		return;
	case FUSE_LOOKUP: {
		struct fuse_entry_out o = { .entry_valid = FOREVER, .attr_valid = FOREVER, .generation = 0 };
		o.nodeid = lookup(h->nodeid, body);
		if (o.nodeid && !attr(o.nodeid, &o.attr))
			break;
		answer(h->unique, 0, &o, sizeof o);     /* node 0: no such name, and the kernel remembers it */
		return;
	}
	case FUSE_GETATTR: {
		struct fuse_attr_out o = { .attr_valid = FOREVER };
		if (!attr(h->nodeid, &o.attr))
			break;
		answer(h->unique, 0, &o, sizeof o);
		return;
	}
	case FUSE_READ:
	case FUSE_READDIR:
		if (left < sizeof(struct fuse_read_in))
			break;
		h->opcode == FUSE_READ ? do_read(h, body, rd, b) : do_readdir(h, body, b);
		return;
	case FUSE_STATFS: {
		const struct fuse_statfs_out o = { .st = { .blocks = S.blocks, .files = pkg_files_count(S.files)->files, .bsize = PKG_BLOCK,
		                                           .namelen = PKG_NAME_MAX, .frsize = PKG_BLOCK } };
		answer(h->unique, 0, &o, sizeof o);
		return;
	}
	case FUSE_FORGET:
	case FUSE_BATCH_FORGET:                 /* these two have no answer */
		return;
	default:                                /* open, close, attributes, locks: the kernel stops asking after this */
		answer(h->unique, ENOSYS, NULL, 0);
		return;
	}
	answer(h->unique, EIO, NULL, 0);
}

/* ---- the server: its rights ---- */

/* The system calls the server may make from its first look at the package on; any other gives EPERM. No open, no socket,
 * no new process or thread, no memory that can be executed. */
static bool allow(void)
{
	static const int calls[] = {
		SYS_read, SYS_write, SYS_writev, SYS_pread64, SYS_futex, SYS_munmap, SYS_mremap, SYS_brk, SYS_madvise, SYS_close,
		SYS_exit, SYS_exit_group, SYS_rt_sigreturn, SYS_rt_sigprocmask, SYS_restart_syscall, SYS_clock_gettime, SYS_getrandom,
		SYS_gettid, SYS_getpid, SYS_sched_yield,
	};
	enum { N = sizeof calls / sizeof *calls };
	struct sock_filter f[N + 16];
	unsigned n = 0;
#define DO(...) f[n++] = (struct sock_filter)__VA_ARGS__
	DO(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)));
	DO(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_X86_64, 1, 0));
	DO(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM));
	DO(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)));
	for (unsigned i = 0; i < N; i++)        /* to the last line, "allowed" */
		DO(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (uint32_t)calls[i], (uint8_t)(N - 1 - i + 6), 0));
	DO(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_mmap, 1, 0));
	DO(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_mprotect, 0, 3));
	DO(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[2])));
	DO(BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, 4 /* PROT_EXEC */, 1, 0));
	DO(BPF_JUMP(BPF_JMP | BPF_JA, 1, 0, 0));
	DO(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM));
	DO(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
#undef DO
	const struct sock_fprog p = { .len = (unsigned short)n, .filter = f };
	return !syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &p);
}

static bool give_up_rights(void)
{
	const struct __user_cap_header_struct h = { .version = _LINUX_CAPABILITY_VERSION_3 };
	const struct __user_cap_data_struct none[2] = { { 0 } };
	for (int c = 0; !prctl(PR_CAPBSET_DROP, c, 0, 0, 0); c++)
		;
	setrlimit(RLIMIT_CORE, &(struct rlimit){ 0, 0 });
	return !prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) && !setgroups(0, NULL) && !setresgid(SERVER_ID, SERVER_ID, SERVER_ID) &&
	       !setresuid(SERVER_ID, SERVER_ID, SERVER_ID) && !syscall(SYS_capset, &h, none) &&
	       !setrlimit(RLIMIT_AS, &(struct rlimit){ ADDRESSES, ADDRESSES });
}

/* ---- the server ---- */

static void refuse(struct verdict *v, const char *verdict, const char *text, const char *more, uint64_t at)
{
	v->code = !strcmp(verdict, "unknown-format") ? 2 : !strcmp(verdict, "damaged") || !strcmp(verdict, "incomplete-split") ? 3 : 1;
	snprintf(v->text, sizeof v->text, "%s: %s%s%s (at %#llx)", verdict, text, *more ? ": " : "", more, (unsigned long long)at);
}
static void refuse_outer(struct verdict *v, const struct pkg_err *e)
{
	refuse(v, pkg_why_verdict(e->why), pkg_why_text(e->why), e->sys ? strerror(e->sys) : "", e->at);
}

static void open_package(struct verdict *v)
{
	struct pkg_err e;
	struct pkgf_err fe;
	uint32_t n;
	if (!(S.image = pkg_open(&S.src, NULL, &e))) {
		refuse_outer(v, &e);
	} else if (!(S.files = pkg_files_open(S.image, &fe))) {
		if (fe.why == PKGF_OUTER)
			refuse_outer(v, &fe.outer);
		else
			refuse(v, pkgf_why_verdict(&fe), pkgf_why_text(fe.why), fe.why == PKGF_KRAKEN ? kraken_why_text(fe.kraken) : "", fe.at);
	} else if (!pkg_entries_read(S.image, S.entry, &n, &e)) {
		if (e.why == PKG_CONTAINER)
			refuse(v, "damaged", "a file of the container is not valid", "", e.at);
		else
			refuse_outer(v, &e);
	} else {
		add_entries(n);
		v->code = 0;
		v->bytes = pkg_files_count(S.files)->game_bytes;
		v->memory = pkg_files_count(S.files)->memory;
		S.blocks = (pkg_files_count(S.files)->unpacked + PKG_BLOCK - 1) / PKG_BLOCK;
	}
}

static void *worker(void *number)
{
	struct pkg_files_reader *rd;
	uint8_t *in, *b;
	sem_post(&S.started);
	if (!number) {                          /* the first opens the package, while the main thread watches the parent */
		struct verdict v = { .code = 1 };
		while (sem_wait(&S.open))
			;
		open_package(&v);
		if (write(S.tell, &v, sizeof v) != sizeof v || v.code)
			_exit(1);
	}
	while (sem_wait(&S.serve))
		;
	rd = pkg_files_reader_new(S.files);
	in = malloc(REQUEST + 1), b = malloc(LARGEST);
	if (!rd || !in || !b) {
		say(S.log, "no memory for the mounted package: its reads end");
		_exit(1);
	}
	for (;;) {
		const ssize_t n = read(S.fuse, in, REQUEST);
		if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == ENOENT))     /* ENOENT: the asker was killed meanwhile */
			continue;
		if (n < 0 && errno == ENODEV)   /* unmounted */
			_exit(0);
		if (n < (ssize_t)sizeof(struct fuse_in_header)) {
			say(S.log, "the mounted package's server ends: %s", n < 0 ? strerror(errno) : "a request cut short");
			_exit(1);
		}
		in[n] = 0;
		request(in, (size_t)n, rd, b);
	}
}

static _Noreturn void server(void)
{
	struct verdict v = { .code = 1 };
	pthread_t t;
	pthread_attr_t a;
	char go;
	/* what libcrypto reads from files or sets up once, while it may */
	uint8_t d[32];
	OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG, NULL);
	const bool crypto = EVP_Digest("", 0, d, NULL, EVP_sha3_256(), NULL) == 1 && EVP_Digest("", 0, d, NULL, EVP_sha256(), NULL) == 1;
	setsid();
	umask(077);
	mallopt(M_ARENA_MAX, 1);
	signal(SIGPIPE, SIG_IGN);
	sem_init(&S.started, 0, 0), sem_init(&S.open, 0, 0), sem_init(&S.serve, 0, 0);
	pthread_mutex_init(&S.lock, NULL);
	bool ok = crypto && give_up_rights();
	pthread_attr_init(&a);
	pthread_attr_setstacksize(&a, 256 << 10);
	for (uintptr_t i = 0; ok && i < THREADS; i++)
		ok = !pthread_create(&t, &a, worker, (void *)i);
	/* a new thread makes system calls of its own first (glibc's rseq), so all have begun before allow() */
	for (int i = 0; ok && i < THREADS; i++)
		while (sem_wait(&S.started))
			;
	if (!ok || !allow()) {
		snprintf(v.text, sizeof v.text, "io: the package's server could not give up its rights");
		if (write(S.tell, &v, sizeof v) < 0)
			_exit(1);
		_exit(1);
	}
	sem_post(&S.open);
	ssize_t n;
	while ((n = read(S.go, &go, 1)) < 0 && errno == EINTR)
		;
	if (n != 1)                             /* the parent was killed: nothing is mounted */
		_exit(1);
	close(S.go), close(S.tell);
	for (int i = 0; i < THREADS; i++)
		sem_post(&S.serve);
	for (;;)
		pthread_join(t, NULL);          /* never returns: the threads end the process */
}

/* ---- the parent ---- */

static int log_fd = -1;
static const char *held;                 /* the lock's file, once this program has it */
static _Noreturn void fail(int code, const char *f, ...)
{
	char b[450];
	va_list a;
	va_start(a, f);
	vsnprintf(b, sizeof b, f, a);
	va_end(a);
	dprintf(2, "image-mount: %s\n", b);
	say(log_fd, "refused: %s", b);
	if (held)
		unlink(held);
	exit(code);
}

static int fs_set(int fs, unsigned cmd, const char *key, const char *value) { return fsconfig(fs, cmd, key, value, 0); }

/* the file system, mounted nowhere yet: it goes when the descriptor closes */
static int make_fs(int fuse)
{
	char fd[16], largest[16];
	const int fs = fsopen("fuse", FSOPEN_CLOEXEC);
	snprintf(fd, sizeof fd, "%d", fuse);
	snprintf(largest, sizeof largest, "%u", LARGEST);
	if (fs < 0)
		return -1;
	if (fs_set(fs, FSCONFIG_SET_STRING, "source", FS_NAME) || fs_set(fs, FSCONFIG_SET_STRING, "subtype", FS_NAME) ||
	    fs_set(fs, FSCONFIG_SET_STRING, "fd", fd) || fs_set(fs, FSCONFIG_SET_STRING, "rootmode", "40000") ||
	    fs_set(fs, FSCONFIG_SET_STRING, "user_id", "0") || fs_set(fs, FSCONFIG_SET_STRING, "group_id", "0") ||
	    fs_set(fs, FSCONFIG_SET_STRING, "max_read", largest) || fs_set(fs, FSCONFIG_SET_FLAG, "allow_other", NULL) ||
	    fs_set(fs, FSCONFIG_SET_FLAG, "default_permissions", NULL) || fs_set(fs, FSCONFIG_SET_FLAG, "ro", NULL) ||
	    fs_set(fs, FSCONFIG_CMD_CREATE, NULL, NULL))
		return -1;
	return fsmount(fs, FSMOUNT_CLOEXEC, MOUNT_ATTR_RDONLY | MOUNT_ATTR_NOSUID | MOUNT_ATTR_NODEV);
}

/* its root has a kind and a list */
static bool answers(int at, struct stat *st)
{
	const int d = fstat(at, st) || !S_ISDIR(st->st_mode) ? -1 : openat(at, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	DIR *const dir = d < 0 ? NULL : fdopendir(d);
	const bool ok = dir && readdir(dir);
	if (dir)
		closedir(dir);
	return ok;
}

int main(int argc, char **argv)
{
	char lock_at[128], at[128], b[128];
	struct stat st;
	int tell[2], go[2];
	if (argc != 3 || strlen(argv[2]) > 32 || !*argv[2] || strchr(argv[2], '/')) {
		fprintf(stderr, "usage: pkg-mount <package> <name>   (usr/lib/arielos/image-mount runs it)\n");
		return 1;
	}
	for (int fd; (fd = open("/dev/null", O_RDWR)) < 3;)      /* 0, 1 and 2 are taken from here on */
		if (fd < 0)
			return 1;
	snprintf(at, sizeof at, TOP "/%s-app0", argv[2]);
	snprintf(lock_at, sizeof lock_at, RUN "/%s", argv[2]);
	log_fd = open(LOG, O_WRONLY | O_APPEND | O_CLOEXEC);
	S.package = open(argv[1], O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY);
	if (S.package < 0 || fstat(S.package, &st) || !S_ISREG(st.st_mode))
		fail(1, "the package is not a file that can be read");
	S.src = (struct pkg_src){ pkg_fd_read, &S.package, (uint64_t)st.st_size };
	S.mtime = (uint64_t)st.st_mtime;
	mkdir("/run/ariel", 0755), mkdir(RUN, 0755);
	const int pid_file = open(lock_at, O_RDWR | O_CREAT | O_CLOEXEC, 0600);      /* this program's alone */
	snprintf(b, sizeof b, "/proc/self/fd/%d", pid_file);
	const int lock = pid_file < 0 ? -1 : open(b, O_RDONLY | O_CLOEXEC);      /* the same file: what the server keeps */
	if (lock < 0)
		fail(1, "io: no lock: %s", strerror(errno));
	for (int i = 0; flock(lock, LOCK_EX | LOCK_NB); i++) {
		if (i == 30)
			fail(1, "io: the package's last server has not ended");
		nanosleep(&(struct timespec){ 0, 100000000 }, NULL);
	}
	held = lock_at;
	S.fuse = open("/dev/fuse", O_RDWR | O_CLOEXEC);
	if (S.fuse < 0)
		fail(1, "io: this kernel cannot mount a package: /dev/fuse: %s", strerror(errno));
	if (pipe2(tell, O_CLOEXEC) || pipe2(go, O_CLOEXEC))
		fail(1, "io: %s", strerror(errno));

	const pid_t p = fork();
	if (p < 0)
		fail(1, "io: %s", strerror(errno));
	if (!p) {
		close(pid_file);
		/* only what it needs, whatever the caller left open (image-mount's own lock); no terminal, no pipe of the caller's */
		int *const keep[] = { &S.package, &S.fuse, &S.log, &S.tell, &S.go }, mine = fcntl(lock, F_DUPFD, 100);
		S.log = log_fd, S.tell = tell[1], S.go = go[0];
		for (int i = 0; i < 5; i++)
			*keep[i] = *keep[i] < 0 ? -1 : fcntl(*keep[i], F_DUPFD, 101 + i);
		const int nul = open("/dev/null", O_RDWR);
		dup2(nul, 0), dup2(nul, 1), dup2(nul, 2);
		if (mine != 100 || close_range(3, 99, 0) || close_range(106, ~0u, 0) || chdir("/"))
			_exit(1);
		server();
	}
	close(tell[1]), close(go[0]);
	const int n = snprintf(b, sizeof b, "%d\n", (int)p);
	if (ftruncate(pid_file, 0) || pwrite(pid_file, b, (size_t)n, 0) != n)      /* who unmounts ends a server that does not end */
		fail(1, "io: the lock: %s", strerror(errno));
	struct verdict v;
	ssize_t got;
	while ((got = read(tell[0], &v, sizeof v)) < 0 && errno == EINTR)
		;
	if (got != sizeof v) {
		int how = 0;
		waitpid(p, &how, 0);
		fail(1, "io: the package's server ended while it opened the package (%s %d)", WIFSIGNALED(how) ? "signal" : "exit", WIFSIGNALED(how) ? WTERMSIG(how) : WEXITSTATUS(how));
	}
	v.text[sizeof v.text - 1] = 0;
	if (v.code) {
		for (char *c = v.text; *c; c++)         /* the server's words: it has read the package */
			if ((uint8_t)*c < 0x20 || *c == 0x7F)
				*c = '?';
		fail(v.code == 2 || v.code == 3 ? v.code : 1, "%s", v.text);
	}

	const int fs = make_fs(S.fuse);
	if (fs < 0)
		fail(1, "io: the package could not be mounted: %s", strerror(errno));
	close(S.fuse);                          /* the server's alone: if it dies, the kernel answers for it */
	if (write(go[1], "g", 1) != 1 || !answers(fs, &st))
		fail(1, "io: the mounted package does not answer: %s", strerror(errno));
	/* the kernel's readahead for it, 128 KiB unless told */
	snprintf(b, sizeof b, "/sys/class/bdi/%u:%u/read_ahead_kb", major(st.st_dev), minor(st.st_dev));
	const int ra = open(b, O_WRONLY | O_CLOEXEC);
	const bool ahead = ra >= 0 && dprintf(ra, "%u", AHEAD_KB) > 0;
	if (mkdir(at, 0755) && errno != EEXIST)
		fail(1, "io: the mount point could not be made: %s", strerror(errno));
	if (move_mount(fs, "", AT_FDCWD, at, MOVE_MOUNT_F_EMPTY_PATH)) {
		const int e = errno;
		rmdir(at);
		fail(1, "io: the package could not be mounted: %s", strerror(e));
	}
	say(log_fd, "a package mounted read only (%llu MiB of files, index %llu KiB%s)", (unsigned long long)(v.bytes >> 20),
	    (unsigned long long)(v.memory >> 10), ahead ? "" : "; its readahead was not set");
	return 0;
}
