/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the notification banner drawn on the CPU, for the HUD thread's layer over a running
 * title (sdk/PROPOSAL-notifications.md step 4, option 5A). The UI track's file.
 *
 * The banner is the same box as on the launcher's screens (launcher/notif_box.h struct nb_box, laid out by the loop
 * with notif_draw.h nb_layout: the place, the lines, the shadow's box); this file only draws it, on the CPU, as the
 * HUD and the Home menu are drawn over a title (launcher/canvas.h's 8-bit mode, premultiplied ARGB8888): no GPU work
 * beside the title's (the author's rule of 2026-11-17, launcher/hud_live.h).
 *
 *   nb8_render(pic, &pw, &ph, b, ic, f, th, h)  the banner whole (alpha 2048, in place) into pic, a picture of its
 *                                              shadow's outer box (b->sx0..sx1 x b->sy0..sy1, pw x ph, at most
 *                                              NB8_PIC_W x NB8_PIC_H; false when larger: none drawn); once per box;
 *                                              ic the title's icon handed with the box (NULL or ic->px 0: none)
 *   struct nb8_icon                            a title's icon, b->mark_px square, straight RGBA8 (the atlas's texels)
 *   nb8_blit(dst, pitch, w, h, pic, pw, ph, x, y, a, dx, r)  the picture over dst at (x + dx, y), alpha a (0..2048),
 *                                              clipped to w x h; r[4] the rectangle written (x0, y0, x1, y1)
 *
 * The motion (in, a 24 px slide from the side with a fade; out, a fade: notif_box.h nb_motion) is the picture moved and
 * faded as one (group opacity), so a motion frame is a copy, not a drawing: the CPU makes the picture once per box and
 * the time moves it (the author's rule of 2026-11-18, "the CPU makes data once"). The launcher's GPU drawing fades
 * each quad on its own (notif_draw.h nb_scene, the shadow cut under the card so they do not overlap): the same picture
 * at rest, its text's edges within a fade step during the 360 ms of motion.
 *
 * What it draws, after nb_scene:
 *   - the shadow (DESIGN/foundations.md Floating glass): the same profile as the launcher's atlas holds
 *     (launcher/shadow.h, its bytes made once per height here, nb8_sh_table), each pixel of the shadow's box the texel
 *     the GPU's nine quads give it (shadow.h nb_sh_map), black at that alpha, cut under the card (times one less the
 *     card's coverage); the control NB_CTL_SHADOW_STEPS draws the 8 stepped layers of before;
 *   - the card: the toast's opaque glass (home.h toast_fill: glass-strong over the ground, alpha 1) with the menu's
 *     radius (page_shapes.h PS_MENU, 22 px at 1080 lines) and its b->bd px edge in `line`;
 *   - the icon: a system notification's type icon baked here from the same geometry as the atlas's (icons.h
 *     icon_inside, usb_sign.h usb_inside, page_shapes.h ps_inside; 4 x 4 samples a pixel, as the atlas), in ink. A
 *     title's own notification (NB_MARK_CARD) draws the title's icon handed with the box (struct nb8_icon: the
 *     launcher's 64 px scaled Storage card, its texels copied once by the loop at the hand-over, launcher/notif_live.h
 *     nb_title_icon), each pixel its colour at its alpha over the glass, as the launcher's quad blends it; with no
 *     icon handed (a title the library lacks, one with no icon0) the empty square in `line` (6 px corner), as the
 *     launcher's. The HUD thread never reads the launcher's atlas;
 *   - the source line in Label (tide-dim; none when the box has none: a system post's line that only repeats its
 *     type's name), the message's lines in Body (ink), "+N" in tide-dim, the launcher's atlas;
 *   - the Home cue when the box has one (nb_show_cue: on since step 5): the hint row's prompt, its disc in glass-strong
 *     and its 1 px ring in `line` (launcher/prompt.h prompt_inside, the atlas's geometry and samples), the house
 *     (icons.h ICON_HOME) in ink centred in it, right of "+N" in one cluster.
 *
 * Header-only, no device; host test: shell/notif_live_test.
 */
#ifndef ARIEL_LAUNCHER_NOTIF_DRAW8_H
#define ARIEL_LAUNCHER_NOTIF_DRAW8_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "canvas.h"
#include "icons.h"
#include "layout.h"
#include "notif_box.h"
#include "page_shapes.h"
#include "prompt.h"
#include "shadow.h"
#include "usb_sign.h"

#define NB8_PIC_W 1800          /* the picture's bound: the tallest card and its shadow are 1508 x 532 at 3840 x 2160,
                                 * past it from about 2580 lines at 16:9 (2010 x 655 at 5120 x 2880: not drawn) */
#define NB8_PIC_H 720
#define NB8_SAMPLES 4           /* the icons' samples a pixel side (library.h bakes the atlas with 4) */
#define NB8_ICON_MAX 128        /* the icon's column at 2160 lines (notif_draw.h NB_MARK 64 at 1080) */

/* A title's icon handed with the box: px x px texels of the launcher's atlas (straight RGBA8, rows packed), px the
 * box's mark_px; px 0: none (the empty square). */
struct nb8_icon {
	unsigned px;
	uint8_t rgba[NB8_ICON_MAX * NB8_ICON_MAX * 4];
};

/* The shadow's profile (launcher/shadow.h nb_sh_quad: the bytes the launcher's atlas holds) for a grid of `lines`,
 * made once per height in the HUD thread (the CPU makes data once; the thread never reads the launcher's atlas).
 * Returns its k, 0 when none (past NB8_SH_KMAX, above about 2900 lines, or out of memory). */
#define NB8_SH_KMAX 400
static struct { unsigned lines; int k; uint8_t q[(NB8_SH_KMAX + 1) * (NB8_SH_KMAX + 1)]; } nb8_sh;
static inline int nb8_sh_table(unsigned lines)
{
	if (nb8_sh.lines == lines && nb8_sh.k)
		return nb8_sh.k;
	const struct nb_sh g = nb_sh_for(lines);
	nb8_sh.lines = lines;
	nb8_sh.k = g.k <= NB8_SH_KMAX && !nb_sh_quad(&g, nb8_sh.q) ? g.k : 0;
	return nb8_sh.k;
}

/* A token's straight colour at alpha a (home_menu_draw.h hmd_tok's) */
static inline struct cv_rgba nb8_tok(struct ui_tok t, float a)
{
	return (struct cv_rgba){ (t.rgb >> 16 & 0xff) / 255.0f, (t.rgb >> 8 & 0xff) / 255.0f, (t.rgb & 0xff) / 255.0f,
	                         a * t.a100 / 100.0f };
}

/* The toast's opaque glass (home.h toast_fill): glass-strong over the ground, each channel rounded, alpha 1. */
static inline struct cv_rgba nb8_glass(const struct ui_theme *th)
{
	float o[3];
	const unsigned a = th->glass_strong.a100;
	for (unsigned i = 0; i < 3; i++) {
		const unsigned sh = 16 - 8 * i, c = (th->glass_strong.rgb >> sh) & 255u, gr = (th->ground.rgb >> sh) & 255u;
		o[i] = (float)((c * a + gr * (100u - a) + 50u) / 100u) / 255.0f;
	}
	return (struct cv_rgba){ o[0], o[1], o[2], 1.0f };
}

/* Is (u, v), px from the icon's top-left, inside mark k drawn px square on a screen h lines tall? */
static inline int nb8_mark_in(unsigned mark, unsigned px, unsigned h, double u, double v)
{
	const double s = h / 1080.0;
	switch (mark) {
	case NB_MARK_DOWNLOAD: return icon_inside(ICON_DOWNLOAD, u * ICON_VIEW / px, v * ICON_VIEW / px);
	case NB_MARK_GEAR: return icon_inside(ICON_GEAR, u * ICON_VIEW / px, v * ICON_VIEW / px);
	case NB_MARK_DOCUMENT: return icon_inside(ICON_DOCUMENT, u * ICON_VIEW / px, v * ICON_VIEW / px);
	case NB_MARK_TROPHY: return icon_inside(ICON_TROPHY, u * ICON_VIEW / px, v * ICON_VIEW / px);
	case NB_MARK_WARN: return icon_inside(ICON_WARNING, u * ICON_VIEW / px, v * ICON_VIEW / px);
	case NB_MARK_USB: return usb_inside(USB_K_ICON, u / s, v / s);
	case NB_MARK_INFO: return ps_inside(PS_INFO, ps_w_px(PS_INFO, h) / s, u / s, v / s);
	case NB_MARK_POWER: return ps_inside(PS_POWER, ps_w_px(PS_POWER, h) / s, u / s, v / s);
	case NB_MARK_TRI: return ps_inside(PS_TRI, ps_w_px(PS_TRI, h) / s, u / s, v / s);
	default: return 0;
	}
}

/* The type icon (or the cue's house: ICON_HOME as mark ~0u) baked at (x, y), w x hh px, blended in col. */
static inline void nb8_icon(struct canvas *c, unsigned mark, int x, int y, unsigned w, unsigned hh, unsigned h,
                            const struct cv_rgba *col)
{
	const unsigned n = NB8_SAMPLES, nn = n * n;
	for (unsigned j = 0; j < hh; j++)
		for (unsigned i = 0; i < w; i++) {
			unsigned in = 0;
			for (unsigned q = 0; q < n; q++)
				for (unsigned p = 0; p < n; p++) {
					const double u = i + (2 * p + 1) / (2.0 * n), v = j + (2 * q + 1) / (2.0 * n);
					in += (unsigned)(mark == ~0u ? icon_inside(ICON_HOME, u * ICON_VIEW / w, v * ICON_VIEW / w)
					                             : nb8_mark_in(mark, w, h, u, v));
				}
			if (in)
				cv_blend(c, x + (int)i, y + (int)j, col, (float)((255u * in + nn / 2) / nn) / 255.0f);
		}
}

static inline bool nb8_render(uint32_t *pic, int *pw, int *ph, const struct nb_box *b, const struct nb8_icon *ic,
                              const struct ui_font *f, const struct ui_theme *th, unsigned h)
{
	const int w = b->sx1 - b->sx0, hh = b->sy1 - b->sy0;
	*pw = *ph = 0;
	if (w <= 0 || hh <= 0 || w > NB8_PIC_W || hh > NB8_PIC_H)
		return false;
	*pw = w;
	*ph = hh;
	memset(pic, 0, (size_t)w * (size_t)hh * 4u);
	struct canvas c = { .px8 = pic, .pitch8 = (unsigned)w, .w = (unsigned)w, .h = (unsigned)hh, .font = f,
	                    .ox = -b->sx0, .oy = -b->sy0 };
	cv_text_reset(&c);
	const float cw = (float)(b->x1 - b->x0), ch = (float)(b->y1 - b->y0);
	float r = (float)ps_h_px(PS_MENU, h) / 2.0f;
	r = r > cw / 2 ? cw / 2 : r > ch / 2 ? ch / 2 : r;
	/* the shadow, cut under the card: the profile's texel a pixel (shadow.h nb_sh_map, the GPU's nine quads) */
	const struct cv_rgba black = { 0, 0, 0, 1.0f };
	const bool steps = (nb_ctl & NB_CTL_SHADOW_STEPS) != 0;
	const int sk = b->sh_n && !steps ? nb8_sh_table(h) : 0;
	const int ox0 = b->x0 - b->sh_ext, oy0 = b->y0 + b->sh_dy - b->sh_ext, obw = b->x1 - b->x0 + 2 * b->sh_ext,
	          obh = b->y1 - b->y0 + 2 * b->sh_ext;
	for (int y = b->sy0; y < b->sy1 && b->sh_n && (steps || sk > 0); y++)
		for (int x = b->sx0; x < b->sx1; x++) {
			const float px = x + 0.5f, py = y + 0.5f;
			const float card = cv_rrect_cov(px, py, (float)b->x0, (float)b->y0, cw, ch, r);
			if (card >= 1.0f)
				continue;
			if (!steps) {
				const int u = x - ox0, v = y - oy0;
				if (u < 0 || v < 0 || u >= obw || v >= obh)
					continue;
				const uint8_t a8 = nb_sh_texel(nb8_sh.q, sk, nb_sh_map(u, obw, sk), nb_sh_map(v, obh, sk));
				if (a8)
					cv_blend(&c, x, y, &black, a8 / 255.0f * (1.0f - card));
				continue;
			}
			float t = 1.0f;
			for (unsigned k = 0; k < NB_SHADOW_LAYERS; k++) {
				const float e = (float)b->sh_e[k], lw = cw + 2 * e, lh = ch + 2 * e;
				float lr = r + e;
				lr = lr > lw / 2 ? lw / 2 : lr > lh / 2 ? lh / 2 : lr;
				if (lw <= 0 || lh <= 0)
					continue;
				t *= 1.0f - b->sh_a * cv_rrect_cov(px, py, b->x0 - e, b->y0 + b->sh_dy - e, lw, lh, lr < 0 ? 0 : lr);
			}
			cv_blend(&c, x, y, &black, (1.0f - t) * (1.0f - card));
		}
	/* the card and its edge */
	const struct cv_rgba glass = nb8_glass(th), line = nb8_tok(th->line, 1.0f), ink = nb8_tok(th->ink, 1.0f),
	                     dim = nb8_tok(th->dim, 1.0f);
	const float bd = (float)(b->bd > 0 ? b->bd : 1);
	for (int y = b->y0; y < b->y1; y++)
		for (int x = b->x0; x < b->x1; x++) {
			const float px = x + 0.5f, py = y + 0.5f;
			const float out = cv_rrect_cov(px, py, (float)b->x0, (float)b->y0, cw, ch, r);
			const float in = cv_rrect_cov(px, py, b->x0 + bd, b->y0 + bd, cw - 2 * bd, ch - 2 * bd, r - bd > 0 ? r - bd : 0);
			cv_blend(&c, x, y, &glass, out);
			cv_blend(&c, x, y, &line, out - in);
		}
	/* the icon */
	if (b->mark == NB_MARK_CARD && ic && ic->px && (int)ic->px == b->mark_px) {
		for (int j = 0; j < b->mark_px; j++)     /* the title's icon: each texel at its alpha (the quad's art 1,1,1,1) */
			for (int i = 0; i < b->mark_px; i++) {
				const uint8_t *t = ic->rgba + ((size_t)j * ic->px + (unsigned)i) * 4;
				const struct cv_rgba col = { t[0] / 255.0f, t[1] / 255.0f, t[2] / 255.0f, 1.0f };
				cv_blend(&c, b->mark_x + i, b->mark_y + j, &col, t[3] / 255.0f);
			}
	} else if (b->mark == NB_MARK_CARD) {
		const float ir = (float)ps_h_px(PS_DOT, h) / 2.0f, m = (float)b->mark_px;
		for (int j = 0; j < b->mark_px; j++)
			for (int i = 0; i < b->mark_px; i++)
				cv_blend(&c, b->mark_x + i, b->mark_y + j, &line, cv_rrect_cov(i + 0.5f, j + 0.5f, 0, 0, m, m, ir));
	} else if (b->mark != NB_MARK_NONE) {
		unsigned iw, ih;
		switch (b->mark) {
		case NB_MARK_USB: iw = ih = usb_px(USB_K_ICON, h); break;
		case NB_MARK_INFO: iw = ps_w_px(PS_INFO, h); ih = ps_h_px(PS_INFO, h); break;
		case NB_MARK_POWER: iw = ps_w_px(PS_POWER, h); ih = ps_h_px(PS_POWER, h); break;
		case NB_MARK_TRI: iw = ps_w_px(PS_TRI, h); ih = ps_h_px(PS_TRI, h); break;
		default: iw = ih = icon_px(h); break;
		}
		nb8_icon(&c, b->mark, b->mark_x + (b->mark_px - (int)iw) / 2, b->mark_y + (b->mark_px - (int)ih) / 2, iw, ih, h,
		         &ink);
	}
	/* the lines, "+N", the cue */
	cv_text(&c, NB_SRC_STYLE, b->l1_x, b->l1_base, b->l1, b->l1_dim ? &dim : &ink);
	for (unsigned i = 0; i < b->l2n && i < NB_MSG_LINES; i++)
		cv_text(&c, NB_MSG_STYLE, b->l2_x, b->l2_base[i], b->l2[i], &ink);
	if (b->cnt[0])
		cv_text(&c, NB_SRC_STYLE, b->cnt_x, b->cnt_base, b->cnt, &dim);
	if (b->cue_px > 0) {        /* the hint row's prompt (launcher/prompt.h's disc and 1 px ring), the house in ink */
		const struct cv_rgba strong = nb8_tok(th->glass_strong, 1.0f);
		const int pp = (int)prompt_px(h);
		const double s = h / 1080.0;
		for (int j = 0; j < pp; j++)
			for (int i = 0; i < pp; i++) {
				unsigned kd = 0, kb = 0;
				for (unsigned q = 0; q < NB8_SAMPLES; q++)
					for (unsigned p = 0; p < NB8_SAMPLES; p++) {
						const double u = (i + (2 * p + 1) / (2.0 * NB8_SAMPLES)) / s,
						             v = (j + (2 * q + 1) / (2.0 * NB8_SAMPLES)) / s;
						kd += (unsigned)prompt_inside(PROMPT_DISC, u, v);
						kb += (unsigned)prompt_inside(PROMPT_BORDER, u, v);
					}
				const unsigned nn = NB8_SAMPLES * NB8_SAMPLES;
				if (kd)
					cv_blend(&c, b->cue_x + i, b->cue_y + j, &strong, (float)((255u * kd + nn / 2) / nn) / 255.0f);
				if (kb)
					cv_blend(&c, b->cue_x + i, b->cue_y + j, &line, (float)((255u * kb + nn / 2) / nn) / 255.0f);
			}
		const int io = (b->cue_px - b->cue_ipx) / 2;
		nb8_icon(&c, ~0u, b->cue_x + io, b->cue_y + io, (unsigned)b->cue_ipx, (unsigned)b->cue_ipx, h, &ink);
	}
	return true;
}

/* One premultiplied pixel p at alpha a (0..2048) over d, each channel rounded once. */
static inline uint32_t nb8_over(uint32_t p, unsigned a, uint32_t d)
{
	if (a >= 2048u && (p >> 24) == 255u)
		return p;
	const uint32_t pa = ((p >> 24) * a + 1024u) >> 11, ia = 255u - pa;
	uint32_t out = 0;
	for (unsigned sh = 0; sh < 32; sh += 8) {
		const uint32_t v = (((p >> sh & 0xffu) * a + 1024u) >> 11) + ((d >> sh & 0xffu) * ia + 127u) / 255u;
		out |= (v > 255u ? 255u : v) << sh;
	}
	return out;
}

static inline void nb8_blit(uint32_t *dst, unsigned pitch, unsigned w, unsigned h, const uint32_t *pic, int pw, int ph,
                            int x, int y, unsigned a, int dx, int r[4])
{
	int x0 = x + dx, y0 = y, x1 = x0 + pw, y1 = y0 + ph;
	x0 = x0 < 0 ? 0 : x0;
	y0 = y0 < 0 ? 0 : y0;
	x1 = x1 > (int)w ? (int)w : x1;
	y1 = y1 > (int)h ? (int)h : y1;
	r[0] = x0, r[1] = y0, r[2] = x1 > x0 ? x1 : x0, r[3] = y1 > y0 ? y1 : y0;
	if (!a)
		return;
	for (int yy = y0; yy < y1; yy++) {
		const uint32_t *s = pic + (size_t)(yy - y) * (size_t)pw - (x + dx);
		uint32_t *d = dst + (size_t)yy * pitch;
		for (int xx = x0; xx < x1; xx++)
			if (s[xx])
				d[xx] = nb8_over(s[xx], a, d[xx]);
	}
}

#endif
