/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the on-screen keyboard's drawing on the CPU (launcher/osk_draw.h, the UI track's;
 * the rules are launcher/osk.h's, shell/osk_test). Over a 1920 x 1080 layer in the canvas' 8-bit
 * mode (as the Home menu's callers draw), the states reached through osk.h's own functions, in the
 * three forms (a name, a title's text field, a title's panel of keys):
 *   1. a closed keyboard draws nothing;
 *   2. over a title every pixel outside the panel stays transparent (the title in view) and the glyphs
 *      are inside it, whatever the text's length; the panel of keys is libSceIme's 793 x 408; a
 *      name's side margins and its line's end are the empty name's;
 *   3. the state is byte-identical after the drawing;
 *   4. the focused key is filled with the focus colour (with a strip open its source is not), another
 *      key is not;
 *   5. the caret's blink: not reduced, a time is returned, the caret shown at since and gone at
 *      since + 530 ms; reduced, 0 is returned and the caret stands; the return mid-phase (since +
 *      200 ms: 330 ms, + 700 ms: 360 ms) and before since (- 100 ms: 630 ms); the panel of keys has no
 *      caret: 0;
 *   6. the buttons on the keys, in each form: PlayStation's, by a table written by hand (Space the
 *      triangle, Delete the square, Close the circle; L2, R3, L1, R1, R2 as text); drawn on their
 *      eight keys, each inside its corner's box, nowhere else; and the box, with 3 px around
 *      it to the left and below, free of the key's own label (without the buttons it holds the key's
 *      fill alone); each shape is its key's, pixel for pixel, dim over the key's fill, and in the
 *      ground's colour on the focused key;
 *   7. the strip of every letter with variants inside the panel, over the row above, its ground
 *      hiding the keys under it (alpha at least 247);
 *   8. a text of 2048 characters is drawn: the caret in the line's right quarter (the caret at the
 *      end) or at its start, glyphs in both halves of the line; in a field and in a name;
 *   9. at 2560 x 1080 the panel is centred with the grid (ox 320) and nothing is outside it;
 *  10. the UTF-16 text W a 0x4E2D n 0xD83D 0xDE00 d (sdk/PROPOSAL-ime-dialog-channel.md, 2A) draws
 *      the text line byte for byte as the Latin-1 "Wa?n?d" (one '?' for the pair), the caret at the
 *      end, after the pair, before it and near the start.
 *  11. a title's panel moved (struct osk_view dx, dy: launcher/osk_move.h) over a flat ground is the default
 *      drawing translated, every pixel of the screen, the ground where it was: a field, the panel of
 *      keys, a strip, to the four corners inside the margins; at 2560 x 1080 out to the screen's own
 *      edges (left of the grid); a name given a place does not move. On a scaled grid (720, 1440 and 2160
 *      lines) the same by whole screen px, at a place the scale does not divide.
 * Controls, each must be seen failing its check: an open state fails 1; OSKD_CTL_NO_WINDOW (the long
 * text from index 0, not cut) and OSKD_CTL_SCRIM (a scrim over the title) fail 2; a state changed
 * after the drawing fails 3; the focus check on the wrong key fails 4; OSKD_CTL_BLINK (reduced motion
 * ignored) fails 5; OSKD_CTL_CENTRED (the accent key's letter in its centre) fails 6, as do the
 * circle looked for where the triangle is and the shape one pixel to the left;
 * OSKD_CTL_PAIR_TWO (a pair drawn as two '?') fails 10; a drawing one pixel off its place and
 * OSKD_CTL_STRIP_STAYS (the strip left at the default place) fail 11, as does OSKD_CTL_GRID (laid out at the new
 * grid place) at 720 lines.
 * --png DIR writes previews over a stand-in picture (menu_test's).
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise. Run from shell/ (the fonts).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <math.h>
#include <zlib.h>

#include "launcher/osk_draw.h"

#define MS 1000000ull

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static uint32_t premul(unsigned rgb, double a)
{
	const unsigned r = (unsigned)lround((rgb >> 16 & 0xff) * a), g = (unsigned)lround((rgb >> 8 & 0xff) * a),
	               b = (unsigned)lround((rgb & 0xff) * a);
	return (unsigned)lround(255 * a) << 24 | r << 16 | g << 8 | b;
}

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	*len = 0;
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = malloc(n > 0 ? (size_t)n : 1u);
	if (p && fread(p, 1, (size_t)n, f) == (size_t)n)
		*len = (size_t)n;
	fclose(f);
	return p;
}

/* ---- the states, reached through osk.h ---- */

static struct ui_font g_corner;         /* font/hud.afn: the buttons' font */

enum st { ST_EMPTY, ST_TEXT, ST_LONG_END, ST_LONG_START, ST_STRIP_E, ST_STRIP_O, ST_ACC, ST_SYM, ST_LIMIT, ST_CLOSED,
          ST_PANEL, ST_NAME, ST_NAME_LONG, ST_NAME_NO_LETTER, ST_NAME_STRIP, ST_N };
static const struct { const char *name, *file; enum oskd_form form; } k_st[ST_N] = {
	[ST_EMPTY] = { "a field, empty", "osk-field-empty", OSKD_FIELD },
	[ST_TEXT] = { "a field, \"Wanderer\"", "osk-field-text", OSKD_FIELD },
	[ST_LONG_END] = { "a field, 2048 characters, the caret at the end", "osk-field-long-end", OSKD_FIELD },
	[ST_LONG_START] = { "a field, 2048 characters, the caret at the start", "osk-field-long-start", OSKD_FIELD },
	[ST_STRIP_E] = { "a field, the strip on e", "osk-field-strip-e", OSKD_FIELD },
	[ST_STRIP_O] = { "a field, the strip on o", "osk-field-strip-o", OSKD_FIELD },
	[ST_ACC] = { "a field, the accents", "osk-field-accents", OSKD_FIELD },
	[ST_SYM] = { "a field, the signs, Shift locked", "osk-field-signs", OSKD_FIELD },
	[ST_LIMIT] = { "a field, the limit's message", "osk-field-limit", OSKD_FIELD },
	[ST_CLOSED] = { "closed", "osk-closed", OSKD_FIELD },
	[ST_PANEL] = { "the panel of keys", "osk-panel", OSKD_PANEL },
	[ST_NAME] = { "a name, empty", "osk-name-empty", OSKD_NAME },
	[ST_NAME_LONG] = { "a name's line, 2048 characters", "osk-name-long", OSKD_NAME },
	[ST_NAME_NO_LETTER] = { "a name, no letter", "osk-name-no-letter", OSKD_NAME },
	[ST_NAME_STRIP] = { "a name, the strip on o", "osk-name-strip", OSKD_NAME },
};

static void acts(struct osk *k, enum osk_act a, unsigned n, uint64_t *t)
{
	for (unsigned i = 0; i < n; i++)
		osk_act(k, a, *t += 20);
}

static bool reach(struct osk *k, enum st s)
{
	static const uint16_t w[] = { 'W', 'a', 'n', 'd', 'e', 'r', 'e', 'r' };
	static uint16_t big[OSK_TEXT_MAX];
	static const char pat[] = "Wanderer of the long road, ";
	for (unsigned i = 0; i < OSK_TEXT_MAX; i++)
		big[i] = (uint8_t)pat[i % (sizeof pat - 1)];
	uint64_t t = 1000;
	switch (s) {
	case ST_EMPTY: return osk_open(k, NULL, 0, 0, 16, false, 0) && k->len == 0;
	case ST_NAME: return osk_open(k, NULL, 0, 0, 16, true, 0) && k->len == 0;
	case ST_TEXT:
	case ST_PANEL: return osk_open(k, w, 8, 8, 16, false, 0) && k->caret == 8;
	case ST_LONG_END:
	case ST_NAME_LONG: return osk_open(k, big, OSK_TEXT_MAX, OSK_TEXT_MAX, OSK_TEXT_MAX, false, 0) && k->caret == OSK_TEXT_MAX;
	case ST_LONG_START: return osk_open(k, big, OSK_TEXT_MAX, 0, OSK_TEXT_MAX, false, 0) && k->caret == 0;
	case ST_STRIP_E:
	case ST_STRIP_O:
	case ST_NAME_STRIP:
		osk_open(k, w, 8, 8, 16, false, 0);
		acts(k, OSK_RIGHT, s == ST_STRIP_E ? 2 : 8, &t);
		osk_act(k, OSK_TYPE_PRESS, t += 20);
		osk_act(k, OSK_UP, t += OSK_HOLD_MS);
		return k->strip && k->strip_of == (s == ST_STRIP_E ? 'e' : 'o');
	case ST_ACC:
		osk_open(k, w, 8, 8, 16, false, 0);
		acts(k, OSK_ACCENT, 1, &t);
		return k->layer == OSK_LAYER_ACC;
	case ST_SYM:
		osk_open(k, w, 8, 8, 16, false, 0);
		acts(k, OSK_CAPITAL, 2, &t);
		acts(k, OSK_DOWN, 3, &t);
		acts(k, OSK_RIGHT, 2, &t);
		acts(k, OSK_TYPE_PRESS, 1, &t);
		acts(k, OSK_TYPE_RELEASE, 1, &t);
		return k->layer == OSK_LAYER_SYM && k->shift == 2 && osk_focused(k)->id == OSK_KEY_SYM;
	case ST_LIMIT:
		osk_open(k, w, 8, 8, 8, false, 0);
		acts(k, OSK_TYPE_PRESS, 1, &t);
		acts(k, OSK_TYPE_RELEASE, 1, &t);
		return k->msg == OSK_MSG_LIMIT && k->len == 8;
	case ST_NAME_NO_LETTER:
		osk_open(k, NULL, 0, 0, 16, true, 0);
		acts(k, OSK_SPACE, 1, &t);
		return !osk_name_done(k, NULL, NULL) && k->msg == OSK_MSG_NO_LETTER && k->on;
	case ST_CLOSED:
		osk_open(k, w, 8, 8, 16, false, 0);
		return osk_act(k, OSK_CLOSE, t += 20) == OSK_EV_CLOSED && !k->on;
	default: return false;
	}
}

static const char HELP[] = "Shown when the console asks who is playing";   /* home.html renderKbd's stand-in */

static struct osk_view view_of(enum st s)
{
	return (struct osk_view){ .form = k_st[s].form, .help = k_st[s].form == OSKD_NAME ? HELP : NULL, .corner = &g_corner };
}

static uint64_t draw8(struct canvas *c, const struct osk *k, const struct osk_view *v, uint64_t now)
{
	memset(c->px8, 0, (size_t)c->pitch8 * c->h * sizeof *c->px8);
	cv_text_reset(c);
	return osk_draw(c, k, v, &ui_themes[UI_AURORA], now);
}

/* A form's text line in the grid, and its style and caret. */
struct tline { int x, y, w, h, caret; unsigned st; };
static struct tline line_of(enum oskd_form form)
{
	const struct oskd_geo o = oskd_geo(form);
	if (form == OSKD_NAME)
		return (struct tline){ OSKD_LINE_X, OSKD_NAME_Y, OSKD_LINE_W, OSKD_NAME_H, OSKD_CARET_H, UI_HEADLINE };
	return (struct tline){ o.x + OSKD_HEAD_X, o.y + OSKD_HEAD_TEXT, o.w - 2 * OSKD_HEAD_X, OSKD_HEAD_H, OSKD_HEAD_CARET, UI_TITLE };
}

/* ---- the checks ---- */

#define GROUND 0xFF24506Cu      /* a flat opaque ground: what a blend over it leaves tells every pixel */

static uint64_t draw_over(struct canvas *c, const struct osk *k, const struct osk_view *v)
{
	for (size_t i = 0; i < (size_t)c->pitch8 * c->h; i++)
		c->px8[i] = GROUND;
	cv_text_reset(c);
	return osk_draw(c, k, v, &ui_themes[UI_AURORA], 0);
}

/* 11: the state drawn at (dx, dy) against the default drawing translated by (tx, ty) screen px, W x H */
static bool moved_ok(const struct ui_font *font, enum st s, unsigned W, unsigned H, int dx, int dy, int tx, int ty, unsigned ctl, char *why,
                     size_t n)
{
	static struct osk k;
	uint32_t *a = malloc((size_t)W * H * sizeof *a), *b = malloc((size_t)W * H * sizeof *b);
	struct canvas ca = { .px8 = a, .pitch8 = W, .w = W, .h = H, .font = font }, cb = ca;
	cb.px8 = b;
	const bool reached = reach(&k, s);
	struct osk_view v = view_of(s);
	draw_over(&ca, &k, &v);
	v.dx = dx;
	v.dy = dy;
	v.ctl = ctl;
	draw_over(&cb, &k, &v);
	unsigned bad = 0, drawn = 0;
	for (int y = 0; y < (int)H; y++)
		for (int x = 0; x < (int)W; x++) {
			const int fx = x - tx, fy = y - ty;
			const uint32_t want = fx >= 0 && fx < (int)W && fy >= 0 && fy < (int)H ? a[(size_t)fy * W + (unsigned)fx] : GROUND;
			const uint32_t got = b[(size_t)y * W + (unsigned)x];
			bad += got != want;
			drawn += got != GROUND;
		}
	free(a);
	free(b);
	snprintf(why, n, "(%d, %d) on %u x %u: %u pixels drawn, %u wrong", dx, dy, W, H, drawn, bad);
	return reached && !bad && drawn > 200000ull * H / UI_GRID_H * H / UI_GRID_H;
}

/* 2, over a title: nothing outside the panel (the grid at ox), the glyphs inside it. */
static bool only_panel(const struct canvas *c, enum oskd_form form, int ox, char *why, size_t n)
{
	const struct oskd_geo o = oskd_geo(form);
	const int x0 = ox + o.x, x1 = x0 + o.w, y0 = o.y, y1 = o.y + o.h;
	unsigned in = 0;
	for (int y = 0; y < (int)c->h; y++)
		for (int x = 0; x < (int)c->w; x++) {
			const uint32_t p = c->px8[(size_t)y * c->pitch8 + (unsigned)x];
			const bool inside = x >= x0 && x < x1 && y >= y0 && y < y1;
			if (!inside && p) {
				snprintf(why, n, "a pixel drawn at (%d, %d), outside the panel", x, y);
				return false;
			}
			in += inside && p;
		}
	snprintf(why, n, "the panel %d x %d at (%d, %d), glyphs x %d..%d", o.w, o.h, x0, y0, c->text_x0, c->text_x1);
	return in > (unsigned)(o.w * o.h) * 9 / 10 && c->text_x0 >= x0 && c->text_x1 < x1 && c->text_y0 >= y0 && c->text_y1 < y1;
}

/* 2, a name: the side margins and the line's end against the empty name. */
static bool margins_same(const uint32_t *img, const uint32_t *ref, const struct canvas *c, char *why, size_t n)
{
	const struct oskd_geo o = oskd_geo(OSKD_NAME);
	for (unsigned y = 0; y < c->h; y++)
		for (unsigned x = 0; x < c->w; x++) {
			const bool side = (int)x < o.x || (int)x >= o.x + o.w;
			const bool band = y >= OSKD_NAME_Y && y < OSKD_NAME_Y + OSKD_NAME_H && x >= OSKD_LINE_X + OSKD_LINE_W;
			if ((side || band) && img[(size_t)y * c->w + x] != ref[(size_t)y * c->w + x]) {
				snprintf(why, n, "differs at (%u, %u)", x, y);
				return false;
			}
		}
	snprintf(why, n, "glyphs x %d..%d", c->text_x0, c->text_x1);
	return c->text_x1 < UI_GRID_W - UI_EDGE && c->text_x0 >= UI_EDGE - 4;
}

static bool in_view(const struct canvas *c, enum oskd_form form, const uint32_t *ref, char *why, size_t n)
{
	return form == OSKD_NAME ? margins_same(c->px8, ref, c, why, n) : only_panel(c, form, 0, why, n);
}

/* 4: the fill pixel of the key (row, index), 6 px in at half its height. */
static uint32_t key_px(const uint32_t *img, unsigned W, enum oskd_form form, unsigned r, unsigned i)
{
	const struct oskd_geo o = oskd_geo(form);
	int x, y, w, h;
	oskd_key_box(&o, r, &osk_rows[r][i], &x, &y, &w, &h);
	return img[(size_t)(y + h / 2) * W + (unsigned)(x + 6)];
}

static bool focus_ok(const uint32_t *img, unsigned W, enum oskd_form form, const struct osk *k, unsigned r, unsigned i,
                     uint32_t focus)
{
	const bool other = key_px(img, W, form, r == 3 ? 2 : 3, 0) != focus;      /* the first key of another row */
	return other && (key_px(img, W, form, r, i) == focus) == !k->strip;
}

/* 5: the caret's middle pixel after "Wanderer". */
static bool caret_shown(const struct canvas *c, enum oskd_form form, uint32_t ink)
{
	const struct tline l = line_of(form);
	const int x = l.x + cv_tw(c->font, l.st, "Wanderer") + OSKD_CARET_M + 1;
	return c->px8[(size_t)(l.y + l.h / 2) * c->w + (unsigned)x] == ink;
}

static bool blink(const struct canvas *cc, const struct osk *k, enum oskd_form form, bool reduced, unsigned ctl, char *why,
                  size_t n)
{
	struct canvas c = *cc;
	struct osk_view v = view_of(ST_TEXT);
	v.form = form;
	v.since_ns = 5000 * MS;
	v.reduced = reduced;
	v.ctl = ctl;
	const uint32_t ink = premul(ui_themes[UI_AURORA].ink.rgb, 1.0);
	const uint64_t r0 = draw8(&c, k, &v, v.since_ns);
	const bool at0 = caret_shown(&c, form, ink);
	const uint64_t r1 = draw8(&c, k, &v, v.since_ns + 530 * MS);
	const bool at530 = caret_shown(&c, form, ink);
	snprintf(why, n, "returned %llu / %llu ns, caret %s at since, %s at +530 ms", (unsigned long long)r0,
	         (unsigned long long)r1, at0 ? "shown" : "gone", at530 ? "shown" : "gone");
	if (reduced)
		return r0 == 0 && r1 == 0 && at0 && at530;
	return r0 == 530 * MS && r1 == 530 * MS && at0 && !at530;
}

static bool blink_returns(const struct canvas *cc, const struct osk *k, char *why, size_t n)
{
	struct canvas c = *cc;
	struct osk_view v = view_of(ST_TEXT);
	v.since_ns = 5000 * MS;
	const uint64_t a = draw8(&c, k, &v, v.since_ns + 200 * MS), b = draw8(&c, k, &v, v.since_ns + 700 * MS),
	               e = draw8(&c, k, &v, v.since_ns - 100 * MS);
	snprintf(why, n, "since + 200 ms -> %llu ms, + 700 ms -> %llu ms, - 100 ms -> %llu ms", (unsigned long long)(a / MS),
	         (unsigned long long)(b / MS), (unsigned long long)(e / MS));
	return a == 330 * MS && b == 360 * MS && e == 630 * MS;
}

/* 6: the keys' buttons by hand: a shape, or the text. */
static const struct { unsigned id; const char *text; enum prompt_shape shape; } k_btn[] = {
	{ OSK_KEY_SHIFT, "L2", 0 }, { OSK_KEY_ACC, "R3", 0 }, { OSK_KEY_LEFT, "L1", 0 }, { OSK_KEY_RIGHT, "R1", 0 },
	{ OSK_KEY_DONE, "R2", 0 }, { OSK_KEY_SPACE, NULL, PROMPT_TRIANGLE }, { OSK_KEY_DEL, NULL, PROMPT_SQUARE },
	{ OSK_KEY_CLOSE, NULL, PROMPT_CIRCLE } };
enum { K_NBTN = sizeof k_btn / sizeof k_btn[0] };

/* 6: the shape in the corner of a key, box (x, y, w): each pixel of its 18 px box the key's fill under the shape's
 * coverage in the colour, within 1 of 255 (one blend, rounded once). dx: the box looked for that far right. */
static bool shape_ok(const struct canvas *c, const uint32_t *bare, enum prompt_shape shape, int x, int y, int w, int dx,
                     const struct ui_tok *tok)
{
	uint32_t one;
	struct canvas p = { .px8 = &one, .pitch8 = 1, .w = 1, .h = 1 };
	const struct cv_rgba col = hmd_tok(*tok, 1.0f);
	for (int j = 0; j < OSKD_COR_PX; j++)
		for (int i = 0; i < OSKD_COR_PX; i++) {
			const size_t at = (size_t)(y + OSKD_COR_Y + j) * c->w + (unsigned)(x + w - OSKD_COR_X - OSKD_COR_PX + dx + i);
			one = bare[at];
			cv_blend(&p, 0, 0, &col, prompt_shape_cover(shape, i, j, OSKD_COR_PX / 24.0) / 16.0f);
			for (unsigned sh = 0; sh < 32; sh += 8)
				if (abs((int)(one >> sh & 0xff) - (int)(c->px8[at] >> sh & 0xff)) > 1)
					return false;
		}
	return true;
}

/* 6's controls: the triangle's key judged as the circle's; every shape looked for one pixel to the left. */
enum { BTN_SWAP = 1, BTN_MOVED = 2 };

/* 6: the buttons of a form; bare: a buffer for the drawing without them. focus: a key's id focused (0: as reached). */
static bool buttons_ok(struct canvas *c, uint32_t *bare, enum oskd_form form, unsigned focus, unsigned ctl, unsigned btn_ctl,
                       char *why, size_t n)
{
	static struct osk k;
	reach(&k, ST_TEXT);
	for (unsigned r = 0; r < OSK_ROWS && focus; r++)
		for (unsigned i = 0; i < osk_row_len[r]; i++)
			if (osk_rows[r][i].id == focus) {
				k.r = r;
				k.c = i;
			}
	struct osk_view v = view_of(form == OSKD_NAME ? ST_NAME : ST_TEXT);
	v.form = form;
	v.ctl = ctl;
	v.corner = NULL;
	draw8(c, &k, &v, 0);
	memcpy(bare, c->px8, (size_t)c->w * c->h * sizeof *bare);
	v.corner = &g_corner;
	draw8(c, &k, &v, 0);
	const struct oskd_geo o = oskd_geo(form);
	const int st = oskd_corner_style(&g_corner);
	unsigned keys = 0, in = 0, all = 0, shapes = 0;
	for (size_t i = 0; i < (size_t)c->w * c->h; i++)
		all += c->px8[i] != bare[i];
	for (unsigned r = 0; r < OSK_ROWS && st >= 0; r++)
		for (unsigned i = 0; i < osk_row_len[r]; i++) {
			struct oskd_btn b;
			const bool has = oskd_button(osk_rows[r][i].id, &b);
			unsigned e = 0;
			while (e < K_NBTN && k_btn[e].id != osk_rows[r][i].id)
				e++;
			if (has != (e < K_NBTN) || (has && (!b.text != !k_btn[e].text || (b.text && strcmp(b.text, k_btn[e].text))))) {
				snprintf(why, n, "the key (%u, %u): not the button of the table", r, i);
				return false;
			}
			if (!has)
				continue;
			int x, y, w, h;
			oskd_key_box(&o, r, &osk_rows[r][i], &x, &y, &w, &h);
			const uint32_t fill = key_px(bare, c->w, form, r, i);
			const int bw = b.text ? cv_tw(&g_corner, (unsigned)st, b.text) : OSKD_COR_PX;
			unsigned here = 0;
			for (int py = y + OSKD_COR_Y; py < y + OSKD_COR_Y + OSKD_COR_PX + 3; py++)
				for (int px = x + w - OSKD_COR_X - bw - 3; px < x + w - OSKD_COR_X + 1; px++) {
					const size_t at = (size_t)py * c->w + (unsigned)px;
					here += c->px8[at] != bare[at];
					if (bare[at] != fill) {
						snprintf(why, n, "the label of the key (%u, %u) reaches its button %s at (%d, %d)", r, i,
						         b.text ? b.text : prompt_region_names[PROMPT_NLAYERS + k_btn[e].shape], px, py);
						return false;
					}
				}
			keys += here > 0;
			in += here;
			if (b.text)
				continue;
			const struct ui_theme *th = &ui_themes[UI_AURORA];
			const enum prompt_shape want = btn_ctl == BTN_SWAP && k_btn[e].shape == PROMPT_TRIANGLE ? PROMPT_CIRCLE : k_btn[e].shape;
			if (!shape_ok(c, bare, want, x, y, w, btn_ctl == BTN_MOVED ? -1 : 0, r == k.r && i == k.c ? &th->ground : &th->dim)) {
				snprintf(why, n, "the key (%u, %u): its corner is not the %s", r, i, prompt_region_names[PROMPT_NLAYERS + want]);
				return false;
			}
			shapes++;
		}
	snprintf(why, n, "%u keys, %u shapes, %u pixels, %u outside the corners", keys, shapes, in, all - in);
	return keys == K_NBTN && shapes == 3 && in == all;
}

/* 7: every letter's strip inside the panel over the row above, opaque. */
static bool strips_ok(struct canvas *c, enum oskd_form form, char *why, size_t n)
{
	static struct osk k;
	const struct oskd_geo o = oskd_geo(form);
	unsigned count = 0;
	for (unsigned r = 0; r < OSK_ROWS; r++)
		for (unsigned i = 0; i < osk_row_len[r]; i++) {
			osk_open(&k, NULL, 0, 0, 16, false, 0);
			unsigned nv = 0;
			const uint8_t ch = osk_key_char(&k, &osk_rows[r][i]);
			if (!ch || !osk_variants(ch, &nv))
				continue;
			k.r = r;
			k.c = i;
			osk_act(&k, OSK_TYPE_PRESS, 1000);
			osk_tick(&k, 1000 + OSK_HOLD_MS);
			int x, y, w, h, kx, ky, kw, kh;
			oskd_strip_box(&o, &k, nv, &x, &y, &w, &h);
			oskd_key_box(&o, r, &osk_rows[r][i], &kx, &ky, &kw, &kh);
			const struct osk_view v = view_of(form == OSKD_NAME ? ST_NAME : form == OSKD_FIELD ? ST_TEXT : ST_PANEL);
			draw8(c, &k, &v, 0);
			unsigned low = 255;
			for (int px = x + OSKD_STRIP_PAD * 3; px < x + w - OSKD_STRIP_PAD * 3; px++) {
				const unsigned a = c->px8[(size_t)(y + 4) * c->w + (unsigned)px] >> 24;
				low = a < low ? a : low;
			}
			if (!k.strip || x < o.x || x + w > o.x + o.w || y < o.y || y + h > ky || low < 247) {
				snprintf(why, n, "%c: x %d..%d, y %d..%d, alpha %u", ch, x, x + w, y, y + h, low);
				return false;
			}
			count++;
		}
	snprintf(why, n, "%u letters", count);
	return count == 11;
}

/* 8: the caret's column on the text line: 3 columns of ink, its whole height; -1 none. */
static int caret_col(const uint32_t *img, unsigned W, const struct tline *l, uint32_t ink)
{
	const int y0 = l->y + (l->h - l->caret) / 2;
	for (int x = l->x; x + 3 <= l->x + l->w; x++) {
		bool all = true;
		for (int i = 0; i < 3 && all; i++)
			for (int y = y0; y < y0 + l->caret && all; y++)
				all = img[(size_t)y * W + (unsigned)(x + i)] == ink;
		if (all)
			return x;
	}
	return -1;
}

/* 8: pixels of the line in [x0, x1) differing from the reference (the empty text). */
static unsigned band_ink(const uint32_t *img, const uint32_t *ref, unsigned W, const struct tline *l, int x0, int x1)
{
	unsigned n = 0;
	for (int y = l->y; y < l->y + l->h; y++)
		for (int x = x0; x < x1; x++)
			n += img[(size_t)y * W + (unsigned)x] != ref[(size_t)y * W + (unsigned)x];
	return n;
}

/* 10: a text of UTF-16 units with a BMP unit beyond Latin-1 and a surrogate pair drawn as the Latin-1
 * text with one '?' in each place: the text line's rows the same, for the caret at the end, after the
 * pair, before it and near the start. */
static bool wide_as_ref(struct canvas *c, uint32_t *scratch, unsigned ctl, char *why, size_t n)
{
	static const uint16_t wide[] = { 'W', 'a', 0x4E2D, 'n', 0xD83D, 0xDE00, 'd' };
	static const uint16_t ref[] = { 'W', 'a', '?', 'n', '?', 'd' };
	static const unsigned cw[] = { 7, 6, 4, 2 }, cr[] = { 6, 5, 4, 2 };
	static struct osk a, b;
	struct osk_view v = view_of(ST_TEXT);
	const struct tline l = line_of(v.form);
	const size_t band = (size_t)l.y * c->w, len = (size_t)l.h * c->w;
	for (unsigned p = 0; p < 4; p++) {
		osk_open(&b, ref, 6, cr[p], 16, false, 0);
		v.ctl = 0;
		draw8(c, &b, &v, 0);
		memcpy(scratch, c->px8 + band, len * sizeof *scratch);
		osk_open(&a, wide, 7, cw[p], 16, false, 0);
		v.ctl = ctl;
		draw8(c, &a, &v, 0);
		if (memcmp(scratch, c->px8 + band, len * sizeof *scratch) != 0) {
			snprintf(why, n, "the caret at unit %u: the line differs from \"Wa?n?d\" with the caret at %u", cw[p], cr[p]);
			return false;
		}
	}
	snprintf(why, n, "the caret at units 7, 6, 4, 2 as at 6, 5, 4, 2 of \"Wa?n?d\"");
	return true;
}

/* ---- previews over a stand-in picture (menu_test's: sand to sea) ---- */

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

static void preview(const char *dir, const char *name, const uint32_t *img, unsigned W, unsigned H)
{
	uint8_t *raw = malloc((size_t)H * (W * 3 + 1));
	for (unsigned y = 0; y < H; y++) {
		uint8_t *r = raw + (size_t)y * (W * 3 + 1);
		r[0] = 0;
		for (unsigned x = 0; x < W; x++) {
			const double t = x / (double)(W - 1), u = y / (double)(H - 1);
			const double bg[3] = { 216 + (27 - 216) * t, 201 + (38 - 201) * t - 20 * u, 163 + (48 - 163) * t };
			const uint32_t p = img[(size_t)y * W + x];
			const double a = (p >> 24) / 255.0;
			const double o[3] = { (p >> 16 & 0xff) + bg[0] * (1 - a), (p >> 8 & 0xff) + bg[1] * (1 - a), (p & 0xff) + bg[2] * (1 - a) };
			for (int k = 0; k < 3; k++)
				r[1 + x * 3 + k] = (uint8_t)lround(o[k] < 0 ? 0 : o[k] > 255 ? 255 : o[k]);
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
	} else {
		printf("[warn] %s: cannot write\n", path);
	}
	free(raw);
}

static void previews(const char *dir, const struct ui_font *font)
{
	printf("== the previews (over a stand-in picture)\n");
	static const struct { unsigned W; enum st s; } pv[] = {
		{ 1920, ST_EMPTY }, { 1920, ST_TEXT }, { 1920, ST_LONG_END }, { 1920, ST_STRIP_O }, { 1920, ST_ACC }, { 1920, ST_SYM },
		{ 1920, ST_LIMIT }, { 1920, ST_PANEL }, { 1920, ST_NAME }, { 1920, ST_NAME_STRIP }, { 2560, ST_TEXT }, { 2560, ST_NAME },
	};
	static struct osk k;
	for (size_t i = 0; i < sizeof pv / sizeof pv[0]; i++) {
		uint32_t *img = malloc((size_t)pv[i].W * UI_GRID_H * sizeof *img);
		struct canvas c = { .px8 = img, .pitch8 = pv[i].W, .w = pv[i].W, .h = UI_GRID_H, .font = font };
		reach(&k, pv[i].s);
		const struct osk_view v = view_of(pv[i].s);
		draw8(&c, &k, &v, 0);
		char name[64];
		snprintf(name, sizeof name, "%s%s", k_st[pv[i].s].file, pv[i].W == 1920 ? "" : "-2560");
		preview(dir, name, img, pv[i].W, UI_GRID_H);
		free(img);
	}
}

static bool load_font(struct ui_font *f, const char *afn_path, const char *raw_path, char *err, size_t n)
{
	size_t alen = 0, rlen = 0;
	void *afn = read_all(afn_path, &alen), *raw = read_all(raw_path, &rlen);     /* kept for the run */
	if (!afn || !raw || ui_font_parse(f, afn, alen, err, n) || rlen != (size_t)f->h->atlas_w * f->h->atlas_h) {
		printf("[FAIL] the font: %s and %s (run from shell/ after make) %s\n", afn_path, raw_path, err);
		return false;
	}
	f->atlas = raw;
	return true;
}

int main(int argc, char **argv)
{
	char err[128] = "";
	static struct ui_font font;
	if (!load_font(&font, "font/ui.afn", "font/ui.r8", err, sizeof err) || ui_font_styles_ok(&font, err, sizeof err) ||
	    !load_font(&g_corner, "font/hud.afn", "font/hud.r8", err, sizeof err))
		return 1;
	const unsigned W = UI_GRID_W, H = UI_GRID_H;
	const size_t N = (size_t)W * H;
	uint32_t *img = malloc(N * sizeof *img), *name0 = malloc(N * sizeof *img), *field0 = malloc(N * sizeof *img),
	         *scratch = malloc(N * sizeof *img);
	struct canvas c = { .px8 = img, .pitch8 = W, .w = W, .h = H, .font = &font };
	const uint32_t focus = premul(ui_themes[UI_AURORA].focus.rgb, 1.0), ink = premul(ui_themes[UI_AURORA].ink.rgb, 1.0);
	static struct osk k, before;
	char why[160], what[400];
	bool ok;

	printf("== the drawing (launcher/osk_draw.h), 1920 x 1080, the 8-bit mode\n");
	expect(oskd_corner_style(&g_corner) >= 0, "the HUD's font has the 18/600 style of the buttons");
	for (unsigned m = 0; m < 2; m++) {      /* the empty states: the references */
		const enum st s = m ? ST_EMPTY : ST_NAME;
		reach(&k, s);
		const struct osk_view v = view_of(s);
		draw8(&c, &k, &v, 0);
		memcpy(m ? field0 : name0, img, N * sizeof *img);
	}
	for (unsigned s = 0; s < ST_N; s++) {
		const enum oskd_form form = k_st[s].form;
		const bool reached = reach(&k, (enum st)s);
		const struct osk_view v = view_of((enum st)s);
		before = k;
		draw8(&c, &k, &v, 0);
		const bool kept = memcmp(&before, &k, sizeof k) == 0;
		if (s == ST_CLOSED) {
			bool clear = true;
			for (size_t i = 0; i < N; i++)
				clear &= img[i] == 0;
			expect(reached && clear && kept, "1. closed: reached, nothing drawn (every pixel 0), the state untouched");
			continue;
		}
		ok = in_view(&c, form, name0, why, sizeof why);
		snprintf(what, sizeof what, "2. %s: reached; %s (%s)", k_st[s].name,
		         form == OSKD_NAME ? "the margins and the line's end as the empty name's" : "nothing outside the panel", why);
		expect(reached && ok, what);
		snprintf(what, sizeof what, "3. %s: the state byte-identical after the drawing", k_st[s].name);
		expect(kept, what);
		snprintf(what, sizeof what, "4. %s: the key (%u, %u) %s, another key not", k_st[s].name, k.r, k.c,
		         k.strip ? "the strip's source: not the full focus colour" : "in the focus colour");
		expect(focus_ok(img, W, form, &k, k.r, k.c, focus), what);
	}
	{
		const struct oskd_geo o = oskd_geo(OSKD_PANEL);
		expect(o.w == 793 && o.h == 408, "2. the panel of keys is 793 x 408, what sceImeGetPanelSize answers");
	}

	/* 6, 7 */
	static const char *const forms[] = { "a name", "a field", "the panel of keys" };
	for (unsigned form = 0; form < 3; form++) {
		static const unsigned focused[] = { 0, OSK_KEY_SPACE, OSK_KEY_DEL, OSK_KEY_CLOSE };
		static const char *const focused_names[] = { "a letter", "Space", "Delete", "Close" };
		for (unsigned x = 0; x < 4; x++) {
			ok = buttons_ok(&c, scratch, (enum oskd_form)form, focused[x], 0, 0, why, sizeof why);
			snprintf(what, sizeof what, "6. %s, %s focused: the buttons on their keys, clear of the labels: %s", forms[form],
			         focused_names[x], why);
			expect(ok, what);
		}
		ok = strips_ok(&c, (enum oskd_form)form, why, sizeof why);
		snprintf(what, sizeof what, "7. %s: every letter's strip inside the panel, over the row above, opaque: %s", forms[form], why);
		expect(ok, what);
	}

	/* 8 */
	static const enum st longs[] = { ST_LONG_END, ST_LONG_START, ST_NAME_LONG };
	for (unsigned i = 0; i < 3; i++) {
		const enum st s = longs[i];
		reach(&k, s);
		const struct osk_view v = view_of(s);
		draw8(&c, &k, &v, 0);
		const struct tline l = line_of(v.form);
		const int cx = caret_col(img, W, &l, ink), mid = l.x + l.w / 2;
		const uint32_t *ref = v.form == OSKD_NAME ? name0 : field0;
		const unsigned left = band_ink(img, ref, W, &l, l.x, mid), right = band_ink(img, ref, W, &l, mid, l.x + l.w);
		const bool place = s == ST_LONG_START ? cx == l.x + OSKD_CARET_M : cx >= l.x + l.w * 3 / 4;
		snprintf(what, sizeof what, "8. %s: the caret at x %d (%s), glyph pixels %u left / %u right of x %d", k_st[s].name, cx,
		         s == ST_LONG_START ? "the line's start + 1" : "the line's right quarter", left, right, mid);
		expect(place && left > 1000 && right > 1000, what);
	}

	/* 9 */
	{
		const unsigned W2 = 2560;
		uint32_t *i2 = malloc((size_t)W2 * H * sizeof *i2);
		struct canvas c2 = { .px8 = i2, .pitch8 = W2, .w = W2, .h = H, .font = &font };
		reach(&k, ST_LONG_END);
		const struct osk_view v = view_of(ST_LONG_END);
		draw8(&c2, &k, &v, 0);
		ok = only_panel(&c2, OSKD_FIELD, 320, why, sizeof why);
		snprintf(what, sizeof what, "9. 2560 x 1080, the long text: nothing outside the centred panel (%s)", why);
		expect(ok, what);
		free(i2);
	}

	/* 10, 5 */
	ok = wide_as_ref(&c, scratch, 0, why, sizeof why);
	snprintf(what, sizeof what, "10. 0x4E2D and the pair 0xD83D 0xDE00 drawn as one '?' each: %s", why);
	expect(ok, what);
	reach(&k, ST_TEXT);
	for (unsigned form = OSKD_NAME; form <= OSKD_FIELD; form++)
		for (unsigned red = 0; red < 2; red++) {
			ok = blink(&c, &k, (enum oskd_form)form, red, 0, why, sizeof why);
			snprintf(what, sizeof what, "5. %s, the blink%s: %s", forms[form], red ? ", reduced" : "", why);
			expect(ok, what);
		}
	ok = blink_returns(&c, &k, why, sizeof why);
	snprintf(what, sizeof what, "5. the blink's return: %s (330, 360, 630 expected)", why);
	expect(ok, what);
	{
		const struct osk_view v = view_of(ST_PANEL);
		expect(draw8(&c, &k, &v, 5 * MS) == 0, "5. the panel of keys has no caret: 0 returned");
	}

	/* 11 */
	{
		static const enum st mv[] = { ST_TEXT, ST_STRIP_E, ST_STRIP_O, ST_LIMIT, ST_PANEL };
		for (unsigned i = 0; i < sizeof mv / sizeof mv[0]; i++)
			for (unsigned wide = 0; wide < 2; wide++) {
				const struct oskd_geo o = oskd_geo(k_st[mv[i]].form);
				const int l = (wide ? -320 : 0) + 48 - o.x, r = (wide ? 2240 : 1920) - 48 - o.w - o.x, t = 48 - o.y;
				const int to[5][2] = { { l, t }, { r, t }, { l, 0 }, { r, 0 }, { -7, -13 } };
				ok = true;
				for (unsigned d = 0; ok && d < 5; d++)
					ok = moved_ok(&font, mv[i], wide ? 2560 : 1920, UI_GRID_H, to[d][0], to[d][1], to[d][0], to[d][1], 0, why, sizeof why);
				snprintf(what, sizeof what, "11. %s, moved to the four corners and by (-7, -13): the default translated; last %s",
				         k_st[mv[i]].name, why);
				expect(ok, what);
			}
		static const unsigned scaled[3][2] = { { 1280, 720 }, { 2560, 1440 }, { 3840, 2160 } };
		for (unsigned i = 0; i < 3; i++) {
			const int H = (int)scaled[i][1];
			ok = moved_ok(&font, ST_STRIP_E, scaled[i][0], scaled[i][1], -101, -50, -101 * H / 1080, -50 * H / 1080, 0, why,
			              sizeof why);
			snprintf(what, sizeof what, "11. a field with its strip on a scaled grid: the default translated by whole px; %s", why);
			expect(ok, what);
		}
		ok = moved_ok(&font, ST_NAME_STRIP, 1920, UI_GRID_H, 300, -200, 0, 0, 0, why, sizeof why);
		snprintf(what, sizeof what, "11. a name given a place does not move: %s", why);
		expect(ok, what);
	}

	if (argc == 3 && !strcmp(argv[1], "--png"))
		previews(argv[2], &font);

	printf("== controls (each check must fail)\n");
	{
		reach(&k, ST_TEXT);
		struct osk_view v = view_of(ST_TEXT);
		draw8(&c, &k, &v, 0);
		bool clear = true;
		for (size_t i = 0; i < N; i++)
			clear &= img[i] == 0;
		expect(!clear, "control 1: the closed check sees an open keyboard");

		v.ctl = OSKD_CTL_SCRIM;
		draw8(&c, &k, &v, 0);
		ok = in_view(&c, OSKD_FIELD, name0, why, sizeof why);
		snprintf(what, sizeof what, "control 2: a scrim over the title is seen (%s)", why);
		expect(!ok, what);
		static const enum st over[] = { ST_LONG_END, ST_NAME_LONG };
		for (unsigned i = 0; i < 2; i++) {
			reach(&k, over[i]);
			v = view_of(over[i]);
			v.ctl = OSKD_CTL_NO_WINDOW;
			draw8(&c, &k, &v, 0);
			ok = in_view(&c, v.form, name0, why, sizeof why);
			snprintf(what, sizeof what, "control 2: %s drawn with no window and no cut is seen (%s)", k_st[over[i]].name, why);
			expect(!ok, what);
		}

		reach(&k, ST_TEXT);
		before = k;
		v = view_of(ST_TEXT);
		draw8(&c, &k, &v, 0);
		k.caret--;
		expect(memcmp(&before, &k, sizeof k) != 0, "control 3: the state check sees a state changed after the drawing");

		reach(&k, ST_TEXT);
		draw8(&c, &k, &v, 0);
		expect(!focus_ok(img, W, OSKD_FIELD, &k, k.r, (k.c + 1) % osk_row_len[k.r], focus),
		       "control 4: the focus check run on the wrong key fails");

		ok = blink(&c, &k, OSKD_FIELD, true, OSKD_CTL_BLINK, why, sizeof why);
		snprintf(what, sizeof what, "control 5: reduced motion ignored is seen (%s)", why);
		expect(!ok, what);

		ok = buttons_ok(&c, scratch, OSKD_FIELD, 0, OSKD_CTL_CENTRED, 0, why, sizeof why);
		snprintf(what, sizeof what, "control 6: the accent key's letter in its centre is seen (%s)", why);
		expect(!ok, what);
		ok = buttons_ok(&c, scratch, OSKD_FIELD, 0, 0, BTN_SWAP, why, sizeof why);
		snprintf(what, sizeof what, "control 6: the circle looked for in the triangle's place is seen (%s)", why);
		expect(!ok, what);
		ok = buttons_ok(&c, scratch, OSKD_FIELD, 0, 0, BTN_MOVED, why, sizeof why);
		snprintf(what, sizeof what, "control 6: a shape one pixel off is seen (%s)", why);
		expect(!ok, what);

		ok = wide_as_ref(&c, scratch, OSKD_CTL_PAIR_TWO, why, sizeof why);
		snprintf(what, sizeof what, "control 10: a pair drawn as two '?' is seen (%s)", why);
		expect(!ok, what);

		ok = moved_ok(&font, ST_TEXT, 1920, UI_GRID_H, 200, -100, 201, -100, 0, why, sizeof why);
		snprintf(what, sizeof what, "control 11: a panel one pixel off its place is seen (%s)", why);
		expect(!ok, what);
		ok = moved_ok(&font, ST_STRIP_E, 1920, UI_GRID_H, 200, -100, 200, -100, OSKD_CTL_STRIP_STAYS, why, sizeof why);
		snprintf(what, sizeof what, "control 11: a strip left at the default place is seen (%s)", why);
		expect(!ok, what);
		ok = moved_ok(&font, ST_STRIP_E, 1280, 720, -101, -50, -101 * 720 / 1080, -50 * 720 / 1080, OSKD_CTL_GRID, why, sizeof why);
		snprintf(what, sizeof what, "control 11: a panel laid out at its new grid place on 720 lines is seen (%s)", why);
		expect(!ok, what);
	}

	free(scratch);
	free(img);
	free(name0);
	free(field0);
	printf("%s %d failure(s)\n", fails ? "[FAIL]" : "[ok]", fails);
	return fails ? 1 : 0;
}
