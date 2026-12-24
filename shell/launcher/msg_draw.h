/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: a title's message and error dialogs' drawing on the CPU canvas.
 * THE UI TRACK'S FILE (DESIGN.md "Message dialog"; the web prototype shell/design/home.html, the CSS
 * of .mdlg / .md-* / .srow / .fbar and mdLayout()). The rules and the state are
 * launcher/dialog_host.h's (kinds 3 and 4, sdk/PROPOSAL-ime-dialog-channel.md Amendment 2).
 *
 *   msg_draw(c, h, v, th, now)
 *     c     launcher/canvas.h (either mode) over a full-screen layer at the mode's size, cleared to
 *           transparent by the caller; the design grid is UI_GRID_W x UI_GRID_H scaled by
 *           the grid's height on the screen (layout.h ui_grid_h), centred (as launcher/home_menu_draw.h)
 *     h     the dialog host (launcher/dialog_host.h); never written here. !dlg_host_message(h)
 *           draws nothing
 *     v     the caller's view: from (UTF-8, "<title> · message" or "<title> · error", built by the
 *           caller; NULL: "Message" / "Error", mdLayout's words with no title), reduced (reduced
 *           motion; nothing here moves, kept for the contract), ctl (msg_draw_test's controls)
 *     th    the user's theme (launcher/layout.h ui_themes)
 *     now   unused: nothing moves by itself
 *   returns 0 (the drawing changes only when the host's state does).
 *
 * The drawing, in grid px (home.html):
 *   - the veil, deep at 72 % over the whole canvas (.mdlg .veil);
 *   - "from" in Label dim at (96, 56), cut to 1154 px with "..." (.md-from);
 *   - the column at (96, 176), 1154 wide, a flex column with 32 px gaps, Body (.md-col t32):
 *   - the text (.md-text: padding 0 28px, pre-wrap, overflow-wrap anywhere, max-height 560px,
 *     overflow hidden) in Body ink at x 124, lines 40 apart (Body's line), broken at 1154 - 56 =
 *     1098 px: at every '\n' (a '\n' ending the text adds no line, as a browser's block), else after
 *     the last run of spaces that keeps the line within the width (the spaces hang, as pre-wrap's),
 *     and a word wider than a line alone broken between characters (anywhere); at most 560 / 40 =
 *     14 lines, the rest cut (no "...": overflow hidden). Text is the host's dlg_host_msg_text
 *     (UTF-8, the bar's latest once taken), up to its first NUL; a character beyond Latin-1 is
 *     drawn and measured as '?' (ui_utf8_next, as osk_draw.h). The error dialog (kind 4) carries
 *     no text (system/libs/dialog_page.h: msg is kind 3's): it shows home.html's EDTEXT;
 *   - the error's code (kind 4 only; .md-code: Label dim, padding 0 28px, margin-top -16px, so 16 px
 *     under the text): "Error code 0x%08X" (EDHEX: 0x and eight upper-case hex digits) at x 124;
 *   - the rows (.md-rows: 740 wide, 8 apart; .srow: padding 16px 28px, so 72 tall, radius 18,
 *     glass; .srow.focused: the focus colour, the ground's ink, the ring of outline 4px offset 6px,
 *     hmd_ring): each button's label in Body at the row's x + 28, by the host's buttons
 *     (MsgDialogRequest.hpp:16-35, level 3): type 0 OK; 1 Yes, No; 2 none; 3 OK, Cancel; 4 Yes, No;
 *     the error dialog OK; type 9 the title's own two labels (dlg_host_label;
 *     sdk/PROPOSAL-ime-dialog-channel-amendment3.md, 11A), UTF-8 drawn as the text is (cv_text's
 *     ui_utf8_next, '?' beyond the atlas), a label wider than the row's text width (740 - 2 x 28 =
 *     684 px, MSGD_LABEL_W) cut with "..." (hmd_fit, as save_draw.h cuts a name). No rows when no
 *     buttons (.md-rows:empty);
 *   - the progress bar (mode 2, in the rows' place; .md-bar: 740 wide, items centred, gap 24px):
 *     the track (.fbar: 6 px tall, pill radius, line colour) over the rest of the width, the fill
 *     in ink from the left, rate / 100 of the track (scaleX, clipped by the track's overflow
 *     hidden); the rate in Body ink at the right, at least 96 px wide, right-aligned ("40%";
 *     .md-pct); the host clamps the rate to 100 (drawn as at most 100 here too). The atlas's
 *     digits are tabular already (launcher/hud_draw.h);
 *   - the hints at y 964, right-aligned (hmd_hints): Back with the cancel button's label when the
 *     host has one (h->cancel >= 0: the second button, or OK itself when alone, the error dialog's
 *     too; sdk/PROPOSAL-ime-dialog-channel.md 10A), then OK with the focused button's label; no
 *     buttons (type None, mode 2): no hints. A hint's label is cut with "..." to the same 684 px
 *     (Label, hmd_fit: Ariel's bound, so two cut hints still fit the row's 1728 px).
 *   - a system message (kind 3, mode 3, ARIEL_MSG_MODE_SYSTEM; AR-203, approved by the author for 0.1.0,
 *     2026-12-22): the user message's layout with one OK button. The text is Ariel's words by the
 *     request's system message type (msgd_sys_text; the title gives no text in this mode: userMsgParam
 *     is read only in mode 1, MsgDialogParam.hpp:59, research/libSceMsgDialog-spec.md "Sources"),
 *     never the host's msg; the label "OK" whatever the request's button_type. The type is the
 *     host's sys_type (the field kind 5 has; for kind 3 the main track fills it, see "The hook").
 *     Types: 6 only (titles E and F open mode 3 with type 6, research/libSceMsgDialog-spec.md, the
 *     parameter's type @0, values 0, 4, 6 seen, read from the titles' code; no source gives what
 *     a type means on a PS5 or its words: the text is Ariel's, the author's of 2026-12-22). Another
 *     type has no words here (""): the host refuses it before it is drawn.
 *     The hook (the main track's; msg_draw itself needs no new field): today the type never reaches
 *     a kind 3 host, so main must (1) give system/libs/dialog_page.h a kind 3 writer that keeps
 *     sys_type (ariel_dialog_request_msg_labels_ zeroes it through ariel_dialog_save_fields_clear_,
 *     and the page's comments call sys_type kind 5's field), (2) have libSceMsgDialog write the
 *     system message type there, (3) let dlg_host_msg_ok_ (launcher/dialog_host.h, today modes 1
 *     and 2 only) accept mode 3 type 6 with button_type 0, and (4) give dlg_host_buttons_ the mode 3
 *     case: buttons 1, focus 0, cancel 0 (Back answers OK, as type 0, 10A). dialog_host.h already
 *     copies page->sys_type into h->sys_type for every kind. shell/dialog_test.c case 20 copies
 *     msgd_label's rule without a mode 3 branch: update it with the hook.
 * Not drawn: the Home ("Menu") and Move hints (the launcher has no Home glyph and no move glyph
 * yet, as launcher/home_menu_draw.h); the fill's 240 ms ease-out (the host keeps no clock for a
 * bar change: the fill stands at the rate, as with reduced motion); the prototype's
 * "Illustrative" note.
 * Differs from the prototype: a cut "from" line ends in "..." (hmd_fit, Latin-1 atlas), not the
 * CSS ellipsis's U+2026.
 * Ariel's own (no source):
 *   - the text stops at its first NUL byte (the title's message is a C string);
 *   - a byte that is neither a '\n' nor a space breaks nothing: tabs and '\r' are drawn as the atlas
 *     has them ('?' without a glyph), not as tab stops.
 *
 * Controls of shell/msg_draw_test only (v->ctl): MSGD_CTL_NO_BREAK ('\n' taken as a space),
 * MSGD_CTL_NO_CUT (every line drawn, past 560 px), MSGD_CTL_WORD_WHOLE (a word wider than the line
 * not broken: it runs past the width), MSGD_CTL_BACK_ALONE_NONE (no Back hint with one button,
 * D1's old rule), MSGD_CTL_BAR_FULL (the fill drawn full, the rate ignored), MSGD_CTL_LABEL_WHOLE (a
 * label drawn whole, not cut: it runs past the row and the hint's bound), MSGD_CTL_SYS_BY_TYPE (a system
 * message's rows and labels by the request's button_type, as mode 1's), MSGD_CTL_SYS_SHORT (a system
 * message's text without its last 8 bytes).
 */
#ifndef ARIEL_LAUNCHER_MSG_DRAW_H
#define ARIEL_LAUNCHER_MSG_DRAW_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "dialog_host.h"
#include "home_menu_draw.h"

enum { MSGD_CTL_NO_BREAK = 1u << 0, MSGD_CTL_NO_CUT = 1u << 1, MSGD_CTL_WORD_WHOLE = 1u << 2,
       MSGD_CTL_BACK_ALONE_NONE = 1u << 3, MSGD_CTL_BAR_FULL = 1u << 4, MSGD_CTL_LABEL_WHOLE = 1u << 5,
       MSGD_CTL_SYS_BY_TYPE = 1u << 6, MSGD_CTL_SYS_SHORT = 1u << 7 };

struct msg_view {
	const char *from;       /* UTF-8 "<title> · message" / "<title> · error"; NULL: "Message" / "Error" */
	bool reduced;           /* reduced motion */
	unsigned ctl;           /* MSGD_CTL_*: msg_draw_test's controls only */
};

#define MSGD_FROM_X     96      /* .mdlg .md-from: left 96px, top 56px, max-width 1154px */
#define MSGD_FROM_Y     56
#define MSGD_COL_X      96      /* .mdlg .md-col: left 96px, top 176px, width 1154px, gap 32px */
#define MSGD_COL_Y      176
#define MSGD_COL_W      1154
#define MSGD_COL_GAP    32
#define MSGD_TEXT_PAD   28      /* .md-text, .md-code: padding 0 28px */
#define MSGD_TEXT_MAX_H 560     /* .md-text: max-height 560px; overflow hidden */
#define MSGD_CODE_UP    16      /* .md-code: margin-top -16px */
#define MSGD_ROWS_W     740     /* .md-rows, .md-bar: width 740px; rows gap 8px (SET_GAP) */
#define MSGD_BAR_GAP    24      /* .md-bar: gap 24px */
#define MSGD_BAR_H      6       /* .fbar: height 6px, border-radius var(--r-pill) */
#define MSGD_PCT_MIN_W  96      /* .md-pct: min-width 96px, text-align right */
#define MSGD_LABEL_W    (MSGD_ROWS_W - 2 * SET_ROW_PAD_X)       /* a label's room in its row (and its hint, Ariel's) */
#define MSGD_LABEL_CUT  (ARIEL_DIALOG_LABEL_MAX + 8)            /* a label cut, its "..." and NUL */

static const char MSGD_EDTEXT[] = "Something went wrong. The title reported this error.";   /* home.html EDTEXT */

/* Mode 3's system message types with words (research/libSceMsgDialog-spec.md: titles E and F open
 * type 6; the name is Ariel's, no source gives the type's meaning) and their words (Ariel's, approved
 * by the author 2026-12-22, AR-203). */
#define MSGD_SYS_ONLINE 6u
static const char MSGD_SYS_ONLINE_TEXT[] =
	"Online features aren't available. Ariel doesn't connect to PlayStation Network.";

/* A system message's words by its type; "" for a type with none (the host refuses it). */
static inline const char *msgd_sys_text(uint32_t sys_type)
{
	return sys_type == MSGD_SYS_ONLINE ? MSGD_SYS_ONLINE_TEXT : "";
}

/* A title's system message (kind 3, mode 3) is up in h; kind 5's mode 3 is save_draw.h's. */
static inline bool msgd_system(const struct dlg_host *h)
{
	return h->kind == ARIEL_DLG_KIND_MESSAGE && h->mode == ARIEL_MSG_MODE_SYSTEM;
}

/* The label of button i (0-based) of the dialog up (dialog_host.h "buttons"); ctl: msg_draw_test's. */
static inline const char *msgd_label_ctl(const struct dlg_host *h, unsigned i, unsigned ctl)
{
	if (h->kind == ARIEL_DLG_KIND_ERROR || (msgd_system(h) && !(ctl & MSGD_CTL_SYS_BY_TYPE)))
		return "OK";
	switch (h->button_type) {
	case ARIEL_MSG_BUTTONS_OK: return "OK";
	case ARIEL_MSG_BUTTONS_YES_NO:
	case ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO: return i ? "No" : "Yes";
	case ARIEL_MSG_BUTTONS_OK_CANCEL: return i ? "Cancel" : "OK";
	case ARIEL_MSG_BUTTONS_LABELS: return dlg_host_label(h, i);    /* the title's (amendment 3) */
	default: return "";
	}
}

static inline const char *msgd_label(const struct dlg_host *h, unsigned i)
{
	return msgd_label_ctl(h, i, 0);
}

/* A label (UTF-8) fitted to its room (MSGD_LABEL_W grid px) in style st: cut with "..." when wider
 * (hmd_fit); out holds MSGD_LABEL_CUT bytes. */
static inline const char *msgd_label_fit(const struct ui_font *f, const struct hmd_grid *g, unsigned st, const char *label,
                                         unsigned ctl, char *out)
{
	if (ctl & MSGD_CTL_LABEL_WHOLE)
		return label;
	hmd_fit(f, st, label, hmd_s(g, MSGD_LABEL_W), out, MSGD_LABEL_CUT);
	return out;
}

/* The buttons shown: the host's count (dialog_host.h "buttons"). */
static inline unsigned msgd_buttons(const struct dlg_host *h)
{
	return h->buttons < DLG_BUTTONS_MAX ? h->buttons : DLG_BUTTONS_MAX;
}

/* One character's advance in a style (ui_text_width's: '?' when the atlas has no glyph). */
static inline int msgd_adv(const struct ui_font *f, unsigned st, uint32_t cp)
{
	const struct afn_glyph *g = ui_glyph(f, st, cp);
	if (!g)
		g = ui_glyph(f, st, '?');
	return g ? g->advance : 0;
}

static inline bool msgd_space(char ch, unsigned ctl)
{
	return ch == ' ' || (ch == '\n' && (ctl & MSGD_CTL_NO_BREAK));
}

/* The line starting at byte p of t (len bytes, NUL-terminated after them) in a width of max_w
 * screen px, in style st: bytes [*a, *b) are drawn; returns where the next line starts (len: none
 * left). msgd_line is the text's (Body); launcher/save_draw.h breaks its panel's Label with it. */
static inline size_t msgd_line_st(const struct ui_font *f, unsigned st, const char *t, size_t len, size_t p, int max_w,
                                  unsigned ctl, size_t *a, size_t *b)
{
	*a = p;
	int w = 0;
	bool brk = false, over = false;
	size_t brk_end = p, brk_next = p, i = p;
	while (i < len) {
		if (t[i] == '\n' && !(ctl & MSGD_CTL_NO_BREAK)) {
			*b = i;
			return i + 1;
		}
		if (msgd_space(t[i], ctl)) {
			size_t e = i;
			while (e < len && msgd_space(t[e], ctl))
				w += msgd_adv(f, st, ' '), e++;
			if (over) {             /* MSGD_CTL_WORD_WHOLE: the overflowing word ends here */
				*b = i;
				return e;
			}
			brk = true;
			brk_end = i;
			brk_next = e;
			i = e;
			continue;
		}
		const char *s = t + i;
		const uint32_t cp = ui_utf8_next(&s);
		const size_t n = (size_t)(s - (t + i));
		const int adv = msgd_adv(f, st, cp);
		if (!over && w + adv > max_w) {
			if (brk) {
				*b = brk_end;
				return brk_next;
			}
			if (ctl & MSGD_CTL_WORD_WHOLE) {
				over = true;
			} else {
				*b = i == p ? i + n : i;        /* at least one character a line */
				return *b;
			}
		}
		w += adv;
		i += n;
	}
	*b = len;
	return len;
}

static inline size_t msgd_line(const struct ui_font *f, const char *t, size_t len, size_t p, int max_w, unsigned ctl,
                               size_t *a, size_t *b)
{
	return msgd_line_st(f, UI_BODY, t, len, p, max_w, ctl, a, b);
}

/* Where everything sits, in grid px (the bar's track in screen px). */
struct msgd_layout {
	char text[ARIEL_DIALOG_MSG_MAX + 1];
	size_t len;
	int wrap_w;                     /* screen px */
	unsigned lines, shown;          /* the text's lines, the ones drawn */
	int text_top, text_h;
	bool code;
	int code_top;
	unsigned rows;
	int rows_top, row_h;            /* row i at rows_top + i * (row_h + SET_GAP) */
	bool bar;
	int bar_top;
	unsigned rate;                  /* 0..100 */
	int track_x, track_w;           /* screen px */
	float fill_w;                   /* screen px */
	int pct_x;                      /* screen px: the rate's pen */
	char pct[8];
};

static inline void msgd_layout(const struct ui_font *f, const struct hmd_grid *g, const struct dlg_host *h, unsigned ctl,
                               struct msgd_layout *L)
{
	memset(L, 0, sizeof *L);
	if (h->kind == ARIEL_DLG_KIND_ERROR) {
		snprintf(L->text, sizeof L->text, "%s", MSGD_EDTEXT);
	} else if (msgd_system(h)) {
		snprintf(L->text, sizeof L->text, "%s", msgd_sys_text(h->sys_type));
		if (ctl & MSGD_CTL_SYS_SHORT)
			L->text[strlen(L->text) > 8 ? strlen(L->text) - 8 : 0] = 0;
	} else {
		uint32_t n = 0;
		const uint8_t *m = dlg_host_msg_text(h, &n);
		n = n < ARIEL_DIALOG_MSG_MAX ? n : ARIEL_DIALOG_MSG_MAX;
		memcpy(L->text, m, n);
		L->text[n] = 0;
	}
	L->len = strlen(L->text);
	L->wrap_w = hmd_s(g, MSGD_COL_W - 2 * MSGD_TEXT_PAD);
	for (size_t p = 0, a, b; p < L->len; L->lines++)
		p = msgd_line(f, L->text, L->len, p, L->wrap_w, ctl, &a, &b);
	const unsigned line = ui_styles[UI_BODY].line, most = MSGD_TEXT_MAX_H / line;
	L->shown = (ctl & MSGD_CTL_NO_CUT) || L->lines < most ? L->lines : most;
	L->text_top = MSGD_COL_Y;
	L->text_h = (int)(L->shown * line);
	int y = L->text_top + L->text_h;
	if (h->kind == ARIEL_DLG_KIND_ERROR) {
		L->code = true;
		L->code_top = y + MSGD_COL_GAP - MSGD_CODE_UP;
		y = L->code_top + (int)ui_styles[UI_LABEL].line;
	}
	L->row_h = 2 * SET_ROW_PAD_Y + (int)line;
	L->rows = msgd_buttons(h);
	if (msgd_system(h) && (ctl & MSGD_CTL_SYS_BY_TYPE) && h->button_type != ARIEL_MSG_BUTTONS_OK)
		L->rows = h->button_type == ARIEL_MSG_BUTTONS_NONE ? 0u : 2u;     /* mode 1's count */
	if (L->rows) {
		L->rows_top = y + MSGD_COL_GAP;
	} else if (h->kind == ARIEL_DLG_KIND_MESSAGE && h->mode == ARIEL_MSG_MODE_PROGRESS) {
		L->bar = true;
		L->bar_top = y + MSGD_COL_GAP;
		L->rate = h->bar_rate > 100u ? 100u : h->bar_rate;
		snprintf(L->pct, sizeof L->pct, "%u%%", L->rate);
		const int tw = cv_tw(f, UI_BODY, L->pct), pmin = hmd_s(g, MSGD_PCT_MIN_W);
		L->track_x = hmd_x(g, MSGD_COL_X);
		L->track_w = hmd_s(g, MSGD_ROWS_W) - hmd_s(g, MSGD_BAR_GAP) - (tw > pmin ? tw : pmin);
		L->fill_w = (ctl & MSGD_CTL_BAR_FULL) ? (float)L->track_w : (float)L->track_w * (float)L->rate / 100.0f;
		L->pct_x = hmd_x(g, MSGD_COL_X + MSGD_ROWS_W) - tw;
	}
}

static inline int msgd_row_y(const struct msgd_layout *L, unsigned i)
{
	return L->rows_top + (int)i * (L->row_h + SET_GAP);
}

/* The hints: Back with the cancel button's label, then OK with the focused one's; none without buttons. */
static inline unsigned msgd_hint_verbs(const struct dlg_host *h, const struct msg_view *v, struct hmd_hint hs[HMD_NHINTS])
{
	const unsigned nb = msgd_buttons(h);
	if (!nb)
		return 0;
	unsigned n = 0;
	const bool alone_none = nb == 1 && (v->ctl & MSGD_CTL_BACK_ALONE_NONE);
	if (h->cancel >= 0 && (unsigned)h->cancel < nb && !alone_none)
		hs[n++] = (struct hmd_hint){ PROMPT_BACK, msgd_label_ctl(h, (unsigned)h->cancel, v->ctl) };
	hs[n++] = (struct hmd_hint){ PROMPT_OK, msgd_label_ctl(h, h->focus < nb ? h->focus : 0, v->ctl) };
	return n;
}

/* A row of the column at grid y: the label left, the focus fill and ring when on. */
static inline void msgd_row(struct canvas *c, const struct hmd_grid *g, int y, int row_h, const char *label, bool on,
                            const struct cv_rgba *glass, const struct cv_rgba *focus, const struct cv_rgba *ink,
                            const struct cv_rgba *ground)
{
	hmd_box(c, g, MSGD_COL_X, y, MSGD_ROWS_W, row_h, HMD_ROW_R, on ? focus : glass, NULL);
	if (on)
		hmd_ring(c, g, MSGD_COL_X, y, MSGD_ROWS_W, row_h, focus);
	cv_text(c, UI_BODY, hmd_x(g, MSGD_COL_X + SET_ROW_PAD_X), hmd_s(g, ui_baseline(c->font, UI_BODY, y + SET_ROW_PAD_Y)),
	        label, on ? ground : ink);
}

/* The bar's track and fill (.fbar, .fbar i): the fill clipped by the track's rounded box. */
static inline void msgd_bar(struct canvas *c, const struct hmd_grid *g, const struct msgd_layout *L,
                            const struct cv_rgba *line, const struct cv_rgba *ink)
{
	const int top = L->bar_top + ((int)ui_styles[UI_BODY].line - MSGD_BAR_H) / 2;
	const int y0 = hmd_s(g, top), H = hmd_s(g, top + MSGD_BAR_H) - y0;
	const float r = (float)H / 2.0f;
	for (int j = 0; j < H; j++)
		for (int i = 0; i < L->track_w; i++) {
			const float px = (float)i + 0.5f, py = (float)j + 0.5f;
			const float cov = cv_rrect_cov(px, py, 0, 0, (float)L->track_w, (float)H, r);
			float fc = L->fill_w - (float)i;
			fc = fc < 0 ? 0 : fc > 1 ? 1 : fc;
			cv_blend(c, L->track_x + i, y0 + j, line, cov);
			cv_blend(c, L->track_x + i, y0 + j, ink, cov * fc);
		}
}

static inline uint64_t msg_draw(struct canvas *c, const struct dlg_host *h, const struct msg_view *v, const struct ui_theme *th,
                                uint64_t now)
{
	(void)now;
	if (!dlg_host_message(h))
		return 0;
	const struct ui_font *f = c->font;
	const struct hmd_grid g = hmd_grid_of(c->w, c->h);
	const struct cv_rgba veil = hmd_tok(th->deep, 0.72f), ink = hmd_tok(th->ink, 1.0f), dim = hmd_tok(th->dim, 1.0f),
	                     glass = hmd_tok(th->glass, 1.0f), line = hmd_tok(th->line, 1.0f),
	                     ground = hmd_tok(th->ground, 1.0f), focus = hmd_tok(th->has_focus ? th->focus : th->ink, 1.0f);
	const bool err = h->kind == ARIEL_DLG_KIND_ERROR;
	cv_fill(c, 0, 0, (int)c->w, (int)c->h, &veil);
	const int oy0 = c->oy;
	c->oy = oy0 + ui_grid_oy(c->w, c->h);   /* the rest in the grid, at its place on the screen (layout.h) */

	/* who asks */
	char s[256];
	hmd_fit(f, UI_LABEL, v->from ? v->from : err ? "Error" : "Message", hmd_s(&g, MSGD_COL_W), s, sizeof s);
	cv_text(c, UI_LABEL, hmd_x(&g, MSGD_FROM_X), hmd_s(&g, ui_baseline(f, UI_LABEL, MSGD_FROM_Y)), s, &dim);

	/* the text */
	struct msgd_layout L;           /* per drawing: the two callers share no state (as home_menu_draw.h) */
	msgd_layout(f, &g, h, v->ctl, &L);
	const int tx = hmd_x(&g, MSGD_COL_X + MSGD_TEXT_PAD);
	size_t p = 0;
	for (unsigned k = 0; k < L.shown && p < L.len; k++) {
		size_t a, b;
		p = msgd_line(f, L.text, L.len, p, L.wrap_w, v->ctl, &a, &b);
		char ln[ARIEL_DIALOG_MSG_MAX + 1];
		memcpy(ln, L.text + a, b - a);
		ln[b - a] = 0;
		if (v->ctl & MSGD_CTL_NO_BREAK)
			for (size_t i = 0; i < b - a; i++)
				ln[i] = ln[i] == '\n' ? ' ' : ln[i];
		const int top = L.text_top + (int)k * (int)ui_styles[UI_BODY].line;
		cv_text(c, UI_BODY, tx, hmd_s(&g, ui_baseline(f, UI_BODY, top)), ln, &ink);
	}

	/* the error's code */
	if (L.code) {
		snprintf(s, sizeof s, "Error code 0x%08X", (unsigned)h->code);
		cv_text(c, UI_LABEL, tx, hmd_s(&g, ui_baseline(f, UI_LABEL, L.code_top)), s, &dim);
	}

	/* the buttons, or the bar */
	char cut[MSGD_LABEL_CUT];
	for (unsigned i = 0; i < L.rows; i++)
		msgd_row(c, &g, msgd_row_y(&L, i), L.row_h, msgd_label_fit(f, &g, UI_BODY, msgd_label_ctl(h, i, v->ctl), v->ctl, cut),
		         i == h->focus, &glass, &focus, &ink, &ground);
	if (L.bar) {
		msgd_bar(c, &g, &L, &line, &ink);
		cv_text(c, UI_BODY, L.pct_x, hmd_s(&g, ui_baseline(f, UI_BODY, L.bar_top)), L.pct, &ink);
	}

	/* the hints */
	struct hmd_hint hs[HMD_NHINTS];
	const unsigned nh = msgd_hint_verbs(h, v, hs);
	char hcut[HMD_NHINTS][MSGD_LABEL_CUT];
	for (unsigned i = 0; i < nh; i++)
		hs[i].verb = msgd_label_fit(f, &g, UI_LABEL, hs[i].verb, v->ctl, hcut[i]);
	if (nh)
		hmd_hints(c, &g, hs, nh, th);
	c->oy = oy0;
	return 0;
}

#endif
