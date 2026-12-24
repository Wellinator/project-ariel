/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the marine dust over the backdrop (the particles step of the UI series, TODO/part1-phase7-ui-design-b.md; DESIGN.md "the
 * water": small motes sinking slowly and drifting with a slow sway, a few large soft ones near the camera, nothing
 * bright). Header-only: used by the launcher (launcher/ui_gpu.h draws them) and shell/ui_layout_test.
 *
 * What the prototype draws (shell/design/home.html, #particles, sizeCanvas() and drawDust()):
 *   n = round(window area / 9000) motes; every 25th (i % 25 == 0) "near": z = 1, r 10..32, alpha .05...11, vy 6..12;
 *   the others z random, r = .5 + 1.6 z, alpha .10 + .38 z, vy 2 + 7 z; each a phase 0..6.28 and a sway 4..14.
 *   Each frame: y += vy dt (sinking), x += (3 + 6 z) dt + cos(now / 3000 + ph) sw dt (the current and the sway);
 *   past the bottom (y > h + r) back to the top (y = -r) at a new random x, past the right edge (x > w + r) to -r.
 *   Drawn at alpha a (.8 + .2 sin(now / 900 + 3 ph)): a near or large (r > 1.4) mote as a pre-blurred radial sprite
 *   r x 2 (near) or r x 3 wide around (x, y), in white (the sprite is white and fillStyle colours only fillRect); a
 *   small one as fillRect(x, y, r, r) in --dust (Aurora 205, 245, 238).
 *   Over .bg, .depth and #shafts, under .scrim (the DOM order).
 * What the launcher draws (shell/ui_dust.vert, shell/ui_dust.frag), on the GPU: the CPU makes each mote's fixed
 * numbers once, with a seeded generator (dust_make: the prototype's draws of Math.random in its order), into a
 * buffer of the GPU's memory; each frame it writes only the time. The VS computes where each mote is at that time
 * with no state: the prototype's motion integrated (x = x0 + vx t + 3 sw sin(t / 3 + ph), y = y0 + vy t), wrapped at
 * the stage's edges one margin out; at each wrap of the bottom x moves on by .618 of the width (in place of the new
 * random x). Sizes and speeds are in stage units (CSS pixels at 1080: the launcher's pixels times 1080 / height), the
 * count from the stage's area. The time is wrapped at 65536 s (dust_time: float keeps a 60th of a pixel there): once
 * every 18 h the dust is laid out afresh. The sprite is the gradient computed at the pixel, not a texture. Not drawn:
 * reduced motion (no such setting yet: the motion step).
 *
 * The order: the blurred frame (launcher/backdrop.h) already holds .scrim, which the prototype puts over the dust.
 * One pass of premultiplied blending gives dust-then-scrim exactly (shell/ui_dust.frag): d' (1 - al) + al (c (1 - a)
 * + g a), a the scrim's alpha on the line and g the ground; on the title page the scrim leaves the blurred picture:
 * a times 1 - f, f the page's sweep (launcher/backdrop.h back_look_page), 0 at rest on the page.
 */
#ifndef ARIEL_LAUNCHER_DUST_H
#define ARIEL_LAUNCHER_DUST_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include "shafts.h"     /* shafts_scrim, shafts_fp16_rtz, shafts_clamp01; blend_ref */

#define DUST_AREA       9000.0  /* one mote per 9000 square stage units */
#define DUST_NEAR_EVERY 25u     /* every 25th mote is near */
#define DUST_SEED       0x41524945u     /* the generator's seed ("ARIE"): the same dust on every start */
#define DUST_T_WRAP     65536.0 /* the time the GPU gets, in seconds, wrapped */
#define DUST_STAGE_H    1080.0  /* the stage's height in its units */
#define DUST_AURORA     0xCDF5EEu       /* --dust in Aurora: 205, 245, 238 */

/* One mote, as the VS reads it (binding 1, stride 48; shell/ui_dust.vert). */
struct dust_mote {
	float move[4];  /* x at t = 0 less the sway's, y at t = 0, vx, vy */
	float look[4];  /* the margin, the size (< 0: a square of side -size; > 0: a sprite that wide), alpha, phase */
	float sway[4];  /* the sway's amplitude, 0, 0, 0 */
};

/* The uniform buffer (std140: four vec4; both shaders). */
struct dust_ubo {
	float res[4];   /* 2 / width, 2 / height, pixels per stage unit, the time */
	float span[4];  /* the stage's width and height, the opacity, 1 with the scrim */
	float tint[4];  /* the dust colour; [3]: 1 / height */
	float ground[4];
};

/* The generator: xorshift32 (Marsaglia's 13, 17, 5), 24 bits a draw in [0, 1); measure/dust.html has the same. */
static inline float dust_rnd(uint32_t *s)
{
	uint32_t x = *s;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	*s = x;
	return (float)(x >> 8) * (1.0f / 16777216.0f);
}

/* The stage of a w x h screen in its units: height 1080, the width in proportion. */
static inline double dust_stage_w(unsigned w, unsigned h) { return (double)w * DUST_STAGE_H / (double)h; }

static inline unsigned dust_count(unsigned w, unsigned h)
{
	return (unsigned)lround(dust_stage_w(w, h) * DUST_STAGE_H / DUST_AREA);
}

/* The prototype's motes for a W x 1080 stage (Math.random's draws in sizeCanvas()'s order: z if not near, x, y, then
 * r, alpha and vy if near, the phase, the sway), turned into what the VS reads. */
static inline void dust_make_seed(struct dust_mote *m, unsigned n, double stage_w, uint32_t seed)
{
	uint32_t s = seed;
	for (unsigned i = 0; i < n; i++) {
		const bool near = i % DUST_NEAR_EVERY == 0;
		const float z = near ? 1.0f : dust_rnd(&s);
		const float x = dust_rnd(&s) * (float)stage_w, y = dust_rnd(&s) * (float)DUST_STAGE_H;
		const float r = near ? 10.0f + dust_rnd(&s) * 22.0f : 0.5f + z * 1.6f;
		const float a = near ? 0.05f + dust_rnd(&s) * 0.06f : 0.10f + z * 0.38f;
		const float vy = near ? 6.0f + dust_rnd(&s) * 6.0f : 2.0f + z * 7.0f;
		const float ph = dust_rnd(&s) * 6.28f, sw = 4.0f + dust_rnd(&s) * 10.0f;
		const bool square = !near && r <= 1.4f;
		const float size = square ? -r : r * (near ? 2.0f : 3.0f);
		const float amp = 3.0f * sw;    /* the integral of cos(t / 3 + ph) sw */
		m[i] = (struct dust_mote){ { x - amp * sinf(ph), y, 3.0f + z * 6.0f, vy },
		                           { (square ? r : size * 0.5f) + 2.0f, size, a, ph }, { amp, 0, 0, 0 } };
	}
}

static inline void dust_make(struct dust_mote *m, unsigned n, double stage_w) { dust_make_seed(m, n, stage_w, DUST_SEED); }

/* The time the GPU gets: seconds since the launcher started, wrapped (float keeps 1/64 of a stage unit at 65536 s
 * times the fastest mote's 12 units a second). */
static inline float dust_time(double t) { return (float)fmod(t, DUST_T_WRAP); }

/* The opacity of a frame: 1, faded out with the section when a title starts (launch_a, k / 2048). */
static inline float dust_opacity(unsigned launch_a)
{
	return (float)((2048u - (launch_a > 2048u ? 2048u : launch_a)) / 2048.0);
}

/* scrim: the share of .scrim in the backdrop (1 off the page, 1 - f in the page's sweep, 0 on the page: shafts.h). */
static inline void dust_ubo_make(struct dust_ubo *u, unsigned w, unsigned h, float t, float opacity, float scrim,
                                 uint32_t dust, uint32_t ground)
{
	u->res[0] = 2.0f / (float)w;
	u->res[1] = 2.0f / (float)h;
	u->res[2] = (float)((double)h / DUST_STAGE_H);
	u->res[3] = t;
	u->span[0] = (float)dust_stage_w(w, h);
	u->span[1] = (float)DUST_STAGE_H;
	u->span[2] = opacity;
	u->span[3] = scrim;
	for (unsigned c = 0; c < 3; c++) {
		u->tint[c] = (float)((dust >> (16 - 8 * c)) & 255) / 255.0f;
		u->ground[c] = (float)((ground >> (16 - 8 * c)) & 255) / 255.0f;
	}
	u->tint[3] = 1.0f / (float)h;
	u->ground[3] = 0.0f;
}

/* Where mote m is at the buffer's time, as the VS computes it (float, no fused multiply-add: the shader's products
 * are `precise`): p the square's corner or the sprite's centre in pixels, size in pixels (signed), alpha. */
static inline void dust_place(const struct dust_ubo *u, const struct dust_mote *m, float p[2], float *size, float *al)
{
	const float t = u->res[3], mg = m->look[0];
	const float sy = u->span[1] + 2.0f * mg;
	float y = m->move[1] + m->move[3] * t + mg;
	const float k = floorf(y / sy);
	y = y - sy * k - mg;
	const float sx = u->span[0] + 2.0f * mg;
	float x = m->move[0] + m->move[2] * t + m->sway[0] * sinf(t * 0.33333334f + m->look[3]) +
	          k * (u->span[0] * 0.618034f) + mg;
	x = x - sx * floorf(x / sx) - mg;
	*al = m->look[2] * (0.8f + 0.2f * sinf(t * 1.1111112f + m->look[3] * 3.0f));
	p[0] = x * u->res[2];
	p[1] = y * u->res[2];
	*size = m->look[1] * u->res[2];
}

/* The PS's coverage of the pixel centred at (cx, cy) by a mote at p of size (signed): the square's area over the
 * pixel, or the sprite's gradient there. */
static inline float dust_cover(const float p[2], float size, float cx, float cy)
{
	if (size < 0.0f) {
		const float ox = shafts_clamp01(fminf(cx + 0.5f, p[0] - size) - fmaxf(cx - 0.5f, p[0]));
		const float oy = shafts_clamp01(fminf(cy + 0.5f, p[1] - size) - fmaxf(cy - 0.5f, p[1]));
		return ox * oy;
	}
	const float dx = cx - p[0], dy = cy - p[1];
	const float d = sqrtf(dx * dx + dy * dy) / (0.5f * size);
	if (d < 0.35f)
		return 1.0f + (0.45f - 1.0f) * (d / 0.35f);
	const float v = 0.45f + (0.0f - 0.45f) * ((d - 0.35f) / 0.65f);
	return v > 0.0f ? v : 0.0f;
}

/* The pass's CB_BLEND0_CONTROL ([M-G10] gfx10.json: COLOR_SRCBLEND [4:0] ONE, COLOR_COMB_FCN [7:5] 0 (DST_PLUS_SRC),
 * COLOR_DESTBLEND [12:8] ONE_MINUS_SRC_ALPHA, ALPHA_SRCBLEND [20:16] ZERO, ALPHA_DESTBLEND [28:24] ONE,
 * SEPARATE_ALPHA_BLEND 29, ENABLE 30): premultiplied colour, the target's alpha byte kept. The launcher checks the
 * SDK's word equals this one. */
#define DUST_SRC        1u      /* ONE */
#define DUST_DST        5u      /* ONE_MINUS_SRC_ALPHA */
#define DUST_ASRC       0u      /* ZERO */
#define DUST_ADST       1u      /* ONE */
static inline uint32_t dust_word(void)
{
	return DUST_SRC | DUST_DST << 8 | DUST_ASRC << 16 | DUST_ADST << 24 | 1u << 29 | 1u << 30;
}

/* The reference: every mote, in the draw's order, over img (B8G8R8A8, w x h, pitch in pixels) at the pixels of the
 * grid of step (1: all; else x and y = step / 2 mod step, as the launcher's frame check), each result rounded to the
 * byte as the target stores it. exact: cleared where a mote is; loose (optional): set there, the tolerance being 2
 * (the GPU's sin, its reciprocal in place of a division and the attribute's interpolation move the coverage by a
 * few millionths, which can tip a rounding; motes overlap). Returns -1 if blend_ref refuses the word. */
static inline int dust_ref(const struct dust_ubo *u, const struct dust_mote *m, unsigned n, uint32_t *img, unsigned w,
                           unsigned h, unsigned pitch, bool *exact, bool *loose, unsigned step)
{
	const unsigned st = step ? step : 1, first = st > 1 ? st / 2 : 0;
	for (unsigned i = 0; i < n; i++) {
		float p[2], size, al;
		dust_place(u, &m[i], p, &size, &al);
		float lo[2], hi[2];
		for (unsigned c = 0; c < 2; c++) {
			lo[c] = size < 0.0f ? p[c] - 1.0f : p[c] - 0.5f * size - 1.0f;
			hi[c] = size < 0.0f ? p[c] - size + 1.0f : p[c] + 0.5f * size + 1.0f;
		}
		if (hi[0] <= 0.0f || hi[1] <= 0.0f || lo[0] >= (float)w || lo[1] >= (float)h)
			continue;
		/* the grid's pixels whose centres the quad covers (outside the shape the coverage is 0: no change) */
		const int x0 = lo[0] < 0.0f ? 0 : (int)floorf(lo[0]), y0 = lo[1] < 0.0f ? 0 : (int)floorf(lo[1]);
		const int x1 = hi[0] >= (float)w ? (int)w - 1 : (int)hi[0], y1 = hi[1] >= (float)h ? (int)h - 1 : (int)hi[1];
		for (int y = y0; y <= y1; y++) {
			if (st > 1 && (unsigned)y % st != first)
				continue;
			const float cy = (float)y + 0.5f;
			const float a = u->span[3] * shafts_scrim(cy * u->tint[3]);
			for (int x = x0; x <= x1; x++) {
				if (st > 1 && (unsigned)x % st != first)
					continue;
				const float v = dust_cover(p, size, (float)x + 0.5f, cy);
				const float k = v * al * u->span[2];
				struct blend_in in = { .word = dust_word(), .mask = 0xF };
				for (unsigned c = 0; c < 3; c++)
					in.src[c] = shafts_fp16_rtz(((size < 0.0f ? u->tint[c] : 1.0f) * (1.0f - a) + u->ground[c] * a) * k);
				in.src[3] = shafts_fp16_rtz(k);
				if (in.src[3] <= 0.0 && in.src[0] <= 0.0 && in.src[1] <= 0.0 && in.src[2] <= 0.0)
					continue;       /* adds nothing, keeps the pixel: d (1 - 0) + 0 */
				uint32_t *px = &img[(size_t)y * pitch + (unsigned)x];
				const uint8_t dst[4] = { (uint8_t)(*px >> 16), (uint8_t)(*px >> 8), (uint8_t)*px, (uint8_t)(*px >> 24) };
				struct blend_out o;
				if (blend_ref(&in, dst, &o))
					return -1;
				*px = (uint32_t)o.byte[2] | (uint32_t)o.byte[1] << 8 | (uint32_t)o.byte[0] << 16 |
				      (uint32_t)o.byte[3] << 24;
				if (exact)
					exact[(size_t)y * w + (unsigned)x] = false;
				if (loose)
					loose[(size_t)y * w + (unsigned)x] = true;
			}
		}
	}
	return 0;
}

#endif /* ARIEL_LAUNCHER_DUST_H */
