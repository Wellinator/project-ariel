// SPDX-License-Identifier: MIT
// Project Ariel - pixel shaders whose waves end, when no lane is left, with an export that has done and
// enables no component: exp mrtN off, off, off, off done (compr) vm. For ../nolane_test (tests/plans/
// graphics-nolane.tests). One source; the Makefile picks a variant with --defsym:
//   MRTS=1|2|5   color targets exported, FP16 (SPI_SHADER_FP16_ABGR), compressed
//   Z=0|1|2      nothing, the depth (mrtz x), or the sample mask (mrtz z) before them
//   W32=0|1      the wave size (SPI_PS_IN_CONTROL.PS_W32_EN, written by the test)
//   NULLEND=1    the ending already measured fine instead: exp null off, off, off, off done vm
//
// A WAVE THAT ENDS WITH NO EXPORT FREEZES THE BOARD (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md). There are two
// paths here, each with its own s_endpgm right after an export with done, and one branch, to .Ldead. After any
// change: tools/shader_export_scan.py and ./nolane_check, which `make check` runs; nolane_test refuses, before it
// opens the device, a program whose shape is not this one.
//
// The shape is the title's in all 1059 programs of that form (2026-12-26): the live lanes kept in an SGPR pair,
// s_andn2 of the killed ones, s_cbranch_scc0 to the block after the first s_endpgm, exec = 0, the export to the
// target of the program's FIRST export (mrtz, else the highest color), s_endpgm. The first export has vm, the
// last done.
//
// Inputs (SPI_PS_INPUT_ENA 0x2, PERSP_CENTER): v0, v1 = I, J; attr0.y = tri_uv_vs's weight of vertex 1.
// s0 = scale, s1 = threshold, s2 = the primitive mask. A lane dies where fract(attr0.y * s0) < s1.
	s_mov_b32 m0, s2
.if W32
	s_mov_b32 s4, exec_lo
	s_wqm_b32 exec_lo, exec_lo
.else
	s_mov_b64 s[4:5], exec
	s_wqm_b64 exec, exec
.endif
	v_interp_p1_f32_e32 v2, v0, attr0.y
	v_interp_p2_f32_e32 v2, v1, attr0.y
	v_mul_f32_e32 v2, s0, v2
	v_fract_f32_e32 v2, v2
.if W32
	v_cmp_gt_f32_e32 vcc_lo, s1, v2
	s_andn2_b32 s4, s4, vcc_lo
	s_cbranch_scc0 .Ldead
	s_mov_b32 exec_lo, s4
.else
	v_cmp_gt_f32_e32 vcc, s1, v2
	s_andn2_b64 s[4:5], s[4:5], vcc
	s_cbranch_scc0 .Ldead
	s_mov_b64 exec, s[4:5]
.endif
	// FP16 pairs (low, high): v4 (1, 0), v5 (0, 1), v6 (0, 0), v7 (1, 1)
	v_mov_b32_e32 v4, 0x3c00
	v_mov_b32_e32 v5, 0x3c000000
	v_mov_b32_e32 v6, 0
	v_mov_b32_e32 v7, 0x3c003c00
.if Z == 1
	v_mov_b32_e32 v8, 0.5
	exp mrtz v8, off, off, off vm
.elseif Z == 2
	v_mov_b32_e32 v8, 1
	exp mrtz off, off, v8, off vm
.endif
.if MRTS == 5
	exp mrt4 v4, v4, v7, v7 compr vm
	exp mrt3 v7, v7, v5, v5 compr
	exp mrt2 v6, v6, v7, v7 compr
	exp mrt1 v5, v5, v5, v5 compr
.elseif MRTS == 2
.if Z
	exp mrt1 v5, v5, v5, v5 compr
.else
	exp mrt1 v5, v5, v5, v5 compr vm
.endif
.endif
.if MRTS == 1 && Z == 0
	exp mrt0 v4, v4, v5, v5 done compr vm
.else
	exp mrt0 v4, v4, v5, v5 done compr
.endif
	s_endpgm
.Ldead:
.if W32
	s_mov_b32 exec_lo, 0
.else
	s_mov_b64 exec, 0
.endif
.if NULLEND
	exp null off, off, off, off done vm
.elseif Z
	exp mrtz off, off, off, off done vm
.elseif MRTS == 5
	exp mrt4 off, off, off, off done compr vm
.elseif MRTS == 2
	exp mrt1 off, off, off, off done compr vm
.else
	exp mrt0 off, off, off, off done compr vm
.endif
	s_endpgm
