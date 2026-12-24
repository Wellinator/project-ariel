#version 450
// instanced draws (sdk/PROPOSAL-instancing.md): a per-instance offset on its own binding
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec4 a_off;
void main() { gl_Position = vec4(a_pos + a_off.xyz, 1.0); }
