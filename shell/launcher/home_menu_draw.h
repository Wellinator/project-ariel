/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the Home menu's drawing over a running title. THE UI TRACK'S FILE
 * (sdk/PROPOSAL-home-menu-over-title.md 5A; DESIGN.md "Home menu"; the prototype
 * shell/design/home.html ?run=1&hmenu=1, .hmenu, hmLayout()).
 *
 * The contract (the SDK / system track keeps it; a change is asked in next_prompt.md):
 *   home_menu_draw(c, m, th, now)
 *     c     launcher/canvas.h in its 8-bit mode (c->px8, ARGB8888 premultiplied) over a
 *           full-screen layer in system memory at the mode's size (c->w x c->h; the design grid
 *           is UI_GRID_W x UI_GRID_H, fitted and centred: layout.h ui_grid_h, hmd_grid_of; as the
 *           launcher's own screens), cleared to transparent by the caller; the font is the
 *           launcher's atlas. The HUD's thread draws it and writes the layer into the buffer the
 *           overlay plane scans out, the HUD composed under the menu (launcher/hud_live.h; no
 *           commit while a title runs)
 *     m     the menu's state (launcher/home_menu.h): view, group, rail, focus, answer, hud, opacity, size, corner, rate_cap
 *           and cap_row (the frame-rate cap's row exists), title, since_ns;
 *           where (HM_OVER_TITLE, or HM_OVER_HOME: the launcher's Home under it, the title kept
 *           open behind; then the launcher writes the layer into its own overlay, riding on its
 *           next flip, sdk/PROPOSAL-home-with-title-open.md 3A) and direct (the question asked
 *           by Options on the open title's tile, no rows behind it). Never changed here: the
 *           rules are the system's
 *     th    the user's theme (launcher/layout.h ui_themes)
 *     now   the clock of since_ns (CLOCK_MONOTONIC ns), for the transitions
 *   returns the ns until the drawing changes by itself (a transition still running), 0 when it
 *   stands still until the state changes. The thread draws it again then (and on every state
 *   change); each drawing writes the whole screen (cost on the board not measured yet: the
 *   launcher prints the longest).
 *   With m->view == HM_CLOSED the menu draws nothing (the HUD, launcher/hud_draw.h, has its own
 *   canvas and corner, and shows under the menu's veil).
 *   What is under the plane is the title's own picture, untouched: everything drawn here is
 *   composed over it by the display (premultiplied alpha; alpha 0 shows the title).
 *
 * The drawing (2026-11-19, step (i)): Settings' three columns over the title, at Settings' own
 * sizes (launcher/layout.h SET_*, the same constants launcher/home.h settings_scene draws with):
 *   - the veil: deep at 80 % over the whole screen (HMD_VEIL, .hmenu .veil; the author, 2026-12-29: the rail's dim words
 *     over a white picture; the dialogs' veils stay at 72 %, msg_draw.h, save_draw.h);
 *   - the wordmark at (96, 52) (.brand; launcher/brand.h, baked on the CPU with the atlas's 4 x 4
 *     samples) and the title's name at (276, 46) in Headline, ink, on the wordmark's line, cut 24 px before the bell
 *     (.hm-name; the look of the head, the rail and the groups: the author, 2026-12-29);
 *   - the rail with the menu's groups that exist (hm_group_names, 8 apart; the author, 2026-12-28): the current one in
 *     the line token and ink, in the focus colour when the focus is on it, the others in dim; the rows' glass at 70 %
 *     while the focus is in the rail (.srows.unfocused);
 *   - the current group's rows from (520, 176), 720 x 72, radius 18, glass with the panel's 1 px line edge, 8 apart, Close game 24 further
 *     (.srow.apart), of: Resume, Performance HUD (its level as the value), HUD opacity (its step, "80 %";
 *     added 2026-12-18, the author), HUD size ("Medium") and HUD position ("Top left"; both added
 *     2026-12-19, the author), Frame rate cap ("Off", "30 fps", "20 fps" at 60 Hz: launcher/rate_cap_text.h
 *     from the mode's refresh, mode_hz; added 2026-12-19, the author; only when the row exists, hm_row_on), Close game ("Asks first");
 *     the focused row in the focus colour with the ground's ink, no edge, and the ring (outline 4 px, 6 px
 *     out: radius 28 outside, 24 inside), drawn after the others: it reaches 2 px into the next row;
 *   - the question in place of the rows (.hm-q: Title at (548, 182); a long name is cut, never the "?": hmd_question), then
 *     Keep playing and Close game from y 244;
 *   - the panel at (1288, 176), 536 x 640, radius 28, glass with a 1 px line edge: the focused
 *     row's name in Title (the group's first row while the focus is in the rail; for Patches the group itself), what it does in
 *     Label dim. No source line (the approved look, 2026-12-29);
 *   - the hint row at y 964, right-aligned at 1824: Back, then the confirm action, in the
 *     launcher's prompts (a 48 px disc in glass-strong with a 1 px line ring, the button's shape). L1 / R1 have no hint: the
 *     launcher's screens draw none for them (home.h bar_hint_verb).
 *   The frame-rate cap's labels need the mode's refresh: home_menu_draw_hz() (the launcher's, set before the
 *   drawing thread starts; 0 not known: 60 Hz's labels). Its panel says what the row does, not the Options menu's
 *   warning (the author, 2026-12-19: the note is the Options foot's only).
 * The bell (sdk/PROPOSAL-notifications.md 6A, step 5; the author, 2026-12-23: the list behind a bell with a counter,
 * not a row; only with the launcher's store, m->nstore not NULL): this menu has no power button, so the bell takes
 * the place the launcher's screens give it, the top right (layout.h UI_BELL_X, UI_STATUS_Y; Ariel's choice): the 48 px
 * disc in glass with the 24 px bell (icons.h ICON_BELL, sampled 4 x 4 a pixel here as the atlas bakes it) in ink;
 * focused (Up from the first row) or its panel open: the disc in the focus colour, the icon in the ground's, the
 * focused row losing its fill and ring; its counter as on the launcher's screens (launcher/notif_panel.h
 * nlp_badge: the unseen count, "9+" past 9, none at 0; an ink pill with the digits in the ground's colour). The panel
 * of the focused bell says what it holds. Cross opens the bell's panel (HM_LIST), laid out by
 * launcher/notif_panel.h exactly as on the launcher's screens (launcher/notif_list_draw.h paints the same layout with
 * GPU quads): the menu's glass-strong with its 1 px line, 22 px corners, the items 14 px, the focused one filled; the
 * rows and the side panel are not drawn under it (the CPU's flat glass would let them show through; Ariel's choice),
 * the head, the rail and the bell stay. The hints: Delete (Square) on a notification and on the opened one, Back, the
 * confirm's verb. It opens at once, as the rest of this menu.
 * Patches (the author, 2026-12-27; launcher/patches.h, DESIGN/screens.md "Patches"): its group's rows are the categories
 * (m->ptv.g: the count and a chevron, each opening the screen), or with one category its patches, from the column's top
 * with no heading (m->ptv.headed false). HM_PATCHES draws m->ptv: the categories in the rail's place, the rows under
 * "Patches", the panel; the strings and places are the ones launcher/patches_draw.h draws.
 * Not drawn yet (said in shell/README.md, step (i)): the status pill, the time played, the
 * panel's picture of the title (the HUD's thread has no title art), the Home hint (no Home glyph
 * in the launcher yet), the glass's blur, and the 260 ms opening (the veil's fade, the columns'
 * 16 px rise): the menu switches at once, as with reduced motion.
 */
#ifndef ARIEL_LAUNCHER_HOME_MENU_DRAW_H
#define ARIEL_LAUNCHER_HOME_MENU_DRAW_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "brand.h"
#include "canvas.h"
#include "home_menu.h"
#include "icons.h"
#include "layout.h"
#include "notif_panel.h"
#include "page_shapes.h"
#include "prompt.h"
#include "rate_cap_text.h"

#define HMD_NAME_X      276     /* .hmenu .hm-name: left 276px, top 46px, max-width 1420px, Headline (t48) */
#define HMD_NAME_Y      46
#define HMD_NAME_W      (UI_BELL_X - UI_GUTTER - HMD_NAME_X)
#define HMD_APART       24      /* .hmenu .srow.apart: margin-top 24px */
#define HMD_Q_PAD_TOP   6       /* .hmenu .hm-q: padding 6px 28px 14px, Title */
#define HMD_Q_PAD_BOT   14
#define HMD_RING_OUT_R  28.0f   /* .srow.focused: radius 18 + outline-offset 6 + outline 4 */
#define HMD_ROW_R       18.0f   /* .srow, .scat: border-radius 18px */
#define HMD_PREV_R      28.0f   /* .sprev: border-radius var(--r-ring) 28px */
#define HMD_VAL_GAP     12      /* .srow .v: gap 12px, a category's count and its chevron */
#define HMD_NOTE_MAX    8
#define HMD_VEIL        0.80f   /* .hmenu .veil */

static const char HMD_ASKS[] = "Asks first";

/* What each row does (the panel's Label text; home.html HM). The words are the player's: "game", where the constants
 * shared with other screens say "title" (the author, 2026-12-29; menu_test: no "title" in what is drawn). HM_ROW_PATCHES:
 * the group's, with the focus on its name in the rail. */
static const char *const hmd_notes[HM_ROWS] = {
	"Back to the game. Some games keep running while this menu is open.",
	"Shows the frame rate and system readings over the game. Kept for every game until the console restarts.",
	"Lower values show more of the game but are harder to read. Kept for every game.",
	"How large the HUD is over the game. Kept for every game.",
	"The corner of the screen the HUD sits in. Kept for every game.",
	"Limits how many frames the game shows each second. A steady lower rate can feel smoother. Kept for this game.",
	"Optional changes tested for this game: more speed, or another picture.",
	"Ends the game. Any progress not saved is lost.",
};
#define HMD_RESUME_HOME "Back to the game where it was. It stayed open behind Home."
/* The question's panel on Keep playing (Close game's is its row's): over the title, over Home */
#define HMD_KEEP        "Back to the game. Closing it would lose any progress not saved."
#define HMD_KEEP_HOME   "The game stays open behind Home. Closing it would lose any progress not saved."
#define HMD_CLOSE       "Close game"
static const char *const hmd_row_names[HM_ROWS] = { "Resume", "Performance HUD", HUDO_LABEL, HUDS_LABEL, HUDP_LABEL,
                                                      RCAP_LABEL, PATCH_LABEL, HMD_CLOSE };
/* The focused bell's panel (Ariel's words) */
#define HMD_BELL_NOTE   "The system's notifications, the newest first, with Do Not Disturb at their head. Select opens " \
	"them: open one, delete it with Square, or all of them from Options. The number counts those not seen yet."

/* The mode's refresh the frame-rate cap's labels come from (Hz; 0: not known, 60 Hz's labels): set by the launcher
 * once it knows its mode, before the HUD's thread draws (a plain value, written before that thread starts). */
static double hmd_mode_hz;
static inline void home_menu_draw_hz(double hz) { hmd_mode_hz = hz; }
static const char *const hmd_answers[HM_ANSWERS] = { "Keep playing", HMD_CLOSE };

static inline struct cv_rgba hmd_tok(struct ui_tok t, float a)
{
	return (struct cv_rgba){ (t.rgb >> 16 & 0xff) / 255.0f, (t.rgb >> 8 & 0xff) / 255.0f, (t.rgb & 0xff) / 255.0f,
	                         a * t.a100 / 100.0f };
}

/* The design grid on the screen: px = ox + v * h / 1080 (the launcher's S() and grid_ox()), h the grid's height
 * (layout.h ui_grid_h); y from the grid's top, the canvas's oy putting it on the screen (ui_grid_oy). */
struct hmd_grid { int ox; unsigned h; };
static inline struct hmd_grid hmd_grid_of(unsigned w, unsigned h)
{
	return (struct hmd_grid){ ui_grid_ox(w, h), ui_grid_h(w, h) };
}
static inline int hmd_s(const struct hmd_grid *g, int v) { return (int)((long)v * (long)g->h / 1080); }
static inline int hmd_x(const struct hmd_grid *g, int v) { return g->ox + hmd_s(g, v); }

/* A rounded rectangle given in the grid: fill, and a 1 px edge inside it when edge is set. */
static inline void hmd_box(struct canvas *c, const struct hmd_grid *g, int x, int y, int w, int h, float r,
                           const struct cv_rgba *fill, const struct cv_rgba *edge)
{
	const int x0 = hmd_x(g, x), y0 = hmd_s(g, y);
	cv_panel(c, x0, y0, (unsigned)(hmd_x(g, x + w) - x0), (unsigned)(hmd_s(g, y + h) - y0),
	         r * (float)g->h / 1080.0f, fill, edge);
}

/* The focus ring around a row at (x, y), w x h (grid): outline PS_SROW_RING_W px, SET_RING_OFF px out. */
static inline void hmd_ring(struct canvas *c, const struct hmd_grid *g, int x, int y, int w, int h,
                            const struct cv_rgba *col)
{
	const int o = SET_RING_OFF + PS_SROW_RING_W;
	const int x0 = hmd_x(g, x - o), y0 = hmd_s(g, y - o), x1 = hmd_x(g, x + w + o), y1 = hmd_s(g, y + h + o);
	const float k = (float)g->h / 1080.0f, rw = PS_SROW_RING_W * k;
	const float ro = HMD_RING_OUT_R * k, W = (float)(x1 - x0), H = (float)(y1 - y0);
	for (int j = y0; j < y1; j++)
		for (int i = x0; i < x1; i++) {
			const float px = (float)(i - x0) + 0.5f, py = (float)(j - y0) + 0.5f;
			const float cov = cv_rrect_cov(px, py, 0, 0, W, H, ro) -
			                  cv_rrect_cov(px, py, rw, rw, W - 2 * rw, H - 2 * rw, ro - rw);
			cv_blend(c, i, j, col, cov);
		}
}

/* s cut to max_w px in a style, ending in "..." when cut (launcher/home.h fit_text). */
static inline void hmd_fit(const struct ui_font *f, unsigned st, const char *s, int max_w, char *out, size_t n)
{
	snprintf(out, n, "%s", s);
	if (cv_tw(f, st, out) <= max_w)
		return;
	size_t k = strlen(out);
	while (k > 0) {
		do
			k--;
		while (k > 0 && ((unsigned char)out[k] & 0xc0) == 0x80);
		char t[256];
		snprintf(t, sizeof t, "%.*s...", (int)k, out);
		if (cv_tw(f, st, t) <= max_w || !k) {
			snprintf(out, n, "%.*s", (int)n - 1, t);
			return;
		}
	}
}

/* "Close <name>?" of at most max_w px: only the name is cut, so it always ends in "?". */
static inline void hmd_question(const struct ui_font *f, const char *name, int max_w, char *out, size_t n)
{
	char s[256];
	hmd_fit(f, UI_TITLE, name, max_w - cv_tw(f, UI_TITLE, "Close ") - cv_tw(f, UI_TITLE, "?"), s, sizeof s);
	snprintf(out, n, "Close %s?", s);
}

/* s broken into lines of at most max_w px at spaces (launcher/home.h notice_wrap's rule). */
static inline unsigned hmd_wrap(const struct ui_font *f, unsigned st, const char *s, int max_w, char out[][200],
                                unsigned max_lines)
{
	unsigned n = 0;
	while (*s && n < max_lines) {
		size_t best = 0, i = 0;
		for (;;) {
			while (s[i] && s[i] != ' ')
				i++;
			char t[200];
			snprintf(t, sizeof t, "%.*s", (int)i, s);
			if (best && cv_tw(f, st, t) > max_w)
				break;
			best = i;
			if (!s[i])
				break;
			i++;
		}
		snprintf(out[n++], 200, "%.*s", (int)best, s);
		s += best;
		while (*s == ' ')
			s++;
	}
	return n;
}

/* The wordmark at (BRAND_BOX_X, BRAND_BOX_Y): the strokes in ink, the dot in the focus colour, baked
 * at the screen's height on each drawing (launcher/brand.h: the strokes' region over the dot's; no
 * cache, so the two callers, the HUD's thread and the launcher's loop, share no state). */
static inline void hmd_brand(struct canvas *c, const struct hmd_grid *g, const struct cv_rgba *ink,
                             const struct cv_rgba *dot)
{
	const unsigned bw = brand_w(g->h), bh = brand_h(g->h);
	uint8_t *bake = calloc((size_t)bw * (2 * bh + 1), 4);
	if (!bake || brand_bake(bake, bw, 0, 0, g->h, BRAND_STROKE / 2)) {
		free(bake);
		return;
	}
	const int x0 = hmd_x(g, BRAND_BOX_X), y0 = hmd_s(g, BRAND_BOX_Y);
	for (unsigned r = 0; r < 2; r++)
		for (unsigned y = 0; y < bh; y++)
			for (unsigned x = 0; x < bw; x++) {
				const uint8_t a = bake[((size_t)(r * (bh + 1) + y) * bw + x) * 4 + 3];
				if (a)
					cv_blend(c, x0 + (int)x, y0 + (int)y, r ? dot : ink, a / 255.0f);
			}
	free(bake);
}

/* A row at grid y: label left, value right (NULL: none); on: the focus fill and ring, else the glass with the 1 px line
 * edge. A list draws its focused row last: the ring's outer 2 px lie on the next row. */
static inline void hmd_row(struct canvas *c, const struct hmd_grid *g, int y, const char *label, const char *value,
                           bool on, const struct cv_rgba *glass, const struct cv_rgba *line,
                           const struct cv_rgba *focus, const struct cv_rgba *ink, const struct cv_rgba *dim, const struct cv_rgba *ground)
{
	const struct ui_font *f = c->font;
	const int row_h = 2 * SET_ROW_PAD_Y + (int)ui_styles[UI_BODY].line;
	hmd_box(c, g, SET_ROWS_X, y, SET_ROW_W, row_h, HMD_ROW_R, on ? focus : glass, on ? NULL : line);
	if (on)
		hmd_ring(c, g, SET_ROWS_X, y, SET_ROW_W, row_h, focus);
	const int base = hmd_s(g, ui_baseline(f, UI_BODY, y + SET_ROW_PAD_Y));
	cv_text(c, UI_BODY, hmd_x(g, SET_ROWS_X + SET_ROW_PAD_X), base, label, on ? ground : ink);
	if (value && *value) {
		char v[200];
		hmd_fit(f, UI_BODY, value,
		        hmd_s(g, SET_ROW_W - 2 * SET_ROW_PAD_X - SET_ROW_VGAP) - cv_tw(f, UI_BODY, label), v, sizeof v);
		cv_text(c, UI_BODY, hmd_x(g, SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X) - cv_tw(f, UI_BODY, v), base, v,
		        on ? ground : dim);
	}
}

/* Row i's grid top in this menu: its place among its group's rows that exist (a row that does not exist takes no place). */
static inline int hmd_row_top(const struct home_menu *m, unsigned i)
{
	unsigned k = 0;
	for (unsigned r = 0; r < i; r++)
		k += HM_GROUP_OF(r) == HM_GROUP_OF(i) && hm_row_on(m, r);
	const int row_h = 2 * SET_ROW_PAD_Y + (int)ui_styles[UI_BODY].line;
	return SET_ROWS_Y + (int)k * (row_h + SET_GAP) + (i == HM_ROW_CLOSE ? HMD_APART : 0);
}

/* Row i's value (NULL: none): the HUD's level, opacity, size and corner, the frame-rate cap, Close game's "Asks
 * first". buf holds the formatted ones. */
static inline const char *hmd_row_value(const struct home_menu *m, unsigned i, char *buf, size_t n)
{
	switch (i) {
	case HM_ROW_HUD:
		return hm_hud_names[m->hud < HM_HUD_LEVELS ? m->hud : 0];
	case HM_ROW_HUD_OPACITY:
		hudo_text(m->opacity, buf, n);
		return buf;
	case HM_ROW_HUD_SIZE:
		hudset_text(HUDSET_SIZE, m->size, buf, n);
		return buf;
	case HM_ROW_HUD_POSITION:
		hudset_text(HUDSET_POSITION, m->corner, buf, n);
		return buf;
	case HM_ROW_RATE_CAP:
		rcap_text(m->rate_cap, hmd_mode_hz, buf, n);
		return buf;
	case HM_ROW_CLOSE:
		return HMD_ASKS;
	default:
		return NULL;
	}
}

/* The question's tops (grid): its line, then the answers. */
static inline int hmd_q_top(void) { return SET_ROWS_Y + HMD_Q_PAD_TOP; }
static inline int hmd_answer_y(unsigned i)
{
	const int row_h = 2 * SET_ROW_PAD_Y + (int)ui_styles[UI_BODY].line;
	const int q_h = HMD_Q_PAD_TOP + (int)ui_styles[UI_TITLE].line + HMD_Q_PAD_BOT;
	return SET_ROWS_Y + q_h + SET_GAP + (int)i * (row_h + SET_GAP);
}

/* The hint row (launcher/home.h hint_row and hint_draw): right-aligned at the right margin, each
 * prompt a 48 px disc (glass-strong) with its 1 px ring (line), the button's shape centred in it,
 * the verb 14 px after; 40 px between hints. */
struct hmd_hint { enum prompt_act act; const char *verb; };

/* The row's grid x of each prompt's box and verb, laid out from the right margin leftwards. */
static inline void hmd_hint_row(const struct ui_font *f, const struct hmd_hint *hs, unsigned n, int *box_x, int *verb_x)
{
	int x = UI_GRID_W - UI_EDGE;
	for (unsigned i = n; i-- > 0;) {
		verb_x[i] = x - cv_tw(f, UI_LABEL, hs[i].verb);
		box_x[i] = verb_x[i] - PROMPT_GAP - UI_PAD_PROMPT;
		x = box_x[i] - PROMPT_HINT_GAP;
	}
}

/* The menu's two hints for a state: Back, then the confirm action (home.html hmLayout: #hm-back, #hm-hint). The
 * notification list's up to three (hmd_list_hints: Delete first). */
enum { HMD_NHINTS = 2, HMD_HINTS_MAX = 3 };
static inline void hmd_hint_verbs(const struct home_menu *m, struct hmd_hint hs[HMD_NHINTS])
{
	const bool home = m->where == HM_OVER_HOME;
	hs[0] = (struct hmd_hint){ PROMPT_BACK, "Back" };
	hs[1] = (struct hmd_hint){ PROMPT_OK, "Select" };
	if (m->view == HM_ASK) {
		hs[1].verb = m->answer == HM_ANS_KEEP ? "Keep playing" : HMD_CLOSE;
		return;
	}
	const unsigned fr = m->focus < HM_ROWS ? m->focus : 0;
	if (home || m->bell || m->rail || m->group == HM_GROUP_GAME)
		hs[0].verb = home ? "Back" : "Back to game";
	if (m->bell || m->rail) {
		hs[1].verb = "Select";
		return;
	}
	hs[1].verb = fr == HM_ROW_RESUME ? "Resume" : fr == HM_ROW_HUD || fr == HM_ROW_HUD_OPACITY || fr == HM_ROW_HUD_SIZE ||
	            fr == HM_ROW_HUD_POSITION || fr == HM_ROW_RATE_CAP || (fr == HM_ROW_PATCHES && !m->ptv.many) ? "Change" : "Select";
}

/* The notification list's hints (HM_LIST; launcher/notif_list_draw.h nld_hints has the same): Delete (Square) on a
 * notification, Back, the confirm's verb. Their count. */
static inline unsigned hmd_list_hints(const struct nl_view *v, struct hmd_hint hs[HMD_HINTS_MAX])
{
	unsigned n = 0;
	const bool on_one = v->at == NL_LIST && v->sel > 0, open = v->at == NL_OPEN;
	if (on_one || open)
		hs[n++] = (struct hmd_hint){ PROMPT_DEL, "Delete" };
	hs[n++] = (struct hmd_hint){ PROMPT_BACK, "Back" };
	if (v->at == NL_LIST)
		hs[n++] = (struct hmd_hint){ PROMPT_OK, v->sel ? "Open" : "Change" };
	else if (v->at == NL_MENU)
		hs[n++] = (struct hmd_hint){ PROMPT_OK, "Select" };
	else if (v->at == NL_ASK)
		hs[n++] = (struct hmd_hint){ PROMPT_OK, v->asel ? NL_DEL_ANSWER : NL_KEEP };
	return n;
}

/* A button's shape (launcher/prompt.h: the atlas's geometry and samples) in the size px box at grid (bx, by). */
static inline void hmd_shape(struct canvas *c, const struct hmd_grid *g, enum prompt_shape shape, int bx, int by, int size,
                             const struct cv_rgba *col)
{
	const int x0 = hmd_x(g, bx), y0 = hmd_s(g, by);
	const double k = (double)size * g->h / 1080.0 / PROMPT_VIEW;
	const int side = (int)ceil(k * PROMPT_VIEW);
	for (int y = 0; y < side; y++)
		for (int x = 0; x < side; x++)
			cv_blend(c, x0 + x, y0 + y, col, prompt_shape_cover(shape, x, y, k) / 16.0f);
}

static inline void hmd_hints(struct canvas *c, const struct hmd_grid *g, const struct hmd_hint *hs, unsigned n,
                             const struct ui_theme *th)
{
	const struct ui_font *f = c->font;
	const struct cv_rgba disc = hmd_tok(th->glass_strong, 1.0f), line = hmd_tok(th->line, 1.0f),
	                     ink = hmd_tok(th->ink, 1.0f);
	const int base = hmd_s(g, ui_baseline(f, UI_LABEL, ui_centre_top(UI_LABEL, UI_HINT_Y, UI_PAD_PROMPT)));
	int box_x[HMD_HINTS_MAX], verb_x[HMD_HINTS_MAX];
	n = n < HMD_HINTS_MAX ? n : HMD_HINTS_MAX;
	hmd_hint_row(f, hs, n, box_x, verb_x);
	for (unsigned i = 0; i < n; i++) {
		hmd_box(c, g, box_x[i], UI_HINT_Y, UI_PAD_PROMPT, UI_PAD_PROMPT, UI_PAD_PROMPT / 2.0f, &disc, &line);
		hmd_shape(c, g, prompt_shapes[hs[i].act], box_x[i] + PROMPT_SHAPE_AT, UI_HINT_Y + PROMPT_SHAPE_AT, PROMPT_VIEW, &ink);
		cv_text(c, UI_LABEL, hmd_x(g, verb_x[i]), base, hs[i].verb, &ink);
	}
}

/* The panel: a heading, what it does. */
static inline void hmd_panel(struct canvas *c, const struct hmd_grid *g, const char *head, const char *note,
                             const struct ui_theme *th)
{
	const struct ui_font *f = c->font;
	const struct cv_rgba glass = hmd_tok(th->glass, 1.0f), line = hmd_tok(th->line, 1.0f),
	                     ink = hmd_tok(th->ink, 1.0f), dim = hmd_tok(th->dim, 1.0f);
	hmd_box(c, g, SET_PREV_X, SET_PREV_Y, SET_PREV_W, SET_PREV_H, HMD_PREV_R, &glass, &line);
	const int text_x = SET_PREV_X + SET_PREV_BORDER + SET_PREV_PAD, title_top = SET_PREV_Y + SET_PREV_BORDER + SET_PREV_PAD;
	cv_text(c, UI_TITLE, hmd_x(g, text_x), hmd_s(g, ui_baseline(f, UI_TITLE, title_top)), head, &ink);
	char lines[HMD_NOTE_MAX][200];
	const int note_top = title_top + (int)ui_styles[UI_TITLE].line + SET_NOTE_GAP;
	const unsigned n = hmd_wrap(f, UI_LABEL, note, hmd_s(g, SET_PREV_W - 2 * (SET_PREV_BORDER + SET_PREV_PAD)), lines,
	                            HMD_NOTE_MAX);
	for (unsigned k = 0; k < n; k++)
		cv_text(c, UI_LABEL, hmd_x(g, text_x),
		        hmd_s(g, ui_baseline(f, UI_LABEL, note_top + (int)k * (int)ui_styles[UI_LABEL].line)), lines[k], &dim);
}

/* A shape of launcher/page_shapes.h in the px square box at screen (x, y), 4 x 4 samples a pixel as the atlas bakes it */
static inline void hmd_ps(struct canvas *c, const struct hmd_grid *g, unsigned k, int x, int y, const struct cv_rgba *col)
{
	const int px = (int)ps_h_px(k, g->h);
	const double u = 1080.0 / g->h / 4.0;
	for (int j = 0; j < px; j++)
		for (int i = 0; i < px; i++) {
			unsigned in = 0;
			for (int q = 0; q < 16; q++)
				in += ps_inside(k, 0, (4 * i + q % 4 + 0.5) * u, (4 * j + q / 4 + 0.5) * u) != 0;
			if (in)
				cv_blend(c, x + i, y + j, col, (float)in / 16.0f);
		}
}

/* ---- the title's Patches (HM_PATCHES; launcher/patches.h) ---- */

/* A list's box (grid x, w; PTG_BOX_Y, PTG_BOX_H) as it is before the list is drawn; then the list kept to the box and
 * faded where rows are hidden: each pixel between what was there and what was drawn. NULL (no memory): not clipped. */
static inline uint32_t *hmd_list_keep(const struct canvas *c, const struct hmd_grid *g, int x, int w)
{
	const int x0 = hmd_x(g, x), n = hmd_x(g, x + w) - x0;
	uint32_t *k = c->px8 ? malloc((size_t)n * g->h * sizeof *k) : NULL;
	for (unsigned j = 0; k && j < g->h; j++)
		for (int i = 0; i < n; i++) {
			const int px = x0 + i + c->ox, py = (int)j + c->oy;
			k[(size_t)j * (unsigned)n + (unsigned)i] =
				px >= 0 && py >= 0 && px < (int)c->w && py < (int)c->h ? c->px8[(size_t)py * c->pitch8 + (unsigned)px] : 0;
		}
	return k;
}
static inline void hmd_list_fade(struct canvas *c, const struct hmd_grid *g, int x, int w, uint32_t *k, bool less, bool more)
{
	if (!k)
		return;
	const int x0 = hmd_x(g, x), n = hmd_x(g, x + w) - x0, b0 = hmd_s(g, PTG_BOX_Y), b1 = hmd_s(g, PTG_BOX_Y + PTG_BOX_H);
	const float ft = (float)hmd_s(g, PTG_BOX_H * PTG_FADE_TOP_PC / 100), fb = (float)hmd_s(g, PTG_BOX_H * PTG_FADE_BOT_PC / 100);
	for (int j = 0; j < (int)g->h; j++) {
		float a = j < b0 || j >= b1 ? 0.0f : 1.0f;
		if (a > 0 && less && (float)(j - b0) + 0.5f < ft)
			a = ((float)(j - b0) + 0.5f) / ft;
		if (a > 0 && more && (float)(b1 - j) - 0.5f < fb)
			a = fminf(a, ((float)(b1 - j) - 0.5f) / fb);
		if (a >= 1.0f)
			continue;
		for (int i = 0; i < n; i++) {
			const int px = x0 + i + c->ox, py = j + c->oy;
			if (px < 0 || py < 0 || px >= (int)c->w || py >= (int)c->h)
				continue;
			uint32_t *d = &c->px8[(size_t)py * c->pitch8 + (unsigned)px], o = 0;
			const uint32_t was = k[(size_t)j * (unsigned)n + (unsigned)i];
			for (unsigned s = 0; s < 32; s += 8)
				o |= (uint32_t)((float)(was >> s & 0xff) * (1.0f - a) + (float)(*d >> s & 0xff) * a + 0.5f) << s;
			*d = o;
		}
	}
	free(k);
}

/* The panel of what is focused in v: a patch, or a category. */
static inline void hmd_pt_panel(struct canvas *c, const struct hmd_grid *g, const struct patch_view *v, const struct ui_theme *th)
{
	const struct ui_font *f = c->font;
	const struct cv_rgba glass = hmd_tok(th->glass, 1.0f), line = hmd_tok(th->line, 1.0f), ink = hmd_tok(th->ink, 1.0f),
	                     dim = hmd_tok(th->dim, 1.0f);
	hmd_box(c, g, SET_PREV_X, SET_PREV_Y, SET_PREV_W, SET_PREV_H, HMD_PREV_R, &glass, &line);
	const int tx = hmd_x(g, pt_text_x()), right = hmd_x(g, pt_text_x() + pt_text_w()), lh = (int)ui_styles[UI_LABEL].line;
	const int one = hmd_s(g, 1) ? hmd_s(g, 1) : 1;
	for (unsigned k = 0; k < v->nhead; k++)
		cv_text(c, UI_TITLE, tx, hmd_s(g, ui_baseline(f, UI_TITLE, SET_PREV_Y + SET_PREV_BORDER + SET_PREV_PAD +
		        (int)k * (int)ui_styles[UI_TITLE].line)), v->head[k], &ink);
	for (unsigned k = 0; k < v->nnote; k++)
		cv_text(c, UI_LABEL, tx, hmd_s(g, ui_baseline(f, UI_LABEL, v->note_y + (int)k * lh)), v->note[k], &dim);
	if (v->last) {
		const int w = hmd_s(g, PTG_NOTE_BAR_W) ? hmd_s(g, PTG_NOTE_BAR_W) : 1;
		cv_fill(c, right - w, hmd_s(g, v->bar_y), w, hmd_s(g, v->bar_h), &line);
		cv_fill(c, right - w, hmd_s(g, v->bar_y + v->bar_at), w, hmd_s(g, v->bar_len), &dim);
	}
	if (v->rule_y)
		cv_fill(c, tx, hmd_s(g, v->rule_y), right - tx, one, &line);
	for (unsigned k = 0; k < v->nfact; k++) {
		const int base = hmd_s(g, ui_baseline(f, UI_LABEL, v->fact_y + (int)k * (lh + PTG_FACT_GAP)));
		cv_text(c, UI_LABEL, tx, base, v->fact[k].key, &dim);
		cv_text(c, UI_LABEL, right - cv_tw(f, UI_LABEL, v->fact[k].val), base, v->fact[k].val, &ink);
	}
	for (unsigned k = 0; k < v->nsay; k++)
		cv_text(c, UI_LABEL, tx, hmd_s(g, ui_baseline(f, UI_LABEL, v->say_y + (int)k * lh)), v->say[k], &ink);
}

/* HM_PATCHES, or the menu's group with one category (its patches the rows). off: the menu's focus is in its rail or on
 * its bell, so no row is focused, the panel and the hints the caller's; rail: it is in the rail. */
static inline void hmd_patches(struct canvas *c, const struct hmd_grid *g, const struct patch_view *v, const struct ui_theme *th,
                               bool off, bool rail)
{
	const struct ui_font *f = c->font;
	const struct cv_rgba rest = hmd_tok(th->glass, v->rail || rail ? SET_UNFOCUSED / 100.0f : 1.0f),
	                     line = hmd_tok(th->line, 1.0f), ink = hmd_tok(th->ink, 1.0f), dim = hmd_tok(th->dim, 1.0f),
	                     ground = hmd_tok(th->ground, 1.0f), focus = hmd_tok(th->has_focus ? th->focus : th->ink, 1.0f);
	const int bx = SET_RAIL_X - PTG_BOX_PAD, bw = SET_RAIL_W + 2 * PTG_BOX_PAD;
	if (v->many) {
		uint32_t *k0 = hmd_list_keep(c, g, bx, bw);
		for (unsigned k = 0; k < v->nc; k++) {
			const int y = pt_cat_y(v, k), base = hmd_s(g, ui_baseline(f, UI_BODY, y + SET_CAT_PAD_Y));
			const bool cur = v->c[k].cur, on = cur && v->rail;
			const struct cv_rgba *col = on ? &ground : cur ? &ink : &dim;
			if (cur)
				hmd_box(c, g, SET_RAIL_X, y, SET_RAIL_W, pt_cat_h(), HMD_ROW_R, on ? &focus : &line, NULL);
			cv_text(c, UI_BODY, hmd_x(g, SET_RAIL_X + SET_CAT_PAD_X), base, v->c[k].name, col);
			cv_text(c, UI_BODY, hmd_x(g, SET_RAIL_X + SET_RAIL_W - SET_CAT_PAD_X) - cv_tw(f, UI_BODY, v->c[k].num), base,
			        v->c[k].num, col);
		}
		hmd_list_fade(c, g, bx, bw, k0, v->cless, v->cmore);
	}
	const int rx = SET_ROWS_X - PTG_BOX_PAD, rw = SET_ROW_W + 2 * PTG_BOX_PAD;
	uint32_t *k1 = hmd_list_keep(c, g, rx, rw);
	if (v->headed)
		cv_text(c, UI_TITLE, hmd_x(g, SET_ROWS_X + SET_ROW_PAD_X),
		        hmd_s(g, ui_baseline(f, UI_TITLE, SET_ROWS_Y + PTG_HEAD_PAD - v->scroll)), PATCH_LABEL, &ink);
	for (unsigned k = 0; k < 2 * v->nr; k++) {      /* twice: the focused one last */
		const unsigned i = k % v->nr;
		const bool on = v->r[i].on && !off;
		if (on == (k >= v->nr))
			hmd_row(c, g, pt_row_y(v, i), v->r[i].name, v->r[i].val, on, &rest, &line, &focus, &ink, &dim, &ground);
	}
	hmd_list_fade(c, g, rx, rw, k1, v->less, v->more);
	if (off)
		return;
	hmd_pt_panel(c, g, v, th);
	struct hmd_hint hs[HMD_NHINTS] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, patches_verb(v) } };
	hmd_hints(c, g, hs, HMD_NHINTS, th);
	if (v->last) {                  /* the right stick, left of the row */
		const struct cv_rgba strong = hmd_tok(th->glass_strong, 1.0f);
		int hx[HMD_NHINTS], vx[HMD_NHINTS], px, sx, mx, ax, ay, aw;
		hmd_hint_row(f, hs, HMD_NHINTS, hx, vx);
		patches_more_lay(f, g->h, hmd_x(g, hx[0]), PROMPT_HINT_GAP, PROMPT_GAP, &px, &sx, &mx);
		const int ky = hmd_s(g, UI_HINT_Y);
		const unsigned kd = (unsigned)hmd_s(g, UI_PAD_PROMPT);
		const int base = hmd_s(g, ui_baseline(f, UI_LABEL, ui_centre_top(UI_LABEL, UI_HINT_Y, UI_PAD_PROMPT)));
		cv_panel(c, px, ky, kd, kd, (float)kd / 2.0f, &strong, &line);
		for (unsigned k = 0; patches_more_arrow(g->h, k, &ax, &ay, &aw); k++)
			cv_fill(c, px + ax, ky + ay, aw, 1, &ink);
		cv_text(c, UI_LABEL, sx, base, "R", &ink);
		cv_text(c, UI_LABEL, mx, base, PATCH_MORE, &ink);
	}
}

/* The categories as the rows of the menu's Patches group (v->g); off, rail as hmd_patches. */
static inline void hmd_pt_cats(struct canvas *c, const struct hmd_grid *g, const struct patch_view *v, const struct ui_theme *th,
                               bool off, bool rail)
{
	const struct cv_rgba glass = hmd_tok(th->glass, rail ? SET_UNFOCUSED / 100.0f : 1.0f), ink = hmd_tok(th->ink, 1.0f),
	                     dim = hmd_tok(th->dim, 1.0f), ground = hmd_tok(th->ground, 1.0f),
	                     line = hmd_tok(th->line, 1.0f), focus = hmd_tok(th->has_focus ? th->focus : th->ink, 1.0f);
	const int rx = SET_ROWS_X - PTG_BOX_PAD, rw = SET_ROW_W + 2 * PTG_BOX_PAD, chev = PS_CHEV_R_PX + HMD_VAL_GAP;
	const int right = hmd_x(g, SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X);
	uint32_t *k0 = hmd_list_keep(c, g, rx, rw);
	for (unsigned i = 0; i < 2 * v->ng; i++) {      /* twice: the focused one last */
		const unsigned k = i % v->ng;
		const int y = pt_grow_y(v, k), base = hmd_s(g, ui_baseline(c->font, UI_BODY, y + SET_ROW_PAD_Y));
		const bool on = v->g[k].cur && !off;
		if (on != (i >= v->ng))
			continue;
		char num[16], name[256];
		snprintf(num, sizeof num, "%u", v->g[k].n);
		const int nx = right - hmd_s(g, chev) - cv_tw(c->font, UI_BODY, num);
		hmd_fit(c->font, UI_BODY, v->g[k].name, nx - hmd_x(g, SET_ROWS_X + SET_ROW_PAD_X) - hmd_s(g, SET_ROW_VGAP), name,
		        sizeof name);
		hmd_row(c, g, y, name, NULL, on, &glass, &line, &focus, &ink, &dim, &ground);
		cv_text(c, UI_BODY, nx, base, num, on ? &ground : &dim);
		hmd_ps(c, g, PS_CHEV_R, right - hmd_s(g, PS_CHEV_R_PX), hmd_s(g, y + (pt_row_h() - PS_CHEV_R_PX) / 2),
		       on ? &ground : &dim);
	}
	hmd_list_fade(c, g, rx, rw, k0, v->gless, v->gmore);
}

/* ---- the bell and its panel (HM_LIST; launcher/notif_panel.h) ---- */

/* The bell's icon (icons.h ICON_BELL) px square at screen (x, y), 4 x 4 samples a pixel (the atlas's), in col */
static inline void hmd_icon(struct canvas *c, unsigned k, int x, int y, unsigned px, const struct cv_rgba *col)
{
	enum { N = 4 };
	for (unsigned j = 0; j < px; j++)
		for (unsigned i = 0; i < px; i++) {
			unsigned in = 0;
			for (unsigned q = 0; q < N; q++)
				for (unsigned p = 0; p < N; p++)
					in += (unsigned)icon_inside(k, (i + (2 * p + 1) / (2.0 * N)) * ICON_VIEW / px,
					                            (j + (2 * q + 1) / (2.0 * N)) * ICON_VIEW / px);
			if (in)
				cv_blend(c, x + (int)i, y + (int)j, col, (float)((255u * in + N * N / 2) / (N * N)) / 255.0f);
		}
}

/* The bell (on: focused or its panel open) and its counter (unseen: the view's) */
static inline void hmd_bell(struct canvas *c, const struct hmd_grid *g, bool on, unsigned unseen,
                            const struct ui_theme *th)
{
	const struct ui_font *f = c->font;
	const struct cv_rgba glass = hmd_tok(th->glass, 1.0f), ink = hmd_tok(th->ink, 1.0f),
	                     ground = hmd_tok(th->ground, 1.0f), focus = hmd_tok(th->has_focus ? th->focus : th->ink, 1.0f);
	hmd_box(c, g, UI_BELL_X, UI_STATUS_Y, UI_PWR_D, UI_PWR_D, UI_PWR_D / 2.0f, on ? &focus : &glass, NULL);
	const int ix = UI_BELL_X + (UI_PWR_D - UI_PWR_ICON) / 2, iy = UI_STATUS_Y + (UI_PWR_D - UI_PWR_ICON) / 2;
	hmd_icon(c, ICON_BELL, hmd_x(g, ix), hmd_s(g, iy), icon_px(g->h), on ? &ground : &ink);
	char t[16];
	nlp_badge_text(unseen, t, sizeof t);
	int bx, bw;
	nlp_badge(f, unseen, g->h, &bx, &bw);
	if (!bw)
		return;
	int by, bh;
	nlp_badge_rows(g->h, &by, &bh);
	cv_panel(c, g->ox + bx, by, (unsigned)bw, (unsigned)bh, (float)bh / 2.0f, &ink, NULL);
	int pen, base;
	nlp_badge_pen(f, t, g->ox + bx, bw, by, bh, &pen, &base);
	cv_text(c, UI_LABEL, pen, base, t, &ground);
}

/* The bell's panel for view v (launcher/notif_panel.h nlp_layout, as launcher/notif_list_draw.h nlp_scene paints it) */
static inline void hmd_nlp(struct canvas *c, const struct hmd_grid *g, const struct nl_view *v, const struct ui_theme *th)
{
	const struct ui_font *f = c->font;
	const struct cv_rgba strong = hmd_tok(th->glass_strong, 1.0f), line = hmd_tok(th->line, 1.0f),
	                     ink = hmd_tok(th->ink, 1.0f), dim = hmd_tok(th->dim, 1.0f), ground = hmd_tok(th->ground, 1.0f),
	                     focus = hmd_tok(th->has_focus ? th->focus : th->ink, 1.0f);
	static struct nlp_lay l;        /* the HUD thread's only caller: one at a time */
	nlp_layout(f, v, g->h, &l);
	hmd_box(c, g, l.x, l.y, l.w, l.h, PS_MENU_D / 2.0f, &strong, &line);
	const int px = UI_PMENU_IT_PAD_X, tx = hmd_x(g, l.it_x + px);
	for (unsigned k = 0; k < l.nq; k++)
		cv_text(c, UI_LABEL, tx, hmd_s(g, ui_baseline(f, UI_LABEL, l.q_y + (int)k * (int)ui_styles[UI_LABEL].line)), l.q[k],
		        &dim);
	if (l.open) {
		cv_text(c, UI_BODY, tx, hmd_s(g, ui_baseline(f, UI_BODY, l.head_y)), l.head, &ink);
		cv_text(c, UI_LABEL, tx, hmd_s(g, ui_baseline(f, UI_LABEL, l.facts_y)), l.facts, &dim);
		for (unsigned k = 0; k < l.nmsg; k++)
			cv_text(c, UI_BODY, tx, hmd_s(g, ui_baseline(f, UI_BODY, l.msg_y + (int)k * (int)ui_styles[UI_BODY].line)),
			        l.msg[k], &ink);
	}
	const int right = hmd_x(g, l.it_x + l.it_w - px);
	for (unsigned k = 0; k < l.nit; k++) {
		const struct nlp_item *it = &l.it[k];
		const int iy = l.it_y[k], base = hmd_s(g, ui_baseline(f, UI_BODY, iy + UI_PMENU_IT_PAD_Y));
		if (it->on)
			hmd_box(c, g, l.it_x, iy, l.it_w, l.it_h, PS_MENU_IT_D / 2.0f, &focus, NULL);
		const struct cv_rgba *tc = it->on ? &ground : it->dim ? &dim : &ink, *vc = it->on ? &ground : &dim;
		if (it->note) {
			if (it->dot)
				hmd_box(c, g, l.it_x + px, iy + (l.it_h - NLP_DOT_D) / 2, NLP_DOT_D, NLP_DOT_D, NLP_DOT_D / 2.0f,
				        it->on ? &ground : &ink, NULL);
			cv_text(c, UI_BODY, hmd_x(g, l.it_x + px + NLP_DOT_D + NLP_MARK_GAP), base, it->text, tc);
			cv_text(c, UI_BODY, right - cv_tw(f, UI_BODY, it->src), base, it->src, vc);
		} else {
			cv_text(c, UI_BODY, tx, base, it->text, tc);
			if (it->value[0])
				cv_text(c, UI_BODY, right - cv_tw(f, UI_BODY, it->value), base, it->value, vc);
		}
	}
	for (unsigned k = 0; k < l.nfoot; k++)
		cv_text(c, UI_LABEL, tx, hmd_s(g, ui_baseline(f, UI_LABEL, l.foot_y + (int)k * (int)ui_styles[UI_LABEL].line)),
		        l.foot[k], &dim);
}

static inline uint64_t home_menu_draw(struct canvas *c, const struct home_menu *m, const struct ui_theme *th,
                                      uint64_t now)
{
	(void)now;
	if (m->view == HM_CLOSED)
		return 0;
	const struct ui_font *f = c->font;
	const struct hmd_grid g = hmd_grid_of(c->w, c->h);
	const struct cv_rgba veil = hmd_tok(th->deep, HMD_VEIL), ink = hmd_tok(th->ink, 1.0f), dim = hmd_tok(th->dim, 1.0f),
	                     glass = hmd_tok(th->glass, 1.0f), line = hmd_tok(th->line, 1.0f),
	                     ground = hmd_tok(th->ground, 1.0f),
	                     focus = hmd_tok(th->has_focus ? th->focus : th->ink, 1.0f);
	const bool home = m->where == HM_OVER_HOME;
	cv_fill(c, 0, 0, (int)c->w, (int)c->h, &veil);
	const int oy0 = c->oy;
	c->oy = oy0 + ui_grid_oy(c->w, c->h);   /* the rest in the grid, at its place on the screen (layout.h) */

	/* the head: the wordmark, the title's name beside it */
	hmd_brand(c, &g, &ink, &focus);
	char s[256];
	hmd_fit(f, UI_HEADLINE, m->title, hmd_s(&g, HMD_NAME_W), s, sizeof s);
	cv_text(c, UI_HEADLINE, hmd_x(&g, HMD_NAME_X), hmd_s(&g, ui_baseline(f, UI_HEADLINE, HMD_NAME_Y)), s, &ink);

	/* the rail: the groups that exist (on the Patches' screen its categories take their place) */
	const int cat_h = 2 * SET_CAT_PAD_Y + (int)ui_styles[UI_BODY].line;
	for (unsigned k = 0, y = SET_RAIL_Y; m->view != HM_PATCHES && k < HM_GROUPS; k++) {
		if (!hm_group_on(m, k))
			continue;
		const bool cur = k == m->group, on = cur && m->rail && !m->bell && m->view == HM_MENU;
		if (cur)
			hmd_box(c, &g, SET_RAIL_X, (int)y, SET_RAIL_W, cat_h, HMD_ROW_R, on ? &focus : &line, NULL);
		cv_text(c, UI_BODY, hmd_x(&g, SET_RAIL_X + SET_CAT_PAD_X), hmd_s(&g, ui_baseline(f, UI_BODY, (int)y + SET_CAT_PAD_Y)),
		        hm_group_names[k], on ? &ground : cur ? &ink : &dim);
		y += (unsigned)(cat_h + SET_GAP);
	}

	/* the bell (with the launcher's store), the panel it opens */
	const bool bell = m->nstore != NULL;
	if (bell)
		hmd_bell(c, &g, m->bell || m->view == HM_LIST, m->nlv.unseen, th);
	if (m->view == HM_LIST) {
		hmd_nlp(c, &g, &m->nlv, th);
		struct hmd_hint hs[HMD_HINTS_MAX];
		hmd_hints(c, &g, hs, hmd_list_hints(&m->nlv, hs), th);
		c->oy = oy0;
		return 0;
	}
	const bool menu = m->view == HM_MENU, on_bell = menu && bell && m->bell, on_rail = menu && m->rail && !on_bell;
	const bool rows_on = !on_bell && !on_rail;      /* the focus is in the rows */
	const bool pt = m->view == HM_PATCHES || (menu && m->group == HM_GROUP_PATCHES);
	if (pt && (m->view == HM_PATCHES || !m->ptv.many)) {
		hmd_patches(c, &g, &m->ptv, th, !rows_on, on_rail);
		if (rows_on) {                  /* its panel and hints drawn too */
			c->oy = oy0;
			return 0;
		}
	} else if (pt)
		hmd_pt_cats(c, &g, &m->ptv, th, !rows_on, on_rail);
	else if (m->view == HM_ASK) {
		char q[288];
		hmd_question(f, m->title, hmd_s(&g, SET_ROW_W - 2 * SET_ROW_PAD_X), q, sizeof q);
		cv_text(c, UI_TITLE, hmd_x(&g, SET_ROWS_X + SET_ROW_PAD_X), hmd_s(&g, ui_baseline(f, UI_TITLE, hmd_q_top())), q,
		        &ink);
		for (unsigned k = 0; k < 2 * HM_ANSWERS; k++) { /* twice: the focused one last */
			const unsigned i = k % HM_ANSWERS;
			if ((i == m->answer) == (k >= HM_ANSWERS))
				hmd_row(c, &g, hmd_answer_y(i), hmd_answers[i], NULL, i == m->answer, &glass, &line, &focus, &ink, &dim,
				        &ground);
		}
	} else {
		const struct cv_rgba rest = hmd_tok(th->glass, on_rail ? SET_UNFOCUSED / 100.0f : 1.0f);
		for (unsigned k = 0; k < 2 * HM_ROWS; k++) {    /* twice: the focused one last */
			const unsigned i = k % HM_ROWS;
			const bool on = i == m->focus && rows_on;
			if (HM_GROUP_OF(i) != m->group || !hm_row_on(m, i) || on != (k >= HM_ROWS))
				continue;
			char v[32];
			hmd_row(c, &g, hmd_row_top(m, i), hmd_row_names[i], hmd_row_value(m, i, v, sizeof v), on, &rest, &line, &focus,
			        &ink, &dim, &ground);
		}
	}
	/* the panel: what has the focus; the rail's, the first row, or the Patches group itself */
	if (on_bell)
		hmd_panel(c, &g, NLP_BELL_NAME, HMD_BELL_NOTE, th);
	else if (pt && on_rail)
		hmd_panel(c, &g, PATCH_LABEL, hmd_notes[HM_ROW_PATCHES], th);
	else if (pt)
		hmd_pt_panel(c, &g, &m->ptv, th);
	else if (m->view == HM_ASK) {
		const bool keep = m->answer == HM_ANS_KEEP;
		hmd_panel(c, &g, hmd_answers[keep ? HM_ANS_KEEP : HM_ANS_CLOSE],
		          keep ? (home ? HMD_KEEP_HOME : HMD_KEEP) : hmd_notes[HM_ROW_CLOSE], th);
	} else {
		const unsigned fr = m->focus < HM_ROWS && hm_row_on(m, m->focus) ? m->focus : 0;
		hmd_panel(c, &g, hmd_row_names[fr],
		          fr == HM_ROW_RESUME && home ? HMD_RESUME_HOME : hmd_notes[fr], th);
	}
	struct hmd_hint hs[HMD_NHINTS];
	hmd_hint_verbs(m, hs);
	hmd_hints(c, &g, hs, HMD_NHINTS, th);
	c->oy = oy0;
	return 0;
}

#endif
