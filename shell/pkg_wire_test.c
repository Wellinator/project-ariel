/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the Package Installer as the launcher turns it and the page asks it, on the CPU (launcher/pkg_wire.h;
 * sdk/CONTRACT-package-installer.md sections 4 to 6 and 9).
 *
 * A scratch root with a drive (a second one whose first sector is a file), the internal SSD and /data/pkg, their mounts said by a file
 * (slow_io.h), and turns in the launcher's order: slow_turn, pkg_wire_drives, copy_poll, pkg_wire_turn, then Storage. The packages are files
 * that begin as an exFAT image, so that the list needs no pkg-check, and go on "|<phase>|<end line>|<why>" for ariel_copy's stand-in, this
 * program itself: it waits at that phase (2 half copied) until the root has a file "go", or it is told to end.
 * The texts are compared with the contract's own file, and the order of launcher.c's calls with its text.
 *
 * Each test runs as it is, then with one rule left out (PKG_WCTL_*) or with a step of its own changed, and must fail then. After each no
 * child, job or descriptor may be left. From shell/. Not here: launcher.c's loop itself (it needs the screen), the board.
 */
#define _GNU_SOURCE
#include <stdarg.h>
#include "launcher/pkg_wire.h"
#include "launcher/copy_wait.h"

/* ---- the stand-in ---- */

static volatile sig_atomic_t term;
static void on_term(int s) { term = 1; }
static void wait_go(const char *root, bool here)
{
	char p[PATH_MAX];
	snprintf(p, sizeof p, "%s/go", root);
	while (here && access(p, F_OK) && !term)
		usleep(1000);
	if (term) {
		puts("end cancelled");
		exit(1);
	}
}
static int fake(int argc, char **argv)  /* --root R [--to M:F] [--is ...] install FILE TARGET | delete-package FILE | delete DIR */
{
	int a = 3;
	while (!strcmp(argv[a], "--to") || !strcmp(argv[a], "--is"))
		a += 2;
	const char *const op = argv[a];
	char b[512] = "", *f[4] = { b, "0", "ok 300 1", "" };
	struct sigaction sa = { .sa_handler = on_term };
	sigaction(SIGTERM, &sa, NULL);
	setvbuf(stdout, NULL, _IOLBF, 0);
	const int fd = a + 1 < argc ? open(argv[a + 1], O_RDONLY) : -1;
	if (fd < 0 || (strcmp(op, "delete") && read(fd, b, sizeof b - 1) < 0))
		return 9;
	for (int i = 1; i < 4; i++) {
		char *const s = strchr(f[i - 1], '|');
		if (!s)
			break;
		*s = 0, f[i] = s + 1;
	}
	if (strcmp(op, "install")) {
		printf("ariel-copy 1 %s - %s\ntotal 300 1\nstate deleting\n", op, argv[a + 1]);
		wait_go(argv[2], f[1][0] == '2');
		printf("state closing\nend %s\n", f[2]);
		return 0;
	}
	printf("ariel-copy 1 install PPSA00077 %s\ntotal 300 3\nstate copying\nprogress 150 300 a\n", argv[a + 1]);
	wait_go(argv[2], f[1][0] == '2');
	if (!strcmp(f[2], "die"))
		return 3;
	if (!strncmp(f[2], "ok", 2) || !strncmp(f[2], "io 0 usb", 8))
		printf("progress 300 300 -\nstate syncing\nstate swapping\nstate closing\n");
	if (f[3][0])
		printf("why %s\n", f[3]);
	printf("end %s\n", f[2]);
	return 0;
}

/* ---- the scratch root ---- */

static char top[64], self[PATH_MAX], why[1600];
static struct slow_io io;
static struct copy_run run;
static struct copy_ask ask_;
static struct ssd_win win;
static struct pkg_wire w;
static struct pkg_wire_now is;
static unsigned rule, mask, bad, clears;
static bool ssd_free;                   /* the SSD's readers are gone */
static bool storage_due, storage_first; /* Storage starts a run once the shared one is free; before the queue's turn (the wrong order) */
static char lines[16][NOTIF_TEXT_MAX];  /* the notifications */
static struct pkg_queue_job ended[16];
static unsigned nlines;
static const char *library;

static const char *at(const char *rel)
{
	static char p[8][PATH_MAX];
	static unsigned k;
	k = (k + 1) % 8;
	snprintf(p[k], sizeof p[k], "%s/%s", top, rel);
	return p[k];
}
static void sh(const char *fmt, ...)
{
	char c[2048];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(c, sizeof c, fmt, ap);
	va_end(ap);
	if (system(c)) {
		printf("[FAIL] not done: %s\n", c);
		bad++;
	}
}
static bool no(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(why, sizeof why, fmt, ap);
	va_end(ap);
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
				snprintf(t + l, sizeof t - l, "%d 21 8:1 / %s/mnt/ext1 ro - btrfs none ro\n", 30 + k, top);
			else
				snprintf(t + l, sizeof t - l, "%d 21 8:1 / %s/mnt/usb%d ro - exfat %s/disk%d ro\n", 30 + k, top, k, top, k);
		}
	put("mountinfo", t);
	io.mounts_at = 0;
}
static bool in_library(const void *ctx, const char *id) { return library && !strcmp(library, id); }
static bool clear_ssd(void) { win.clearing = true; clears++; return ssd_free; }
static bool storage_starts(void)
{
	char err[200];
	return !copy_start(&run, self, top, COPY_OP_DELETE, at("user"), NULL, 0, err, sizeof err) || no("Storage's run: %s", err);
}
static void turn(void)
{
	slow_turn(&io, slow_now());
	pkg_wire_drives(&w, slow_now(), is.title);
	copy_poll(&run);
	for (int k = 0; k < 2; k++) {
		if (storage_due && (k || storage_first) && run.at != COPY_RUNNING) {
			storage_due = false;
			storage_starts();
		}
		const struct pkg_queue_job *const e = k ? NULL : pkg_wire_turn(&w, &is);
		if (e && nlines < 16) {
			ended[nlines] = *e;
			pkg_end_text(e, lines[nlines++], NOTIF_TEXT_MAX, rule);
		}
	}
	usleep(300);
}
static bool turns(unsigned n) { while (n--) turn(); return true; }
#define UNTIL(c) ({ bool ok_ = false; for (const uint64_t end_ = slow_now() + 6000000000ull; !(ok_ = (c)) && slow_now() < end_;) turn(); ok_ || no("not within 6 s: %s", #c); })
static void go(bool on) { if (on) put("go", ""); else unlink(at("go")); }

/* what has no more to say: the jobs and the probes, waited for */
static void quiet(void)
{
	struct slow_task *t[2 + SLOW_N] = { &w.list.task, &w.loc.task };
	for (int k = 0; k < SLOW_N; k++)
		t[2 + k] = &io.s[k].probe;
	for (int k = 0; k < 2 + SLOW_N; k++) {
		if (t[k]->j)
			atomic_store(&t[k]->j->stop, true);
		for (int i = 0; t[k]->j && atomic_load(&t[k]->j->state) != SLOW_DONE && i < 10000; i++)
			usleep(500);
		struct slow_job *const j = slow_take(t[k]);
		if (j)
			j->drop(j);
	}
	if (w.on)
		pkg_list_free(&w.list);
}
static void open_it(const char *prog)
{
	pkg_wire_open(&w, &(struct pkg_wire_cfg){ .io = &io, .run = &run, .prog = prog, .root = top, .dir = at("settings"), .installed = in_library,
	                                          .ssd = &win, .clear = clear_ssd }, rule);
}
static void begin(unsigned ctl)
{
	if (run.at == COPY_RUNNING)
		copy_shutdown(&run, 0);
	copy_init(&run);
	quiet();
	memset(&is, 0, sizeof is), memset(&win, 0, sizeof win), memset(&ask_, 0, sizeof ask_);
	rule = ctl, clears = 0, ssd_free = true, storage_due = storage_first = false, nlines = 0, library = NULL;
	sh("cd %s && rm -rf mnt data user settings run go && mkdir -p mnt/usb0 mnt/usb1 mnt/ext1 data/pkg user/app settings run/ariel", top);
	if (io.fd > 0)
		close(io.fd);
	mask = 3u | 1u << SLOW_SSD;
	mounts();
	slow_open(&io, top, NULL, at("mountinfo"), 0);
	open_it(self);
}

/* a package; what the stand-in does with it */
static void package(const char *rel, const char *script)
{
	char t[400];
	snprintf(t, sizeof t, "xxxEXFAT   |%s", script);
	put(rel, t);
}
static bool known(unsigned n)
{
	const struct pkg_view *const v = pkg_wire_view(&w);
	return v->known && v->nrow == n && !v->reading;
}
/* the page open on the console's packages, all looked at, the location known */
static bool page(unsigned n)
{
	pkg_wire_page_open(&w);
	if (!UNTIL(w.loc.view.known && pkg_wire_view(&w)->nsource == 3))
		return false;
	pkg_list_show(&w.list, 2);
	return UNTIL(w.list.v.at[w.list.v.source] == PKG_CONSOLE && known(n));
}
static struct pkg_row row(const char *file)
{
	const struct pkg_view *const v = pkg_wire_view(&w);
	for (unsigned i = 0; i < v->nrow; i++)
		if (!strcmp(v->row[i].file, file))
			return v->row[i];
	return (struct pkg_row){ .file = "-", .state = PKG_ST_REFUSED, .reason = PKG_R_UNKNOWN };
}
static bool install(const char *file)
{
	const struct pkg_row r = row(file);
	const enum pkg_reason a = pkg_wire_install(&w, &r, PKG_CONSOLE);
	return !a || no("%s refused: %s", file, pkg_reason_word[a]);
}
static bool delete(const char *file)
{
	const struct pkg_row r = row(file);
	const enum pkg_reason a = pkg_wire_delete(&w, &r, PKG_CONSOLE);
	return !a || no("%s not to be deleted: %s", file, pkg_reason_word[a]);
}
static const struct pkg_place *choice(const char *target)
{
	static const struct pkg_place none = { .can = PKG_PLACE_MISSING, .target = "-" };
	for (unsigned i = 0; i < w.loc.view.n; i++)
		if (!strcmp(w.loc.view.choice[i].target, target))
			return &w.loc.view.choice[i];
	return &none;
}
static bool said(unsigned n, const char *what)
{
	if (nlines > n && !strcmp(lines[n], what))
		return true;
	return no("notification %u of %u: \"%s\", not \"%s\"", n, nlines, nlines > n ? lines[n] : "", what);
}

/* ---- the tests ---- */

/* 1. Each thing that holds, alone: the job waits, and goes once it is over */
static bool t_hold(void)
{
	bool *const h[8] = { &is.stop, &is.title, &is.report, &is.ask, &is.told, &is.sweep, &is.update, &is.library };
	static const char *const name[8] = { "stop", "title", "report", "ask", "told", "sweep", "update", "library" };
	package("data/pkg/a.exfat", "0|cancelled");
	if (!page(1) || pkg_wire_holds(&is, 0))
		return no("not ready, or it holds for nothing: %.200s", why);
	const struct pkg_row r = row("a.exfat");
	for (unsigned i = 0; i < 8; i++) {
		*h[i] = true;
		const enum pkg_reason a = pkg_wire_install(&w, &r, PKG_CONSOLE);
		turns(25);
		if (a || w.q.runs || w.q.n != 1 || nlines != i)
			return no("%s does not hold (%s)", name[i], pkg_reason_word[a]);
		*h[i] = false;
		if (!UNTIL(nlines == i + 1))
			return false;
	}
	return true;
}

/* 2. The queue's turn comes before Storage's: the install's end is its own */
static bool order(bool wrong)
{
	package("data/pkg/a.exfat", "2|ok 300 3");
	if (!page(1) || !install("a.exfat") || !UNTIL(w.q.runs && run.done == 150))
		return false;
	storage_due = true, storage_first = wrong;
	go(true);
	return UNTIL(nlines == 1) && said(0, "a.exfat installed on Console storage") && UNTIL(run.op == COPY_OP_DELETE && run.at == COPY_ENDED) && nlines == 1;
}
static bool t_order(void) { return order(false); }
static bool c_order(void) { return order(true); }

static char *slurp(const char *path)
{
	FILE *const f = fopen(path, "r");
	char *const b = calloc(1, 4u << 20);
	if (!f || !b || !fread(b, 1, (4u << 20) - 1, f))
		perror(path), exit(2);
	fclose(f);
	return b;
}
/* 3. launcher.c makes the calls in that order (read from its text: its loop needs the screen) */
static bool source_order(bool swapped)
{
	static const char *const want[][8] = {
		{ "while (!g_stop && ariel_now_ns() < t_end) {", "\t\tdrives_turn(&st, now", "\t\tcopy_turn(&st, titles, nt);", "\t\tpkg_turn(&st);", "\t\tcopy_wait_go(&st, titles, nt);",
		  "const bool sweep_due =", "nav_update(&nav" },
		{ "static void drives_turn(", "\tslow_turn(&g_io, now);", "\tpkg_wire_drives(&g_pkg, now, title_is_open() || st->launch_a);", "\n}\n" },
		{ "static void copy_pause_at(", "ev == COPY_PEV_SPAWN) {", "\t\tpkg_wire_title(&g_pkg);", "copy_pause(&g_copy", "\n}\n" },
		{ "static void copy_stop_begin(void)\n{", "\tpkg_wire_stop(&g_pkg);", "\n}\n" },
		{ "\tslow_open(&g_io,", "\tif (by_default) {", "\t\tpkg_wire_open(&g_pkg,", "\n\t}\n" },
	};
	char *const t = slurp("launcher/launcher.c");
	bool ok = true;
	if (swapped) {
		char *const p = strstr(t, "\t\tpkg_turn(&st);"), *const c = strstr(t, "\t\tcopy_turn(&st, titles, nt);");
		memcpy(p, "\t\tcopy_turn(&st)", 15), memcpy(c, "\t\tpkg_turn(&st);          ", 27);
	}
	for (unsigned i = 0; i < sizeof want / sizeof *want && ok; i++) {
		const char *p = t;
		for (unsigned k = 0; k < 8 && want[i][k] && ok; k++) {
			p = strstr(p, want[i][k]);
			ok = p || no("launcher.c: \"%s\" is not after \"%s\"", want[i][k], k ? want[i][k - 1] : "");
			p += ok;
		}
	}
	free(t);
	return ok;
}
static bool t_source(void) { return source_order(false); }
static bool c_source(void) { return source_order(true); }

/* 4. Every reason's text, the contract's file its judge: the template is a cell there, and the line is it with the names in */
struct text { enum pkg_job_state state; enum pkg_reason reason; bool remove, maybe; const char *text; };
static const struct text texts[] = {
	{ 0, PKG_R_STORE, 0, 0, "This is a PlayStation Store package. Ariel cannot install it." },
	{ 0, PKG_R_ENCRYPTED, 0, 0, "Ariel cannot open this package. It may be a store package or be damaged." },
	{ 0, PKG_R_DAMAGED, 0, 0, "This package is damaged or incomplete. Nothing was installed." },
	{ 0, PKG_R_SPLIT, 0, 0, "This is one part of a package split into several files. Ariel cannot install it." },
	{ 0, PKG_R_UNKNOWN, 0, 0, "This file is not a package Ariel knows." },
	{ 0, PKG_R_NOT_A_TITLE, 0, 0, "There is no game in this file that Ariel can start." },
	{ 0, PKG_R_UPDATE, 0, 0, "This is an update. Ariel cannot install updates yet." },
	{ 0, PKG_R_ADDON, 0, 0, "This is an add-on. Ariel cannot install add-ons yet." },
	{ 0, PKG_R_INSTALLED, 0, 0, "<name> is already installed." },
	{ 0, PKG_R_NO_SPACE, 0, 0, "Not enough space on <location>: <needed> needed, <free> free." },
	{ 0, PKG_R_LOCATION, 0, 0, "<location> is not connected. Connect it or change the Installation Location." },
	{ 0, PKG_R_FAT32, 0, 0, "<location> is FAT32: it cannot hold a file of 4 GB or more." },
	{ 0, PKG_R_READ_ONLY, 0, 0, "<location> cannot be written." },
	{ 0, PKG_R_SOURCE, 0, 0, "<source> was removed: the installation stopped. Nothing was installed." },
	{ 0, PKG_R_BUSY, 0, 0, "Another task is running. Try again when it ends." },
	{ 0, PKG_R_IO, 0, 0, "This package could not be read (io <number>)." },
	{ PKG_JOB_FAILED, PKG_R_IO, 0, 0, "The installation stopped: a read or write error (io <number>). Nothing was installed." },
	{ PKG_JOB_FAILED, PKG_R_IO, 0, 1, "The installation was cut at its end. Look in the library: <name> may be there." },
	{ PKG_JOB_FAILED, PKG_R_CHANGED, 0, 0, "<name> was not installed: its file was removed or changed." },
	{ PKG_JOB_DONE, 0, 0, 0, "<name> installed on <location>" },
	{ PKG_JOB_CANCELLED, 0, 0, 0, "Installation cancelled: nothing was kept" },
	{ PKG_JOB_DONE, 0, 1, 0, "<file> deleted from <source>" },
	{ PKG_JOB_CANCELLED, 0, 1, 0, "<file> was not deleted." },
	{ PKG_JOB_FAILED, PKG_R_CHANGED, 1, 0, "<file> was not deleted: it was removed or changed." },
	{ 0, PKG_R_READ_ONLY, 1, 0, "<file> was not deleted: <source> cannot be written." },
	{ 0, PKG_R_SOURCE, 1, 0, "<file> was not deleted: <source> is not connected or does not answer." },
	{ 0, PKG_R_BUSY, 1, 0, "<file> was not deleted: another task is running. Try again when it ends." },
	{ PKG_JOB_FAILED, PKG_R_IO, 1, 0, "<file> was not deleted: a read or write error (io <number>)." },
	{ PKG_JOB_FAILED, PKG_R_IO, 1, 1, "Deleting <file> did not finish. Look in the list: it may still be there." },
};
static void fill(const char *t, char *out)
{
	static const char *const by[][2] = { { "<name>", "Amber Coast" }, { "<file>", "amber.pkg" }, { "<location>", "USB drive 2" }, { "<source>", "USB drive 1" },
		                             { "<number>", "5" }, { "<needed>", "6.9 GB" }, { "<free>", "1.6 MB" } };
	for (*out = 0; *t;) {
		unsigned k = 0;
		while (k < 7 && strncmp(t, by[k][0], strlen(by[k][0])))
			k++;
		if (k < 7)
			strcat(out, by[k][1]), t += strlen(by[k][0]);
		else
			strncat(out, t++, 1);
	}
}
static bool texts_are(bool changed)
{
	char *const c = slurp("../sdk/CONTRACT-package-installer.md");
	unsigned seen = 0;
	bool ok = true;
	for (unsigned i = 0; i < sizeof texts / sizeof *texts && ok; i++) {
		const struct text *const t = &texts[i];
		char want[400], got[2][NOTIF_TEXT_MAX] = { "" }, cell[400];
		const struct pkg_queue_job j = { .state = t->state ? t->state : PKG_JOB_FAILED, .reason = t->reason, .remove = t->remove, .maybe = t->maybe, .io = 5, .needed = 6900000000ull,
		                                 .free = 1600000, .name = "Amber Coast", .file = "amber.pkg", .location = "USB drive 2" };
		const struct pkg_row r = { .file = "amber.pkg", .name = "Amber Coast", .size = 6900000000ull, .io = 5 };
		fill(t->text, want);
		if (changed && i == 9)
			want[0] = 'n';
		snprintf(cell, sizeof cell, "| %s |", t->text);
		const char *const quoted = t->state == PKG_JOB_DONE || t->state == PKG_JOB_CANCELLED ? t->text : cell;      /* these two are in a sentence */
		if (!strstr(c, quoted))
			ok = no("not in the contract: %s", quoted);
		snprintf(w.loc.view.now.name, sizeof w.loc.view.now.name, "USB drive 2");
		w.loc.view.now.free = 1600000;
		if (t->state || t->reason != PKG_R_IO)
			pkg_end_text(&j, got[0], sizeof got[0], 0);
		if (!t->state && t->remove)
			pkg_wire_delete_text(&w, &r, 0, t->reason, got[1], sizeof got[1]);
		else if (!t->state)
			pkg_wire_row_text(&w, &r, 0, t->reason, got[1], sizeof got[1]);
		for (int k = 0; k < 2 && ok; k++)
			ok = !got[k][0] || !strcmp(got[k], want) || no("%s\n   not %s", got[k], want);
		ok = ok && (got[0][0] || got[1][0]);
		seen |= t->remove ? 0 : 1u << t->reason;
	}
	free(c);
	seen |= 1u << PKG_R_NONE;
	return ok && (seen == (1u << PKG_REASONS) - 1 || no("reasons with no text: %#x", ~seen & ((1u << PKG_REASONS) - 1)));
}
static bool t_texts(void) { return texts_are(false); }
static bool c_texts(void) { return texts_are(true); }

/* 5. A long name is cut so that the line's own words stay, and never inside a letter */
static bool t_cut(void)
{
	for (unsigned i = 0; i < sizeof texts / sizeof *texts; i++)
		for (unsigned lead = 0; lead < 2; lead++) {
			struct pkg_queue_job j = { .state = texts[i].state ? texts[i].state : PKG_JOB_FAILED, .reason = texts[i].reason, .remove = texts[i].remove,
			                           .maybe = texts[i].maybe, .location = "Console storage" };
			char out[NOTIF_TEXT_MAX];
			for (unsigned k = lead; k + 2 < sizeof j.file; k += 2)
				memcpy(j.file + k, "\xc3\xa9", 2);
			for (unsigned k = lead; k + 2 < sizeof j.name; k += 2)
				memcpy(j.name + k, "\xc3\xa9", 2);
			if (lead)
				j.file[0] = j.name[0] = 'x';
			for (int open = 0; open < (texts[i].state == PKG_JOB_DONE ? 2 : 1); open++) {
				j.win.at = open ? COPY_WIN_OPEN : COPY_WIN_NONE;
				pkg_end_text(&j, out, sizeof out, rule);
				const char *const t = texts[i].text, *const tail = open ? " before removing it" : strchr(t, '>') ? t + strlen(t) - (texts[i].state == PKG_JOB_DONE ? 0 : 1) : "";
				const size_t l = strlen(out), n = strlen(tail);
				if (l < n || strcmp(out + l - n, tail))
					return no("its end is lost: %s", out);
				for (size_t k = 0; k < l; k++)
					if ((out[k] == '\xc3') != (out[k + 1] == '\xa9'))
						return no("cut inside a letter: %s", out);
			}
		}
	return true;
}

/* 6. Each job's end is told once, in its words: done, failed, cancelled as it waits and as it runs, a drive not closed, the helper gone */
static bool t_told(void)
{
	package("data/pkg/a.exfat", "2|ok 300 3"), package("data/pkg/b.exfat", "0|damaged"), package("data/pkg/c.exfat", "0|die"), package("data/pkg/d.exfat", "0|ok 300 3");
	package("data/pkg/e.exfat", "2|ok 300 3"), package("data/pkg/f.exfat", "0|io 0 usb-write end: exit 1");
	if (!page(6) || !install("a.exfat") || !install("b.exfat") || !install("c.exfat") || !install("d.exfat") || !install("f.exfat") || !install("e.exfat"))
		return false;
	if (pkg_wire_cancel(&w, PKG_CONSOLE, "d.exfat") || pkg_wire_cancel(&w, PKG_CONSOLE, "d.exfat") != PKG_R_BUSY)
		return no("the waiting job's cancel");
	if (!UNTIL(nlines == 1 && w.q.runs && run.done == 150) || !said(0, "Installation cancelled: nothing was kept"))
		return false;
	go(true);
	if (!UNTIL(nlines == 4))
		return false;
	go(false);
	const bool ends = said(1, "a.exfat installed on Console storage") && said(2, "This package is damaged or incomplete. Nothing was installed.") &&
	                  said(3, "The installation stopped: a read or write error (io 0). Nothing was installed.") && UNTIL(nlines == 5) &&
	                  said(4, "f.exfat was installed, but Console storage is still open: turn the console off before removing it");
	if (!ends || !UNTIL(w.q.runs && run.done == 150) || pkg_wire_cancel(&w, PKG_CONSOLE, "e.exfat"))
		return false;
	return UNTIL(nlines == 6) && said(5, "Installation cancelled: nothing was kept") && turns(40) && (nlines == 6 || no("%u notifications for 6 ends", nlines));
}

/* 7. One whose helper could not start is known apart (its line in the failed runs' log is not copy_log_run's), by its id or its file */
static bool started(const char *prog)
{
	open_it(prog);
	package("data/pkg/a.exfat", "0|ok 300 3");
	if (!page(1) || !install("a.exfat") || !UNTIL(nlines == 1))
		return false;
	return (!ended[0].ran && ended[0].state == PKG_JOB_FAILED && ended[0].reason == PKG_R_IO && !strcmp(pkg_wire_log_id(&ended[0]), "a.exfat")) ||
	       no("ran %d, state %d", ended[0].ran, ended[0].state);
}
static bool t_start(void) { return started("/none/ariel_copy"); }
static bool c_start(void) { return started(self); }

/* 8. An answer in Storage while a package's run goes: busy, with the job's name; a deletion's is its file's */
static bool refusal(const char *of, const char *want)
{
	char name[128], out[NOTIF_TEXT_MAX];
	pkg_wire_name(&w, name, sizeof name);
	const enum copy_refuse r = copy_ask_refusal(&ask_, false, &run, top, true, 0);
	copy_refusal_toast(r, of ? of : name, run.op, out, sizeof out, 0);
	return (r == COPY_REFUSE_BUSY && !strcmp(out, want)) || no("refused %d: %s", r, out);
}
static bool storage(const char *last)
{
	package("data/pkg/a.exfat", "2|ok 300 3");
	if (!page(1))
		return false;
	struct pkg_row r = row("a.exfat");
	snprintf(r.name, sizeof r.name, "Amber Coast");
	if (pkg_wire_install(&w, &r, PKG_CONSOLE) || !UNTIL(w.began) || !pkg_wire_run(&run) || !refusal(last, "Amber Coast is installing: one at a time"))
		return why[0] ? false : no("not installing");
	go(true);
	if (!UNTIL(nlines == 1) || !pkg_wire_run(&run))
		return false;
	go(false);
	if (pkg_wire_delete(&w, &r, PKG_CONSOLE) || !UNTIL(w.began) || !refusal(last, "a.exfat is being deleted: one at a time"))
		return false;
	go(true);
	storage_due = true;
	return UNTIL(!storage_due) && (!pkg_wire_run(&run) || no("Storage's delete taken for a package's"));
}
static bool t_storage(void) { return storage(NULL); }
static bool c_storage(void) { return storage("Paper Comet"); }

/* 9. A deletion asked for while an answer of Storage waits, or its run goes */
static bool t_ask(void)
{
	package("data/pkg/a.exfat", "2|ok 300 1");
	if (!page(1))
		return false;
	const struct pkg_row r = row("a.exfat");
	is.ask = true;
	turn();
	if (pkg_wire_delete(&w, &r, PKG_CONSOLE) != PKG_R_BUSY)
		return no("taken while an answer waits");
	is.ask = false;
	turn();
	return delete("a.exfat");
}

/* 10. A title in the middle: the rows go, no job goes under it, the install pauses and goes on, the queue after it; then all is read again */
static bool t_title(void)
{
	package("data/pkg/a.exfat", "2|ok 300 3"), package("data/pkg/b.exfat", "0|ok 300 3");
	if (!page(2) || !install("a.exfat") || !install("b.exfat") || !UNTIL(w.q.runs && run.done == 150))
		return false;
	is.title = true;                /* its launch screen */
	turns(3);
	pkg_wire_title(&w);
	copy_pause(&run, COPY_PEV_SPAWN, true);
	for (int i = 0; i < 400 && (w.list.task.j || w.loc.task.j); i++)       /* title_loop: slow_turn alone, then Home */
		turn();
	const struct pkg_view *const v = pkg_wire_view(&w);
	const bool gone = !w.list.s[PKG_CONSOLE].e && !v->nrow && !v->known && v->nsource == 3;
	go(true);
	for (int i = 0; i < 100; i++) {
		turn();
		if (w.list.task.j || w.loc.task.j)
			return no("a job of the %s goes under the title", w.list.task.j ? "list" : "location");
	}
	if (!gone)
		return no("the rows were not let go");
	if (w.q.job[0].state != PKG_JOB_PAUSED || w.q.job[0].done != 150 || w.q.n != 2 || nlines)
		return no("under the title: state %d, %u jobs, %u ends", w.q.job[0].state, w.q.n, nlines);
	mask = 1u | 1u << SLOW_SSD, mounts();   /* a drive pulled under it is gone from the view all the same */
	if (!UNTIL(v->nsource == 2))
		return false;
	copy_pause(&run, COPY_PEV_END, false);  /* it ends behind Home: still held for this turn */
	if (!UNTIL(nlines == 1) || !turns(30) || nlines != 1 || w.q.runs)
		return no("the next one began under the title, or the first did not end (%u)", nlines);
	is.title = false;
	return UNTIL(nlines == 2) && said(0, "a.exfat installed on Console storage") && said(1, "b.exfat installed on Console storage") && UNTIL(known(2));
}

/* 11. The page: its rows marked with their jobs, how one failed; closed, that is forgotten and its job told to end; opened, the rows are there */
static bool t_page(void)
{
	package("data/pkg/a.exfat", "0|damaged"), package("data/pkg/b.exfat", "2|ok 300 3"), package("data/pkg/c.exfat", "0|ok 300 3");
	if (!page(3) || !install("a.exfat") || !UNTIL(nlines == 1) || !install("b.exfat") || !install("c.exfat") || !UNTIL(w.q.runs && run.done == 150))
		return false;
	turn();
	const struct pkg_row a = row("a.exfat"), b = row("b.exfat"), c = row("c.exfat");
	if (a.last.reason != PKG_R_DAMAGED || a.state != PKG_ST_READY || b.state != PKG_ST_INSTALLING || c.state != PKG_ST_QUEUED || c.place != 1)
		return no("the rows: a %u last %u, b %u, c %u at %u", a.state, a.last.reason, b.state, c.state, c.place);
	if (pkg_wire_install(&w, &b, PKG_CONSOLE) != PKG_R_BUSY)
		return no("a file of the queue taken again");
	w.list.s[PKG_CONSOLE].at = 0;
	for (int i = 0; i < 2000 && !w.list.task.j; i++)
		turn();
	struct slow_job *const j = w.list.task.j;
	pkg_wire_page_close(&w);
	if (!j || !atomic_load(&j->stop) || w.q.nfailed)
		return no("closed: a job %d, told to end %d, %u failures kept", j != NULL, j && atomic_load(&j->stop), w.q.nfailed);
	go(true);
	if (!UNTIL(nlines == 3))        /* the queue goes on, told wherever the person is */
		return false;
	pkg_wire_page_open(&w);
	turn();
	return (pkg_wire_view(&w)->nrow == 3 && !row("a.exfat").last.reason) || no("opened again: %u rows", pkg_wire_view(&w)->nrow);
}

/* 12. The internal SSD: cleared first, busy to the end, then free; an answer that comes meanwhile keeps its own window */
static bool t_ssd(void)
{
	char out[NOTIF_TEXT_MAX];
	package("data/pkg/a.exfat", "2|ok 300 3"), package("data/pkg/b.exfat", "2|ok 300 3");
	if (!page(2) || !UNTIL(choice("ext1")->can == PKG_PLACE_YES) || pkg_wire_place(&w, choice("ext1")) || !install("a.exfat"))
		return why[0] ? false : no("the SSD is not taken as the location");
	win = (struct ssd_win){ .on = true, .sweep = true };    /* the start's sweep left it so */
	ssd_free = false;
	turns(20);
	if (w.q.runs || !w.clears || !clears || !ssd_busy(&win, &run, 0))
		return no("it did not wait for the SSD's readers: runs %d, asked %u times", w.q.runs, clears);
	win = (struct ssd_win){ .on = false };  /* an answer of Storage that came and was dropped between two turns */
	turns(3);
	if (!ssd_busy(&win, &run, 0) || !win.install)
		return no("the window was not taken again");
	is.ask = true, win = (struct ssd_win){ .on = true, .clearing = true };  /* Storage's delete there, clearing */
	turns(3);
	if (!win.clearing || win.install || w.clears)
		return no("the answer's window was taken");
	is.ask = false, win.clearing = false, is.report = true;
	turns(3);
	is.report = false;
	turns(3);
	is.report = true;
	turns(2);
	if (win.clearing || w.clears)
		return no("held, and the SSD still kept free");
	is.report = false, ssd_free = true;
	if (!UNTIL(w.q.runs && run.done == 150) || !ssd_busy(&win, &run, 0) || win.clearing || win.sweep)
		return no("the SSD is not busy under the install: %.200s", why);
	if (!ssd_play_refused(&win, &run, false, at("mnt/ext1"), "a.exfat", at("mnt/ext1/X"), out, sizeof out, 0) ||
	    strcmp(out, "a.exfat is installing on the internal SSD: try again when it ends"))
		return no("Play there: %s", out);
	go(true);
	if (!UNTIL(nlines == 1) || ssd_busy(&win, &run, 0) || !said(0, "a.exfat installed on Internal SSD"))
		return false;
	go(false);
	return !pkg_wire_place(&w, choice("console")) && install("b.exfat") && UNTIL(w.q.runs) && (!ssd_busy(&win, &run, 0) || no("busy for a job that is not there"));
}

/* 13. The launcher's stop: nothing starts or is taken, the jobs are told to end */
static bool t_stop(void)
{
	package("data/pkg/a.exfat", "2|ok 300 3"), package("data/pkg/b.exfat", "0|ok 300 3");
	if (!page(2))
		return false;
	const struct pkg_row b = row("b.exfat");
	if (!install("a.exfat"))
		return false;
	w.list.s[PKG_CONSOLE].at = 0;
	for (int i = 0; i < 2000 && !w.list.task.j; i++)
		pkg_wire_drives(&w, slow_now(), false);
	pkg_wire_stop(&w);
	const bool told_ = w.list.task.j && atomic_load(&w.list.task.j->stop);
	turns(40);
	if (w.q.runs || !told_ || w.list.task.j || w.loc.task.j)
		return no("after the stop: runs %d, told %d", w.q.runs, told_);
	return (pkg_wire_install(&w, &b, PKG_CONSOLE) == PKG_R_BUSY && pkg_wire_delete(&w, &b, PKG_CONSOLE) == PKG_R_BUSY) || no("taken after the stop");
}

/* 14. The location: a drive is chosen, its job opens a write window, and its drives are the ones tried; gone, the install is refused */
static bool place(const char *target)
{
	package("data/pkg/a.exfat", "2|ok 300 3"), package("data/pkg/b.exfat", "2|ok 300 3");
	if (!page(2) || !UNTIL(choice("usb1")->can == PKG_PLACE_YES) || pkg_wire_place(&w, choice(target)) || !install("a.exfat") || !UNTIL(w.began))
		return false;
	if (!pkg_wire_writes(&w) || pkg_queue_stores(&w.q) != 2u || pkg_wire_silent(&w) != SLOW_NONE)
		return no("writes %d, its drives %#x", pkg_wire_writes(&w), pkg_queue_stores(&w.q));
	atomic_fetch_or(&io.set.silent, 2u);
	const int k = pkg_wire_silent(&w);
	atomic_fetch_and(&io.set.silent, ~2u);
	if (k != 1)
		return no("the drive that does not answer: %d", k);
	mask = 1u | 1u << SLOW_SSD, mounts();
	if (!UNTIL(w.loc.view.now.can == PKG_PLACE_MISSING))
		return false;
	const struct pkg_row b = row("b.exfat");
	const enum pkg_reason r = pkg_wire_install(&w, &b, PKG_CONSOLE);
	char out[NOTIF_TEXT_MAX];
	pkg_wire_row_text(&w, &b, PKG_CONSOLE, r, out, sizeof out);
	return (r == PKG_R_LOCATION && !strcmp(out, "The drive for installations is not connected. Connect it or change the Installation Location.")) || no("%s: %s", pkg_reason_word[r], out);
}
static bool t_place(void) { return place("usb1"); }
static bool c_place(void) { return place("console"); }

/* 15. Not opened (a --games library): every call does nothing */
static bool closed(bool open)
{
	struct pkg_wire *const n = calloc(1, sizeof *n);
	const struct pkg_row r = { .state = PKG_ST_READY };
	n->on = open;
	n->c = w.c;
	const bool ok = pkg_wire_install(n, &r, PKG_CONSOLE) == PKG_R_BUSY && pkg_wire_delete(n, &r, PKG_CONSOLE) == PKG_R_BUSY && !pkg_wire_turn(n, &is);
	pkg_wire_drives(n, 1, false), pkg_wire_title(n), pkg_wire_page_open(n), pkg_wire_page_close(n), pkg_wire_stop(n);
	const bool idle = !n->list.task.j && !n->open;
	if (n->list.task.j)
		w.list.task = n->list.task;     /* for quiet() */
	if (n->loc.task.j)
		w.loc.task = n->loc.task;
	free(n);
	return (ok && idle) || no("it worked: %d %d", ok, idle);
}
static bool t_closed(void) { return closed(false); }
static bool c_closed(void) { return closed(true); }

static const struct { const char *what; bool (*f)(void); unsigned ctl[8]; bool (*other)(void); } tests[] = {
	{ "what holds the queue", t_hold, .ctl = { 1, 2, 4, 8, 16, 32, 64, 128 } },
	{ "the queue's turn before Storage's", t_order, .other = c_order },
	{ "launcher.c's calls in their order", t_source, .other = c_source },
	{ "each reason's text", t_texts, .other = c_texts },
	{ "a long name", t_cut, .ctl = { PKG_WCTL_CUT } },
	{ "each end told once", t_told, .ctl = { PKG_WCTL_TWICE } },
	{ "a job whose helper did not start", t_start, .other = c_start },
	{ "Storage refused under a package's run", t_storage, .ctl = { PKG_WCTL_NAME }, .other = c_storage },
	{ "a deletion while Storage's answer waits", t_ask, .ctl = { PKG_WCTL_ASK } },
	{ "a title in the middle", t_title, .ctl = { PKG_WCTL_FREE, PKG_WCTL_UNDER, PKG_WCTL_HOLD << 1 } },
	{ "the page: marked, closed, opened", t_page, .ctl = { PKG_WCTL_CLOSE, PKG_WCTL_MARK } },
	{ "an install on the internal SSD", t_ssd, .ctl = { PKG_WCTL_SSD } },
	{ "the launcher's stop", t_stop, .ctl = { PKG_WCTL_STOP } },
	{ "the location, and the job's drives", t_place, .other = c_place },
	{ "a library that is not the console's", t_closed, .other = c_closed },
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
		return fake(argc, argv);
	unsigned fails = 0, controls = 0;
	setvbuf(stdout, NULL, _IOLBF, 0);
	snprintf(top, sizeof top, "/tmp/pkg-wire-XXXXXX");
	const ssize_t l = readlink("/proc/self/exe", self, sizeof self - 1);
	if (l <= 0 || !mkdtemp(top))
		return 2;
	self[l] = 0;
	/* the drives' first sectors, exFAT's serial at byte 100 */
	sh("cd %s && for k in 0 1; do head -c 4096 /dev/zero > disk$k; printf \"\\\\1\\\\2\\\\3\\\\$((k + 4))\" | dd of=disk$k bs=1 seek=100 conv=notrunc 2>/dev/null; done", top);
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
			fails += !clean("the control", fds);
		}
	}
	quiet();
	sh("rm -rf %s", top);
	printf("pkg_wire_test: %zu tests, %u controls, %u failure(s)\n", sizeof tests / sizeof *tests, controls, fails);
	return fails != 0;
}
