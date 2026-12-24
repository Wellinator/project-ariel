/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the pad onto a title's text field on the CPU (launcher/osk_pad.h, with
 * launcher/osk.h and launcher/dialog_host.h), and the overlaid bit's union of the Home menu and
 * the dialog (launcher/home_menu.h hm_system_flags / hm_publish). Step K3 1c, part c1.
 *
 * Cases:
 *  1. map: each button pressed alone from rest gives its one action (DESIGN.md "On-screen
 *     keyboard", "Buttons by position": bottom types, left Delete, top Space, right Close, L1 / R1
 *     the cursor, R2 Done, L2 Capital, R3 the accents; the D-pad the focus); the left stick, folded in by
 *     hm_stick_dirs, the same four moves; the bottom button's release OSK_TYPE_RELEASE.
 *  2. edges: a button or a direction held over three states (30 ms) acts once.
 *  3. release: on the letter a (it has variants: osk.h types it on the release) a press then a
 *     release types 'a'.
 *  4. held at the take: a button down while the keyboard does not own the pad (the menu has it)
 *     and still down once it does acts not; the bottom button's release then types nothing.
 *  5. order: the bottom button released and Right pressed in one state, on a: the release first,
 *     so 'a' is typed, then the focus moves to s.
 *  6. the dialog through the pad: a request opened (dialog_host.h on a page in memory), Left
 *     (focus wraps to #), bottom, R2: answered OK with the title's text and '#'; a second request,
 *     right: answered CANCELED, no text.
 *  7. the union: the dialog up with the menu closed sets ARIEL_SYS_UI_OVERLAID; the menu opened and
 *     closed over it (hm_publish each time) leaves it set; the dialog gone clears it; the menu up
 *     keeps it when the dialog goes; ARIEL_SYS_DISPLAY_HELD (launcher/hold.h) kept throughout.
 *  8. the repeat (K3 1c, part c2; DESIGN.md "On-screen keyboard", Focus): Right held 1 s, one turn
 *     every 10 ms with the same state (no new record): steps at 0, 400, 520, 640, 760, 880 ms;
 *     released, none; pressed again, one at once; the left stick held: 0, 400, 520, 640; Square
 *     held 1 s: one Delete; Down held while the menu has the pad and after: no step.
 *
 * Controls, each must make the run fail: OSKP_CTL_SWAP (case 1), OSKP_CTL_LEVEL (case 2),
 * OSKP_CTL_NO_RELEASE (case 3), OSKP_CTL_BLIND (case 4), OSKP_CTL_RELEASE_LAST (case 5),
 * OSKP_CTL_NO_REPEAT, OSKP_CTL_NO_DELAY, OSKP_CTL_REPEAT_ALL, OSKP_CTL_KEEP_HOLD (case 8), all
 * osk_pad.h's; HM_CTL_MENU_ONLY (case 7), home_menu.h's.
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#define _GNU_SOURCE
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "launcher/dialog_host.h"
#include "launcher/home_menu.h"
#include "launcher/osk_pad.h"

#define TEST_MENU_ONLY (1u << 16)       /* run()'s bit for HM_CTL_MENU_ONLY (the menu's control) */

static bool verbose;
static int checks, failed;
static const char *first_fail;

static void check(bool ok, const char *what)
{
	checks++;
	if (!ok) {
		failed++;
		if (!first_fail)
			first_fail = what;
	}
	if (verbose)
		printf("%s %s\n", ok ? "[ok]  " : "[FAIL]", what);
}

static struct osk_pad P;
static struct osk K;
static enum osk_act acts[OSKP_ACTS_MAX];
static unsigned nacts;

static uint64_t T;                      /* the test's clock, ms: each feed() a 10 ms turn later (title_loop's) */

/* one state, the keyboard owning the pad or not */
static unsigned feed(uint32_t b, bool owner)
{
	T += 10;
	nacts = osk_pad_acts(&P, b, owner, T, acts);
	return nacts;
}

/* one state at time t (ms) */
static unsigned feed_at(uint32_t b, bool owner, uint64_t t)
{
	T = t;
	nacts = osk_pad_acts(&P, b, owner, T, acts);
	return nacts;
}

/* a direction held from t0 (its press) to t1 (exclusive), one turn every 10 ms with the same
 * state (title_loop with no new record), owner throughout: the ms of each step into at[], their
 * count; a step whose action is not want counts as 1000 (a wrong action) */
static unsigned hold_steps(uint32_t b, enum osk_act want, uint64_t t0, uint64_t t1, uint64_t *at, unsigned max)
{
	unsigned k = 0;
	for (uint64_t t = t0; t < t1; t += 10) {
		feed_at(b, true, t);
		for (unsigned i = 0; i < nacts; i++)
			if (k < max)
				at[k++] = acts[i] == want ? t - t0 : 1000000;
	}
	return k;
}

static bool one(uint32_t b, enum osk_act a)
{
	return feed(b, true) == 1 && acts[0] == a;
}

/* the actions of the last state given to the keyboard */
static enum osk_event to_osk(uint64_t ms)
{
	enum osk_event ev = OSK_EV_NONE;
	for (unsigned i = 0; i < nacts; i++) {
		const enum osk_event e = osk_act(&K, acts[i], ms);
		if (e != OSK_EV_NONE)
			ev = e;
	}
	return ev;
}

static void kb_open(void)
{
	osk_open(&K, NULL, 0, 0, 16, false, 0);
}

/* focus to the letter key at row r, index c (from q at open) */
static void kb_focus(unsigned r, unsigned c)
{
	K.r = r;
	K.c = c;
	K.col = osk_rows[r][c].x0;
}

static bool text_is(const char *s)
{
	if (K.len != strlen(s))
		return false;
	for (unsigned i = 0; i < K.len; i++)
		if (K.text[i] != (uint8_t)s[i])
			return false;
	return true;
}

static bool run(unsigned ctl, bool verb)
{
	verbose = verb;
	checks = failed = 0;
	first_fail = NULL;

	/* 1. map */
	static const struct { uint32_t bit; enum osk_act a; const char *what; } map[] = {
		{ ARIEL_PAD_BUTTON_CROSS, OSK_TYPE_PRESS, "1: bottom (Cross) pressed types (OSK_TYPE_PRESS)" },
		{ ARIEL_PAD_BUTTON_SQUARE, OSK_DELETE, "1: left (Square) deletes" },
		{ ARIEL_PAD_BUTTON_TRIANGLE, OSK_SPACE, "1: top (Triangle) is a space" },
		{ ARIEL_PAD_BUTTON_CIRCLE, OSK_CLOSE, "1: right (Circle) closes" },
		{ ARIEL_PAD_BUTTON_L1, OSK_CURSOR_LEFT, "1: L1 moves the cursor left" },
		{ ARIEL_PAD_BUTTON_R1, OSK_CURSOR_RIGHT, "1: R1 moves the cursor right" },
		{ ARIEL_PAD_BUTTON_R2, OSK_DONE, "1: R2 is Done" },
		{ ARIEL_PAD_BUTTON_L2, OSK_CAPITAL, "1: L2 is a capital" },
		{ ARIEL_PAD_BUTTON_R3, OSK_ACCENT, "1: R3 is the accents" },
		{ ARIEL_PAD_BUTTON_UP, OSK_UP, "1: D-pad up" },
		{ ARIEL_PAD_BUTTON_DOWN, OSK_DOWN, "1: D-pad down" },
		{ ARIEL_PAD_BUTTON_LEFT, OSK_LEFT, "1: D-pad left" },
		{ ARIEL_PAD_BUTTON_RIGHT, OSK_RIGHT, "1: D-pad right" },
	};
	P = (struct osk_pad){ .ctl = ctl & 0xffffu };
	T = 0;
	for (size_t i = 0; i < sizeof map / sizeof map[0]; i++) {
		feed(0, true);
		check(one(map[i].bit, map[i].a), map[i].what);
		const unsigned n = feed(0, true);
		if (map[i].bit == ARIEL_PAD_BUTTON_CROSS)
			check(n == 1 && acts[0] == OSK_TYPE_RELEASE, "1: bottom released: OSK_TYPE_RELEASE");
		else
			check(n == 0, "1: a release other than the bottom one does nothing");
	}
	static const struct { uint8_t x, y; enum osk_act a; const char *what; } sticks[] = {
		{ 0, 128, OSK_LEFT, "1: the stick left" }, { 255, 128, OSK_RIGHT, "1: the stick right" },
		{ 128, 0, OSK_UP, "1: the stick up" }, { 128, 255, OSK_DOWN, "1: the stick down" },
	};
	for (size_t i = 0; i < sizeof sticks / sizeof sticks[0]; i++) {
		uint32_t held = 0;
		feed(hm_stick_dirs(&held, 128, 128), true);
		check(one(hm_stick_dirs(&held, sticks[i].x, sticks[i].y), sticks[i].a), sticks[i].what);
		feed(hm_stick_dirs(&held, 128, 128), true);
	}

	/* 2. edges */
	feed(0, true);
	unsigned n = feed(ARIEL_PAD_BUTTON_CROSS, true);
	n += feed(ARIEL_PAD_BUTTON_CROSS, true);
	n += feed(ARIEL_PAD_BUTTON_CROSS, true);
	check(n == 1, "2: the bottom button held over three states: one press");
	feed(0, true);
	n = feed(ARIEL_PAD_BUTTON_RIGHT, true);
	n += feed(ARIEL_PAD_BUTTON_RIGHT, true);
	n += feed(ARIEL_PAD_BUTTON_RIGHT, true);
	check(n == 1, "2: a direction held over three states (30 ms): one move (before the repeat)");
	feed(0, true);

	/* 8. the repeat (DESIGN.md "On-screen keyboard", Focus: 400 ms, then every 120 ms, until released) */
	{
		uint64_t at[64];
		feed_at(0, true, 100000);
		unsigned k = hold_steps(ARIEL_PAD_BUTTON_RIGHT, OSK_RIGHT, 100010, 100010 + 1000, at, 64);
		/* steps at 0 (the press), 400, 520, 640, 760, 880 ms; none at 990 (the next is 1000) */
		static const uint64_t want[] = { 0, 400, 520, 640, 760, 880 };
		bool same = k == sizeof want / sizeof want[0];
		for (unsigned i = 0; same && i < k; i++)
			same = at[i] == want[i];
		check(k >= 1 && at[0] == 0, "8: a held D-pad direction steps on its press");
		check(k >= 2 && at[1] == 400, "8: the first repeat 400 ms after the press, none before");
		check(same, "8: then every 120 ms (520, 640, 760, 880) with the same state each turn (no new record)");
		n = feed_at(0, true, 101010);
		n += hold_steps(0, OSK_RIGHT, 101020, 102000, at, 64);
		check(n == 0, "8: released: no more steps");
		k = hold_steps(ARIEL_PAD_BUTTON_RIGHT, OSK_RIGHT, 102000, 102130, at, 64);
		check(k == 1 && at[0] == 0, "8: pressed again: one step at once, the 400 ms wait again");
		feed_at(0, true, 102130);
		/* the stick: held left beyond the threshold, the same turns */
		uint32_t held = 0;
		feed_at(hm_stick_dirs(&held, 128, 128), true, 103000);
		const uint32_t left = hm_stick_dirs(&held, 0, 128);
		k = hold_steps(left, OSK_LEFT, 103010, 103010 + 700, at, 64);
		check(k == 4 && at[0] == 0 && at[1] == 400 && at[2] == 520 && at[3] == 640,
		      "8: the left stick held left: steps at 0, 400, 520, 640 ms");
		feed_at(hm_stick_dirs(&held, 128, 128), true, 103720);
		/* the action buttons once per press: Square (Delete) held 1 s */
		n = 0;
		for (uint64_t t = 104000; t < 105000; t += 10)
			n += feed_at(ARIEL_PAD_BUTTON_SQUARE, true, t);
		check(n == 1, "8: an action button held 1 s acts once (Delete)");
		feed_at(0, true, 105000);
		/* a direction held while the menu takes the pad and still held when it gives it back */
		hold_steps(ARIEL_PAD_BUTTON_DOWN, OSK_DOWN, 106000, 106200, at, 64);
		feed_at(ARIEL_PAD_BUTTON_DOWN, false, 106200);
		k = hold_steps(ARIEL_PAD_BUTTON_DOWN, OSK_DOWN, 106210, 107210, at, 64);
		check(k == 0, "8: a direction held through the menu does not repeat when the keyboard has the pad again");
		feed_at(0, true, 107210);
		T = 108000;
	}

	/* 3. release */
	kb_open();
	kb_focus(2, 0);                         /* a */
	feed(ARIEL_PAD_BUTTON_CROSS, true);
	to_osk(1000);
	check(K.len == 0, "3: a: nothing typed on the press");
	feed(0, true);
	to_osk(1100);
	check(text_is("a"), "3: a: typed on the release");

	/* 4. held at the take */
	kb_open();
	feed(0, false);
	feed(ARIEL_PAD_BUTTON_CROSS | ARIEL_PAD_BUTTON_SQUARE, false);  /* the menu has the pad */
	n = feed(ARIEL_PAD_BUTTON_CROSS | ARIEL_PAD_BUTTON_SQUARE, true);
	check(n == 0, "4: buttons already down when the keyboard takes the pad do nothing");
	to_osk(2000);
	n = feed(0, true);
	to_osk(2100);
	check(n == 1 && acts[0] == OSK_TYPE_RELEASE && K.len == 0, "4: their release types nothing");

	/* 5. order */
	kb_open();
	kb_focus(2, 0);                         /* a */
	feed(0, true);
	feed(ARIEL_PAD_BUTTON_CROSS, true);
	to_osk(3000);
	feed(ARIEL_PAD_BUTTON_RIGHT, true);     /* released and Right pressed in one state */
	to_osk(3050);
	check(nacts == 2 && acts[0] == OSK_TYPE_RELEASE && acts[1] == OSK_RIGHT, "5: the release before the move");
	check(text_is("a") && K.r == 2 && K.c == 1, "5: a typed, then the focus on s");
	feed(0, true);

	/* 6. the dialog through the pad */
	struct ariel_dialog_page *page = calloc(1, sizeof *page);
	struct dlg_host h;
	dlg_host_init(&h, DLG_SHOWS_KEYBOARD, 0);
	ariel_dialog_page_init(page);
	static const uint16_t given[] = { 'h', 'i' };
	const uint32_t s1 = ariel_dialog_request(page, ARIEL_DLG_KIND_TEXT, 8, 0, given, 2);
	check(dlg_host_poll(&h, page, &K) == DLG_EV_OPENED && h.up && K.on, "6: the request opens the keyboard");
	bool ended = false;
	uint64_t ms = 4000;
	const uint32_t seq[] = { ARIEL_PAD_BUTTON_LEFT, 0, ARIEL_PAD_BUTTON_CROSS, 0, ARIEL_PAD_BUTTON_R2, 0 };
	for (size_t i = 0; i < sizeof seq / sizeof seq[0]; i++) {
		feed(seq[i], h.up);
		for (unsigned j = 0; j < nacts && h.up; j++)
			ended |= dlg_host_end(&h, page, &K, osk_act(&K, acts[j], ms));
		ms += 50;
	}
	uint32_t end = 99, len = 99;
	uint16_t out[ARIEL_DIALOG_TEXT_MAX];
	check(ended && !h.up && !K.on && ariel_dialog_answered(page, s1, &end, out, &len) && end == ARIEL_DLG_END_OK &&
	      len == 3 && out[0] == 'h' && out[1] == 'i' && out[2] == '#',
	      "6: Left (#), bottom, R2: answered OK with \"hi#\"");
	const uint32_t s2 = ariel_dialog_request(page, ARIEL_DLG_KIND_TEXT, 8, 0, given, 2);
	check(dlg_host_poll(&h, page, &K) == DLG_EV_OPENED, "6: a second request opens");
	ended = false;
	const uint32_t seq2[] = { ARIEL_PAD_BUTTON_CIRCLE, 0 };
	for (size_t i = 0; i < sizeof seq2 / sizeof seq2[0]; i++) {
		feed(seq2[i], h.up);
		for (unsigned j = 0; j < nacts && h.up; j++)
			ended |= dlg_host_end(&h, page, &K, osk_act(&K, acts[j], ms));
	}
	check(ended && !h.up && ariel_dialog_answered(page, s2, &end, NULL, &len) && end == ARIEL_DLG_END_CANCELED &&
	      len == 0, "6: right: answered CANCELED, no text");
	free(page);

	/* 7. the union */
	struct ariel_frame_ring *ring = calloc(1, sizeof *ring);
	struct home_menu m;
	hm_init(&m, "Title", 0);
	m.ctl = (ctl & TEST_MENU_ONLY) ? HM_CTL_MENU_ONLY : 0;
	const uint32_t OV = ARIEL_SYS_UI_OVERLAID, HELD = ARIEL_SYS_DISPLAY_HELD;
	ariel_system_set(ring, HELD);
	hm_publish(&m, ring);
	check(ariel_system_flags(ring) == HELD, "7: nothing up: not overlaid, the hold's bit kept");
	m.dialog = true;
	hm_publish(&m, ring);
	check(ariel_system_flags(ring) == (OV | HELD), "7: the dialog up, the menu closed: overlaid");
	hm_home(&m, false, 1);
	hm_publish(&m, ring);
	hm_buttons(&m, 0, 2);
	hm_buttons(&m, ARIEL_PAD_BUTTON_CIRCLE, 3);    /* the menu closed (Resume) */
	hm_publish(&m, ring);
	check(m.view == HM_CLOSED && ariel_system_flags(ring) == (OV | HELD),
	      "7: the menu opened and closed over the dialog: still overlaid");
	m.dialog = false;
	hm_publish(&m, ring);
	check(ariel_system_flags(ring) == HELD, "7: the dialog gone, the menu closed: not overlaid");
	hm_home(&m, false, 4);
	m.dialog = true;
	hm_publish(&m, ring);
	m.dialog = false;
	hm_publish(&m, ring);
	check(ariel_system_flags(ring) == (OV | HELD), "7: the menu up, the dialog gone: still overlaid");
	free(ring);

	return failed == 0;
}

int main(void)
{
	static const struct { unsigned ctl; const char *name; } controls[] = {
		{ OSKP_CTL_SWAP, "left and top swapped (Delete and Space)" },
		{ OSKP_CTL_LEVEL, "held buttons act on every state" },
		{ OSKP_CTL_NO_RELEASE, "the bottom button's release not passed on" },
		{ OSKP_CTL_BLIND, "the state not followed while the keyboard does not own the pad" },
		{ OSKP_CTL_RELEASE_LAST, "the release after the directions" },
		{ OSKP_CTL_NO_REPEAT, "a held direction steps once (no repeat)" },
		{ OSKP_CTL_NO_DELAY, "the first repeat 120 ms after the press (no 400 ms wait)" },
		{ OSKP_CTL_REPEAT_ALL, "the action buttons repeat too" },
		{ OSKP_CTL_KEEP_HOLD, "a direction's hold kept while the menu has the pad" },
		{ TEST_MENU_ONLY, "the overlaid bit from the menu's state alone (HM_CTL_MENU_ONLY)" },
	};
	int bad = 0;
	const bool ok = run(0, true);
	printf("osk_pad_test: %d checks, %d failed\n", checks, failed);
	bad += !ok;
	for (size_t i = 0; i < sizeof controls / sizeof controls[0]; i++) {
		const bool seen = !run(controls[i].ctl, false);
		printf("control (%s): %s%s%s\n", controls[i].name, seen ? "seen, first at \"" : "NOT SEEN",
		       seen ? first_fail : "", seen ? "\"" : "");
		bad += !seen;
	}
	printf("%s\n", bad ? "osk_pad_test: FAIL" : "osk_pad_test: all pass, every control seen");
	return bad ? 1 : 0;
}
