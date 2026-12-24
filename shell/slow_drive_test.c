/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the menu thread never waits for a drive (launcher/slow_io.h, shell/docs/slow-drives.md). The launcher's
 * own functions run a menu's turns, in launcher.c's order, on a scratch system root while a drive's file calls really block.
 *
 * How a call blocks: this process filters its own path calls (openat, newfstatat, statx, statfs, readlink, access) with a
 * seccomp user notification (seccomp_unotify(2)): a thread started before the filter, so not under it, gets each call with
 * its thread and its path, and lets it go on, holds it until the test releases the drive, answers late, or ends it with
 * EIO. A held call does not return and its thread does nothing meanwhile, as in state D on a drive that stopped; what is
 * not the same is that a signal could end it, and no test here sends one. The same thread notes every call the menu's
 * thread makes on a drive: the rule is that there are none. A menu's call that is held is let go after MENU_HELD_MS, so a
 * control ends.
 *
 * Which drive a path is on is worked out here on its own (its text, or the text of the link in user/app it goes through),
 * not with slow_at.h's function.
 *
 * Arguments: none = every test and control; <name> = that test alone. Exit 0: every test passed and every control failed.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stddef.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <zlib.h>

/* each job's thread is noted with its job, so that a call it makes on a drive without saying so first (slow_at) is seen */
static int noted_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
#define pthread_create noted_create
#include "launcher/library.h"
#include "launcher/register.h"
#include "launcher/slow_io.h"
#include "launcher/lib_look.h"
#include "launcher/drive_space.h"
#include "launcher/place_look.h"
#include "launcher/dirsize.h"
#include "launcher/damaged.h"
#include "launcher/backdrop.h"
#include "launcher/home.h"
#include "launcher/title_follow.h"

#undef pthread_create
static struct { atomic_int tid; struct slow_job *j; } who[512];
static atomic_uint nwho;
struct noted { void *(*f)(void *); void *arg; };
static void *noted_thread(void *arg)
{
	const struct noted w = *(struct noted *)arg;
	free(arg);
	const unsigned i = atomic_fetch_add(&nwho, 1) % 512;
	who[i].j = w.arg;
	atomic_store(&who[i].tid, (int)syscall(SYS_gettid));
	void *r = w.f(w.arg);
	atomic_store(&who[i].tid, 0);
	return r;
}
static int noted_create(pthread_t *th, const pthread_attr_t *at, void *(*f)(void *), void *arg)
{
	struct noted *w = malloc(sizeof *w);
	*w = (struct noted){ f, arg };
	return pthread_create(th, at, noted_thread, w);
}

#define MENU_HELD_MS 200                /* a held call of the menu's thread is let go then (the controls) */
#define TURN_MS      33.0               /* two frames at 60 Hz: what a turn may take */
#define LIMIT_NS     150000000ull       /* the tests' limit, for 15 s: the rule is the same */
#define SHORT_NS     (LIMIT_NS / 3)

/* ---- the drives' word on each call ---- */

/* LATE: held for late_ns, then it goes on. FLAP: the storage's own folder answers (as block 0 of a drive being reset
 * does), every other call is held for late_ns, then ends with EIO */
enum { GO, HOLD, FAIL, LATE, FLAP };
#define OTHER SLOW_N                    /* <root>/srv: a storage the launcher has no name for */
static atomic_int mode[SLOW_N + 1];
static atomic_ullong late_ns;
static atomic_uint menu_calls, all_calls, unsaid;
static char menu_what[300], unsaid_what[300];
static char top[64];                    /* the scratch root */
static pid_t menu_tid;
static int note_fd = -1;
static atomic_bool setup_on;            /* the test's own work, not the launcher's: always let go */

static int drive_of_text(const char *p)
{
	const size_t n = strlen(top);
	if (!n || strncmp(p, top, n))
		return -1;
	p += n;
	if (!strncmp(p, "/mnt/usb", 8) && p[8] >= '0' && p[8] <= '7' && (!p[9] || p[9] == '/'))
		return p[8] - '0';
	if (!strncmp(p, "/srv", 4) && (!p[4] || p[4] == '/'))
		return OTHER;
	return !strncmp(p, "/mnt/ext1", 9) && (!p[9] || p[9] == '/') ? 8 : -1;
}
/* follow: the call goes through a link that is its last name too */
static int drive_of(const char *p, bool follow)
{
	char link[400], to[4096];
	const int k = drive_of_text(p);
	const int n = snprintf(link, sizeof link, "%s/user/app/", top);
	if (k >= 0 || strncmp(p, link, (size_t)n))
		return k;
	const char *rest = strchr(p + n, '/');
	if (!rest && !follow)
		return -1;
	snprintf(link, sizeof link, "%.*s", (int)(rest ? (size_t)(rest - p) : strlen(p)), p);
	const ssize_t l = readlink(link, to, sizeof to - 1);
	if (l <= 0)
		return -1;
	to[l] = 0;
	return drive_of_text(to);
}

static void answer(uint64_t id, int err)
{
	struct seccomp_notif_resp a = { .id = id, .error = -err, .flags = err ? 0 : SECCOMP_USER_NOTIF_FLAG_CONTINUE };
	ioctl(note_fd, SECCOMP_IOCTL_NOTIF_SEND, &a);
}
static void *notes(void *arg)
{
	struct held { uint64_t id, since; int k; bool menu; } h[128];
	unsigned n = 0;
	(void)arg;
	while (note_fd < 0)
		usleep(100);
	for (;;) {
		struct pollfd p = { note_fd, POLLIN, 0 };
		poll(&p, 1, n ? 1 : 20);
		if (p.revents & POLLIN) {
			struct seccomp_notif q;
			memset(&q, 0, sizeof q);
			if (ioctl(note_fd, SECCOMP_IOCTL_NOTIF_RECV, &q))
				continue;
			const bool menu = (pid_t)q.pid == menu_tid;
			const long nr = q.data.nr;
			const bool at0 = nr == __NR_statfs || nr == __NR_readlink || nr == __NR_access;
			const char *path = (const char *)(uintptr_t)q.data.args[at0 ? 0 : 1];   /* this process's memory */
			const bool follow = nr == __NR_readlink || nr == __NR_readlinkat ? false
			                    : nr == __NR_newfstatat ? !(q.data.args[3] & AT_SYMLINK_NOFOLLOW)
			                    : nr == __NR_statx ? !(q.data.args[2] & AT_SYMLINK_NOFOLLOW)
			                    : nr == __NR_openat ? !(q.data.args[2] & O_NOFOLLOW) : true;
			const int k = menu && atomic_load(&setup_on) ? -1 : path ? drive_of(path, follow) : -1;
			if (k >= 0) {
				atomic_fetch_add(&all_calls, 1);
				bool said = menu;
				for (unsigned i = 0; i < 512 && !said; i++)     /* its thread waits here: the job is there */
					said = atomic_load(&who[i].tid) == (int)q.pid && atomic_load(&who[i].j->at) == (k == OTHER ? 0 : k + 1);
				if (!said && !atomic_fetch_add(&unsaid, 1))
					snprintf(unsaid_what, sizeof unsaid_what, "call %ld on %.200s", nr, path + strlen(top));
				if (menu && !atomic_fetch_add(&menu_calls, 1))
					snprintf(menu_what, sizeof menu_what, "call %ld on %.200s", nr, path + strlen(top));
			}
			const int m = k >= 0 ? atomic_load(&mode[k]) : GO;
			if (m == GO || (m != FAIL && n == 128) || (m == FLAP && strlen(path) == strlen(top) + 9))
				answer(q.id, 0);
			else if (m == FAIL)
				answer(q.id, EIO);
			else
				h[n++] = (struct held){ q.id, slow_now(), k, menu };
		}
		for (unsigned i = 0; i < n;) {
			const int m = atomic_load(&mode[h[i].k]);
			const uint64_t t = slow_now() - h[i].since;
			if (m == GO || m == FAIL || ((m == LATE || m == FLAP) && t > atomic_load(&late_ns)) ||
			    (h[i].menu && t > MENU_HELD_MS * 1000000ull)) {
				answer(h[i].id, m == FAIL || (m == FLAP && !h[i].menu) ? EIO : 0);
				h[i] = h[--n];
			} else
				i++;
		}
	}
	return NULL;
}
static bool notes_start(void)
{
#define NOTE(nr) BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, nr, 0, 1), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_USER_NOTIF)
	struct sock_filter f[] = {
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
		NOTE(__NR_openat), NOTE(__NR_newfstatat), NOTE(__NR_statx), NOTE(__NR_statfs), NOTE(__NR_readlink),
		NOTE(__NR_readlinkat), NOTE(__NR_access),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
	};
	struct sock_fprog p = { sizeof f / sizeof f[0], f };
	pthread_t t;
	menu_tid = (pid_t)syscall(SYS_gettid);
	if (pthread_create(&t, NULL, notes, NULL) || prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0))
		return false;
	const int fd = (int)syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_NEW_LISTENER, &p);
	if (fd < 0)
		return false;
	note_fd = fd;
	return true;
}

/* ---- the scratch root ---- */

static void own(bool on) { atomic_store(&setup_on, on); }

static void mk(const char *fmt, ...)
{
	char p[700];
	va_list a;
	va_start(a, fmt);
	const int n = snprintf(p, sizeof p, "%s/", top);
	vsnprintf(p + n, sizeof p - (size_t)n, fmt, a);
	va_end(a);
	for (char *s = p + 1; (s = strchr(s, '/')); s++) {
		*s = 0;
		mkdir(p, 0755);
		*s = '/';
	}
	mkdir(p, 0755);
}
static void put(const char *rel, const void *b, size_t n)
{
	char p[700];
	snprintf(p, sizeof p, "%s/%s", top, rel);
	FILE *f = fopen(p, "w");
	if (f) {
		fwrite(b, 1, n, f);
		fclose(f);
	}
}
static int rm_one(const char *p, const struct stat *st, int f, struct FTW *w)
{
	(void)st, (void)f, (void)w;
	return remove(p);
}
static void gone(const char *rel)
{
	char p[700];
	snprintf(p, sizeof p, "%s%s%s", top, rel[0] ? "/" : "", rel);
	nftw(p, rm_one, 16, FTW_DEPTH | FTW_PHYS);
}

/* a square picture of one grey, 8-bit RGB */
static void png(const char *rel, unsigned w, unsigned h, unsigned char v)
{
	const size_t rl = 1 + 3u * w, raw = rl * h;
	unsigned char *b = calloc(1, raw), *z = malloc(compressBound(raw)), out[8 + 25] = "\x89PNG\r\n\x1a\n", t[12];
	uLongf zn = compressBound(raw);
	char p[700];
	for (unsigned y = 0; y < h; y++)
		memset(b + y * rl + 1, v, 3u * w);
	compress(z, &zn, b, raw);
	snprintf(p, sizeof p, "%s/%s", top, rel);
	FILE *f = fopen(p, "w");
#define BE(q, x) ((q)[0] = (unsigned char)((x) >> 24), (q)[1] = (unsigned char)((x) >> 16), (q)[2] = (unsigned char)((x) >> 8), (q)[3] = (unsigned char)(x))
	BE(out + 8, 13u);
	memcpy(out + 12, "IHDR", 4);
	BE(out + 16, w);
	BE(out + 20, h);
	memcpy(out + 24, "\x08\x02\x00\x00\x00", 5);
	const unsigned long c1 = crc32(0, out + 12, 17);
	BE(out + 29, c1);
	fwrite(out, 1, 33, f);
	BE(t, (unsigned long)zn);
	memcpy(t + 4, "IDAT", 4);
	fwrite(t, 1, 8, f);
	fwrite(z, 1, zn, f);
	const unsigned long c2 = crc32(crc32(0, t + 4, 4), z, (uInt)zn);
	BE(t, c2);
	fwrite(t, 1, 4, f);
	memcpy(t, "\0\0\0\0IEND\xae\x42\x60\x82", 12);
	fwrite(t, 1, 12, f);
	fclose(f);
	free(b), free(z);
}

static void title(const char *where, const char *id, const char *name)
{
	char p[300], js[300];
	mk("%s/sce_sys", where);
	snprintf(p, sizeof p, "%s/eboot.bin", where);
	put(p, "12345", 5);
	snprintf(p, sizeof p, "%s/sce_sys/param.json", where);
	const int n = snprintf(js, sizeof js, "{\"titleId\":\"%s\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\","
	                       "\"en-US\":{\"titleName\":\"%s\"}}}", id, name);
	put(p, js, (size_t)n);
	snprintf(p, sizeof p, "%s/sce_sys/icon0.png", where);
	png(p, 64, 64, (unsigned char)(40 + id[strlen(id) - 1]));
	snprintf(p, sizeof p, "%s/sce_sys/pic0.png", where);
	png(p, 64, 36, (unsigned char)(90 + id[strlen(id) - 1]));
	/* made long ago: a folder that changes is registered only once it is quiet (register.h) */
	const struct timespec old[2] = { { .tv_sec = 1700000000 }, { .tv_sec = 1700000000 } };
	snprintf(js, sizeof js, "%s/%s/sce_sys", top, where);
	utimensat(AT_FDCWD, js, old, 0);
	js[strlen(js) - 8] = 0;
	utimensat(AT_FDCWD, js, old, 0);
}
/* the same, moved in whole: a new title, seen by the folder watches */
static void title_in(const char *where, const char *id, const char *name)
{
	char a[300], b[300];
	title("stage", id, name);
	snprintf(a, sizeof a, "%s/stage", top);
	snprintf(b, sizeof b, "%s/%s", top, where);
	rename(a, b);
}
/* the kernel's mountinfo: a line for each storage of the mask, ids: its mount IDs */
static void mounts(unsigned mask, const unsigned ids[SLOW_N])
{
	char t[2048] = "21 1 0:20 / / rw - overlay overlay rw\n";
	for (int k = 0; k < SLOW_N; k++) {
		char mp[16];
		snprintf(mp, sizeof mp, k == SLOW_SSD ? "ext1" : "usb%d", k);
		if (mask >> k & 1u)
			snprintf(t + strlen(t), sizeof t - strlen(t), "%u 21 8:1 / %s/mnt/%s rw - exfat none rw\n", ids[k], top, mp);
	}
	put("mountinfo", t, strlen(t));
}

/* ---- a menu ---- */

static struct menu {
	struct slow_io io;
	struct reg_cfg c;
	struct reg_live live;
	struct look look;
	struct drive_space space;
	struct place_look place;
	struct dirsize size;
	struct dmg_scan dmg;
	struct backdrop_worker *bw;     /* on the heap: a thread left behind may still have it */
	struct lib_title lib[LIB_MAX_TITLES];
	int n;
	struct lib_atlas atlas;
	unsigned adopted, lost_covers;
	const char *want;               /* place_look's folder */
	enum place_state at;
	unsigned back_there;            /* a call put back on the menu's thread (the control) */
	double slowest;
	unsigned turns;
	unsigned ids[SLOW_N];
	unsigned news, told;            /* told: the pop-ups of USB 1 */
	char games[200], mi[200];
} m;

static const struct lib_title *listed(const char *id)
{
	for (int i = 0; i < m.n; i++)
		if (!strcmp(m.lib[i].folder, id))
			return &m.lib[i];
	return NULL;
}
static bool linked(const char *id)
{
	char p[300], t[300];
	snprintf(p, sizeof p, "%s/user/app/%s", top, id);
	return readlink(p, t, sizeof t) > 0;
}
static const char *dir_of(const char *id)
{
	static char p[4][300];
	static unsigned k;
	k = (k + 1) % 4;
	snprintf(p[k], sizeof p[k], "%s/user/app/%s", top, id);
	return p[k];
}

static void adopt(struct lib_look *l)
{
	if (l->read) {
		for (int i = 0; i < l->n; i++) {        /* library_fill's: a kept title's cards from the atlas before */
			if (!l->lib[i].kept)
				continue;
			const int was = l->lib[i].kept - 1;
			if (m.atlas.rgba && l->lib[i].has_cover) {
				lib_slot_copy(&l->atlas, (unsigned)i, &m.atlas, (unsigned)was, &l->geom);
				unsigned ax, ay, bx, by;
				lib_card_xy(&l->geom, (unsigned)i, 0, &ax, &ay);
				lib_card_xy(&l->geom, (unsigned)was, 0, &bx, &by);
				const unsigned mid = lib_card_side(&l->geom, 0) / 2;
				const size_t a = ((size_t)(ay + mid) * l->atlas.w + ax + mid) * 4, b = ((size_t)(by + mid) * m.atlas.w + bx + mid) * 4;
				m.lost_covers += !l->atlas.rgba[a] || memcmp(l->atlas.rgba + a, m.atlas.rgba + b, 4) != 0;
			} else
				m.lost_covers++;
		}
		look_adopted(&m.look, l, true);
		m.n = l->n;
		memcpy(m.lib, l->lib, sizeof m.lib);
		free(m.atlas.rgba);
		m.atlas = l->atlas;
		l->atlas.rgba = NULL;
		m.adopted++;
	}
	lib_look_drop(&l->j);
}

/* One turn, as launcher.c's loop has it. */
static void turn(void)
{
	const uint64_t t0 = slow_now();
	slow_turn(&m.io, t0);
	const unsigned news = slow_news(&m.io);
	m.news |= news;
	m.told += slow_tell(&m.io) & 1u;
	look_news(&m.look, news, t0);
	if (m.bw)
		backdrop_turn(m.bw, news);
	space_turn(&m.space, &m.io, t0);
	struct lib_look *l = look_turn(&m.look, t0, false, false, false);
	if (l)
		adopt(l);
	m.at = place_look_turn(&m.place, &m.io, m.want);
	if (m.back_there) {                     /* the control: launcher.c's storage_refresh as it was */
		struct stat st;
		stat(dir_of("PPSA00001"), &st);
	}
	const double ms = (double)(slow_now() - t0) / 1e6;
	m.slowest = ms > m.slowest ? ms : m.slowest;
	m.turns++;
	usleep(1000);
}
static void turns(double ms)
{
	const uint64_t end = slow_now() + (uint64_t)(ms * 1e6);
	while (slow_now() < end)
		turn();
}
#define UNTIL(cond, ms) ({ const uint64_t end_ = slow_now() + (uint64_t)(ms) * 1000000ull; bool ok_; \
	while (!(ok_ = (cond)) && slow_now() < end_) { turn(); } ok_; })

static void mount_set(unsigned mask)
{
	own(true);
	mounts(mask, m.ids);
	own(false);
	m.io.mounts_at = 0;             /* a plain file has no event: read at the next turn, not within the second */
}

/* USB 1 with two titles, USB 2 with one, the SSD with one, the console with one. */
static bool begin(unsigned ctl, unsigned reg_ctl, unsigned look_ctl)
{
	for (int k = 0; k <= OTHER; k++)
		atomic_store(&mode[k], GO);
	own(true);
	snprintf(top, sizeof top, "/tmp/slow_drive.XXXXXX");
	if (!mkdtemp(top))
		return false;
	mk("user/app"), mk("user/home"), mk("run"), mk("mnt/usb0/homebrew"), mk("mnt/usb1/homebrew"), mk("mnt/ext1/homebrew"), mk("data/homebrew");
	title("mnt/usb0/homebrew/A", "PPSA00001", "Paper Comet");
	title("mnt/usb0/homebrew/B", "PPSA00002", "Slow Tide");
	title("mnt/usb1/homebrew/C", "PPSA00003", "Glass Orchard");
	title("mnt/ext1/homebrew/D", "PPSA00004", "Night Ferry");
	title("data/homebrew/E", "PPSA00005", "Low Sun");
	memset(&m, 0, sizeof m);
	for (unsigned k = 0; k < SLOW_N; k++)
		m.ids[k] = 40 + k;
	mounts(1u << 0 | 1u << 1 | 1u << SLOW_SSD, m.ids);
	snprintf(m.games, sizeof m.games, "%s/user/app", top);
	snprintf(m.mi, sizeof m.mi, "%s/mountinfo", top);
	own(false);
	snprintf(m.c.root, sizeof m.c.root, "%s", top);
	m.c.ctl = reg_ctl;
	reg_default_roots(&m.c);
	m.c.depth = 1;
	m.c.interval_s = 15;
	m.c.wait_s = 0;
	m.c.uid = getuid();
	m.c.gid = getgid();
	slow_open(&m.io, top, m.games, m.mi, ctl);
	m.io.limit = LIMIT_NS;
	m.io.again = LIMIT_NS;
	reg_live_open(&m.live, &m.c, slow_now(), 0);
	m.look = (struct look){ .io = &m.io, .live = &m.live, .c = &m.c, .geom = lib_geom_for(1080), .min_tiles = 8, .games = m.games,
	                        .ssd = "/mnt/ext1", .list = true, .ctl = look_ctl };
	look_ask(&m.look, true, true);
	struct lib_look *l = look_wait(&m.look);
	if (!l)
		return false;
	adopt(l);
	UNTIL(m.n == 5, 4000);          /* a folder is registered once it is quiet for a second */
	atomic_store(&menu_calls, 0);
	turns(60);
	m.slowest = 0;
	m.turns = 0;
	return m.n == 5 && listed("PPSA00001") && listed("PPSA00003") && listed("PPSA00004");
}
static void end(void)
{
	for (int k = 0; k <= OTHER; k++)
		atomic_store(&mode[k], GO);
	turns(60);                      /* what was held ends */
	if (m.bw)
		backdrop_stop(m.bw);
	own(true);
	gone("");
	own(false);
	atomic_store(&unsaid, 0);
	free(m.atlas.rgba);
}
static bool menu_ok(char *why, size_t n)
{
	const unsigned c = atomic_load(&menu_calls);
	const size_t l = strlen(why);
	snprintf(why + l, n - l, "; %u turns, the slowest %.1f ms, calls on a drive by the menu's thread %u%s%s", m.turns, m.slowest, c,
	         c ? ": " : "", c ? menu_what : "");
	const unsigned u = atomic_load(&unsaid);
	if (u)
		snprintf(why + strlen(why), n - strlen(why), "; %u calls of a job on a drive it did not name: %s", u, unsaid_what);
	return m.slowest < TURN_MS && !c && !u;
}

/* ---- the tests: true = as wanted; ctl: the control, which must give false ---- */

/* 1. USB 1 stops while its folder is looked at and the library is to be read: the menu goes on, says so after the limit,
 * keeps its titles, refuses them; USB 2, the SSD and the console go on, and a title put on USB 2 appears. Then USB 1
 * answers: the state ends by itself, and a title put there meanwhile appears. ctl: a call on the menu's thread */
static bool t_blocked(unsigned ctl, char *why, size_t n)
{
	bool ok = begin(0, 0, 0);
	m.back_there = ctl;
	m.c.interval_s = 2;             /* the full resync finds the new titles (15 s in the launcher) */
	m.live.s.full_at = slow_now() + 2000000000ull;
	atomic_store(&mode[0], HOLD);
	m.want = dir_of("PPSA00001");
	const uint64_t t0 = slow_now();
	turns(20);
	look_ask(&m.look, false, true);
	const bool said = UNTIL(slow_silent(&m.io, 0), 2000);
	const double after = (double)(slow_now() - t0) / 1e6;
	const bool others = !slow_silent(&m.io, 1) && !slow_silent(&m.io, SLOW_SSD);
	turns(100);
	const bool place = m.at == PLACE_SILENT;
	char toast[200], line[100];
	const bool refused = space_play_refused(&m.io, dir_of("PPSA00001"), "Paper Comet", toast, sizeof toast);
	const bool free2 = !space_play_refused(&m.io, dir_of("PPSA00003"), "Glass Orchard", line, sizeof line);
	space_silent_text(0, line, sizeof line);
	m.want = dir_of("PPSA00003");
	const bool other = UNTIL(m.at == PLACE_KNOWN, 1000) && m.place.at.mnt;
	own(true);
	title_in("mnt/usb1/homebrew/F", "PPSA00006", "Tin Harbor");
	own(false);
	const bool seen = UNTIL(listed("PPSA00006"), 8000);
	const bool kept = listed("PPSA00001") && listed("PPSA00002") && linked("PPSA00001") && !m.lost_covers;
	own(true);
	title_in("mnt/usb0/homebrew/G", "PPSA00007", "Old Signal");
	own(false);
	atomic_store(&mode[0], GO);
	const bool back = UNTIL(!slow_silent(&m.io, 0), 2000), late = UNTIL(listed("PPSA00007"), 8000);
	m.want = dir_of("PPSA00001");
	const bool again = UNTIL(m.at == PLACE_KNOWN, 1000) && m.place.at.mnt;
	snprintf(why, n, "said %d after %.0f ms (\"%s\", \"%s\"), the others on %d; its titles kept %d; USB 2 looked at %d, its new title %d; "
	         "answers: cleared %d, its new title %d, looked at %d", said, after, line, toast, others, kept, other, seen, back, late, again);
	ok = menu_ok(why, n) && ok;
	end();
	return ok && said && after < 1000 && others && place && refused && free2 && other && seen && kept && back && late && again;
}

/* 2. USB 1 answers late, but inside the limit: nothing is said, the answer is used. Then later than the limit: said, and
 * cleared once it answers; the late call's own answer is not used (another look gives it). ctl: no limit (NEVER) */
static bool t_late(unsigned ctl, char *why, size_t n)
{
	bool ok = begin(ctl ? SLOW_CTL_NEVER : 0, 0, 0);
	atomic_store(&late_ns, SHORT_NS / 4);
	atomic_store(&mode[0], LATE);
	m.want = dir_of("PPSA00001");
	const bool slow = UNTIL(m.at == PLACE_KNOWN, 2000), quiet = !slow_silent(&m.io, 0);
	place_look_again(&m.place);
	atomic_store(&late_ns, LIMIT_NS * 3);
	turns(5);
	const unsigned asked = m.place.serial;
	const bool said = UNTIL(slow_silent(&m.io, 0), 1000);
	const bool unused = !m.place.have;
	atomic_store(&late_ns, SHORT_NS / 4);
	const bool back = UNTIL(!slow_silent(&m.io, 0), 3000), known = UNTIL(m.at == PLACE_KNOWN, 2000);
	snprintf(why, n, "inside the limit: known %d, nothing said %d; past it: said %d, not used %d, then cleared %d and known %d (look %u)", slow,
	         quiet, said, unused, back, known, asked);
	ok = menu_ok(why, n) && ok;
	end();
	return ok && slow && quiet && said && unused && back && known;
}

/* 3. USB 1's calls end with EIO (a drive being reset): its titles and registrations stay, it is said not to answer; then it
 * reads again: cleared, nothing was lost. ctl 1: the registrations pruned on any error; 2: the titles not kept */
static bool t_eio(unsigned ctl, char *why, size_t n)
{
	bool ok = begin(0, ctl == 1 ? REG_CTL_PRUNE_ANY : 0, ctl == 2 ? LOOK_CTL_DROP_SILENT : 0);
	const unsigned was = m.adopted;
	atomic_store(&mode[0], FAIL);
	look_ask(&m.look, true, true);
	const bool read = UNTIL(m.adopted > was, 2000), said = UNTIL(slow_silent(&m.io, 0), 2000);
	turns(100);
	const bool kept = listed("PPSA00001") && listed("PPSA00002") && linked("PPSA00001") && linked("PPSA00002");
	const unsigned others = !!listed("PPSA00003") + !!listed("PPSA00004") + !!listed("PPSA00005");
	const unsigned covers = m.lost_covers;
	atomic_store(&mode[0], GO);
	const bool back = UNTIL(!slow_silent(&m.io, 0), 2000);
	turns(300);
	const bool still = listed("PPSA00001") && listed("PPSA00002") && m.n == 5;
	snprintf(why, n, "read %d, said %d; its titles and links kept %d (cards lost %u), the others %u of 3; after: cleared %d, all there %d", read,
	         said, kept, covers, others, back, still);
	ok = menu_ok(why, n) && ok;
	end();
	return ok && read && said && kept && !covers && others == 3 && back && still;
}

/* 4. USB 1 pulled while a call waits in it, and another drive put in its place, with another title at the same folder: the
 * state ends at once, and the call, answering then, is not used for the new drive. ctl: a job kept over the mount */
static bool t_swapped(unsigned ctl, char *why, size_t n)
{
	bool ok = begin(ctl ? SLOW_CTL_LATE : 0, 0, 0);
	m.want = dir_of("PPSA00001");
	UNTIL(m.at == PLACE_KNOWN, 1000);
	const ino_t old = m.place.at.ino;
	atomic_store(&mode[0], HOLD);
	place_look_again(&m.place);
	turns(20);                      /* the look waits in the drive, the limit not reached */
	const bool waits = m.at == PLACE_WAITS && m.place.task.j;
	struct slow_job *const j = m.place.task.j;
	m.ids[0] = 90;                  /* another mount */
	mount_set(1u << 0 | 1u << 1 | 1u << SLOW_SSD);
	turn();
	const bool left = m.place.task.j != j;
	const bool clear = !slow_silent(&m.io, 0) && (m.news & 1u);
	/* and one that was said not to answer, removed: cleared at once */
	const bool said = UNTIL(slow_silent(&m.io, 0), 2000);
	mount_set(1u << 1 | 1u << SLOW_SSD);
	turn();
	const bool removed = !slow_silent(&m.io, 0) && !m.io.s[0].mounted;
	m.ids[0] = 91;
	own(true);
	gone("mnt/usb0/homebrew/A");
	title_in("mnt/usb0/homebrew/X", "PPSA00009", "Another");
	title("mnt/usb0/homebrew/A", "PPSA00001", "Another Comet");
	own(false);
	mount_set(1u << 0 | 1u << 1 | 1u << SLOW_SSD);
	atomic_store(&mode[0], GO);
	place_look_again(&m.place);
	const bool known = UNTIL(m.at == PLACE_KNOWN, 1000);
	const bool new_one = m.place.at.ino != old || !m.place.at.mnt;
	snprintf(why, n, "waits %d; another mount: left behind %d, no state %d; said %d, removed: cleared %d; the new drive's folder %d (its own %d)", waits,
	         left, clear, said, removed, known, new_one);
	ok = menu_ok(why, n) && ok;
	end();
	return ok && waits && left && clear && said && removed && known && new_one;
}

/* 5. A result ready but not taken when the drive is swapped: place_look says nothing of the new one from it. ctl: the answer
 * kept (its mount's number not compared: set by hand) */
static bool t_ready(unsigned ctl, char *why, size_t n)
{
	bool ok = begin(0, 0, 0);
	m.want = dir_of("PPSA00001");
	const bool known = UNTIL(m.at == PLACE_KNOWN, 1000);
	const unsigned serial = m.place.serial;
	atomic_store(&mode[0], HOLD);
	m.ids[0] = 90;
	mount_set(1u << 0 | 1u << 1 | 1u << SLOW_SSD);
	slow_turn(&m.io, slow_now());
	if (ctl)
		m.place.gen = m.io.s[0].gen;
	m.at = place_look_turn(&m.place, &m.io, m.want);
	const bool asks = m.at == PLACE_WAITS && m.place.serial != serial;
	atomic_store(&mode[0], GO);
	const bool again = UNTIL(m.at == PLACE_KNOWN, 1000);
	snprintf(why, n, "known %d; another mount: asked again %d, then known %d", known, asks, again);
	ok = menu_ok(why, n) && ok;
	end();
	return ok && known && asks && again;
}

/* 6. The sizes, the damaged titles and the pictures: a walk and a picture stuck on USB 1 are left behind, the next ones, on
 * USB 2, are done; the end of the launcher waits for none of it. ctl: no limit (the walks stay where they are) */
static bool t_walks(unsigned ctl, char *why, size_t n)
{
	bool ok = begin(ctl ? SLOW_CTL_NEVER : 0, 0, 0);
	m.bw = calloc(1, sizeof *m.bw);
	ok &= !backdrop_start_on(m.bw, 640, 360, NULL, &m.io);
	atomic_store(&mode[0], HOLD);
	const char *want[] = { dir_of("PPSA00001"), dir_of("PPSA00002"), dir_of("PPSA00003") };
	backdrop_want(m.bw, want, 3);
	ok &= dirsize_start(&m.io, &m.size, want[0]);
	ok &= dmg_start(&m.io, &m.dmg, &m.c);
	bool whole = true;
	const bool left = UNTIL(dirsize_poll(&m.size), 1500);
	const bool silent = left && m.size.rc && m.size.silent;
	const bool dmg = UNTIL(dmg_poll(&m.dmg, &whole), 1500) && !whole;
	const bool next = dirsize_start(&m.io, &m.size, want[2]) && UNTIL(dirsize_poll(&m.size), 1000) && !m.size.rc && m.size.files == 4;
	const bool walk = dmg_start(&m.io, &m.dmg, &m.c) && UNTIL(dmg_poll(&m.dmg, &whole), 1500) && whole && (m.dmg.not_read & 1u);
	const uint8_t *rgba = NULL;
	char note[BACK_NOTE];
	const bool pic = UNTIL(backdrop_take(m.bw, want[2], &rgba, note, sizeof note), 3000) && rgba;
	const uint64_t t0 = slow_now();
	backdrop_stop(m.bw);
	const double stop = (double)(slow_now() - t0) / 1e6;
	m.bw = NULL;                    /* a thread may have it still: not freed, as launcher.c's is static */
	snprintf(why, n, "size left behind %d, the next counted %d; damaged left %d, the next whole but for USB 1 %d; USB 2's picture %d; stopped in "
	         "%.0f ms", silent, next, dmg, walk, pic, stop);
	ok = menu_ok(why, n) && ok;
	end();
	return ok && silent && next && dmg && walk && pic && stop < BACK_STOP_MS + 200;
}

static unsigned threads(void)
{
	unsigned n = 0;
	DIR *d = opendir("/proc/self/task");
	for (struct dirent *e; d && (e = readdir(d));)
		n += e->d_name[0] != '.';
	if (d)
		closedir(d);
	return n;
}
/* 7. A drive that stays silent does not collect threads, and a menu at rest does nothing: 2 s of turns with the library
 * asked for again and again leave as many threads as at first; at rest the calls are the room's, once a second. ctl: the
 * library asked for on every turn at rest */
static bool t_cost(unsigned ctl, char *why, size_t n)
{
	bool ok = begin(0, 0, 0);
	turns(400);
	atomic_store(&all_calls, 0);
	for (unsigned k = 0; k < 2000 / 10; k++) {
		if (ctl)
			look_ask(&m.look, false, true);
		turns(10);
	}
	const unsigned rest = atomic_load(&all_calls);
	const unsigned was = threads();
	atomic_store(&mode[0], HOLD);
	m.want = dir_of("PPSA00001");
	look_ask(&m.look, true, true);
	UNTIL(slow_silent(&m.io, 0), 2000);
	turns(200);
	const unsigned first = threads();
	for (unsigned k = 0; k < 40; k++) {
		look_ask(&m.look, true, true);
		place_look_again(&m.place);
		turns(50);
	}
	const unsigned then = threads();
	atomic_store(&mode[0], GO);
	UNTIL(!slow_silent(&m.io, 0), 2000);
	turns(700);
	const unsigned after = threads();
	snprintf(why, n, "at rest %u calls in 2 s; threads: %u, with a drive silent %u, 2 s later %u, once it answers %u", rest, was, first, then, after);
	ok = menu_ok(why, n) && ok;
	end();
	return ok && rest <= 12 && then <= first + 1 && first <= was + 5 && after <= was + 1;
}

/* home.h copy_view_drive as it was (the control): the wait said, a delete's view left as one that runs. */
static void drive_as_was(struct copy_view *v, const char *name)
{
	v->waiting = true;
	snprintf(v->head, sizeof v->head, "Waiting for %.40s", name);
	if (v->bar)
		snprintf(v->chip, sizeof v->chip, "%s", COPY_WAIT_CHIP);
}
/* 8. Storage's words: the silent drive's row, its titles' actions, a delete at work there, what the page says, and an answer
 * whose drive has not answered yet: a delete there has no bar, and Cross on its page cancels it. ctl 1: the state not told to
 * the model; 2: the waiting view as it was */
static bool t_words(unsigned ctl, char *why, size_t n)
{
	static struct sys_facts f;
	static struct settings s;
	static struct slow_io io;
	static struct drive_space d;
	memset(&f, 0, sizeof f), memset(&s, 0, sizeof s), memset(&io, 0, sizeof io), memset(&d, 0, sizeof d);
	io.s[0].mounted = io.s[1].mounted = true;
	for (unsigned k = 0; k < 2; k++)
		d.s[k] = (struct space_of){ .known = true, .free = 100000000000ull, .total = 500000000000ull };
	atomic_store(&io.set.silent, ctl == 1 ? 0 : 1u);
	space_facts(&d, &io, "/dev/sda1 /mnt/usb0 exfat rw 0 0\n/dev/sdb1 /mnt/usb1 exfat rw 0 0\n", &f);
	f.ngames = 2;
	for (unsigned k = 0; k < 2; k++) {
		snprintf(f.game[k].name, sizeof f.game[k].name, "%s", k ? "Glass Orchard" : "Paper Comet");
		snprintf(f.game[k].dir, sizeof f.game[k].dir, "/user/app/PPSA0000%u", k ? 3 : 1);
		f.game[k].store = 1 + k;
		f.game[k].state = SET_SIZE_DONE;
		f.game[k].size = 5;
		f.game[k].title = (int)k;
	}
	settings_build(&f, &s);
	const struct set_cat *c = NULL;
	for (unsigned k = 0; k < SET_CATS; k++)
		if (!strcmp(s.cat[k].name, "Storage"))
			c = &s.cat[k];
	if (!c || c->n < 3)
		return false;
	const bool row = !strcmp(c->row[1].value, "Not answering") && strcmp(c->row[2].value, "Not answering") &&
	                 !strncmp(c->row[1].note, "It is not answering. ", 21);
	const bool can = !set_list_can(&s, 1, 0) && set_list_can(&s, 2, 1);
	struct set_opt o[SET_OPTS];
	const unsigned no = set_opts(&s, 0, o);
	bool off = no > 0;
	for (unsigned k = 0; k < no; k++)
		off &= o[k].off;
	f.copy_on = true;
	f.copy_stores = 1u << 1;
	settings_build(&f, &s);
	const bool busy = !strcmp(c->row[1].value, "Busy, not answering");
	struct copy_view v = { .head = "Deleting from USB drive 1" };
	char value[40], note[200], name[32];
	copy_view_silent(&v, slow_name(0, name, sizeof name));
	copy_list_text(&v, value, sizeof value, note, sizeof note);
	struct copy_view w = { .kind = COPY_KIND_COPY, .head = "Copying to USB drive 1", .bar = true };
	char wv[40], wn[200];
	copy_view_drive(&w, name);              /* an answer whose drive has not answered yet: it waits, and can be cancelled */
	copy_list_text(&w, wv, sizeof wv, wn, sizeof wn);
	const bool waits = w.waiting && !strcmp(w.head, "Waiting for USB drive 1") && !strcmp(w.chip, "Waiting") &&
	                   !strcmp(wv, "Waiting") && !strcmp(wn, "Waiting for USB drive 1.");
	struct copy_view del;
	copy_view_make(&del, 0, "delete", "", "USB drive 1", 0, 0, 0);
	(ctl == 2 ? drive_as_was : copy_view_drive)(&del, name);
	static struct state st;
	st = (struct state){ .marked = -1, .open = -1, .sec = SEC_LIBRARY, .zone = ZONE_CONTENT, .page = true, .set = &s, .copy = &del };
	const enum ui_nav_res r = ui_nav(&st, 2, 0, 0, 0, false, true);
	const bool dcan = del.waiting && !del.no_cancel && r == NAV_COPY_CANCEL && st.page && st.pask == SET_ACT_NONE,
	           dbar = del.bar || del.sweep || del.chip[0], dhead = !strcmp(del.head, "Waiting for USB drive 1");
	const bool page = !strcmp(v.head, "USB drive 1 is not answering") && !strcmp(value, "Not answering") &&
	                  !strcmp(note, "USB drive 1 is not answering. The delete ends when it answers or is removed.");
	snprintf(why, n, "row %d, its titles off %d %d, busy %d, the page \"%s\", the list \"%s\" %d; an answer that waits \"%s\" %d; "
	         "a delete that waits \"%s\": cancelled by Cross %d, a bar %d", row, can, off, busy, v.head, note, page, w.head, waits, del.head,
	         dcan, dbar);
	return row && can && off && busy && page && waits && dhead && dcan && !dbar;
}

/* 9. The title open behind Home when the library is read again: a title before it goes, one comes, it goes itself; its index
 * and its icon follow, and no other title is taken for it. ctl: nothing done (as it was) */
static bool t_follow(unsigned ctl, char *why, size_t n)
{
	static struct title a[4], b[4];
	memset(a, 0, sizeof a), memset(b, 0, sizeof b);
	static const char *const id[] = { "PPSA00001", "PPSA00002", "PPSA00003" };
	for (unsigned k = 0; k < 3; k++) {
		a[k].game = true;
		snprintf(a[k].name, sizeof a[k].name, "Title %u", k + 1);
		snprintf(a[k].dir, sizeof a[k].dir, "/user/app/%s", id[k]);
		a[k].tile = (int)(LIB_TILE_COVER + k);
	}
	struct title own_t = a[1];              /* open: PPSA00002 */
	unsigned idx = 1;
	b[0] = a[1], b[0].tile = LIB_TILE_COVER;        /* the first one deleted */
	b[1] = a[2], b[1].tile = LIB_TILE_COVER + 1;
	if (!ctl)
		idx = title_follow_open(&own_t, b, 2);
	struct ho_title h = { .active = true, .on_home = true, .resumable = true, .running = true, .idx = idx };
	int open = -2;
	bool can = false;
	ho_mark(&h, &open, &can);
	const bool moved = open == 0 && !strcmp(b[idx < 2 ? idx : 0].dir, own_t.dir) && own_t.tile == LIB_TILE_COVER;
	b[0] = a[2];                            /* then it goes itself */
	if (!ctl)
		h.idx = title_follow_open(&own_t, b, 1);
	ho_mark(&h, &open, &can);
	const bool none = open == -1 && own_t.tile == -1 && !strcmp(own_t.name, "Title 2");
	b[1] = a[1];                            /* and comes back */
	if (!ctl)
		h.idx = title_follow_open(&own_t, b, 2);
	ho_mark(&h, &open, &can);
	const bool back = open == 1 && own_t.tile == b[1].tile;
	snprintf(why, n, "one before it gone: followed %d; itself gone: none taken for it %d; back: %d", moved, none, back);
	return moved && none && back;
}

/* 10. The start with a drive that does not answer: the library is read without it within the limit, and it is said. ctl: no
 * limit: the start waits as long as the drive (40 ms a call here) */
static bool t_start(unsigned ctl, char *why, size_t n)
{
	bool ok = begin(0, 0, 0);
	slow_open(&m.io, top, m.games, m.mi, ctl ? SLOW_CTL_NEVER : 0);
	m.io.limit = LIMIT_NS;
	m.io.again = LIMIT_NS;
	atomic_store(&late_ns, 40000000ull);  /* each of its calls */
	atomic_store(&mode[0], ctl ? LATE : HOLD);
	m.look = (struct look){ .io = &m.io, .live = &m.live, .c = &m.c, .geom = lib_geom_for(1080), .min_tiles = 8, .games = m.games,
	                        .ssd = "/mnt/ext1", .list = true };
	look_ask(&m.look, true, true);
	const uint64_t t0 = slow_now();
	struct lib_look *l = look_wait(&m.look);
	const double took = (double)(slow_now() - t0) / 1e6;
	const int got = l ? l->n : -1;
	if (l)
		adopt(l);
	atomic_store(&mode[0], GO);
	const bool all = UNTIL(m.n == 5, 3000);
	snprintf(why, n, "%.0f ms, %d titles without it, all 5 once it answers %d", took, got, all);
	ok = menu_ok(why, n) && ok;
	end();
	return ok && took < 800 && got == 3 && all;
}

/* 11. USB 1's own folder answers but every other read hangs. For 40 limits the reads never return: said once, never taken to
 * answer while they hang. Then, for 120 limits, each read ends with EIO after 1.3 limits and the next hangs again (the
 * freeze of 2026-12-23: the resets succeed): still told of once, each time silent for longer (1, 2, 4, 8, 16, 20, 20 limits and
 * about two more each: 10 ends at most in 120), no thread more. ctl: the
 * state ends with the first probe that succeeds, and is told of each time */
static bool t_flap(unsigned ctl, char *why, size_t n)
{
	bool ok = begin(ctl ? SLOW_CTL_FLAP : 0, 0, 0);
	const uint64_t lim = 50000000ull;
	const unsigned was = threads();
	unsigned most = 0, ends[2] = { 0, 0 }, told[2];
	m.io.limit = m.io.again = lim;
	m.want = dir_of("PPSA00001");
	turns(20);
	place_look_again(&m.place);
	for (unsigned part = 0; part < 2; part++) {
		atomic_store(&late_ns, part ? lim * 13 / 10 : 1000000000000ull);
		atomic_store(&mode[0], FLAP);
		look_ask(&m.look, false, true);
		bool silent = slow_silent(&m.io, 0);
		const uint64_t end = slow_now() + lim * (part ? 120 : 40);
		while (slow_now() < end) {
			turn();
			const bool s = slow_silent(&m.io, 0);
			ends[part] += silent && !s;
			silent = s;
			const unsigned t = threads();
			most = t > most ? t : most;
		}
		told[part] = m.told;
	}
	atomic_store(&mode[0], GO);
	const bool back = UNTIL(!slow_silent(&m.io, 0), 5000);
	snprintf(why, n, "never returning, 40 limits: told %u, taken to answer %u times; EIO after 1.3 limits, 120 limits: told %u in all, taken to "
	         "answer %u times; threads %u, at most %u; well again: cleared %d", told[0], ends[0], told[1], ends[1], was, most, back);
	ok = menu_ok(why, n) && ok;
	end();
	return ok && told[0] == 1 && !ends[0] && told[1] == 1 && ends[1] <= 10 && most <= was + 10 && back;
}

static void lnk(const char *to, const char *rel)
{
	char p[700];
	snprintf(p, sizeof p, "%s/%s", top, rel);
	symlink(to, p);
}
/* The storage by one link only, as slow_key had it (the control). */
static int one_link(const char *p)
{
	char t[4096];
	const size_t n = strlen(m.io.set.links);
	if (strncmp(p, m.io.set.links, n) || p[n] != '/')
		return slow_key_text(top, p);
	const ssize_t l = readlink(p, t, sizeof t - 1);
	t[l > 0 ? l : 0] = 0;
	return l > 0 ? slow_key_text(top, t) : SLOW_NONE;
}
/* 12. Links of links and relative ones: each names its storage by text, with no call on the drive; a title behind them on a
 * drive that does not answer is refused as one of that drive. ctl: one link followed */
static bool t_links(unsigned ctl, char *why, size_t n)
{
	bool ok = begin(0, 0, 0);
	char abs[300], p[300];
	own(true);
	snprintf(abs, sizeof abs, "%s/mnt/usb0", top);
	lnk(abs, "data/games");                         /* a scan folder itself a link to a drive */
	snprintf(abs, sizeof abs, "%s/data/games/homebrew/A", top);
	lnk(abs, "user/app/INDIRECT");
	lnk("../../mnt/usb1/homebrew/C", "user/app/RELATIVE");
	lnk("./../../mnt/../data/ring", "user/app/RING");
	lnk("../data/ring", "data/ring");
	mk("srv/T");
	snprintf(abs, sizeof abs, "%s/srv/T", top);
	lnk(abs, "user/app/ELSEWHERE");
	own(false);
	static const struct { const char *p; int k; } c[] = {
		{ "data/games/homebrew/A/eboot.bin", 0 }, { "user/app/INDIRECT", 0 }, { "user/app/INDIRECT/sce_sys", 0 }, { "user/app/RELATIVE", 1 },
		{ "user/app/PPSA00004", SLOW_SSD }, { "user/app/RING", SLOW_NONE }, { "user/app/ELSEWHERE", SLOW_NONE }, { "user/app/NOT", SLOW_NONE },
		{ "data/homebrew/E", SLOW_NONE },
	};
	unsigned wrong = 0;
	why[0] = 0;
	for (unsigned k = 0; k < sizeof c / sizeof c[0]; k++) {
		snprintf(p, sizeof p, "%s/%s", top, c[k].p);
		const int got = ctl ? one_link(p) : slow_key(&m.io.set, p);
		if (got != c[k].k && !wrong++)
			snprintf(why, n, "%s: %d for %d; ", c[k].p, got, c[k].k);
	}
	atomic_store(&mode[0], HOLD);
	m.want = dir_of("INDIRECT");
	const bool silent = UNTIL(m.at == PLACE_SILENT && slow_silent(&m.io, 0), 1000);
	char toast[200];
	const bool refused = space_play_refused(&m.io, m.want, "Paper Comet", toast, sizeof toast);
	snprintf(why + strlen(why), n - strlen(why), "%u of %zu names wrong; behind two links: silent %d, \"%s\"", wrong, sizeof c / sizeof c[0],
	         silent, toast);
	ok = menu_ok(why, n) && ok;
	end();
	return ok && !wrong && silent && refused;
}

/* 13. A title on a storage the launcher has no name for, which hangs: its wait ends after the limit with a sentence that is
 * true, asked again it ends at once, another title is not kept waiting, and going back and forth adds no thread past the
 * few allowed. It answers: known. ctl: no limit */
static bool t_unnamed(unsigned ctl, char *why, size_t n)
{
	bool ok = begin(ctl ? SLOW_CTL_NEVER : 0, 0, 0);
	char abs[300], toast[200];
	own(true);
	title("srv/T", "PPSA00008", "Far Shore");
	snprintf(abs, sizeof abs, "%s/srv/T", top);
	lnk(abs, "user/app/PPSA00008");
	own(false);
	UNTIL(listed("PPSA00008"), 3000);
	const unsigned was = threads();
	atomic_store(&mode[OTHER], HOLD);
	const char *far = dir_of("PPSA00008"), *near = dir_of("PPSA00003");
	uint64_t t0 = slow_now();
	m.want = far;
	turn();
	const bool ends = UNTIL(m.at == PLACE_SILENT, 1000);
	const double took = (double)(slow_now() - t0) / 1e6;
	space_play_text(slow_key(&m.io.set, far), "Far Shore", toast, sizeof toast);
	m.want = NULL;
	turns(5);
	t0 = slow_now();
	m.want = near;
	turn();
	const bool other = UNTIL(m.at == PLACE_KNOWN, 1000) && slow_now() - t0 < LIMIT_NS;
	unsigned most = 0;
	for (unsigned k = 0; k < 10; k++) {
		m.want = k & 1 ? near : far;
		turns(LIMIT_NS / 1e6 * 1.3);
		const unsigned t = threads();
		most = t > most ? t : most;
	}
	m.want = far;
	atomic_store(&mode[OTHER], GO);
	const bool known = UNTIL(m.at == PLACE_KNOWN, 1000);
	snprintf(why, n, "ends %d after %.0f ms, \"%s\"; another title known %d; threads %u, at most %u; it answers: known %d", ends, took, toast,
	         other, was, most, known);
	ok = menu_ok(why, n) && ok;
	end();
	return ok && ends && took < 400 && !strcmp(toast, "Far Shore cannot start: its storage is not answering") && other &&
	       most <= was + PLACE_LEFT_MAX + 2 && known;
}

/* 14. The launcher's own limit (the tests above set a shorter one) is longer than a sleeping disk's spin-up, 10 s at most
 * (docs/slow-drives.md, "Not answering"). ctl: a limit of just that */
#define SPIN_UP_NS 10000000000ull
static bool t_limit(unsigned ctl, char *why, size_t n)
{
	static struct slow_io io;
	slow_open(&io, "/", NULL, "/dev/null", 0);
	if (io.fd >= 0)
		close(io.fd);
	if (ctl)
		io.limit = SPIN_UP_NS;
	snprintf(why, n, "%.1f s, a disk's spin-up %.1f s", (double)io.limit / 1e9, (double)SPIN_UP_NS / 1e9);
	return io.limit > SPIN_UP_NS;
}

static const struct { const char *name; bool (*run)(unsigned, char *, size_t); unsigned ctls; } tests[] = {
	{ "blocked", t_blocked, 1 }, { "late", t_late, 1 }, { "eio", t_eio, 2 }, { "swapped", t_swapped, 1 }, { "ready", t_ready, 1 },
	{ "walks", t_walks, 1 }, { "cost", t_cost, 1 }, { "words", t_words, 2 }, { "follow", t_follow, 1 }, { "start", t_start, 1 },
	{ "flap", t_flap, 1 }, { "links", t_links, 1 }, { "unnamed", t_unnamed, 1 }, { "limit", t_limit, 1 },
};

int main(int argc, char **argv)
{
	unsigned bad = 0, ran = 0, controls = 0;
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (!notes_start()) {
		printf("[bad] no seccomp user notification here (%s): nothing can block\n", strerror(errno));
		return 1;
	}
	for (unsigned k = 0; k < sizeof tests / sizeof tests[0]; k++) {
		if (argc > 1 && strcmp(argv[1], tests[k].name))
			continue;
		for (unsigned ctl = 0; ctl <= tests[k].ctls; ctl++) {
			char why[1200] = "";
			const bool r = tests[k].run(ctl, why, sizeof why), ok = r == !ctl;
			printf("[%s] %s%s: %s\n", ok ? "ok" : "bad", tests[k].name, ctl ? ", control (it must fail)" : "", why);
			bad += !ok;
			ran += !ctl;
			controls += ctl != 0;
		}
	}
	printf("%s: %u tests, %u controls, %u bad\n", bad || !ran ? "FAILED" : "passed", ran, controls, bad);
	return bad || !ran;
}
