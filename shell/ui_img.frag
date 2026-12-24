#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - the launcher's images (sdk/PROPOSAL-game-library.md, point 4): the quad's color
// times the RGBA image atlas's texel at the interpolated uv, level 0 (set 0: binding 0 the image
// atlas, binding 1 a nearest sampler). The covers and the focus ring live in that atlas, drawn
// 1:1, so every pixel samples one texel. The same VS (ui.vert) and blend (straight alpha) as
// ui.frag.
layout(set = 0, binding = 0) uniform texture2D img;
layout(set = 0, binding = 1) uniform sampler smp;
layout(location = 0) in vec2 v_uv;
layout(location = 1) flat in vec4 v_color;
layout(location = 0) out vec4 out_color;

void main()
{
	out_color = v_color * textureLod(sampler2D(img, smp), v_uv, 0.0);
}
