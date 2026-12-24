#version 450
// the rate per attribute (the PS5 dword flag, sdk/PROPOSAL-instancing.md 3A): one binding, the
// position per vertex and the offset per instance
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec4 a_off;
void main() { gl_Position = vec4(a_pos + a_off.xyz, 1.0); }
