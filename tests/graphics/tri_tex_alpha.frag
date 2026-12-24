#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - mip levels and tiled textures (sdk/PROPOSAL-mips-tiling.md, step 4, board test 3):
// the font atlas shape. The color is the argument block's, the alpha the texture's red channel at the
// interpolated uv (an R8 atlas: coverage), level 0 as tri_tex.frag, through the resource table (set
// 0: binding 0 the texture, binding 1 the sampler). Blended straight-alpha over the target, it draws
// text as the launcher will.
layout(set = 0, binding = 0) uniform texture2D tex;
layout(set = 0, binding = 1) uniform sampler smp;
layout(push_constant) uniform Args {
	vec4 color;     /* .rgb used; the alpha comes from the texture */
} args;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 out_color;

void main()
{
	out_color = vec4(args.color.rgb, textureLod(sampler2D(tex, smp), v_uv, 0.0).r);
}
