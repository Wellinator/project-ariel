// SPDX-License-Identifier: MIT
// Project Ariel - what the three parameter slots of a FLAT_SHADE input hold (tri_uv_test --ps,
// its pixels read by eye from the [px] lines: the test itself reports them as wrong).
// tri_uv_vs's flat pair (attr1) is (a, c): v0 (1, 0), v1 (0, 0), v2 (0, 1). Each channel is
// 0.5 + 0.25 * slot value, so 64 = -1, 128 = 0, 191 = 1 in UNORM8:
//   R = P10 of attr1.x   G = P0 of attr1.x   B = P20 of attr1.y   A = P20 of attr1.x
// Models (v0 provoking): the provoking value in P0 and zero in P10 / P20 -> (128, 191, 128, 128);
// the raw vertices v0, v1, v2 in P0, P10, P20 -> (128, 191, 191, 128); the barycentric deltas
// P10 = v1 - v0, P20 = v2 - v0 (what a smooth input holds) -> (64, 191, 191, 64). Title H reads
// its flat inputs with P10 from quads whose vertices carry the same values: raw gives the value,
// the other two give zero. Inputs as tri_uv_fs (SPI_PS_INPUT_ENA 0x2, v0 v1 = I J).
	s_mov_b32 m0, s0
	v_interp_mov_f32_e32 v2, p10, attr1.x
	v_interp_mov_f32_e32 v3, p0, attr1.x
	v_interp_mov_f32_e32 v4, p20, attr1.y
	v_interp_mov_f32_e32 v5, p20, attr1.x
	v_mul_f32_e32 v2, 0x3e800000, v2
	v_mul_f32_e32 v3, 0x3e800000, v3
	v_mul_f32_e32 v4, 0x3e800000, v4
	v_mul_f32_e32 v5, 0x3e800000, v5
	v_add_f32_e32 v2, 0.5, v2
	v_add_f32_e32 v3, 0.5, v3
	v_add_f32_e32 v4, 0.5, v4
	v_add_f32_e32 v5, 0.5, v5
	v_cvt_pkrtz_f16_f32_e32 v0, v2, v3
	v_cvt_pkrtz_f16_f32_e32 v1, v4, v5
	exp mrt0 v0, v0, v1, v1 done compr vm
	s_endpgm
