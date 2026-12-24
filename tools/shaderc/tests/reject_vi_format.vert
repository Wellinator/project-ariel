#version 450
// refused: a 16-bit vertex format (typed loads are not supported yet)
layout(location = 0) in vec2 a_uv;
void main() { gl_Position = vec4(a_uv, 0.0, 1.0); }
