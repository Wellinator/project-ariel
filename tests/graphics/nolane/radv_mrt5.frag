#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - the RADV reference of nolane_test's state: nolane_fs.s's kill and five targets, in GLSL.
layout(push_constant) uniform Args { layout(offset = 0) float scale; float threshold; } args;
layout(location = 0) in vec2 v_bary;
layout(location = 0) out vec4 o0;
layout(location = 1) out vec4 o1;
layout(location = 2) out vec4 o2;
layout(location = 3) out vec4 o3;
layout(location = 4) out vec4 o4;
void main()
{
	if (fract(v_bary.y * args.scale) < args.threshold)
		discard;
	o0 = vec4(1, 0, 0, 1);
	o1 = vec4(0, 1, 0, 1);
	o2 = vec4(0, 0, 1, 1);
	o3 = vec4(1, 1, 0, 1);
	o4 = vec4(1, 0, 1, 1);
}
