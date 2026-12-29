/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the Package Installer's queue, on the CPU (launcher/pkg_queue.h; sdk/CONTRACT-package-installer.md sections 5, 6
 * and 9).
 *
 * A scratch root with two drives, the internal SSD and /data/pkg, their mounts said by a file (slow_io.h), and the menu's turns in the
 * launcher's order. ariel_copy's stand-in is this program itself, started by copy_run.h: the "package" it is given is a text, "<title
 * id>|<phase>|<end line>|<why>", and it waits at that phase (0 before its first line, 1 looked at, 2 a third copied, 3 all copied, 4 syncing)
 * until the root has a file "go", or it is told to end. An end line "!..." comes with no "state closing" before it, "kill" and "!kill" are
 * its own SIGKILL there. The tests named "real" run the real ariel_copy with the real system/pkg-check on a package of os/image/pkg-make.c.
 * A drive is another one when its folder is on another mount: /dev/shm against /tmp, so no test mounts anything.
 *
 * Each test runs as it is, then with one rule left out (PKG_QCTL_*, or an ariel_copy control), and must fail then. After each no child and
 * no descriptor may be left. From shell/, after make ariel_copy pkg-make ../system/pkg-check. As root, as make check is (pkg-check
 * changes its user).
 */
#define _GNU_SOURCE
#include <stdarg.h>
#include <sys/prctl.h>
#include "launcher/pkg_queue.h"
#include "launcher/place.h"

#define GIB (1ull << 30)

/* ---- the stand-in ---- */

static volatile sig_atomic_t told;
static void on_term(int s) { told = 1; }
static bool deaf;                       /* past the last place where ariel_copy looks */
static void wait_at(const char *root, int phase, int now)
{
	char p[PATH_MAX];
	snprintf(p, sizeof p, "%s/go", root);
	while (phase == now && access(p, F_OK) && !(told && !deaf))
		usleep(1000);
	if (told && !deaf) {
		puts("end cancelled");
		exit(1);
	}
}
static int fake(char **argv)            /* --root R [--to M:F] install FILE TARGET, or delete FILE */
{
	if (!strcmp(argv[3], "--to"))
		argv[4] = argv[6];
	char b[512] = "", *f[4] = { b, "", "", "" };
	struct sigaction sa = { .sa_handler = on_term };
	sigaction(SIGTERM, &sa, NULL);
	setvbuf(stdout, NULL, _IOLBF, 0);
	const int fd = open(argv[4], O_RDONLY);
	if (fd < 0 || read(fd, b, sizeof b - 1) < 0)
		return 9;
	for (int i = 1; i < 4 && (f[i] = strchr(f[i - 1], '|')); i++)
		*f[i]++ = 0;
	const int phase = atoi(f[1]);
	wait_at(argv[2], phase, 0);
	printf("ariel-copy 1 install %s %s\n", b, argv[4]);
	wait_at(argv[2], phase, 1);
	if (phase < 0) {                /* refused as it was looked at */
		printf("end %s\n", f[2]);
		return 1;
	}
	printf("total 300 3\nblocks 4 0\nstate copying\nprogress 100 300 app.pkg\n");
	wait_at(argv[2], phase, 2);
	printf("progress 300 300 -\n");
	wait_at(argv[2], phase, 3);
	printf("state syncing\n");
	wait_at(argv[2], phase, 4);
	deaf = true;
	printf("state swapping\n");
	const bool said = f[2][0] != '!';
	if (said)
		printf("state closing\n");
	else
		f[2]++;
	if (!strcmp(f[2], "kill"))
		raise(SIGKILL);
	if (f[3] && f[3][0])
		printf("why %s\n", f[3]);
	printf("end %s\n", f[2]);
	return strncmp(f[2], "ok", 2) != 0;
}

/* ---- the scratch root ---- */

static char top[64], shm[64], here[PATH_MAX], self[PATH_MAX], real_copy[128], why[1200];
static struct slow_io io;
static struct copy_run run;
static struct pkg_queue q;
static bool hold;
static unsigned ids[SLOW_N], mask, bad;         /* bad: test's own steps that failed */
static const char *library;
static struct pkg_queue_job ends[2 * PKG_QUEUE_MAX];
static unsigned nends;
static long long middle;                /* a byte of five.pkg's data */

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
static void put(const char *rel, const char *text)
{
	FILE *const f = fopen(at(rel), "w");
	if (!f || fputs(text, f) < 0 || fclose(f))
		perror(rel), exit(2);
}
static void mounts(void)
{
	char t[2048] = "21 1 0:20 / / rw - overlay overlay rw\n";
	for (int k = 0; k < SLOW_N; k++)
		if (mask >> k & 1u) {
			const size_t l = strlen(t);
			if (k == SLOW_SSD)
				snprintf(t + l, sizeof t - l, "%u 21 8:1 / %s/mnt/ext1 ro - btrfs none ro\n", ids[k], top);
			else
				snprintf(t + l, sizeof t - l, "%u 21 8:1 / %s/mnt/usb%d ro - exfat none ro\n", ids[k], top, k);
		}
	put("mountinfo", t);
	io.mounts_at = 0;               /* read at the next turn, not within a second */
}
/* another drive in slot k, or the same mounted anew */
static void remount(int k) { ids[k] += 10; mounts(); }
static bool in_library(const void *ctx, const char *id) { return library && !strcmp(library, id); }

static void turn(void)
{
	slow_turn(&io, slow_now());
	copy_poll(&run);
	const struct pkg_queue_job *const e = pkg_queue_turn(&q, &run, &io, hold);
	if (e && nends < sizeof ends / sizeof *ends)
		ends[nends++] = *e;
	usleep(300);
}
static bool turns(unsigned n) { while (n--) turn(); return true; }
/* turns until the first job is in that state; false: not within 5 s */
static bool until(enum pkg_job_state s)
{
	for (const uint64_t end = slow_now() + 5000000000ull; slow_now() < end; turn())
		if (q.n && q.job[0].state == s)
			return true;
	return false;
}
static bool until_ends(unsigned n)
{
	for (const uint64_t end = slow_now() + 10000000000ull; slow_now() < end && nends < n;)
		turn();
	return nends >= n;
}
static void go(bool on)
{
	if (on)
		put("go", "");
	else
		unlink(at("go"));
}
/* the run killed, a new root and an empty queue; ctl: the rule left out */
static void begin(unsigned ctl)
{
	if (run.at == COPY_RUNNING)
		copy_shutdown(&run, 0);
	copy_init(&run);
	memset(&q, 0, sizeof q);
	q.prog = self, q.root = top, q.installed = in_library, q.ctl = ctl;
	hold = false, library = NULL, nends = 0;
	unsetenv("ARIEL_COPY_CTL"), unsetenv("USBW");
	sh("rm -rf %s && mkdir %s", shm, shm);
	sh("cd %s && rm -rf mnt data user system_data run was go && mkdir -p mnt/usb0 mnt/usb1 mnt/ext1 data/pkg user/app", top);
	for (int k = 0; k < SLOW_N; k++) {
		for (int i = 0; io.s[k].probe.j && atomic_load(&io.s[k].probe.j->state) != SLOW_DONE && i < 5000; i++)
			usleep(1000);
		struct slow_job *const p = slow_take(&io.s[k].probe);
		if (p)
			slow_probe_drop(p);
	}
	if (io.fd > 0)
		close(io.fd);
	mask = 3u | 1u << SLOW_SSD;
	for (int k = 0; k < SLOW_N; k++)
		ids[k] = 30 + (unsigned)k;
	mounts();
	slow_open(&io, top, NULL, at("mountinfo"), 0);
}

/* ---- the rows and the locations ---- */

static struct pkg_row row(const char *file, const char *id)
{
	struct pkg_row r = { .size = 1000, .state = PKG_ST_READY, .icon = -1 };
	snprintf(r.file, sizeof r.file, "%s", file);
	snprintf(r.name, sizeof r.name, "Title %.100s", file);
	snprintf(r.title_id, sizeof r.title_id, "%s", id);
	return r;
}
static struct pkg_place place(const char *target)
{
	struct pkg_place p = { .fs = "exFAT", .free = GIB };
	snprintf(p.name, sizeof p.name, "place %s", target);
	snprintf(p.target, sizeof p.target, "%s", target);
	struct statfs fs;
	if (!strncmp(target, "usb", 3))
		p.id = copy_mount_of(target[3] == '1' ? at("mnt/usb1") : at("mnt/usb0"));
	else if (!strcmp(target, "ext1") && !statfs(at("mnt/ext1"), &fs))
		p.id = copy_fs_id(&fs);
	return p;
}
static const char *dir_of(int source) { return source == PKG_CONSOLE ? "data/pkg" : source ? "mnt/usb1" : "mnt/usb0"; }
/* a stand-in's package on `source`, asked for */
static enum pkg_reason ask(const char *file, const char *id, int source, const char *target, const char *script)
{
	char rel[PATH_MAX], text[512];
	const struct pkg_row r = row(file, id);
	const struct pkg_place p = place(target);
	snprintf(rel, sizeof rel, "%s/%s", dir_of(source), file);
	snprintf(text, sizeof text, "%s|%s", id[0] ? id : "PPSA09999", script);
	put(rel, text);
	return pkg_queue_add(&q, &io, &r, source, &p);
}
/* the ends so far, "file:state/reason/io ", a "?" before the space for one that may be in its place */
static const char *told_ends(void)
{
	static char b[800];
	b[0] = 0;
	for (unsigned i = 0; i < nends && i < 12; i++)
		snprintf(b + strlen(b), sizeof b - strlen(b), "%.40s:%d/%s/%d%s ", ends[i].file, ends[i].state, pkg_reason_word[ends[i].reason], ends[i].io,
		         ends[i].maybe ? "?" : "");
	return b;
}
static bool is(const char *want)
{
	snprintf(why, sizeof why, "ends: %s; wanted: %s", told_ends(), want);
	return !strcmp(told_ends(), want);
}

/* ---- the tests ---- */

/* 1. Three jobs: one at a time, in their order, the places counted, one end each */
static bool t_order(void)
{
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "2|ok 300 3") && !ask("b.pkg", "PPSA00002", PKG_CONSOLE, "usb1", "2|ok 300 3") &&
	          !ask("c.exfat", "", 1, "ext1", "2|ok 300 3");
	struct pkg_row a = row("a.pkg", ""), b = row("b.pkg", ""), c = row("c.exfat", "");
	pkg_queue_mark(&q, &a, 0);
	ok = ok && a.state == PKG_ST_QUEUED && a.place == 1 && !pkg_queue_stores(&q) && until(PKG_JOB_INSTALLING) && pkg_queue_stores(&q) == 1;
	pkg_queue_mark(&q, &a, 0), pkg_queue_mark(&q, &b, PKG_CONSOLE), pkg_queue_mark(&q, &c, 1);
	ok = ok && a.state == PKG_ST_INSTALLING && b.state == PKG_ST_QUEUED && b.place == 1 && c.state == PKG_ST_QUEUED && c.place == 2 &&
	     q.n == 3 && q.job[1].state == PKG_JOB_QUEUED && !strcmp(q.job[1].file, "b.pkg") && !strcmp(q.job[1].location, "place usb1") &&
	     !strcmp(q.job[0].name, "Title a.pkg");
	snprintf(why, sizeof why, "the places are not right: a %u, b %u %u, c %u %u, first %s", a.state, b.state, b.place, c.state, c.place, q.job[0].file);
	go(true);
	return ok && until_ends(3) && turns(5) && is("a.pkg:6//0 b.pkg:6//0 c.exfat:6//0 ") && !q.n && !q.ended;
}
/* 2. The states, with their bytes; opened again and synced is `finishing` */
static bool t_states(void)
{
	static const enum pkg_job_state want[5] = { PKG_JOB_CHECKING, PKG_JOB_CHECKING, PKG_JOB_INSTALLING, PKG_JOB_FINISHING, PKG_JOB_FINISHING };
	for (int k = 0; k < 5; k++) {
		char script[32], file[16];
		snprintf(script, sizeof script, "%d|ok 300 3", k), snprintf(file, sizeof file, "%d.pkg", k);
		go(false);
		if (ask(file, "PPSA00001", 0, "console", script))
			return false;
		for (const uint64_t end = slow_now() + 5000000000ull; slow_now() < end; turn())
			if (q.runs && (k < 1 || run.id[0]) && (k < 2 || run.done >= (k == 2 ? 100u : 300u)) && (k < 4 || !strcmp(run.state, "syncing")))
				break;
		turn();
		snprintf(why, sizeof why, "phase %d: state %d, %llu of %llu", k, q.job[0].state, q.job[0].done, q.job[0].total);
		if (q.job[0].state != want[k] || (k == 2 && (q.job[0].done != 100 || q.job[0].total != 300)))
			return false;
		go(true);
		if (!until_ends((unsigned)k + 1))
			return false;
	}
	return true;
}
/* 3. Cancel: a waiting job, the running one, not one that finishes, not one that is not there */
static bool t_cancel(void)
{
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "2|ok 300 3") && !ask("b.pkg", "PPSA00002", 0, "console", "2|ok 300 3") &&
	          !ask("c.pkg", "PPSA00003", 0, "console", "3|ok 300 3") && until(PKG_JOB_INSTALLING);
	ok = ok && pkg_queue_cancel(&q, &run, 0, "b.pkg") && q.n == 2 && !pkg_queue_cancel(&q, &run, 0, "b.pkg") && !pkg_queue_cancel(&q, &run, 1, "a.pkg");
	ok = ok && until_ends(1) && pkg_queue_cancel(&q, &run, 0, "a.pkg") && until_ends(2) && until(PKG_JOB_FINISHING);
	const bool late = pkg_queue_cancel(&q, &run, 0, "c.pkg");
	go(true);
	return is("b.pkg:7//0 a.pkg:7//0 ") && ok && !late && until_ends(3) && is("b.pkg:7//0 a.pkg:7//0 c.pkg:6//0 ");
}
/* 4. A title: the job pauses and goes on, it can be cancelled then, and nothing starts under a title */
static bool t_pause(void)
{
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "2|ok 300 3") && !ask("b.pkg", "PPSA00002", 0, "console", "2|ok 300 3") && until(PKG_JOB_INSTALLING);
	hold = true;
	copy_pause(&run, COPY_PEV_SPAWN, true);
	go(true);
	ok = ok && turns(100) && q.job[0].state == PKG_JOB_PAUSED && q.job[0].done == 100 && q.job[1].state == PKG_JOB_QUEUED;
	snprintf(why, sizeof why, "under a title: state %d, %llu bytes", q.job[0].state, q.job[0].done);
	copy_pause(&run, COPY_PEV_END, false);
	if (!ok || !until_ends(1) || !turns(50) || !is("a.pkg:6//0 "))
		return false;
	go(false);
	if (q.n != 1 || q.runs)
		return false;
	hold = false;
	ok = until(PKG_JOB_INSTALLING);
	copy_pause(&run, COPY_PEV_SPAWN, true);
	return ok && turns(3) && q.job[0].state == PKG_JOB_PAUSED && pkg_queue_cancel(&q, &run, 0, "b.pkg") && until_ends(2) && is("a.pkg:6//0 b.pkg:7//0 ");
}
/* 5. ariel_copy's words as the contract's reasons */
static bool t_reasons(void)
{
	static const struct { const char *end; enum pkg_reason r; int io; } t[] = {
		{ "damaged", PKG_R_DAMAGED, 0 }, { "encrypted-store", PKG_R_STORE, 0 }, { "encrypted-image", PKG_R_ENCRYPTED, 0 },
		{ "incomplete-split", PKG_R_SPLIT, 0 }, { "unknown-format", PKG_R_UNKNOWN, 0 }, { "not-a-title no eboot.bin", PKG_R_NOT_A_TITLE, 0 },
		{ "update-not-supported", PKG_R_UPDATE, 0 }, { "add-on-not-supported", PKG_R_ADDON, 0 }, { "exists /user/app/X", PKG_R_INSTALLED, 0 },
		{ "no-space 5000 70", PKG_R_NO_SPACE, 0 }, { "too-large-for-fat32 app.pkg", PKG_R_FAT32, 0 }, { "read-only ntfs3", PKG_R_READ_ONLY, 0 },
		{ "source-gone", PKG_R_SOURCE, 0 }, { "busy", PKG_R_BUSY, 0 }, { "io 5 write app.pkg", PKG_R_IO, 5 },
		{ "io 0 pkg-check stopped", PKG_R_IO, 0 }, { "unsupported 7", PKG_R_IO, 0 }, { "outside", PKG_R_IO, 0 }, { "usage 3", PKG_R_IO, 0 },
	};
	const unsigned n = sizeof t / sizeof *t;
	for (unsigned i = 0; i < n; i++) {
		char file[16], id[16], s[64];
		snprintf(file, sizeof file, "%u.pkg", i), snprintf(id, sizeof id, "PPSA%05u", i), snprintf(s, sizeof s, "-1|%s", t[i].end);
		if (ask(file, id, 0, "console", s))
			return false;
	}
	if (!until_ends(n))
		return is("all of them");
	for (unsigned i = 0; i < n; i++)
		if (ends[i].state != PKG_JOB_FAILED || ends[i].reason != t[i].r || ends[i].io != t[i].io ||
		    (t[i].r == PKG_R_NO_SPACE && (ends[i].needed != 5000 || ends[i].free != 70))) {
			snprintf(why, sizeof why, "\"%s\": state %d, %s %d", t[i].end, ends[i].state, pkg_reason_word[ends[i].reason], ends[i].io);
			return false;
		}
	/* one that ends with no end line, and one the stand-in cannot read */
	put("mnt/usb0/z.pkg", ""), unlink(at("mnt/usb0/z.pkg"));
	const struct pkg_row r = row("z.pkg", "PPSA00099");
	const struct pkg_place p = place("console");
	nends = 0;
	return !pkg_queue_add(&q, &io, &r, 0, &p) && until_ends(1) && is("z.pkg:8/io/0 ");
}
/* 6. The title in its place: installed, whatever came after it: its drive not closed, pulled, ariel_copy killed. Not opened: not. Cut
 * before it said so: not known */
static bool t_window(void)
{
	return !ask("a.pkg", "PPSA00001", 0, "usb1", "9|io 0 usb-write end: exit 1|usb-write: the remount failed") &&
	       !ask("b.pkg", "PPSA00002", 0, "ext1", "9|io 0 ext1-write end: exit 1|ext1-write: not returned") &&
	       !ask("c.pkg", "PPSA00003", 0, "usb1", "-1|io 0 usb-write 1 begin: exit 1|usb-write: is marked dirty") &&
	       !ask("d.pkg", "PPSA00004", 0, "usb1", "9|io 0 usb-write end: exit 1|usb-write: the drive is gone") &&
	       !ask("e.pkg", "PPSA00005", 0, "usb1", "9|kill") && !ask("f.pkg", "PPSA00006", 0, "usb1", "9|!kill") &&
	       !ask("g.pkg", "PPSA00007", 0, "usb1", "9|!io 0 usb-write end: exit 1|usb-write: the drive is gone") &&
	       !ask("h.pkg", "PPSA00008", 0, "usb1", "9|!io 28 rename a to b") && until_ends(8) &&
	       is("a.pkg:6//0 b.pkg:6//0 c.pkg:8/io/0 d.pkg:6//0 e.pkg:6//0 f.pkg:8/io/0? g.pkg:8/io/0? h.pkg:8/io/28 ");
}
/* 7. What is refused before a job, one thing wrong at a time; nothing enters the queue */
static bool t_refusals(void)
{
	static const struct { const char *what; int state, reason, can; const char *fs; unsigned long long size, free; bool gone, silent; enum pkg_reason r; } t[] = {
		{ "right", PKG_ST_READY, 0, PKG_PLACE_YES, "FAT", PKG_FAT_MAX, PKG_FAT_MAX, false, false, PKG_R_NONE },
		{ "one byte short", PKG_ST_READY, 0, PKG_PLACE_YES, "exFAT", 1001, 1000, false, false, PKG_R_NO_SPACE },
		{ "FAT", PKG_ST_READY, 0, PKG_PLACE_YES, "FAT", PKG_FAT_MAX + 1, 9 * GIB, false, false, PKG_R_FAT32 },
		{ "exFAT", PKG_ST_READY, 0, PKG_PLACE_YES, "exFAT", PKG_FAT_MAX + 1, 9 * GIB, false, false, PKG_R_NONE },
		{ "read only", PKG_ST_READY, 0, PKG_PLACE_READ_ONLY, "NTFS", 1, GIB, false, false, PKG_R_READ_ONLY },
		{ "missing", PKG_ST_READY, 0, PKG_PLACE_MISSING, "", 1, 0, false, false, PKG_R_LOCATION },
		{ "a location that does not answer", PKG_ST_READY, 0, PKG_PLACE_NOT_ANSWERING, "", 1, 0, false, false, PKG_R_LOCATION },
		{ "installed", PKG_ST_INSTALLED, 0, PKG_PLACE_YES, "", 1, GIB, false, false, PKG_R_INSTALLED },
		{ "refused", PKG_ST_REFUSED, PKG_R_STORE, PKG_PLACE_YES, "", 1, GIB, false, false, PKG_R_STORE },
		{ "reading", PKG_ST_READING, 0, PKG_PLACE_YES, "", 1, GIB, false, false, PKG_R_BUSY },
		{ "the source gone", PKG_ST_READY, 0, PKG_PLACE_YES, "", 1, GIB, true, false, PKG_R_SOURCE },
		{ "a source that does not answer", PKG_ST_READY, 0, PKG_PLACE_YES, "", 1, GIB, false, true, PKG_R_SOURCE },
	};
	bool ok = true;
	why[0] = 0;
	for (unsigned i = 0; i < sizeof t / sizeof *t; i++) {
		struct pkg_row r = row("a.pkg", "PPSA00001");
		struct pkg_place p = place("console");
		r.state = (unsigned char)t[i].state, r.reason = (unsigned char)t[i].reason, r.size = t[i].size;
		p.can = (enum pkg_place_can)t[i].can, p.free = t[i].free;
		snprintf(p.fs, sizeof p.fs, "%s", t[i].fs);
		io.s[0].mounted = !t[i].gone;
		atomic_store(&io.set.silent, t[i].silent);
		const enum pkg_reason got = pkg_queue_add(&q, &io, &r, 0, &p);
		if (got != t[i].r || q.n != !got)
			ok = false, snprintf(why + strlen(why), sizeof why - strlen(why), "%s: \"%s\", %u in the queue; ", t[i].what, pkg_reason_word[got], q.n);
		q.n = 0;
	}
	io.s[0].mounted = true;
	atomic_store(&io.set.silent, 0);
	const struct pkg_row r = row("a.pkg", "PPSA00001");
	struct pkg_place p = place("usb1");
	p.id = 0;
	const enum pkg_reason got = pkg_queue_add(&q, &io, &r, 0, &p);
	if (got != PKG_R_LOCATION)
		ok = false, snprintf(why + strlen(why), sizeof why - strlen(why), "a drive not known: \"%s\"; ", pkg_reason_word[got]);
	return ok;
}
/* 8. Asked for twice: the file, the title; the same name elsewhere is another file */
static bool t_twice(void)
{
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "2|ok 300 3") && until(PKG_JOB_INSTALLING);
	const enum pkg_reason run_file = ask("a.pkg", "PPSA00001", 0, "usb1", "2|ok 300 3");
	const enum pkg_reason title = ask("a2.pkg", "PPSA00001", 0, "console", "2|ok 300 3");
	const enum pkg_reason there = ask("a.pkg", "PPSA00005", 1, "console", "2|ok 300 3");
	/* a file with no known id twice: by its name alone */
	const enum pkg_reason i1 = ask("i.exfat", "", 0, "console", "2|ok 300 3"), i2 = ask("i.exfat", "", 0, "console", "2|ok 300 3"), i3 = ask("j.exfat", "", 0, "console", "2|ok 300 3");
	snprintf(why, sizeof why, "%s, %s, \"%s\", \"%s\", %s, \"%s\"; %u jobs, to %s", pkg_reason_word[run_file], pkg_reason_word[title], pkg_reason_word[there],
	         pkg_reason_word[i1], pkg_reason_word[i2], pkg_reason_word[i3], q.n, q.job[0].target);
	return ok && run_file == PKG_R_BUSY && title == PKG_R_BUSY && !there && !i1 && i2 == PKG_R_BUSY && !i3 && q.n == 4 && !strcmp(q.job[0].target, "console");
}
/* 9. A full queue: busy, and there is room again after an end */
static bool t_full(void)
{
	hold = true;
	char f[16], id[16];
	for (unsigned i = 0; i < PKG_QUEUE_MAX; i++) {
		snprintf(f, sizeof f, "%u.pkg", i), snprintf(id, sizeof id, "PPSA%05u", i);
		if (ask(f, id, 0, "console", "9|ok 300 3"))
			return false;
	}
	const enum pkg_reason no = ask("x.pkg", "PPSA10000", 0, "console", "9|ok 300 3");
	const bool out = pkg_queue_cancel(&q, &run, 0, "10.pkg");
	const enum pkg_reason untold = ask("x.pkg", "PPSA10000", 0, "console", "9|ok 300 3");
	turn();
	const enum pkg_reason yes = ask("x.pkg", "PPSA10000", 0, "console", "9|ok 300 3");
	snprintf(why, sizeof why, "\"%s\", \"%s\", \"%s\", %u jobs, the last %s", pkg_reason_word[no], pkg_reason_word[untold], pkg_reason_word[yes], q.n, q.job[q.n - 1].file);
	return no == PKG_R_BUSY && out && untold == PKG_R_BUSY && !yes && q.n == PKG_QUEUE_MAX && !strcmp(q.job[PKG_QUEUE_MAX - 1].file, "x.pkg") && nends == 1;
}
/* 10. The one worker: a job waits for Storage's run, and an answer of Storage is refused while a job runs */
static bool t_worker(void)
{
	char err[256];
	put("mnt/usb0/copy", "PPSA00077|2|ok 300 3");
	if (copy_start(&run, self, top, COPY_OP_COPY, at("mnt/usb0/copy"), "console", 0, err, sizeof err))
		return false;
	const pid_t was = run.pid;
	const int was_fd = run.fd;
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "2|ok 300 3") && turns(100);
	ok = ok && run.pid == was && q.job[0].state == PKG_JOB_QUEUED;
	snprintf(why, sizeof why, "pid %d then %d, state %d", (int)was, (int)run.pid, q.job[0].state);
	if (run.pid != was)
		kill(was, SIGKILL), waitpid(was, NULL, 0), close(was_fd);       /* the control started over it */
	go(true);
	for (int i = 0; i < 5000 && run.at == COPY_RUNNING && run.pid == was; i++)
		turn();
	go(false);
	return ok && until(PKG_JOB_INSTALLING) && run.op == COPY_OP_INSTALL && copy_refusal_of(&run, top, true, 0) == COPY_REFUSE_BUSY && !nends;
}
/* 11. Each job keeps its location; a drive changed in its slot is not it; the internal SSD, mounted anew by each write, is */
static bool t_place(void)
{
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "2|ok 300 3") && !ask("b.pkg", "PPSA00002", 0, "usb1", "9|ok 300 3") &&
	          !ask("c.pkg", "PPSA00003", 0, "ext1", "9|ok 300 3") && !ask("d.pkg", "PPSA00004", 0, "console", "9|ok 300 3") && until(PKG_JOB_INSTALLING);
	remount(1), remount(SLOW_SSD);
	go(true);
	return ok && until_ends(4) && is("a.pkg:6//0 b.pkg:8/location-missing/0 c.pkg:6//0 d.pkg:6//0 ") && !strcmp(ends[1].location, "place usb1");
}
/* 12. The mounts are read again between a run's end and the next start: the SSD, off while the first was written, is back */
static bool t_fresh(void)
{
	bool ok = !ask("a.pkg", "PPSA00001", 0, "ext1", "2|ok 300 3") && !ask("b.pkg", "PPSA00002", 0, "ext1", "9|ok 300 3") && until(PKG_JOB_INSTALLING);
	mask &= ~(1u << SLOW_SSD), mounts();
	ok = ok && turns(3) && !io.s[SLOW_SSD].mounted;
	go(true);
	for (const uint64_t end = slow_now() + 5000000000ull; slow_now() < end && run.at == COPY_RUNNING; usleep(300)) {
		slow_turn(&io, slow_now());
		if (waitid(P_PID, (id_t)run.pid, &(siginfo_t){ 0 }, WEXITED | WNOHANG | WNOWAIT) == 0 && access(at("go"), F_OK) == 0)
			usleep(20000);          /* it ended after this turn read the mounts */
		copy_poll(&run);
		const struct pkg_queue_job *const e = pkg_queue_turn(&q, &run, &io, false);
		if (e)
			ends[nends++] = *e;
	}
	mask |= 1u << SLOW_SSD, remount(SLOW_SSD);
	return ok && until_ends(2) && is("a.pkg:6//0 b.pkg:6//0 ");
}
/* 13. A source pulled: its waiting jobs end at once, the others stay; changed: the same */
static bool t_source(void)
{
	bool ok = !ask("a.pkg", "PPSA00001", PKG_CONSOLE, "console", "2|ok 300 3") && !ask("b.pkg", "PPSA00002", 1, "console", "9|ok 300 3") &&
	          !ask("c.pkg", "PPSA00003", 0, "console", "9|ok 300 3") && !ask("d.pkg", "PPSA00004", 1, "console", "9|ok 300 3") && until(PKG_JOB_INSTALLING);
	mask &= ~2u, mounts();
	ok = ok && turns(5) && is("b.pkg:8/source-gone/0 d.pkg:8/source-gone/0 ") && q.n == 2 && q.runs;
	remount(0);
	return ok && turns(5) && is("b.pkg:8/source-gone/0 d.pkg:8/source-gone/0 c.pkg:8/source-gone/0 ") && q.n == 1;
}
/* 14. A drive that does not answer at the job's turn */
static bool t_silent(void)
{
	hold = true;
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "9|ok 300 3") && !ask("b.pkg", "PPSA00002", PKG_CONSOLE, "usb1", "9|ok 300 3") &&
	          !ask("c.pkg", "PPSA00003", PKG_CONSOLE, "console", "9|ok 300 3") && turns(3) && !nends;
	hold = false;
	atomic_store(&io.set.silent, 3);        /* and no slow_turn, whose probe would find them well */
	for (int i = 0; i < 5000 && nends < 3; i++, usleep(300)) {
		copy_poll(&run);
		const struct pkg_queue_job *const e = pkg_queue_turn(&q, &run, &io, false);
		if (e)
			ends[nends++] = *e;
	}
	atomic_store(&io.set.silent, 0);
	return is("a.pkg:8/source-gone/0 b.pkg:8/location-missing/0 c.pkg:6//0 ") && ok;
}
/* 15. A disk image's title, known once it is mounted, is in the library already: stopped before its copy */
static bool t_id(void)
{
	library = "PPSA09999";
	bool ok = !ask("i.exfat", "", 0, "console", "1|ok 300 3") && !ask("b.pkg", "PPSA00002", 0, "console", "9|ok 300 3");
	for (int i = 0; i < 300 && !nends; i++)
		turn();
	ok = ok && is("i.exfat:8/already-installed/0 ") && !run.total;
	go(true);
	return ok && until_ends(2) && is("i.exfat:8/already-installed/0 b.pkg:6//0 ");
}
/* 16. ariel_copy cannot start: the job's end, once, and the next one's turn */
static bool t_start(void)
{
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "9|ok 300 3") && !ask("b.pkg", "PPSA00002", 0, "console", "9|ok 300 3");
	q.prog = "/none";
	turns(2);                               /* the first one only sees that the run is new */
	q.prog = self;
	return ok && until_ends(2) && turns(5) && is("a.pkg:8/io/0 b.pkg:6//0 ");
}
/* 17. The launcher's end: the running job ends, the waiting one does not start, and no file has the queue */
static bool t_exit(void)
{
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "2|ok 300 3") && !ask("b.pkg", "PPSA00002", 0, "console", "9|ok 300 3") && until(PKG_JOB_INSTALLING);
	hold = true;
	const int how = copy_shutdown_finish(&run, copy_shutdown_begin(&run, COPY_EXIT_BUDGET_MS), COPY_EXIT_BUDGET_MS);
	turns(20);
	ok = ok && is("a.pkg:7//0 ") && how == 1 && q.n == 1 && !q.runs;
	return sh("cd %s && [ \"$(find mnt data user -type f | sort | tr '\\n' ' ')\" = 'mnt/usb0/a.pkg mnt/usb0/b.pkg ' ]", top) && ok;
}
/* 18. A row and its job: the same file name on another source is not it, nor is one with no job touched */
static bool t_mark(void)
{
	hold = true;
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "9|ok 300 3");
	struct pkg_row here_ = row("a.pkg", ""), there = here_, other = row("b.pkg", "");
	there.state = PKG_ST_REFUSED;
	pkg_queue_mark(&q, &here_, 0), pkg_queue_mark(&q, &there, 1), pkg_queue_mark(&q, &other, 0);
	snprintf(why, sizeof why, "%u %u %u", here_.state, there.state, other.state);
	return ok && here_.state == PKG_ST_QUEUED && here_.place == 1 && there.state == PKG_ST_REFUSED && other.state == PKG_ST_READY;
}

/* 19. Storage starts a copy between the job's end and the queue's turn: that run is not the job's, to read or to cancel */
static bool t_taken(void)
{
	char err[256];
	put("mnt/usb0/copy", "PPSA00077|2|ok 300 3");
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "2|ok 300 3") && until(PKG_JOB_INSTALLING);
	go(true);
	for (int i = 0; i < 5000 && run.at == COPY_RUNNING; i++, usleep(1000))
		copy_poll(&run);
	go(false);
	if (!ok || copy_start(&run, self, top, COPY_OP_COPY, at("mnt/usb0/copy"), "console", 0, err, sizeof err))
		return false;
	const bool sent = pkg_queue_cancel(&q, &run, 0, "a.pkg");
	const bool term = run.term;
	ok = turns(100) && is("a.pkg:8/io/0? ") && run.at == COPY_RUNNING && run.op == COPY_OP_COPY;
	snprintf(why + strlen(why), sizeof why - strlen(why), "; the copy: cancel %d, SIGTERM %d, at %d", sent, term, run.at);
	go(true);
	for (int i = 0; i < 5000 && run.at == COPY_RUNNING; i++)
		turn();
	return ok && !sent && !term && !strcmp(run.status, "ok") && nends == 1;
}
/* 20. A delete that ended ok is told a second later, from its run (launcher.c g_hold): nothing starts over it, `hold` forgotten or not */
static bool t_told(void)
{
	char err[256];
	put("mnt/usb0/gone", "PPSA00077|9|ok 300 3");
	if (copy_start(&run, self, top, COPY_OP_DELETE, at("mnt/usb0/gone"), NULL, 0, err, sizeof err) ||
	    ask("a.pkg", "PPSA00001", 1, "ext1", "2|ok 300 3"))
		return false;
	while (run.at == COPY_RUNNING)
		turn();
	const uint64_t end = slow_now();
	const bool ok = until(PKG_JOB_INSTALLING) && pkg_queue_stores(&q) == (2u | 1u << SLOW_SSD);
	const unsigned ms = (unsigned)((slow_now() - end) / 1000000);
	snprintf(why, sizeof why, "started %u ms after the delete's end", ms);
	return ok && ms >= COPY_HOLD_MS - 50 && ms < COPY_HOLD_MS + 1000;
}
/* 21. Paused as it syncs: shown `paused`, so it can be cancelled, and ariel_copy still takes it there */
static bool t_paused_late(void)
{
	bool ok = !ask("a.pkg", "PPSA00001", 0, "console", "4|ok 300 3");
	for (int i = 0; i < 5000 && strcmp(run.state, "syncing"); i++)
		turn();
	ok = ok && q.job[0].state == PKG_JOB_FINISHING && !pkg_queue_cancel(&q, &run, 0, "a.pkg");
	copy_pause(&run, COPY_PEV_SPAWN, true);
	turns(3);
	const enum pkg_job_state s = q.job[0].state;
	const bool sent = pkg_queue_cancel(&q, &run, 0, "a.pkg");
	snprintf(why, sizeof why, "state %d, cancel %d", s, sent);
	return ok && s == PKG_JOB_PAUSED && sent && until_ends(1) && is("a.pkg:7//0 ");
}

/* ---- the real ariel_copy ---- */

static bool ask_to(const char *made, const char *file, const char *target)
{
	q.prog = real_copy;
	sh("cp %s/made/%s %s/mnt/usb0/%s", top, made, top, file);
	struct stat st;
	struct pkg_row r = row(file, "PPSA00080");
	struct pkg_place p = place(target);
	if (stat(at("mnt/usb0/five.pkg"), &st) && stat(at("mnt/usb0/bad.pkg"), &st))
		return false;
	r.size = (unsigned long long)st.st_size;
	return !pkg_queue_add(&q, &io, &r, 0, &p);
}
static bool ask_real(const char *made, const char *file) { return ask_to(made, file, "console"); }
/* nothing in /user/app but the lock, and that is the title when `title` */
static bool left(bool title)
{
	return !system(title ? "cd $T/user/app && [ \"$(ls -A | tr '\\n' ' ')\" = '.copy.lock PPSA00080 ' ] && cmp -s PPSA00080/app.pkg $T/made/five.pkg && [ -f PPSA00080/sce_sys/param.json ]"
	                     : "cd $T/user/app && [ \"$(ls -A | tr '\\n' ' ')\" = '.copy.lock ' ]");
}
/* 22. A package installed whole, and its file stays; asked again, it is there */
static bool r_install(void)
{
	bool ok = ask_real("five.pkg", "five.pkg") && until_ends(1) && is("five.pkg:6//0 ") && ends[0].done == ends[0].total && ends[0].total > 5000000 && run.blocks && !run.unchecked && left(true) && !access(at("mnt/usb0/five.pkg"), F_OK);
	return ok && ask_real("five.pkg", "five.pkg") && until_ends(2) && is("five.pkg:6//0 five.pkg:8/already-installed/0 ") && left(true);
}
static bool r_install_short(void)
{
	setenv("ARIEL_COPY_CTL", "short=app.pkg", 1);
	return r_install();
}
/* 23. Cancelled in the middle, held there by ariel_copy's own "hold=" */
static bool until_stopped(void)
{
	char p[64], b[256] = "";
	for (int i = 0; i < 20000 && !strstr(b, ") T"); i++) {
		turn();
		snprintf(p, sizeof p, "/proc/%d/stat", (int)run.pid);
		const int fd = run.pid > 0 ? open(p, O_RDONLY | O_CLOEXEC) : -1;
		b[fd < 0 ? 0 : read(fd, b, sizeof b - 1) > 0 ? sizeof b - 1 : 0] = 0;
		if (fd >= 0)
			close(fd);
	}
	return strstr(b, ") T") != NULL;
}
static bool r_cancel(void)
{
	setenv("ARIEL_COPY_CTL", "slow,hold=3145728", 1);
	if (!ask_real("five.pkg", "five.pkg"))
		return false;
	until_stopped();
	turns(3);
	const enum pkg_job_state s = q.job[0].state;
	const unsigned long long done = q.job[0].done, total = q.job[0].total;
	const bool staged = !left(false), sent = pkg_queue_cancel(&q, &run, 0, "five.pkg");
	kill(run.pid, SIGCONT);                 /* the control's, which sends nothing */
	const bool ok = until_ends(1) && is("five.pkg:7//0 ");
	snprintf(why + strlen(why), sizeof why - strlen(why), "; at the cancel: state %d, %llu of %llu, staged %d", s, done, total, staged);
	return ok && sent && s == PKG_JOB_INSTALLING && done && done < total && staged && left(false);
}
/* 24. A damaged block in the middle: known as it is copied, nothing left, and the next job goes */
static bool r_damaged(void)
{
	bool ok = ask_real("bad.pkg", "bad.pkg") && until_ends(1) && is("bad.pkg:8/damaged/0 ") && !strcmp(run.state, "copying") && left(false);
	return ok && !unlink(at("mnt/usb0/bad.pkg")) && ask_real("five.pkg", "five.pkg") && until_ends(2) && is("bad.pkg:8/damaged/0 five.pkg:6//0 ") && left(true);
}
static bool r_damaged_unchecked(void)
{
	setenv("ARIEL_COPY_CTL", "no-check,no-look", 1);
	return r_damaged();
}

/* the drive in a slot taken out ($T/was) and another put there ($S); false: the two are one mount, so the test would judge nothing */
static bool swap(const char *slot)
{
	const uint64_t was = copy_mount_of(at(slot));
	return sh("cd $T && mv %s was && ln -s $S %s", slot, slot) && was != copy_mount_of(at(slot));
}
static bool names(const char *dir, const char *want)
{
	char c[400];
	snprintf(c, sizeof c, "[ \"$(ls -A %s | tr '\\n' ' ')\" = '%s' ]", dir, want);
	return !system(c);
}
/* 25. The target's drive changed under a pause, before ariel_copy opened it: the job's drive is not there, the other is not touched */
static bool r_swap(void)
{
	bool ok = ask_to("five.pkg", "five.pkg", "usb1");
	while (ok && !q.runs)
		turn();
	copy_pause(&run, COPY_PEV_SPAWN, true);
	ok = ok && turns(3) && q.job[0].state == PKG_JOB_PAUSED && !run.state[0] && swap("mnt/usb1");
	copy_pause(&run, COPY_PEV_END, false);
	const bool end = until_ends(1), there = !system("[ -e $S/PPSA00080 ]");
	ok = ok && end && is("five.pkg:8/location-missing/0 ");
	snprintf(why + strlen(why), sizeof why - strlen(why), "; the title on the other drive: %d", there);
	return ok && !there && names("$S", "") && names("$T/was", "");
}
/* 26. The same in the middle of the copy, the other drive with a whole copy of that name that a run of before left */
static bool r_swap_middle(void)
{
	setenv("ARIEL_COPY_CTL", "hold=3145728", 1);
	sh("mkdir -p $S/.copy-PPSA00080/sce_sys && cp $T/made/five.pkg $S/.copy-PPSA00080/app.pkg");
	bool ok = ask_to("five.pkg", "five.pkg", "usb1") && until_stopped() && names("$T/mnt/usb1 | grep -cx .copy-PPSA00080", "1 ") && swap("mnt/usb1");
	kill(run.pid, SIGCONT);
	const bool end = until_ends(1), there = !system("[ -e $S/PPSA00080 ]");
	ok = ok && end && is("five.pkg:8/location-missing/0 ");
	snprintf(why + strlen(why), sizeof why - strlen(why), "; the title on the other drive: %d", there);
	return ok && !there && names("$S", ".copy-PPSA00080 ") && names("$T/was", "");
}
/* 27. The internal SSD, mounted anew by its helper: the same file system is it, another is not */
static bool r_ssd(void)
{
	bool ok = ask_to("five.pkg", "five.pkg", "ext1") && until_ends(1) && is("five.pkg:6//0 ") && sh("cmp -s $T/made/five.pkg $T/mnt/ext1/PPSA00080/app.pkg && rm -rf $T/mnt/ext1/*");
	hold = true;
	ok = ok && ask_to("five.pkg", "five.pkg", "ext1") && swap("mnt/ext1");
	hold = false;
	return ok && until_ends(2) && is("five.pkg:6//0 five.pkg:8/location-missing/0 ") && names("$S", "") && names("$T/was", "");
}
/* 28. The title in its place, and then: ariel_copy killed as its drive closes; the drive gone. Killed right after the swap: not known */
static bool r_placed(void)
{
	static const struct { const char *usbw, *ctl, *end; } t[] = {
		{ "kill -9 $PPID", "", "five.pkg:6//0 " }, { "echo 'usb-write: /mnt/usb1: the drive is gone (sdb1)' >&2; exit 1", "", "five.pkg:6//0 " },
		{ "exit 0", "kill-swapped", "five.pkg:8/io/0? " },
	};
	for (unsigned i = 0; i < sizeof t / sizeof *t; i++) {
		char s[200];
		snprintf(s, sizeof s, "#!/bin/sh\n[ $2 = begin ] || { %s; }\n", t[i].usbw);
		put("usbw", s), chmod(at("usbw"), 0755), setenv("USBW", at("usbw"), 1), setenv("ARIEL_COPY_CTL", t[i].ctl, 1);
		nends = 0;
		if (!ask_to("five.pkg", "five.pkg", "usb1") || !until_ends(1) || !is(t[i].end) || !sh("cmp -s $T/made/five.pkg $T/mnt/usb1/PPSA00080/app.pkg"))
			return false;
		sh("rm -rf $T/mnt/usb1/PPSA00080 $T/mnt/usb1/.copy-* $T/user/app/.copy.rec-*");
	}
	return true;
}
/* 29. Cancelled right after its start, 0 to 5 ms: before ariel_copy takes the signal, and as it begins */
static bool early(unsigned wctl)
{
	for (unsigned i = 0; i < 24; i++) {
		nends = 0;
		if (!ask_real("five.pkg", "five.pkg"))
			return false;
		while (!q.runs)
			turn();
		run.wctl |= wctl;
		usleep(i * 200);
		if (!pkg_queue_cancel(&q, &run, 0, "five.pkg") || !until_ends(1) || !is("five.pkg:7//0 "))
			return false;
		if (system("[ -z \"$(ls -A $T/user/app | grep -v '^.copy.lock$')\" ]"))
			return false;
	}
	return true;
}
static bool r_early(void) { return early(0); }
static bool r_early_lost(void) { return early(COPY_WCTL_TERM_LOST); }

static const struct { const char *what; bool (*f)(void); unsigned ctl[8]; bool (*other)(void); } tests[] = {
	{ "one at a time, in order, one end each", t_order, .ctl = { PKG_QCTL_ORDER } },
	{ "the states and their bytes", t_states, .ctl = { PKG_QCTL_PHASE } },
	{ "cancel: waiting, running, not finishing", t_cancel, .ctl = { PKG_QCTL_FINISH, PKG_QCTL_QUIET, PKG_QCTL_DEAF } },
	{ "the pause while a title runs", t_pause, .ctl = { PKG_QCTL_PAUSE, PKG_QCTL_HOLD } },
	{ "ariel_copy's words as reasons", t_reasons, .ctl = { PKG_QCTL_WORDS, PKG_QCTL_NUMBER } },
	{ "a drive that was not closed", t_window, .ctl = { PKG_QCTL_WINDOW } },
	{ "refused before a job", t_refusals, .ctl = { PKG_QCTL_ROW, PKG_QCTL_PLACE, PKG_QCTL_FAT, PKG_QCTL_SPACE, PKG_QCTL_SOURCE, PKG_QCTL_SILENT } },
	{ "asked for twice", t_twice, .ctl = { PKG_QCTL_FILE, PKG_QCTL_TITLE } },
	{ "a full queue", t_full, .ctl = { PKG_QCTL_FULL } },
	{ "the one worker, shared with Storage", t_worker, .ctl = { PKG_QCTL_WORKER } },
	{ "each job's own location", t_place, .ctl = { PKG_QCTL_SLOT, PKG_QCTL_SSD } },
	{ "the mounts read again before the next one", t_fresh, .ctl = { PKG_QCTL_EARLY } },
	{ "a source pulled", t_source, .ctl = { PKG_QCTL_SOURCE } },
	{ "a drive that does not answer at the job's turn", t_silent, .ctl = { PKG_QCTL_SILENT } },
	{ "a disk image of a title the library has", t_id, .ctl = { PKG_QCTL_ID } },
	{ "ariel_copy cannot start", t_start, .ctl = { PKG_QCTL_START } },
	{ "the launcher's end", t_exit, .ctl = { PKG_QCTL_HOLD } },
	{ "a row and its job", t_mark, .ctl = { PKG_QCTL_MARK } },
	{ "Storage's run in the job's place", t_taken, .ctl = { PKG_QCTL_RUN } },
	{ "a delete's end not told yet", t_told, .ctl = { PKG_QCTL_TOLD } },
	{ "paused as it syncs, cancelled", t_paused_late, .ctl = { PKG_QCTL_PAUSED } },
	{ "real: a package installed, and again", r_install, .ctl = { PKG_QCTL_WORDS }, .other = r_install_short },
	{ "real: cancelled in the middle", r_cancel, .ctl = { PKG_QCTL_DEAF } },
	{ "real: a damaged block in the middle", r_damaged, .ctl = { 0 }, .other = r_damaged_unchecked },
	{ "real: the drive changed before it is opened", r_swap, .ctl = { PKG_QCTL_TARGET } },
	{ "real: the drive changed in the middle", r_swap_middle, .ctl = { PKG_QCTL_TARGET } },
	{ "real: the internal SSD, and another in its place", r_ssd, .ctl = { PKG_QCTL_TARGET } },
	{ "real: cut after the title is in its place", r_placed, .ctl = { PKG_QCTL_WINDOW } },
	{ "real: cancelled as it starts", r_early, .other = r_early_lost },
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
/* the test's run ended and nothing of it is left */
static bool clean(const char *what, unsigned fds)
{
	begin(0);
	errno = 0;
	const bool child = waitpid(-1, NULL, WNOHANG) >= 0 || errno != ECHILD;
	const unsigned n = descriptors();
	if (n == fds && !child && !bad)
		return true;
	printf("[FAIL]  %s: %d descriptors left, a child %d, %u steps not done\n", what, (int)(n - fds), child, bad);
	bad = 0;
	return false;
}

int main(int argc, char **argv)
{
	if (argc >= 5 && !strcmp(argv[1], "--root"))
		return fake(argv);
	unsigned fails = 0, controls = 0;
	setvbuf(stdout, NULL, _IOLBF, 0);
	snprintf(top, sizeof top, "/tmp/pkg-queue-XXXXXX");
	const ssize_t l = readlink("/proc/self/exe", self, sizeof self - 1);
	snprintf(shm, sizeof shm, "/dev/shm/pkg-queue-XXXXXX");
	if (l <= 0 || !getcwd(here, sizeof here) || !mkdtemp(top) || !mkdtemp(shm))
		return 2;
	self[l] = 0;
	setenv("T", top, 1), setenv("S", shm, 1);
	snprintf(real_copy, sizeof real_copy, "%s/real", top);
	if (!sh("printf '#!/bin/sh\\nexec \"%s/ariel_copy\" --usb-write \"${USBW:-none}\" --ext1-write $T/ext1w --pkg-check \"%s/../system/pkg-check\" \"$@\"\\n' > %s && chmod 0755 %s", here, here, real_copy, real_copy) ||
	    !sh("printf '#!/bin/sh\\nmkdir -p $T/run/ariel\\n[ $1 = begin ] && ln -sfn ../../mnt/ext1 $T/run/ariel/ext1-rw || rm -f $T/run/ariel/ext1-rw\\n' > $T/ext1w && chmod 0755 $T/ext1w") ||
	    !sh("cd $T && mkdir -p made g/sce_sys g/data e && head -c 300000 /dev/urandom > g/eboot.bin && head -c 5000000 /dev/urandom > g/data/blob && "
	        "printf '{\"titleId\":\"PPSA00080\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\",\"en-US\":{\"titleName\":\"A package\"}}}' > e/param.json && "
	        "'%s/pkg-make' 5 g made/five.pkg entries=e block=data/blob > made/at && cp made/five.pkg made/bad.pkg", here))
		return 2;
	FILE *const f = fopen(at("made/at"), "r");
	const int bf = open(at("made/bad.pkg"), O_RDWR | O_CLOEXEC);
	unsigned char c;
	if (!f || fscanf(f, "%lld", &middle) != 1 || bf < 0 || pread(bf, &c, 1, middle) != 1 || (c ^= 64, pwrite(bf, &c, 1, middle)) != 1)
		return 2;
	fclose(f), close(bf);
	begin(0);
	const unsigned fds = descriptors();
	for (unsigned i = 0; i < sizeof tests / sizeof *tests; i++) {
		if (argc > 1 && !strstr(tests[i].what, argv[1]))
			continue;
		why[0] = 0;
		begin(0);
		const bool ok = tests[i].f();
		printf("%s %s%s%s\n", ok ? "[ok]   " : "[FAIL] ", tests[i].what, ok ? "" : ": ", ok ? "" : why);
		fails += !ok;
		fails += !clean(tests[i].what, fds);
		for (unsigned k = 0; k < 9; k++) {
			if (k < 8 ? !tests[i].ctl[k] : !tests[i].other)
				continue;
			why[0] = 0, controls++;
			begin(k < 8 ? tests[i].ctl[k] : 0);
			const bool blind = k < 8 ? tests[i].f() : tests[i].other();
			printf("%s control %#x: %s\n", blind ? "[FAIL] " : "[ok]   ", k < 8 ? tests[i].ctl[k] : 0, blind ? "NOT SEEN" : why);
			fails += blind;
			bad = 0;                /* a control's own */
			fails += !clean("the control", fds);
		}
	}
	begin(0);
	sh("rm -rf %s %s", top, shm);
	printf("pkg_queue_test: %zu tests, %u controls, %u failure(s)\n", sizeof tests / sizeof *tests, controls, fails);
	return fails != 0;
}
