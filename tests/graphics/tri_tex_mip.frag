#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - mip levels (sdk/PROPOSAL-mips-tiling.md, step 3): the color is the texel at the
// interpolated uv with the level chosen by the texture unit from the screen-space derivatives of uv
// (implicit LOD), through the resource table (set 0: binding 0 the texture, binding 1 the sampler).
// tri_tex.frag with texture() in place of textureLod(..., 0).
layout(set = 0, binding = 0) uniform texture2D tex;
layout(set = 0, binding = 1) uniform sampler smp;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 out_color;

void main()
{
	out_color = texture(sampler2D(tex, smp), v_uv);
}
