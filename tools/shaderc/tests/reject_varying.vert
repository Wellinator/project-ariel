#version 450
// refused: gl_PointSize (only gl_Position and generic varyings are supported)
void main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); gl_PointSize = 2.0; }
