/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the right stick moves a title's on-screen keyboard
 * (sdk/PROPOSAL-osk-move.md 1A to 4A; DESIGN.md "On-screen keyboard", "Moving it"). THE UI TRACK'S
 * FILE. The rules alone: no device, no drawing, no clock of its own. The caller (launcher.c title_loop
 * and dialog_turn) gives every pad state and, once a turn, the time; launcher/osk_draw.h draws the panel
 * at the place this gives (struct osk_view dx, dy). shell/osk_move_test runs it on the CPU.
 *
 * The place is how far the player moved the panel from its form's default (oskd_geo: the bottom
 * centre), in design-grid px. The two compact forms stand on the same bottom line, so one kept place
 * keeps the keys where they were when a field (with its head) follows a panel of keys. A place is
 * clamped to the form when it is used, and what the player left is not lost by it: a field that
 * had to come down from the top edge for its head leaves the next panel of keys where it was.
 *
 * Approved (2A, 3A, 4A): nothing within the still zone (below; radial, from the rest value 128); past it the speed grows with the tilt, to OSKM_SPEED px a second at full
 * tilt, a diagonal no faster than an axis; OSKM_MARGIN px kept at the four edges of the screen (a wider
 * mode's too); R3 pressed while the stick is out of the still zone does nothing, held or not, until it is
 * pressed again; the place kept until the title closes. OSKD_NAME never comes here.
 * Ariel's own (no source for a PS5's): all of the above, and
 *   still zone the larger of the pad's dead zone (ariel_pad_get_info dead_zone_right: 0 on the board's own pad)
 *              and OSKM_DEAD, so that the nudge of a click on R3 is no tilt on any pad;
 *   full tilt  127 from rest, what the stick reaches on both sides of 128;
 *   late turn  one turn moves for OSKM_STEP_MS at most (60 px at full tilt), so a loop that stood still
 *              does not make the panel leap;
 *   whole px   the place is kept with its fraction and given rounded: a slow tilt still moves.
 *
 * Controls of osk_move_test only (m->ctl): OSKM_CTL_NO_DEAD (no still zone), OSKM_CTL_PAD_DEAD (the pad's dead
 * zone alone), OSKM_CTL_FLAT (full speed at
 * any tilt), OSKM_CTL_SQUARE (each axis by itself: a faster diagonal), OSKM_CTL_NO_CAP (a late turn moves
 * for all of its time), OSKM_CTL_NO_FRACTION (the fraction dropped each turn), OSKM_CTL_NO_EDGE (no
 * clamp), OSKM_CTL_NO_FIT (a kept place not clamped to another form), OSKM_CTL_R3_ACTS (R3 passed on while
 * tilted), OSKM_CTL_R3_LATE (R3 held back only while tilted: it acts when the stick returns),
 * OSKM_CTL_FORGET (the place dropped when the keyboard goes), OSKM_CTL_KEEP (kept for the next title),
 * OSKM_CTL_NO_OWNER (moves with no keyboard, or under the Home menu).
 */
#ifndef ARIEL_LAUNCHER_OSK_MOVE_H
#define ARIEL_LAUNCHER_OSK_MOVE_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "ariel/pad.h"
#include "layout.h"

enum { OSKM_CTL_NO_DEAD = 1u << 0, OSKM_CTL_FLAT = 1u << 1, OSKM_CTL_SQUARE = 1u << 2, OSKM_CTL_NO_CAP = 1u << 3,
       OSKM_CTL_NO_FRACTION = 1u << 4, OSKM_CTL_NO_EDGE = 1u << 5, OSKM_CTL_NO_FIT = 1u << 6, OSKM_CTL_R3_ACTS = 1u << 7,
       OSKM_CTL_R3_LATE = 1u << 8, OSKM_CTL_FORGET = 1u << 9, OSKM_CTL_KEEP = 1u << 10, OSKM_CTL_NO_OWNER = 1u << 11,
       OSKM_CTL_PAD_DEAD = 1u << 12 };
enum { OSKM_SPEED = 1200,       /* grid px a second at full tilt (2A) */
       OSKM_MARGIN = 48,        /* grid px to each edge of the screen (2A; oskd_geo's at the bottom) */
       OSKM_DEAD = 34,          /* the still zone's least, of 127: XInput.h XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE, 8689
                                 * of 32767 (8689 x 127 / 32767 = 33.7, rounded up) */
       OSKM_FULL = 127,         /* full tilt, from the rest value (Ariel's own) */
       OSKM_STEP_MS = 50 };     /* the longest time one turn moves for (Ariel's own) */

/* A form's default box in the grid (osk_draw.h oskd_geo's x, y, w, h). */
struct osk_move_box { int x, y, w, h; };

struct osk_move {
	double x, y;            /* the place: from the form's default, grid px, with its fraction */
	int left, right, bottom;        /* the screen's edges in the grid (the top is 0) */
	uint8_t sx, sy, dead;   /* the last state's right stick and the pad's dead zone */
	uint64_t last_ns;       /* the last turn (0: none yet) */
	bool r3, r3_off;        /* R3 was down in the last state; this press of it does nothing */
	unsigned ctl;
};

/* A new title on a w x h screen: the default place. The grid on it as osk_draw's: fitted to the
 * screen (layout.h ui_grid_h), centred on a wider mode; on a narrower one the panel stays in the
 * grid (its top 0, its foot UI_GRID_H: the bands over and under it are not the grid's). */
static inline void osk_move_title(struct osk_move *m, unsigned w, unsigned h)
{
	const struct osk_move was = *m;
	*m = (struct osk_move){ .sx = ARIEL_PAD_STICK_REST, .sy = ARIEL_PAD_STICK_REST, .ctl = was.ctl };
	const unsigned gh = ui_grid_h(w, h);
	const long gw = gh ? (long)w * UI_GRID_H / (long)gh : UI_GRID_W;
	const long side = gw > UI_GRID_W ? (gw - UI_GRID_W) / 2 : 0;
	m->left = (int)-side;
	m->right = (int)(gw > UI_GRID_W ? UI_GRID_W + side : gw);
	m->bottom = UI_GRID_H;
	if (m->ctl & OSKM_CTL_KEEP)
		m->x = was.x, m->y = was.y;
}

/* How far the stick is past the still zone, 0 at rest to 1 at full tilt, and its direction. */
static inline double osk_move_tilt(const struct osk_move *m, double *ux, double *uy)
{
	const double x = (double)m->sx - ARIEL_PAD_STICK_REST, y = (double)m->sy - ARIEL_PAD_STICK_REST;
	const double r = sqrt(x * x + y * y);
	const double dead = (m->ctl & OSKM_CTL_NO_DEAD) ? 0
	                  : m->dead > OSKM_DEAD || (m->ctl & OSKM_CTL_PAD_DEAD) ? m->dead : OSKM_DEAD;
	*ux = *uy = 0;
	if (r <= dead || dead >= OSKM_FULL)
		return 0;
	*ux = x / r;
	*uy = y / r;
	const double t = (r - dead) / (OSKM_FULL - dead);
	return t > 1 || (m->ctl & OSKM_CTL_FLAT) ? 1 : t;
}

/* One state read, the keyboard's or not: the buttons (ARIEL_PAD_BUTTON_*), the right stick and the
 * pad's dead_zone_right. The buttons for osk_pad_acts: R3 taken out of a press made while the stick was
 * tilted, for as long as it is held. */
static inline uint32_t osk_move_state(struct osk_move *m, uint32_t buttons, uint8_t rx, uint8_t ry, uint8_t dead)
{
	m->sx = rx;
	m->sy = ry;
	m->dead = dead;
	double ux, uy;
	const bool tilted = osk_move_tilt(m, &ux, &uy) > 0, r3 = buttons & ARIEL_PAD_BUTTON_R3;
	if (!r3)
		m->r3_off = false;
	else if (!m->r3 || (m->ctl & OSKM_CTL_R3_LATE))
		m->r3_off = tilted && !(m->ctl & OSKM_CTL_R3_ACTS);
	m->r3 = r3;
	return m->r3_off ? buttons & ~ARIEL_PAD_BUTTON_R3 : buttons;
}

/* The loop starts, or is back from Home, with this state: an R3 already down does nothing until pressed
 * again (osk_pad.h "held"), and the time away is no turn. */
static inline void osk_move_enter(struct osk_move *m, uint32_t buttons, uint8_t rx, uint8_t ry, uint8_t dead)
{
	osk_move_state(m, buttons, rx, ry, dead);
	m->r3_off = m->r3;
	m->last_ns = 0;
}

static inline double osk_move_clamp(double v, int lo, int hi)
{
	return v > hi ? (hi < lo ? lo : hi) : v < lo ? lo : v;
}

/* (x, y) kept inside the screen's margins for a form. */
static inline void osk_move_fit(const struct osk_move *m, const struct osk_move_box *b, double *x, double *y)
{
	if (m->ctl & OSKM_CTL_NO_EDGE)
		return;
	*x = osk_move_clamp(*x, m->left + OSKM_MARGIN - b->x, m->right - OSKM_MARGIN - b->w - b->x);
	*y = osk_move_clamp(*y, OSKM_MARGIN - b->y, m->bottom - OSKM_MARGIN - b->h - b->y);
}

/* The place of form b, whole grid px from its default (struct osk_view dx, dy). */
static inline void osk_move_place(const struct osk_move *m, const struct osk_move_box *b, int *dx, int *dy)
{
	double x = m->x, y = m->y;
	if (!(m->ctl & OSKM_CTL_NO_FIT))
		osk_move_fit(m, b, &x, &y);
	*dx = (int)floor(x + 0.5);
	*dy = (int)floor(y + 0.5);
}

/* One turn at `now` (CLOCK_MONOTONIC ns), every turn, a new state or not: the stick's last state moves the
 * panel of form b while owner (the keyboard is up and the Home menu is not). True when the place,
 * in whole px, changed: draw it again. */
static inline bool osk_move_turn(struct osk_move *m, bool owner, const struct osk_move_box *b, uint64_t now)
{
	uint64_t dt = m->last_ns && now > m->last_ns ? now - m->last_ns : 0;
	const uint64_t cap = OSKM_STEP_MS * 1000000ull;
	m->last_ns = now;
	if (!owner && !(m->ctl & OSKM_CTL_NO_OWNER)) {
		if (m->ctl & OSKM_CTL_FORGET)
			m->x = m->y = 0;
		return false;
	}
	if (dt > cap && !(m->ctl & OSKM_CTL_NO_CAP))
		dt = cap;
	double ux, uy;
	const double t = osk_move_tilt(m, &ux, &uy);
	if (t <= 0 || !dt)
		return false;
	int x0, y0, x1, y1;
	osk_move_place(m, b, &x0, &y0);
	if (m->ctl & OSKM_CTL_SQUARE)
		ux = ux > 0 ? 1 : ux < 0 ? -1 : 0, uy = uy > 0 ? 1 : uy < 0 ? -1 : 0;
	const double step = t * OSKM_SPEED * ((double)dt / 1e9);
	osk_move_fit(m, b, &m->x, &m->y);       /* from where the panel is seen */
	m->x += ux * step;
	m->y += uy * step;
	osk_move_fit(m, b, &m->x, &m->y);
	if (m->ctl & OSKM_CTL_NO_FRACTION)
		m->x = trunc(m->x), m->y = trunc(m->y);
	osk_move_place(m, b, &x1, &y1);
	return x1 != x0 || y1 != y0;
}

#endif
