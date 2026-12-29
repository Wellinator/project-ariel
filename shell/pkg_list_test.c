/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the Package Installer's list, on the CPU (launcher/pkg_list.h, pkg_look.h; sdk/CONTRACT-package-installer.md
 * sections 2, 3, 6 and 9).
 *
 * A scratch root with two drives and /data/pkg, their mounts said by a file (slow_io.h), and the menu's turns in the launcher's
 * order. The packages are os/image/pkg-make.c's, looked at by the real system/pkg-check through a script that leaves a mark
 * for each look; a package named bad.pkg goes to pkg-check-fake, which lies.
 *
 * Each test runs as it is, then with one rule left out (PKG_CTL_*), and must fail then. The lies' control is the stand-in
 * that does not lie: its package is ready. Some errors no folder here can give: the list's file calls go through the
 * functions below, which give them. After each test and control no icon and no descriptor may be left.
 * As root it also judges the checker's end with its parent's (its user changes only then). From shell/, after make pkg-make pkg-check-fake ../system/pkg-check.
 */
#define _GNU_SOURCE
#define PKG_LIST_CONTROLS
#include <pthread.h>
#include <sys/stat.h>
#include "launcher/png.h"
#include "launcher/slow_io.h"

#define SIDE  8
#define SMALL ((size_t)SIDE * SIDE * 4)         /* an icon's bytes */
#define LONG  765                               /* the longest name a drive gives; longest.pkg has it, and one more with longer */

static atomic_int bad_open, bad_dir, bad_read, bad_stat, longer;        /* errno: a file's open, a folder's, its reading, a file's fstatat */
static atomic_int opens, swap;                  /* files opened; the next one is another by then */
static char swap_with[128];
static char bad_file[32];                       /* bad_stat is this file's alone; "": every file's */
static atomic_bool stuck;                       /* a file's open does not return */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static void *held[4096];                        /* the blocks of an icon's size */

static unsigned icons(void)
{
	unsigned n = 0;
	pthread_mutex_lock(&lock);
	for (unsigned i = 0; i < 4096; i++)
		n += !!held[i];
	pthread_mutex_unlock(&lock);
	return n;
}
static void swap_held(void *from, void *to)
{
	pthread_mutex_lock(&lock);
	for (unsigned i = 0; i < 4096; i++)
		if (held[i] == from) {
			held[i] = to;
			break;
		}
	pthread_mutex_unlock(&lock);
}
static void *t_malloc(size_t n)
{
	void *const p = malloc(n);
	if (p && n == SMALL)
		swap_held(NULL, p);
	return p;
}
static void t_free(void *p)
{
	if (p)
		swap_held(p, NULL);
	free(p);
}
/* the path with the long name's own file in its place */
static const char *t_path(const char *p, char *b, size_t n)
{
	const char *const f = strrchr(p, '/') ? strrchr(p, '/') + 1 : p;
	if (strlen(f) <= NAME_MAX)
		return p;
	snprintf(b, n, "%.*slongest.pkg", (int)(f - p), p);
	return b;
}
static atomic_int usb1_reads;                   /* the folder of USB 1 opened */
static atomic_int usb1_slow, bad_usb0;          /* its open takes so many ms; USB 0's fails */
static bool t_bad(atomic_int *e) { return (errno = atomic_load(e)) != 0; }
static int t_open(const char *p, int flags)
{
	char b[PATH_MAX];
	if (flags & O_NOCTTY) {
		atomic_fetch_add(&opens, 1);
		while (atomic_load(&stuck))
			usleep(1000);
		if (t_bad(&bad_open))
			return -1;
		if (atomic_exchange(&swap, 0) && rename(swap_with, p))
			perror(swap_with);
	} else if (flags & O_DIRECTORY) {
		atomic_fetch_add(&usb1_reads, strstr(p, "/mnt/usb1") != NULL);
		if (strstr(p, "/mnt/usb1"))
			usleep((useconds_t)atomic_load(&usb1_slow) * 1000);
		if (t_bad(strstr(p, "/mnt/usb0") && atomic_load(&bad_usb0) ? &bad_usb0 : &bad_dir))
			return -1;
	}
	return open(t_path(p, b, sizeof b), flags);
}
static int t_fstatat(int fd, const char *p, struct stat *st, int flags)
{
	char b[PATH_MAX];
	return t_bad(&bad_stat) && (!bad_file[0] || !strcmp(p, bad_file)) ? -1 : fstatat(fd, t_path(p, b, sizeof b), st, flags);
}
static struct dirent *t_readdir(DIR *d)
{
	static __thread union { struct dirent e; char room[sizeof(struct dirent) + 1024]; } big;
	if (t_bad(&bad_read))
		return NULL;
	struct dirent *const e = readdir(d);
	if (!e || strcmp(e->d_name, "longest.pkg"))
		return e;
	char *const n = big.room + offsetof(struct dirent, d_name);
	const size_t l = LONG + (size_t)atomic_load(&longer);
	memset(n, 'n', l - 4), memcpy(n + l - 4, ".pkg", 5);
	return &big.e;
}
static atomic_bool made_up;                     /* the folder's file system makes its inode numbers up */
#define COPY_PLACE_NO_INO(type) (atomic_load(&made_up))
#define open    t_open
#define fstatat t_fstatat
#define readdir t_readdir
#define malloc  t_malloc
#define free    t_free
#include "launcher/pkg_list.h"
#undef open
#undef fstatat
#undef readdir
#undef malloc
#undef free

static char top[64], here[PATH_MAX], why[400], check[128];
static struct slow_io io;
static struct pkg_list l;
static uint64_t skip, longest;          /* added to the list's clock; the longest turn */
static unsigned ids[SLOW_N], mask;
static bool asked;                      /* USB 0 was to be tried */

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
	return false;
}
static void put(const char *rel, const void *b, size_t n, long long at_byte)
{
	const int fd = open(at(rel), O_WRONLY | O_CREAT | (at_byte ? 0 : O_TRUNC), 0644);
	if (fd < 0 || pwrite(fd, b, n, at_byte) != (ssize_t)n)
		perror(rel), exit(2);
	close(fd);
}
static void poke(const char *rel, long long where, unsigned char v) { put(rel, &v, 1, where); }

/* ---- what the packages hold ---- */

static void chunk(FILE *f, const char *type, const uint8_t *b, uint32_t n)
{
	uint8_t w[4] = { n >> 24, n >> 16, n >> 8, n };
	fwrite(w, 1, 4, f), fwrite(type, 1, 4, f), fwrite(b, 1, n, f);
	const uint32_t c = (uint32_t)crc32(crc32(0, (const uint8_t *)type, 4), b, n);
	w[0] = c >> 24, w[1] = c >> 16, w[2] = c >> 8, w[3] = c;
	fwrite(w, 1, 4, f);
}
/* a grey picture of that value */
static void png(const char *rel, unsigned side, uint8_t v)
{
	const size_t n = (size_t)side * (side + 1);
	uint8_t *const raw = malloc(n), *const z = malloc(n + 1000), ih[13] = { 0, 0, side >> 8, side, 0, 0, side >> 8, side, 8 };
	uLongf zn = n + 1000;
	for (size_t i = 0; i < n; i++)
		raw[i] = i % (side + 1) ? v : 0;
	compress(z, &zn, raw, n);
	FILE *const f = fopen(at(rel), "wb");
	fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
	chunk(f, "IHDR", ih, 13), chunk(f, "IDAT", z, (uint32_t)zn), chunk(f, "IEND", ih, 0);
	fclose(f), free(raw), free(z);
}
static void param(const char *rel, const char *id, const char *name)
{
	char b[1024];
	const int n = snprintf(b, sizeof b, "{\"titleId\":\"%s\",\"contentVersion\":\"01.004.000\",\"localizedParameters\":{\"defaultLanguage\":\"en-US\","
	                       "\"en-US\":{\"titleName\":\"%s\"}}}", id, name);
	put(rel, b, (size_t)n, 0);
}
/* made/<file>: a PS5 package with that name and id */
static bool make5(const char *file, const char *id, const char *name, const char *what)
{
	param("e5/param.json", id, name);
	return sh("%s/pkg-make 5 %s %s entries=%s %s", here, at("g"), at(file), at("e5"), what);
}
#define JA "\xe6\xb5\xb7"               /* one letter, three bytes */
static bool packages(void)
{
	char longname[600] = "";
	for (int i = 0; i < 120; i++)
		strcat(longname, JA);
	bool ok = sh("cd %s && mkdir -p made g/data none e5 e4 np wide && head -c 90000 /dev/urandom > g/eboot.bin && head -c 200000 /dev/urandom > g/data/blob && echo x > none/x", top);
	png("e5/icon0.png", 64, 200), png("e4/icon0.png", 64, 90), png("wide/icon0.png", PKG_ICON_DIM + 1, 50);
	put("np/pic0.png", "pic", 3, 0);
	param("wide/param.json", "PPSA00009", "Wide");
	ok = ok && make5("made/five.pkg", "PPSA00001", "delta", "") && make5("made/up.pkg", "PPSA00001", "Bravo", "update") &&
	     make5("made/add.pkg", "PPSA00001", "alpha", "add-on") && make5("made/odd.pkg", "PPSA00004", "Odd", "odd") &&
	     make5("made/pass.pkg", "PPSA00005", "Echo", "pass") && make5("made/long.pkg", "PPSA00006", longname, "") &&
	     make5("made/line.pkg", "PPSA00007", "Two\\nlines", "") && make5("made/badid.pkg", "../x", "Bad id", "") && make5("made/same.pkg", "PPSA00008", "delta", "");
	ok = ok && sh("%s/pkg-make sfo %s gd CUSA00001 'Charlie' 01.02 && %s/pkg-make 4 %s %s entries=%s", here, at("e4/param.sfo"), here, at("g"), at("made/four.pkg"), at("e4")) &&
	     sh("%s/pkg-make 5 %s %s entries=%s", here, at("none"), at("made/noeboot.pkg"), at("e5")) &&
	     sh("%s/pkg-make 5 %s %s entries=%s", here, at("g"), at("made/noparam.pkg"), at("np")) &&
	     sh("%s/pkg-make 5 %s %s entries=%s", here, at("g"), at("made/wide.pkg"), at("wide")) &&
	     sh("cd %s/made && cp five.pkg store.pkg && cp five.pkg blocks.pkg && head -c 200000 five.pkg > cut.pkg && cp cut.pkg game_0.pkg && "
	        "tail -c +$(($(od -A n -t u8 -j 88 -N 8 five.pkg) + 1)) five.pkg > alone.pkg && echo 'this is no package' > junk.pkg && "
	        "head -c 5000 /dev/zero > disk.exfat && cp five.pkg inside.exfat && cp junk.pkg junk.exfat", top);
	poke("made/store.pkg", 5, 0x80);
	poke("made/blocks.pkg", 1, 'L');
	put("made/disk.exfat", "EXFAT   ", 8, 3);
	return ok && sh("cd %s/made && cp disk.exfat named.pkg", top);
}

/* ---- the menu ---- */

static void mounts(void)
{
	char t[1024] = "21 1 0:20 / / rw - overlay overlay rw\n";
	for (int k = 0; k < SLOW_SSD; k++)
		if (mask >> k & 1u)
			snprintf(t + strlen(t), sizeof t - strlen(t), "%u 21 8:1 / %s/mnt/usb%d rw - exfat none rw\n", ids[k], top, k);
	put("mountinfo", t, strlen(t), 0);
	io.mounts_at = 0;               /* read at the next turn, not within a second */
}
static bool in_library(const void *ctx, const char *id) { return ctx && *(const char *const *)ctx && !strcmp(*(const char *const *)ctx, id); }
static const char *library;

static const struct pkg_view *turn(void)
{
	const uint64_t a = slow_now();
	slow_turn(&io, a);
	const struct pkg_view *const v = pkg_list_turn(&l, &io, a + skip);
	const uint64_t t = slow_now() - a;
	asked |= io.s[0].ask;
	longest = t > longest ? t : longest;
	usleep(500);
	return v;
}
/* turns until every row was looked at and no job runs; false: not within ms */
static bool settle(int ms)
{
	for (const uint64_t end = slow_now() + (uint64_t)ms * 1000000u; slow_now() < end;) {
		const struct pkg_view *const v = turn();
		if (v->known && !v->reading && !l.task.j)
			return true;
	}
	snprintf(why, sizeof why, "not ended within %d ms", ms);
	return false;
}
/* the folder read again, and what is new looked at */
static bool again(void)
{
	skip += PKG_EVERY_NS;
	turn();
	return settle(5000);
}
/* an empty root, USB 0 there, the list at its beginning; ctl: the rule left out */
static void begin(unsigned ctl)
{
	atomic_store(&stuck, false);
	pkg_list_stop(&l);
	for (int i = 0; l.task.j && atomic_load(&l.task.j->state) != SLOW_DONE && i < 5000; i++)
		usleep(1000);
	struct slow_job *const j = slow_take(&l.task);
	if (j)
		pkg_job_drop(j);
	pkg_ctl = ctl;
	pkg_list_free(&l);
	memset(&l, 0, sizeof l);
	library = NULL;
	l.cfg = (struct pkg_look_cfg){ .prog = check, .ms = 5000, .side = SIDE };
	l.installed = in_library, l.ctx = &library;
	sh("cd %s && rm -rf mnt data looks && mkdir -p mnt/usb0 mnt/usb1 data looks", top);
	for (int k = 0; k < SLOW_N; k++) {      /* a probe under way */
		for (int i = 0; io.s[k].probe.j && atomic_load(&io.s[k].probe.j->state) != SLOW_DONE && i < 5000; i++)
			usleep(1000);
		struct slow_job *const p = slow_take(&io.s[k].probe);
		if (p)
			slow_probe_drop(p);
	}
	if (io.fd > 0)
		close(io.fd);
	mask = 1, ids[0]++;
	mounts();
	slow_open(&io, top, NULL, at("mountinfo"), 0);
	skip = longest = 0;
	asked = false;
	atomic_store(&bad_open, 0), atomic_store(&bad_dir, 0), atomic_store(&bad_read, 0), atomic_store(&bad_stat, 0);
	atomic_store(&longer, 0), atomic_store(&swap, 0), atomic_store(&opens, 0);
	bad_file[0] = 0;
	atomic_store(&made_up, false);
	atomic_store(&usb1_slow, 0), atomic_store(&bad_usb0, 0);
}
static void give(const char *made, const char *as) { sh("cp -p %s/made/%s %s/%s", top, made, top, as); }
static unsigned looks(void)             /* since the last call */
{
	unsigned n = 0;
	DIR *const d = opendir(at("looks"));
	for (const struct dirent *e; (e = readdir(d));)
		if (e->d_name[0] != '.')
			n++, unlinkat(dirfd(d), e->d_name, 0);
	closedir(d);
	return n;
}
static const struct pkg_row *row(const char *file)
{
	static const struct pkg_row none = { .name = "(no such row)", .icon = -1, .state = 99 };
	for (unsigned i = 0; i < l.v.nrow; i++)
		if (!strcmp(l.v.row[i].file, file))
			return &l.v.row[i];
	return &none;
}
/* the rows' files in order, "a b c " */
static const char *order(void)
{
	static char b[4096];
	b[0] = 0;
	for (unsigned i = 0; i < l.v.nrow; i++)
		snprintf(b + strlen(b), sizeof b - strlen(b), "%s ", l.v.row[i].file);
	return b;
}
static bool is(const char *want)
{
	snprintf(why, sizeof why, "rows: %.300s", order());
	return !strcmp(order(), want);
}

/* ---- the tests ---- */

/* 1. Sources and files */
static bool t_files(void)
{
	sh("cd %s && mkdir -p data/pkg mnt/usb0/sub mnt/usb0/dir.pkg && mkfifo mnt/usb0/fifo.pkg", top);
	give("disk.exfat", "mnt/usb0/A.PKG"), give("disk.exfat", "mnt/usb0/b.pkg"), give("disk.exfat", "mnt/usb0/c.ExFat");
	give("disk.exfat", "mnt/usb0/note.txt"), give("disk.exfat", "mnt/usb0/pkg"), give("disk.exfat", "mnt/usb0/._b.pkg");
	give("disk.exfat", "mnt/usb0/sub/x.pkg"), give("disk.exfat", "data/pkg/in.pkg"), give("disk.exfat", "outside.pkg");
	sh("ln -s ../../outside.pkg %s", at("mnt/usb0/link.pkg"));
	if (!settle(3000) || !is("A.PKG b.pkg c.ExFat ") || l.v.nsource != 2 || l.v.at[0] != 0 || l.v.at[1] != PKG_CONSOLE)
		return false;
	pkg_list_show(&l, 1);
	return settle(3000) && l.v.source == 1 && is("in.pkg ");
}
/* the console's folder missing, empty, a link to elsewhere: no rows; and no more than PKG_ROWS */
static bool t_folder(void)
{
	mask = 0, mounts();
	bool ok = settle(2000) && l.v.nsource == 1 && !l.v.nrow;
	sh("cd %s && mkdir other && cp made/disk.exfat other/x.pkg && ln -s ../other data/pkg", top);
	ok = again() && ok && !l.v.nrow;
	snprintf(why, sizeof why, "a link followed: %s", order());
	sh("cd %s && rm data/pkg && rm -r other && mkdir data/pkg && for i in $(seq %u); do cp made/disk.exfat data/pkg/$i.exfat; done", top, PKG_ROWS);
	ok = ok && again() && again() && l.v.nrow == PKG_ROWS && !l.v.more;
	give("disk.exfat", "data/pkg/one-more.exfat");
	ok = ok && again() && l.v.nrow == PKG_ROWS && l.v.more;
	return ok;
}

/* a name of 765 bytes is taken whole, one of 766 is not taken */
static bool t_long(void)
{
	give("five.pkg", "mnt/usb0/longest.pkg"), give("disk.exfat", "mnt/usb0/a.pkg");
	const bool ok = settle(5000) && l.v.nrow == 2;
	const size_t n = strlen(l.v.row[1].file);
	const unsigned state = l.v.row[1].state;
	atomic_store(&longer, 1);
	const bool gone = again() && l.v.nrow == 1;
	snprintf(why, sizeof why, "%zu bytes, state %u; one more: left out %d", n, state, gone);
	return ok && n == LONG && state == PKG_ST_READY && gone;
}

/* 2. What each file is */
static const struct { const char *file; uint8_t platform, kind, state, reason; bool locked, icon; const char *name, *id; } want[] = {
#define P5 PKG_P_PS5
#define P4 PKG_P_PS4
	{ "five.pkg", P5, PKG_K_BASE, PKG_ST_READY, 0, false, true, "delta", "PPSA00001" },
	{ "four.pkg", P4, PKG_K_BASE, PKG_ST_READY, 0, false, true, "Charlie", "CUSA00001" },
	{ "up.pkg", P5, PKG_K_UPDATE, PKG_ST_REFUSED, PKG_R_UPDATE, false, true, "Bravo", "PPSA00001" },
	{ "add.pkg", P5, PKG_K_ADDON, PKG_ST_REFUSED, PKG_R_ADDON, false, true, "alpha", "PPSA00001" },
	{ "odd.pkg", P5, 0, PKG_ST_REFUSED, PKG_R_UNKNOWN, false, true, "Odd", "PPSA00004" },
	{ "store.pkg", P5, PKG_K_BASE, PKG_ST_REFUSED, PKG_R_STORE, true, true, "delta", "PPSA00001" },
	{ "pass.pkg", P5, PKG_K_BASE, PKG_ST_REFUSED, PKG_R_ENCRYPTED, true, true, "Echo", "PPSA00005" },
	{ "blocks.pkg", P5, PKG_K_UPDATE, PKG_ST_REFUSED, PKG_R_UPDATE, false, false, "blocks.pkg", "" },
	{ "cut.pkg", P5, 0, PKG_ST_REFUSED, PKG_R_DAMAGED, false, false, "cut.pkg", "" },
	{ "game_0.pkg", P5, 0, PKG_ST_REFUSED, PKG_R_SPLIT, false, false, "game_0.pkg", "" },
	{ "alone.pkg", P5, 0, PKG_ST_REFUSED, PKG_R_SPLIT, false, false, "alone.pkg", "" },
	{ "junk.pkg", 0, 0, PKG_ST_REFUSED, PKG_R_UNKNOWN, false, false, "junk.pkg", "" },
	{ "junk.exfat", 0, 0, PKG_ST_REFUSED, PKG_R_UNKNOWN, false, false, "junk.exfat", "" },
	{ "noeboot.pkg", P5, PKG_K_BASE, PKG_ST_REFUSED, PKG_R_NOT_A_TITLE, false, true, "delta", "PPSA00008" },
	{ "noparam.pkg", P5, PKG_K_BASE, PKG_ST_REFUSED, PKG_R_NOT_A_TITLE, false, false, "noparam.pkg", "" },
	{ "badid.pkg", P5, PKG_K_BASE, PKG_ST_REFUSED, PKG_R_NOT_A_TITLE, false, true, "Bad id", "" },
	{ "disk.exfat", 0, PKG_K_IMAGE, PKG_ST_READY, 0, false, false, "disk.exfat", "" },
	{ "named.pkg", 0, PKG_K_IMAGE, PKG_ST_READY, 0, false, false, "named.pkg", "" },
	{ "inside.exfat", P5, PKG_K_BASE, PKG_ST_READY, 0, false, true, "delta", "PPSA00001" },
};
enum { WANTS = sizeof want / sizeof *want };
static bool t_rows(void)
{
	bool ok = true;
	for (unsigned i = 0; i < WANTS; i++) {
		char to[300];
		snprintf(to, sizeof to, "mnt/usb0/%s", want[i].file);
		give(want[i].file, to);
	}
	if (!settle(20000))
		return false;
	for (unsigned i = 0; ok && i < WANTS; i++) {
		const struct pkg_row *const r = row(want[i].file);
		struct stat st;
		char p[300];
		snprintf(p, sizeof p, "mnt/usb0/%s", want[i].file);
		const uint8_t *const icon = pkg_list_icon(&l, r->icon);
		ok = r->platform == want[i].platform && r->kind == want[i].kind && r->state == want[i].state && r->reason == want[i].reason && r->locked == want[i].locked &&
		     !strcmp(r->name, want[i].name) && !strcmp(r->title_id, want[i].id) && !!icon == want[i].icon && !stat(at(p), &st) && r->size == (unsigned long long)st.st_size;
		if (ok && icon)
			ok = icon[0] == (r->platform == P4 ? 90 : 200) && icon[3] == 255 && icon[8 * 8 * 4 - 4] == icon[0];
		snprintf(why, sizeof why, "%s: platform %u kind %u state %u reason %s locked %d icon %d name '%s' id '%s'", want[i].file, r->platform, r->kind, r->state,
		         r->reason < PKG_REASONS ? pkg_reason_word[r->reason] : "?", r->locked, r->icon, r->name, r->title_id);
	}
	return ok && !strcmp(row("five.pkg")->version, "01.004.000") && !strcmp(row("four.pkg")->version, "01.02");
}
/* a name is cut between letters; control characters are not passed on; a picture too large is not opened */
static bool t_text(void)
{
	give("long.pkg", "mnt/usb0/long.pkg"), give("line.pkg", "mnt/usb0/line.pkg"), give("wide.pkg", "mnt/usb0/wide.pkg");
	const bool ok = settle(5000);
	const char *const n = row("long.pkg")->name;
	snprintf(why, sizeof why, "%zu bytes, '%s', wide's icon %d", strlen(n), row("line.pkg")->name, row("wide.pkg")->icon);
	return ok && strlen(n) == 126 && !strcmp(n + 123, JA) && !strcmp(row("line.pkg")->name, "Two?lines") && row("wide.pkg")->state == PKG_ST_READY && row("wide.pkg")->icon < 0;
}

/* 3. The order, and the focus on a file whose row moves, goes, and is another source's */
static bool t_order(void)
{
	struct pkg_focus f = { 0 };
	give("five.pkg", "mnt/usb0/ZZ.pkg"), give("same.pkg", "mnt/usb0/yy.pkg"), give("add.pkg", "mnt/usb0/xx.pkg"), give("up.pkg", "mnt/usb0/ww.pkg"), give("disk.exfat", "mnt/usb0/Cc.exfat");
	while (!turn()->known)
		;
	if (l.v.reading != 5 || !is("Cc.exfat ww.pkg xx.pkg yy.pkg ZZ.pkg ") || strcmp(l.v.row[4].name, "ZZ.pkg") || l.v.row[4].state != PKG_ST_READING)
		return false;
	pkg_focus_set(&f, &l.v, 2);             /* xx.pkg, "alpha": it goes to the top */
	bool on = true;
	for (int i = 0; i < 8000 && (l.v.reading || l.task.j); i++) {
		turn();
		on &= !strcmp(l.v.row[pkg_focus_turn(&f, &l.v)].file, "xx.pkg");
	}
	/* "delta" twice: by file, not as they were before */
	if (!is("xx.pkg ww.pkg Cc.exfat ZZ.pkg yy.pkg ") || !on || f.row != 0) {
		snprintf(why + strlen(why), sizeof why - strlen(why), "; the focus at %u, on its file all the time %d", f.row, on);
		return false;
	}
	pkg_focus_set(&f, &l.v, 4);
	unlink(at("mnt/usb0/yy.pkg"));
	if (!again() || pkg_focus_turn(&f, &l.v) != 3 || strcmp(f.file, "ZZ.pkg"))
		return false;
	mask = 0, mounts(), turn();
	return !pkg_focus_turn(&f, &l.v) && !f.file[0] && f.k == PKG_CONSOLE;
}

/* 4. Looked at once: not again when the folder changes, but when the file does */
static bool t_once(void)
{
	give("five.pkg", "mnt/usb0/a.pkg"), give("four.pkg", "mnt/usb0/b.pkg");
	bool ok = settle(5000);
	const unsigned first = looks();
	const int icon = row("a.pkg")->icon;
	give("up.pkg", "mnt/usb0/c.pkg");
	ok = again() && again() && ok;
	const unsigned more = looks();
	const bool kept = icon >= 0 && row("a.pkg")->icon == icon && pkg_list_icon(&l, icon);
	give("add.pkg", "mnt/usb0/a.pkg");
	ok = again() && again() && ok;
	const unsigned changed = looks();
	sh("touch -d '2001-01-01' %s", at("mnt/usb0/b.pkg"));
	ok = again() && again() && ok;
	const unsigned touched = looks();
	snprintf(why, sizeof why, "looks: 2 files %u, one more %u, one changed %u, one's time %u; the first's icon kept %d", first, more, changed, touched, kept);
	return ok && first == 2 && more == 1 && changed == 1 && touched == 1 && kept && row("a.pkg")->kind == PKG_K_ADDON && !pkg_list_icon(&l, icon);
}
/* a file that grows is not looked at until it stands still */
static bool t_growing(void)
{
	bool ok = settle(3000);
	give("cut.pkg", "mnt/usb0/a.pkg");
	for (int i = 0; i < 3; i++) {
		skip += PKG_EVERY_NS;
		for (int t = 0; t < 40; t++)
			turn();
		ok &= row("a.pkg")->state == PKG_ST_READING;
		put("mnt/usb0/a.pkg", "more", 4, 200000 + 4 * i);
	}
	give("five.pkg", "mnt/usb0/a.pkg");
	ok = again() && ok;
	const unsigned n = looks();
	snprintf(why, sizeof why, "reading while it grew %d, looks %u, then state %u", ok, n, row("a.pkg")->state);
	return ok && again() && n + looks() == 1 && row("a.pkg")->state == PKG_ST_READY;
}

/* it is another file by the time it is opened: not looked at, nor opened again, until the folder's next read */
static bool t_swapped(void)
{
	give("up.pkg", "swap.pkg"), give("five.pkg", "mnt/usb0/a.pkg");
	snprintf(swap_with, sizeof swap_with, "%s", at("swap.pkg"));
	atomic_store(&swap, 1);
	for (int i = 0; i < 400; i++)
		turn();
	const unsigned n = looks(), state = row("a.pkg")->state;
	const int o = atomic_load(&opens);
	snprintf(why, sizeof why, "looks %u, opened %d times, state %u", n, o, state);
	return !n && o == 1 && state == PKG_ST_READING && again() && again() && row("a.pkg")->kind == PKG_K_UPDATE && looks() == 1;
}
/* what cannot be opened: its row says so, once; looked at again once each time the page opens; the drive is tried */
static bool t_unread(void)
{
	give("five.pkg", "mnt/usb0/a.pkg"), give("four.pkg", "mnt/usb0/b.pkg");
	atomic_store(&bad_open, EIO);
	bool ok = settle(2000) && again() && row("a.pkg")->reason == PKG_R_IO && row("a.pkg")->io == EIO && row("b.pkg")->reason == PKG_R_IO && asked;
	const int first = atomic_load(&opens);
	pkg_list_stop(&l), pkg_list_show(&l, 0);
	ok = settle(2000) && again() && ok && row("a.pkg")->reason == PKG_R_IO;
	const int second = atomic_load(&opens);
	atomic_store(&bad_open, 0);
	ok = again() && ok && row("a.pkg")->reason == PKG_R_IO;
	pkg_list_stop(&l), pkg_list_show(&l, 0);
	ok = settle(3000) && ok && row("a.pkg")->state == PKG_ST_READY && !row("a.pkg")->reason && !row("a.pkg")->io;
	snprintf(why, sizeof why, "opened %d, %d, %d times; a.pkg: state %u io %d; the drive tried %d", first, second, atomic_load(&opens), row("a.pkg")->state, row("a.pkg")->io, asked);
	/* gone since the folder's read: no trouble of the drive */
	begin(0);
	give("five.pkg", "mnt/usb0/a.pkg");
	atomic_store(&bad_open, ENOENT);
	return ok && first == 2 && second == 4 && atomic_load(&opens) == 0 && settle(2000) && row("a.pkg")->io == ENOENT && !asked;
}
/* a drive in trouble keeps its rows, whichever call says it, is tried, and is not taken for an empty one */
static bool t_trouble(void)
{
	static const struct { const char *what; atomic_int *e; } how[] = { { "the folder's open", &bad_dir }, { "its reading", &bad_read }, { "a file's fstatat", &bad_stat } };
	for (unsigned i = 0; i < 3; i++) {
		begin(0);
		give("disk.exfat", "mnt/usb0/a.pkg");
		bool ok = settle(2000);
		atomic_store(how[i].e, EIO);
		ok = again() && ok && l.v.nrow == 1 && asked;
		snprintf(why, sizeof why, "%s: %u rows, the drive tried %d", how[i].what, l.v.nrow, asked);
		pkg_list_free(&l);
		for (int t = 0; t < 100; t++)
			skip += PKG_EVERY_NS, turn();
		if (!ok || l.v.known || !l.v.unread) {
			snprintf(why + strlen(why), sizeof why - strlen(why), ", known at the first read %d", l.v.known);
			return false;
		}
		atomic_store(how[i].e, 0);
		if (!again() || l.v.nrow != 1 || l.v.unread)
			return false;
	}
	return true;
}
/* one damaged file of a drive that reads: the others come and go as ever, and the drive is not tried. It is left out, or keeps
 * the row it had. When every file fails it is the drive */
static bool t_damaged(void)
{
	give("disk.exfat", "mnt/usb0/a.pkg"), give("disk.exfat", "mnt/usb0/bad.pkg"), give("disk.exfat", "mnt/usb0/c.pkg");
	snprintf(bad_file, sizeof bad_file, "bad.pkg");
	atomic_store(&bad_stat, EUCLEAN);
	if (!settle(2000) || !is("a.pkg c.pkg "))
		return false;
	unlink(at("mnt/usb0/a.pkg")), give("disk.exfat", "mnt/usb0/d.pkg");
	if (!again() || !again() || !is("c.pkg d.pkg ") || asked)
		return false;
	atomic_store(&bad_stat, 0);
	if (!again() || !again() || !is("bad.pkg c.pkg d.pkg ") || row("bad.pkg")->state != PKG_ST_READY)
		return false;
	atomic_store(&bad_stat, EIO);
	unlink(at("mnt/usb0/c.pkg"));
	if (!again() || !is("bad.pkg d.pkg ") || row("bad.pkg")->state != PKG_ST_READY || asked || l.v.unread)
		return false;
	unlink(at("mnt/usb0/d.pkg"));           /* the damaged one is all there is */
	const bool ok = again() && is("bad.pkg d.pkg ") && asked && l.v.unread;
	snprintf(why + strlen(why), sizeof why - strlen(why), "; the drive tried %d", asked);
	return ok;
}

/* the file being looked at, or "" */
static const char *looking(void)
{
	const struct pkg_job *const o = (const struct pkg_job *)l.task.j;
	return o && o->look ? o->f->file : "";
}
static bool wait_look(const char *file)
{
	for (const uint64_t end = slow_now() + 6000000000u; slow_now() < end && strcmp(looking(), file);)
		turn();
	return !strcmp(looking(), file);
}
/* its look is left behind */
static bool wait_lost(void)
{
	for (const uint64_t end = slow_now() + 3000000000u; slow_now() < end && !slow_silent(&io, 0);)
		turn();
	return slow_silent(&io, 0);
}
/* the threads left behind end */
static bool all_back(void)
{
	int n = 1;
	atomic_store(&stuck, false);
	for (int i = 0; i < 3000 && n; i++, usleep(1000))
		for (int g = n = 0; g < SLOW_GENS; g++)
			n += atomic_load(&io.set.left[0][g]) > 0;
	return !n;
}
static void short_limit(void) { io.limit = 1000000000u, io.again = 50000000u; }

/* a file whose look does not end in the drive's time: looked at once, then the others; once more each time the page opens, the last */
static bool t_endless(void)
{
	setenv("PKG_FAKE", "hang", 1);
	give("five.pkg", "mnt/usb0/bad.pkg"), give("four.pkg", "mnt/usb0/good.pkg"), give("disk.exfat", "mnt/usb0/z.pkg");
	l.cfg.ms = 9000;
	short_limit();
	bool ok = settle(6000) && row("bad.pkg")->state == PKG_ST_REFUSED && row("bad.pkg")->reason == PKG_R_IO && !row("bad.pkg")->io && row("good.pkg")->state == PKG_ST_READY &&
	          row("z.pkg")->state == PKG_ST_READY;
	const int first = atomic_load(&opens);
	pkg_list_stop(&l);
	ok = ok && wait_look("bad.pkg") && row("good.pkg")->icon >= 0;
	const int icon = row("good.pkg")->icon;
	ok = ok && settle(6000) && row("bad.pkg")->reason == PKG_R_IO;
	snprintf(why, sizeof why, "opened %d times, then %d; bad.pkg: state %u, good.pkg: state %u, its icon before the second try %d", first, atomic_load(&opens), row("bad.pkg")->state,
	         row("good.pkg")->state, icon);
	return all_back() && ok && first == 3 && atomic_load(&opens) == 5;
}
/* one stuck in the kernel: what it finds when it returns is not used; the page opened again, it comes after the rows not looked at yet */
static bool t_behind(void)
{
	bool ok = true;
	unsigned left = 0;
	for (int again_open = 0; ok && again_open < 2; again_open++) {
		begin(pkg_ctl);
		short_limit();
		give("five.pkg", "mnt/usb0/a.pkg"), give("disk.exfat", "mnt/usb0/b.pkg"), give("disk.exfat", "mnt/usb0/c.pkg");
		atomic_store(&stuck, true);
		ok = wait_lost();
		for (int i = 0; i < 100; i++)
			turn();
		ok = ok && row("a.pkg")->reason == PKG_R_IO && l.v.reading == 2 && atomic_load(&opens) == 1;
		if (again_open)
			pkg_list_stop(&l);
		ok = all_back() && ok;
		if (again_open) {
			ok = ok && wait_look("a.pkg");
			left = l.v.reading;
			ok = ok && left == 1 && settle(6000) && row("a.pkg")->state == PKG_ST_READY && atomic_load(&opens) == 4;
		} else {
			ok = ok && settle(6000) && row("a.pkg")->reason == PKG_R_IO && !strcmp(row("a.pkg")->name, "a.pkg") && row("b.pkg")->state == PKG_ST_READY && atomic_load(&opens) == 3;
		}
		snprintf(why, sizeof why, "the page opened again %d: a.pkg state %u reason %u, opened %d times, rows not looked at as it began again %u", again_open, row("a.pkg")->state,
		         row("a.pkg")->reason, atomic_load(&opens), left);
	}
	return ok;
}
/* a look for the icon alone that fails, or is left behind: the row stays, and the icon is tried again when the page opens, once */
static bool t_icon_lost(void)
{
	give("five.pkg", "mnt/usb0/a.pkg");
	bool ok = settle(5000) && row("a.pkg")->icon >= 0;
	atomic_store(&bad_open, EIO);
	pkg_list_stop(&l);
	ok = settle(3000) && again() && ok && row("a.pkg")->state == PKG_ST_READY && row("a.pkg")->icon < 0;
	const int failed = atomic_load(&opens);
	atomic_store(&bad_open, 0);
	pkg_list_stop(&l);
	ok = settle(5000) && ok;
	const int icon = row("a.pkg")->icon;
	short_limit();
	atomic_store(&stuck, true);
	pkg_list_stop(&l);
	const bool lost = wait_lost();
	ok = all_back() && lost && ok;
	for (const uint64_t end = slow_now() + 3000000000u; slow_now() < end && slow_silent(&io, 0);)
		turn();
	ok = again() && ok && row("a.pkg")->state == PKG_ST_READY && row("a.pkg")->icon < 0;
	const int behind = atomic_load(&opens);
	pkg_list_stop(&l);
	ok = settle(5000) && ok;
	snprintf(why, sizeof why, "right %d; opened %d times by the failed one, icon %d after it; left behind %d, %d times, icon %d after it", ok, failed, icon, lost, behind, row("a.pkg")->icon);
	return ok && failed == 2 && icon >= 0 && behind == 4 && row("a.pkg")->icon > icon;
}
/* a look that failed, or was left behind, and was not taken before the page closed: looked at again at that opening, once */
static bool t_ended(void)
{
	bool ok = true;
	for (int i = 0; ok && i < 4; i++) {     /* 0: it can be read by then; 1: it still cannot; 2: left behind; 3: as 0, the failed one gave an icon */
		begin(pkg_ctl);
		short_limit();
		give("five.pkg", "mnt/usb0/a.pkg");
		atomic_store(&bad_open, i < 2 ? EIO : 0);
		atomic_store(&stuck, i == 2);
		ok = wait_look("a.pkg");
		for (int t = 0; i != 2 && t < 5000 && atomic_load(&l.task.j->state) != SLOW_DONE; t++)
			usleep(1000);
		if (i == 3) {
			struct pkg_looked *const k = &((struct pkg_job *)l.task.j)->o;
			ok = ok && k->icon;
			k->reason = PKG_R_IO, k->io = EIO;
		}
		for (int t = 0; i == 2 && t < 2000 && !atomic_load(&opens); t++)
			usleep(1000);           /* stuck, not only started */
		pkg_list_stop(&l);
		for (int t = 0; i == 2 && t < 3000 && l.task.j; t++, usleep(1000))
			slow_turn(&io, slow_now());
		ok = all_back() && ok;
		if (i == 0)
			atomic_store(&bad_open, 0);
		ok = settle(6000) && again() && ok;
		snprintf(why, sizeof why, "case %d: opened %d times, state %u io %d", i, atomic_load(&opens), row("a.pkg")->state, row("a.pkg")->io);
		snprintf(why + strlen(why), sizeof why - strlen(why), ", %u icons held", icons());
		ok = ok && atomic_load(&opens) == 2 && row("a.pkg")->state == (i == 1 ? PKG_ST_REFUSED : PKG_ST_READY) && icons() == (i != 1);
	}
	return ok;
}
/* the icons of the shown source alone; back again, they are made again and the rows stay as they were */
static bool t_icons(void)
{
	give("five.pkg", "mnt/usb0/a.pkg"), give("four.pkg", "mnt/usb0/b.pkg"), give("up.pkg", "mnt/usb1/c.pkg");
	mask = 3, ids[1]++, mounts();
	bool ok = settle(5000) && icons() == 2;
	const int icon = row("a.pkg")->icon;
	pkg_list_show(&l, 1);
	const unsigned left = icons();
	ok = settle(5000) && ok && icons() == 1 && row("c.pkg")->icon >= 0 && !pkg_list_icon(&l, icon);
	looks();
	pkg_list_show(&l, 0), turn();
	ok = ok && l.v.nrow == 2 && !l.v.reading && row("a.pkg")->state == PKG_ST_READY && row("a.pkg")->icon < 0;
	ok = settle(5000) && ok && icons() == 2 && row("a.pkg")->icon > icon && pkg_list_icon(&l, row("a.pkg")->icon) && !strcmp(row("a.pkg")->name, "delta");
	const unsigned n = looks();
	pkg_list_stop(&l);
	const unsigned closed = icons();
	ok = settle(5000) && ok && icons() == 2;
	/* the job under way ends with an icon after its source is no longer the shown one */
	give("pass.pkg", "mnt/usb0/d.pkg");
	skip += PKG_EVERY_NS;
	for (int i = 0; i < 2000 && row("d.pkg")->state == 99; i++)
		turn();
	skip += PKG_EVERY_NS;
	for (int i = 0; i < 2000 && !(l.task.j && ((struct pkg_job *)l.task.j)->look); i++)
		turn();
	for (int i = 0; i < 2000 && l.task.j && atomic_load(&l.task.j->state) != SLOW_DONE; i++)
		usleep(1000);
	const unsigned made = icons();
	pkg_list_show(&l, 1), turn();
	const unsigned late = icons();
	ok = settle(5000) && ok;
	pkg_list_show(&l, 0);
	ok = settle(5000) && ok && row("d.pkg")->icon >= 0;
	l.cfg.side = PKG_ICON_SIDE + 1, turn();
	snprintf(why, sizeof why, "right %d; left by the source %u, looks for them again %u, by the page closed %u, by a late job %u (of %u), side %u", ok, left, n, closed, late, made, l.cfg.side);
	return ok && !left && n == 2 && !closed && made == 3 && !late && l.cfg.side == PKG_ICON_SIDE;
}

/* 5. A drive goes: its source and rows in that turn. Another comes in its place: nothing found on the first is used */
static bool t_drive(void)
{
	give("five.pkg", "mnt/usb1/b.pkg"), give("disk.exfat", "mnt/usb0/a.pkg");
	mask = 3, ids[1]++, mounts();
	bool ok = settle(5000) && l.v.nsource == 3 && is("a.pkg ");
	pkg_list_show(&l, 1);
	ok = settle(5000) && ok && is("b.pkg ");
	const int icon = row("b.pkg")->icon;
	mask = 1, mounts(), turn();
	ok = ok && l.v.nsource == 2 && !l.v.source && is("a.pkg ") && !pkg_list_icon(&l, icon);
	if (!ok)
		return false;
	/* a read of the folder ends just before the drive is another */
	skip += PKG_EVERY_NS;
	turn();
	for (int i = 0; i < 2000 && l.task.j && atomic_load(&l.task.j->state) != SLOW_DONE; i++)
		usleep(1000);
	sh("rm %s", at("mnt/usb0/a.pkg"));
	ids[0]++, mounts(), turn();
	snprintf(why, sizeof why, "another drive in its place: %u rows of the first", l.v.nrow);
	return !l.v.nrow && !l.v.known && settle(3000) && !l.v.nrow;
}
/* a drive that does not answer: its rows stay, nothing is started there */
static bool t_silent(void)
{
	give("disk.exfat", "mnt/usb0/a.pkg");
	bool ok = settle(3000);
	atomic_store(&io.set.silent, 1u);
	skip += PKG_EVERY_NS;
	const struct pkg_view *const v = pkg_list_turn(&l, &io, slow_now() + skip);
	ok = ok && v->nrow == 1 && !l.task.j;
	atomic_store(&io.set.silent, 0u);
	snprintf(why, sizeof why, "%u rows, a job started %d", v->nrow, l.task.j != NULL);
	return ok;
}

/* 6. A checker that hangs: its time, then its row alone; the menu's turns are short; the page closed: it ends at once */
static bool no_child(int ms)
{
	siginfo_t si;
	for (; ms > 0 && !(waitid(P_ALL, 0, &si, WEXITED | WNOHANG | WNOWAIT) < 0 && errno == ECHILD); ms--)
		usleep(1000);
	return ms > 0;
}
static bool hangs(const char *how)
{
	setenv("PKG_FAKE", how, 1);
	give("five.pkg", "mnt/usb0/bad.pkg"), give("four.pkg", "mnt/usb0/good.pkg");
	l.cfg.ms = 400;
	const bool ok = settle(3000);
	const struct pkg_row *const r = row("bad.pkg");
	snprintf(why, sizeof why, "%s: ended %d, reason %s, the other's state %u, longest turn %.1f ms", how, ok, r->reason < PKG_REASONS ? pkg_reason_word[r->reason] : "?",
	         row("good.pkg")->state, (double)longest / 1e6);
	return ok && r->state == PKG_ST_REFUSED && r->reason == PKG_R_IO && !strcmp(r->name, "bad.pkg") && !r->title_id[0] && r->icon < 0 && row("good.pkg")->state == PKG_ST_READY &&
	       longest < 100000000u && !slow_silent(&io, 0) && no_child(200);
}
static bool t_hang(void) { return hangs("hang"); }
static bool t_stall(void) { return hangs("stall"); }
static bool t_stop(void)
{
	setenv("PKG_FAKE", "hang", 1);
	give("five.pkg", "mnt/usb0/bad.pkg");
	l.cfg.ms = 9000;
	for (int i = 0; i < 1000; i++)          /* until it hangs */
		turn();
	const bool on = l.task.j && !no_child(1);
	if (!(pkg_ctl & PKG_CTL_NO_LIMIT))
		pkg_list_stop(&l);
	const bool off = no_child(500);
	snprintf(why, sizeof why, "it ran %d, gone after the page's end %d", on, off);
	setenv("PKG_FAKE", "plain", 1);
	return on && off && settle(3000) && row("bad.pkg")->state == PKG_ST_READY;      /* the page again */
}
/* another source shown: the old one's checker is not waited for */
static bool t_other(void)
{
	setenv("PKG_FAKE", "hang", 1);
	give("five.pkg", "mnt/usb0/bad.pkg"), sh("mkdir %s", at("data/pkg")), give("disk.exfat", "data/pkg/a.exfat");
	l.cfg.ms = 9000;
	for (int i = 0; i < 1000; i++)          /* until it hangs */
		turn();
	const bool on = l.task.j && !no_child(1);
	pkg_list_show(&l, 1), turn();
	const bool waits = l.v.source == 1 && !l.v.known;
	const bool ok = settle(1500);
	snprintf(why, sizeof why, "it ran %d, the other not known yet %d, then read %d", on, waits, ok);
	return on && waits && ok && is("a.exfat ") && no_child(200);
}
/* a param.json over the room: not read, so no id and no name */
static bool t_large(void)
{
	setenv("PKG_FAKE", "large", 1);
	give("five.pkg", "mnt/usb0/bad.pkg");
	const bool ok = settle(5000);
	const struct pkg_row *const r = row("bad.pkg");
	snprintf(why, sizeof why, "state %u reason %u name '%s'", r->state, r->reason, r->name);
	return ok && r->reason == PKG_R_NOT_A_TITLE && !strcmp(r->name, "bad.pkg") && !r->io;
}
/* the drive fails under pkg-check */
static bool t_sick(void)
{
	setenv("PKG_FAKE", "sick", 1);
	give("five.pkg", "mnt/usb0/bad.pkg");
	const bool ok = settle(5000);
	const struct pkg_row *const r = row("bad.pkg");
	snprintf(why, sizeof why, "reason %u io %d, the drive tried %d", r->reason, r->io, asked);
	return ok && r->reason == PKG_R_IO && r->io == EIO && asked;
}

/* a line of /proc/<p>/<file> that begins with key, or "" */
static const char *proc(pid_t p, const char *file, const char *key)
{
	static char b[200];
	char f[64];
	snprintf(f, sizeof f, "/proc/%d/%s", p, file);
	FILE *const s = fopen(f, "r");
	for (b[0] = 0; s && fgets(b, sizeof b, s) && strncmp(b, key, strlen(key)); b[0] = 0)
		;
	if (s)
		fclose(s);
	return b;
}
/* prog, started by a process of its own, waits for its passcode; it is stopped, so that the end of its socket does not end it, and that
 * process killed: is it gone? In that process's group: a stopped one alone in its own gets a SIGHUP then, whatever it asked for */
static bool orphan(const char *prog, const char *user)
{
	int say[2];
	pid_t c = 0;
	if (pipe2(say, O_CLOEXEC))
		return false;
	const pid_t p = fork();
	if (!p) {
		const int pk = open(at("made/five.pkg"), O_RDONLY | O_CLOEXEC), room = memfd_create("room", MFD_CLOEXEC);
		int s[2];
		if (pk < 0 || room < 0 || ftruncate(room, PKGC_ROOM) || socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, s) || (c = fork()) < 0)
			_exit(1);
		if (!c) {
			const int from[] = { s[1], s[1], pk, room }, to[] = { 0, 1, 3, 4 };
			int high[4];
			for (int i = 0; i < 4; i++)
				high[i] = fcntl(from[i], F_DUPFD_CLOEXEC, 20);
			for (int i = 0; i < 4; i++)
				dup2(high[i], to[i]);
			execl(prog, prog, "--list", "five.pkg", (char *)NULL);
			_exit(127);
		}
		if (write(say[1], &c, sizeof c) != sizeof c)
			_exit(1);
		for (;;)
			pause();
	}
	close(say[1]);
	const bool told = read(say[0], &c, sizeof c) == sizeof c;
	close(say[0]);
	bool on = false;
	for (int i = 0; told && !on && i < 3000; i++, usleep(1000))
		on = strstr(proc(c, "status", "Uid:"), user) && strstr(proc(c, "status", "State:"), "S") && strstr(proc(c, "stat", ""), prog[0] == '.' ? "pkg-check" : "");
	usleep(20000);                          /* asleep in read, its rights given up */
	if (on)
		kill(c, SIGSTOP);
	for (int i = 0; on && i < 1000 && !strchr(proc(c, "status", "State:"), 'T'); i++)
		usleep(1000);
	kill(p, SIGKILL), waitpid(p, NULL, 0);
	bool gone = false;                      /* it is this one's child now (PR_SET_CHILD_SUBREAPER) */
	for (int i = 0; told && !gone && i < 500; i++, usleep(1000))
		gone = waitpid(c, NULL, WNOHANG) == c;
	if (told && !gone)
		kill(c, SIGKILL), waitpid(c, NULL, 0);
	snprintf(why, sizeof why, "%s: it ran as %s %d, gone with its parent %d", prog, user, on, gone);
	return on && gone;
}
/* the launcher killed: a checker that is stopped, its user changed, ends too. The control is one that does not ask for it */
static bool t_orphan(void)
{
	if (geteuid()) {
		printf("         not judged: not root, so pkg-check keeps its user\n");
		return true;
	}
	setenv("PKG_FAKE", "plain", 1);
	return !orphan("./pkg-check-fake", "\t0\t") && strstr(why, "\t0\t 1, gone with its parent 0") && orphan("../system/pkg-check", "\t990\t990\t990\t990");
}
/* its CPU time has an end of its own */
static bool t_cpu(void)
{
	setenv("PKG_FAKE", "hang", 1);
	give("five.pkg", "mnt/usb0/bad.pkg");
	l.cfg.ms = 1000;
	char want[64];
	unsigned soft = 0, hard = 0;
	for (int i = 0; i < 1000 && !hard; i++) {
		turn();
		DIR *const d = opendir("/proc");
		for (const struct dirent *e; (e = readdir(d));) {
			const pid_t p = atoi(e->d_name);
			snprintf(want, sizeof want, "PPid:\t%d\n", getpid());
			if (p > 0 && !strcmp(proc(p, "status", "PPid:"), want) && strstr(proc(p, "cmdline", ""), "pkg-check-fake"))
				sscanf(proc(p, "limits", "Max cpu time"), "Max cpu time %u %u", &soft, &hard);
		}
		closedir(d);
	}
	snprintf(why, sizeof why, "%u and %u s", soft, hard);
	return soft == PKG_LOOK_CPU && hard == PKG_LOOK_CPU && settle(3000);
}
/* lies: that row is refused, the next one is not */
static bool t_lies(void)
{
	static const char *const how[] = { "dies", "kind", "word", "other", "both", "many", "plain" };
	for (unsigned i = 0; i < 7; i++) {
		begin(0);
		setenv("PKG_FAKE", how[i], 1);
		give("five.pkg", "mnt/usb0/bad.pkg"), give("disk.exfat", "mnt/usb0/good.pkg");
		const bool ok = settle(5000);
		const struct pkg_row *const r = row("bad.pkg");
		const bool lie = r->state == PKG_ST_REFUSED && r->reason == PKG_R_IO && !r->locked, plain = r->state == PKG_ST_READY && !strcmp(r->name, "A lie") && r->icon < 0;
		snprintf(why, sizeof why, "%s: state %u reason %u name '%s'", how[i], r->state, r->reason, r->name);
		if (!ok || row("good.pkg")->state != PKG_ST_READY || (i == 6 ? !plain : !lie))
			return false;
	}
	return true;
}

/* 7. Installed: a base title whose id the library has, with no file opened again */
static bool t_installed(void)
{
	give("five.pkg", "mnt/usb0/a.pkg"), give("four.pkg", "mnt/usb0/b.pkg"), give("up.pkg", "mnt/usb0/c.pkg"), give("disk.exfat", "mnt/usb0/d.exfat"), give("store.pkg", "mnt/usb0/e.pkg");
	bool ok = settle(5000) && row("a.pkg")->state == PKG_ST_READY;
	looks();
	library = "PPSA00001", turn();
	ok = ok && row("a.pkg")->state == PKG_ST_INSTALLED && !row("a.pkg")->reason && row("b.pkg")->state == PKG_ST_READY && row("d.exfat")->state == PKG_ST_READY;
	const unsigned up = row("c.pkg")->state, store = row("e.pkg")->state;
	library = "CUSA00001", turn();
	ok = ok && row("a.pkg")->state == PKG_ST_READY && row("b.pkg")->state == PKG_ST_INSTALLED;
	snprintf(why, sizeof why, "right %d; an update of an installed title: state %u, a store package %u; looks %u", ok, up, store, looks());
	return ok && up == PKG_ST_REFUSED && store == PKG_ST_REFUSED && !looks();
}

/* which file a row is: its folder's mount, its inode but where they are made up, its size and its time. Another of the same size and time,
 * told by its inode, is looked at again */
static bool t_was(void)
{
	struct stat st;
	give("five.pkg", "mnt/usb0/a.pkg");
	bool ok = settle(5000) && !stat(at("mnt/usb0/a.pkg"), &st);
	const struct pkg_was w = row("a.pkg")->was;
	snprintf(why, sizeof why, "mount %llu, inode %llu, %llu bytes, time %lld.%lld", (unsigned long long)w.mnt, (unsigned long long)w.ino, w.st.size, w.st.s, w.st.ns);
	ok = ok && w.mnt && w.mnt == copy_mount_of(at("mnt/usb0")) && w.ino == st.st_ino && pkg_same(w.st, pkg_stamp_of(&st));
	looks();
	sh("cd %s && cp -p a.pkg b && mv b a.pkg", at("mnt/usb0"));
	ok = ok && again() && again() && !stat(at("mnt/usb0/a.pkg"), &st);
	const unsigned n = looks();
	snprintf(why + strlen(why), sizeof why - strlen(why), "; another: inode %llu, %u looks", (unsigned long long)row("a.pkg")->was.ino, n);
	ok = ok && st.st_ino != w.ino && row("a.pkg")->was.ino == st.st_ino && n == 1;
	atomic_store(&made_up, true);
	return ok && again() && again() && row("a.pkg")->was.mnt == w.mnt && !row("a.pkg")->was.ino;
}
/* a file being deleted is not opened; a look at it that goes is told; after it the folder is read at once */
static bool t_leave(void)
{
	give("five.pkg", "mnt/usb0/a.pkg"), give("four.pkg", "mnt/usb0/b.pkg");
	pkg_list_leave(&l, 0, "a.pkg");
	for (int i = 0; i < 600; i++)
		turn();
	bool ok = l.v.nrow == 2 && row("a.pkg")->state == PKG_ST_READING && row("b.pkg")->state == PKG_ST_READY && !pkg_list_reads(&l, 0, "a.pkg");
	snprintf(why, sizeof why, "a.pkg's state %u, b.pkg's %u", row("a.pkg")->state, row("b.pkg")->state);
	atomic_store(&stuck, true);
	pkg_list_leave(&l, 0, NULL);
	const bool now = !l.s[0].at;
	for (int i = 0; i < 2000 && !pkg_list_reads(&l, 0, "a.pkg"); i++)
		turn();
	const bool reads = pkg_list_reads(&l, 0, "a.pkg"), other = pkg_list_reads(&l, 0, "b.pkg") || pkg_list_reads(&l, 1, "a.pkg");
	atomic_store(&stuck, false);
	return ok && now && reads && !other && settle(5000) && !pkg_list_reads(&l, 0, "a.pkg") && row("a.pkg")->state == PKG_ST_READY;
}

/* the other sources' folders are counted, once for each time the page opens, and nothing in them is looked at */
static bool counted(unsigned usb1, unsigned console)
{
	for (int i = 0; i < 400; i++)
		turn();
	const struct pkg_count *const c = l.v.count;
	snprintf(why, sizeof why, "USB 1: known %d, %u; the console: known %d, %u; shown: %u; USB 1 read %d times", c[1].known, c[1].n, c[2].known, c[2].n, c[0].n, atomic_load(&usb1_reads));
	return l.v.nsource == 3 && c[0].known && c[0].n == l.v.nrow && c[1].known && c[1].n == usb1 && c[2].known && c[2].n == console;
}
/* and with the page closed, once a drive is there; the page then opens as ever */
static bool t_count_closed(void)
{
	give("five.pkg", "mnt/usb0/a.pkg"), give("junk.pkg", "mnt/usb1/b.pkg"), give("four.pkg", "mnt/usb1/c.pkg");
	looks(), atomic_store(&usb1_reads, 0);
	const struct pkg_view *v = NULL;
	bool both = false;
	for (int i = 0; i < 900; i++) {
		if (i == 300)                   /* plugged in */
			mask = 3, ids[1]++, mounts();
		if (i == 600)
			both = v->nsource == 3 && v->count[1].known && v->count[1].n == 2 && v->count[0].known && v->count[0].n == 1;
		slow_turn(&io, slow_now());
		v = pkg_list_closed_turn(&l, &io);
		usleep(500);
	}
	const unsigned n = looks();
	snprintf(why, sizeof why, "USB 0: %d, %u; USB 1: %d, %u, read %d times; %u looked at", v->count[0].known, v->count[0].n, v->count[1].known, v->count[1].n, atomic_load(&usb1_reads), n);
	return both && v->count[1].known && v->count[1].n == 2 && atomic_load(&usb1_reads) == 1 && !n && settle(5000) && is("a.pkg ") && looks() == 1;
}
/* a shown source that cannot be read does not stop the others' count, however slow */
static bool t_count_beside(void)
{
	give("four.pkg", "mnt/usb1/c.pkg");
	mask = 3, ids[1]++, mounts();
	atomic_store(&bad_usb0, EIO), atomic_store(&usb1_slow, 60), atomic_store(&usb1_reads, 0);
	for (int i = 0; i < 1500; i++)
		turn();
	snprintf(why, sizeof why, "USB 1: known %d, read %d times; the shown one known %d", l.v.count[1].known, atomic_load(&usb1_reads), l.v.known);
	return !l.v.known && l.v.unread && l.v.count[1].known && l.v.count[1].n == 1 && atomic_load(&usb1_reads) == 1;
}
/* one that failed is made again, not at once; and an icon that came as the page closed is not kept */
static bool t_count_again(void)
{
	give("four.pkg", "mnt/usb1/c.pkg"), give("five.pkg", "mnt/usb0/a.pkg");
	mask = 3, ids[1]++, mounts();
	atomic_store(&bad_dir, EIO), atomic_store(&usb1_reads, 0);
	for (int i = 0; i < 600; i++)
		slow_turn(&io, slow_now()), pkg_list_closed_turn(&l, &io), usleep(500);
	const int reads = atomic_load(&usb1_reads);
	const bool none = !l.v.count[1].known;
	atomic_store(&bad_dir, 0);
	l.s[0].tried -= PKG_COUNT_NS, l.s[1].tried -= PKG_COUNT_NS;
	for (int i = 0; i < 600; i++)
		slow_turn(&io, slow_now()), pkg_list_closed_turn(&l, &io), usleep(500);
	snprintf(why, sizeof why, "failed: known %d, read %d times; then known %d", !none, reads, l.v.count[1].known);
	if (!none || reads != 1 || !l.v.count[1].known)
		return false;
	for (int i = 0; i < 4000 && !(l.task.j && !strcmp(l.under, "a.pkg")); i++)
		turn();
	for (int i = 0; i < 4000 && l.task.j && atomic_load(&l.task.j->state) != SLOW_DONE; i++)
		usleep(500);
	const bool look = l.task.j && !strcmp(l.under, "a.pkg");
	pkg_list_stop(&l);
	pkg_list_closed_turn(&l, &io);
	snprintf(why, sizeof why, "looked at %d, its icon kept %d", look, l.s[0].n && l.s[0].e[0].icon);
	return look && l.s[0].n == 1 && l.s[0].e[0].looked && !l.s[0].e[0].icon;
}
static bool t_count(void)
{
	give("five.pkg", "mnt/usb0/a.pkg"), give("junk.pkg", "mnt/usb1/b.pkg"), give("four.pkg", "mnt/usb1/c.pkg"), sh("touch %s", at("mnt/usb1/no.txt"));
	mask = 3, ids[1]++, mounts();
	looks(), atomic_store(&usb1_reads, 0);
	if (!counted(2, 0) || atomic_load(&usb1_reads) != 1)
		return false;
	const unsigned n = looks();
	if (n != 1)
		return snprintf(why, sizeof why, "%u files looked at, not 1", n), false;
	pkg_list_stop(&l);
	give("four.pkg", "mnt/usb1/d.pkg");
	if (!counted(3, 0) || atomic_load(&usb1_reads) != 2)
		return false;
	pkg_list_stop(&l);
	atomic_store(&bad_dir, EIO);
	for (int i = 0; i < 400; i++)
		turn();
	const bool none = !l.v.count[1].known;
	atomic_store(&bad_dir, 0);
	looks(), pkg_list_stop(&l), pkg_list_show(&l, 1);       /* shown: its rows, each looked at */
	snprintf(why, sizeof why, "a folder that could not be read: known %d", !none);
	if (!none || !settle(5000))
		return false;
	const unsigned all = looks();
	snprintf(why, sizeof why, "shown: %u rows, counted %d, %u looked at", l.v.nrow, l.v.count[1].known, all);
	return l.v.nrow == 3 && l.v.count[1].known && l.v.count[1].n == 3 && all == 3;
}

static const struct { const char *what; bool (*f)(void); unsigned ctl[4]; } tests[] = {
	{ "the packages of a source, and no other file", t_files, { PKG_CTL_LINKS, PKG_CTL_CASE } },
	{ "the console's folder: missing, a link, full", t_folder, { PKG_CTL_LINKS } },
	{ "the longest name a drive gives (control inside: one byte more)", t_long, { 0 } },
	{ "each kind of file: its row", t_rows, { PKG_CTL_LOCK, PKG_CTL_NAMELESS, PKG_CTL_EXT, PKG_CTL_TITLE } },
	{ "a long name, a control character, a large picture", t_text, { PKG_CTL_CUT, PKG_CTL_TRUST } },
	{ "the order, and the focus follows its file", t_order, { PKG_CTL_ORDER, PKG_CTL_FOCUS } },
	{ "a file is looked at once, and again when it changes", t_once, { PKG_CTL_AGAIN } },
	{ "a file being copied waits", t_growing, { PKG_CTL_GROWING } },
	{ "a file that is another when it is opened", t_swapped, { 0 } },
	{ "a file that cannot be opened (control inside: one gone)", t_unread, { 0 } },
	{ "a drive in trouble keeps its rows", t_trouble, { 0 } },
	{ "one damaged file is not the drive", t_damaged, { PKG_CTL_BAD } },
	{ "a look that does not end in the drive's time", t_endless, { PKG_CTL_STALL, PKG_CTL_FIRST } },
	{ "a look stuck in the kernel: the other rows, and nothing late", t_behind, { PKG_CTL_STALL, PKG_CTL_FIRST } },
	{ "an icon that could not be read again", t_icon_lost, { PKG_CTL_ICON } },
	{ "a look that failed as the page closed", t_ended, { PKG_CTL_ENDED } },
	{ "the icons: the shown source's alone", t_icons, { 0 } },
	{ "a drive pulled, and another in its place", t_drive, { PKG_CTL_LATE } },
	{ "a drive that does not answer", t_silent, { PKG_CTL_SILENT } },
	{ "a checker that hangs costs its row", t_hang, { PKG_CTL_NO_LIMIT } },
	{ "one that hangs later: the same", t_stall, { PKG_CTL_NO_LIMIT } },
	{ "the page closed: its checker ends", t_stop, { PKG_CTL_NO_LIMIT } },
	{ "another source: the old one's checker ends", t_other, { 0 } },
	{ "a param.json too large", t_large, { 0 } },
	{ "a drive that fails under pkg-check", t_sick, { 0 } },
	{ "a stopped checker ends with the launcher (control inside: one that does not ask)", t_orphan, { 0 } },
	{ "a checker's CPU time has an end", t_cpu, { 0 } },
	{ "a checker that lies costs its row (control inside: one that does not)", t_lies, { 0 } },
	{ "installed: a base title of the library", t_installed, { PKG_CTL_INSTALLED } },
	{ "the packages of the sources not shown", t_count, { PKG_CTL_COUNT, PKG_CTL_RECOUNT } },
	{ "counted with the page closed", t_count_closed, { PKG_CTL_COUNT, PKG_CTL_RECOUNT } },
	{ "counted beside a shown source that cannot be read", t_count_beside, { PKG_CTL_RESTART } },
	{ "a count that failed", t_count_again, { PKG_CTL_ONCE } },
	{ "which file a row is", t_was, { PKG_CTL_INODE } },
	{ "a file being deleted is left alone", t_leave, { PKG_CTL_LEAVE } },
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
/* what the test held is given back, but for the threads left behind a while */
static bool clean(const char *what, unsigned fds)
{
	begin(0);
	unsigned n = 0, i = 0;
	for (int t = 0; t < 1000 && ((n = descriptors()) != fds || (i = icons())); t++)
		usleep(1000);
	if (n == fds && !i)
		return true;
	printf("[FAIL]  %s: %d descriptors and %u icons left\n", what, (int)(n - fds), i);
	return false;
}

int main(int argc, char **argv)
{
	unsigned fails = 0, controls = 0;
	setvbuf(stdout, NULL, _IOLBF, 0);
	snprintf(top, sizeof top, "/tmp/pkg-list-XXXXXX");
	if (!getcwd(here, sizeof here) || !mkdtemp(top))
		return 2;
	snprintf(check, sizeof check, "%s/check", top);
	/* the mark is an empty file: it may write to none (RLIMIT_FSIZE) */
	if (!sh("printf '#!/bin/sh\\n: > %s/looks/$$\\n[ \"$2\" != bad.pkg ] || exec \"%s/pkg-check-fake\" \"$@\"\\nexec \"%s/../system/pkg-check\" \"$@\"\\n' > %s && chmod 0755 %s", top, here, here, check, check) ||
	    !packages())
		return 2;
	prctl(PR_SET_CHILD_SUBREAPER, 1);
	begin(0);
	unsigned fds = descriptors();
	for (unsigned i = 0; i < sizeof tests / sizeof *tests; i++) {
		if (argc > 1 && !strstr(tests[i].what, argv[1]))
			continue;
		why[0] = 0;
		begin(0);
		const bool ok = tests[i].f();
		printf("%s %s%s%s\n", ok ? "[ok]   " : "[FAIL] ", tests[i].what, ok ? "" : ": ", ok ? "" : why);
		fails += !ok;
		fails += !clean(tests[i].what, fds), fds = descriptors();
		for (unsigned c = 0; c < 4 && tests[i].ctl[c]; c++, controls++) {
			why[0] = 0;
			begin(tests[i].ctl[c]);
			const bool blind = tests[i].f();
			printf("%s control %#x: %s\n", blind ? "[FAIL] " : "[ok]   ", tests[i].ctl[c], blind ? "NOT SEEN" : why);
			fails += blind;
			fails += !clean("the control", fds), fds = descriptors();
		}
	}
	begin(0);
	pkg_list_free(&l);
	sh("rm -rf %s", top);
	printf("pkg_list_test: %zu tests, %u controls, %u failure(s)\n", sizeof tests / sizeof *tests, controls, fails);
	return fails != 0;
}
