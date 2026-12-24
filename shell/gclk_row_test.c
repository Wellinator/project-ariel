/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > Advanced's GPU clock and temperature limit rows (launcher/gclk_row.h; the rows:
 * launcher/settings.h; the pad and the drawing: launcher/home.h nav_settings, settings_scene; the writes:
 * launcher.c gcr_save; DESIGN.md "Settings, Advanced (the GPU clock)"; the contract: TODO/power.md, "For the UI track:
 * the GPU clock row"), CPU only, run from the repository root (the font).
 *
 *   ./shell/gclk_row_test [--png DIR]      (make -C shell check)
 *
 * The files are written in a folder under /tmp (the data folder <root>/system_data/priv/arielos) and read only
 * through system/libs/gpu_clock.h (sys_facts_read_gcr); a pick is written as launcher.c does (gclk_choice_save,
 * gclk_limit_save on st.gcr.val). The scene at 1920 x 1080, drawn by launcher/ui.h's reference.
 * Checks (the places are the prototype's CSS in design px, written here, not taken from home.h):
 *   1. the rows: Advanced is WGP map, GPU clock, Temperature limit; the files' values ("1500 MHz", "88 °C"); missing
 *      files read as 1000 MHz and 85 °C; a refused clock file as 1000 MHz, and the panel's status says so
 *   2. the clock's list, the launcher's path (each input followed by the loop's frame: Settings rebuilt, then
 *      home.h ui_neighbours, ui_nav on copies of the state): X on the row opens the list on the saved point, the five
 *      points drawn at the menu's pens (x 549, tops 349 + 56 k) with the saved one's dot, the hint "Done"; down twice
 *      and X is NAV_GCLK with 2000 (the file unchanged by every frame before it), written: "fixed 2000"; X on the
 *      list's saved point asks nothing; back closes it and asks nothing; a shoulder does nothing while it is open
 *   3. the limit's adjustment: X adjusts (the value between CHEV_L and CHEV at their pens), right three times shows
 *      91 °C in the panel's Headline in its risk colour, X is NAV_GCLK with 91, written: "limit 91"; left stops at 65,
 *      right at 100; back ends the adjustment and keeps the value shown (NAV_GCLK)
 *   4. the risk colour: none from 65 to 85 (the row's value dim, the panel's value ink), hud-held-2 F2B84B at 86,
 *      hud-held-3 F2726B at 100, each degree between a step (green strictly falling); the value on the unfocused row
 *      in it; the hint "Below 70 °C" from 65 to 69 only
 *   5. the clock's status from the launcher's state: limited by temperature (cools to the limit less 10), a failed
 *      write's answer as it came, not managed, the clock now
 *   6. Settings > Performance's HUD opacity (launcher/hud_opacity.h; the author, 2026-12-18), the same slider: the
 *      row "HUD opacity" from its file ("80 %", no source line), X adjusts, left shows 60 % between the chevrons (the
 *      file unchanged), X is NAV_HUD_OPACITY with 60, written as launcher.c does: "opacity 60"; left stops at 20,
 *      right at 100; back keeps the value shown
 *   7. its HUD size and position (the author, 2026-12-19), the same grammar: the rows "HUD size" ("Small" from its
 *      file) and "HUD position" ("Top left", no file), no source line; X adjusts the size at Small, right shows
 *      Medium between the chevrons (the file unchanged), X is NAV_HUD_SIZE, written "size medium"; the position:
 *      left stops at Top left, right at Bottom right, X is NAV_HUD_POSITION, written "position bottom-right"
 * Controls, each a code defect (GCR_CTL_*, launcher/gclk_row.h; HUDO_UI_CTL_*, launcher/hud_opacity.h) fed into its
 * check, which must fail: SAVE_IN_NAV (2, 3), BACK_SAVES (2), NO_RISK (4), RISK_AT_85 (4), HINT_AT_85 (4), NO_LATCH
 * (5), HUDO_UI_CTL_SAVE_IN_NAV (6, 7).
 * --png DIR: previews of the rows, the list, the adjustment, the risk and the status.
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
static float INK[4], GROUND[4], FOCUS[4], DIM[4];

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

/* A new data folder: the clock file (NULL: none) and the limit file (NULL: none), read into F. */
static void files(const char *clock, const char *limit)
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
	if (clock)
		put(GCLK_NAME, clock);
	if (limit)
		put(GCLK_LIMIT_NAME, limit);
	memset(&F, 0, sizeof F);
	sys_facts_read_gcr(&F, D);
	settings_build(&F, &S);
}

/* ---- the scene ---- */
static struct layers fresh(void)
{
	return (struct layers){ { q[0], 0, 16384, false, 0, 0 }, { q[1], 0, 16384, false, 0, 0 }, { q[2], 0, 16384, false, 0, 0 },
	                        { q[3], 0, 16384, false, 0, 0 } };
}

/* Settings > Advanced, the rows focused on row r */
static struct state adv_state(unsigned r, unsigned ctl)
{
	struct state s = { .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .pad = true,
	                   .set = &S, .move_e = 1.0f, .scat = S.adv_cat, .srows = true,
	                   .srow = r, .pwr_can = true };
	s.gcr.ctl = ctl;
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

/* One frame of the launcher's loop after an input (launcher.c): Settings rebuilt, then the backdrop cache's plan,
 * which runs ui_nav on copies of the state (home.h ui_neighbours) */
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
/* launcher.c gcr_save: the pick written, the files read again */
static int save(struct state *s)
{
	char why[PATH_MAX + 96];
	const int rc = s->gcr.save == GCR_SAVE_CLOCK ? gclk_choice_save(D, s->gcr.val, why, sizeof why)
	             : s->gcr.save == GCR_SAVE_LIMIT ? gclk_limit_save(D, s->gcr.val, why, sizeof why) : -2;
	s->gcr.save = GCR_SAVE_NONE;
	const struct gcr_run run = F.gcr.run;
	sys_facts_read_gcr(&F, D);
	F.gcr.run = run;
	settings_build(&F, &S);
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
/* s drawn in style anywhere (any place): its first quad's colour into col; false: not drawn */
static bool find_text(const struct ui_list *l, unsigned style, const char *s, float col[4])
{
	struct ui_quad w[256];
	struct ui_list want = { w, 0, 256, false, 0, 0 };
	ui_text(&want, &font, style, 0, 100, s, (const float[4]){ 0, 0, 0, 0 });
	for (unsigned i = 0; want.n && i + want.n <= l->n; i++) {
		const int dx = l->q[i].x - w[0].x, dy = l->q[i].y - w[0].y;
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == w[k].x + dx && l->q[i + k].y == w[k].y + dy && l->q[i + k].w == w[k].w &&
		       l->q[i + k].h == w[k].h && l->q[i + k].u == w[k].u && l->q[i + k].v == w[k].v)
			k++;
		if (k == want.n) {
			if (col)
				memcpy(col, l->q[i].rgba, 4 * sizeof(float));
			return true;
		}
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
/* the hint word drawn (any place) */
static bool has_word(const struct layers *L, const char *w)
{
	return find_text(&L->over, UI_LABEL, w, NULL) || find_text(&L->over, UI_BODY, w, NULL);
}
/* text as the panel wraps it (Label, its 470 px) drawn line by line in Label at the panel's text column (x 1288 + 1 +
 * 32): every line found */
static bool panel_drawn(const struct layers *L, const char *text)
{
	char lines[12][200];
	const unsigned n = notice_wrap(&font, UI_LABEL, text, 536 - 2 * 33, lines, 12);
	for (unsigned k = 0; k < n; k++) {
		struct ui_quad w[256];
		struct ui_list want = { w, 0, 256, false, 0, 0 };
		ui_text(&want, &font, UI_LABEL, 1288 + 33, 100, lines[k], (const float[4]){ 0, 0, 0, 0 });
		bool at = false;
		for (unsigned i = 0; want.n && !at && i + want.n <= L->over.n; i++) {
			const int dy = L->over.q[i].y - w[0].y;
			unsigned j = 0;
			while (j < want.n && L->over.q[i + j].x == w[j].x && L->over.q[i + j].y == w[j].y + dy &&
			       L->over.q[i + j].u == w[j].u && L->over.q[i + j].v == w[j].v)
				j++;
			at = j == want.n;
		}
		if (!at)
			return false;
	}
	return n > 0;
}

/* The prototype's places (home.html CSS): the rows at x 520 from y 176, 72 tall, 8 apart; the value right-aligned
 * at 520 + 720 - 28; the menu 12 px under the row, its border 1 and padding 8, an item 56 tall (8 + 40 + 8), its text
 * 20 px in; the chevrons 22 px, 12 px from the value. */
#define ROW_Y(i)   (176 + (i) * 80)
#define MENU_TOP   (ROW_Y(1) + 72 + 12)
#define IT_TOP(k)  (MENU_TOP + 1 + 8 + (k) * 56)
#define IT_X       (520 + 1 + 8 + 20)
#define VAL_R      (520 + 720 - 28)

/* ---- 1. the rows ---- */
static bool check1(unsigned ctl, char *why, size_t n)
{
	files("fixed 1500\n", "limit 88\n");
	const struct set_cat *c = &S.cat[S.adv_cat];
	if (c->n != 3 || strcmp(c->row[0].label, "WGP map") || strcmp(c->row[1].label, "GPU clock") ||
	    strcmp(c->row[2].label, "Temperature limit") || S.gclk_row != 1 || S.glim_row != 2) {
		snprintf(why, n, "Advanced's rows: %u (%s, %s, %s)", c->n, c->row[0].label, c->n > 1 ? c->row[1].label : "-",
		         c->n > 2 ? c->row[2].label : "-");
		return false;
	}
	if (strcmp(c->row[1].value, "1500 MHz") || strcmp(c->row[2].value, "88 \xc2\xb0" "C")) {
		snprintf(why, n, "the values \"%s\", \"%s\" (want 1500 MHz, 88 C)", c->row[1].value, c->row[2].value);
		return false;
	}
	files(NULL, NULL);
	if (strcmp(S.cat[S.adv_cat].row[1].value, "1000 MHz") || strcmp(S.cat[S.adv_cat].row[2].value, "85 \xc2\xb0" "C")) {
		snprintf(why, n, "missing files: \"%s\", \"%s\" (want 1000 MHz, 85 C)", S.cat[S.adv_cat].row[1].value,
		         S.cat[S.adv_cat].row[2].value);
		return false;
	}
	files("fixed 1600\n", "limit 120\n");
	struct state s = adv_state(1, ctl);
	struct layers L;
	render(&s, &L);
	char p[400];
	gcr_clock_status(&S.gcr, ctl, p, sizeof p);
	if (strcmp(S.cat[S.adv_cat].row[1].value, "1000 MHz") || strcmp(S.cat[S.adv_cat].row[2].value, "85 \xc2\xb0" "C") ||
	    !strstr(p, "could not be read") || !panel_drawn(&L, p)) {
		snprintf(why, n, "refused files: \"%s\", \"%s\", the panel \"%.200s\"", S.cat[S.adv_cat].row[1].value,
		         S.cat[S.adv_cat].row[2].value, p);
		return false;
	}
	/* no source line on the two rows' panels (the author, 2026-12-18); the WGP map's row keeps its own (the finder
	 * sees one) */
	for (unsigned r = 0; r < 3; r++) {
		struct state s3 = adv_state(r, ctl);
		render(&s3, &L);
		unsigned seen = 0;
		for (unsigned k = 0; k < SET_NSRC; k++)
			seen += find_text(&L.over, UI_LABEL, set_src_text[k], NULL);
		if (seen != (r == 0)) {
			snprintf(why, n, "row %u's panel: %u source lines (want %u)", r, seen, r == 0);
			return false;
		}
	}
	snprintf(why, n, "WGP map, GPU clock 1500 MHz, Temperature limit 88 C; missing 1000 / 85; refused 1000 / 85 said; "
	         "no source line on the two");
	return true;
}

/* ---- 2. the clock's list ---- */
static bool check2(unsigned ctl, char *why, size_t n)
{
	files("fixed 1500\n", NULL);
	struct state s = adv_state(0, ctl);
	struct layers L;
	char f0[64], f1[64];
	frame(&s);
	if (nav(&s, 0, 1, 0, false, false) != NAV_MOVED || s.srow != 1) {
		snprintf(why, n, "down from the WGP map: row %u", s.srow);
		return false;
	}
	const enum ui_nav_res r1 = nav(&s, 0, 0, 0, false, true);
	frame(&s);      /* a frame with no input: the plan again */
	render(&s, &L);
	if (r1 != NAV_MOVED || !s.gcr.list || s.gcr.sel != 2) {
		snprintf(why, n, "X on the row: %d, list %d, focused point %u (want 2: 1500)", r1, s.gcr.list, s.gcr.sel);
		return false;
	}
	for (unsigned k = 0; k < GCLK_NPOINTS; k++) {
		char v[24];
		snprintf(v, sizeof v, "%d MHz", GCLK_POINTS[k]);
		if (!has_text_c(&L.over, UI_BODY, IT_X, ui_baseline(&font, UI_BODY, IT_TOP(k) + 8), v, k == 2 ? GROUND : INK)) {
			snprintf(why, n, "the point %s not at (%d, %d) in %s", v, IT_X, IT_TOP(k), k == 2 ? "the ground's colour" : "ink");
			return false;
		}
	}
	const int iw = 720 - 2 * 9;
	if (!has_shape(&L.img, PS_DOT, 520 + 9 + iw - 20 - 12, IT_TOP(2) + (56 - 12) / 2) || !has_word(&L, "Done")) {
		snprintf(why, n, "the saved point's dot or the hint Done not drawn");
		return false;
	}
	if (nav(&s, 0, 0, 1, false, false) != NAV_NONE || s.sec != SEC_SETTINGS || !s.gcr.list) {
		snprintf(why, n, "a shoulder with the list open: section %u, list %d", s.sec, s.gcr.list);
		return false;
	}
	file_text(GCLK_NAME, f0, sizeof f0);
	nav(&s, 0, 1, 0, false, false);
	nav(&s, 0, 1, 0, false, false);
	nav(&s, 0, 1, 0, false, false);         /* past the last point: stays on 2000 */
	file_text(GCLK_NAME, f1, sizeof f1);
	if (s.gcr.sel != 4 || strcmp(f0, f1)) {
		snprintf(why, n, "down three times: point %u, the file \"%s\" then \"%s\"", s.gcr.sel, f0, f1);
		return false;
	}
	const enum ui_nav_res r2 = ui_nav(&s, NT, 0, 0, 0, false, true);
	if (r2 != NAV_GCLK || s.gcr.save != GCR_SAVE_CLOCK || s.gcr.val != 2000 || s.gcr.list) {
		snprintf(why, n, "X on 2000: %d, save %u value %d, list %d", r2, s.gcr.save, s.gcr.val, s.gcr.list);
		return false;
	}
	save(&s);
	frame(&s);
	file_text(GCLK_NAME, f1, sizeof f1);
	if (strcmp(f1, "fixed 2000\n") || strcmp(S.cat[S.adv_cat].row[1].value, "2000 MHz")) {
		snprintf(why, n, "the file \"%s\", the row \"%s\"", f1, S.cat[S.adv_cat].row[1].value);
		return false;
	}
	/* X on the saved point, then back after a move: neither asks */
	nav(&s, 0, 0, 0, false, true);
	const enum ui_nav_res r3 = nav(&s, 0, 0, 0, false, true);
	nav(&s, 0, 0, 0, false, true);
	nav(&s, 0, -1, 0, false, false);
	const enum ui_nav_res r4 = ui_nav(&s, NT, 0, 0, 0, true, false);
	frame(&s);
	file_text(GCLK_NAME, f1, sizeof f1);
	if (r3 != NAV_MOVED || r4 != NAV_MOVED || s.gcr.list || s.gcr.save || strcmp(f1, "fixed 2000\n") || !s.srows ||
	    s.srow != 1) {
		snprintf(why, n, "X on the saved point %d, back %d (want moved, nothing asked), list %d, the file \"%s\", row %u",
		         r3, r4, s.gcr.list, f1, s.srow);
		return false;
	}
	snprintf(why, n, "opened on 1500, five points at their pens, the dot, Done; 2000 written; same point and back ask nothing");
	return true;
}

/* ---- 3. the limit's adjustment ---- */
static bool check3(unsigned ctl, char *why, size_t n)
{
	files(NULL, "limit 88\n");
	struct state s = adv_state(2, ctl);
	struct layers L;
	char f0[64], f1[64];
	frame(&s);
	if (nav(&s, 0, 0, 0, false, true) != NAV_MOVED || !s.gcr.adj || s.gcr.lim != 88) {
		snprintf(why, n, "X on the limit: adjusting %d at %d", s.gcr.adj, s.gcr.lim);
		return false;
	}
	file_text(GCLK_LIMIT_NAME, f0, sizeof f0);
	for (unsigned k = 0; k < 3; k++)
		nav(&s, 1, 0, 0, false, false);
	file_text(GCLK_LIMIT_NAME, f1, sizeof f1);
	render(&s, &L);
	float risk[4], hc[4];
	gcr_risk_rgba(91, 0, risk);
	const char *v = "91 \xc2\xb0" "C";
	const int vw = ui_text_width(&font, UI_BODY, v), xr = VAL_R - 22, xv = xr - 12 - vw;
	const bool chev = has_shape(&L.img, PS_CHEV_R, xr, ROW_Y(2) + 25) && has_shape(&L.img, PS_CHEV_L, xv - 12 - 22, ROW_Y(2) + 25);
	const bool val = has_text_c(&L.over, UI_BODY, xv, ui_baseline(&font, UI_BODY, ROW_Y(2) + 16), v, GROUND);
	const bool head = find_text(&L.over, UI_HEADLINE, v, hc) && col_eq(hc, risk);
	if (s.gcr.lim != 91 || strcmp(f0, f1) || !chev || !val || !head || !has_word(&L, "Done")) {
		snprintf(why, n, "right three times: %d, the file \"%s\" then \"%s\", chevrons %d, value %d, the panel's value in "
		         "its risk colour %d", s.gcr.lim, f0, f1, chev, val, head);
		return false;
	}
	const enum ui_nav_res r = ui_nav(&s, NT, 0, 0, 0, false, true);
	if (r != NAV_GCLK || s.gcr.save != GCR_SAVE_LIMIT || s.gcr.val != 91 || s.gcr.adj) {
		snprintf(why, n, "X: %d, save %u value %d, adjusting %d", r, s.gcr.save, s.gcr.val, s.gcr.adj);
		return false;
	}
	save(&s);
	file_text(GCLK_LIMIT_NAME, f1, sizeof f1);
	if (strcmp(f1, "limit 91\n") || strcmp(S.cat[S.adv_cat].row[2].value, "91 \xc2\xb0" "C")) {
		snprintf(why, n, "the file \"%s\", the row \"%s\"", f1, S.cat[S.adv_cat].row[2].value);
		return false;
	}
	nav(&s, 0, 0, 0, false, true);
	for (unsigned k = 0; k < 40; k++)
		nav(&s, -1, 0, 0, false, false);
	const int lo = s.gcr.lim;
	for (unsigned k = 0; k < 40; k++)
		nav(&s, 1, 0, 0, false, false);
	const int hi = s.gcr.lim;
	nav(&s, -1, 0, 0, false, false);
	const enum ui_nav_res rb = ui_nav(&s, NT, 0, 0, 0, true, false);
	if (lo != GCLK_LIMIT_MIN || hi != GCLK_LIMIT_MAX || rb != NAV_GCLK || s.gcr.val != 99 || s.gcr.adj || !s.srows) {
		snprintf(why, n, "the ends %d..%d, back %d with %d (want the value shown kept: 99), adjusting %d", lo, hi, rb,
		         s.gcr.val, s.gcr.adj);
		return false;
	}
	snprintf(why, n, "88 + 3 = 91 between the chevrons, its risk colour in the panel, written; 65..100; back keeps 99");
	return true;
}

/* ---- 6. Settings > Performance's HUD opacity (launcher/hud_opacity.h; the same slider grammar as the limit) ---- */
static struct state perf_state(unsigned ctl)
{
	struct state s = adv_state(0, 0);
	s.scat = S.perf_cat;
	s.srow = S.hudo_row;
	s.hudo.ctl = ctl;
	return s;
}
/* launcher.c's NAV_HUD_OPACITY: the pick written (hud_opacity_keep), the file read again (the launcher's g_hud_opacity) */
static int hudo_write(struct state *s)
{
	char why[PATH_MAX + 96];
	const int rc = hudo_save(D, s->hudo.val, why, sizeof why);
	s->hudo.save = false;
	hudo_load(D, &F.hud_opacity, 0, why, sizeof why);
	settings_build(&F, &S);
	return rc;
}
static bool check6(unsigned ctl, char *why, size_t n)
{
	char f0[64], f1[64];
	files(NULL, NULL);
	put(HUDO_NAME, "opacity 80\n");
	char w[PATH_MAX + 96];
	hudo_load(D, &F.hud_opacity, 0, w, sizeof w);
	settings_build(&F, &S);
	const struct set_cat *c = &S.cat[S.perf_cat];
	if (strcmp(c->name, "Performance") || S.hudo_row != 1 || strcmp(c->row[1].label, "HUD opacity") ||
	    strcmp(c->row[1].value, "80 %") || c->row[1].src != SET_SRC_NONE) {
		snprintf(why, n, "the row: \"%s\" %u \"%s\" = \"%s\"", c->name, S.hudo_row, c->row[1].label, c->row[1].value);
		return false;
	}
	struct state s = perf_state(ctl);
	frame(&s);
	if (nav(&s, 0, 0, 0, false, true) != NAV_MOVED || !s.hudo.adj || s.hudo.val != 80) {
		snprintf(why, n, "X on the row: adjusting %d at %u", s.hudo.adj, s.hudo.val);
		return false;
	}
	file_text(HUDO_NAME, f0, sizeof f0);
	nav(&s, -1, 0, 0, false, false);
	file_text(HUDO_NAME, f1, sizeof f1);
	struct layers L;
	render(&s, &L);
	const char *v = "60 %";
	const int vw = ui_text_width(&font, UI_BODY, v), xr = VAL_R - 22, xv = xr - 12 - vw;
	const bool chev = has_shape(&L.img, PS_CHEV_R, xr, ROW_Y(1) + 25) && has_shape(&L.img, PS_CHEV_L, xv - 12 - 22, ROW_Y(1) + 25);
	const bool val = has_text_c(&L.over, UI_BODY, xv, ui_baseline(&font, UI_BODY, ROW_Y(1) + 16), v, GROUND);
	if (s.hudo.val != 60 || strcmp(f0, f1) || !chev || !val || !has_word(&L, "Done")) {
		snprintf(why, n, "left: %u, the file \"%s\" then \"%s\", chevrons %d, value %d", s.hudo.val, f0, f1, chev, val);
		return false;
	}
	const enum ui_nav_res r = ui_nav(&s, NT, 0, 0, 0, false, true);
	if (r != NAV_HUD_OPACITY || !s.hudo.save || s.hudo.val != 60 || s.hudo.adj) {
		snprintf(why, n, "X: %d, save %d value %u, adjusting %d", r, s.hudo.save, s.hudo.val, s.hudo.adj);
		return false;
	}
	hudo_write(&s);
	file_text(HUDO_NAME, f1, sizeof f1);
	if (strcmp(f1, "opacity 60\n") || strcmp(S.cat[S.perf_cat].row[1].value, "60 %")) {
		snprintf(why, n, "the file \"%s\", the row \"%s\"", f1, S.cat[S.perf_cat].row[1].value);
		return false;
	}
	nav(&s, 0, 0, 0, false, true);
	for (unsigned k = 0; k < 8; k++)
		nav(&s, -1, 0, 0, false, false);
	const unsigned lo = s.hudo.val;
	for (unsigned k = 0; k < 8; k++)
		nav(&s, 1, 0, 0, false, false);
	const unsigned hi = s.hudo.val;
	const enum ui_nav_res same = ui_nav(&s, NT, 0, 0, 0, false, true);      /* 100 shown, 60 saved: written */
	hudo_write(&s);
	nav(&s, 0, 0, 0, false, true);
	nav(&s, -1, 0, 0, false, false);
	const enum ui_nav_res rb = ui_nav(&s, NT, 0, 0, 0, true, false);
	if (lo != 20 || hi != 100 || same != NAV_HUD_OPACITY || rb != NAV_HUD_OPACITY || s.hudo.val != 80 || s.hudo.adj ||
	    !s.srows) {
		snprintf(why, n, "the ends %u..%u, X %d, back %d with %u (want the value shown kept: 80), adjusting %d", lo, hi,
		         same, rb, s.hudo.val, s.hudo.adj);
		return false;
	}
	snprintf(why, n, "80 - 20 = 60 between the chevrons, written \"opacity 60\"; 20..100; back keeps 80");
	return true;
}

/* ---- 7. Settings > Performance's HUD size and position (the author, 2026-12-19; the opacity's grammar) ---- */
/* launcher.c's NAV_HUD_SIZE / NAV_HUD_POSITION: the pick written (hud_place_keep), the files read again */
static int hudp_write(struct state *s)
{
	char why[PATH_MAX + 96];
	const int rc = hudset_save(s->hudo.kind, D, s->hudo.val, why, sizeof why);
	s->hudo.save = false;
	hudset_load(HUDSET_SIZE, D, &F.hud_size, 0, why, sizeof why);
	hudset_load(HUDSET_POSITION, D, &F.hud_position, 0, why, sizeof why);
	settings_build(&F, &S);
	return rc;
}
static bool check7(unsigned ctl, char *why, size_t n)
{
	char f0[64], f1[64], w[PATH_MAX + 96];
	files(NULL, NULL);
	put(HUDS_NAME, "size small\n");
	hudset_load(HUDSET_SIZE, D, &F.hud_size, 0, w, sizeof w);
	hudset_load(HUDSET_POSITION, D, &F.hud_position, 0, w, sizeof w);
	settings_build(&F, &S);
	const struct set_cat *c = &S.cat[S.perf_cat];
	if (S.huds_row != 2 || S.hudp_row != 3 || strcmp(c->row[2].label, "HUD size") || strcmp(c->row[2].value, "Small") ||
	    strcmp(c->row[3].label, "HUD position") || strcmp(c->row[3].value, "Top left") || c->row[2].src != SET_SRC_NONE ||
	    c->row[3].src != SET_SRC_NONE) {
		snprintf(why, n, "the rows: %u \"%s\" = \"%s\", %u \"%s\" = \"%s\"", S.huds_row, c->row[2].label, c->row[2].value,
		         S.hudp_row, c->row[3].label, c->row[3].value);
		return false;
	}
	struct state s = perf_state(ctl);
	s.srow = S.huds_row;
	frame(&s);
	if (nav(&s, 0, 0, 0, false, true) != NAV_MOVED || !s.hudo.adj || s.hudo.kind != HUDSET_SIZE || s.hudo.val != 60) {
		snprintf(why, n, "X on the size row: adjusting %d kind %u at %u", s.hudo.adj, s.hudo.kind, s.hudo.val);
		return false;
	}
	file_text(HUDS_NAME, f0, sizeof f0);
	nav(&s, 1, 0, 0, false, false);
	file_text(HUDS_NAME, f1, sizeof f1);
	struct layers L;
	render(&s, &L);
	const char *v = "Medium";
	const int vw = ui_text_width(&font, UI_BODY, v), xr = VAL_R - 22, xv = xr - 12 - vw;
	const bool chev = has_shape(&L.img, PS_CHEV_R, xr, ROW_Y(2) + 25) && has_shape(&L.img, PS_CHEV_L, xv - 12 - 22, ROW_Y(2) + 25);
	const bool val = has_text_c(&L.over, UI_BODY, xv, ui_baseline(&font, UI_BODY, ROW_Y(2) + 16), v, GROUND);
	if (s.hudo.val != 80 || strcmp(f0, f1) || !chev || !val) {
		snprintf(why, n, "right: %u, the file \"%s\" then \"%s\", chevrons %d, value %d", s.hudo.val, f0, f1, chev, val);
		return false;
	}
	enum ui_nav_res r = ui_nav(&s, NT, 0, 0, 0, false, true);
	if (r != NAV_HUD_SIZE || !s.hudo.save || s.hudo.val != 80 || s.hudo.adj) {
		snprintf(why, n, "X on the size: %d, save %d value %u, adjusting %d", r, s.hudo.save, s.hudo.val, s.hudo.adj);
		return false;
	}
	hudp_write(&s);
	file_text(HUDS_NAME, f1, sizeof f1);
	if (strcmp(f1, "size medium\n") || strcmp(S.cat[S.perf_cat].row[2].value, "Medium")) {
		snprintf(why, n, "the size's file \"%s\", the row \"%s\"", f1, S.cat[S.perf_cat].row[2].value);
		return false;
	}
	s.srow = S.hudp_row;
	nav(&s, 0, 0, 0, false, true);
	nav(&s, -1, 0, 0, false, false);
	const unsigned lo = s.hudo.val;
	for (unsigned k = 0; k < 6; k++)
		nav(&s, 1, 0, 0, false, false);
	const unsigned hi = s.hudo.val;
	r = ui_nav(&s, NT, 0, 0, 0, false, true);
	if (s.hudo.kind != HUDSET_POSITION || lo != HUD_TOP_LEFT || hi != HUD_BOTTOM_RIGHT || r != NAV_HUD_POSITION ||
	    !s.hudo.save) {
		snprintf(why, n, "the position: kind %u, the ends %u..%u, X %d, save %d", s.hudo.kind, lo, hi, r, s.hudo.save);
		return false;
	}
	hudp_write(&s);
	file_text(HUDP_NAME, f1, sizeof f1);
	if (strcmp(f1, "position bottom-right\n") || strcmp(S.cat[S.perf_cat].row[3].value, "Bottom right") ||
	    strcmp(S.cat[S.perf_cat].row[2].value, "Medium")) {
		snprintf(why, n, "the position's file \"%s\", the rows \"%s\", \"%s\"", f1, S.cat[S.perf_cat].row[3].value,
		         S.cat[S.perf_cat].row[2].value);
		return false;
	}
	snprintf(why, n, "Small read, right to Medium between the chevrons, written \"size medium\"; the position Top left "
	         "..Bottom right, written \"position bottom-right\"");
	return true;
}

/* ---- 4. the risk colour ---- */
static bool check4(unsigned ctl, char *why, size_t n)
{
	float prev[4] = { 0 }, c[4] = { 0 };
	for (int v = GCLK_LIMIT_MIN; v <= GCLK_LIMIT_MAX; v++) {
		char lim[32];
		snprintf(lim, sizeof lim, "limit %d\n", v);
		files(NULL, lim);
		/* the rail focused (the rows unfocused): the limit row's value in its colour */
		struct state s = adv_state(0, ctl);
		s.srows = false;
		struct layers L;
		render(&s, &L);
		char txt[24];
		gcr_limit_text(v, txt, sizeof txt);
		float rc[4], pc[4];
		const int vb = ui_baseline(&font, UI_BODY, ROW_Y(2) + 16);
		const bool row = find_text(&L.over, UI_BODY, txt, rc);
		(void)vb;
		struct state s2 = adv_state(2, ctl);
		render(&s2, &L);
		const bool pan = find_text(&L.over, UI_HEADLINE, txt, pc);
		char p[600];
		gcr_limit_note(&S.gcr, v, ctl, p, sizeof p);
		const bool hint = strstr(p, "Below 70") != NULL;
		if (!row || !pan || hint != (v < 70) || !panel_drawn(&L, p)) {
			snprintf(why, n, "%d: row value drawn %d, panel value drawn %d, the low hint %d", v, row, pan, hint);
			return false;
		}
		const bool hot = gcr_risk_rgba(v, ctl, c);
		if (v <= 85) {
			if (hot || !col_eq(rc, DIM) || !col_eq(pc, INK)) {
				snprintf(why, n, "%d coloured (risk %d, the row's value dim %d, the panel's ink %d)", v, hot,
				         col_eq(rc, DIM), col_eq(pc, INK));
				return false;
			}
			continue;
		}
		const float a[3] = { 0xF2 / 255.0f, 0xB8 / 255.0f, 0x4B / 255.0f }, b[3] = { 0xF2 / 255.0f, 0x72 / 255.0f, 0x6B / 255.0f };
		if (!hot || !col_eq(rc, c) || !col_eq(pc, c) || (v == 86 && !col_eq(c, a)) || (v == 100 && !col_eq(c, b)) ||
		    (v > 86 && !(c[1] < prev[1]))) {
			snprintf(why, n, "%d: risk %d (%.3f %.3f %.3f), row %d, panel %d, a step from %d %d", v, hot, c[0], c[1], c[2],
			         col_eq(rc, c), col_eq(pc, c), v - 1, v > 86 ? c[1] < prev[1] : 1);
			return false;
		}
		memcpy(prev, c, sizeof prev);
	}
	snprintf(why, n, "neutral 65..85 (dim row, ink panel), F2B84B at 86 to F2726B at 100 in 15 steps, the hint 65..69");
	return true;
}

/* ---- 5. the clock's status ---- */
static bool check5(unsigned ctl, char *why, size_t n)
{
	static const struct { struct gcr_run r; const char *want; } cs[] = {
		{ { true, true, true, true, 2000, 1000, 0, "", false }, "Limited by temperature now: 1000 MHz until the board cools to 78" },
		{ { true, true, false, true, 2000, 0, 2, "refused: 2000 MHz above the ceiling", false },
		  "The last change failed: refused: 2000 MHz above the ceiling" },
		{ { true, false, false, false, 1000, 0, -1, "", false }, "This system does not set the clock" },
		{ { true, true, false, true, 1750, 1750, 0, "ok", false }, "Now 1750 MHz." },
		{ { true, true, true, false, 1000, 1000, 0, "ok", true }, "the temperature guard did not start" },
		{ { true, true, false, false, 1750, 1000, 0, "ok", false }, "Now 1000 MHz, the launcher's." },
	};
	for (unsigned i = 0; i < sizeof cs / sizeof cs[0]; i++) {
		files("fixed 2000\n", "limit 88\n");
		F.gcr.run = cs[i].r;
		struct state s = adv_state(1, ctl);
		struct layers L;
		render(&s, &L);
		char p[400];
		gcr_clock_status(&S.gcr, ctl, p, sizeof p);
		if (!strstr(p, cs[i].want) || !panel_drawn(&L, p)) {
			snprintf(why, n, "state %u: the panel \"%.300s\" lacks \"%s\"", i, p, cs[i].want);
			return false;
		}
	}
	snprintf(why, n, "limited (to 78 under a limit of 88), a failure's answer, not managed, the clock now");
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
static void shot(const char *dir, const char *name, const char *clock, const char *limit, unsigned row, bool rows,
                 const struct gcr_run *run, int opens, int moves)
{
	files(clock, limit);
	if (run)
		F.gcr.run = *run;
	struct state s = adv_state(row, 0);
	s.srows = rows;
	if (opens)
		nav(&s, 0, 0, 0, false, true);
	for (int k = 0; k < (moves < 0 ? -moves : moves); k++)
		nav(&s, row == 1 ? 0 : moves < 0 ? -1 : 1, row == 1 ? (moves < 0 ? -1 : 1) : 0, 0, false, false);
	struct layers L;
	render(&s, &L);
	preview(dir, name);
}
static void previews(const char *dir)
{
	printf("== the previews\n");
	const struct gcr_run now = { true, true, false, false, 1500, 1000, 0, "ok", false };
	const struct gcr_run hot = { true, true, true, true, 2000, 1000, 0, "ok", false };
	const struct gcr_run bad = { true, true, false, true, 2000, 0, 1, "gpu-clock-set: refused 2000 1000: ceiling 1500", false };
	shot(dir, "1-clock-row", "fixed 1500\n", NULL, 1, true, &now, 0, 0);
	shot(dir, "2-clock-list", "fixed 1500\n", NULL, 1, true, &now, 1, 1);
	shot(dir, "3-clock-latched", "fixed 2000\n", "limit 88\n", 1, true, &hot, 0, 0);
	shot(dir, "4-clock-failed", "fixed 2000\n", NULL, 1, true, &bad, 0, 0);
	shot(dir, "5-limit-85", NULL, NULL, 2, true, &now, 0, 0);
	shot(dir, "6-limit-adjust-92", NULL, "limit 88\n", 2, true, &now, 1, 4);
	shot(dir, "7-limit-100", NULL, "limit 100\n", 2, true, &now, 0, 0);
	shot(dir, "8-limit-66-hint", NULL, "limit 66\n", 2, true, &now, 0, 0);
	shot(dir, "9-rail-limit-95", "fixed 1750\n", "limit 95\n", 0, false, &now, 0, 0);
	/* Settings > Performance's HUD opacity: the row focused at 80, then adjusting to 60 */
	for (unsigned k = 0; k < 2; k++) {
		files(NULL, NULL);
		put(HUDO_NAME, "opacity 80\n");
		char w[PATH_MAX + 96];
		hudo_load(D, &F.hud_opacity, 0, w, sizeof w);
		settings_build(&F, &S);
		struct state s = perf_state(0);
		frame(&s);
		if (k) {
			nav(&s, 0, 0, 0, false, true);
			nav(&s, -1, 0, 0, false, false);
		}
		struct layers L;
		render(&s, &L);
		preview(dir, k ? "11-hud-opacity-adjust-60" : "10-hud-opacity-80");
	}
	/* its HUD size row focused at Medium (no file: the default), then adjusting (X) */
	for (unsigned k = 0; k < 2; k++) {
		files(NULL, NULL);
		char w[PATH_MAX + 96];
		hudset_load(HUDSET_SIZE, D, &F.hud_size, 0, w, sizeof w);
		settings_build(&F, &S);
		struct state s = perf_state(0);
		s.srow = S.huds_row;
		frame(&s);
		if (k)
			nav(&s, 0, 0, 0, false, true);
		struct layers L;
		render(&s, &L);
		preview(dir, k ? "menu-settings-hud-size-adjust-1920" : "menu-settings-hud-size-1920");
	}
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
	ui_tok_rgba(TH->ink, INK);
	ui_tok_rgba(TH->ground, GROUND);
	ui_tok_rgba(TH->has_focus ? TH->focus : TH->ink, FOCUS);
	ui_tok_rgba(TH->dim, DIM);
	snprintf(g_base, sizeof g_base, "/tmp/gclk_row_test.XXXXXX");
	if (!mkdtemp(g_base)) {
		fprintf(stderr, "[error] mkdtemp\n");
		return 1;
	}

	char what[600], why[400];
	bool ok;
#define RUN(fn, label) do { ok = fn(0, why, sizeof why); snprintf(what, sizeof what, "%s: %s", label, why); expect(ok, what); } while (0)
	RUN(check1, "1. the rows");
	RUN(check2, "2. the clock's list, the launcher's path");
	RUN(check3, "3. the limit's adjustment");
	RUN(check4, "4. the risk colour");
	RUN(check5, "5. the clock's status");
	RUN(check6, "6. Performance's HUD opacity (a slider, written by the launcher)");
	RUN(check7, "7. Performance's HUD size and position (the same grammar, written by the launcher)");

	printf("== controls (each fed into its check, which must fail)\n");
	static const struct { unsigned ctl; unsigned check; const char *name; } ctl[] = {
		{ GCR_CTL_SAVE_IN_NAV, 2, "save-in-nav (2: the clock's pick asks nothing)" },
		{ GCR_CTL_BACK_SAVES, 2, "back-saves (2: back on the list saves the focused point)" },
		{ GCR_CTL_SAVE_IN_NAV, 3, "save-in-nav (3: the limit's pick asks nothing)" },
		{ GCR_CTL_NO_RISK, 4, "no-risk (4: the limit never coloured)" },
		{ GCR_CTL_RISK_AT_85, 4, "risk-at-85 (4: the tested value coloured)" },
		{ GCR_CTL_HINT_AT_85, 4, "hint-at-85 (4: the low hint at every value)" },
		{ GCR_CTL_NO_LATCH, 5, "no-latch (5: the panel never says limited by temperature)" },
		{ HUDO_UI_CTL_SAVE_IN_NAV, 6, "hudo-save-in-nav (6: the HUD opacity's pick asks nothing)" },
		{ HUDO_UI_CTL_SAVE_IN_NAV, 7, "hudo-save-in-nav (7: the HUD size's pick asks nothing)" },
	};
	const unsigned nctl = sizeof ctl / sizeof ctl[0];
	for (unsigned i = 0; i < nctl; i++) {
		bool pass;
		switch (ctl[i].check) {
		case 2: pass = check2(ctl[i].ctl, why, sizeof why); break;
		case 3: pass = check3(ctl[i].ctl, why, sizeof why); break;
		case 4: pass = check4(ctl[i].ctl, why, sizeof why); break;
		case 6: pass = check6(ctl[i].ctl, why, sizeof why); break;
		case 7: pass = check7(ctl[i].ctl, why, sizeof why); break;
		default: pass = check5(ctl[i].ctl, why, sizeof why); break;
		}
		printf("        control %s: %s (%s)\n", ctl[i].name, pass ? "NOT SEEN" : "seen", why);
		snprintf(what, sizeof what, "control seen: %s", ctl[i].name);
		expect(!pass, what);
	}

	if (argc == 3 && !strcmp(argv[1], "--png")) {
		mkdir(argv[2], 0755);
		previews(argv[2]);
	}
	printf("gclk_row_test: 6 checks, %u controls, %d failed\n", nctl, fails);
	return fails ? 1 : 0;
}
