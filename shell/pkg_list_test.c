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
 * that does not lie: its package is ready. From shell/, after make pkg-make pkg-check-fake ../system/pkg-check.
 */
#define _GNU_SOURCE
#define PKG_LIST_CONTROLS
#include "launcher/pkg_list.h"

static char top[64], here[PATH_MAX], why[400], check[128];
static struct slow_io io;
static struct pkg_list l;
static uint64_t skip, longest;          /* added to the list's clock; the longest turn */
static unsigned ids[SLOW_N], mask;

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
	pkg_ctl = ctl;
	pkg_list_stop(&l);
	for (int i = 0; l.task.j && i < 4000; i++)
		turn();
	pkg_list_free(&l);
	memset(&l, 0, sizeof l);
	library = NULL;
	l.cfg = (struct pkg_look_cfg){ .prog = check, .ms = 5000, .side = 8 };
	l.installed = in_library, l.ctx = &library;
	sh("cd %s && rm -rf mnt data looks && mkdir -p mnt/usb0 mnt/usb1 data looks", top);
	if (io.fd > 0)
		close(io.fd);
	mask = 1, ids[0]++;
	mounts();
	slow_open(&io, top, NULL, at("mountinfo"), 0);
	skip = longest = 0;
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
	give("five.pkg", "mnt/usb0/zz.pkg"), give("same.pkg", "mnt/usb0/yy.pkg"), give("add.pkg", "mnt/usb0/xx.pkg"), give("up.pkg", "mnt/usb0/ww.pkg"), give("disk.exfat", "mnt/usb0/Cc.exfat");
	while (!turn()->known)
		;
	if (l.v.reading != 5 || !is("Cc.exfat ww.pkg xx.pkg yy.pkg zz.pkg ") || strcmp(l.v.row[4].name, "zz.pkg") || l.v.row[4].state != PKG_ST_READING)
		return false;
	pkg_focus_set(&f, &l.v, 2);             /* xx.pkg, "alpha": it goes to the top */
	bool on = true;
	for (int i = 0; i < 8000 && (l.v.reading || l.task.j); i++) {
		turn();
		on &= !strcmp(l.v.row[pkg_focus_turn(&f, &l.v)].file, "xx.pkg");
	}
	if (!is("xx.pkg ww.pkg Cc.exfat yy.pkg zz.pkg ") || !on || f.row != 0) {
		snprintf(why + strlen(why), sizeof why - strlen(why), "; the focus at %u, on its file all the time %d", f.row, on);
		return false;
	}
	pkg_focus_set(&f, &l.v, 4);
	unlink(at("mnt/usb0/zz.pkg"));
	if (!again() || pkg_focus_turn(&f, &l.v) != 3 || strcmp(f.file, "yy.pkg"))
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
	give("five.pkg", "mnt/usb0/a.pkg"), give("four.pkg", "mnt/usb0/b.pkg"), give("up.pkg", "mnt/usb0/c.pkg"), give("disk.exfat", "mnt/usb0/d.exfat");
	bool ok = settle(5000) && row("a.pkg")->state == PKG_ST_READY;
	looks();
	library = "PPSA00001", turn();
	ok = ok && row("a.pkg")->state == PKG_ST_INSTALLED && !row("a.pkg")->reason && row("b.pkg")->state == PKG_ST_READY && row("d.exfat")->state == PKG_ST_READY;
	const unsigned up = row("c.pkg")->state;
	library = "CUSA00001", turn();
	ok = ok && row("a.pkg")->state == PKG_ST_READY && row("b.pkg")->state == PKG_ST_INSTALLED;
	snprintf(why, sizeof why, "right %d; an update of an installed title: state %u; looks %u", ok, up, looks());
	return ok && up == PKG_ST_REFUSED && !looks();
}

static const struct { const char *what; bool (*f)(void); unsigned ctl[4]; } tests[] = {
	{ "the packages of a source, and no other file", t_files, { PKG_CTL_LINKS, PKG_CTL_CASE } },
	{ "the console's folder: missing, a link, full", t_folder, { PKG_CTL_LINKS } },
	{ "each kind of file: its row", t_rows, { PKG_CTL_LOCK, PKG_CTL_NAMELESS, PKG_CTL_EXT, PKG_CTL_TITLE } },
	{ "a long name, a control character, a large picture", t_text, { PKG_CTL_CUT, PKG_CTL_TRUST } },
	{ "the order, and the focus follows its file", t_order, { PKG_CTL_ORDER, PKG_CTL_FOCUS } },
	{ "a file is looked at once, and again when it changes", t_once, { PKG_CTL_AGAIN } },
	{ "a file being copied waits", t_growing, { PKG_CTL_GROWING } },
	{ "a drive pulled, and another in its place", t_drive, { PKG_CTL_LATE } },
	{ "a drive that does not answer", t_silent, { PKG_CTL_SILENT } },
	{ "a checker that hangs costs its row", t_hang, { PKG_CTL_NO_LIMIT } },
	{ "one that hangs later: the same", t_stall, { PKG_CTL_NO_LIMIT } },
	{ "the page closed: its checker ends", t_stop, { PKG_CTL_NO_LIMIT } },
	{ "a checker that lies costs its row (control inside: one that does not)", t_lies, { 0 } },
	{ "installed: a base title of the library", t_installed, { PKG_CTL_INSTALLED } },
};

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
	for (unsigned i = 0; i < sizeof tests / sizeof *tests; i++) {
		if (argc > 1 && !strstr(tests[i].what, argv[1]))
			continue;
		why[0] = 0;
		begin(0);
		const bool ok = tests[i].f();
		printf("%s %s%s%s\n", ok ? "[ok]   " : "[FAIL] ", tests[i].what, ok ? "" : ": ", ok ? "" : why);
		fails += !ok;
		for (unsigned c = 0; c < 4 && tests[i].ctl[c]; c++, controls++) {
			why[0] = 0;
			begin(tests[i].ctl[c]);
			const bool blind = tests[i].f();
			printf("%s control %#x: %s\n", blind ? "[FAIL] " : "[ok]   ", tests[i].ctl[c], blind ? "NOT SEEN" : why);
			fails += blind;
		}
	}
	begin(0);
	pkg_list_free(&l);
	sh("rm -rf %s", top);
	printf("pkg_list_test: %zu tests, %u controls, %u failure(s)\n", sizeof tests / sizeof *tests, controls, fails);
	return fails != 0;
}
