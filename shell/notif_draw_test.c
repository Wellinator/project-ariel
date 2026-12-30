/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the notification banner (launcher/notif_draw.h; sdk/PROPOSAL-notifications.md step 2: the corner
 * card, the author's choice of 2026-12-22), CPU only, run from the repository root (the font).
 *
 *   ./shell/notif_draw_test [--png DIR | --wired DIR | --ref DIR]      (make -C shell check)
 *
 * Every check runs at 1920 x 1080 and 2560 x 1080. Every check is a predicate; each control feeds its defect into that
 * same predicate, which must fail.
 *   1. the place: for each of the HUD's four corners (hud_opacity.h), with 0, 1 and 2 more waiting, Show Preview on
 *      and off, the card and its shadow's outer box inside the screen and apart from the HUD's whole rectangle
 *      (hud_draw.h hud_box, HUD_W x HUD_H, its largest size) (control: NB_CTL_HUD_BLIND, the default place whatever
 *      the corner)
 *   2. the lines inside the plate: a 120-character title and a 199-character text, 2 more waiting: every quad the
 *      card draws after its shadow (its corners, edge, icon, text, count) inside the plate, every quad of the shadow
 *      inside its outer box and the screen (control: NB_CTL_NO_CUT, the lines not cut)
 *   3. Show Preview off: the text is not drawn (no run of its glyphs at either line's pen), the type's name is, as the
 *      first line (control: NB_CTL_PREVIEW_LEAK, the text shown)
 *   4. the motion, at each Display Time of nb_display_ms_choices (2.4, 4, 8, 12 s): with reduced motion the card is
 *      whole at once (alpha 2048, no offset) and to its end; without, it starts at alpha 0 offset by the whole slide
 *      (NB_SLIDE, 24 px at 1080 lines) toward its side (+24 from the right, -24 from the left), is whole and in place
 *      at 1 s, and fades in its last 50 ms (controls: NB_CTL_MOTION_ALWAYS, reduced motion ignored; NB_CTL_NO_SLIDE,
 *      no slide-in)
 *   5. the type icons: for each of the seven types, a system notification (source ""), the card drawn over the
 *      ground with its icon and again with none
 *      (NB_CTL_NO_MARK); inside the icon's 30 px box at least NB_INK_MIN pixels differ by NB_INK_D or more (the sum of
 *      the three channels' differences), and all seven types (System, Downloads and Copies, Storage, Reports,
 *      Settings, Title, Trophies) each differ from each other in at least NB_DIFF_MIN of those pixels (controls:
 *      NB_CTL_NO_MARK, no icon: none drawn; NB_CTL_ONE_MARK, the info mark for every type, as the draft drew all but
 *      Storage: not distinct)
 *   6. the shadow under the card: over Home, the band just below the plate (16 lines, the plate's straight width) with
 *      the banner against the same screen without it: no pixel brighter, the band's mean (R + G + B) at most
 *      NB_SHADOW_RATIO of the bare one's (control: NB_CTL_NO_SHADOW, no shadow)
 *   7. the shadow's reach: for each HUD corner, the banner alone over the ground: no pixel inside the HUD's rectangle
 *      changed, and every pixel changed inside the shadow's outer box (control: NB_CTL_HUD_BLIND, the card at the top
 *      right whatever the corner)
 *   8. the Home cue (nb_show_cue): on, for both widths, Show Preview on and off, 0 and 2 more waiting, a 120-character
 *      title and a 199-character text of one word (its first line filled to the text's right end): its quad inside the plate and no quad of the lines or of "+N" meeting its box,
 *      and over the ground at least NB_INK_MIN of its box's pixels differ by NB_INK_D from the same card without it;
 *      off (a short text, nothing waiting): no quad of the card but its plate's meets the box the cue would take and
 *      every pixel there is the plate's own (controls: NB_CTL_CUE_OVER_TEXT, the lines not shortened for it;
 *      NB_CTL_CUE_OUT, the cue past the card's right edge; NB_CTL_CUE_ALWAYS, the cue drawn with nb_show_cue off)
 *   9. "+N" apart from the lines: for both widths, the cue on and off, 1 and 2 more waiting, a 120-character title
 *      and a 199-character text of one word, Show Preview on: the title line's quads and "+N"'s are both drawn, and no quad of the
 *      title line or of the message's lines meets the box of "+N"'s quads ("+N" sits in the right-hand cluster,
 *      centred on the card's height) (control: NB_CTL_COUNT_OVER_TITLE, the lines not shortened for "+N")
 *  10. a two-line message: "Astro Bot copied to console storage" (the launcher's copy end), both widths, the cue on
 *      and off: two message lines, the first and the second joined by one space the whole text (split at a space,
 *      nothing lost), both drawn in Body at their pens, every glyph quad inside the plate's edge, the card one Body
 *      line (40 px) taller than a one-line message's (controls: NB_CTL_NO_GROW, the card one line tall; NB_CTL_WRAP_ANY,
 *      broken where the line fills)
 *  11. a message of three lines and more, both widths, the cue on and off: two lines, the second ending "...", the
 *      first a word-wise start of the text, the second (less "...") the text's next part, both inside the text's
 *      width, the second drawn (control: NB_CTL_NO_ELLIPSIS, the rest dropped with no "..."); a multi-byte message
 *      (two-byte characters at the cut): the same, every character of both lines whole (controls: NB_CTL_ELLIPSIS_BYTE,
 *      the "..." cut one byte inside a character; NB_CTL_WRAP_ANY, broken inside a word); a word wider than a line (the
 *      author, 2026-12-22), an ASCII one and one of 48 two-byte characters: line 1 a part of the word with no "...",
 *      whole characters, inside the width and full (the word's next character would not fit), line 2 the text from
 *      that next character on, whole characters, inside the width, to the text's end or "..." (control:
 *      NB_CTL_WORD_ELLIPSIS, the old cut: the word cut with "..." on line 1, the cut part lost); nb_breaks_word, which
 *      joins line 2's "..." with no space to a word broken there: true for a line ending inside a word, false at a
 *      word's end, a space or the text's end, six cases (control: NB_CTL_SPLIT_BLIND, always false); an empty message:
 *      no message line, the source line drawn, the card 118 px, a one-line message's (control: NB_CTL_ROWS_BY_LINES,
 *      the card sized by the message's lines)
 *  12. the icon of the source, both widths: a title's notification (Astro Bot, PPSA00001, a stand-in icon) draws one
 *      quad in its 64 px column, scaled from its Storage card in the atlas (lib_card_xy LIB_CARD_STORE), with no type
 *      icon nor empty square there, and at least half the column's pixels differ from the card with no icon; Sample
 *      (PPSA00002, no icon) and a title id the library lacks, with no title line and with one, the empty square
 *      (quads of the line colour) alone; the system's Downloads and Copies the type's icon (ink) alone; the source
 *      line the title's name, the id, the post's title line, none for the system's whose line is its type's name, the
 *      system's own title line (controls: NB_CTL_SOURCE_BLIND,
 *      the type's icon for every notification; NB_CTL_CARD_ALWAYS, the source's card for the system's too;
 *      NB_CTL_TITLE_BLIND, the post's title line skipped)
 *  13. no source line that only repeats the type's name (the author, 2026-12-23): each of the seven types posted as
 *      launcher.c notif_show posts it (source "", its title line the type's name), Show Preview on, both widths: no
 *      source line in the box nor a Label run of the type's name at its pen, the message on the text's top, the card
 *      82 px (one message line, no source line); kept: a system post with its own title line, a title's post, Show
 *      Preview off (control: NB_CTL_SOURCE_REPEAT, the line drawn when it is the type's name)
 *  14. "+N" and the Home cue one right-hand cluster (review of the 2026-12-23 commit): for both widths, "+1", "+2" and "+12", Show
 *      Preview on and off, a short post and the 120-character title with the 199-character text: "+N" drawn, its
 *      advance ending PROMPT_GAP (14 px at 1080 lines) left of the ring's left edge, its line's box centred on the
 *      ring (doubled centres at most 1 apart: ui_floor_half of NB_CUE less the line is the one rounding); the ring the
 *      hint row's prompt: the disc's quad (the atlas's PROMPT_DISC, glass-strong) at the cue's box, prompt_px wide as
 *      the box, then the 1 px ring's (PROMPT_BORDER, `line`), then the house inside it (the test's own controls:
 *      "+N" 1 px further left, "+N" 2 px lower, the disc's and the ring's quads dropped: the house alone)
 *  15. the Package Installer's ends: the warning triangle on a failure; an installed game's picture, its type's icon while the
 *      library does not hold it yet (controls: NB_CTL_WARN_BLIND, NB_CTL_ICON_EMPTY)
 * --png DIR: for each width, over Home, the Library and Settings (stand-ins: two titles, the Settings rail), with 1, 2
 * and 3 notifications (the one up and 0, 1, 2 waiting): card-<screen>-q<N>-<w>.png; Show Preview off over Home:
 * card-home-nopreview-<w>.png; each HUD corner, a stand-in HUD plate drawn (deep-trench at .80, "HUD"):
 * card-home-hud-<corner>-<w>.png (top-right moves the card to the bottom right); each type's icon over Home:
 * card-icon-<type>-<w>.png (the seven types). The banner is drawn at rest (alpha 2048), every preview with the Home
 * cue on (nb_show_cue), as step 5 will draw it.
 * --wired DIR: the banner as the launcher draws it since step 2 was wired in (posts to a launcher/notify.h store,
 * nb_layout_system, state.nb through scene_boot at rest; the Home cue off, as in the launcher until step 5), over Home
 * at each width: wired-home-one-<w>.png (one post) and wired-home-more-<w>.png (three posts: the first up, "+2").
 * --ref DIR: the same path after the console's capture (2026-12-22), over Home at each width: ref-system-one-<w>.png
 * (Storage, one line), ref-system-two-<w>.png ("Astro Bot copied to console storage", two lines), ref-title-<w>.png
 * (Astro Bot's notification with its stand-in icon), ref-more-<w>.png (the two-line one with "+2") and
 * long-word-<w>.png (a Reports message opening with a path wider than a line: broken after its last fitting
 * character, the rest on line 2).
 * The titles: Astro Bot (PPSA00001) with a stand-in icon (a gradient, as copy_store_test's; no title's icon0 is in
 * the repository), Sample (PPSA00002) with none: the Home and Library previews show the stand-in too.
 *
 * The closing line counts the checks as run (every expect, "every control seen" included) and the controls.
 *
 * Exit: 0 every check passes and every control fails, 1 otherwise.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "launcher/home.h"       /* launcher/notif_draw.h comes with it (home.h includes it before scene_boot) */

#define H 1080
#define WMAX 2560
#define CB 0x65010504u          /* the CB_BLEND0_CONTROL word the CPU tests use (ui_cpu_test) */

/* 5: an icon pixel differs from the bare plate by NB_INK_D or more in R + G + B (ink on the glass is several hundred;
 * the edge of the anti-aliased strokes less); a drawn icon has NB_INK_MIN such pixels (the thinnest, the copy's bar,
 * 24 x 6 with its track); two icons differ in NB_DIFF_MIN of them */
#define NB_INK_D        96
#define NB_INK_MIN      40
#define NB_DIFF_MIN     20
/* 6: Floating glass's profile 16 lines under the plate is alpha .45 Phi((24 - d) / 28), .36 to .28 for d 1 .. 16
 * (launcher/shadow.h's straight edge, the atlas's texels): the band at about .68 of the bare screen; .85 leaves room
 * for the 8-bit rounding and the control's stepped layers (NB_CTL_SHADOW_STEPS: the same band); the profile's
 * smoothness and the two drawings' match: shell/notif_live_test check 16 */
#define NB_SHADOW_RATIO 0.85
#define NB_BAND         16

static int fails, seen, controls, checks;
static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]   " : "[FAIL] ", what);
	checks++;
	fails += !ok;
}
static void control(bool failed, const char *name, const char *why)
{
	printf("        control %s: %s (%s)\n", name, failed ? "seen" : "NOT SEEN", why);
	controls++;
	seen += failed;
}

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = malloc(n > 0 ? (size_t)n : 1);
	if (p && fread(p, 1, (size_t)n, f) != (size_t)n) {
		free(p);
		p = NULL;
	}
	fclose(f);
	if (len)
		*len = (size_t)n;
	return p;
}

static struct ui_font font;
static struct lib_geom geom;
static struct ui_image img;
static struct title t[2];
static struct settings NS;
#define NQ 16384

struct scr { struct layers L; struct ui_list top; struct ui_quad *q; unsigned w; };

static void lists(struct scr *o, unsigned w)
{
	if (!o->q && !(o->q = calloc(5 * NQ, sizeof *o->q))) {
		expect(false, "memory");
		exit(1);
	}
	struct ui_quad *q = o->q;
	o->L = (struct layers){ { q, 0, NQ, false, 0, 0 }, { q + NQ, 0, NQ, false, 0, 0 }, { q + 2 * NQ, 0, NQ, false, 0, 0 },
	                        { q + 3 * NQ, 0, NQ, false, 0, 0 } };
	o->top = (struct ui_list){ q + 4 * NQ, 0, NQ, false, 0, 0 };
	o->w = w;
}
static void raster(const struct scr *o, uint32_t *px)
{
	const unsigned W = o->w;
	const uint32_t clear = 0xFF000000u | ui_themes[UI_AURORA].ground.rgb;
	for (size_t i = 0; i < (size_t)W * H; i++)
		px[i] = clear;
	if (o->L.under.overflow || o->L.img.overflow || o->L.over.overflow || o->top.overflow ||
	    ui_reference_any(&o->L.under, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->L.img, NULL, &img, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->L.over, &font, NULL, CB, px, W, H, W, NULL, NULL) ||
	    ui_reference_any(&o->top, NULL, &img, CB, px, W, H, W, NULL, NULL))
		expect(false, "the reference drawing");
}
static int px_sum(uint32_t p)
{
	return (int)((p >> 16) & 255u) + (int)((p >> 8) & 255u) + (int)(p & 255u);
}
static int px_diff(uint32_t a, uint32_t b)
{
	int d = 0;
	for (unsigned s = 0; s < 24; s += 8) {
		const int x = (int)((a >> s) & 255u) - (int)((b >> s) & 255u);
		d += x < 0 ? -x : x;
	}
	return d;
}

/* s's quads at (x, base) in style, in order, among l's from index from on (usb_sign_test has_text) */
static bool has_text_in(const struct ui_list *l, unsigned from, unsigned style, int x, int base, const char *s)
{
	static struct ui_quad w[1024];
	struct ui_list want = { w, 0, 1024, false, 0, 0 };
	ui_text(&want, &font, style, x, base, s, (const float[4]){ 0, 0, 0, 0 });
	if (!want.n || want.overflow)
		return false;
	for (unsigned i = from; i + want.n <= l->n; i++) {
		unsigned k = 0;
		while (k < want.n && l->q[i + k].x == w[k].x && l->q[i + k].y == w[k].y && l->q[i + k].w == w[k].w &&
		       l->q[i + k].h == w[k].h && l->q[i + k].u == w[k].u && l->q[i + k].v == w[k].v)
			k++;
		if (k == want.n)
			return true;
	}
	return false;
}
/* the source line's style (Label) */
static bool has_text(const struct ui_list *l, unsigned from, int x, int base, const char *s)
{
	return has_text_in(l, from, NB_SRC_STYLE, x, base, s);
}

static struct notif mk(unsigned type, const char *source, const char *title, const char *text)
{
	struct notif n;
	memset(&n, 0, sizeof n);
	n.id = 1;
	n.type = (uint8_t)type;
	n.kind = NOTIF_RESULT;
	snprintf(n.source, sizeof n.source, "%s", source);
	snprintf(n.title, sizeof n.title, "%s", title);
	snprintf(n.text, sizeof n.text, "%s", text);
	return n;
}

static const unsigned widths[2] = { 1920, 2560 };
static const char *const corner_names[HUD_NCORNERS] = { "top-left", "top-right", "bottom-left", "bottom-right" };

/* The banner alone over the ground (the HUD's corner given) into px; b its box. */
static void banner_only(unsigned W, unsigned corner, const struct notif *e, unsigned waiting, bool prev,
                        struct nb_box *b, uint32_t *px)
{
	static struct scr o;
	lists(&o, W);
	nb_layout(&font, W, H, corner, e, waiting, prev, t, 2, b);
	nb_scene(&o.L, &o.top, &font, &geom, W, H, b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
	raster(&o, px);
}

/* 1 */
static bool place_ok(char *why, size_t n)
{
	const struct notif e = mk(NOTIF_T_COPIES, "", "Downloads and Copies",
	                          "A Very Long Title Name: The Definitive Edition copied to console storage");
	unsigned bad = 0, tried = 0;
	int foot = 0, sfoot = 0;
	char first[200] = "";
	for (unsigned k = 0; k < 2; k++)
		for (unsigned c = 0; c < HUD_NCORNERS; c++)
			for (unsigned q = 0; q < 3; q++)
				for (unsigned p = 0; p < 2; p++) {
					static struct nb_box b;
					nb_layout(&font, widths[k], H, c, &e, q, p, t, 2, &b);
					int hud[4];
					const bool hr = nb_hud_rect(c, widths[k], H, hud);
					const bool in = b.x0 >= 0 && b.y0 >= 0 && b.x1 <= (int)widths[k] && b.y1 <= H && b.x0 < b.x1 &&
					                b.sx0 >= 0 && b.sy0 >= 0 && b.sx1 <= (int)widths[k] && b.sy1 <= H;
					const bool clear = hr && !nb_meets((const int[4]){ b.x0, b.y0, b.x1, b.y1 }, hud) &&
					                   !nb_meets((const int[4]){ b.sx0, b.sy0, b.sx1, b.sy1 }, hud);
					tried++;
					if (b.y0 > NB_TOP_Y && b.sy1 > sfoot) {
						foot = b.y1;
						sfoot = b.sy1;
					}
					if (!in || !clear) {
						if (!bad++)
							snprintf(first, sizeof first, "first bad: %u wide, HUD %s, plate (%d, %d)-(%d, %d), "
							         "shadow (%d, %d)-(%d, %d), HUD (%d, %d)-(%d, %d)", widths[k], corner_names[c],
							         b.x0, b.y0, b.x1, b.y1, b.sx0, b.sy0, b.sx1, b.sy1, hud[0], hud[1], hud[2],
							         hud[3]);
					}
				}
	snprintf(why, n, "%u placings, %u inside and clear of the HUD (at the bottom: the card's foot %d, its shadow's %d)%s%s",
	         tried, tried - bad, foot, sfoot, bad ? "; " : "", first);
	return !bad;
}

/* 2: every quad the card adds after its shadow inside its plate, the shadow's inside its box and the screen */
static bool lines_ok(char *why, size_t n)
{
	char title[121], text[200];
	memset(title, 'W', sizeof title - 1);
	title[sizeof title - 1] = 0;
	for (unsigned i = 0; i < sizeof text - 1; i++)
		text[i] = i % 7 == 6 ? ' ' : 'm';
	text[sizeof text - 1] = 0;
	const struct notif e = mk(NOTIF_T_REPORTS, "PPSA01234", title, text);
	unsigned out = 0, quads = 0, shq = 0;
	char first[200] = "";
	static struct scr o;
	for (unsigned k = 0; k < 2; k++) {
		const unsigned W = widths[k];
		static struct nb_box b;
		nb_layout(&font, W, H, HUD_TOP_LEFT, &e, 2, true, t, 2, &b);
		lists(&o, W);
		nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
		const bool screen = b.x0 >= 0 && b.x1 <= (int)W && b.y0 >= 0 && b.y1 <= H;
		if (!screen && !out++)
			snprintf(first, sizeof first, "%u wide: the plate (%d, %d)-(%d, %d) off the screen", W, b.x0, b.y0, b.x1, b.y1);
		const struct ui_list *ls[2] = { &o.L.over, &o.top };
		const unsigned s0[2] = { nb_shadow_at.over0, nb_shadow_at.top0 }, s1[2] = { nb_shadow_at.over1, nb_shadow_at.top1 };
		for (unsigned j = 0; j < 2; j++)
			for (unsigned i = 0; i < ls[j]->n; i++) {
				const struct ui_quad *q = &ls[j]->q[i];
				const bool sh = i >= s0[j] && i < s1[j];
				int bx0 = b.x0, by0 = b.y0, bx1 = b.x1, by1 = b.y1;
				if (sh) {
					bx0 = b.sx0 > 0 ? b.sx0 : 0;
					by0 = b.sy0 > 0 ? b.sy0 : 0;
					bx1 = b.sx1 < (int)W ? b.sx1 : (int)W;
					by1 = b.sy1 < H ? b.sy1 : H;
				}
				quads++;
				shq += sh;
				if (q->x < bx0 || q->y < by0 || q->x + q->w > bx1 || q->y + q->h > by1) {
					if (!out++)
						snprintf(first, sizeof first, "%u wide: a %s quad (%d, %d) %d x %d outside (%d, %d)-(%d, %d)",
						         W, sh ? "shadow" : "card", q->x, q->y, q->w, q->h, bx0, by0, bx1, by1);
				}
			}
	}
	snprintf(why, n, "%u quads at both widths (%u of the shadow), %u outside%s%s", quads, shq, out, out ? "; " : "",
	         first);
	return !out && quads;
}

/* 3 */
static bool preview_ok(char *why, size_t n)
{
	const struct notif e = mk(NOTIF_T_STORAGE, "", "Storage", "3 titles on USB drive 1");
	unsigned leaks = 0, named = 0, runs = 0;
	static struct scr o;
	for (unsigned k = 0; k < 2; k++) {
		const unsigned W = widths[k];
		static struct nb_box b;
		nb_layout(&font, W, H, HUD_TOP_LEFT, &e, 1, false, t, 2, &b);
		lists(&o, W);
		nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
		runs++;
		leaks += has_text(&o.L.over, 0, b.l1_x, b.l1_base, e.text) ||
		         (b.l2n && has_text_in(&o.L.over, 0, NB_MSG_STYLE, b.l2_x, b.l2_base[0], e.text));
		named += has_text(&o.L.over, 0, b.l1_x, b.l1_base, "Storage") && !strncmp(b.l1, "Storage", 7);
	}
	snprintf(why, n, "%u drawings: the text drawn in %u, the type's name first in %u", runs, leaks, named);
	return !leaks && named == runs;
}

/* 4: at each Display Time */
static bool motion_ok(char *why, size_t n)
{
	const int slide = (int)((long)NB_SLIDE * H / 1080);
	unsigned bad = 0;
	char first[300] = "";
	for (unsigned i = 0; i < NB_DISPLAY_NCHOICES; i++)
		for (int side = -1; side <= 1; side += 2) {
			const unsigned D = nb_display_ms_choices[i];
			unsigned a0r, a1r, aer, a0, a1, ae;
			int x0r, y0r, x1r, y1r, x0, y0, x1, y1, xer, yer, xe, ye;
			nb_motion(0, D, true, side, H, &a0r, &x0r, &y0r);
			nb_motion(D - 10, 10, true, side, H, &aer, &xer, &yer);
			nb_motion(1000, D - 1000, true, side, H, &a1r, &x1r, &y1r);
			const bool red = a0r == 2048u && aer == 2048u && a1r == 2048u && !x0r && !y0r && !xer && !yer && !x1r && !y1r;
			nb_motion(0, D, false, side, H, &a0, &x0, &y0);
			nb_motion(1000, D - 1000, false, side, H, &a1, &x1, &y1);
			nb_motion(D - 50, 50, false, side, H, &ae, &xe, &ye);
			const bool mov = a0 == 0 && x0 == side * slide && !y0 && a1 == 2048u && !x1 && !y1 && ae < 2048u && ae > 0;
			if ((!red || !mov) && !bad++)
				snprintf(first, sizeof first, "; first bad: %u ms from the %s: reduced %u / %u / %u, offset (%d, %d); "
				         "full: start %u offset (%d, %d), 1 s %u (%d, %d), 50 ms before the end %u", D,
				         side > 0 ? "right" : "left", a0r, a1r, aer, x0r, y0r, a0, x0, y0, a1, x1, y1, ae);
		}
	snprintf(why, n, "%u Display Times x 2 sides, the slide-in %d px, %u bad%s", NB_DISPLAY_NCHOICES, slide, bad, first);
	return !bad;
}

/* 5 */
#define NB_MBOX 64
#define NB_NAMED 7
static const unsigned named_types[NB_NAMED] = { NOTIF_T_STORAGE, NOTIF_T_COPIES, NOTIF_T_REPORTS, NOTIF_T_SETTINGS,
	                                        NOTIF_T_SYSTEM, NOTIF_T_TITLE, NOTIF_T_TROPHIES };
static bool marks_ok(char *why, size_t n)
{
	static uint32_t pa[WMAX * H], pb[WMAX * H];
	static bool mask[NOTIF_T_COUNT][NB_MBOX * NB_MBOX];
	unsigned short_of = 0, same = 0, min_ink = ~0u;
	int min_max = 1 << 30;
	char per[300] = "", first[120] = "";
	size_t at = 0;
	for (unsigned k = 0; k < 2; k++) {
		const unsigned W = widths[k];
		for (unsigned ty = 0; ty < NOTIF_T_COUNT; ty++) {
			const struct notif e = mk(ty, "", notif_type_name(ty), "Text");   /* the system's: the type's icon */
			static struct nb_box b, b2;
			banner_only(W, HUD_TOP_LEFT, &e, 0, true, &b, pa);
			const unsigned keep = nb_ctl;
			nb_ctl |= NB_CTL_NO_MARK;
			banner_only(W, HUD_TOP_LEFT, &e, 0, true, &b2, pb);
			nb_ctl = keep;
			unsigned ink = 0;
			int mx = 0;
			const int m = b.mark_px < NB_MBOX ? b.mark_px : NB_MBOX;
			for (int y = 0; y < m; y++)
				for (int x = 0; x < m; x++) {
					const size_t i = (size_t)(b.mark_y + y) * W + (size_t)(b.mark_x + x);
					const int d = px_diff(pa[i], pb[i]);
					mx = d > mx ? d : mx;
					const bool on = d >= NB_INK_D;
					ink += on;
					if (!k)
						mask[ty][y * NB_MBOX + x] = on;
				}
			min_ink = ink < min_ink ? ink : min_ink;
			min_max = mx < min_max ? mx : min_max;
			if (ink < NB_INK_MIN && !short_of++)
				snprintf(first, sizeof first, "; %s at %u: %u pixels", notif_type_name(ty), W, ink);
			if (!k && at < sizeof per)
				at += (size_t)snprintf(per + at, sizeof per - at, "%s%s %u (max %d)", ty ? ", " : "",
				                       notif_type_name(ty), ink, mx);
		}
	}
	unsigned min_diff = ~0u;
	for (unsigned i = 0; i < NB_NAMED; i++)
		for (unsigned j = i + 1; j < NB_NAMED; j++) {
			unsigned d = 0;
			for (unsigned p = 0; p < NB_MBOX * NB_MBOX; p++)
				d += mask[named_types[i]][p] != mask[named_types[j]][p];
			min_diff = d < min_diff ? d : min_diff;
			same += d < NB_DIFF_MIN;
		}
	snprintf(why, n, "ink pixels at 1920: %s; fewest %u, weakest max %d; %u under %d%s; the seven pairwise: fewest "
	         "%u differing, %u pairs under %d", per, min_ink, min_max, short_of, NB_INK_MIN, first, min_diff, same,
	         NB_DIFF_MIN);
	return !short_of && !same;
}

/* 6 */
static void shot_px(unsigned W, unsigned sec, bool banner, unsigned corner, const struct notif *e, struct nb_box *b,
                    uint32_t *px);
static bool shadow_ok(char *why, size_t n)
{
	static uint32_t pa[WMAX * H], pb[WMAX * H];
	const struct notif e = mk(NOTIF_T_COPIES, "", "Downloads and Copies", "Astro Bot copied to console storage");
	unsigned brighter = 0, runs = 0, dark = 0;
	double worst = 0;
	for (unsigned k = 0; k < 2; k++) {
		const unsigned W = widths[k];
		for (unsigned c = 0; c < 2; c++) {     /* the top right (HUD top left) and the bottom right (HUD top right) */
			const unsigned corner = c ? HUD_TOP_RIGHT : HUD_TOP_LEFT;
			static struct nb_box b;
			shot_px(W, SEC_HOME, true, corner, &e, &b, pa);
			shot_px(W, SEC_HOME, false, corner, &e, &b, pb);
			const int pr = (int)ps_h_px(PS_MENU, H) / 2;
			double sa = 0, sb = 0;
			for (int y = b.y1 + 1; y <= b.y1 + NB_BAND && y < H; y++)
				for (int x = b.x0 + pr; x < b.x1 - pr; x++) {
					const size_t i = (size_t)y * W + (size_t)x;
					sa += px_sum(pa[i]);
					sb += px_sum(pb[i]);
					brighter += px_sum(pa[i]) > px_sum(pb[i]);
				}
			const double r = sb > 0 ? sa / sb : 1.0;
			worst = r > worst ? r : worst;
			dark += r <= NB_SHADOW_RATIO;
			runs++;
		}
	}
	snprintf(why, n, "%u bands (two places, two widths): darkest-to-bare ratio at worst %.3f (at most %.2f in %u), %u "
	         "pixels brighter", runs, worst, NB_SHADOW_RATIO, dark, brighter);
	return dark == runs && !brighter;
}

/* 7 */
static bool reach_ok(char *why, size_t n)
{
	static uint32_t pa[WMAX * H];
	const struct notif e = mk(NOTIF_T_COPIES, "", "Downloads and Copies", "Astro Bot copied to console storage");
	const uint32_t clear = 0xFF000000u | ui_themes[UI_AURORA].ground.rgb;
	unsigned in_hud = 0, outside = 0, changed = 0;
	for (unsigned k = 0; k < 2; k++) {
		const unsigned W = widths[k];
		for (unsigned c = 0; c < HUD_NCORNERS; c++) {
			static struct nb_box b;
			int hud[4];
			const bool hr = nb_hud_rect(c, W, H, hud);
			banner_only(W, c, &e, 0, true, &b, pa);
			for (int y = 0; y < H; y++)
				for (unsigned x = 0; x < W; x++) {
					if (pa[(size_t)y * W + x] == clear)
						continue;
					changed++;
					in_hud += hr && (int)x >= hud[0] && (int)x < hud[2] && y >= hud[1] && y < hud[3];
					outside += (int)x < b.sx0 || (int)x >= b.sx1 || y < b.sy0 || y >= b.sy1;
				}
		}
	}
	snprintf(why, n, "8 drawings: %u pixels changed, %u inside the HUD's rectangle, %u outside the shadow's box",
	         changed, in_hud, outside);
	return changed && !in_hud && !outside;
}

/* 8: the Home cue */
static bool quad_meets(const struct ui_quad *q, int x0, int y0, int x1, int y1)
{
	return q->x < x1 && x0 < q->x + q->w && q->y < y1 && y0 < q->y + q->h;
}
static bool cue_ok(char *why, size_t n)
{
	static uint32_t pa[WMAX * H], pb[WMAX * H];
	char title[121], text[200];
	memset(title, 'W', sizeof title - 1);
	title[sizeof title - 1] = 0;
	/* one word wider than a line: the first message line filled to the text's right end, beside the cue (a line of
	 * words ends where its last whole word does, up to a word short of it) */
	memset(text, 'm', sizeof text - 1);
	text[sizeof text - 1] = 0;
	const struct notif e = mk(NOTIF_T_REPORTS, "PPSA01234", title, text), es = mk(NOTIF_T_REPORTS, "", "Reports", "Text");
	const bool keep = nb_show_cue;
	unsigned runs = 0, outside = 0, over = 0, faint = 0, off_quads = 0, off_px = 0, min_ink = ~0u;
	char first[200] = "";
	static struct scr o;
	for (unsigned k = 0; k < 2; k++) {
		const unsigned W = widths[k];
		for (unsigned p = 0; p < 2; p++)
			for (unsigned q = 0; q < 3; q += 2) {
				static struct nb_box b;
				nb_show_cue = true;
				nb_layout(&font, W, H, HUD_TOP_LEFT, &e, q, p, t, 2, &b);
				lists(&o, W);
				nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
				runs++;
				const int cx0 = b.cue_x, cy0 = b.cue_y, cx1 = b.cue_x + b.cue_px, cy1 = b.cue_y + b.cue_px;
				if (!b.cue_px || cx0 < b.x0 || cy0 < b.y0 || cx1 > b.x1 || cy1 > b.y1) {
					if (!outside++ && !first[0])
						snprintf(first, sizeof first, "; %u wide: the cue (%d, %d) %d px outside (%d, %d)-(%d, %d)",
						         W, cx0, cy0, b.cue_px, b.x0, b.y0, b.x1, b.y1);
				}
				/* the text quads: every quad of the over list after the shadow's (the plate's straight parts are
				 * solid quads of the white texel: skipped) */
				for (unsigned i = nb_shadow_at.over1; i < o.L.over.n; i++) {
					const struct ui_quad *qq = &o.L.over.q[i];
					if (qq->solid)
						continue;
					if (quad_meets(qq, cx0, cy0, cx1, cy1) && !over++ && !first[0])
						snprintf(first, sizeof first, "; %u wide: a text quad (%d, %d) %d x %d over the cue", W,
						         qq->x, qq->y, qq->w, qq->h);
				}
				/* drawn: the card over the ground with the cue against without it */
				if (q == 0 && p == 1) {
					static struct nb_box bb;
					banner_only(W, HUD_TOP_LEFT, &es, 0, true, &bb, pa);
					nb_show_cue = false;
					banner_only(W, HUD_TOP_LEFT, &es, 0, true, &bb, pb);
					nb_show_cue = true;
					static struct nb_box bc;
					nb_layout(&font, W, H, HUD_TOP_LEFT, &es, 0, true, t, 2, &bc);
					unsigned ink = 0;
					for (int y = bc.cue_y; y < bc.cue_y + bc.cue_px; y++)
						for (int x = bc.cue_x; x < bc.cue_x + bc.cue_px; x++)
							if (x >= 0 && x < (int)W && y >= 0 && y < H)
								ink += px_diff(pa[(size_t)y * W + x], pb[(size_t)y * W + x]) >= NB_INK_D;
					min_ink = ink < min_ink ? ink : min_ink;
					faint += ink < NB_INK_MIN;
				}
			}
		/* off: the box the cue would take, nothing of the card but its plate there */
		static struct nb_box bon, boff;
		nb_show_cue = true;
		nb_layout(&font, W, H, HUD_TOP_LEFT, &es, 0, true, t, 2, &bon);
		nb_show_cue = false;
		nb_layout(&font, W, H, HUD_TOP_LEFT, &es, 0, true, t, 2, &boff);
		lists(&o, W);
		nb_scene(&o.L, &o.top, &font, &geom, W, H, &boff, 2048u, 0, 0, &ui_themes[UI_AURORA]);
		const int cx0 = bon.cue_x, cy0 = bon.cue_y, cx1 = bon.cue_x + bon.cue_px, cy1 = bon.cue_y + bon.cue_px;
		for (unsigned i = nb_shadow_at.over1; i < o.L.over.n; i++)
			off_quads += !o.L.over.q[i].solid && quad_meets(&o.L.over.q[i], cx0, cy0, cx1, cy1);
		for (unsigned i = nb_shadow_at.top1; i < o.top.n; i++) {
			const struct ui_quad *qq = &o.top.q[i];
			/* the plate's corners (nine parts) are at the plate's corners, beyond the cue's rows: any top quad
			 * meeting the box is the icon or the cue */
			off_quads += quad_meets(qq, cx0, cy0, cx1, cy1);
		}
		static struct nb_box bx;
		banner_only(W, HUD_TOP_LEFT, &es, 0, true, &bx, pa);
		const uint32_t plate = pa[(size_t)cy0 * W + (size_t)cx0];
		for (int y = cy0; y < cy1; y++)
			for (int x = cx0; x < cx1; x++)
				off_px += pa[(size_t)y * W + (size_t)x] != plate;
	}
	nb_show_cue = keep;
	snprintf(why, n, "on: %u layouts, the cue outside the plate in %u, text quads over it %u, its box's ink pixels at "
	         "fewest %u (%u under %d); off: %u quads and %u pixels other than the plate in its box%s", runs, outside,
	         over, min_ink, faint, NB_INK_MIN, off_quads, off_px, first);
	return !outside && !over && !faint && !off_quads && !off_px;
}

/* 9: "+N" apart from every line */
static void quads_box(const struct ui_quad *q, unsigned nq, int r[4])
{
	r[0] = r[1] = 1 << 30;
	r[2] = r[3] = -(1 << 30);
	for (unsigned i = 0; i < nq; i++) {
		r[0] = q[i].x < r[0] ? q[i].x : r[0];
		r[1] = q[i].y < r[1] ? q[i].y : r[1];
		r[2] = q[i].x + q[i].w > r[2] ? q[i].x + q[i].w : r[2];
		r[3] = q[i].y + q[i].h > r[3] ? q[i].y + q[i].h : r[3];
	}
}
static bool count_ok(char *why, size_t n)
{
	char title[121];
	memset(title, 'W', sizeof title - 1);
	title[sizeof title - 1] = 0;
	char text[200];         /* one word wider than a line: the first message line filled to the text's right end */
	memset(text, 'm', sizeof text - 1);
	text[sizeof text - 1] = 0;
	const struct notif e = mk(NOTIF_T_REPORTS, "PPSA01234", title, text);
	const bool keep = nb_show_cue;
	unsigned runs = 0, undrawn = 0, over = 0, tq = 0;
	int gap = 1 << 30;
	char first[200] = "";
	static struct scr o;
	static struct ui_quad wt[2048], wc[64];
	for (unsigned k = 0; k < 2; k++)
		for (unsigned c = 0; c < 2; c++)
			for (unsigned q = 1; q <= 2; q++) {
				const unsigned W = widths[k];
				static struct nb_box b;
				nb_show_cue = c;
				nb_layout(&font, W, H, HUD_TOP_LEFT, &e, q, true, t, 2, &b);
				lists(&o, W);
				nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
				runs++;
				const bool drawn = b.cnt[0] && has_text(&o.L.over, nb_shadow_at.over1, b.l1_x, b.l1_base, b.l1) &&
				                   has_text(&o.L.over, nb_shadow_at.over1, b.cnt_x, b.cnt_base, b.cnt);
				undrawn += !drawn;
				struct ui_list lt = { wt, 0, 2048, false, 0, 0 }, lc = { wc, 0, 64, false, 0, 0 };
				const float z[4] = { 0, 0, 0, 0 };
				ui_text(&lt, &font, UI_LABEL, b.l1_x, b.l1_base, b.l1, z);
				for (unsigned j = 0; j < b.l2n; j++)        /* "+N" is centred on the card: every line */
					ui_text(&lt, &font, NB_MSG_STYLE, b.l2_x, b.l2_base[j], b.l2[j], z);
				ui_text(&lc, &font, UI_LABEL, b.cnt_x, b.cnt_base, b.cnt, z);
				int cb[4];
				quads_box(wc, lc.n, cb);
				for (unsigned i = 0; i < lt.n; i++) {
					tq++;
					const int g = cb[0] - (wt[i].x + wt[i].w);
					gap = g < gap ? g : gap;
					if (quad_meets(&wt[i], cb[0], cb[1], cb[2], cb[3]) && !over++)
						snprintf(first, sizeof first, "; %u wide, cue %s, +%u: a line's quad (%d, %d) %d x %d over "
						         "\"%s\" (%d, %d)-(%d, %d)", W, c ? "on" : "off", q, wt[i].x, wt[i].y, wt[i].w,
						         wt[i].h, b.cnt, cb[0], cb[1], cb[2], cb[3]);
				}
			}
	nb_show_cue = keep;
	snprintf(why, n, "%u layouts, %u with the title or \"+N\" not drawn, %u line quads, %u over \"+N\"'s box, the "
	         "nearest %d px left of it%s", runs, undrawn, tq, over, gap, first);
	return !undrawn && !over && tq;
}

/* 14: the right-hand cluster: "+N" PROMPT_GAP left of the Home cue's ring, centred on it, the ring the hint row's
 * prompt (the disc in glass-strong, its 1 px ring in `line`, the house over them); defect: the test's own controls */
static bool same_rgba(const float a[4], const float b[4]);
enum { NB_CL_OK, NB_CL_GAP, NB_CL_OFF_CENTRE, NB_CL_BARE_HOUSE };
static bool cluster_ok(unsigned defect, char *why, size_t n)
{
	char title[121], text[200];
	memset(title, 'W', sizeof title - 1);
	title[sizeof title - 1] = 0;
	memset(text, 'm', sizeof text - 1);
	text[sizeof text - 1] = 0;
	const struct notif es[2] = { mk(NOTIF_T_REPORTS, "", "Reports", "Text"), mk(NOTIF_T_REPORTS, "PPSA01234", title, text) };
	static const unsigned waits[3] = { 1, 2, 12 };
	const bool keep = nb_show_cue;
	unsigned runs = 0, undrawn = 0, gap_bad = 0, centre_bad = 0, no_disc = 0, no_ring = 0, no_house = 0, size_bad = 0;
	int worst_c = 0;
	char first[240] = "";
	static struct scr o;
	float strong[4], line[4];
	ui_tok_rgba(ui_themes[UI_AURORA].glass_strong, strong);
	ui_tok_rgba(ui_themes[UI_AURORA].line, line);
	unsigned px0, py0;
	lib_prompt_xy(&geom, &px0, &py0);
	const unsigned pp = prompt_px(geom.lines);
	nb_show_cue = true;
	for (unsigned k = 0; k < 2; k++)
		for (unsigned m = 0; m < 2; m++)
			for (unsigned p = 0; p < 2; p++)
				for (unsigned q = 0; q < 3; q++) {
					const unsigned W = widths[k], gh = ui_grid_h(W, H);
					static struct nb_box b;
					nb_layout(&font, W, H, HUD_TOP_LEFT, &es[m], waits[q], p, t, 2, &b);
					if (defect == NB_CL_GAP)
						b.cnt_x -= 1;
					if (defect == NB_CL_OFF_CENTRE)
						b.cnt_base += 2;
					lists(&o, W);
					nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
					if (defect == NB_CL_BARE_HOUSE)     /* the house alone: the disc's and the ring's quads dropped */
						for (unsigned i = nb_shadow_at.top1; i < o.top.n; i++)
							if (o.top.q[i].x == b.cue_x && o.top.q[i].y == b.cue_y && o.top.q[i].w == (int)pp)
								o.top.q[i].w = 0;
					runs++;
					const bool drawn = b.cnt[0] && b.cue_px &&
					                   has_text(&o.L.over, nb_shadow_at.over1, b.cnt_x, b.cnt_base, b.cnt);
					undrawn += !drawn;
					/* across: "+N"'s advance ends PROMPT_GAP (at the grid's scale) left of the ring's left edge */
					const int cnt_r = b.cnt_x + ui_text_width(&font, NB_SRC_STYLE, b.cnt);
					const int want_gap = (int)((long)PROMPT_GAP * gh / 1080);
					if (b.cue_x - cnt_r != want_gap && !gap_bad++ && !first[0])
						snprintf(first, sizeof first, "; %u wide, +%u: \"%s\" ends at %d, the ring at %d (%d px, want %d)",
						         W, waits[q], b.cnt, cnt_r, b.cue_x, b.cue_x - cnt_r, want_gap);
					/* down: the line's box centred on the ring (ui_baseline's top back from the baseline); doubled
					 * centres, at most 1 apart: floor_half of (NB_CUE - the line) is the one rounding (1080 lines) */
					const int asc = font.size[NB_SRC_STYLE]->ascent, desc = -font.size[NB_SRC_STYLE]->descent,
					          lh = (int)ui_styles[NB_SRC_STYLE].line;
					const int top = b.cnt_base - asc - ui_floor_half(lh - (asc + desc));
					const int dc = (2 * top + lh) - (2 * b.cue_y + b.cue_px);
					worst_c = abs(dc) > abs(worst_c) ? dc : worst_c;
					if (abs(dc) > 1 && !centre_bad++ && !first[0])
						snprintf(first, sizeof first, "; %u wide, +%u: \"%s\"'s line %d..%d, the ring %d..%d", W,
						         waits[q], b.cnt, top, top + lh, b.cue_y, b.cue_y + b.cue_px);
					/* the ring: the disc's quad in glass-strong, then the 1 px ring's in `line`, both the cue's box,
					 * then the house inside it */
					size_bad += (int)pp != b.cue_px;
					int at_disc = -1, at_ring = -1, at_house = -1;
					const int io = (b.cue_px - b.cue_ipx) / 2;
					for (unsigned i = nb_shadow_at.top1; i < o.top.n; i++) {
						const struct ui_quad *qq = &o.top.q[i];
						const bool box = qq->x == b.cue_x && qq->y == b.cue_y && qq->w == (int)pp && qq->h == (int)pp &&
						                 qq->v == py0;
						if (box && at_disc < 0 && qq->u == px0 + PROMPT_DISC * (pp + 1) && same_rgba(qq->rgba, strong))
							at_disc = (int)i;
						else if (box && at_disc >= 0 && at_ring < 0 && qq->u == px0 + PROMPT_BORDER * (pp + 1) &&
						         same_rgba(qq->rgba, line))
							at_ring = (int)i;
						else if (at_ring >= 0 && at_house < 0 && qq->x == b.cue_x + io && qq->y == b.cue_y + io &&
						         qq->w == b.cue_ipx && qq->h == b.cue_ipx)
							at_house = (int)i;
					}
					no_disc += at_disc < 0;
					no_ring += at_ring < 0;
					no_house += at_house < 0;
				}
	nb_show_cue = keep;
	snprintf(why, n, "%u layouts (\"+1\", \"+2\", \"+12\"), %u with \"+N\" or the cue not drawn, %u off the gap, %u off "
	         "the ring's centre (the widest %+d half-px), %u with the disc's size not the cue's, %u without the disc's "
	         "quad, %u without the ring's after it, %u without the house over them%s", runs, undrawn, gap_bad,
	         centre_bad, worst_c, size_bad, no_disc, no_ring, no_house, first);
	return runs && !undrawn && !gap_bad && !centre_bad && !size_bad && !no_disc && !no_ring && !no_house;
}

/* 10: a two-line message wrapped at a space, inside the card, the card a message line taller than one line's */
#define NB_TWO_LINES "Astro Bot copied to console storage"      /* the launcher's own copy end (copy_end_toast) */
static bool quads_inside(const struct ui_list *l, unsigned from, unsigned to, int x0, int y0, int x1, int y1)
{
	for (unsigned i = from; i < to && i < l->n; i++)
		if (l->q[i].x < x0 || l->q[i].y < y0 || l->q[i].x + l->q[i].w > x1 || l->q[i].y + l->q[i].h > y1)
			return false;
	return true;
}
static bool wrap_ok(char *why, size_t n)
{
	const struct notif e = mk(NOTIF_T_COPIES, "", "Downloads and Copies", NB_TWO_LINES),
	                   e1 = mk(NOTIF_T_COPIES, "", "Downloads and Copies", "Copied");
	const bool keep = nb_show_cue;
	unsigned runs = 0, two = 0, joined = 0, drawn = 0, inside = 0, taller = 0;
	char first[240] = "";
	static struct scr o;
	static struct ui_quad wq[1024];
	for (unsigned k = 0; k < 2; k++)
		for (unsigned c = 0; c < 2; c++) {
			const unsigned W = widths[k];
			static struct nb_box b, b1;
			nb_show_cue = c;
			nb_layout(&font, W, H, HUD_TOP_LEFT, &e, 0, true, t, 2, &b);
			nb_layout(&font, W, H, HUD_TOP_LEFT, &e1, 0, true, t, 2, &b1);
			lists(&o, W);
			nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
			runs++;
			two += b.l2n == 2;
			char all[2 * NB_LINE_MAX + 2];
			snprintf(all, sizeof all, "%s %s", b.l2[0], b.l2n > 1 ? b.l2[1] : "");
			const bool j = b.l2n == 2 && !strcmp(all, NB_TWO_LINES);
			joined += j;
			bool d = b.l2n == 2, in = b.l2n == 2;
			for (unsigned i = 0; i < b.l2n && i < 2; i++) {
				d = d && has_text_in(&o.L.over, nb_shadow_at.over1, NB_MSG_STYLE, b.l2_x, b.l2_base[i], b.l2[i]);
				struct ui_list lw = { wq, 0, 1024, false, 0, 0 };
				ui_text(&lw, &font, NB_MSG_STYLE, b.l2_x, b.l2_base[i], b.l2[i], (const float[4]){ 0, 0, 0, 0 });
				in = in && quads_inside(&lw, 0, lw.n, b.x0 + b.bd, b.y0 + b.bd, b.x1 - b.bd, b.y1 - b.bd);
			}
			drawn += d;
			inside += in;
			const int grow = (b.y1 - b.y0) - (b1.y1 - b1.y0), want = (int)((long)ui_styles[NB_MSG_STYLE].line * H / 1080);
			taller += b1.l2n == 1 && grow == want;
			if ((b.l2n != 2 || !j || !d || !in || grow != want) && !first[0])
				snprintf(first, sizeof first, "; %u wide, cue %s: %u lines \"%s\" / \"%s\", the card %d tall (one line's "
				         "%d, %d more, want %d)", W, c ? "on" : "off", b.l2n, b.l2[0], b.l2n > 1 ? b.l2[1] : "",
				         b.y1 - b.y0, b1.y1 - b1.y0, grow, want);
		}
	nb_show_cue = keep;
	snprintf(why, n, "\"%s\" in %u layouts: two lines in %u, split at a space with nothing lost in %u, drawn in %u, "
	         "inside the plate in %u, one line taller in %u%s", NB_TWO_LINES, runs, two, joined, drawn, inside, taller,
	         first);
	return two == runs && joined == runs && drawn == runs && inside == runs && taller == runs;
}

/* 11: a message of three lines and more: two lines, the second ending "...", each a word-wise part of the text */
#define NB_LONG "A Very Long Title Name: The Definitive Edition copied to console storage, then checked file by file"
static bool ellipsis_ok(char *why, size_t n)
{
	const struct notif e = mk(NOTIF_T_COPIES, "", "Downloads and Copies", NB_LONG);
	const bool keep = nb_show_cue;
	unsigned runs = 0, good = 0;
	char first[300] = "";
	static struct scr o;
	for (unsigned k = 0; k < 2; k++)
		for (unsigned c = 0; c < 2; c++) {
			const unsigned W = widths[k];
			static struct nb_box b;
			nb_show_cue = c;
			nb_layout(&font, W, H, HUD_TOP_LEFT, &e, 0, true, t, 2, &b);
			lists(&o, W);
			nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
			runs++;
			const int text_w = b.x1 - b.l2_x - (b.bd + (int)((long)NB_CARD_PAD_X * H / 1080)) -
			                   (c ? (int)((long)(NB_CUE + NB_CUE_GAP) * H / 1080) : 0);
			const size_t l0 = strlen(b.l2[0]), l1 = strlen(b.l2[1]);
			const bool dots = b.l2n == 2 && l1 > 3 && !strcmp(b.l2[1] + l1 - 3, "...");
			const bool word0 = b.l2n == 2 && !strncmp(NB_LONG, b.l2[0], l0) && NB_LONG[l0] == ' ';
			const bool part1 = dots && !strncmp(NB_LONG + l0 + 1, b.l2[1], l1 - 3);
			const bool fits = ui_text_width(&font, NB_MSG_STYLE, b.l2[1]) <= text_w &&
			                  ui_text_width(&font, NB_MSG_STYLE, b.l2[0]) <= text_w;
			const bool d = b.l2n == 2 &&
			               has_text_in(&o.L.over, nb_shadow_at.over1, NB_MSG_STYLE, b.l2_x, b.l2_base[1], b.l2[1]);
			const bool ok = dots && word0 && part1 && fits && d;
			good += ok;
			if (!ok && !first[0])
				snprintf(first, sizeof first, "; %u wide, cue %s: %u lines \"%s\" / \"%s\" (\"...\" %d, the first a "
				         "word-wise part %d, the second the text's next part %d, inside %d px %d, drawn %d)", W,
				         c ? "on" : "off", b.l2n, b.l2[0], b.l2[1], dots, word0, part1, text_w, fits, d);
		}
	nb_show_cue = keep;
	snprintf(why, n, "%u layouts, %u with two lines, the second ending \"...\"%s", runs, good, first);
	return good == runs;
}

/* 11, UTF-8: a message of multi-byte characters past two lines: no character split at the wrap or before "..." */
/* (its second line on: words of two-byte characters alone, so the cut before "..." falls after one, and the control's
 * byte drop splits it) */
#define NB_UTF8_W "\xc3\x80\xc3\x89\xc3\x88\xc3\x8a\xc3\x8b\xc3\x8e\xc3\x8f\xc3\x94\xc3\x99\xc3\x9b\xc3\x9c\xc3\x87"
#define NB_UTF8 "\xc3\x89" "dition sp\xc3\xa9" "ciale \xc2\xab\xc3\x89" "b\xc3\xa8" "ne\xc2\xbb copi\xc3\xa9" "e vers le " \
                "stockage " NB_UTF8_W " " NB_UTF8_W " " NB_UTF8_W " " NB_UTF8_W " " NB_UTF8_W     /* 185 bytes */
_Static_assert(sizeof NB_UTF8 <= NOTIF_TEXT_MAX, "the multi-byte message whole in a notification's text");
static bool utf8_whole(const char *s)       /* every character's bytes all there */
{
	const unsigned char *p = (const unsigned char *)s;
	while (*p) {
		const unsigned k = *p < 0x80 ? 0 : (*p & 0xe0) == 0xc0 ? 1 : (*p & 0xf0) == 0xe0 ? 2 : (*p & 0xf8) == 0xf0 ? 3 : 9;
		if (k == 9)
			return false;
		p++;
		for (unsigned i = 0; i < k; i++, p++)
			if ((*p & 0xc0) != 0x80)
				return false;
	}
	return true;
}
static bool utf8_wrap_ok(char *why, size_t n)
{
	const struct notif e = mk(NOTIF_T_COPIES, "", "Downloads and Copies", NB_UTF8);
	const bool keep = nb_show_cue;
	unsigned runs = 0, good = 0;
	char first[400] = "";
	static struct scr o;
	for (unsigned k = 0; k < 2; k++)
		for (unsigned c = 0; c < 2; c++) {
			const unsigned W = widths[k];
			static struct nb_box b;
			nb_show_cue = c;
			nb_layout(&font, W, H, HUD_TOP_LEFT, &e, 0, true, t, 2, &b);
			lists(&o, W);
			nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
			runs++;
			const size_t l0 = strlen(b.l2[0]), l1 = strlen(b.l2[1]);
			const bool dots = b.l2n == 2 && l1 > 3 && !strcmp(b.l2[1] + l1 - 3, "...");
			const bool whole = b.l2n == 2 && utf8_whole(b.l2[0]) && utf8_whole(b.l2[1]);
			const bool word0 = b.l2n == 2 && !strncmp(NB_UTF8, b.l2[0], l0) && NB_UTF8[l0] == ' ';
			const bool part1 = dots && word0 && !strncmp(NB_UTF8 + l0 + 1, b.l2[1], l1 - 3);
			const bool d = b.l2n == 2 &&
			               has_text_in(&o.L.over, nb_shadow_at.over1, NB_MSG_STYLE, b.l2_x, b.l2_base[1], b.l2[1]);
			const bool ok = dots && whole && word0 && part1 && d;
			good += ok;
			if (!ok && !first[0])
				snprintf(first, sizeof first, "; %u wide, cue %s: %u lines \"%s\" / \"%s\" (\"...\" %d, every "
				         "character whole %d, the first a word-wise part %d, the second the next part %d, drawn %d)", W,
				         c ? "on" : "off", b.l2n, b.l2[0], b.l2[1], dots, whole, word0, part1, d);
		}
	nb_show_cue = keep;
	snprintf(why, n, "%u layouts, %u with two lines of whole characters, split at a space, the second ending "
	         "\"...\"%s", runs, good, first);
	return good == runs;
}

/* 11, a word wider than a line (the author, 2026-12-22: broken after the last whole character that fits, the rest going
 * on on line 2, "..." only at line 2's end): an ASCII word and one of two-byte characters */
#define NB_LONG_WORD "Pneumonoultramicroscopicsilicovolcanoconiosis-Pneumonoultramicroscopicsilicovolcanoconiosis"
#define NB_LONG_REST "copied to console storage"
#define NB_LONG_UTF8 NB_UTF8_W NB_UTF8_W NB_UTF8_W NB_UTF8_W        /* 48 two-byte characters, no space */
#define NB_LONG_UTF8_REST "copi\xc3\xa9" "e vers le stockage"
_Static_assert(sizeof(NB_LONG_WORD " " NB_LONG_REST) <= NOTIF_TEXT_MAX, "the ASCII message whole in a notification");
_Static_assert(sizeof(NB_LONG_UTF8 " " NB_LONG_UTF8_REST) <= NOTIF_TEXT_MAX, "the multi-byte message whole");
/* --ref's long-word preview: a path, one word wider than a line, then the rest */
#define NB_LONG_PATH "/mnt/usb1/ariel/reports/PPSA00001-2026-12-22T10-15-42-gpu-fault-report.txt saved to USB drive 1"
static size_t utf8_len_at(const char *s)    /* the bytes of the character at s */
{
	const unsigned char c = (unsigned char)*s;
	return c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : 4;
}
static bool long_word_ok(char *why, size_t n)
{
	static const char *const msg[2] = { NB_LONG_WORD " " NB_LONG_REST, NB_LONG_UTF8 " " NB_LONG_UTF8_REST };
	static const size_t wlen[2] = { sizeof NB_LONG_WORD - 1, sizeof NB_LONG_UTF8 - 1 };
	const bool keep = nb_show_cue;
	unsigned runs = 0, good = 0;
	char first[600] = "";
	for (unsigned m = 0; m < 2; m++)
		for (unsigned k = 0; k < 2; k++)
			for (unsigned c = 0; c < 2; c++) {
				const unsigned W = widths[k];
				const struct notif e = mk(NOTIF_T_COPIES, "", "Downloads and Copies", msg[m]);
				static struct nb_box b;
				nb_show_cue = c;
				nb_layout(&font, W, H, HUD_TOP_LEFT, &e, 0, true, t, 2, &b);
				runs++;
				const int text_w = b.x1 - b.l2_x - (b.bd + (int)((long)NB_CARD_PAD_X * H / 1080)) -
				                   (c ? (int)((long)(NB_CUE + NB_CUE_GAP) * H / 1080) : 0);
				const char *s = msg[m];
				const size_t l0 = strlen(b.l2[0]), l1 = b.l2n == 2 ? strlen(b.l2[1]) : 0;
				/* line 1: a part of the word, no "...", every character whole, inside the width, and full: the
				 * word's next character would not fit */
				const bool no_dots = l0 < 3 || strcmp(b.l2[0] + l0 - 3, "...");
				const bool part = b.l2n == 2 && l0 > 0 && l0 < wlen[m] && !strncmp(s, b.l2[0], l0) &&
				                  ((unsigned char)s[l0] & 0xc0) != 0x80 && utf8_whole(b.l2[0]);
				char more[256] = "";
				if (part)
					snprintf(more, sizeof more, "%.*s", (int)(l0 + utf8_len_at(s + l0)), s);
				const bool full = part && ui_text_width(&font, NB_MSG_STYLE, b.l2[0]) <= text_w &&
				                  ui_text_width(&font, NB_MSG_STYLE, more) > text_w;
				/* line 2: the text from the next character on (less a closing "..." when it goes on), whole
				 * characters, inside the width */
				const bool dots = l1 > 3 && !strcmp(b.l2[1] + l1 - 3, "...") && strcmp(s + l0, b.l2[1]);
				const size_t r1 = dots ? l1 - 3 : l1;
				const bool next = part && r1 > 0 && !strncmp(s + l0, b.l2[1], r1) &&
				                  ((unsigned char)s[l0 + r1] & 0xc0) != 0x80 && utf8_whole(b.l2[1]) &&
				                  (dots || !s[l0 + r1]) && ui_text_width(&font, NB_MSG_STYLE, b.l2[1]) <= text_w;
				const bool ok = no_dots && part && full && next;
				good += ok;
				if (!ok && !first[0])
					snprintf(first, sizeof first, "; %s, %u wide, cue %s: %u lines \"%s\" / \"%s\" (no \"...\" on "
					         "line 1 %d, a whole part of the word %d, full to %d px %d, line 2 the next character "
					         "on %d)", m ? "multi-byte" : "ASCII", W, c ? "on" : "off", b.l2n, b.l2[0], b.l2[1],
					         no_dots, part, text_w, full, next);
			}
	nb_show_cue = keep;
	snprintf(why, n, "%u layouts, %u with the word broken after line 1's last fitting character, no \"...\" there, and "
	         "line 2 going on from the next%s", runs, good, first);
	return good == runs;
}

/* 11, nb_breaks_word: whether a wrapped line ends inside a word, which decides "..." joined with no space at line 2's
 * end. Lines as note_wrap makes them: the text's words joined by one space, a word wider than a line split. */
static bool breaks_word_ok(char *why, size_t n)
{
	static const struct { const char *s; const char *l[2]; unsigned last; bool mid; } c[] = {
		{ "abcdefghij klm", { "abcde", "fghij" }, 0, true },    /* the word goes on on line 2 */
		{ "abcdefghij klm", { "abcde", "fghij" }, 1, false },   /* line 2 ends at the word's end */
		{ "ab  cdefgh ij", { "ab cd", "efgh" }, 0, true },      /* two spaces in the text, one in the line */
		{ "ab  cdefgh ij", { "ab cd", "efgh" }, 1, false },
		{ "ab cd", { "ab", "cd" }, 0, false },                   /* a line ending at a space */
		{ "abc", { "abc", "" }, 0, false },                      /* the text's end */
	};
	const unsigned nc = sizeof c / sizeof c[0];
	unsigned good = 0;
	char first[300] = "";
	for (unsigned i = 0; i < nc; i++) {
		char ls[2][200];
		snprintf(ls[0], sizeof ls[0], "%s", c[i].l[0]);
		snprintf(ls[1], sizeof ls[1], "%s", c[i].l[1]);
		const bool got = nb_breaks_word(c[i].s, ls, c[i].last);
		good += got == c[i].mid;
		if (got != c[i].mid && !first[0])
			snprintf(first, sizeof first, "; \"%s\" line %u \"%s\": %s, expected %s", c[i].s, c[i].last + 1,
			         ls[c[i].last], got ? "inside a word" : "at a word's end", c[i].mid ? "inside" : "at the end");
	}
	snprintf(why, n, "%u cases, %u right (2 inside a word, 4 at a word's end, a space or the text's end)%s", nc, good,
	         first);
	return good == nc;
}

/* 11, an empty message: no message line, the source line drawn, the card a one-line message's 118 px */
static bool empty_msg_ok(char *why, size_t n)
{
	const struct notif e = mk(NOTIF_T_COPIES, "", "Downloads and Copies", "");
	unsigned runs = 0, good = 0;
	char first[240] = "";
	static struct scr o;
	for (unsigned k = 0; k < 2; k++) {
		const unsigned W = widths[k];
		static struct nb_box b;
		nb_layout(&font, W, H, HUD_TOP_LEFT, &e, 0, true, t, 2, &b);
		lists(&o, W);
		nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
		runs++;
		const bool ok = !b.l2n && b.y1 - b.y0 == 118 * H / 1080 && !o.L.over.overflow && !o.top.overflow &&
		                has_text(&o.L.over, nb_shadow_at.over1, b.l1_x, b.l1_base, b.l1);
		good += ok;
		if (!ok && !first[0])
			snprintf(first, sizeof first, "; %u wide: %u message lines, the card %d tall, overflow %d, the source "
			         "line \"%s\"", W, b.l2n, b.y1 - b.y0, o.L.over.overflow || o.top.overflow, b.l1);
	}
	snprintf(why, n, "%u layouts, %u with no message line, the source line drawn and the card 118 px tall%s", runs,
	         good, first);
	return good == runs;
}

/* 12: the icon by the source: a title's notification its own icon (the stand-in card, scaled from its Storage card), a
 * title without one (or one the library lacks) the empty square, the system's the type's icon */
static bool same_rgba(const float a[4], const float b[4])
{
	for (unsigned i = 0; i < 4; i++)
		if (fabsf(a[i] - b[i]) > 1e-6f)
			return false;
	return true;
}
struct nb_kinds { unsigned card, empty, glyph; };
static struct nb_kinds kinds_in(const struct scr *o, const struct nb_box *b)
{
	struct nb_kinds r = { 0, 0, 0 };
	float ink[4], line[4];
	ui_tok_rgba(ui_themes[UI_AURORA].ink, ink);
	ui_tok_rgba(ui_themes[UI_AURORA].line, line);
	const struct ui_list *ls[2] = { &o->L.over, &o->top };
	const unsigned from[2] = { nb_shadow_at.over1, nb_shadow_at.top1 };
	const int x0 = b->mark_x, y0 = b->mark_y, x1 = x0 + b->mark_px, y1 = y0 + b->mark_px;
	for (unsigned j = 0; j < 2; j++)
		for (unsigned i = from[j]; i < ls[j]->n; i++) {
			const struct ui_quad *q = &ls[j]->q[i];
			if (q->x < x0 || q->y < y0 || q->x + q->w > x1 || q->y + q->h > y1)
				continue;
			if (j && q->tw == geom.store && q->th == geom.store && q->w == b->mark_px && q->h == b->mark_px) {
				unsigned u, v;
				lib_card_xy(&geom, 0, LIB_CARD_STORE, &u, &v);
				r.card += q->u == u && q->v == v;
			} else if (same_rgba(q->rgba, line))
				r.empty++;
			else if (same_rgba(q->rgba, ink))
				r.glyph++;
		}
	return r;
}
static bool source_icons_ok(char *why, size_t n)
{
	static uint32_t pa[WMAX * H], pb[WMAX * H];
	static const struct { const char *what, *source, *title, *name; unsigned type; unsigned want; } cs[6] = {
		{ "Astro Bot's (its icon)", "PPSA00001", "", "Astro Bot", NOTIF_T_TITLE, 0 },
		{ "Sample's (no icon)", "PPSA00002", "", "Sample", NOTIF_T_TITLE, 1 },
		{ "a title the library lacks", "PPSA09999", "", "PPSA09999", NOTIF_T_TITLE, 1 },
		{ "a title the library lacks, with its own title line", "PPSA09998", "Checkpoint Studio", "Checkpoint Studio",
		  NOTIF_T_TITLE, 1 },
		/* its line the type's name: not drawn (13) */
		{ "the system's Downloads and Copies", "", "Downloads and Copies", "", NOTIF_T_COPIES, 2 },
		{ "the system's Downloads and Copies with its own title line", "", "USB drive 1", "USB drive 1", NOTIF_T_COPIES,
		  2 },
	};
	unsigned runs = 0, good = 0, min_ink = ~0u;
	char first[300] = "";
	static struct scr o;
	for (unsigned k = 0; k < 2; k++)
		for (unsigned i = 0; i < 6; i++) {
			const unsigned W = widths[k];
			const struct notif e = mk(cs[i].type, cs[i].source, cs[i].title, "Text");
			static struct nb_box b, b2;
			nb_layout(&font, W, H, HUD_TOP_LEFT, &e, 0, true, t, 2, &b);
			lists(&o, W);
			nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
			const struct nb_kinds r = kinds_in(&o, &b);
			runs++;
			bool ok = cs[i].want == 0 ? r.card == 1 && !r.empty && !r.glyph :
			          cs[i].want == 1 ? !r.card && r.empty && !r.glyph : !r.card && !r.empty && r.glyph;
			ok = ok && !strcmp(b.l1, cs[i].name);
			if (cs[i].want == 0) {       /* the icon's pixels drawn: against the same card with none */
				banner_only(W, HUD_TOP_LEFT, &e, 0, true, &b, pa);
				const unsigned keep = nb_ctl;
				nb_ctl |= NB_CTL_NO_MARK;
				banner_only(W, HUD_TOP_LEFT, &e, 0, true, &b2, pb);
				nb_ctl = keep;
				unsigned ink = 0;
				for (int y = b.mark_y; y < b.mark_y + b.mark_px; y++)
					for (int x = b.mark_x; x < b.mark_x + b.mark_px; x++)
						ink += px_diff(pa[(size_t)y * W + x], pb[(size_t)y * W + x]) >= NB_INK_D;
				min_ink = ink < min_ink ? ink : min_ink;
				ok = ok && ink >= (unsigned)(b.mark_px * b.mark_px / 2);
			}
			good += ok;
			if (!ok && !first[0])
				snprintf(first, sizeof first, "; %u wide, %s: card %u, empty square %u, glyph %u, source line \"%s\"",
				         W, cs[i].what, r.card, r.empty, r.glyph, b.l1);
		}
	snprintf(why, n, "%u layouts (a title's with its icon, without one, one the library lacks with no title line and "
	         "with one, the system's with its type's name and with its own line), %u with the icon of their source and its name first; the title icon's pixels at fewest %u of the column's%s",
	         runs, good, min_ink == ~0u ? 0 : min_ink, first);
	return good == runs;
}

/* 13: a system post's line that only repeats its type's name is not drawn (the author, 2026-12-23: "the body looks
 * cluttered"): for each of the seven types, as launcher.c notif_show posts it (source "", the title line the type's
 * name), Show Preview on, both widths: no source line in the box, no Label run of the type's name at the source line's
 * pen, the message's first line on the text's top, the card one message line's 82 px; kept: a system post with its own
 * title line, a title's post (its name), Show Preview off (the type's name over "System"). */
static const unsigned all_types[7] = { NOTIF_T_SYSTEM, NOTIF_T_COPIES, NOTIF_T_STORAGE, NOTIF_T_REPORTS,
                                       NOTIF_T_SETTINGS, NOTIF_T_TITLE, NOTIF_T_TROPHIES };
static bool repeat_ok(char *why, size_t n)
{
	unsigned runs = 0, drawn = 0, tall = 0, low = 0, lost = 0;
	char first[300] = "";
	static struct scr o;
	const int pen_base = ui_baseline(&font, NB_SRC_STYLE, PS_EDGE_W + NB_CARD_PAD_Y),
	          top_base = ui_baseline(&font, NB_MSG_STYLE, PS_EDGE_W + NB_CARD_PAD_Y),
	          one = 2 * PS_EDGE_W + 2 * NB_CARD_PAD_Y + (int)ui_styles[NB_MSG_STYLE].line;
	for (unsigned k = 0; k < 2; k++) {
		const unsigned W = widths[k];
		for (unsigned i = 0; i < 7; i++) {
			const char *name = notif_type_name(all_types[i]);
			const struct notif e = mk(all_types[i], "", name, "3 titles on USB drive 1");
			static struct nb_box b;
			nb_layout(&font, W, H, HUD_TOP_LEFT, &e, 0, true, t, 2, &b);
			lists(&o, W);
			nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
			runs++;
			const bool d = b.l1[0] || has_text(&o.L.over, nb_shadow_at.over1, b.l1_x, b.y0 + pen_base, name);
			const bool t1 = b.y1 - b.y0 != one * H / 1080;
			const bool l1 = b.l2n != 1 || b.l2_base[0] != b.y0 + top_base;
			drawn += d;
			tall += t1;
			low += l1;
			if ((d || t1 || l1) && !first[0])
				snprintf(first, sizeof first, "; %u wide, %s: the source line \"%s\", the card %d tall, the message at "
				         "%d (the text's top %d)", W, name, b.l1, b.y1 - b.y0, b.l2_base[0] - b.y0, top_base);
		}
		/* kept: the system's own line, a title's name, Show Preview off */
		static const struct { const char *source, *title, *want; unsigned type; bool prev; } kp[3] = {
			{ "", "USB drive 1", "USB drive 1", NOTIF_T_STORAGE, true },
			{ "PPSA00001", "", "Astro Bot", NOTIF_T_TITLE, true },
			{ "", "Storage", "Storage", NOTIF_T_STORAGE, false },
		};
		for (unsigned i = 0; i < 3; i++) {
			const struct notif e = mk(kp[i].type, kp[i].source, kp[i].title, "3 titles on USB drive 1");
			static struct nb_box b;
			nb_layout(&font, W, H, HUD_TOP_LEFT, &e, 0, kp[i].prev, t, 2, &b);
			lists(&o, W);
			nb_scene(&o.L, &o.top, &font, &geom, W, H, &b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
			const bool ok = !strcmp(b.l1, kp[i].want) && has_text(&o.L.over, nb_shadow_at.over1, b.l1_x, b.l1_base, b.l1);
			lost += !ok;
			if (!ok && !first[0])
				snprintf(first, sizeof first, "; %u wide: \"%s\" wanted kept, the source line \"%s\"", W, kp[i].want,
				         b.l1);
		}
	}
	snprintf(why, n, "%u system posts whose line is the type's name: the line drawn in %u, the card not %d px in %u, the "
	         "message not on the text's top in %u; 6 kept (own line, a title's name, Show Preview off): lost %u%s", runs,
	         drawn, one, tall, low, lost, first);
	return !drawn && !tall && !low && !lost;
}

/* ---- PNG previews ---- */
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
static void preview(const char *dir, const char *name, unsigned W, const uint32_t *px)
{
	uint8_t *raw = malloc((size_t)H * (W * 3 + 1));
	if (!raw)
		return;
	for (unsigned y = 0; y < H; y++) {
		uint8_t *r = raw + (size_t)y * (W * 3 + 1);
		r[0] = 0;
		for (unsigned x = 0; x < W; x++) {
			const uint32_t p = px[(size_t)y * W + x];
			r[1 + x * 3] = (uint8_t)(p >> 16);
			r[2 + x * 3] = (uint8_t)(p >> 8);
			r[3 + x * 3] = (uint8_t)p;
		}
	}
	char path[512];
	snprintf(path, sizeof path, "%s/%s-%u.png", dir, name, W);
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
		if (z) {
			compress2(z, &zn, raw, (uLong)H * (W * 3 + 1), 6);
			png_chunk(f, "IDAT", z, (uint32_t)zn);
		}
		png_chunk(f, "IEND", NULL, 0);
		free(z);
		fclose(f);
		printf("        %s\n", path);
	} else
		printf("[warn] %s: cannot write\n", path);
	free(raw);
}

static struct state screen_state(unsigned sec)
{
	struct state s = { .marked = -1, .open = -1, .sec = sec, .zone = ZONE_CONTENT, .pad = true,
	                   .set = &NS, .move_e = 1.0f };
	snprintf(s.clock, sizeof s.clock, "21:40");
	return s;
}

/* A screen (with the banner over it when banner is set, and the HUD's stand-in plate when hud_on) into px */
static void render(unsigned W, unsigned sec, bool banner, unsigned corner, bool hud_on, const struct notif *e,
                   unsigned waiting, bool prev, struct nb_box *b, uint32_t *px)
{
	static struct scr o;
	lists(&o, W);
	const struct state s = screen_state(sec);
	scene_boot(&o.L, &o.top, &font, &geom, W, H, t, 2, &s, &ui_themes[UI_AURORA]);
	if (hud_on) {               /* the HUD's place (its largest rectangle), a stand-in plate: deep-trench at .80 */
		int r[4];
		if (nb_hud_rect(corner, W, H, r)) {
			const float plate[4] = { 2 / 255.0f, 10 / 255.0f, 16 / 255.0f, 0.80f };
			float dim[4];
			ui_tok_rgba(ui_themes[UI_AURORA].dim, dim);
			nb_nine(&o.top, &o.L.over, &font, &geom, PS_SROW, 0, r[0], r[1], r[2] - r[0], r[3] - r[1], plate);
			ui_text(&o.L.over, &font, UI_LABEL, r[0] + 28, r[1] + 48, "HUD (stand-in: its largest rectangle)", dim);
		}
	}
	nb_layout(&font, W, H, corner, e, waiting, prev, t, 2, b);
	if (banner)
		nb_scene(&o.L, &o.top, &font, &geom, W, H, b, 2048u, 0, 0, &ui_themes[UI_AURORA]);
	raster(&o, px);
}
static void shot_px(unsigned W, unsigned sec, bool banner, unsigned corner, const struct notif *e, struct nb_box *b,
                    uint32_t *px)
{
	render(W, sec, banner, corner, false, e, 0, true, b, px);
}
static void shot(const char *dir, const char *name, unsigned W, unsigned sec, unsigned corner, bool hud_on,
                 const struct notif *e, unsigned waiting, bool prev, uint32_t *px)
{
	static struct nb_box b;
	render(W, sec, true, corner, hud_on, e, waiting, prev, &b, px);
	preview(dir, name, W, px);
}

/* 15: a post's own mark (notify.h notif_mark), both widths: a failure's warning triangle, whatever its source, unlike the arrow of its type; an
 * installed game's picture, and the arrow while the library has no picture of it or no such title. */
static bool own_marks_ok(char *why, size_t n)
{
	static const struct { const char *what, *source; unsigned mark, want; } cs[] = {
		{ "a failure", "", NOTIF_M_WARN, NB_MARK_WARN }, { "a title's failure", "PPSA00001", NOTIF_M_WARN, NB_MARK_WARN },
		{ "installed", "PPSA00001", NOTIF_M_ICON, NB_MARK_CARD }, { "installed, no picture", "PPSA00002", NOTIF_M_ICON, NB_MARK_DOWNLOAD },
		{ "installed, not in the library yet", "PPSA09999", NOTIF_M_ICON, NB_MARK_DOWNLOAD } };
	static uint32_t pa[WMAX * H], pb[WMAX * H];
	unsigned good = 0, runs = 0, ink = 0;
	char first[200] = "";
	for (unsigned k = 0; k < 2; k++)
		for (unsigned i = 0; i < sizeof cs / sizeof cs[0]; i++) {
			struct notif e = mk(NOTIF_T_COPIES, cs[i].source, "Amber Coast", "Text");
			static struct nb_box b, b2;
			e.mark = (uint8_t)cs[i].mark;
			nb_layout(&font, widths[k], H, HUD_TOP_LEFT, &e, 0, true, t, 2, &b);
			runs++;
			const bool ok = b.mark == cs[i].want && (cs[i].want != NB_MARK_CARD || b.tile >= 0) && (cs[i].source[0] || !strcmp(b.l1, "Amber Coast"));
			good += ok;
			if (!ok && !first[0])
				snprintf(first, sizeof first, "; %s: mark %u, tile %d, \"%s\"", cs[i].what, b.mark, b.tile, b.l1);
			if (!i) {       /* the triangle against the arrow, in the column */
				banner_only(widths[k], HUD_TOP_LEFT, &e, 0, true, &b, pa);
				e.mark = NOTIF_M_TYPE;
				banner_only(widths[k], HUD_TOP_LEFT, &e, 0, true, &b2, pb);
				unsigned d = 0;
				for (int y = b.mark_y; y < b.mark_y + b.mark_px; y++)
					for (int x = b.mark_x; x < b.mark_x + b.mark_px; x++)
						d += px_diff(pa[(size_t)y * widths[k] + x], pb[(size_t)y * widths[k] + x]) >= NB_INK_D;
				ink = !k || d < ink ? d : ink;
			}
		}
	snprintf(why, n, "%u of %u layouts right%s; the triangle and the arrow differ in %u pixels at fewest", good, runs, first, ink);
	return good == runs && ink >= NB_DIFF_MIN;
}

int main(int argc, char **argv)
{
	size_t al = 0, rl = 0;
	void *afn = read_all("shell/font/ui.afn", &al), *raw = read_all("shell/font/ui.r8", &rl);
	char err[256];
	if (!afn || !raw || ui_font_parse(&font, afn, al, err, sizeof err)) {
		fprintf(stderr, "[error] shell/font/ui.afn or ui.r8 (run from the repository root, after make)\n");
		return 1;
	}
	font.atlas = raw;
	geom = lib_geom_for(H);
	/* Astro Bot's icon: a stand-in (no title's icon0 in the repository), every card a gradient of its own colour, as
	 * copy_store_test's; Sample has none */
	static struct lib_title lt[1];
	{
		const unsigned side[LIB_NCARDS] = { geom.small, geom.large, geom.grid, geom.lift, geom.page, geom.store };
		uint8_t **dst[LIB_NCARDS] = { &lt[0].cover, &lt[0].large, &lt[0].grid, &lt[0].lift, &lt[0].page, &lt[0].store };
		for (unsigned c = 0; c < LIB_NCARDS; c++) {
			*dst[c] = malloc((size_t)side[c] * side[c] * 4);
			if (!*dst[c])
				return 1;
			for (unsigned y = 0; y < side[c]; y++)
				for (unsigned x = 0; x < side[c]; x++) {
					uint8_t *q = *dst[c] + ((size_t)y * side[c] + x) * 4;
					q[0] = (uint8_t)(200 * (side[c] + x) / (2 * side[c]));
					q[1] = (uint8_t)(60 * (side[c] + y) / (2 * side[c]));
					q[2] = 40;
					q[3] = 255;
				}
		}
		lib_cover_finish(&lt[0], &geom);
	}
	struct lib_atlas at;
	if (lib_atlas_build(&at, &geom, lt, 1))
		return 1;
	img = (struct ui_image){ at.rgba, at.w, at.h };
	memset(t, 0, sizeof t);
	static const char *const names[2] = { "Astro Bot", "Sample" };
	for (unsigned i = 0; i < 2; i++) {
		snprintf(t[i].name, sizeof t[i].name, "%s", names[i]);
		snprintf(t[i].dir, sizeof t[i].dir, "/user/app/PPSA0000%u", i + 1);
		snprintf(t[i].facts, sizeof t[i].facts, "PPSA0000%u   \xc2\xb7   Ready", i + 1);
		snprintf(t[i].id, sizeof t[i].id, "PPSA0000%u", i + 1);
		t[i].game = true;
		t[i].tile = i ? -1 : (int)LIB_TILE_COVER;       /* Astro Bot the stand-in icon, Sample none */
		t[i].size_state = SIZE_DONE;
	}
	struct sys_facts NF;
	memset(&NF, 0, sizeof NF);
	settings_build(&NF, &NS);

	char what[1200], why[1000];
	bool ok = place_ok(why, sizeof why);
	snprintf(what, sizeof what, "1. the place, the card and its shadow clear of the HUD at every corner: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_HUD_BLIND;
	control(!place_ok(why, sizeof why), "hud-blind (1 with the default place whatever the HUD's corner)", why);
	nb_ctl = 0;

	ok = lines_ok(why, sizeof why);
	snprintf(what, sizeof what, "2. the lines inside the plate at 1920 and 2560: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_NO_CUT;
	control(!lines_ok(why, sizeof why), "no-cut (2 with the lines not cut)", why);
	nb_ctl = 0;

	ok = preview_ok(why, sizeof why);
	snprintf(what, sizeof what, "3. Show Preview off hides the text: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_PREVIEW_LEAK;
	control(!preview_ok(why, sizeof why), "preview-leak (3 with the text shown)", why);
	nb_ctl = 0;

	ok = motion_ok(why, sizeof why);
	snprintf(what, sizeof what, "4. the motion, none with reduced motion: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_MOTION_ALWAYS;
	control(!motion_ok(why, sizeof why), "motion-always (4 with reduced motion ignored)", why);
	nb_ctl = NB_CTL_NO_SLIDE;
	control(!motion_ok(why, sizeof why), "no-slide (4 with the slide-in left out)", why);
	nb_ctl = 0;

	ok = marks_ok(why, sizeof why);
	snprintf(what, sizeof what, "5. each type's icon drawn, all seven distinct: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_NO_MARK;
	control(!marks_ok(why, sizeof why), "no-mark (5 with no icon drawn)", why);
	nb_ctl = NB_CTL_ONE_MARK;
	control(!marks_ok(why, sizeof why), "one-mark (5 with the info mark for every type, as the draft drew all but Storage)",
	        why);
	nb_ctl = 0;

	ok = shadow_ok(why, sizeof why);
	snprintf(what, sizeof what, "6. the shadow under the card: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_NO_SHADOW;
	control(!shadow_ok(why, sizeof why), "no-shadow (6 with no shadow)", why);
	nb_ctl = 0;

	ok = reach_ok(why, sizeof why);
	snprintf(what, sizeof what, "7. the shadow inside its box, none of the banner inside the HUD's rectangle: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_HUD_BLIND;
	control(!reach_ok(why, sizeof why), "hud-blind (7 with the card at the top right whatever the corner)", why);
	nb_ctl = 0;

	ok = cue_ok(why, sizeof why);
	snprintf(what, sizeof what, "8. the Home cue inside the card, never over the text, nothing there when off: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_CUE_OVER_TEXT;
	control(!cue_ok(why, sizeof why), "cue-over-text (8 with the lines not shortened for the cue)", why);
	nb_ctl = NB_CTL_CUE_OUT;
	control(!cue_ok(why, sizeof why), "cue-out (8 with the cue past the card's right edge)", why);
	nb_ctl = NB_CTL_CUE_ALWAYS;
	control(!cue_ok(why, sizeof why), "cue-always (8 with the cue drawn when nb_show_cue is off)", why);
	nb_ctl = 0;

	ok = count_ok(why, sizeof why);
	snprintf(what, sizeof what, "9. \"+N\" apart from every line (the title and the message's): %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_COUNT_OVER_TITLE;
	control(!count_ok(why, sizeof why), "count-over-title (9 with the title cut to the whole text width)", why);
	nb_ctl = 0;

	ok = wrap_ok(why, sizeof why);
	snprintf(what, sizeof what, "10. a two-line message wrapped at a space, inside the card: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_NO_GROW;
	control(!wrap_ok(why, sizeof why), "no-grow (10 with the card one message line tall)", why);
	nb_ctl = NB_CTL_WRAP_ANY;
	control(!wrap_ok(why, sizeof why), "wrap-any (10 with the message broken where a line fills)", why);
	nb_ctl = 0;

	ok = ellipsis_ok(why, sizeof why);
	snprintf(what, sizeof what, "11. a longer message on two lines, \"...\" at the second's end: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_NO_ELLIPSIS;
	control(!ellipsis_ok(why, sizeof why), "no-ellipsis (11 with the rest dropped, no \"...\")", why);
	nb_ctl = 0;

	ok = utf8_wrap_ok(why, sizeof why);
	snprintf(what, sizeof what, "11. a multi-byte message, no character split at the wrap or before \"...\": %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_ELLIPSIS_BYTE;
	control(!utf8_wrap_ok(why, sizeof why), "ellipsis-byte (11 with the \"...\" cut one byte inside a character)", why);
	nb_ctl = NB_CTL_WRAP_ANY;
	control(!utf8_wrap_ok(why, sizeof why), "wrap-any (11 with the multi-byte message broken inside a word)", why);
	nb_ctl = 0;

	ok = long_word_ok(why, sizeof why);
	snprintf(what, sizeof what, "11. a word wider than a line: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_WORD_ELLIPSIS;
	control(!long_word_ok(why, sizeof why), "word-ellipsis (11 with the long word cut with \"...\" on line 1, the old "
	        "cut)", why);
	nb_ctl = 0;

	ok = breaks_word_ok(why, sizeof why);
	snprintf(what, sizeof what, "11. a line ending inside a word (nb_breaks_word, \"...\" joined with no space): %s",
	         why);
	expect(ok, what);
	nb_ctl = NB_CTL_SPLIT_BLIND;
	control(!breaks_word_ok(why, sizeof why), "split-blind (11 with nb_breaks_word always false)", why);
	nb_ctl = 0;

	ok = empty_msg_ok(why, sizeof why);
	snprintf(what, sizeof what, "11. an empty message: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_ROWS_BY_LINES;
	control(!empty_msg_ok(why, sizeof why), "rows-by-lines (11 with the card sized by the message's lines)", why);
	nb_ctl = 0;

	ok = source_icons_ok(why, sizeof why);
	snprintf(what, sizeof what, "12. the icon of the source: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_SOURCE_BLIND;
	control(!source_icons_ok(why, sizeof why), "source-blind (12 with the type's icon for every notification)", why);
	nb_ctl = NB_CTL_CARD_ALWAYS;
	control(!source_icons_ok(why, sizeof why), "card-always (12 with the source's card for the system's too)", why);
	nb_ctl = NB_CTL_TITLE_BLIND;
	control(!source_icons_ok(why, sizeof why), "title-blind (12 with the source line skipping the post's title line)",
	        why);
	nb_ctl = 0;

	ok = repeat_ok(why, sizeof why);
	snprintf(what, sizeof what, "13. no source line that only repeats the type's name: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_SOURCE_REPEAT;
	control(!repeat_ok(why, sizeof why), "source-repeat (13 with the line drawn when it is the type's name)", why);
	nb_ctl = 0;
	ok = cluster_ok(NB_CL_OK, why, sizeof why);
	snprintf(what, sizeof what, "14. \"+N\" and the Home cue one cluster, the cue the hint row's ring: %s", why);
	expect(ok, what);
	control(!cluster_ok(NB_CL_GAP, why, sizeof why), "cluster-gap (14 with \"+N\" 1 px further from the ring)", why);
	control(!cluster_ok(NB_CL_OFF_CENTRE, why, sizeof why), "cluster-off-centre (14 with \"+N\" 2 px below the ring's "
	        "centre)", why);
	control(!cluster_ok(NB_CL_BARE_HOUSE, why, sizeof why), "bare-house (14 with the house drawn alone, no disc nor "
	        "ring)", why);

	ok = own_marks_ok(why, sizeof why);
	snprintf(what, sizeof what, "15. a post's own mark, a failure's or an installed game's: %s", why);
	expect(ok, what);
	nb_ctl = NB_CTL_WARN_BLIND;
	control(!own_marks_ok(why, sizeof why), "warn-blind (15 with a failure under its type's icon)", why);
	nb_ctl = NB_CTL_ICON_EMPTY;
	control(!own_marks_ok(why, sizeof why), "icon-empty (15 with the empty square until the library has the game)", why);
	nb_ctl = 0;

	expect(seen == controls, "every control seen");

	if (argc == 3 && !strcmp(argv[1], "--wired")) {
		printf("== the wired previews\n");
		uint32_t *px = malloc((size_t)WMAX * H * 4);
		if (!px)
			return 1;
		static const char *const lines[3] = { "Astro Bot copied to console storage", "3 titles on USB drive 1",
		                                      "The HUD size was not saved" };
		static const unsigned types[3] = { NOTIF_T_COPIES, NOTIF_T_STORAGE, NOTIF_T_SETTINGS };
		for (unsigned k = 0; k < 2; k++) {
			const unsigned W = widths[k];
			for (unsigned m = 0; m < 2; m++) {
				static struct notif_store st;
				static struct nb_box b;
				static struct scr o;
				notif_init(&st, NOTIF_DISPLAY_MS);
				for (unsigned i = 0; i < (m ? 3u : 1u); i++)
					notif_post(&st, types[i], NOTIF_RESULT, 0, NULL, notif_type_name(types[i]), lines[i],
					           5000000000ull + i * 100000000ull);
				struct state s = screen_state(SEC_HOME);
				s.nb = nb_layout_system(&font, W, H, &st, t, 2, &b) ? &b : NULL;
				s.nb_a = 2048u;
				lists(&o, W);
				scene_boot(&o.L, &o.top, &font, &geom, W, H, t, 2, &s, &ui_themes[UI_AURORA]);
				raster(&o, px);
				preview(argv[2], m ? "wired-home-more" : "wired-home-one", W, px);
			}
		}
		free(px);
	}
	if (argc == 3 && !strcmp(argv[1], "--ref")) {
		printf("== the previews after the console's capture (the launcher's path, the Home cue off)\n");
		uint32_t *px = malloc((size_t)WMAX * H * 4);
		if (!px)
			return 1;
		static const struct { const char *name; unsigned type; const char *source, *text; unsigned more; } rf[5] = {
			{ "ref-system-one", NOTIF_T_STORAGE, "", "3 titles on USB drive 1", 0 },
			{ "ref-system-two", NOTIF_T_COPIES, "", NB_TWO_LINES, 0 },
			{ "ref-title", NOTIF_T_TITLE, "PPSA00001", "A stand-in message the title posted, long enough for two lines",
			  0 },
			{ "ref-more", NOTIF_T_COPIES, "", NB_TWO_LINES, 2 },
			{ "long-word", NOTIF_T_REPORTS, "", NB_LONG_PATH, 0 },
		};
		for (unsigned k = 0; k < 2; k++) {
			const unsigned W = widths[k];
			for (unsigned m = 0; m < 5; m++) {
				static struct notif_store st;
				static struct nb_box b;
				static struct scr o;
				notif_init(&st, NOTIF_DISPLAY_MS);
				notif_post(&st, rf[m].type, NOTIF_RESULT, 0, rf[m].source[0] ? rf[m].source : NULL,
				           rf[m].source[0] ? "" : notif_type_name(rf[m].type), rf[m].text, 5000000000ull);
				for (unsigned i = 0; i < rf[m].more; i++)
					notif_post(&st, NOTIF_T_STORAGE, NOTIF_RESULT, 0, NULL, notif_type_name(NOTIF_T_STORAGE),
					           "3 titles on USB drive 1", 5100000000ull + i * 100000000ull);
				struct state s = screen_state(SEC_HOME);
				s.nb = nb_layout_system(&font, W, H, &st, t, 2, &b) ? &b : NULL;
				s.nb_a = 2048u;
				lists(&o, W);
				scene_boot(&o.L, &o.top, &font, &geom, W, H, t, 2, &s, &ui_themes[UI_AURORA]);
				raster(&o, px);
				printf("        %s at %u: the card (%d, %d)-(%d, %d), %u message lines, \"%s\"%s%s\n", rf[m].name, W,
				       b.x0, b.y0, b.x1, b.y1, b.l2n, b.l1, b.cnt[0] ? " " : "", b.cnt);
				preview(argv[2], rf[m].name, W, px);
			}
		}
		free(px);
	}
	if (argc == 3 && !strcmp(argv[1], "--png")) {
		printf("== the previews\n");
		nb_show_cue = true;     /* as step 5 will draw it */
		uint32_t *px = malloc((size_t)WMAX * H * 4);
		if (!px)
			return 1;
		static const struct { const char *name; unsigned sec, type; const char *text; } sc[3] = {
			{ "home", SEC_HOME, NOTIF_T_COPIES, "Astro Bot copied to console storage" },
			{ "library", SEC_LIBRARY, NOTIF_T_STORAGE, "3 titles on USB drive 1" },
			{ "settings", SEC_SETTINGS, NOTIF_T_SETTINGS, "The HUD size was not saved" },
		};
		/* each type's icon: a stand-in line of text each (the posters' own words are later steps) */
		static const struct { const char *name; unsigned type; const char *source, *title, *text; } ic[7] = {
			{ "storage", NOTIF_T_STORAGE, "", "Storage", "3 titles on USB drive 1" },
			{ "copies", NOTIF_T_COPIES, "", "Downloads and Copies", "Astro Bot copied to console storage" },
			{ "reports", NOTIF_T_REPORTS, "", "Reports", "Error report saved to USB drive 1" },
			{ "settings", NOTIF_T_SETTINGS, "", "Settings", "The HUD size was not saved" },
			{ "system", NOTIF_T_SYSTEM, "", "System", "The controller was disconnected" },
			{ "title", NOTIF_T_TITLE, "PPSA00001", "Astro Bot", "Checkpoint reached" },
			{ "trophies", NOTIF_T_TROPHIES, "", "Trophies", "Stand-in trophy earned" },
		};
		for (unsigned k = 0; k < 2; k++) {
			const unsigned W = widths[k];
			char name[96];
			for (unsigned i = 0; i < 3; i++) {
				const struct notif e = mk(sc[i].type, "", notif_type_name(sc[i].type), sc[i].text);
				for (unsigned q = 0; q < 3; q++) {
					snprintf(name, sizeof name, "card-%s-q%u", sc[i].name, q + 1);
					shot(argv[2], name, W, sc[i].sec, HUD_TOP_LEFT, false, &e, q, true, px);
				}
			}
			const struct notif e = mk(sc[0].type, "", notif_type_name(sc[0].type), sc[0].text);
			shot(argv[2], "card-home-nopreview", W, SEC_HOME, HUD_TOP_LEFT, false, &e, 0, false, px);
			for (unsigned c = 0; c < HUD_NCORNERS; c++) {
				snprintf(name, sizeof name, "card-home-hud-%s", corner_names[c]);
				shot(argv[2], name, W, SEC_HOME, c, true, &e, 0, true, px);
			}
			for (unsigned i = 0; i < 7; i++) {
				const struct notif ei = mk(ic[i].type, ic[i].source, ic[i].title, ic[i].text);
				snprintf(name, sizeof name, "card-icon-%s", ic[i].name);
				shot(argv[2], name, W, SEC_HOME, HUD_TOP_LEFT, false, &ei, 0, true, px);
			}
		}
		free(px);
	}
	printf("notif_draw_test: %d checks, %d failed, %d of %d controls seen\n", checks, fails, seen, controls);
	return fails != 0;
}
