/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the Home's backdrop (step (c2) of the UI series, TODO/part1-phase7-ui-design-b.md): the focused title's
 * sce_sys/pic0.png, the PS5's wide key art (3840 x 2160 in every title seen), behind the row
 * (observed by the author on the PS5, 2026-11-17: "the pic0 is placed in the background";
 * docs/PS5-ALIGNMENT.md). Header-only: used by the launcher and shell/ui_layout_test.
 *
 * What the prototype draws (shell/design/home.html, Aurora, the launcher's theme), and what the
 * launcher draws of it, since the blur step (2026-11-18, the author's choices: the backdrop only, the blurred
 * picture replaces the sharp one and its flat scrim; 2026-11-19: the blur on the GPU, no blurred file on disk):
 *   .bg img     inset -8 %, 116 % of the window, object-fit cover   the same framing (backdrop_frame: with the
 *                                                                    box's margin, the frame the GPU blurs)
 *   --bg-filter blur(64px) brightness(.5) saturate(.8) hue-rotate   all of it, once a title on the GPU
 *               (-12deg)                                             (ui_gpu_record_blur; back_blur_ref the CPU's)
 *   --art-opacity .42 over --ground                                  the same, in the same picture
 *   .depth      a vertical gradient (water light, the deep)          the same, in the same picture
 *   .scrim      ground at 45 % (top), 25 % (30 %), 72 % (72 %),     the same, in the same picture
 *               100 % (bottom), linear between
 *   the shafts                                                       over this frame on the GPU (launcher/shafts.h)
 *   the particles                                                    not drawn (their own step)
 * The title page shows the sharp frame, opaque, at full brightness (BACK_BRIGHT, BACK_OPACITY) under its own
 * scrim (home.h page_scrim). Before the blur the Home showed the sharp art under ground at 40 % (the author's
 * variant D, 2026-11-17: the prototype's numbers leave 9 % of the art's light, made for a blurred art).
 * A title without pic0.png (or one that fails to read) has none: the ground, no art invented.
 *
 * The cost (measured on the dev PC, ariel-dev container, -O2, the three pic0.png of private/games):
 * reading 2.7 to 19.5 MB 25 to 194 ms, inflating 205 to 329 ms, the area filter to 1920 x 1080
 * 118 to 132 ms (to 3840 x 2160 356 to 417 ms); the blur, on the GPU, in shell/README. Too slow for a frame,
 * so a worker thread reads them (backdrop_worker) into a cache that keeps the focused title's and its neighbours'
 * ready (below), and the screen keeps the backdrop it has until the new one is there, as the prototype keeps #bgA
 * until #bgB has loaded. Memory: the cache's slots (one frame each, the screen and the box's margin: 11.1 MB at
 * 1920 x 1080, 14.9 MB at 2560 x 1080, 44.6 MB at 3840 x 2160; BACK_CACHE_BYTES), plus, while the worker reads,
 * the decoded pic0 (33 MB) and the frame being made. The texture holds its own copy (ui_gpu). Reading every
 * title's at the scan would hold one a title (32 titles: 357 MB at 1080).
 */
#ifndef ARIEL_LAUNCHER_BACKDROP_H
#define ARIEL_LAUNCHER_BACKDROP_H

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>
#include "library.h"
#include "png.h"
#include "slow_io.h"

#define BACK_BRIGHT     2048u   /* the title page's art: colour scale, k / 2048: 1 (body.page's brightness .9 is
                                 * --page-filter, not yet drawn) */
#define BACK_OPACITY    2048u   /* the title page's art: alpha, k / 2048: opaque */
#define BACK_INSET      8u      /* .bg img: inset -8 %, so the box is 116 % of the window */
#define BACK_PIC_MAX    (64u << 20)     /* bytes: a pic0.png larger than this is not read */
#define BACK_NOTE       768u            /* a read's note: each stage's time, and the copy's */

/* The prototype's framing: object-fit cover into a box (100 + 2 BACK_INSET) % of dw x dh, centred, of which the
 * centre dw x dh is seen; each destination pixel the area filter of the source it covers (png_resample_rect). */
static inline void backdrop_cover_inset(const uint8_t *src, unsigned sw, unsigned sh, uint8_t *dst, unsigned dw,
                                        unsigned dh, unsigned inset)
{
	const uint64_t B = 100 + 2 * (uint64_t)inset;  /* the box, in hundredths of the window */
	const uint64_t a = (uint64_t)dw * sh, b = (uint64_t)dh * sw;
	if (a >= b)     /* the width decides: the box's width covers sw; the window sees 100 / B of it, centred */
		png_resample_rect(src, sw, sh, dst, dw, dh, inset * (uint64_t)sw, 100 * (uint64_t)sw, B,
		                  B * sh * dw - 100 * (uint64_t)dh * sw, 2 * 100 * (uint64_t)dh * sw, 2 * B * dw);
	else            /* the height decides */
		png_resample_rect(src, sw, sh, dst, dw, dh, B * sw * dh - 100 * (uint64_t)dw * sh, 2 * 100 * (uint64_t)dw * sh,
		                  2 * B * dh, inset * (uint64_t)sh, 100 * (uint64_t)sh, B);
}

static inline void backdrop_cover(const uint8_t *src, unsigned sw, unsigned sh, uint8_t *dst, unsigned dw, unsigned dh)
{
	backdrop_cover_inset(src, sw, sh, dst, dw, dh, BACK_INSET);
}

static inline double backdrop_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
}

/* ---- the blurred backdrop (the blur step of the UI series; on the GPU since 2026-11-19) ----
 * The Home, the Library and Settings show the prototype's whole backdrop stack as one opaque picture a title, made once
 * when the title's picture enters the texture (custom of "cost not worse than the reference": nothing per frame); the
 * title page keeps the sharp art (DESIGN.md: the only screen where the backdrop is not blurred). From the back, as
 * shell/design/home.html stacks them (Aurora):
 *   .bg         background: --ground
 *   .bg img     the 116 % box (above), filter: --bg-filter, blur(64px) brightness(.5) saturate(.8) hue-rotate(-12deg),
 *               then opacity --art-opacity, .42
 *   .depth      linear-gradient(180deg, rgba(--water, .10) 0 %, transparent 38 %, --deep at 55 % 100 %)
 *   .scrim      linear-gradient(180deg, --ground at 45 % 0 %, 25 % 30 %, 72 % 72 %, 100 % 100 %)
 * The shafts and the particles are drawn over it on the GPU (launcher/shafts.h, launcher/dust.h). Sources: Filter
 * Effects Module Level 1: blur(r) is a Gaussian of standard deviation r (feGaussianBlur), approximated, as the spec
 * allows for a deviation of 2 or more, by three box blurs of size d = floor(s 3 sqrt(2 pi) / 4 + 0.5) (d odd: three
 * centred; even: two of d, off by half a pixel each way, and one of d + 1); brightness(b) a linear transfer of slope b;
 * saturate(s) and hue-rotate(a) the feColorMatrix matrices of those types; each primitive's result clamped to [0, 1];
 * the blur on premultiplied colour, the colour matrices on unpremultiplied. CSS Images 3: the gradients interpolate in
 * premultiplied colour, a stop's colour-mix(in srgb, X p %, transparent) being X at alpha p. How close this is to
 * Edge's own rendering is measured (shell/design/measure/backdrop.html, ui_layout_test section 19), not assumed: Skia
 * blurs a large deviation on a smaller copy, so the pictures differ by a little.
 *
 * Who does what (the author's choices, 2026-11-19: the blur on the GPU, "CPU processes, GPU draws"; the frame with
 * the box's margin; no blurred file on disk). The CPU makes one picture a title, the frame (backdrop_frame): the art
 * framed as .bg img is, with the 116 % box's whole pixels beyond the screen on every side (back_margin: 8 % of each
 * side, rounded down), so the blur reads the art past the screen's edges as Edge's does; the title page shows its
 * centre, backdrop_cover's picture byte for byte. The GPU makes the blurred frame from it (shell/ui_blur_*.comp,
 * launcher/ui_gpu.h ui_gpu_record_blur) in two passes; back_blur_ref is the same two on the CPU, in the same float
 * operations, the reference the GPU is judged by (shell/blur_test on the board) and the one measured against Edge.
 * The arithmetic is that of four steps (the first form, 2026-11-19), each value made by the same operations in the
 * same order, two of them fused so one scratch copy is enough:
 *   down     the frame reduced step x step (the step keeps the deviation at least BACK_SOFT_MIN px of the reduced
 *            copy: below that the boxes' whole-pixel sizes move the radius in steps; measured, 8 and 9 px gave the
 *            same picture at a reduction of 4), premultiplied, alpha the share of the block inside the frame
 *   across   the spec's three boxes along each row as one kernel, their convolution (back_geom_of): the same as the
 *            three in turn wherever the screen sees, the kernel's reach (11 px of the copy at 1080 lines) being far
 *            inside the margin (43 px of the copy)
 *   columns  the same kernel down the columns
 *   compose  each screen pixel: the blurred copy bilinear, unpremultiplied, the colour filters, the opacity over the
 *            ground, .depth and .scrim, rounded to 8 bits
 * Pass 1 (shell/ui_blur_across.comp, back_blur_across) is down and across: each value of the scratch copy sums the
 * kernel over the frame's blocks, and is stored as 16 bits a channel (unorm, rounded: BACK_Q). Pass 2
 * (ui_blur_comp.comp, back_blur_comp) is columns and compose: each screen pixel sums the kernel down the scratch
 * copy at the four positions its bilinear reads. The scratch copy is cut to what pass 2 reads (back_geom_of: the
 * reduced copy's columns the screen's pixels reach, its rows those and the kernel's reach), so the margin the blur
 * never sees costs nothing. Its size (back_scratch_bytes) is the largest any deviation from the look's down to 0 needs,
 * the title page's sweep (a reduction of 1 below 2 BACK_SOFT_MIN px): 23 MB at 2560 x 1080.
 * The deviation scales with the screen as the design grid does (h / 1080): 8 px, a reduction of 2 at 1080 lines. */
struct back_look {
	double blur;            /* the deviation, design px (1080 lines) */
	double bright, sat, hue_deg, opacity;
	uint32_t ground, water, deep;   /* 0xRRGGBB */
	double water_a, deep_a;         /* .depth's two stops' alphas (0, 0: no .depth) */
	bool no_scrim;                  /* the test's blur alone (measure/blur.html): no .scrim */
	double scrim_off;               /* the title page's sweep (back_look_page): .scrim's opacity is 1 - scrim_off */
};

/* Aurora (shell/design/home.html [data-palette="aurora"]; ui_layout_test checks these against its text) */
static const struct back_look back_look_aurora = {
	.blur = 8, .bright = .75, .sat = .8, .hue_deg = -12, .opacity = .9,
	.ground = 0x07141C, .water = 0x78EBD7 /* 120, 235, 215 */, .deep = 0x020A10, .water_a = .10, .deep_a = .55,
};

/* The colour filters' two matrices (saturate, hue-rotate), made once a picture. */
struct back_mats { double ms[9], mh[9]; };

static inline void back_mats_of(const struct back_look *lk, struct back_mats *m)
{
	const double s = lk->sat;
	const double ms[9] = { .213 + .787 * s, .715 - .715 * s, .072 - .072 * s,
	                       .213 - .213 * s, .715 + .285 * s, .072 - .072 * s,
	                       .213 - .213 * s, .715 - .715 * s, .072 + .928 * s };
	const double r = lk->hue_deg * 3.14159265358979323846 / 180, co = cos(r), si = sin(r);
	const double mh[9] = { .213 + co * .787 - si * .213, .715 - co * .715 - si * .715, .072 - co * .072 + si * .928,
	                       .213 - co * .213 + si * .143, .715 + co * .285 + si * .140, .072 - co * .072 - si * .283,
	                       .213 - co * .213 - si * .787, .715 - co * .715 + si * .715, .072 + co * .928 + si * .072 };
	memcpy(m->ms, ms, sizeof ms);
	memcpy(m->mh, mh, sizeof mh);
}

#define BACK_SOFT_MIN   4.0     /* the deviation on the blur's smaller copy, at least, px */
#define BACK_TAPS_MAX   64u     /* the kernel's taps, at most (43 at most for any deviation: below 8 px of the copy) */

/* The box's margin on a side of n pixels: its whole pixels beyond the screen (.bg img's inset -8 %). */
static inline unsigned back_margin(unsigned n)
{
	return n * BACK_INSET / 100;
}

/* The blur's numbers at a screen of w x h for a look. */
struct back_geom {
	unsigned w, h;                  /* the screen */
	unsigned mx, my, fw, fh;        /* the margin; the frame, (w + 2 mx) x (h + 2 my) */
	unsigned step, lw, lh;          /* the reduction; the reduced copy, ceil(fw / step) x ceil(fh / step) */
	unsigned r;                     /* the kernel's reach: 2 r + 1 taps, k[t] the weight at offset t - r */
	float k[BACK_TAPS_MAX];
	unsigned cx, cy, cw, ch;        /* the scratch copy: the reduced copy's columns cx .. cx + cw - 1, rows cy .. */
};

/* The scratch copy's values: 16 bits a channel, v in [0, 1] stored as (unsigned)(v 65535 + 0.5) (clamped first) and
 * read as q / 65535 (BACK_QI), in float on the CPU and the GPU alike. */
#define BACK_Q          65535.0f
#define BACK_QI         (1.0f / 65535.0f)

/* Where pass 2 reads the reduced copy: the bilinear's position along a side of n screen pixels with margin m, as the
 * shader computes it (float), clamped to [0, l - 1]. */
static inline float back_pos(unsigned i, unsigned m, float inv_step, unsigned l)
{
	float u = ((float)(i + m) + 0.5f) * inv_step - 0.5f;
	return u < 0.0f ? 0.0f : u > (float)(l - 1) ? (float)(l - 1) : u;
}

/* 0, or -1 when the kernel would pass BACK_TAPS_MAX (a deviation of the copy above 8 px: not made by back_geom_of). */
static inline int back_geom_of(struct back_geom *g, unsigned w, unsigned h, const struct back_look *lk)
{
	memset(g, 0, sizeof(*g));
	g->w = w;
	g->h = h;
	g->mx = back_margin(w);
	g->my = back_margin(h);
	g->fw = w + 2 * g->mx;
	g->fh = h + 2 * g->my;
	const double sd = lk->blur * h / 1080.0;
	g->step = sd >= 2 * BACK_SOFT_MIN ? (unsigned)(sd / BACK_SOFT_MIN) : 1;
	g->lw = (g->fw + g->step - 1) / g->step;
	g->lh = (g->fh + g->step - 1) / g->step;
	/* the three boxes (correlation weights 1 / m over [-a, b]) convolved: offsets add, weights multiply */
	const unsigned d = (unsigned)(sd / g->step * 3 * 2.5066282746310002 / 4 + 0.5);
	double k[BACK_TAPS_MAX] = { 1 };
	unsigned n = 1;
	if (d >= 1) {
		const unsigned a[3] = { d / 2, d & 1 ? d / 2 : d / 2 - 1, d / 2 };
		const unsigned b[3] = { d & 1 ? d / 2 : d / 2 - 1, d / 2, d / 2 };
		for (unsigned p = 0; p < 3; p++) {
			const unsigned m = a[p] + b[p] + 1;
			if (n + m - 1 > BACK_TAPS_MAX)
				return -1;
			double t[BACK_TAPS_MAX] = { 0 };
			for (unsigned i = 0; i < n; i++)
				for (unsigned j = 0; j < m; j++)
					t[i + j] += k[i] / m;
			n += m - 1;
			memcpy(k, t, sizeof k);
			g->r += a[p];
		}
	}
	for (unsigned i = 0; i < n; i++)
		g->k[i] = (float)k[i];
	/* the scratch copy: the columns from the first screen pixel's left neighbour to the last one's right; the rows the
	 * same, widened by the kernel's reach (pass 2 sums the kernel down them), within the reduced copy */
	const float is = (float)(1.0 / g->step);
	const unsigned u0 = (unsigned)back_pos(0, g->mx, is, g->lw), v0 = (unsigned)back_pos(0, g->my, is, g->lh);
	unsigned u1 = (unsigned)back_pos(w - 1, g->mx, is, g->lw) + 1, v1 = (unsigned)back_pos(h - 1, g->my, is, g->lh) + 1;
	u1 = u1 < g->lw ? u1 : g->lw - 1;
	v1 = v1 + g->r < g->lh ? v1 + g->r : g->lh - 1;
	g->cx = u0;
	g->cw = u1 - u0 + 1;
	g->cy = v0 > g->r ? v0 - g->r : 0;
	g->ch = v1 - g->cy + 1;
	return 0;
}

/* The scratch copy's bytes (8 a value) for a geometry. */
static inline uint64_t back_scratch_of(const struct back_geom *g)
{
	return (uint64_t)g->cw * g->ch * 8;
}

/* The scratch copy's bytes the screen w x h needs for any deviation from lk's down to 0 (the title page's sweep to
 * blur(0)): the look's own and, below it, the largest deviation a reduction of 1 takes (just under 2 BACK_SOFT_MIN px:
 * the widest kernel on the largest copy). 0 when a geometry cannot be made. */
static inline uint64_t back_scratch_bytes(unsigned w, unsigned h, const struct back_look *lk)
{
	struct back_geom g;
	if (back_geom_of(&g, w, h, lk))
		return 0;
	uint64_t b = back_scratch_of(&g);
	struct back_look one = *lk;
	const double top = (2 * BACK_SOFT_MIN - 1e-6) * 1080.0 / h;       /* design px */
	one.blur = lk->blur < top ? lk->blur : top;
	if (back_geom_of(&g, w, h, &one))
		return 0;
	return back_scratch_of(&g) > b ? back_scratch_of(&g) : b;
}

/* What the GPU's passes read besides the pictures (shell/ui_blur_comp.comp's Par, std430): the kernel, the filters'
 * matrices (rows of three, padded to four), the colours, the look's numbers. Made once at the start (back_blur_par_of). */
struct back_blur_par {
	float k[BACK_TAPS_MAX];         /* byte 0 */
	float ms[12], mh[12];           /* 256, 304 */
	float ground[4], water[4], deep[4];     /* 352, 368, 384 */
	float bright, opacity, water_a, deep_a; /* 400 */
	float inv_area, inv_step, scrim, inv_h; /* 416: 1 / step^2, 1 / step, 1 with .scrim (0 without), 1 / h */
};
_Static_assert(sizeof(struct back_blur_par) == 432, "the blur's parameters (ui_blur_*.comp's Par)");

static inline void back_blur_par_of(struct back_blur_par *p, const struct back_geom *g, const struct back_look *lk)
{
	memset(p, 0, sizeof(*p));
	memcpy(p->k, g->k, sizeof p->k);
	struct back_mats mt;
	back_mats_of(lk, &mt);
	for (unsigned i = 0; i < 3; i++)
		for (unsigned j = 0; j < 3; j++) {
			p->ms[i * 4 + j] = (float)mt.ms[i * 3 + j];
			p->mh[i * 4 + j] = (float)mt.mh[i * 3 + j];
		}
	const uint32_t col[3] = { lk->ground, lk->water, lk->deep };
	float *dst[3] = { p->ground, p->water, p->deep };
	for (unsigned i = 0; i < 3; i++)
		for (unsigned c = 0; c < 3; c++)
			dst[i][c] = (float)((col[i] >> (16 - 8 * c) & 255) / 255.0);
	p->bright = (float)lk->bright;
	p->opacity = (float)lk->opacity;
	p->water_a = (float)lk->water_a;
	p->deep_a = (float)lk->deep_a;
	p->inv_area = (float)(1.0 / ((double)g->step * g->step));
	p->inv_step = (float)(1.0 / g->step);
	p->scrim = lk->no_scrim ? 0.0f : (float)(1.0 - lk->scrim_off);
	p->inv_h = (float)(1.0 / g->h);
}

static inline float back_sat01(float v)
{
	return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

/* The reduced copy's value (i, j) (down): the frame's step x step block from (i step, j step) (fw x fh RGBA8, rows
 * pitch_px pixels apart), premultiplied (the frame is opaque, so the colour sums and the alpha the share of the
 * block inside), times 1 / step^2. */
static inline void back_blur_block(const uint8_t *frame, size_t pitch_px, const struct back_geom *g,
                                   const struct back_blur_par *p, unsigned i, unsigned j, float o[4])
{
	float s[4] = { 0, 0, 0, 0 };
	for (unsigned b = 0; b < g->step; b++) {
		const unsigned y = j * g->step + b;
		if (y >= g->fh)
			break;
		for (unsigned a = 0; a < g->step; a++) {
			const unsigned x = i * g->step + a;
			if (x >= g->fw)
				break;
			const uint8_t *q = frame + ((size_t)y * pitch_px + x) * 4;
			for (unsigned c = 0; c < 3; c++)
				s[c] += (float)q[c] * (1.0f / 255.0f);
			s[3] += 1.0f;
		}
	}
	for (unsigned c = 0; c < 4; c++)
		o[c] = s[c] * p->inv_area;
}

/* A value into the scratch copy's 16 bits (BACK_Q), as the shader stores it. */
static inline uint16_t back_q16(float v)
{
	return (uint16_t)(unsigned)(back_sat01(v) * BACK_Q + 0.5f);
}

/* Pass 1 (ui_blur_across.comp): down and across, the frame into the scratch copy sc (cw x ch values of four 16-bit
 * channels, the reduced copy's (cx + x, cy + y) at (x, y)): the kernel along the reduced copy's row, zero outside it.
 * quant false (ui_layout_test's check of the first form): the floats kept, sc read as floats (cw x ch x 4). */
static inline void back_blur_across(const uint8_t *frame, size_t pitch_px, const struct back_geom *g,
                                    const struct back_blur_par *p, void *sc, bool quant)
{
	float *row = malloc((size_t)g->lw * 4 * sizeof(float));
	if (!row)
		return;
	for (unsigned y = 0; y < g->ch; y++) {
		const unsigned j = g->cy + y;
		for (unsigned i = 0; i < g->lw; i++)
			back_blur_block(frame, pitch_px, g, p, i, j, row + (size_t)i * 4);
		for (unsigned x = 0; x < g->cw; x++) {
			const unsigned i = g->cx + x;
			float s[4] = { 0, 0, 0, 0 };
			for (unsigned t = 0; t <= 2 * g->r; t++) {
				const long jj = (long)i + (long)t - (long)g->r;
				if (jj < 0 || jj >= (long)g->lw)
					continue;
				const float *q = row + (size_t)jj * 4;
				for (unsigned c = 0; c < 4; c++)
					s[c] += p->k[t] * q[c];
			}
			const size_t at = ((size_t)y * g->cw + x) * 4;
			for (unsigned c = 0; c < 4; c++) {
				if (quant)
					((uint16_t *)sc)[at + c] = back_q16(s[c]);
				else
					((float *)sc)[at + c] = s[c];
			}
		}
	}
	free(row);
}

/* The kernel down the scratch copy at the reduced copy's (u, v) (columns): zero outside the reduced copy. */
static inline void back_blur_col(const void *sc, const struct back_geom *g, const struct back_blur_par *p, unsigned u,
                                 unsigned v, bool quant, float o[4])
{
	float s[4] = { 0, 0, 0, 0 };
	for (unsigned t = 0; t <= 2 * g->r; t++) {
		const long j = (long)v + (long)t - (long)g->r;
		if (j < 0 || j >= (long)g->lh)
			continue;
		const size_t at = (((size_t)j - g->cy) * g->cw + (u - g->cx)) * 4;
		for (unsigned c = 0; c < 4; c++) {
			const float q = quant ? (float)((const uint16_t *)sc)[at + c] * BACK_QI : ((const float *)sc)[at + c];
			s[c] += p->k[t] * q;
		}
	}
	for (unsigned c = 0; c < 4; c++)
		o[c] = s[c];
}

/* A linear gradient's alpha at t over stops (at, alpha) in order (CSS Images 3: before the first, the first). */
static inline float back_stops(float t, const float (*st)[2], unsigned n)
{
	if (t <= st[0][0])
		return st[0][1];
	for (unsigned i = 0; i + 1 < n; i++)
		if (t < st[i + 1][0])
			return st[i][1] + (st[i + 1][1] - st[i][1]) * (t - st[i][0]) / (st[i + 1][0] - st[i][0]);
	return st[n - 1][1];
}

/* The colour filters on one unpremultiplied colour c[3] in [0, 1] (brightness, saturate, hue-rotate, in that order). */
static inline void back_filter(const struct back_blur_par *p, float c[3])
{
	for (unsigned i = 0; i < 3; i++)
		c[i] = back_sat01(c[i] * p->bright);
	const float *m[2] = { p->ms, p->mh };
	for (unsigned k = 0; k < 2; k++) {
		const float o[3] = { m[k][0] * c[0] + m[k][1] * c[1] + m[k][2] * c[2],
		                     m[k][4] * c[0] + m[k][5] * c[1] + m[k][6] * c[2],
		                     m[k][8] * c[0] + m[k][9] * c[1] + m[k][10] * c[2] };
		for (unsigned i = 0; i < 3; i++)
			c[i] = back_sat01(o[i]);
	}
}

/* Pass 2 (ui_blur_comp.comp): columns and compose, the scratch copy sc (back_blur_across's) into the screen's w x h
 * RGBA8 picture dst (rows pitch_px pixels apart), opaque. */
static inline void back_blur_comp(const void *sc, const struct back_geom *g, const struct back_blur_par *p,
                                  uint8_t *dst, size_t pitch_px, bool quant)
{
	static const float scrim[4][2] = { { 0.0f, 0.45f }, { 0.30f, 0.25f }, { 0.72f, 0.72f }, { 1.0f, 1.0f } };
	for (unsigned y = 0; y < g->h; y++) {
		const float ty = ((float)y + 0.5f) * p->inv_h;
		/* .depth: premultiplied, water at .10 to transparent at 38 %, then transparent to deep at .55 */
		float dc[3], da;
		if (ty < 0.38f) {
			da = p->water_a * (1.0f - ty / 0.38f);
			for (unsigned c = 0; c < 3; c++)
				dc[c] = p->water[c] * da;
		} else {
			const float u = (ty - 0.38f) / 0.62f;
			da = p->deep_a * (u > 1.0f ? 1.0f : u);
			for (unsigned c = 0; c < 3; c++)
				dc[c] = p->deep[c] * da;
		}
		const float sa = p->scrim * back_stops(ty, scrim, 4);
		const float v = back_pos(y, g->my, p->inv_step, g->lh);
		const unsigned v0 = (unsigned)v, v1 = v0 + 1 < g->lh ? v0 + 1 : v0;
		const float fv = v - (float)v0;
		for (unsigned x = 0; x < g->w; x++) {
			const float u = back_pos(x, g->mx, p->inv_step, g->lw);
			const unsigned u0 = (unsigned)u, u1 = u0 + 1 < g->lw ? u0 + 1 : u0;
			const float fu = u - (float)u0;
			/* a position the bilinear does not weigh (fu or fv 0: always at a reduction of 1) is not read: (q01 -
			 * q00) 0 is 0 for any finite q01, so the result is the same; the shader does the same */
			float q00[4], q01[4], q10[4], q11[4];
			back_blur_col(sc, g, p, u0, v0, quant, q00);
			if (fu != 0.0f)
				back_blur_col(sc, g, p, u1, v0, quant, q01);
			else
				memcpy(q01, q00, sizeof q01);
			if (fv != 0.0f) {
				back_blur_col(sc, g, p, u0, v1, quant, q10);
				if (fu != 0.0f)
					back_blur_col(sc, g, p, u1, v1, quant, q11);
				else
					memcpy(q11, q10, sizeof q11);
			} else {
				memcpy(q10, q00, sizeof q10);
				memcpy(q11, q01, sizeof q11);
			}
			float q[4];
			for (unsigned c = 0; c < 4; c++) {
				const float top = q00[c] + (q01[c] - q00[c]) * fu, bot = q10[c] + (q11[c] - q10[c]) * fu;
				q[c] = top + (bot - top) * fv;
			}
			const float a = back_sat01(q[3]);
			float col[3] = { 0, 0, 0 };
			if (a > 0.0f)
				for (unsigned c = 0; c < 3; c++)
					col[c] = back_sat01(q[c] / a);
			back_filter(p, col);
			const float A = a * p->opacity;
			uint8_t *o = dst + ((size_t)y * pitch_px + x) * 4;
			for (unsigned c = 0; c < 3; c++) {
				float r = col[c] * A + p->ground[c] * (1.0f - A);      /* .bg img over .bg's ground */
				r = dc[c] + r * (1.0f - da);                            /* .depth */
				r = p->ground[c] * sa + r * (1.0f - sa);                /* .scrim */
				o[c] = (uint8_t)(back_sat01(r) * 255.0f + 0.5f);
			}
			o[3] = 255;
		}
	}
}

/* The blurred backdrop of a frame (fw x fh, rows packed) into dst (w x h, rows packed): the GPU's two passes on the
 * CPU (the reference, and the --dump's picture). quant false: the scratch copy kept in floats, which is the first
 * form's four passes value for value (ui_layout_test's check of the 16 bits). -1: out of memory. */
static inline int back_blur_ref_q(const uint8_t *frame, const struct back_geom *g, const struct back_look *lk,
                                  uint8_t *dst, bool quant)
{
	struct back_blur_par p;
	back_blur_par_of(&p, g, lk);
	void *sc = malloc((size_t)g->cw * g->ch * 4 * (quant ? sizeof(uint16_t) : sizeof(float)));
	if (!sc)
		return -1;
	back_blur_across(frame, g->fw, g, &p, sc, quant);
	back_blur_comp(sc, g, &p, dst, g->w, quant);
	free(sc);
	return 0;
}

static inline int back_blur_ref(const uint8_t *frame, const struct back_geom *g, const struct back_look *lk,
                                uint8_t *dst)
{
	return back_blur_ref_q(frame, g, lk, dst, true);
}

static inline uint64_t back_gcd(uint64_t a, uint64_t b)
{
	while (b) {
		const uint64_t t = a % b;
		a = b;
		b = t;
	}
	return a;
}

/* A window [o, o + len) / den seen by n pixels, widened by m pixels of the same size on each side, in whole units:
 * a pixel is (len / g) / (n / g) units with g = gcd(len, n), so the denominator grows by n / g. False: the margin
 * passes the window's start. */
static inline bool back_widen(uint64_t *o, uint64_t *len, uint64_t *den, unsigned n, unsigned m)
{
	const uint64_t g = back_gcd(*len, n), k = n / g, px = *len / g;
	if (*o * k < m * px)
		return false;
	*o = *o * k - m * px;
	*len = px * (n + 2 * (uint64_t)m);
	*den *= k;
	return true;
}

/* The frame of src (sw x sh RGBA) at a screen of w x h: fw x fh (back_geom), rows packed, alpha 255 (the art is drawn
 * opaque, its own alpha ignored: .bg img); its centre w x h is backdrop_cover's picture, byte for byte (the same area
 * filter over the same source rectangles). -1: the widened window's numbers would pass what the area filter's sums
 * hold (a pixel's area in its units at most 7.2e16: png_resample_rect); the screens seen are far below (2560 x 1080
 * from a 3840 x 2160 pic0: 4.3e14), an odd width can pass it. */
static inline int backdrop_frame(const uint8_t *src, unsigned sw, unsigned sh, uint8_t *dst, unsigned w, unsigned h)
{
	const uint64_t B = 100 + 2 * (uint64_t)BACK_INSET, a = (uint64_t)w * sh, b = (uint64_t)h * sw;
	uint64_t x0, xl, xd, y0, yl, yd;
	if (a >= b) {   /* as backdrop_cover_inset: the width decides */
		x0 = BACK_INSET * (uint64_t)sw;
		xl = 100 * (uint64_t)sw;
		xd = B;
		y0 = B * sh * w - 100 * (uint64_t)h * sw;
		yl = 2 * 100 * (uint64_t)h * sw;
		yd = 2 * B * w;
	} else {
		x0 = B * sw * h - 100 * (uint64_t)w * sh;
		xl = 2 * 100 * (uint64_t)w * sh;
		xd = 2 * B * h;
		y0 = BACK_INSET * (uint64_t)sh;
		yl = 100 * (uint64_t)sh;
		yd = B;
	}
	const unsigned mx = back_margin(w), my = back_margin(h), fw = w + 2 * mx, fh = h + 2 * my;
	if (!back_widen(&x0, &xl, &xd, w, mx) || !back_widen(&y0, &yl, &yd, h, my) || xl > UINT64_MAX / yl ||
	    xl * yl > 72000000000000000ull)
		return -1;
	png_resample_rect(src, sw, sh, dst, fw, fh, x0, xl, xd, y0, yl, yd);
	for (size_t i = 0; i < (size_t)fw * fh; i++)
		dst[i * 4 + 3] = 255;
	return 0;
}

/* The blurred backdrop of src at w x h with look lk (the frame, then back_blur_ref): the tests' and the --dump's.
 * -1: out of memory, or no frame. */
static inline int backdrop_soft(const uint8_t *src, unsigned sw, unsigned sh, uint8_t *dst, unsigned w, unsigned h,
                                const struct back_look *lk)
{
	struct back_geom g;
	if (back_geom_of(&g, w, h, lk))
		return -1;
	uint8_t *fr = malloc((size_t)g.fw * g.fh * 4);
	if (!fr || backdrop_frame(src, sw, sh, fr, w, h) || back_blur_ref(fr, &g, lk, dst)) {
		free(fr);
		return -1;
	}
	free(fr);
	return 0;
}

/* A title's frame at a screen of w x h (backdrop_frame: fw x fh, malloc'd, rows packed) from its sce_sys/pic0.png, or
 * NULL with the reason in note (no pic0: the ground). The note gives the time of each stage (read, inflate, scale), the
 * cost the cache below hides; the blur is the GPU's. */
static inline uint8_t *backdrop_load(const char *dir, unsigned w, unsigned h, char *note, size_t notesz)
{
	char path[640], err[160] = "";
	snprintf(path, sizeof path, "%s/sce_sys/pic0.png", dir);
	size_t len = 0;
	const double t0 = backdrop_ms();
	void *buf = lib_read(path, BACK_PIC_MAX, &len);
	if (!buf) {
		snprintf(note, notesz, "no readable sce_sys/pic0.png");
		return NULL;
	}
	const double t1 = backdrop_ms();
	struct png_image im;
	const int r = png_decode(buf, len, &im, err, sizeof err);
	free(buf);
	if (r) {
		snprintf(note, notesz, "pic0.png: %s", err);
		return NULL;
	}
	const double t2 = backdrop_ms();
	const unsigned fw = w + 2 * back_margin(w), fh = h + 2 * back_margin(h);
	uint8_t *out = malloc((size_t)fw * fh * 4);
	if (!out) {
		png_free(&im);
		snprintf(note, notesz, "out of memory");
		return NULL;
	}
	if (backdrop_frame(im.rgba, im.w, im.h, out, w, h)) {
		free(out);
		png_free(&im);
		snprintf(note, notesz, "pic0.png %ux%u: the frame's numbers at %ux%u pass the area filter's", im.w, im.h, w, h);
		return NULL;
	}
	snprintf(note, notesz, "pic0.png %ux%u -> %ux%u with its margin (read %.0f ms, inflate %.0f ms, scale %.0f ms)", im.w,
	         im.h, fw, fh, t1 - t0, t2 - t1, backdrop_ms() - t2);
	png_free(&im);
	return out;
}

/* ---- the copy on disk (step (c) of the backdrop's series; the author's choices 2026-11-17) ----
 * The framed backdrop is kept at <root>/user/appmeta/<title id>/BACK_COPY_NAME, the console's place for its copy of
 * each title's metadata (research/storage-layout-spec.md, rank 4; what the PS5 keeps there, and whether its shell
 * keeps a scaled pic0 at all, is a gap: the file's name and form are Ariel's). Written by the worker after its first
 * read of a pic0, read instead of it afterwards: zlib level 1 of the frame's RGBA rows (backdrop_frame: the screen
 * and the box's margin, fw x fh), behind a header that names the frame's size and the pic0 it came from (its byte
 * size and mtime), so a changed pic0 or another screen size reads it as absent and it is written again (one file a
 * title: the copy of the current size). The title id is the folder's
 * name (<root>/user/app/<title id>, sdk/PROPOSAL-storage-layout.md 3A). Measured on the dev PC (the three pic0 of
 * private/games at 2560 x 1080): 3.0 to 8.4 MB of 11.1 MB, deflate 70 to 182 ms, inflate 15 to 36 ms (the pic0's
 * path: 0.4 to 0.5 s). */
#define BACK_COPY_NAME  "pic0.ariel-backdrop"
/* ARIELBK1 held the screen's w x h alone; ARIELBK2 (2026-11-19) the frame with the margin, so an older copy reads as
 * unreadable and is written again. The blurred copy beside it (pic0.ariel-blurred, ARIELBB1, 2026-11-18) is no longer
 * read or written: the GPU makes the blurred frame (the author's choice, 2026-11-19); a file left from before stays. */
#define BACK_COPY_MAGIC "ARIELBK2"

struct back_copy_head {
	char magic[8];
	uint32_t w, h;
	uint64_t src_size;              /* the pic0.png's bytes */
	int64_t src_mtime_ns;           /* its mtime */
	uint64_t zlen;                  /* the zlib stream's bytes, after the header */
};
_Static_assert(sizeof(struct back_copy_head) == 40, "the copy's header");

/* Where the copies go: off (meta "") for a --games folder or a test; owner: under sudo the files are the owner's
 * (system/libs/root_rule.h). */
struct back_disk {
	char meta[512];                 /* <root>/user/appmeta, "": no copies */
	bool sudo;
	uid_t uid;
	gid_t gid;
};

/* A copy's path for title folder dir: <meta>/<dir's last name>/name. False: no name to use. */
static inline bool back_copy_path_of(const char *meta, const char *dir, const char *name, char *out, size_t n)
{
	size_t l = strlen(dir);
	while (l > 1 && dir[l - 1] == '/')
		l--;
	size_t b = l;
	while (b > 0 && dir[b - 1] != '/')
		b--;
	if (!meta[0] || l == b || (l - b == 1 && dir[b] == '.') || (l - b == 2 && dir[b] == '.' && dir[b + 1] == '.'))
		return false;
	return snprintf(out, n, "%s/%.*s/%s", meta, (int)(l - b), dir + b, name) < (int)n;
}

/* The sharp copy's path (BACK_COPY_NAME); the blurred one is BACK_SOFT_NAME in the same folder. */
static inline bool back_copy_path(const char *meta, const char *dir, char *out, size_t n)
{
	return back_copy_path_of(meta, dir, BACK_COPY_NAME, out, n);
}

/* The copy at path (magic: which one), if it is the w x h copy of a pic0 of src_size bytes and mtime src_mtime_ns: the
 * RGBA into out (w x h x 4 bytes), 0; else -1 and why in note. */
static inline int back_copy_read_into(const char *path, const char *magic, uint8_t *out, unsigned w, unsigned h,
                                      uint64_t src_size, int64_t src_mtime_ns, char *note, size_t notesz)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		snprintf(note, notesz, "no copy");
		return -1;
	}
	struct back_copy_head hd;
	struct stat st;
	const size_t n = (size_t)w * h * 4;
	uint8_t *z = NULL;
	if (fread(&hd, sizeof hd, 1, f) != 1 || memcmp(hd.magic, magic, 8))
		snprintf(note, notesz, "the copy's header unreadable");
	else if (hd.w != w || hd.h != h)
		snprintf(note, notesz, "the copy is %ux%u", hd.w, hd.h);
	else if (hd.src_size != src_size || hd.src_mtime_ns != src_mtime_ns)
		snprintf(note, notesz, "the copy is of another pic0.png");
	else if (fstat(fileno(f), &st) || (uint64_t)st.st_size != sizeof hd + hd.zlen || hd.zlen > compressBound(n))
		snprintf(note, notesz, "the copy's length is wrong");
	else if (!(z = malloc(hd.zlen ? hd.zlen : 1)))
		snprintf(note, notesz, "out of memory");
	else if (fread(z, 1, hd.zlen, f) != hd.zlen)
		snprintf(note, notesz, "the copy unreadable");
	else {
		uLongf ol = n;
		if (uncompress(out, &ol, z, hd.zlen) == Z_OK && ol == n) {
			free(z);
			fclose(f);
			return 0;
		}
		snprintf(note, notesz, "the copy's data is damaged");
	}
	free(z);
	fclose(f);
	return -1;
}

/* The sharp copy at path: the RGBA (malloc'd), else NULL and why in note. */
static inline uint8_t *back_copy_read(const char *path, unsigned w, unsigned h, uint64_t src_size, int64_t src_mtime_ns,
                                      char *note, size_t notesz)
{
	uint8_t *out = malloc((size_t)w * h * 4);
	if (!out) {
		snprintf(note, notesz, "out of memory");
		return NULL;
	}
	if (back_copy_read_into(path, BACK_COPY_MAGIC, out, w, h, src_size, src_mtime_ns, note, notesz)) {
		free(out);
		return NULL;
	}
	return out;
}

/* Writes a copy (magic: which one; a temporary file renamed into place, so a reader never sees half of one). 0, or -1
 * and why. */
static inline int back_copy_write_as(const struct back_disk *d, const char *path, const char *magic,
                                     const uint8_t *rgba, unsigned w, unsigned h, uint64_t src_size,
                                     int64_t src_mtime_ns, char *note, size_t notesz)
{
	char dir[700], tmp[720];
	snprintf(dir, sizeof dir, "%s", path);
	char *sl = strrchr(dir, '/');
	if (!sl) {
		snprintf(note, notesz, "no folder");
		return -1;
	}
	*sl = 0;
	/* <root>/user/appmeta, then the title's folder; the owner's under sudo */
	const char *mk[2] = { d->meta, dir };
	for (unsigned i = 0; i < 2; i++)
		if (mkdir(mk[i], 0755) == 0 && d->sudo && chown(mk[i], d->uid, d->gid)) {}
	const size_t n = (size_t)w * h * 4;
	uLongf zl = compressBound(n);
	uint8_t *z = malloc(zl);
	if (!z) {
		snprintf(note, notesz, "out of memory");
		return -1;
	}
	if (compress2(z, &zl, rgba, n, 1) != Z_OK) {
		free(z);
		snprintf(note, notesz, "deflate failed");
		return -1;
	}
	struct back_copy_head hd = { .w = w, .h = h, .src_size = src_size, .src_mtime_ns = src_mtime_ns, .zlen = zl };
	memcpy(hd.magic, magic, 8);
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	FILE *f = fopen(tmp, "wb");
	bool ok = f && fwrite(&hd, sizeof hd, 1, f) == 1 && fwrite(z, 1, zl, f) == zl;
	if (f && fclose(f))
		ok = false;
	free(z);
	if (ok && d->sudo && chown(tmp, d->uid, d->gid)) {}
	if (!ok || rename(tmp, path)) {
		snprintf(note, notesz, "%s: %s", f ? "writing" : "creating", strerror(errno));
		unlink(tmp);
		return -1;
	}
	snprintf(note, notesz, "%.1f MB", (double)(sizeof hd + zl) / 1e6);
	return 0;
}

static inline int back_copy_write(const struct back_disk *d, const char *path, const uint8_t *rgba, unsigned w,
                                  unsigned h, uint64_t src_size, int64_t src_mtime_ns, char *note, size_t notesz)
{
	return back_copy_write_as(d, path, BACK_COPY_MAGIC, rgba, w, h, src_size, src_mtime_ns, note, notesz);
}

/* The frame's bytes at a screen of w x h (backdrop_frame: the screen and the box's margin). */
static inline size_t back_frame_bytes(unsigned w, unsigned h)
{
	return (size_t)(w + 2 * back_margin(w)) * (h + 2 * back_margin(h)) * 4;
}

/* The backdrop texture (launcher/ui_gpu.h ui_gpu_init_back): two slots, the frame's width (fw); slot s holds the
 * frame (fw x fh) from row s (fh + h), its blurred picture (w x h, the GPU's) after it. back_sharp_y: the row of the
 * frame's centre, the screen's first line of the sharp art (at column mx). */
static inline unsigned back_tex_w(unsigned w)
{
	return w + 2 * back_margin(w);
}

static inline unsigned back_tex_h(unsigned h)
{
	return 2 * (2 * h + 2 * back_margin(h));
}

static inline unsigned back_frame_y(unsigned slot, unsigned h)
{
	return slot * (2 * h + 2 * back_margin(h));
}

static inline unsigned back_sharp_y(unsigned slot, unsigned h)
{
	return back_frame_y(slot, h) + back_margin(h);
}

static inline unsigned back_soft_y(unsigned slot, unsigned h)
{
	return back_frame_y(slot, h) + h + 2 * back_margin(h);
}

/* A copy still to write: the worker writes it after the picture is in the cache, so the screen does not wait for
 * the deflate (70 to 207 ms on the dev PC). */
struct back_write {
	bool pending;
	char path[700];
	uint64_t src_size;
	int64_t src_mtime_ns;
	char why[160];                  /* why the copy there was not used */
};

static inline void back_write_note(int r, const char *why, const char *wn, double ms, char *note, size_t notesz)
{
	snprintf(note, notesz, "the copy (%s) %s %s (%.0f ms)", why, r ? "not written:" : "written,", wn, ms);
}

/* Writes the copy wl names from the frame pic (a screen of w x h: back_frame_bytes). 0, or -1; what happened in
 * note. */
static inline int back_write_do(const struct back_disk *d, const struct back_write *wl, const uint8_t *pic, unsigned w,
                                unsigned h, char *note, size_t notesz)
{
	char wn[128] = "";
	const double t0 = backdrop_ms();
	const int r = back_copy_write(d, wl->path, pic, w + 2 * back_margin(w), h + 2 * back_margin(h), wl->src_size,
	                              wl->src_mtime_ns, wn, sizeof wn);
	back_write_note(r, wl->why, wn, backdrop_ms() - t0, note, notesz);
	return r;
}

/* The worker's read: the copy when it is the current one, else the pic0 (backdrop_load) and then the copy: written
 * here (wl NULL), or left to the caller in *wl. The frame at a screen of w x h (backdrop_frame). */
static inline uint8_t *backdrop_get(const struct back_disk *d, const char *dir, unsigned w, unsigned h, char *note,
                                    size_t notesz, struct back_write *wl)
{
	if (wl)
		wl->pending = false;
	char path[700], pic[640], why[128] = "";
	struct stat st;
	snprintf(pic, sizeof pic, "%s/sce_sys/pic0.png", dir);
	if (!slow_at(pic)) {
		snprintf(note, notesz, "its storage does not answer");
		return NULL;
	}
	if (!d || !back_copy_path(d->meta, dir, path, sizeof path) || stat(pic, &st))
		return backdrop_load(dir, w, h, note, notesz);
	slow_off();
	const int64_t mt = (int64_t)st.st_mtim.tv_sec * 1000000000 + st.st_mtim.tv_nsec;
	const double t0 = backdrop_ms();
	const unsigned fw = w + 2 * back_margin(w), fh = h + 2 * back_margin(h);
	uint8_t *out = back_copy_read(path, fw, fh, (uint64_t)st.st_size, mt, why, sizeof why);
	if (out) {
		snprintf(note, notesz, "the copy %ux%u (read and inflate %.0f ms)", fw, fh, backdrop_ms() - t0);
		return out;
	}
	struct back_write wr = { .pending = true, .src_size = (uint64_t)st.st_size, .src_mtime_ns = mt };
	snprintf(wr.path, sizeof wr.path, "%s", path);
	snprintf(wr.why, sizeof wr.why, "%s", why);
	char ld[200] = "its storage does not answer";
	out = slow_at(pic) ? backdrop_load(dir, w, h, ld, sizeof ld) : NULL;
	slow_off();
	if (!out) {
		snprintf(note, notesz, "%s", ld);
		return NULL;
	}
	if (wl) {
		*wl = wr;
		snprintf(note, notesz, "%s; %s: the copy written next", ld, wr.why);
		return out;
	}
	char cn[512];
	back_write_do(d, &wr, out, w, h, cn, sizeof cn);
	snprintf(note, notesz, "%s; %s", ld, cn);
	return out;
}

/* ---- the cache (step (a) of the backdrop's series, next_prompt-ui.md): pre-loading and keeping ----
 * One read costs 0.4 to 0.7 s on the dev PC (above), so the focus would arrive before its art. The cache keeps the
 * backdrops of the plan, the focused title and those one input away (home.h ui_neighbours), read in that order, and
 * the last ones used; a move of one step finds its backdrop ready and the screen shows it in the next frame. General
 * practice (pre-loading the neighbours, an LRU of decoded images): no written source for how the PS5's shell does it.
 *
 * The policy is pure (no files, no thread; shell/ui_layout_test section 13): an entry is a title's folder (its key,
 * so a library read again keeps what is still valid) and its picture (NULL: the title has none, kept so it is not
 * read again). The slots come from a byte budget (BACK_CACHE_BYTES) at the screen's size, at least BACK_SLOTS_MIN:
 * since the blur moved to the GPU (2026-11-19) a slot holds one frame, the screen and the box's margin: 1920 x 1080
 * 8 (89 MB), 2560 x 1080 8 (119 MB), 3840 x 2160 3 (134 MB). The plan holds at most slots - 1 titles,
 * so the picture on screen (held), the only one outside the plan never evicted, always has its slot too. */
#define BACK_CACHE_BYTES (128u << 20)
#define BACK_SLOTS_MIN  3u
#define BACK_SLOTS_MAX  8u
#define BACK_DIR        512u
#define BACK_STOP_MS    1500u   /* backdrop_stop: a picture read or its copy written takes less (0.4 to 0.7 s on the PC) */
#define BACK_WORKERS    2u      /* threads reading at once: the focused title's and the first neighbour's together */

struct back_entry {
	bool used;
	char dir[BACK_DIR];
	uint8_t *rgba;                  /* the frame (backdrop_frame); NULL: none (why in note) */
	char note[BACK_NOTE];
	unsigned long use;              /* the tick of its last use (inserted, or taken) */
};

struct back_cache {
	const struct slow_set *set;     /* the storages that do not answer: no folder there is read (NULL: a test's, none) */
	unsigned slots;
	struct back_entry e[BACK_SLOTS_MAX];
	unsigned long tick;
	int held;                       /* the entry on screen (-1: none) */
	unsigned plan_n;
	char plan[BACK_SLOTS_MAX][BACK_DIR];    /* the folders wanted, most wanted first ("": no folder, nothing to read) */
	char busy[BACK_WORKERS][BACK_DIR];      /* the folders being read, one a worker ("": none) */
	char away[128];                 /* the mount point whose folders are not read now ("": none; backdrop_hold) */
};

/* A title's folder is on the file system mounted at mp, by its path or, a link (the library's), by the link's text: the
 * folder itself is never looked at, so the answer costs that file system nothing. */
static inline bool back_on_mount(const char *mp, const char *dir)
{
	char to[4096];
	const size_t l = strlen(mp);
	if (!strncmp(dir, mp, l) && (!dir[l] || dir[l] == '/'))
		return true;
	const ssize_t n = readlink(dir, to, sizeof to - 1);
	to[n > 0 ? n : 0] = 0;
	return n > 0 && !strncmp(to, mp, l) && (!to[l] || to[l] == '/');
}

static inline unsigned back_slots(unsigned w, unsigned h)
{
	const uint64_t one = back_frame_bytes(w, h), n = one ? BACK_CACHE_BYTES / one : BACK_SLOTS_MAX;
	return n < BACK_SLOTS_MIN ? BACK_SLOTS_MIN : n > BACK_SLOTS_MAX ? BACK_SLOTS_MAX : (unsigned)n;
}

static inline void back_cache_init(struct back_cache *c, unsigned slots)
{
	memset(c, 0, sizeof(*c));
	c->slots = slots < BACK_SLOTS_MIN ? BACK_SLOTS_MIN : slots > BACK_SLOTS_MAX ? BACK_SLOTS_MAX : slots;
	c->held = -1;
}

static inline int back_cache_find(const struct back_cache *c, const char *dir)
{
	for (unsigned i = 0; i < c->slots; i++)
		if (c->e[i].used && !strcmp(c->e[i].dir, dir))
			return (int)i;
	return -1;
}

static inline bool back_cache_planned(const struct back_cache *c, const char *dir)
{
	for (unsigned i = 0; i < c->plan_n; i++)
		if (!strcmp(c->plan[i], dir))
			return true;
	return false;
}

/* The plan: the folders of the titles wanted, most wanted first, cut to slots - 1. True when it changed. */
static inline bool back_cache_plan(struct back_cache *c, const char *const *dirs, unsigned n)
{
	if (n > c->slots - 1)
		n = c->slots - 1;
	bool same = n == c->plan_n;
	for (unsigned i = 0; i < n && same; i++)
		same = !strcmp(c->plan[i], dirs[i]);
	if (same)
		return false;
	for (unsigned i = 0; i < n; i++)
		snprintf(c->plan[i], BACK_DIR, "%s", dirs[i]);
	c->plan_n = n;
	return true;
}

static inline bool back_cache_busy(const struct back_cache *c, const char *dir)
{
	for (unsigned i = 0; i < BACK_WORKERS; i++)
		if (!strcmp(c->busy[i], dir))
			return true;
	return false;
}

static inline bool back_cache_silent(const struct back_cache *c, const char *dir)
{
	const unsigned no = c->set ? atomic_load(&c->set->silent) | atomic_load(&c->set->closed) : 0;
	const int k = no ? slow_key(c->set, dir) : SLOW_NONE;
	return k >= 0 && (no >> k & 1u);
}

/* The next folder to read: the plan's first neither in the cache nor being read (NULL: none). */
static inline const char *back_cache_next(const struct back_cache *c)
{
	for (unsigned i = 0; i < c->plan_n; i++)
		if (c->plan[i][0] && back_cache_find(c, c->plan[i]) < 0 && !back_cache_busy(c, c->plan[i]) &&
		    !(c->away[0] && back_on_mount(c->away, c->plan[i])) && !back_cache_silent(c, c->plan[i]))
			return c->plan[i];
	return NULL;
}
/* The storages in mask answer again, or are others: a folder there with no picture is read again. */
static inline void back_cache_again(struct back_cache *c, unsigned mask)
{
	for (unsigned i = 0; c->set && i < c->slots; i++) {
		const int k = c->e[i].used && !c->e[i].rgba ? slow_key(c->set, c->e[i].dir) : SLOW_NONE;
		if (k >= 0 && (mask >> k & 1u))
			c->e[i].used = false;
	}
}

/* No folder on the file system mounted at mp is read from now on (NULL: all are again); true while one still is. */
static inline bool back_cache_hold(struct back_cache *c, const char *mp)
{
	snprintf(c->away, sizeof c->away, "%s", mp ? mp : "");
	for (unsigned i = 0; mp && i < BACK_WORKERS; i++)
		if (c->busy[i][0] && back_on_mount(mp, c->busy[i]))
			return true;
	return false;
}

/* The slot for a new entry: a free one, else the least recently used outside the plan and not held (-1: none, so
 * the new one is dropped; it cannot happen for a planned folder, the plan holding at most slots - 1). */
static inline int back_cache_victim(const struct back_cache *c)
{
	int v = -1;
	for (unsigned i = 0; i < c->slots; i++) {
		if (!c->e[i].used)
			return (int)i;
		if ((int)i == c->held || back_cache_planned(c, c->e[i].dir))
			continue;
		if (v < 0 || c->e[i].use < c->e[v].use)
			v = (int)i;
	}
	return v;
}

/* A folder's result into the cache (the picture is the cache's from here on, or freed when there is no slot). The
 * evicted entry's picture goes to *evicted for the caller to free (NULL: none). The entry's index, or -1. */
static inline int back_cache_put(struct back_cache *c, const char *dir, uint8_t *rgba, const char *note,
                                 uint8_t **evicted)
{
	*evicted = NULL;
	if (back_cache_find(c, dir) >= 0) {     /* already there (read twice): the new copy is not needed */
		*evicted = rgba;
		return back_cache_find(c, dir);
	}
	const int v = back_cache_victim(c);
	if (v < 0) {
		*evicted = rgba;
		return -1;
	}
	struct back_entry *e = &c->e[v];
	if (e->used)
		*evicted = e->rgba;
	e->used = true;
	snprintf(e->dir, sizeof e->dir, "%s", dir);
	e->rgba = rgba;
	snprintf(e->note, sizeof e->note, "%s", note);
	e->use = ++c->tick;
	return v;
}

/* The worker: BACK_WORKERS threads reading the plan's folders in order (each the first neither there nor being
 * read), the newest plan looked at again after each picture. The launcher sets the plan (backdrop_want) and takes the
 * focused title's picture once it is in the cache (backdrop_take). One picture takes 0.4 to 0.7 s on the PC, so
 * moves faster than that outrun the reads on a title's first visit (measured in shell/README, step (a)); a focus
 * that jumps past the plan waits for its own read (the second thread is free for it unless both are busy). Each thread
 * is a job (launcher/slow_io.h): one that a drive does not answer is left behind and another takes its place
 * (backdrop_turn). b->mu is never held during a file call. */
struct backdrop_job { struct slow_job j; struct backdrop_worker *b; unsigned id; };
struct backdrop_worker {
	struct slow_task task[BACK_WORKERS];
	struct slow_io *io, own;        /* the launcher's, or its own (a test's) */
	bool left;                      /* a thread was left behind: it still has the worker's address */
	pthread_mutex_t mu;
	pthread_cond_t cv;
	unsigned w, h;
	bool started, stop;
	struct back_disk disk;          /* where the copies on disk go (meta "": none) */
	struct back_cache c;
	unsigned loads;                 /* pictures read (the test counts them) */
};

static inline void backdrop_drop(struct slow_job *j) { free(j); }
static inline void backdrop_main(struct slow_job *j)
{
	const struct backdrop_job *sl = (const struct backdrop_job *)j;
	struct backdrop_worker *b = sl->b;
	pthread_mutex_lock(&b->mu);
	for (;;) {
		const char *nx;
		while (!b->stop && !(nx = back_cache_next(&b->c)))
			pthread_cond_wait(&b->cv, &b->mu);
		if (b->stop)
			break;
		char dir[BACK_DIR];
		snprintf(dir, sizeof dir, "%s", nx);
		snprintf(b->c.busy[sl->id], BACK_DIR, "%s", dir);
		pthread_mutex_unlock(&b->mu);
		char note[BACK_NOTE];
		struct back_write wl;
		wl.pending = false;
		uint8_t *rgba = backdrop_get(&b->disk, dir, b->w, b->h, note, sizeof note, &wl), *old = NULL;
		slow_off();
		/* the copy to write, from a copy of the picture: the cache's may be evicted while the deflate runs */
		uint8_t *dup = wl.pending && rgba ? malloc(back_frame_bytes(b->w, b->h)) : NULL;
		if (dup)
			memcpy(dup, rgba, back_frame_bytes(b->w, b->h));
		pthread_mutex_lock(&b->mu);
		if (atomic_load(&j->state) == SLOW_LEFT) {      /* another thread has this place: nothing here is used */
			free(rgba);
			free(dup);
			break;
		}
		b->loads++;
		b->c.busy[sl->id][0] = 0;
		if (rgba || !back_cache_silent(&b->c, dir))
			back_cache_put(&b->c, dir, rgba, note, &old);
		free(old);
		pthread_cond_broadcast(&b->cv);         /* the other thread may wait for a slot's change: it looks again */
		if (dup) {      /* the folder stays busy while its copy is written, so no other thread writes it too */
			snprintf(b->c.busy[sl->id], BACK_DIR, "%s", dir);
			pthread_mutex_unlock(&b->mu);
			char cn[512];
			back_write_do(&b->disk, &wl, dup, b->w, b->h, cn, sizeof cn);
			printf("[backdrop] %s: %s\n", dir, cn);
			free(dup);
			pthread_mutex_lock(&b->mu);
			b->c.busy[sl->id][0] = 0;
			pthread_cond_broadcast(&b->cv);
		}
	}
	pthread_mutex_unlock(&b->mu);
}
static inline bool backdrop_thread(struct backdrop_worker *b, unsigned i)
{
	struct backdrop_job *j = calloc(1, sizeof *j);
	if (!j)
		return false;
	j->j.run = backdrop_main;
	j->j.drop = backdrop_drop;
	j->b = b;
	j->id = i;
	return slow_start(b->io, &b->task[i], &j->j);
}

/* io: the launcher's (NULL: the worker's own, a test's). */
static inline int backdrop_start_on(struct backdrop_worker *b, unsigned w, unsigned h, const struct back_disk *disk,
                                    struct slow_io *io)
{
	memset(b, 0, sizeof(*b));
	b->io = io ? io : &b->own;
	b->w = w;
	b->h = h;
	if (disk)
		b->disk = *disk;
	back_cache_init(&b->c, back_slots(w, h));
	b->c.set = &b->io->set;
	if (pthread_mutex_init(&b->mu, NULL) || pthread_cond_init(&b->cv, NULL))
		return -1;
	b->started = true;
	for (unsigned i = 0; i < BACK_WORKERS; i++)
		if (!backdrop_thread(b, i))
			return -1;
	return 0;
}
static inline int backdrop_start(struct backdrop_worker *b, unsigned w, unsigned h, const struct back_disk *disk)
{
	return backdrop_start_on(b, w, h, disk, NULL);
}

/* Once a turn of the menu: a thread left behind (slow_turn) has its place taken by another; news (slow_news): what was not
 * read on those storages is tried again. */
static inline void backdrop_turn(struct backdrop_worker *b, unsigned news)
{
	for (unsigned i = 0; i < BACK_WORKERS; i++)
		if (slow_lost(&b->task[i])) {
			pthread_mutex_lock(&b->mu);
			b->left = true;
			b->c.busy[i][0] = 0;
			pthread_mutex_unlock(&b->mu);
			if (!backdrop_thread(b, i))
				b->task[i].lost++;
		}
	if (news) {
		pthread_mutex_lock(&b->mu);
		back_cache_again(&b->c, news);
		pthread_cond_broadcast(&b->cv);
		pthread_mutex_unlock(&b->mu);
	}
}

/* The plan: the folders of the titles to keep ready, the focused one first (home.h ui_neighbours; "": a title with
 * no folder). The same plan again costs nothing. */
static inline void backdrop_want(struct backdrop_worker *b, const char *const *dirs, unsigned n)
{
	pthread_mutex_lock(&b->mu);
	if (back_cache_plan(&b->c, dirs, n))
		pthread_cond_broadcast(&b->cv);
	pthread_mutex_unlock(&b->mu);
}

/* back_cache_hold for the workers: the internal SSD's pictures left alone while a delete works there (ssd_guard.h). */
static inline bool backdrop_hold(struct backdrop_worker *b, const char *mp)
{
	pthread_mutex_lock(&b->mu);
	const bool was = b->c.away[0], reads = back_cache_hold(&b->c, mp);
	if (was && !mp)
		pthread_cond_broadcast(&b->cv);
	pthread_mutex_unlock(&b->mu);
	return reads;
}

/* The picture of folder dir, when it is in the cache: true, *rgba the picture (NULL: none) and its note. It stays the
 * cache's, held (never evicted) until the next take of another folder or backdrop_stop. dir "": none at once. */
static inline bool backdrop_take(struct backdrop_worker *b, const char *dir, const uint8_t **rgba, char *note,
                                 size_t notesz)
{
	if (!dir[0]) {
		*rgba = NULL;
		snprintf(note, notesz, "not a library title (no folder)");
		pthread_mutex_lock(&b->mu);
		b->c.held = -1;
		pthread_mutex_unlock(&b->mu);
		return true;
	}
	pthread_mutex_lock(&b->mu);
	const int i = back_cache_find(&b->c, dir);
	if (i >= 0) {
		b->c.held = i;
		b->c.e[i].use = ++b->c.tick;
		*rgba = b->c.e[i].rgba;
		snprintf(note, notesz, "%s", b->c.e[i].note);
	}
	pthread_mutex_unlock(&b->mu);
	return i >= 0;
}

static inline void backdrop_stop(struct backdrop_worker *b)
{
	if (!b->started)
		return;
	pthread_mutex_lock(&b->mu);
	b->stop = true;
	pthread_cond_broadcast(&b->cv);
	pthread_mutex_unlock(&b->mu);
	/* the threads waited for, BACK_STOP_MS at most: one a drive does not answer is left, and with it what it may
	 * still look at (the process ends here) */
	for (unsigned i = 0, ms = 0; i < BACK_WORKERS; i++) {
		struct slow_job *j;
		while (!(j = slow_take(&b->task[i])) && b->task[i].j && ms++ < BACK_STOP_MS)
			nanosleep(&(struct timespec){ 0, 1000000 }, NULL);
		if (j)
			backdrop_drop(j);
		else if (b->task[i].j)
			b->left = true;
	}
	b->started = false;
	if (b->left)
		return;
	for (unsigned i = 0; i < b->c.slots; i++)
		free(b->c.e[i].rgba);
	memset(&b->c, 0, sizeof b->c);
	pthread_cond_destroy(&b->cv);
	pthread_mutex_destroy(&b->mu);
}

/* ---- the cross-fade (step (b) of the backdrop's series) ----
 * The prototype (shell/design/home.html): two images, #bgA and #bgB, `.bg img { transition: opacity 520ms
 * var(--ease) }` with --ease cubic-bezier(.2, .8, .2, 1); the new one fades in as the old one fades out, over the
 * ground. Here, the author's choices (2026-11-17): the prototype's 520 ms and curve, after the focus has stood
 * still BACK_SETTLE_MS (longer than the pad's 120 ms repeat, so a held direction crosses the titles without a fade
 * a title, and the art changes once it stops). The two pictures are the two slots of one backdrop texture (rows
 * 0..h-1 and h..2h-1). Two choices of mine: a picture faded to another is drawn opaque under it (the new one's
 * opacity alone makes the mix: a true cross-fade, where CSS's two opacities dip toward the ground at the middle);
 * faded to a title with none, it fades out to the ground. A move during a fade waits for its end (two slots: a
 * third picture would cut one of them on screen). */
#define BACK_FADE_MS    520u
#define BACK_SETTLE_MS  150u

/* CSS's cubic-bezier(x1, y1, x2, y2) at progress x in [0, 1] (CSS Easing Functions Level 1, "cubic Bezier easing
 * functions": the curve from (0, 0) to (1, 1) with those control points; x is the time's fraction, the result the
 * output's). x(t) is monotonic for x1, x2 in [0, 1], so t is found by bisection, to below 1e-9. */
static inline double back_bezier(double x1, double y1, double x2, double y2, double x)
{
	if (x <= 0)
		return 0;
	if (x >= 1)
		return 1;
	double lo = 0, hi = 1, t = x;
	for (unsigned i = 0; i < 40; i++) {
		t = (lo + hi) / 2;
		const double u = 1 - t, xt = 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t;
		if (xt < x)
			lo = t;
		else
			hi = t;
	}
	const double u = 1 - t;
	return 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t;
}

static inline double back_ease(double x)
{
	return back_bezier(.2, .8, .2, 1, x);
}

struct back_fade {
	int title[2];                   /* the title each slot holds (-1: none) */
	bool pic[2];                    /* the slot holds that title's picture (false: the title has none: the ground) */
	int cur;                        /* the slot on screen, or faded from (-1: nothing yet, the ground) */
	int next;                       /* the slot fading in (-1: no fade) */
	double t0;                      /* the fade's start, ms */
};

static inline void back_fade_init(struct back_fade *b)
{
	*b = (struct back_fade){ { -1, -1 }, { false, false }, -1, -1, 0 };
}

/* The titles' indices moved (the library read again): the slots keep their pictures, no title is theirs; the
 * focused one fades in again (over the same picture, if it is the same: nothing seen). */
static inline void back_fade_forget(struct back_fade *b)
{
	b->title[0] = b->title[1] = -1;
}

/* The slot to start fading in now, or -1. A fade starts when none is running, the focused title (focus, still
 * since focus_since, ms) is not the one on screen, its picture is ready (pic: it has one) and the focus has stood
 * still BACK_SETTLE_MS. The caller writes the picture into that slot before the frame that draws it. */
static inline int back_fade_start(struct back_fade *b, double now, int focus, double focus_since, bool ready, bool pic)
{
	if (b->next >= 0 && now - b->t0 >= BACK_FADE_MS) {     /* the fade ended */
		b->cur = b->next;
		b->next = -1;
	}
	if (b->next >= 0 || focus < 0 || !ready || now - focus_since < BACK_SETTLE_MS ||
	    (b->cur >= 0 && b->title[b->cur] == focus))
		return -1;
	const int s = b->cur < 0 ? 0 : 1 - b->cur;
	b->title[s] = focus;
	b->pic[s] = pic;
	b->next = s;
	b->t0 = now;
	return s;
}

/* The pictures to draw at now, in order (slot, opacity k / 2048, title): the one faded from, then the one fading
 * in at back_ease of the time. Returns how many (0..2). */
static inline unsigned back_fade_draw(const struct back_fade *b, double now, unsigned slot[2], unsigned a[2],
                                      int title[2])
{
	unsigned n = 0;
	if (b->next < 0 || now - b->t0 >= BACK_FADE_MS) {
		const int c = b->next >= 0 ? b->next : b->cur;
		if (c >= 0 && b->pic[c]) {
			slot[0] = (unsigned)c;
			a[0] = 2048;
			title[0] = b->title[c];
			n = 1;
		}
		return n;
	}
	const double e = back_ease((now - b->t0) / BACK_FADE_MS);
	const unsigned an = (unsigned)(e * 2048 + 0.5);
	if (b->cur >= 0 && b->pic[b->cur]) {
		const unsigned ac = b->pic[b->next] ? 2048 : 2048 - an;
		if (ac) {
			slot[n] = (unsigned)b->cur;
			a[n] = ac;
			title[n++] = b->title[b->cur];
		}
	}
	if (b->pic[b->next] && an) {
		slot[n] = (unsigned)b->next;
		a[n] = an;
		title[n++] = b->title[b->next];
	}
	return n;
}

/* The title page's sweep (shell/design/home.html, Aurora: .bg img { transition: opacity 520ms var(--ease), filter 420ms
 * var(--ease) }, body.page .bg img { filter: var(--page-filter) }, body.page .bg img.on { opacity: 1 }, .scrim and
 * #shafts { transition: opacity 420ms var(--ease) }, body.page .scrim { opacity: 0 }, .pscrim 0 -> 1 in 420 ms; .depth
 * stays). Measured in Edge (shell/design/measure/page-back.mjs, page-back-1920.txt): the filter interpolates function
 * by function (the two lists name the same functions in the same order), each at the same eased factor f of 420 ms as
 * the three opacities; the art's opacity at its own factor o of 520 ms. f = o = 0 is the Home's look, 1 the page's.
 * A close in the middle starts where the open stood (Edge also shortens its time, to 394 ms from 200 ms into the open:
 * here the time is whole, as the row's move: launcher/move.h). */
#define BACK_PAGE_MS    420u    /* the filter and the scrims */
#define BACK_PAGE_ART_MS 520u   /* the art's opacity */

/* Aurora's --page-filter (home.html [data-palette="aurora"] --page-filter: blur(0px) brightness(.9) saturate(1)
 * hue-rotate(0deg)) and body.page .bg img.on's opacity 1; ui_layout_test checks these against its text */
static const struct back_look back_page_aurora = { .blur = 0, .bright = .9, .sat = 1, .hue_deg = 0, .opacity = 1 };

/* The look at the sweep's factors f (the filter, .scrim) and o (the art's opacity): each number from home's to
 * page's; the colours and .depth home's. */
static inline void back_look_page(const struct back_look *home, const struct back_look *page, double f, double o,
                                  struct back_look *out)
{
	*out = *home;
	out->blur = home->blur + (page->blur - home->blur) * f;
	out->bright = home->bright + (page->bright - home->bright) * f;
	out->sat = home->sat + (page->sat - home->sat) * f;
	out->hue_deg = home->hue_deg + (page->hue_deg - home->hue_deg) * f;
	out->opacity = home->opacity + (page->opacity - home->opacity) * o;
	out->scrim_off = f;
}

/* The sweep's state: its two factors now, from where they stood when the page opened or closed to the end (1 open, 0
 * closed), each at back_ease of its own time. */
struct back_sweep {
	double f0, o0;          /* where the factors stood at the change */
	bool open;              /* the end: the page open (1) or closed (0) */
	double t0;              /* the change, ms (-1: at rest) */
};

static inline void back_sweep_at(const struct back_sweep *b, double now, float *f, float *o)
{
	const double end = b->open ? 1 : 0;
	if (b->t0 < 0) {
		*f = *o = (float)end;
		return;
	}
	const double ef = back_ease((now - b->t0) / BACK_PAGE_MS), eo = back_ease((now - b->t0) / BACK_PAGE_ART_MS);
	*f = (float)(b->f0 + (end - b->f0) * ef);
	*o = (float)(b->o0 + (end - b->o0) * eo);
}

/* The page opened (open) or closed at now, the factors standing at f and o; still: no sweep, the end at once. */
static inline void back_sweep_go(struct back_sweep *b, bool open, double now, float f, float o, bool still)
{
	b->open = open;
	b->f0 = f;
	b->o0 = o;
	b->t0 = still ? -1 : now;
}

/* Ended: both factors at the end (the caller's at rest from then on). */
static inline bool back_sweep_done(const struct back_sweep *b, double now)
{
	return b->t0 < 0 || now - b->t0 >= BACK_PAGE_ART_MS;
}

#endif /* ARIEL_LAUNCHER_BACKDROP_H */
