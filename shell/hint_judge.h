/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the judge of a drawn hint row's shapes on the CPU canvas (launcher/home_menu_draw.h hmd_hints), shared by
 * menu_test, msg_draw_test and save_draw_test. By hand: the verb that goes back has the circle and the one that confirms the
 * cross (never read from prompt_shapes), laid out from the right margin (home.html .hints: right 96, top 964, gap 40; .hint:
 * gap 14, the 48 px circle, its 24 px svg centred). Every pixel of the 24 x 24 is the veil, the disc and the ink under the
 * shape's coverage (launcher/prompt.h prompt_shape_cover, judged against Edge by ui_layout_test), in the canvas' own
 * arithmetic: exactly equal. 1080 lines, the grid's left at x 0. The veil is the dialogs' (72 %) unless HINT_VEIL is defined
 * before this file (menu_test: the Home menu's HMD_VEIL).
 */
#ifndef ARIEL_SHELL_HINT_JUDGE_H
#define ARIEL_SHELL_HINT_JUDGE_H

#include "launcher/home_menu_draw.h"

#ifndef HINT_VEIL
#define HINT_VEIL 0.72f         /* msg_draw.h, save_draw.h */
#endif

/* The controls: the circle and the cross wanted in each other's place; each shape looked for one pixel to the left. */
enum { HINT_J_SWAP = 1, HINT_J_MOVED = 2 };

/* The pixels of the 24 x 24 at (x, y) that are not the shape's. */
static unsigned hint_shape_off(const struct canvas *c, const struct ui_theme *th, enum prompt_shape shape, int x, int y)
{
	const struct cv_rgba veil = hmd_tok(th->deep, HINT_VEIL), disc = hmd_tok(th->glass_strong, 1.0f), ink = hmd_tok(th->ink, 1.0f);
	unsigned off = 0;
	for (int j = 0; j < 24; j++)
		for (int i = 0; i < 24; i++) {
			uint32_t p = 0;
			struct canvas o = { .px8 = &p, .pitch8 = 1, .w = 1, .h = 1 };
			cv_fill(&o, 0, 0, 1, 1, &veil);
			cv_fill(&o, 0, 0, 1, 1, &disc);
			cv_blend(&o, 0, 0, &ink, prompt_shape_cover(shape, i, j, 1.0) / 16.0f);
			off += p != c->px8[(size_t)(y + j) * c->pitch8 + (unsigned)(x + i)];
		}
	return off;
}

/* The hints drawn wrong, of the verbs back and ok (NULL: no such hint). ctl: HINT_J_*. */
static unsigned hint_shapes_bad(const struct canvas *c, const struct ui_theme *th, const char *back, const char *ok, unsigned ctl)
{
	const char *const verb[2] = { back, ok };
	unsigned bad = 0;
	int x = 1920 - 96;
	for (unsigned i = 2; i-- > 0;) {
		if (!verb[i])
			continue;
		x -= cv_tw(c->font, UI_LABEL, verb[i]) + 14 + 48;
		const bool circle = (i == 0) != (ctl == HINT_J_SWAP);
		bad += hint_shape_off(c, th, circle ? PROMPT_CIRCLE : PROMPT_CROSS, x + 12 - (ctl == HINT_J_MOVED), 964 + 12) > 0;
		x -= 40;
	}
	return bad;
}

#endif
