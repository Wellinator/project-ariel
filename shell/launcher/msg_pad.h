/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the pad onto a title's message and error dialogs' actions (enum
 * dlg_msg_act, launcher/dialog_host.h, kinds 3 and 4). Built on launcher/osk_pad.h's map: the same
 * edges, the same held-button rule and the same direction repeat, so a message and a text field
 * read the pad alike. No device, no clock of its own: the caller (title_loop) passes every state it
 * reads, the left stick already folded in as D-pad bits (hm_stick_dirs, launcher/home_menu.h), and
 * gives the actions to dlg_host_msg_act in the order returned. shell/msg_pad_test runs it on the CPU.
 *
 * The map (DESIGN.md "Message dialog": the buttons are Settings rows stacked vertically, so the
 * focus moves up and down as Settings' rows; "Buttons by position"; bits: ariel/pad.h):
 *   D-pad up, stick up      DLG_MSG_PREV (osk_pad.h's OSK_UP)
 *   D-pad down, stick down  DLG_MSG_NEXT (OSK_DOWN)
 *   bottom (CROSS)          its press DLG_MSG_CHOOSE (OSK_TYPE_PRESS); its release nothing
 *   right (CIRCLE)          DLG_MSG_BACK (OSK_CLOSE): the type's cancel button (dialog_host.h "choose")
 *   everything else         nothing (left / right, Square, Triangle, L1 / R1, L2 / R2)
 *
 * The repeat and the edges are osk_pad.h's (OSKP_REPEAT_FIRST_MS, OSKP_REPEAT_NEXT_MS; DESIGN.md
 * "Navigation", "Repeat"): a held Up or Down steps on its press, again 400 ms later, then every
 * 120 ms; the buttons act once per press.
 *
 * Ariel's rules (no source):
 *   choose    on the bottom button's press, not its release: a message has no letter waiting for
 *             the release (osk.h's variants strip), and every Settings row acts on the press.
 *   held      osk_pad.h's: the edges are taken against every state read (owner false: the Home
 *             menu has the pad, the keyboard is up, or no dialog is), so a button already down when
 *             the message takes the pad does nothing until it is pressed again. The caller keeps
 *             one struct osk_pad for the message apart from the keyboard's, both fed every state.
 *
 * Controls of msg_pad_test only (p->ctl, bits above osk_pad.h's OSKP_CTL_*, which osk_pad_acts
 * ignores): MSGP_CTL_RELEASE_CHOOSE (the bottom button's release taken as a second choose),
 * MSGP_CTL_SIDEWAYS (left and right taken as prev and next), MSGP_CTL_NO_BACK (Circle ignored).
 */
#ifndef ARIEL_LAUNCHER_MSG_PAD_H
#define ARIEL_LAUNCHER_MSG_PAD_H

#include <stdbool.h>
#include <stdint.h>

#include "dialog_host.h"
#include "osk_pad.h"

enum { MSGP_CTL_RELEASE_CHOOSE = 1u << 16, MSGP_CTL_SIDEWAYS = 1u << 17, MSGP_CTL_NO_BACK = 1u << 18 };
enum { MSGP_ACTS_MAX = OSKP_ACTS_MAX };   /* at most one per osk_pad action */

/* One state read (ARIEL_PAD_BUTTON_* with the stick folded in) at now_ms; owner: the message has
 * the pad. The actions into out (room for MSGP_ACTS_MAX), their count. */
static inline unsigned msg_pad_acts(struct osk_pad *p, uint32_t buttons, bool owner, uint64_t now_ms,
                                    enum dlg_msg_act *out)
{
	enum osk_act k[OSKP_ACTS_MAX];
	const unsigned nk = osk_pad_acts(p, buttons, owner, now_ms, k);
	const bool sideways = p->ctl & MSGP_CTL_SIDEWAYS;
	unsigned n = 0;
	for (unsigned i = 0; i < nk; i++)
		switch (k[i]) {
		case OSK_UP: out[n++] = DLG_MSG_PREV; break;
		case OSK_DOWN: out[n++] = DLG_MSG_NEXT; break;
		case OSK_LEFT: if (sideways) out[n++] = DLG_MSG_PREV; break;
		case OSK_RIGHT: if (sideways) out[n++] = DLG_MSG_NEXT; break;
		case OSK_TYPE_PRESS: out[n++] = DLG_MSG_CHOOSE; break;
		case OSK_TYPE_RELEASE: if (p->ctl & MSGP_CTL_RELEASE_CHOOSE) out[n++] = DLG_MSG_CHOOSE; break;
		case OSK_CLOSE: if (!(p->ctl & MSGP_CTL_NO_BACK)) out[n++] = DLG_MSG_BACK; break;
		default: break;
		}
	return n;
}

#endif
