/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the light shafts over the backdrop (the shafts step of the UI series, TODO/part1-phase7-ui-design-b.md; DESIGN.md "the
 * water": straight, parallel shafts from the surface, brightest under it and fading with depth, only their
 * strength breathes). Header-only: used by the launcher (launcher/ui_gpu.h draws them) and shell/ui_layout_test.
 *
 * What the prototype draws (shell/design/home.html, #shafts and drawCaustics()):
 *   a WebGL canvas of 480 x 270 stretched over the window, filter blur(6px), mix-blend-mode screen, opacity .9, over
 *   .bg and .depth and under .scrim (the DOM order); body.page #shafts opacity .3; per pixel (uv from the bottom)
 *     depth = 1 - uv.y, x = uv.x * 16/9 + depth * .32
 *     v = beam(x, 7.0, 0.4, .37, 6) .9 + beam(x, 11.3, 2.1, .53, 10) .7 + beam(x, 3.1, 4.0, .23, 4) .6
 *       + beam(x, 17.9, 5.2, .71, 14) .4,   beam = pow(.5 + .5 sin(x f + ph), sharp) (.55 + .45 sin(t w + 3.1 ph))
 *     fall = exp(-2.8 depth) smoothstep(1.05, .2, depth), surface = .35 exp(-40 depth)
 *     colour = --water (Aurora 120, 235, 215) x (v fall .42 + surface), clamped (the canvas is 8-bit)
 * What the launcher draws: the same function at every pixel of the screen, at its centre, with x measured in screen
 * heights (the prototype's 16:9 stage; a wider screen shows more beams, as the prototype's wider window does), on
 * the GPU (shell/ui_shafts.frag): each frame the CPU turns the time into the four strengths (shafts_breath: the
 * phases wrapped in double, so hours of running lose nothing) and writes them with the rest into a 64-byte uniform
 * buffer. Not drawn: the 480 x 270 resolution and the blur(6px) (the function is smooth: measured against the
 * prototype in shell/README, the shafts step), the 420 ms opacity transition to the page (the motion step), reduced
 * motion (no such setting yet: the motion step).
 *
 * The order: the blurred frame (launcher/backdrop.h) already holds .scrim, which the prototype puts over the
 * shafts. Two passes of fixed blending give screen-then-scrim exactly (shell/ui_shafts.frag): pass 0 d' (1 - s)
 * (ZERO, ONE_MINUS_SRC_COLOR), pass 1 + s (1 - a (1 - g)) (ONE, ONE), a the scrim's alpha on the line and g the
 * ground. On the title page the scrim leaves the blurred picture (launcher/backdrop.h back_look_page: .scrim's opacity
 * 1 - f, f the page's sweep; page_scrim is drawn after the shafts): a is the scrim's times 1 - f.
 */
#ifndef ARIEL_LAUNCHER_SHAFTS_H
#define ARIEL_LAUNCHER_SHAFTS_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include "../../tests/graphics/blend_ref.h"

#define SHAFTS_SLANT    .32f    /* x moves .32 screen heights over the screen's depth */
#define SHAFTS_OPACITY  .9      /* #shafts opacity */
#define SHAFTS_PAGE     .3      /* body.page #shafts opacity (measured: .3, not .3 of .9: page-back-1920.txt) */

/* The four beams: frequency, phase, breathing rate (per second), sharpness, weight (the shader holds the first,
 * second and fourth; the CPU the rate and the weight). */
static const struct { float f, ph; double w; float sharp; double weight; } shafts_beam[4] = {
	{ 7.0f, 0.4f, .37, 6.0f, .9 }, { 11.3f, 2.1f, .53, 10.0f, .7 }, { 3.1f, 4.0f, .23, 4.0f, .6 },
	{ 17.9f, 5.2f, .71, 14.0f, .4 },
};

/* The uniform buffer (std140: four vec4, shell/ui_shafts.frag). */
struct shafts_ubo {
	float res[4];           /* the height, 1 / height, the slant, the opacity */
	float beam[4];          /* each beam's strength this frame times its weight */
	float tint[4];          /* the water's colour; [3]: 1 with the scrim, 0 without */
	float ground[4];        /* the scrim's ground */
};

/* Each beam's strength at t seconds, times its weight: .55 + .45 sin(t w + 3.1 ph), the angle wrapped in double. */
static inline void shafts_breath(double t, float beam[4])
{
	for (unsigned i = 0; i < 4; i++) {
		const double a = fmod(t * shafts_beam[i].w, 2 * M_PI) + 3.1 * (double)shafts_beam[i].ph;
		beam[i] = (float)(shafts_beam[i].weight * (.55 + .45 * sin(a)));
	}
}

/* The opacity of a frame: the prototype's .9 off the page, .3 on it, between them at the page's sweep factor f
 * (launcher/backdrop.h back_sweep_at: 420 ms, as #shafts' transition), faded out with the section when a title starts
 * (launch_a, k / 2048: the launch screen shows the title's art alone). */
static inline float shafts_opacity(float f, unsigned launch_a)
{
	const double o = SHAFTS_OPACITY + (SHAFTS_PAGE - SHAFTS_OPACITY) * f;
	return (float)(o * (2048u - (launch_a > 2048u ? 2048u : launch_a)) / 2048.0);
}

/* scrim: the share of .scrim in the backdrop under the shafts (1 off the page, 1 - f in the sweep, 0 on the page). */
static inline void shafts_ubo_make(struct shafts_ubo *u, unsigned h, float opacity, float scrim, const float beam[4],
                                   uint32_t water, uint32_t ground)
{
	u->res[0] = (float)h;
	u->res[1] = 1.0f / (float)h;
	u->res[2] = SHAFTS_SLANT;
	u->res[3] = opacity;
	for (unsigned i = 0; i < 4; i++)
		u->beam[i] = beam[i];
	for (unsigned c = 0; c < 3; c++) {
		u->tint[c] = (float)((water >> (16 - 8 * c)) & 255) / 255.0f;
		u->ground[c] = (float)((ground >> (16 - 8 * c)) & 255) / 255.0f;
	}
	u->tint[3] = scrim;
	u->ground[3] = 0.0f;
}

/* The scrim's alpha at depth t (launcher/backdrop.h's stops: 45 % at 0, 25 % at .30, 72 % at .72, 100 % at 1). */
static inline float shafts_scrim(float t)
{
	if (t < 0.30f)
		return 0.45f + (0.25f - 0.45f) * (t / 0.30f);
	if (t < 0.72f)
		return 0.25f + (0.72f - 0.25f) * ((t - 0.30f) / 0.42f);
	const float u = (t - 0.72f) / 0.28f;
	return 0.72f + (1.0f - 0.72f) * (u < 1.0f ? u : 1.0f);
}

static inline float shafts_clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

/* What the pixel shader exports at pixel (x, y), pass 0 or 1, in float as the shader computes it. */
static inline void shafts_px(const struct shafts_ubo *u, unsigned x, unsigned y, unsigned pass, float s[3])
{
	const float depth = ((float)y + 0.5f) * u->res[1];
	const float xx = ((float)x + 0.5f) * u->res[1] + depth * u->res[2];
	float v = 0.0f;
	for (unsigned i = 0; i < 4; i++)
		v += powf(0.5f + 0.5f * sinf(xx * shafts_beam[i].f + shafts_beam[i].ph), shafts_beam[i].sharp) * u->beam[i];
	const float k = shafts_clamp01((depth - 1.05f) / (0.2f - 1.05f));
	const float fall = expf(-depth * 2.8f) * (k * k * (3.0f - 2.0f * k));
	const float surface = expf(-depth * 40.0f) * 0.35f;
	const float a = pass ? u->tint[3] * shafts_scrim(depth) : 0.0f;
	for (unsigned c = 0; c < 3; c++) {
		s[c] = u->res[3] * shafts_clamp01(u->tint[c] * (v * fall * 0.42f + surface));
		if (pass)
			s[c] *= 1.0f - a * (1.0f - u->ground[c]);
	}
}

/* The two passes' CB_BLEND0_CONTROL equations (shell/ui_shafts.frag): pass 0 ZERO, ADD, ONE_MINUS_SRC_COLOR; pass 1
 * ONE, ADD, ONE; one equation for colour and alpha (the shader exports alpha 0: the alpha byte is kept). */
static const struct { unsigned src, dst; } shafts_eq[2] = { { 0u /* ZERO */, 3u /* ONE_MINUS_SRC_COLOR */ },
                                                            { 1u /* ONE */, 1u /* ONE */ } };

/* The word ariel_blend_control_set_color() + set_enable() give for pass p ([M-G10] gfx10.json CB_BLEND0_CONTROL:
 * COLOR_SRCBLEND [4:0], COLOR_COMB_FCN [7:5] (0: DST_PLUS_SRC), COLOR_DESTBLEND [12:8], ENABLE 30; the alpha fields 0
 * without SEPARATE_ALPHA_BLEND, as RADV writes them). The launcher checks the SDK's word equals this one. */
static inline uint32_t shafts_word(unsigned p)
{
	return shafts_eq[p].src | 0u << 5 | shafts_eq[p].dst << 8 | 1u << 30;
}

/* Rounding of one exported channel: the PS's export (v_cvt_pkrtz_f16_f32: FP16, toward zero; launcher/ui.h). */
static inline double shafts_fp16_rtz(float x)
{
	if (x <= 0.0f)
		return 0.0;
	if (x >= 1.0f)
		return 1.0;
	int e;
	frexpf(x, &e);
	const double q = ldexp(1.0, e - 11);
	return floor((double)x / q) * q;
}

/* The reference: both passes over img (B8G8R8A8, w x h, pitch in pixels) at the pixels of the grid of step (1: all;
 * else x and y = step / 2 mod step, as the launcher's frame check), each pass's result rounded to the byte as the
 * target stores it. exact: cleared where a shaft is (the result is rounded); loose (optional): set there, the
 * tolerance being 2 (each pass's rounding can move by one when the GPU's sin / exp / log differ from the CPU's
 * near a rounding tie, and pass 1 carries pass 0's byte). Returns -1 if blend_ref refuses the word. */
static inline int shafts_ref(const struct shafts_ubo *u, uint32_t *img, unsigned w, unsigned h, unsigned pitch,
                             bool *exact, bool *loose, unsigned step)
{
	const unsigned first = step > 1 ? step / 2 : 0;
	for (unsigned y = first; y < h; y += step)
		for (unsigned x = first; x < w; x += step) {
			uint32_t *p = &img[(size_t)y * pitch + x];
			bool touched = false;
			for (unsigned pass = 0; pass < 2; pass++) {
				float s[3];
				shafts_px(u, x, y, pass, s);
				struct blend_in in = { .word = shafts_word(pass), .mask = 0xF };
				for (unsigned c = 0; c < 3; c++)
					in.src[c] = shafts_fp16_rtz(s[c]);
				in.src[3] = 0.0;
				touched |= in.src[0] > 0 || in.src[1] > 0 || in.src[2] > 0;
				const uint8_t dst[4] = { (uint8_t)(*p >> 16), (uint8_t)(*p >> 8), (uint8_t)*p, (uint8_t)(*p >> 24) };
				struct blend_out o;
				if (blend_ref(&in, dst, &o))
					return -1;
				*p = (uint32_t)o.byte[2] | (uint32_t)o.byte[1] << 8 | (uint32_t)o.byte[0] << 16 |
				     (uint32_t)o.byte[3] << 24;
			}
			if (touched) {
				if (exact)
					exact[(size_t)y * w + x] = false;
				if (loose)
					loose[(size_t)y * w + x] = true;
			}
		}
	return 0;
}

#endif /* ARIEL_LAUNCHER_SHAFTS_H */
