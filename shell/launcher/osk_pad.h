/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the pad onto the on-screen keyboard's actions (enum osk_act,
 * launcher/osk.h). No device, no clock of its own: the caller (title_loop, for a title's text field,
 * launcher/dialog_host.h) passes every state it reads, the left stick already folded in as D-pad
 * bits (hm_stick_dirs, launcher/home_menu.h: the same push and release thresholds as the Home
 * menu), and gives the actions to osk_act in the order returned. shell/osk_pad_test runs it on the
 * CPU.
 *
 * The map (DESIGN.md "On-screen keyboard", "Buttons by position"; bits: ariel/pad.h):
 *   bottom (CROSS)     its press OSK_TYPE_PRESS, its release OSK_TYPE_RELEASE (a letter with variants
 *                      types on the release; held 400 ms it opens the strip: osk_tick)
 *   left (SQUARE)      OSK_DELETE        top (TRIANGLE)  OSK_SPACE      right (CIRCLE)  OSK_CLOSE
 *   L1 / R1            OSK_CURSOR_LEFT / OSK_CURSOR_RIGHT
 *   R2                 OSK_DONE          L2              OSK_CAPITAL
 *   R3                 OSK_ACCENT (the right stick's click; the stick itself moves the panel over a
 *                      title: launcher/osk_move.h, which takes out an R3 pressed while it is tilted)
 *   D-pad, left stick  OSK_UP / DOWN / LEFT / RIGHT (the focus)
 *
 * The repeat (DESIGN.md "On-screen keyboard", Focus: the author, 2026-11-24, after "Navigation"
 * "Repeat"; the PS5's own timings have no source): a held direction (D-pad or the left stick) steps
 * on its press, again OSKP_REPEAT_FIRST_MS later, then every OSKP_REPEAT_NEXT_MS until released;
 * the launcher's own repeat on Home has the same two values (launcher.c REPEAT_FIRST_NS /
 * REPEAT_NEXT_NS, asserted equal there). The action buttons act once per press. The caller passes
 * the time (now_ms, CLOCK_MONOTONIC ms, the clock of osk_act) and calls the map on every turn, with
 * the state last read when no new record came (title_loop: "what is held stays held"), so a held
 * direction repeats with no new record.
 *
 * Ariel's rules (no source):
 *   repeat    each direction keeps its own hold (a diagonal of the D-pad steps both ways, as each
 *             press does); the next step is taken from the turn it fell due (now + 120 ms, as
 *             launcher.c nav_update), so a late turn delays the cadence instead of a burst.
 *   edges     every button acts on its press (the bottom one on its release too).
 *   held      the edges are taken against every state read, the keyboard's or not (owner false:
 *             the Home menu has the pad, or no dialog is up), so a button already down when the
 *             keyboard takes the pad does nothing until it is pressed again (its release alone:
 *             OSK_TYPE_RELEASE with no press pending, which osk.h ignores); a direction's hold is
 *             dropped while the keyboard does not own the pad, so it does not repeat either.
 *   order     within one state: the bottom button's release first (the letter it waited for
 *             types before a move drops it, osk.h "type"), then the directions, then the other
 *             presses, the bottom button's press, Done and Close last (one that ends the keyboard
 *             comes after what was typed with it).
 *
 * Controls of osk_pad_test only (p->ctl): OSKP_CTL_LEVEL (held buttons act on every state: no
 * edge), OSKP_CTL_NO_RELEASE (the bottom button's release not passed on), OSKP_CTL_SWAP (left and
 * top swapped: Delete and Space), OSKP_CTL_BLIND (the state not followed while the keyboard does
 * not own the pad), OSKP_CTL_RELEASE_LAST (the release after the directions), OSKP_CTL_NO_REPEAT
 * (a held direction steps once), OSKP_CTL_NO_DELAY (the first repeat 120 ms after the press),
 * OSKP_CTL_REPEAT_ALL (the action buttons repeat too), OSKP_CTL_KEEP_HOLD (a direction's hold kept
 * while the keyboard does not own the pad).
 */
#ifndef ARIEL_LAUNCHER_OSK_PAD_H
#define ARIEL_LAUNCHER_OSK_PAD_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "ariel/pad.h"
#include "osk.h"

enum { OSKP_CTL_LEVEL = 1u << 0, OSKP_CTL_NO_RELEASE = 1u << 1, OSKP_CTL_SWAP = 1u << 2, OSKP_CTL_BLIND = 1u << 3,
       OSKP_CTL_RELEASE_LAST = 1u << 4, OSKP_CTL_NO_REPEAT = 1u << 5, OSKP_CTL_NO_DELAY = 1u << 6,
       OSKP_CTL_REPEAT_ALL = 1u << 7, OSKP_CTL_KEEP_HOLD = 1u << 8 };
enum { OSKP_ACTS_MAX = 14 };            /* every press and the release at once */
enum { OSKP_REPEAT_FIRST_MS = 400, OSKP_REPEAT_NEXT_MS = 120 };    /* DESIGN.md "Navigation", "Repeat" */
#define OSKP_DIR_BITS (ARIEL_PAD_BUTTON_UP | ARIEL_PAD_BUTTON_DOWN | ARIEL_PAD_BUTTON_LEFT | ARIEL_PAD_BUTTON_RIGHT)

struct osk_pad {
	uint32_t prev;                  /* the last state seen (buttons and the stick's D-pad bits) */
	uint64_t next_ms[4];            /* each direction's next repeat (dirs[] order; 0: no hold) */
	uint64_t next_all_ms[32];       /* OSKP_CTL_REPEAT_ALL only: each button's next repeat */
	unsigned ctl;
};

/* One state read (ARIEL_PAD_BUTTON_* with the stick folded in) at now_ms; owner: the keyboard has
 * the pad. The actions into out (room for OSKP_ACTS_MAX), their count. */
static inline unsigned osk_pad_acts(struct osk_pad *p, uint32_t buttons, bool owner, uint64_t now_ms,
                                    enum osk_act *out)
{
	const uint32_t was = p->prev;
	if (owner || !(p->ctl & OSKP_CTL_BLIND))
		p->prev = buttons;
	if (!owner) {
		if (!(p->ctl & OSKP_CTL_KEEP_HOLD))
			memset(p->next_ms, 0, sizeof p->next_ms);
		memset(p->next_all_ms, 0, sizeof p->next_all_ms);
		return 0;
	}
	uint32_t press = (p->ctl & OSKP_CTL_LEVEL) ? buttons : buttons & ~was;
	const bool release = (was & ARIEL_PAD_BUTTON_CROSS) && !(buttons & ARIEL_PAD_BUTTON_CROSS) &&
	                     !(p->ctl & OSKP_CTL_NO_RELEASE);
	const bool swap = p->ctl & OSKP_CTL_SWAP;
	static const struct { uint32_t bit; enum osk_act a; } dirs[] = {
		{ ARIEL_PAD_BUTTON_UP, OSK_UP }, { ARIEL_PAD_BUTTON_DOWN, OSK_DOWN },
		{ ARIEL_PAD_BUTTON_LEFT, OSK_LEFT }, { ARIEL_PAD_BUTTON_RIGHT, OSK_RIGHT },
	};
	const struct { uint32_t bit; enum osk_act a; } rest[] = {
		{ ARIEL_PAD_BUTTON_L1, OSK_CURSOR_LEFT }, { ARIEL_PAD_BUTTON_R1, OSK_CURSOR_RIGHT },
		{ ARIEL_PAD_BUTTON_L2, OSK_CAPITAL }, { ARIEL_PAD_BUTTON_R3, OSK_ACCENT },
		{ ARIEL_PAD_BUTTON_SQUARE, swap ? OSK_SPACE : OSK_DELETE },
		{ ARIEL_PAD_BUTTON_TRIANGLE, swap ? OSK_DELETE : OSK_SPACE },
		{ ARIEL_PAD_BUTTON_CROSS, OSK_TYPE_PRESS }, { ARIEL_PAD_BUTTON_R2, OSK_DONE },
		{ ARIEL_PAD_BUTTON_CIRCLE, OSK_CLOSE },
	};
	const uint64_t first = (p->ctl & OSKP_CTL_NO_DELAY) ? OSKP_REPEAT_NEXT_MS : OSKP_REPEAT_FIRST_MS;
	uint32_t step = 0;              /* the directions that step in this state: pressed, or due */
	for (unsigned i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
		const uint32_t b = dirs[i].bit;
		if (!(buttons & b))
			p->next_ms[i] = 0;
		else if (press & b) {
			step |= b;
			p->next_ms[i] = now_ms + first;
		} else if (p->next_ms[i] && now_ms >= p->next_ms[i] && !(p->ctl & OSKP_CTL_NO_REPEAT)) {
			step |= b;
			p->next_ms[i] = now_ms + OSKP_REPEAT_NEXT_MS;
		}
	}
	if (p->ctl & OSKP_CTL_REPEAT_ALL)       /* control: the action buttons repeat as the directions */
		for (unsigned i = 0; i < 32; i++) {
			const uint32_t b = 1u << i;
			if ((b & OSKP_DIR_BITS) || !(buttons & b))
				p->next_all_ms[i] = 0;
			else if (press & b)
				p->next_all_ms[i] = now_ms + first;
			else if (p->next_all_ms[i] && now_ms >= p->next_all_ms[i]) {
				press |= b;
				p->next_all_ms[i] = now_ms + OSKP_REPEAT_NEXT_MS;
			}
		}
	unsigned n = 0;
	if (release && !(p->ctl & OSKP_CTL_RELEASE_LAST))
		out[n++] = OSK_TYPE_RELEASE;
	for (unsigned i = 0; i < sizeof dirs / sizeof dirs[0]; i++)
		if (step & dirs[i].bit)
			out[n++] = dirs[i].a;
	if (release && (p->ctl & OSKP_CTL_RELEASE_LAST))
		out[n++] = OSK_TYPE_RELEASE;
	for (unsigned i = 0; i < sizeof rest / sizeof rest[0]; i++)
		if (press & rest[i].bit)
			out[n++] = rest[i].a;
	return n;
}

#endif
