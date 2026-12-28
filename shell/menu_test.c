/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the Home menu over a title on the CPU (launcher/home_menu.h, the rules;
 * launcher/home_menu_draw.h, the drawing's contract; sdk/PROPOSAL-home-menu-over-title.md step 4,
 * TODO/now.md M3).
 *
 * 1. The rules, one scripted session: Home opens the menu on Resume; a button held at opening does
 *    nothing; the HUD row's levels (Cross wraps, Left / Right stop at the ends); the focus stops at
 *    the ends; Close title asks with Keep playing focused; Keep playing returns to the title;
 *    Circle in the question returns to the rows on Close title; Close title closes; Home pressed
 *    with the menu up resumes, held does nothing; every opening starts on Resume again.
 * 1b. Over Home with the title kept open (sdk/PROPOSAL-home-with-title-open.md 3A, step 2b):
 *    Home opens the menu; Circle, Home again and Keep playing dismiss (Home stays); Cross on
 *    Resume resumes; Options on the open title (hm_ask) asks at once, Keep playing focused, Circle
 *    dismisses it, Close title closes; the question from the rows still goes back to them; no
 *    Options question over the title or with the menu up; the screen changing hands closes the
 *    menu. The page: overlaid while the title is behind Home, the menu closed or not.
 * 1c. The left stick (hm_stick_dirs, folded into the buttons word as the launcher does): a push
 *    down beyond 64 from rest moves the focus one row; held with jitter around the threshold
 *    (60..70) still one row; a push right / left on the HUD row steps the level; a diagonal takes
 *    its dominant axis; a push within 64 does nothing; a push up moves up.
 * 1d. The frame-rate cap row (sdk/PROPOSAL-frame-rate-cap.md 4A, Amendment 1): no row without a status page or a
 *    title id; with both, its place after HUD position and before Close title; Left / Right stop at Off and the last;
 *    Cross wraps; each change is HM_EV_RATE_CAP; hm_rate_cap_apply stores the value for the title and publishes it
 *    into the page; the value at each opening is the live one (the page's word; the stored one with no page);
 *    --auto-home's Downs reach Close title with and without the row.
 * 2. The status page (system/libs/frame_ring.h): ARIEL_SYS_UI_OVERLAID while the menu is up, 0
 *    after it; the HUD level written and kept.
 * 3. The drawing's contract over a 1920 x 1080 layer in the canvas' 8-bit mode (as its callers
 *    draw it), for each place and view the rules reach: closed over the title or over Home draws
 *    nothing (every pixel alpha 0); the menu, the question from the rows and the direct question
 *    (Options), over the title or over Home, cover the screen (the veil, deep at 72 % over
 *    nothing, at both corners) with their text inside the side margins (x 96); every call reports
 *    no running transition for a still state and leaves the state byte for byte (the rules are
 *    the system's).
 * 4. The drawing against the prototype (shell/design/measure/hmenu-1920.txt, hmenu.mjs; the rows on
 *    Resume and on Close title, the question on each answer): every box and text line exact, the
 *    hints' verbs and prompts (within the glyphs' advance), pixels inside and outside each box against
 *    the tokens over the veil (1 / 255 a blend); each hint's shape, the whole 24 x 24, by its verb's role (hint_judge.h).
 *    Controls: the measured boxes moved 8 px down; the circle and the cross swapped; the shapes looked for 1 px left.
 *    --png DIR writes previews over a stand-in picture (the frame-rate cap row focused at 30 fps among them, at
 *    1920 x 1080 and 2560 x 1440).
 * 5. The frame-rate cap row's drawing: its name and values (launcher/rate_cap_text.h at 60, 59.94, 120, 144, 75 Hz and
 *    an unknown refresh), the value drawn from the state alone (30 fps against 20 fps: the pixels differ only in the
 *    row's value box), the hint Change, the rows' places with and without the row, its panel without a source line.
 *
 * Controls, each must be seen failing its check: HM_CTL_ASK_ANY (Cross on Keep playing closes the
 * title), HM_CTL_LEVEL (a held Cross counts again), HM_CTL_NO_FLAG (the page not told),
 * HM_CTL_NO_WHERE (Home's rules as the title's: a dismissal resumes; the title behind Home told it
 * is not overlaid), the stick with no hysteresis (released at 64: the jitter counts again), the closed menu's transparency check run on an open menu, and the state check
 * on a state changed after the drawing. The cap row's: HM_CTL_CAP_ANY (the row with no page or id; in the drawing,
 * the row drawn without a page), the order check on a menu with no row, HM_CTL_CAP_WRAP, HM_CTL_CAP_STOP,
 * HM_CTL_CAP_HUD_EV, HM_CTL_CAP_NO_PUBLISH, HM_CTL_CAP_NO_LOAD, HM_CTL_CAP_STORED, two fixed Downs, a label that truncates, a label that ignores the
 * refresh, a change outside the value box (the HUD level) seen by the value comparison, the HUD row's panel dot.
 *
 * Exit: 0 every check and control as expected, 1 otherwise. Run from shell/ (the font).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <math.h>
#include <zlib.h>

#include "hint_judge.h"
#include "launcher/home_menu_draw.h"

#define MS 1000000ull

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

/* A press: the button down, then up (two states, as the pad reads them). */
static enum hm_event press(struct home_menu *m, uint32_t b, uint64_t *t)
{
	const enum hm_event ev = hm_buttons(m, b, *t += 10 * MS);
	hm_buttons(m, 0, *t += 10 * MS);
	return ev;
}

/* The left stick, one state at a time as the launcher folds it (hm_stick_dirs). off: the release
 * threshold (HM_STICK_OFF; the control passes HM_STICK_ON, no hysteresis). */
static enum hm_event stick(struct home_menu *m, uint32_t *held, int x, int y, int off, uint64_t *t)
{
	const uint32_t was = *held;
	uint32_t d = hm_stick_dirs(held, (uint8_t)x, (uint8_t)y);
	if (off != HM_STICK_OFF && was && d == was) {   /* the control: released at the push threshold */
		const int v = (d & (ARIEL_PAD_BUTTON_LEFT | ARIEL_PAD_BUTTON_RIGHT)) ? x - 128 : y - 128;
		const int out = (d & (ARIEL_PAD_BUTTON_LEFT | ARIEL_PAD_BUTTON_UP)) ? -v : v;
		if (out <= off)
			d = *held = 0;
	}
	return hm_buttons(m, d, *t += 10 * MS);
}

#define STEP(cond, what) do { const bool ok_ = (cond); all &= ok_; if (verbose) expect(ok_, what); } while (0)
static bool stick_session(int off, bool verbose)
{
	struct home_menu m;
	uint32_t held = 0;
	uint64_t t = 0;
	hm_init(&m, "Title A", 0);
	hm_home(&m, false, t);
	bool all = true;
	STEP(stick(&m, &held, 128, 128 + 90, off, &t) == HM_EV_FOCUS && m.focus == HM_ROW_HUD,
	     "stick down beyond 64: one row");
	for (int k = 0; k < 6; k++)     /* held, jittering around the threshold */
		stick(&m, &held, 128 + (k & 1 ? 3 : -2), 128 + (k & 1 ? 60 : 70), off, &t);
	STEP(m.focus == HM_ROW_HUD, "held with jitter around 64 (60..70): still one row");
	stick(&m, &held, 128, 128, off, &t);
	STEP(stick(&m, &held, 128 + 100, 128, off, &t) == HM_EV_HUD && m.hud == 1, "stick right on the HUD row: the level up");
	stick(&m, &held, 128, 128, off, &t);
	STEP(stick(&m, &held, 128 - 100, 128, off, &t) == HM_EV_HUD && m.hud == 0, "stick left on the HUD row: the level down");
	stick(&m, &held, 128, 128, off, &t);
	STEP(stick(&m, &held, 128 + 40, 128 + 100, off, &t) == HM_EV_FOCUS && m.focus == HM_ROW_HUD_OPACITY,
	     "a diagonal (right 40, down 100): its dominant axis, down");
	stick(&m, &held, 128, 128, off, &t);
	STEP(stick(&m, &held, 128, 128 - 50, off, &t) == HM_EV_NONE && m.focus == HM_ROW_HUD_OPACITY,
	     "a push within 64: nothing");
	STEP(stick(&m, &held, 128, 128 - 120, off, &t) == HM_EV_FOCUS && m.focus == HM_ROW_HUD, "stick up beyond 64: one row up");
	return all;
}
#undef STEP

/* The opacity row from 100 (focused on it): Right stops at 100; Left 80, 60, 40, 20 and stops; Cross wraps 20 -> 100,
 * then steps down to 80; Right back to 100. Each change is HM_EV_HUD and hm_publish tells the status page. Leaves the
 * row at 100. */
static bool opacity_row(struct home_menu *m, uint64_t *t)
{
	static struct ariel_frame_ring ring;
	bool ok = m->focus == HM_ROW_HUD_OPACITY && m->opacity == 100;
	ok &= press(m, ARIEL_PAD_BUTTON_RIGHT, t) == HM_EV_NONE && m->opacity == 100;
	for (unsigned v = 80; v >= 20; v -= 20) {
		ok &= press(m, ARIEL_PAD_BUTTON_LEFT, t) == HM_EV_HUD && m->opacity == v;
		hm_publish(m, &ring);
		ok &= ring.hud_opacity == v;
	}
	ok &= press(m, ARIEL_PAD_BUTTON_LEFT, t) == HM_EV_NONE && m->opacity == 20;
	ok &= press(m, ARIEL_PAD_BUTTON_CROSS, t) == HM_EV_HUD && m->opacity == 100;
	ok &= press(m, ARIEL_PAD_BUTTON_CROSS, t) == HM_EV_HUD && m->opacity == 80;
	ok &= press(m, ARIEL_PAD_BUTTON_RIGHT, t) == HM_EV_HUD && m->opacity == 100 && m->view == HM_MENU;
	return ok;
}

/* The size row from Medium (focused on it; hud_opacity.h HUDSET_SIZE): Right to Large and stops; Left to Medium, Small
 * and stops; Cross wraps Small -> Large, then Medium. The position row from Top left: Left stops; Right to Top right,
 * Bottom left, Bottom right and stops; Cross wraps Bottom right -> Top left, then Top right; Left back to Top left.
 * Each change is HM_EV_HUD and hm_publish tells the status page (hud_size in percent, hud_corner). Leaves both at their
 * defaults (Medium, Top left). */
static bool size_row(struct home_menu *m, uint64_t *t)
{
	static struct ariel_frame_ring ring;
	bool ok = m->focus == HM_ROW_HUD_SIZE && m->size == 80;
	ok &= press(m, ARIEL_PAD_BUTTON_RIGHT, t) == HM_EV_HUD && m->size == 100;
	ok &= press(m, ARIEL_PAD_BUTTON_RIGHT, t) == HM_EV_NONE && m->size == 100;
	for (unsigned v = 80; v >= 60; v -= 20) {
		ok &= press(m, ARIEL_PAD_BUTTON_LEFT, t) == HM_EV_HUD && m->size == v;
		hm_publish(m, &ring);
		ok &= ring.hud_size == v;
	}
	ok &= press(m, ARIEL_PAD_BUTTON_LEFT, t) == HM_EV_NONE && m->size == 60;
	ok &= press(m, ARIEL_PAD_BUTTON_CROSS, t) == HM_EV_HUD && m->size == 100;
	ok &= press(m, ARIEL_PAD_BUTTON_CROSS, t) == HM_EV_HUD && m->size == 80 && m->view == HM_MENU;
	return ok;
}

static bool position_row(struct home_menu *m, uint64_t *t)
{
	static struct ariel_frame_ring ring;
	bool ok = m->focus == HM_ROW_HUD_POSITION && m->corner == HUD_TOP_LEFT;
	ok &= press(m, ARIEL_PAD_BUTTON_LEFT, t) == HM_EV_NONE && m->corner == HUD_TOP_LEFT;
	for (unsigned v = HUD_TOP_RIGHT; v <= HUD_BOTTOM_RIGHT; v++) {
		ok &= press(m, ARIEL_PAD_BUTTON_RIGHT, t) == HM_EV_HUD && m->corner == v;
		hm_publish(m, &ring);
		ok &= ring.hud_corner == v;
	}
	ok &= press(m, ARIEL_PAD_BUTTON_RIGHT, t) == HM_EV_NONE && m->corner == HUD_BOTTOM_RIGHT;
	ok &= press(m, ARIEL_PAD_BUTTON_CROSS, t) == HM_EV_HUD && m->corner == HUD_TOP_LEFT;
	ok &= press(m, ARIEL_PAD_BUTTON_CROSS, t) == HM_EV_HUD && m->corner == HUD_TOP_RIGHT;
	ok &= press(m, ARIEL_PAD_BUTTON_LEFT, t) == HM_EV_HUD && m->corner == HUD_TOP_LEFT && m->view == HM_MENU;
	return ok;
}

/* ---- The frame-rate cap row (sdk/PROPOSAL-frame-rate-cap.md 4A, Amendment 1; launcher/rate_cap_text.h) ---- */

#define CAP_ID "PPSA01234"

/* A menu over a title, opened on Resume, its cap loaded: page, a status page whose word is v (else none, v the stored
 * value). */
static void cap_menu(struct home_menu *m, unsigned ctl, bool page, const char *id, unsigned v, uint64_t *t)
{
	static struct ariel_frame_ring ring;
	ariel_system_rate_cap_set(&ring, v);
	hm_init(m, "Title A", 0);
	m->ctl = ctl;
	hm_home(m, false, *t += MS);
	hm_rate_cap_load(m, page ? &ring : NULL, id, v);
}

/* The focus moved down to the cap row (five presses from Resume). */
static bool cap_focus(struct home_menu *m, uint64_t *t)
{
	for (unsigned i = 0; i < HM_ROW_RATE_CAP; i++)
		press(m, ARIEL_PAD_BUTTON_DOWN, t);
	return m->focus == HM_ROW_RATE_CAP;
}

/* No row without a status page or without a title id: Down from HUD position goes to Close title, Up from it back. */
static bool cap_absent(unsigned ctl)
{
	static const struct { bool page; const char *id; } k[] = { { false, CAP_ID }, { true, "" }, { true, NULL } };
	bool ok = true;
	for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
		struct home_menu m;
		uint64_t t = 0;
		cap_menu(&m, ctl, k[i].page, k[i].id, 2, &t);
		ok &= !hm_row_on(&m, HM_ROW_RATE_CAP);
		for (unsigned r = 0; r < HM_ROW_HUD_POSITION; r++)
			press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
		ok &= m.focus == HM_ROW_HUD_POSITION;
		ok &= press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_FOCUS && m.focus == HM_ROW_CLOSE;
		ok &= press(&m, ARIEL_PAD_BUTTON_UP, &t) == HM_EV_FOCUS && m.focus == HM_ROW_HUD_POSITION;
	}
	return ok;
}

/* With a page and an id: the rows in order, the cap's after HUD position and before Close title; Down stops at Close
 * title, Up from it lands on the cap row. page false is the control's input (no row: the order check must fail). */
static bool cap_order(bool page)
{
	struct home_menu m;
	uint64_t t = 0;
	cap_menu(&m, 0, page, CAP_ID, 0, &t);
	bool ok = m.focus == HM_ROW_RESUME;
	for (unsigned r = 1; r < HM_ROWS; r++)
		ok &= !hm_row_on(&m, r) ? r == HM_ROW_PATCHES : press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_FOCUS && m.focus == r;
	ok &= press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_NONE && m.focus == HM_ROW_CLOSE;
	ok &= press(&m, ARIEL_PAD_BUTTON_UP, &t) == HM_EV_FOCUS && m.focus == HM_ROW_RATE_CAP;
	return ok && HM_ROW_RATE_CAP == HM_ROW_HUD_POSITION + 1 && HM_ROW_CLOSE == HM_ROW_PATCHES + 1 && HM_ROW_PATCHES == HM_ROW_RATE_CAP + 1;
}

/* Left / Right from Off: Left stops; Right 1, 2 and stops; Left 1, 0 and stops. */
static bool cap_left_right(unsigned ctl)
{
	struct home_menu m;
	uint64_t t = 0;
	cap_menu(&m, ctl, true, CAP_ID, 0, &t);
	bool ok = cap_focus(&m, &t) && m.rate_cap == 0;
	ok &= press(&m, ARIEL_PAD_BUTTON_LEFT, &t) == HM_EV_NONE && m.rate_cap == 0;
	ok &= press(&m, ARIEL_PAD_BUTTON_RIGHT, &t) != HM_EV_NONE && m.rate_cap == 1;
	ok &= press(&m, ARIEL_PAD_BUTTON_RIGHT, &t) != HM_EV_NONE && m.rate_cap == 2;
	ok &= press(&m, ARIEL_PAD_BUTTON_RIGHT, &t) == HM_EV_NONE && m.rate_cap == 2;
	ok &= press(&m, ARIEL_PAD_BUTTON_LEFT, &t) != HM_EV_NONE && m.rate_cap == 1;
	ok &= press(&m, ARIEL_PAD_BUTTON_LEFT, &t) != HM_EV_NONE && m.rate_cap == 0;
	ok &= press(&m, ARIEL_PAD_BUTTON_LEFT, &t) == HM_EV_NONE && m.rate_cap == 0 && m.view == HM_MENU;
	return ok;
}

/* Cross from Off: 1, 2, then Off again (wraps); the menu stays up on the row. */
static bool cap_cross(unsigned ctl)
{
	struct home_menu m;
	uint64_t t = 0;
	cap_menu(&m, ctl, true, CAP_ID, 0, &t);
	bool ok = cap_focus(&m, &t);
	for (unsigned v = 1; v <= 3; v++)
		ok &= press(&m, ARIEL_PAD_BUTTON_CROSS, &t) != HM_EV_NONE && m.rate_cap == v % RCAP_N;
	return ok && m.view == HM_MENU && m.focus == HM_ROW_RATE_CAP;
}

/* Every change of the value is HM_EV_RATE_CAP (the launcher's cue to store and publish), none of the HUD's state moves. */
static bool cap_event(unsigned ctl)
{
	struct home_menu m;
	uint64_t t = 0;
	cap_menu(&m, ctl, true, CAP_ID, 0, &t);
	cap_focus(&m, &t);
	const struct home_menu before = m;
	bool ok = press(&m, ARIEL_PAD_BUTTON_RIGHT, &t) == HM_EV_RATE_CAP;
	ok &= press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_RATE_CAP;
	ok &= press(&m, ARIEL_PAD_BUTTON_LEFT, &t) == HM_EV_RATE_CAP;
	return ok && m.hud == before.hud && m.opacity == before.opacity && m.size == before.size && m.corner == before.corner;
}

/* hm_rate_cap_apply after each change: the value stored for the title (memory only here: -1 with its note, the value
 * held) and in the running title's page; a NULL page is nothing to tell. */
static bool cap_apply(unsigned ctl)
{
	static struct title_opts o;
	memset(&o, 0, sizeof o);        /* disk false: memory only, as under --games */
	struct ariel_frame_ring *ring = calloc(1, sizeof *ring);
	struct home_menu m;
	uint64_t t = 0;
	char note[256] = "";
	cap_menu(&m, ctl, true, CAP_ID, 0, &t);
	bool ok = cap_focus(&m, &t) && ring;
	static const uint32_t b[] = { ARIEL_PAD_BUTTON_CROSS, ARIEL_PAD_BUTTON_RIGHT, ARIEL_PAD_BUTTON_LEFT,
	                              ARIEL_PAD_BUTTON_CROSS };
	for (size_t i = 0; ok && i < sizeof b / sizeof b[0]; i++) {
		ok &= press(&m, b[i], &t) == HM_EV_RATE_CAP;
		ok &= hm_rate_cap_apply(&m, &o, CAP_ID, ring, note, sizeof note) == -1 && strstr(note, "memory only");
		ok &= title_opts_rate_cap(&o, CAP_ID) == m.rate_cap &&
		      __atomic_load_n(ariel_system_rate_cap_word(ring), __ATOMIC_ACQUIRE) == m.rate_cap;
	}
	hm_rate_cap_apply(&m, &o, CAP_ID, NULL, note, sizeof note);
	free(ring);
	return ok;
}

/* The value at an opening is the live one, the page's rate_cap word, not the stored one: 2 stored (the title page's
 * Options store without publishing), 1 published, the menu shows 1; the word read again at each opening (2 published
 * later: 2); no page: the stored one (the row absent); a word outside 0..2 reads 0. ctl: HM_CTL_CAP_STORED (the stored
 * value shown) and HM_CTL_CAP_NO_LOAD (not read at an opening) must fail it. */
static bool cap_live(unsigned ctl)
{
	static struct title_opts o;
	memset(&o, 0, sizeof o);
	struct ariel_frame_ring *ring = calloc(1, sizeof *ring);
	char note[256];
	struct home_menu m;
	uint64_t t = 0;
	title_opts_set_rate_cap(&o, CAP_ID, 2, note, sizeof note);
	title_opts_publish_rate_cap(ring, 1);
	hm_init(&m, "Title A", 0);
	m.ctl = ctl;
	bool ok = ring && hm_home(&m, false, t += MS) == HM_EV_OPEN;
	hm_rate_cap_load(&m, ring, CAP_ID, title_opts_rate_cap(&o, CAP_ID));
	ok &= m.rate_cap == 1 && hm_row_on(&m, HM_ROW_RATE_CAP);
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);
	title_opts_publish_rate_cap(ring, 2);
	title_opts_set_rate_cap(&o, CAP_ID, 0, note, sizeof note);
	ok &= hm_home(&m, false, t += MS) == HM_EV_OPEN;
	hm_rate_cap_load(&m, ring, CAP_ID, title_opts_rate_cap(&o, CAP_ID));
	ok &= m.rate_cap == 2;
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);
	title_opts_set_rate_cap(&o, CAP_ID, 2, note, sizeof note);
	hm_home(&m, false, t += MS);
	hm_rate_cap_load(&m, NULL, CAP_ID, title_opts_rate_cap(&o, CAP_ID));
	ok &= m.rate_cap == 2 && !hm_row_on(&m, HM_ROW_RATE_CAP);
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);
	ring->rate_cap = 7;
	hm_home(&m, false, t += MS);
	hm_rate_cap_load(&m, ring, CAP_ID, 1);
	ok &= m.rate_cap == 0;
	free(ring);
	return ok;
}

/* --auto-home's Downs (launcher.c auto_menu): hm_rows_between counts the Downs from Resume to Close title, and that
 * many Downs land on it (never more than the script's HM_ROW_CLOSE Down entries), with the cap row and without.
 * fixed: the control, the old script's two Downs. */
static bool auto_downs(bool fixed)
{
	bool ok = true;
	for (unsigned page = 0; page < 2; page++) {
		struct home_menu m;
		uint64_t t = 0;
		cap_menu(&m, 0, page, CAP_ID, 0, &t);
		const unsigned n = fixed ? 2u : hm_rows_between(&m, HM_ROW_RESUME, HM_ROW_CLOSE);
		for (unsigned k = 0; k < n; k++)
			press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
		ok &= m.focus == HM_ROW_CLOSE && n <= HM_ROW_CLOSE;
	}
	return ok;
}

static void cap_rules(void)
{
	printf("== the frame-rate cap row (launcher/home_menu.h, launcher/rate_cap_text.h)\n");
	expect(cap_absent(0), "no row without a status page, or without a title id (\"\", NULL): HUD position's next is "
	       "Close title, both ways");
	expect(cap_order(true), "with a page and an id: Resume, HUD, opacity, size, position, Frame rate cap, Close title; "
	       "Down stops at Close title, Up from it is the cap");
	expect(cap_left_right(0), "Left / Right: Off stops, 1, 2 and stops, back to Off and stops");
	expect(cap_cross(0), "Cross: Off -> 1 -> 2 -> Off (wraps), the menu up on the row");
	expect(cap_event(0), "each change is HM_EV_RATE_CAP, the HUD's state untouched");
	expect(cap_apply(0), "hm_rate_cap_apply: the value stored for the title (memory only: -1, held) and in the page's "
	       "rate_cap; a NULL page: nothing");
	expect(cap_live(0), "the value at each opening is the live one: 2 stored, 1 published, the menu shows 1; 2 published "
	       "later shows 2 though 0 is stored; no page: the stored one; a word of 7 reads 0");
	expect(auto_downs(false), "--auto-home's Downs (hm_rows_between): 6 with the cap row, 5 without, both on Close title");
}

/* Cross on Keep playing must resume, not close the title. */
static bool keep_playing_resumes(unsigned ctl)
{
	struct home_menu m;
	uint64_t t = 0;
	hm_init(&m, "Title A", 0);
	m.ctl = ctl;
	hm_home(&m, false, t);
	for (unsigned i = 0; i < HM_ROW_CLOSE; i++)     /* down to Close title */
		press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	const bool asked = press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_ASK && m.view == HM_ASK && m.answer == HM_ANS_KEEP;
	return asked && press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_RESUME && m.view == HM_CLOSED;
}

/* Cross held before Home and still held after it: no press. */
static bool held_at_opening_ignored(unsigned ctl)
{
	struct home_menu m;
	uint64_t t = 0;
	hm_init(&m, "Title A", 0);
	m.ctl = ctl;
	hm_buttons(&m, ARIEL_PAD_BUTTON_CROSS, t += 10 * MS);
	hm_home(&m, false, t += 10 * MS);
	return hm_buttons(&m, ARIEL_PAD_BUTTON_CROSS, t += 10 * MS) == HM_EV_NONE && m.view == HM_MENU;
}

/* The page while the menu is up, then after it. */
static bool page_told(unsigned ctl)
{
	struct home_menu m;
	struct ariel_frame_ring *ring = calloc(1, sizeof *ring);
	uint64_t t = 0;
	hm_init(&m, "Title A", 2);
	m.ctl = ctl;
	hm_publish(&m, ring);
	bool ok = ariel_system_flags(ring) == 0 && ring->hud == 2;
	hm_home(&m, false, t);
	hm_publish(&m, ring);
	ok &= ariel_system_flags(ring) == ARIEL_SYS_UI_OVERLAID;
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);
	hm_publish(&m, ring);
	ok &= ariel_system_flags(ring) == 0 && ring->hud == 2;
	hm_publish(&m, NULL);           /* a title with no block: nothing to tell */
	free(ring);
	return ok;
}

/* Over Home: one scripted session of 1b. Every step must hold. */
static bool home_session(unsigned ctl, bool verbose)
{
	struct home_menu m;
	uint64_t t = 1000 * MS;
	hm_init(&m, "Title A", 1);
	m.ctl = ctl;
	bool all = true;
#define STEP(cond, what) do { const bool ok_ = (cond); all &= ok_; if (verbose) expect(ok_, what); } while (0)
	STEP(hm_ask(&m, t) == HM_EV_NONE && m.view == HM_CLOSED, "over the title: Options asks nothing (hm_ask is Home's)");
	hm_home(&m, false, t += MS);
	hm_where_set(&m, HM_OVER_HOME, t += MS);
	STEP(m.view == HM_CLOSED && m.where == HM_OVER_HOME, "the screen to Home: the menu closed, over Home");
	STEP(hm_home(&m, false, t += MS) == HM_EV_OPEN && m.view == HM_MENU && m.focus == HM_ROW_RESUME,
	     "Home pressed on Home: the menu over Home, on Resume");
	STEP(hm_ask(&m, t += MS) == HM_EV_NONE && m.view == HM_MENU, "Options with the menu up: nothing");
	STEP(press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t) == HM_EV_DISMISS && m.view == HM_CLOSED,
	     "Circle: dismissed, Home stays (not a resume)");
	hm_home(&m, false, t += MS);
	STEP(hm_home(&m, false, t += MS) == HM_EV_DISMISS && m.view == HM_CLOSED, "Home pressed again: dismissed");
	hm_home(&m, false, t += MS);
	STEP(press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_RESUME && m.view == HM_CLOSED,
	     "Cross on Resume: the title comes back (the launcher gives the screen back)");
	STEP(hm_ask(&m, t += MS) == HM_EV_ASK && m.view == HM_ASK && m.direct && m.answer == HM_ANS_KEEP,
	     "Options on the open title: the question at once, Keep playing focused");
	STEP(press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t) == HM_EV_DISMISS && m.view == HM_CLOSED && !m.direct,
	     "Circle in it: dismissed (no rows behind it)");
	hm_ask(&m, t += MS);
	STEP(press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_DISMISS && m.view == HM_CLOSED,
	     "Keep playing on Home: dismissed, the title kept open");
	hm_home(&m, false, t += MS);
	for (unsigned i = 0; i < HM_ROW_CLOSE; i++)     /* down to Close title */
		press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
	STEP(press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_ASK && !m.direct &&
	     press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t) == HM_EV_FOCUS && m.view == HM_MENU && m.focus == HM_ROW_CLOSE,
	     "the question from the rows: Circle back to them, on Close title");
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);
	hm_ask(&m, t += MS);
	STEP(press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_FOCUS &&
	     press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_CLOSE_TITLE && m.view == HM_CLOSED,
	     "Options, Down, Cross: Close title (the launcher closes it)");
	hm_home(&m, false, t += MS);
	hm_where_set(&m, HM_OVER_TITLE, t += MS);
	STEP(m.view == HM_CLOSED && m.where == HM_OVER_TITLE && m.hud == 1,
	     "the screen back to the title: the menu closed, the HUD level kept");
#undef STEP
	return all;
}

/* The page over Home: overlaid with the menu closed, 0 once the title is back on the screen. */
static bool page_on_home(unsigned ctl)
{
	struct home_menu m;
	struct ariel_frame_ring *ring = calloc(1, sizeof *ring);
	uint64_t t = 0;
	hm_init(&m, "Title A", 2);
	m.ctl = ctl;
	hm_where_set(&m, HM_OVER_HOME, t);
	hm_publish(&m, ring);
	bool ok = ariel_system_flags(ring) == ARIEL_SYS_UI_OVERLAID;
	hm_home(&m, false, t += MS);
	press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t);
	hm_publish(&m, ring);
	ok &= ariel_system_flags(ring) == ARIEL_SYS_UI_OVERLAID;
	hm_where_set(&m, HM_OVER_TITLE, t);
	hm_publish(&m, ring);
	ok &= ariel_system_flags(ring) == 0 && ring->hud == 2;
	free(ring);
	return ok;
}

static void rules(void)
{
	struct home_menu m;
	uint64_t t = 1000 * MS;
	printf("== the rules (launcher/home_menu.h)\n");
	hm_init(&m, "Title A", 0);
	expect(m.view == HM_CLOSED && press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_NONE && m.view == HM_CLOSED,
	       "closed: the pad's buttons are the title's (Cross does nothing here)");
	expect(hm_home(&m, false, t) == HM_EV_OPEN && m.view == HM_MENU && m.focus == HM_ROW_RESUME && m.since_ns == t,
	       "a Home press opens the menu on Resume, the time kept for the drawing");
	expect(press(&m, ARIEL_PAD_BUTTON_UP, &t) == HM_EV_NONE && m.focus == HM_ROW_RESUME,
	       "Up on the first row: stays");
	expect(press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_FOCUS && m.focus == HM_ROW_HUD, "Down: the HUD row");
	bool ok = press(&m, ARIEL_PAD_BUTTON_LEFT, &t) == HM_EV_NONE && m.hud == 0;
	ok &= press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_HUD && m.hud == 1;
	ok &= press(&m, ARIEL_PAD_BUTTON_RIGHT, &t) == HM_EV_HUD && m.hud == 2;
	ok &= press(&m, ARIEL_PAD_BUTTON_RIGHT, &t) == HM_EV_HUD && m.hud == 3;
	ok &= press(&m, ARIEL_PAD_BUTTON_RIGHT, &t) == HM_EV_NONE && m.hud == 3;
	ok &= press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_HUD && m.hud == 0;
	ok &= press(&m, ARIEL_PAD_BUTTON_RIGHT, &t) == HM_EV_HUD && press(&m, ARIEL_PAD_BUTTON_LEFT, &t) == HM_EV_HUD &&
	      m.hud == 0 && m.view == HM_MENU;
	expect(ok, "the HUD row: Cross 0 -> 1, Right to 3 and stops, Cross wraps 3 -> 0, Left stops at Off");
	expect(press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_FOCUS && m.focus == HM_ROW_HUD_OPACITY && m.opacity == 100,
	       "Down: the HUD's opacity row, under the level's, at 100 % (hm_init)");
	expect(opacity_row(&m, &t), "the opacity row: Right stops at 100, Left 80 to 20 and stops, Cross wraps 20 -> 100 "
	       "and steps down, each change an HM_EV_HUD, the page told");
	{
		struct home_menu c = m;
		c.ctl |= HM_CTL_OPA_FREE;
		c.opacity = 100;
		expect(!opacity_row(&c, &t), "control: left / right not kept in 20..100 is seen");
	}
	expect(press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_FOCUS && m.focus == HM_ROW_HUD_SIZE && m.size == 80,
	       "Down: the HUD's size row, under the opacity's, at Medium (hm_init)");
	expect(size_row(&m, &t), "the size row: Right to Large and stops, Left to Small and stops, Cross wraps Small -> "
	       "Large and goes on, each change an HM_EV_HUD, the page told in percent");
	expect(press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_FOCUS && m.focus == HM_ROW_HUD_POSITION &&
	       m.corner == HUD_TOP_LEFT, "Down: the HUD's position row, under the size's, at Top left (hm_init)");
	expect(position_row(&m, &t), "the position row: Left stops at Top left, Right through the corners to Bottom right "
	       "and stops, Cross wraps Bottom right -> Top left and goes on, each change an HM_EV_HUD, the page told");
	{
		struct home_menu c = m;
		c.ctl |= HM_CTL_PLACE_WRAP;
		c.focus = HM_ROW_HUD_SIZE;
		const bool sz = size_row(&c, &t);
		c.focus = HM_ROW_HUD_POSITION;
		const bool ps = position_row(&c, &t);
		expect(!sz && !ps, "control: left / right wrapping past the ends of the size and position rows is seen (both)");
	}
	expect(press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_FOCUS && m.focus == HM_ROW_CLOSE &&
	       press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_NONE && m.focus == HM_ROW_CLOSE,
	       "Down to Close title, then stops");
	const uint64_t before = m.since_ns;
	expect(press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_ASK && m.view == HM_ASK && m.answer == HM_ANS_KEEP &&
	       m.since_ns > before, "Close title asks first, Keep playing focused");
	expect(press(&m, ARIEL_PAD_BUTTON_CIRCLE, &t) == HM_EV_FOCUS && m.view == HM_MENU && m.focus == HM_ROW_CLOSE,
	       "Circle in the question: back to the rows, on Close title");
	expect(keep_playing_resumes(0), "Keep playing: the menu closes, the title is not closed");
	press(&m, ARIEL_PAD_BUTTON_CROSS, &t);
	ok = press(&m, ARIEL_PAD_BUTTON_UP, &t) == HM_EV_NONE && press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_FOCUS &&
	     m.answer == HM_ANS_CLOSE && press(&m, ARIEL_PAD_BUTTON_DOWN, &t) == HM_EV_NONE;
	expect(ok && press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_CLOSE_TITLE && m.view == HM_CLOSED,
	       "the question's answers stop at the ends; Close title: the menu closes and the launcher is asked to "
	       "close the title");
	expect(hm_home(&m, true, t) == HM_EV_OPEN && m.focus == HM_ROW_RESUME && m.hud == 0,
	       "a Home hold opens it too (2A), on Resume again, the HUD level kept");
	expect(hm_home(&m, true, t += MS) == HM_EV_NONE && m.view == HM_MENU, "a hold with the menu up: nothing");
	expect(hm_home(&m, false, t += MS) == HM_EV_RESUME && m.view == HM_CLOSED, "a press with the menu up: Resume");
	hm_home(&m, false, t += MS);
	expect(press(&m, ARIEL_PAD_BUTTON_CROSS, &t) == HM_EV_RESUME && m.view == HM_CLOSED,
	       "Cross on Resume (the focus at opening): the title comes back");
	expect(held_at_opening_ignored(0), "a Cross held when the menu opened does nothing until pressed again");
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

static bool all_clear(const uint32_t *img, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (img[i] >> 24)
			return false;
	return true;
}

/* One case of the drawing's contract: where the menu is and the view the rules reached. */
struct draw_case {
	const char *name;
	enum hm_where where;
	enum hm_view view;
	bool direct;
};

static const struct draw_case draw_cases[] = {
	{ "closed over the title", HM_OVER_TITLE, HM_CLOSED, false },
	{ "closed over Home", HM_OVER_HOME, HM_CLOSED, false },
	{ "the menu over the title", HM_OVER_TITLE, HM_MENU, false },
	{ "the question over the title", HM_OVER_TITLE, HM_ASK, false },
	{ "the menu over Home", HM_OVER_HOME, HM_MENU, false },
	{ "the question from the rows over Home", HM_OVER_HOME, HM_ASK, false },
	{ "the direct question over Home (Options)", HM_OVER_HOME, HM_ASK, true },
};

/* A case's state, reached through the rules (launcher/home_menu.h), not set by hand. */
static bool draw_state(struct home_menu *m, const struct draw_case *k)
{
	uint64_t t = 0;
	hm_init(m, "Title A", 1);
	hm_where_set(m, k->where, t += MS);
	if (k->direct)
		hm_ask(m, t += MS);
	else if (k->view != HM_CLOSED) {
		hm_home(m, false, t += MS);
		if (k->view == HM_ASK) {
			for (unsigned i = 0; i < HM_ROW_CLOSE; i++)     /* down to Close title */
				press(m, ARIEL_PAD_BUTTON_DOWN, &t);
			press(m, ARIEL_PAD_BUTTON_CROSS, &t);
		}
	}
	return m->view == k->view && m->where == k->where && m->direct == k->direct;
}

/* The drawing as its callers make it (launcher/hud_live.h over the title, home_layer_show() in
 * launcher/launcher.c over Home): the 8-bit mode over a layer cleared to transparent. */
static uint64_t draw8(struct canvas *c, const struct home_menu *m, const struct ui_theme *th)
{
	memset(c->px8, 0, (size_t)c->pitch8 * c->h * sizeof *c->px8);
	cv_text_reset(c);
	return home_menu_draw(c, m, th, 0);
}

static void drawing(void)
{
	printf("== the drawing's contract (launcher/home_menu_draw.h, the UI track's), the 8-bit mode\n");
	size_t alen = 0, rlen = 0;
	void *afn = read_all("font/ui.afn", &alen), *raw = read_all("font/ui.r8", &rlen);
	char err[128] = "";
	static struct ui_font font;
	if (!afn || !raw || ui_font_parse(&font, afn, alen, err, sizeof err) || ui_font_styles_ok(&font, err, sizeof err) ||
	    rlen != (size_t)font.h->atlas_w * font.h->atlas_h) {
		printf("        %s\n", err);
		expect(false, "the font: font/ui.afn and font/ui.r8 (run from shell/ after make)");
		free(afn);
		free(raw);
		return;
	}
	font.atlas = raw;
	const unsigned W = UI_GRID_W, H = UI_GRID_H;
	uint32_t *img = malloc((size_t)W * H * sizeof *img);
	struct canvas c = { .px8 = img, .pitch8 = W, .w = W, .h = H, .font = &font };
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	const uint32_t veil = premul(th->deep.rgb, 0.72);
	struct home_menu m, before;

	for (size_t i = 0; i < sizeof draw_cases / sizeof draw_cases[0]; i++) {
		const struct draw_case *k = &draw_cases[i];
		char what[256];
		const bool reached = draw_state(&m, k);
		before = m;
		const uint64_t again = draw8(&c, &m, th);
		const bool kept = memcmp(&before, &m, sizeof m) == 0;
		if (k->view == HM_CLOSED) {
			snprintf(what, sizeof what, "%s: nothing drawn (every pixel alpha 0), still, the state untouched", k->name);
			expect(reached && all_clear(img, (size_t)W * H) && again == 0 && kept, what);
			continue;
		}
		const uint32_t corner = img[(size_t)(H - 1) * W + W - 1];
		printf("        %s: corner %#010x (veil %#010x), text x %d..%d y %d..%d\n", k->name, corner, veil, c.text_x0,
		       c.text_x1, c.text_y0, c.text_y1);
		snprintf(what, sizeof what,
		         "%s: the veil at both corners, text inside the side margins (x 96), still, the state untouched",
		         k->name);
		expect(reached && corner == veil && img[0] == veil && c.text_x1 > c.text_x0 && c.text_x0 >= UI_EDGE - 4 &&
		       c.text_x1 < (int)W - UI_EDGE && again == 0 && kept, what);
	}

	/* Controls: the transparency check run on an open menu; the state check on a state changed after
	 * the drawing (as a drawing that moved the focus would leave it). */
	draw_state(&m, &draw_cases[4]);
	before = m;
	draw8(&c, &m, th);
	expect(!all_clear(img, (size_t)W * H), "control: the closed check sees an open menu");
	m.focus = (m.focus + 1) % HM_ROWS;
	expect(memcmp(&before, &m, sizeof m) != 0, "control: the state check sees a drawing that moves the focus");
	free(img);
	free(afn);
	free(raw);
}

/* ---- 4. The drawing against the prototype (shell/design/measure/hmenu-1920.txt, hmenu.mjs) ---- */

/* A box on the 1920 x 1080 stage as Edge measured it: left, top, width, height. */
struct pbox { double x, y, w, h; };
struct prow { struct pbox box, label; bool focused; };
struct phint { char act[8]; struct pbox prompt; char verb[64]; double kerned, unkerned; };
struct pstate {
	char name[32];
	struct pbox brand, title, cat, cat_text, question, q_text, panel, heading, note1, srcdot, srctext;
	bool has_q;
	struct prow row[8];
	unsigned nrow;
	struct phint hint[4];
	unsigned nhint;
};
#define PSTATES 4

/* "left top width height" after a prefix; a text's quoted string is skipped. */
static bool pbox_at(const char *s, const char *key, struct pbox *b)
{
	const char *p = strstr(s, key);
	return p && sscanf(p + strlen(key), "%lf %lf %lf %lf", &b->x, &b->y, &b->w, &b->h) == 4;
}

static int proto_read(const char *path, struct pstate *st)
{
	FILE *f = fopen(path, "r");
	if (!f)
		return -1;
	char l[512];
	int n = -1;
	while (fgets(l, sizeof l, f)) {
		struct pstate *s = n >= 0 ? &st[n] : NULL;
		if (!strncmp(l, "state ", 6)) {
			if (++n >= PSTATES)
				break;
			memset(&st[n], 0, sizeof st[n]);
			sscanf(l + 6, "%31s", st[n].name);
		} else if (!s) {
			continue;
		} else if (!strncmp(l, "brand ", 6)) {
			pbox_at(l, "brand ", &s->brand);
		} else if (!strncmp(l, "name ", 5)) {
			pbox_at(l, "name ", &s->title);
		} else if (!strncmp(l, "cat ", 4)) {
			pbox_at(l, "cat ", &s->cat);
			pbox_at(l, " text ", &s->cat_text);
		} else if (!strncmp(l, "question ", 9)) {
			s->has_q = pbox_at(l, "question ", &s->question) && pbox_at(l, " text ", &s->q_text);
		} else if (!strncmp(l, "row ", 4) && s->nrow < 8) {
			struct prow *r = &s->row[s->nrow++];
			char kind[16] = "";
			unsigned i = 0;
			sscanf(l + 4, "%u %15s", &i, kind);
			r->focused = !strcmp(kind, "focused");
			pbox_at(l, kind, &r->box);
			pbox_at(l, " label ", &r->label);
		} else if (!strncmp(l, "panel ", 6)) {
			pbox_at(l, "panel ", &s->panel);
		} else if (!strncmp(l, "heading ", 8)) {
			pbox_at(l, "heading ", &s->heading);
		} else if (!strncmp(l, "note1 ", 6)) {
			pbox_at(l, "note1 ", &s->note1);
		} else if (!strncmp(l, "srcdot ", 7)) {
			pbox_at(l, "srcdot ", &s->srcdot);
		} else if (!strncmp(l, "srctext ", 8)) {
			pbox_at(l, "srctext ", &s->srctext);
		} else if (!strncmp(l, "hint ", 5) && s->nhint < 4) {
			struct phint *h = &s->hint[s->nhint];
			struct pbox v;
			if (sscanf(l + 5, "%7s prompt %lf %lf %lf %lf verb %lf %lf %lf %lf \"%63[^\"]\" unkerned %lf", h->act,
			           &h->prompt.x, &h->prompt.y, &h->prompt.w, &h->prompt.h, &v.x, &v.y, &v.w, &v.h, h->verb,
			           &h->unkerned) == 11) {
				h->kerned = v.w;
				s->nhint++;
			}
		}
	}
	fclose(f);
	return n + 1;
}

/* The menu in each measured state, reached through the rules: the rows on Resume, the rows on Close title, the
 * question on Keep playing, the question on Close title (over the title). */
static void proto_menu(struct home_menu *m, unsigned k)
{
	uint64_t t = 0;
	hm_init(m, "Title A", 1);
	hm_where_set(m, HM_OVER_TITLE, t += MS);
	hm_home(m, false, t += MS);
	static struct ariel_frame_ring ring;            /* a library title with a page: every row, the cap at 1 */
	ariel_system_rate_cap_set(&ring, 1);
	hm_rate_cap_load(m, &ring, "PPSA01234", 1);
	if (k >= 1) {
		for (unsigned i = 0; i < HM_ROW_CLOSE; i++)     /* down to Close title */
			press(m, ARIEL_PAD_BUTTON_DOWN, &t);
	}
	if (k >= 2)
		press(m, ARIEL_PAD_BUTTON_CROSS, &t);
	if (k >= 3)
		press(m, ARIEL_PAD_BUTTON_DOWN, &t);
}

/* The canvas' pixel against a colour composed over the veil (alpha 0.72 of the deep token; the layer's own
 * alpha is the veil's, the layers above it opaque or over it): each channel and the alpha within tol. *worst: the
 * largest difference seen. */
static bool px_is(const uint32_t *img, unsigned W, int x, int y, const double rgb[3], double alpha, int tol, int *worst)
{
	const uint32_t p = img[(size_t)y * W + (unsigned)x];
	const int got[4] = { (int)(p >> 16 & 0xff), (int)(p >> 8 & 0xff), (int)(p & 0xff), (int)(p >> 24) };
	const int want[4] = { (int)lround(rgb[0] * 255), (int)lround(rgb[1] * 255), (int)lround(rgb[2] * 255),
	                      (int)lround(alpha * 255) };
	bool ok = true;
	for (int i = 0; i < 4; i++) {
		const int d = abs(got[i] - want[i]);
		if (d > *worst)
			*worst = d;
		ok &= d <= tol;
	}
	return ok;
}

/* The premultiplied composition of layers over transparent, as the canvas does it: the veil (deep, 0.72), then
 * each token at alpha 1 x its own. Returned as premultiplied rgb and the alpha. */
struct pcol { double rgb[3], a; };
static struct pcol stack(const struct ui_theme *th, const struct ui_tok *t, unsigned n)
{
	struct pcol c = { { 0, 0, 0 }, 0 };
	const struct ui_tok veil = th->deep;
	const struct ui_tok *all[8] = { &veil };
	double al[8] = { 0.72 };
	for (unsigned i = 0; i < n && i < 7; i++) {
		all[i + 1] = &t[i];
		al[i + 1] = 1.0;
	}
	for (unsigned i = 0; i <= n && i < 8; i++) {
		const double a = al[i] * all[i]->a100 / 100.0;
		const double s[3] = { (all[i]->rgb >> 16 & 0xff) / 255.0, (all[i]->rgb >> 8 & 0xff) / 255.0,
		                      (all[i]->rgb & 0xff) / 255.0 };
		for (int k = 0; k < 3; k++)
			c.rgb[k] = s[k] * a + c.rgb[k] * (1 - a);
		c.a = a + c.a * (1 - a);
	}
	return c;
}

#define ADV_TOL   (0.5 + 2.0 / 64.0)  /* ui_layout_test.c: an atlas glyph's whole-pixel advance against Edge's (half a
                                       * pixel) and Edge's LayoutUnit (1/64 px) at both ends */
#define GEOM_TOL  0.01                /* Edge's boxes in 1/64 px, printed to 2 decimals: the boxes here are whole */

/* One state judged: dy moves every measured box (0; the control, 8); hint_ctl: hint_judge.h's control of the
 * hints' shapes (0: none). Returns the checks failed; prints them. */
static int proto_judge(const struct pstate *p, unsigned k, struct canvas *c, uint32_t *img, double dy, unsigned hint_ctl, bool quiet)
{
	const struct ui_font *f = c->font;
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	const unsigned W = c->w;
	int bad = 0;
#define J(cond, ...) do { if (!(cond)) { bad++; if (!quiet) { printf("        [%s] ", p->name); printf(__VA_ARGS__); printf("\n"); } } } while (0)
#define NEAR(a, b) (fabs((a) - (b)) <= GEOM_TOL)
#define BOX(b, X, Y, Wd, Hd) (NEAR((b).x, (X)) && NEAR((b).y + dy, (Y)) && NEAR((b).w, (Wd)) && NEAR((b).h, (Hd)))
	/* a text's line box top from its Range (the font's ascent + descent box): top + floor_half(line - (a + d)) */
#define TOP(st, b, line_top, X) (NEAR((b).x, (X)) && NEAR((b).y + dy, (line_top) + ui_floor_half((int)ui_styles[st].line - \
	(f->size[st]->ascent - f->size[st]->descent))))
	struct home_menu m;
	proto_menu(&m, k);
	struct hmd_hint hs[HMD_NHINTS];
	hmd_hint_verbs(&m, hs);
	const int row_h = 2 * SET_ROW_PAD_Y + (int)ui_styles[UI_BODY].line, step = row_h + SET_GAP;
	const int cat_h = 2 * SET_CAT_PAD_Y + (int)ui_styles[UI_BODY].line;

	/* the geometry */
	J(BOX(p->brand, BRAND_BOX_X, BRAND_BOX_Y, BRAND_VB_W, BRAND_VB_H), "the wordmark's box");
	J(TOP(UI_BODY, p->title, HMD_NAME_Y, HMD_NAME_X), "the name's line at (%d, %d)", HMD_NAME_X, HMD_NAME_Y);
	J(BOX(p->cat, SET_RAIL_X, SET_RAIL_Y, SET_RAIL_W, cat_h), "the rail's category box");
	J(TOP(UI_BODY, p->cat_text, SET_RAIL_Y + SET_CAT_PAD_Y, SET_RAIL_X + SET_CAT_PAD_X), "the category's text");
	J(BOX(p->panel, SET_PREV_X, SET_PREV_Y, SET_PREV_W, SET_PREV_H), "the panel's box");
	const int text_x = SET_PREV_X + SET_PREV_BORDER + SET_PREV_PAD, title_top = SET_PREV_Y + SET_PREV_BORDER + SET_PREV_PAD;
	const int src_top = SET_PREV_Y + SET_PREV_H - SET_PREV_BORDER - SET_SRC_BOT - (int)ui_styles[UI_LABEL].line;
	J(TOP(UI_TITLE, p->heading, title_top, text_x), "the panel's heading");
	J(TOP(UI_LABEL, p->note1, title_top + (int)ui_styles[UI_TITLE].line + SET_NOTE_GAP, text_x), "the note's first line");
	J(BOX(p->srcdot, text_x, src_top + ((int)ui_styles[UI_LABEL].line - PS_DOT_D) / 2, PS_DOT_D, PS_DOT_D), "the source's dot");
	J(TOP(UI_LABEL, p->srctext, src_top, text_x + PS_DOT_D + SET_SRC_GAP), "the source's text");
	if (m.view == HM_ASK) {
		J(p->has_q, "a question measured");
		J(BOX(p->question, SET_ROWS_X, SET_ROWS_Y, SET_ROW_W,
		      HMD_Q_PAD_TOP + (int)ui_styles[UI_TITLE].line + HMD_Q_PAD_BOT), "the question's box");
		J(TOP(UI_TITLE, p->q_text, hmd_q_top(), SET_ROWS_X + SET_ROW_PAD_X), "the question's line");
		J(p->nrow == HM_ANSWERS, "two answers measured, %u", p->nrow);
		for (unsigned i = 0; i < p->nrow && i < HM_ANSWERS; i++) {
			J(BOX(p->row[i].box, SET_ROWS_X, hmd_answer_y(i), SET_ROW_W, row_h), "answer %u's box at y %d", i, hmd_answer_y(i));
			J(p->row[i].focused == (i == m.answer), "answer %u's focus", i);
		}
	} else {
		/* the prototype's rule for its rows (this title's four: Close title last, apart), then the drawing's rows on
		 * the same rule with the M3 three */
		const unsigned last = p->nrow - 1;
		for (unsigned j = 0; j < p->nrow; j++)
			J(BOX(p->row[j].box, SET_ROWS_X, SET_ROWS_Y + (int)j * step + (j == last ? HMD_APART : 0), SET_ROW_W, row_h),
			  "the prototype's row %u on the rule (8 apart, the last %d further)", j, HMD_APART);
		J(hmd_row_top(&m, HM_ROW_RESUME) == (int)lround(p->row[0].box.y + dy), "Resume at the prototype's first row");
		J(hmd_row_top(&m, HM_ROW_CLOSE) == (int)lround(p->row[last].box.y + dy) - (int)(last - hm_rows_between(&m, HM_ROW_RESUME, HM_ROW_CLOSE)) * step,
		  "Close title on the rule, apart");
		J(p->row[0].focused == (m.focus == HM_ROW_RESUME) && p->row[last].focused == (m.focus == HM_ROW_CLOSE),
		  "the focused row");
		J(TOP(UI_BODY, p->row[0].label, SET_ROWS_Y + SET_ROW_PAD_Y, SET_ROWS_X + SET_ROW_PAD_X), "a row's label");
	}

	/* the hints: the prototype's last two (Back, the confirm action) */
	J(p->nhint >= HMD_NHINTS, "the hints measured");
	int box_x[HMD_NHINTS], verb_x[HMD_NHINTS];
	hmd_hint_row(f, hs, HMD_NHINTS, box_x, verb_x);
	double tol = 0;
	for (unsigned i = HMD_NHINTS; i-- > 0 && p->nhint >= HMD_NHINTS;) {
		const struct phint *h = &p->hint[p->nhint - HMD_NHINTS + i];
		tol += (double)strlen(hs[i].verb) * ADV_TOL + fabs(h->kerned - h->unkerned);
		J(!strcmp(h->verb, hs[i].verb), "hint %u's verb \"%s\", the prototype's \"%s\"", i, hs[i].verb, h->verb);
		J(!strcmp(h->act, i ? "ok" : "back"), "hint %u's action", i);
		J(fabs(h->prompt.x - box_x[i]) <= tol && NEAR(h->prompt.y + dy, UI_HINT_Y), "hint %u's prompt at x %d, the prototype's "
		  "%.2f (tolerance %.3f)", i, box_x[i], h->prompt.x, tol);
	}

	/* the pixels: inside each box away from its corners and text, and just outside it */
	draw8(c, &m, th);
	int worst = 0;
	const struct pcol veil = stack(th, NULL, 0);
	const struct ui_tok focus = th->focus;
	const struct pcol on = stack(th, &focus, 1);
	const struct pcol glass = stack(th, &th->glass, 1);
	const struct pcol line = stack(th, &th->line, 1);
	const struct ui_tok pe[2] = { th->glass, th->line };
	const struct pcol pedge = stack(th, pe, 2);
	const struct ui_tok pd[2] = { th->glass, th->ink };
	const struct pcol dot = stack(th, pd, 2);
	const struct pcol disc = stack(th, &th->glass_strong, 1);
#define PX(x, y, col, nb, what) J(px_is(img, W, (int)lround(x), (int)lround(y), (col).rgb, (col).a, (nb), &worst), "%s at (%ld, %ld)", what, \
	lround(x), lround(y))
	const double cy = p->cat.y + dy + p->cat.h / 2;
	PX(p->cat.x + 6, cy, line, 2, "the category's fill");
	PX(p->cat.x - 3, cy, veil, 1, "the veil left of the category");
	for (unsigned i = 0; i < p->nrow; i++) {
		if (m.view != HM_ASK && i != 0 && i != p->nrow - 1)
			continue;               /* the prototype's Go to Home and Settings are not the M3 rows */
		const struct pbox b = p->row[i].box;
		const double y = b.y + dy + b.h / 2, x = b.x;
		/* the drawing's row of the same role (over the M3 rows, the last moves up by the rows it lacks) */
		const double ry = m.view == HM_ASK || i == 0 ? y : y - (double)(p->nrow - 1u - hm_rows_between(&m, HM_ROW_RESUME, HM_ROW_CLOSE)) * step;
		PX(x + 6, ry, p->row[i].focused ? on : glass, 2, p->row[i].focused ? "the focused row's fill" : "a row's fill");
		PX(x - 3, ry, veil, 1, "the veil between a row and its ring");
		PX(x - 8, ry, p->row[i].focused ? on : veil, 2, p->row[i].focused ? "the focus ring" : "no ring on a rest row");
	}
	const double py = p->panel.y + dy + 320;
	PX(p->panel.x + 6, py, glass, 2, "the panel's fill");
	PX(p->panel.x, py, pedge, 3, "the panel's edge");
	PX(p->panel.x - 2, py, veil, 1, "the veil left of the panel");
	PX(p->srcdot.x + 6, p->srcdot.y + dy + 6, dot, 3, "the source's dot");
	for (unsigned i = 0; i < HMD_NHINTS; i++)
		PX(box_x[i] + 4, UI_HINT_Y + 24 + dy, disc, 2, "a prompt's disc");
	/* the shapes (home.html ACTS, PADSET): Back's circle and the confirm's cross, every pixel */
	const unsigned hb = hint_shapes_bad(c, th, hs[0].verb, hs[1].verb, hint_ctl);
	J(!hb, "%u of 2 hints without their role's shape in its place", hb);
	if (hint_ctl)
		return bad && hb == HMD_NHINTS;
	if (!quiet)
		printf("        [%s] the pixels: largest difference %d / 255 (tolerance: 1 a blend)\n", p->name, worst);
#undef PX
#undef TOP
#undef BOX
#undef NEAR
#undef J
	return bad;
}

static void against_prototype(void)
{
	printf("== the drawing against the prototype (shell/design/measure/hmenu-1920.txt)\n");
	static struct pstate ps[PSTATES];
	const int n = proto_read("design/measure/hmenu-1920.txt", ps);
	if (n != PSTATES) {
		expect(false, "the measurements: design/measure/hmenu-1920.txt, four states (run from shell/)");
		return;
	}
	size_t alen = 0, rlen = 0;
	void *afn = read_all("font/ui.afn", &alen), *raw = read_all("font/ui.r8", &rlen);
	char err[128] = "";
	static struct ui_font font;
	if (!afn || !raw || ui_font_parse(&font, afn, alen, err, sizeof err) || rlen != (size_t)font.h->atlas_w * font.h->atlas_h) {
		expect(false, "the font");
		free(afn);
		free(raw);
		return;
	}
	font.atlas = raw;
	uint32_t *img = malloc((size_t)UI_GRID_W * UI_GRID_H * sizeof *img);
	struct canvas c = { .px8 = img, .pitch8 = UI_GRID_W, .w = UI_GRID_W, .h = UI_GRID_H, .font = &font };
	static const char *const what[PSTATES] = {
		"the rows on Resume: the boxes, the texts' lines, the hints and the pixels as the prototype's",
		"the rows on Close title: the same, Close title on the rule (24 apart) and focused",
		"the question on Keep playing: its line, the answers' boxes, the hints (Back, Keep playing)",
		"the question on Close title: the same, the hint Close",
	};
	int seen = 0, swapped = 0, moved = 0;
	for (unsigned k = 0; k < PSTATES; k++) {
		expect(proto_judge(&ps[k], k, &c, img, 0, 0, false) == 0, what[k]);
		seen += proto_judge(&ps[k], k, &c, img, 8, 0, true) > 0;
		swapped += proto_judge(&ps[k], k, &c, img, 0, HINT_J_SWAP, true) > 0;
		moved += proto_judge(&ps[k], k, &c, img, 0, HINT_J_MOVED, true) > 0;
	}
	printf("== controls of the prototype's judge (each must fail)\n");
	expect(seen == PSTATES, "control: every measured box moved 8 px down is seen in all four states");
	expect(swapped == PSTATES, "control: the circle and the cross looked for in each other's place are seen in all four states");
	expect(moved == PSTATES, "control: the shapes looked for one pixel left are seen in all four states");
	free(img);
	free(afn);
	free(raw);
}

/* ---- previews: the menu over a stand-in picture (sand to sea), as the display composes the plane ---- */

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

static void opacity_panel_source(void)
{
	printf("== the HUD opacity row's panel\n");
	size_t alen = 0, rlen = 0;
	void *afn = read_all("font/ui.afn", &alen), *raw = read_all("font/ui.r8", &rlen);
	char err[128] = "";
	static struct ui_font font;
	if (!afn || !raw || ui_font_parse(&font, afn, alen, err, sizeof err)) {
		expect(false, "the launcher's font for the opacity panel check");
		free(afn);
		free(raw);
		return;
	}
	font.atlas = raw;
	/* The HUD opacity row's panel has no source line (the author, 2026-12-18: the value is the launcher's
	 * own, shown without a source in Settings too): the dot's centre is the panel's plain fill there,
	 * the same as a point further right on that line; control: the HUD row's panel still has its dot. */
	{
		const int text_x = SET_PREV_X + SET_PREV_BORDER + SET_PREV_PAD;
		const int src_top = SET_PREV_Y + SET_PREV_H - SET_PREV_BORDER - SET_SRC_BOT - (int)ui_styles[UI_LABEL].line;
		const int dx = text_x + PS_DOT_D / 2, dy = src_top + (int)ui_styles[UI_LABEL].line / 2;
		const int fx = SET_PREV_X + SET_PREV_W - SET_PREV_BORDER - SET_PREV_PAD - 4;
		uint32_t dot[3], fill[3];
		for (unsigned k = 0; k < 3; k++) {      /* 0: the opacity row focused, 1: the HUD row (control), 2: the
		                                         * opacity row with its panel drawn again with the source on (control) */
			uint32_t *img = malloc((size_t)1920 * UI_GRID_H * sizeof *img);
			struct canvas c = { .px8 = img, .pitch8 = 1920, .w = 1920, .h = UI_GRID_H, .font = &font };
			struct home_menu m;
			uint64_t t = 0;
			proto_menu(&m, 0);
			press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
			if (k != 1)
				press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
			snprintf(m.title, sizeof m.title, "%s", "Title");
			draw8(&c, &m, &ui_themes[UI_AURORA]);
			if (k == 2) {
				const struct hmd_grid g = { 0, UI_GRID_H };
				hmd_panel(&c, &g, hmd_row_names[HM_ROW_HUD_OPACITY], hmd_notes[HM_ROW_HUD_OPACITY],
				          &ui_themes[UI_AURORA], true);
			}
			dot[k] = img[(size_t)dy * 1920 + (size_t)dx];
			fill[k] = img[(size_t)dy * 1920 + (size_t)fx];
			free(img);
		}
		expect(dot[0] == fill[0], "the HUD opacity row's panel: no source line (the dot's place is the panel's fill)");
		expect(dot[1] != fill[1], "control: the HUD row's panel keeps its source dot, so the check sees one");
		expect(dot[2] != fill[2], "control: the opacity row's panel drawn with its source line is seen");
	}
	free(afn);
	free(raw);
}

/* ---- the frame-rate cap row's drawing ---- */

/* The labels of rate_cap_text.h, or a control's: 1 the rate truncated (59.94 Hz / 2 -> 29), 2 the refresh ignored
 * (always 60 Hz's). */
static void cap_label(unsigned ctl, unsigned v, double hz, char *out, size_t n)
{
	if (ctl == 1 && v && v < RCAP_N)
		snprintf(out, n, "%u fps", (unsigned)((hz > 0 ? hz : 60.0) / (v + 1)));
	else
		rcap_text(v, ctl == 2 ? 60.0 : hz, out, n);
}
static bool cap_labels(unsigned ctl, bool say)
{
	static const struct { double hz; const char *v[3]; } k[] = {
		{ 60.0, { "Off", "30 fps", "20 fps" } }, { 59.94, { "Off", "30 fps", "20 fps" } },
		{ 120.0, { "Off", "60 fps", "40 fps" } }, { 144.0, { "Off", "72 fps", "48 fps" } },
		{ 75.0, { "Off", "38 fps", "25 fps" } }, { 0.0, { "Off", "30 fps", "20 fps" } },
	};
	bool ok = !strcmp(hmd_row_names[HM_ROW_RATE_CAP], "Frame rate cap");
	for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
		for (unsigned v = 0; v < RCAP_N; v++) {
			char got[32];
			cap_label(ctl, v, k[i].hz, got, sizeof got);
			const bool one = !strcmp(got, k[i].v[v]);
			if (!one && say)
				printf("        %.2f Hz, value %u: \"%s\", expected \"%s\"\n", k[i].hz, v, got, k[i].v[v]);
			ok &= one;
		}
	return ok;
}

static bool cap_font(struct ui_font *font, void **afn, void **raw)
{
	size_t alen = 0, rlen = 0;
	char err[128] = "";
	*afn = read_all("font/ui.afn", &alen);
	*raw = read_all("font/ui.r8", &rlen);
	if (!*afn || !*raw || ui_font_parse(font, *afn, alen, err, sizeof err) || rlen != (size_t)font->h->atlas_w * font->h->atlas_h)
		return false;
	font->atlas = *raw;
	return true;
}

/* The pixel at grid (x, y) of a 1920 x 1080 drawing against a token over the veil. */
static bool cap_px(const uint32_t *img, int x, int y, const struct ui_tok *t)
{
	const struct pcol c = stack(&ui_themes[UI_AURORA], t, t ? 1 : 0);
	int worst = 0;
	return px_is(img, UI_GRID_W, x, y, c.rgb, c.a, 2, &worst);
}

static void cap_drawing(void)
{
	printf("== the frame-rate cap row's drawing (launcher/home_menu_draw.h)\n");
	expect(cap_labels(0, true), "the row's name \"Frame rate cap\"; its values Off / 30 / 20 fps at 60 and 59.94 Hz, "
	       "60 / 40 at 120, 72 / 48 at 144, 38 / 25 at 75 (a half up), 60 Hz's at an unknown refresh (0)");
	expect(!cap_labels(1, false), "control: the rate truncated (59.94 Hz -> 29 fps) is seen");
	expect(!cap_labels(2, false), "control: the refresh ignored (120 Hz still 30 fps) is seen");

	static struct ui_font font;
	void *afn = NULL, *raw = NULL;
	if (!cap_font(&font, &afn, &raw)) {
		expect(false, "the font: font/ui.afn and font/ui.r8 (run from shell/ after make)");
		free(afn);
		free(raw);
		return;
	}
	const unsigned W = UI_GRID_W, H = UI_GRID_H;
	uint32_t *a = malloc((size_t)W * H * sizeof *a), *b = malloc((size_t)W * H * sizeof *b);
	struct canvas ca = { .px8 = a, .pitch8 = W, .w = W, .h = H, .font = &font };
	struct canvas cb = { .px8 = b, .pitch8 = W, .w = W, .h = H, .font = &font };
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	const int row_h = 2 * SET_ROW_PAD_Y + (int)ui_styles[UI_BODY].line;
	struct home_menu m, n;
	uint64_t t = 0;

	/* the value is the state's: 30 fps and 20 fps differ only inside the row's value box (right of its label) */
	home_menu_draw_hz(60.0);
	cap_menu(&m, 0, true, CAP_ID, 1, &t);
	cap_focus(&m, &t);
	n = m;
	n.rate_cap = 2;
	draw8(&ca, &m, th);
	draw8(&cb, &n, th);
	const int top = hmd_row_top(&m, HM_ROW_RATE_CAP), right = SET_ROWS_X + SET_ROW_W - SET_ROW_PAD_X;
	const int vw = cv_tw(&font, UI_BODY, "30 fps") > cv_tw(&font, UI_BODY, "20 fps") ? cv_tw(&font, UI_BODY, "30 fps")
	                                                                                  : cv_tw(&font, UI_BODY, "20 fps");
	const int bx0 = right - vw - 2, bx1 = right + 2, by0 = top, by1 = top + row_h;
	unsigned in = 0, out = 0;
	for (unsigned y = 0; y < H; y++)
		for (unsigned x = 0; x < W; x++)
			if (a[(size_t)y * W + x] != b[(size_t)y * W + x]) {
				const bool inside = (int)x >= bx0 && (int)x < bx1 && (int)y >= by0 && (int)y < by1;
				in += inside;
				out += !inside;
			}
	printf("        30 fps against 20 fps: %u pixels differ inside the value box (%d..%d, %d..%d), %u outside\n", in, bx0,
	       bx1, by0, by1, out);
	expect(in > 0 && out == 0, "the row's value drawn from the state (30 fps / 20 fps), right-aligned in the row, "
	       "nothing else changed");
	n = m;
	n.hud = (m.hud + 1) % HM_HUD_LEVELS;
	draw8(&cb, &n, th);
	out = 0;
	for (unsigned y = 0; y < H; y++)
		for (unsigned x = 0; x < W; x++)
			out += a[(size_t)y * W + x] != b[(size_t)y * W + x] &&
			       !((int)x >= bx0 && (int)x < bx1 && (int)y >= by0 && (int)y < by1);
	expect(out > 0, "control: a change outside the cap's value (the HUD level) is seen by the same comparison");
	struct hmd_hint hs[HMD_NHINTS];
	hmd_hint_verbs(&m, hs);
	expect(!strcmp(hs[1].verb, "Change"), "the hint on the cap row: Change");

	/* the rows' places: with the row, it sits under HUD position and Close title under it; without it (no page),
	 * Close title moves up into its place and nothing is drawn where it was */
	const struct ui_tok glass = th->glass;
	cap_menu(&m, 0, true, CAP_ID, 0, &t);
	draw8(&ca, &m, th);
	const int x = SET_ROWS_X + 6, cap_y = hmd_row_top(&m, HM_ROW_RATE_CAP) + row_h / 2,
	          close_y = hmd_row_top(&m, HM_ROW_CLOSE) + row_h / 2;
	expect(cap_px(a, x, cap_y, &glass) && cap_px(a, x, close_y, &glass) &&
	       hmd_row_top(&m, HM_ROW_RATE_CAP) == hmd_row_top(&m, HM_ROW_HUD_POSITION) + row_h + SET_GAP,
	       "with the row: the cap's glass under HUD position, Close title's under it");
	bool absent[2];
	for (unsigned k = 0; k < 2; k++) {      /* 1: the control, the row drawn though there is no page */
		cap_menu(&n, k ? HM_CTL_CAP_ANY : 0, false, CAP_ID, 0, &t);
		draw8(&cb, &n, th);
		const int ny = hmd_row_top(&n, HM_ROW_CLOSE) + row_h / 2;
		absent[k] = ny == cap_y + HMD_APART && cap_px(b, x, ny, &glass) && cap_px(b, x, close_y, NULL);
	}
	expect(absent[0], "without the row: Close title in the cap's place (24 apart), the veil where it was");
	expect(!absent[1], "control: the row drawn without a page is seen");

	/* the panel: the row's name, no source line (the dot's place is the panel's fill, as the opacity row's) */
	{
		const int text_x = SET_PREV_X + SET_PREV_BORDER + SET_PREV_PAD;
		const int src_top = SET_PREV_Y + SET_PREV_H - SET_PREV_BORDER - SET_SRC_BOT - (int)ui_styles[UI_LABEL].line;
		const int dx = text_x + PS_DOT_D / 2, dy = src_top + (int)ui_styles[UI_LABEL].line / 2;
		const int fx = SET_PREV_X + SET_PREV_W - SET_PREV_BORDER - SET_PREV_PAD - 4;
		cap_menu(&m, 0, true, CAP_ID, 1, &t);
		cap_focus(&m, &t);
		draw8(&ca, &m, th);
		const bool none = a[(size_t)dy * W + dx] == a[(size_t)dy * W + fx];
		press(&m, ARIEL_PAD_BUTTON_UP, &t);
		press(&m, ARIEL_PAD_BUTTON_UP, &t);
		press(&m, ARIEL_PAD_BUTTON_UP, &t);
		press(&m, ARIEL_PAD_BUTTON_UP, &t);       /* the HUD row: its panel has the source */
		draw8(&ca, &m, th);
		expect(none, "the cap row's panel: no source line (a launcher value)");
		expect(a[(size_t)dy * W + dx] != a[(size_t)dy * W + fx], "control: the HUD row's panel keeps its source dot");
	}
	home_menu_draw_hz(0);
	free(a);
	free(b);
	free(afn);
	free(raw);
}

static void previews(const char *dir)
{
	printf("== the previews (the menu over a stand-in picture)\n");
	size_t alen = 0, rlen = 0;
	void *afn = read_all("font/ui.afn", &alen), *raw = read_all("font/ui.r8", &rlen);
	char err[128] = "";
	static struct ui_font font;
	if (!afn || !raw || ui_font_parse(&font, afn, alen, err, sizeof err)) {
		free(afn);
		free(raw);
		return;
	}
	font.atlas = raw;
	static const struct { unsigned W, H, k; const char *name; } pv[] = {
		{ 1920, 1080, 0, "menu-resume" }, { 1920, 1080, 1, "menu-close" }, { 1920, 1080, 2, "menu-ask-keep" },
		{ 1920, 1080, 3, "menu-ask-close" }, { 2560, 1080, 0, "menu-resume-2560" }, { 1920, 1080, 4, "menu-opacity-80" },
		{ 2560, 1080, 4, "menu-opacity-80-2560" }, { 2560, 1080, 5, "menu-hud-size-2560" },
		{ 2560, 1080, 6, "menu-hud-position-2560" }, { 1920, 1080, 7, "menu-rate-cap-30-1920x1080" },
		{ 2560, 1440, 7, "menu-rate-cap-30-2560x1440" },
	};
	home_menu_draw_hz(60.0);
	for (size_t i = 0; i < sizeof pv / sizeof pv[0]; i++) {
		uint32_t *img = malloc((size_t)pv[i].W * pv[i].H * sizeof *img);
		struct canvas c = { .px8 = img, .pitch8 = pv[i].W, .w = pv[i].W, .h = pv[i].H, .font = &font };
		struct home_menu m;
		if (pv[i].k == 7) {     /* the frame-rate cap row focused at 30 fps (60 Hz) */
			uint64_t t = 0;
			proto_menu(&m, 0);
			m.rate_cap = 1;
			for (unsigned r = 0; r < HM_ROW_RATE_CAP; r++)
				press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
		} else if (pv[i].k == 5 || pv[i].k == 6) {     /* the HUD's size or position row focused (Medium, Top left) */
			uint64_t t = 0;
			proto_menu(&m, 0);
			for (unsigned r = 0; r < (pv[i].k == 5 ? HM_ROW_HUD_SIZE : HM_ROW_HUD_POSITION); r++)
				press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
		} else if (pv[i].k == 4) {     /* the HUD's opacity row focused, one step down: 80 % */
			uint64_t t = 0;
			proto_menu(&m, 0);
			press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
			press(&m, ARIEL_PAD_BUTTON_DOWN, &t);
			press(&m, ARIEL_PAD_BUTTON_LEFT, &t);
		} else
			proto_menu(&m, pv[i].k);
		snprintf(m.title, sizeof m.title, "%s", "Ghost of Tsushima Director's Cut");
		draw8(&c, &m, &ui_themes[UI_AURORA]);
		preview(dir, pv[i].name, img, pv[i].W, pv[i].H);
		free(img);
	}
	free(afn);
	free(raw);
}

int main(int argc, char **argv)
{
	rules();
	printf("== the status page (system/libs/frame_ring.h)\n");
	expect(page_told(0), "ARIEL_SYS_UI_OVERLAID while the menu is up, 0 after; the HUD level written and kept");
	printf("== over Home with the title kept open (sdk/PROPOSAL-home-with-title-open.md 3A)\n");
	home_session(0, true);
	expect(page_on_home(0), "the page: overlaid while the title is behind Home, the menu up or not; 0 once back");
	printf("== the left stick as the D-pad (hm_stick_dirs)\n");
	stick_session(HM_STICK_OFF, true);

	cap_rules();
	drawing();
	against_prototype();
	opacity_panel_source();
	cap_drawing();
	if (argc == 3 && !strcmp(argv[1], "--png"))
		previews(argv[2]);

	printf("== controls (each check must fail)\n");
	expect(!keep_playing_resumes(HM_CTL_ASK_ANY), "control: Cross on Keep playing closing the title is seen");
	expect(!held_at_opening_ignored(HM_CTL_LEVEL), "control: a held Cross counted again is seen");
	expect(!page_told(HM_CTL_NO_FLAG), "control: the page not told is seen");
	expect(!home_session(HM_CTL_NO_WHERE, false), "control: Home's rules as the title's (a dismissal resumes) is seen");
	expect(!page_on_home(HM_CTL_NO_WHERE), "control: the title behind Home told it is not overlaid is seen");
	expect(!stick_session(HM_STICK_ON, false), "control: the stick released at 64 (no hysteresis), the jitter counted again, is seen");
	expect(!cap_absent(HM_CTL_CAP_ANY), "control: the frame-rate cap row with no page or no id is seen");
	expect(!cap_order(false), "control: the order check on a menu with no cap row fails");
	expect(!cap_left_right(HM_CTL_CAP_WRAP), "control: the cap's Left / Right wrapping past Off and the last is seen");
	expect(!cap_cross(HM_CTL_CAP_STOP), "control: the cap's Cross stopping at the last (no wrap) is seen");
	expect(!cap_event(HM_CTL_CAP_HUD_EV), "control: the cap's change told as HM_EV_HUD (not stored) is seen");
	expect(!cap_apply(HM_CTL_CAP_NO_PUBLISH), "control: the cap stored but not published into the page is seen");
	expect(!cap_live(HM_CTL_CAP_NO_LOAD), "control: an opening that does not read the value is seen");
	expect(!cap_live(HM_CTL_CAP_STORED), "control: the stored value shown though the page holds the live one is seen");
	expect(!auto_downs(true), "control: the old script's two fixed Downs (not on Close title) is seen");

	printf("%s %d failure(s)\n", fails ? "[FAIL]" : "[ok]", fails);
	return fails ? 1 : 0;
}
