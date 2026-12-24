#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 4, instanced cubes (sdk/PROPOSAL-instancing.md, 3A): tests/graphics/cube.vert plus
// one per-instance attribute. Binding 0 at vertex rate (position vec3 at 0, uv vec2 at 12, stride
// 20), binding 1 at instance rate (location 2: xyz = the instance's offset in object space,
// w = a uv scale, stride 16). The fetch index of location 2 is start instance + instance id
// (RADV's calc_vs_input_index_instance_rate(), divisor 1).
layout(set = 0, binding = 2) uniform Xform {
	mat4 mvp;
} xf;

layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_inst;

layout(location = 0) out vec2 v_uv;

void main()
{
	gl_Position = xf.mvp * vec4(a_pos + a_inst.xyz, 1.0);
	v_uv = a_uv * a_inst.w;
}
