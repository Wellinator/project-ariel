// SPDX-License-Identifier: MIT
// Project Ariel - ariel-shaderc regression: a pixel shader sampling a texture through the table.
#version 460
layout(set = 0, binding = 0) uniform texture2D tex;
layout(set = 0, binding = 1) uniform sampler smp;
layout(push_constant) uniform Args { vec2 uv; } args;
layout(location = 0) out vec4 color;
void main()
{
	color = textureLod(sampler2D(tex, smp), args.uv, 0.0);
}
