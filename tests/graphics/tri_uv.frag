#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 3 step 4a (interpolants): the color is the varyings themselves.
//   R, G = the smooth barycentric weights of v0, v1 (perspective-correct; w = 1, so linear)
//   B, A = the flat pair: (1, 0) when the provoking vertex is v0
layout(location = 0) in vec2 v_bary;
layout(location = 1) flat in vec2 v_prov;
layout(location = 0) out vec4 out_color;

void main()
{
	out_color = vec4(v_bary, v_prov);
}
