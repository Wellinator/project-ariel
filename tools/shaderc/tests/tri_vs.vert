#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 3 step 1: one triangle. No vertex buffer: the three positions (clip
// space, z = 0, w = 1) come from the argument block (push constants -> user SGPRs) and
// gl_VertexIndex picks one. Constant offsets only (ariel_shaderc refuses dynamic ones).
layout(push_constant) uniform Args {
	vec2 v0;
	vec2 v1;
	vec2 v2;
} args;

void main()
{
	vec2 p = gl_VertexIndex == 0 ? args.v0 : (gl_VertexIndex == 1 ? args.v1 : args.v2);
	gl_Position = vec4(p, 0.0, 1.0);
}
