#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 5: tests/graphics/tri.vert with its three positions at offset 16 of the push
// constants. In Vulkan the stages share one push-constant block, and the pixel shader
// (tests/graphics/tri.frag, unchanged) reads its color from bytes 0..15; in Ariel each stage has its own
// argument block. Used by `vkwork overdraw` only.
layout(push_constant) uniform Args {
	layout(offset = 16) vec2 v0;
	vec2 v1;
	vec2 v2;
} args;

void main()
{
	vec2 p = gl_VertexIndex == 0 ? args.v0 : (gl_VertexIndex == 1 ? args.v1 : args.v2);
	gl_Position = vec4(p, 0.0, 1.0);
}
