// SPDX-License-Identifier: MIT
// Project Ariel - Phase 2, step 5: where did each wave run? Hand-written GFX10 ISA (wave64).
//
// Every wave writes one 32-byte record (lane 0 only):
//   rec[wg * waves_per_wg + wave] = { HW_ID1, HW_ID2, wg, wave | 0xA5170000,
//                                     t0 lo, t0 hi, t1 lo, t1 hi }
// t0/t1: s_memrealtime before and after a busy wait of 'spin' s_sleep 1, so that
// waves stay resident long enough to spread over the GPU; the CPU only uses them
// to see which waves overlapped in time (not as absolute durations).
//
// HW_ID1 / HW_ID2 (s_getreg ids 23 / 24 on GFX10: LLVM SIDefines.h ID_HW_ID1/2,
// AMDGPUAsmUtils.cpp HW_REG_HW_ID1/2). Field layout identical in Linux
// gc_10_1_0_sh_mask.h SQ_WAVE_HW_ID1/2 and Mesa gfx10.json:
//   HW_ID1: WAVE_ID [4:0], SIMD_ID [9:8], WGP_ID [13:10], SA_ID [16], SE_ID [19:18]
//   HW_ID2: QUEUE_ID [3:0], PIPE_ID [5:4], ME_ID [9:8], STATE_ID [14:12], WG_ID [20:16],
//           VM_ID [27:24], COMPAT_LEVEL [30:29]
//
// Register inputs (user-SGPR table in the blob: s0=addr64@0 s2=u32@8 s3=u32@12):
//   s[0:1]  record buffer base address
//   s2      spin count (number of s_sleep 1)
//   s3      waves per workgroup (block / 64)
//   s4      workgroup id X (RSRC2.TGID_X_EN, right after the 4 user SGPRs)
//   v0      thread id X in the workgroup (TIDIG_COMP_CNT 0)
// Uses v0..v9 -> 10 VGPRs; s0..s11.
.text
.globl ariel_hwid
ariel_hwid:
	s_getreg_b32 s5, hwreg(HW_REG_HW_ID1)   // where this wave runs
	s_getreg_b32 s6, hwreg(HW_REG_HW_ID2)
	s_memrealtime s[8:9]                    // t0
	v_readfirstlane_b32 s7, v0              // thread id of lane 0
	s_lshr_b32 s7, s7, 6                    // wave index in the workgroup (wave64)
	s_cmp_eq_u32 s2, 0
	s_cbranch_scc1 done_spin
spin:
	s_sleep 1                               // ~64 clocks, nothing else
	s_sub_u32 s2, s2, 1
	s_cmp_lg_u32 s2, 0
	s_cbranch_scc1 spin
done_spin:
	s_memrealtime s[10:11]                  // t1
	s_mul_i32 s3, s4, s3                    // wg * waves_per_wg
	s_add_u32 s3, s3, s7                    // + wave
	s_lshl_b32 s3, s3, 5                    // * 32 bytes
	s_or_b32 s7, s7, 0xa5170000             // wave | magic
	s_waitcnt lgkmcnt(0)                    // both s_memrealtime results are in
	v_mov_b32 v5, s3                        // byte offset
	v_mov_b32 v1, s5
	v_mov_b32 v2, s6
	v_mov_b32 v3, s4
	v_mov_b32 v4, s7
	v_mov_b32 v6, s8
	v_mov_b32 v7, s9
	v_mov_b32 v8, s10
	v_mov_b32 v9, s11
	s_mov_b64 exec, 1                       // lane 0 writes the record; the wave ends next
	global_store_dwordx4 v5, v[1:4], s[0:1]
	global_store_dwordx4 v5, v[6:9], s[0:1] offset:16
	s_endpgm
