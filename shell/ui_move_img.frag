#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - the launcher's images through the eased move's VS (shell/ui_move.vert), with the
// mask of a window: ui_img.frag's colour times the texel, the alpha then times the mask, as
// shell/ui_move.frag computes it (the same steps; launcher/ui.h ui_mask_at()).
layout(set = 0, binding = 0) uniform texture2D img;
layout(set = 0, binding = 1) uniform sampler smp;
layout(location = 0) in vec2 v_uv;
layout(location = 1) flat in vec4 v_color;
layout(location = 2) in vec2 v_ramp;
layout(location = 0) out vec4 out_color;

void main()
{
	precise vec4 c = v_color * textureLod(sampler2D(img, smp), v_uv, 0.0);
	float m = clamp(min(v_ramp.x, v_ramp.y), 0.0, 1.0);
	precise float k = floor(m * 255.0 + 0.5);
	precise float m8 = k * (1.0 / 255.0);
	precise float a = c.a * m8;
	out_color = vec4(c.rgb, a);
}
