#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 3 step 1: flat color from the argument block. No inputs from the VS.
layout(push_constant) uniform Args {
	vec4 color;
} args;

layout(location = 0) out vec4 out_color;

void main()
{
	out_color = args.color;
}
