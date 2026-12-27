/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > System > System Software: the update's page (launcher/update_screen.h rules and words,
 * launcher/update_draw.h drawing, home.h's navigation and scene), CPU only, no program and no network: the states of
 * struct upd_run are set by hand (how the program leads to them: shell/update_run_test). Run from the repository root:
 *
 *   ./shell/update_screen_test      (make -C shell check)
 *
 * Checks: each state's first row and its act; the install asks first with Not Now focused, and only Install asks for it; no
 * Cancel while it writes; a first row that just changed does not answer; Try Again only when it can help; going back leaves a
 * failure; a title open: no install, and Restart Now asks first; the check at start is quiet; the page closes with Settings;
 * Restart and Power off held during an install; an install whose program died said to go on only while it may; each state drawn at 1920 and 2560: nothing past the panel or the rows' box.
 * A control must fail each rule and the drawing's places (the words have none). Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "launcher/home.h"
#include "about_samples.h"

#define H 1080
#define NT 1
#define NQ 16384

static int fails, checks, controls, seen;
static struct ui_font font;
static struct lib_geom geom;
static struct title t[NT];
static struct sys_facts F;
static struct settings S;
static struct about_data AD;
static struct upd_run R;
static struct layers L;
static struct ui_list top;
static struct ui_quad *Q;

static void check(bool (*fn)(char *, size_t), const char *what, unsigned ctl, const char *name)
{
	char why[300] = "";
	upp_ctl = 0;
	const bool ok = fn(why, sizeof why);
	checks++;
	fails += !ok;
	printf("%s %s%s%s\n", ok ? "[ok]   " : "[FAIL] ", what, ok ? "" : ": ", ok ? "" : why);
	if (!ctl)
		return;
	upp_ctl = ctl;
	why[0] = 0;
	const bool c = !fn(why, sizeof why);
	upp_ctl = 0;
	controls++;
	seen += c;
	printf("        control %s: %s (%s)\n", name, c ? "seen" : "NOT SEEN", why);
}
#define WANT(c, ...) do { if (!(c)) { snprintf(why, n, __VA_ARGS__); return false; } } while (0)

static void run_at(enum upd_at at)
{
	upd_init(&R);
	R.at = at;
	R.op = at == UPD_CHECKING ? UPD_OP_CHECK : at == UPD_DOWNLOADING ? UPD_OP_DOWNLOAD : at == UPD_INSTALLING ? UPD_OP_INSTALL
	     : UPD_OP_NONE;
	upd_name(&R, "0.4.1", 30100000);
	R.done = 13800000;
	if (at == UPD_DOWNLOADED) {
		snprintf(R.file, sizeof R.file, "0.4.1");
		R.file_bytes = R.bytes;
	}
}
static void fail_at(enum upd_fail f, enum upd_op op)
{
	run_at(UPD_FAILED);
	R.fail = f;
	R.fail_op = op;
	for (unsigned k = 0; k + 6 < 250; k += 6)       /* as long as it can be */
		memcpy(R.detail + k, "WWWWW ", 7);
}
static struct state page(void)
{
	F.upd = &R;
	settings_build(&F, &S);
	struct state s = { .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .pad = true, .set = &S,
	                   .move_e = 1.0f, .scat = S.sys_cat, .srows = true, .srow = S.sw_row, .pwr_can = true, .upd = &R,
	                   .upd_on = UPD_ON };
	upp_open(&s.upp);
	return s;
}
static enum ui_nav_res ok(struct state *s) { return ui_nav(s, NT, 0, 0, 0, false, true); }
static enum ui_nav_res back(struct state *s) { return ui_nav(s, NT, 0, 0, 0, true, false); }
static enum ui_nav_res down(struct state *s) { return ui_nav(s, NT, 0, 1, 0, false, false); }

static void draw(const struct state *s, unsigned w)
{
	L = (struct layers){ { Q, 0, NQ, false, 0, 0 }, { Q + NQ, 0, NQ, false, 0, 0 }, { Q + 2 * NQ, 0, NQ, false, 0, 0 },
	                     { Q + 3 * NQ, 0, NQ, false, 0, 0 } };
	top = (struct ui_list){ Q + 4 * NQ, 0, NQ, false, 0, 0 };
	scene_boot(&L, &top, &font, &geom, w, H, t, NT, s, &ui_themes[UI_AURORA]);
}
static bool text(unsigned style, const char *s)
{
	struct ui_quad w[256];
	struct ui_list want = { w, 0, 256, false, 0, 0 };
	ui_text(&want, &font, style, 0, 100, s, (const float[4]){ 0, 0, 0, 0 });
	for (unsigned i = 0; want.n && i + want.n <= L.over.n; i++) {
		const struct ui_quad *q = L.over.q + i;
		const int dx = q->x - w[0].x, dy = q->y - w[0].y;
		unsigned k = 0;
		while (k < want.n && q[k].x == w[k].x + dx && q[k].y == w[k].y + dy && q[k].u == w[k].u && q[k].v == w[k].v)
			k++;
		if (k == want.n)
			return true;
	}
	return false;
}

static bool opens(char *why, size_t n)
{
	run_at(UPD_AVAILABLE);
	struct state s = page();
	s.upp.open = false;
	draw(&s, 1920);
	WANT(!strcmp(S.cat[S.sys_cat].row[S.sw_row].value, UPP_AVAILABLE) && text(UI_BODY, UPP_AVAILABLE) && text(UI_LABEL, "ArielOS 0.4") &&
	     text(UI_LABEL, "ArielOS 0.4.1"), "the row: \"%s\", or a version not in the panel", S.cat[S.sys_cat].row[S.sw_row].value);
	WANT(ok(&s) == NAV_MOVED && s.upp.open && !s.upp.sel, "X does not open the page");
	WANT(ui_nav(&s, NT, 0, -1, 0, false, false) == NAV_NONE && s.upp.open, "up on the first row leaves the page");
	WANT(back(&s) == NAV_MOVED && !s.upp.open && s.srows && s.srow == S.sw_row, "back does not return to the row");
	ok(&s);
	WANT(ui_nav(&s, NT, 0, 0, -1, false, false) == NAV_MOVED && s.sec == SEC_LIBRARY && !s.upp.open, "L1 leaves the page open");
	s = page();
	s.upd = NULL;
	s.upp.open = false;
	WANT(ok(&s) == NAV_NONE && !s.upp.open, "with no update to show, X opens something");
	return true;
}
static bool first_rows(char *why, size_t n)
{
	static const struct { enum upd_at at; const char *label, *value; enum upp_act act; } of[] = {
		{ UPD_IDLE, "Check for Updates", "", UPP_CHECK }, { UPD_CHECKING, "Cancel", "Checking...", UPP_CANCEL },
		{ UPD_UP_TO_DATE, "Check for Updates", "", UPP_CHECK }, { UPD_AVAILABLE, "Download Update", "30.1 MB", UPP_DOWNLOAD },
		{ UPD_DOWNLOADING, "Cancel Download", "45%", UPP_CANCEL } };
	for (unsigned i = 0; i < sizeof of / sizeof of[0]; i++) {
		run_at(of[i].at);
		struct state s = page();
		draw(&s, 1920);
		WANT(text(UI_BODY, of[i].label) && (!of[i].value[0] || text(UI_BODY, of[i].value)), "%s: \"%s\" \"%s\" not drawn",
		     upd_at_word[of[i].at], of[i].label, of[i].value);
		WANT(ok(&s) == NAV_UPDATE && s.upp.act == of[i].act && s.upp.open, "%s: act %u", upd_at_word[of[i].at], s.upp.act);
		R.run.term = true;
		WANT(of[i].act != UPP_CANCEL || ok(&s) == NAV_NONE, "%s: a second Cancel asked", upd_at_word[of[i].at]);
	}
	run_at(UPD_UP_TO_DATE);
	struct about_data none = AD;
	none.version[0] = 0;
	F.about = &none;
	struct state u = page();
	F.about = &AD;
	draw(&u, 1920);
	WANT(text(UI_LABEL, "There is no newer version.") && text(UI_BODY, "Not known"), "a version that is not known, in a sentence");
	run_at(UPD_IDLE);
	struct state s = page();
	WANT(down(&s) == NAV_MOVED && ok(&s) == NAV_UPDATE && s.upp.act == UPP_SET, "the setting's row: act %u", s.upp.act);
	WANT(down(&s) == NAV_MOVED && ok(&s) == NAV_NONE && down(&s) == NAV_NONE, "the version's row does something");
	return true;
}
static bool bar(char *why, size_t n)
{
	/* the fill's right end: 45 % of the bar's 470 px from the panel's text (x 1321), in the ink */
	run_at(UPD_DOWNLOADING);
	struct state s = page();
	draw(&s, 1920);
	float ink[4];
	ui_tok_rgba(ui_themes[UI_AURORA].ink, ink);
	int right = 0;
	const struct ui_list *const ls[2] = { &L.under, &L.img };
	for (unsigned k = 0; k < 2; k++)
		for (unsigned i = 0; i < ls[k]->n; i++) {
			const struct ui_quad *q = &ls[k]->q[i];
			if (q->x >= 1321 && q->x < 1791 && q->y >= 236 && q->y < 270 && !memcmp(q->rgba, ink, sizeof ink) && q->x + q->w > right)
				right = q->x + q->w;
		}
	WANT(right == 1321 + 470 * 45 / 100, "the fill ends at %d, want %d", right, 1321 + 470 * 45 / 100);
	return true;
}
static bool asks(char *why, size_t n)
{
	run_at(UPD_DOWNLOADED);
	struct state s = page();
	WANT(ok(&s) == NAV_MOVED && s.upp.ask, "Install Update does not ask");
	WANT(!s.upp.sel, "the question opens on Install");
	draw(&s, 1920);
	WANT(text(UI_TITLE, "Install ArielOS 0.4.1?") && text(UI_TITLE, "Do not turn the console off"), "the question's words");
	WANT(ui_nav(&s, NT, 0, 0, 1, false, false) == NAV_NONE && s.upp.ask, "R1 leaves the question");
	WANT(ok(&s) == NAV_MOVED && !s.upp.ask && s.upp.open, "Not Now");
	ok(&s);
	WANT(back(&s) == NAV_MOVED && !s.upp.ask && s.upp.open, "back from the question");
	ok(&s);
	down(&s);
	WANT(ok(&s) == NAV_UPDATE && s.upp.act == UPP_START, "Install: act %u", s.upp.act);
	ok(&s);
	down(&s);
	R.at = UPD_UP_TO_DATE;                  /* the question's file is gone under it */
	WANT(ok(&s) == NAV_MOVED && !s.upp.ask, "a question about nothing answered");
	return true;
}
static bool writing(char *why, size_t n)
{
	run_at(UPD_INSTALLING);
	struct state s = page();
	WANT(ok(&s) == NAV_UPDATE && s.upp.act == UPP_CANCEL, "no Cancel before it writes");
	R.writing = true;
	WANT(ok(&s) == NAV_NONE, "it can be cancelled while it writes");
	draw(&s, 1920);
	WANT(text(UI_BODY, "Installing...") && text(UI_LABEL, "Do not turn the console off."), "the words");
	return true;
}
static bool settles(char *why, size_t n)
{
	run_at(UPD_INSTALLED);
	struct state s = page();
	s.upp.wait = true;
	WANT(ok(&s) == NAV_NONE && s.spw.at == POWER_CLOSED, "a confirm for the old row restarts the console");
	s.upp.wait = false;
	WANT(ok(&s) == NAV_POWER && s.spw.at == POWER_SENT && s.spw.act == POWER_RESTART, "Restart Now");
	s = page();
	down(&s);
	WANT(ok(&s) == NAV_MOVED && !s.upp.open, "Later");
	WANT(!strcmp(S.cat[S.sys_cat].row[S.sw_row].value, UPP_RESTART), "System's row after Later");
	s = page();
	s.pwr_can = false;
	WANT(ok(&s) == NAV_NONE, "Restart Now where nothing can be restarted");
	return true;
}
static bool restart_title(char *why, size_t n)
{
	run_at(UPD_INSTALLED);
	struct state s = page();
	s.open = 0;
	WANT(ok(&s) == NAV_MOVED && s.spw.at == POWER_ASK && !s.spw.sel, "Restart Now over an open title does not ask");
	WANT(ok(&s) == NAV_MOVED && s.spw.at == POWER_CLOSED && s.upp.open, "the safe answer does not return to the page");
	ok(&s);
	down(&s);
	WANT(ok(&s) == NAV_POWER, "its Restart");
	return true;
}
static bool title_open(char *why, size_t n)
{
	run_at(UPD_DOWNLOADED);
	struct state s = page();
	s.open = 0;
	WANT(ok(&s) == NAV_NONE && !s.upp.ask, "the install asked for with a title open");
	draw(&s, 1920);
	WANT(text(UI_LABEL, "install the update.") && !text(UI_LABEL, "Select"), "the reason, or a Select that does nothing");
	return true;
}
static bool unlisted(char *why, size_t n)
{
	run_at(UPD_DOWNLOADED);
	struct state s = page();
	s.open_any = true;                      /* open behind Home, its folder gone from the library: s.open is -1 */
	draw(&s, 1920);
	WANT(ok(&s) == NAV_NONE && text(UI_LABEL, "install the update."), "the install offered over a title that is not listed");
	s.open_any = false;
	ok(&s);
	down(&s);
	s.open_any = true;                      /* opened under the question */
	WANT(ok(&s) == NAV_MOVED && !s.upp.ask, "the question answered with a title open");
	run_at(UPD_INSTALLED);
	s = page();
	s.open_any = true;
	draw(&s, 1920);
	WANT(text(UI_LABEL, "Restarting closes the open game."), "Restart Now does not say that the game closes");
	WANT(ok(&s) == NAV_MOVED && s.spw.at == POWER_ASK, "Restart Now does not ask");
	s = page();
	draw(&s, 1920);
	WANT(!text(UI_LABEL, "Restarting closes the open game."), "the text stays after the game ended");
	return true;
}
/* Power's question for it, from the page and from the bar's menu */
static bool unlisted_question(char *why, size_t n)
{
	run_at(UPD_INSTALLED);
	struct state s = page();
	s.open_any = true;
	ok(&s);
	draw(&s, 1920);
	WANT(s.spw.at == POWER_ASK && text(UI_TITLE, "Close the open game and"), "the page's question does not say that the game closes");
	down(&s);
	draw(&s, 1920);
	WANT(text(UI_LABEL, "The open game closes, then"), "the panel of its Restart does not say it");
	s = page();
	s.open_any = true;
	s.upp.open = false;
	s.zone = ZONE_BAR;
	s.pwr_on = true;
	power_open(&s.pwr);
	ok(&s);
	draw(&s, 1920);
	WANT(s.pwr.at == POWER_ASK && text(UI_LABEL, "Close the open game"), "the bar's question does not say that the game closes");
	s.open_any = false;
	draw(&s, 1920);
	WANT(!text(UI_LABEL, "Close the open game"), "said with no game open");
	return true;
}
static bool tries(char *why, size_t n)
{
	fail_at(UPD_F_NOT_EFI, UPD_OP_INSTALL);
	struct state s = page();
	WANT(ok(&s) == NAV_UPDATE && s.upp.act == UPP_CHECK, "no use to try again: act %u", s.upp.act);
	fail_at(UPD_F_SERVER, UPD_OP_DOWNLOAD);
	s = page();
	WANT(ok(&s) == NAV_UPDATE && s.upp.act == UPP_RETRY, "Try Again: act %u", s.upp.act);
	return true;
}
static bool retry_install(char *why, size_t n)
{
	fail_at(UPD_F_IO, UPD_OP_INSTALL);
	struct state s = page();
	s.open = 0;
	draw(&s, 1920);
	WANT(ok(&s) == NAV_NONE && text(UI_LABEL, "install the update.") && !text(UI_LABEL, "Select"), "tried again over a title, or not said");
	s.open = -1;
	draw(&s, 1920);
	WANT(!text(UI_LABEL, "install the update.") && text(UI_LABEL, "Select"), "the title's reason stays after it ended");
	WANT(ok(&s) == NAV_MOVED && s.upp.ask && !s.upp.sel, "an install tried again without the question");
	WANT(ok(&s) == NAV_MOVED && !s.upp.ask, "Not Now");
	ok(&s);
	down(&s);
	WANT(ok(&s) == NAV_UPDATE && s.upp.act == UPP_START, "Install: act %u", s.upp.act);
	return true;
}
static bool leaves(char *why, size_t n)
{
	fail_at(UPD_F_SERVER, UPD_OP_DOWNLOAD);
	struct state s = page();
	WANT(back(&s) == NAV_UPDATE && s.upp.act == UPP_DISMISS && !s.upp.open, "back keeps the failure");
	return true;
}
static bool quiet(char *why, size_t n)
{
	run_at(UPD_CHECKING);
	R.quiet = true;
	struct state s = page();
	WANT(ok(&s) == NAV_UPDATE && s.upp.act == UPP_CHECK, "the check at start shown: act %u", s.upp.act);
	return true;
}
static bool held(char *why, size_t n)
{
	for (unsigned k = 0; k < 4; k++) {      /* an install; one that failed and may still write; free; not ArielOS */
		run_at(k ? UPD_FAILED : UPD_INSTALLING);
		R.lost = k == 1;
		struct state p = { 0 };
		ui_power_rule(&p, &F, &R, k != 3);
		struct state s = page();
		F.power_can = true;
		F.power_held = false;
		s.pwr_can = p.pwr_can;
		s.pwr_held = p.pwr_held;
		const char *const want = k < 2 ? POWER_HELD : k == 3 ? POWER_NOT_HERE : "";
		const struct set_row *r = S.cat[S.power_cat].row;
		WANT(!strcmp(r[0].value, want) && !strcmp(r[1].value, want), "state %u, Power's rows: \"%s\"", k, r[0].value);
		s.upp.open = false;
		s.zone = ZONE_BAR;
		s.pwr_on = true;
		power_open(&s.pwr);
		draw(&s, 1920);
		WANT((!want[0] || text(UI_BODY, want)) && ok(&s) == (k == 2 ? NAV_MOVED : NAV_NONE), "state %u, the power menu", k);
	}
	static struct wgp_view v;               /* Advanced's WGP map with a restart left to do: launcher/wgp_screen.h */
	v.s.next_differs = v.s.now_known = v.s.next_known = true;
	for (unsigned k = 0; k < 3; k++) {      /* held; not ArielOS; free */
		struct wgs_row w[WGS_NROWS];
		const unsigned nw = wgs_rows(&v, k == 2, w);
		const char *const want = !k ? POWER_HELD : k == 1 ? POWER_NOT_HERE : "";
		bool there = false;
		v.held = !k;
		wgs_rows(&v, k == 2, w);
		for (unsigned i = 0; i < nw; i++)
			there |= w[i].k == WGS_RESTART && w[i].off == (k < 2) && !strcmp(w[i].value, want);
		WANT(there, "the WGP map's Restart now does not say \"%s\"", want);
	}
	return true;
}
static bool says(const char *what)
{
	static struct upp_panel p;
	const struct upp_ui u = { .open = true };
	upp_panel(&R, &u, UPP_ASK, "0.4", false, &p);
	for (unsigned i = 0; i < p.npar; i++)
		if (p.par[i].ink && strstr(p.par[i].text, what))
			return true;
	return false;
}
static bool lost(char *why, size_t n)
{
	static const struct { enum upd_at at; enum upd_fail f; } of[] = {
		{ UPD_FAILED, UPD_F_LOST_INSTALL }, { UPD_FAILED, UPD_F_BUSY }, { UPD_DOWNLOADED, UPD_F_NONE },
		{ UPD_AVAILABLE, UPD_F_NONE }, { UPD_IDLE, UPD_F_NONE } };
	for (unsigned i = 0; i < sizeof of / sizeof of[0]; i++) {
		run_at(of[i].at);
		R.fail = of[i].f;
		R.fail_op = of[i].f ? UPD_OP_INSTALL : UPD_OP_NONE;
		R.lost = true;
		struct state s = page();
		draw(&s, 1920);
		WANT(says("Do not turn the console off yet.") && text(UI_LABEL, "off yet."), "%s, failure %u: not said while it may write",
		     upd_at_word[of[i].at], (unsigned)of[i].f);
		R.lost = false;
		draw(&s, 1920);
		WANT(!says("going on") && !text(UI_LABEL, "off yet."), "%s, failure %u: said after it ended", upd_at_word[of[i].at],
		     (unsigned)of[i].f);
	}
	run_at(UPD_FAILED);                     /* a launcher started again under it: no version is known */
	upd_name(&R, "", 0);
	R.fail = UPD_F_LOST_INSTALL;
	R.fail_op = UPD_OP_INSTALL;
	struct state s = page();
	WANT(ok(&s) == NAV_MOVED && s.upp.ask, "Try Again does not ask");
	draw(&s, 1920);
	WANT(text(UI_TITLE, "Install the new version?"), "the question with no version known");
	return true;
}
/* every state's text inside the panel (its text's 470 px, over its foot) and the rows' box, at two widths */
static bool fits(char *why, size_t n)
{
	for (unsigned w = 1920; w <= 2560; w += 640)
		for (unsigned at = 0; at < (unsigned)UPD_FAILED + UPD_FAILS; at++)
			for (unsigned sel = 0; sel < 5; sel++) {      /* 3: the question; 4: the first row, an install lost */
				if (at < UPD_FAILED)
					run_at((enum upd_at)at);
				else
					fail_at((enum upd_fail)(at - UPD_FAILED), (sel & 1) || sel == 4 ? UPD_OP_INSTALL : UPD_OP_CHECK);
				struct state s = page();
				s.upp.sel = sel % 4;
				R.lost = sel == 4;
				s.upp.ask = sel == 3;
				s.upp.refused = UPD_F_START;
				s.upd_ms = 700;
				draw(&s, w);
				const int ox = grid_ox(w, H);
				WANT(!L.over.overflow && !L.under.overflow && !L.img.overflow, "a list full");
				for (unsigned i = 0; i < L.over.n; i++) {
					const struct ui_quad *q = &L.over.q[i];
					const int x = q->x - ox;
					if (q->y < 176 || q->y >= 950 || x + q->w <= 520)
						continue;
					const bool rows = x < 1264;
					WANT(rows ? x + q->w <= 1213 : x >= 1318 && x + q->w <= 1793 && q->y + q->h <= 790,
					     "width %u, state %u, row %u: a letter at %d..%d, %d..%d", w, at, sel, x, x + q->w, q->y, q->y + q->h);
				}
			}
	return true;
}

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	char *p = NULL;
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	rewind(f);
	if (n > 0 && (p = malloc((size_t)n)) && fread(p, 1, (size_t)n, f) != (size_t)n) {
		free(p);
		p = NULL;
	}
	fclose(f);
	*len = p ? (size_t)n : 0;
	return p;
}

int main(void)
{
	size_t al = 0, rl = 0;
	void *afn = read_all("shell/font/ui.afn", &al), *raw = read_all("shell/font/ui.r8", &rl);
	char err[256];
	struct lib_atlas at;
	if (!afn || !raw || ui_font_parse(&font, afn, al, err, sizeof err)) {
		fprintf(stderr, "[error] shell/font/ui.afn or ui.r8 (run from the repository root, after make)\n");
		return 1;
	}
	font.atlas = raw;
	geom = lib_geom_for(H);
	if (lib_atlas_build(&at, &geom, NULL, 0) || !(Q = calloc(5 * NQ, sizeof *Q)))
		return 1;
	snprintf(t[0].name, sizeof t[0].name, "Sample");
	t[0].tile = -1;
	about_data_samples(&AD);
	F.about = &AD;
	F.power_can = true;

	check(opens, "System's row says there is an update; X opens the page, back and L1 close it", 0, "");
	check(first_rows, "each state's first row, its value and what it asks for; the setting; the version", 0, "");
	check(bar, "the bar is filled to 45 % at 13.8 of 30.1 MB", UPP_CTL_NO_BAR, "no-bar");
	check(asks, "the install asks first, Not Now focused; only Install asks for it", UPP_CTL_NO_ASK, "no-ask");
	check(asks, "the question opens on the safe answer", UPP_CTL_ASK_ON_YES, "ask-on-yes");
	check(writing, "Cancel until it writes, then nothing", UPP_CTL_CUT, "cut");
	check(settles, "Restart Now waits a moment after it came; Later; not where nothing restarts", UPP_CTL_NO_WAIT, "no-wait");
	check(restart_title, "Restart Now with a title open asks first", UPP_CTL_NO_QUESTION, "no-question");
	check(title_open, "a title open: no install, and the panel says why", UPP_CTL_OVER_TITLE, "over-title");
	check(unlisted, "the same for an open title that left the library", UPP_CTL_LISTED_ONLY, "listed-only");
	check(unlisted_question, "Power's question says that such a title closes", UPP_CTL_UNNAMED, "unnamed");
	check(tries, "Try Again only when it can help", UPP_CTL_ALWAYS_TRY, "always-try");
	check(retry_install, "an install that failed asks again, and not with a title open", UPP_CTL_RETRY_AT_ONCE, "retry-at-once");
	check(leaves, "going back leaves a failure", UPP_CTL_KEEP_FAIL, "keep-fail");
	check(quiet, "the check at start is quiet, and the user's check takes it over", UPP_CTL_LOUD_AUTO, "loud-auto");
	check(held, "Restart and Power off held during an install and while one that failed may write, with the reason", UPP_CTL_POWER_FREE,
	      "power-free");
	check(lost, "an install that failed: said to go on while it may, no longer", UPP_CTL_STILL, "still");
	check(fits, "every state and failure, every row, inside its place at 1920 and 2560", UPP_CTL_WIDE, "wide");
	printf("update_screen_test: %d checks, %d failures, %d/%d controls seen\n", checks, fails, seen, controls);
	return fails || seen != controls;
}
