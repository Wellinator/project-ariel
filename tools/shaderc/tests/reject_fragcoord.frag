#version 450
// refused: gl_FragCoord (a fragment system value)
layout(location = 0) out vec4 out_color;
void main() { out_color = vec4(gl_FragCoord.xy, 0.0, 1.0); }
