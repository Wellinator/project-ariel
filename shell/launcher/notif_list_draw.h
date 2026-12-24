/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the notification bell, its counter and the panel it expands on the launcher's screens
 * (sdk/PROPOSAL-notifications.md 6A, step 5; the author, 2026-12-23: "a bell notification button next to the power
 * button, with a counter, that expands the notifications when pressed"). The UI track's file. Included by
 * launcher/home.h before settings_scene (it draws with home.h's pill_draw, ps_nine, ps_draw, hint_draw and ui_cut), as
 * about_draw.h is. GPU quads only: the CPU makes the view (nl_view, a sort of at most 64 entries) and the layout
 * (launcher/notif_panel.h) once per frame the reference is built, the GPU draws them; the opening's motion is the
 * GPU's from its factor alone (shell/ui_move.vert).
 *
 * The same panel as the Home menu's over a running title (launcher/home_menu_draw.h, drawn there on the CPU by the HUD
 * thread): the rules and the words are launcher/notif_list.h's, the layout launcher/notif_panel.h's.
 *   - the bell (bell_draw, from bar_draw): the power button's twin, UI_PWR_GAP left of it (layout.h UI_BELL_X): the
 *     status pill's 48 px disc in glass, the 24 px bell (icons.h ICON_BELL, the set's atlas row) in ink; focused (or
 *     its panel open) the disc in the focus colour and the icon in the ground's, as the power button;
 *   - the counter: the unseen count (notif_panel.h nlp_badge_text: "9+" past 9, none at 0) in Label, in the ground's
 *     colour, its ink centred (notif_panel.h nlp_badge_pen), on an ink pill UI_BADGE_H tall (the menu item's 14 px
 *     corners) on the bell's rim at its top right, above the icon; ink, not mint (the
 *     One Mint Rule keeps mint for the focus);
 *   - the panel (nlp_scene, from scene after the power menu): what the section drew under its box is cut (as the power
 *     menu's), the menu's glass-strong and its 1 px edge, the items (the focused one filled in the focus colour, its
 *     texts in the ground's), the unseen dot (PS_DOT), the source lines and values in dim, the notes in Label dim; the
 *     hint row: Delete (Square) on a notification and on the opened one, Back, the confirm's verb (Change on Do Not
 *     Disturb, Open on a notification, Select on the menu's item, the question's focused answer);
 *   - the opening: the panel's quads come down NLP_DROP px and fade in from transparent at the state's nlp_e (the
 *     move's 260 ms, --ease; launcher.c starts it when the panel opens); only when nothing else on the screen moves
 *     (every list's e 0), else at once. It closes at once.
 *   bell_draw(L, f, g, ox, h, s, p, on, th)      the bell and its counter
 *   nlp_scene(L, f, g, h, ox, t, nt, s, th)      the panel and its hints
 */
#ifndef ARIEL_LAUNCHER_NOTIF_LIST_DRAW_H
#define ARIEL_LAUNCHER_NOTIF_LIST_DRAW_H

#include "notif_list.h"
#include "notif_panel.h"

/* A title's name by its id (launcher/notif_list.h nl_name_fn over home.h's titles; game titles only, as the banner's
 * nb_title_of) */
static inline const char *nld_title_name(const void *tv, unsigned nt, const char *id)
{
	const struct title *t = tv;
	for (unsigned i = 0; t && i < nt; i++)
		if (t[i].game && t[i].id[0] && !strcmp(t[i].id, id))
			return t[i].name;
	return NULL;
}

/* The list's hints (as launcher/home_menu_draw.h hmd_list_hints): Delete on a notification, Back, the confirm's verb */
static inline unsigned nld_hints(const struct nl_view *v, struct hint hs[3])
{
	unsigned n = 0;
	if ((v->at == NL_LIST && v->sel > 0) || v->at == NL_OPEN)
		hs[n++] = (struct hint){ PROMPT_DEL, "Delete" };
	hs[n++] = (struct hint){ PROMPT_BACK, "Back" };
	if (v->at == NL_LIST)
		hs[n++] = (struct hint){ PROMPT_OK, v->sel ? "Open" : "Change" };
	else if (v->at == NL_MENU)
		hs[n++] = (struct hint){ PROMPT_OK, "Select" };
	else if (v->at == NL_ASK)
		hs[n++] = (struct hint){ PROMPT_OK, v->asel ? NL_DEL_ANSWER : NL_KEEP };
	return n;
}

static inline void bell_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, int ox, unsigned h,
                             const struct state *s, const struct bar_pos *p, bool on, const struct ui_theme *th)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	float glass[4], ink[4], focus[4], ground[4];
	ui_tok_rgba(th->glass, glass);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	pill_draw(L, f, g, ox, h, PILL_STATUS, p->bell_x, UI_STATUS_Y, UI_PWR_D, on ? focus : glass);
	unsigned ix, iy;
	lib_icon_xy(g, &ix, &iy);
	const int ipx = (int)icon_px(h);
	ui_image_quad(&L->img, ox + S(p->bell_icon_x), S(p->pwr_icon_y), ipx, ipx, ix + icon_x(ICON_BELL, h), iy,
	              on ? ground : ink);
	/* the counter: the corners after the icon in the image list, the rest and the digits in the text list, so the
	 * pill lies over the icon's corner */
	const unsigned unseen = s->nstore ? nl_unseen(&s->nl, s->nstore) : 0u;
	char t[16];
	nlp_badge_text(unseen, t, sizeof t);
	int bx, bw;
	nlp_badge(f, unseen, h, &bx, &bw);
	if (!bw)
		return;
	int by, bh;
	nlp_badge_rows(h, &by, &bh);
	const int x = ox + bx;
	unsigned tx, ty;
	lib_ps_xy(g, &tx, &ty);
	tx += ps_x(PS_MENU_IT, g->lines);
	ty += ps_y(PS_MENU_IT, g->lines);
	const int side = (int)ps_h_px(PS_MENU_IT, g->lines), r = side / 2;
	const unsigned e = (unsigned)(side - r);
	ui_image_quad(&L->img, x, by, r, r, tx, ty, ink);
	ui_image_quad(&L->img, x + bw - r, by, r, r, tx + e, ty, ink);
	ui_image_quad(&L->img, x, by + bh - r, r, r, tx, ty + e, ink);
	ui_image_quad(&L->img, x + bw - r, by + bh - r, r, r, tx + e, ty + e, ink);
	ui_rect(&L->over, f, x + r, by, bw - 2 * r, bh, ink);
	ui_rect(&L->over, f, x, by + r, r, bh - 2 * r, ink);
	ui_rect(&L->over, f, x + bw - r, by + r, r, bh - 2 * r, ink);
	int pen, base;
	nlp_badge_pen(f, t, x, bw, by, bh, &pen, &base);
	ui_text(&L->over, f, UI_LABEL, pen, base, t, ground);
#undef S
}

/* The quads of l from first on fade in from transparent (each from its own colour, alpha 0) while they come down
 * from b's start to its place: the panel's opening at the list's factor e */
static inline void nld_open_move(struct ui_list *l, unsigned first, const struct ui_mbox *b)
{
	ui_move_quads(l, first, b, UI_ANCHOR_LOW, UI_ANCHOR_LOW);
	for (unsigned i = first; i < l->n; i++) {
		l->q[i].mc = true;
		memcpy(l->q[i].frgba, l->q[i].rgba, sizeof l->q[i].frgba);
		l->q[i].frgba[3] = 0.0f;
	}
}

static inline void nlp_scene(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                             const struct title *t, unsigned nt, const struct state *s, const struct ui_theme *th)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	float strong[4], line[4], ink[4], dim[4], focus[4], ground[4];
	ui_tok_rgba(th->glass_strong, strong);
	ui_tok_rgba(th->line, line);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	static struct nl_view v;
	static struct nlp_lay l;
	nl_view(&v, s->nstore, &s->nl, nld_title_name, t, nt);
	nlp_layout(f, &v, h, &l);
	const int x = ox + S(l.x), y = S(l.y), w = S(l.x + l.w) - S(l.x), hh = S(l.y + l.h) - y;
	ui_cut(&L->under, x, y, x + w, y + hh);
	ui_cut(&L->img, x, y, x + w, y + hh);
	ui_cut(&L->over, x, y, x + w, y + hh);
	const bool anim = s->nlp_in && s->nlp_e < 1.0f && L->under.e == 0.0f && L->img.e == 0.0f && L->over.e == 0.0f;
	const unsigned n0[3] = { L->under.n, L->img.n, L->over.n };
	ps_nine(L, f, g, PS_MENU, 0, x, y, w, hh, strong);
	ps_nine(L, f, g, PS_MENU_EDGE, S(PS_EDGE_W) ? S(PS_EDGE_W) : 1, x, y, w, hh, line);
	const int px = UI_PMENU_IT_PAD_X, tx = ox + S(l.it_x + px);
	for (unsigned k = 0; k < l.nq; k++)
		ui_text(&L->over, f, UI_LABEL, tx, S(ui_baseline(f, UI_LABEL, l.q_y + (int)k * (int)ui_styles[UI_LABEL].line)),
		        l.q[k], dim);
	if (l.open) {
		ui_text(&L->over, f, UI_BODY, tx, S(ui_baseline(f, UI_BODY, l.head_y)), l.head, ink);
		ui_text(&L->over, f, UI_LABEL, tx, S(ui_baseline(f, UI_LABEL, l.facts_y)), l.facts, dim);
		for (unsigned k = 0; k < l.nmsg; k++)
			ui_text(&L->over, f, UI_BODY, tx,
			        S(ui_baseline(f, UI_BODY, l.msg_y + (int)k * (int)ui_styles[UI_BODY].line)), l.msg[k], ink);
	}
	const int right = ox + S(l.it_x + l.it_w - px);
	for (unsigned k = 0; k < l.nit; k++) {
		const struct nlp_item *it = &l.it[k];
		const int iy = l.it_y[k], base = S(ui_baseline(f, UI_BODY, iy + UI_PMENU_IT_PAD_Y));
		if (it->on)
			ps_nine(L, f, g, PS_MENU_IT, 0, ox + S(l.it_x), S(iy), S(l.it_x + l.it_w) - S(l.it_x), S(iy + l.it_h) - S(iy),
			        focus);
		const float *tc = it->on ? ground : it->dim ? dim : ink, *vc = it->on ? ground : dim;
		if (it->note) {
			if (it->dot)
				ps_draw(L, g, PS_DOT, tx, S(iy + (l.it_h - PS_DOT_D) / 2), it->on ? ground : ink);
			ui_text(&L->over, f, UI_BODY, ox + S(l.it_x + px + NLP_DOT_D + NLP_MARK_GAP), base, it->text, tc);
			ui_text(&L->over, f, UI_BODY, right - ui_text_width(f, UI_BODY, it->src), base, it->src, vc);
		} else {
			ui_text(&L->over, f, UI_BODY, tx, base, it->text, tc);
			if (it->value[0])
				ui_text(&L->over, f, UI_BODY, right - ui_text_width(f, UI_BODY, it->value), base, it->value, vc);
		}
	}
	for (unsigned k = 0; k < l.nfoot; k++)
		ui_text(&L->over, f, UI_LABEL, tx, S(ui_baseline(f, UI_LABEL, l.foot_y + (int)k * (int)ui_styles[UI_LABEL].line)),
		        l.foot[k], dim);
	if (anim) {
		const struct ui_mbox b = { (float)x, (float)(y - S(NLP_DROP)), (float)w, (float)hh, x, y, w, hh };
		nld_open_move(&L->under, n0[0], &b);
		nld_open_move(&L->img, n0[1], &b);
		nld_open_move(&L->over, n0[2], &b);
		L->under.e = L->img.e = L->over.e = s->nlp_e;
	}
#undef S
	struct hint hs[3];
	hint_draw(L, f, g, ox, h, hs, nld_hints(&v, hs), th);
}

#endif
