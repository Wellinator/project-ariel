/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > Storage > Installation Location, on the CPU (launcher/pkg_place.h; sdk/CONTRACT-package-installer.md section 4).
 *
 * A scratch root whose mounts are said by a file (slow_io.h), and the menu's turns. A drive is a folder on a mount of its own (/tmp, /dev/shm,
 * /dev, /sys, /proc: nothing is written there) and a file with its first sector in the device's place. The header's calls that can reach a drive
 * go through this program: they are seen when the menu's thread makes one, and can be held so that they do not return. "queue" hands the
 * place to pkg_queue.h and installs a package of os/image/pkg-make.c with the real ariel_copy. "real" does the whole with FAT volumes
 * mounted from loop devices as usb-mount does, and is not run where that is not allowed (a container without --privileged).
 *
 * Each test runs as it is, then with one rule left out (PKG_LCTL_*), and must fail then. No descriptor may be left. From shell/, as root, after
 * make ariel_copy pkg-make ../system/pkg-check.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <unistd.h>

static pthread_t menu;
static bool watching;                   /* the menu's turn: a call on a drive is a defect */
static unsigned touched;
static atomic_int stuck = -1;           /* calls on /mnt/usb<stuck> do not return */
static void reach(const char *p)
{
	const char *const m = strstr(p, "/mnt/");
	touched += (m || strstr(p, "/vol/") || !strncmp(p, "/dev/", 5)) && watching && pthread_equal(pthread_self(), menu);
	while (m && !strncmp(m, "/mnt/usb", 8) && m[8] - '0' == atomic_load(&stuck))
		usleep(500);
}
static int t_statfs(const char *p, struct statfs *v) { reach(p); return statfs(p, v); }
static int t_statvfs(const char *p, struct statvfs *v) { reach(p); return statvfs(p, v); }
static int t_open(const char *p, int f) { reach(p); return open(p, f, 0600); }
#define statfs(p, v) t_statfs(p, v)
#define statvfs(p, v) t_statvfs(p, v)
#define open(p, f, ...) t_open(p, f)
#include "launcher/pkg_place.h"
#undef statfs
#undef statvfs
#undef open

/* ---- the scratch root ---- */

static char top[64], shm[64], here[PATH_MAX], real_copy[128], why[1200];
static struct slow_io io;
static struct pkg_loc l;
static struct copy_run run;
static struct pkg_queue q;
static unsigned bad, serial_no, ctl_now;
static struct { bool on; unsigned id; char type[16], dev[160]; } mnt[SLOW_N];
static bool mounting;                   /* the kernel's mounts, not the file's */

static const char *at(const char *rel)
{
	static char p[8][PATH_MAX];
	static unsigned k;
	k = (k + 1) % 8;
	snprintf(p[k], sizeof p[k], "%s/%s", top, rel);
	return p[k];
}
static bool sh(const char *fmt, ...)
{
	char c[4096];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(c, sizeof c, fmt, ap);
	va_end(ap);
	if (!system(c))
		return true;
	printf("[FAIL] not done: %s\n", c);
	bad++;
	return false;
}
static void put(const char *rel, const void *b, size_t n)
{
	FILE *const f = fopen(at(rel), "w");
	if (!f || fwrite(b, 1, n, f) != n || fclose(f))
		perror(rel), exit(2);
}
static void puts_to(const char *rel, const char *s) { put(rel, s, strlen(s)); }
static bool no(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(why, sizeof why, fmt, ap);
	va_end(ap);
	return false;
}

static void mounts(void)
{
	char t[4096] = "21 1 0:20 / / rw - overlay overlay rw\n";
	for (int k = 0; k < SLOW_N; k++)
		if (mnt[k].on) {
			const size_t n = strlen(t);
			char mp[16];
			snprintf(mp, sizeof mp, k == SLOW_SSD ? "ext1" : "usb%d", k);
			snprintf(t + n, sizeof t - n, "%u 21 8:1 / %s/mnt/%s ro - %s %s ro\n", mnt[k].id, top, mp, mnt[k].type, mnt[k].dev);
		}
	puts_to("mountinfo", t);
	io.mounts_at = 0;
}
enum { DIRTY = 1, FAT32 = 2, NOSIG = 4 };
/* a volume's first sector, by the offsets of the kernel's structs written out here on their own */
static void vol(const char *name, const char *type, uint32_t serial, unsigned how)
{
	unsigned char b[4096] = { 0xeb, 0x76, 0x90 };
	char rel[64];
	const bool fat = !strcmp(type, "vfat");
	unsigned at_serial = 100;
	if (fat) {
		memcpy(b + 3, "MSDOS5.0", 8);
		b[22] = how & FAT32 ? 0 : 64;
		at_serial = how & FAT32 ? 67 : 39;
		b[at_serial - 1] = how & NOSIG ? 0 : 0x29;
		b[at_serial - 2] = how & DIRTY;
	} else {
		memcpy(b + 3, "EXFAT   ", 8);
		b[106] = how & DIRTY ? 2 : 0;
	}
	for (int i = 0; i < 4; i++)
		b[at_serial + (unsigned)i] = (unsigned char)(serial >> 8 * i);
	b[510] = 0x55, b[511] = 0xaa;
	snprintf(rel, sizeof rel, "vol/%s", name);
	put(rel, b, sizeof b);
}
/* drive `name` mounted in slot k, its files in the folder `on` */
static void plug(int k, const char *name, const char *type, const char *on)
{
	char mp[16];
	snprintf(mp, sizeof mp, k == SLOW_SSD ? "ext1" : "usb%d", k);
	sh("rm -rf %s/mnt/%s && ln -s %s %s/mnt/%s", top, mp, on, top, mp);
	mnt[k].on = true, mnt[k].id = ++serial_no;
	snprintf(mnt[k].type, sizeof mnt[k].type, "%s", type);
	snprintf(mnt[k].dev, sizeof mnt[k].dev, "%s%s", name[0] == '/' ? "" : at("vol/"), name);
	mounts();
}
static void pull(int k) { mnt[k].on = false; mounts(); }

static bool turn(void)
{
	slow_turn(&io, slow_now());
	const uint64_t t = slow_now();
	watching = true;
	const bool changed = pkg_loc_turn(&l, &io, slow_now());
	watching = false;
	if (slow_now() - t > 200000000ull)
		touched++;
	usleep(200);
	return changed;
}
/* all that is there read again; false: not within 5 s */
static bool settle(void)
{
	turn();
	for (int i = 0; l.task.j && i < 20000; i++)
		turn();
	l.when = 0;
	turn();
	for (const uint64_t end = slow_now() + 5000000000ull; slow_now() < end; turn())
		if (!l.task.j && l.view.known)
			return true;
	return no("not known within 5 s");
}
static void open_it(void) { pkg_loc_open(&l, &io, top, at("system_data/priv/arielos"), ctl_now); }
static void quiet(void)
{
	atomic_store(&stuck, -1);
	for (int i = 0; l.task.j && atomic_load(&l.task.j->state) != SLOW_DONE && i < 20000; i++)
		usleep(500);
	struct slow_job *const j = slow_take(&l.task);
	if (j)
		j->drop(j);
	for (int k = 0; k < SLOW_N; k++) {
		for (int g = 0; g < SLOW_GENS; g++)
			while (atomic_load(&io.set.left[k][g]) > 0)
				usleep(500);
		for (int i = 0; io.s[k].probe.j && atomic_load(&io.s[k].probe.j->state) != SLOW_DONE && i < 20000; i++)
			usleep(500);
		struct slow_job *const p = slow_take(&io.s[k].probe);
		if (p)
			p->drop(p);
	}
}
/* the launcher started again: the same files and drives */
static void restart(void)
{
	quiet();
	if (io.fd > 0)
		close(io.fd);
	slow_open(&io, top, NULL, mounting ? NULL : at("mountinfo"), 0);
	open_it();
}
static bool in_library(const void *ctx, const char *id) { return false; }
static void loops_off(void)
{
	char c[400];
	snprintf(c, sizeof c, "for m in %s/mnt/*; do umount $m; done 2>/dev/null; for d in $(losetup -n -O NAME,BACK-FILE | grep %s/ | cut -d' ' -f1); do losetup -d $d; done", top, top);
	if (mounting && system(c)) {}
}
static void begin(unsigned ctl)
{
	if (run.at == COPY_RUNNING)
		copy_shutdown(&run, 0);
	copy_init(&run);
	quiet();
	loops_off();
	mounting = false;
	touched = 0, ctl_now = ctl;
	memset(mnt, 0, sizeof mnt);
	unsetenv("USBW");
	sh("rm -rf %s && mkdir %s && cd %s && rm -rf mnt data user system_data run vol d && mkdir -p mnt data/pkg user/app run/ariel vol d", shm, shm, top);
	char disk[96];
	snprintf(disk, sizeof disk, "%s/sda\n", shm + 5);
	puts_to("run/ariel/system-disk", disk);
	mounts();
	restart();
	memset(&q, 0, sizeof q);
	q.prog = real_copy, q.root = top, q.installed = in_library;
}

/* ---- what is there ---- */

static const char *list(void)
{
	static char b[200];
	b[0] = 0;
	for (unsigned i = 0; i < l.view.n; i++)
		snprintf(b + strlen(b), sizeof b - strlen(b), "%s%s", i ? " " : "", l.view.choice[i].target);
	return b;
}
static bool lists(const char *want) { return !strcmp(list(), want) || no("the choices are \"%s\", not \"%s\"", list(), want); }
/* the location is `target` in that state; "": a drive that is not there */
static bool now_is(const char *target, enum pkg_place_can can)
{
	const struct pkg_place *const p = &l.view.now;
	const bool in = l.view.at >= 0 && !memcmp(p, &l.view.choice[l.view.at], sizeof *p);
	return (!strcmp(p->target, target) && p->can == can && in == (can == PKG_PLACE_YES || can == PKG_PLACE_READ_ONLY || l.view.at >= 0)) ||
	       no("the location is \"%s\" (%s), can %d, at %d; wanted \"%s\", %d", p->target, p->name, p->can, l.view.at, target, can);
}
static const struct pkg_place *choice(const char *target)
{
	static const struct pkg_place none = { .can = PKG_PLACE_MISSING, .target = "-" };
	for (unsigned i = 0; i < l.view.n; i++)
		if (!strcmp(l.view.choice[i].target, target))
			return &l.view.choice[i];
	return &none;
}
static bool set(const char *target)
{
	const enum pkg_reason r = pkg_loc_set(&l, &io, *choice(target));
	return !r || no("%s refused: %s", target, pkg_reason_word[r]);
}
static bool file_is(const char *want)
{
	char b[80] = "";
	const ssize_t n = wgpf_read_file(at("system_data/priv/arielos/" PKG_LOC_FILE), b, sizeof b - 1);
	return (n == (ssize_t)strlen(want) && !strcmp(b, want)) || no("the file has \"%s\", not \"%s\"", b, want);
}

/* ---- the tests ---- */

/* 1. The choices, in Storage's order whatever came first, and each one's fields; NTFS is none */
static bool choices(bool swapped)
{
	struct statfs a, b;
	vol("a", "exfat", 0xA1B2C3D4, 0), vol("b", "vfat", 0x11112222, 0), vol("n", "ntfs3", 1, 0);
	plug(3, "a", "exfat", shm), plug(1, "b", "vfat", "/dev"), plug(2, "n", "ntfs3", "/sys"), plug(SLOW_SSD, "none", "btrfs", at("d"));
	if (!settle())
		return false;
	if (swapped) {
		const struct pkg_place p = l.view.choice[1];
		l.view.choice[1] = l.view.choice[2], l.view.choice[2] = p;
	}
	if (!lists("console ext1 usb1 usb3") || statfs(shm, &a) || statfs(at("d"), &b))
		return false;
	const struct pkg_place *const c = l.view.choice;
	static const char *const name[] = { "Console storage", "Internal SSD", "USB drive 2", "USB drive 4" }, *const fs[] = { "", "btrfs", "FAT", "exFAT" };
	for (int i = 0; i < 4; i++)
		if (strcmp(c[i].name, name[i]) || (i && strcmp(c[i].fs, fs[i])) || c[i].can != PKG_PLACE_YES)
			return no("choice %d: %s, %s, can %d", i, c[i].name, c[i].fs, c[i].can);
	const unsigned long long room = (unsigned long long)a.f_bavail * (unsigned long long)a.f_frsize;
	if (!c[0].fs[0] || !c[0].free || c[3].free != room || c[0].id || c[1].id != copy_fs_id(&b) || c[2].id != copy_mount_of("/dev") || c[3].id != copy_mount_of(shm))
		return no("the console's %s %llu; usb3's free %llu, not %llu; the ids", c[0].fs, c[0].free, c[3].free, room);
	return l.view.games == -1 && now_is("console", PKG_PLACE_YES);
}
static bool t_choices(void) { return choices(false); }
static bool t_choices_swapped(void) { return choices(true); }

/* 2. The default with no ARIEL-GAMES of the disk the system runs from (a small or an old live disk, an installed system): Console storage, whatever
 * drive is in the last slot */
static const char *part(const char *name)       /* a partition as the kernel names it, "/dev/<disk><number>": here in /dev/shm */
{
	static char p[160];
	vol("g", "exfat", 0x77, 0);
	snprintf(p, sizeof p, "%s/%s", shm, name);
	sh("cp %s/vol/g %s", top, p);
	return p;
}
static bool t_default(void)
{
	vol("a", "exfat", 0x66, 0);
	plug(0, "a", "exfat", "/sys");
	if (!settle() || !now_is("console", PKG_PLACE_YES) || l.view.games != -1)
		return false;
	plug(PKG_LOC_GAMES, part("sdb3"), "exfat", "/dev");
	return settle() && lists("console usb0 usb7") && now_is("console", PKG_PLACE_YES) && l.view.games == -1;
}
/* and with it: ARIEL-GAMES, from the first turn; Console storage chosen stays so */
static bool t_live(void)
{
	plug(PKG_LOC_GAMES, part("sda3"), "exfat", "/dev");
	turn();
	if (!now_is("usb7", PKG_PLACE_MISSING) || l.view.known)
		return false;
	if (!settle() || !now_is("usb7", PKG_PLACE_YES) || l.view.games != 1 || strcmp(l.view.now.name, "USB drive 8"))
		return false;
	if (!set("console"))
		return false;
	restart();
	return settle() && now_is("console", PKG_PLACE_YES) && l.view.games == 1;
}

/* 3. What is written for each, read again by the next start */
static bool t_kept(void)
{
	static const struct { const char *t, *line; } w[] = { { "usb0", "location exfat A1B2C3D4\n" }, { "usb1", "location fat 0000BEEF\n" },
		{ "usb2", "location fat 12345678\n" }, { "ext1", "location ext1\n" }, { "console", "location console\n" } };
	vol("a", "exfat", 0xA1B2C3D4, 0), vol("b", "vfat", 0xBEEF, 0), vol("c", "vfat", 0x12345678, FAT32);
	plug(0, "a", "exfat", shm), plug(1, "b", "vfat", "/dev"), plug(2, "c", "vfat", "/proc"), plug(SLOW_SSD, "none", "btrfs", at("d"));
	for (unsigned i = 0; i < 5; i++) {
		if (!settle() || !set(w[i].t) || !file_is(w[i].line) || !now_is(w[i].t, PKG_PLACE_YES))
			return false;
		restart();
		if (!settle() || !now_is(w[i].t, PKG_PLACE_YES))
			return false;
	}
	return true;
}
/* 4. A file that is not one of the lines, whole: the default */
static bool t_strange(void)
{
	static const char *const w[] = { "", "location", "location ext1", "location exfat A1B2C3D\n", "location exfat A1B2C3D4", "location exfat a1b2c3d4\n",
		"location exfat A1B2C3D4 \n", "location ntfs A1B2C3D4\n", "location exfat A1B2C3D4\nlocation ext1\n", "location usb0\n", "place ext1\n", "location exfat\n",
		"location exfat A1B2C3D45\n" };
	sh("mkdir -p %s/system_data/priv/arielos", top);
	for (unsigned i = 0; i < sizeof w / sizeof *w; i++) {
		puts_to("system_data/priv/arielos/" PKG_LOC_FILE, w[i]);
		if (pkg_loc_load(l.dir, ctl_now).kind != PKG_LOC_DEFAULT)
			return no("\"%s\" was taken", w[i]);
	}
	put("system_data/priv/arielos/" PKG_LOC_FILE, "location ext1\n\0", 15);
	return pkg_loc_load(l.dir, ctl_now).kind == PKG_LOC_DEFAULT || no("a line with a 0 after it was taken");
}

/* 5. The power cut at each step of the write: the old value or the new one */
static int cut_at, step;
static int c_fsync(int fd) { if (step++ == cut_at) _exit(0); return fsync(fd); }
static int c_rename(const char *a, const char *b)
{
	if (step++ == cut_at)
		_exit(0);
	const int r = rename(a, b);
	if (step++ == cut_at)
		_exit(0);
	return r;
}
static bool t_cut(void)
{
	static const struct wgpf_io cut = { c_fsync, c_rename };
	plug(SLOW_SSD, "none", "btrfs", at("d"));
	if (!settle())
		return false;
	l.write = &cut;
	for (cut_at = 0; cut_at < 4; cut_at++) {        /* the file's fsync, before the rename, after it, the folder's fsync */
		step = -100;
		if (!set("ext1"))
			return false;
		step = 0;
		fflush(stdout);
		const pid_t p = fork();
		if (!p) {
			set("console");
			_exit(1);
		}
		int st = 0;
		waitpid(p, &st, 0);
		const enum pkg_loc_kind k = pkg_loc_load(l.dir, ctl_now).kind;
		if (st || k != (cut_at < 2 ? PKG_LOC_SSD : PKG_LOC_CONSOLE))
			return no("cut at step %d: status %d, the setting read is %d", cut_at, st, k);
	}
	return true;
}
/* 6. A write that fails: said, and the location is what the next start will read */
static int f_fsync(int fd) { errno = EIO; return -1; }
static bool t_unsaved(void)
{
	static const struct wgpf_io fails = { f_fsync, NULL };
	plug(SLOW_SSD, "none", "btrfs", at("d"));
	if (!settle() || !set("ext1"))
		return false;
	l.write = &fails;
	const enum pkg_reason r = pkg_loc_set(&l, &io, *choice("console"));
	return (r == PKG_R_IO && now_is("ext1", PKG_PLACE_YES) && file_is("location ext1\n")) || no("%s; %s", pkg_reason_word[r], l.view.now.target);
}

/* 7. The drive gone: missing, kept, nothing in its place; another in its slot is not it; back in another slot it is */
static bool t_absent(void)
{
	vol("a", "exfat", 0xA1, 0), vol("b", "exfat", 0xB2, 0), vol("f", "vfat", 0xA1, 0);
	plug(0, "a", "exfat", shm);
	if (!settle() || !set("usb0"))
		return false;
	pull(0);
	if (!settle() || !now_is("", PKG_PLACE_MISSING) || strcmp(l.view.now.name, PKG_LOC_GONE) || !file_is("location exfat 000000A1\n"))
		return false;
	plug(0, "b", "exfat", "/dev"), plug(1, "f", "vfat", "/proc");           /* and one with its serial and another file system */
	if (!settle() || !now_is("", PKG_PLACE_MISSING))
		return false;
	restart();
	if (!settle() || !now_is("", PKG_PLACE_MISSING))
		return false;
	plug(5, "a", "exfat", "/sys");
	if (!settle() || !now_is("usb5", PKG_PLACE_YES) || l.view.now.id != copy_mount_of("/sys"))
		return false;
	/* the SSD the same */
	plug(SLOW_SSD, "none", "btrfs", at("d"));
	if (!settle() || !set("ext1"))
		return false;
	pull(SLOW_SSD);
	return settle() && now_is("ext1", PKG_PLACE_MISSING) && !strcmp(l.view.now.name, "Internal SSD");
}
/* 8. What was read of a mount is of it alone */
static bool t_late(void)
{
	vol("a", "exfat", 0xA1, 0), vol("b", "exfat", 0xB2, 0);
	plug(0, "a", "exfat", shm);
	if (!settle() || !set("usb0"))
		return false;
	atomic_store(&stuck, 0);
	plug(0, "b", "exfat", "/dev");
	for (int i = 0; i < 20; i++)
		turn();
	const bool ok = now_is("", PKG_PLACE_MISSING) && lists("console") && !l.view.known;
	atomic_store(&stuck, -1);
	return ok && settle() && lists("console usb0") && now_is("", PKG_PLACE_MISSING);
}
/* 9. Not answering: the one chosen, read before or never, and the menu's turn does not wait */
static bool until_silent(int k)
{
	for (const uint64_t end = slow_now() + 5000000000ull; slow_now() < end && !slow_silent(&io, k); l.when = 0)
		turn();
	turn();
	return slow_silent(&io, k) || no("usb%d never found silent", k);
}
static bool t_silent(void)
{
	vol("a", "exfat", 0xA1, 0);
	plug(0, "a", "exfat", shm);
	if (!settle() || !set("usb0"))
		return false;
	io.limit = 60000000ull;
	atomic_store(&stuck, 0);
	if (!until_silent(0) || !now_is("usb0", PKG_PLACE_NOT_ANSWERING) || l.view.at < 0)
		return false;
	struct pkg_place p = l.view.choice[(unsigned)l.view.at];
	if (pkg_loc_set(&l, &io, p) != PKG_R_LOCATION)
		return no("chosen while it does not answer");
	restart();
	io.limit = 60000000ull;
	atomic_store(&stuck, 0);
	if (!until_silent(0) || !settle() || !now_is("", PKG_PLACE_NOT_ANSWERING) || !lists("console"))
		return false;
	atomic_store(&stuck, -1);
	for (int i = 0; i < 20000 && slow_silent(&io, 0); i++)
		turn();
	return settle() && now_is("usb0", PKG_PLACE_YES) && (!touched || no("the menu's thread touched a drive"));
}
/* 10. Two volumes with one serial */
static bool t_twins(void)
{
	vol("a", "exfat", 0xA1, 0), vol("c", "exfat", 0xA1, 0);
	plug(0, "a", "exfat", shm), plug(1, "c", "exfat", "/dev");
	if (!settle() || !set("usb1") || !settle() || !now_is("usb1", PKG_PLACE_YES))    /* the one chosen */
		return false;
	pull(1);                                                        /* its twin is not it */
	if (!settle() || !now_is("", PKG_PLACE_MISSING))
		return false;
	if (!set("usb0") || !now_is("usb0", PKG_PLACE_YES))
		return false;
	plug(1, "c", "exfat", "/dev");
	restart();                                                      /* both there from the start: not known which */
	if (!settle() || !now_is("", PKG_PLACE_MISSING))
		return false;
	pull(0);
	restart();                                                      /* found alone: it, and it stays */
	if (!settle() || !now_is("usb1", PKG_PLACE_YES))
		return false;
	plug(0, "a", "exfat", shm);
	return settle() && now_is("usb1", PKG_PLACE_YES);
}
/* 11. A volume with no serial: the location until it is unmounted, and never another one with none */
static bool t_no_serial(void)
{
	vol("a", "vfat", 0x55, NOSIG), vol("b", "vfat", 0, FAT32);
	plug(0, "a", "vfat", shm);
	if (!settle() || !set("usb0") || !settle() || !now_is("usb0", PKG_PLACE_YES) || !file_is("location fat 00000000\n"))
		return false;
	pull(0), plug(1, "b", "vfat", "/dev");
	return settle() && now_is("", PKG_PLACE_MISSING);
}
/* 12. A drive that was not closed, and the SSD that ext1-write blocked, cannot be written nor chosen */
static bool t_locked(void)
{
	vol("a", "exfat", 1, DIRTY), vol("b", "vfat", 2, DIRTY), vol("c", "vfat", 3, DIRTY | FAT32), vol("d", "exfat", 4, 0);
	plug(0, "a", "exfat", shm), plug(1, "b", "vfat", "/dev"), plug(2, "c", "vfat", "/proc"), plug(3, "d", "exfat", "/sys"), plug(SLOW_SSD, "none", "btrfs", at("d"));
	puts_to("run/ariel/ext1-write.blocked", "");
	if (!settle() || !lists("console ext1 usb0 usb1 usb2 usb3"))
		return false;
	for (unsigned i = 0; i < l.view.n; i++) {
		const bool lock = i >= 1 && i <= 4;
		if ((l.view.choice[i].can == PKG_PLACE_READ_ONLY) != lock || (lock && pkg_loc_set(&l, &io, l.view.choice[i]) != PKG_R_READ_ONLY))
			return no("%s: can %d", l.view.choice[i].target, l.view.choice[i].can);
	}
	vol("a", "exfat", 1, 0);                /* closed by the write that was going on */
	return settle() && choice("usb0")->can == PKG_PLACE_YES;
}
/* 13. Nothing is said missing before it was looked for */
static bool t_known(void)
{
	vol("a", "exfat", 0xA1, 0);
	plug(0, "a", "exfat", shm);
	if (!settle() || !set("usb0"))
		return false;
	restart();
	if (l.view.known)
		return no("known before anything was read");
	for (int i = 0; i < 20000 && !l.view.known; i++)
		turn();
	return now_is("usb0", PKG_PLACE_YES);
}
/* 14. The SSD while a delete works on it: as it was */
static bool t_closed(void)
{
	plug(SLOW_SSD, "none", "btrfs", at("d"));
	if (!settle() || !set("ext1"))
		return false;
	slow_shut(&io, SLOW_SSD, true);
	pull(SLOW_SSD);
	if (!settle() || !now_is("ext1", PKG_PLACE_YES))
		return false;
	slow_shut(&io, SLOW_SSD, false);
	return settle() && now_is("ext1", PKG_PLACE_MISSING);
}
/* 15. The menu's thread makes no call on a drive, and the room is read again */
static bool t_thread(void)
{
	vol("a", "exfat", 0xA1, 0);
	plug(0, "a", "exfat", shm), plug(SLOW_SSD, "none", "btrfs", at("d"));
	if (!settle() || !set("usb0"))
		return false;
	const unsigned long long was = l.view.now.free;
	sh("head -c 8000000 /dev/zero > %s/fill", shm);
	bool told = false;
	for (const uint64_t end = slow_now() + 3000000000ull; slow_now() < end && l.view.now.free == was;)
		told = turn();
	if (l.view.now.free >= was || !told)
		return no("free %llu, was %llu, told %d", l.view.now.free, was, told);
	return !touched || no("the menu's thread touched a drive %u times", touched);
}
static bool t_thread_on_it(void)        /* the job run by the menu */
{
	struct pkg_loc_job o = { .j.set = &io.set, .mask = 1 };
	vol("a", "exfat", 0xA1, 0);
	plug(0, "a", "exfat", shm);
	watching = true;
	pkg_loc_run(&o.j);
	watching = false;
	return t_thread();
}

/* ---- with the queue and the real ariel_copy ---- */

static struct pkg_queue_job ends[8];
static unsigned nends;
static bool ask(void)
{
	struct stat st;
	struct pkg_row r = { .state = PKG_ST_READY, .icon = -1 };
	if (stat(at("data/pkg/five.pkg"), &st))
		return no("no package");
	r.size = (unsigned long long)st.st_size;
	snprintf(r.file, sizeof r.file, "five.pkg"), snprintf(r.title_id, sizeof r.title_id, "PPSA00080");
	const enum pkg_reason e = pkg_queue_add(&q, &io, &r, PKG_CONSOLE, &l.view.now);
	return !e || no("%s: refused, %s", l.view.now.target, pkg_reason_word[e]);
}
static bool ended(void)
{
	nends = 0;
	for (const uint64_t end = slow_now() + 20000000000ull; slow_now() < end && !nends;) {
		turn();
		copy_poll(&run);
		const struct pkg_queue_job *const e = pkg_queue_turn(&q, &run, &io, false);
		if (e)
			ends[nends++] = *e;
	}
	return (nends && ends[0].state == PKG_JOB_DONE) || no("the job: %u ends, state %d, %s; %s %s %s", nends, ends[0].state, pkg_reason_word[ends[0].reason], run.status, run.detail, run.why);
}
static bool has(const char *dir)
{
	char c[400];
	snprintf(c, sizeof c, "cmp -s %s/made/five.pkg %s/PPSA00080/app.pkg", top, dir);
	return !system(c) || no("no title in %s", dir);
}
/* 16. The place is one the queue and ariel_copy take; changed after a job was asked for, that one keeps its own */
static bool queue(bool follows)
{
	vol("a", "exfat", 0xA1, 0);
	sh("cp %s/made/five.pkg %s/data/pkg/", top, top);
	plug(4, "a", "exfat", shm);
	if (!settle() || !set("usb4") || !ask() || !set("console"))
		return false;
	if (follows)
		q.job[0].target_id = 0, snprintf(q.job[0].target, sizeof q.job[0].target, "%s", l.view.now.target);
	if (!ended() || !has(shm) || !sh("rm -rf %s/PPSA00080", shm) || !ask() || !ended() || !has(at("user/app")))
		return false;
	pull(4);
	return settle() && now_is("console", PKG_PLACE_YES);
}
static bool q_queue(void) { return queue(false); }
static bool q_follows(void) { return queue(true); }

/* ---- real FAT volumes ---- */

/* an empty FAT16 of 32 MiB: 4 sectors a cluster, 1 reserved, two tables of 64 sectors, 512 names in the root (struct fat_boot_sector) */
static void fat16(const char *rel, uint32_t serial, bool dirty)
{
	unsigned char b[512] = { 0xeb, 0x3c, 0x90 };
	static const unsigned char head[4] = { 0xf8, 0xff, 0xff, 0xff };
	memcpy(b + 3, "MSDOS5.0", 8);
	b[12] = 2, b[13] = 4, b[14] = 1, b[16] = 2, b[18] = 2, b[21] = 0xf8, b[22] = 64, b[24] = 32, b[26] = 64;
	b[34] = 1;                      /* 65536 sectors, at byte 32 */
	b[36] = 0x80, b[37] = dirty, b[38] = 0x29;
	for (int i = 0; i < 4; i++)
		b[39 + i] = (unsigned char)(serial >> 8 * i);
	memcpy(b + 43, "NO NAME    FAT16   ", 19);
	b[510] = 0x55, b[511] = 0xaa;
	const int fd = open(at(rel), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
	if (fd < 0 || ftruncate(fd, 65536 * 512) || pwrite(fd, b, 512, 0) != 512 || pwrite(fd, head, 4, 512) != 4 || pwrite(fd, head, 4, 65 * 512) != 4 || close(fd))
		perror(rel), exit(2);
}
static bool mount_it(int k, const char *img, const char *losetup)
{
	return sh("cd %s && mkdir -p mnt/usb%d && mount -t vfat -o ro,nosuid,nodev,utf8 $(losetup -f --show %s vol/%s) mnt/usb%d", top, k, losetup, img, k) && (io.mounts_at = 0, true);
}
static bool can_mount(void)
{
	char c[500];
	fat16("vol/try", 1, false);
	snprintf(c, sizeof c, "cd %s && mkdir -p mnt/usb0 && d=$(losetup -f --show vol/try) && { mount -t vfat -o ro $d mnt/usb0 && umount mnt/usb0; r=$?; losetup -d $d; exit $r; } 2>/dev/null", top);
	return !system(c);
}
/* 17. Mounted by the kernel: remembered as blkid names it, another in its slot, back in another one, installed there, not closed, read-only */
static bool r_fat(void)
{
	char c[300];
	mounting = true;
	fat16("vol/a", 0x1234ABCD, false), fat16("vol/b", 0x1234ABCE, false), fat16("vol/r", 6, false);
	restart();
	sh("cp %s/made/five.pkg %s/data/pkg/", top, top);
	if (!mount_it(0, "a", "") || !settle() || !set("usb0") || !file_is("location fat 1234ABCD\n"))
		return false;
	snprintf(c, sizeof c, "[ \"$(blkid -p -o value -s UUID %s)\" = 1234-ABCD ]", io.s[0].dev);
	if (system(c))
		return no("blkid has another serial for %s", io.s[0].dev);
	sh("umount %s/mnt/usb0", top), mount_it(0, "b", "");
	if (!settle() || !lists("console usb0") || !now_is("", PKG_PLACE_MISSING))
		return false;
	mount_it(2, "a", "");
	if (!settle() || !now_is("usb2", PKG_PLACE_YES) || strcmp(l.view.now.fs, "FAT") || l.view.now.free < 30000000 || l.view.now.free > 33554432)
		return false;
	puts_to("usbw", "#!/bin/sh\n[ $2 = begin ] && o=rw || o=ro\nexec mount -o remount,$o $T/mnt/usb$1\n"), chmod(at("usbw"), 0755), setenv("USBW", at("usbw"), 1);
	const unsigned long long was = l.view.now.free;
	if (!ask() || !ended() || !has(at("mnt/usb2")) || !settle() || !now_is("usb2", PKG_PLACE_YES) || l.view.now.free > was - 5000000)
		return false;
	fat16("vol/x", 5, true), mount_it(3, "x", ""), mount_it(4, "r", "-r");
	return settle() && lists("console usb0 usb2 usb3 usb4") && ((choice("usb0")->can == PKG_PLACE_YES && choice("usb3")->can == PKG_PLACE_READ_ONLY && choice("usb4")->can == PKG_PLACE_READ_ONLY) ||
	       no("can: %d, %d not closed, %d read-only", choice("usb0")->can, choice("usb3")->can, choice("usb4")->can));
}

static const struct { const char *what; bool (*f)(void); unsigned ctl[4]; bool (*other)(void); } tests[] = {
	{ "the choices and their order", t_choices, .ctl = { PKG_LCTL_NTFS, PKG_LCTL_ID }, .other = t_choices_swapped },
	{ "the default without ARIEL-GAMES", t_default, .ctl = { PKG_LCTL_GAMES } },
	{ "the default on a live disk", t_live, .ctl = { PKG_LCTL_LIVE } },
	{ "kept over a start", t_kept, .ctl = { PKG_LCTL_FAT32 } },
	{ "a strange file", t_strange, .ctl = { PKG_LCTL_CUT } },
	{ "the power cut while it is written", t_cut, .ctl = { PKG_LCTL_TORN } },
	{ "a write that fails", t_unsaved, .ctl = { PKG_LCTL_UNSAVED } },
	{ "the drive gone, and back in another slot", t_absent, .ctl = { PKG_LCTL_ELSE, PKG_LCTL_SLOT } },
	{ "another drive in the slot, not read yet", t_late, .ctl = { PKG_LCTL_LATE } },
	{ "a drive that does not answer", t_silent, .ctl = { PKG_LCTL_SILENT } },
	{ "two volumes with one serial", t_twins, .ctl = { PKG_LCTL_TWIN } },
	{ "a volume with no serial", t_no_serial, .ctl = { PKG_LCTL_TWIN } },
	{ "what cannot be written", t_locked, .ctl = { PKG_LCTL_LOCKED } },
	{ "not known yet", t_known, .ctl = { PKG_LCTL_KNOWN } },
	{ "the SSD while a delete works there", t_closed, .ctl = { PKG_LCTL_CLOSED } },
	{ "no drive touched by the menu", t_thread, .other = t_thread_on_it },
	{ "queue: the next jobs, installed", q_queue, .ctl = { PKG_LCTL_ID }, .other = q_follows },
	{ "real: FAT volumes on loop devices", r_fat, .ctl = { PKG_LCTL_SLOT, PKG_LCTL_LOCKED, PKG_LCTL_ID } },
};

static unsigned descriptors(void)
{
	unsigned n = 0;
	DIR *const d = opendir("/proc/self/fd");
	while (readdir(d))
		n++;
	closedir(d);
	return n;
}
static bool clean(const char *what, unsigned fds)
{
	begin(0);
	const unsigned n = descriptors();
	if (n == fds && !bad)
		return true;
	printf("[FAIL]  %s: %d descriptors left, %u steps not done\n", what, (int)(n - fds), bad);
	bad = 0;
	return false;
}

int main(int argc, char **argv)
{
	unsigned fails = 0, controls = 0, ran = 0, skipped = 0;
	menu = pthread_self();
	setvbuf(stdout, NULL, _IOLBF, 0);
	snprintf(top, sizeof top, "/tmp/pkg-place-XXXXXX");
	snprintf(shm, sizeof shm, "/dev/shm/pkg-place-XXXXXX");
	if (!getcwd(here, sizeof here) || !mkdtemp(top) || !mkdtemp(shm))
		return 2;
	setenv("T", top, 1);
	snprintf(real_copy, sizeof real_copy, "%s/real", top);
	if (!sh("printf '#!/bin/sh\\nexec \"%s/ariel_copy\" --usb-write \"${USBW:-none}\" --ext1-write none --pkg-check \"%s/../system/pkg-check\" \"$@\"\\n' > %s && chmod 0755 %s", here, here, real_copy, real_copy) ||
	    !sh("cd $T && mkdir -p made g/sce_sys g/data e && head -c 300000 /dev/urandom > g/eboot.bin && head -c 5000000 /dev/urandom > g/data/blob && "
	        "printf '{\"titleId\":\"PPSA00080\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"A package\"}}}' > e/param.json && "
	        "'%s/pkg-make' 5 g made/five.pkg entries=e block=data/blob > made/at", here))
		return 2;
	begin(0);
	const bool real = can_mount();
	const unsigned fds = descriptors();
	for (unsigned i = 0; i < sizeof tests / sizeof *tests; i++) {
		if (argc > 1 && !strstr(tests[i].what, argv[1]))
			continue;
		if (!strncmp(tests[i].what, "real:", 5) && !real) {
			printf("[not run] %s: no loop device can be mounted here (docker run --privileged)\n", tests[i].what);
			skipped++;
			continue;
		}
		why[0] = 0, ran++;
		begin(0);
		const bool ok = tests[i].f();
		printf("%s %s%s%s\n", ok ? "[ok]   " : "[FAIL] ", tests[i].what, ok ? "" : ": ", ok ? "" : why);
		fails += !ok;
		fails += !clean(tests[i].what, fds);
		for (unsigned k = 0; k < 5; k++) {
			if (k < 4 ? !tests[i].ctl[k] : !tests[i].other)
				continue;
			why[0] = 0, controls++;
			begin(k < 4 ? tests[i].ctl[k] : 0);
			const bool blind = k < 4 ? tests[i].f() : tests[i].other();
			printf("%s control %#x: %s\n", blind ? "[FAIL] " : "[ok]   ", k < 4 ? tests[i].ctl[k] : 0, blind ? "NOT SEEN" : why);
			fails += blind;
			bad = 0;
			fails += !clean("the control", fds);
		}
	}
	begin(0);
	sh("rm -rf %s %s", top, shm);
	printf("pkg_place_test: %u tests, %u controls, %u not run, %u failure(s)\n", ran, controls, skipped, fails);
	return fails != 0;
}
