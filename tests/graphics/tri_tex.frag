#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 3 step 4b (texture): the color is the texel at the interpolated uv,
// through the resource table (set 0: binding 0 the texture, binding 1 the sampler), level 0.
layout(set = 0, binding = 0) uniform texture2D tex;
layout(set = 0, binding = 1) uniform sampler smp;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 out_color;

void main()
{
	out_color = textureLod(sampler2D(tex, smp), v_uv, 0.0);
}
