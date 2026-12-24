#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 4, instanced cubes (sdk/PROPOSAL-instancing.md): tests/graphics/cube.vert placed
// by gl_InstanceIndex alone (= instance id + start instance in Vulkan), no per-instance buffer: a
// grid of 16 columns, 2.5 units apart. Binding 0 at vertex rate as the cube's.
layout(set = 0, binding = 2) uniform Xform {
	mat4 mvp;
} xf;

layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec2 a_uv;

layout(location = 0) out vec2 v_uv;

void main()
{
	int i = gl_InstanceIndex;
	vec3 off = vec3(float(i % 16), float(i / 16), 0.0) * 2.5;
	gl_Position = xf.mvp * vec4(a_pos + off, 1.0);
	v_uv = a_uv;
}
