#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 3 step 3 (depth): tri.vert with a depth. The three positions (clip space,
// w = 1) and one z for the whole triangle come from the argument block; gl_VertexIndex picks the
// position. A flat triangle keeps every depth value exact: with the viewport's z range 0..1 the
// rasterizer's z is the argument itself (D32 stores it, D16 stores round(z * 65535)).
layout(push_constant) uniform Args {
	vec2 v0;
	vec2 v1;
	vec2 v2;
	float z;
} args;

void main()
{
	vec2 p = gl_VertexIndex == 0 ? args.v0 : (gl_VertexIndex == 1 ? args.v1 : args.v2);
	gl_Position = vec4(p, args.z, 1.0);
}
