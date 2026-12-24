/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > Notifications (launcher/notif_set.h; the rows: launcher/settings.h; the pad and the
 * drawing: launcher/home.h nav_settings, settings_scene; the writes: launcher.c NAV_NOTIF_SET; the store:
 * launcher/notify.h notif_settings; the banner: launcher/notif_draw.h nb_layout_system), CPU only, run from the
 * repository root (the font).
 *
 *   ./shell/notif_set_test [--png DIR]      (make -C shell check)
 *
 * The files are written in a folder under /tmp (the data folder <root>/system_data/priv/arielos) and read only through
 * nset_load_all; a pick is written as launcher.c does (uset_save on st.nset.val). The scene at 1920 x 1080, drawn by
 * launcher/ui.h's reference. One check per rule, each with its control (a code defect fed into it, which must fail):
 *   1. the rows: the category "Notifications" after Performance, its eight rows in nset_defs' order with no source
 *      line; no files read as On, On, 4 s and Always x 5; "popups off" and "time 12" read as Off and 12 s; a refused
 *      file ("time 5") reads as 4 s and says so (rc -1). Control HUDO_CTL_ANY (the file's value taken whatever it is)
 *   2. the adjustment, the launcher's path (each input followed by the loop's frame): X on Display Time adjusts at 4 s,
 *      right shows 8 s between the chevrons (the file unchanged), X is NAV_NOTIF_SET with 8000, written "time 8"; left
 *      stops at 2.4 s, right at 12 s. Control HUDO_UI_CTL_SAVE_IN_NAV (the pick asks nothing)
 *   3. each row adjusts its own setting: X on the Storage row flips it to "Not during games": kind
 *      NSET_GAMES_STORAGE, written to notif-games-storage only ("storage not-in-games"), the other types' files
 *      absent; nset_games_shows says Storage hidden over a title and Downloads and Copies shown. Control
 *      NSET_UI_CTL_ROW_BLIND (the first row's setting taken on every row)
 *   4. Allow Pop-Up Notifications off: a post is kept (one entry, unseen) and nothing pops up (notif_shown NULL, not
 *      busy); turned off while one is up, it ends at once, unseen; back on, the next post pops up. Control
 *      NOTIF_CTL_POPUP_ALWAYS (the setting ignored)
 *   5. Show Preview off: the banner (nb_layout_system, the launcher's path) shows the type's name over the source
 *      ("Settings" over "System"), the message nowhere in its lines; on, the message is line 2. Control
 *      NB_CTL_PREVIEW_FIXED (Show Preview fixed on, as before the row)
 *   6. Display Time: at 12 s the pop-up is up at 11.999 s and gone at 12 s; at 2.4 s gone at 2.4 s; the list is
 *      notif_draw.h's nb_display_ms_choices (one list). Control NOTIF_CTL_TIME_FIXED (always 4 s)
 *   7. a two-valued row flips on one press (the console's toggles; the author, 2026-12-22): X on Allow Pop-Up
 *      Notifications is NAV_NOTIF_SET at once, no adjustment open, written "popups off", the row Off; X again writes
 *      "popups on"; X on Display Time still opens its adjustment (NAV_MOVED, nothing to save). Control
 *      NSET_UI_CTL_TOGGLE_SLIDER (a two-valued row adjusts as a slider, as before the toggle)
 *   8. the answer to the user's own action is seen: with Allow Pop-Up Notifications off (applied first, as launcher.c
 *      NAV_NOTIF_SET does), "The notification setting was not saved" posted through notif_post_answer pops up; an
 *      ordinary post after it is kept and does not pop up (the bypass is that post's only), and once the answer's
 *      time ends nothing is up. Control NOTIF_CTL_ANSWER_OBEYS (the answer obeys the switch, as before the fix)
 *   9. a two-valued row offers its confirm hint: each of the seven focused shows Back and "Change" in the hint row
 *      (hint_row's places); Display Time focused shows Back alone. Control NSET_UI_CTL_NO_TOGGLE_HINT (Back alone on a
 *      two-valued row, as before the fix)
 * --png DIR: notif-settings-default (the category, defaults, the first row focused), notif-settings-adjust (Display
 * Time adjusting, 8 s shown), notif-banner-nopreview (Show Preview off in the rows and a Settings notification's
 * banner up over them), notif-settings-toggle-hint (the Storage row focused, the hints Back and Change).
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

#include "launcher/home.h"

#define W 1920
#define H 1080
#define CB 0x65010504u          /* the CB_BLEND0_CONTROL word the CPU tests use (ui_cpu_test) */
#define NT 1

static int fails;
static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = malloc(n > 0 ? (size_t)n + 1 : 1);
	if (p && fread(p, 1, (size_t)n, f) != (size_t)n) {
		free(p);
		p = NULL;
	}
	fclose(f);
	if (p)
		((char *)p)[n > 0 ? n : 0] = 0;
	if (len)
		*len = (size_t)n;
	return p;
}

static struct ui_font font;
static struct lib_geom geom;
static struct lib_atlas atlas;
static struct ui_image img;
static struct title t[NT];
static struct ui_quad q[5][16384];
static uint32_t *px;
static const struct ui_theme *TH = &ui_themes[UI_AURORA];
static float GROUND[4];

/* ---- the files ---- */
static char g_base[256], D[600];
static unsigned g_case;
static void put(const char *name, const char *text)
{
	char p[700];
	snprintf(p, sizeof p, "%s/%s", D, name);
	FILE *f = fopen(p, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}
static void file_text(const char *name, char *out, size_t n)
{
	char p[700];
	snprintf(p, sizeof p, "%s/%s", D, name);
	char *b = read_all(p, NULL);
	snprintf(out, n, "%s", b ? b : "(none)");
	free(b);
}

static struct sys_facts F;
static struct settings S;

/* A new, empty data folder */
static void folder(void)
{
	snprintf(D, sizeof D, "%s/c%u/system_data/priv/arielos", g_base, ++g_case);
	char part[600];
	snprintf(part, sizeof part, "%s", D);
	for (char *p = part + 1; *p; p++)
		if (*p == '/') {
			*p = 0;
			mkdir(part, 0755);
			*p = '/';
		}
	mkdir(part, 0755);
}
/* The files read into F (launcher.c at its start), Settings built; the worst rc */
static int load(unsigned ctl)
{
	memset(&F, 0, sizeof F);
	const int rc = nset_load_all(D, F.notif, ctl, NULL);
	settings_build(&F, &S);
	return rc;
}

/* ---- the scene ---- */
static struct layers fresh(void)
{
	return (struct layers){ { q[0], 0, 16384, false, 0, 0 }, { q[1], 0, 16384, false, 0, 0 }, { q[2], 0, 16384, false, 0, 0 },
	                        { q[3], 0, 16384, false, 0, 0 } };
}

/* Settings > Notifications, the rows focused on row r */
static struct state notif_state(unsigned r, unsigned ctl)
{
	struct state s = { .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .pad = true,
	                   .set = &S, .move_e = 1.0f, .scat = S.notif_cat, .srows = true,
	                   .srow = r, .pwr_can = true };
	s.nset.ctl = ctl;
	snprintf(s.clock, sizeof s.clock, "21:40");
	return s;
}

static void render(const struct state *s, struct layers *L)
{
	settings_build(&F, &S);
	*L = fresh();
	struct ui_list top = { q[4], 0, 16384, false, 0, 0 };
	scene_boot(L, &top, &font, &geom, W, H, t, NT, s, TH);
	const uint32_t clear = 0xFF000000u | TH->ground.rgb;
	for (size_t i = 0; i < (size_t)W * H; i++)
		px[i] = clear;
	if (L->under.overflow || L->img.overflow || L->over.overflow || top.overflow ||
	    ui_reference_any(&L->under, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&L->img, NULL, &img, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&L->over, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&top, NULL, &img, CB, px, W, H, W, NULL, NULL))
		expect(false, "the reference drawing");
}

/* One frame of the launcher's loop after an input: Settings rebuilt, then ui_nav on copies (home.h ui_neighbours) */
static void frame(struct state *s)
{
	unsigned nb[BACK_SLOTS_MAX];
	settings_build(&F, &S);
	(void)ui_neighbours(s, NT, nb, BACK_SLOTS_MAX);
}
static enum ui_nav_res nav(struct state *s, int dx, int dy, int sh, bool back, bool ok)
{
	const enum ui_nav_res r = ui_nav(s, NT, dx, dy, sh, back, ok);
	frame(s);
	return r;
}
/* launcher.c's NAV_NOTIF_SET: the pick written, the files read again */
static int write_pick(struct state *s)
{
	char why[PATH_MAX + 96];
	const unsigned k = s->nset.kind < NSET_N ? s->nset.kind : 0;
	const int rc = uset_save(&nset_defs[k], D, uset_use(&nset_defs[k], s->nset.val), why, sizeof why);
	s->nset.save = false;
	load(0);
	return rc;
}

static bool col_eq(const float *a, const float *b)
{
	return a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
}
/* s's quads at (x, base) in style, in order; col: their colour too (NULL: any) */
static bool has_text_c(const struct ui_list *l, unsigned style, int x, int base, const char *s, const float *col)
{
	struct ui_quad w[256];
	struct ui_list want = { w, 0, 256, false, 0, 0 };
	ui_text(&want, &font, style, x, base, s, (const float[4]){ 0, 0, 0, 0 });
	if (!want.n || want.overflow)
		return false;
	for (unsigned i = 0; i + want.n <= l->n; i++) {
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == w[k].x && l->q[i + k].y == w[k].y && l->q[i + k].w == w[k].w &&
		       l->q[i + k].h == w[k].h && l->q[i + k].u == w[k].u && l->q[i + k].v == w[k].v &&
		       (!col || col_eq(l->q[i + k].rgba, col)))
			k++;
		if (k == want.n)
			return true;
	}
	return false;
}
/* the atlas shape k drawn at (x, y) */
static bool has_shape(const struct ui_list *l, unsigned k, int x, int y)
{
	unsigned tx, ty;
	lib_ps_xy(&geom, &tx, &ty);
	for (unsigned i = 0; i < l->n; i++)
		if (l->q[i].x == x && l->q[i].y == y && l->q[i].u == tx + ps_x(k, H) && l->q[i].v == ty + ps_y(k, H))
			return true;
	return false;
}

/* The prototype's places (home.html CSS), as shell/gclk_row_test writes them: the rows at x 520 from y 176, 72 tall,
 * 8 apart; the value right-aligned at 520 + 720 - 28; the chevrons 22 px, 12 px from the value. */
#define ROW_Y(i)   (176 + (i) * 80)
#define VAL_R      (520 + 720 - 28)

/* ---- 1. the rows ---- */
static bool check1(unsigned ctl, char *why, size_t n)
{
	static const char *const want_lab[NSET_N] = { "Allow Pop-Up Notifications", "Show Preview", "Display Time",
		"Downloads and Copies", "Storage", "Reports", "Settings", "System" };
	static const char *const want_def[NSET_N] = { "On", "On", "4 s", "Always", "Always", "Always", "Always", "Always" };
	folder();
	load(ctl);
	if (S.notif_cat != S.perf_cat + 1 || strcmp(S.cat[S.notif_cat].name, "Notifications") ||
	    S.cat[S.notif_cat].n != NSET_N) {
		snprintf(why, n, "the category at %u (Performance %u) \"%s\", %u rows", S.notif_cat, S.perf_cat,
		         S.cat[S.notif_cat].name, S.cat[S.notif_cat].n);
		return false;
	}
	const struct set_cat *c = &S.cat[S.notif_cat];
	for (unsigned k = 0; k < NSET_N; k++)
		if (strcmp(c->row[k].label, want_lab[k]) || strcmp(c->row[k].value, want_def[k]) ||
		    c->row[k].src != SET_SRC_NONE || strcmp(c->row[k].note, nset_note(k))) {
			snprintf(why, n, "no files, row %u: \"%s\" = \"%s\" (want \"%s\" = \"%s\"), source %d", k, c->row[k].label,
			         c->row[k].value, want_lab[k], want_def[k], c->row[k].src);
			return false;
		}
	put("notif-popups", "popups off\n");
	put("notif-time", "time 12\n");
	const int rc = load(ctl);
	if (rc < 0 || strcmp(S.cat[S.notif_cat].row[NSET_POPUPS].value, "Off") ||
	    strcmp(S.cat[S.notif_cat].row[NSET_TIME].value, "12 s") || S.nset[NSET_TIME] != 12000u) {
		snprintf(why, n, "the files: rc %d, \"%s\", \"%s\" (want Off, 12 s)", rc,
		         S.cat[S.notif_cat].row[NSET_POPUPS].value, S.cat[S.notif_cat].row[NSET_TIME].value);
		return false;
	}
	put("notif-time", "time 5\n");
	char w[PATH_MAX + 96];
	unsigned v = 0;
	const int rr = uset_load(&nset_defs[NSET_TIME], D, &v, ctl, w, sizeof w);
	load(ctl);
	if (rr != -1 || !strstr(w, "refused") || strcmp(S.cat[S.notif_cat].row[NSET_TIME].value, "4 s")) {
		snprintf(why, n, "the refused \"time 5\": rc %d (%.80s), the row \"%s\" (want -1, 4 s)", rr, w,
		         S.cat[S.notif_cat].row[NSET_TIME].value);
		return false;
	}
	snprintf(why, n, "8 rows after Performance, defaults On / On / 4 s / Always x 5; the files Off, 12 s; \"time 5\" "
	         "refused: 4 s");
	return true;
}

/* ---- 2. the adjustment, the launcher's path ---- */
static bool check2(unsigned ctl, char *why, size_t n)
{
	char f0[64], f1[64];
	folder();
	load(0);
	struct state s = notif_state(NSET_TIME, ctl);
	frame(&s);
	if (nav(&s, 0, 0, 0, false, true) != NAV_MOVED || !s.nset.adj || s.nset.kind != NSET_TIME || s.nset.val != 4000u) {
		snprintf(why, n, "X on Display Time: adjusting %d kind %u at %u", s.nset.adj, s.nset.kind, s.nset.val);
		return false;
	}
	file_text("notif-time", f0, sizeof f0);
	nav(&s, 1, 0, 0, false, false);
	file_text("notif-time", f1, sizeof f1);
	struct layers L;
	render(&s, &L);
	const char *v = "8 s";
	const int vw = ui_text_width(&font, UI_BODY, v), xr = VAL_R - 22, xv = xr - 12 - vw, y = ROW_Y(NSET_TIME);
	const bool chev = has_shape(&L.img, PS_CHEV_R, xr, y + 25) && has_shape(&L.img, PS_CHEV_L, xv - 12 - 22, y + 25);
	const bool val = has_text_c(&L.over, UI_BODY, xv, ui_baseline(&font, UI_BODY, y + 16), v, GROUND);
	if (s.nset.val != 8000u || strcmp(f0, f1) || !chev || !val) {
		snprintf(why, n, "right: %u, the file \"%s\" then \"%s\", chevrons %d, value %d", s.nset.val, f0, f1, chev, val);
		return false;
	}
	const enum ui_nav_res r = ui_nav(&s, NT, 0, 0, 0, false, true);
	if (r != NAV_NOTIF_SET || !s.nset.save || s.nset.val != 8000u || s.nset.adj) {
		snprintf(why, n, "X: %d, save %d value %u, adjusting %d", r, s.nset.save, s.nset.val, s.nset.adj);
		return false;
	}
	write_pick(&s);
	file_text("notif-time", f1, sizeof f1);
	if (strcmp(f1, "time 8\n") || strcmp(S.cat[S.notif_cat].row[NSET_TIME].value, "8 s")) {
		snprintf(why, n, "the file \"%s\", the row \"%s\"", f1, S.cat[S.notif_cat].row[NSET_TIME].value);
		return false;
	}
	nav(&s, 0, 0, 0, false, true);
	for (unsigned k = 0; k < 6; k++)
		nav(&s, -1, 0, 0, false, false);
	const unsigned lo = s.nset.val;
	for (unsigned k = 0; k < 6; k++)
		nav(&s, 1, 0, 0, false, false);
	const unsigned hi = s.nset.val;
	const enum ui_nav_res rb = ui_nav(&s, NT, 0, 0, 0, true, false);
	if (lo != 2400u || hi != 12000u || rb != NAV_NOTIF_SET || s.nset.val != 12000u) {
		snprintf(why, n, "the ends %u..%u, back %d with %u (want 2400..12000, the value shown kept)", lo, hi, rb,
		         s.nset.val);
		return false;
	}
	snprintf(why, n, "4 s to 8 s between the chevrons, the file unchanged until X, written \"time 8\"; 2.4..12 s; back "
	         "keeps the value shown");
	return true;
}

/* ---- 3. each row its own setting ---- */
static bool check3(unsigned ctl, char *why, size_t n)
{
	char f[64];
	folder();
	load(0);
	struct state s = notif_state(NSET_GAMES_STORAGE, ctl);
	frame(&s);
	const enum ui_nav_res r = ui_nav(&s, NT, 0, 0, 0, false, true);
	if (r != NAV_NOTIF_SET || s.nset.kind != NSET_GAMES_STORAGE) {
		snprintf(why, n, "X on the Storage row: %d, kind %u (want %d)", r, s.nset.kind, NSET_GAMES_STORAGE);
		return false;
	}
	write_pick(&s);
	file_text("notif-games-storage", f, sizeof f);
	if (strcmp(f, "storage not-in-games\n") || strcmp(S.cat[S.notif_cat].row[NSET_GAMES_STORAGE].value,
	                                                  "Not during games")) {
		snprintf(why, n, "the Storage file \"%s\", the row \"%s\"", f, S.cat[S.notif_cat].row[NSET_GAMES_STORAGE].value);
		return false;
	}
	for (unsigned k = 0; k < NSET_N; k++) {
		if (k == NSET_GAMES_STORAGE)
			continue;
		char p[700];
		struct stat st;
		snprintf(p, sizeof p, "%s/%s", D, nset_defs[k].file);
		if (!stat(p, &st)) {
			snprintf(why, n, "%s written too", nset_defs[k].file);
			return false;
		}
	}
	if (nset_games_shows(F.notif, NOTIF_T_STORAGE) || !nset_games_shows(F.notif, NOTIF_T_COPIES) ||
	    !nset_games_shows(F.notif, NOTIF_T_TITLE)) {
		snprintf(why, n, "over a title: Storage %d, Copies %d, Title %d (want 0 1 1)", nset_games_shows(F.notif,
		         NOTIF_T_STORAGE), nset_games_shows(F.notif, NOTIF_T_COPIES), nset_games_shows(F.notif, NOTIF_T_TITLE));
		return false;
	}
	snprintf(why, n, "Storage's row wrote \"storage not-in-games\" to its own file only; over a title Storage hidden, "
	         "Copies and a title's shown");
	return true;
}

/* ---- 4. Allow Pop-Up Notifications ---- */
static bool check4(unsigned ctl, char *why, size_t n)
{
	static struct notif_store st;
	unsigned v[NSET_N] = { 0 };
	notif_init(&st, NOTIF_DISPLAY_MS);
	st.ctl = ctl;
	v[NSET_POPUPS] = NSET_OFF;
	nset_apply(&st, v);
	notif_post(&st, NOTIF_T_COPIES, NOTIF_RESULT, 0, NULL, "Downloads and Copies", "Astro Bot copied", 1000000000ull);
	notif_turn(&st, 1100000000ull);
	if (notif_shown(&st) || notif_busy(&st) || notif_count(&st) != 1 || notif_at(&st, 0)->seen) {
		snprintf(why, n, "off: shown \"%s\", busy %d, %u kept, seen %d (want none up, one kept unseen)",
		         notif_shown(&st) ? notif_shown(&st) : "-", notif_busy(&st), notif_count(&st),
		         notif_count(&st) ? notif_at(&st, 0)->seen : 0);
		return false;
	}
	v[NSET_POPUPS] = NSET_ON;
	nset_apply(&st, v);
	notif_post(&st, NOTIF_T_STORAGE, NOTIF_RESULT, 0, NULL, "Storage", "3 titles on USB drive 1", 2000000000ull);
	const char *up = notif_shown(&st);
	if (!up || strcmp(up, "3 titles on USB drive 1")) {
		snprintf(why, n, "on again: shown \"%s\"", up ? up : "-");
		return false;
	}
	v[NSET_POPUPS] = NSET_OFF;
	nset_apply(&st, v);
	notif_turn(&st, 2100000000ull);
	const struct notif *e = notif_at(&st, 0);
	if (notif_shown(&st) || notif_busy(&st) || !e || e->seen) {
		snprintf(why, n, "off while up: shown \"%s\", busy %d, seen %d", notif_shown(&st) ? notif_shown(&st) : "-",
		         notif_busy(&st), e ? e->seen : -1);
		return false;
	}
	snprintf(why, n, "off: kept unseen, nothing up; on: the next post up; off while up: it ends unseen");
	return true;
}

/* ---- 8. the answer to the user's own action pops up with pop-ups off ---- */
static bool check8(unsigned ctl, char *why, size_t n)
{
	static struct notif_store st;
	unsigned v[NSET_N] = { 0 };
	const char *ans = "The notification setting was not saved";
	notif_init(&st, NOTIF_DISPLAY_MS);
	st.ctl = ctl;
	v[NSET_POPUPS] = NSET_OFF;
	nset_apply(&st, v);
	notif_post_answer(&st, NOTIF_T_SETTINGS, NOTIF_ERROR, NULL, notif_type_name(NOTIF_T_SETTINGS), ans, 1000000000ull);
	notif_turn(&st, 1100000000ull);
	const char *up = notif_shown(&st);
	if (!up || strcmp(up, ans)) {
		snprintf(why, n, "off: the answer not up (shown \"%s\", busy %d, %u kept)", up ? up : "-", notif_busy(&st),
		         notif_count(&st));
		return false;
	}
	notif_post(&st, NOTIF_T_COPIES, NOTIF_RESULT, 0, NULL, "Downloads and Copies", "Astro Bot copied", 1200000000ull);
	notif_turn(&st, 1000000000ull + NOTIF_DISPLAY_MS * 1000000ull);
	if (notif_shown(&st) || notif_busy(&st) || notif_count(&st) != 2) {
		snprintf(why, n, "off: after the answer's time shown \"%s\", busy %d, %u kept (want none up, two kept)",
		         notif_shown(&st) ? notif_shown(&st) : "-", notif_busy(&st), notif_count(&st));
		return false;
	}
	snprintf(why, n, "off: the answer up; an ordinary post after it kept, never up; nothing up after the answer's time");
	return true;
}

/* ---- 5. Show Preview ---- */
static const char *const MSG = "The HUD size was not saved";
static bool check5(unsigned ctl, char *why, size_t n)
{
	static struct notif_store st;
	static struct nb_box b;
	unsigned v[NSET_N] = { 0 };
	nb_ctl = ctl;
	notif_init(&st, NOTIF_DISPLAY_MS);
	v[NSET_PREVIEW] = NSET_OFF;
	nset_apply(&st, v);
	notif_post(&st, NOTIF_T_SETTINGS, NOTIF_ERROR, 0, NULL, notif_type_name(NOTIF_T_SETTINGS), MSG, 1000000000ull);
	const bool up = nb_layout_system(&font, W, H, &st, t, NT, &b);
	bool leak = strstr(b.l1, "HUD") != NULL;
	for (unsigned k = 0; k < b.l2n; k++)
		leak = leak || strstr(b.l2[k], "HUD") != NULL;
	if (!up || leak || strcmp(b.l1, "Settings") || b.l2n != 1 || strcmp(b.l2[0], "System")) {
		snprintf(why, n, "off: up %d, \"%s\" over \"%s\" (want Settings over System, no message)", up, b.l1,
		         b.l2n ? b.l2[0] : "-");
		nb_ctl = 0;
		return false;
	}
	v[NSET_PREVIEW] = NSET_ON;
	nset_apply(&st, v);
	nb_layout_system(&font, W, H, &st, t, NT, &b);
	nb_ctl = 0;
	if (b.l2n != 1 || strcmp(b.l2[0], MSG)) {
		snprintf(why, n, "on: line 2 \"%s\"", b.l2n ? b.l2[0] : "-");
		return false;
	}
	snprintf(why, n, "off: \"Settings\" over \"System\", the message hidden; on: the message");
	return true;
}

/* ---- 6. Display Time ---- */
static bool check6(unsigned ctl, char *why, size_t n)
{
	static struct notif_store st;
	unsigned v[NSET_N] = { 0 };
	if (nset_defs[NSET_TIME].n != NB_DISPLAY_NCHOICES) {
		snprintf(why, n, "the row's list %u, the banner's %u", nset_defs[NSET_TIME].n, NB_DISPLAY_NCHOICES);
		return false;
	}
	static const unsigned want[NB_DISPLAY_NCHOICES] = { 2400u, 4000u, 8000u, 12000u };
	for (unsigned i = 0; i < NB_DISPLAY_NCHOICES; i++)
		if (nb_display_ms_choices[i] != want[i]) {
			snprintf(why, n, "choice %u: %u", i, nb_display_ms_choices[i]);
			return false;
		}
	static const unsigned ms[2] = { 12000u, 2400u };
	for (unsigned i = 0; i < 2; i++) {
		notif_init(&st, NOTIF_DISPLAY_MS);
		st.ctl = ctl;
		v[NSET_TIME] = ms[i];
		nset_apply(&st, v);
		const uint64_t t0 = 5000000000ull, D_ns = (uint64_t)ms[i] * 1000000ull;
		notif_post(&st, NOTIF_T_STORAGE, NOTIF_RESULT, 0, NULL, "Storage", "3 titles on USB drive 1", t0);
		notif_turn(&st, t0 + D_ns - 1000000ull);
		const bool before = notif_shown(&st) != NULL;
		notif_turn(&st, t0 + D_ns);
		const bool after = notif_shown(&st) != NULL;
		if (!before || after) {
			snprintf(why, n, "%u ms: up 1 ms before its end %d, at its end %d (want 1 0)", ms[i], before, after);
			return false;
		}
	}
	snprintf(why, n, "12 s: up at 11.999 s, gone at 12 s; 2.4 s the same; the list nb_display_ms_choices");
	return true;
}

/* ---- 7. a two-valued row flips on one press ---- */
static bool check7(unsigned ctl, char *why, size_t n)
{
	char f[64];
	folder();
	load(0);
	struct state s = notif_state(NSET_POPUPS, ctl);
	frame(&s);
	static const char *const want_file[2] = { "popups off\n", "popups on\n" }, *const want_row[2] = { "Off", "On" };
	for (unsigned i = 0; i < 2; i++) {
		const enum ui_nav_res r = ui_nav(&s, NT, 0, 0, 0, false, true);
		if (r != NAV_NOTIF_SET || !s.nset.save || s.nset.adj || s.nset.kind != NSET_POPUPS) {
			snprintf(why, n, "press %u on Allow Pop-Up: %d, save %d, adjusting %d, kind %u (want NAV_NOTIF_SET, saved, "
			         "no adjustment)", i + 1, r, s.nset.save, s.nset.adj, s.nset.kind);
			return false;
		}
		write_pick(&s);
		frame(&s);
		file_text("notif-popups", f, sizeof f);
		if (strcmp(f, want_file[i]) || strcmp(S.cat[S.notif_cat].row[NSET_POPUPS].value, want_row[i])) {
			snprintf(why, n, "press %u: the file \"%s\", the row \"%s\" (want %s)", i + 1, f,
			         S.cat[S.notif_cat].row[NSET_POPUPS].value, want_row[i]);
			return false;
		}
	}
	s = notif_state(NSET_TIME, ctl);
	frame(&s);
	const enum ui_nav_res rt = ui_nav(&s, NT, 0, 0, 0, false, true);
	if (rt != NAV_MOVED || !s.nset.adj || s.nset.kind != NSET_TIME || s.nset.save) {
		snprintf(why, n, "X on Display Time: %d, adjusting %d, kind %u, save %d (want its adjustment open)", rt,
		         s.nset.adj, s.nset.kind, s.nset.save);
		return false;
	}
	snprintf(why, n, "X on Allow Pop-Up wrote \"popups off\" at once, X again \"popups on\", no adjustment; X on Display "
	         "Time adjusts");
	return true;
}

/* ---- 9. a two-valued row offers its confirm hint ---- */
/* The hint row hs[0..n) drawn where hint_row lays it out (each verb at its x on hint_base, in the text layer) */
static bool hints_at(const struct ui_list *l, const struct hint *hs, unsigned n)
{
	struct hint_pos hp[HINT_MAX];
	hint_row(&font, hs, n, hp);
	for (unsigned i = 0; i < n; i++)
		if (!has_text_c(l, UI_LABEL, hp[i].verb_x, hint_base(&font), hs[i].verb, NULL))
			return false;
	return true;
}
static bool check9(unsigned ctl, char *why, size_t n)
{
	folder();
	load(0);
	static const struct hint two[2] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, NSET_TOGGLE_HINT } },
	                         one[1] = { { PROMPT_BACK, "Back" } };
	struct layers L;
	for (unsigned k = 0; k < NSET_N; k++) {
		struct state s = notif_state(k, ctl);
		frame(&s);
		render(&s, &L);
		const bool toggle = nset_defs[k].n == 2;
		if (toggle ? !hints_at(&L.over, two, 2) : !hints_at(&L.over, one, 1) || hints_at(&L.over, two, 2)) {
			snprintf(why, n, "row %u (%s) focused: want the hints %s", k, nset_defs[k].label,
			         toggle ? "Back and \"" NSET_TOGGLE_HINT "\"" : "Back alone");
			return false;
		}
	}
	snprintf(why, n, "the seven two-valued rows: Back and \"" NSET_TOGGLE_HINT "\"; Display Time: Back alone");
	return true;
}

/* ---- previews ---- */
static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}
static void png_chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n)
{
	uint8_t h[8];
	put_be32(h, n);
	memcpy(h + 4, type, 4);
	fwrite(h, 1, 8, f);
	if (n)
		fwrite(d, 1, n, f);
	uLong crc = crc32(crc32(0L, Z_NULL, 0), (const Bytef *)type, 4);
	if (n)
		crc = crc32(crc, d, n);
	put_be32(h, (uint32_t)crc);
	fwrite(h, 1, 4, f);
}
static void preview(const char *dir, const char *name)
{
	uint8_t *raw = malloc((size_t)H * (W * 3 + 1));
	if (!raw)
		return;
	for (unsigned y = 0; y < H; y++) {
		uint8_t *r = raw + (size_t)y * (W * 3 + 1);
		r[0] = 0;
		for (unsigned x = 0; x < W; x++) {
			const uint32_t p = px[(size_t)y * W + x];
			r[1 + x * 3] = (uint8_t)(p >> 16);
			r[2 + x * 3] = (uint8_t)(p >> 8);
			r[3 + x * 3] = (uint8_t)p;
		}
	}
	char path[512];
	snprintf(path, sizeof path, "%s/%s.png", dir, name);
	FILE *f = fopen(path, "wb");
	if (f) {
		static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
		fwrite(sig, 1, 8, f);
		uint8_t ihdr[13] = { 0 };
		put_be32(ihdr, W);
		put_be32(ihdr + 4, H);
		ihdr[8] = 8;
		ihdr[9] = 2;
		png_chunk(f, "IHDR", ihdr, 13);
		uLongf zn = compressBound((uLong)H * (W * 3 + 1));
		uint8_t *z = malloc(zn);
		compress2(z, &zn, raw, (uLong)H * (W * 3 + 1), 6);
		png_chunk(f, "IDAT", z, (uint32_t)zn);
		png_chunk(f, "IEND", NULL, 0);
		free(z);
		fclose(f);
		printf("        %s\n", path);
	} else
		printf("[warn] %s: cannot write\n", path);
	free(raw);
}
static void previews(const char *dir)
{
	printf("== the previews\n");
	struct layers L;
	/* the category at its defaults, its first row focused */
	folder();
	load(0);
	struct state s = notif_state(NSET_POPUPS, 0);
	frame(&s);
	render(&s, &L);
	preview(dir, "notif-settings-default");
	/* Display Time adjusting: X, then right (8 s shown) */
	s = notif_state(NSET_TIME, 0);
	frame(&s);
	nav(&s, 0, 0, 0, false, true);
	nav(&s, 1, 0, 0, false, false);
	render(&s, &L);
	preview(dir, "notif-settings-adjust");
	/* Show Preview off (its file), its row focused, a Settings notification's banner up at rest over the rows */
	folder();
	put("notif-preview", "preview off\n");
	load(0);
	static struct notif_store st;
	static struct nb_box b;
	notif_init(&st, NOTIF_DISPLAY_MS);
	nset_apply(&st, F.notif);
	notif_post(&st, NOTIF_T_SETTINGS, NOTIF_ERROR, 0, NULL, notif_type_name(NOTIF_T_SETTINGS), MSG, 1000000000ull);
	s = notif_state(NSET_PREVIEW, 0);
	frame(&s);
	s.nb = nb_layout_system(&font, W, H, &st, t, NT, &b) ? &b : NULL;
	s.nb_a = 2048u;
	render(&s, &L);
	preview(dir, "notif-banner-nopreview");
	/* a two-valued row focused (Storage, at its default): the hints Back and Change */
	folder();
	load(0);
	s = notif_state(NSET_GAMES_STORAGE, 0);
	frame(&s);
	render(&s, &L);
	preview(dir, "notif-settings-toggle-hint");
}

int main(int argc, char **argv)
{
	size_t al = 0, rl = 0;
	char err[256];
	void *afn = read_all("shell/font/ui.afn", &al), *raw = read_all("shell/font/ui.r8", &rl);
	if (!afn || !raw || ui_font_parse(&font, afn, al, err, sizeof err)) {
		fprintf(stderr, "[error] shell/font/ui.afn or ui.r8 (run from the repository root, after make)\n");
		return 1;
	}
	font.atlas = raw;
	px = malloc((size_t)W * H * 4);
	if (!px)
		return 1;
	geom = lib_geom_for(H);
	static struct lib_title lt[NT];
	for (unsigned k = 0; k < NT; k++) {
		const unsigned side[LIB_NCARDS] = { geom.small, geom.large, geom.grid, geom.lift, geom.page, geom.store };
		uint8_t **dst[LIB_NCARDS] = { &lt[k].cover, &lt[k].large, &lt[k].grid, &lt[k].lift, &lt[k].page, &lt[k].store };
		for (unsigned c = 0; c < LIB_NCARDS; c++) {
			*dst[c] = malloc((size_t)side[c] * side[c] * 4);
			if (!*dst[c])
				return 1;
			memset(*dst[c], 128, (size_t)side[c] * side[c] * 4);
		}
		lib_cover_finish(&lt[k], &geom);
	}
	if (lib_atlas_build(&atlas, &geom, lt, NT))
		return 1;
	img = (struct ui_image){ atlas.rgba, atlas.w, atlas.h };
	snprintf(t[0].name, sizeof t[0].name, "Sample");
	t[0].tile = -1;
	ui_tok_rgba(TH->ground, GROUND);
	snprintf(g_base, sizeof g_base, "/tmp/notif_set_test.XXXXXX");
	if (!mkdtemp(g_base)) {
		fprintf(stderr, "[error] mkdtemp\n");
		return 1;
	}

	typedef bool (*check_fn)(unsigned, char *, size_t);
	static const struct { check_fn fn; const char *label; unsigned ctl; const char *ctl_name; } checks[] = {
		{ check1, "1. the rows from the user's files", HUDO_CTL_ANY, "any (a refused file's value taken)" },
		{ check2, "2. the adjustment, the launcher's path", HUDO_UI_CTL_SAVE_IN_NAV, "save-in-nav (the pick asks nothing)" },
		{ check3, "3. each row its own setting", NSET_UI_CTL_ROW_BLIND, "row-blind (the first row's setting on every row)" },
		{ check4, "4. Allow Pop-Up Notifications", NOTIF_CTL_POPUP_ALWAYS, "popup-always (the setting ignored)" },
		{ check5, "5. Show Preview", NB_CTL_PREVIEW_FIXED, "preview-fixed (Show Preview fixed on)" },
		{ check6, "6. Display Time", NOTIF_CTL_TIME_FIXED, "time-fixed (always 4 s)" },
		{ check7, "7. a two-valued row flips on one press", NSET_UI_CTL_TOGGLE_SLIDER,
		  "toggle-slider (a two-valued row adjusts as a slider)" },
		{ check8, "8. the answer to the user's own action is seen", NOTIF_CTL_ANSWER_OBEYS,
		  "answer-obeys (the answer obeys Allow Pop-Up Notifications)" },
		{ check9, "9. a two-valued row offers its confirm hint", NSET_UI_CTL_NO_TOGGLE_HINT,
		  "no-toggle-hint (Back alone on a two-valued row)" },
	};
	const unsigned nc = sizeof checks / sizeof checks[0];
	char what[600], why[400];
	for (unsigned i = 0; i < nc; i++) {
		const bool ok = checks[i].fn(0, why, sizeof why);
		snprintf(what, sizeof what, "%s: %s", checks[i].label, why);
		expect(ok, what);
	}
	printf("== controls (each fed into its check, which must fail)\n");
	for (unsigned i = 0; i < nc; i++) {
		const bool pass = checks[i].fn(checks[i].ctl, why, sizeof why);
		printf("        control %s: %s (%s)\n", checks[i].ctl_name, pass ? "NOT SEEN" : "seen", why);
		snprintf(what, sizeof what, "control seen: %u, %s", i + 1, checks[i].ctl_name);
		expect(!pass, what);
	}
	if (argc == 3 && !strcmp(argv[1], "--png")) {
		mkdir(argv[2], 0755);
		previews(argv[2]);
	}
	printf("notif_set_test: %u checks, %u controls, %d failed\n", nc, nc, fails);
	return fails ? 1 : 0;
}
