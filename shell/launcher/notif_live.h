/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the notification banner over a running title, the loop's side
 * (sdk/PROPOSAL-notifications.md step 4, option 5A). The UI track's file. Include after home.h (nb_layout) and
 * launcher/hud_live.h (the thread that draws it).
 *
 * While a title is on the screen the launcher's loop (launcher.c title_loop) keeps the store's rules as on its own
 * screens (notify.h notif_turn: the end of the pop-up up now, the next one from the queue) and, once per change, lays the
 * banner out and hands it to the HUD thread, the overlay plane's one writer (launcher/hud_live.h hud_live_nb_set):
 *
 *   nb_title_turn(t, h, s, v, f, titles, nt, art, g, gen)
 *       t       the hand-over's state (zeroed, or t->handed false: hand at the next turn, e.g. after the thread's layer
 *               was set up anew)
 *       h       the HUD thread (its layer's size, its title's status page: the HUD's corner)
 *       s       the store; v the pop-up's first time (notif_box.h nb_live_t_in, the launcher's screens' own, so a pop-up
 *               that crosses the title's start does not slide in again)
 *       titles  for a title's notification, its name and its icon (the running title; NULL, 0 none)
 *       art, g  the launcher's atlas, its CPU copy (struct ui_image, launcher.c's, kept in RAM from the start to the
 *               end, under a title too) and its geometry: a title's icon is copied out of it (NULL: none)
 *       gen     bumped by the loop on every change of the store (launcher.c notif_sync)
 *
 * The place: nb_layout with the HUD's corner as the title's status page holds it (hud_corner), whatever the HUD's
 * level, off included: the HUD's whole rectangle (hud_box, its largest size) stays the HUD thread's at every level, written
 * transparent when the level goes off and drawn the moment the user turns it on in the Home menu, so the banner never
 * sits in it and never jumps when the HUD is turned on (Ariel's choice, 2026-12-23). The corner changed in the Home
 * menu lays it out again at the next turn. Show Preview and "+N" as on the launcher's screens. Controls
 * (shell/notif_live_test): NB_CTL_HUD_OFF_NONE (with the HUD off, the default place: NB_HUD_NONE, as if no HUD),
 * NB_CTL_HAND_EVERY (handed over at every turn, not once per change).
 *
 * The store's turn over a title (nb_title_store_turn(s, h, now)): notify.h notif_turn_drawn with the id the thread last
 * drew (hud_live_nb_drawn), so a pop-up is marked seen at its end only if the thread drew it (none drawn: no picture
 * for its box past notif_draw8.h's bound, from about 2400 lines at 16:9; it ends unseen, kept).
 *
 * The icon (nb_title_icon): a title's own notification carries its icon's pixels with the box, the same the launcher's
 * banner draws (notif_draw.h nb_mark_draw: the title's Storage card, lib_card_xy LIB_CARD_STORE, 192 px at 1080
 * lines, scaled to the 64 px column, nearest): each pixel the atlas texel its centre falls in (ui.h ui_texel, the
 * GPU's nearest sampler as the launcher's reference drawing takes it), copied once per hand-over into t->icon (a
 * static buffer, NB8_ICON_MAX square: 64 KiB, 16 KiB written at 1080 lines) and on, under the mutex, into the
 * thread's own (launcher/hud_live.h). The atlas's CPU copy is read on the loop's side only, from RAM: no GPU buffer
 * read, no file read while the title runs; the HUD thread never reads the atlas. A title the library lacks, one with
 * no icon0, or a column larger than NB8_ICON_MAX: no icon (the empty square, as on the launcher's screens). Control
 * (shell/notif_live_test): NB_CTL_ICON_DROP, the icon not copied (the empty square for every title).
 *
 * Nothing here waits for the thread: hud_live_nb_set copies the box under the HUD's own mutex (the loop's, never the
 * title's), and the thread never waits for the loop.
 */
#ifndef ARIEL_LAUNCHER_NOTIF_LIVE_H
#define ARIEL_LAUNCHER_NOTIF_LIVE_H

struct nb_title {
	bool handed;                    /* the key below handed (false: hand at the next turn) */
	uint32_t id;
	uint64_t end;
	unsigned corner, qn, gen;
	bool preview;
	struct nb_box b;                /* the box handed last */
	struct nb8_icon icon;           /* its title's icon (px 0: none) */
	unsigned hands;                 /* hand-overs (the tests' count) */
};

/* The box's title icon (b->mark NB_MARK_CARD with a tile) out of the atlas's CPU copy into o, b->mark_px square, as
 * the launcher's banner samples it; o->px 0 when none. */
static inline void nb_title_icon(struct nb8_icon *o, const struct nb_box *b, const struct ui_image *art,
                                 const struct lib_geom *g)
{
	o->px = 0;
	if (b->mark != NB_MARK_CARD || b->tile < (int)LIB_TILE_COVER || !art || !art->rgba || !g || b->mark_px <= 0 ||
	    b->mark_px > NB8_ICON_MAX || (nb_ctl & NB_CTL_ICON_DROP))
		return;
	unsigned tx, ty;
	lib_card_xy(g, (unsigned)b->tile - LIB_TILE_COVER, LIB_CARD_STORE, &tx, &ty);
	if (tx + g->store > art->w || ty + g->store > art->h)
		return;
	const int n = b->mark_px;
	for (int j = 0; j < n; j++) {
		bool near;
		const unsigned v = ui_texel(ty, j, n, g->store, &near);
		for (int i = 0; i < n; i++) {
			const unsigned u = ui_texel(tx, i, n, g->store, &near);
			memcpy(o->rgba + ((size_t)j * (unsigned)n + (unsigned)i) * 4, art->rgba + ((size_t)v * art->w + u) * 4, 4);
		}
	}
	o->px = (unsigned)n;
}

static inline void nb_title_turn(struct nb_title *t, struct hud_live *h, struct notif_store *s, struct nb_live *v,
                                 const struct ui_font *f, const struct title *titles, unsigned nt,
                                 const struct ui_image *art, const struct lib_geom *g, unsigned gen)
{
	if (!h->scr)
		return;
	unsigned corner = hudset_use(HUDSET_POSITION, h->ring ? __atomic_load_n(&h->ring->hud_corner, __ATOMIC_ACQUIRE)
	                                                      : HUDP_DEFAULT);
	if ((nb_ctl & NB_CTL_HUD_OFF_NONE) && h->ring && __atomic_load_n(&h->ring->hud, __ATOMIC_ACQUIRE) == HUD_OFF)
		corner = NB_HUD_NONE;   /* the control: the default place with the HUD off */
	const uint64_t t_in = nb_live_t_in(v, s);
	const bool preview = !s->no_preview;
	if (t->handed && !(nb_ctl & NB_CTL_HAND_EVERY) && t->id == s->cur && t->end == s->until && t->corner == corner &&
	    t->qn == s->qn && t->gen == gen && t->preview == preview)
		return;
	t->handed = true;
	t->id = s->cur;
	t->end = s->until;
	t->corner = corner;
	t->qn = s->qn;
	t->gen = gen;
	t->preview = preview;
	t->hands++;
	const struct notif *n = notif_shown_entry(s);
	if (!n) {
		hud_live_nb_set(h, NULL, NULL, 0, 0, 0);
		return;
	}
	nb_layout(f, h->scr_w, h->scr_h, corner, n, s->qn, preview || (nb_ctl & NB_CTL_PREVIEW_FIXED), titles, nt, &t->b);
	nb_title_icon(&t->icon, &t->b, art, g);
	hud_live_nb_set(h, &t->b, &t->icon, s->cur, t_in, s->until);
}

/* The store's turn over a title (the loop's, before nb_title_turn): a pop-up seen at its end only if the HUD thread
 * drew it. True when what pops up changed. */
static inline bool nb_title_store_turn(struct notif_store *s, struct hud_live *h, uint64_t now)
{
	return notif_turn_drawn(s, now, hud_live_nb_drawn(h));
}

#endif
