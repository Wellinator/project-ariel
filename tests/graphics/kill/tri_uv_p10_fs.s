// SPDX-License-Identifier: MIT
// Project Ariel - tri_uv_fs (ACO's code, aco/tri_uv_fs.bin) with its two flat inputs read through
// the P10 slot instead of P0: v_interp_mov_f32's VSRC 0 = P10, 1 = P20, 2 = P0 (LLVM AMDGPU
// SIInstrInfo.td InterpSlot; ACO reads flat inputs with P0, ac_llvm_build.c ac_build_fs_interp_mov
// too). Title H's interface pixel shader reads every flat input with P10 (2026-11-15, the dumped
// code), so this asks the board what P10 holds for a FLAT_SHADE input: the provoking vertex's
// value (tri_uv_test exact, as with P0) or something else (its flat B / A wrong).
// Inputs as tri_uv_fs: attr0 = the smooth barycentric pair, attr1 = the flat pair.
	s_mov_b32 m0, s0
	v_interp_p1_f32_e32 v2, v0, attr0.y
	v_interp_p1_f32_e32 v0, v0, attr0.x
	v_interp_mov_f32_e32 v3, p10, attr1.x
	v_interp_mov_f32_e32 v4, p10, attr1.y
	v_interp_p2_f32_e32 v2, v1, attr0.y
	v_interp_p2_f32_e32 v0, v1, attr0.x
	v_cvt_pkrtz_f16_f32_e32 v3, v3, v4
	v_cvt_pkrtz_f16_f32_e32 v0, v0, v2
	exp mrt0 v0, v0, v3, v3 done compr vm
	s_endpgm
