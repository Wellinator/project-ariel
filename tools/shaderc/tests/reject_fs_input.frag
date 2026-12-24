#version 450
// refused: a noperspective input (smooth or flat only)
layout(location = 0) noperspective in vec4 color;
layout(location = 0) out vec4 out_color;
void main() { out_color = color; }
