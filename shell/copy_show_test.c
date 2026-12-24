/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the title copy shown outside its page (launcher/home.h chip_draw, cbar_box and library_scene's bar,
 * scene_boot and its notification banner, launcher/notif_draw.h, the end's pop-up since the toast went on 2026-12-22;
 * launcher/copy_shapes.h; DESIGN.md "Storage", "Progress elsewhere" and "The end"; DESIGN/components.md "Notification
 * banner"; home.html .card .chip, .lc .cbar), CPU only, run from the repository root (the font).
 *
 *   ./shell/copy_show_test [--png DIR]      (make -C shell check)
 *
 * The screen at 1920 x 1080 (launcher/home.h scene_boot(), its quads drawn by launcher/ui.h's reference as the
 * launcher's --dump does, the top list last) on a library of two games: Astro Bot (70.3 GB), copying at 33 % (23.3 GB),
 * and Sample. The expected places are worked out here from the prototype's rules, not taken from the drawing's own
 * layout functions. Every check is a predicate; each control feeds its defect into that same predicate, which must fail.
 *   1. the pills' shapes (chip d 40, toast d 58, the toast's 1 px edge): 4 x 4 against 16 x 16 samples within 32 + 8 +
 *      1 of 255 (ui_layout_test's tolerance for the page's shapes), points by hand
 *      (control: baked one unit lower and right)
 *   2. Home's card chip on the focused card copying: "Copying 33%" in Label at x right - 20 - (text + 32) + 16, its
 *      line at 336 + 20 + 2; its two ends (20 x 40) and its straight part at 356; a move's "Moving 33%"; no chip for a
 *      delete nor when another title copies (control: the chip's quads drawn 8 px to the left)
 *   3. the Library cover's bar, pixels on its middle row (Astro Bot's cover unfocused at (96, 264), 268 px): the
 *      track x 112..348 at y 510..516, inside the fill (x < 112 + floor(236 x 23.3 / 70.3) = 190) the 100 % drawing's
 *      pixel, past it the 0 % drawing's, the two differing; left of the track, the line above it and the one below it
 *      the pixels of the screen with no copy (controls: the fill drawn full; the bar's quads 4 px to the right, the
 *      wrong inset)
 *   4. the end's banner, as the launcher lays it out (a post to launcher/notify.h's store, nb_layout_system, state.nb
 *      at rest): the card 650 wide at the top right (x 1240..1890: 30 px from the grid's right edge; y from 30, 82
 *      tall with one line of message, 122 with two: no source line, the post's title line being the type's name, which
 *      the icon shows, 2026-12-23), its corners (22 x 22, fill and edge) in the top list at both top
 *      corners, the Downloads and Copies icon (24 x 24) in the top list centred in the 64 px column at (1240 + 1 + 24
 *      + 20, 30 + 1 + 20 + 20), no "Downloads and Copies" in Label at x 1240 + 1 + 24 + 64 + 16, its line at 30 + 1 +
 *      20, the copy's end line in Body on that line instead, wrapped at spaces onto at most two lines of the text's 520 px
 *      (650 less 2 x (24 + 1) and the icon's 64 + 16; home.h notice_wrap), each line 40 px under the last; its middle
 *      pixel differs from
 *      the screen with no banner, the pixel 48 px left of its shadow does not, nor the old toast's place (960, 805);
 *      nothing in the top list with no banner (control: the banner's quads 6 px higher)
 *   5. the pop-up's time and motion as the launcher runs them (NOTIF_DISPLAY_MS, nb_live_turn): at its post alpha 0
 *      and 24 px to the right, whole and in place at 1 s, fading at 3.9 s, still up at 3.999 s and gone at 4 s; an
 *      update in place (same key) at 2 s whole at once (no slide again) and up to 6 s (control: the store at the old
 *      toast's 2400 ms)
 *   9. a delete there: the cover's bar at its files, the segment with no rate, the chip "Deleting 43%" (controls: no bar,
 *      as before 2026-12-23; the segment drawn at one time)
 *   6. Home's card chip while a title plays (the copy paused, 3A; home.h copy_view_pause; DESIGN.md "Storage",
 *      Progress elsewhere; home.html copyChip with st.open): "Paused" in Label at x right - 20 - (text + 32) + 16, its
 *      ends (20 x 40) at the rules' places, no "Copying 33%" (control: COPY_PCTL_VIEW_RUNNING, the paused run drawn
 *      as running)
 * --png DIR: previews (cover-bar-33: the focused cover with its bar; home-chip-33: Home's card with "Copying 33%";
 * home-chip-paused: with "Paused"; banner-ok, banner-no-space, banner-cancelled: the copy's end as the banner).
 *
 *   7. a pipe as a title's icon0.png or pic0.png is not waited for (library.h lib_read, backdrop_load), a regular file
 *      is read (control: the pipe opened with fopen, stopped by its alarm)
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <zlib.h>

#include "launcher/home.h"

#define W 1920
#define H 1080
#define CB 0x65010504u          /* the CB_BLEND0_CONTROL word the CPU tests use (ui_cpu_test) */

static int fails, seen, controls;
static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}
static void control(bool failed, const char *name, const char *why)
{
	printf("        control %s: %s (%s)\n", name, failed ? "seen" : "NOT SEEN", why);
	controls++;
	seen += failed;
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
static struct ui_image img;
static struct title t[2];
static struct settings NS;
#define NQ 16384

struct scr { struct layers L; struct ui_list top; struct ui_quad *q; };   /* q: its own 5 x NQ quads */

/* The screen of s: its lists (scene_boot, as the launcher builds them). */
static void build(const struct state *s, struct scr *o)
{
	if (!o->q && !(o->q = calloc(5 * NQ, sizeof *o->q))) {
		expect(false, "memory");
		exit(1);
	}
	struct ui_quad *q = o->q;
	o->L = (struct layers){ { q, 0, NQ, false, 0, 0 }, { q + NQ, 0, NQ, false, 0, 0 }, { q + 2 * NQ, 0, NQ, false, 0, 0 },
	                        { q + 3 * NQ, 0, NQ, false, 0, 0 } };
	o->top = (struct ui_list){ q + 4 * NQ, 0, NQ, false, 0, 0 };
	scene_boot(&o->L, &o->top, &font, &geom, W, H, t, 2, s, &ui_themes[UI_AURORA]);
}
/* Its pixels (opaque, the launcher's ground under it; the backdrop and its blur not drawn: none in these states). */
static void raster(const struct scr *o, uint32_t *px)
{
	const uint32_t clear = 0xFF000000u | ui_themes[UI_AURORA].ground.rgb;
	for (size_t i = 0; i < (size_t)W * H; i++)
		px[i] = clear;
	if (o->L.under.overflow || o->L.img.overflow || o->L.over.overflow || o->top.overflow ||
	    ui_reference_any(&o->L.under, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->L.img, NULL, &img, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->L.over, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->top, NULL, &img, CB, px, W, H, W, NULL, NULL))
		expect(false, "the reference drawing");
}

/* The control's defect: every quad of l lying wholly inside the box (x0, y0)-(x1, y1) moved by (dx, dy). */
static unsigned shift_in(struct ui_list *l, int x0, int y0, int x1, int y1, int dx, int dy)
{
	unsigned n = 0;
	for (unsigned i = 0; i < l->n; i++)
		if (l->q[i].x >= x0 && l->q[i].y >= y0 && l->q[i].x + l->q[i].w <= x1 && l->q[i].y + l->q[i].h <= y1) {
			l->q[i].x += dx;
			l->q[i].y += dy;
			n++;
		}
	return n;
}
static void shift_all(struct scr *o, int x0, int y0, int x1, int y1, int dx, int dy)
{
	shift_in(&o->L.under, x0, y0, x1, y1, dx, dy);
	shift_in(&o->L.img, x0, y0, x1, y1, dx, dy);
	shift_in(&o->L.over, x0, y0, x1, y1, dx, dy);
	shift_in(&o->top, x0, y0, x1, y1, dx, dy);
}

/* s's quads at (x, base) in style, in order (shell/ui_layout_test.c has_text). */
static bool has_text(const struct ui_list *l, unsigned style, int x, int base, const char *s)
{
	struct ui_quad w[256];
	struct ui_list want = { w, 0, 256, false, 0, 0 };
	ui_text(&want, &font, style, x, base, s, (const float[4]){ 0, 0, 0, 0 });
	if (!want.n || want.overflow)
		return false;
	for (unsigned i = 0; i + want.n <= l->n; i++) {
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == w[k].x && l->q[i + k].y == w[k].y && l->q[i + k].w == w[k].w &&
		       l->q[i + k].h == w[k].h && l->q[i + k].u == w[k].u && l->q[i + k].v == w[k].v)
			k++;
		if (k == want.n)
			return true;
	}
	return false;
}
/* How many quads of l are exactly the box (x, y, w, h). */
static unsigned quads_at(const struct ui_list *l, int x, int y, int w, int h)
{
	unsigned n = 0;
	for (unsigned i = 0; i < l->n; i++)
		n += l->q[i].x == x && l->q[i].y == y && l->q[i].w == w && l->q[i].h == h;
	return n;
}

static struct state base_state(enum ui_sec sec, const struct copy_view *v)
{
	struct state s = { .marked = -1, .open = -1, .sec = sec, .zone = ZONE_CONTENT, .pad = true,
	                   .set = &NS, .move_e = 1.0f, .copy = v };
	snprintf(s.clock, sizeof s.clock, "21:40");
	return s;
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
static void preview(const char *dir, const char *name, const uint32_t *px)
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

#define GB 1000000000ull
#define SIZE0 70300000000ull    /* Astro Bot: 70.3 GB */
#define DONE33 23300000000ull   /* 33 % (23.3 / 70.3 = 33.1 %) */

/* 1: the shapes baked (4 x 4, moved by shift units) against 16 x 16 at their place; points by hand. */
static bool shapes_ok(double shift, char *why, size_t n)
{
	const unsigned rw = cs_row_w(H), rh = cs_row_h(H);
	const size_t sz = (size_t)rw * rh * 4;
	uint8_t *mine = calloc(sz, 1), *fine = calloc(sz, 1);
	if (!mine || !fine)
		return false;
	cs_bake_n(mine, rw, 0, 0, H, shift, 4);
	cs_bake_n(fine, rw, 0, 0, H, 0, 16);
	const int TOL = 32 + 8 + 1;
#define CSA(im, k, x, y) ((int)(im)[((size_t)(y) * rw + cs_x(k, H) + (x)) * 4 + 3])
	int worst = 0, out = 0;
	for (unsigned k = 0; k < CS_NKINDS; k++) {
		int mx = 0;
		for (unsigned y = 0; y < cs_h_px(k, H); y++)
			for (unsigned x = 0; x < cs_w_px(k, H); x++) {
				const int d = abs(CSA(mine, k, x, y) - CSA(fine, k, x, y));
				mx = d > mx ? d : mx;
			}
		worst = mx > worst ? mx : worst;
		out += mx > TOL;
	}
	/* by hand: the chip's left end solid at its disc's centre row, empty at its corner; the right end solid at its
	 * left column's middle; the toast edge's strip at its top's middle, its inside empty */
	const bool hand = CSA(mine, CS_CHIP_L, 19, 20) == 255 && CSA(mine, CS_CHIP_L, 0, 0) == 0 &&
	                  CSA(mine, CS_CHIP_R, 0, 20) == 255 && CSA(mine, CS_TOAST_L, 28, 29) == 255 &&
	                  CSA(mine, CS_TEDGE_L, 28, 0) == 255 && CSA(mine, CS_TEDGE_L, 28, 29) == 0 &&
	                  CSA(mine, CS_TEDGE_R, 0, 57) == 255 && cs_w_px(CS_CHIP_L, H) == 20 && cs_h_px(CS_CHIP_L, H) == 40 &&
	                  cs_w_px(CS_TOAST_L, H) == 29 && cs_h_px(CS_TOAST_L, H) == 58;
#undef CSA
	free(mine);
	free(fine);
	snprintf(why, n, "largest %d/255 (tolerance %d), %d of %d shapes out, points by hand %d", worst, TOL, out, CS_NKINDS, hand);
	return !out && hand;
}

/* 2: Home's chip on the focused card (Astro Bot, sel 0) as the rules place it. on: the copy's screen; mv: the move's;
 * del, other: a delete's and another title's copy, with no chip. */
static bool chip_ok(const struct scr *on, const struct scr *mv, const struct scr *del, const struct scr *other, char *why,
                    size_t n)
{
	int cx, cw;
	row_px(&geom, W, H, 0, 0, &cx, &cw);
	const int right = cx + cw, y0 = UI_HOME_ROW_Y + 20, base = ui_baseline(&font, UI_LABEL, UI_HOME_ROW_Y + 20 + 2);
	const int tw = ui_text_width(&font, UI_LABEL, "Copying 33%"), x1 = right - 20, x0 = x1 - tw - 32;
	const int mtw = ui_text_width(&font, UI_LABEL, "Moving 33%"), mx0 = x1 - mtw - 32;
	const bool text = has_text(&on->L.over, UI_LABEL, x0 + 16, base, "Copying 33%"),
	           ends = quads_at(&on->L.img, x0, y0, 20, 40) == 1 && quads_at(&on->L.img, x1 - 20, y0, 20, 40) == 1,
	           mid = quads_at(&on->L.over, x0 + 20, y0, x1 - x0 - 40, 40) == 1,
	           move = has_text(&mv->L.over, UI_LABEL, mx0 + 16, base, "Moving 33%") &&
	                  quads_at(&mv->L.img, mx0, y0, 20, 40) == 1;
	unsigned none = 0;
	for (unsigned i = 0; i < del->L.img.n; i++)
		none += del->L.img.q[i].y == y0 && del->L.img.q[i].h == 40;
	for (unsigned i = 0; i < other->L.img.n; i++)
		none += other->L.img.q[i].y == y0 && other->L.img.q[i].h == 40;
	snprintf(why, n, "the chip x %d..%d at %d: text %d, ends %d, middle %d; the move's %d; chips on a delete or another "
	         "title %u", x0, x1, y0, text, ends, mid, move, none);
	return text && ends && mid && move && !none;
}

/* 3: the cover's bar on Astro Bot's unfocused cover (lsel 1): its middle row against the 0 % and 100 % drawings, the
 * edge at the fill; around it the screen with no copy. */
static bool cbar_ok(const uint32_t *p33, const uint32_t *p0, const uint32_t *p100, const uint32_t *pnone, char *why,
                    size_t n)
{
	int x, y;
	grid_px(W, H, 1, 0, &x, &y);
	const int bx0 = x + 16, bx1 = x + 268 - 16, by0 = y + 268 - 16 - 6, fx = bx0 + (int)((bx1 - bx0) * DONE33 / SIZE0);
	const int row = by0 + 3;
	const uint32_t *r33 = p33 + (size_t)row * W, *r0 = p0 + (size_t)row * W, *r100 = p100 + (size_t)row * W,
	               *rn = pnone + (size_t)row * W;
	for (int k = bx0 + 3; k < fx; k++)
		if (r33[k] != r100[k]) {
			snprintf(why, n, "x %d inside the fill (to %d) is not the fill's pixel", k, fx);
			return false;
		}
	for (int k = fx; k < bx1 - 3; k++)
		if (r33[k] != r0[k]) {
			snprintf(why, n, "x %d past the fill (%d) is not the track's pixel", k, fx);
			return false;
		}
	if (r0[fx + 10] == r100[fx + 10] || r0[bx0 + 10] == rn[bx0 + 10]) {
		snprintf(why, n, "the fill, the track and the cover draw the same pixel");
		return false;
	}
	for (int k = x + 4; k < bx0; k++)
		if (r33[k] != rn[k]) {
			snprintf(why, n, "x %d left of the track is drawn", k);
			return false;
		}
	for (int k = bx1; k < x + 268 - 4; k++)
		if (r33[k] != rn[k]) {
			snprintf(why, n, "x %d right of the track is drawn", k);
			return false;
		}
	for (int k = bx0; k < bx1; k++)
		if (p33[(size_t)(by0 - 1) * W + k] != pnone[(size_t)(by0 - 1) * W + k] ||
		    p33[(size_t)(by0 + 6) * W + k] != pnone[(size_t)(by0 + 6) * W + k]) {
			snprintf(why, n, "x %d: the line above or below the bar (%d..%d) is drawn", k, by0, by0 + 6);
			return false;
		}
	snprintf(why, n, "track x %d..%d, y %d..%d, fill to %d", bx0, bx1, by0, by0 + 6, fx);
	return true;
}

/* 4: the end's banner as the rules place it; pnone the screen with no banner. */
static bool banner_ok(const struct scr *o, const uint32_t *px, const uint32_t *pnone, const struct scr *none, const char *line,
                      char *why, size_t n)
{
	char ls[2][200];                /* the message wrapped to the card's text width: 650 - 2 x (24 + 1) - (64 + 16) = 520 */
	const unsigned nl = notice_wrap(&font, UI_BODY, line, 650 - 2 * (24 + 1) - (64 + 16), ls, 2);
	/* no source line: the post's title line is the type's name, which the icon shows (notif_draw.h nb_repeats_type) */
	const int x0 = 1920 - 30 - 650, x1 = 1920 - 30, y0 = 30, y1 = 30 + 2 + 40 + 40 * (int)(nl > 1 ? 2 : 1),
	          tx = x0 + 1 + 24 + 64 + 16;
	bool text = nl > 0;
	for (unsigned i = 0; i < nl; i++)
		text = text && has_text(&o->L.over, UI_BODY, tx, y0 + ui_baseline(&font, UI_BODY, 1 + 20 + 40 * (int)i), ls[i]);
	const bool title = !has_text(&o->L.over, UI_LABEL, tx, y0 + ui_baseline(&font, UI_LABEL, 1 + 20), "Downloads and Copies"),
	           ends = quads_at(&o->top, x0, y0, 22, 22) == 2 && quads_at(&o->top, x1 - 22, y0, 22, 22) == 2,
	           icon = quads_at(&o->top, x0 + 1 + 24 + 20, y0 + 1 + 20 + 20, 24, 24) == 1;
	const size_t c = (size_t)((y0 + y1) / 2) * W + (x0 + x1) / 2 + 100, l = (size_t)((y0 + y1) / 2) * W + x0 - 39 - 48,
	             old = (size_t)(776 + 29) * W + 960;
	const bool shown = px[c] != pnone[c] && px[l] == pnone[l], no_toast = px[old] == pnone[old];
	const bool gone = !none->top.n;
	snprintf(why, n, "card x %d..%d, y %d..%d: no title line %d, text %d (%u lines), corners %d, icon %d, its pixels %d, the old toast's place "
	         "untouched %d; nothing with no banner %d", x0, x1, y0, y1, title, text, nl, ends, icon, shown, no_toast, gone);
	return title && text && ends && icon && shown && no_toast && gone;
}

/* 5: the pop-up's time and motion through the launcher's path: a store at display_ms (NOTIF_DISPLAY_MS, or the
 * control's), nb_live_turn at a 1080-line screen, the banner's side +1 (the top right) */
static bool time_ok(unsigned display_ms, char *why, size_t n)
{
	static struct notif_store st;
	notif_init(&st, display_ms);
	struct nb_live v = { 0, 0 };
	const uint64_t T = 5000000000ull, ms = 1000000ull;
	unsigned a;
	int dx;
	notif_post(&st, NOTIF_T_COPIES, NOTIF_RESULT, 0, NULL, "Downloads and Copies", "one", T);
	const bool in = nb_live_turn(&v, &st, T, false, +1, H, &a, &dx) && a == 0 && dx == 24;
	const bool whole = nb_live_turn(&v, &st, T + 1000 * ms, false, +1, H, &a, &dx) && a == 2048u && dx == 0;
	notif_turn(&st, T + 3900 * ms);
	const bool fading = nb_live_turn(&v, &st, T + 3900 * ms, false, +1, H, &a, &dx) && a > 0 && a < 2048u;
	notif_turn(&st, T + 3999 * ms);
	const bool up = nb_live_turn(&v, &st, T + 3999 * ms, false, +1, H, &a, &dx);
	notif_turn(&st, T + 4000 * ms);
	const bool down = !nb_live_turn(&v, &st, T + 4000 * ms, false, +1, H, &a, &dx) && a == 0;
	notif_init(&st, display_ms);
	notif_post(&st, NOTIF_T_STORAGE, NOTIF_PROGRESS, 7, NULL, "Storage", "Reading USB drive 1", T);
	nb_live_turn(&v, &st, T + 1000 * ms, false, +1, H, &a, &dx);
	notif_post(&st, NOTIF_T_STORAGE, NOTIF_RESULT, 7, NULL, "Storage", "3 titles on USB drive 1", T + 2000 * ms);
	const bool upd = nb_live_turn(&v, &st, T + 2000 * ms, false, +1, H, &a, &dx) && a == 2048u && dx == 0;
	notif_turn(&st, T + 5999 * ms);
	const bool upd_up = nb_live_turn(&v, &st, T + 5999 * ms, false, +1, H, &a, &dx);
	snprintf(why, n, "at its post alpha 0, 24 px right %d, whole at 1 s %d, fading at 3.9 s %d, up at 3.999 s %d, gone at "
	         "4 s %d; an update in place whole at once %d, up to 6 s %d", in, whole, fading, up, down, upd, upd_up);
	return in && whole && fading && up && down && upd && upd_up;
}

/* The banner of line (a copy's end, Downloads and Copies) laid out as the launcher does, into s. */
static void banner_state(struct state *s, const char *line)
{
	static struct notif_store st;
	static struct nb_box b;
	notif_init(&st, NOTIF_DISPLAY_MS);
	notif_post(&st, NOTIF_T_COPIES, NOTIF_RESULT, 0, NULL, notif_type_name(NOTIF_T_COPIES), line, 5000000000ull);
	s->nb = nb_layout_system(&font, W, H, &st, NULL, 0, &b) ? &b : NULL;
	s->nb_gen++;
	s->nb_a = 2048u;
	s->nb_dx = 0;
}

/* 6: Home's chip of a copy paused while a title plays (Astro Bot focused): "Paused" at the rules' places, no rate */
static bool paused_ok(unsigned ctl, struct scr *o, char *why, size_t n)
{
	struct copy_view v;
	copy_view_make(&v, 0, "copy", "console", "USB drive 1", DONE33, SIZE0, 0);
	copy_view_pause(&v, true, ctl);
	const struct state s = base_state(SEC_HOME, &v);
	build(&s, o);
	int cx, cw;
	row_px(&geom, W, H, 0, 0, &cx, &cw);
	const int right = cx + cw, y0 = UI_HOME_ROW_Y + 20, base = ui_baseline(&font, UI_LABEL, UI_HOME_ROW_Y + 20 + 2);
	const int tw = ui_text_width(&font, UI_LABEL, "Paused"), x1 = right - 20, x0 = x1 - tw - 32;
	const int rtw = ui_text_width(&font, UI_LABEL, "Copying 33%"), rx0 = x1 - rtw - 32;
	const bool text = has_text(&o->L.over, UI_LABEL, x0 + 16, base, "Paused"),
	           ends = quads_at(&o->L.img, x0, y0, 20, 40) == 1 && quads_at(&o->L.img, x1 - 20, y0, 20, 40) == 1,
	           rate = has_text(&o->L.over, UI_LABEL, rx0 + 16, base, "Copying 33%");
	snprintf(why, n, "the chip \"%s\" x %d..%d at %d: text %d, ends %d; the rate's chip drawn %d", v.chip, x0, x1, y0, text,
	         ends, rate);
	return text && ends && !rate;
}

/* 8: Home's chip of a copy that waits for the error report: "Waiting" in the paused chip's place; a waiting delete has
 * none */
static bool waiting_ok(unsigned ctl, struct scr *o, char *why, size_t n)
{
	struct copy_view v, d;
	copy_view_make(&v, 0, "copy", "console", "USB drive 1", 0, 0, SIZE0);
	copy_view_wait(&v, ctl);
	copy_view_make(&d, 0, "delete", "", "USB drive 1", 0, 0, SIZE0);
	copy_view_wait(&d, ctl);
	const struct state s = base_state(SEC_HOME, &v);
	build(&s, o);
	int cx, cw;
	row_px(&geom, W, H, 0, 0, &cx, &cw);
	const int x0 = cx + cw - 20 - ui_text_width(&font, UI_LABEL, "Waiting") - 32;
	const bool text = has_text(&o->L.over, UI_LABEL, x0 + 16, ui_baseline(&font, UI_LABEL, UI_HOME_ROW_Y + 20 + 2), "Waiting");
	snprintf(why, n, "the chip \"%s\" drawn %d; a delete's \"%s\"", v.chip, text, d.chip);
	return text && !d.chip[0];
}

/* 9: a delete outside its page: the cover's bar as a copy's, 312 of 721 files; with no rate the segment, in the focus colour,
 * at its time's place; Home's chip "Deleting 43%". old: the delete with no bar, as it was; still: the segment at one time */
static bool delete_ok(bool old, bool still, struct scr *o, uint32_t *px, char *why, size_t n)
{
	static struct copy_run r;
	copy_init(&r);
	r.at = COPY_RUNNING;
	r.op = COPY_OP_DELETE;
	r.counted = r.removing = true;
	snprintf(r.state, sizeof r.state, "deleting");
	r.gone = 312;
	r.gone_of = 721;
	struct copy_view v;
	copy_view_make(&v, 0, "delete", "", "USB drive 1", 0, 0, SIZE0);
	copy_view_removal(&v, &r, "USB drive 1");
	v.bar = !old;
	int x, y, cx, cw;
	grid_px(W, H, 1, 0, &x, &y);
	const int x0 = x + 16, w = 268 - 32, row = y + 268 - 16 - 3, fill = (int)(w * 312ull / 721);
	struct state s = base_state(SEC_LIBRARY, &v);
	s.lsel = 1;
	build(&s, o);
	raster(o, px);
	const uint32_t *p = px + (size_t)row * W;
	const uint32_t in = p[x0 + 10], out = p[x0 + w - 10];
	unsigned wrong = in == out;
	for (int k = 4; k < w - 4; k++)
		wrong += p[x0 + k] != (k < fill ? in : out);
	snprintf(r.state, sizeof r.state, "closing");   /* no rate */
	struct copy_view c;
	copy_view_make(&c, 0, "delete", "", "USB drive 1", 0, 0, SIZE0);
	copy_view_removal(&c, &r, "USB drive 1");
	c.bar = !old;
	unsigned seg = 0;
	for (unsigned k = 0; k < 2; k++) {
		int a, b;
		s = base_state(SEC_LIBRARY, &c);
		s.lsel = 1;
		s.copy_ms = still ? 500 : 500 + 300 * k;
		build(&s, o);
		raster(o, px);
		copy_sweep_seg(w, 500 + 300 * k, &a, &b);
		const uint32_t mint = p[x0 + (a + b) / 2];
		seg += mint == out || mint == in;
		for (int j = 4; j < w - 4; j++)
			seg += p[x0 + j] != (j >= a && j < b ? mint : out);
	}
	s = base_state(SEC_HOME, &v);
	build(&s, o);
	row_px(&geom, W, H, 0, 0, &cx, &cw);
	const int tx = cx + cw - 20 - ui_text_width(&font, UI_LABEL, "Deleting 43%") - 16;
	const bool chip = has_text(&o->L.over, UI_LABEL, tx, ui_baseline(&font, UI_LABEL, UI_HOME_ROW_Y + 20 + 2), "Deleting 43%");
	snprintf(why, n, "the fill to %d of %d px, %u pixels wrong; the segment twice, %u wrong; the chip \"%s\" %d", fill, w, wrong, seg,
	         v.chip, chip);
	return !wrong && !seg && chip;
}

/* 7: the readers of a title's pictures in a child with 2 s to live. plain: the pipe opened with fopen, as before */
static bool pipe_ok(bool plain)
{
	char dir[] = "/tmp/copy_show_test.XXXXXX", p[3][64], note[200];
	if (!mkdtemp(dir))
		return false;
	static const char *const names[3] = { "icon0.png", "pic0.png", "file" };
	snprintf(p[0], sizeof p[0], "%s/sce_sys", dir);
	bool made = !mkdir(p[0], 0755);
	for (unsigned k = 0; k < 3; k++)
		snprintf(p[k], sizeof p[k], "%s/sce_sys/%s", dir, names[k]);
	FILE *f = fopen(p[2], "w");
	made = made && f && fputs("read", f) >= 0 && !mkfifo(p[0], 0644) && !mkfifo(p[1], 0644);
	if (f)
		fclose(f);
	int st = -1;
	const pid_t pid = made ? fork() : -1;
	if (!pid) {
		size_t n = 0;
		alarm(2);
		if (plain)
			_exit(fopen(p[0], "rb") ? 0 : 1);
		const char *got = lib_read(p[2], 64, &n);
		_exit(!lib_read(p[0], 64, &n) && !backdrop_load(dir, 64, 36, note, sizeof note) && got && !strcmp(got, "read") ? 0 : 1);
	}
	if (pid > 0)
		waitpid(pid, &st, 0);
	for (unsigned k = 0; k < 3; k++)
		unlink(p[k]);
	snprintf(p[0], sizeof p[0], "%s/sce_sys", dir);
	rmdir(p[0]);
	rmdir(dir);
	return WIFEXITED(st) && !WEXITSTATUS(st);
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
	geom = lib_geom_for(H);
	struct lib_atlas at;
	if (lib_atlas_build(&at, &geom, NULL, 0))
		return 1;
	img = (struct ui_image){ at.rgba, at.w, at.h };
	memset(t, 0, sizeof t);
	static const char *const names[2] = { "Astro Bot", "Sample" };
	for (unsigned i = 0; i < 2; i++) {
		snprintf(t[i].name, sizeof t[i].name, "%s", names[i]);
		snprintf(t[i].dir, sizeof t[i].dir, "/user/app/PPSA0000%u", i + 1);
		snprintf(t[i].facts, sizeof t[i].facts, "PPSA0000%u   \xc2\xb7   Ready", i + 1);
		t[i].game = true;
		t[i].tile = -1;
		t[i].size_state = SIZE_DONE;
	}
	t[0].size = SIZE0;
	t[1].size = 48600000000ull;
	struct sys_facts NF;
	memset(&NF, 0, sizeof NF);
	NF.disk_free = 303 * GB;
	NF.disk_total = 1000 * GB;
	settings_build(&NF, &NS);

	uint32_t *pa = malloc((size_t)W * H * 4), *pb = malloc((size_t)W * H * 4), *pc = malloc((size_t)W * H * 4),
	         *pd = malloc((size_t)W * H * 4), *pe = malloc((size_t)W * H * 4);
	static struct scr A, B, C, D;
	if (!pa || !pb || !pc || !pd || !pe)
		return 1;
	struct copy_view v0, v33, v100, vmove, vdel, vother, vfull;
	copy_view_make(&v0, 0, "copy", "console", "USB drive 1", 0, SIZE0, 0);
	copy_view_make(&v33, 0, "copy", "console", "USB drive 1", DONE33, SIZE0, 0);
	copy_view_make(&v100, 0, "copy", "console", "USB drive 1", SIZE0, SIZE0, 0);
	copy_view_make(&vmove, 0, "move", "usb0", "console storage", DONE33, SIZE0, 0);
	copy_view_make(&vdel, 0, "delete", "", "console storage", 0, 0, 0);
	copy_view_wait(&vdel, 0);       /* one that waits: no chip */
	copy_view_make(&vother, 1, "copy", "console", "USB drive 1", DONE33, SIZE0, 0);
	vfull = v33;
	vfull.done = vfull.total;       /* the control's defect: the fill drawn full, the rate still 33 % */
	struct state s;
	char what[600], why[400];

	/* 1 */
	{
		const bool ok = shapes_ok(0, why, sizeof why);
		snprintf(what, sizeof what, "1. the pills' shapes: %s", why);
		expect(ok, what);
		control(!shapes_ok(1, why, sizeof why), "shapes-moved (1 baked one unit lower and right)", why);
	}

	/* 2 */
	{
		s = base_state(SEC_HOME, &v33);
		build(&s, &A);
		s = base_state(SEC_HOME, &vmove);
		build(&s, &B);
		s = base_state(SEC_HOME, &vdel);
		build(&s, &C);
		s = base_state(SEC_HOME, &vother);
		build(&s, &D);
		const bool ok = chip_ok(&A, &B, &C, &D, why, sizeof why);
		snprintf(what, sizeof what, "2. Home's card chip: %s", why);
		expect(ok, what);
		int cx, cw;
		row_px(&geom, W, H, 0, 0, &cx, &cw);
		shift_all(&A, cx, UI_HOME_ROW_Y + 20, cx + cw, UI_HOME_ROW_Y + 60, -8, 0);
		control(!chip_ok(&A, &B, &C, &D, why, sizeof why), "chip-moved (2 with the chip's quads 8 px left)", why);
	}

	/* 3 */
	{
		s = base_state(SEC_LIBRARY, &v33);
		s.lsel = 1;
		build(&s, &A);
		raster(&A, pa);
		s.copy = &v0;
		build(&s, &B);
		raster(&B, pb);
		s.copy = &v100;
		build(&s, &B);
		raster(&B, pc);
		s.copy = NULL;
		build(&s, &B);
		raster(&B, pd);
		const bool ok = cbar_ok(pa, pb, pc, pd, why, sizeof why);
		snprintf(what, sizeof what, "3. the Library cover's bar: %s", why);
		expect(ok, what);
		s.copy = &vfull;
		build(&s, &B);
		raster(&B, pe);
		control(!cbar_ok(pe, pb, pc, pd, why, sizeof why), "fill-full (3 with the fill drawn full)", why);
		int x, y;
		grid_px(W, H, 1, 0, &x, &y);
		shift_all(&A, x + 8, y + 268 - 30, x + 268 - 8, y + 268 - 10, 4, 0);
		raster(&A, pe);
		control(!cbar_ok(pe, pb, pc, pd, why, sizeof why), "inset (3 with the bar's quads 4 px right)", why);
	}

	/* 9 */
	{
		const bool ok = delete_ok(false, false, &B, pe, why, sizeof why);
		snprintf(what, sizeof what, "9. a delete on the cover and on Home's card: %s", why);
		expect(ok, what);
		control(!delete_ok(true, false, &B, pe, why, sizeof why), "delete-no-bar (9 with no bar, as it was)", why);
		control(!delete_ok(false, true, &B, pe, why, sizeof why), "segment-still (9 with one time drawn)", why);
	}

	/* 4 */
	{
		static const char line[] = "Astro Bot copied to console storage";
		s = base_state(SEC_HOME, NULL);
		s.sel = 1;
		build(&s, &B);
		raster(&B, pd);
		banner_state(&s, line);
		build(&s, &A);
		raster(&A, pa);
		const bool ok = banner_ok(&A, pa, pd, &B, line, why, sizeof why);
		snprintf(what, sizeof what, "4. the end's banner: %s", why);
		expect(ok, what);
		shift_all(&A, 1100, 60, W, 320, 0, -6);
		raster(&A, pe);
		control(!banner_ok(&A, pe, pd, &B, line, why, sizeof why), "banner-moved (4 with the banner's quads 6 px higher)",
		        why);
	}

	/* 5 */
	{
		const bool ok = time_ok(NOTIF_DISPLAY_MS, why, sizeof why);
		snprintf(what, sizeof what, "5. the pop-up's time and motion: %s", why);
		expect(ok, what);
		control(!time_ok(2400u, why, sizeof why), "toast-time (5 with the store at the old toast's 2400 ms)", why);
	}

	/* 6 */
	{
		const bool ok = paused_ok(0, &A, why, sizeof why);
		snprintf(what, sizeof what, "6. Home's card chip while a title plays: %s", why);
		expect(ok, what);
		control(!paused_ok(COPY_PCTL_VIEW_RUNNING, &A, why, sizeof why),
		        "view-running (6 with the paused run drawn as running, COPY_PCTL_VIEW_RUNNING)", why);
	}

	/* 7 */
	expect(pipe_ok(false), "7. a pipe as icon0.png or pic0.png is not waited for, a regular file is read");
	control(!pipe_ok(true), "pipe-opened (7 with fopen)", "stopped by its alarm");

	/* 8 */
	{
		const bool ok = waiting_ok(0, &A, why, sizeof why);
		snprintf(what, sizeof what, "8. Home's card chip while the answer waits: %s", why);
		expect(ok, what);
		control(!waiting_ok(COPY_WCTL_VIEW_RUNNING, &A, why, sizeof why),
		        "view-running (8 with the waiting run drawn as running, COPY_WCTL_VIEW_RUNNING)", why);
	}

	expect(seen == controls, "every control seen");
	if (argc == 3 && !strcmp(argv[1], "--png")) {
		printf("== the previews\n");
		s = base_state(SEC_LIBRARY, &v33);
		s.lsel = 0;
		build(&s, &A);
		raster(&A, pa);
		preview(argv[2], "cover-bar-33", pa);
		for (unsigned k = 0; k < 2; k++) {      /* a delete: 40 %, then counting */
			static struct copy_run r;
			struct copy_view v;
			copy_init(&r);
			r.at = COPY_RUNNING;
			r.op = COPY_OP_DELETE;
			r.counted = r.removing = !k;
			snprintf(r.state, sizeof r.state, "%s", k ? "" : "deleting");
			r.gone = 290;
			r.gone_of = 721;
			copy_view_make(&v, 0, "delete", "", "USB drive 1", 0, 0, SIZE0);
			copy_view_removal(&v, &r, "USB drive 1");
			s = base_state(SEC_LIBRARY, &v);
			s.lsel = 1;
			s.copy_ms = 600;
			build(&s, &A);
			raster(&A, pa);
			preview(argv[2], k ? "cover-delete-counting" : "cover-delete-40", pa);
		}
		s = base_state(SEC_HOME, &v33);
		build(&s, &A);
		raster(&A, pa);
		preview(argv[2], "home-chip-33", pa);
		paused_ok(0, &A, why, sizeof why);
		raster(&A, pa);
		preview(argv[2], "home-chip-paused", pa);
		static const struct { const char *name, *status, *detail; } ts[] = {
			{ "banner-ok", "ok", "70300000000 812" },
			{ "banner-no-space", "no-space", "70300000000 30000000000" },
			{ "banner-cancelled", "cancelled", "" },
		};
		for (unsigned k = 0; k < 3; k++) {
			char line[NOTIF_TEXT_MAX];
			copy_toast_text(COPY_OP_COPY, ts[k].status, ts[k].detail, "Astro Bot", "console storage", "USB drive 1", line,
			                sizeof line, 0);
			s = base_state(SEC_HOME, NULL);
			s.sel = 1;
			banner_state(&s, line);
			build(&s, &A);
			raster(&A, pa);
			preview(argv[2], ts[k].name, pa);
		}
	}
	printf("copy_show_test: 9 checks, %d failed, %d of %d controls seen\n", fails, seen, controls);
	return fails != 0;
}
