#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 3 step 4a (interpolants): tri.vert plus two varyings.
//   location 0, smooth: (a, b) = one-hot of vertices 0 and 1, so in the pixel shader they are
//                       the barycentric weights of v0 and v1 (the CPU reference computes them)
//   location 1, flat:   (a, c) = one-hot of vertices 0 and 2: (1, 0) if the provoking vertex is
//                       the first one, (0, 1) if it is the last one
// Every component is computed per vertex (not a constant, not a push constant) and read by
// tri_uv.frag, so RADV's link-time varying optimizations (nir_opt_varyings) have nothing to
// remove or propagate and its layout is the unlinked one.
layout(push_constant) uniform Args {
	vec2 v0;
	vec2 v1;
	vec2 v2;
} args;

layout(location = 0) out vec2 v_bary;
layout(location = 1) flat out vec2 v_prov;

void main()
{
	vec2 p = gl_VertexIndex == 0 ? args.v0 : (gl_VertexIndex == 1 ? args.v1 : args.v2);
	float a = gl_VertexIndex == 0 ? 1.0 : 0.0;
	float b = gl_VertexIndex == 1 ? 1.0 : 0.0;
	float c = gl_VertexIndex == 2 ? 1.0 : 0.0;
	gl_Position = vec4(p, 0.0, 1.0);
	v_bary = vec2(a, b);
	v_prov = vec2(a, c);
}
