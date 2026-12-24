#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - the launcher's quads (sdk/PROPOSAL-launcher.md, point 2): the color from the
// quad, the alpha = the quad's alpha times the R8 atlas's coverage at the interpolated uv, level
// 0 (set 0: binding 0 the atlas, binding 1 a nearest sampler). Solid rectangles sample the
// atlas's block of 255. Blended straight-alpha, as the font atlas test of Phase 3
// (tri_tex_alpha.frag) with the color moved from the argument block to the vertex.
layout(set = 0, binding = 0) uniform texture2D atlas;
layout(set = 0, binding = 1) uniform sampler smp;
layout(location = 0) in vec2 v_uv;
layout(location = 1) flat in vec4 v_color;
layout(location = 0) out vec4 out_color;

void main()
{
	out_color = vec4(v_color.rgb, v_color.a * textureLod(sampler2D(atlas, smp), v_uv, 0.0).r);
}
