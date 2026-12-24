// SPDX-License-Identifier: MIT
// Project Ariel - a pixel shader that kills pixels and SKIPS its only export when no lane is
// left. FREEZES THE BOARD (3 of 3, 2026-11-15; BOARD-FACTS/hardware-ngg-cp-shaders "Shader compilers"): never in a plan.
// It was written as the shape of title H's interface shader, but that reading came from a dump
// cut at the shader's first s_endpgm (system/libs/agc_dump.c, fixed since): H's shader branches
// past that s_endpgm to "exp null off, off, off, off done vm; s_endpgm", LLVM's early-exit block.
// tri_kill_null_fs.s is the same code with that null export, the one LLVM and ACO emit.
//
// Inputs (SPI_PS_INPUT_ENA 0x2, PERSP_CENTER: the SDK loader's rule for smooth inputs):
// v0, v1 = I, J; attribute 0 = tri_uv_vs's barycentric pair, x = a, vertex 0's weight.
// s0..s3 = the color (tri_fs's argument block), s4 = the primitive mask (after the user SGPRs, as
// tri_uv_fs has it in s0 with none and H's shader in s3 with 3). Kept: a <= 0.5; killed: a > 0.5,
// the corner at vertex 0 (whole waves there keep no lane, waves on the line keep part).
	s_mov_b32 m0, s4
	v_interp_p1_f32_e32 v2, v0, attr0.x
	v_interp_p2_f32_e32 v2, v1, attr0.x
	v_cvt_pkrtz_f16_f32_e64 v0, s0, s1
	v_cvt_pkrtz_f16_f32_e64 v3, s2, s3
	v_cmpx_ge_f32_e32 0.5, v2
	s_cbranch_execz .Lend
	exp mrt0 v0, v0, v3, v3 done compr vm
.Lend:
	s_endpgm
