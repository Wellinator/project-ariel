#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - Phase 3 step 5: a pixel shader without resources that reads the cube's uv (one
// smooth vec2 at location 0). radv_cmp.py pairs it with tests/graphics/cube.vert so that descriptor set 0
// holds only the VS's uniform buffer (binding 2), at offset 0 in RADV's layout as in ours.
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 color;

void main()
{
	color = vec4(v_uv, 0.0, 1.0);
}
