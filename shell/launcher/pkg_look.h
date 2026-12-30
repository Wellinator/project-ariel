/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - one file of the package list looked at (sdk/CONTRACT-package-installer.md section 3): what it is, its
 * name, id, version and icon, and whether Ariel can install it. The worker's side of launcher/pkg_list.h: every function
 * here runs on a job's thread (slow_at.h), never on the menu's. Header-only, CPU only; shell/pkg_list_test.
 *
 * A package comes from anywhere, so the launcher does not look inside it: usr/lib/arielos/pkg-check does, with no rights
 * (system/pkg_check.c, "--list"; what the two say: system/libs/pkg_check.h). It is not trusted either, since a package could have
 * taken it over: it has PKG_LOOK_MS in all, then it is killed; what it says has a place of a fixed size; its param.json
 * and its icon are bounded, and copied out of the memory it can write to before they are read. One that hangs, dies or
 * says what cannot be is PKG_R_IO for that file alone.
 *
 * An exFAT image is known by its first bytes, as ariel_copy knows it (is_package), and nothing more of it is read.
 */
#ifndef ARIEL_LAUNCHER_PKG_LOOK_H
#define ARIEL_LAUNCHER_PKG_LOOK_H

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include "param.h"
#include "png.h"
#include "slow_at.h"
#include "../../system/libs/pkg_check.h"

#define PKG_CHECK_PROG "/usr/lib/arielos/pkg-check"
#define PKG_LOOK_MS    10000            /* below slow_io.h's limit: a package that hangs its reader is not a drive that stopped */
#define PKG_LOOK_CPU   (PKG_LOOK_MS / 1000)     /* s: one thread cannot use more in that time, so only one left alone in a loop meets it */
#define PKG_ICON_BYTES (4u << 20)       /* an icon larger than this, or than PKG_ICON_DIM a side, is not shown */
#define PKG_ICON_DIM   1024u            /* the packages seen have 512 */

enum pkg_platform { PKG_P_UNKNOWN, PKG_P_PS5, PKG_P_PS4 };
enum pkg_row_kind { PKG_K_UNKNOWN = PKGC_UNKNOWN, PKG_K_BASE = PKGC_BASE, PKG_K_UPDATE = PKGC_UPDATE, PKG_K_ADDON = PKGC_ADDON, PKG_K_IMAGE };
/* the contract's section 6, in its order; the list itself gives those up to PKG_R_ADDON and PKG_R_IO */
enum pkg_reason {
	PKG_R_NONE, PKG_R_STORE, PKG_R_ENCRYPTED, PKG_R_DAMAGED, PKG_R_SPLIT, PKG_R_UNKNOWN, PKG_R_NOT_A_TITLE, PKG_R_UPDATE, PKG_R_ADDON,
	PKG_R_INSTALLED, PKG_R_NO_SPACE, PKG_R_LOCATION, PKG_R_FAT32, PKG_R_READ_ONLY, PKG_R_SOURCE, PKG_R_BUSY, PKG_R_IO,
	PKG_R_CHANGED,                  /* another file there, or none: a job's end alone */
	PKG_REASONS
};
static const char *const pkg_reason_word[PKG_REASONS] = {
	"", "encrypted-store", "encrypted-image", "damaged", "incomplete-split", "unknown-format", "not-a-title", "update-not-supported",
	"add-on-not-supported", "already-installed", "no-space", "location-missing", "too-large-for-fat32", "read-only", "source-gone", "busy", "io", "changed",
};

/* the tests' controls, each a rule left out; never in the launcher */
enum { PKG_CTL_LINKS = 1, PKG_CTL_CASE = 2, PKG_CTL_EXT = 4, PKG_CTL_LOCK = 8, PKG_CTL_NAMELESS = 16, PKG_CTL_TITLE = 32, PKG_CTL_ORDER = 64,
       PKG_CTL_FOCUS = 128, PKG_CTL_AGAIN = 256, PKG_CTL_LATE = 512, PKG_CTL_NO_LIMIT = 1024, PKG_CTL_TRUST = 2048, PKG_CTL_INSTALLED = 4096,
       PKG_CTL_GROWING = 8192, PKG_CTL_CUT = 16384, PKG_CTL_SILENT = 32768, PKG_CTL_BAD = 1 << 16, PKG_CTL_STALL = 1 << 17, PKG_CTL_FIRST = 1 << 18,
       PKG_CTL_ICON = 1 << 19, PKG_CTL_ENDED = 1 << 20, PKG_CTL_LEAVE = 1 << 21, PKG_CTL_INODE = 1 << 22,
       PKG_CTL_COUNT = 1 << 23, PKG_CTL_RECOUNT = 1 << 24, PKG_CTL_RESTART = 1 << 25, PKG_CTL_ONCE = 1 << 26 };
#ifdef PKG_LIST_CONTROLS
static atomic_uint pkg_ctl;
#else
#define pkg_ctl 0u
#endif

struct pkg_look_cfg {
	const char *prog;               /* NULL: PKG_CHECK_PROG */
	int ms;                         /* 0: PKG_LOOK_MS */
	unsigned side;                  /* the icon's side in pixels; 0: none is made */
};
struct pkg_looked {
	unsigned char platform, kind, reason;   /* reason PKG_R_NONE: it can be installed */
	int io;                                 /* PKG_R_IO: errno, 0 when pkg-check failed */
	char name[PARAM_STR], id[64], version[16];      /* "": not known */
	uint8_t *icon;                          /* side x side RGBA8, malloc'd; NULL: none */
	char why[200];                          /* for the log */
};

int memfd_create(const char *name, unsigned flags);     /* glibc declares it only under _GNU_SOURCE */

/* text for a row: control characters as '?', cut to n - 1 bytes and never inside a letter (UTF-8) */
static inline void pkg_text(char *to, size_t n, const char *from)
{
	size_t l = 0, i;
	for (; from[l] && l + 1 < n; l++)
		to[l] = (unsigned char)from[l] < 0x20 || from[l] == 0x7f ? '?' : from[l];
	for (i = l; i && l - i < 3 && ((unsigned char)to[i - 1] & 0xC0) == 0x80; i--)
		;
	const unsigned char lead = i ? (unsigned char)to[i - 1] : 0;
	if (l - i + 1 < (lead >= 0xF0 ? 4u : lead >= 0xE0 ? 3u : lead >= 0xC0 ? 2u : 1u) && !(pkg_ctl & PKG_CTL_CUT))
		l = i - 1;
	to[l] = 0;
}

/* ---- pkg-check ---- */

struct pkg_ear { int fd; uint64_t end; const uint8_t *room; };

/* n bytes of its answer; false: it ended, its time did, or the job was told to */
static inline bool pkg_hear(const struct pkg_ear *e, void *to, size_t n)
{
	for (char *b = to; n;) {
		struct pollfd f = { .fd = e->fd, .events = POLLIN };
		if (slow_over() || (slow_now() >= e->end && !(pkg_ctl & PKG_CTL_NO_LIMIT)))
			return false;
		if (poll(&f, 1, 20) <= 0)
			continue;
		const ssize_t r = read(e->fd, b, n);
		if (r < 0 && errno == EINTR)
			continue;
		if (r <= 0)
			return false;
		b += r, n -= (size_t)r;
	}
	slow_beat();
	return true;
}
/* file i of sce_sys, size bytes, malloc'd with a 0 after it. false: it is lost; *b NULL: that file cannot be read */
static inline bool pkg_meta(const struct pkg_ear *e, uint32_t i, uint32_t size, char **b)
{
	*b = malloc((size_t)size + 1);
	for (uint32_t at = 0; *b && at < size;) {
		const uint32_t n = size - at < PKGC_ROOM ? size - at : PKGC_ROOM;
		const struct pkgc_ask a = { .op = PKGC_META, .meta = i, .n = n, .at = at };
		struct pkgc_say s;
		if (send(e->fd, &a, sizeof a, MSG_NOSIGNAL) != sizeof a || !pkg_hear(e, &s, sizeof s) || !s.ok) {
			const bool lost = slow_over() || slow_now() >= e->end || recv(e->fd, &s, 1, MSG_PEEK | MSG_DONTWAIT) == 0;
			free(*b);
			*b = NULL;
			return !lost;
		}
		memcpy(*b + at, e->room, n);
		at += n;
	}
	if (*b)
		(*b)[size] = 0;
	return true;
}

/* ariel_copy's rule for a title's id (title_id_of) */
static inline bool pkg_id_plain(const char *id)
{
	const size_t n = strlen(id);
	return n && n < 64 && id[0] != '.' && !id[strspn(id, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")];
}
static inline uint8_t *pkg_icon(const char *b, uint32_t n, unsigned side)
{
	struct png_image im;
	char err[160];
	const uint32_t w = n < 24 ? 0 : png_be32((const uint8_t *)b + 16), h = n < 24 ? 0 : png_be32((const uint8_t *)b + 20);
	if (!w || !h || ((w > PKG_ICON_DIM || h > PKG_ICON_DIM) && !(pkg_ctl & PKG_CTL_TRUST)) || png_decode(b, n, &im, err, sizeof err))
		return NULL;
	uint8_t *const p = malloc((size_t)side * side * 4);
	if (p)
		png_cover(im.rgba, im.w, im.h, p, side, side, 50, 50);
	png_free(&im);
	return p;
}

/* what it says of the package, into o; false: it is not to be believed */
static inline bool pkg_said(const struct pkg_ear *e, unsigned side, struct pkg_looked *o)
{
	static const char none[PKGC_PASSCODE];
	struct pkgc_head h;
	struct pkgc_meta m;
	uint32_t param = PKGC_METAS, icon = PKGC_METAS, param_size = 0, icon_size = 0;
	if (send(e->fd, none, sizeof none, MSG_NOSIGNAL) != sizeof none || !pkg_hear(e, &h, sizeof h) || h.word != PKGC_WORD || h.nmeta > PKGC_METAS)
		return false;
	h.verdict[sizeof h.verdict - 1] = h.why[sizeof h.why - 1] = 0;
	pkg_text(o->why, sizeof o->why, h.why);
	if (h.kind > PKGC_ADDON || (h.ready && (h.kind != PKGC_BASE || strcmp(h.verdict, "ready"))))
		return false;
	o->platform = !h.known ? PKG_P_UNKNOWN : h.ps5 ? PKG_P_PS5 : PKG_P_PS4;
	o->kind = h.kind;
	o->io = h.sys;
	o->reason = h.ready ? PKG_R_NONE : PKG_REASONS;
	for (unsigned r = PKG_R_STORE; !h.ready && r < PKG_REASONS; r++)
		if ((r <= PKG_R_ADDON || r == PKG_R_IO) && !strcmp(h.verdict, pkg_reason_word[r]))
			o->reason = (unsigned char)r;
	if (o->reason == PKG_REASONS)
		return false;
	for (uint32_t i = 0; i < h.nmeta; i++) {
		if (!pkg_hear(e, &m, sizeof m))
			return false;
		m.name[sizeof m.name - 1] = 0;
		if (!strcmp(m.name, "param.json") && m.size && m.size <= PKGC_ROOM)
			param = i, param_size = (uint32_t)m.size;
		if (!strcmp(m.name, "icon0.png") && m.size && m.size <= PKG_ICON_BYTES)
			icon = i, icon_size = (uint32_t)m.size;
	}
	char *b = NULL, err[200];
	struct param_info pi;
	if (param < h.nmeta && !pkg_meta(e, param, param_size, &b))
		return false;
	if (b && !param_parse(b, param_size, &pi, err, sizeof err) && (h.ready || !(pkg_ctl & PKG_CTL_NAMELESS))) {
		if (param_name(&pi))
			pkg_text(o->name, sizeof o->name, param_name(&pi));
		if (pkg_id_plain(pi.title_id))
			snprintf(o->id, sizeof o->id, "%.63s", pi.title_id);
		pkg_text(o->version, sizeof o->version, pi.version);
	}
	free(b);
	if (h.ready && !(h.eboot && o->id[0]) && !(pkg_ctl & PKG_CTL_TITLE)) {
		o->reason = PKG_R_NOT_A_TITLE;
		snprintf(o->why, sizeof o->why, "%s", h.eboot ? "no param.json with a title's id" : "no eboot.bin");
	}
	b = NULL;
	if (side && icon < h.nmeta && !pkg_meta(e, icon, icon_size, &b))
		return false;
	if (b)
		o->icon = pkg_icon(b, icon_size, side);
	free(b);
	return true;
}

/* pkg-check started on fd, heard and ended: none is left when this returns. A drive that stopped holds it here in state D, killed or not:
 * the job's beat stands still meanwhile, and the menu leaves the job behind (slow_io.h) */
static inline void pkg_ask_check(struct pkg_looked *o, int fd, const char *file, const struct pkg_look_cfg *c)
{
	const char *const prog = c->prog ? c->prog : PKG_CHECK_PROG;
	const int room = memfd_create("pkg-room", 1u /* MFD_CLOEXEC */);
	int s[2] = { -1, -1 };
	void *map = MAP_FAILED;
	const pid_t me = getpid();
	pid_t p = -1;
	bool ok = false;
	if (room >= 0 && !ftruncate(room, PKGC_ROOM) && (map = mmap(NULL, PKGC_ROOM, PROT_READ, MAP_SHARED, room, 0)) != MAP_FAILED &&
	    !socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, s))
		p = fork();
	if (!p) {
		const int from[] = { s[1], s[1], fd, room }, to[] = { 0, 1, 3, 4 };
		int high[4];
		sigset_t none;
		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, NULL);
		signal(SIGTERM, SIG_DFL), signal(SIGINT, SIG_DFL), signal(SIGHUP, SIG_DFL), signal(SIGPIPE, SIG_DFL);
		setpgid(0, 0);
		prctl(PR_SET_PDEATHSIG, SIGKILL);       /* the launcher ends: so does it; pkg-check asks again after its change of user */
		if (getppid() != me)
			_exit(127);
		for (int i = 0; i < 4; i++)
			high[i] = fcntl(from[i], F_DUPFD_CLOEXEC, 10);
		for (int i = 0; i < 4; i++)
			if (high[i] < 0 || dup2(high[i], to[i]) < 0)
				_exit(127);
		const int nul = open("/dev/null", O_WRONLY | O_CLOEXEC);
		if (nul < 0 || dup2(nul, 2) < 0)
			_exit(127);
		setrlimit(RLIMIT_FSIZE, &(struct rlimit){ 0, 0 });
		setrlimit(RLIMIT_CPU, &(struct rlimit){ PKG_LOOK_CPU, PKG_LOOK_CPU });
		execl(prog, prog, "--list", file, (char *)NULL);
		_exit(127);
	}
	if (s[1] >= 0)
		close(s[1]);
	if (p > 0) {
		const struct pkg_ear e = { s[0], slow_now() + (uint64_t)(c->ms ? c->ms : PKG_LOOK_MS) * 1000000u, map };
		ok = pkg_said(&e, c->side, o);
		kill(p, SIGKILL);
		while (waitpid(p, NULL, 0) < 0 && errno == EINTR)
			;
	}
	if (!ok) {
		free(o->icon);
		*o = (struct pkg_looked){ .reason = PKG_R_IO, .why = "pkg-check could not look at it" };
	}
	if (s[0] >= 0)
		close(s[0]);
	if (map != MAP_FAILED)
		munmap(map, PKGC_ROOM);
	if (room >= 0)
		close(room);
}

/* the file fd, open, named `file`; its icon is the caller's to free */
static inline void pkg_look(struct pkg_looked *o, int fd, const char *file, const struct pkg_look_cfg *c)
{
	char b[12] = "";
	const size_t l = strlen(file);
	memset(o, 0, sizeof *o);
	if (pread(fd, b, 11, 0) < 0) {
		o->reason = PKG_R_IO, o->io = errno;
		snprintf(o->why, sizeof o->why, "it could not be read");
		slow_failed(o->io);
		return;
	}
	slow_beat();                    /* a sleeping disk is awake from here: the time is pkg-check's own */
	const bool named = l > 4 && !strcasecmp(file + l - 4, ".pkg");
	const bool image = pkg_ctl & PKG_CTL_EXT ? !named : !memcmp(b + 3, "EXFAT   ", 8);
	if (image)
		o->kind = PKG_K_IMAGE;
	else
		pkg_ask_check(o, fd, file, c);
	if (o->reason == PKG_R_IO && o->io)
		slow_failed(o->io);
}

#endif /* ARIEL_LAUNCHER_PKG_LOOK_H */
