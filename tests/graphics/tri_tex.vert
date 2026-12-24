#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 3 step 4b (texture): tri.vert plus one smooth varying, the texture
// coordinate uv = p * 0.5 + 0.5 (clip space -> [0, 1] across the viewport). With the viewport
// covering the color target and w = 1, the pixel (x, y) gets uv = ((x + 0.5) / W, (y + 0.5) / H)
// up to the interpolation's rounding, so a nearest-filtered texture of the same size (or of an
// integer fraction of it) is read at exactly one texel per pixel, away from texel edges.
layout(push_constant) uniform Args {
	vec2 v0;
	vec2 v1;
	vec2 v2;
} args;

layout(location = 0) out vec2 v_uv;

void main()
{
	vec2 p = gl_VertexIndex == 0 ? args.v0 : (gl_VertexIndex == 1 ? args.v1 : args.v2);
	gl_Position = vec4(p, 0.0, 1.0);
	v_uv = p * 0.5 + 0.5;
}
