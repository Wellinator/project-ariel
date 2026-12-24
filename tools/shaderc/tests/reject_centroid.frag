#version 450
// refused: a centroid input (pixel-center interpolation only)
layout(location = 0) centroid in vec4 color;
layout(location = 0) out vec4 out_color;
void main() { out_color = color; }
