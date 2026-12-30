/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings' Package Installer and Installation Location: their words and rules (launcher/pkg_screen.h), CPU only. No
 * drive, no file and no program: struct pkg_view, pkg_queue, slow_io and pkg_loc_view are set by hand (how they come to be so:
 * shell/pkg_list_test, pkg_queue_test, pkg_place_test), and the queue's own pkg_queue_add, _delete and _cancel take what the page
 * asks for. The packages are invented.
 *
 *   ./shell/pkg_screen_test [steps of the random run]
 *
 * Each rule has one check, and one control (pks_ctl, pks_ctl2) that must make it fail. Last, random states and inputs: after each the
 * page's struct is valid, its texts are what the font can draw, and what it asks for can be done. Exit: 0 every check passes and every
 * control fails, 1 otherwise.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "launcher/pkg_screen.h"

#define GB 1000000000ull
#define S  1000000000ull                /* a second, in ns */

static int fails, checks, controls, seen;
static struct pkg_view V;
static struct pkg_row R[PKG_ROWS];
static struct pkg_queue Q;
static struct slow_io IO;
static struct copy_run RUN;
static struct pkg_loc_view L;
static const struct pks_in IN = { &V, &Q, &IO, &RUN, &L };
static struct pks_ui U;
static uint64_t now;
static unsigned long steps = 300000;

static void check(bool (*fn)(char *, size_t), const char *what, unsigned ctl, unsigned ctl2, const char *name)
{
	char why[600] = "";
	pks_ctl = pks_ctl2 = 0;
	const bool ok = fn(why, sizeof why);
	checks++;
	fails += !ok;
	printf("%s %s%s%s\n", ok ? "[ok]   " : "[FAIL] ", what, ok ? "" : ": ", ok ? "" : why);
	pks_ctl = ctl;
	pks_ctl2 = ctl2;
	why[0] = 0;
	const bool c = !fn(why, sizeof why);
	pks_ctl = pks_ctl2 = 0;
	controls++;
	seen += c;
	printf("        control %s: %s (%s)\n", name, c ? "seen" : "NOT SEEN", why);
}
#define WANT(c, ...) do { if (!(c)) { snprintf(why, n, __VA_ARGS__); return false; } } while (0)

/* ---- the states ---- */

static void drive(int k, const char *type)
{
	IO.s[k].mounted = true;
	IO.s[k].gen = 1;
	snprintf(IO.s[k].type, sizeof IO.s[k].type, "%s", type);
}
static void silent(int k, bool on)
{
	atomic_store(&IO.set.silent, on ? 1u << k : 0);
}
static struct pkg_row *row(const char *file, const char *name, double gb, enum pkg_state st)
{
	static unsigned ino;
	struct pkg_row *const r = &R[V.nrow++];
	memset(r, 0, sizeof *r);
	snprintf(r->file, sizeof r->file, "%s", file);
	snprintf(r->name, sizeof r->name, "%s", name);
	snprintf(r->version, sizeof r->version, "1.00");
	r->size = (unsigned long long)(gb * 1e9 + 0.5);
	r->platform = PKG_P_PS5;
	r->kind = PKG_K_BASE;
	r->state = st;
	r->icon = (int)V.nrow;
	r->was = (struct pkg_was){ 7, ++ino, { r->size, 1, 0 } };
	V.count[V.source].n = V.nrow;
	return r;
}
static void place(struct pkg_place *p, const char *target, const char *name, const char *fs, double gb, enum pkg_place_can can)
{
	memset(p, 0, sizeof *p);
	snprintf(p->target, sizeof p->target, "%s", target);
	snprintf(p->name, sizeof p->name, "%s", name);
	snprintf(p->fs, sizeof p->fs, "%s", fs);
	p->free = (unsigned long long)(gb * 1e9 + 0.5);
	p->can = can;
	p->id = strcmp(target, "console") ? 11 : 0;
}
static void location(int at)
{
	L.at = at;
	if (at >= 0)
		L.now = L.choice[at];
	else
		place(&L.now, "", "The owner's name", "", 0, PKG_PLACE_MISSING), L.now.id = 0;
}
/* USB drive 1 with nothing, Console storage with 2 packages; the internal SSD with 180.4 GB */
static void fresh(void)
{
	memset(&V, 0, sizeof V);
	memset(&Q, 0, sizeof Q);
	memset(&IO, 0, sizeof IO);
	memset(&RUN, 0, sizeof RUN);
	memset(&L, 0, sizeof L);
	Q.prog = Q.root = "";
	V.row = R;
	V.nsource = 2;
	V.at[0] = 0;
	V.at[1] = PKG_CONSOLE;
	V.known = true;
	V.count[0].known = true;
	V.count[1] = (struct pkg_count){ true, false, 2 };
	drive(0, "exfat");
	drive(SLOW_SSD, "ext4");
	L.known = true;
	L.games = -1;
	L.n = 5;
	place(&L.choice[0], "console", "Console storage", "ext4", 303, PKG_PLACE_YES);
	place(&L.choice[1], "ext1", "Internal SSD", "ext4", 180.4, PKG_PLACE_YES);
	place(&L.choice[2], "usb0", "USB drive 1", "exFAT", 612, PKG_PLACE_YES);
	place(&L.choice[3], "usb2", "USB drive 3", "exFAT", 0, PKG_PLACE_NOT_ANSWERING);
	place(&L.choice[4], "usb3", "USB drive 4", "exFAT", 9, PKG_PLACE_READ_ONLY);
	location(1);
	now = 100 * S;
}
static void drive_list(void)
{
	fresh();
	row("amber.pkg", "Amber Coast", 6.9, PKG_ST_READY);
	row("blue.pkg", "Blue Harbor", 104, PKG_ST_READY);
	row("cinder.pkg", "Cinder", 21.6, PKG_ST_READY)->platform = PKG_P_PS4;
	row("drift.pkg", "Drift Lines", 48.2, PKG_ST_INSTALLED);
	struct pkg_row *const e = row("echo.pkg", "Echo Vale", 31, PKG_ST_REFUSED);
	e->reason = PKG_R_STORE;
	e->locked = true;
	struct pkg_row *const h = row("harvest.exfat", "harvest.exfat", 35.7, PKG_ST_READY);
	h->platform = PKG_P_UNKNOWN;
	h->kind = PKG_K_IMAGE;
	h->version[0] = 0;
}
static struct pkg_row *file(const char *f)
{
	for (unsigned i = 0; i < V.nrow; i++)
		if (!strcmp(R[i].file, f))
			return &R[i];
	abort();
}
static void drop(unsigned i)
{
	memmove(&R[i], &R[i + 1], (--V.nrow - i) * sizeof *R);
}
static struct pkg_queue_job *add(const char *f)
{
	if (pkg_queue_add(&Q, &IO, file(f), 0, &L.now))
		abort();
	return &Q.job[Q.n - 1];
}
static void runs(enum pkg_job_state st, double done)
{
	Q.runs = true;
	Q.job[0].state = st;
	Q.job[0].done = (unsigned long long)(done * 1e9);
	RUN.at = COPY_RUNNING;
}
static enum pks_ev nav(int dx, int dy, bool back, bool ok, bool opt) { return pks_nav(&U, &IN, now, dx, dy, back, ok, opt); }
static enum pks_ev cross(void) { return nav(0, 0, false, true, false); }
static enum pks_ev down(void) { return nav(0, 1, false, false, false); }
static void turn(void) { now += S; pks_turn(&U, &IN, now); now += S; }
static void on(const char *f)           /* the page opened, its focus on that file of the source shown */
{
	pks_open(&U, &IN);
	cross();
	while (strcmp(U.list.file, f))
		if (down() != PKS_EV_MOVED)
			abort();
}
static void close_job(enum pkg_job_state st, enum pkg_reason no, bool maybe, int io)
{
	Q.job[0].maybe = maybe;
	Q.job[0].io = io;
	pkg_queue_out(&Q, 0, st, no);
	Q.last = Q.job[Q.n];
	Q.ended = 0;
	Q.runs = false;
	RUN.at = COPY_IDLE;
}
static const struct pks_row *drawn(const char *f)
{
	static struct pks_row w;
	struct pks_seen s;
	pks_see_row(&IN, (unsigned)(file(f) - R), &s);
	pks_row(&IN, &s, &w);
	return &w;
}
static const struct pks_panel *panel(void)
{
	static struct pks_panel p;
	pks_panel(&U, &IN, &p);
	return &p;
}
static bool says(const char *t)
{
	const struct pks_panel *const p = panel();
	for (unsigned i = 0; i < p->npar; i++)
		if (!strcmp(p->par[i].text, t))
			return true;
	return false;
}
static bool fact(const char *k, const char *v)
{
	const struct pks_panel *const p = panel();
	for (unsigned i = 0; i < p->nfact; i++)
		if (!strcmp(p->fact[i][0], k))
			return !strcmp(p->fact[i][1], v);
	return !v[0];
}
static const char *text0(void) { const struct pks_panel *const p = panel(); return p->npar ? p->par[0].text : "(none)"; }
static struct pks_head HD;
static const char *note(void) { pks_head(&U, &IN, &HD); return HD.note; }
static const char *heading(void) { pks_head(&U, &IN, &HD); return HD.text; }
static bool hint(const char *h) { return !strcmp(pks_hint(&U, &IN), h); }

/* ---- the left list and the heading ---- */

static bool entries(char *why, size_t n)
{
	struct pks_entry e[PKG_SOURCES + 1];
	drive_list();
	WANT(pks_entries(&IN, e) == 2 && !strcmp(e[0].name, "USB drive 1") && !strcmp(e[0].count, "6") && !strcmp(e[1].name, "Console storage") &&
	     !strcmp(e[1].count, "2"), "%u entries with an empty queue", pks_entries(&IN, e));
	add("amber.pkg");
	WANT(pks_entries(&IN, e) == 3 && !strcmp(e[2].name, "Queue") && !strcmp(e[2].count, "1") && e[2].apart, "the Queue is not the last of 3");
	pks_open(&U, &IN);
	WANT(!U.rows && down() == PKS_EV_MOVED && pks_show(&U, &IN) == 1 && down() == PKS_EV_MOVED && U.key == PKS_QUEUE && down() == PKS_EV_NONE &&
	     pks_show(&U, &IN) == -1, "down the left list: entry %d", U.key);
	WANT(cross() == PKS_EV_MOVED && U.rows, "Cross does not enter the queue");
	close_job(PKG_JOB_CANCELLED, PKG_R_NONE, false, 0);
	turn();
	WANT(U.key == 0 && !U.rows && pks_nrow(&U, &IN) == 6, "the queue emptied while it was shown: entry %d", U.key);
	return true;
}
static bool counts(char *why, size_t n)
{
	struct pks_entry e[PKG_SOURCES + 1];
	drive_list();
	V.count[1].known = false;
	pks_entries(&IN, e);
	WANT(!e[1].count[0], "a count not known drawn: \"%s\"", e[1].count);
	return true;
}
static bool counts_more(char *why, size_t n)
{
	struct pks_entry e[PKG_SOURCES + 1];
	struct pks_note o;
	drive_list();
	V.count[0] = (struct pkg_count){ true, true, 256 };
	V.more = true;
	pks_entries(&IN, e);
	WANT(!strcmp(e[0].count, "256+"), "the left list says %s", e[0].count);
	WANT(pks_note_drive(0, 0, &V.count[0], &o) && !strcmp(o.head, "More than 256 packages on USB drive 1"), "the banner: %s", o.head);
	pks_open(&U, &IN);
	WANT(!strcmp(note(), "6 shown. There are more") && !HD.warn && says("More than 6 packages on this drive."), "%s; %s", note(), text0());
	return true;
}
static bool drive_gone(char *why, size_t n)
{
	drive_list();
	on("blue.pkg");
	nav(0, 0, false, false, true);
	V.nsource = 1;
	V.at[0] = PKG_CONSOLE;
	V.nrow = 0;
	V.source = 0;
	turn();
	WANT(U.key == PKG_CONSOLE && !U.rows && !U.menu, "entry %d, its rows %d, options %d", U.key, U.rows, U.menu);
	return true;
}
static bool heads(char *why, size_t n)
{
	drive_list();
	on("amber.pkg");
	WANT(!note()[0] && !strcmp(HD.text, "USB drive 1"), "with nothing to say: %s", note());
	silent(0, true);
	WANT(!strcmp(note(), "Not answering") && HD.warn, "silent: %s", note());
	silent(0, false);
	location(-1);
	WANT(!strcmp(note(), "Location not connected") && HD.warn, "location: %s", note());
	location(1);
	V.reading = 1;
	WANT(!strcmp(note(), "Reading") && !HD.warn, "reading: %s", note());
	return true;
}
static bool heads_unread(char *why, size_t n)
{
	drive_list();
	on("amber.pkg");
	V.unread = true;
	WANT(!strcmp(note(), "Not updated. Trying again") && HD.warn, "with rows: %s", note());
	V.nrow = 0;
	WANT(!note()[0], "with none: %s", note());
	return true;
}
/* the panel beside a source with no row does not repeat its words, nor say another thing */
static bool empty_panel(char *why, size_t n)
{
	fresh();
	pks_open(&U, &IN);
	WANT(says("Files in the drive's root") && panel()->npar == 1, "a drive with none: %s", text0());
	V.unread = true;
	WANT(says("Could not be read."), "one not read: %s", text0());
	silent(0, true);
	WANT(says("Not read yet."), "one that does not answer: %s", text0());
	fresh();
	V.nsource = 1;
	V.at[0] = PKG_CONSOLE;
	pks_open(&U, &IN);
	WANT(says("Files in /data/pkg"), "the console with none: %s", text0());
	return true;
}
static bool empties(char *why, size_t n)
{
	char a[96], b[96];
	fresh();
	pks_open(&U, &IN);
	WANT(pks_empty(&U, &IN, a, b) && !strcmp(a, "No packages found.") &&
	     !strcmp(b, "Put .pkg or .exfat files in the root of a USB drive or in /data/pkg."), "%s %s", a, b);
	WANT(cross() == PKS_EV_NONE && hint(""), "an empty list entered");
	V.unread = true;
	WANT(pks_empty(&U, &IN, a, b) && !strcmp(a, "The packages on this drive could not be read."), "%s", a);
	V.unread = V.known = false;
	WANT(!pks_empty(&U, &IN, a, b) && !strcmp(note(), "Reading"), "not known yet: \"%s\", %s", a, note());
	return true;
}

/* ---- the rows ---- */

static bool names(char *why, size_t n)
{
	drive_list();
	snprintf(R[0].name, sizeof R[0].name, "\xe7\x81\xaf\xe5\x8f\xb0");
	R[1].name[0] = 0;
	snprintf(R[2].name, sizeof R[2].name, "Caf\xc3\xa9 \xc3\x89toile");
	WANT(!strcmp(drawn("amber.pkg")->name, "amber.pkg"), "a name the font cannot draw: %s", drawn("amber.pkg")->name);
	WANT(!strcmp(drawn("blue.pkg")->name, "blue.pkg"), "no name");
	WANT(!strcmp(drawn("cinder.pkg")->name, "Caf\xc3\xa9 \xc3\x89toile"), "a Latin-1 name: %s", drawn("cinder.pkg")->name);
	return true;
}
static bool utf8(char *why, size_t n)
{
	static const char *const bad[] = { "\xc3(", "\x80", "a\xc3", "\xe2\x82", "\xc0\xaf", "\xc1\x81", "\xe0\x83\xa9", "\xed\xa0\x80", "\xf0\x80\x83\xa9",
	                                   "\xf4\x90\x80\x80", "\xf8\x88\x80\x80\x80", "\xff", "a\nb", "\x7f", "\xc2\x85", "  " };
	char out[64], in[64];
	for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
		snprintf(in, sizeof in, "%s", bad[i]);
		WANT(!pks_text(in, sizeof in, out, sizeof out), "number %u taken: \"%s\"", i, out);
	}
	char full[4] = { 'a', 'b', 'c', (char)0xc3 };           /* no end: size alone stops it */
	WANT(!pks_text(full, sizeof full, out, sizeof out) && !strcmp(out, "abc?"), "with no end: %s", out);
	WANT(pks_text("ab\xc3\xa9", 5, out, 4) && !strcmp(out, "ab"), "cut in a character: %s", out);
	return true;
}
static bool values(char *why, size_t n)
{
	drive_list();
	static const struct { const char *f, *v; bool dim; } of[] = { { "amber.pkg", "6.9 GB", false }, { "blue.pkg", "104 GB", false },
		{ "cinder.pkg", "PS4 \xc2\xb7 21.6 GB", false }, { "drift.pkg", "Installed", false }, { "echo.pkg", "Store package", true } };
	for (unsigned i = 0; i < sizeof of / sizeof of[0]; i++)
		WANT(!strcmp(drawn(of[i].f)->value, of[i].v) && drawn(of[i].f)->dim == of[i].dim && drawn(of[i].f)->bar == PKS_BAR_NONE, "%s: %s", of[i].f,
		     drawn(of[i].f)->value);
	static const struct { enum pkg_reason r; const char *v; } no[] = { { PKG_R_ENCRYPTED, "Does not open" }, { PKG_R_DAMAGED, "Damaged" },
		{ PKG_R_UPDATE, "Not supported yet" }, { PKG_R_ADDON, "Not supported yet" }, { PKG_R_IO, "Not read" } };
	for (unsigned i = 0; i < sizeof no / sizeof no[0]; i++) {
		file("echo.pkg")->reason = (unsigned char)no[i].r;
		WANT(!strcmp(drawn("echo.pkg")->value, no[i].v), "reason %u: %s", no[i].r, drawn("echo.pkg")->value);
	}
	file("echo.pkg")->state = PKG_ST_READING;
	WANT(drawn("echo.pkg")->faint && !drawn("echo.pkg")->value[0], "reading");
	add("amber.pkg");
	add("blue.pkg")->total = 1;
	add("harvest.exfat");
	WANT(!strcmp(drawn("amber.pkg")->value, "Next") && drawn("amber.pkg")->place == 1, "the first of a queue that waits: %s", drawn("amber.pkg")->value);
	runs(PKG_JOB_INSTALLING, 2.3);
	WANT(!strcmp(drawn("amber.pkg")->value, "Installing 33%") && drawn("amber.pkg")->bar == 333, "%s, bar %d", drawn("amber.pkg")->value,
	     drawn("amber.pkg")->bar);
	WANT(!strcmp(drawn("blue.pkg")->value, "Next") && !strcmp(drawn("harvest.exfat")->value, "2nd"), "after it: %s, %s", drawn("blue.pkg")->value,
	     drawn("harvest.exfat")->value);
	Q.job[0].state = PKG_JOB_PAUSED;
	WANT(!strcmp(drawn("amber.pkg")->value, "Paused") && drawn("amber.pkg")->bar == 333, "paused");
	Q.job[0].state = PKG_JOB_CHECKING;
	WANT(!strcmp(drawn("amber.pkg")->value, "Checking") && drawn("amber.pkg")->bar == PKS_BAR_MOVES, "checking");
	Q.job[0].state = PKG_JOB_FINISHING;
	WANT(!strcmp(drawn("amber.pkg")->value, "Finishing") && drawn("amber.pkg")->bar == PKS_BAR_MOVES, "finishing");
	static const struct { unsigned p; const char *w; } th[] = { { 3, "3rd" }, { 4, "4th" }, { 11, "11th" }, { 12, "12th" }, { 13, "13th" }, { 21, "21st" },
		{ 22, "22nd" }, { 63, "63rd" } };
	for (unsigned i = 0; i < sizeof th / sizeof th[0]; i++) {
		char w[16];
		pks_place_word(th[i].p, w, sizeof w);
		WANT(!strcmp(w, th[i].w), "place %u: %s", th[i].p, w);
	}
	char z[32];
	pks_size(1600000, z, sizeof z);
	WANT(!strcmp(z, "1.6 MB"), "1.6 MB: %s", z);
	pks_size(999999999, z, sizeof z);
	WANT(!strcmp(z, "1 GB"), "just under 1 GB: %s", z);
	return true;
}
static bool padlock(char *why, size_t n)
{
	drive_list();
	WANT(drawn("echo.pkg")->locked && !drawn("amber.pkg")->locked, "the store package has no padlock");
	return true;
}
static bool follows(char *why, size_t n)
{
	drive_list();
	on("blue.pkg");
	const struct pkg_row a = R[0];
	memmove(&R[1], &R[0], V.nrow++ * sizeof *R);
	R[0] = a;
	snprintf(R[0].file, sizeof R[0].file, "acorn.pkg");
	turn();
	WANT(!strcmp(U.list.file, "blue.pkg") && U.list.row == 2, "one came before it: %s, row %u", U.list.file, U.list.row);
	drop(2);
	turn();
	WANT(!strcmp(U.list.file, "cinder.pkg") && U.list.row == 2 && U.rows, "it went: %s", U.list.file);
	while (V.nrow > 1)
		drop(V.nrow - 1);
	turn();
	WANT(!strcmp(U.list.file, "acorn.pkg") && U.list.row == 0, "all after the first went: %s", U.list.file);
	drive_list();                   /* the queue's rows too */
	add("amber.pkg");
	add("harvest.exfat");
	pks_open(&U, &IN);
	down(), down(), cross(), down();
	WANT(U.jobs.row == 1, "the second job");
	close_job(PKG_JOB_DONE, PKG_R_NONE, false, 0);
	turn();
	WANT(!strcmp(U.jobs.file, "harvest.exfat") && !U.jobs.row, "the first job ended: %s", U.jobs.file);
	return true;
}
static bool top(char *why, size_t n)
{
	for (unsigned rows = 1; rows < 300; rows++)
		for (unsigned sel = 0; sel < rows; sel++) {
			const unsigned t = pks_top(sel, rows);
			WANT(t <= sel && sel < t + PKS_VIEW && (rows <= PKS_VIEW ? !t : t + PKS_VIEW <= rows), "row %u of %u: from %u", sel, rows, t);
		}
	WANT(pks_top(4, 60) == 0 && pks_top(5, 60) == 1 && pks_top(59, 60) == 54, "the place it moves at");
	for (unsigned rows = 1; rows <= PKL_ROWS; rows++)
		for (unsigned sel = 0; sel < rows; sel++) {
			const unsigned t = pkl_top(sel, rows);
			WANT(t <= sel && sel < t + PKL_VIEW && (rows <= PKL_VIEW ? !t : t + PKL_VIEW <= rows), "choice %u of %u: from %u", sel, rows, t);
		}
	return true;
}

/* ---- the panel ---- */

static bool panels(char *why, size_t n)
{
	drive_list();
	on("amber.pkg");
	WANT(!strcmp(panel()->facts, "PS5 game \xc2\xb7 Version 1.00 \xc2\xb7 6.9 GB") && fact("Installs to", "Internal SSD") && fact("Free space", "180 GB") &&
	     !panel()->npar, "ready: %s", panel()->facts);
	on("cinder.pkg");
	WANT(says("It can be installed, but Ariel cannot run PS4 games yet."), "PS4: %s", text0());
	on("drift.pkg");
	WANT(says("Drift Lines is already installed.") && !panel()->nfact, "installed: %s", text0());
	on("echo.pkg");
	WANT(says("This is a PlayStation Store package. Ariel cannot install it.") && panel()->locked, "store: %s", text0());
	file("echo.pkg")->reason = PKG_R_NOT_A_TITLE;
	WANT(says("There is no game in this file that Ariel can start."), "no game: %s", text0());
	on("harvest.exfat");
	WANT(!strcmp(panel()->facts, "Disk image \xc2\xb7 35.7 GB"), "image: %s", panel()->facts);
	for (enum pkg_reason r = PKG_R_STORE; r < PKG_REASONS; r++) {
		char t[PKG_FILE + 200];
		pks_no_text(&IN, &R[0], 0, r, t, sizeof t);
		WANT(t[0] && !strstr(t, "title"), "reason %u: %s", r, t);
	}
	add("amber.pkg");
	runs(PKG_JOB_INSTALLING, 2.3);
	on("amber.pkg");
	WANT(panel()->bar == 333 && !strcmp(panel()->by, "2.3 of 6.9 GB") && !strcmp(panel()->pc, "33%") && says(PKS_GOES) && fact("From", "USB drive 1"),
	     "installing: bar %d, %s, %s", panel()->bar, panel()->by, text0());
	Q.job[0].state = PKG_JOB_PAUSED;
	WANT(says("Paused while playing. It goes on when the game closes."), "paused: %s", text0());
	Q.job[0].state = PKG_JOB_FINISHING;
	WANT(says("It can no longer be cancelled.") && !strcmp(panel()->by, "Finishing"), "finishing: %s", text0());
	silent(0, true);
	on("harvest.exfat");
	WANT(says("USB drive 1 is not answering. Nothing can be installed from it until it does.") && hint("") && drawn("harvest.exfat")->dim &&
	     !strcmp(drawn("harvest.exfat")->value, "35.7 GB"), "a source that does not answer: %s", text0());
	return true;
}
static bool ahead(char *why, size_t n)
{
	drive_list();
	add("blue.pkg");
	runs(PKG_JOB_INSTALLING, 0);
	on("amber.pkg");
	WANT(fact("Free after the queue", "76.4 GB"), "left after 104 GB: %s %s", panel()->fact[1][0], panel()->fact[1][1]);
	L.choice[1].free = L.now.free = 120800000000ull;
	on("cinder.pkg");
	WANT(!strcmp(drawn("cinder.pkg")->value, "Not enough space") && drawn("cinder.pkg")->dim &&
	     says("Not enough space on the internal SSD after the queue: 21.6 GB needed, 16.8 GB free."), "%s", text0());
	return true;
}
static bool sentences(char *why, size_t n)
{
	drive_list();
	L.choice[1].free = L.now.free = 28400000000ull;
	on("blue.pkg");
	WANT(says("Not enough space on the internal SSD: 104 GB needed, 28.4 GB free."), "the SSD: %s", text0());
	L.choice[0].free = 28400000000ull;
	location(0);
	WANT(says("Not enough space on console storage: 104 GB needed, 28.4 GB free."), "the console: %s", text0());
	place(&L.now, "usb1", "x", "FAT", 412, PKG_PLACE_YES);
	WANT(says("USB drive 2 is FAT32: it cannot hold a file of 4 GB or more.") && !strcmp(drawn("blue.pkg")->value, "Too large for FAT32"), "FAT32: %s", text0());
	location(-1);
	WANT(says("The drive for installations is not connected. Connect it or change the Installation Location."), "missing: %s", text0());
	return true;
}

/* ---- confirm ---- */

static bool refuses(char *why, size_t n)
{
	drive_list();
	L.choice[1].free = L.now.free = 28400000000ull;
	add("amber.pkg");
	on("blue.pkg");
	WANT(cross() != PKS_EV_ACT && !U.ask, "one too large starts something");
	static const char *const f[] = { "echo.pkg", "drift.pkg" };
	for (unsigned i = 0; i < 2; i++) {
		on(f[i]);
		WANT(hint("") && cross() == PKS_EV_NONE && !U.ask, "%s starts something", f[i]);
	}
	file("echo.pkg")->state = PKG_ST_READING;
	on("echo.pkg");
	WANT(cross() == PKS_EV_NONE, "one not read yet starts");
	return true;
}
static bool first_asks(char *why, size_t n)
{
	drive_list();
	on("amber.pkg");
	WANT(hint("Install") && cross() == PKS_EV_MOVED && U.ask == PKS_ASK_INSTALL, "the first install does not ask");
	WANT(!strcmp(heading(), "Install Amber Coast?") && !strcmp(pks_ask_row(&U, 0), "Not Now") && hint("Not Now") && fact("Size", "6.9 GB") &&
	     !strcmp(panel()->facts, "PS5 game \xc2\xb7 Version 1.00"), "its words: %s, %s", heading(), panel()->facts);
	WANT(cross() == PKS_EV_MOVED && !U.ask && U.rows, "Not Now");
	cross(), down();
	WANT(cross() == PKS_EV_ACT && U.act == PKS_ADD && U.act_k == 0 && !strcmp(U.act_row.file, "amber.pkg") &&
	     pkg_queue_add(&Q, &IO, &U.act_row, U.act_k, &L.now) == PKG_R_NONE, "Install: act %u", U.act);
	return true;
}
static bool ps4_asks(char *why, size_t n)
{
	drive_list();
	add("amber.pkg");
	on("cinder.pkg");
	WANT(hint("Install") && cross() == PKS_EV_MOVED && U.ask == PKS_ASK_INSTALL && says("It can be installed, but " PKS_PS4), "a PS4 game added at once");
	return true;
}
static bool then_adds(char *why, size_t n)
{
	drive_list();
	add("amber.pkg");
	on("harvest.exfat");
	WANT(hint("Add to Queue") && cross() == PKS_EV_ACT && U.act == PKS_ADD && !strcmp(U.act_row.file, "harvest.exfat"), "a second one asks");
	pks_answer(&U, &IN, PKG_R_BUSY);
	WANT(says("Another task is running. Try again when it ends."), "what the queue answered: %s", text0());
	nav(0, -1, false, false, false);
	WANT(U.refused == PKG_R_NONE, "it stays on another row");
	return true;
}
static bool changes(char *why, size_t n)
{
	drive_list();
	location(-1);
	on("amber.pkg");
	WANT(hint("Change Location") && fact("Installs to", "Not connected") && cross() == PKS_EV_MOVED && U.place.open && !U.ask, "no Change Location");
	WANT(!strcmp(heading(), "Installation Location"), "%s", heading());
	WANT(nav(0, 0, true, false, false) == PKS_EV_MOVED && !U.place.open && U.rows, "back from it");
	return true;
}
/* no room there, or a file too large for its file system: another location, and never an install */
static bool changes_room(char *why, size_t n)
{
	for (unsigned c = 0; c < 4; c++) {
		drive_list();
		if (c & 1)
			place(&L.now, "usb1", "x", "FAT", 412, PKG_PLACE_YES);
		else
			L.choice[1].free = L.now.free = 28400000000ull;
		if (c & 2)
			file("amber.pkg")->size = GB, add("amber.pkg");         /* and with a job in the queue, where Cross adds at once */
		on("blue.pkg");
		WANT(drawn("blue.pkg")->dim && hint("Change Location"), "case %u: %s, \"%s\"", c, drawn("blue.pkg")->value, pks_hint(&U, &IN));
		WANT(cross() == PKS_EV_MOVED && U.place.open && !U.ask && U.act == PKS_NONE, "case %u: it does not open the location's page", c);
	}
	return true;
}
/* the install question's free space: with this package, and with the queue's */
static bool asks_room(char *why, size_t n)
{
	drive_list();
	on("amber.pkg");
	cross();
	WANT(U.ask == PKS_ASK_INSTALL && fact("Free after installing", "174 GB") && fact("Free space", ""), "%s %s", panel()->fact[2][0], panel()->fact[2][1]);
	add("blue.pkg");
	on("cinder.pkg");
	cross();
	WANT(U.ask == PKS_ASK_INSTALL && fact("Free after installing", "54.8 GB") && fact("Free after the queue", ""), "after the queue: %s %s", panel()->fact[2][0],
	     panel()->fact[2][1]);
	nav(0, 0, true, false, false);
	WANT(fact("Free after the queue", "76.4 GB"), "the row: %s %s", panel()->fact[1][0], panel()->fact[1][1]);
	drive_list();
	file("amber.pkg")->size = 0;
	on("amber.pkg");
	cross();
	WANT(U.ask == PKS_ASK_INSTALL && panel()->nfact == 2, "a size that is not known: %s", panel()->fact[2][0]);
	return true;
}
static bool retries(char *why, size_t n)
{
	drive_list();
	add("amber.pkg");
	close_job(PKG_JOB_FAILED, PKG_R_IO, false, 5);
	on("amber.pkg");
	WANT(!strcmp(drawn("amber.pkg")->value, "Failed") && hint("Try Again") && cross() == PKS_EV_MOVED && U.ask == PKS_ASK_INSTALL, "Try Again: %s",
	     pks_hint(&U, &IN));
	Q.failed[0].last.reason = PKG_R_DAMAGED;
	on("amber.pkg");
	WANT(hint("") && cross() == PKS_EV_NONE && drawn("amber.pkg")->dim, "a damaged one tried again");
	return true;
}
static bool lasts(char *why, size_t n)
{
	drive_list();
	add("amber.pkg");
	close_job(PKG_JOB_FAILED, PKG_R_IO, false, 5);
	on("amber.pkg");
	WANT(!strcmp(drawn("amber.pkg")->value, "Failed") && says("The installation stopped: a read or write error (io 5). Nothing was installed."), "%s: %s",
	     drawn("amber.pkg")->value, text0());
	Q.failed[0].last.remove = true;
	WANT(!strcmp(drawn("amber.pkg")->value, "6.9 GB") && says("amber.pkg was not deleted: a read or write error (io 5)."), "a deletion's: %s", text0());
	return true;
}
static struct pkg_queue_job J;
static struct pks_note N;
static const char *told(enum pkg_job_state st, enum pkg_reason r, bool remove);
/* the file replaced, or gone, while its install waited: the banner, and the row while it is still listed; it can be tried again */
static bool changed(char *why, size_t n)
{
	drive_list();
	add("amber.pkg");
	close_job(PKG_JOB_FAILED, PKG_R_CHANGED, false, 0);
	on("amber.pkg");
	WANT(!strcmp(drawn("amber.pkg")->value, "Failed") && says("Amber Coast was not installed: its file was removed or changed.") && hint("Try Again"),
	     "the row: %s", text0());
	WANT(!strcmp(told(PKG_JOB_FAILED, PKG_R_CHANGED, false), "Not installed: its file was removed or changed") && N.mark == PKS_MARK_WARN &&
	     !strcmp(N.head, "Amber Coast"), "the banner: %s", N.text);
	return true;
}
static bool cancels(char *why, size_t n)
{
	drive_list();
	add("amber.pkg");
	add("harvest.exfat");
	runs(PKG_JOB_INSTALLING, 2.3);
	on("amber.pkg");
	WANT(hint("Cancel Installation") && cross() == PKS_EV_MOVED && U.ask == PKS_ASK_CANCEL && !strcmp(heading(), "Cancel installing Amber Coast?") &&
	     !strcmp(pks_ask_row(&U, 0), "Keep Installing") && says("Cancelling deletes what was copied. The package file stays."), "the question: %s", heading());
	down();
	WANT(cross() == PKS_EV_ACT && U.act == PKS_CANCEL && !strcmp(U.act_row.file, "amber.pkg"), "it: act %u", U.act);
	on("harvest.exfat");
	cross();
	WANT(U.ask == PKS_ASK_CANCEL && !strcmp(pks_ask_row(&U, 0), "Keep in Queue") &&
	     says("It leaves the queue. Nothing was copied, and the package file stays."), "one that waits: %s", text0());
	Q.job[0].state = PKG_JOB_FINISHING;
	on("amber.pkg");
	WANT(hint("") && cross() == PKS_EV_NONE && !U.ask, "one that finishes can be cancelled");
	return true;
}
static bool safe(char *why, size_t n)
{
	drive_list();
	on("amber.pkg");
	cross();
	WANT(U.ask && !U.ask_sel, "Install's question opens on Install");
	on("drift.pkg");
	nav(0, 0, false, false, true), down(), cross();
	WANT(U.ask == PKS_ASK_DELETE && !U.ask_sel, "the delete question opens on Delete");
	add("amber.pkg");
	on("amber.pkg");
	cross();
	WANT(U.ask == PKS_ASK_CANCEL && !U.ask_sel, "the cancel question opens on it");
	return true;
}
/* a question, then the state changes under it: it is closed and its answer does nothing */
static bool closes(char *why, size_t n)
{
	for (unsigned c = 0; c < 9; c++) {
		drive_list();
		if (c >= 5)
			add("amber.pkg");
		if (c == 6 || c == 7)
			runs(PKG_JOB_INSTALLING, 1);
		on("amber.pkg");
		if (c == 3 || c == 4)
			nav(0, 0, false, false, true), down();
		cross();
		down();
		WANT(U.ask && U.ask_sel, "case %u: no question", c);
		switch (c) {
		case 0: case 3: drop(0); break;
		case 1: R[0].state = PKG_ST_INSTALLED; break;
		case 2: location(2); break;
		case 4: R[0].state = PKG_ST_INSTALLED; break;
		case 5: runs(PKG_JOB_CHECKING, 0); break;
		case 6: Q.job[0].state = PKG_JOB_FINISHING; break;
		case 7: close_job(PKG_JOB_DONE, PKG_R_NONE, false, 0); break;
		case 8: close_job(PKG_JOB_CANCELLED, PKG_R_NONE, false, 0); break;
		}
		WANT(cross() != PKS_EV_ACT && !U.ask, "case %u: the question answered", c);
	}
	drive_list();                   /* the copy goes on: the question stays */
	add("amber.pkg");
	runs(PKG_JOB_CHECKING, 0);
	on("amber.pkg");
	cross();
	Q.job[0].state = PKG_JOB_INSTALLING;
	turn();
	WANT(U.ask == PKS_ASK_CANCEL, "the cancel question closed as the copy began");
	return true;
}
/* another file under the same name; and what is handed out is the row as it was asked about */
static bool same_file(char *why, size_t n)
{
	for (unsigned c = 0; c < 2; c++) {
		drive_list();
		on("amber.pkg");
		if (c)
			nav(0, 0, false, false, true), down();
		cross();
		down();
		R[0].was.ino += 1000;
		WANT(cross() != PKS_EV_ACT && !U.ask, "%s: another file taken for it", c ? "delete" : "install");
	}
	drive_list();
	on("amber.pkg");
	nav(0, 0, false, false, true), down(), cross(), down();
	const struct pkg_was was = R[0].was;
	WANT(cross() == PKS_EV_ACT && U.act == PKS_DELETE && pkg_was_same(&U.act_row.was, &was), "Delete: act %u", U.act);
	WANT(pkg_queue_delete(&Q, &RUN, &IO, &U.act_row, U.act_k) == PKG_R_NONE && Q.job[0].remove, "the queue refuses the copy");
	return true;
}
static bool settles(char *why, size_t n)
{
	drive_list();
	file("amber.pkg")->state = PKG_ST_READING;
	on("amber.pkg");
	file("amber.pkg")->state = PKG_ST_READY;
	WANT(cross() == PKS_EV_NONE && !U.ask, "it became ready under a confirm");
	now += PKS_SETTLE_NS - 1;
	WANT(cross() == PKS_EV_NONE, "before the time is over");
	now += 1;
	WANT(cross() == PKS_EV_MOVED && U.ask, "after it");
	drive_list();
	add("amber.pkg");
	on("harvest.exfat");
	location(2);
	WANT(cross() == PKS_EV_NONE, "the location became another under a confirm");
	drive_list();
	on("amber.pkg");
	drop(0);
	WANT(cross() == PKS_EV_NONE, "its file went under a confirm");
	WANT(down() == PKS_EV_MOVED && cross() != PKS_EV_NONE, "a row the user moved to waits");
	return true;
}

/* ---- the options ---- */

static bool deletes(char *why, size_t n)
{
	struct pks_option o[PKS_OPTIONS];
	drive_list();
	add("amber.pkg");
	on("amber.pkg");
	nav(0, 0, false, false, true);
	WANT(U.menu && hint("Open") && pks_options(&U, &IN, o) && !strcmp(o[0].label, "Installation Location") && !strcmp(o[1].label, "Delete Package File"),
	     "the options");
	WANT(o[1].off && !strcmp(o[1].value, "In the queue"), "of one that waits: %s", o[1].value);
	down();
	WANT(cross() == PKS_EV_NONE && !U.ask, "the file of a job deleted");
	runs(PKG_JOB_INSTALLING, 1);
	pks_options(&U, &IN, o);
	WANT(!strcmp(o[1].value, "Installing"), "of the one that runs: %s", o[1].value);
	on("drift.pkg");
	pks_options(&U, &IN, o);
	WANT(o[1].off && !strcmp(o[1].value, "Busy"), "of another while it runs: %s", o[1].value);
	drive_list();
	drive(0, "ntfs3");
	on("drift.pkg");
	pks_options(&U, &IN, o);
	WANT(o[1].off && !strcmp(o[1].value, "Read only"), "on NTFS: %s", o[1].value);
	drive(0, "vfat");
	pks_options(&U, &IN, o);
	WANT(!o[1].off, "on FAT: %s", o[1].value);
	nav(0, 0, false, false, true);
	WANT(cross() == PKS_EV_MOVED && U.place.open && !U.menu, "Installation Location");
	return true;
}
static bool busy(char *why, size_t n)
{
	const char *const end = "Files can be deleted when nothing is being installed.", *const task = "Files can be deleted when the task that is running ends.";
	drive_list();
	add("amber.pkg");
	runs(PKG_JOB_INSTALLING, 1);
	on("drift.pkg");
	WANT(!says(end), "said with the options closed");
	nav(0, 0, false, false, true);
	WANT(says("Drift Lines is already installed.") && says(end), "an installation: %s", text0());
	down();
	WANT(says(end) && hint(""), "with that item focused");
	on("amber.pkg");
	nav(0, 0, false, false, true);
	WANT(!says(end) && !says(task), "of the job's own file, which says Installing");
	Q.job[0].remove = true;
	Q.job[0].state = PKG_JOB_DELETING;
	on("drift.pkg");
	nav(0, 0, false, false, true);
	WANT(says(task) && !says(end), "a deletion");
	drive_list();
	RUN.at = COPY_RUNNING;
	on("drift.pkg");
	nav(0, 0, false, false, true);
	WANT(says(task) && !says(end), "a task of Storage's");
	RUN.at = COPY_IDLE;
	WANT(!says(end) && !says(task), "with nothing that runs");
	return true;
}
static bool delete_undo(char *why, size_t n)
{
	drive_list();
	on("amber.pkg");
	nav(0, 0, false, false, true), down(), cross();
	const struct pks_panel *const p = panel();
	WANT(p->npar == 2 && !p->par[0].ink && !strcmp(p->par[1].text, "This cannot be undone.") && p->par[1].ink, "%s, ink %d", p->par[1].text, p->par[1].ink);
	return true;
}
static bool delete_names(char *why, size_t n)
{
	drive_list();
	on("drift.pkg");
	nav(0, 0, false, false, true), down(), cross();
	WANT(!strcmp(heading(), "Delete drift.pkg?") && !strcmp(panel()->head, "drift.pkg") && !strcmp(pks_ask_row(&U, 0), "Keep") &&
	     says("Deletes this file from USB drive 1 and frees 48.2 GB. The installed game, Drift Lines, stays."), "%s %s", heading(),
	     text0());
	return true;
}
static bool delete_stays(char *why, size_t n)
{
	drive_list();
	on("amber.pkg");
	nav(0, 0, false, false, true), down(), cross();
	WANT(says("Deletes this file from USB drive 1 and frees 6.9 GB."), "nothing was installed from it: %s", text0());
	return true;
}

/* ---- the location ---- */

static bool loc_rows(char *why, size_t n)
{
	struct pkl_row w[PKL_ROWS];
	drive_list();
	WANT(pkl_rows(&L, w) == 5 && !strcmp(w[1].name, "Internal SSD") && !strcmp(w[1].value, "180 GB free") && w[1].now && !w[0].now &&
	     !strcmp(w[2].name, "USB drive 1 \xc2\xb7 exFAT"), "the choices, or the current one not marked");
	struct pkl_ui p;
	pkl_open(&p, &L);
	WANT(p.sel == 1 && !pkl_hint(&p, &L)[0] && pkl_nav(&p, &L, now, 0, 0, false, true) == PKS_EV_NONE, "it opens on row %u", p.sel);
	WANT(pkl_nav(&p, &L, now, 0, 1, false, false) == PKS_EV_MOVED && pkl_nav(&p, &L, now, 0, 0, false, true) == PKS_EV_ACT &&
	     !strcmp(p.pick.target, "usb0"), "USB drive 1 not chosen");
	pkl_answer(&p, PKG_R_IO);
	WANT(p.open, "it closes on a no");
	pkl_answer(&p, PKG_R_NONE);
	WANT(!p.open, "it stays once taken");
	return true;
}
static bool loc_next(char *why, size_t n)
{
	struct pks_panel p;
	struct pkl_ui u;
	drive_list();
	on("harvest.exfat");
	nav(0, 0, false, false, true), cross();
	WANT(U.place.open && !says(PKS_NEXT), "said with an empty queue");
	add("amber.pkg");
	for (unsigned i = 0; i < 3; i++, down())
		WANT(says(PKS_NEXT), "row %u with a job: %s", U.place.sel, text0());
	location(-1);
	pkl_open(&u, &L);
	pkl_panel(&u, &L, true, &p);
	WANT(p.npar == 2 && p.par[0].ink && !strcmp(p.par[1].text, PKS_NEXT), "the one that is not there: %u paragraphs", p.npar);
	return true;
}
static bool loc_off(char *why, size_t n)
{
	drive_list();
	struct pkl_row w[PKL_ROWS];
	struct pkl_ui p;
	pkl_rows(&L, w);
	WANT(!strcmp(w[3].value, "Not answering") && !strcmp(w[4].value, "Read only"), "why: %s, %s", w[3].value, w[4].value);
	pkl_open(&p, &L);
	for (unsigned i = 2; i < 5; i++) {
		pkl_nav(&p, &L, now, 0, 1, false, false);
		WANT(i == 2 || (w[i].off && pkl_nav(&p, &L, now, 0, 0, false, true) == PKS_EV_NONE), "%s chosen", w[i].name);
	}
	return true;
}
static bool loc_gone(char *why, size_t n)
{
	struct pkl_row w[PKL_ROWS];
	struct pks_panel p;
	char v[48];
	drive_list();
	location(-1);
	WANT(pkl_rows(&L, w) == 6 && !strcmp(w[5].name, "The drive for installations") && !strcmp(w[5].value, "Not connected") && w[5].off && w[5].now,
	     "the one that is not there: %s", w[5].name);
	WANT(pkl_storage(&L, v, sizeof v, &p) && !strcmp(v, "Not connected") && p.par[0].ink, "Storage's row: %s", v);
	return true;
}
static bool loc_early(char *why, size_t n)
{
	struct pkl_row w[PKL_ROWS];
	struct pks_panel p;
	char v[48];
	drive_list();
	location(-1);
	L.known = false;
	WANT(pkl_rows(&L, w) == 5, "a row for one that may be there");
	WANT(!pkl_storage(&L, v, sizeof v, &p) && !strcmp(v, "Checking"), "Storage's row: %s", v);
	on("amber.pkg");
	WANT(!note()[0] && hint("") && fact("Installs to", "Checking") && says(PKS_LOOKING), "the installer: %s", note());
	return true;
}

/* a game open behind Home: what is not read is paused, not going on */
static bool held(char *why, size_t n)
{
	struct pks_panel p;
	char v[48];
	bool ok = true;
	drive_list();
	location(-1);
	L.known = false;
	pks_title = true;
	on("amber.pkg");
	ok &= !pkl_storage(&L, v, sizeof v, &p) && !strcmp(v, "Paused") && fact("Installs to", "Paused") && says(PKS_PAUSED ".") && !says(PKS_LOOKING);
	V.known = false;
	ok &= !strcmp(note(), PKS_PAUSED);
	pks_title = false;
	ok &= !strcmp(note(), "Reading");
	WANT(ok, "%s, %s", v, note());
	return true;
}

/* ---- the notifications ---- */

static const char *told(enum pkg_job_state st, enum pkg_reason r, bool remove)
{
	J = (struct pkg_queue_job){ .state = st, .reason = (unsigned char)r, .io = 5, .remove = remove, .file = "amber.pkg", .name = "Amber Coast" };
	snprintf(J.target, sizeof J.target, "%s", remove ? "" : "ext1");
	pks_note_end(&J, &N);
	return N.text;
}
static bool ends(char *why, size_t n)
{
	WANT(!strcmp(told(PKG_JOB_DONE, 0, false), "Installed on the internal SSD") && !strcmp(N.head, "Amber Coast") && N.mark == PKS_MARK_ICON, "%s", N.text);
	WANT(!strcmp(told(PKG_JOB_CANCELLED, 0, false), "Installation cancelled: nothing was kept"), "%s", N.text);
	WANT(!strcmp(told(PKG_JOB_FAILED, PKG_R_DAMAGED, false), "Not installed: the package is damaged or incomplete") && N.mark == PKS_MARK_WARN, "%s", N.text);
	WANT(!strcmp(told(PKG_JOB_FAILED, PKG_R_IO, false), "Not installed: a read or write error (io 5)"), "%s", N.text);
	WANT(!strcmp(told(PKG_JOB_FAILED, PKG_R_SOURCE, false), "Not installed: USB drive 1 was removed"), "%s", N.text);
	WANT(!strcmp(told(PKG_JOB_FAILED, PKG_R_NO_SPACE, false), "Not installed: not enough space on the internal SSD"), "%s", N.text);
	for (enum pkg_reason r = PKG_R_STORE; r <= PKG_R_CHANGED; r++)
		for (enum pkg_reason q = PKG_R_STORE; q < r; q++) {
			char a[240];
			snprintf(a, sizeof a, "%s", told(PKG_JOB_FAILED, r, false));
			WANT(strcmp(a, told(PKG_JOB_FAILED, q, false)), "reasons %u and %u say the same: %s", r, q, a);
		}
	return true;
}
static bool ends_maybe(char *why, size_t n)
{
	told(PKG_JOB_FAILED, PKG_R_IO, false);
	J.maybe = true;
	pks_note_end(&J, &N);
	WANT(!strcmp(N.text, "Interrupted at its end: look in the Library") && N.mark == PKS_MARK_WARN, "%s", N.text);
	told(PKG_JOB_FAILED, PKG_R_IO, true);
	J.maybe = true;
	pks_note_end(&J, &N);
	WANT(!strcmp(N.text, "Deleting amber.pkg did not finish. Look in the list: it may still be there."), "%s", N.text);
	drive_list();
	add("amber.pkg");
	close_job(PKG_JOB_FAILED, PKG_R_IO, true, 0);
	on("amber.pkg");
	WANT(!strcmp(drawn("amber.pkg")->value, "Interrupted") && says("The installation was cut at its end. Look in the library: Amber Coast may be there."),
	     "the row: %s", text0());
	return true;
}
static bool last_room(char *why, size_t n)
{
	drive_list();
	add("amber.pkg");
	close_job(PKG_JOB_FAILED, PKG_R_NO_SPACE, false, 0);
	on("amber.pkg");
	WANT(says("The installation stopped: there was not enough space. Nothing was installed."), "with no figures: %s", text0());
	Q.failed[0].last.needed = 6900000000ull;
	Q.failed[0].last.free = 3200000000ull;
	static const struct { const char *is, *said; } of[] = { { "Internal SSD", "the internal SSD" }, { "Console storage", "console storage" }, { "USB drive 2", "USB drive 2" } };
	for (unsigned i = 0; i < 3; i++) {
		char t[200];
		snprintf(Q.failed[0].last.location, sizeof Q.failed[0].last.location, "%s", of[i].is);
		snprintf(t, sizeof t, "Not enough space on %s: 6.9 GB needed, 3.2 GB free.", of[i].said);
		WANT(says(t), "%s: %s", of[i].is, text0());
	}
	return true;
}
static bool loc_unread(char *why, size_t n)
{
	struct pkl_row w[PKL_ROWS];
	struct pks_panel p;
	struct pkl_ui u;
	char v[48];
	drive_list();
	location(-1);
	L.unread = true;
	WANT(pkl_rows(&L, w) == 5, "a row for a drive that is not missing: %s", w[5].name);
	WANT(pkl_storage(&L, v, sizeof v, &p) && !strcmp(v, "Not read") && p.par[0].ink && !strcmp(p.par[0].text, "The location could not be read. Choose one."),
	     "Storage's row: %s; %s", v, p.par[0].text);
	pkl_open(&u, &L);
	pkl_panel(&u, &L, false, &p);
	bool told = false;
	for (unsigned i = 0; i < p.npar; i++)
		told |= !strcmp(p.par[i].text, PKS_NO_LOC);
	WANT(told && pkl_nav(&u, &L, now, 0, 0, false, true) == PKS_EV_ACT && !strcmp(u.pick.target, "console"), "the choices: one is not chosen at once");
	on("amber.pkg");
	WANT(!strcmp(note(), "Location not read") && HD.warn && hint("Change Location") && fact("Installs to", "Not read") && says(PKS_NO_LOC), "the installer: %s; %s",
	     note(), text0());
	L.unread = false;
	WANT(!strcmp(note(), "Location not connected"), "one that is absent: %s", note());
	return true;
}
static bool posts(char *why, size_t n)
{
	static struct notif_store s;
	notif_init(&s, NOTIF_DISPLAY_MS);
	const struct { enum pkg_job_state st; enum pkg_reason r; bool remove; unsigned mark; const char *head, *source; } of[] = {
		{ PKG_JOB_DONE, 0, false, NOTIF_M_ICON, "Amber Coast", "PPSA00101" }, { PKG_JOB_CANCELLED, 0, false, NOTIF_M_TYPE, "Amber Coast", "" },
		{ PKG_JOB_FAILED, PKG_R_IO, false, NOTIF_M_WARN, "Amber Coast", "" }, { PKG_JOB_DONE, 0, true, NOTIF_M_TYPE, "", "" },
		{ PKG_JOB_FAILED, PKG_R_BUSY, true, NOTIF_M_WARN, "", "" } };
	for (unsigned i = 0; i < sizeof of / sizeof of[0]; i++) {
		told(of[i].st, of[i].r, of[i].remove);
		const struct notif *const e = notif_find(&s, pks_note_post(&s, &N, NOTIF_T_COPIES, "PPSA00101", now));
		WANT(e && e->mark == of[i].mark && !strcmp(e->title, of[i].head) && !strcmp(e->source, of[i].source) && !strcmp(e->text, N.text), "end %u: mark %u, \"%s\" of \"%s\"",
		     i, e ? e->mark : 99u, e ? e->title : "", e ? e->source : "");
	}
	told(PKG_JOB_FAILED, PKG_R_BUSY, true);
	N.text[0] = 0;
	while (strlen(N.text) + 2 < sizeof N.text)
		strcat(N.text, "\xc3\xa9");
	const struct notif *const e = notif_find(&s, pks_note_post(&s, &N, NOTIF_T_COPIES, "", now));
	WANT(e && strlen(e->text) == NOTIF_TEXT_MAX - 2, "a long text cut inside a character: %zu bytes", e ? strlen(e->text) : 0);
	return true;
}
static bool ends_open(char *why, size_t n)
{
	told(PKG_JOB_DONE, 0, false);
	snprintf(J.target, sizeof J.target, "usb1");
	J.win.at = COPY_WIN_OPEN;
	pks_note_end(&J, &N);
	WANT(!strcmp(N.text, "Amber Coast was installed, but USB drive 2 is still open: turn the console off before removing it") && !N.head[0] &&
	     N.mark == PKS_MARK_WARN, "installed: %s", N.text);
	told(PKG_JOB_DONE, 0, true);
	J.win.at = COPY_WIN_OPEN;
	pks_note_end(&J, &N);
	WANT(!strcmp(N.text, "amber.pkg was deleted, but USB drive 1 is still open: turn the console off before removing it"), "deleted: %s", N.text);
	return true;
}
static bool ends_delete(char *why, size_t n)
{
	static const struct { enum pkg_job_state s; enum pkg_reason r; const char *t; } of[] = {
		{ PKG_JOB_DONE, PKG_R_NONE, "amber.pkg deleted from USB drive 1" }, { PKG_JOB_CANCELLED, PKG_R_NONE, "amber.pkg was not deleted." },
		{ PKG_JOB_FAILED, PKG_R_CHANGED, "amber.pkg was not deleted: it was removed or changed." },
		{ PKG_JOB_FAILED, PKG_R_READ_ONLY, "amber.pkg was not deleted: USB drive 1 cannot be written." },
		{ PKG_JOB_FAILED, PKG_R_SOURCE, "amber.pkg was not deleted: USB drive 1 is not connected or does not answer." },
		{ PKG_JOB_FAILED, PKG_R_BUSY, "amber.pkg was not deleted: another task is running. Try again when it ends." },
		{ PKG_JOB_FAILED, PKG_R_IO, "amber.pkg was not deleted: a read or write error (io 5)." } };
	for (unsigned i = 0; i < sizeof of / sizeof of[0]; i++)
		WANT(!strcmp(told(of[i].s, of[i].r, true), of[i].t), "%s", N.text);
	told(PKG_JOB_FAILED, PKG_R_SOURCE, true);
	J.source = PKG_CONSOLE;
	pks_note_end(&J, &N);
	WANT(strstr(N.text, ": console storage is not"), "in a sentence: %s", N.text);
	memset(J.file, 'a', PKG_FILE - 1);
	for (unsigned i = 1; i + 2 < PKG_FILE; i += 2)
		memcpy(J.file + i, "\xc3\xa9", 2);
	pks_note_end(&J, &N);
	WANT(strlen(N.text) < 180 && strstr(N.text, "\xc3\xa9 was not deleted"), "a long file name: %s", N.text);
	return true;
}
/* a banner holds about 56 characters: what happened to the file is within them, and its extension is seen */
static bool ends_name(char *why, size_t n)
{
	told(PKG_JOB_DONE, PKG_R_NONE, true);
	snprintf(J.file, sizeof J.file, "%s", "UP0000-SAMPLE00001_00-AMBERCOAST000000-A0100-V0100.pkg");
	pks_note_end(&J, &N);
	WANT(!strcmp(N.text, "UP0000-SAM...0-V0100.pkg deleted from USB drive 1"), "%s", N.text);
	snprintf(J.file, sizeof J.file, "%s", "exactly-24-characters.pk");
	pks_note_end(&J, &N);
	WANT(!strcmp(N.text, "exactly-24-characters.pk deleted from USB drive 1"), "a name that fits: %s", N.text);
	return true;
}
static bool banner(char *why, size_t n)
{
	struct pkg_count c = { true, false, 11 };
	WANT(pks_note_drive(0, 0, &c, &N) && !strcmp(N.head, "11 packages on USB drive 1") && N.mark == PKS_MARK_USB &&
	     !strcmp(N.text, "Settings\xc2\xa0> Debug Settings\xc2\xa0> Game\xc2\xa0> Package Installer"), "%s", N.head);
	c.n = 1;
	WANT(pks_note_drive(2, 0, &c, &N) && !strcmp(N.head, "1 package on USB drive 3"), "one: %s", N.head);
	c.n = 0;
	WANT(!pks_note_drive(0, 0, &c, &N), "a drive with none is told");
	c = (struct pkg_count){ false, false, 4 };
	WANT(!pks_note_drive(0, 0, &c, &N), "one not counted yet is told");
	return true;
}

static bool banner_both(char *why, size_t n)
{
	struct pkg_count c = { true, false, 11 };
	WANT(pks_note_drive(0, 3, &c, &N) && !N.head[0] && !strcmp(N.text, "3 games and 11 packages on USB drive 1") && N.mark == PKS_MARK_USB, "%s%s", N.head, N.text);
	c = (struct pkg_count){ true, true, 256 };
	WANT(pks_note_drive(1, 1, &c, &N) && !strcmp(N.text, "1 game and more than 256 packages on USB drive 2"), "%s", N.text);
	c.n = 0;
	WANT(!pks_note_drive(0, 3, &c, &N), "games alone are told here");
	return true;
}

/* ---- the random run ---- */

static uint32_t rnd(uint32_t n)
{
	static uint64_t x = 88172645463325252ull;
	x ^= x << 13, x ^= x >> 7, x ^= x << 17;
	return (uint32_t)(x >> 32) % n;
}
static bool drawable(const char *s, size_t size)
{
	char out[PKG_FILE + 256];
	return strnlen(s, size) < size && (!s[0] || pks_text(s, size, out, sizeof out)) && !strchr(s, '\n');
}
static void rnd_name(char *out, size_t n)
{
	static const char *const bit[] = { "Amber", " ", "\xc3\xa9", "\xe7\x81\xaf", "\xc3", "\xff", "\xf0\x9f", "Vale", "\n", "\xe2\x82", "7", "Long Orchard Song" };
	size_t k = 0;
	out[0] = 0;
	for (unsigned i = rnd(rnd(8) ? 5 : 60); i--;) {
		const char *const b = bit[rnd(rnd(3) ? 2 : sizeof bit / sizeof bit[0])];
		if (k + strlen(b) >= n)
			break;
		memcpy(out + k, b, strlen(b) + 1);
		k += strlen(b);
	}
}
static void rnd_row(struct pkg_row *r)
{
	memset(r, 0, sizeof *r);
	snprintf(r->file, sizeof r->file, "%c%u.pkg", 'a' + (int)rnd(4), rnd(6));
	if (!rnd(20))
		rnd_name(r->file + strlen(r->file), sizeof r->file - 32);
	rnd_name(r->name, sizeof r->name);
	rnd_name(r->version, sizeof r->version);
	if (rnd(2))
		snprintf(r->title_id, sizeof r->title_id, "TEST%05u", rnd(20));
	r->size = rnd(4) ? rnd(200) * GB / 2 : rnd(4) ? rnd(3000000) : ~0ull - rnd(9);
	r->platform = (unsigned char)rnd(3);
	r->kind = (unsigned char)rnd(PKG_K_IMAGE + 1);
	r->state = (unsigned char)(rnd(2) ? PKG_ST_READY : rnd(PKG_ST_QUEUED));
	r->reason = (unsigned char)(r->state == PKG_ST_REFUSED ? 1 + rnd(PKG_REASONS - 1) : 0);
	r->locked = rnd(2);
	r->io = (int)rnd(40);
	r->icon = (int)rnd(30) - 1;
	r->was = (struct pkg_was){ rnd(20) != 0, rnd(3), { r->size, 1, 0 } };
}
static void rnd_rows(void)
{
	V.nrow = rnd(8) ? rnd(9) : rnd(100) ? rnd(30) : PKG_ROWS;
	for (unsigned i = 0; i < V.nrow; i++)
		rnd_row(&R[i]);
	for (unsigned i = 1; i < V.nrow; i++)   /* a folder has a name once */
		for (unsigned k = 0; k < i; k++)
			if (!strcmp(R[i].file, R[k].file))
				snprintf(R[i].file, sizeof R[i].file, "n%u-%u.pkg", i, rnd(3));
	V.reading = rnd(3) ? 0 : rnd(V.nrow + 1);
	V.known = V.nrow || rnd(2);
	V.unread = !rnd(5);
	V.more = !rnd(9);
}
static void rnd_sources(void)
{
	V.nsource = 0;
	for (int k = 0; k < PKG_SOURCES; k++) {
		IO.s[k].mounted = rnd(3) != 0;
		snprintf(IO.s[k].type, sizeof IO.s[k].type, "%s", k == SLOW_SSD ? "ext4" : rnd(3) ? "exfat" : rnd(2) ? "vfat" : "ntfs3");
		if (k == PKG_CONSOLE || IO.s[k].mounted) {
			V.count[V.nsource] = (struct pkg_count){ rnd(3) != 0, !rnd(5), rnd(PKG_ROWS + 1) };
			V.at[V.nsource++] = (unsigned char)k;
		}
	}
	if (!rnd(50))
		V.nsource = 0;                  /* before the list's first turn */
	V.source = V.nsource ? rnd(V.nsource) : 0;
}
static void rnd_location(void)
{
	static const char *const t[] = { "console", "ext1", "usb0", "usb1", "usb2", "usb3", "usb4", "usb5", "usb6", "usb7" };
	L.n = rnd(30) ? 1 + rnd(PKG_LOC_MAX) : 0;
	for (unsigned i = 0; i < L.n; i++) {
		place(&L.choice[i], t[i], "a name", rnd(4) ? "exFAT" : "FAT", rnd(300), rnd(3) ? PKG_PLACE_YES : (enum pkg_place_can)rnd(3));
		L.choice[i].id = i ? 1 + rnd(3) : 0;
	}
	L.known = rnd(5) != 0;
	L.at = (int)rnd(L.n + 1) - 1;
	location(L.at);
	if (L.at < 0 && rnd(3) == 0)
		L.now.can = PKG_PLACE_NOT_ANSWERING;
	if (L.at < 0 && !rnd(3))
		snprintf(L.now.target, sizeof L.now.target, "%s", t[1 + rnd(9)]);
}
static void rnd_queue(void)
{
	if (Q.n && !Q.runs && !rnd(3)) {
		Q.runs = true;
		Q.job[0].state = Q.job[0].remove ? PKG_JOB_DELETING : PKG_JOB_CHECKING;
		RUN.at = COPY_RUNNING;
	} else if (Q.runs && rnd(4)) {
		static const enum pkg_job_state st[] = { PKG_JOB_CHECKING, PKG_JOB_INSTALLING, PKG_JOB_FINISHING, PKG_JOB_PAUSED };
		Q.job[0].state = Q.job[0].remove ? rnd(2) ? PKG_JOB_DELETING : PKG_JOB_PAUSED : st[rnd(4)];
		Q.job[0].done = rnd(3) ? Q.job[0].total / (1 + rnd(9)) : ~0ull;
	} else if (Q.n) {
		close_job((enum pkg_job_state)(PKG_JOB_DONE + rnd(3)), (enum pkg_reason)(1 + rnd(PKG_REASONS - 1)), rnd(2), (int)rnd(40));
	}
	if (!Q.runs)
		RUN.at = rnd(6) ? COPY_IDLE : COPY_RUNNING;
}

/* the struct after a turn or an input */
static const char *valid(void)
{
	struct pks_entry e[PKG_SOURCES + 1];
	struct pkl_row w[PKL_ROWS];
	const unsigned ne = pks_entries(&IN, e), n = pks_nrow(&U, &IN);
	bool there = !ne && U.key == PKS_NOWHERE;
	if (!U.open)
		return NULL;
	for (unsigned i = 0; i < ne; i++)
		there |= e[i].key == U.key;
	if (!there)
		return "the entry shown is not in the left list";
	if (U.rows && !n)
		return "the focus in rows that are not there";
	if (n && pks_sel(&U) >= n)
		return "the focus past the last row";
	if (n && strcmp(U.key == PKS_QUEUE ? U.jobs.file : U.list.file, U.key == PKS_QUEUE ? Q.job[U.jobs.row].file : R[U.list.row].file))
		return "the focus is not its file's row";
	if ((U.ask || U.menu || U.place.open) + (U.ask && U.menu) + (U.ask && U.place.open) + (U.menu && U.place.open) > 1)
		return "two things open";
	if ((U.ask || U.menu) && !U.rows)
		return "a question or options over no row";
	if (U.menu && U.key == PKS_QUEUE)
		return "options in the queue";
	if (U.ask_sel > 1 || U.menu_sel > 1)
		return "an answer that is not there";
	if (U.ask && !pks_stands(&U, &IN))
		return "a question about nothing";
	if (U.place.open) {
		const unsigned nl = pkl_rows(&L, w);
		if (nl ? U.place.sel >= nl : U.place.sel)
			return "the location's focus past its rows";
		if (nl && w[U.place.sel].choice >= 0 && strcmp(L.choice[w[U.place.sel].choice].target, U.place.target))
			return "the location's focus is not its row";
	}
	return NULL;
}
/* every text of the page as it is now */
static const char *texts(void)
{
	static struct pks_row w;
	static struct pks_seen s;
	struct pks_option o[PKS_OPTIONS];
	char a[96], b[96];
	pks_head(&U, &IN, &HD);
	if (!HD.text[0] || !drawable(HD.text, sizeof HD.text) || !drawable(HD.note, sizeof HD.note))
		return "the heading";
	pks_empty(&U, &IN, a, b);
	pks_options(&U, &IN, o);
	const struct pks_panel *const p = panel();
	if (!p->head[0] || !drawable(p->head, sizeof p->head) || !drawable(p->facts, sizeof p->facts) || !drawable(p->by, sizeof p->by))
		return "the panel's head";
	if (p->bar < PKS_BAR_MOVES || p->bar > 1000)
		return "the panel's bar";
	for (unsigned i = 0; i < p->npar; i++)
		if (!p->par[i].text[0] || !drawable(p->par[i].text, sizeof p->par[i].text))
			return "a paragraph";
	const unsigned n = pks_nrow(&U, &IN);
	for (unsigned i = pks_top(pks_sel(&U), n), k = 0; i < n && k < PKS_VIEW + 1; i++, k++) {
		pks_see(&U, &IN, i, &s);
		pks_row(&IN, &s, &w);
		if (!drawable(w.name, sizeof w.name) || !drawable(w.value, sizeof w.value) || w.bar < PKS_BAR_MOVES || w.bar > 1000 || (!w.value[0] && !w.faint))
			return "a row";
	}
	return NULL;
}
static unsigned long acts[PKS_SET + 1], asked;
/* what the page asked for, done: it must be possible, and what the queue says too */
static const char *act(void)
{
	const struct pkg_row *const r = &U.act_row;
	const int job = U.act == PKS_SET ? -1 : pkg_queue_find(&Q, U.act_k, r->file), i = U.act == PKS_SET ? -1 : pks_find(&IN, U.act_k, r->file);
	acts[U.act]++;
	if ((U.act == PKS_ADD || U.act == PKS_DELETE) && (i < 0 || !pkg_was_same(&R[i].was, &r->was)))
		return "an act on a file that is not there";
	switch (U.act) {
	case PKS_ADD:
		if (pkg_queue_add(&Q, &IO, r, U.act_k, &L.now))
			return "the queue refuses what was offered";
		pks_answer(&U, &IN, rnd(9) ? PKG_R_NONE : (enum pkg_reason)rnd(PKG_REASONS));
		return NULL;
	case PKS_DELETE:
		if (pkg_queue_delete(&Q, &RUN, &IO, r, U.act_k))
			return "the queue refuses a deletion that was offered";
		pks_answer(&U, &IN, rnd(9) ? PKG_R_NONE : (enum pkg_reason)rnd(PKG_REASONS));
		return NULL;
	case PKS_CANCEL:
		if (job < 0 || Q.job[job].state == PKG_JOB_FINISHING || Q.job[job].state == PKG_JOB_DELETING)
			return "a cancel of what cannot be cancelled";
		if (!job)
			close_job(PKG_JOB_CANCELLED, PKG_R_NONE, false, 0);
		else
			pkg_queue_out(&Q, (unsigned)job, PKG_JOB_CANCELLED, PKG_R_NONE), Q.ended = 0;
		return NULL;
	case PKS_SET:
		if (U.place.pick.can != PKG_PLACE_YES)
			return "a location that cannot be chosen";
		if (rnd(3))
			for (unsigned k = 0; k < L.n; k++)
				if (!strcmp(L.choice[k].target, U.place.pick.target))
					location((int)k);
		pks_answer(&U, &IN, rnd(3) ? PKG_R_NONE : PKG_R_IO);
		return NULL;
	default:
		return "no act";
	}
}
static bool random_run(char *why, size_t n)
{
	fresh();
	memset(acts, 0, sizeof acts);
	asked = 0;
	memset(&U, 0, sizeof U);
	for (unsigned long i = 0; i < steps; i++) {
		const char *bad = NULL;
		if (!U.open || !rnd(2000))
			pks_open(&U, &IN);
		now += rnd(3) ? 20000000 : S;
		if (!rnd(12)) {
			switch (rnd(10)) {
			case 0: rnd_sources(); rnd_rows(); break;
			case 1: rnd_rows(); break;
			case 2: case 3: rnd_location(); break;
			case 4: silent((int)rnd(9), rnd(4) == 0); break;
			case 5: if (V.nrow) rnd_row(&R[rnd(V.nrow)]); break;
			case 6: if (V.nrow) drop(rnd(V.nrow)); break;
			default: rnd_queue(); break;
			}
			for (unsigned a = 0; a < V.nrow; a++)   /* case 5 can bring a second of one name */
				for (unsigned b = a + 1; b < V.nrow && V.nrow < 40; b++)
					if (!strcmp(R[a].file, R[b].file))
						drop(b--);
		}
		const int show = pks_show(&U, &IN);
		if (show >= 0) {
			if (show >= (int)V.nsource)
				bad = "a source that is not there asked for";
			V.source = (unsigned)show;
			rnd_rows();
		}
		if (rnd(3)) {
			pks_turn(&U, &IN, now);
			bad = bad ? bad : valid();
		}
		const unsigned k = rnd(20);
		const enum pks_ev ev = pks_nav(&U, &IN, now, k == 1 ? -1 : k == 2 || k == 3 ? 1 : 0, k > 3 && k < 9 ? 1 : k > 8 && k < 12 ? -1 : 0, k == 12, k > 12 && k < 18, k == 18);
		asked += U.ask != 0;
		bad = bad ? bad : valid();
		if (!bad && ev == PKS_EV_ACT) {
			bad = act();
			pks_turn(&U, &IN, now);
			bad = bad ? bad : valid();
		}
		if (!bad && U.open && !rnd(4))
			bad = texts();
		WANT(!bad, "step %lu: %s", i, bad);
	}
	if (!pks_ctl)
		printf("        %lu steps: %lu installs, %lu cancels, %lu deletions, %lu locations asked for, %lu steps in a question\n", steps, acts[PKS_ADD],
		       acts[PKS_CANCEL], acts[PKS_DELETE], acts[PKS_SET], asked);
	for (unsigned a = PKS_ADD; a <= PKS_SET; a++)
		WANT(acts[a] || steps < 100000, "act %u never came: the run says nothing of it", a);
	return true;
}

int main(int argc, char **argv)
{
	if (argc > 1)
		steps = strtoul(argv[1], NULL, 10);
	check(entries, "the sources, then the Queue while it has a job; emptied while shown, a source is", PKS_CTL_QUEUE_STAYS, 0, "queue-stays");
	check(counts, "a count only when it is known", PKS_CTL_COUNT, 0, "count");
	check(counts_more, "a count that stopped at the list's limit is not said to be exact", 0, PKS_CTL2_MORE, "more");
	check(drive_gone, "the drive shown goes: the list's own source, the focus on the left", PKS_CTL_ENTRY, 0, "entry");
	check(heads, "the heading's status", PKS_CTL_HEAD, 0, "head");
	check(heads_unread, "a list that has rows and was not read again: not updated", 0, PKS_CTL2_UNREAD, "unread");
	check(empty_panel, "the panel beside a source with no row", 0, PKS_CTL2_SAME, "same");
	check(empties, "no package, not read, not known: the words, and nothing to enter", PKS_CTL_HEAD, 0, "head");
	check(names, "a name the font cannot draw, and none: the file's", PKS_CTL_LATIN, 0, "latin");
	check(utf8, "bytes that are not UTF-8, and a text with no end", PKS_CTL_LOOSE, 0, "loose");
	check(values, "each state's value, its place, its bar", PKS_CTL_SHARE, 0, "share");
	check(padlock, "the padlock", PKS_CTL_LOCK, 0, "lock");
	check(follows, "the focus follows its file, or takes the next one", PKS_CTL_INDEX, 0, "index");
	check(top, "whole rows from the top, the focused one among them", PKS_CTL_TOP, 0, "top");
	check(panels, "what the panel says of each state", PKS_CTL_SHARE, 0, "share");
	check(ahead, "the free space after the queue", PKS_CTL_AHEAD, 0, "ahead");
	check(sentences, "a location in a sentence", PKS_CTL_WHERE, 0, "where");
	check(refuses, "a row refused, installed, too large or not read starts nothing", PKS_CTL_FITS, 0, "fits");
	check(first_asks, "the first install asks; only Install asks for it", PKS_CTL_NO_ASK, 0, "no-ask");
	check(ps4_asks, "a PS4 game asks with a job in the queue too", PKS_CTL_PS4, 0, "ps4");
	check(then_adds, "another is added at once; what the queue answers", PKS_CTL_ASK_ALL, 0, "ask-all");
	check(changes, "a location that is not there: Change Location", PKS_CTL_CHANGE, 0, "change");
	check(changes_room, "no room, or too large for FAT32: Change Location, never an install", 0, PKS_CTL2_ROOM, "room");
	check(asks_room, "the install question's free space is what it leaves", 0, PKS_CTL2_SELF, "self");
	check(retries, "one that failed: Try Again, a damaged one not", PKS_CTL_RETRY, 0, "retry");
	check(lasts, "how the last job failed", PKS_CTL_LAST, 0, "last");
	check(last_room, "one that found no room: where, how much it needed, how much there was", 0, PKS_CTL2_LAST, "last-room");
	check(changed, "an install whose file was removed or changed", 0, PKS_CTL2_CHANGED, "changed");
	check(cancels, "a job is cancelled after its question, one that finishes not", PKS_CTL_FINISH, 0, "finish");
	check(safe, "each question opens on the safe answer", PKS_CTL_YES, 0, "yes");
	check(closes, "a question closes when what it asks about is no longer so", PKS_CTL_STANDS, 0, "stands");
	check(same_file, "another file of the same name is not the one asked about; the row is handed out as it was", 0, PKS_CTL2_NAME, "name");
	check(settles, "a confirm right after its row changed does nothing", PKS_CTL_NO_WAIT, 0, "no-wait");
	check(deletes, "the options; why a file cannot be deleted", PKS_CTL_DELETE, 0, "delete");
	check(busy, "Options says what Busy waits for", 0, PKS_CTL2_BUSY, "busy");
	check(delete_undo, "that it cannot be undone stands out", 0, PKS_CTL2_UNDO, "undo");
	check(delete_names, "the delete question names the file", PKS_CTL_TITLE, 0, "title");
	check(delete_stays, "it says that a game stays only when one was installed", 0, PKS_CTL2_STAYS, "stays");
	check(loc_rows, "the locations, the current one marked; one is chosen", PKS_CTL_LOC_NOW, 0, "loc-now");
	check(loc_next, "with a job in the queue the location's page says what a change counts for", 0, PKS_CTL2_NEXT, "next");
	check(loc_off, "one that cannot be chosen, and why", PKS_CTL_LOC_OFF, 0, "loc-off");
	check(loc_gone, "the one that is not there, in this page's own words", PKS_CTL_LOC_NAME, 0, "loc-name");
	check(loc_early, "nothing is missing while the drives are looked at", PKS_CTL_LOC_EARLY, 0, "loc-early");
	check(held, "a game open: paused, not reading", 0, PKS_CTL2_HELD, "held");
	check(loc_unread, "a setting that could not be read is no drive that is absent", 0, PKS_CTL2_LOC_READ, "loc-read");
	check(posts, "a note in the store: its head, its picture's source, its mark", 0, PKS_CTL2_WARN, "warn");
	check(ends, "an installation's ends", PKS_CTL_WHERE, 0, "where");
	check(ends_maybe, "an end that is not known", PKS_CTL_MAYBE, 0, "maybe");
	check(ends_open, "done, and its drive not closed", 0, PKS_CTL2_WIN, "win");
	check(ends_delete, "a deletion's ends", PKS_CTL_WHERE, 0, "where");
	check(banner, "a drive's banner, with one package too", PKS_CTL_PLURAL, 0, "plural");
	check(banner_both, "a drive with games and packages: one sentence", 0, PKS_CTL2_BOTH, "both");
	check(ends_name, "a deletion's end with a long file name: what happened is within the banner", 0, PKS_CTL2_MID, "mid");
	check(random_run, "random states and inputs: the page stays valid, and what it asks for can be done", PKS_CTL_ENTRY, 0, "entry");
	printf("pkg_screen_test: %d checks, %d failures, %d/%d controls seen\n", checks, fails, seen, controls);
	return fails || seen != controls;
}
