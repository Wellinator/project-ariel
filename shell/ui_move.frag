#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - the launcher's quads through the eased move's VS (shell/ui_move.vert), with the
// mask of a window (the Library's .gridwrap mask-image in shell/design/home.html: a linear
// gradient, transparent at the window's top, opaque 20 px down, opaque until 120 px above its
// foot, transparent at its foot). ui.frag's colour and coverage, the alpha then times the mask.
// The VS gives the two ramps as distances in ramp lengths, linear in y and interpolated to the
// pixel's centre; the mask is the smaller, clamped to 0..1 and rounded to 8 bits as Edge's mask
// (measure/mask-1920.png: a grey under the mask is round(round(m 255) 128 / 255)). A quad
// without a mask has both ramps far above 1: the mask is 1, the alpha unchanged. Every step
// `precise` (no fused multiply-add), so launcher/ui.h ui_mask_at() computes the same mask.
layout(set = 0, binding = 0) uniform texture2D atlas;
layout(set = 0, binding = 1) uniform sampler smp;
layout(location = 0) in vec2 v_uv;
layout(location = 1) flat in vec4 v_color;
layout(location = 2) in vec2 v_ramp;
layout(location = 0) out vec4 out_color;

void main()
{
	precise float c = v_color.a * textureLod(sampler2D(atlas, smp), v_uv, 0.0).r;
	float m = clamp(min(v_ramp.x, v_ramp.y), 0.0, 1.0);
	precise float k = floor(m * 255.0 + 0.5);
	precise float m8 = k * (1.0 / 255.0);
	precise float a = c * m8;
	out_color = vec4(v_color.rgb, a);
}
