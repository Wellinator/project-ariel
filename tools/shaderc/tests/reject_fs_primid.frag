#version 450
// refused: gl_PrimitiveID in the pixel shader (a non-generic input)
layout(location = 0) out vec4 out_color;
void main() { out_color = vec4(float(gl_PrimitiveID)); }
