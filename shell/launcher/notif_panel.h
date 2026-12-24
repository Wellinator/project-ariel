/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the notification bell's counter and the panel it expands, laid out once for both of
 * their painters (sdk/PROPOSAL-notifications.md 6A, step 5; the author, 2026-12-23: "a bell notification button next to
 * the power button, with a counter, that expands the notifications when pressed"). The UI track's file. No drawing:
 * launcher/notif_list_draw.h paints this layout with GPU quads on the launcher's screens, launcher/home_menu_draw.h
 * on the CPU in the HUD thread's layer over a running title; both read the same nl_view (launcher/notif_list.h) and
 * this layout, so the two places show the same panel to the pixel's rule.
 *
 * All of it Ariel's (no source gives the console's look; DESIGN/components.md "Notification bell"):
 *   - the counter: the notifications not seen yet (nl_view's unseen), "1" to "9", then "9+" (NLP_BADGE_CAP); none at 0;
 *   - the panel: the power menu's box (DESIGN/components.md "Menus": glass-strong, 1 px line, 8 px padding, items
 *     8 x 20 px padding, the focused item filled) UI_NLP_W wide, its right edge the bell's, its top UI_PMENU_Y;
 *   - the list: item 0 Do Not Disturb (its value On / Off), then at most NL_SHOWN notifications, the newest first,
 *     each its unseen dot (PS_DOT_D, NLP_MARK_GAP to the message), its message cut with "...", its source line at the
 *     right (at most NLP_SRC_W); none kept: one dim item "No notifications"; under the items a foot in Label dim (the
 *     focused one's type, place and "not seen yet", or what Do Not Disturb does; then "Options: Delete All
 *     Notifications.", the one key the hint row has no prompt for); the type is left out when the row's source line
 *     already is the type's name (a system post, nl_row repeat). The keys the hint row shows (Delete, Back, Open) are
 *     not written again in the foot (the author, 2026-12-23: "duplicated hints");
 *   - opened (NL_OPEN): its source line (Body), its type (Label dim; none when the line is the type's name), its
 *     whole message (Body, at most NLP_MSG_LINES lines); no foot (Delete and Back are the hint row's);
 *   - Options (NL_MENU): the menu's note above its one item, Delete All Notifications (focused);
 *   - the question (NL_ASK): "Delete all N notifications?" and what it does, above Keep (focused) and Delete All, as
 *     the power menu asks above its two rows;
 *   - the opening: on the launcher's screens the panel comes down NLP_DROP px while it fades in, over the move's time
 *     and curve (launcher/move.h MOVE_MS, --ease), drawn by the GPU from the factor alone; it closes at once. Over a
 *     title it opens at once (the Home menu over a title has no motion yet, shell/README.md).
 *
 *   nlp_badge_text(unseen, out, n)        the counter's text ("" at 0)
 *   nlp_badge(f, unseen, h, *x, *w)       the counter's box (screen px from the grid's left; w 0: none)
 *   nlp_badge_rows(h, *y, *bh)            the counter's top and height (screen px)
 *   nlp_badge_pen(f, t, x, w, y, h, *px, *base)  where its text t goes: its ink centred in the box x, y, w x h
 *   nlp_layout(f, v, h, o)                the panel's box and parts for view v on a screen h lines tall
 */
#ifndef ARIEL_LAUNCHER_NOTIF_PANEL_H
#define ARIEL_LAUNCHER_NOTIF_PANEL_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "layout.h"
#include "notif_list.h"

#define NLP_BADGE_CAP   9u      /* the counter's last number; past it "9+" (Ariel's) */
#define NLP_SRC_W       240     /* a notification item's source line at most (grid px) */
#define NLP_MARK_GAP    12      /* the unseen dot to the message */
#define NLP_DOT_D       12      /* the unseen dot (page_shapes.h PS_DOT_D, the panel's own copy for the HUD thread) */
#define NLP_SRC_GAP     24      /* the message to the source line (a row's value gap, SET_ROW_VGAP) */
#define NLP_Q_LINES     4       /* the question's or the menu's note's Label lines at most */
#define NLP_FOOT_LINES  3       /* the foot's Label lines at most */
#define NLP_MSG_LINES   8       /* an opened notification's message lines at most */
#define NLP_DROP        8       /* the opening's drop (grid px) */
#define NLP_FOOT_DND    "Mutes every pop-up, here and over a game, until it is turned off or the system restarts. " \
	"Notifications still come into this list, unseen."
#define NLP_FOOT_KEYS   "Options: Delete All Notifications."     /* the one key the hint row has no prompt for */
#define NLP_FOOT_KEYS_OLD "Select opens it. Square deletes it. Options: Delete All Notifications." /* NLP_CTL_FOOT_KEYS */
#define NLP_BELL_NAME   "Notifications"         /* the bell's name (pad_ctl's item, the Home menu's panel heading) */

/* Controls of shell/notif_list_test only (nlp_ctl): NLP_CTL_BADGE_ZERO (the counter shown at 0, "0"), NLP_CTL_NO_CAP
 * (the counter's number past NLP_BADGE_CAP, no "9+"), NLP_CTL_ON_ICON (the counter's top 6 px above the bell's, as
 * before the author's 2026-12-23 look: over the icon), NLP_CTL_FOOT_KEYS (the foot repeats the hint row's keys, as
 * before 2026-12-23: "Select opens it. Square deletes it." in the list, NL_OPEN_KEYS under an opened one) */
enum { NLP_CTL_BADGE_ZERO = 1u << 0, NLP_CTL_NO_CAP = 1u << 1, NLP_CTL_ON_ICON = 1u << 2, NLP_CTL_FOOT_KEYS = 1u << 3 };
static unsigned nlp_ctl;

/* The counter's text: "" at 0, the number to NLP_BADGE_CAP, then "9+" */
static inline void nlp_badge_text(unsigned unseen, char *out, size_t n)
{
	if (!n)
		return;
	if (!unseen && !(nlp_ctl & NLP_CTL_BADGE_ZERO))
		out[0] = 0;
	else if (unseen <= NLP_BADGE_CAP || (nlp_ctl & NLP_CTL_NO_CAP))
		snprintf(out, n, "%u", unseen);
	else
		snprintf(out, n, "%u+", NLP_BADGE_CAP);
}

/* The ink of t in Label as the font's table holds it (the glyphs' boxes, their edge pixels with them): from the pen,
 * left x0 and width w; from the baseline, top y0 and height h. The counter centres this box, not the pen's advance and
 * the line's box: a digit's side bearings and the line's leading would set it off its pill's middle. */
static inline void nlp_badge_ink(const struct ui_font *f, const char *t, int *x0, int *w, int *y0, int *h)
{
	int pen = 0, l = 0, r = 0, top = 0, bot = 0;
	bool any = false;
	while (*t) {
		const struct afn_glyph *g = ui_glyph(f, UI_LABEL, ui_utf8_next(&t));
		if (!g)
			continue;
		if (g->w && g->h) {
			const int gl = pen + g->xoff, gr = gl + g->w, gt = g->yoff, gb = gt + g->h;
			l = any && l < gl ? l : gl;
			r = any && r > gr ? r : gr;
			top = any && top < gt ? top : gt;
			bot = any && bot > gb ? bot : gb;
			any = true;
		}
		pen += g->advance;
	}
	*x0 = l;
	*w = r - l;
	*y0 = top;
	*h = bot - top;
}

/* The counter's box on a screen h lines tall, px from the grid's left (the caller adds its ox): left x, width w (0: no
 * counter); its rows nlp_badge_rows, its right edge the bell's; its width the text's ink and UI_BADGE_PAD_X each
 * side, at least a circle. */
static inline void nlp_badge(const struct ui_font *f, unsigned unseen, unsigned h, int *x, int *w)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	char t[16];
	nlp_badge_text(unseen, t, sizeof t);
	*x = S(UI_BELL_X + UI_PWR_D);
	*w = 0;
	if (!t[0])
		return;
	int ix, iw, iy, ih;
	nlp_badge_ink(f, t, &ix, &iw, &iy, &ih);
	int bw = S(2 * UI_BADGE_PAD_X) + iw;
	if (bw < S(UI_BADGE_H))
		bw = S(UI_BADGE_H);
	*w = bw;
	*x -= bw;
#undef S
}

/* The counter's top y and height bh on a screen h lines tall (screen px): S(UI_STATUS_Y - UI_BADGE_DY), S(UI_BADGE_H)
 * tall, its bottom on the bell's icon's top */
static inline void nlp_badge_rows(unsigned h, int *y, int *bh)
{
#define S(v) ((int)((long)(v) * (long)h / 1080))
	const int dy = (nlp_ctl & NLP_CTL_ON_ICON) ? 6 : UI_BADGE_DY;
	*y = S(UI_STATUS_Y - dy);
	*bh = S(UI_STATUS_Y - dy + UI_BADGE_H) - *y;
#undef S
}

/* The pen x and the baseline that put t's ink in the middle of the counter's box (x, y, w x h, screen px): both
 * painters call it on the box they fill, so the digits sit alike in both. */
static inline void nlp_badge_pen(const struct ui_font *f, const char *t, int x, int w, int y, int h, int *pen, int *base)
{
	int ix, iw, iy, ih;
	nlp_badge_ink(f, t, &ix, &iw, &iy, &ih);
	*pen = x + ui_floor_half(w - iw) - ix;
	*base = y + ui_floor_half(h - ih) - iy;
}

/* s cut to max_w px in a style, ending in "..." when cut (launcher/home.h fit_text's rule) */
static inline void nlp_fit(const struct ui_font *f, unsigned st, const char *s, int max_w, char *out, size_t n)
{
	snprintf(out, n, "%.*s", (int)n - 1, s);
	if (ui_text_width(f, st, out) <= max_w)
		return;
	size_t k = strlen(out);
	while (k > 0) {
		do
			k--;
		while (k > 0 && ((unsigned char)out[k] & 0xc0) == 0x80);
		char t[256];
		snprintf(t, sizeof t, "%.*s...", (int)k, out);
		if (ui_text_width(f, st, t) <= max_w || !k) {
			snprintf(out, n, "%.*s", (int)n - 1, t);
			return;
		}
	}
}

/* s wrapped at spaces into lines of at most max_w px (launcher/home.h notice_wrap's rule: a word wider than a line is
 * cut); the last line kept cut with "..." when the text goes on past nmax lines. Returns the lines. */
static inline unsigned nlp_wrap(const struct ui_font *f, unsigned st, const char *s, int max_w, char out[][200],
                                unsigned nmax)
{
	unsigned n = 0;
	char line[200] = "";
	while (*s == ' ')
		s++;
	while (*s && n < nmax) {
		const char *e = s;
		while (*e && *e != ' ')
			e++;
		char word[200], test[400];
		snprintf(word, sizeof word, "%.*s", (int)(e - s < 199 ? e - s : 199), s);
		snprintf(test, sizeof test, "%s%s%s", line, line[0] ? " " : "", word);
		if (ui_text_width(f, st, test) <= max_w) {
			snprintf(line, sizeof line, "%.199s", test);
			s = e;
			while (*s == ' ')
				s++;
			continue;
		}
		if (line[0]) {
			snprintf(out[n++], 200, "%s", line);
			line[0] = 0;
			continue;
		}
		nlp_fit(f, st, word, max_w, out[n++], 200);
		s = e;
		while (*s == ' ')
			s++;
	}
	if (line[0] && n < nmax)
		snprintf(out[n++], 200, "%s", line);
	else if (line[0] && n) {        /* more than nmax lines: the last one says it goes on */
		char t[420];
		snprintf(t, sizeof t, "%s %s", out[n - 1], line);
		nlp_fit(f, st, t, max_w, out[n - 1], 200);
	}
	return n;
}

/* One item of the panel: its text (cut), its value at the right (Do Not Disturb's), the source line at the right
 * (a notification's, cut), the unseen dot, dim (the empty list's item, a value), focused */
struct nlp_item {
	char text[200], value[16], src[160];
	bool dot, dim, on, note;        /* note: a notification's item (dot column, source line) */
};

struct nlp_lay {
	int x, y, w, h;                 /* the box (grid px) */
	int it_x, it_w, it_h;           /* the items' box: inside the border and the padding */
	unsigned nit;
	int it_y[NL_SHOWN + 1];
	struct nlp_item it[NL_SHOWN + 1];
	unsigned nq;                    /* Label dim lines above the items (the menu's note, the question) */
	int q_y;
	char q[NLP_Q_LINES][200];
	bool open;                      /* NL_OPEN: the head, the facts and the message in the items' place */
	int head_y, facts_y, msg_y;
	char head[200], facts[200];
	unsigned nmsg;
	char msg[NLP_MSG_LINES][200];
	unsigned nfoot;                 /* Label dim lines under the items */
	int foot_y;
	char foot[NLP_FOOT_LINES][200];
};

/* A grid length on a screen h lines tall (launcher/home.h S()) */
static inline int nlp_s(unsigned h, int v) { return (int)((long)v * (long)h / 1080); }

/* The panel for view v on a screen h lines tall (the texts cut and wrapped at that scale, as the power menu's
 * pwr_layout wraps its question) */
static inline void nlp_layout(const struct ui_font *f, const struct nl_view *v, unsigned h, struct nlp_lay *o)
{
	memset(o, 0, sizeof *o);
	const int in = UI_PMENU_BORDER + UI_PMENU_PAD, px = UI_PMENU_IT_PAD_X;
	o->w = UI_NLP_W;
	o->x = UI_BELL_X + UI_PWR_D - o->w;
	o->y = UI_PMENU_Y;
	o->it_x = o->x + in;
	o->it_w = o->w - 2 * in;
	o->it_h = (int)ui_styles[UI_BODY].line + 2 * UI_PMENU_IT_PAD_Y;
	const int tw = nlp_s(h, o->it_w - 2 * px);
	int y = o->y + in;
	if (v->at == NL_OPEN && v->has_cur) {
		o->open = true;
		o->head_y = y + UI_PMENU_IT_PAD_Y;
		nlp_fit(f, UI_BODY, v->cur.line, tw, o->head, sizeof o->head);
		o->facts_y = o->head_y + (int)ui_styles[UI_BODY].line;
		/* its type under the line, none when the line is the type's name (a system post: the same words twice) */
		if (!v->cur.repeat)
			snprintf(o->facts, sizeof o->facts, "%s", notif_type_name(v->cur.type));
		o->msg_y = (o->facts[0] ? o->facts_y + (int)ui_styles[UI_LABEL].line : o->facts_y) + UI_PMENU_IT_PAD_Y;
		o->nmsg = nlp_wrap(f, UI_BODY, v->cur.text, tw, o->msg, NLP_MSG_LINES);
		y = o->msg_y + (int)o->nmsg * (int)ui_styles[UI_BODY].line;
		if (nlp_ctl & NLP_CTL_FOOT_KEYS) {      /* the control: the keys again, under the hint row's Delete and Back */
			o->foot_y = y + UI_PMENU_Q_PAD_T;
			o->nfoot = nlp_wrap(f, UI_LABEL, NL_OPEN_KEYS, tw, o->foot, NLP_FOOT_LINES);
			y = o->foot_y + (int)o->nfoot * (int)ui_styles[UI_LABEL].line + UI_PMENU_Q_PAD_B;
		} else
			y += UI_PMENU_IT_PAD_Y;         /* the keys are the hint row's (Delete, Back): no foot */
		o->h = y + in - o->y;
		return;
	}
	if (v->at == NL_MENU || v->at == NL_ASK) {
		char q[400], a[120];
		if (v->at == NL_ASK) {
			nl_ask_text(v->n, a, sizeof a);
			snprintf(q, sizeof q, "%s %s", a, NL_ASK_NOTE);
		} else
			snprintf(q, sizeof q, "%s", NL_MENU_NOTE);
		o->q_y = y + UI_PMENU_Q_PAD_T;
		o->nq = nlp_wrap(f, UI_LABEL, q, tw, o->q, NLP_Q_LINES);
		y = o->q_y + (int)o->nq * (int)ui_styles[UI_LABEL].line + UI_PMENU_Q_PAD_B;
		static const char *const ans[2] = { NL_KEEP, NL_DEL_ANSWER };
		o->nit = v->at == NL_ASK ? 2 : 1;
		for (unsigned k = 0; k < o->nit; k++, y += o->it_h) {
			o->it_y[k] = y;
			snprintf(o->it[k].text, sizeof o->it[k].text, "%s", v->at == NL_ASK ? ans[k] : NL_DEL_ALL);
			o->it[k].on = v->at == NL_ASK ? k == v->asel : true;
		}
		o->h = y + in - o->y;
		return;
	}
	/* the list: Do Not Disturb, the notifications (or the empty item), the foot */
	o->it_y[0] = y;
	snprintf(o->it[0].text, sizeof o->it[0].text, "%s", NL_DND_LABEL);
	snprintf(o->it[0].value, sizeof o->it[0].value, "%s", v->dnd ? "On" : "Off");
	o->it[0].on = v->sel == 0;
	o->nit = 1;
	y += o->it_h;
	if (!v->n) {
		o->it_y[1] = y;
		snprintf(o->it[1].text, sizeof o->it[1].text, "%s", NL_EMPTY);
		o->it[1].dim = true;
		o->nit = 2;
		y += o->it_h;
	}
	for (unsigned k = 0; k < v->nrows && o->nit < NL_SHOWN + 1; k++, y += o->it_h) {
		struct nlp_item *it = &o->it[o->nit];
		const struct nl_row *r = &v->row[k];
		o->it_y[o->nit++] = y;
		it->note = true;
		it->dot = !r->seen;
		it->on = v->sel == v->top + 1 + k;
		nlp_fit(f, UI_BODY, r->line, nlp_s(h, NLP_SRC_W), it->src, sizeof it->src);
		const int sw = ui_text_width(f, UI_BODY, it->src);
		const int mx = o->it_x + px + NLP_DOT_D + NLP_MARK_GAP, right = o->it_x + o->it_w - px;
		nlp_fit(f, UI_BODY, r->text, nlp_s(h, right) - sw - nlp_s(h, NLP_SRC_GAP) - nlp_s(h, mx), it->text, sizeof it->text);
	}
	char foot[400];
	if (v->sel && v->has_cur)       /* its type (none when its line at the right is the type's name), place, unseen */
		snprintf(foot, sizeof foot, "%s%s%u of %u%s. %s", v->cur.repeat ? "" : notif_type_name(v->cur.type),
		         v->cur.repeat ? "" : " \xc2\xb7 ", v->sel, v->n, v->cur.seen ? "" : " \xc2\xb7 not seen yet",
		         (nlp_ctl & NLP_CTL_FOOT_KEYS) ? NLP_FOOT_KEYS_OLD : NLP_FOOT_KEYS);
	else
		snprintf(foot, sizeof foot, "%s", NLP_FOOT_DND);
	o->foot_y = y + UI_PMENU_Q_PAD_T;
	o->nfoot = nlp_wrap(f, UI_LABEL, foot, tw, o->foot, NLP_FOOT_LINES);
	y = o->foot_y + (int)o->nfoot * (int)ui_styles[UI_LABEL].line + UI_PMENU_Q_PAD_B;
	o->h = y + in - o->y;
}

#endif /* ARIEL_LAUNCHER_NOTIF_PANEL_H */
