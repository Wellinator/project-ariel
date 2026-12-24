/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the full-screen overdraw scene and its model, shared by tests/perf/overdraw.c (the
 * SDK) and tools/radv-compare/vkwork.c (Vulkan on RADV, sdk/PROPOSAL-radv-compare.md), so both sides draw and
 * judge the same thing. Moved here unchanged from overdraw.c.
 *
 * One triangle per layer over the whole target (clip (-1,-1), (3,-1), (-1,3): its edges are off
 * screen); layer colors are multiples of 2^-11 (exact in FP16: tests/graphics/tri_blend_test.c's rule):
 * layer i < K-1 has channel c = (100 + 8 i + 20 c) / 2048, the last (1900, 1700, 1500, 1300) /
 * 2048, above every other in every channel, so MAX and opaque both end on the last layer.
 * The model chains tests/graphics/blend_ref.h over the layers from the background, for the
 * CB_BLEND0_CONTROL word given (0 = blending off). The word is the SDK's blend object's
 * (ariel_blend_control MAX, ONE, ONE, separate alpha): CPU only, no device.
 */
#ifndef ARIEL_PHASE4_OVERDRAW_SCENE_H
#define ARIEL_PHASE4_OVERDRAW_SCENE_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "ariel/draw.h"
#include "../graphics/blend_ref.h"

enum mode { MODE_OPAQUE, MODE_MAX };

/* one triangle over the whole target: its edges are off screen */
static const float k_full[6] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };
static const uint8_t k_bg[4] = { 0x20, 0x30, 0x40, 0x10 };

static void layer_color(unsigned i, unsigned k, float c[4])
{
	static const unsigned last[4] = { 1900, 1700, 1500, 1300 };
	for (unsigned ch = 0; ch < 4; ch++)
		c[ch] = (float)((i + 1 == k ? last[ch] : 100 + 8 * i + 20 * ch) / 2048.0);
}

/* The expected pixel after 'layers' layers (of k colors) over the background, and whether each
 * channel of the last step was exact. 0, or -1 (the model refused, or a rounding tie). */
static int model(uint32_t word, unsigned layers, unsigned k, uint8_t out[4], bool exact[4])
{
	uint8_t d[4];
	memcpy(d, k_bg, 4);
	for (unsigned ch = 0; ch < 4; ch++)
		exact[ch] = true;
	for (unsigned i = 0; i < layers; i++) {
		float c[4];
		layer_color(i, k, c);
		struct blend_in in = { .word = word, .mask = 0xF };
		for (unsigned ch = 0; ch < 4; ch++)
			in.src[ch] = c[ch];
		struct blend_out o;
		if (blend_ref(&in, d, &o) || o.tie)
			return -1;
		memcpy(d, o.byte, 4);
		memcpy(exact, o.exact, sizeof o.exact);
	}
	memcpy(out, d, 4);
	return 0;
}

static uint32_t pack(const uint8_t c[4])
{
	return (uint32_t)c[0] | (uint32_t)c[1] << 8 | (uint32_t)c[2] << 16 | (uint32_t)c[3] << 24;
}

static bool blend_object(struct ariel_blend_control *b)
{
	ariel_blend_control_init(b);
	bool ok = !ariel_blend_control_set_color(b, ARIEL_BLEND_ONE, ARIEL_BLEND_FUNC_MAX, ARIEL_BLEND_ONE);
	ok &= !ariel_blend_control_set_alpha(b, ARIEL_BLEND_ONE, ARIEL_BLEND_FUNC_MAX, ARIEL_BLEND_ONE);
	ariel_blend_control_set_separate_alpha(b, true);
	ariel_blend_control_set_enable(b, true);
	return ok;
}

#endif /* ARIEL_PHASE4_OVERDRAW_SCENE_H */
