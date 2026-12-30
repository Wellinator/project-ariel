/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the notification banner's layout and drawing (sdk/PROPOSAL-notifications.md step 2,
 * option 4A: one banner at a time, a queue behind it, placed apart from the HUD's corner). The UI track's file.
 *
 * The author's choices (2026-12-22): the corner card only; Display Time 4 s by default, its choices 2.4, 4, 8 and 12 s;
 * the top right by default, the bottom right only when the HUD's rectangle would be covered; a type icon per type; a
 * soft drop shadow under the card. Then, the same day, after a console home-screen capture the author gave
 * (docs/PS5-ALIGNMENT.md "The pop-up's layout (observed 2026-12-22)"): "restrict the icons to system notifications
 * and apply the reference's learnings": the card 650 wide, 30 px from the grid's top and right edges, over the
 * status pill; the source's own square icon (a title's own icon for a title's notification); the source in a smaller
 * grey line over the message in a larger white one, wrapped onto at most two lines. Wired into the launcher's screens (step 2, 2026-12-22): home.h includes this file
 * and scene_boot draws the banner of state.nb (laid out by launcher.c once per change, nb_layout_system) where the
 * toast was; the old toast's drawing is gone. No source gives the console's pop-up place, look, content or Display Time values (the
 * proposal's Facts: "No source for where on the screen a pop-up appears; the Display Time values; the pop-up's look"):
 * every choice below is Ariel's unless a token is named.
 *
 *   The card: top right of the grid, over the status pill as the console's covers its clock and profile (x1 30 px
 *   left of the 1920 grid's right edge, y0 30: NB_EDGE, the capture's distance by eye), 650 wide (the capture's),
 *   118 tall with one line of message and 158 with two (2 x 1 edge + 2 x 20 padding + the source's Label line 36 +
 *   40 a Body line), 82 and 122 with no source line (below); the menu's shape (rounded.menu 22, the 1 px line edge)
 *   in the toast's opaque glass. At the left, in a 64 px column (the capture's icon), its top on the text's top: the
 *   source's icon (below). Then the source line in Label, tide-dim (a title's name, else the post's own title line
 *   n->title, else its id; the system's: its title line n->title, else the type's name, Ariel's choice, the capture
 *   shows only a title's), not drawn when it only repeats the type's name (a system post through launcher.c
 *   notif_show, whose title line is the type's name: the type icon says it; the author, 2026-12-23, "the body looks
 *   cluttered"), the message then on the text's top; under it the message in Body, ink, wrapped at spaces onto at
 *   most NB_MSG_LINES (2) lines (a word wider than a whole line broken after its last whole character that fits,
 *   the rest going on on the next line), "..." at the end of the second when it still does not fit (the capture
 *   shows two lines; the most the console wraps is not known). At the right end one cluster centred on the card's
 *   height: "+N" in tide-dim when N more wait, then the Home cue (below), PROMPT_GAP apart as a hint's glyph and its
 *   verb; every line ends NB_CUE_GAP left of the cluster. When
 *   the card or its shadow would meet the HUD's rectangle it moves to the bottom right, the card's foot 32 px over the
 *   hint row (932; the shadow's tail still reaches below it, its box to y 1030 at 1080 lines: NB_SHADOW_Y plus its
 *   reach, sh_ext, 74 px; 932 + 24 + 74 = 1030; over the hint row's text, 964 to about 996, the shadow is .45
 *   Phi((24 - d) / 28) at d 32 to 64 px below the card: about 9/255 to 1/255).
 *   The shadow is cut at the screen's edges (at the top right, its right part would pass the 1920 screen's edge).
 *   Motion: in, a 24 px slide from the screen's side with a fade, 200 ms ease-out; out, a 160 ms fade.
 *
 *   The shadow: DESIGN/foundations.md "Shadow Vocabulary", Floating glass (box-shadow: 0 24px 56px rgba(0, 0, 0, .45):
 *   "menus that open over content"): NB_SHADOW_Y, NB_SHADOW_BLUR, NB_SHADOW_A (launcher/shadow.h). The renderer has
 *   no blur for a shape (every launcher menu is still flat), so the CPU makes the blurred card's profile once, into
 *   the image atlas (shadow.h: the CSS Gaussian of sigma blur / 2 of the card's rounded rectangle, its corners and
 *   its straight edges in one region 2 k + 1 px square, k 148 at 1080 lines), and the GPU draws it as nine quads of
 *   that region over the shadow's box (nb_sh_quads: the corners, the edges stretched, the middle). What the opaque
 *   card covers is cut (ui_cut), so the shadow is the same through a fade. Its outer box (the card grown by the
 *   reach, sh_ext, 74 px at 1080 lines, where the profile rounds to 0) counts for the place (inside the screen, apart
 *   from the HUD's rectangle).
 *
 * Show Preview off (the console's setting): no text; the type's name over the source ("System", the title's name, or
 * its id when the library does not hold it).
 * Reduced motion (DESIGN/components.md "Motion": the toast appears without sliding): no move and no fade.
 *
 * The icon is the source's own: a title's notification (source = its title id) draws that title's icon, the Settings >
 * Storage card of the library's atlas (lib_card_xy LIB_CARD_STORE: 192 px, its corners cut at the card radius 20)
 * drawn scaled to the 64 px column (a scaled quad, nearest; its corners come out about 7 px), the same art the
 * Library's tiles show (no new loading path); a title the library does not hold, or one with no icon0, draws an
 * empty square (the plate's `line` colour, as its edge: the Library's `empty` cover colour is the glass's own and
 * would not show on it; a 6 px corner, the baked dot's disc) and no invented art.
 * The system's notifications (source "") alone draw a type icon, 24 px centred in the column, from the atlas:
 * Downloads and Copies the download arrow, Settings the gear, Reports the document, Trophies the trophy
 * (launcher/icons.h, the system's own icon set, DESIGN/icons.md); Storage the status pill's USB icon
 * (launcher/usb_sign.h); System the power mark (page_shapes.h PS_POWER, the power button's); Title the play triangle
 * (PS_TRI, the title page's Play, 26 px). Ink on the glass; mint never (the One Mint Rule: focus only).
 * A post that says otherwise (notify.h notif_mark; the Package Installer's ends): NOTIF_M_WARN the warning triangle
 * (icons.h ICON_WARNING) in the type icon's place, whatever the source; NOTIF_M_ICON the source title's picture, or the
 * type's icon while the library has no such title or no picture of it (never the empty square: it was just installed).
 *
 * The cue (docs/PS5-ALIGNMENT.md "The pop-up's PS button cue": the console's pop-up shows its system button's icon,
 * and pressing that button opens the notification; the PlayStation logo is Sony's mark and is not drawn): Ariel's
 * system button is Home, so the cue is the Home button as the hint row draws a button (home.html promptGlyph's
 * `.gb` with HOMEG: home.h prompt_draw's 48 px disc in glass-strong and its 1 px ring in `line`, the atlas's prompt
 * regions) with the house (icons.h ICON_HOME, 24 px) in ink centred in it, no verb, at the card's right end, centred on
 * its height (NB_CUE, the prompt's PROMPT_SIZE; NB_CUE_GAP); "+N" sits PROMPT_GAP left of it, and the lines end NB_CUE_GAP left of both. Its
 * action (Home opens the notification) came with the list in step 5: it is drawn when nb_show_cue is set, on in the
 * launcher since step 5 (launcher.c main) and in shell/notif_draw_test's previews.
 *
 *   nb_layout(f, w, h, hud_corner, n, waiting, preview, t, nt, b)   the box and its parts on a w x h screen (px);
 *                                                                    hud_corner one of the HUD's corners, or
 *                                                                    NB_HUD_NONE: no HUD on the screen (the default
 *                                                                    place, top right, always); t, nt the launcher's
 *                                                                    titles (a title's name and icon by its id; NULL,
 *                                                                    0 none); over a running title the HUD's corner
 *                                                                    whatever its level (launcher/notif_live.h)
 *   nb_layout_system(f, w, h, s, t, nt, b)                          the launcher's own screens: the store's pop-up,
 *                                                                    NB_HUD_NONE (the HUD is drawn only over a title,
 *                                                                    by the HUD thread, never on the system screens,
 *                                                                    so the user's HUD corner does not move it there),
 *                                                                    Show Preview the user's (Settings >
 *                                                                    Notifications, the store's no_preview:
 *                                                                    launcher/notif_set.h); false none up
 *   nb_live_turn(v, s, now_ns, reduced, side, h, &a, &dx)           the pop-up's alpha and offset at now_ns: its time
 *                                                                    from its first pop-up (an update in place does
 *                                                                    not slide in again), to the store's end
 *   nb_motion(age_ms, left_ms, reduced, side, h, &a, &dx, &dy)      the alpha (0..2048) and offset at a time
 *   nb_scene(L, top, f, g, w, h, b, a, dx, dy, th)                  the banner over everything: its shadow, the card's
 *                                                                    corners and the icon in top (the image list drawn
 *                                                                    last), the straight parts and the text at the end
 *                                                                    of over
 *
 * Display Time: NB_DISPLAY_MS_DEFAULT (4 s: launcher/notify.h's NOTIF_DISPLAY_MS, the one number, the store's time) and
 * nb_display_ms_choices (2.4, 4, 8, 12 s: Settings > Notifications' Display Time row's list, launcher/notif_set.h
 * nset_defs, the one list); the user's choice is the store's time (notify.h notif_settings).
 *
 * The box and the motion (struct nb_box, nb_motion, nb_ctl) are launcher/notif_box.h's since step 4 (2026-12-23), shared
 * with the CPU drawing over a running title (launcher/notif_draw8.h, drawn by the HUD thread, launcher/hud_live.h).
 *
 * Controls of shell/notif_draw_test only (nb_ctl): NB_CTL_HUD_BLIND (the default place whatever the HUD's corner),
 * NB_CTL_NO_CUT (lines not cut to the plate), NB_CTL_PREVIEW_LEAK (the text shown with Show Preview off),
 * NB_CTL_MOTION_ALWAYS (reduced motion ignored), NB_CTL_NO_MARK (no icon drawn), NB_CTL_ONE_MARK (the info mark for
 * every type, as the draft drew all but Storage), NB_CTL_NO_SHADOW (no shadow), NB_CTL_CUE_OVER_TEXT (the lines not
 * shortened for the cue's ring), NB_CTL_CUE_OUT (the cue placed past the card's right edge), NB_CTL_CUE_ALWAYS (the cue drawn
 * with nb_show_cue off), NB_CTL_COUNT_OVER_TITLE (the lines not shortened for "+N"),
 * NB_CTL_NO_SLIDE (the slide-in left out: the card fades in in place), NB_CTL_WRAP_ANY (the message broken where a line
 * fills, inside a word), NB_CTL_NO_GROW (the card one message line tall whatever the lines), NB_CTL_NO_ELLIPSIS (a
 * message past two lines cut at the second line's end with no "..."), NB_CTL_SOURCE_BLIND (the type icon for every
 * notification, as the first wiring drew), NB_CTL_CARD_ALWAYS (the source's card for every notification, the system's
 * the empty card), NB_CTL_ELLIPSIS_BYTE (the "..." cut one byte inside the character before it), NB_CTL_ROWS_BY_LINES
 * (the card sized by the message's lines, an empty message's 0 lines tall), NB_CTL_TITLE_BLIND (the source line
 * skipping the post's own title line n->title), NB_CTL_WORD_ELLIPSIS (a word wider than a line cut with "..." on its
 * line, home.h notice_wrap's old cut, the cut part lost), NB_CTL_SPLIT_BLIND (nb_breaks_word always false: "..."
 * joined to a word broken at line 2's end with a space), NB_CTL_PREVIEW_FIXED (nb_layout_system's Show Preview fixed
 * on, as before its row: the user's Off ignored; shell/notif_set_test), NB_CTL_SOURCE_REPEAT (nb_repeats_type always
 * false: a system post's line drawn when it only repeats the type's name, as before 2026-12-23), NB_CTL_SHADOW_STEPS
 * (the shadow drawn as the 8 stepped layers of before the smooth profile, here and in notif_draw8.h), NB_CTL_WARN_BLIND
 * (NOTIF_M_WARN ignored: a failure under its type's icon), NB_CTL_ICON_EMPTY (NOTIF_M_ICON with no picture draws the empty
 * square).
 */
#ifndef ARIEL_LAUNCHER_NOTIF_DRAW_H
#define ARIEL_LAUNCHER_NOTIF_DRAW_H

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* Included by home.h before scene_boot (as wgp_draw.h and about_draw.h are): it draws with home.h's toast_fill,
 * grid_ox, fit_text and the atlas above. Include home.h, not this file. */
#include "hud_draw.h"       /* hud_box, HUD_W, HUD_H: the HUD's rectangle the banner keeps clear of */
#include "notify.h"
#include "notif_box.h"    /* struct nb_box, nb_motion, nb_ctl: shared with the CPU drawing (notif_draw8.h) */
#include "notif_set.h"  /* Display Time's choices (nset_defs) */
#include "icons.h"
#include "usb_sign.h"


/* The Home cue: on in the launcher since its action landed with the list (step 5, launcher.c main); the tests set it. */
static bool nb_show_cue;

/* Display Time (Settings > Notifications; the console's values have no source: Ariel's, the author 2026-12-22) */
#define NB_DISPLAY_MS_DEFAULT   NOTIF_DISPLAY_MS
_Static_assert(NB_DISPLAY_MS_DEFAULT == 4000u, "Display Time's default: 4 s (the author, 2026-12-22)");
#define NB_DISPLAY_NCHOICES     4
#define nb_display_ms_choices   (nset_defs[NSET_TIME].val)      /* the Settings row's list, the one list */

#define NB_HUD_NONE     HUD_NCORNERS    /* nb_layout's hud_corner: no HUD on the screen */
#define NB_EDGE         30      /* the card to the grid's top and right edges (the capture, by eye: about 30) */
#define NB_TOP_Y        NB_EDGE
#define NB_FOOT_Y       932     /* the hint row (UI_HINT_Y 964) less spacing.panel (32) */
#define NB_CARD_W       650     /* the capture's, by eye */
#define NB_CARD_PAD_X   24      /* spacing.gutter */
#define NB_CARD_PAD_Y   20
#define NB_MARK         64      /* the icon's column: the source's square icon (the capture's, by eye) */
#define NB_MARK_GAP     16
#define NB_ICON_R       6       /* the empty card's corner: the baked dot's disc (page_shapes.h PS_DOT) */
#define NB_CUE          PROMPT_SIZE     /* the Home cue's ring, px (the hint row's prompt, prompt.h) */
#define NB_CUE_GAP      16      /* the lines to the right-hand cluster ("+N", the cue; NB_MARK_GAP) */

/* The shadow: DESIGN/foundations.md Floating glass, 0 24px 56px rgba(0, 0, 0, .45): NB_SHADOW_Y, NB_SHADOW_BLUR and
 * NB_SHADOW_A in launcher/shadow.h */


/* The scene's quads of the shadow, for shell/notif_draw_test: over [over0, over1), top [top0, top1). */
static struct { unsigned over0, over1, top0, top1; } nb_shadow_at;

/* The title a notification's source names (its id, game titles only), NULL the system's or one the library lacks. */
static inline const struct title *nb_title_of(const struct notif *n, const struct title *t, unsigned nt)
{
	if (!n->source[0] || !t)
		return NULL;
	for (unsigned i = 0; i < nt; i++)
		if (t[i].game && t[i].id[0] && !strcmp(t[i].id, n->source))
			return &t[i];
	return NULL;
}
static inline const char *nb_source_name(const struct notif *n, const struct title *src)
{
	return src ? src->name : n->source[0] ? n->source : "System";
}

/* Whether line `last` of ls (s as home.h note_wrap wrapped it) ends inside a word: the next character of s after it is
 * not a space (a word wider than a line, broken where the line filled). The lines are s's words joined by one space. */
static inline bool nb_breaks_word(const char *s, char ls[][200], unsigned last)
{
	if (nb_ctl & NB_CTL_SPLIT_BLIND)          /* the control: never inside a word */
		return false;
	const char *p = s;
	for (unsigned i = 0; i <= last; i++) {
		while (*p == ' ')
			p++;
		for (const char *q = ls[i]; *q && *p; q++)
			if (*q == ' ')
				while (*p == ' ')
					p++;
			else
				p++;
	}
	return *p && *p != ' ';
}

/* The message s wrapped at spaces into at most NB_MSG_LINES lines of max_w px in NB_MSG_STYLE (home.h note_wrap: at
 * spaces as home.h notice_wrap, and a word wider than a whole line broken after the last whole UTF-8 character that
 * fits, the rest starting the next line; the author, 2026-12-22), the last line ending in "..." when the text goes on
 * past it. notice_wrap (the word cut with "...") is left to its other screens. Returns the lines. */
static inline unsigned nb_wrap(const struct ui_font *f, const char *s, int max_w, char out[NB_MSG_LINES][NB_LINE_MAX])
{
	char ls[NB_MSG_LINES + 1][200];
	unsigned n;
	bool split = false;                     /* the last line ends inside a word that goes on on the next */
	if (nb_ctl & NB_CTL_WRAP_ANY) {          /* the control: broken where the line fills, inside a word or not */
		n = 0;
		const char *p = s;
		while (*p && n < NB_MSG_LINES + 1) {
			size_t k = strlen(p);
			for (; k > 0; k--) {
				if ((p[k] & 0xc0) == 0x80)
					continue;
				char tmp[200];
				snprintf(tmp, sizeof tmp, "%.*s", (int)k, p);
				if (ui_text_width(f, NB_MSG_STYLE, tmp) <= max_w)
					break;
			}
			if (!k)
				break;
			snprintf(ls[n++], 200, "%.*s", (int)k, p);
			p += k;
		}
	} else if (nb_ctl & NB_CTL_WORD_ELLIPSIS)        /* the control: the old cut, the long word "..." on its line */
		n = notice_wrap(f, NB_MSG_STYLE, s, max_w, ls, NB_MSG_LINES + 1);
	else {
		n = note_wrap(f, NB_MSG_STYLE, s, max_w, ls, NB_MSG_LINES + 1);
		split = n > NB_MSG_LINES && nb_breaks_word(s, ls, NB_MSG_LINES - 1);
	}
	for (unsigned i = 0; i < n && i < NB_MSG_LINES; i++)
		snprintf(out[i], NB_LINE_MAX, "%.199s", ls[i]);
	if (n > NB_MSG_LINES) {
		n = NB_MSG_LINES;
		if (!(nb_ctl & NB_CTL_NO_ELLIPSIS)) {   /* the next line's start after the last: wider than a line, so cut */
			char more[400];         /* a word broken there goes on with no space */
			snprintf(more, sizeof more, "%s%s%s", ls[NB_MSG_LINES - 1], split ? "" : " ", ls[NB_MSG_LINES]);
			fit_text(f, NB_MSG_STYLE, more, max_w, out[NB_MSG_LINES - 1], NB_LINE_MAX);
			char *o = out[NB_MSG_LINES - 1];
			const size_t ol = strlen(o);
			if ((nb_ctl & NB_CTL_ELLIPSIS_BYTE) && ol > 4 && ((unsigned char)o[ol - 4] & 0xc0) == 0x80)
				memmove(o + ol - 4, o + ol - 3, 4);     /* the control: one byte of the character before "..." dropped */
		}
	}
	return n;
}

static inline unsigned nb_mark_of(unsigned type)
{
	if (nb_ctl & NB_CTL_ONE_MARK)
		return NB_MARK_INFO;
	switch (type) {
	case NOTIF_T_STORAGE: return NB_MARK_USB;
	case NOTIF_T_COPIES: return NB_MARK_DOWNLOAD;
	case NOTIF_T_SYSTEM: return NB_MARK_POWER;
	case NOTIF_T_TITLE: return NB_MARK_TRI;
	case NOTIF_T_SETTINGS: return NB_MARK_GEAR;
	case NOTIF_T_REPORTS: return NB_MARK_DOCUMENT;
	case NOTIF_T_TROPHIES: return NB_MARK_TROPHY;
	default: return NB_MARK_INFO;
	}
}

/* The HUD's rectangle for a corner on a w x h screen (hud_box: its largest size, the whole buffer), false none fits. */
static inline bool nb_hud_rect(unsigned corner, unsigned w, unsigned h, int r[4])
{
	unsigned x, y;
	if (!hud_box(corner, w, h, &x, &y))
		return false;
	r[0] = (int)x;
	r[1] = (int)y;
	r[2] = (int)(x + HUD_W);
	r[3] = (int)(y + HUD_H);
	return true;
}
static inline bool nb_meets(const int a[4], const int b[4])
{
	return a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3];
}

/* The shadow for a grid h lines tall: its offset and its reach (launcher/shadow.h nb_sh_for), the box the card grown
 * by the reach, moved down by the offset. The control NB_CTL_SHADOW_STEPS draws it as the stepped layers of before:
 * the CSS profile across an edge, A(d) = A0 erfc(d / (sigma sqrt 2)) / 2 (d px outward from the offset box, sigma =
 * blur / 2), as n layers of one alpha a, 1 - (1 - a)^n = A0; layer k (1..n) covers d < e_k where the count the profile
 * asks for, ln(1 - A(d)) / ln(1 - a), is k - 1/2 (inside the same box: the widest layer, 39 at 1080, is inside the
 * reach). */
static inline void nb_shadow_layout(unsigned h, struct nb_box *b)
{
	const struct nb_sh g = nb_sh_for(h);
	const double sigma = g.sigma, a0 = NB_SHADOW_A / 100.0;
	const unsigned n = NB_SHADOW_LAYERS;
	const double a = 1.0 - pow(1.0 - a0, 1.0 / n);
	b->sh_n = 1;
	b->sh_dy = g.dy;
	b->sh_ext = g.e;
	b->sh_a = (float)(floor(a * 2048.0 + 0.5) / 2048.0);
	for (unsigned k = 1; k <= n; k++) {
		double lo = -4.0 * sigma, hi = 4.0 * sigma;
		for (unsigned i = 0; i < 48; i++) {
			const double d = (lo + hi) / 2.0, A = a0 * 0.5 * erfc(d / (sigma * sqrt(2.0)));
			if (log(1.0 - A) / log(1.0 - a) > k - 0.5)
				lo = d;
			else
				hi = d;
		}
		b->sh_e[k - 1] = (int)lround((lo + hi) / 2.0);
	}
	b->sx0 = b->x0 - b->sh_ext;
	b->sx1 = b->x1 + b->sh_ext;
	b->sy0 = b->y0 + b->sh_dy - b->sh_ext;
	b->sy1 = b->y1 + b->sh_dy + b->sh_ext;
	if (b->sy0 > b->y0)
		b->sy0 = b->y0;
}
static inline void nb_shadow_none(struct nb_box *b)
{
	b->sh_n = 0;
	b->sx0 = b->x0;
	b->sx1 = b->x1;
	b->sy0 = b->y0;
	b->sy1 = b->y1;
}

/* The box moved to its place: x0 / x1 at the side given (+1 right, -1 left), y top or foot. */
static inline void nb_place(struct nb_box *b, unsigned w, unsigned h, int side, bool top)
{
	const unsigned gh = ui_grid_h(w, h);        /* the grid fitted to the screen, centred (layout.h) */
#define S(v) ((int)((long)(v) * (long)gh / 1080))
	const int ox = grid_ox(w, h), oy = ui_grid_oy(w, h), bw = b->x1 - b->x0, bh = b->y1 - b->y0;
	b->x0 = side > 0 ? ox + S(UI_GRID_W - NB_EDGE) - bw : ox + S(NB_EDGE);
	b->x1 = b->x0 + bw;
	b->y0 = oy + (top ? S(NB_TOP_Y) : S(NB_FOOT_Y) - bh);
	b->y1 = b->y0 + bh;
	b->side = side;
	if (nb_ctl & NB_CTL_NO_SHADOW)
		nb_shadow_none(b);
	else
		nb_shadow_layout(gh, b);
	/* the shadow's box kept to the screen (nb_shadow_draw cuts its quads at the edges) */
	b->sx0 = b->sx0 > 0 ? b->sx0 : 0;
	b->sy0 = b->sy0 > 0 ? b->sy0 : 0;
	b->sx1 = b->sx1 < (int)w ? b->sx1 : (int)w;
	b->sy1 = b->sy1 < (int)h ? b->sy1 : (int)h;
#undef S
}

/* Whether a notification's source line only repeats its type's name: a system post (source "") whose line is the
 * type's name (launcher.c notif_show posts every system notification with its type's name as its title line), which
 * the type icon already shows. Its line is then not drawn (the banner's nb_layout and the list's nl_row_of: one rule).
 * A title's name, a title id or a title line of its own is kept. */
static inline bool nb_repeats_type(const struct notif *n, const char *line)
{
	return !n->source[0] && !strcmp(line, notif_type_name(n->type)) && !(nb_ctl & NB_CTL_SOURCE_REPEAT);
}

static inline void nb_layout(const struct ui_font *f, unsigned w, unsigned hs, unsigned hud_corner,
                             const struct notif *n, unsigned waiting, bool preview, const struct title *t, unsigned nt,
                             struct nb_box *b)
{
	const unsigned h = ui_grid_h(w, hs);        /* the sizes at the grid's scale; nb_place puts it on the screen */
#define S(v) ((int)((long)(v) * (long)h / 1080))
	memset(b, 0, sizeof *b);
	if (nb_ctl & NB_CTL_PREVIEW_LEAK)
		preview = true;
	const bool cut = !(nb_ctl & NB_CTL_NO_CUT);
	const char *type = notif_type_name(n->type);
	const struct title *src = nb_title_of(n, t, nt);
	if (waiting)
		snprintf(b->cnt, sizeof b->cnt, "+%u", waiting);
	/* the icon: the source's own for a title's notification, the type's for the system's */
	const bool card = (n->source[0] && !(nb_ctl & NB_CTL_SOURCE_BLIND)) || (nb_ctl & NB_CTL_CARD_ALWAYS);
	b->tile = card && src && src->tile >= (int)LIB_TILE_COVER ? src->tile : -1;
	const bool warn = n->mark == NOTIF_M_WARN && !(nb_ctl & NB_CTL_WARN_BLIND);
	const bool wait = n->mark == NOTIF_M_ICON && b->tile < 0 && !(nb_ctl & NB_CTL_ICON_EMPTY);      /* no picture (yet) */
	b->mark = (nb_ctl & NB_CTL_NO_MARK) ? NB_MARK_NONE : warn ? NB_MARK_WARN : card && !wait ? NB_MARK_CARD : nb_mark_of(n->type);
	b->bd = S(PS_EDGE_W) ? S(PS_EDGE_W) : 1;
	int hud[4];
	const bool has_hud = hud_corner < HUD_NCORNERS && !(nb_ctl & NB_CTL_HUD_BLIND) && nb_hud_rect(hud_corner, w, hs, hud);
	const bool cue = nb_show_cue || (nb_ctl & NB_CTL_CUE_ALWAYS);
	/* the right-hand cluster, one column at the card's right end centred on its height: "+N", then the Home cue's ring
	 * (the hint row's prompt, NB_CUE), PROMPT_GAP apart as a hint's glyph and verb; every line ends NB_CUE_GAP
	 * left of it */
	const int cnt_w = b->cnt[0] ? ui_text_width(f, NB_SRC_STYLE, b->cnt) : 0;
	const int ring_w = cue ? S(NB_CUE) : 0, pair_gap = cnt_w && cue ? S(PROMPT_GAP) : 0;
	const int keep_w = (cue && !(nb_ctl & NB_CTL_CUE_OVER_TEXT) ? ring_w : 0) +
	                   (cnt_w && !(nb_ctl & NB_CTL_COUNT_OVER_TITLE) ? cnt_w + pair_gap : 0);
	const int col_w = keep_w ? keep_w + S(NB_CUE_GAP) : 0;
	const int pad = S(NB_CARD_PAD_X) + b->bd, text_w = S(NB_CARD_W) - 2 * pad - S(NB_MARK + NB_MARK_GAP) - col_w;
	/* the source line: a title's name (else its own first line, else its id); the system's: its first line, else the
	 * type's name (Ariel's: the capture shows a title's only), none when that only repeats the type's name (the type
	 * icon says it; nb_repeats_type) and a message is there to show. Show Preview off: the type's name over the
	 * source. */
	const bool own = n->title[0] && !(nb_ctl & NB_CTL_TITLE_BLIND);
	const char *l1 = !preview ? type : src ? src->name : own ? n->title : n->source[0] ? n->source : type;
	const char *l2 = preview ? n->text : nb_source_name(n, src);
	if (preview && l2[0] && nb_repeats_type(n, l1))
		l1 = "";
	if (cut) {
		fit_text(f, NB_SRC_STYLE, l1, text_w, b->l1, sizeof b->l1);
		b->l2n = l2[0] ? nb_wrap(f, l2, text_w, b->l2) : 0;
	} else {
		snprintf(b->l1, sizeof b->l1, "%s", l1);
		snprintf(b->l2[0], sizeof b->l2[0], "%s", l2);
		b->l2n = l2[0] ? 1 : 0;
	}
	b->l1_dim = true;
	const int src_line = b->l1[0] ? (int)ui_styles[NB_SRC_STYLE].line : 0, msg_line = (int)ui_styles[NB_MSG_STYLE].line;
	const unsigned rows = (nb_ctl & NB_CTL_ROWS_BY_LINES) ? b->l2n : (nb_ctl & NB_CTL_NO_GROW) || b->l2n < 1 ? 1u : b->l2n;
	const int card_h = 2 * PS_EDGE_W + 2 * NB_CARD_PAD_Y + src_line + (int)rows * msg_line;   /* grid px */
	b->x0 = 0;
	b->x1 = S(NB_CARD_W);
	b->y0 = 0;
	b->y1 = S(card_h);
	nb_place(b, w, hs, +1, true);
	if (has_hud && (nb_meets((const int[4]){ b->x0, b->y0, b->x1, b->y1 }, hud) ||
	                nb_meets((const int[4]){ b->sx0, b->sy0, b->sx1, b->sy1 }, hud)))
		nb_place(b, w, hs, +1, false);
	b->mark_px = S(NB_MARK);
	b->mark_x = b->x0 + pad;
	b->mark_y = b->y0 + S(PS_EDGE_W + NB_CARD_PAD_Y);     /* its top on the text's top (the capture) */
	b->l1_x = b->l2_x = b->mark_x + S(NB_MARK + NB_MARK_GAP);
	b->l1_base = b->y0 + S(ui_baseline(f, NB_SRC_STYLE, PS_EDGE_W + NB_CARD_PAD_Y));
	for (unsigned i = 0; i < b->l2n; i++)
		b->l2_base[i] = b->y0 + S(ui_baseline(f, NB_MSG_STYLE, PS_EDGE_W + NB_CARD_PAD_Y + src_line + (int)i * msg_line));
	const int ring_top = ui_floor_half(card_h - NB_CUE);        /* grid px: centred on the card's height */
	if (cue) {
		b->cue_px = (int)prompt_px(h);
		b->cue_ipx = (int)icon_px(h);
		b->cue_x = (nb_ctl & NB_CTL_CUE_OUT) ? b->x1 : b->x1 - pad - b->cue_px;
		b->cue_y = b->y0 + S(ring_top);
	}
	if (b->cnt[0]) {
		b->cnt_x = b->x1 - pad - (cue ? b->cue_px + pair_gap : 0) - cnt_w;
		/* centred on the ring as a hint's verb on its prompt (.hint: align-items center), else on the card */
		b->cnt_base = b->y0 + S(ui_baseline(f, NB_SRC_STYLE, cue ? ui_centre_top(NB_SRC_STYLE, ring_top, NB_CUE)
		                                                         : ui_centre_top(NB_SRC_STYLE, 0, card_h)));
	}
#undef S
}


/* The launcher's own screens (scene_boot's banner): the store's pop-up laid out with no HUD (NB_HUD_NONE) and Show
 * Preview on, a title's name and icon from t (the launcher's titles); false when none is up (b cleared). Called by launcher.c on a change only (another pop-up, an update in
 * place, the queue's length), so the CPU lays it out once per change. */
static inline bool nb_layout_system(const struct ui_font *f, unsigned w, unsigned h, struct notif_store *s,
                                    const struct title *t, unsigned nt, struct nb_box *b)
{
	const struct notif *n = notif_shown_entry(s);
	if (!n) {
		memset(b, 0, sizeof *b);
		return false;
	}
	nb_layout(f, w, h, NB_HUD_NONE, n, s->qn, !s->no_preview || (nb_ctl & NB_CTL_PREVIEW_FIXED), t, nt, b);
	return true;
}

/* The pop-up's motion at now_ns (nb_motion): from its first pop-up (the store's end less its time; v keeps it while the
 * same entry stays up, so an update in place, its end moved, does not slide in again) to the store's end. false, alpha
 * 0, when none is up. */
static inline bool nb_live_turn(struct nb_live *v, const struct notif_store *s, uint64_t now_ns, bool reduced, int side,
                                unsigned h, unsigned *a, int *dx)
{
	int dy;
	*a = 0;
	*dx = 0;
	if (!s->cur) {
		v->id = 0;
		return false;
	}
	nb_live_t_in(v, s);
	const uint64_t age = now_ns > v->t_in ? (now_ns - v->t_in) / 1000000ull : 0,
	               left = now_ns < s->until ? (s->until - now_ns) / 1000000ull : 0;
	nb_motion(age > 0xFFFFFFFFull ? 0xFFFFFFFFu : (unsigned)age, left > 0xFFFFFFFFull ? 0xFFFFFFFFu : (unsigned)left,
	          reduced, side, h, a, dx, &dy);
	return true;
}

/* A rounded rectangle from disc shape k in nine parts (home.h ps_nine) with the corners in ends (an image list) and
 * the rest in mid (a font list): drawn over the screen's own layers. */
static inline void nb_nine(struct ui_list *ends, struct ui_list *mid, const struct ui_font *f, const struct lib_geom *g,
                           unsigned k, int k_px, int x, int y, int w, int h, const float c[4])
{
	unsigned tx, ty;
	lib_ps_xy(g, &tx, &ty);
	tx += ps_x(k, g->lines);
	ty += ps_y(k, g->lines);
	const int side = (int)ps_h_px(k, g->lines), r = side / 2;
	const unsigned e = (unsigned)(side - r);
	ui_image_quad(ends, x, y, r, r, tx, ty, c);
	ui_image_quad(ends, x + w - r, y, r, r, tx + e, ty, c);
	ui_image_quad(ends, x, y + h - r, r, r, tx, ty + e, c);
	ui_image_quad(ends, x + w - r, y + h - r, r, r, tx + e, ty + e, c);
	if (k_px) {
		ui_rect(mid, f, x + r, y, w - 2 * r, k_px, c);
		ui_rect(mid, f, x + r, y + h - k_px, w - 2 * r, k_px, c);
		ui_rect(mid, f, x, y + r, k_px, h - 2 * r, c);
		ui_rect(mid, f, x + w - k_px, y + r, k_px, h - 2 * r, c);
	} else {
		ui_rect(mid, f, x + r, y, w - 2 * r, h, c);
		ui_rect(mid, f, x, y + r, r, h - 2 * r, c);
		ui_rect(mid, f, x + w - r, y + r, r, h - 2 * r, c);
	}
}

/* A rounded rectangle (x0, y0)-(x1, y1) of radius at most want px (a stepped shadow layer of NB_CTL_SHADOW_STEPS, the
 * empty card's square): its corners from the largest
 * filled disc the atlas bakes no wider (page_shapes.h: the play ends 36, sheet 28, menu 22, srow 18, menu item 14, the
 * bar ends 8, the dot 6), into ends; the rest into mid; square below 6 px. */
static inline void nb_soft_rect(struct ui_list *ends, struct ui_list *mid, const struct ui_font *f,
                                const struct lib_geom *g, int x0, int y0, int x1, int y1, int want, const float c[4])
{
	const int w = x1 - x0, h = y1 - y0;
	if (w <= 0 || h <= 0)
		return;
	if (want > w / 2)
		want = w / 2;
	if (want > h / 2)
		want = h / 2;
	static const unsigned full[] = { PS_SHEET, PS_MENU, PS_SROW, PS_MENU_IT, PS_DOT };
	unsigned tx, ty;
	lib_ps_xy(g, &tx, &ty);
	int r = 0;
	unsigned u[4] = { 0 }, v[4] = { 0 };       /* top left, top right, bottom left, bottom right */
	const int pr = (int)ps_w_px(PS_PLAY_L, g->lines), ph = (int)ps_h_px(PS_PLAY_L, g->lines);
	if (pr <= want && 2 * pr == ph) {
		r = pr;
		const unsigned xl = tx + ps_x(PS_PLAY_L, g->lines), xr = tx + ps_x(PS_PLAY_R, g->lines),
		               yy = ty + ps_y(PS_PLAY_L, g->lines);
		u[0] = u[2] = xl;
		u[1] = u[3] = xr;
		v[0] = v[1] = yy;
		v[2] = v[3] = yy + (unsigned)(ph - r);
	} else
		for (unsigned i = 0; i < sizeof full / sizeof full[0]; i++) {
			const int side = (int)ps_h_px(full[i], g->lines), rr = side / 2;
			if (rr > want)
				continue;
			r = rr;
			const unsigned bx = tx + ps_x(full[i], g->lines), by = ty + ps_y(full[i], g->lines),
			               e = (unsigned)(side - rr);
			u[0] = u[2] = bx;
			u[1] = u[3] = bx + e;
			v[0] = v[1] = by;
			v[2] = v[3] = by + e;
			break;
		}
	if (!r) {
		ui_rect(mid, f, x0, y0, w, h, c);
		return;
	}
	ui_image_quad(ends, x0, y0, r, r, u[0], v[0], c);
	ui_image_quad(ends, x1 - r, y0, r, r, u[1], v[1], c);
	ui_image_quad(ends, x0, y1 - r, r, r, u[2], v[2], c);
	ui_image_quad(ends, x1 - r, y1 - r, r, r, u[3], v[3], c);
	ui_rect(mid, f, x0 + r, y0, w - 2 * r, h, c);
	if (h > 2 * r) {
		ui_rect(mid, f, x0, y0 + r, r, h - 2 * r, c);
		ui_rect(mid, f, x1 - r, y0 + r, r, h - 2 * r, c);
	}
}

/* The shadow's region (launcher/shadow.h, lib_sh_xy) over the box (x0, y0)-(x1, y1) in nine quads into l (an image
 * list), black: the corners 1:1, each cut to the box's half when the box is under 2 k; the top and bottom between
 * them the middle column's texels stretched along (one texel wide quads), the sides the middle row's (one texel
 * tall), the middle the middle texel. The same texel a pixel as shadow.h nb_sh_map (the CPU's drawing). */
static inline void nb_sh_quads(struct ui_list *l, const struct lib_geom *g, int x0, int y0, int x1, int y1)
{
	const int k = nb_sh_for(g->lines).k, bw = x1 - x0, bh = y1 - y0, p = 2 * k + 1;
	if (bw <= 0 || bh <= 0)
		return;
	unsigned tx, ty;
	lib_sh_xy(g, &tx, &ty);
	const int kl = k < bw / 2 ? k : bw / 2, kr = k < bw - kl ? k : bw - kl, kt = k < bh / 2 ? k : bh / 2,
	          kb = k < bh - kt ? k : bh - kt, mw = bw - kl - kr, mh = bh - kt - kb;
	const int cx[3] = { x0, x0 + kl, x1 - kr }, cw[3] = { kl, mw, kr }, cy[3] = { y0, y0 + kt, y1 - kb },
	          ch[3] = { kt, mh, kb };
	const unsigned cu[3] = { tx, tx + (unsigned)k, tx + (unsigned)(p - kr) },
	               cv[3] = { ty, ty + (unsigned)k, ty + (unsigned)(p - kb) };
	const float c[4] = { 0, 0, 0, 1 };
	for (unsigned j = 0; j < 3; j++)
		for (unsigned i = 0; i < 3; i++) {
			if (cw[i] <= 0 || ch[j] <= 0)
				continue;
			ui_image_quad(l, cx[i], cy[j], cw[i], ch[j], cu[i], cv[j], c);
			if (l->n && i == 1)
				l->q[l->n - 1].tw = 1;         /* the middle column's texel, stretched across */
			if (l->n && j == 1)
				l->q[l->n - 1].th = 1;         /* the middle row's */
		}
}

/* The shadow of the plate b (already moved): its nine quads (nb_sh_quads; the control NB_CTL_SHADOW_STEPS: the stepped
 * layers) into scratch lists, the part under the opaque plate cut (the plate's middle column and band; its corners
 * are drawn over the shadow in top), then appended to top (and, the layers' straight parts, over). */
static inline void nb_shadow_draw(struct ui_list *top, struct ui_list *over, const struct ui_font *f,
                                  const struct lib_geom *g, unsigned w, unsigned h, const struct nb_box *b)
{
	nb_shadow_at.over0 = nb_shadow_at.over1 = over->n;
	nb_shadow_at.top0 = nb_shadow_at.top1 = top->n;
	if (!b->sh_n)
		return;
	static struct ui_quad qe[NB_SHADOW_LAYERS * 64], qm[NB_SHADOW_LAYERS * 64];
	struct ui_list ends = { qe, 0, NB_SHADOW_LAYERS * 64, false, 0, 0 }, mid = { qm, 0, NB_SHADOW_LAYERS * 64, false, 0, 0 };
	const float c[4] = { 0, 0, 0, b->sh_a };
	const int pr = (int)ps_h_px(PS_MENU, g->lines) / 2;
	if (nb_ctl & NB_CTL_SHADOW_STEPS)
		for (unsigned k = 0; k < NB_SHADOW_LAYERS; k++) {
			const int e = b->sh_e[k];
			nb_soft_rect(&ends, &mid, f, g, b->x0 - e, b->y0 + b->sh_dy - e, b->x1 + e, b->y1 + b->sh_dy + e, pr + e, c);
		}
	else
		nb_sh_quads(&ends, g, b->x0 - b->sh_ext, b->y0 + b->sh_dy - b->sh_ext, b->x1 + b->sh_ext,
		            b->y1 + b->sh_dy + b->sh_ext);
	struct ui_list *ls[2] = { &ends, &mid };
	const int far = 1 << 20;
	for (unsigned j = 0; j < 2; j++) {
		ui_cut(ls[j], b->x0 + pr, b->y0, b->x1 - pr, b->y1);
		ui_cut(ls[j], b->x0, b->y0 + pr, b->x1, b->y1 - pr);
		ui_cut(ls[j], -far, -far, 0, far);              /* past the screen's edges */
		ui_cut(ls[j], (int)w, -far, far, far);
		ui_cut(ls[j], -far, -far, far, 0);
		ui_cut(ls[j], -far, (int)h, far, far);
	}
	if (ends.overflow || mid.overflow) {
		top->overflow = true;
		return;
	}
	for (unsigned i = 0; i < ends.n; i++)
		ui_push(top, ends.q[i]);
	for (unsigned i = 0; i < mid.n; i++)
		ui_push(over, mid.q[i]);
	nb_shadow_at.over1 = over->n;
	nb_shadow_at.top1 = top->n;
}

/* The icon in its column (mark_px square at (mx, my)): the source's card (tile, -1 the empty card in the colour
 * empty, the plate's line), else the type's icon in ink. */
static inline void nb_mark_draw(struct ui_list *top, struct ui_list *over, const struct ui_font *f,
                                const struct lib_geom *g, unsigned h, unsigned mark, int tile, int mx, int my, int mpx,
                                const float ink[4], const float empty[4])
{
	unsigned tx, ty;
	lib_ps_xy(g, &tx, &ty);
	unsigned k = PS_NKINDS, ik = ICON_NKINDS;
	switch (mark) {
	case NB_MARK_CARD:
		if (tile >= (int)LIB_TILE_COVER) {      /* the title's Storage card scaled to the column (nearest) */
			const float art[4] = { 1, 1, 1, 1 };
			lib_card_xy(g, (unsigned)tile - LIB_TILE_COVER, LIB_CARD_STORE, &tx, &ty);
			ui_image_quad(top, mx, my, mpx, mpx, tx, ty, art);
			if (top->n) {
				top->q[top->n - 1].tw = g->store;
				top->q[top->n - 1].th = g->store;
			}
		} else
			nb_soft_rect(top, over, f, g, mx, my, mx + mpx, my + mpx, (int)ps_h_px(PS_DOT, g->lines) / 2, empty);
		return;
	case NB_MARK_INFO: k = PS_INFO; break;
	case NB_MARK_POWER: k = PS_POWER; break;
	case NB_MARK_TRI: k = PS_TRI; break;
	case NB_MARK_DOWNLOAD: ik = ICON_DOWNLOAD; break;
	case NB_MARK_GEAR: ik = ICON_GEAR; break;
	case NB_MARK_DOCUMENT: ik = ICON_DOCUMENT; break;
	case NB_MARK_TROPHY: ik = ICON_TROPHY; break;
	case NB_MARK_WARN: ik = ICON_WARNING; break;
	case NB_MARK_USB: {
		unsigned ux, uy;
		lib_usb_xy(g, &ux, &uy);
		const int px = (int)usb_px(USB_K_ICON, h);
		ui_image_quad(top, mx + (mpx - px) / 2, my + (mpx - px) / 2, px, px, ux + usb_x(USB_K_ICON, h), uy, ink);
		return;
	}
	default:
		return;
	}
	if (ik < ICON_NKINDS) {
		unsigned ix, iy;
		lib_icon_xy(g, &ix, &iy);
		const int px = (int)icon_px(h);
		ui_image_quad(top, mx + (mpx - px) / 2, my + (mpx - px) / 2, px, px, ix + icon_x(ik, h), iy, ink);
		return;
	}
	const int pw = (int)ps_w_px(k, g->lines), ph = (int)ps_h_px(k, g->lines);
	ui_image_quad(top, mx + (mpx - pw) / 2, my + (mpx - ph) / 2, pw, ph, tx + ps_x(k, g->lines), ty + ps_y(k, g->lines),
	              ink);
}

/* The banner b at alpha a (0..2048), moved by (dx, dy) px. */
static inline void nb_scene(struct layers *L, struct ui_list *top, const struct ui_font *f, const struct lib_geom *g,
                            unsigned w, unsigned h, const struct nb_box *bp, unsigned a, int dx, int dy,
                            const struct ui_theme *th)
{
	nb_shadow_at.over0 = nb_shadow_at.over1 = L->over.n;
	nb_shadow_at.top0 = nb_shadow_at.top1 = top->n;
	if (!a)
		return;
	struct nb_box b = *bp;
	b.x0 += dx;
	b.x1 += dx;
	b.mark_x += dx;
	b.l1_x += dx;
	b.l2_x += dx;
	b.cnt_x += dx;
	b.cue_x += dx;
	b.y0 += dy;
	b.y1 += dy;
	b.mark_y += dy;
	b.l1_base += dy;
	for (unsigned i = 0; i < NB_MSG_LINES; i++)
		b.l2_base[i] += dy;
	b.cnt_base += dy;
	b.cue_y += dy;
	float glass[4], line[4], ink[4], dim[4], strong[4];
	toast_fill(th, glass);
	ui_tok_rgba(th->glass_strong, strong);
	ui_tok_rgba(th->line, line);
	ui_tok_rgba(th->ink, ink);
	ui_tok_rgba(th->dim, dim);
	const unsigned n_over = L->over.n, n_top = top->n;
	nb_shadow_draw(top, &L->over, f, g, w, h, &b);
	nb_nine(top, &L->over, f, g, PS_MENU, 0, b.x0, b.y0, b.x1 - b.x0, b.y1 - b.y0, glass);
	nb_nine(top, &L->over, f, g, PS_MENU_EDGE, b.bd, b.x0, b.y0, b.x1 - b.x0, b.y1 - b.y0, line);
	nb_mark_draw(top, &L->over, f, g, ui_grid_h(w, h), b.mark, b.tile, b.mark_x, b.mark_y, b.mark_px, ink, line);
	ui_text(&L->over, f, NB_SRC_STYLE, b.l1_x, b.l1_base, b.l1, b.l1_dim ? dim : ink);
	for (unsigned i = 0; i < b.l2n; i++)
		ui_text(&L->over, f, NB_MSG_STYLE, b.l2_x, b.l2_base[i], b.l2[i], ink);
	if (b.cnt[0])
		ui_text(&L->over, f, NB_SRC_STYLE, b.cnt_x, b.cnt_base, b.cnt, dim);
	if (b.cue_px) {     /* the hint row's prompt (home.h prompt_draw): the disc, its 1 px ring, the house in ink */
		const struct { unsigned region; const float *c; } part[] = { { PROMPT_DISC, strong }, { PROMPT_BORDER, line } };
		unsigned px0, py0;
		lib_prompt_xy(g, &px0, &py0);
		const unsigned pp = prompt_px(g->lines);
		for (unsigned i = 0; i < 2; i++)
			ui_image_quad(top, b.cue_x, b.cue_y, (int)pp, (int)pp, px0 + part[i].region * (pp + 1), py0, part[i].c);
		unsigned ix, iy;
		lib_icon_xy(g, &ix, &iy);
		const int io = (b.cue_px - b.cue_ipx) / 2;
		ui_image_quad(top, b.cue_x + io, b.cue_y + io, b.cue_ipx, b.cue_ipx, ix + icon_x(ICON_HOME, ui_grid_h(w, h)), iy,
		              ink);
	}
	if (a < 2048u) {
		ui_list_fade(&L->over, n_over, a);
		ui_list_fade(top, n_top, a);
	}
}

#endif
