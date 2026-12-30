/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > Advanced, the WGP map, version 1 (launcher/wgp_screen.h, launcher/wgp_draw.h; the
 * category and its row: launcher/settings.h; the navigation and the panel: launcher/home.h nav_settings,
 * settings_scene; DESIGN.md "Settings, Advanced (the WGP map)"; home.html wgRowsHtml, wgActs, wgPreview, wgMove,
 * wgConfirm, wgBack, wgDo), CPU only, run from the repository root (the font).
 *
 *   ./shell/wgp_screen_test [--png DIR]      (make -C shell check)
 *
 * Every state is built from files in a folder under /tmp, as system/test_wgp_map.c builds them (the data folder's
 * wgp-map and wgp-health, /run/ariel's wgp-source, a fake /sys with this board's product_uuid), and read only through
 * system/libs/wgp_map.h (wgpm_load). The scenarios (the prototype's ?wst, its v36 map 1f 0f 1f 0f and the factory
 * map 07 07 07 07):
 *   factory     no map file, the factory map recorded, a fused start
 *   validated   v36 validated, a health run at 1000 and 2000 MHz (its WGPs passed, SE0 SA1's WGP 4 failed)
 *   pending     validated v36 with 1f 0f 1f 1f pending (not tried), a start that ran v36
 *   restored    validated v36, the last pending map rejected, SE1 SA1's WGP 4 failed, a fallback-validated start
 *   not-known   no map, no health record (the factory map not recorded), a fused start
 *   override    validated, with the ESP switch ARIEL/wgp-fused present (/run/ariel/wgp-fused), a fused start
 *   not-applied validated, a start whose masks did not take
 *   override-cmdline  validated, a start whose masks came from the kernel command line (wgp-source "cmdline")
 * The scene at 1920 x 1080 (launcher/home.h scene(), drawn by launcher/ui.h's reference as the launcher's --dump does).
 * Checks (the places are the prototype's CSS in design px, written here, not taken from wgp_draw.h):
 *   1. the category: Storage, Advanced, Power last; Advanced's first row "WGP map" (then the GPU clock and the
 *      temperature limit: shell/gclk_row_test) with the shown map's compute units
 *      (24, 36, 38, "Not known yet") at the value's pen before the chevron
 *   2. the map open (validated): the header and its line at their pens, the lanes' names and CUs at 280, 360, 456,
 *      536 (24 between the SEs), the slots' fills (on: ink; off: no fill; focused: the focus colour; the failed WGP's
 *      strike at its centre), the key's words, the one row Restore factory with "24 compute units", the hint "Switch
 *      off", the slot's panel with WGPM_TEXT_PAIRS (and in 8: Apply's panel with WGPM_TEXT_POWER)
 *   3. a switch: the line "34 compute units · 1 change, not applied", the changed bar under the slot, Apply "1 change",
 *      the key's "Changed", and the map file not written
 *   4. the failed WGP: ok asks "Switch on WGP 4 of SE0 · SA1?" (Keep it off focused, the slot tinted), Keep leaves it
 *      off, Switch on switches it
 *   5. a row's last WGP: refused with the toast "Each row keeps one WGP at least", the draft unchanged
 *   6. back with changes: "Discard 1 change?" (Keep editing focused); Keep editing keeps them; Discard closes the map
 *      and drops the draft
 *   7. Restore factory focused shows the factory map in the lanes (40 % lanes, SE0 SA0 "6 CUs"); its question
 *      ("Keep this map" focused); Restore factory writes (wgpm_restore_factory), the toast, the map read again: Factory,
 *      "24 compute units · at the next start, 36 now", Restart now, Restore factory off "At the next start"
 *   8. Apply: the toast, the map read again (Pending validation, 38 CUs, "Unchecked" in the key), Restart now opens
 *      Settings > Power's restart question in the rows' place and back returns to the map; Cancel the new map: the
 *      toast, Validated again
 *   9. the override: the row's note says the start ignored the map (the boot drive's file; then the command line's
 *      mask, its own sentence), the line "this start ignored the map", Apply's panel "Saved for when the override is
 *      gone."
 *  10. the factory map not known: the row "Not known yet", never "0 compute units"; the slots empty, no CUs, no key,
 *      ok does nothing, no ok hint, Apply off "Not known yet"
 *  11. restored and not applied: their headers, the restored sentence, Apply off "Not on this start"
 *  12. the notification banner opaque (launcher/notif_draw.h, the pop-up since the toast went, 2026-12-22), moved
 *      down to y 128 (its top-right place since 2026-12-22 is over the bar, the same on both screens): the pixels inside its plate past its corners the same over the map open (a change, Restore
 *      factory focused) and over the Advanced category's rows, their fill glass-strong composited over the ground
 *      (Aurora 09202B)
 *  13. the rows under the key: Apply focused, its ring 24 px at least (DESIGN.md's card gap) under the key's drawn
 *      foot; every scenario, with and without a change, each question: the last box with its ring above the hints (964)
 *  14. Restore factory with wgp-health not written (a rename that fails for it): the map restored, the toast
 *      WGS_T_FACTORY_REC
 *  15. the launcher's path, every scenario: ui_nav from the Home bar (R1, R1, down to Advanced, X on the rail, X on
 *      the row), each input followed by the loop's frame (Settings' rows refreshed, the backdrop's plan: home.h
 *      ui_neighbours, ui_nav on copies of the state), one frame more with no input; the map open on its first slot,
 *      its header drawn (the board, 2026-12-16: the probes closed the map in the frame it opened)
 * Controls, each a code defect (WGS_CTL_*, launcher/wgp_screen.h) fed into its check, which must fail: NO_SE_GAP,
 * FOCUS_INK, NO_STRIKE (2); NO_CHG_BAR, WRITE_EARLY (3); NO_CONFIRM (4); NO_TOAST (5); NO_DISCARD (6); NO_PREVIEW,
 * NO_RELOAD (7); NO_RELOAD (8); NO_OVERRIDE (9); ZERO_CUS (10, 1); GLASS_TOAST (12); NO_ROW_GAP (13); APPLIED (11);
 * NO_SAY (2, 8); OV_FILE (9); REC_OK (14); NEIGH_SHARED (15).
 * --png DIR: one preview per scenario (the map open) and per step of the edit.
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
	void *p = malloc(n > 0 ? (size_t)n : 1);
	if (p && fread(p, 1, (size_t)n, f) != (size_t)n) {
		free(p);
		p = NULL;
	}
	fclose(f);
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

/* ---- the files (system/test_wgp_map.c's layout) ---- */
#define UUID "8f3c2a71-5b9e-4d06-a1c4-7e29d05b6f13"
static char g_base[256];
static unsigned g_case;
static char D[600], R[600], SY[700];

static void put(const char *path, const void *b, size_t n)
{
	FILE *f = fopen(path, "wb");
	if (!f || fwrite(b, 1, n, f) != n)
		fprintf(stderr, "[error] write %s\n", path);
	if (f)
		fclose(f);
}
static void mkdirs(const char *p)
{
	char b[800];
	snprintf(b, sizeof b, "%s", p);
	for (char *s = b + 1; *s; s++)
		if (*s == '/') {
			*s = 0;
			mkdir(b, 0755);
			*s = '/';
		}
	mkdir(b, 0755);
}

enum scn { SC_FACTORY, SC_VALIDATED, SC_PENDING, SC_RESTORED, SC_UNKNOWN, SC_OVERRIDE, SC_NOT_APPLIED, SC_CMDLINE,
	   SC_N };
static const char *const scn_name[SC_N] = { "factory", "validated", "pending", "restored", "not-known", "override",
	                                    "not-applied", "override-cmdline" };
static const wgpv_u8 V36[4] = { 0x1f, 0x0f, 0x1f, 0x0f }, FAC[4] = { 0x07, 0x07, 0x07, 0x07 };

static struct wgp_view V;
static struct sys_facts F;
static struct settings S;

/* A fresh folder holding scenario k's files; V reads them (its control ctl). */
static void scn(enum scn k, unsigned ctl)
{
	char p[900], T[600];
	snprintf(T, sizeof T, "%s/%02u-%s", g_base, ++g_case, scn_name[k]);
	snprintf(D, sizeof D, "%s/data", T);
	snprintf(R, sizeof R, "%s/run", T);
	snprintf(SY, sizeof SY, "%s/sys", T);
	mkdirs(D);
	mkdirs(R);
	snprintf(p, sizeof p, "%s/class/dmi/id", SY);
	mkdirs(p);
	snprintf(p, sizeof p, "%s/class/dmi/id/product_uuid", SY);
	put(p, UUID "\n", strlen(UUID) + 1);
	const wgpv_u32 id = wgpv_crc32((const wgpv_u8 *)UUID, (wgpv_u32)strlen(UUID));
	/* the health record: the factory map known, but for not-known */
	if (k != SC_UNKNOWN) {
		struct wgpm_health_rec h;
		wgpm_health_empty(&h, id);
		memcpy(h.factory, FAC, 4);
		h.factory_known = 1;
		if (k != SC_FACTORY) {
			h.run_mhz[0] = 1000;
			h.run_mhz[1] = 2000;
			memcpy(h.run_masks, V36, 4);
			for (unsigned sa = 0; sa < 4; sa++)
				for (unsigned w = 0; w < 5; w++)
					h.result[sa][w] = (V36[sa] >> w) & 1 ? WGPM_PASSED : WGPM_UNTESTED;
			h.result[1][4] = WGPM_FAILED;
		}
		if (k == SC_RESTORED) {
			h.last_outcome = WGPM_OUT_REJECTED;
			h.result[3][4] = WGPM_FAILED;
		}
		wgpv_u8 b[WGPM_H_SIZE];
		wgpm_health_encode(&h, b);
		snprintf(p, sizeof p, "%s/wgp-health", D);
		put(p, b, sizeof b);
	}
	/* the map file */
	if (k != SC_FACTORY && k != SC_UNKNOWN) {
		struct wgpv_var v;
		memset(&v, 0, sizeof v);
		v.board_id = id;
		memcpy(v.validated, V36, 4);
		if (k == SC_PENDING) {
			const wgpv_u8 pm[4] = { 0x1f, 0x0f, 0x1f, 0x1f };
			memcpy(v.pending, pm, 4);
			v.pending_state = WGPV_UNTRIED;
		}
		wgpv_u8 b[WGPV_SIZE];
		wgpv_encode(&v, b);
		snprintf(p, sizeof p, "%s/wgp-map", D);
		put(p, b, sizeof b);
	}
	/* this start's report (os/init/wgp_boot.h's format, as system/test_wgp_map.c writes it) */
	const char *src = k == SC_FACTORY || k == SC_UNKNOWN || k == SC_OVERRIDE
	                          ? "fused\ndecided fused\nmasks fused\nmodprobe amdgpu exit 0\nboard 0x0 product_uuid\nreason test\n"
	                  : k == SC_RESTORED
	                          ? "fallback-validated\ndecided fallback-validated\nmasks 0x1f,0x0f,0x1f,0x0f\nmodprobe amdgpu "
	                            "exit 0\nboard 0x0 product_uuid\nreason test\n"
	                  : k == SC_CMDLINE     /* system/test_wgp_map.c "override-cmdline": SRCM("cmdline", ...) */
	                          ? "cmdline\ndecided cmdline\nmasks 0x1f,0x1f,0x1f,0x1f\nmodprobe amdgpu exit 0\nboard 0x0 "
	                            "product_uuid\nreason test\n"
	                  : k == SC_NOT_APPLIED
	                          ? "not-applied\ndecided validated\nmodprobe amdgpu exit 0\nboard 0x0 product_uuid\nreason test\n"
	                          : "validated\ndecided validated\nmasks 0x1f,0x0f,0x1f,0x0f\nmodprobe amdgpu exit 0\nboard 0x0 "
	                            "product_uuid\nreason test\n";
	snprintf(p, sizeof p, "%s/wgp-source", R);
	put(p, src, strlen(src));
	if (k == SC_OVERRIDE) {
		snprintf(p, sizeof p, "%s/wgp-fused", R);
		put(p, "", 0);
	}
	memset(&V, 0, sizeof V);
	wgpm_cfg_default(&V.cfg);
	V.cfg.data_dir = D;
	V.cfg.run_dir = R;
	V.cfg.sys = SY;
	V.ctl = ctl;
	wgs_load(&V);
	memset(&F, 0, sizeof F);
	F.wgp = &V;
	settings_build(&F, &S);
}

/* the map file's bytes now (n; -1 absent) */
static long map_bytes(uint8_t *b, size_t n)
{
	char p[700];
	snprintf(p, sizeof p, "%s/wgp-map", D);
	FILE *f = fopen(p, "rb");
	if (!f)
		return -1;
	const long k = (long)fread(b, 1, n, f);
	fclose(f);
	return k;
}

/* ---- the scene ---- */
static struct layers fresh(void)
{
	return (struct layers){ { q[0], 0, 16384, false, 0, 0 }, { q[1], 0, 16384, false, 0, 0 }, { q[2], 0, 16384, false, 0, 0 },
	                        { q[3], 0, 16384, false, 0, 0 } };
}

/* Settings > Advanced, the rows focused, the WGP map's screen V */
static struct state adv_state(void)
{
	struct state s = { .marked = -1, .open = -1, .sec = SEC_SETTINGS, .zone = ZONE_CONTENT, .pad = true,
	                   .set = &S, .move_e = 1.0f, .scat = S.adv_cat, .srows = true,
	                   .srow = 0, .wgp = &V, .pwr_can = true };
	snprintf(s.clock, sizeof s.clock, "21:40");
	return s;
}

static void render(const struct state *s, struct layers *L)
{
	settings_build(&F, &S);         /* the row's value as the launcher's settings_refresh keeps it */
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

static enum ui_nav_res nav(struct state *s, int dx, int dy, bool back, bool ok)
{
	return ui_nav(s, NT, dx, dy, 0, back, ok);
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
		       (!col || (l->q[i + k].rgba[0] == col[0] && l->q[i + k].rgba[1] == col[1] && l->q[i + k].rgba[2] == col[2])))
			k++;
		if (k == want.n)
			return true;
	}
	return false;
}
static bool has_text(const struct ui_list *l, unsigned style, int x, int base, const char *s)
{
	return has_text_c(l, style, x, base, s, NULL);
}
/* How many times s is drawn in style anywhere. */
static unsigned count_text(const struct ui_list *l, unsigned style, const char *s)
{
	struct ui_quad w[256];
	struct ui_list want = { w, 0, 256, false, 0, 0 };
	ui_text(&want, &font, style, 0, 100, s, (const float[4]){ 0, 0, 0, 0 });
	unsigned n = 0;
	for (unsigned i = 0; want.n && i + want.n <= l->n; i++) {
		const int dx = l->q[i].x - w[0].x, dy = l->q[i].y - w[0].y;
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == w[k].x + dx && l->q[i + k].y == w[k].y + dy && l->q[i + k].w == w[k].w &&
		       l->q[i + k].h == w[k].h && l->q[i + k].u == w[k].u && l->q[i + k].v == w[k].v)
			k++;
		n += k == want.n;
	}
	return n;
}
/* a solid rectangle quad at exactly (x, y, w, h) in list l, colour col */
static bool has_rect(const struct ui_list *l, int x, int y, int w, int h, const float *col)
{
	for (unsigned i = 0; i < l->n; i++)
		if (l->q[i].x == x && l->q[i].y == y && l->q[i].w == w && l->q[i].h == h && l->q[i].rgba[0] == col[0] &&
		    l->q[i].rgba[1] == col[1] && l->q[i].rgba[2] == col[2] && l->q[i].rgba[3] == col[3])
			return true;
	return false;
}
/* every line of a note as the panel wraps it drawn in Label */
static bool note_drawn(const struct layers *L, const char *note)
{
	char lines[SET_NOTE_LINES][200];
	const unsigned k = notice_wrap(&font, UI_LABEL, note, set_pos().note_w, lines, SET_NOTE_LINES);
	for (unsigned i = 0; i < k; i++)
		if (!count_text(&L->over, UI_LABEL, lines[i]))
			return false;
	return k > 0;
}
/* a contract sentence drawn in the panel (launcher/wgp_draw.h: wrapped at the balance's 472 px, Label) */
static bool say_drawn(const struct layers *L, const char *say)
{
	char lines[SET_NOTE_LINES][200];
	const unsigned k = notice_wrap(&font, UI_LABEL, say, 472, lines, SET_NOTE_LINES);
	for (unsigned i = 0; i < k; i++)
		if (!count_text(&L->over, UI_LABEL, lines[i]))
			return false;
	return k > 0;
}
/* the pixel at (x, y) is rgb within 2 a channel */
static bool px_is(int x, int y, uint32_t rgb)
{
	const uint32_t p = px[(size_t)y * W + x];
	for (unsigned s = 0; s < 24; s += 8) {
		const int a = (int)((p >> s) & 255), b = (int)((rgb >> s) & 255);
		if (abs(a - b) > 2)
			return false;
	}
	return true;
}
static uint32_t px_at(int x, int y) { return px[(size_t)y * W + x] & 0xFFFFFF; }

/* ---- the places, from the prototype's CSS (design px; not wgp_draw.h's) ---- */
static const int LANE_Y[4] = { 280, 360, 456, 536 };  /* 176 + 6 + 40 + 36 + 8 + 14; + 80; + 80 + 16; + 80 */
#define HEAD_TOP 182                                    /* .srows top 166 + padding 10 + .wgh padding 6 */
#define LINE_TOP 222
#define KEY_TOP  628                                    /* the last lane's foot 608 + gap 8 + .wkey padding 12 */
#define KEY_BOT  664                                    /* the key's line: 628 + Label 36 */
#define NEXT_Y   700                                    /* 628 + 36 + 4 + .wkey margin-bottom 24 + gap 8 */
#define NEXT_UNK 616                                    /* no key: 608 + 8 */
static int slot_x(unsigned w) { return 520 + 28 + 128 + 16 + (int)w * 80; }
static int slot_y(unsigned sa) { return LANE_Y[sa] + 18; }
static int body_base(int line_top) { return ui_baseline(&font, UI_BODY, line_top); }
static int label_base(int line_top) { return ui_baseline(&font, UI_LABEL, line_top); }
static int title_base(int line_top) { return ui_baseline(&font, UI_TITLE, line_top); }
#define LX 548
#define VRIGHT (520 + 720 - 28)
/* a slot's fill as drawn: a pixel between its chips, under its 2 px ring */
static uint32_t slot_fill(unsigned sa, unsigned w) { return px_at(slot_x(w) + 36, slot_y(sa) + 4); }

static float INK[4], GROUND[4], FOCUS[4], DIM[4];

/* 1. the category */
static bool check1(unsigned ctl, char *why, size_t n)
{
	static const char *const want[SET_CATS] = { "Display", "Sound", "Controllers", "Performance", "Notifications",
		                                     "System", "Storage", "Advanced", "Debug Settings", "Power" };
	scn(SC_VALIDATED, ctl);
	for (unsigned c = 0; c < SET_CATS; c++)
		if (c >= S.ncat || strcmp(S.cat[c].name, want[c])) {
			snprintf(why, n, "category %u is \"%s\"", c, c < S.ncat ? S.cat[c].name : "-");
			return false;
		}
	if (S.adv_cat != 7 || S.power_cat != 9 || S.cat[7].n != 3 || strcmp(S.cat[7].row[0].label, "WGP map") ||
	    strcmp(S.cat[7].row[1].label, "GPU clock") || strcmp(S.cat[7].row[2].label, "Temperature limit")) {
		snprintf(why, n, "Advanced at %u, Power at %u, %u rows", S.adv_cat, S.power_cat, S.cat[7].n);
		return false;
	}
	static const struct { enum scn k; const char *v; } rows[] = {
		{ SC_FACTORY, "24 compute units" }, { SC_VALIDATED, "36 compute units" }, { SC_PENDING, "38 compute units" },
		{ SC_UNKNOWN, "Not known yet" },
	};
	for (unsigned i = 0; i < sizeof rows / sizeof rows[0]; i++) {
		scn(rows[i].k, ctl);
		struct state s = adv_state();
		struct layers L;
		render(&s, &L);
		const int vx = VRIGHT - 22 - 12 - ui_text_width(&font, UI_BODY, rows[i].v);
		if (strcmp(S.cat[S.adv_cat].row[0].value, rows[i].v) ||
		    !has_text(&L.over, UI_BODY, vx, body_base(176 + 16), rows[i].v)) {
			snprintf(why, n, "%s: the row's value \"%s\", want \"%s\" at %d", scn_name[rows[i].k],
			         S.cat[S.adv_cat].row[0].value, rows[i].v, vx);
			return false;
		}
		if (count_text(&L.over, UI_BODY, "0 compute units") || count_text(&L.over, UI_LABEL, "0 compute units")) {
			snprintf(why, n, "%s: \"0 compute units\" drawn", scn_name[rows[i].k]);
			return false;
		}
	}
	snprintf(why, n, "Storage, Advanced, Power last; \"WGP map\": 24, 36, 38 compute units, \"Not known yet\"");
	return true;
}

/* 2. the map open, validated */
static bool check2(unsigned ctl, char *why, size_t n)
{
	scn(SC_VALIDATED, ctl);
	struct state s = adv_state();
	if (nav(&s, 0, 0, false, true) != NAV_MOVED || !V.open) {
		snprintf(why, n, "ok on the row did not open the map");
		return false;
	}
	struct layers L;
	render(&s, &L);
	if (!has_text_c(&L.over, UI_TITLE, LX, title_base(HEAD_TOP), "WGP map \xc2\xb7 Validated", INK) ||
	    !has_text_c(&L.over, UI_LABEL, LX, label_base(LINE_TOP), "36 compute units \xc2\xb7 switch WGPs, then Apply", DIM)) {
		snprintf(why, n, "the header or its line not at its pen");
		return false;
	}
	static const char *const cus[4] = { "10 CUs", "8 CUs", "10 CUs", "8 CUs" };
	for (unsigned sa = 0; sa < 4; sa++) {
		const int base = body_base(LANE_Y[sa] + 16);
		if (!has_text(&L.over, UI_BODY, LX, base, wgs_sa_name[sa]) ||
		    !has_text(&L.over, UI_BODY, VRIGHT - ui_text_width(&font, UI_BODY, cus[sa]), base, cus[sa])) {
			snprintf(why, n, "lane %u's name or \"%s\" not at y %d", sa, cus[sa], LANE_Y[sa]);
			return false;
		}
	}
	/* fills: (0, 0) focused (the focus colour), (0, 1) on (ink), (1, 4) off (no fill: the lane) with its strike */
	if (!px_is(slot_x(0) + 36, slot_y(0) + 4, TH->focus.rgb)) {
		snprintf(why, n, "the focused slot's fill %06x, want the focus colour %06x", slot_fill(0, 0), TH->focus.rgb);
		return false;
	}
	if (!px_is(slot_x(1) + 36, slot_y(0) + 4, TH->ink.rgb)) {
		snprintf(why, n, "an on slot's fill %06x, want ink", slot_fill(0, 1));
		return false;
	}
	const uint32_t lane = px_at(slot_x(4) + 76, slot_y(1) + 4);    /* the lane past the last slot */
	if (slot_fill(1, 4) != lane) {
		snprintf(why, n, "an off slot filled (%06x, the lane %06x)", slot_fill(1, 4), lane);
		return false;
	}
	if (!px_is(slot_x(4) + 36, slot_y(1) + 18, TH->ink.rgb) || px_is(slot_x(4) + 36, slot_y(3) + 18, TH->ink.rgb) ||
	    px_at(slot_x(4) + 36, slot_y(3) + 18) != px_at(slot_x(4) + 36, slot_y(3) + 4)) {
		snprintf(why, n, "the failed WGP's strike: centre %06x (an off slot's centre %06x)", px_at(slot_x(4) + 36, slot_y(1) + 18),
		         px_at(slot_x(4) + 36, slot_y(3) + 18));
		return false;
	}
	/* the key, the row, the hint, the panel */
	const int kb = label_base(KEY_TOP);
	if (!has_text(&L.over, UI_LABEL, LX + 42, kb, "On, 2 CUs") || !count_text(&L.over, UI_LABEL, "Off") ||
	    !count_text(&L.over, UI_LABEL, "Failed") || count_text(&L.over, UI_LABEL, "Unchecked") ||
	    count_text(&L.over, UI_LABEL, "Changed")) {
		snprintf(why, n, "the key: not On, Off, Failed (at %d)", kb);
		return false;
	}
	if (!has_text(&L.over, UI_BODY, LX, body_base(NEXT_Y + 16), "Restore factory") ||
	    !has_text(&L.over, UI_BODY, VRIGHT - ui_text_width(&font, UI_BODY, "24 compute units"), body_base(NEXT_Y + 16),
	              "24 compute units") || count_text(&L.over, UI_BODY, "Apply")) {
		snprintf(why, n, "the rows: not Restore factory alone at %d", NEXT_Y);
		return false;
	}
	if (count_text(&L.over, UI_LABEL, "Switch off") != 1 || !count_text(&L.over, UI_TITLE, "SE0 \xc2\xb7 SA0 \xc2\xb7 WGP 0 \xc2\xb7 2 CUs") ||
	    !note_drawn(&L, "On \xc2\xb7 factory. Passed the check at 1000 and 2000 MHz.")) {
		snprintf(why, n, "the hint \"Switch off\" or the slot's panel missing");
		return false;
	}
	if (!say_drawn(&L, WGPM_TEXT_PAIRS)) {
		snprintf(why, n, "the slot's panel without WGPM_TEXT_PAIRS");
		return false;
	}
	snprintf(why, n, "header, line, 4 lanes at 280 360 456 536, fills, strike, key, Restore factory, hint, panel");
	return true;
}

/* open the map on scenario k */
static struct state open_map(enum scn k, unsigned ctl)
{
	scn(k, ctl);
	struct state s = adv_state();
	nav(&s, 0, 0, false, true);
	return s;
}

/* 3. a switch */
static bool check3(unsigned ctl, char *why, size_t n)
{
	struct state s = open_map(SC_VALIDATED, ctl);
	uint8_t before[64], after[64];
	const long nb = map_bytes(before, sizeof before);
	if (nav(&s, 0, 0, false, true) != NAV_MOVED || V.edit[0] != 0x1e) {
		snprintf(why, n, "ok on SE0 SA0's WGP 0 did not switch it off (%02x)", V.edit[0]);
		return false;
	}
	struct layers L;
	render(&s, &L);
	const long na = map_bytes(after, sizeof after);
	if (nb != na || memcmp(before, after, (size_t)(nb > 0 ? nb : 0))) {
		snprintf(why, n, "the map file written by a switch");
		return false;
	}
	if (!has_text(&L.over, UI_LABEL, LX, label_base(LINE_TOP), "34 compute units \xc2\xb7 1 change, not applied")) {
		snprintf(why, n, "the line not \"34 compute units · 1 change, not applied\"");
		return false;
	}
	/* the bar: 24 x 4, centred, its foot 10 px under the slot's; the focused slot's in the focus colour */
	if (!has_rect(&L.over, slot_x(0) + 24, slot_y(0) + 42, 24, 4, FOCUS)) {
		snprintf(why, n, "no changed bar at (%d, %d)", slot_x(0) + 24, slot_y(0) + 42);
		return false;
	}
	if (!has_text(&L.over, UI_BODY, LX, body_base(NEXT_Y + 16), "Apply") ||
	    !has_text(&L.over, UI_BODY, VRIGHT - ui_text_width(&font, UI_BODY, "1 change"), body_base(NEXT_Y + 16), "1 change") ||
	    !has_text(&L.over, UI_BODY, LX, body_base(NEXT_Y + 80 + 16), "Restore factory") ||
	    !count_text(&L.over, UI_LABEL, "Changed")) {
		snprintf(why, n, "Apply \"1 change\", Restore factory or the key's \"Changed\" missing");
		return false;
	}
	snprintf(why, n, "the line, the bar, Apply \"1 change\", \"Changed\", the file as it was");
	return true;
}

/* 4. the failed WGP */
static bool check4(unsigned ctl, char *why, size_t n)
{
	struct state s = open_map(SC_VALIDATED, ctl);
	nav(&s, 0, 1, false, false);    /* SE0 SA1 */
	for (int k = 0; k < 4; k++)
		nav(&s, 1, 0, false, false);    /* its WGP 4, off and failed */
	if (V.sa != 1 || V.w != 4) {
		snprintf(why, n, "the focus at %u %u", V.sa, V.w);
		return false;
	}
	nav(&s, 0, 0, false, true);
	if (V.ask != WGS_ASK_FAIL || V.ask_sel != 0 || (V.edit[1] & 0x10)) {
		snprintf(why, n, "ok on the failed WGP: ask %d sel %u, mask %02x", V.ask, V.ask_sel, V.edit[1]);
		return false;
	}
	struct layers L;
	render(&s, &L);
	const int qt = NEXT_Y + 6, a0 = qt + 40 + 14 + 8;
	if (!has_text(&L.over, UI_TITLE, LX, title_base(qt), "Switch on WGP 4 of SE0 \xc2\xb7 SA1?") ||
	    !has_text_c(&L.over, UI_BODY, LX, body_base(a0 + 16), "Keep it off", GROUND) ||
	    !has_text_c(&L.over, UI_BODY, LX, body_base(a0 + 80 + 16), "Switch on", INK) ||
	    count_text(&L.over, UI_BODY, "Restore factory")) {
		snprintf(why, n, "the question or its answers not in the rows' place");
		return false;
	}
	const uint32_t tint = slot_fill(1, 4), lane = px_at(slot_x(4) + 76, slot_y(1) + 4);
	if (tint == lane || px_is(slot_x(4) + 36, slot_y(1) + 4, TH->focus.rgb)) {
		snprintf(why, n, "the WGP asked about not tinted (%06x)", tint);
		return false;
	}
	nav(&s, 0, 0, false, true);     /* Keep it off */
	if (V.ask || (V.edit[1] & 0x10)) {
		snprintf(why, n, "Keep it off switched it");
		return false;
	}
	nav(&s, 0, 0, false, true);
	nav(&s, 0, 1, false, false);
	nav(&s, 0, 0, false, true);     /* Switch on */
	if (V.ask || !(V.edit[1] & 0x10)) {
		snprintf(why, n, "Switch on did not switch it (%02x)", V.edit[1]);
		return false;
	}
	snprintf(why, n, "asked with Keep it off focused, the slot tinted; Keep: off; Switch on: on");
	return true;
}

/* 5. a row's last WGP */
static bool check5(unsigned ctl, char *why, size_t n)
{
	struct state s = open_map(SC_VALIDATED, ctl);
	for (int w = 0; w < 4; w++) {
		nav(&s, 0, 0, false, true);
		nav(&s, 1, 0, false, false);
	}
	V.toast[0] = 0;
	const enum ui_nav_res r = nav(&s, 0, 0, false, true);
	if (V.edit[0] != 0x10 || r != NAV_NONE || strcmp(V.toast, "Each row keeps one WGP at least")) {
		snprintf(why, n, "the last WGP: mask %02x, nav %d, toast \"%s\"", V.edit[0], r, V.toast);
		return false;
	}
	snprintf(why, n, "refused, the toast \"%s\"", V.toast);
	return true;
}

/* 6. back with changes */
static bool check6(unsigned ctl, char *why, size_t n)
{
	struct state s = open_map(SC_VALIDATED, ctl);
	nav(&s, 0, 0, false, true);
	nav(&s, 0, 0, true, false);
	if (!V.open || V.ask != WGS_ASK_DISCARD || V.ask_sel != 0) {
		snprintf(why, n, "back with a change: open %d, ask %d", V.open, V.ask);
		return false;
	}
	struct layers L;
	render(&s, &L);
	const int qt = NEXT_Y + 6, a0 = qt + 40 + 14 + 8;
	if (!has_text(&L.over, UI_TITLE, LX, title_base(qt), "Discard 1 change?") ||
	    !has_text_c(&L.over, UI_BODY, LX, body_base(a0 + 16), "Keep editing", GROUND)) {
		snprintf(why, n, "\"Discard 1 change?\" with Keep editing focused not drawn");
		return false;
	}
	nav(&s, 0, 0, false, true);
	if (!V.open || wgs_changes(&V) != 1) {
		snprintf(why, n, "Keep editing lost the change");
		return false;
	}
	nav(&s, 0, 0, true, false);
	nav(&s, 0, 1, false, false);
	if (nav(&s, 0, 0, false, true) != NAV_MOVED || V.open || !s.srows || s.srow != 0) {
		snprintf(why, n, "Discard did not close the map");
		return false;
	}
	nav(&s, 0, 0, false, true);
	if (!V.open || wgs_changes(&V)) {
		snprintf(why, n, "the draft kept after Discard");
		return false;
	}
	snprintf(why, n, "asked, Keep editing kept it, Discard closed the map and dropped it");
	return true;
}

/* 7. Restore factory */
static bool check7(unsigned ctl, char *why, size_t n, bool png, const char *dir);
static void preview(const char *dir, const char *name);

static bool check7(unsigned ctl, char *why, size_t n, bool png, const char *dir)
{
	struct state s = open_map(SC_VALIDATED, ctl);
	for (int k = 0; k < 4; k++)
		nav(&s, 0, 1, false, false);
	if (V.z != WGS_ROWS) {
		snprintf(why, n, "down from the last lane: not the rows");
		return false;
	}
	struct layers L;
	render(&s, &L);
	if (png)
		preview(dir, "wgp-restore-preview");
	if (px_is(slot_x(3) + 36, slot_y(0) + 4, TH->ink.rgb) || !px_is(slot_x(0) + 36, slot_y(0) + 4, TH->ink.rgb) ||
	    !has_text(&L.over, UI_BODY, VRIGHT - ui_text_width(&font, UI_BODY, "6 CUs"), body_base(LANE_Y[0] + 16), "6 CUs")) {
		snprintf(why, n, "Restore factory focused: the lanes not the factory map (WGP 3 %06x)", slot_fill(0, 3));
		return false;
	}
	nav(&s, 0, 0, false, true);
	if (V.ask != WGS_ASK_RESTORE || V.ask_sel != 0) {
		snprintf(why, n, "ok on Restore factory asked nothing");
		return false;
	}
	render(&s, &L);
	if (png)
		preview(dir, "wgp-ask-restore");
	if (!count_text(&L.over, UI_TITLE, "Restore the factory map?") ||
	    !has_text_c(&L.over, UI_BODY, LX, body_base(NEXT_Y + 6 + 40 + 14 + 8 + 16), "Keep this map", GROUND)) {
		snprintf(why, n, "the question with Keep this map focused not drawn");
		return false;
	}
	nav(&s, 0, 1, false, false);
	V.toast[0] = 0;
	nav(&s, 0, 0, false, true);
	render(&s, &L);
	if (png)
		preview(dir, "wgp-restored-factory");
	if (strcmp(V.toast, WGS_T_FACTORY) || V.s.status != WGPM_ST_FACTORY ||
	    !has_text(&L.over, UI_TITLE, LX, title_base(HEAD_TOP), "WGP map \xc2\xb7 Factory") ||
	    !has_text(&L.over, UI_LABEL, LX, label_base(LINE_TOP), "24 compute units \xc2\xb7 at the next start, 36 now") ||
	    !has_text(&L.over, UI_BODY, LX, body_base(NEXT_Y + 16), "Restart now") ||
	    !has_text(&L.over, UI_BODY, VRIGHT - ui_text_width(&font, UI_BODY, "At the next start"), body_base(NEXT_Y + 96),
	              "At the next start")) {
		snprintf(why, n, "after Restore factory: toast \"%s\", status %s", V.toast, wgpm_status_name(V.s.status));
		return false;
	}
	snprintf(why, n, "the factory map in place, the question, written, read again: Factory, Restart now");
	return true;
}

/* 8. Apply, Restart now, Cancel the new map */
static bool check8(unsigned ctl, char *why, size_t n, bool png, const char *dir)
{
	struct state s = open_map(SC_VALIDATED, ctl);
	for (int k = 0; k < 3; k++)
		nav(&s, 0, 1, false, false);
	for (int k = 0; k < 4; k++)
		nav(&s, 1, 0, false, false);
	nav(&s, 0, 0, false, true);     /* SE1 SA1's WGP 4 on: not tested, no question */
	nav(&s, 0, 1, false, false);    /* Apply */
	struct layers L;
	render(&s, &L);
	if (png)
		preview(dir, "wgp-apply-focused");
	if (V.z != WGS_ROWS || V.r != 0 || V.edit[3] != 0x1f) {
		snprintf(why, n, "Apply not focused (zone %d row %u, mask %02x)", V.z, V.r, V.edit[3]);
		return false;
	}
	if (!say_drawn(&L, WGPM_TEXT_POWER)) {
		snprintf(why, n, "Apply's panel without WGPM_TEXT_POWER");
		return false;
	}
	V.toast[0] = 0;
	nav(&s, 0, 0, false, true);
	render(&s, &L);
	if (png)
		preview(dir, "wgp-applied-pending");
	if (strcmp(V.toast, WGS_T_SAVED) || V.s.status != WGPM_ST_PENDING ||
	    !has_text(&L.over, UI_TITLE, LX, title_base(HEAD_TOP), "WGP map \xc2\xb7 Pending validation") ||
	    !has_text(&L.over, UI_LABEL, LX, label_base(LINE_TOP), "38 compute units \xc2\xb7 at the next start, 36 now") ||
	    !count_text(&L.over, UI_LABEL, "Unchecked") || !has_text(&L.over, UI_BODY, LX, body_base(NEXT_Y + 16), "Restart now") ||
	    !has_text(&L.over, UI_BODY, LX, body_base(NEXT_Y + 96), "Cancel the new map")) {
		snprintf(why, n, "after Apply: toast \"%s\", status %s", V.toast, wgpm_status_name(V.s.status));
		return false;
	}
	nav(&s, 0, 0, false, true);     /* Restart now: Settings > Power's question */
	if (s.spw.at != POWER_ASK || s.spw.act != POWER_RESTART || s.spw.sel != 0) {
		snprintf(why, n, "Restart now did not ask Power's question");
		return false;
	}
	render(&s, &L);
	if (png)
		preview(dir, "wgp-restart-question");
	char q[400], lines[4][200];
	power_question(POWER_RESTART, NULL, q, sizeof q);
	notice_wrap(&font, UI_TITLE, q, SET_ROW_W - 2 * SET_ROW_PAD_X, lines, 4);
	if (!has_text(&L.over, UI_TITLE, LX, title_base(176 + 6), lines[0]) || count_text(&L.over, UI_BODY, "SE0 \xc2\xb7 SA0")) {
		snprintf(why, n, "Power's question not in the rows' place");
		return false;
	}
	nav(&s, 0, 0, true, false);
	if (s.spw.at != POWER_CLOSED || !V.open || s.srow != 0) {
		snprintf(why, n, "back from the question: not the map");
		return false;
	}
	nav(&s, 0, 1, false, false);    /* Cancel the new map */
	V.toast[0] = 0;
	nav(&s, 0, 0, false, true);
	if (strcmp(V.toast, WGS_T_CANCELLED) || V.s.status != WGPM_ST_VALIDATED || V.s.pending) {
		snprintf(why, n, "Cancel the new map: toast \"%s\", status %s", V.toast, wgpm_status_name(V.s.status));
		return false;
	}
	snprintf(why, n, "Apply wrote, read again: Pending; Restart now asked; Cancel: Validated");
	return true;
}

/* 9. the override */
static bool check9(unsigned ctl, char *why, size_t n)
{
	scn(SC_OVERRIDE, ctl);
	struct state s = adv_state();
	struct layers L;
	render(&s, &L);
	char note[400];
	snprintf(note, sizeof note, "%s %s", WGS_ABOUT,
	         "This start ignored the map: a file on the boot drive asks for the factory map.");
	if (!note_drawn(&L, note)) {
		snprintf(why, n, "the row's note does not say the start ignored the map");
		return false;
	}
	nav(&s, 0, 0, false, true);
	nav(&s, 0, 0, false, true);
	for (int k = 0; k < 4; k++)
		nav(&s, 0, 1, false, false);
	render(&s, &L);
	char apply[300];
	snprintf(apply, sizeof apply, "%s Kept if it passes, dropped with one restart if not. Nothing restarts now. Saved "
	         "for when the override is gone.", WGPM_TEXT_CHECKED);
	if (!has_text(&L.over, UI_LABEL, LX, label_base(LINE_TOP), "34 compute units \xc2\xb7 this start ignored the map") ||
	    !note_drawn(&L, apply)) {
		snprintf(why, n, "the line or Apply's panel does not say the override");
		return false;
	}
	/* the command line's mask (wgp-source "cmdline"): its own sentence */
	scn(SC_CMDLINE, ctl);
	s = adv_state();
	render(&s, &L);
	snprintf(note, sizeof note, "%s %s", WGS_ABOUT, "This start ignored the map: the command line sets its own.");
	if (!V.s.overridden || !note_drawn(&L, note)) {
		snprintf(why, n, "the command line's override: overridden %d, its sentence not drawn", V.s.overridden);
		return false;
	}
	snprintf(why, n, "the row's note (the file, the command line), the line, Apply's panel");
	return true;
}

/* 10. the factory map not known */
static bool check10(unsigned ctl, char *why, size_t n)
{
	scn(SC_UNKNOWN, ctl);
	struct state s = adv_state();
	struct layers L;
	render(&s, &L);
	if (strcmp(S.cat[S.adv_cat].row[0].value, "Not known yet") || count_text(&L.over, UI_BODY, "0 compute units")) {
		snprintf(why, n, "the row's value \"%s\"", S.cat[S.adv_cat].row[0].value);
		return false;
	}
	nav(&s, 0, 0, false, true);
	nav(&s, 0, 1, false, false);
	render(&s, &L);
	if (!has_text(&L.over, UI_TITLE, LX, title_base(HEAD_TOP), "WGP map \xc2\xb7 Factory") ||
	    !has_text(&L.over, UI_LABEL, LX, label_base(LINE_TOP), "Not known yet: read at the next start") ||
	    count_text(&L.over, UI_BODY, "0 CUs") || count_text(&L.over, UI_BODY, "2 CUs") ||
	    count_text(&L.over, UI_LABEL, "Off")) {
		snprintf(why, n, "the header, the line, CUs or a key drawn");
		return false;
	}
	if (!px_is(slot_x(2) + 36, slot_y(2) + 4, TH->empty.rgb)) {
		snprintf(why, n, "a slot not known not in the empty token (%06x)", slot_fill(2, 2));
		return false;
	}
	if (nav(&s, 0, 0, false, true) != NAV_NONE || count_text(&L.over, UI_LABEL, "Switch on") ||
	    count_text(&L.over, UI_LABEL, "Switch off")) {
		snprintf(why, n, "ok on a slot not known did something, or an ok hint");
		return false;
	}
	if (!has_text(&L.over, UI_BODY, LX, body_base(NEXT_UNK + 16), "Apply") ||
	    !has_text(&L.over, UI_BODY, VRIGHT - ui_text_width(&font, UI_BODY, "Not known yet"), body_base(NEXT_UNK + 16),
	              "Not known yet")) {
		snprintf(why, n, "Apply not off with \"Not known yet\" at %d", NEXT_UNK);
		return false;
	}
	snprintf(why, n, "\"Not known yet\", empty slots, no CUs, no key, no ok, Apply off");
	return true;
}

/* The pop-up of text (type, the system's) as the launcher lays it out (a post to a launcher/notify.h store,
 * nb_layout_system), at rest, into s; NULL: none. */
static void banner_of(struct state *s, unsigned w, unsigned type, const char *text)
{
	static struct notif_store st;
	static struct nb_box b;
	notif_init(&st, NOTIF_DISPLAY_MS);
	if (text)
		notif_post(&st, type, NOTIF_RESULT, 0, NULL, notif_type_name(type), text, 5000000000ull);
	s->nb = text && nb_layout_system(&font, w, H, &st, NULL, 0, &b) ? &b : NULL;
	s->nb_gen++;
	s->nb_a = s->nb ? 2048u : 0;
	s->nb_dx = 0;
}

/* 12. the banner opaque: its pixels the same over two different screens, the colour glass-strong had over the ground
 * (launcher/home.h toast_fill, the banner's glass) */
static bool check12(unsigned ctl, char *why, size_t n)
{
	toast_ctl = (ctl & WGS_CTL_GLASS_TOAST) ? TOAST_CTL_GLASS : 0;
	static struct notif e;
	memset(&e, 0, sizeof e);
	e.id = 1;
	e.type = NOTIF_T_SETTINGS;
	snprintf(e.title, sizeof e.title, "%s", notif_type_name(NOTIF_T_SETTINGS));
	/* two lines: the card 122 px tall (no source line since 2026-12-23: its title line is the type's name), down over
	 * the rows where the two screens differ, as the 118 px one-line card with its source line was */
	snprintf(e.text, sizeof e.text, "%s", "Each row keeps one WGP at least, so no row of the map is ever left empty");
	static struct nb_box b;
	nb_layout(&font, W, H, NB_HUD_NONE, &e, 0, true, NULL, 0, &b);
	/* moved down to y 128 (its place before 2026-12-22): its top-right place since then is over the bar and the
	 * status pill, the same on both screens, so there it could not tell a translucent plate */
	const int dy = 128 - b.y0;
	b.y0 += dy;
	b.y1 += dy;
	b.sy0 += dy;
	b.sy1 += dy;
	b.mark_y += dy;
	b.l1_base += dy;
	for (unsigned i = 0; i < NB_MSG_LINES; i++)
		b.l2_base[i] += dy;
	b.cnt_base += dy;
	b.cue_y += dy;
	/* over the map open: a change (Apply, then Restore factory) */
	struct state s = open_map(SC_VALIDATED, ctl);
	nav(&s, 0, 0, false, true);
	s.nb = &b;
	s.nb_a = 2048u;
	struct layers L;
	render(&s, &L);
	static uint32_t over_rows[W * H];
	memcpy(over_rows, px, sizeof over_rows);
	/* over the Advanced category's rows */
	scn(SC_VALIDATED, ctl);
	s = adv_state();
	s.nb = &b;
	s.nb_a = 2048u;
	render(&s, &L);
	toast_ctl = 0;
	const int r = 22;               /* the plate's corner (rounded.menu) */
	unsigned diff = 0, under = 0;
	int fx = -1, fy = -1;
	for (int y = b.y0 + b.bd + 1; y < b.y1 - b.bd - 1; y++)
		for (int x = b.x0 + r; x < b.x1 - r; x++) {
			if ((over_rows[(size_t)y * W + x] & 0xFFFFFF) != px_at(x, y) && !diff++) {
				fx = x;
				fy = y;
			}
			under++;
		}
	/* the fill: glass_strong x a + ground x (1 - a) per channel (Aurora 0A2430 at 74 % over 07141C = 09202B) */
	unsigned want = 0;
	for (unsigned i = 0; i < 3; i++) {
		const unsigned sh = 16 - 8 * i, a = TH->glass_strong.a100;
		want |= ((((TH->glass_strong.rgb >> sh) & 255u) * a + ((TH->ground.rgb >> sh) & 255u) * (100u - a) + 50u) / 100u)
		        << sh;
	}
	if (diff || !px_is(b.x0 + r, b.y0 + b.bd + 2, want)) {
		snprintf(why, n, "%u of %u pixels differ over a row (first %d,%d: %06x vs %06x); the fill %06x, want %06x", diff,
		         under, fx, fy, fx < 0 ? 0 : over_rows[(size_t)fy * W + fx] & 0xFFFFFF, fx < 0 ? 0 : px_at(fx, fy),
		         px_at(b.x0 + r, b.y0 + b.bd + 2), want);
		return false;
	}
	snprintf(why, n, "%u pixels inside the plate the same over the two screens, the fill %06x", under, want);
	return true;
}

/* 13. the rows a card gap (24, DESIGN.md's spacing) under the key, the focus ring included; the tallest state above
 * the hints (964) */
static bool check13(unsigned ctl, char *why, size_t n)
{
	struct state s = open_map(SC_VALIDATED, ctl);
	for (int k = 0; k < 3; k++)
		nav(&s, 0, 1, false, false);
	for (int k = 0; k < 4; k++)
		nav(&s, 1, 0, false, false);
	nav(&s, 0, 0, false, true);     /* as check 8: a change, then Apply focused (its ring drawn) */
	nav(&s, 0, 1, false, false);
	if (V.z != WGS_ROWS || V.r != 0) {
		snprintf(why, n, "Apply not focused");
		return false;
	}
	struct layers L;
	render(&s, &L);
	/* the drawn quads in the rows' column between the key and the first row */
	const struct ui_list *ls[3] = { &L.under, &L.img, &L.over };
	int key_bot = -1, row_top = 1 << 30;
	for (unsigned k = 0; k < 3; k++)
		for (unsigned i = 0; i < ls[k]->n; i++) {
			const struct ui_quad *qq = &ls[k]->q[i];
			if (qq->x < 500 || qq->x + qq->w > 1260 || qq->y < KEY_TOP - 8 || qq->y >= NEXT_Y + 72)
				continue;
			if (qq->y < KEY_BOT) {
				if (qq->y + qq->h > key_bot)
					key_bot = qq->y + qq->h;
			} else if (qq->y < row_top)
				row_top = qq->y;
		}
	if (key_bot < 0 || row_top - key_bot < 24 || row_top > NEXT_Y - 10) {
		snprintf(why, n, "the key's foot %d, the first row's box (ring) at %d: %d px, want 24 at least", key_bot, row_top,
		         row_top - key_bot);
		return false;
	}
	const int gap = row_top - key_bot;
	/* the tallest: every state with a change, each question, its last box + the ring (10) */
	int worst = 0;
	for (unsigned k = 0; k < SC_N; k++)
		for (unsigned ch = 0; ch < 2; ch++)
			for (unsigned a = WGS_ASK_NONE; a <= WGS_ASK_RESTORE; a++) {
				open_map((enum scn)k, ctl);
				if (ch && wgs_known(&V))
					V.edit[0] ^= 0x01;
				V.ask = a;
				V.ask_sa = 1;
				V.ask_w = 4;
				struct wgd_lay o;
				wgd_layout(&font, H, &V, true, &o);
				int bot = o.nrow ? o.row_y[o.nrow - 1] + 72 + 10 : 0;
				if (a && o.ans_y[1] + 72 + 10 > bot)
					bot = o.ans_y[1] + 72 + 10;
				if (bot > worst)
					worst = bot;
			}
	if (worst > 964) {
		snprintf(why, n, "the tallest state ends at %d, the hints at 964", worst);
		return false;
	}
	snprintf(why, n, "%d px from the key's foot %d to the ring at %d; the tallest state ends at %d (hints 964)", gap,
	         key_bot, row_top, worst);
	return true;
}

/* 11. restored, not applied */
static bool check11(unsigned ctl, char *why, size_t n)
{
	struct state s = open_map(SC_RESTORED, ctl);
	struct layers L;
	render(&s, &L);
	if (!has_text(&L.over, UI_TITLE, LX, title_base(HEAD_TOP), "WGP map \xc2\xb7 Restored after a failure")) {
		snprintf(why, n, "restored: the header");
		return false;
	}
	char note[400];
	wgs_row_note(&V, note, sizeof note);
	if (!strstr(note, "A changed map failed its check, so the last good map came back.")) {
		snprintf(why, n, "restored: the row's note");
		return false;
	}
	s = open_map(SC_NOT_APPLIED, ctl);
	render(&s, &L);
	if (!has_text(&L.over, UI_TITLE, LX, title_base(HEAD_TOP), "WGP map \xc2\xb7 Not applied") ||
	    !has_text(&L.over, UI_LABEL, LX, label_base(LINE_TOP), "36 compute units \xc2\xb7 this start could not use the map") ||
	    !has_text(&L.over, UI_BODY, VRIGHT - ui_text_width(&font, UI_BODY, "Not on this start"), body_base(NEXT_Y + 16),
	              "Not on this start")) {
		snprintf(why, n, "not applied: the header, the line or Apply off \"Not on this start\"");
		return false;
	}
	snprintf(why, n, "restored and not-applied headers, the restored sentence, Apply off");
	return true;
}

/* 14. Restore factory with wgp-health not written (WGPM_E_HEALTH_WRITE): the map restored, the toast says the
 * check's record was not updated. The fake: wgp_map.h's own test hook, a rename that fails for wgp-health only. */
static int rename_no_health(const char *from, const char *to)
{
	const size_t n = strlen(to);
	if (n >= 10 && !strcmp(to + n - 10, "wgp-health")) {
		errno = EIO;
		return -1;
	}
	return rename(from, to);
}
static bool check14(unsigned ctl, char *why, size_t n)
{
	struct state s = open_map(SC_RESTORED, ctl);
	V.cfg.io.rename_fn = rename_no_health;
	V.toast[0] = 0;
	wgs_do(&V, WGS_RESTORE, true);
	if (strcmp(V.toast, WGS_T_FACTORY_REC) || !strstr(V.log, "health-write-failed") ||
	    !V.s.shown_known || memcmp(V.s.shown, FAC, 4)) {
		snprintf(why, n, "toast \"%s\", log \"%s\", the next start's map %02x", V.toast, V.log, V.s.shown[0]);
		return false;
	}
	banner_of(&s, W, NOTIF_T_SETTINGS, V.toast);
	struct layers L;
	render(&s, &L);
	if (!s.nb) {
		snprintf(why, n, "no banner laid out for the toast \"%s\"", V.toast);
		return false;
	}
	/* the banner's message, wrapped to its text width as laid out (notif_draw.h nb_layout: from the message's pen to
	 * the plate's right edge less its edge and padding; the Home cue is off in the launcher) */
	const int text_w = s.nb->x1 - s.nb->l2_x - s.nb->bd - (int)((long)NB_CARD_PAD_X * H / 1080) -
	                   (nb_show_cue ? (int)((long)(NB_CUE + NB_CUE_GAP) * H / 1080) : 0);
	char cut[2][200];
	const unsigned nl = notice_wrap(&font, UI_BODY, WGS_T_FACTORY_REC, text_w, cut, 2);
	for (unsigned i = 0; i < nl; i++)
		if (!count_text(&L.over, UI_BODY, cut[i])) {
			snprintf(why, n, "the toast not drawn (its banner's line %u, \"%s\")", i + 1, cut[i]);
			return false;
		}
	if (!nl) {
		snprintf(why, n, "the toast's text wraps to no line");
		return false;
	}
	snprintf(why, n, "the next start's map the factory map, header %s, the toast \"%s\"",
	         wgpm_status_name(V.s.status), V.toast);
	return true;
}

/* 15. the launcher's own path to the map (the board, 2026-12-16: the row showed its value, X logged "Settings row ->
 * Advanced / WGP map" and the screen kept the rows): from the launcher's first state (launcher.c main: sel 0, marked
 * -1, open -1, Home's row), the inputs as its pad loop gives them to ui_nav one a frame (R1 twice to Settings, down
 * the rail to Advanced, X into its row, X on it), and between them what the loop does each frame: Settings' model
 * built again into the launcher's copy (launcher.c settings_refresh: settings_build into a scratch model, copied over
 * st.set when it differs). The map must be open and drawn after the last X. */
static struct settings S15;
static void refresh15(struct state *s)
{
	static struct settings nn;
	settings_build(&F, &nn);
	if (s->set != &S15 || memcmp(&nn, &S15, sizeof nn)) {
		S15 = nn;
		s->set = &S15;
		s->set_gen++;
	}
}
/* One frame of the launcher's loop after an input (launcher.c): Settings' rows refreshed, then the backdrop cache's
 * plan, which runs ui_nav on a copy of the state (home.h ui_neighbours) */
static void frame15(struct state *s)
{
	unsigned nb[BACK_SLOTS_MAX];
	refresh15(s);
	(void)ui_neighbours(s, NT, nb, BACK_SLOTS_MAX);
}
static bool check15_on(enum scn k, unsigned ctl, char *why, size_t n)
{
	scn(k, ctl);
	struct state s = { .sel = 0, .marked = -1, .open = -1, .move_e = 1.0f, .pad = true,
	                   .wgp = &V, .pwr_can = true };
	snprintf(s.clock, sizeof s.clock, "21:40");
	frame15(&s);
	struct layers L;
	ui_nav(&s, NT, 0, 0, 1, false, false);
	frame15(&s);
	ui_nav(&s, NT, 0, 0, 1, false, false);
	frame15(&s);
	if (s.sec != SEC_SETTINGS || s.zone != ZONE_CONTENT || s.srows) {
		snprintf(why, n, "R1 twice: section %u zone %u rows %d, want Settings' rail", s.sec, s.zone, s.srows);
		return false;
	}
	for (unsigned k = 0; k < SET_CATS && s.scat != S15.adv_cat; k++) {
		ui_nav(&s, NT, 0, 1, 0, false, false);
		frame15(&s);
	}
	if (s.scat != S15.adv_cat) {
		snprintf(why, n, "down the rail: category %u, Advanced is %u", s.scat, S15.adv_cat);
		return false;
	}
	const enum ui_nav_res r1 = ui_nav(&s, NT, 0, 0, 0, false, true);
	frame15(&s);
	render(&s, &L);
	if (r1 != NAV_MOVED || !s.srows || s.srow != 0 || V.open) {
		snprintf(why, n, "X on the rail: %d, rows %d row %u, map open %d (want the row focused, the map closed)", r1,
		         s.srows, s.srow, V.open);
		return false;
	}
	const enum ui_nav_res r2 = ui_nav(&s, NT, 0, 0, 0, false, true);
	frame15(&s);
	frame15(&s);    /* a frame with no input: the plan again */
	render(&s, &L);
	char want[96];
	wgs_header(&V, want, sizeof want);
	const bool head = has_text_c(&L.over, UI_TITLE, LX, title_base(HEAD_TOP), want, INK);
	if (r2 != NAV_MOVED || !V.open || !s.srows || !head || V.z != WGS_GRID || V.sa || V.w || V.r || V.ask) {
		snprintf(why, n, "X on the row: %d, map open %d, rows %d, the map's header drawn %d, focus zone %d SA %u WGP %u "
		         "row %u question %d (want the first slot)", r2, V.open, s.srows, head, (int)V.z, V.sa, V.w, V.r,
		         (int)V.ask);
		return false;
	}
	snprintf(why, n, "R1, R1, down to Advanced, X, X: the map open and its header drawn");
	return true;
}
static bool check15(unsigned ctl, char *why, size_t n)
{
	for (unsigned k = 0; k < SC_N; k++)
		if (!check15_on((enum scn)k, ctl, why, n)) {
			char w[300];
			snprintf(w, sizeof w, "%s: %s", scn_name[k], why);
			snprintf(why, n, "%s", w);
			return false;
		}
	snprintf(why, n, "every scenario: R1, R1, down to Advanced, X, X: the map open and its header drawn");
	return true;
}

/* ---- PNG previews ---- */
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
	struct state s;
	/* each scenario: the map open, the first slot focused */
	for (unsigned k = 0; k < SC_N; k++) {
		char name[64];
		s = open_map((enum scn)k, 0);
		render(&s, &L);
		snprintf(name, sizeof name, "wgp-%s", scn_name[k]);
		preview(dir, name);
	}
	/* the Advanced row and its panel (validated), the rail on it */
	scn(SC_VALIDATED, 0);
	s = adv_state();
	render(&s, &L);
	preview(dir, "wgp-advanced-row");
	s.srows = false;
	render(&s, &L);
	preview(dir, "wgp-advanced-rail");
	/* editing: a switch, the failed WGP's question, a row's last WGP (its toast), the discard question */
	s = open_map(SC_VALIDATED, 0);
	nav(&s, 0, 0, false, true);
	render(&s, &L);
	preview(dir, "wgp-edit-changed");
	s = open_map(SC_VALIDATED, 0);
	nav(&s, 0, 1, false, false);
	for (int k = 0; k < 4; k++)
		nav(&s, 1, 0, false, false);
	nav(&s, 0, 0, false, true);
	render(&s, &L);
	preview(dir, "wgp-ask-failed-keep");
	nav(&s, 0, 1, false, false);
	render(&s, &L);
	preview(dir, "wgp-ask-failed-switch-on");
	s = open_map(SC_VALIDATED, 0);
	for (int w = 0; w < 4; w++) {
		nav(&s, 0, 0, false, true);
		nav(&s, 1, 0, false, false);
	}
	nav(&s, 0, 0, false, true);
	banner_of(&s, W, NOTIF_T_SETTINGS, V.toast);
	render(&s, &L);
	preview(dir, "wgp-toast-empty-sa");
	banner_of(&s, W, NOTIF_T_SETTINGS, NULL);
	nav(&s, 0, 0, true, false);
	render(&s, &L);
	preview(dir, "wgp-ask-discard");
	char why[256];
	check7(0, why, sizeof why, true, dir);
	check8(0, why, sizeof why, true, dir);
	/* the factory map not known: the Advanced row */
	scn(SC_UNKNOWN, 0);
	s = adv_state();
	render(&s, &L);
	preview(dir, "wgp-not-known-row");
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
	/* one title's cards (the atlas holds the shapes the map draws with) */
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
	snprintf(g_base, sizeof g_base, "/tmp/wgp_screen_test.XXXXXX");
	if (!mkdtemp(g_base)) {
		fprintf(stderr, "[error] mkdtemp\n");
		return 1;
	}

	char what[600], why[300];
	bool ok;
#define RUN(fn, label) do { ok = fn(0, why, sizeof why); snprintf(what, sizeof what, "%s: %s", label, why); expect(ok, what); } while (0)
	RUN(check1, "1. the category and its row");
	RUN(check2, "2. the map open");
	RUN(check3, "3. a switch");
	RUN(check4, "4. the failed WGP");
	RUN(check5, "5. a row's last WGP");
	RUN(check6, "6. back with changes");
	ok = check7(0, why, sizeof why, false, NULL);
	snprintf(what, sizeof what, "7. Restore factory: %s", why);
	expect(ok, what);
	ok = check8(0, why, sizeof why, false, NULL);
	snprintf(what, sizeof what, "8. Apply, Restart now, Cancel the new map: %s", why);
	expect(ok, what);
	RUN(check9, "9. the override");
	RUN(check10, "10. the factory map not known");
	RUN(check11, "11. restored, not applied");
	RUN(check12, "12. the banner opaque");
	RUN(check13, "13. the rows under the key");
	RUN(check14, "14. Restore factory, the check's record not written");
	RUN(check15, "15. the launcher's path: R1, R1, down to Advanced, X, X");

	printf("== controls (each fed into its check, which must fail)\n");
	static const struct { unsigned ctl; unsigned check; const char *name; } ctl[] = {
		{ WGS_CTL_NO_SE_GAP, 2, "no-se-gap (2: the lanes evenly spaced)" },
		{ WGS_CTL_FOCUS_INK, 2, "focus-ink (2: the focused slot in ink)" },
		{ WGS_CTL_NO_STRIKE, 2, "no-strike (2: the failed WGP not struck)" },
		{ WGS_CTL_NO_CHG_BAR, 3, "no-chg-bar (3: no bar under a changed slot)" },
		{ WGS_CTL_WRITE_EARLY, 3, "write-early (3: a switch writes the map)" },
		{ WGS_CTL_NO_CONFIRM, 4, "no-confirm (4: a failed WGP switched on unasked)" },
		{ WGS_CTL_NO_TOAST, 5, "no-toast (5: a refused switch says nothing)" },
		{ WGS_CTL_NO_DISCARD, 6, "no-discard (6: back drops the changes unasked)" },
		{ WGS_CTL_NO_PREVIEW, 7, "no-preview (7: Restore factory focused shows the draft)" },
		{ WGS_CTL_NO_RELOAD, 7, "no-reload (7: the map not read after Restore factory)" },
		{ WGS_CTL_NO_RELOAD, 8, "no-reload (8: the map not read after Apply)" },
		{ WGS_CTL_NO_OVERRIDE, 9, "no-override (9: the override not said)" },
		{ WGS_CTL_ZERO_CUS, 10, "zero-cus (10: totals not known as 0 compute units)" },
		{ WGS_CTL_ZERO_CUS, 1, "zero-cus (1: the row of a map not known)" },
		{ WGS_CTL_GLASS_TOAST, 12, "glass-toast (12: the old translucent toast)" },
		{ WGS_CTL_NO_ROW_GAP, 13, "no-row-gap (13: the rows 8 px under the key)" },
		{ WGS_CTL_APPLIED, 11, "applied (11: a not-applied start read as applied)" },
		{ WGS_CTL_NO_SAY, 2, "no-say (2: the slot's panel without WGPM_TEXT_PAIRS)" },
		{ WGS_CTL_NO_SAY, 8, "no-say (8: Apply's panel without WGPM_TEXT_POWER)" },
		{ WGS_CTL_OV_FILE, 9, "ov-file (9: the command line's override said as the file)" },
		{ WGS_CTL_REC_OK, 14, "rec-ok (14: the record not written, toasted as a success)" },
		{ WGS_CTL_NEIGH_SHARED, 15, "neigh-shared (15: the backdrop's probes through the real map)" },
	};
	const unsigned nctl = sizeof ctl / sizeof ctl[0];
	for (unsigned i = 0; i < nctl; i++) {
		bool pass;
		switch (ctl[i].check) {
		case 1: pass = check1(ctl[i].ctl, why, sizeof why); break;
		case 2: pass = check2(ctl[i].ctl, why, sizeof why); break;
		case 3: pass = check3(ctl[i].ctl, why, sizeof why); break;
		case 4: pass = check4(ctl[i].ctl, why, sizeof why); break;
		case 5: pass = check5(ctl[i].ctl, why, sizeof why); break;
		case 6: pass = check6(ctl[i].ctl, why, sizeof why); break;
		case 7: pass = check7(ctl[i].ctl, why, sizeof why, false, NULL); break;
		case 8: pass = check8(ctl[i].ctl, why, sizeof why, false, NULL); break;
		case 9: pass = check9(ctl[i].ctl, why, sizeof why); break;
		case 12: pass = check12(ctl[i].ctl, why, sizeof why); break;
		case 11: pass = check11(ctl[i].ctl, why, sizeof why); break;
		case 13: pass = check13(ctl[i].ctl, why, sizeof why); break;
		case 14: pass = check14(ctl[i].ctl, why, sizeof why); break;
		case 15: pass = check15(ctl[i].ctl, why, sizeof why); break;
		default: pass = check10(ctl[i].ctl, why, sizeof why); break;
		}
		printf("        control %s: %s (%s)\n", ctl[i].name, pass ? "NOT SEEN" : "seen", why);
		snprintf(what, sizeof what, "control seen: %s", ctl[i].name);
		expect(!pass, what);
	}

	if (argc == 3 && !strcmp(argv[1], "--png")) {
		mkdir(argv[2], 0755);
		previews(argv[2]);
	}
	printf("wgp_screen_test: 15 checks, %u controls, %d failed\n", nctl, fails);
	return fails != 0;
}
