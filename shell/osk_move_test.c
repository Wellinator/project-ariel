/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the right stick moving a title's keyboard, on the CPU (launcher/osk_move.h with the
 * forms of launcher/osk_draw.h and the map of launcher/osk_pad.h). sdk/PROPOSAL-osk-move.md step 1.
 *
 * Cases, a turn every 10 ms (title_loop's) unless said, 1920 x 1080 unless said:
 *  1. the still zone (34 of 127, OSKM_DEAD, with the DualShock 4's dead zone of 10): at its edge nothing moves,
 *     also on a diagonal just inside the circle; one past it moves; a pad whose own dead zone is larger (50):
 *     its own.
 *  2. the speed over 0.2 s: full tilt 240 px (1200 a second), 58 of the 93 past the still zone that part of
 *     it; both ends of the axis (0 and 255) the same; a full diagonal 240 along it, not on each axis.
 *  3. the slowest tilt (one past the still zone, 0.13 px a turn) still arrives: its fraction is kept, and
 *     only the turns that change a whole px ask for a drawing.
 *  4. a late turn (1 s) moves 60 px at most; the first turn of all moves nothing.
 *  5. the four edges, each form, at 1920 and 2560 wide and 4:3: held against each, the panel stands
 *     exactly 48 px inside the screen, and asks for no more drawings.
 *  6. a panel of keys left at the top: a field (96 taller) opens inside the edge, and the panel of
 *     keys after it is where it was left; untouched, each form is at its own default.
 *  7. R3 through osk_pad_acts: at rest the accents; pressed while tilted nothing, nor when the stick
 *     returns with R3 held; pressed again at rest the accents. Pressed at rest and then tilted: once.
 *     Held when the loop is entered: nothing until pressed again.
 *  8. no owner (no keyboard, or the Home menu): no move; the stick still tilted when the keyboard is there
 *     moves it on its first turn, by that turn's time alone.
 *  9. the place kept while no keyboard is up and through osk_move_enter (back from Home, whose time away
 *     moves nothing); a new title at the default.
 * 10. a pad whose dead zone is reported as 0 (the board's, sdk/src/pad.c XPAD_G5_DEAD_ZONE) 20 from rest: no
 *     move, and R3 acts.
 *
 * Controls, each must make the run fail in its case: every OSKM_CTL_* of osk_move.h.
 *
 * Exit: 0 every check passes and every control fails where it must, 1 otherwise.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "launcher/osk_draw.h"
#include "launcher/osk_move.h"
#include "launcher/osk_pad.h"

#define MS 1000000ull
#define DEAD 10u        /* sdk/src/pad.c DS4_DEAD_ZONE_RIGHT */
#define Z OSKM_DEAD     /* the still zone of a pad whose dead zone is smaller */
#define R3 ARIEL_PAD_BUTTON_R3

static bool verbose;
static int checks, failed;
static unsigned cases;          /* bit n: case n failed */

static void check(unsigned c, bool ok, const char *what)
{
	checks++;
	if (!ok) {
		failed++;
		cases |= 1u << c;
	}
	if (verbose)
		printf("%s %u: %s\n", ok ? "[ok]  " : "[FAIL]", c, what);
}

static struct osk_move M;
static uint64_t T;
static unsigned draws;          /* the turns that asked for a drawing */

static struct osk_move_box box(enum oskd_form f)
{
	const struct oskd_geo g = oskd_geo(f);
	return (struct osk_move_box){ g.x, g.y, g.w, g.h };
}

static void title(unsigned w, unsigned h)
{
	osk_move_title(&M, w, h);
	draws = 0;
	T += 10 * MS;
	const struct osk_move_box b = box(OSKD_FIELD);
	osk_move_turn(&M, false, &b, T);
}

static void stick(int x, int y, unsigned dead) { osk_move_state(&M, 0, (uint8_t)x, (uint8_t)y, (uint8_t)dead); }

static bool turn(enum oskd_form f, bool owner, unsigned ms)
{
	const struct osk_move_box b = box(f);
	T += ms * MS;
	const bool r = osk_move_turn(&M, owner, &b, T);
	draws += r;
	return r;
}

static void turns(enum oskd_form f, unsigned n)
{
	for (unsigned i = 0; i < n; i++)
		turn(f, true, 10);
}

static bool at(enum oskd_form f, int x, int y)
{
	const struct osk_move_box b = box(f);
	int dx, dy;
	osk_move_place(&M, &b, &dx, &dy);
	return dx == x && dy == y;
}

static struct osk_pad PAD;
static enum osk_act a[OSKP_ACTS_MAX];

/* case 7: a state (buttons, the stick's x) through both, as title_loop does; the actions' count */
static unsigned feed(uint32_t b, int x)
{
	T += 10 * MS;
	return osk_pad_acts(&PAD, osk_move_state(&M, b, (uint8_t)x, 128, DEAD), true, T / MS, a);
}

/* the same buttons with the stick at x, then at x2 */
static unsigned feed2(uint32_t b, int x, int x2)
{
	const unsigned n = feed(b, x);
	return n + feed(b, x2);
}

static bool near(double v, double want) { return fabs(v - want) < 1e-6; }

static bool run(unsigned ctl, bool v)
{
	verbose = v;
	checks = failed = 0;
	cases = 0;
	memset(&M, 0, sizeof M);
	M.ctl = ctl;
	T = 1000 * MS;

	/* 1 */
	title(1920, 1080);
	stick(128 + Z, 128, DEAD);
	turns(OSKD_PANEL, 100);
	stick(128, 128 - Z, DEAD);
	turns(OSKD_PANEL, 100);
	stick(128 + 24, 128 - 24, DEAD);        /* 33.9 from rest */
	turns(OSKD_PANEL, 100);
	check(1, at(OSKD_PANEL, 0, 0) && !draws, "34 from rest on an axis and (24, 24), 1 s each: no move, no drawing");
	stick(128 + 25, 128 - 25, DEAD);        /* 35.4: outside the circle, inside on each axis */
	turns(OSKD_PANEL, 100);
	check(1, M.x > 1 && M.y < -1, "(25, 25), 35.4 from rest: it moves (the zone is a circle)");
	title(1920, 1080);
	stick(128 + 50, 128, 50);
	turns(OSKD_PANEL, 100);
	const bool rest = !draws;
	stick(128 + 51, 128, 50);
	turns(OSKD_PANEL, 100);
	check(1, rest && draws, "a pad with a dead zone of 50: 50 rests, 51 moves");

	/* 2 */
	title(1920, 1080);
	stick(255, 128, DEAD);
	turns(OSKD_PANEL, 20);
	const double right = M.x;
	title(1920, 1080);
	stick(0, 128, DEAD);
	turns(OSKD_PANEL, 20);
	check(2, near(right, 240) && near(M.x, -240), "full tilt right and left (255 and 0), 0.2 s: 240 px each");
	title(1920, 1080);
	stick(128 + Z + 58, 128, DEAD);         /* 58 of the 93 past the still zone */
	turns(OSKD_PANEL, 20);
	check(2, near(M.x, 240.0 * 58 / 93), "58 of the 93 past the still zone, 0.2 s: 240 x 58 / 93 px");
	title(1920, 1080);
	stick(128, 0, DEAD);
	turns(OSKD_PANEL, 40);
	check(2, near(M.x, 0) && near(M.y, -480), "full tilt up, 0.4 s: 480 px up");
	title(1920, 1080);
	stick(255, 1, DEAD);
	turns(OSKD_PANEL, 20);
	check(2, near(hypot(M.x, M.y), 240) && near(M.x, -M.y), "a full diagonal, 0.2 s: 240 px along it, not on each axis");

	/* 3 */
	title(1920, 1080);
	stick(128 + Z + 1, 128, DEAD);
	turns(OSKD_PANEL, 100);
	check(3, near(M.x, 1200.0 / 93) && at(OSKD_PANEL, 13, 0), "one past the still zone, 1 s: 12.9 px, drawn at 13");
	check(3, draws == 13, "of its 100 turns the 13 that changed a whole px asked for a drawing");

	/* 4 */
	title(1920, 1080);
	stick(255, 128, DEAD);
	turn(OSKD_PANEL, true, 1000);
	check(4, near(M.x, 60), "a turn 1 s late at full tilt: 60 px, not 1200");
	osk_move_title(&M, 1920, 1080);
	stick(255, 128, DEAD);
	turn(OSKD_PANEL, true, 10);
	check(4, near(M.x, 0), "the first turn of all: no time, no move");

	/* 5 */
	/* in grid px; 4:3: the grid fitted to the width (layout.h ui_grid_h: 810 lines, centred down), its own edges */
	static const struct { unsigned w, h; int l, r; } scr[] = { { 1920, 1080, 0, 1920 }, { 2560, 1080, -320, 2240 }, { 1440, 1080, 0, 1920 } };
	for (unsigned s = 0; s < 3; s++)
		for (unsigned f = OSKD_FIELD; f <= OSKD_PANEL; f++) {
			const struct osk_move_box b = box((enum oskd_form)f);
			static const int to[4][2] = { { 0, 128 }, { 255, 128 }, { 128, 0 }, { 128, 255 } };
			bool ok = true, quiet = true;
			for (unsigned d = 0; d < 4; d++) {
				title(scr[s].w, scr[s].h);
				stick(128, 0, DEAD);
				turns((enum oskd_form)f, 5);    /* off the bottom first */
				stick(to[d][0], to[d][1], DEAD);
				turns((enum oskd_form)f, 300);
				int dx, dy;
				osk_move_place(&M, &b, &dx, &dy);
				ok &= d == 0 ? b.x + dx == scr[s].l + 48 : d == 1 ? b.x + dx + b.w == scr[s].r - 48
				    : d == 2 ? b.y + dy == 48 : b.y + dy + b.h == 1080 - 48;
				draws = 0;
				turns((enum oskd_form)f, 20);
				quiet &= !draws;
			}
			char what[128];
			snprintf(what, sizeof what, "%u x %u, %s: 48 px from the left, right, top and bottom, then no drawing", scr[s].w,
			         scr[s].h, f == OSKD_FIELD ? "a field" : "the panel of keys");
			check(5, ok && quiet, what);
		}

	/* 6 */
	title(1920, 1080);
	const struct osk_move_box bf = box(OSKD_FIELD), bp = box(OSKD_PANEL);
	check(6, at(OSKD_FIELD, 0, 0) && at(OSKD_PANEL, 0, 0) && bf.y + bf.h == bp.y + bp.h,
	      "untouched: each form at its default, on one bottom line");
	stick(128, 0, DEAD);
	turns(OSKD_PANEL, 100);
	stick(128, 128, DEAD);
	int dx, dy;
	osk_move_place(&M, &bf, &dx, &dy);
	check(6, at(OSKD_PANEL, 0, 48 - bp.y) && bf.y + dy == 48, "the panel of keys left at the top: a field opens at 48, not above");
	turns(OSKD_FIELD, 10);
	check(6, at(OSKD_PANEL, 0, 48 - bp.y), "and the panel of keys after it is back at 48");

	/* 7 */
	{
		memset(&PAD, 0, sizeof PAD);
		title(1920, 1080);
		feed(0, 128);
		check(7, feed(R3, 128) == 1 && a[0] == OSK_ACCENT, "R3 at rest: the accents");
		check(7, feed2(R3, 255, 128) == 0, "then tilted and back with R3 held: nothing more");
		feed(0, 128);
		feed(0, 128 + Z);
		check(7, feed(R3, 128 + Z) == 1 && a[0] == OSK_ACCENT, "R3 with the stick at the still zone's edge: the accents");
		feed(0, 255);
		check(7, feed2(R3, 255, 255) == 0, "R3 pressed while tilted: nothing");
		check(7, feed2(R3, 128, 128) == 0, "the stick back at rest, R3 still held: nothing");
		feed(0, 128);
		check(7, feed(R3, 128) == 1 && a[0] == OSK_ACCENT, "pressed again at rest: the accents");
		feed(0, 255);
		check(7, feed(R3 | ARIEL_PAD_BUTTON_SQUARE, 255) == 1 && a[0] == OSK_DELETE, "Square with it: Square still acts");
		feed(0, 128);
		PAD.prev = R3;                  /* title_loop's entry: the same state to both */
		osk_move_enter(&M, R3, 128, 128, DEAD);
		check(7, feed2(R3, 128, 255) == 0 && feed(R3, 128) == 0,
		      "R3 held as the loop is entered: nothing");
	}

	/* 8 */
	title(1920, 1080);
	stick(255, 128, DEAD);
	for (unsigned i = 0; i < 100; i++)
		turn(OSKD_FIELD, false, 10);
	check(8, near(M.x, 0) && !draws, "no keyboard, or the Home menu over it, the stick tilted 1 s: no move");
	check(8, turn(OSKD_FIELD, true, 10) && near(M.x, 12), "the keyboard there with the stick still tilted: 12 px on its first turn");

	/* 9 */
	title(1920, 1080);
	stick(0, 128, DEAD);
	turns(OSKD_FIELD, 10);
	stick(128, 128, DEAD);
	for (unsigned i = 0; i < 10; i++)
		turn(OSKD_FIELD, false, 10);
	check(9, at(OSKD_FIELD, -120, 0), "the keyboard closed and another opened: where it was left");
	T += 60000 * MS;
	osk_move_enter(&M, 0, 0, 128, DEAD);
	turn(OSKD_FIELD, true, 10);
	check(9, at(OSKD_FIELD, -120, 0), "back from Home a minute later, the stick tilted: the first turn moves nothing");
	turn(OSKD_FIELD, true, 10);
	check(9, at(OSKD_FIELD, -132, 0), "and the next by its own 10 ms");
	title(1920, 1080);
	check(9, at(OSKD_FIELD, 0, 0), "a new title: the bottom centre");

	/* 10 */
	title(1920, 1080);
	stick(128, 128 - 20, 0);
	turns(OSKD_PANEL, 100);
	check(10, near(M.y, 0) && !draws, "a pad that reports a dead zone of 0, 20 from rest for 1 s: no move");
	check(10, osk_move_state(&M, R3, 128 + 20, 128, 0) == R3, "and R3 clicked there acts");
	return failed == 0;
}

int main(void)
{
	static const struct { unsigned ctl, c; const char *name; } controls[] = {
		{ OSKM_CTL_NO_DEAD, 1, "no still zone" },
		{ OSKM_CTL_PAD_DEAD, 10, "the pad's dead zone alone, 0 on the board's" },
		{ OSKM_CTL_FLAT, 2, "full speed at any tilt" },
		{ OSKM_CTL_SQUARE, 2, "each axis by itself, a faster diagonal" },
		{ OSKM_CTL_NO_FRACTION, 3, "the fraction dropped each turn" },
		{ OSKM_CTL_NO_CAP, 4, "a late turn moves for all of its time" },
		{ OSKM_CTL_NO_EDGE, 5, "no edge" },
		{ OSKM_CTL_NO_FIT, 6, "a kept place not clamped to the other form" },
		{ OSKM_CTL_R3_ACTS, 7, "R3 passed on while tilted" },
		{ OSKM_CTL_R3_LATE, 7, "a held R3 acts when the stick returns" },
		{ OSKM_CTL_NO_OWNER, 8, "it moves with no keyboard" },
		{ OSKM_CTL_FORGET, 9, "the place dropped when the keyboard goes" },
		{ OSKM_CTL_KEEP, 9, "the place kept for the next title" },
	};
	int bad = 0;
	const bool ok = run(0, true);
	printf("osk_move_test: %d checks, %d failed\n", checks, failed);
	bad += !ok;
	for (size_t i = 0; i < sizeof controls / sizeof controls[0]; i++) {
		run(controls[i].ctl, false);
		const bool seen = cases >> controls[i].c & 1u;
		printf("control (%s): %s in case %u (%d checks failed)\n", controls[i].name, seen ? "seen" : "NOT SEEN", controls[i].c,
		       failed);
		bad += !seen;
	}
	printf("%s\n", bad ? "osk_move_test: FAIL" : "osk_move_test: all pass, every control seen");
	return bad ? 1 : 0;
}
