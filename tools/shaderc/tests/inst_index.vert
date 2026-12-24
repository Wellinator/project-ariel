#version 450
// gl_InstanceIndex alone (= instance id + start instance), no vertex input
void main() { gl_Position = vec4(float(gl_InstanceIndex), 0.0, 0.0, 1.0); }
