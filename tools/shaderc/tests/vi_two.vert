#version 450
// Phase 3 step 5: two vertex bindings. Location 0 is a vec4 read from R32G32B32_SFLOAT (w is the
// constant 1.0, radv_nir_optimize_vs_inputs_to_const); location 1 a uvec2 from binding 1, whose V#
// is the second of the table (byte 16).
layout(location = 0) in vec4 a_pos;
layout(location = 1) in uvec2 a_id;
layout(location = 0) flat out uvec2 v_id;
void main()
{
	gl_Position = a_pos;
	v_id = a_id;
}
