#version 450
#extension GL_ARB_shader_draw_parameters : require
// refused: gl_BaseInstance (only gl_InstanceIndex for now)
void main() { gl_Position = vec4(float(gl_BaseInstanceARB), 0.0, 0.0, 1.0); }
