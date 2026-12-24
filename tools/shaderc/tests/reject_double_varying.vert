#version 450
// refused: a 64-bit varying
layout(location = 0) flat out dvec2 v;
void main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); v = dvec2(gl_VertexIndex); }
