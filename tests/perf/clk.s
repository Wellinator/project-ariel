// SPDX-License-Identifier: MIT
// Project Ariel - power track, S3: does s_memtime follow the GPU clock? Hand-written GFX10 ISA
// (wave64). The design: research/bc250-ps5-power-model.md section 10.
//
// Every wave writes one 64-byte record (lane 0 only):
//   rec[wg * waves_per_wg + wave] = { HW_ID1, wg, wave | 0xC1C70000, loops,
//                                     m0 lo, m0 hi, r0 lo, r0 hi,
//                                     m1 lo, m1 hi, r1 lo, r1 hi, 0, 0, 0, 0 }
// m0 / m1: s_memtime, r0 / r1: s_memrealtime, the first pair before and the second after a
// SALU-only loop of 'loops' iterations (no memory access in it). Both pairs are issued in the
// same order (s_memtime, then s_memrealtime), so each counter's read latency cancels in its own
// delta. The CPU (clk_test.c) checks m1 > m0 and r1 > r0; the ratio d(m) / d(r) is the reading
// the power track judges (clk_judge.py, on the PC).
//
// s_memtime / s_memrealtime: SMEM, no address operand, the 64-bit result in an SGPR pair
// (LLVM SMInstructions.td S_MEMTIME / S_MEMREALTIME, both with GFX10 encodings; "RDNA 1.0
// Instruction Set Architecture" 7.2.3 / 7.2.4). Like every SMEM read the result is only valid
// after s_waitcnt lgkmcnt(0) (ISA 4.4; SMEM returns may come back out of order, so only 0 is
// safe). What each counts on gfx10: research/bc250-ps5-power-model.md section 8.
//
// HW_ID1 (s_getreg id 23 on GFX10: LLVM SIDefines.h ID_HW_ID1, AMDGPUAsmUtils.cpp HW_REG_HW_ID1;
// layout in Linux gc_10_1_0_sh_mask.h SQ_WAVE_HW_ID1 and Mesa gfx10.json, as tests/compute/hwid.s):
//   WAVE_ID [4:0], SIMD_ID [9:8], WGP_ID [13:10], SA_ID [16], SE_ID [19:18]
//
// Register inputs (user-SGPR table in the blob: s0=addr64@0 s2=u32@8 s3=u32@12):
//   s[0:1]  record buffer base address
//   s2      loops (0: the loop is skipped)
//   s3      waves per workgroup (block / 64)
//   s4      workgroup id X (RSRC2.TGID_X_EN, right after the 4 user SGPRs)
//   v0      thread id X in the workgroup (TIDIG_COMP_CNT 0)
// Uses v0..v17 -> 18 VGPRs; s0..s16 -> 17 SGPRs.
.text
.globl ariel_clk
ariel_clk:
	s_getreg_b32 s6, hwreg(HW_REG_HW_ID1)   // where this wave runs
	v_readfirstlane_b32 s7, v0              // thread id of lane 0
	s_lshr_b32 s7, s7, 6                    // wave index in the workgroup (wave64)
	s_mov_b32 s5, s2                        // the loop counter (s2 is echoed in the record)
	s_memtime s[8:9]                        // m0
	s_memrealtime s[10:11]                  // r0
	s_waitcnt lgkmcnt(0)                    // both first reads are in before the loop
	s_cmp_eq_u32 s5, 0
	s_cbranch_scc1 done_loop
loop:
	s_sub_u32 s5, s5, 1                     // SALU only: no memory, no s_sleep
	s_cmp_lg_u32 s5, 0
	s_cbranch_scc1 loop
done_loop:
	s_memtime s[12:13]                      // m1
	s_memrealtime s[14:15]                  // r1
	s_waitcnt lgkmcnt(0)                    // both second reads are in
	s_mul_i32 s16, s4, s3                   // wg * waves_per_wg
	s_add_u32 s16, s16, s7                  // + wave
	s_lshl_b32 s16, s16, 6                  // * 64 bytes
	s_or_b32 s7, s7, 0xc1c70000             // wave | magic
	v_mov_b32 v17, s16                      // byte offset
	v_mov_b32 v1, s6
	v_mov_b32 v2, s4
	v_mov_b32 v3, s7
	v_mov_b32 v4, s2
	v_mov_b32 v5, s8
	v_mov_b32 v6, s9
	v_mov_b32 v7, s10
	v_mov_b32 v8, s11
	v_mov_b32 v9, s12
	v_mov_b32 v10, s13
	v_mov_b32 v11, s14
	v_mov_b32 v12, s15
	v_mov_b32 v13, 0
	v_mov_b32 v14, 0
	v_mov_b32 v15, 0
	v_mov_b32 v16, 0
	s_mov_b64 exec, 1                       // lane 0 writes the record; the wave ends next
	global_store_dwordx4 v17, v[1:4], s[0:1]
	global_store_dwordx4 v17, v[5:8], s[0:1] offset:16
	global_store_dwordx4 v17, v[9:12], s[0:1] offset:32
	global_store_dwordx4 v17, v[13:16], s[0:1] offset:48
	s_endpgm
