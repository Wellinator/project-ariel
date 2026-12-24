/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a title's message and error dialogs' drawing on the CPU (launcher/msg_draw.h, the
 * UI track's; the rules are launcher/dialog_host.h's, shell/dialog_test). Over a 1920 x 1080 layer
 * in the canvas' 8-bit mode, the host's states set as dialog_host_poll leaves them (the request's
 * fields, then dlg_host_buttons_, the host's own rule).
 * Checks:
 *   1. no dialog up (and a keyboard up) draws nothing (every pixel 0);
 *   2. the veil: rows y 10 and 1075 and columns x 10 and 1910 are the veil's pixel everywhere;
 *   3. a from wider than 1154 px is cut: its band (y 56..92) right of x 1250 is the veil only, and
 *      ink is drawn within 40 px left of it;
 *   4. the text wraps at the width: a text of words and one of a 200-character word draw nothing in
 *      the text's band right of x 124 + 1098, every line's run fits 1098 px, and lines > 1;
 *   5. '\n' honoured: "First line\nSecond line" is two lines, the second's band (y 216..256) drawn;
 *   6. the 14-line cut: a 30-line text draws 14 lines (560 px), nothing in y 736..960 (type None);
 *   7. the error's code: kind 4 has the code line 16 px under the text, drawn, its text
 *      "Error code 0x80ED0003"; kind 3 has none and its rows 32 px under the text;
 *   8. the rows per button type 0..4 and the error dialog: their count (1, 2, 0, 2, 2, 1), each 740
 *      wide at y rows_top + i * 80: the focused one in the focus colour with its ring (10 px out),
 *      the others glass, x 836 the veil;
 *   9. the hints per type: Back with "OK" (types 0, error), "No" (1, 4), "Cancel" (3), then OK with
 *      the focused label; none for type 2 and mode 2 (the hint band x 1000..1824 the veil only); each drawn
 *      one's shape, the circle on Back and the cross on OK, over its whole 24 x 24 (hint_judge.h), type 9's too;
 *  10. the bar at 0, 40 and 100 %: the fill's edge where rate / 100 of the track puts it, the rate's
 *      text ("0%", "40%", "100%") right-aligned within x 740..836, nothing right of 836;
 *  11. the state byte-identical after the drawing;
 *  12. 2560 x 1080: the grid centred (x 320..2240 byte-identical to the 1920 drawing, the bands
 *      outside the veil only).
 *  13. type 9, the title's labels (sdk/PROPOSAL-ime-dialog-channel-amendment3.md, 11A, 12A): two rows,
 *      the first focused, msgd_label the title's labels, the hints Back with the second and OK with
 *      the first; the unfocused row's text band (x 124..808) byte-identical to its UTF-8 label drawn
 *      alone in Body ink on glass ("R\xc3\xa9essayer": the e-acute decoded as the message is); a
 *      long second label cut with "..." to 684 px: the row's band right of x 808 glass only with ink
 *      within 60 px left of it, and the hint row's band left of its cut extent the veil only.
 *  14. a system message (mode 3, type 6; AR-203), at 1920 and 2560 x 1080: msgd_sys_text(6) is the
 *      approved text (this file's own copy); the text's band (y 176 .. its lines' end, every column)
 *      byte-identical to the approved text broken by msgd_line and drawn alone in Body ink on the
 *      veil, so drawn whole and nowhere cut, inked, at most 14 lines; exactly one row, labelled "OK"
 *      (its text band against "OK" drawn alone on the focus colour), the second row's place the veil;
 *      the hints Back "OK", OK "OK". The request's button_type is set to Yes / No and its msg to the
 *      sample: both must be ignored. The host's state is the one the main track's hook gives
 *      (msg_draw.h "The hook"): sys_type 6, buttons 1, focus 0, cancel 0.
 * Controls, each must be seen failing its check: MSGD_CTL_WORD_WHOLE fails 4; MSGD_CTL_NO_BREAK
 * fails 5; MSGD_CTL_NO_CUT fails 6; MSGD_CTL_BACK_ALONE_NONE fails 9; MSGD_CTL_BAR_FULL fails 10;
 * MSGD_CTL_LABEL_WHOLE fails 13's cut check; the label decoded byte by byte (13's label check
 * against "R\xc3\x83\xc2\xa9essayer", Latin-1's reading of the bytes) fails 13's label check;
 * MSGD_CTL_SYS_SHORT fails 14's text check and MSGD_CTL_SYS_BY_TYPE 14's button check, each at both
 * widths; the hints' shapes in each other's place and looked for one pixel left fail 9's.
 * --png DIR [PREFIX] writes previews over a stand-in picture (menu_test's), only the ones whose name
 * starts with PREFIX when given (msg-system: mode 3 type 6 at 1920 and 2560).
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise. Run from shell/ (the font).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <math.h>
#include <zlib.h>

#include "hint_judge.h"
#include "launcher/msg_draw.h"

_Static_assert(MSGD_SYS_ONLINE == ARIEL_MSG_SYS_PSN_COMMUNICATION,
	       "the type with words is the one the page and the host take");

static int fails;

static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	fails += !ok;
}

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	*len = 0;
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = malloc(n > 0 ? (size_t)n : 1u);
	if (p && fread(p, 1, (size_t)n, f) == (size_t)n)
		*len = (size_t)n;
	fclose(f);
	return p;
}

/* ---- the states ---- */

/* home.html's sample texts */
static const char MDSAMPLE[] = "Your progress since the last save point will be lost. Return to the title screen?";
static const char MDBAR1[] = "Copying the save data...";
static const char FROM_MSG[] = "A stand-in title \xc2\xb7 message";
static const char FROM_ERR[] = "A stand-in title \xc2\xb7 error";

#define TYPE_ERROR 5u   /* the test's name for the error dialog */
#define TYPE_BAR   6u   /* mode 2 */
#define TYPE_SYS   7u   /* mode 3, type 6 */

/* the approved words of type 6 (the author, 2026-12-22, AR-203): this file's own copy */
static const char SYS6_TEXT[] = "Online features aren't available. Ariel doesn't connect to PlayStation Network.";

/* The host as dialog_host_poll leaves it after a whole request (kind, mode, type, code, message). */
static void state(struct dlg_host *h, unsigned type, const char *text, uint32_t code, uint32_t rate)
{
	dlg_host_init(h, DLG_SHOWS_ALL, 0);
	h->seen = h->cur = 2;
	h->up = true;
	h->kind = type == TYPE_ERROR ? ARIEL_DLG_KIND_ERROR : ARIEL_DLG_KIND_MESSAGE;
	h->mode = type == TYPE_ERROR ? 0 : type == TYPE_BAR ? ARIEL_MSG_MODE_PROGRESS : ARIEL_MSG_MODE_USER;
	h->button_type = type < TYPE_ERROR ? type : 0;
	h->code = code;
	if (type != TYPE_ERROR && text) {
		const size_t n = strlen(text) < ARIEL_DIALOG_MSG_MAX ? strlen(text) : ARIEL_DIALOG_MSG_MAX;
		memcpy(h->msg, text, n);
		h->msg_len = (uint32_t)n;
	}
	dlg_host_buttons_(h);
	if (type == TYPE_BAR) {
		h->bar_taken = true;
		h->bar_rate = rate;
		const size_t n = strlen(text);
		memcpy(h->bar_msg, text, n);
		h->bar_len = (uint32_t)n;
	}
}

/* The host after a whole type 9 request with the title's two labels (dlg_host_poll's copy). */
static void state9(struct dlg_host *h, const char *text, const char *l0, const char *l1)
{
	state(h, ARIEL_MSG_BUTTONS_OK, text, 0, 0);
	h->button_type = ARIEL_MSG_BUTTONS_LABELS;
	snprintf(h->btn_label[0], sizeof h->btn_label[0], "%s", l0);
	snprintf(h->btn_label[1], sizeof h->btn_label[1], "%s", l1);
	dlg_host_buttons_(h);
}

/* A system message of type 6 as the main track's hook leaves the host (msg_draw.h "The hook"): a
 * stray button_type (Yes / No) and msg (the sample) that the drawing must ignore. */
static void state_sys(struct dlg_host *h)
{
	state(h, ARIEL_MSG_BUTTONS_YES_NO, MDSAMPLE, 0, 0);
	h->mode = ARIEL_MSG_MODE_SYSTEM;
	h->sys_type = MSGD_SYS_ONLINE;
	h->buttons = 1;
	h->focus = 0;
	h->cancel = 0;
}

/* home.html has no type 9: stand-in labels (the previews' "Retry" / "Quit to title" and a long one) */
static const char LONGLABEL[] = "Quit to the title screen and lose every bit of progress made since the last "
                                "checkpoint in this chapter";

static struct msg_view view(unsigned type, unsigned ctl)
{
	return (struct msg_view){ type == TYPE_ERROR ? FROM_ERR : FROM_MSG, false, ctl };
}

static void draw(struct canvas *c, const struct dlg_host *h, const struct msg_view *v)
{
	memset(c->px8, 0, (size_t)c->pitch8 * c->h * sizeof *c->px8);
	cv_text_reset(c);
	msg_draw(c, h, v, &ui_themes[UI_AURORA], 0);
}

/* A 1 x 1 canvas: what a pixel holds after these fills (the drawing's own arithmetic). */
static uint32_t px_of(const struct cv_rgba *a, const struct cv_rgba *b)
{
	uint32_t p = 0;
	struct canvas c = { .px8 = &p, .pitch8 = 1, .w = 1, .h = 1 };
	cv_fill(&c, 0, 0, 1, 1, a);
	if (b)
		cv_fill(&c, 0, 0, 1, 1, b);
	return p;
}

/* every pixel of [x0, x1) x [y0, y1) equals v (or, with differs, at least one does not) */
static bool all_eq(const struct canvas *c, int x0, int x1, int y0, int y1, uint32_t v)
{
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++)
			if (c->px8[(size_t)y * c->pitch8 + (unsigned)x] != v)
				return false;
	return true;
}

static uint32_t at(const struct canvas *c, int x, int y) { return c->px8[(size_t)y * c->pitch8 + (unsigned)x]; }

static struct hmd_grid grid1080(void) { return (struct hmd_grid){ 0, 1080 }; }

/* 4: no text pixel right of the wrap width, every line's run within it, more than one line */
static bool wraps(struct canvas *c, const char *text, unsigned ctl, uint32_t veil, char *why, size_t n)
{
	static struct dlg_host h;
	state(&h, ARIEL_MSG_BUTTONS_NONE, text, 0, 0);
	const struct msg_view v = view(ARIEL_MSG_BUTTONS_NONE, ctl);
	draw(c, &h, &v);
	const struct hmd_grid g = grid1080();
	static struct msgd_layout L;
	msgd_layout(c->font, &g, &h, ctl, &L);
	const int edge = MSGD_COL_X + MSGD_TEXT_PAD + L.wrap_w;
	const bool clean = all_eq(c, edge, (int)c->w, L.text_top, L.text_top + L.text_h, veil);
	int widest = 0;
	for (size_t p = 0, a, b; p < L.len;) {
		p = msgd_line(c->font, L.text, L.len, p, L.wrap_w, ctl, &a, &b);
		char ln[ARIEL_DIALOG_MSG_MAX + 1];
		memcpy(ln, L.text + a, b - a);
		ln[b - a] = 0;
		const int w = cv_tw(c->font, UI_BODY, ln);
		widest = w > widest ? w : widest;
	}
	snprintf(why, n, "%u lines, the widest %d px (of %d), x >= %d %s", L.lines, widest, L.wrap_w, edge,
	         clean ? "the veil only" : "drawn");
	return clean && widest <= L.wrap_w && L.lines > 1;
}

/* 5: two lines, the second drawn */
static bool breaks(struct canvas *c, unsigned ctl, uint32_t veil, char *why, size_t n)
{
	static struct dlg_host h;
	state(&h, ARIEL_MSG_BUTTONS_NONE, "First line\nSecond line", 0, 0);
	const struct msg_view v = view(ARIEL_MSG_BUTTONS_NONE, ctl);
	draw(c, &h, &v);
	const struct hmd_grid g = grid1080();
	static struct msgd_layout L;
	msgd_layout(c->font, &g, &h, ctl, &L);
	const bool second = !all_eq(c, 124, 600, 216, 256, veil);
	snprintf(why, n, "%u line(s), the second's band %s", L.lines, second ? "drawn" : "the veil only");
	return L.lines == 2 && second;
}

/* 6: a 30-line text: 14 lines drawn, nothing under them (type None: no rows, no hints) */
static bool cut(struct canvas *c, unsigned ctl, uint32_t veil, char *why, size_t n)
{
	static char t[ARIEL_DIALOG_MSG_MAX];
	t[0] = 0;
	for (unsigned i = 1; i <= 30; i++)
		snprintf(t + strlen(t), sizeof t - strlen(t), "Line %u of the message\n", i);
	static struct dlg_host h;
	state(&h, ARIEL_MSG_BUTTONS_NONE, t, 0, 0);
	const struct msg_view v = view(ARIEL_MSG_BUTTONS_NONE, ctl);
	draw(c, &h, &v);
	const struct hmd_grid g = grid1080();
	static struct msgd_layout L;
	msgd_layout(c->font, &g, &h, ctl, &L);
	const bool under = all_eq(c, 0, (int)c->w, MSGD_COL_Y + MSGD_TEXT_MAX_H, UI_HINT_Y - 4, veil);
	const bool last = !all_eq(c, 124, 600, MSGD_COL_Y + 13 * 40, MSGD_COL_Y + 14 * 40, veil);
	snprintf(why, n, "%u lines, %u shown (%d px), line 14 %s, y %d..%d %s", L.lines, L.shown, L.text_h,
	         last ? "drawn" : "missing", MSGD_COL_Y + MSGD_TEXT_MAX_H, UI_HINT_Y - 4, under ? "the veil only" : "drawn");
	return L.lines == 30 && L.shown == 14 && L.text_h == 560 && under && last;
}

/* 9: the hints' verbs for a type */
static bool hints_are(const struct dlg_host *h, unsigned ctl, const char *back, const char *ok, char *why, size_t n)
{
	struct hmd_hint hs[HMD_NHINTS];
	const struct msg_view v = view(0, ctl);
	const unsigned k = msgd_hint_verbs(h, &v, hs);
	const unsigned want = (back ? 1u : 0u) + (ok ? 1u : 0u);
	bool same = k == want;
	unsigned i = 0;
	if (same && back)
		same = hs[i].act == PROMPT_BACK && !strcmp(hs[i].verb, back), i++;
	if (same && ok)
		same = hs[i].act == PROMPT_OK && !strcmp(hs[i].verb, ok);
	snprintf(why, n, "%u hint(s):%s%s%s%s", k, k > 0 ? " " : "", k > 0 ? hs[0].verb : "", k > 1 ? ", " : "",
	         k > 1 ? hs[1].verb : "");
	return same;
}

/* 10: the bar at a rate: the fill's edge, the rate's text */
static bool bar_at(struct canvas *c, uint32_t rate, unsigned ctl, uint32_t veil, uint32_t track, uint32_t fill, char *why,
                   size_t n)
{
	static struct dlg_host h;
	state(&h, TYPE_BAR, MDBAR1, 0, rate);
	const struct msg_view v = view(TYPE_BAR, ctl);
	draw(c, &h, &v);
	const struct hmd_grid g = grid1080();
	static struct msgd_layout L;
	msgd_layout(c->font, &g, &h, 0, &L);          /* the expected place: the rate as given */
	const int y = L.bar_top + 20, x0 = L.track_x, x1 = L.track_x + L.track_w;
	const float want = (float)L.track_w * (float)(rate > 100 ? 100 : rate) / 100.0f;
	bool edge = true;
	if (want >= 4)
		edge &= at(c, x0 + (int)want - 3, y) == fill;
	if (want <= (float)L.track_w - 4)
		edge &= at(c, x0 + (int)want + 3, y) == track;
	char pct[8];
	snprintf(pct, sizeof pct, "%u%%", rate > 100 ? 100 : rate);
	const int right = MSGD_COL_X + MSGD_ROWS_W;
	const bool text = !strcmp(L.pct, pct) && !all_eq(c, right - MSGD_PCT_MIN_W, right, L.bar_top, L.bar_top + 40, veil) &&
	                  all_eq(c, right, (int)c->w, L.bar_top, L.bar_top + 40, veil) && L.pct_x + cv_tw(c->font, UI_BODY, pct) == right;
	snprintf(why, n, "track x %d..%d, fill to %.1f: %s; \"%s\" %s", x0, x1, want, edge ? "edge in place" : "edge wrong", L.pct,
	         text ? "right-aligned at 836" : "misplaced");
	return edge && text && x0 == MSGD_COL_X && L.track_w == MSGD_ROWS_W - MSGD_BAR_GAP - MSGD_PCT_MIN_W;
}

/* 13: the unfocused row's text band against label `want` drawn alone in Body ink on glass */
static bool label_band(struct canvas *c, const char *l1, const char *want, uint32_t glass, char *why, size_t n)
{
	static struct dlg_host h;
	state9(&h, MDSAMPLE, "Retry", l1);
	const struct msg_view v = view(0, 0);
	draw(c, &h, &v);
	const struct hmd_grid g = grid1080();
	static struct msgd_layout L;
	msgd_layout(c->font, &g, &h, 0, &L);
	const int top = msgd_row_y(&L, 1), x0 = MSGD_COL_X + SET_ROW_PAD_X, x1 = MSGD_COL_X + MSGD_ROWS_W - SET_ROW_PAD_X;
	const size_t N = (size_t)c->w * c->h;
	uint32_t *ref = malloc(N * sizeof *ref);
	struct canvas r = { .px8 = ref, .pitch8 = c->w, .w = c->w, .h = c->h, .font = c->font };
	for (size_t i = 0; i < N; i++)
		ref[i] = glass;
	const struct cv_rgba ink = hmd_tok(ui_themes[UI_AURORA].ink, 1.0f);
	cv_text(&r, UI_BODY, x0, ui_baseline(c->font, UI_BODY, top + SET_ROW_PAD_Y), want, &ink);
	bool same = true, inked = false;
	for (int y = top + SET_ROW_PAD_Y; y < top + L.row_h - SET_ROW_PAD_Y; y++)
		for (int x = x0; x < x1; x++) {
			same &= ref[(size_t)y * c->w + (unsigned)x] == c->px8[(size_t)y * c->pitch8 + (unsigned)x];
			inked |= c->px8[(size_t)y * c->pitch8 + (unsigned)x] != glass;
		}
	free(ref);
	snprintf(why, n, "row 2 at y %d %s the label drawn alone, text %s", top, same ? "matches" : "differs from",
	         inked ? "drawn" : "missing");
	return same && inked;
}

/* 13: a long second label cut in its row (unfocused) and in the Back hint */
static bool label_cut(struct canvas *c, unsigned ctl, uint32_t veil, uint32_t glass, char *why, size_t n)
{
	static struct dlg_host h;
	state9(&h, MDSAMPLE, "Retry", LONGLABEL);
	const struct msg_view v = view(0, ctl);
	draw(c, &h, &v);
	const struct hmd_grid g = grid1080();
	static struct msgd_layout L;
	msgd_layout(c->font, &g, &h, 0, &L);
	const int top = msgd_row_y(&L, 1), edge = MSGD_COL_X + MSGD_ROWS_W - SET_ROW_PAD_X;
	const int y0 = top + SET_ROW_PAD_Y, y1 = top + L.row_h - SET_ROW_PAD_Y;
	const bool past = all_eq(c, edge, MSGD_COL_X + MSGD_ROWS_W - 4, y0, y1, glass);
	const bool near = !all_eq(c, edge - 60, edge, y0, y1, glass);
	/* the hints as the cut puts them: nothing left of the Back hint's disc */
	char cut[2][MSGD_LABEL_CUT];
	struct hmd_hint hs[HMD_NHINTS] = { { PROMPT_BACK, msgd_label_fit(c->font, &g, UI_LABEL, LONGLABEL, 0, cut[0]) },
	                                   { PROMPT_OK, msgd_label_fit(c->font, &g, UI_LABEL, "Retry", 0, cut[1]) } };
	int box_x[HMD_NHINTS], verb_x[HMD_NHINTS];
	hmd_hint_row(c->font, hs, HMD_NHINTS, box_x, verb_x);
	const bool hint = box_x[0] > 0 && all_eq(c, 0, box_x[0], UI_HINT_Y, UI_HINT_Y + UI_PAD_PROMPT, veil);
	const int fw = cv_tw(c->font, UI_LABEL, cut[0]);
	const size_t cl = strlen(cut[0]);
	const bool dots = cl > 3 && !strcmp(cut[0] + cl - 3, "...") && fw <= MSGD_LABEL_W;
	snprintf(why, n, "the label %d px (Body), %d (Label); row x %d..%d %s, ink %s; the hint cut to %d px, left of x %d %s",
	         cv_tw(c->font, UI_BODY, LONGLABEL), cv_tw(c->font, UI_LABEL, LONGLABEL), edge, MSGD_COL_X + MSGD_ROWS_W,
	         past ? "glass only" : "drawn", near ? "near the edge" : "missing", fw, box_x[0],
	         hint ? "the veil only" : "drawn");
	return past && near && hint && dots;
}

/* 14: the system message's text at width W: its band against the approved text drawn alone */
static bool sys_text_whole(const struct ui_font *font, unsigned W, unsigned ctl, uint32_t veil, char *why, size_t n)
{
	const unsigned H = UI_GRID_H;
	uint32_t *img = malloc((size_t)W * H * sizeof *img), *ref = malloc((size_t)W * H * sizeof *ref);
	struct canvas c = { .px8 = img, .pitch8 = W, .w = W, .h = H, .font = font };
	struct canvas r = { .px8 = ref, .pitch8 = W, .w = W, .h = H, .font = font };
	static struct dlg_host h;
	state_sys(&h);
	const struct msg_view v = view(TYPE_SYS, ctl);
	draw(&c, &h, &v);
	const struct hmd_grid g = { (int)(W - UI_GRID_W) / 2, (int)H };
	for (size_t i = 0; i < (size_t)W * H; i++)
		ref[i] = veil;
	const struct cv_rgba ink = hmd_tok(ui_themes[UI_AURORA].ink, 1.0f);
	const size_t len = strlen(SYS6_TEXT);
	const int wrap = hmd_s(&g, MSGD_COL_W - 2 * MSGD_TEXT_PAD);
	unsigned lines = 0;
	for (size_t p = 0, a, b; p < len; lines++) {
		p = msgd_line(font, SYS6_TEXT, len, p, wrap, 0, &a, &b);
		char ln[sizeof SYS6_TEXT];
		memcpy(ln, SYS6_TEXT + a, b - a);
		ln[b - a] = 0;
		cv_text(&r, UI_BODY, hmd_x(&g, MSGD_COL_X + MSGD_TEXT_PAD),
		        hmd_s(&g, ui_baseline(font, UI_BODY, MSGD_COL_Y + (int)lines * (int)ui_styles[UI_BODY].line)), ln, &ink);
	}
	const int y0 = MSGD_COL_Y, y1 = MSGD_COL_Y + (int)lines * (int)ui_styles[UI_BODY].line;
	bool same = true, inked = false;
	for (int y = y0; y < y1; y++)
		for (unsigned x = 0; x < W; x++) {
			same &= img[(size_t)y * W + x] == ref[(size_t)y * W + x];
			inked |= img[(size_t)y * W + x] != veil;
		}
	free(img);
	free(ref);
	const bool words = !strcmp(msgd_sys_text(MSGD_SYS_ONLINE), SYS6_TEXT);
	snprintf(why, n, "%u x 1080: the words %s, %u line(s) in y %d..%d %s, %s", W, words ? "approved" : "differ", lines, y0, y1,
	         same ? "as the approved text drawn alone" : "differ from the approved text", inked ? "inked" : "not drawn");
	return words && same && inked && lines >= 1 && lines <= MSGD_TEXT_MAX_H / ui_styles[UI_BODY].line;
}

/* 14: the system message's buttons at width W: one row "OK", the second's place the veil, the hints */
static bool sys_one_ok(const struct ui_font *font, unsigned W, unsigned ctl, uint32_t veil, uint32_t focus, char *why, size_t n)
{
	const unsigned H = UI_GRID_H;
	uint32_t *img = malloc((size_t)W * H * sizeof *img), *ref = malloc((size_t)W * H * sizeof *ref);
	struct canvas c = { .px8 = img, .pitch8 = W, .w = W, .h = H, .font = font };
	struct canvas r = { .px8 = ref, .pitch8 = W, .w = W, .h = H, .font = font };
	static struct dlg_host h;
	state_sys(&h);
	const struct msg_view v = view(TYPE_SYS, ctl);
	draw(&c, &h, &v);
	const struct hmd_grid g = { (int)(W - UI_GRID_W) / 2, (int)H };
	static struct msgd_layout L;
	msgd_layout(font, &g, &h, ctl, &L);     /* the rows' places do not depend on ctl, their count may */
	for (size_t i = 0; i < (size_t)W * H; i++)
		ref[i] = focus;
	const struct cv_rgba ground = hmd_tok(ui_themes[UI_AURORA].ground, 1.0f);
	const int top = msgd_row_y(&L, 0);
	cv_text(&r, UI_BODY, hmd_x(&g, MSGD_COL_X + SET_ROW_PAD_X), ui_baseline(font, UI_BODY, top + SET_ROW_PAD_Y), "OK", &ground);
	bool label = true;
	for (int y = top + SET_ROW_PAD_Y; y < top + L.row_h - SET_ROW_PAD_Y; y++)
		for (int x = hmd_x(&g, MSGD_COL_X + SET_ROW_PAD_X); x < hmd_x(&g, MSGD_COL_X + MSGD_ROWS_W - SET_ROW_PAD_X); x++)
			label &= img[(size_t)y * W + (unsigned)x] == ref[(size_t)y * W + (unsigned)x];
	const int y2 = msgd_row_y(&L, 1);
	bool second = true;                     /* the second row's place below row 1's ring (10 px out): the veil only */
	for (int y = y2 + 12; y < y2 + L.row_h; y++)
		for (int x = hmd_x(&g, MSGD_COL_X); x < hmd_x(&g, MSGD_COL_X + MSGD_ROWS_W); x++)
			second &= img[(size_t)y * W + (unsigned)x] == veil;
	free(img);
	free(ref);
	char hw[96];
	const bool hv = hints_are(&h, ctl, "OK", "OK", hw, sizeof hw);
	snprintf(why, n, "%u x 1080: %u row(s), row 1 %s \"OK\" drawn alone, row 2's place %s; %s", W, L.rows,
	         label ? "as" : "differs from", second ? "the veil only" : "drawn", hw);
	return L.rows == 1 && h.buttons == 1 && label && second && hv && !strcmp(msgd_label_ctl(&h, 0, ctl), "OK");
}

/* ---- previews over a stand-in picture (menu_test's: sand to sea) ---- */

static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static void png_chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n)
{
	uint8_t h[8];
	put_be32(h, n);
	memcpy(h + 4, type, 4);
	fwrite(h, 1, 8, f);
	if (n)
		fwrite(d, 1, n, f);
	uLong crc = crc32(crc32(0L, Z_NULL, 0), (const Bytef *)type, 4);
	if (n)
		crc = crc32(crc, d, n);
	put_be32(h, (uint32_t)crc);
	fwrite(h, 1, 4, f);
}

static void preview(const char *dir, const char *name, const uint32_t *img, unsigned W, unsigned H)
{
	uint8_t *raw = malloc((size_t)H * (W * 3 + 1));
	for (unsigned y = 0; y < H; y++) {
		uint8_t *r = raw + (size_t)y * (W * 3 + 1);
		r[0] = 0;
		for (unsigned x = 0; x < W; x++) {
			const double t = x / (double)(W - 1), u = y / (double)(H - 1);
			const double bg[3] = { 216 + (27 - 216) * t, 201 + (38 - 201) * t - 20 * u, 163 + (48 - 163) * t };
			const uint32_t p = img[(size_t)y * W + x];
			const double a = (p >> 24) / 255.0;
			const double o[3] = { (p >> 16 & 0xff) + bg[0] * (1 - a), (p >> 8 & 0xff) + bg[1] * (1 - a), (p & 0xff) + bg[2] * (1 - a) };
			for (int k = 0; k < 3; k++)
				r[1 + x * 3 + k] = (uint8_t)lround(o[k] < 0 ? 0 : o[k] > 255 ? 255 : o[k]);
		}
	}
	char path[512];
	snprintf(path, sizeof path, "%s/%s.png", dir, name);
	FILE *f = fopen(path, "wb");
	if (f) {
		static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
		fwrite(sig, 1, 8, f);
		uint8_t ihdr[13] = { 0 };
		put_be32(ihdr, W);
		put_be32(ihdr + 4, H);
		ihdr[8] = 8;
		ihdr[9] = 2;
		png_chunk(f, "IHDR", ihdr, 13);
		uLongf zn = compressBound((uLong)H * (W * 3 + 1));
		uint8_t *z = malloc(zn);
		compress2(z, &zn, raw, (uLong)H * (W * 3 + 1), 6);
		png_chunk(f, "IDAT", z, (uint32_t)zn);
		png_chunk(f, "IEND", NULL, 0);
		free(z);
		fclose(f);
		printf("        %s\n", path);
	} else {
		printf("[warn] %s: cannot write\n", path);
	}
	free(raw);
}

static void previews(const char *dir, const char *only, const struct ui_font *font)
{
	printf("== the previews (over a stand-in picture)\n");
	static char longt[ARIEL_DIALOG_MSG_MAX];
	longt[0] = 0;
	for (unsigned i = 0; i < 11; i++)
		snprintf(longt + strlen(longt), sizeof longt - strlen(longt), "%s\n", MDSAMPLE);
	static const struct { unsigned W, type; const char *text; uint32_t rate; int focus; const char *name; const char *l1; } pv[] = {
		{ 1920, ARIEL_MSG_BUTTONS_OK, MDSAMPLE, 0, -1, "msg-ok", NULL },
		{ 1920, ARIEL_MSG_BUTTONS_YES_NO, MDSAMPLE, 0, -1, "msg-yesno", NULL },
		{ 1920, ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO, MDSAMPLE, 0, -1, "msg-yesnono", NULL },
		{ 1920, ARIEL_MSG_BUTTONS_NONE, MDSAMPLE, 0, -1, "msg-none", NULL },
		{ 1920, ARIEL_MSG_BUTTONS_OK_CANCEL, MDSAMPLE, 0, -1, "msg-okcancel", NULL },
		{ 1920, TYPE_BAR, MDBAR1, 40, -1, "msg-progress-40", NULL },
		{ 1920, TYPE_ERROR, NULL, 0, -1, "msg-error", NULL },
		{ 1920, ARIEL_MSG_BUTTONS_YES_NO, NULL, 0, -1, "msg-long-cut", NULL },
		{ 2560, ARIEL_MSG_BUTTONS_YES_NO, MDSAMPLE, 0, -1, "msg-yesno-2560", NULL },
		{ 1920, ARIEL_MSG_BUTTONS_LABELS, MDSAMPLE, 0, -1, "msg-type9", "Quit to title" },
		{ 1920, ARIEL_MSG_BUTTONS_LABELS, MDSAMPLE, 0, -1, "msg-type9-long", LONGLABEL },
		{ 1920, TYPE_SYS, MDSAMPLE, 0, -1, "msg-system-6", NULL },
		{ 2560, TYPE_SYS, MDSAMPLE, 0, -1, "msg-system-6-2560", NULL },
	};
	static struct dlg_host h;
	for (size_t i = 0; i < sizeof pv / sizeof pv[0]; i++) {
		if (only && strncmp(pv[i].name, only, strlen(only)))
			continue;
		uint32_t *img = malloc((size_t)pv[i].W * UI_GRID_H * sizeof *img);
		struct canvas c = { .px8 = img, .pitch8 = pv[i].W, .w = pv[i].W, .h = UI_GRID_H, .font = font };
		if (pv[i].type == ARIEL_MSG_BUTTONS_LABELS)
			state9(&h, pv[i].text, "Retry", pv[i].l1);
		else if (pv[i].type == TYPE_SYS)
			state_sys(&h);
		else
			state(&h, pv[i].type, pv[i].text ? pv[i].text : longt, 0x80ED0003u, pv[i].rate);
		const struct msg_view v = view(pv[i].type, 0);
		draw(&c, &h, &v);
		preview(dir, pv[i].name, img, pv[i].W, UI_GRID_H);
		free(img);
	}
}

int main(int argc, char **argv)
{
	size_t alen = 0, rlen = 0;
	void *afn = read_all("font/ui.afn", &alen), *raw = read_all("font/ui.r8", &rlen);
	char err[128] = "";
	static struct ui_font font;
	if (!afn || !raw || ui_font_parse(&font, afn, alen, err, sizeof err) || ui_font_styles_ok(&font, err, sizeof err) ||
	    rlen != (size_t)font.h->atlas_w * font.h->atlas_h) {
		printf("[FAIL] the font: font/ui.afn and font/ui.r8 (run from shell/ after make) %s\n", err);
		return 1;
	}
	font.atlas = raw;
	const unsigned W = UI_GRID_W, H = UI_GRID_H;
	const size_t N = (size_t)W * H;
	uint32_t *img = malloc(N * sizeof *img);
	struct canvas c = { .px8 = img, .pitch8 = W, .w = W, .h = H, .font = &font };
	const struct ui_theme *th = &ui_themes[UI_AURORA];
	const struct cv_rgba veil_c = hmd_tok(th->deep, 0.72f), glass_c = hmd_tok(th->glass, 1.0f),
	                     focus_c = hmd_tok(th->focus, 1.0f), line_c = hmd_tok(th->line, 1.0f), ink_c = hmd_tok(th->ink, 1.0f);
	const uint32_t veil = px_of(&veil_c, NULL), glass = px_of(&veil_c, &glass_c), focus = px_of(&veil_c, &focus_c),
	               track = px_of(&veil_c, &line_c);
	uint32_t fill;
	{
		uint32_t p = 0;
		struct canvas o = { .px8 = &p, .pitch8 = 1, .w = 1, .h = 1 };
		cv_fill(&o, 0, 0, 1, 1, &veil_c);
		cv_fill(&o, 0, 0, 1, 1, &line_c);
		cv_fill(&o, 0, 0, 1, 1, &ink_c);
		fill = p;
	}
	const struct hmd_grid g = grid1080();
	static struct dlg_host h, before;
	static struct msgd_layout L;
	char why[200], what[400];

	printf("== the drawing (launcher/msg_draw.h), 1920 x 1080, the 8-bit mode\n");

	/* 1. nothing up; a keyboard up */
	{
		dlg_host_init(&h, DLG_SHOWS_ALL, 0);
		const struct msg_view v = view(0, 0);
		draw(&c, &h, &v);
		bool clear = all_eq(&c, 0, (int)W, 0, (int)H, 0);
		h.up = true;
		h.kind = ARIEL_DLG_KIND_TEXT;
		draw(&c, &h, &v);
		clear &= all_eq(&c, 0, (int)W, 0, (int)H, 0);
		expect(clear, "1. no dialog up, and a keyboard up: nothing drawn (every pixel 0)");
	}

	/* 2. the veil; 3. the from cut */
	{
		state(&h, ARIEL_MSG_BUTTONS_YES_NO, MDSAMPLE, 0, 0);
		const char *longf = "A stand-in title whose name runs on and on, far longer than any shelf would ever show it, "
		                    "past the column \xc2\xb7 message";
		const struct msg_view v = { longf, false, 0 };
		draw(&c, &h, &v);
		const bool v2 = all_eq(&c, 0, (int)W, 10, 11, veil) && all_eq(&c, 0, (int)W, 1075, 1076, veil) &&
		                all_eq(&c, 10, 11, 0, (int)H, veil) && all_eq(&c, 1910, 1911, 0, (int)H, veil);
		snprintf(what, sizeof what, "2. the veil (deep 72 %%, pixel 0x%08X) on rows y 10, 1075 and columns x 10, 1910", veil);
		expect(v2, what);
		const int tw = cv_tw(&font, UI_LABEL, longf), end = MSGD_FROM_X + MSGD_COL_W;
		const bool past = all_eq(&c, end, (int)W, MSGD_FROM_Y, MSGD_FROM_Y + 36, veil);
		const bool near = !all_eq(&c, end - 40, end, MSGD_FROM_Y, MSGD_FROM_Y + 36, veil);
		snprintf(what, sizeof what, "3. a from %d px wide cut to %d: x >= %d the veil only, ink within 40 px of it", tw,
		         MSGD_COL_W, end);
		expect(tw > MSGD_COL_W && past && near, what);
	}

	/* 4. the wrap */
	{
		static char word[256];
		for (unsigned i = 0; i < 200; i++)
			word[i] = (char)('0' + i % 10);
		word[200] = 0;
		static char words[600];
		snprintf(words, sizeof words, "%s %s %s", MDSAMPLE, MDSAMPLE, MDSAMPLE);
		bool ok = wraps(&c, words, 0, veil, why, sizeof why);
		snprintf(what, sizeof what, "4. the sample three times wraps within the width: %s", why);
		expect(ok, what);
		ok = wraps(&c, word, 0, veil, why, sizeof why);
		snprintf(what, sizeof what, "4. a 200-character word broken anywhere: %s", why);
		expect(ok, what);
		static char mixed[600];
		snprintf(mixed, sizeof mixed, "Short words then %s and more", word);
		ok = wraps(&c, mixed, 0, veil, why, sizeof why);
		snprintf(what, sizeof what, "4. words, then the long word: %s", why);
		expect(ok, what);
		/* the word moves to the next line before it is broken (overflow-wrap) */
		state(&h, ARIEL_MSG_BUTTONS_NONE, mixed, 0, 0);
		msgd_layout(&font, &g, &h, 0, &L);
		size_t a, b;
		msgd_line(&font, L.text, L.len, 0, L.wrap_w, 0, &a, &b);
		snprintf(what, sizeof what, "4. the first line is \"%.*s\" (the long word starts the next)", (int)(b - a), L.text + a);
		expect(b - a == strlen("Short words then"), what);
	}

	/* 5. '\n' */
	bool ok = breaks(&c, 0, veil, why, sizeof why);
	snprintf(what, sizeof what, "5. \"First line\\nSecond line\": %s", why);
	expect(ok, what);
	{
		state(&h, ARIEL_MSG_BUTTONS_NONE, "One\n", 0, 0);
		msgd_layout(&font, &g, &h, 0, &L);
		unsigned n1 = L.lines;
		state(&h, ARIEL_MSG_BUTTONS_NONE, "One\n\nThree", 0, 0);
		msgd_layout(&font, &g, &h, 0, &L);
		snprintf(what, sizeof what, "5. \"One\\n\" is %u line, \"One\\n\\nThree\" %u lines (1, 3)", n1, L.lines);
		expect(n1 == 1 && L.lines == 3, what);
	}

	/* 6. the cut */
	ok = cut(&c, 0, veil, why, sizeof why);
	snprintf(what, sizeof what, "6. 30 lines: %s", why);
	expect(ok, what);

	/* 7. the code */
	{
		state(&h, TYPE_ERROR, NULL, 0x80ED0003u, 0);
		const struct msg_view v = view(TYPE_ERROR, 0);
		draw(&c, &h, &v);
		msgd_layout(&font, &g, &h, 0, &L);
		const int text_bot = L.text_top + L.text_h;
		const bool drawn = !all_eq(&c, 124, 600, L.code_top, L.code_top + 36, veil);
		const bool clear_left = all_eq(&c, 0, 120, L.code_top, L.code_top + 36, veil);
		const bool text = !strcmp(L.text, MSGD_EDTEXT);
		snprintf(what, sizeof what,
		         "7. the error: the text EDTEXT (%u line), the code at y %d (text ends %d), drawn from x 124, rows at %d",
		         L.lines, L.code_top, text_bot, L.rows_top);
		expect(text && L.code && L.code_top == text_bot + 16 && drawn && clear_left && L.rows_top == L.code_top + 36 + 32, what);
		char s[64];
		snprintf(s, sizeof s, "Error code 0x%08X", (unsigned)h.code);
		/* the drawn code against the string drawn alone at the same place */
		uint32_t *ref = malloc(N * sizeof *ref);
		struct canvas r = { .px8 = ref, .pitch8 = W, .w = W, .h = H, .font = &font };
		for (size_t i = 0; i < N; i++)
			ref[i] = veil;
		const struct cv_rgba dim_c = hmd_tok(th->dim, 1.0f);
		cv_text(&r, UI_LABEL, 124, ui_baseline(&font, UI_LABEL, L.code_top), "Error code 0x80ED0003", &dim_c);
		bool same = true;
		for (int y = L.code_top; y < L.code_top + 36; y++)
			for (int x = 0; x < (int)W; x++)
				same &= ref[(size_t)y * W + (unsigned)x] == img[(size_t)y * W + (unsigned)x];
		free(ref);
		snprintf(what, sizeof what, "7. the code's band is \"Error code 0x80ED0003\" in Label dim at x 124 (\"%s\")", s);
		expect(same && !strcmp(s, "Error code 0x80ED0003"), what);
		state(&h, ARIEL_MSG_BUTTONS_OK, MDSAMPLE, 0x80ED0003u, 0);
		msgd_layout(&font, &g, &h, 0, &L);
		snprintf(what, sizeof what, "7. a message (kind 3): no code, the rows at y %d (text ends %d)", L.rows_top,
		         L.text_top + L.text_h);
		expect(!L.code && L.rows_top == L.text_top + L.text_h + 32, what);
	}

	/* 8. the rows; 9. the hints; 11. the state kept */
	{
		static const unsigned types[] = { 0, 1, 2, 3, 4, TYPE_ERROR };
		static const unsigned nrows[] = { 1, 2, 0, 2, 2, 1 };
		static const char *const backs[] = { "OK", "No", NULL, "Cancel", "No", "OK" };
		static const char *const oks[] = { "OK", "Yes", NULL, "OK", "No", "OK" };
		static const char *const tname[] = { "0 (OK)", "1 (Yes / No)", "2 (None)", "3 (OK / Cancel)", "4 (Yes / No, No focused)", "error" };
		for (unsigned t = 0; t < 6; t++) {
			state(&h, types[t], MDSAMPLE, 0x80ED0003u, 0);
			before = h;
			const struct msg_view v = view(types[t], 0);
			draw(&c, &h, &v);
			msgd_layout(&font, &g, &h, 0, &L);
			bool rows = L.rows == nrows[t];
			for (unsigned i = 0; i < L.rows && rows; i++) {
				const int y = msgd_row_y(&L, i) + 36;
				const bool on = i == h.focus;
				const uint32_t want = on ? focus : glass;
				rows &= at(&c, MSGD_COL_X + 6, y) == want && at(&c, MSGD_COL_X + MSGD_ROWS_W - 2, y) == want;
				rows &= on ? at(&c, MSGD_COL_X + MSGD_ROWS_W + 2, y) == veil && at(&c, MSGD_COL_X + MSGD_ROWS_W + 8, y) == focus
				           : at(&c, MSGD_COL_X + MSGD_ROWS_W, y) == veil && at(&c, MSGD_COL_X + MSGD_ROWS_W + 8, y) == veil;
				rows &= msgd_row_y(&L, i) == L.rows_top + (int)i * 80;
			}
			snprintf(what, sizeof what, "8. type %s: %u row(s) of 740 at y %d + i * 80, the focused (%u) in the focus colour with its ring, others glass",
			         tname[t], L.rows, L.rows_top, h.focus);
			expect(rows, what);
			const bool hv = hints_are(&h, 0, backs[t], oks[t], why, sizeof why);
			const bool band = all_eq(&c, 1000, UI_GRID_W - UI_EDGE, UI_HINT_Y, UI_HINT_Y + UI_PAD_PROMPT, veil);
			const unsigned hb = hint_shapes_bad(&c, &ui_themes[UI_AURORA], backs[t], oks[t], 0);
			snprintf(what, sizeof what, "9. type %s: %s, the hint band %s, %u without their role's shape", tname[t],
			         why, band ? "the veil only" : "drawn", hb);
			expect(hv && band == (backs[t] == NULL) && !hb, what);
			snprintf(what, sizeof what, "11. type %s: the host byte-identical after the drawing",
			         tname[t]);
			expect(!memcmp(&before, &h, sizeof h), what);
		}
		state(&h, TYPE_BAR, MDBAR1, 0, 40);
		const struct msg_view v = view(TYPE_BAR, 0);
		draw(&c, &h, &v);
		const bool hv = hints_are(&h, 0, NULL, NULL, why, sizeof why);
		const bool band = all_eq(&c, 1000, UI_GRID_W - UI_EDGE, UI_HINT_Y, UI_HINT_Y + UI_PAD_PROMPT, veil);
		msgd_layout(&font, &g, &h, 0, &L);
		snprintf(what, sizeof what, "9. mode 2: %s, the hint band %s, no rows", why, band ? "the veil only" : "drawn");
		expect(hv && band && L.rows == 0 && L.bar, what);
	}

	/* 10. the bar */
	static const uint32_t rates[] = { 0, 40, 100 };
	for (unsigned i = 0; i < 3; i++) {
		ok = bar_at(&c, rates[i], 0, veil, track, fill, why, sizeof why);
		snprintf(what, sizeof what, "10. the bar at %u %%: %s", rates[i], why);
		expect(ok, what);
	}
	{
		state(&h, TYPE_BAR, MDBAR1, 0, 100);
		h.bar_rate = 250;               /* past the host's clamp: still drawn as 100 */
		msgd_layout(&font, &g, &h, 0, &L);
		snprintf(what, sizeof what, "10. a rate of 250 drawn as \"%s\", the fill %.1f of %d px", L.pct, L.fill_w, L.track_w);
		expect(!strcmp(L.pct, "100%") && L.fill_w == (float)L.track_w, what);
	}

	/* 12. 2560 x 1080 */
	{
		const unsigned W2 = 2560;
		const int ox = (int)(W2 - W) / 2;
		uint32_t *i2 = malloc((size_t)W2 * H * sizeof *i2);
		struct canvas c2 = { .px8 = i2, .pitch8 = W2, .w = W2, .h = H, .font = &font };
		bool same = true;
		for (unsigned t = 0; t < 2; t++) {
			state(&h, t ? TYPE_BAR : ARIEL_MSG_BUTTONS_YES_NO_FOCUS_NO, t ? MDBAR1 : MDSAMPLE, 0, 40);
			const struct msg_view v = view(t ? TYPE_BAR : 4, 0);
			draw(&c, &h, &v);
			draw(&c2, &h, &v);
			for (unsigned y = 0; y < H; y++)
				for (unsigned x = 0; x < W2; x++) {
					const uint32_t p = i2[(size_t)y * W2 + x];
					const bool in = (int)x >= ox && (int)x < ox + (int)W;
					same &= in ? p == img[(size_t)y * W + (x - (unsigned)ox)] : p == veil;
				}
		}
		snprintf(what, sizeof what, "12. 2560 x 1080 (yes / no with No focused, the bar at 40 %%): x %d..%d as the 1920 drawing, the rest the veil",
		         ox, ox + (int)W - 1);
		expect(same, what);
		free(i2);
	}

	/* 13. type 9 */
	{
		state9(&h, MDSAMPLE, "Retry", "Quit to title");
		before = h;
		const struct msg_view v = view(0, 0);
		draw(&c, &h, &v);
		msgd_layout(&font, &g, &h, 0, &L);
		const bool rows = L.rows == 2 && h.focus == 0 && h.cancel == 1 && !strcmp(msgd_label(&h, 0), "Retry") &&
		                  !strcmp(msgd_label(&h, 1), "Quit to title") &&
		                  at(&c, MSGD_COL_X + 6, msgd_row_y(&L, 0) + 36) == focus &&
		                  at(&c, MSGD_COL_X + 6, msgd_row_y(&L, 1) + 36) == glass;
		expect(rows, "13. type 9: two rows, the first focused, the labels \"Retry\" and \"Quit to title\"");
		const bool hv = hints_are(&h, 0, "Quit to title", "Retry", why, sizeof why);
		const unsigned hb = hint_shapes_bad(&c, &ui_themes[UI_AURORA], "Quit to title", "Retry", 0);
		snprintf(what, sizeof what, "13. type 9: %s (Back the second, 12A), %u without their role's shape", why, hb);
		expect(hv && !hb, what);
		expect(!memcmp(&before, &h, sizeof h), "13. type 9: the host byte-identical after the drawing");
		ok = label_band(&c, "R\xc3\xa9" "essayer", "R\xc3\xa9" "essayer", glass, why, sizeof why);
		snprintf(what, sizeof what, "13. the UTF-8 label \"R\xc3\xa9" "essayer\" drawn as decoded: %s", why);
		expect(ok, what);
		ok = label_cut(&c, 0, veil, glass, why, sizeof why);
		snprintf(what, sizeof what, "13. a long label cut: %s", why);
		expect(ok, what);
	}

	/* 14. the system message, type 6 */
	{
		static const unsigned widths[] = { 1920, 2560 };
		for (unsigned i = 0; i < 2; i++) {
			ok = sys_text_whole(&font, widths[i], 0, veil, why, sizeof why);
			snprintf(what, sizeof what, "14. mode 3 type 6, the text whole: %s", why);
			expect(ok, what);
			ok = sys_one_ok(&font, widths[i], 0, veil, focus, why, sizeof why);
			snprintf(what, sizeof what, "14. mode 3 type 6, one OK: %s", why);
			expect(ok, what);
		}
	}

	if ((argc == 3 || argc == 4) && !strcmp(argv[1], "--png"))
		previews(argv[2], argc == 4 ? argv[3] : NULL, &font);

	printf("== controls (each check must fail)\n");
	{
		static char word[256];
		for (unsigned i = 0; i < 200; i++)
			word[i] = (char)('0' + i % 10);
		word[200] = 0;
		const bool f4 = !wraps(&c, word, MSGD_CTL_WORD_WHOLE, veil, why, sizeof why);
		printf("        the long word with MSGD_CTL_WORD_WHOLE: %s\n", why);
		if (f4)
			printf("        control seen failing: 4 (MSGD_CTL_WORD_WHOLE)\n");
		expect(f4, "control: the wrap check sees a word not broken");

		const bool f5 = !breaks(&c, MSGD_CTL_NO_BREAK, veil, why, sizeof why);
		printf("        with MSGD_CTL_NO_BREAK: %s\n", why);
		if (f5)
			printf("        control seen failing: 5 (MSGD_CTL_NO_BREAK)\n");
		expect(f5, "control: the line break check sees '\\n' not honoured");

		const bool f6 = !cut(&c, MSGD_CTL_NO_CUT, veil, why, sizeof why);
		printf("        with MSGD_CTL_NO_CUT: %s\n", why);
		if (f6)
			printf("        control seen failing: 6 (MSGD_CTL_NO_CUT)\n");
		expect(f6, "control: the cut check sees every line drawn");

		bool f9 = false;
		static const unsigned alone[] = { 0, TYPE_ERROR };
		for (unsigned i = 0; i < 2; i++) {
			state(&h, alone[i], MDSAMPLE, 0x80ED0003u, 0);
			const bool hv = hints_are(&h, MSGD_CTL_BACK_ALONE_NONE, "OK", "OK", why, sizeof why);
			printf("        %s with MSGD_CTL_BACK_ALONE_NONE: %s\n", i ? "the error" : "type 0", why);
			f9 |= !hv;
		}
		if (f9)
			printf("        control seen failing: 9 (MSGD_CTL_BACK_ALONE_NONE)\n");
		expect(f9, "control: the hints check sees no Back hint with OK alone");

		state(&h, 1, MDSAMPLE, 0, 0);
		const struct msg_view v1 = view(1, 0);
		draw(&c, &h, &v1);
		expect(!hint_shapes_bad(&c, &ui_themes[UI_AURORA], "No", "Yes", 0) &&
		       hint_shapes_bad(&c, &ui_themes[UI_AURORA], "No", "Yes", HINT_J_SWAP) == 2,
		       "control: the hints' shapes, the circle and the cross in each other's place are seen on both");
		expect(hint_shapes_bad(&c, &ui_themes[UI_AURORA], "No", "Yes", HINT_J_MOVED) == 2,
		       "control: the hints' shapes looked for one pixel left are seen on both");

		const bool f10 = !bar_at(&c, 40, MSGD_CTL_BAR_FULL, veil, track, fill, why, sizeof why);
		printf("        the bar at 40 %% with MSGD_CTL_BAR_FULL: %s\n", why);
		if (f10)
			printf("        control seen failing: 10 (MSGD_CTL_BAR_FULL)\n");
		expect(f10, "control: the bar check sees the fill ignore the rate");

		const bool f13 = !label_cut(&c, MSGD_CTL_LABEL_WHOLE, veil, glass, why, sizeof why);
		printf("        the long label with MSGD_CTL_LABEL_WHOLE: %s\n", why);
		if (f13)
			printf("        control seen failing: 13 (MSGD_CTL_LABEL_WHOLE)\n");
		expect(f13, "control: the cut check sees a label drawn whole");

		const bool f13b = !label_band(&c, "R\xc3\xa9" "essayer", "R\xc3\x83\xc2\xa9" "essayer", glass, why, sizeof why);
		printf("        the UTF-8 label against its bytes read as Latin-1: %s\n", why);
		if (f13b)
			printf("        control seen failing: 13 (the label decoded byte by byte)\n");
		expect(f13b, "control: the label check sees a label decoded byte by byte");

		static const unsigned widths[] = { 1920, 2560 };
		for (unsigned i = 0; i < 2; i++) {
			const bool f14 = !sys_text_whole(&font, widths[i], MSGD_CTL_SYS_SHORT, veil, why, sizeof why);
			printf("        the system message with MSGD_CTL_SYS_SHORT: %s\n", why);
			if (f14)
				printf("        control seen failing: 14 text, %u (MSGD_CTL_SYS_SHORT)\n", widths[i]);
			snprintf(what, sizeof what, "control: the text check at %u sees the words cut", widths[i]);
			expect(f14, what);
			const bool f14b = !sys_one_ok(&font, widths[i], MSGD_CTL_SYS_BY_TYPE, veil, focus, why, sizeof why);
			printf("        the system message with MSGD_CTL_SYS_BY_TYPE: %s\n", why);
			if (f14b)
				printf("        control seen failing: 14 button, %u (MSGD_CTL_SYS_BY_TYPE)\n", widths[i]);
			snprintf(what, sizeof what, "control: the button check at %u sees the request's Yes / No", widths[i]);
			expect(f14b, what);
		}
	}

	free(img);
	free(afn);
	free(raw);
	printf("%s %d failure(s)\n", fails ? "[FAIL]" : "[ok]", fails);
	return fails ? 1 : 0;
}
