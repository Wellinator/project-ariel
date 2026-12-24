#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 3 step 5 (the cube): vertex input from one strided vertex buffer
// (binding 0: position vec3 at offset 0, uv vec2 at offset 12, stride 20), the transform from a
// uniform buffer (set 0, binding 2: one mat4, 64 bytes; 16 floats do not fit in user SGPRs next to
// the table pointer), one smooth varying (uv) for the pixel shader of step 4b (tri_tex.frag, set 0
// bindings 0 and 1). Set 0 is the union of both stages' bindings, as one Vulkan pipeline layout
// needs; the SDK gives each stage its own table.
layout(set = 0, binding = 2) uniform Xform {
	mat4 mvp;
} xf;

layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec2 a_uv;

layout(location = 0) out vec2 v_uv;

void main()
{
	gl_Position = xf.mvp * vec4(a_pos, 1.0);
	v_uv = a_uv;
}
