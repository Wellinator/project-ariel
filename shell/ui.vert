#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - the launcher's quads (sdk/PROPOSAL-launcher.md, point 2): one vertex buffer
// (binding 0, stride 32): position in clip space vec2 at 0 (the CPU turns pixels into clip
// space), atlas uv vec2 at 8, color vec4 at 16. The color is flat: every vertex of a quad
// carries the same one, so nothing is interpolated.
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_color;

layout(location = 0) out vec2 v_uv;
layout(location = 1) flat out vec4 v_color;

void main()
{
	gl_Position = vec4(a_pos, 0.0, 1.0);
	v_uv = a_uv;
	v_color = a_color;
}
