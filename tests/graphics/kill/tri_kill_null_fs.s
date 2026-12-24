// SPDX-License-Identifier: MIT
// Project Ariel - tri_kill_skip_fs.s with the export a wave with no lane left still makes: a
// null export with done (LLVM llvm/lib/Target/AMDGPU/SILateBranchLowering.cpp, generateEndPgm:
// "Generate "null export" if hardware is expecting PS to export", on GFX10+ when the shader has
// color or depth exports; ET_NULL where the target has one, which GFX10 does).
	s_mov_b32 m0, s4
	v_interp_p1_f32_e32 v2, v0, attr0.x
	v_interp_p2_f32_e32 v2, v1, attr0.x
	v_cvt_pkrtz_f16_f32_e64 v0, s0, s1
	v_cvt_pkrtz_f16_f32_e64 v3, s2, s3
	v_cmpx_ge_f32_e32 0.5, v2
	s_cbranch_execz .Lnull
	exp mrt0 v0, v0, v3, v3 done compr vm
	s_endpgm
.Lnull:
	exp null off, off, off, off done vm
	s_endpgm
