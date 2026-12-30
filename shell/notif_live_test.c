/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the notification banner over a running title (sdk/PROPOSAL-notifications.md step 4, option 5A), CPU
 * only: the loop's side (launcher/notif_live.h nb_title_turn, the store's quiet types: notify.h notif_quiet,
 * notif_set.h nset_title_quiet) and the HUD thread's (launcher/hud_live.h, the banner drawn on the CPU by
 * launcher/notif_draw8.h into the overlay's layer), one turn at a time on a stand-in shown buffer, as hud_test drives
 * the thread. Run from shell/ (the fonts):
 *
 *   ./notif_live_test [--png DIR]      (make -C shell check)
 *
 * Every check is a predicate; each control feeds its defect into the same predicate, which must fail.
 *   1. over a title: a pop-up posted while a title is on the screen is drawn by the HUD thread in its layer: the
 *      whole 1920 x 1080 screen, at rest, is the banner drawn alone (nb8_render, nb8_blit at full alpha) with the
 *      HUD's rectangle the HUD composed under it, nothing written past the screen's width, the card's middle opaque
 *      (control, the test's own: the loop of step 2, nothing handed over a title)
 *   2. the per-type gate: Storage set Not during games, a Storage post while the title is up is kept, unseen, never
 *      popped up nor drawn; a Downloads and Copies post then pops up and is drawn, and is seen at its end (control:
 *      NOTIF_CTL_QUIET_BLIND, the type's switch ignored)
 *   3. Allow Pop-Up off: a post over the title is kept, unseen, never drawn (control: NOTIF_CTL_POPUP_ALWAYS)
 *   4. the banner and the HUD never meet: the box nb_title_turn lays out, its shadow included, apart from the HUD's
 *      whole rectangle (hud_box, its largest size) for each of the four corners at 1024 x 600, 1280 x 720, 1366 x 768,
 *      1920 x 1080, 2560 x 1080, 2560 x 1440, 3440 x 1440 and 3840 x 2160; and, drawn by the thread for each corner and
 *      each size (Large, Medium, Small) at level 3 on 1920 x 1080, 2560 x 1080 and 1280 x 720, the HUD's rectangle on
 *      the screen is the HUD alone (the thread's own drawing, bit for bit) and the banner is on the screen; the same
 *      drawings with the HUD off: the banner at the HUD's corner's place all the same (apart from its rectangle, the
 *      same box as at level 3: no jump when the HUD is turned on; the rectangle on the screen transparent) (controls: NB_CTL_HUD_BLIND, the default place
 *      whatever the HUD's corner; NB_CTL_HUD_OFF_NONE, the default place when the HUD is off)
 *   5. the order with the Home menu: the menu opened over the banner draws over it (the whole screen: the banner, then
 *      the menu, the HUD composed under both); closed, the banner alone again (control: HUD_LIVE_CTL_NB_OVER_MENU)
 *   6. the order with a title's dialog: the keyboard moved under the banner's place: the banner over it, the HUD
 *      hidden under the keyboard (the whole screen) (control: HUD_LIVE_CTL_NB_UNDER_DLG)
 *   7. a pop-up crossing the title's start (posted on the launcher's screens 1 s before): over the title it is drawn
 *      at the thread's first turn whole and in place (no second slide-in), and taken away by the thread itself at its
 *      own end (post + Display Time) with no hand-over from the loop; then seen, and drawn (hud_live_nb_drawn its id)
 *      (controls: the test's own, the loop handing it as a new pop-up from the title's start; HUD_LIVE_CTL_NB_STAYS,
 *      the banner left at its end)
 *   8. `seen` is honest: the pop-up up at the title's start whose type is Not during games ends then, unseen, still
 *      kept, never drawn (control: NOTIF_CTL_QUIET_KEEPS, step 2's gap: it runs out over the title and is called
 *      seen); with no layer for the banner (no HUD thread) every type is quiet: it ends unseen, kept (control, the
 *      test's own: step 2's loop, no quiet types, seen with nothing drawn)
 *   9. the pace and the place of the writes: through the slide-in a drawing once per vblank period (12 to 15 in its
 *      200 ms and the 50 ms after it, the last one whole), none in the next second at rest; each banner-only turn writes nothing outside the rectangle around its old and new places
 *      and outside the HUD's (a mark left there stays) (controls: HUD_LIVE_CTL_NB_EVERY, a drawing at every turn;
 *      HUD_LIVE_CTL_NB_WHOLE, the whole screen written)
 *  10. the HUD thread never waits: the hand-overs' mutex held by the loop (the test), the turn returns at once, counts
 *      it busy and draws the banner handed before at the next turn (control: HUD_LIVE_CTL_MU_LOCK, the turn waits:
 *      seen still waiting after 300 ms, then released)
 *  11. the icon by the source: a title's post (Astro Bot, PPSA00001, a stand-in icon in a stand-in atlas, as
 *      notif_draw_test's) hands the thread its icon, b->mark_px square, every texel the one the launcher's banner
 *      samples (notif_draw.h nb_mark_draw's quad, ui.h ui_texel), every opaque texel's colour exact on the screen and
 *      the whole screen the reference; a system post (Downloads and Copies) its type's icon, ink in the column, no
 *      title icon handed (control: NB_CTL_ICON_DROP, the icon not handed: the empty square)
 *  12. once per change: the loop hands the banner over at the title's first turn (none up), at a post, at a change of
 *      the HUD's corner and at the pop-up's end, 4 hand-overs in about 7 s of 1 ms turns, none on the turns between
 *      (struct nb_title hands) (control: NB_CTL_HAND_EVERY, handed at every turn)
 *  13. above 2160 lines (4096 x 2304) a title's post has no icon handed (its column, over NB8_ICON_MAX) and is drawn
 *      with the empty square: the thread's picture bit for bit nb8_render's with no icon, the square's pixels in the
 *      column, the whole screen the reference (control: NB_CTL_NO_MARK, no mark drawn)
 *  14. `seen` only if drawn: on 5120 x 2880 a two-line pop-up's box (2010 x 559) is past the picture's bound
 *      (NB8_PIC_W x NB8_PIC_H: nb8_render refuses it), nothing is drawn, and the pop-up ends unseen at its end, still kept (nb_title_store_turn: notify.h notif_turn_drawn)
 *      (control: NOTIF_CTL_SEEN_UNDRAWN, seen at its end whatever was drawn)
 *  15. the Home cue over a title (review of the 2026-12-23 commit): the cue on (nb_show_cue), three Downloads and Copies posts (the
 *      first up, "+2"), 1920 x 1080 at rest: the disc drawn prompt_px wide as the cue's box, and every pixel of the box
 *      outside the house exactly the plate (nb8_render of the same box with no cue) with glass-strong blended at the
 *      disc's coverage and `line` at the 1 px ring's (launcher/prompt.h prompt_inside, NB8_SAMPLES x NB8_SAMPLES
 *      samples, canvas.h cv_blend), more than 100 of the disc's whole pixels and of the ring's pixels unlike the plate
 *      (control, the test's own: the box outside the house left the plate's, the house drawn alone)
 *  16. the shadow's profile (launcher/shadow.h), smooth on both drawings and the same on both: three card heights,
 *      the HUD at all four corners, six screens (1280 x 720 to 4096 x 2304, 1920 x 1200 among them), over white:
 *      along five lines from the card outward never darker and no step between neighbours over the bound at the
 *      grid's height (sh_bound: 4/255 at 720 lines, 3 at 1080 and 1440, 2 at 2304, derived at check16), on the
 *      launcher's drawing (nb_scene, the GPU's
 *      reference) and the HUD thread's (nb8_render); over white and the ground the two within SH_AGREE (1/255) outside
 *      the card (controls: NB_CTL_SHADOW_STEPS on both, the 8 stepped layers; the HUD thread's alone stepped)
 *  17. the Package Installer's ends over a title: another game's picture out of the library, the failure's triangle
 *
 * --png DIR writes the banner over a stand-in title picture with the HUD at level 3 at each of its four corners
 * (banner-hud-<corner>-1920.png) and the Home menu open over both (banner-menu-1920.png), the top right at
 * 2560 x 1080 (banner-hud-top-right-2560.png), and a title's own post with its icon, the HUD top left
 * (banner-title-icon-1920.png).
 *
 * Exit: 0 every check and control as expected, 1 otherwise.
 */
#define _GNU_SOURCE
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>

#include "launcher/home.h"
#include "launcher/hud_live.h"
#include "launcher/notif_live.h"

#define P       16666667ull
#define MS      1000000ull
#define T0      10000000000ull
#define NREC    120u
#define PAD     8u              /* the shown buffer's columns past the screen */
#define SENT    0x5A5A5A5Au     /* what they hold: must stay */
#define MARK    0x01020304u     /* check 9: the screen outside the banner's reach */

static int fails;
static void expect(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ ok ]" : "[FAIL]", what);
	fails += !ok;
}

static struct ui_font hf, uf;
static struct hud_live live;
static const struct ui_theme *TH = &ui_themes[UI_AURORA];

struct world {
	unsigned w, h, pitch;
	uint32_t *scr, *layer, *ref;
	struct ariel_frame_ring ring;
	struct notif_store s;
	struct nb_live v;
	struct nb_title t;
	unsigned gen;
	uint64_t now;
	unsigned nset[NSET_N];
	bool loop_blind;                /* the test's control: the loop of step 2, nothing handed over a title */
	const struct title *titles;     /* the running title (check 11, the previews' title post; NULL none) */
	unsigned nt;
};
static struct world W;
static uint32_t pic[NB8_PIC_W * NB8_PIC_H];
/* the launcher's atlas with one title's icon (a stand-in: every card a gradient of its own colour, notif_draw_test's),
 * its CPU copy and geometry at 1080 lines, and that title (Astro Bot, PPSA00001) */
static struct lib_geom geom;
static struct ui_image art;
static struct title tt[1];

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = n > 0 ? malloc((size_t)n) : NULL;
	if (p && fread(p, 1, (size_t)n, f) != (size_t)n) {
		free(p);
		p = NULL;
	}
	fclose(f);
	*len = p ? (size_t)n : 0;
	return p;
}

static bool load_font(struct ui_font *f, const char *afn_path, const char *r8_path, bool hud)
{
	size_t alen = 0, rlen = 0;
	void *afn = read_all(afn_path, &alen), *raw = read_all(r8_path, &rlen);
	char err[128] = "";
	if (!afn || !raw || ui_font_parse(f, afn, alen, err, sizeof err) ||
	    (hud ? hud_font_ok(f, err, sizeof err) : ui_font_styles_ok(f, err, sizeof err)) ||
	    rlen != (size_t)f->h->atlas_w * f->h->atlas_h) {
		printf("        %s: %s\n", afn_path, err);
		return false;
	}
	f->atlas = raw;
	return true;
}

/* the world at w x h: a title on the screen with its status page (the HUD at level, size, corner) and its records,
 * the thread's layer set up, the store empty, every setting at its default */
static bool world(unsigned w, unsigned h, unsigned level, unsigned size, unsigned corner, unsigned ctl8)
{
	free(W.scr);
	free(W.layer);
	free(W.ref);
	memset(&W, 0, sizeof W);
	W.w = w;
	W.h = h;
	W.pitch = w + PAD;
	W.scr = malloc((size_t)W.pitch * h * 4u);
	W.layer = calloc((size_t)w * h, 4u);
	W.ref = calloc((size_t)w * h, 4u);
	if (!W.scr || !W.layer || !W.ref)
		return false;
	for (unsigned y = 0; y < h; y++)
		for (unsigned x = 0; x < W.pitch; x++)
			W.scr[(size_t)y * W.pitch + x] = x < w ? 0u : SENT;
	ariel_frame_ring_init(&W.ring);
	W.ring.period_ns = P;
	W.ring.hud = level;
	W.ring.hud_size = size;
	W.ring.hud_corner = corner;
	W.ring.hud_opacity = 100;
	for (unsigned k = 0; k < NREC; k++) {
		const struct ariel_frame_rec r = { .n = k, .submitted_ns = T0 + k * P - 3 * MS, .shown_ns = T0 + k * P,
		                                   .vblank_seq = k, .held = k ? 1u : 0u, .flags = ARIEL_FR_SCREEN,
		                                   .index = (int32_t)(k & 1) };
		ariel_frame_push(&W.ring, &r);
	}
	struct home_menu m;
	hm_init(&m, "Title A", level);
	live.cv.cv.font = &hf;
	live.cv.panel_w = 0;
	live.ui_font = &uf;
	live.theme = TH;
	live.ctl = 0;
	live.nb_ctl8 = ctl8;
	if (!hud_live_reset_menu(&live, &W.ring, W.scr, w, h, W.pitch, W.layer, &m))
		return false;
	notif_init(&W.s, NOTIF_DISPLAY_MS);
	W.now = T0 + NREC * P;
	return true;
}

/* the title's start: the store's quiet types (launcher.c notif_title_on) */
static void title_on(bool drawn, bool no_quiet)
{
	if (!no_quiet)
		notif_quiet(&W.s, nset_title_quiet(W.nset, drawn));
	W.gen++;
	W.t.handed = false;
}

static uint32_t post(unsigned type, const char *text)
{
	const uint32_t id = notif_post(&W.s, type, NOTIF_RESULT, 0, NULL, notif_type_name(type), text, W.now);
	W.gen++;
	return id;
}

/* the loop's turn and the thread's at W.now (the loop's own: nb_title_store_turn, nb_title_turn; step 2's loop,
 * W.loop_blind: notif_turn alone) */
static void turn(bool loop)
{
	if (loop) {
		if (W.loop_blind ? notif_turn(&W.s, W.now) : nb_title_store_turn(&W.s, &live, W.now))
			W.gen++;
		if (!W.loop_blind)
			nb_title_turn(&W.t, &live, &W.s, &W.v, &uf, W.titles, W.nt, &art, &geom, W.gen);
	}
	hud_live_step(&live, W.now);
}
static void run_ms(unsigned ms, bool loop)
{
	for (unsigned i = 0; i < ms; i++) {
		W.now += MS;
		turn(loop);
	}
}

/* a premultiplied pixel over another, in doubles, each channel rounded once (hud_test's reference) */
static uint32_t over_ref(uint32_t top, uint32_t under)
{
	const double ia = 1.0 - (top >> 24) / 255.0;
	uint32_t out = 0;
	for (unsigned sh = 0; sh < 32; sh += 8) {
		const long v = (long)(top >> sh & 0xff) + lround((under >> sh & 0xff) * ia);
		out |= (uint32_t)(v > 255 ? 255 : v) << sh;
	}
	return out;
}

/* the reference layer: the keyboard (k, its view), the banner (the box handed last, alpha a, slide dx), the menu */
static void ref_layer(const struct osk *k, const struct osk_view *kv, bool banner, unsigned a, int dx,
                      const struct home_menu *m, uint64_t now)
{
	memset(W.ref, 0, (size_t)W.w * W.h * 4u);
	struct canvas c = { .px8 = W.ref, .pitch8 = W.w, .w = W.w, .h = W.h, .font = &uf };
	if (k && k->on) {
		cv_text_reset(&c);
		osk_draw(&c, k, kv, TH, now);
	}
	if (banner) {
		int pw, ph, r[4];
		if (nb8_render(pic, &pw, &ph, &W.t.b, &W.t.icon, &uf, TH, W.h))
			nb8_blit(W.ref, W.w, W.w, W.h, pic, pw, ph, W.t.b.sx0, W.t.b.sy0, a, dx, r);
	}
	if (m) {
		cv_text_reset(&c);
		home_menu_draw(&c, m, TH, now);
	}
}

/* the screen against the reference layer, the HUD's rectangle composed under it (hidden: the layer alone) and the
 * columns past the screen untouched; the pixels wrong */
static unsigned screen_bad(bool hide)
{
	unsigned bad = 0;
	for (unsigned y = 0; y < W.h; y++)
		for (unsigned x = 0; x < W.pitch; x++) {
			const uint32_t got = W.scr[(size_t)y * W.pitch + x];
			uint32_t want;
			if (x >= W.w)
				want = SENT;
			else if (x >= live.hud_x && x < live.hud_x + HUD_W && y >= live.hud_y && y < live.hud_y + HUD_H) {
				const uint32_t l = W.ref[(size_t)y * W.w + x];
				want = hide ? l : over_ref(l, live.img[(size_t)(y - live.hud_y) * HUD_W + x - live.hud_x]);
			} else
				want = W.ref[(size_t)y * W.w + x];
			bad += got != want;
		}
	return bad;
}

/* the card's middle opaque on the screen */
static bool card_opaque(void)
{
	const struct nb_box *b = &W.t.b;
	const uint32_t p = W.scr[(size_t)((b->y0 + b->y1) / 2) * W.pitch + (unsigned)(b->x0 + b->x1) / 2];
	return (p >> 24) == 255u;
}

static bool hud_meets(const int r[4])
{
	unsigned x, y;
	if (!hud_box(hudset_use(HUDSET_POSITION, W.ring.hud_corner), W.w, W.h, &x, &y))
		return false;
	return r[0] < (int)(x + HUD_W) && (int)x < r[2] && r[1] < (int)(y + HUD_H) && (int)y < r[3];
}

/* ---- the checks ---- */

/* 1. a post over the title drawn in the layer, at rest */
static bool check1(bool blind, char *why, size_t n)
{
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, 0))
		return snprintf(why, n, "no world"), false;
	W.loop_blind = blind;
	title_on(true, false);
	run_ms(20, true);
	post(NOTIF_T_STORAGE, "USB drive: 3 games found");
	run_ms(400, true);                      /* the slide-in over */
	if (blind)
		nb_title_turn(&W.t, &live, &W.s, &W.v, &uf, W.titles, W.nt, &art, &geom, W.gen);  /* the box the reference draws (not handed) */
	ref_layer(NULL, NULL, true, 2048, 0, NULL, W.now);
	const unsigned bad = screen_bad(false);
	const bool op = card_opaque();
	snprintf(why, n, "%u pixels wrong, the card's middle %s, alpha %u", bad, op ? "opaque" : "not opaque", live.nb_a);
	return !bad && op && live.nb_a == 2048u;
}

/* 2. the per-type gate (Storage Not during games) */
static bool check2(unsigned sctl, char *why, size_t n)
{
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, 0))
		return snprintf(why, n, "no world"), false;
	W.s.ctl = sctl;
	W.nset[NSET_GAMES_STORAGE] = NSET_NOT_IN_GAMES;
	title_on(true, false);
	run_ms(20, true);
	const uint32_t a = post(NOTIF_T_STORAGE, "USB drive: 3 games found");
	run_ms(300, true);
	const bool a_quiet = !W.s.cur && live.nb_a == 0 && hud_live_nb_drawn(&live) == 0;
	const uint32_t b = post(NOTIF_T_COPIES, "Title A copied to the USB drive");
	run_ms(300, true);
	const bool b_up = W.s.cur == b && live.nb_a == 2048u && hud_live_nb_drawn(&live) == b;
	run_ms(NOTIF_DISPLAY_MS + 100, true);
	bool a_seen = true, b_seen = false;
	for (unsigned i = 0; i < notif_count(&W.s); i++) {
		const struct notif *e = notif_at(&W.s, i);
		if (e->id == a)
			a_seen = e->seen;
		if (e->id == b)
			b_seen = e->seen;
	}
	snprintf(why, n, "Storage %s, %s; Downloads and Copies %s, %s; %u kept", a_quiet ? "not popped up" : "POPPED UP",
	         a_seen ? "seen" : "unseen", b_up ? "drawn" : "NOT drawn", b_seen ? "seen" : "unseen", notif_count(&W.s));
	return a_quiet && !a_seen && b_up && b_seen && notif_count(&W.s) == 2;
}

/* 3. Allow Pop-Up off */
static bool check3(unsigned sctl, char *why, size_t n)
{
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, 0))
		return snprintf(why, n, "no world"), false;
	W.s.ctl = sctl;
	W.nset[NSET_POPUPS] = NSET_OFF;
	nset_apply(&W.s, W.nset);
	title_on(true, false);
	run_ms(20, true);
	post(NOTIF_T_COPIES, "Title A copied to the USB drive");
	run_ms(300, true);
	const struct notif *e = notif_at(&W.s, 0);
	const bool quiet = !W.s.cur && live.nb_a == 0 && !hud_live_nb_drawn(&live) && !live.nb_draws;
	snprintf(why, n, "%s, %s, %u kept", quiet ? "not popped up nor drawn" : "POPPED UP", e && e->seen ? "seen" : "unseen",
	         notif_count(&W.s));
	return quiet && e && !e->seen && notif_count(&W.s) == 1;
}

/* 4. apart from the HUD: the layout at every mode and corner; the drawing at three modes, every corner and size */
static const unsigned modes[][2] = { { 1024, 600 }, { 1280, 720 }, { 1366, 768 }, { 1920, 1080 }, { 2560, 1080 },
                                     { 2560, 1440 }, { 3440, 1440 }, { 3840, 2160 } };
static bool check4(char *why, size_t n)
{
	unsigned placed = 0, met = 0, drawn = 0, wrong = 0, unseen = 0;
	char first[160] = "";
	struct notif e = { .id = 1, .type = NOTIF_T_COPIES };
	snprintf(e.title, sizeof e.title, "%s", "Downloads and Copies");
	snprintf(e.text, sizeof e.text, "%s", "Title A copied to the USB drive, and a second line of words to wrap it");
	for (unsigned m = 0; m < sizeof modes / sizeof modes[0]; m++)
		for (unsigned c = 0; c < HUD_NCORNERS; c++) {
			struct nb_box b;
			int hr[4];
			nb_layout(&uf, modes[m][0], modes[m][1], c, &e, 2, true, NULL, 0, &b);
			if (!nb_hud_rect(c, modes[m][0], modes[m][1], hr))
				continue;
			placed++;
			const int box[4] = { b.sx0, b.sy0, b.sx1, b.sy1 }, card[4] = { b.x0, b.y0, b.x1, b.y1 };
			if (nb_meets(box, hr) || nb_meets(card, hr)) {
				met++;
				if (!first[0])
					snprintf(first, sizeof first, "; first met: %ux%u corner %u", modes[m][0], modes[m][1], c);
			}
		}
	static const unsigned dm[][2] = { { 1920, 1080 }, { 2560, 1080 }, { 1280, 720 } };
	static const unsigned sizes[] = { 100, 80, 60 }, levels[] = { HUD_GRAPH, HUD_OFF };
	unsigned off = 0, jumps = 0;
	for (unsigned m = 0; m < 3; m++)
		for (unsigned c = 0; c < HUD_NCORNERS; c++)
			for (unsigned zl = 0; zl < 6; zl++) {   /* each size at level 3, then with the HUD off */
				const unsigned z = zl / 2, l = zl % 2;
				static int at3[4];
				if (!world(dm[m][0], dm[m][1], levels[l], sizes[z], c, 0))
					return snprintf(why, n, "no world"), false;
				title_on(true, false);
				run_ms(20, true);
				post(NOTIF_T_COPIES, "Title A copied to the USB drive, and a second line of words to wrap it");
				run_ms(300, true);
				drawn++;
				const int bx[4] = { W.t.b.sx0, W.t.b.sy0, W.t.b.sx1, W.t.b.sy1 };
				if (levels[l] == HUD_OFF) {     /* the HUD off: the same box as at level 3 */
					off++;
					jumps += memcmp(bx, at3, sizeof bx) != 0;
				} else
					memcpy(at3, bx, sizeof bx);
				unseen += live.nb_a != 2048u || hud_meets(live.nb_rect);
				for (unsigned y = 0; y < HUD_H; y++)    /* the HUD alone; off, transparent */
					for (unsigned x = 0; x < HUD_W; x++)
						wrong += W.scr[(size_t)(live.hud_y + y) * W.pitch + live.hud_x + x] !=
						         (levels[l] == HUD_OFF ? 0u : live.img[(size_t)y * HUD_W + x]);
			}
	snprintf(why, n, "%u layouts, %u meet the HUD's rectangle%s; %u drawings (%u with the HUD off, %u of them not the "
	         "level 3 box), %u HUD pixels not the HUD alone, %u banners not whole or in the HUD's rectangle", placed, met,
	         first, drawn, off, jumps, wrong, unseen);
	return placed == 32 && !met && off == 36 && !jumps && !wrong && !unseen;
}

/* 5. the menu over the banner, then closed */
static bool check5(unsigned ctl8, char *why, size_t n)
{
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, ctl8))
		return snprintf(why, n, "no world"), false;
	title_on(true, false);
	run_ms(20, true);
	post(NOTIF_T_STORAGE, "USB drive: 3 games found");
	run_ms(300, true);
	struct home_menu m;
	hm_init(&m, "Title A", HUD_TIMES);
	hm_home(&m, false, W.now);
	hud_live_menu_set(&live, &m);
	W.now += MS;
	turn(true);
	ref_layer(NULL, NULL, true, 2048, 0, &m, W.now);
	const unsigned b_open = screen_bad(false);
	hm_home(&m, false, W.now);              /* Resume */
	hud_live_menu_set(&live, &m);
	W.now += MS;
	turn(true);
	ref_layer(NULL, NULL, true, 2048, 0, NULL, W.now);
	const unsigned b_closed = screen_bad(false);
	snprintf(why, n, "%u pixels wrong with the menu open, %u once it closed", b_open, b_closed);
	return !b_open && !b_closed && m.view == HM_CLOSED;
}

/* 6. the keyboard under the banner's place: the banner over it, the HUD hidden */
static bool check6(unsigned ctl8, char *why, size_t n)
{
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, ctl8))
		return snprintf(why, n, "no world"), false;
	title_on(true, false);
	run_ms(20, true);
	post(NOTIF_T_STORAGE, "USB drive: 3 games found");
	run_ms(300, true);
	static struct osk k;
	static const uint16_t given[] = { 'h', 'e', 'l', 'l', 'o' };
	memset(&k, 0, sizeof k);
	osk_open(&k, given, 5, 5, 64, false, 0);
	const struct oskd_rect r0 = oskd_rect(OSKD_FIELD, W.w, W.h, 0, 0);
	const int dx = (W.t.b.x0 + W.t.b.x1) / 2 - (r0.x + r0.w / 2), dy = (W.t.b.y0 + W.t.b.y1) / 2 - (r0.y + r0.h / 2);
	hud_live_osk_set(&live, &k, OSKD_FIELD, NULL, W.now, dx, dy);
	W.now += MS;
	turn(true);
	const struct osk_view kv = { .form = OSKD_FIELD, .enter = NULL, .corner = &hf, .since_ns = W.now - MS, .dx = dx,
	                             .dy = dy };
	ref_layer(&k, &kv, true, 2048, 0, NULL, W.now);
	const unsigned bad = screen_bad(true);
	const struct oskd_rect r = oskd_rect(OSKD_FIELD, W.w, W.h, dx, dy);
	const int kr[4] = { r.x, r.y, r.x + r.w, r.y + r.h }, br[4] = { W.t.b.x0, W.t.b.y0, W.t.b.x1, W.t.b.y1 };
	snprintf(why, n, "%u pixels wrong, the keyboard %s the card", bad, nb_meets(kr, br) ? "under" : "NOT under");
	return !bad && nb_meets(kr, br);
}

/* 7. the pop-up crossing the title's start: whole and in place at the first turn, gone at its own end, seen */
static bool check7(unsigned ctl8, bool anew, char *why, size_t n)
{
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, ctl8))
		return snprintf(why, n, "no world"), false;
	const uint64_t t_post = W.now;
	const uint32_t id = post(NOTIF_T_STORAGE, "USB drive: 3 games found");
	nb_live_t_in(&W.v, &W.s);               /* the launcher's screens drew it (banner_turn) */
	W.now += 1000 * MS;                     /* the title starts 1 s later */
	notif_turn(&W.s, W.now);
	title_on(true, false);
	if (anew)                               /* the test's control: handed as a new pop-up from the title's start */
		W.v.id = 0, W.s.until = W.now + W.s.display_ns;
	W.now += MS;
	turn(true);
	const unsigned a0 = live.nb_a;
	const int dx0 = live.nb_dx;
	const bool whole = a0 == 2048u && dx0 == 0 && hud_live_nb_drawn(&live) == id;
	/* the loop stops turning: the thread alone takes it away at its end */
	const uint64_t end = t_post + (uint64_t)NOTIF_DISPLAY_MS * MS;
	while (W.now < end + 2 * MS) {
		W.now += MS;
		turn(false);
	}
	ref_layer(NULL, NULL, false, 0, 0, NULL, W.now);
	const unsigned bad = screen_bad(false);
	W.now += MS;
	turn(true);
	const struct notif *e = notif_at(&W.s, 0);
	const bool seen = e && e->id == id && e->seen;
	snprintf(why, n, "first turn over the title: alpha %u, slide %d; %u pixels left at its end; %s", a0, dx0, bad,
	         seen ? "seen" : "unseen");
	return whole && !bad && seen;
}

/* 8. seen honest: a quiet type at the title's start, and no layer */
static bool check8(unsigned sctl, bool layer, bool no_quiet, char *why, size_t n)
{
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, 0))
		return snprintf(why, n, "no world"), false;
	W.s.ctl = sctl;
	W.nset[NSET_GAMES_STORAGE] = NSET_NOT_IN_GAMES;
	const uint32_t id = post(layer ? NOTIF_T_STORAGE : NOTIF_T_COPIES, "USB drive: 3 games found");
	nb_live_t_in(&W.v, &W.s);
	W.now += 1000 * MS;
	notif_turn(&W.s, W.now);
	if (!layer)
		live.scr = NULL;                /* no HUD thread with its layer over this title */
	W.loop_blind = no_quiet;                /* the test's control: step 2's loop (notif_turn alone, no quiet types) */
	title_on(layer, no_quiet);
	const bool ended = !W.s.cur;
	run_ms(NOTIF_DISPLAY_MS, true);
	const struct notif *e = notif_at(&W.s, 0);
	const bool drawn = layer && hud_live_nb_drawn(&live) == id;
	const bool seen = e && e->id == id && e->seen;
	snprintf(why, n, "%s at the title's start, %s, %s, %u kept", ended ? "ended" : "NOT ended", seen ? "seen" : "unseen",
	         drawn ? "drawn" : "never drawn", notif_count(&W.s));
	return ended && !seen && !drawn && notif_count(&W.s) == 1;
}

/* 9. the pace and the place of the writes */
static bool check9(unsigned ctl8, char *why, size_t n)
{
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, ctl8))
		return snprintf(why, n, "no world"), false;
	title_on(true, false);
	run_ms(20, true);
	post(NOTIF_T_STORAGE, "USB drive: 3 games found");
	nb_title_turn(&W.t, &live, &W.s, &W.v, &uf, W.titles, W.nt, &art, &geom, W.gen);
	/* the banner's reach: its shadow's box and the slide; the rest of the screen, outside the HUD's, marked */
	const struct nb_box *b = &W.t.b;
	const int rx0 = b->sx0, rx1 = b->sx1 + NB_SLIDE * (int)W.h / 1080 + 1, ry0 = b->sy0, ry1 = b->sy1;
	for (unsigned y = 0; y < W.h; y++)
		for (unsigned x = 0; x < W.w; x++) {
			const bool reach = (int)x >= rx0 && (int)x < rx1 && (int)y >= ry0 && (int)y < ry1,
			           hud = x >= live.hud_x && x < live.hud_x + HUD_W && y >= live.hud_y && y < live.hud_y + HUD_H;
			if (!reach && !hud)
				W.scr[(size_t)y * W.pitch + x] = MARK;
		}
	const unsigned d0 = live.nb_draws;
	run_ms(NB_IN_MS + 50, true);            /* the slide-in and its last, whole drawing */
	const unsigned in = live.nb_draws - d0;
	const unsigned d1 = live.nb_draws;
	run_ms(1000, true);
	const unsigned rest = live.nb_draws - d1;
	unsigned lost = 0;
	for (unsigned y = 0; y < W.h; y++)
		for (unsigned x = 0; x < W.w; x++) {
			const bool reach = (int)x >= rx0 && (int)x < rx1 && (int)y >= ry0 && (int)y < ry1,
			           hud = x >= live.hud_x && x < live.hud_x + HUD_W && y >= live.hud_y && y < live.hud_y + HUD_H;
			if (!reach && !hud)
				lost += W.scr[(size_t)y * W.pitch + x] != MARK;
		}
	snprintf(why, n, "%u drawings in the 200 ms slide-in and the 50 ms after it, %u in the next second at rest; %u marked "
	         "pixels written", in, rest, lost);
	return in >= 12 && in <= 15 && !rest && !lost;
}

/* 10. never waits: the mutex held by the loop */
static volatile int step_done;
static void *step_thread(void *arg)
{
	(void)arg;
	hud_live_step(&live, W.now);
	__atomic_store_n(&step_done, 1, __ATOMIC_RELEASE);
	return NULL;
}
static bool check10(unsigned ctl8, char *why, size_t n)
{
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, ctl8))
		return snprintf(why, n, "no world"), false;
	title_on(true, false);
	run_ms(20, true);
	const uint32_t id = post(NOTIF_T_STORAGE, "USB drive: 3 games found");
	nb_title_turn(&W.t, &live, &W.s, &W.v, &uf, W.titles, W.nt, &art, &geom, W.gen);    /* handed, then the mutex held */
	pthread_mutex_lock(&live.mu);
	W.now += MS;
	__atomic_store_n(&step_done, 0, __ATOMIC_RELEASE);
	pthread_t th;
	if (pthread_create(&th, NULL, step_thread, NULL)) {
		pthread_mutex_unlock(&live.mu);
		return snprintf(why, n, "no thread"), false;
	}
	for (unsigned i = 0; i < 300 && !__atomic_load_n(&step_done, __ATOMIC_ACQUIRE); i++)
		usleep(1000);
	const bool returned = __atomic_load_n(&step_done, __ATOMIC_ACQUIRE);
	const unsigned busy = live.mu_busy, drawn_busy = live.nb_draws;
	pthread_mutex_unlock(&live.mu);
	pthread_join(th, NULL);
	W.now += MS;
	turn(false);
	const bool after = live.nb_draws > 0 && hud_live_nb_drawn(&live) == id;
	snprintf(why, n, "the turn %s, busy counted %u, %u drawings while held, %s at the next turn",
	         returned ? "returned at once" : "STILL WAITING after 300 ms", busy, drawn_busy,
	         after ? "drawn" : "NOT drawn");
	return returned && busy == 1 && !drawn_busy && after;
}

/* 11. the icon by the source over a title: a title's post carries its icon, the launcher's 64 px scaled card; a
 * system post its type's icon */
/* The stand-in atlas baked for a grid of `lines` (the launcher bakes its atlas for its screen's grid: the shadow's
 * profile among its texels, shadow.h nb_sh_quad); the one before freed. */
static bool atlas_init(unsigned lines)
{
	static struct lib_atlas at;
	free(at.rgba);
	at.rgba = NULL;
	geom = lib_geom_for(lines);
	static struct lib_title lt[1];
	const unsigned side[LIB_NCARDS] = { geom.small, geom.large, geom.grid, geom.lift, geom.page, geom.store };
	uint8_t **dst[LIB_NCARDS] = { &lt[0].cover, &lt[0].large, &lt[0].grid, &lt[0].lift, &lt[0].page, &lt[0].store };
	for (unsigned c = 0; c < LIB_NCARDS; c++) {
		if (!(*dst[c] = malloc((size_t)side[c] * side[c] * 4)))
			return false;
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
	if (lib_atlas_build(&at, &geom, lt, 1))
		return false;
	art = (struct ui_image){ at.rgba, at.w, at.h };
	memset(tt, 0, sizeof tt);
	snprintf(tt[0].name, sizeof tt[0].name, "Astro Bot");
	snprintf(tt[0].id, sizeof tt[0].id, "PPSA00001");
	tt[0].game = true;
	tt[0].tile = (int)LIB_TILE_COVER;
	return true;
}
static uint32_t post_title(const char *text)
{
	const uint32_t id = notif_post(&W.s, NOTIF_T_TITLE, NOTIF_RESULT, 0, "PPSA00001", "", text, W.now);
	W.gen++;
	return id;
}
static bool check11(char *why, size_t n)
{
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, 0))
		return snprintf(why, n, "no world"), false;
	W.titles = tt;
	W.nt = 1;
	title_on(true, false);
	run_ms(20, true);
	post_title("Trophy unlocked: First Steps");
	run_ms(400, true);
	const struct nb_box *b = &W.t.b;
	/* the launcher's drawing of the same box's icon (notif_draw.h nb_mark_draw): its one quad, sampled as the
	 * launcher's reference drawing samples a scaled quad (ui.h ui_texel) */
	static struct ui_quad qt[64], qo[64];
	struct ui_list top = { qt, 0, 64, false, 0, 0 }, over = { qo, 0, 64, false, 0, 0 };
	const float ink[4] = { 1, 1, 1, 1 }, empty[4] = { 1, 1, 1, 1 };
	nb_mark_draw(&top, &over, &uf, &geom, W.h, b->mark, b->tile, b->mark_x, b->mark_y, b->mark_px, ink, empty);
	const bool one = b->mark == NB_MARK_CARD && top.n == 1 && !over.n && top.q[0].w == b->mark_px &&
	                 top.q[0].h == b->mark_px;
	unsigned icon_bad = 0, scr_bad = 0, opaque = 0;
	const unsigned px = live.nb_icon.px;
	if (one)
		for (int j = 0; j < b->mark_px; j++)
			for (int i = 0; i < b->mark_px; i++) {
				bool nr;
				const struct ui_quad *q = &top.q[0];
				const unsigned u = ui_texel(q->u, i, q->w, q->tw, &nr), v = ui_texel(q->v, j, q->h, q->th, &nr);
				const uint8_t *e = art.rgba + ((size_t)v * art.w + u) * 4;
				if (px == (unsigned)b->mark_px &&
				    memcmp(live.nb_icon.rgba + ((size_t)j * px + (unsigned)i) * 4, e, 4))
					icon_bad++;
				if (e[3] == 255u) {      /* an opaque texel: on the screen its colour exactly */
					opaque++;
					const uint32_t got = W.scr[(size_t)(b->mark_y + j) * W.pitch + (unsigned)(b->mark_x + i)];
					scr_bad += got != (0xFF000000u | (uint32_t)e[0] << 16 | (uint32_t)e[1] << 8 | e[2]);
				}
			}
	ref_layer(NULL, NULL, true, 2048, 0, NULL, W.now);
	const unsigned whole = screen_bad(false);
	const unsigned tmark = b->mark;
	const int tpx = b->mark_px;
	/* a system post: the type's icon (ink in the column), no title icon handed */
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, 0))
		return snprintf(why, n, "no world"), false;
	title_on(true, false);
	run_ms(20, true);
	post(NOTIF_T_COPIES, "Title A copied to the USB drive");
	run_ms(400, true);
	struct nb_box bn = W.t.b;
	int pw, ph, pw0, ph0;
	static uint32_t pic0[NB8_PIC_W * NB8_PIC_H];
	unsigned ink_px = 0;
	bn.mark = NB_MARK_NONE;
	if (nb8_render(pic, &pw, &ph, &W.t.b, &live.nb_icon, &uf, TH, W.h) &&
	    nb8_render(pic0, &pw0, &ph0, &bn, NULL, &uf, TH, W.h))
		for (int j = 0; j < bn.mark_px; j++)
			for (int i = 0; i < bn.mark_px; i++) {
				const size_t k = (size_t)(bn.mark_y - bn.sy0 + j) * (unsigned)pw + (unsigned)(bn.mark_x - bn.sx0 + i);
				ink_px += pic[k] != pic0[k];
			}
	const bool sys = W.t.b.mark == NB_MARK_DOWNLOAD && !live.nb_icon.px && ink_px >= 40u;
	snprintf(why, n, "title post: mark %u, %u launcher quad(s), icon handed %u px (want %d), %u of its texels unlike the "
	         "launcher's, %u of %u opaque ones wrong on the screen, %u pixels wrong on the whole screen; system post: "
	         "mark %u (want %u), icon %u px, %u ink pixels in the column", tmark, top.n, px, tpx, icon_bad,
	         scr_bad, opaque, whole, W.t.b.mark, (unsigned)NB_MARK_DOWNLOAD, live.nb_icon.px, ink_px);
	return one && px == (unsigned)tpx && !icon_bad && opaque > 1000u && !scr_bad && !whole && sys;
}

/* 17. the Package Installer's ends over a title: another game's picture out of the library, the failure's triangle */
static bool check17(char *why, size_t n)
{
	unsigned px = 0, ink = 0, bad[2] = { 0, 0 }, mark[2] = { 0, 0 };
	for (unsigned k = 0; k < 2; k++) {
		if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, 0))
			return snprintf(why, n, "no world"), false;
		W.titles = tt;
		W.nt = 1;
		title_on(true, false);
		run_ms(20, true);
		const uint32_t id = notif_post(&W.s, NOTIF_T_COPIES, NOTIF_RESULT, 0, k ? NULL : tt[0].id, "Astro Bot", k ? "Not installed: a read or write error (io 5)"
		                               : "Installed on the internal SSD", W.now);
		notif_mark(&W.s, id, k ? NOTIF_M_WARN : NOTIF_M_ICON);
		W.gen++;
		run_ms(400, true);
		mark[k] = W.t.b.mark;
		ref_layer(NULL, NULL, true, 2048, 0, NULL, W.now);
		bad[k] = screen_bad(false);
		if (!k) {
			px = live.nb_icon.px;
			continue;
		}
		static uint32_t pic0[NB8_PIC_W * NB8_PIC_H];
		struct nb_box bn = W.t.b;
		int pw, ph, pw0, ph0;
		bn.mark = NB_MARK_NONE;
		if (nb8_render(pic, &pw, &ph, &W.t.b, NULL, &uf, TH, W.h) && nb8_render(pic0, &pw0, &ph0, &bn, NULL, &uf, TH, W.h))
			for (int i = 0; i < pw * ph; i++)
				ink += pic[i] != pic0[i];
	}
	snprintf(why, n, "installed: mark %u, its picture %u px, %u pixels wrong; failed: mark %u, %u ink pixels, %u wrong", mark[0], px, bad[0], mark[1], ink, bad[1]);
	return mark[0] == NB_MARK_CARD && px == 64u && mark[1] == NB_MARK_WARN && ink >= 40u && !bad[0] && !bad[1];
}

/* 12. the loop hands the banner over once per change */
static bool check12(char *why, size_t n)
{
	if (!world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, 0))
		return snprintf(why, n, "no world"), false;
	title_on(true, false);
	run_ms(20, true);                       /* the title's first turn: none up, handed once */
	const unsigned h_start = W.t.hands;
	post(NOTIF_T_COPIES, "Title A copied to the USB drive");
	run_ms(1000, true);
	const unsigned h_post = W.t.hands - h_start;
	__atomic_store_n(&W.ring.hud_corner, (uint16_t)HUD_TOP_RIGHT, __ATOMIC_RELEASE);  /* moved in the Home menu */
	run_ms(100, true);
	const unsigned h_corner = W.t.hands - h_start - h_post;
	const uint32_t up = W.s.cur;
	run_ms(NOTIF_DISPLAY_MS, true);         /* its end */
	const unsigned h_end = W.t.hands - h_start - h_post - h_corner;
	const unsigned h0 = W.t.hands;
	run_ms(1000, true);                     /* nothing changes */
	const unsigned h_rest = W.t.hands - h0;
	snprintf(why, n, "hand-overs: %u at the start, %u for the post, %u for the corner, %u at its end (%s), %u in the "
	         "next second at rest; %u in all", h_start, h_post, h_corner, h_end, up && !W.s.cur ? "ended" : "NOT ended",
	         h_rest, W.t.hands);
	return h_start == 1 && h_post == 1 && h_corner == 1 && h_end == 1 && !h_rest && up && !W.s.cur;
}

/* 13. above 2160 lines a title's post shows the empty square (its column over NB8_ICON_MAX: no icon handed) */
static bool check13(char *why, size_t n)
{
	if (!world(4096, 2304, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, 0))
		return snprintf(why, n, "no world"), false;
	W.titles = tt;
	W.nt = 1;
	title_on(true, false);
	run_ms(20, true);
	const uint32_t id = post_title("Trophy unlocked: First Steps");
	run_ms(400, true);
	const struct nb_box *b = &W.t.b;
	int pw, ph, pw0, ph0;
	static uint32_t pic0[NB8_PIC_W * NB8_PIC_H];
	struct nb_box bn = *b;
	bn.mark = NB_MARK_NONE;
	unsigned pic_bad = ~0u, sq_px = 0;
	const bool made = nb8_render(pic, &pw, &ph, b, NULL, &uf, TH, W.h) && nb8_render(pic0, &pw0, &ph0, &bn, NULL, &uf, TH, W.h);
	if (made && pw == live.nb_pw && ph == live.nb_ph) {
		pic_bad = 0;
		for (size_t k = 0; k < (size_t)pw * (size_t)ph; k++)
			pic_bad += pic[k] != live.nb_pic[k];
		for (int j = 0; j < b->mark_px; j++)
			for (int i = 0; i < b->mark_px; i++) {
				const size_t k = (size_t)(b->mark_y - b->sy0 + j) * (unsigned)pw + (unsigned)(b->mark_x - b->sx0 + i);
				sq_px += pic[k] != pic0[k];
			}
	}
	ref_layer(NULL, NULL, true, 2048, 0, NULL, W.now);
	const unsigned whole = screen_bad(false);
	const bool drawn = live.nb_a == 2048u && hud_live_nb_drawn(&live) == id;
	snprintf(why, n, "mark %u (want %u), column %d px (bound %u), icon handed %u px, %s, the thread's picture %u pixels "
	         "unlike the empty square's, %u square pixels in the column, %u pixels wrong on the whole screen", b->mark,
	         (unsigned)NB_MARK_CARD, b->mark_px, (unsigned)NB8_ICON_MAX, live.nb_icon.px, drawn ? "drawn" : "NOT drawn",
	         pic_bad, sq_px, whole);
	return b->mark == NB_MARK_CARD && b->mark_px > NB8_ICON_MAX && !live.nb_icon.px && drawn && !pic_bad &&
	       sq_px >= (unsigned)(b->mark_px * b->mark_px / 2) && !whole;
}

/* 14. seen only if drawn: a box past the picture's bound is never drawn, and ends unseen */
static bool check14(unsigned sctl, char *why, size_t n)
{
	if (!world(5120, 2880, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, 0))
		return snprintf(why, n, "no world"), false;
	W.s.ctl = sctl;
	title_on(true, false);
	run_ms(20, true);
	const uint32_t id = post(NOTIF_T_COPIES, "Title A copied to the USB drive, and a second line of words to wrap it");
	run_ms(300, true);
	const bool none = !live.nb_pw && !live.nb_draws && hud_live_nb_drawn(&live) != id;
	run_ms(NOTIF_DISPLAY_MS + 100, true);
	const struct notif *e = notif_at(&W.s, 0);
	const bool seen = e && e->id == id && e->seen;
	snprintf(why, n, "the box %d x %d (bound %u x %u), %s; at its end %s, %s, %u kept", W.t.b.sx1 - W.t.b.sx0,
	         W.t.b.sy1 - W.t.b.sy0, (unsigned)NB8_PIC_W, (unsigned)NB8_PIC_H, none ? "never drawn" : "DRAWN",
	         W.s.cur ? "NOT ended" : "ended", seen ? "seen" : "unseen", notif_count(&W.s));
	return none && !W.s.cur && e && e->id == id && !seen && notif_count(&W.s) == 1;
}

/* 15. the Home cue over a title: the hint row's prompt drawn on the CPU (notif_draw8.h, launcher/prompt.h's disc and
 * 1 px ring), every pixel of the cue's box outside the house the plate with the disc in glass-strong and the ring in
 * `line` blended at their coverage; bare: the test's own control, the box outside the house left the plate's (the
 * house drawn alone) */
static bool check15(bool bare, char *why, size_t n)
{
	const bool keep = nb_show_cue;
	nb_show_cue = true;
	const bool made = world(1920, 1080, HUD_TIMES, HUDS_DEFAULT, HUD_TOP_LEFT, 0);
	if (made) {
		title_on(true, false);
		run_ms(20, true);
		for (unsigned i = 0; i < 3; i++)        /* the first up, "+2" */
			post(NOTIF_T_COPIES, "Title A copied to the USB drive");
		run_ms(400, true);
	}
	nb_show_cue = keep;
	if (!made)
		return snprintf(why, n, "no world"), false;
	const struct nb_box *b = &W.t.b;
	const unsigned gh = ui_grid_h(W.w, W.h);
	const int pp = (int)prompt_px(gh), io = (b->cue_px - b->cue_ipx) / 2;
	struct nb_box bn = *b;
	bn.cue_px = 0;
	int pw0, ph0;
	static uint32_t pic0[NB8_PIC_W * NB8_PIC_H];
	if (!b->cue_px || !b->cnt[0] || !nb8_render(pic0, &pw0, &ph0, &bn, NULL, &uf, TH, gh))
		return snprintf(why, n, "no cue (%d px) or no \"+N\" (\"%s\") in the box, or no picture", b->cue_px, b->cnt),
		       false;
	const struct cv_rgba strong = nb8_tok(TH->glass_strong, 1.0f), line = nb8_tok(TH->line, 1.0f);
	const double s = gh / 1080.0;
	unsigned bad = 0, disc = 0, ring = 0, disc_seen = 0, ring_seen = 0;
	char first[160] = "";
	for (int j = 0; j < pp; j++)
		for (int i = 0; i < pp; i++) {
			if (i >= io && i < io + b->cue_ipx && j >= io && j < io + b->cue_ipx)
				continue;       /* the house's box */
			const int x = b->cue_x + i, y = b->cue_y + j;
			const uint32_t plate = pic0[(size_t)(y - b->sy0) * (unsigned)pw0 + (unsigned)(x - b->sx0)];
			unsigned kd = 0, kb = 0;
			for (unsigned q = 0; q < NB8_SAMPLES; q++)
				for (unsigned p = 0; p < NB8_SAMPLES; p++) {
					const double u = (i + (2 * p + 1) / (2.0 * NB8_SAMPLES)) / s,
					             v = (j + (2 * q + 1) / (2.0 * NB8_SAMPLES)) / s;
					kd += (unsigned)prompt_inside(PROMPT_DISC, u, v);
					kb += (unsigned)prompt_inside(PROMPT_BORDER, u, v);
				}
			const unsigned nn = NB8_SAMPLES * NB8_SAMPLES;
			uint32_t want = plate;
			struct canvas one = { .px8 = &want, .pitch8 = 1, .w = 1, .h = 1 };
			if (kd)
				cv_blend(&one, 0, 0, &strong, (float)((255u * kd + nn / 2) / nn) / 255.0f);
			if (kb)
				cv_blend(&one, 0, 0, &line, (float)((255u * kb + nn / 2) / nn) / 255.0f);
			const uint32_t got = bare ? plate : W.scr[(size_t)y * W.pitch + (unsigned)x];
			disc += kd == nn && !kb;
			ring += kb > 0;
			disc_seen += kd == nn && !kb && want != plate;
			ring_seen += kb > 0 && want != plate;
			if (got != want && !bad++)
				snprintf(first, sizeof first, "; the first at (%d, %d): 0x%08x, want 0x%08x (the plate 0x%08x)", i, j,
				         got, want, plate);
		}
	snprintf(why, n, "\"%s\" and the cue (%d px, %d px prompt) at (%d, %d): %u pixels outside the house unlike the "
	         "plate with the disc and ring blended; %u of the disc's whole pixels and %u of the ring's unlike the plate "
	         "(of %u and %u)%s", b->cnt, b->cue_px, pp, b->cue_x, b->cue_y, bad, disc_seen, ring_seen, disc, ring, first);
	return pp == b->cue_px && !bad && disc_seen > 100u && ring_seen > 100u;
}

/* ---- the previews ---- */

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
/* hud_test's stand-in title picture: a dusk sky over a dark sea */
static void standin(unsigned x, unsigned y, unsigned w, unsigned h, double bg[3])
{
	const double u = y / (double)(h - 1);
	(void)x;
	(void)w;
	static const double dusk[4][4] = { { 0.00, 0x3a, 0x4d, 0x6b }, { 0.38, 0x8d, 0x7f, 0x8f }, { 0.56, 0xd8, 0xa2, 0x7c },
	                                   { 0.57, 0x2b, 0x3a, 0x45 } };
	if (u >= 0.57) {
		const double v = (u - 0.57) / 0.43;
		bg[0] = 0x2b + (0x18 - 0x2b) * v;
		bg[1] = 0x3a + (0x26 - 0x3a) * v;
		bg[2] = 0x45 + (0x2f - 0x45) * v;
		return;
	}
	unsigned i = 0;
	while (i < 2 && u > dusk[i + 1][0])
		i++;
	const double v = (u - dusk[i][0]) / (dusk[i + 1][0] - dusk[i][0]);
	for (int c = 0; c < 3; c++)
		bg[c] = dusk[i][1 + c] + (dusk[i + 1][1 + c] - dusk[i][1 + c]) * v;
}
static void png_screen(const char *dir, const char *name)
{
	const unsigned w = W.w, h = W.h;
	uint8_t *raw = malloc((size_t)h * (w * 3 + 1));
	if (!raw)
		return;
	for (unsigned y = 0; y < h; y++) {
		uint8_t *r = raw + (size_t)y * (w * 3 + 1);
		r[0] = 0;
		for (unsigned x = 0; x < w; x++) {
			double bg[3];
			standin(x, y, w, h, bg);
			const uint32_t p = W.scr[(size_t)y * W.pitch + x];
			const double a = (p >> 24) / 255.0;
			bg[0] = (p >> 16 & 0xff) + bg[0] * (1 - a);
			bg[1] = (p >> 8 & 0xff) + bg[1] * (1 - a);
			bg[2] = (p & 0xff) + bg[2] * (1 - a);
			for (int c = 0; c < 3; c++)
				r[1 + x * 3 + c] = (uint8_t)lround(bg[c] < 0 ? 0 : bg[c] > 255 ? 255 : bg[c]);
		}
	}
	char path[512];
	snprintf(path, sizeof path, "%s/%s.png", dir, name);
	FILE *f = fopen(path, "wb");
	if (!f) {
		printf("[warn] %s: cannot write\n", path);
		free(raw);
		return;
	}
	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
	fwrite(sig, 1, 8, f);
	uint8_t ihdr[13] = { 0 };
	put_be32(ihdr, w);
	put_be32(ihdr + 4, h);
	ihdr[8] = 8;
	ihdr[9] = 2;
	png_chunk(f, "IHDR", ihdr, 13);
	const uLong rn = (uLong)h * (w * 3 + 1);
	uLongf zn = compressBound(rn);
	uint8_t *z = malloc(zn);
	compress2(z, &zn, raw, rn, 6);
	png_chunk(f, "IDAT", z, (uint32_t)zn);
	png_chunk(f, "IEND", NULL, 0);
	free(z);
	free(raw);
	fclose(f);
	printf("        %s\n", path);
}
static void previews(const char *dir)
{
	static const char *const cn[HUD_NCORNERS] = { "top-left", "top-right", "bottom-left", "bottom-right" };
	char name[96];
	for (unsigned c = 0; c < HUD_NCORNERS; c++)
		for (unsigned m = 0; m < 2; m++) {
			const unsigned w = m ? 2560 : 1920;
			if (m && c != HUD_TOP_RIGHT)
				continue;
			if (!world(w, 1080, HUD_GRAPH, HUDS_DEFAULT, c, 0))
				return;
			title_on(true, false);
			run_ms(20, true);
			post(NOTIF_T_STORAGE, "USB drive \"ARIEL-GAMES\": 3 games found, 1 already in the library");
			post(NOTIF_T_COPIES, "Title A copied to the USB drive");
			run_ms(400, true);
			snprintf(name, sizeof name, "banner-hud-%s-%u", cn[c], w);
			png_screen(dir, name);
			if (c == HUD_TOP_LEFT && !m) {
				struct home_menu hm;
				hm_init(&hm, "Title A", HUD_GRAPH);
				hm_home(&hm, false, W.now);
				hud_live_menu_set(&live, &hm);
				run_ms(2, true);
				png_screen(dir, "banner-menu-1920");
			}
		}
	if (!world(1920, 1080, HUD_GRAPH, HUDS_DEFAULT, HUD_TOP_LEFT, 0))
		return;
	W.titles = tt;
	W.nt = 1;
	title_on(true, false);
	run_ms(20, true);
	post_title("Trophy unlocked: First Steps");
	run_ms(400, true);
	png_screen(dir, "banner-title-icon-1920");
}

/* 16. the shadow's profile, smooth on both drawings, the two drawings alike (the stepped layers' review, 2026-12-23;
 * every grid height and corner since the review of the 2026-12-23 commit). Three cards (82, 122 and 158 px at 1080 lines: no
 * source line and one message line, two, a source line and two), the HUD at each of its four corners (the banner at
 * each place nb_place gives it), on 1280 x 720, 1920 x 1080, 2560 x 1080, 1920 x 1200 (16:10: the grid 1080 lines,
 * bands top and bottom), 2560 x 1440 and 4096 x 2304, the stand-in atlas baked for each grid's height (atlas_init:
 * the launcher bakes the shadow's texels for its own grid): each drawn alone over white by the launcher's drawing
 * (notif_draw.h nb_scene, the GPU's reference ui_reference_any) and by the HUD thread's (notif_draw8.h nb8_render at
 * the grid's height, as hud_live.h calls it, nb8_blit). Over white a pixel's darkening (255 less its green) is the
 * shadow's alpha in 255ths. Along five lines from the card outward (down and up from its middle column, right and
 * left from its middle row, the diagonal from its bottom-right corner), each to the shadow's box or the screen's edge:
 * never darker outward, and no step between two neighbours over the bound at the grid's height gh (sh_bound):
 *   slope(gh) = 255 A0 / (sigma sqrt (2 pi)),  A0 = .45, sigma = 28 gh / 1080   (the profile's steepest, at the edge)
 *   bound(gh) = floor(slope + 1) + 1
 * the texels rounded once (two neighbours at most slope + 1 apart, whole) and the drawing once more (the GPU's FP16
 * export rounded toward zero, the CPU's 8-bit premultiplied picture and its blit): 4 at 720 lines (slope 2.45), 3 at
 * 1080 (1.63) and 1440 (1.23), 2 at 2304 (0.77). The 8 stepped layers' steps (about 18 at 1080, more at fewer lines)
 * pass it at every height. The two drawings alike: over white and over the ground (the launcher's Aurora), every
 * pixel of the shadow's box on the screen outside the card's rectangle (where the card's own anti-aliasing is not
 * judged) within SH_AGREE per channel: both read the same texel a pixel (shadow.h nb_sh_map), and the shadow is
 * black, so each result is the backdrop times 1 - a8 / 255 rounded once to 8 bits (the GPU's blend after its FP16
 * export, the alpha truncated to 11 bits, under 1/2048; the CPU's nb8_over): a rounding the truncation tips, 1 apart
 * (seen: 0). Controls: NB_CTL_SHADOW_STEPS on both drawings (the stepped layers: not smooth, both); the CPU's alone
 * stepped (not alike). */
#define SH_AGREE    1
#define SH_SCREENS  6
static int sh_bound(unsigned gh)
{
	const double sigma = NB_SHADOW_BLUR / 2.0 * gh / 1080.0;
	const double slope = 255.0 * (NB_SHADOW_A / 100.0) / (sigma * sqrt(2.0 * M_PI));
	return (int)floor(slope + 1.0) + 1;
}
static int sh_dark(uint32_t p) { return 255 - (int)((p >> 8) & 255u); }
static void sh_walk(const uint32_t *px, unsigned w, unsigned h, int x, int y, int dx, int dy, int x1, int y1,
                    int bound, int *worst, unsigned *rises, unsigned *steps)
{
	int prev = -1;
	for (; x >= 0 && y >= 0 && x < (int)w && y < (int)h && (dx <= 0 || x < x1) && (dx >= 0 || x >= x1) &&
	       (dy <= 0 || y < y1) && (dy >= 0 || y >= y1); x += dx, y += dy) {
		const int d = sh_dark(px[(size_t)y * w + (unsigned)x]);
		if (prev >= 0) {
			const int st = d > prev ? d - prev : prev - d;
			*worst = st > *worst ? st : *worst;
			*rises += d > prev;
			*steps += st > bound;
		}
		prev = d;
	}
}
static bool check16_at(unsigned cpu_ctl, char *why, size_t n);
static bool check16(unsigned cpu_ctl, char *why, size_t n)
{
	const bool ok = check16_at(cpu_ctl, why, n);
	if (!atlas_init(1080))          /* the other checks' atlas back */
		return snprintf(why, n, "the stand-in atlas at 1080 lines"), false;
	return ok;
}
static bool check16_at(unsigned cpu_ctl, char *why, size_t n)
{
	static uint32_t gpu[4096 * 2304], cpu[4096 * 2304];
	static struct ui_quad qs[5 * 4096];
	static const unsigned scr[SH_SCREENS][2] = { { 1280, 720 }, { 1920, 1080 }, { 2560, 1080 }, { 1920, 1200 },
	                                             { 2560, 1440 }, { 4096, 2304 } };
	const uint32_t grounds[2] = { 0xFFFFFFFFu, 0xFF000000u | TH->ground.rgb };
	struct notif e[3];
	memset(e, 0, sizeof e);
	for (unsigned i = 0; i < 3; i++) {
		e[i].id = i + 1;
		e[i].kind = NOTIF_RESULT;
		e[i].type = i < 2 ? NOTIF_T_COPIES : NOTIF_T_TITLE;
	}
	snprintf(e[0].title, sizeof e[0].title, "Downloads and Copies");
	snprintf(e[0].text, sizeof e[0].text, "Copy done");
	snprintf(e[1].title, sizeof e[1].title, "Downloads and Copies");
	snprintf(e[1].text, sizeof e[1].text, "Astro Bot copied to console storage");
	snprintf(e[2].source, sizeof e[2].source, "PPSA00009");
	snprintf(e[2].text, sizeof e[2].text, "Astro Bot copied to console storage, and its saved data with it");
	int worst[SH_SCREENS][2], apart = 0, tall[3] = { 0, 0, 0 };
	unsigned rises[2] = { 0, 0 }, steps[2] = { 0, 0 }, lines = 0, unlike = 0, judged = 0, made = 0;
	memset(worst, 0, sizeof worst);
	const unsigned ctl0 = nb_ctl;
	for (unsigned k = 0; k < SH_SCREENS; k++) {
		if (!atlas_init(ui_grid_h(scr[k][0], scr[k][1])))       /* the launcher's atlas for this grid */
			return snprintf(why, n, "the stand-in atlas at %u lines", ui_grid_h(scr[k][0], scr[k][1])), false;
		for (unsigned c = 0; c < HUD_NCORNERS; c++)
			for (unsigned i = 0; i < 3; i++)
				for (unsigned g = 0; g < 2; g++) {
					const unsigned w = scr[k][0], H = scr[k][1], gh = ui_grid_h(w, H);
					const int bound = sh_bound(gh);
					struct nb_box b;
					nb_layout(&uf, w, H, c, &e[i], 0, true, NULL, 0, &b);
					if (k == 1)
						tall[i] = b.y1 - b.y0;
					struct layers L = { { qs, 0, 4096, false, 0, 0 }, { qs + 4096, 0, 4096, false, 0, 0 },
					                    { qs + 2 * 4096, 0, 4096, false, 0, 0 }, { qs + 3 * 4096, 0, 4096, false, 0, 0 } };
					struct ui_list top = { qs + 4 * 4096, 0, 4096, false, 0, 0 };
					for (size_t p = 0; p < (size_t)w * H; p++)
						gpu[p] = cpu[p] = grounds[g];
					nb_scene(&L, &top, &uf, &geom, w, H, &b, 2048u, 0, 0, TH);
					if (L.over.overflow || top.overflow ||
					    ui_reference_any(&L.over, &uf, NULL, 0x65010504u, gpu, w, H, w, NULL, NULL) ||
					    ui_reference_any(&top, NULL, &art, 0x65010504u, gpu, w, H, w, NULL, NULL))
						return snprintf(why, n, "the launcher's reference drawing failed (%u x %u)", w, H), false;
					int pw, ph, r[4];
					nb_ctl = ctl0 | cpu_ctl;
					const bool drawn = nb8_render(pic, &pw, &ph, &b, NULL, &uf, TH, gh);
					nb_ctl = ctl0;
					if (!drawn)
						return snprintf(why, n, "nb8_render refused the box (%u x %u)", w, H), false;
					made++;
					nb8_blit(cpu, w, w, H, pic, pw, ph, b.sx0, b.sy0, 2048u, 0, r);
					if (!g) {       /* over white: the lines */
						const int cx = (b.x0 + b.x1) / 2, cy = (b.y0 + b.y1) / 2;
						const uint32_t *pp[2] = { gpu, cpu };
						for (unsigned d = 0; d < 2; d++) {
							int *wd = &worst[k][d];
							sh_walk(pp[d], w, H, cx, b.y1, 0, 1, 0, b.sy1, bound, wd, &rises[d], &steps[d]);
							sh_walk(pp[d], w, H, cx, b.y0 - 1, 0, -1, 0, b.sy0, bound, wd, &rises[d], &steps[d]);
							sh_walk(pp[d], w, H, b.x1, cy, 1, 0, b.sx1, 0, bound, wd, &rises[d], &steps[d]);
							sh_walk(pp[d], w, H, b.x0 - 1, cy, -1, 0, b.sx0, 0, bound, wd, &rises[d], &steps[d]);
							sh_walk(pp[d], w, H, b.x1, b.y1, 1, 1, b.sx1, b.sy1, bound, wd, &rises[d], &steps[d]);
						}
						lines += 5;
					}
					for (int y = b.sy0 > 0 ? b.sy0 : 0; y < b.sy1 && y < (int)H; y++)
						for (int x = b.sx0 > 0 ? b.sx0 : 0; x < b.sx1 && x < (int)w; x++) {
							if (x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1)
								continue;
							const uint32_t a = gpu[(size_t)y * w + (unsigned)x], q = cpu[(size_t)y * w + (unsigned)x];
							int m = 0;
							for (unsigned sh = 0; sh < 24; sh += 8) {
								const int dd = (int)(a >> sh & 255u) - (int)(q >> sh & 255u);
								m = (dd < 0 ? -dd : dd) > m ? (dd < 0 ? -dd : dd) : m;
							}
							judged++;
							unlike += m > SH_AGREE;
							apart = m > apart ? m : apart;
						}
				}
	}
	char per[400] = "";
	size_t o = 0;
	for (unsigned k = 0; k < SH_SCREENS && o < sizeof per; k++)
		o += (size_t)snprintf(per + o, sizeof per - o, "%s%ux%u (grid %u) bound %d, largest %d / %d", k ? "; " : "",
		                      scr[k][0], scr[k][1], ui_grid_h(scr[k][0], scr[k][1]),
		                      sh_bound(ui_grid_h(scr[k][0], scr[k][1])), worst[k][0], worst[k][1]);
	snprintf(why, n, "%u drawings each (cards %d, %d and %d px at 1080), %u lines: launcher / HUD thread steps per "
	         "screen: %s; rises %u / %u, steps over the bound %u / %u; alike: %u pixels judged, %u more than %d apart "
	         "(the most %d)", made, tall[0], tall[1], tall[2], lines, per, rises[0], rises[1], steps[0], steps[1], judged,
	         unlike, SH_AGREE, apart);
	return !rises[0] && !steps[0] && !rises[1] && !steps[1] && !unlike && lines;
}

int main(int argc, char **argv)
{
	const char *png_dir = NULL;
	for (int i = 1; i < argc; i++)
		if (!strcmp(argv[i], "--png") && i + 1 < argc)
			png_dir = argv[++i];
	if (!load_font(&hf, "font/hud.afn", "font/hud.r8", true) || !load_font(&uf, "font/ui.afn", "font/ui.r8", false)) {
		expect(false, "the fonts: font/hud.afn, font/ui.afn and their atlases (run from shell/ after make)");
		return 1;
	}
	if (!atlas_init(1080)) {
		expect(false, "the stand-in atlas");
		return 1;
	}
	char why[1200], what[1400];
	printf("== the notification banner over a running title (sdk/PROPOSAL-notifications.md step 4)\n");
	bool ok = check1(false, why, sizeof why);
	snprintf(what, sizeof what, "1. a pop-up over the title drawn in the HUD thread's layer, the HUD composed apart: %s", why);
	expect(ok, what);
	ok = check2(0, why, sizeof why);
	snprintf(what, sizeof what, "2. a type set Not during games kept, unseen, not drawn; another drawn and seen: %s", why);
	expect(ok, what);
	ok = check3(0, why, sizeof why);
	snprintf(what, sizeof what, "3. Allow Pop-Up off over the title: kept, unseen, not drawn: %s", why);
	expect(ok, what);
	ok = check4(why, sizeof why);
	snprintf(what, sizeof what, "4. the banner never meets the HUD (every corner, size, mode): %s", why);
	expect(ok, what);
	ok = check5(0, why, sizeof why);
	snprintf(what, sizeof what, "5. the Home menu over the banner, the banner alone once it closes: %s", why);
	expect(ok, what);
	ok = check6(0, why, sizeof why);
	snprintf(what, sizeof what, "6. the banner over a title's keyboard, the HUD hidden under the keyboard: %s", why);
	expect(ok, what);
	ok = check7(0, false, why, sizeof why);
	snprintf(what, sizeof what, "7. a pop-up crossing the title's start goes on, whole, ends at its own end, seen: %s", why);
	expect(ok, what);
	ok = check8(0, true, false, why, sizeof why);
	snprintf(what, sizeof what, "8a. a Not during games pop-up up at the title's start ends unseen, kept: %s", why);
	expect(ok, what);
	ok = check8(0, false, false, why, sizeof why);
	snprintf(what, sizeof what, "8b. no layer for the banner over the title: the pop-up ends unseen, kept: %s", why);
	expect(ok, what);
	ok = check9(0, why, sizeof why);
	snprintf(what, sizeof what, "9. once per vblank period while it moves, none at rest, only its rectangle written: %s", why);
	expect(ok, what);
	ok = check10(0, why, sizeof why);
	snprintf(what, sizeof what, "10. the thread never waits for the hand-overs' mutex: %s", why);
	expect(ok, what);
	ok = check11(why, sizeof why);
	snprintf(what, sizeof what, "11. the icon by the source over a title: the title's own (the launcher's scaled card), the system's type icon: %s", why);
	expect(ok, what);
	ok = check12(why, sizeof why);
	snprintf(what, sizeof what, "12. the loop hands the banner over once per change, never on a turn with no change: %s", why);
	expect(ok, what);
	ok = check13(why, sizeof why);
	snprintf(what, sizeof what, "13. above 2160 lines a title's post shows the empty square: %s", why);
	expect(ok, what);
	ok = check14(0, why, sizeof why);
	snprintf(what, sizeof what, "14. a pop-up the HUD thread never drew ends unseen, kept: %s", why);
	expect(ok, what);
	ok = check15(false, why, sizeof why);
	snprintf(what, sizeof what, "15. the Home cue over a title: the hint row's disc and 1 px ring at the cue's box: %s", why);
	expect(ok, what);
	ok = check16(0, why, sizeof why);
	snprintf(what, sizeof what, "16. the shadow smooth on both drawings, never darker outward, the two alike: %s", why);
	expect(ok, what);
	ok = check17(why, sizeof why);
	snprintf(what, sizeof what, "17. a package's end over a title: the installed game's picture, a failure's triangle: %s", why);
	expect(ok, what);

	printf("== controls (each check must fail)\n");
#define CONTROL(call, name) do { const bool c_ = (call); printf("        %s: %s\n", name, why); \
		expect(!c_, "control: " name " is seen"); } while (0)
	CONTROL(check1(true, why, sizeof why), "the loop of step 2, nothing handed over a title");
	CONTROL(check2(NOTIF_CTL_QUIET_BLIND, why, sizeof why), "the type's Not during games ignored (NOTIF_CTL_QUIET_BLIND)");
	CONTROL(check3(NOTIF_CTL_POPUP_ALWAYS, why, sizeof why), "Allow Pop-Up ignored (NOTIF_CTL_POPUP_ALWAYS)");
	nb_ctl = NB_CTL_HUD_BLIND;
	CONTROL(check4(why, sizeof why), "the default place whatever the HUD's corner (NB_CTL_HUD_BLIND)");
	nb_ctl = NB_CTL_HUD_OFF_NONE;
	CONTROL(check4(why, sizeof why), "the default place when the HUD is off (NB_CTL_HUD_OFF_NONE)");
	nb_ctl = 0;
	CONTROL(check5(HUD_LIVE_CTL_NB_OVER_MENU, why, sizeof why), "the banner over the menu (HUD_LIVE_CTL_NB_OVER_MENU)");
	CONTROL(check6(HUD_LIVE_CTL_NB_UNDER_DLG, why, sizeof why), "the banner under the keyboard (HUD_LIVE_CTL_NB_UNDER_DLG)");
	CONTROL(check7(0, true, why, sizeof why), "the loop handing it as a new pop-up from the title's start");
	CONTROL(check7(HUD_LIVE_CTL_NB_STAYS, false, why, sizeof why), "the banner left at its end (HUD_LIVE_CTL_NB_STAYS)");
	CONTROL(check8(NOTIF_CTL_QUIET_KEEPS, true, false, why, sizeof why),
	        "the quiet type's pop-up left to run out and called seen (NOTIF_CTL_QUIET_KEEPS)");
	CONTROL(check8(0, false, true, why, sizeof why), "step 2's loop, no quiet types with no layer");
	CONTROL(check9(HUD_LIVE_CTL_NB_EVERY, why, sizeof why), "a drawing at every turn (HUD_LIVE_CTL_NB_EVERY)");
	CONTROL(check9(HUD_LIVE_CTL_NB_WHOLE, why, sizeof why), "the whole screen written (HUD_LIVE_CTL_NB_WHOLE)");
	CONTROL(check10(HUD_LIVE_CTL_MU_LOCK, why, sizeof why), "the turn waiting for the mutex (HUD_LIVE_CTL_MU_LOCK)");
	nb_ctl = NB_CTL_ICON_DROP;
	CONTROL(check11(why, sizeof why), "the title's icon not handed: the empty square (NB_CTL_ICON_DROP)");
	nb_ctl = NB_CTL_HAND_EVERY;
	CONTROL(check12(why, sizeof why), "handed over at every turn (NB_CTL_HAND_EVERY)");
	nb_ctl = NB_CTL_NO_MARK;
	CONTROL(check13(why, sizeof why), "no mark drawn in the column (NB_CTL_NO_MARK)");
	nb_ctl = 0;
	CONTROL(check14(NOTIF_CTL_SEEN_UNDRAWN, why, sizeof why), "seen at its end whatever was drawn (NOTIF_CTL_SEEN_UNDRAWN)");
	CONTROL(check15(true, why, sizeof why), "the house drawn alone: the cue's box outside it the plate's");
	nb_ctl = NB_CTL_SHADOW_STEPS;
	CONTROL(check16(0, why, sizeof why), "the 8 stepped layers on both drawings (NB_CTL_SHADOW_STEPS)");
	nb_ctl = NB_CTL_WARN_BLIND;
	CONTROL(check17(why, sizeof why), "a failure under its type's icon (NB_CTL_WARN_BLIND)");
	nb_ctl = 0;
	CONTROL(check16(NB_CTL_SHADOW_STEPS, why, sizeof why), "the HUD thread's drawing alone stepped (NB_CTL_SHADOW_STEPS)");
	if (png_dir) {
		printf("== previews (a stand-in title, the HUD at level 3, Medium)\n");
		previews(png_dir);
	}
	printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
	return fails ? 1 : 0;
}
