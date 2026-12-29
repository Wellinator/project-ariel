/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - pkg-check: a community package looked at before it is installed, and its bytes checked while they are
 * copied (sdk/PROPOSAL-pkg-install.md 2C, step P4c). usr/lib/arielos/pkg-check; shell/ariel_copy.c runs it: libs/pkg_check.h.
 *
 * ariel_copy is root and writes to the storages, so it does not look inside a package: this program does, with its rights
 * given up before the package's first byte, as pkg-mount's server (pkg_mount.c). It has the user ariel-pkg, no capability,
 * no new privileges and a system call filter: it can read the open package, answer, and nothing else.
 *
 *   before the copy   the outer image, the kind, the inner image and its lists: all a mount will need
 *   while it goes     every 64 KiB block of the image against the package's own digest, from the memory it is copied through
 *   after it          run again on the copy: the same digests and metadata, or the copy is refused
 *
 *   pkg-check --list <name>      for the launcher's list of packages (launcher/pkg_look.h): the first of the three alone, and of
 *                                a refused package its kind, name and icon when they are in clear
 *   pkg-check --kind <package>   one line for a person or a test, "<PS4|PS5|?> <kind> <verdict>: <why>"; same rights. Exit 0
 */
#define _GNU_SOURCE
#include "libs/pkg_check.h"
#include "libs/pkg_entries.h"
#include "libs/pkg_files.h"
#include "libs/pkg_kind.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <linux/audit.h>
#include <linux/capability.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <signal.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#define ARIEL_PKG 990                   /* the image's user and group ariel-pkg (ariel-run.mk; pkg_mount.c SERVER_ID) */
#define ADDRESSES (768ull << 20)        /* 32 bytes a block, 128 MiB for a package of 256 GiB, and the lists of its files */

_Static_assert(PKGC_PASSCODE == PKG_PASSCODE_LEN, "the passcode's length");
_Static_assert(PKGC_BASE == (int)PKG_KIND_BASE && PKGC_UPDATE == (int)PKG_KIND_UPDATE && PKGC_ADDON == (int)PKG_KIND_ADDON, "the kinds");
_Static_assert(PKGC_LARGEST == PKG_ENTRY_LARGEST, "the largest file of sce_sys");

static struct {
	int package;
	bool list;                       /* --list */
	struct pkg_src src;
	struct pkg_image *image;
	struct pkg_files *files;
	struct pkg_files_reader *reader;
	struct pkg_map *map;
	char *json;                      /* PS4: param.json, made from param.sfo */
	struct { struct pkgc_meta m; uint32_t file; uint64_t at; } meta[PKGC_METAS];   /* file: in the image; else at: in the package */
	struct pkgc_head head;
	uint8_t block[PKG_BLOCK];        /* the block under way: a package's image need not start at a piece's edge */
	uint64_t next;                   /* the bytes copied so far */
} C;

/* ---- the rights ---- */

/* parent: the one that started this, as main found it */
static bool give_up_rights(pid_t parent)
{
	const struct __user_cap_header_struct h = { .version = _LINUX_CAPABILITY_VERSION_3 };
	const struct __user_cap_data_struct none[2] = { { 0 } };
	static const int calls[] = {
		SYS_read, SYS_write, SYS_pread64, SYS_munmap, SYS_mremap, SYS_brk, SYS_madvise, SYS_futex, SYS_exit, SYS_exit_group,
		SYS_rt_sigreturn, SYS_restart_syscall, SYS_getrandom,
	};
	enum { N = sizeof calls / sizeof *calls };
	struct sock_filter f[N + 16];
	unsigned n = 0;
	setrlimit(RLIMIT_CORE, &(struct rlimit){ 0, 0 });
	if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || setrlimit(RLIMIT_AS, &(struct rlimit){ ADDRESSES, ADDRESSES }))
		return false;
	if (!geteuid()) {                /* a test's user has no right to give up */
		for (int c = 0; !prctl(PR_CAPBSET_DROP, c, 0, 0, 0); c++)
			;
		if (setgroups(0, NULL) || setresgid(ARIEL_PKG, ARIEL_PKG, ARIEL_PKG) || setresuid(ARIEL_PKG, ARIEL_PKG, ARIEL_PKG) ||
		    syscall(SYS_capset, &h, none))
			return false;
	}
	/* the starter's end is this one's too, even in a loop, or it would hold the package's drive. The starter asked for it as well,
	 * but the change of user cleared that (prctl(2)); it may have ended meanwhile */
	if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent)
		return false;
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
	return !syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &p);
}

/* ---- the verdict ---- */

static bool refuse(const char *verdict, const char *why, const char *more, uint64_t at)
{
	snprintf(C.head.verdict, sizeof C.head.verdict, "%s", verdict);
	snprintf(C.head.why, sizeof C.head.why, "%s%s%s (at %#llx)", why, *more ? ": " : "", more, (unsigned long long)at);
	return false;
}
/* tools/pkg/pkgread.py's rule for one part of a package split in files: its name says it. later: not the first part */
static bool part(const char *name, bool later)
{
	const size_t n = strlen(name);
	size_t i = n < 4 || strcasecmp(name + n - 4, ".pkg") ? 0 : n - 4;
	const size_t end = i;
	while (i && isdigit((unsigned char)name[i - 1]))
		i--;
	return i && i < end && name[i - 1] == '_' && !(later && name[i] == '0');
}
static bool outer(const struct pkg_err *e, const char *name)
{
	if ((e->why == PKG_CUT && part(name, false)) || (e->why == PKG_MAGIC && part(name, true)))
		return refuse("incomplete-split", "one part of a split package", "", 0);
	C.head.sys = e->sys;
	return refuse(pkg_why_verdict(e->why), pkg_why_text(e->why), e->sys ? strerror(e->sys) : "", e->at);
}

/* a name for sce_sys that every file system takes; case ignored, as a drive's does */
static bool new_name(const char *name)
{
	const size_t n = strlen(name);
	if (!n || n >= sizeof C.meta[0].m.name || name[0] == '.' || C.head.nmeta == PKGC_METAS)
		return false;
	for (size_t i = 0; i < n; i++)
		if (!isalnum((unsigned char)name[i]) && !strchr("._-", name[i]))
			return false;
	for (uint32_t i = 0; i < C.head.nmeta; i++)
		if (!strcasecmp(C.meta[i].m.name, name))
			return false;
	return true;
}
static void add(const char *name, uint64_t size, uint32_t file, uint64_t at)
{
	if (size > PKG_ENTRY_LARGEST || !new_name(name))
		return;
	const uint32_t i = C.head.nmeta++;
	C.meta[i].m.size = size, C.meta[i].file = file, C.meta[i].at = at;
	snprintf(C.meta[i].m.name, sizeof C.meta[i].m.name, "%s", name);
}
#define MADE UINT64_MAX                  /* at: C.json */

/* sce_sys as the mount shows it, its own files only: the image's file wins over the container's (pkg_mount.c add_entries) */
static bool metadata(struct pkg_err *e)
{
	static struct pkg_entry list[PKG_ENTRIES_MAX];
	uint32_t n;
	struct pkg_files_stat st, f;
	if (!pkg_entries_read(C.image, list, &n, e))
		return false;
	if (C.json)
		add("param.json", strlen(C.json), PKG_FILES_NONE, MADE);
	const uint32_t sys = C.files ? pkg_files_find(C.files, "sce_sys", NULL) : PKG_FILES_NONE;
	if (sys != PKG_FILES_NONE && pkg_files_stat(C.files, sys, &st) && st.folder)
		for (uint32_t i = 0; i < st.count; i++)
			if (pkg_files_stat(C.files, st.first + i, &f) && !f.folder)
				add(pkg_files_name(C.files, st.first + i), f.size, st.first + i, 0);
	for (uint32_t i = 0; i < n; i++)
		add(list[i].name, list[i].size, PKG_FILES_NONE, list[i].at);
	return true;
}

/* up to n bytes of file i of the metadata into b */
static bool meta_read(uint32_t i, uint64_t at, uint8_t *b, uint32_t n, const char **why)
{
	struct pkgf_err e;
	*why = "no such bytes";
	if (i >= C.head.nmeta || at > C.meta[i].m.size || n > C.meta[i].m.size - at)
		return false;
	*why = "a file of sce_sys could not be read";
	if (C.meta[i].file != PKG_FILES_NONE)
		return pkg_files_read(C.reader, C.meta[i].file, at, b, n, &e) == (int64_t)n;
	if (C.meta[i].at == MADE)
		return memcpy(b, C.json + at, n);
	return !C.src.read(C.src.ctx, C.meta[i].at + at, b, n);
}

/* the image's digests and the metadata's bytes in one value */
static bool print(void)
{
	EVP_MD_CTX *const cx = EVP_MD_CTX_new();
	uint8_t d[32];
	bool ok = cx && pkg_map_print(C.map, d) && EVP_DigestInit_ex(cx, EVP_sha256(), NULL) == 1 && EVP_DigestUpdate(cx, d, 32) == 1 &&
	          EVP_DigestUpdate(cx, &C.image->base, sizeof C.image->base) == 1 && EVP_DigestUpdate(cx, &C.src.size, sizeof C.src.size) == 1;
	for (uint32_t i = 0; ok && i < C.head.nmeta; i++) {
		ok = EVP_DigestUpdate(cx, &C.meta[i].m, sizeof C.meta[i].m) == 1;
		for (uint64_t at = 0; ok && at < C.meta[i].m.size; at += PKG_BLOCK) {
			const uint64_t left = C.meta[i].m.size - at;
			const uint32_t n = left < PKG_BLOCK ? (uint32_t)left : PKG_BLOCK;
			const char *why;
			ok = meta_read(i, at, C.block, n, &why) && EVP_DigestUpdate(cx, C.block, n) == 1;
		}
	}
	ok = ok && EVP_DigestFinal_ex(cx, C.head.print, NULL) == 1;
	EVP_MD_CTX_free(cx);
	return ok;
}

/* all: not only the kind */
static bool look(const char *name, const char *passcode, bool all, enum pkg_kind *kind)
{
	struct pkg_err e;
	struct pkgf_err fe;
	*kind = PKG_KIND_UNKNOWN;
	C.image = pkg_open(&C.src, NULL, &e);
	if (!C.image && e.why == PKG_PASSCODE && passcode)      /* the one given only when the community's own does not open it */
		C.head.passcode = (C.image = pkg_open(&C.src, passcode, &e)) != NULL;
	if (!C.image)                   /* a store or an encrypted one: before the kind, as pkgread.py */
		return outer(&e, name);
	C.head.ps5 = C.image->ps5, C.head.known = 1;
	if (!pkg_kind_read(C.image, kind, &C.json, &e))
		return e.why == PKG_CONTAINER ? refuse("damaged", "no param.sfo that can be read", "", e.at) : outer(&e, name);
	if (*kind == PKG_KIND_UPDATE || *kind == PKG_KIND_ADDON)
		return refuse(*kind == PKG_KIND_UPDATE ? "update-not-supported" : "add-on-not-supported", *kind == PKG_KIND_UPDATE ? "an update" : "an add-on", "", 0);
	if (*kind == PKG_KIND_UNKNOWN)
		return refuse("unknown-format", "a kind of package Ariel does not know", "", 0);
	if (!(C.files = pkg_files_open(C.image, &fe)))
		return fe.why == PKGF_OUTER ? outer(&fe.outer, name) :
		       refuse(pkgf_why_verdict(&fe), pkgf_why_text(fe.why), fe.why == PKGF_KRAKEN ? kraken_why_text(fe.kraken) : "", fe.at);
	struct pkg_files_stat st;
	const uint32_t eboot = pkg_files_find(C.files, "eboot.bin", NULL);
	C.head.eboot = pkg_files_stat(C.files, eboot, &st) && !st.folder;
	if (all) {
		if (!(C.reader = pkg_files_reader_new(C.files)))
			return refuse("io", "no memory", "", 0);
		if (!metadata(&e))
			return e.why == PKG_CONTAINER ? refuse("damaged", "a file of the container is not valid", "", e.at) : outer(&e, name);
		if (!C.list && !(C.map = pkg_map_new(C.image, &e)))
			return outer(&e, name);
		if (!C.list && !print())
			return refuse("damaged", "a file of sce_sys could not be read", "", 0);
		C.head.image_blocks = C.list ? 0 : C.image->nblocks;
	}
	snprintf(C.head.verdict, sizeof C.head.verdict, "ready");
	C.head.ready = 1;
	return true;
}

/* --list: what a refused package says of itself in clear. One that pkg_open refused was not looked at whole, so each reader checks
 * its own places, and what fails gives nothing: the verdict stays */
static void in_clear(enum pkg_kind *kind)
{
	static struct pkg_image bare;
	struct pkg_err e;
	uint8_t f[0x60], c[8];
	uint64_t at = 0;
	if (!C.image) {
		if (C.src.size < sizeof f || C.src.read(C.src.ctx, 0, f, sizeof f))
			return;
		const bool fih = !memcmp(f, "\x7f" "FIH", 4), lih = !memcmp(f, "\x7f" "LIH", 4);
		C.head.known = C.head.ps5 = fih || lih;
		if (lih)
			*kind = PKG_KIND_UPDATE;
		if (fih)
			memcpy(&at, f + 0x58, 8);
		if (lih || at > C.src.size || C.src.size - at < sizeof c || C.src.read(C.src.ctx, at, c, sizeof c) || memcmp(c, "\x7f" "CNT", 4))
			return;
		const bool two = !memcmp(c + 4, "\0\2\0\1", 4), one = !memcmp(c + 4, "\0\0\0\1", 4);      /* PS5, PS4 (pkg_image.c container) */
		C.head.known = fih || two || one, C.head.ps5 = fih || two;
		if (fih ? !two : !one)
			return;
		bare.src = C.src, bare.ps5 = fih;
		C.image = &bare;
		if (!pkg_kind_read(C.image, kind, &C.json, &e))
			*kind = PKG_KIND_UNKNOWN;
	}
	C.files = NULL;                 /* the container's files alone */
	C.head.nmeta = 0;
	if (!metadata(&e))
		C.head.nmeta = 0;
}

/* ---- the copy ---- */

/* the bytes that follow the last ones: each block of the image checked when its last byte is here */
static bool data(const uint8_t *b, uint64_t at, uint32_t n, char *why, size_t wn)
{
	const uint64_t base = C.image->base, end = base + (uint64_t)C.image->nblocks * PKG_BLOCK;
	struct pkg_err e;
	snprintf(why, wn, "the bytes copied are not in order");
	if (at != C.next || n > C.src.size - at)
		return false;
	C.next = at + n;
	if (!n) {
		snprintf(why, wn, "the package ended before its size");
		return at == C.src.size;
	}
	while (n) {
		const uint32_t in = at < base ? 0 : (uint32_t)((at - base) % PKG_BLOCK);
		uint64_t part = at < base ? base - at : at < end ? PKG_BLOCK - in : n;
		if (part > n)
			part = n;
		if (at >= base && at < end) {
			memcpy(C.block + in, b, part);
			const uint32_t k = (uint32_t)((at - base) / PKG_BLOCK);
			if (in + part == PKG_BLOCK && !pkg_map_block(C.map, k, C.block, &e)) {
				snprintf(why, wn, "%s (block %u)", pkg_why_text(e.why), k);
				return false;
			}
		}
		b += part, at += part, n -= (uint32_t)part;
	}
	return true;
}

static bool all_of(int fd, void *p, size_t n, bool out)
{
	for (uint8_t *b = p; n;) {
		const ssize_t r = out ? write(fd, b, n) : read(fd, b, n);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			return false;
		b += r, n -= (size_t)r;
	}
	return true;
}

int main(int argc, char **argv)
{
	const pid_t parent = getppid();
	const bool line = argc == 3 && !strcmp(argv[1], "--kind");
	struct stat st;
	char passcode[PKGC_PASSCODE + 1] = "";
	uint8_t *room = MAP_FAILED, d[32];
	enum pkg_kind kind;
	C.list = argc == 3 && !strcmp(argv[1], "--list");
	if (!line && !C.list && argc != 2) {
		fprintf(stderr, "usage: pkg-check --kind <package>   (else ariel_copy or the launcher runs it)\n");
		return 2;
	}
	C.package = line ? open(argv[2], O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC) : 3;
	if (C.package < 0 || fstat(C.package, &st) || !S_ISREG(st.st_mode)) {
		fprintf(stderr, "pkg-check: not a file that can be read\n");
		return 1;
	}
	if (!line) {
		room = mmap(NULL, PKGC_ROOM, PROT_READ | PROT_WRITE, MAP_SHARED, 4, 0);
		if (room == MAP_FAILED || close_range(4, ~0u, 0)) {
			fprintf(stderr, "pkg-check: no shared memory\n");
			return 1;
		}
	}
	C.src = (struct pkg_src){ pkg_fd_read, &C.package, (uint64_t)st.st_size };
	C.head.word = PKGC_WORD;
	/* what libcrypto reads from files or sets up once, while it may */
	OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG, NULL);
	if (EVP_Digest("", 0, d, NULL, EVP_sha3_256(), NULL) != 1 || EVP_Digest("", 0, d, NULL, EVP_sha256(), NULL) != 1 || !give_up_rights(parent)) {
		fprintf(stderr, "pkg-check: its rights could not be given up\n");
		return 1;
	}
	if (line) {
		const char *const name = strrchr(argv[2], '/') ? strrchr(argv[2], '/') + 1 : argv[2];
		look(name, NULL, false, &kind);
		char b[400];
		const int n = snprintf(b, sizeof b, "%s %s %s: %s\n", !C.image ? "?" : C.head.ps5 ? "PS5" : "PS4", pkg_kind_name(kind), C.head.verdict, C.head.ready ? "it can be opened" : C.head.why);
		return n < 0 || !all_of(1, b, (size_t)n, true);
	}
	if (!all_of(0, passcode, PKGC_PASSCODE, false))
		return 1;
	look(argv[argc - 1], passcode[0] ? passcode : NULL, true, &kind);
	if (C.list && !C.head.ready)
		in_clear(&kind);
	C.head.kind = (uint8_t)kind;
	if (C.map)
		for (uint32_t i = 0; i < C.image->nblocks; i++)
			C.head.unchecked += !pkg_map_has(C.map, i);
	if (!C.head.ready && !C.list)
		C.head.nmeta = 0;
	if (!all_of(1, &C.head, sizeof C.head, true))
		return 1;
	for (uint32_t i = 0; i < C.head.nmeta; i++)
		if (!all_of(1, &C.meta[i].m, sizeof C.meta[i].m, true))
			return 1;
	struct pkgc_ask a;
	while ((C.head.ready || C.list) && all_of(0, &a, sizeof a, false)) {
		struct pkgc_say s = { 0 };
		const char *why = "not a request";
		if (a.n > PKGC_ROOM)
			;
		else if (a.op == PKGC_META)
			s.ok = meta_read(a.meta, a.at, room, a.n, &why);
		else if (a.op == PKGC_DATA && C.map)
			s.ok = data(room, a.at, a.n, s.why, sizeof s.why), why = NULL;
		if (!s.ok && why)
			snprintf(s.why, sizeof s.why, "%s", why);
		if (!all_of(1, &s, sizeof s, true))
			break;
	}
	return 0;
}
