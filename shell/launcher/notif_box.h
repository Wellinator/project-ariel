/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the notification banner's laid-out box and its motion, with no drawing
 * (sdk/PROPOSAL-notifications.md steps 2 and 4). The UI track's file.
 *
 * Split out of launcher/notif_draw.h on 2026-12-23 (step 4) so that two drawings share one box: notif_draw.h lays the
 * banner out (nb_layout, with home.h's text helpers) and draws it on the GPU on the launcher's screens (nb_scene);
 * launcher/notif_draw8.h draws the same box on the CPU into the HUD thread's layer over a running title
 * (launcher/hud_live.h). Neither drawing lays anything out: the place, the lines and the shadow's box are the box's.
 *
 *   struct nb_box                                       the plate, its icon, its lines, "+N", the cue, the shadow
 *   nb_motion(age_ms, left_ms, reduced, side, h, &a, &dx, &dy)   the alpha (0..2048) and offset at a time: in, a 24 px
 *                                                       slide from the screen's side with a fade, 200 ms ease-out;
 *                                                       out, a 160 ms fade (DESIGN/components.md "Notification banner")
 *
 * nb_ctl: the controls of shell/notif_draw_test, notif_set_test and notif_live_test (notif_draw.h lists them;
 * NB_CTL_ICON_DROP, NB_CTL_HUD_OFF_NONE and NB_CTL_HAND_EVERY, launcher/notif_live.h; NB_CTL_SHADOW_STEPS, the shadow
 * drawn as the 8 stepped layers of before, on both drawings).
 */
#ifndef ARIEL_LAUNCHER_NOTIF_BOX_H
#define ARIEL_LAUNCHER_NOTIF_BOX_H

#include <stdbool.h>
#include <stdint.h>

#include "notify.h"
#include "shadow.h"
#include "ui.h"

enum { NB_CTL_HUD_BLIND = 1u << 0, NB_CTL_NO_CUT = 1u << 1, NB_CTL_PREVIEW_LEAK = 1u << 2, NB_CTL_MOTION_ALWAYS = 1u << 3,
       NB_CTL_NO_MARK = 1u << 4, NB_CTL_ONE_MARK = 1u << 5, NB_CTL_NO_SHADOW = 1u << 6, NB_CTL_CUE_OVER_TEXT = 1u << 7,
       NB_CTL_CUE_OUT = 1u << 8, NB_CTL_CUE_ALWAYS = 1u << 9, NB_CTL_COUNT_OVER_TITLE = 1u << 10,
       NB_CTL_NO_SLIDE = 1u << 11, NB_CTL_WRAP_ANY = 1u << 12, NB_CTL_NO_GROW = 1u << 13, NB_CTL_NO_ELLIPSIS = 1u << 14,
       NB_CTL_SOURCE_BLIND = 1u << 15, NB_CTL_CARD_ALWAYS = 1u << 16, NB_CTL_ELLIPSIS_BYTE = 1u << 17,
       NB_CTL_ROWS_BY_LINES = 1u << 18, NB_CTL_TITLE_BLIND = 1u << 19, NB_CTL_WORD_ELLIPSIS = 1u << 20,
       NB_CTL_SPLIT_BLIND = 1u << 21, NB_CTL_PREVIEW_FIXED = 1u << 22,
       NB_CTL_ICON_DROP = 1u << 23, NB_CTL_HUD_OFF_NONE = 1u << 24, NB_CTL_HAND_EVERY = 1u << 25,
       NB_CTL_SOURCE_REPEAT = 1u << 26, NB_CTL_SHADOW_STEPS = 1u << 27,
       NB_CTL_WARN_BLIND = 1u << 28, NB_CTL_ICON_EMPTY = 1u << 29 };
static unsigned nb_ctl;

#define NB_SRC_STYLE    UI_LABEL        /* the source line: the smaller tier, tide-dim */
#define NB_MSG_STYLE    UI_BODY         /* the message: the larger tier, ink */
#define NB_MSG_LINES    2       /* the message's lines at most (the capture's two; the console's most not known) */
#define NB_LINE_MAX     NOTIF_TEXT_MAX
#define NB_SHADOW_LAYERS 8      /* the control NB_CTL_SHADOW_STEPS only: the stepped layers drawn before the smooth
                                 * profile (launcher/shadow.h) */

enum nb_mark { NB_MARK_NONE, NB_MARK_INFO, NB_MARK_USB, NB_MARK_POWER, NB_MARK_TRI, NB_MARK_DOWNLOAD, NB_MARK_GEAR,
               NB_MARK_DOCUMENT, NB_MARK_TROPHY, NB_MARK_WARN, NB_MARK_CARD /* the source's own: a title's icon, or the empty card */ };

struct nb_box {
	int x0, y0, x1, y1;             /* the plate, px */
	int bd;                         /* its edge, px */
	unsigned mark;                  /* enum nb_mark */
	int mark_x, mark_y, mark_px;
	int tile;                       /* NB_MARK_CARD: the title's tile (LIB_TILE_COVER + its slot), -1 the empty card */
	int l1_x, l1_base;              /* the source line (the type's name with Show Preview off); l1 "" none: a system
	                                 * post's line that only repeats its type's name (the type icon says it) */
	char l1[NB_LINE_MAX];
	bool l1_dim;
	int l2_x;                       /* the message (the source with Show Preview off), l2n lines (0 none) */
	unsigned l2n;
	int l2_base[NB_MSG_LINES];
	char l2[NB_MSG_LINES][NB_LINE_MAX];
	int cnt_x, cnt_base;            /* "+N", empty none: in the right-hand cluster, left of the cue */
	char cnt[12];
	int cue_x, cue_y, cue_px;       /* the Home cue's ring (the hint row's prompt circle), cue_px 0 none */
	int cue_ipx;                    /* the house inside it, centred (icons.h ICON_HOME) */
	int side;                       /* the slide's direction: +1 from the right, -1 from the left */
	unsigned sh_n;                  /* the shadow: 1 drawn, 0 none */
	int sh_dy;                      /* its offset down, px */
	int sh_ext;                     /* its reach past the moved card, px (shadow.h nb_sh e: 74 at 1080 lines) */
	int sh_e[NB_SHADOW_LAYERS];     /* NB_CTL_SHADOW_STEPS: each stepped layer's spread from the card's box, widest
	                                 * first */
	float sh_a;                     /* NB_CTL_SHADOW_STEPS: each layer's alpha (k / 2048) */
	int sx0, sy0, sx1, sy1;         /* the shadow's outer box, px (the plate's when none), kept to the screen */
};

/* The alpha (0..2048) and the offset (px) age_ms after the pop-up began, left_ms before its end. */
static inline float nb_ease_out(float t)
{
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	const float u = 1.0f - t;
	return 1.0f - u * u * u;
}
#define NB_IN_MS        200u
#define NB_OUT_MS       160u
#define NB_SLIDE        24      /* px at 1080 lines */
static inline void nb_motion(unsigned age_ms, unsigned left_ms, bool reduced, int side, unsigned h, unsigned *a,
                             int *dx, int *dy)
{
	*a = 2048u;
	*dx = *dy = 0;
	if (reduced && !(nb_ctl & NB_CTL_MOTION_ALWAYS))
		return;
	float k = 1.0f;
	if (age_ms < NB_IN_MS) {
		const float e = nb_ease_out((float)age_ms / (float)NB_IN_MS);
		k = (float)age_ms / (float)NB_IN_MS;
		if (!(nb_ctl & NB_CTL_NO_SLIDE))
			*dx = side * (int)((1.0f - e) * (float)NB_SLIDE * (float)h / 1080.0f + 0.5f);
	}
	if (left_ms < NB_OUT_MS) {
		const float o = (float)left_ms / (float)NB_OUT_MS;
		k = o < k ? o : k;
	}
	*a = (unsigned)(k * 2048.0f + 0.5f);
}

/* The time the pop-up up now first popped up (ns), kept in v while the same entry stays up: an update in place (its
 * end moved) does not slide in again, nor does a pop-up that crosses a title's start (the launcher's screens and the
 * HUD thread take it from the same v). 0 when none is up. */
struct nb_live { uint32_t id; uint64_t t_in; };
static inline uint64_t nb_live_t_in(struct nb_live *v, const struct notif_store *s)
{
	if (!s->cur) {
		v->id = 0;
		return 0;
	}
	if (s->cur != v->id) {
		v->id = s->cur;
		v->t_in = s->until - s->display_ns;
	}
	return v->t_in;
}

#endif
