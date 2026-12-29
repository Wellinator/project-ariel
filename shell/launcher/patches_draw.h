/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: a title's Patches on its page, with GPU quads (THE UI TRACK'S FILE; DESIGN/screens.md
 * "Patches"; launcher/patches.h has the rules and the strings, launcher/home_menu_draw.h draws the same view over a
 * running title). Included by launcher/home.h, whose helpers it uses.
 *
 * Settings' three columns: the categories (or, with one category, the title's cover), the rows under "Patches", the
 * panel. Both lists are clipped to their box and faded past its ends, as a storage's titles.
 */
#ifndef ARIEL_LAUNCHER_PATCHES_DRAW_H
#define ARIEL_LAUNCHER_PATCHES_DRAW_H

/* The quads of a list drawn since c (each layer's count) kept to its box, faded where rows are hidden. */
static inline void ptd_box(struct layers *L, const unsigned c[3], unsigned h, bool less, bool more)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	struct ui_list *const l[3] = { &L->under, &L->img, &L->over };
	const int b0 = S(PTG_BOX_Y), b1 = S(PTG_BOX_Y + PTG_BOX_H);
	const int ft = S(PTG_BOX_H * PTG_FADE_TOP_PC / 100), fb = S(PTG_BOX_H * PTG_FADE_BOT_PC / 100);
	for (unsigned i = 0; i < 3; i++) {
		ui_clip(l[i], c[i], b0, b1);
		if (less || more)
			ui_mask(l[i], c[i], less ? b0 : b0 - (int)h, ft, more ? b1 : b1 + (int)h, fb);
	}
#undef S
}

static inline void patches_scene(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                 const struct title *t, const struct patch_view *v, bool hints, const struct ui_theme *th)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	float glass[4], rest[4], line[4], ink[4], dim[4], focus[4], ground[4];
	ui_tok_rgba(th->glass, glass);
	ui_tok_rgba(th->line, line);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	ui_tok_rgba(th->has_focus ? th->focus : th->ink, focus);
	ui_tok_rgba(th->ground, ground);
	memcpy(rest, glass, sizeof rest);
	if (v->rail)
		rest[3] = (float)(((unsigned)(glass[3] * 2048.0f + 0.5f) * SET_UNFOCUSED + 50u) / 100u) / 2048.0f;
	if (v->many) {
		const unsigned c[3] = { L->under.n, L->img.n, L->over.n };
		for (unsigned k = 0; k < v->nc; k++) {
			const int y = pt_cat_y(v, k), base = S(ui_baseline(f, UI_BODY, y + SET_CAT_PAD_Y));
			const bool cur = v->c[k].cur, on = cur && v->rail;
			const float *col = on ? ground : cur ? ink : dim;
			if (cur)
				ps_nine(L, f, g, PS_SROW, 0, ox + S(SET_RAIL_X), S(y), S(SET_RAIL_X + SET_RAIL_W) - S(SET_RAIL_X),
				        S(y + pt_cat_h()) - S(y), on ? focus : line);
			ui_text(&L->over, f, UI_BODY, ox + S(SET_RAIL_X + SET_CAT_PAD_X), base, v->c[k].name, col);
			ui_text(&L->over, f, UI_BODY, ox + S(SET_RAIL_X + SET_RAIL_W - SET_CAT_PAD_X) -
			        ui_text_width(f, UI_BODY, v->c[k].num), base, v->c[k].num, col);
		}
		ptd_box(L, c, h, v->cless, v->cmore);
	} else if (t->tile >= 0) {      /* one category: the title's cover in the rail's place */
		const float white[4] = { 1, 1, 1, 1 };
		unsigned tx, ty;
		lib_card_xy(g, (unsigned)t->tile - LIB_TILE_COVER, false, &tx, &ty);
		ui_image_quad(&L->img, ox + S(SET_RAIL_X), S(SET_RAIL_Y), (int)g->small, (int)g->small, tx, ty, white);
	}
	{
		const unsigned c[3] = { L->under.n, L->img.n, L->over.n };
		ui_text(&L->over, f, UI_TITLE, ox + S(SET_ROWS_X + SET_ROW_PAD_X),
		        S(ui_baseline(f, UI_TITLE, SET_ROWS_Y + PTG_HEAD_PAD - v->scroll)), PATCH_LABEL, ink);
		for (unsigned k = 0; k < v->nr; k++) {
			const bool on = v->r[k].on;
			set_row_draw(L, f, g, h, ox, pt_row_y(v, k), on, on ? focus : rest, focus, v->r[k].name, v->r[k].val,
			             on ? ground : ink, on ? ground : dim, false);
		}
		ptd_box(L, c, h, v->less, v->more);
	}
	/* the panel */
	const int x = ox + S(SET_PREV_X), y = S(SET_PREV_Y), w = S(SET_PREV_X + SET_PREV_W) - S(SET_PREV_X),
	          hh = S(SET_PREV_Y + SET_PREV_H) - y, tx = ox + S(pt_text_x()), one = S(1) ? S(1) : 1;
	ps_nine(L, f, g, PS_SHEET, 0, x, y, w, hh, glass);
	ps_nine(L, f, g, PS_SHEET_EDGE, one, x, y, w, hh, line);
	const int lh = (int)ui_styles[UI_LABEL].line;
	for (unsigned k = 0; k < v->nhead; k++)
		ui_text(&L->over, f, UI_TITLE, tx, S(ui_baseline(f, UI_TITLE, SET_PREV_Y + SET_PREV_BORDER + SET_PREV_PAD +
		        (int)k * (int)ui_styles[UI_TITLE].line)), v->head[k], ink);
	for (unsigned k = 0; k < v->nnote; k++)
		ui_text(&L->over, f, UI_LABEL, tx, S(ui_baseline(f, UI_LABEL, v->note_y + (int)k * lh)), v->note[k], dim);
	const int right = ox + S(pt_text_x() + pt_text_w());
	if (v->last) {
		const int bw = S(PTG_NOTE_BAR_W) ? S(PTG_NOTE_BAR_W) : 1;
		ui_rect(&L->over, f, right - bw, S(v->bar_y), bw, S(v->bar_h), line);
		ui_rect(&L->over, f, right - bw, S(v->bar_y + v->bar_at), bw, S(v->bar_len), dim);
	}
	if (v->rule_y)
		ui_rect(&L->over, f, tx, S(v->rule_y), right - tx, one, line);
	for (unsigned k = 0; k < v->nfact; k++) {
		const int base = S(ui_baseline(f, UI_LABEL, v->fact_y + (int)k * (lh + PTG_FACT_GAP)));
		ui_text(&L->over, f, UI_LABEL, tx, base, v->fact[k].key, dim);
		ui_text(&L->over, f, UI_LABEL, right - ui_text_width(f, UI_LABEL, v->fact[k].val), base, v->fact[k].val, ink);
	}
	for (unsigned k = 0; k < v->nsay; k++)
		ui_text(&L->over, f, UI_LABEL, tx, S(ui_baseline(f, UI_LABEL, v->say_y + (int)k * lh)), v->say[k], ink);
	if (hints) {
		const struct hint hs[2] = { { PROMPT_BACK, "Back" }, { PROMPT_OK, patches_verb(v) } };
		hint_draw(L, f, g, ox, h, hs, 2, th);
		if (v->last) {          /* the right stick, left of the row */
			struct hint_pos hp[2];
			int px, rx, mx, ax, ay, aw;
			hint_row(f, hs, 2, hp);
			patches_more_lay(f, h, ox + S(hp[0].box_x), PROMPT_HINT_GAP, PROMPT_GAP, &px, &rx, &mx);
			prompt_disc(L, g, px, S(UI_HINT_Y), th);
			for (unsigned k = 0; patches_more_arrow(h, k, &ax, &ay, &aw); k++)
				ui_rect(&L->over, f, px + ax, S(UI_HINT_Y) + ay, aw, 1, ink);
			ui_text(&L->over, f, UI_LABEL, rx, S(hint_base(f)), "R", ink);
			ui_text(&L->over, f, UI_LABEL, mx, S(hint_base(f)), PATCH_MORE, ink);
		}
	}
#undef S
}

#endif
