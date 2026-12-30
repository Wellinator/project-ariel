/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Settings > System > System Software: the drawing (launcher/update_screen.h has the words and the
 * rules; DESIGN/screens.md "Settings, System Software"). Included by launcher/home.h before settings_scene: it draws
 * with home.h's set_row_draw, notice_wrap and set_bar_part. Checked by shell/update_screen_test.
 */
#ifndef ARIEL_LAUNCHER_UPDATE_DRAW_H
#define ARIEL_LAUNCHER_UPDATE_DRAW_H

#include "update_screen.h"

#define UPP_PAR_GAP     16      /* between the panel's paragraphs, and its groups (design px) */
#define UPP_BAR_GAP     20      /* over and under the bar */

/* The rows under their header, or the question's two answers under its line; an off row in focus keeps the ring and no fill */
static inline void upp_rows_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                 const struct upd_run *r, const struct upp_ui *u, const struct upp_row *w, unsigned n,
                                 const float rest[4], const float focus[4], const float ink[4], const float dim[4],
                                 const float ground[4])
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	char q[80];
	if (r->version[0])
		snprintf(q, sizeof q, "Install ArielOS %s?", r->version);
	else                                    /* a launcher started again under an install (update_run.h upd_found) */
		snprintf(q, sizeof q, "Install the new version?");
	ui_text(&L->over, f, UI_TITLE, ox + S(SET_ROWS_X + SET_ROW_PAD_X),
	        S(ui_baseline(f, UI_TITLE, SET_ROWS_Y + SET_SQ_PAD_TOP)), u->ask ? q : UPP_LABEL, ink);
	for (unsigned j = 0; j < n; j++) {
		const unsigned i = set_row_last(j, n, u->sel);
		const bool on = i == u->sel, off = !u->ask && w[i].off, fill = on && !off;
		set_row_draw(L, f, g, h, ox, set_list_row_y(i, 0), on, fill ? focus : rest, focus,
		             u->ask ? (i ? UPP_INSTALL : UPP_NOT_NOW) : w[i].label, u->ask ? "" : w[i].value,
		             fill ? ground : off ? dim : ink, fill ? ground : dim, false);
	}
#undef S
}

/* The panel's content under its frame, down to design y foot. facts_last: System's row (its note first) */
static inline void upp_panel_draw(struct layers *L, const struct ui_font *f, const struct lib_geom *g, unsigned h, int ox,
                                  const struct upp_panel *p, unsigned ms, bool facts_last, int foot, const float line[4],
                                  const float ink[4], const float dim[4], const float focus[4])
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const struct set_pos sp = set_pos();
	const int lh = (int)ui_styles[UI_LABEL].line, th = (int)ui_styles[UI_TITLE].line;
	char l[SET_NOTE_LINES][200];
	int y = sp.title_top;
	const unsigned nh = notice_wrap(f, UI_TITLE, p->head, S(sp.note_w), l, 3);
	for (unsigned k = 0; k < nh; k++, y += th)
		ui_text(&L->over, f, UI_TITLE, ox + S(sp.text_x), S(ui_baseline(f, UI_TITLE, y)), l[k], ink);
	y += SET_NOTE_GAP;
	if (p->bar != UPP_BAR_NONE) {
		y += UPP_BAR_GAP - SET_NOTE_GAP;
		const int bl = ox + S(sp.text_x), br = ox + S(sp.text_x + sp.note_w), y0 = S(y), hh = S(y + PS_BAR_D) - y0;
		int a = 0, b = p->bar < 0 ? 0 : (int)((long)(br - bl) * p->bar / 100);
		if (p->bar == UPP_BAR_MOVES)    /* no figure: the launch bar's segment, in its colour (launcher/launch.h) */
			copy_sweep_seg(br - bl, ms, &a, &b);
		ps_pill(L, f, g, PS_BAR_L, bl, br, y0, y0 + hh, 0, line);
		if (b > a)
			set_bar_part(L, f, g, bl, br, y0, hh, bl + a, bl + b, p->bar == UPP_BAR_MOVES ? focus : ink);
		y += PS_BAR_D + UPP_BAR_GAP;
	}
	for (unsigned part = 0; part < 2; part++) {
		if (part == (facts_last ? 1u : 0u)) {
			for (unsigned i = 0; i < p->nfact; i++, y += lh + SET_FACT_GAP) {
				const int base = S(ui_baseline(f, UI_LABEL, y));
				ui_text(&L->over, f, UI_LABEL, ox + S(sp.text_x), base, p->fact[i][0], dim);
				ui_text(&L->over, f, UI_LABEL, ox + S(sp.text_x + sp.note_w) - ui_text_width(f, UI_LABEL, p->fact[i][1]),
				        base, p->fact[i][1], ink);
			}
			y += p->nfact ? UPP_PAR_GAP - SET_FACT_GAP : 0;
			continue;
		}
		for (unsigned i = 0; i < p->npar; i++, y += UPP_PAR_GAP) {
			const int room = (foot - y) / lh;
			const unsigned n = room <= 0 ? 0 : notice_wrap(f, UI_LABEL, p->par[i].text, S(sp.note_w + ((upp_ctl & UPP_CTL_WIDE) ? 40 : 0)), l,
			                                               room < SET_NOTE_LINES ? (unsigned)room : SET_NOTE_LINES);
			for (unsigned k = 0; k < n; k++, y += lh)
				ui_text(&L->over, f, UI_LABEL, ox + S(sp.text_x), S(ui_baseline(f, UI_LABEL, y)), l[k],
				        p->par[i].ink ? ink : dim);
		}
	}
#undef S
}

#endif /* ARIEL_LAUNCHER_UPDATE_DRAW_H */
