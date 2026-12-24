#version 450
// SPDX-License-Identifier: MIT
// Project Ariel - ariel-shaderc regression: PS inputs with holes, smooth and flat (locations 3
// flat, 5 and 7 smooth): input i = the i-th read location (input_mask 0xa8, flat_mask 0x08), as
// ac_nir_assign_fs_input_locations(). Location 7 is written by no VS here: the SDK's input table
// gives it the default value.
layout(location = 3) flat in ivec2 b;
layout(location = 5) in float c;
layout(location = 7) in vec2 d;
layout(location = 0) out vec4 color;
void main()
{
	color = vec4(float(b.x), float(b.y), c, d.x + d.y);
}
