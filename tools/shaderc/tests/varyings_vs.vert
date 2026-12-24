#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - ariel-shaderc regression: VS varyings with holes in the locations (0, 3, 5):
// parameter i = the i-th written location (param_mask 0x29), as radv_set_vs_output_param().
layout(location = 0) out vec4 a;
layout(location = 3) flat out ivec2 b;
layout(location = 5) out float c;
void main()
{
	float v = float(gl_VertexIndex);
	gl_Position = vec4(v, -v, 0.0, 1.0);
	a = vec4(v, v * 2.0, v * 3.0, v * 4.0);
	b = ivec2(gl_VertexIndex, gl_VertexIndex + 7);
	c = v * 0.5;
}
