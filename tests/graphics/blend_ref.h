/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - blending: the CPU reference of what the CB computes for one pixel
 * (tri_blend_test). The model blend_probe.c was run with (runs 20261105-150727 / -151918
 * -phase3-blendprobe; that file keeps its own copy, as run), plus the constant factors and the
 * write mask.
 *
 * Inputs: the CB_BLENDn_CONTROL word ([M-G10] gfx10.json: COLOR_SRCBLEND [4:0], COLOR_COMB_FCN
 * [7:5], COLOR_DESTBLEND [12:8], ALPHA_SRCBLEND [20:16], ALPHA_COMB_FCN [23:21], ALPHA_DESTBLEND
 * [28:24], SEPARATE_ALPHA_BLEND 29, ENABLE 30; enums BlendOp, CombFunc), the source color the pixel
 * shader exports (each component exact in FP16: SPI_SHADER_FP16_ABGR), the destination bytes
 * (UNORM8: d = byte / 255), the blend constant, the write mask (CB_TARGET_MASK's four bits of the
 * target: R, G, B, A from bit 0).
 *
 * Model: per channel, the color equation (the alpha channel: the alpha equation if
 * SEPARATE_ALPHA_BLEND, else the color one); ENABLE 0 = the source; MIN and MAX of the WEIGHTED
 * terms (src * S, dst * D): what this board does (blend_probe, bp-minmax), not Vulkan's / D3D's
 * unweighted definition; the result clamped to [0, 1] (CB_COLOR0_INFO.BLEND_CLAMP, UNORM) and
 * rounded to nearest (byte = floor(255 r + 0.5): the probe's straight-alpha run matched it in
 * every channel); a channel the mask does not write keeps the destination byte.
 *
 * Each expected byte comes with its tolerance class: exact (255 r is an integer: no rounding can
 * move it), or rounded (the test's --tol applies), and a flag for a result on a rounding tie
 * (inputs are chosen to avoid them).
 */
#ifndef ARIEL_PHASE3_BLEND_REF_H
#define ARIEL_PHASE3_BLEND_REF_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

struct blend_in {
	uint32_t word;          /* CB_BLENDn_CONTROL */
	double src[4];          /* R, G, B, A */
	double konst[4];        /* the blend constant (CB_BLEND_RED .. ALPHA) */
	unsigned mask;          /* 4 bits: write R, G, B, A */
};

struct blend_out {
	uint8_t byte[4];
	bool exact[4];          /* 255 * result is an integer (or the channel is not written) */
	bool tie;               /* some channel within 1e-6 of a rounding tie */
};

/* blend factor f for channel ch (3 = alpha); -1: not modelled (dual source, BOTH_*, gaps) */
static inline int blend_ref_factor(unsigned f, unsigned ch, const double s[4], const double d[4], const double k[4],
				   double *out)
{
	switch (f) {
	case 0: *out = 0; return 0;                             /* BLEND_ZERO */
	case 1: *out = 1; return 0;                             /* BLEND_ONE */
	case 2: *out = s[ch]; return 0;                         /* SRC_COLOR */
	case 3: *out = 1 - s[ch]; return 0;                     /* ONE_MINUS_SRC_COLOR */
	case 4: *out = s[3]; return 0;                          /* SRC_ALPHA */
	case 5: *out = 1 - s[3]; return 0;                      /* ONE_MINUS_SRC_ALPHA */
	case 6: *out = d[3]; return 0;                          /* DST_ALPHA */
	case 7: *out = 1 - d[3]; return 0;                      /* ONE_MINUS_DST_ALPHA */
	case 8: *out = d[ch]; return 0;                         /* DST_COLOR */
	case 9: *out = 1 - d[ch]; return 0;                     /* ONE_MINUS_DST_COLOR */
	case 10: *out = ch == 3 ? 1 : fmin(s[3], 1 - d[3]); return 0;   /* SRC_ALPHA_SATURATE */
	case 13: *out = k[ch]; return 0;                        /* CONSTANT_COLOR */
	case 14: *out = 1 - k[ch]; return 0;                    /* ONE_MINUS_CONSTANT_COLOR */
	case 19: *out = k[3]; return 0;                         /* CONSTANT_ALPHA */
	case 20: *out = 1 - k[3]; return 0;                     /* ONE_MINUS_CONSTANT_ALPHA */
	default: return -1;
	}
}

/* The expected pixel over the destination bytes dst (R, G, B, A). 0, or -1 if the word has a factor
 * or function the model does not have. */
static inline int blend_ref(const struct blend_in *in, const uint8_t dst[4], struct blend_out *o)
{
	double d[4];
	for (unsigned i = 0; i < 4; i++)
		d[i] = dst[i] / 255.0;
	const uint32_t cb = in->word;
	const bool sep = cb >> 29 & 1, enable = cb >> 30 & 1;
	o->tie = false;
	for (unsigned ch = 0; ch < 4; ch++) {
		if (!(in->mask >> ch & 1)) {
			o->byte[ch] = dst[ch];
			o->exact[ch] = true;
			continue;
		}
		const bool alpha = ch == 3 && sep;
		const unsigned sf = alpha ? cb >> 16 & 31 : cb & 31, fn = alpha ? cb >> 21 & 7 : cb >> 5 & 7;
		const unsigned df = alpha ? cb >> 24 & 31 : cb >> 8 & 31;
		double r;
		if (!enable) {
			r = in->src[ch];
		} else {
			double S, D;
			if (blend_ref_factor(sf, ch, in->src, d, in->konst, &S) ||
			    blend_ref_factor(df, ch, in->src, d, in->konst, &D))
				return -1;
			const double a = in->src[ch] * S, b = d[ch] * D;
			switch (fn) {
			case 0: r = a + b; break;               /* COMB_DST_PLUS_SRC */
			case 1: r = a - b; break;               /* COMB_SRC_MINUS_DST */
			case 2: r = fmin(a, b); break;          /* COMB_MIN_DST_SRC: the weighted terms */
			case 3: r = fmax(a, b); break;          /* COMB_MAX_DST_SRC */
			case 4: r = b - a; break;               /* COMB_DST_MINUS_SRC */
			default: return -1;
			}
		}
		r = fmin(1.0, fmax(0.0, r)) * 255.0;
		const double frac = r - floor(r);
		o->exact[ch] = frac < 1e-9 || frac > 1.0 - 1e-9;
		o->tie |= fabs(frac - 0.5) < 1e-6;
		o->byte[ch] = (uint8_t)floor(r + 0.5);
	}
	return 0;
}

#endif /* ARIEL_PHASE3_BLEND_REF_H */
