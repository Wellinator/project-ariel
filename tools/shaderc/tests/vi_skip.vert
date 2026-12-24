#version 450
// Phase 3 step 5: only the z channel of a vec3 attribute is read: RADV's fetch skips the leading
// channels (one dword at the attribute offset + 8).
layout(location = 0) in vec3 a_pos;
void main()
{
	gl_Position = vec4(0.0, 0.0, a_pos.z, 1.0);
}
