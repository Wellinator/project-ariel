#version 450
// refused: an attribute the shader reads, with no --vertex-attrib for its location
layout(location = 0) in vec4 pos;
void main() { gl_Position = pos; }
