/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the pad onto a title's message and error dialogs on the CPU (launcher/msg_pad.h,
 * built on launcher/osk_pad.h, with launcher/dialog_host.h's kinds 3 and 4).
 *
 * Cases:
 *  1. map: each button pressed alone from rest gives its one action, or none (DESIGN.md "Message
 *     dialog": the buttons are Settings rows stacked vertically): Up DLG_MSG_PREV, Down
 *     DLG_MSG_NEXT, the bottom button's press DLG_MSG_CHOOSE, the right one DLG_MSG_BACK; Left,
 *     Right, Square, Triangle, L1, R1, L2, R2 nothing; the bottom button's release nothing; the left
 *     stick up and down (hm_stick_dirs) PREV and NEXT, sideways nothing.
 *  2. edges: the bottom button held over three states (30 ms) chooses once.
 *  3. held at the take: the bottom button down while the message does not own the pad (the menu
 *     has it) and still down once it does chooses not; pressed again, it does.
 *  4. the repeat (osk_pad.h's): Down held 1 s, one turn every 10 ms with the same state: steps at
 *     0, 400, 520, 640, 760, 880 ms.
 *  5. through the host (dialog_host.h on a page in memory): Yes / No (type 1), Down then the bottom
 *     button: answered OK with button 2 (No); Yes / No with No focused (type 4), Up then Up (stops
 *     at Yes) then the bottom button: button 1; OK / Cancel (type 3), the right button: button 2
 *     (Cancel); the error dialog, the right button: button 1 (its OK).
 *
 * Controls, each must make the run fail: MSGP_CTL_RELEASE_CHOOSE (cases 1, 2), MSGP_CTL_SIDEWAYS
 * (case 1), MSGP_CTL_NO_BACK (cases 1, 5), all msg_pad.h's.
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#define _GNU_SOURCE
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "launcher/home_menu.h"
#include "launcher/msg_pad.h"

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
static enum dlg_msg_act acts[MSGP_ACTS_MAX];
static unsigned nacts;
static uint64_t T;                      /* the test's clock, ms: each feed() a 10 ms turn later (title_loop's) */

static unsigned feed(uint32_t b, bool owner)
{
	T += 10;
	nacts = msg_pad_acts(&P, b, owner, T, acts);
	return nacts;
}

/* pressed from rest and released: exactly the one action a (none: want_none), nothing on the release */
static bool press_gives(uint32_t b, bool want_none, enum dlg_msg_act a)
{
	feed(0, true);
	const bool on = want_none ? feed(b, true) == 0 : feed(b, true) == 1 && acts[0] == a;
	return on && feed(0, true) == 0;
}

static void reset(unsigned ctl)
{
	P = (struct osk_pad){ .ctl = ctl };
	T = 1000;
}

static bool run(unsigned ctl, bool loud)
{
	verbose = loud;
	checks = failed = 0;
	first_fail = NULL;

	/* 1. map */
	reset(ctl);
	check(press_gives(ARIEL_PAD_BUTTON_UP, false, DLG_MSG_PREV), "1: Up gives DLG_MSG_PREV");
	check(press_gives(ARIEL_PAD_BUTTON_DOWN, false, DLG_MSG_NEXT), "1: Down gives DLG_MSG_NEXT");
	check(press_gives(ARIEL_PAD_BUTTON_CROSS, false, DLG_MSG_CHOOSE),
	      "1: the bottom button's press gives DLG_MSG_CHOOSE, its release nothing");
	check(press_gives(ARIEL_PAD_BUTTON_CIRCLE, false, DLG_MSG_BACK), "1: the right button gives DLG_MSG_BACK");
	static const struct { uint32_t b; const char *what; } none[] = {
		{ ARIEL_PAD_BUTTON_LEFT, "1: Left gives nothing" }, { ARIEL_PAD_BUTTON_RIGHT, "1: Right gives nothing" },
		{ ARIEL_PAD_BUTTON_SQUARE, "1: Square gives nothing" }, { ARIEL_PAD_BUTTON_TRIANGLE, "1: Triangle gives nothing" },
		{ ARIEL_PAD_BUTTON_L1, "1: L1 gives nothing" }, { ARIEL_PAD_BUTTON_R1, "1: R1 gives nothing" },
		{ ARIEL_PAD_BUTTON_L2, "1: L2 gives nothing" }, { ARIEL_PAD_BUTTON_R2, "1: R2 gives nothing" },
	};
	for (size_t i = 0; i < sizeof none / sizeof none[0]; i++)
		check(press_gives(none[i].b, true, DLG_MSG_PREV), none[i].what);
	uint32_t stick = 0;
	const uint32_t up = hm_stick_dirs(&stick, 128, 20), mid = hm_stick_dirs(&stick, 128, 128);
	const uint32_t down = hm_stick_dirs(&stick, 128, 236), mid2 = hm_stick_dirs(&stick, 128, 128);
	const uint32_t side = hm_stick_dirs(&stick, 236, 128), mid3 = hm_stick_dirs(&stick, 128, 128);
	check(!mid && !mid2 && !mid3 && press_gives(up, false, DLG_MSG_PREV) && press_gives(down, false, DLG_MSG_NEXT) &&
	      press_gives(side, true, DLG_MSG_PREV), "1: the left stick up and down: PREV and NEXT, sideways nothing");

	/* 2. edges */
	reset(ctl);
	feed(0, true);
	unsigned n = 0;
	for (unsigned i = 0; i < 3; i++)
		n += feed(ARIEL_PAD_BUTTON_CROSS, true);
	n += feed(0, true);
	check(n == 1 && P.prev == 0, "2: the bottom button held 30 ms and released: one choose in all");

	/* 3. held at the take */
	reset(ctl);
	feed(0, false);
	feed(ARIEL_PAD_BUTTON_CROSS, false);                  /* the menu has the pad */
	const unsigned at_take = feed(ARIEL_PAD_BUTTON_CROSS, true);
	const unsigned released = feed(0, true);
	const bool again = feed(ARIEL_PAD_BUTTON_CROSS, true) == 1 && acts[0] == DLG_MSG_CHOOSE;
	check(at_take == 0 && released == 0 && again,
	      "3: the bottom button down before the message had the pad: nothing until pressed again");

	/* 4. the repeat */
	reset(ctl);
	feed(0, true);
	static const uint64_t want[] = { 0, 400, 520, 640, 760, 880 };
	uint64_t at[16];
	unsigned k = 0;
	const uint64_t t0 = T + 10;
	for (uint64_t t = t0; t < t0 + 1000; t += 10) {
		T = t;
		nacts = msg_pad_acts(&P, ARIEL_PAD_BUTTON_DOWN, true, T, acts);
		for (unsigned i = 0; i < nacts; i++)
			if (k < 16)
				at[k++] = acts[i] == DLG_MSG_NEXT ? t - t0 : 1000000;
	}
	bool rep = k == sizeof want / sizeof want[0];
	for (unsigned i = 0; rep && i < k; i++)
		rep = at[i] == want[i];
	check(rep, "4: Down held 1 s: steps at 0, 400, 520, 640, 760, 880 ms");

	/* 5. through the host */
	struct ariel_dialog_page *page = calloc(1, sizeof *page);
	if (!page)
		return false;
	ariel_dialog_page_init(page);
	struct dlg_host h;
	struct osk K = { 0 };
	dlg_host_init(&h, DLG_SHOWS_ALL, 0);
	reset(ctl);
	static const uint8_t text[] = "Save over the old file?";
	static const struct {
		uint32_t kind, type;
		uint32_t pad[6];
		uint32_t button;
		const char *what;
	} cases[] = {
		{ ARIEL_DLG_KIND_MESSAGE, ARIEL_MSG_BUTTONS_YES_NO, { ARIEL_PAD_BUTTON_DOWN, 0, ARIEL_PAD_BUTTON_CROSS, 0 }, 2,
		  "5: Yes / No, Down then the bottom button: answered OK, button 2 (No)" },
		{ ARIEL_DLG_KIND_MESSAGE, ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO,
		  { ARIEL_PAD_BUTTON_UP, 0, ARIEL_PAD_BUTTON_UP, 0, ARIEL_PAD_BUTTON_CROSS, 0 }, 1,
		  "5: Yes / No with No focused, Up, Up (stops at Yes), the bottom button: answered OK, button 1 (Yes)" },
		{ ARIEL_DLG_KIND_MESSAGE, ARIEL_MSG_BUTTONS_OK_CANCEL, { ARIEL_PAD_BUTTON_CIRCLE, 0 }, 2,
		  "5: OK / Cancel, the right button: answered OK, button 2 (Cancel)" },
		{ ARIEL_DLG_KIND_ERROR, 0, { ARIEL_PAD_BUTTON_CIRCLE, 0 }, 1,
		  "5: the error dialog, the right button: answered OK, button 1 (its OK)" },
	};
	for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
		const uint32_t s = ariel_dialog_request_msg(page, cases[c].kind, 0, ARIEL_MSG_MODE_USER, cases[c].type,
		                                            0x80020001u, text, sizeof text - 1);
		const bool opened = dlg_host_poll(&h, page, &K) == DLG_EV_OPENED && dlg_host_message(&h);
		bool ended = false;
		for (size_t i = 0; i < 6 && h.up; i++) {
			feed(cases[c].pad[i], dlg_host_message(&h));
			for (unsigned j = 0; j < nacts && h.up; j++)
				ended |= dlg_host_msg_act(&h, page, acts[j]);
		}
		uint32_t end = 99, button = 99;
		check(opened && ended && !h.up && ariel_dialog_answered_button(page, s, &end, &button) &&
		      end == ARIEL_DLG_END_OK && button == cases[c].button, cases[c].what);
		feed(0, false);
	}
	free(page);
	return failed == 0;
}

int main(void)
{
	static const struct { unsigned ctl; const char *name; } controls[] = {
		{ MSGP_CTL_RELEASE_CHOOSE, "the bottom button's release taken as a second choose" },
		{ MSGP_CTL_SIDEWAYS, "left and right taken as prev and next" },
		{ MSGP_CTL_NO_BACK, "the right button ignored" },
	};
	int bad = 0;
	const bool ok = run(0, true);
	printf("msg_pad_test: %d checks, %d failed\n", checks, failed);
	bad += !ok;
	for (size_t i = 0; i < sizeof controls / sizeof controls[0]; i++) {
		const bool seen = !run(controls[i].ctl, false);
		printf("control (%s): %s%s%s\n", controls[i].name, seen ? "seen, first at \"" : "NOT SEEN",
		       seen ? first_fail : "", seen ? "\"" : "");
		bad += !seen;
	}
	printf("%s\n", bad ? "msg_pad_test: FAIL" : "msg_pad_test: all pass, every control seen");
	return bad ? 1 : 0;
}
