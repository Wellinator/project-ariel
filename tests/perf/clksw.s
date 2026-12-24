// SPDX-License-Identifier: MIT
// Project Ariel - power track, S4: the clock change's latency and whether in-flight work stalls.
// Hand-written GFX10 ISA (wave64), clk.s's style and register conventions. The design:
// research/bc250-power-clock-switch/design.md ("The parts").
//
// Every wave (one per workgroup) owns the region wave_base = base + wg * (64 + 16 N):
//   header, 16 dwords at wave_base (lane 0, written first):
//     { 0xC1C75A00, HW_ID1, wg, N, L, S, E, 0 x 9 }
//   then N samples of 16 bytes, sample i at wave_base + 64 + 16 i:
//     { m lo, m hi, r lo, r hi }   m: s_memtime, r: s_memrealtime
// Each sample: s_memtime, s_memrealtime, s_waitcnt lgkmcnt(0), the store (lane 0), then a SALU
// loop of L iterations, clk.s's loop byte for byte (the same register s5, the same three
// instructions: tests/perf/clksw_static.py checks it). The one optional stall sample S: the loop
// after sample S's store runs L + E iterations, so the extra cycles fall in the interval from
// sample S to S + 1 (the board control of the stall detector); S = 0xFFFFFFFF: none.
//
// s_memtime / s_memrealtime: SMEM, no address operand, the 64-bit result in an SGPR pair
// (LLVM SMInstructions.td S_MEMTIME / S_MEMREALTIME, both with GFX10 encodings; "RDNA 1.0
// Instruction Set Architecture" 7.2.3 / 7.2.4); the result is valid only after
// s_waitcnt lgkmcnt(0) (ISA 4.4). What each counts on gfx10: research/bc250-ps5-power-model.md
// section 8 (as clk.s).
//
// HW_ID1 (s_getreg id 23 on GFX10: LLVM SIDefines.h ID_HW_ID1, AMDGPUAsmUtils.cpp HW_REG_HW_ID1;
// layout in Linux gc_10_1_0_sh_mask.h SQ_WAVE_HW_ID1 and Mesa gfx10.json, as clk.s):
//   WAVE_ID [4:0], SIMD_ID [9:8], WGP_ID [13:10], SA_ID [16], SE_ID [19:18]
//
// global_store_dwordx4 vaddr, vdata, saddr: the SGPR-pair base plus a 32-bit VGPR offset (LLVM
// FLATInstructions.td GLOBAL_STORE_DWORDX4 with saddr; ISA 10.x "Global"), as clk.s.
//
// Register inputs (user-SGPR table in the blob, clksw_w1.json:
//   s0=addr64@0 s2=u32@8 s3=u32@12 s4=u32@16 s5=u32@20):
//   s[0:1]  sample buffer base address
//   s2      N, samples per wave (>= 1)
//   s3      L, loop iterations after each sample (0: the loop is skipped)
//   s4      S, the stall sample (0xFFFFFFFF: none)
//   s5      E, the stall's extra iterations (moved to s7: s5 is the loop counter, as in clk.s)
//   s6      workgroup id X (RSRC2.TGID_X_EN, right after the 6 user SGPRs)
//   v0      thread id X (TIDIG_COMP_CNT 0; unused: one wave per workgroup)
// Uses v0..v18 -> 19 VGPRs; s0..s17 -> 18 SGPRs.
.text
.globl ariel_clksw
ariel_clksw:
	s_mov_b32 s7, s5                        // E (s5 becomes the loop counter)
	s_getreg_b32 s8, hwreg(HW_REG_HW_ID1)   // where this wave runs
	s_lshl_b32 s10, s2, 4                   // 16 N
	s_add_u32 s10, s10, 64                  // + 64: the bytes of one wave's region
	s_mul_i32 s9, s6, s10                   // wave_base offset = wg * (64 + 16 N)
	s_add_u32 s11, s9, 64                   // the first sample's offset
	v_mov_b32 v17, s9                       // header offset
	v_mov_b32 v1, 0xc1c75a00                // magic
	v_mov_b32 v2, s8                        // HW_ID1
	v_mov_b32 v3, s6                        // wg
	v_mov_b32 v4, s2                        // N
	v_mov_b32 v5, s3                        // L
	v_mov_b32 v6, s4                        // S
	v_mov_b32 v7, s7                        // E
	v_mov_b32 v8, 0
	v_mov_b32 v9, 0
	v_mov_b32 v10, 0
	v_mov_b32 v11, 0
	v_mov_b32 v12, 0
	v_mov_b32 v13, 0
	v_mov_b32 v14, 0
	v_mov_b32 v15, 0
	v_mov_b32 v16, 0
	s_mov_b64 exec, 1                       // lane 0 writes the header and every sample
	global_store_dwordx4 v17, v[1:4], s[0:1]
	global_store_dwordx4 v17, v[5:8], s[0:1] offset:16
	global_store_dwordx4 v17, v[9:12], s[0:1] offset:32
	global_store_dwordx4 v17, v[13:16], s[0:1] offset:48
	s_mov_b32 s12, 0                        // i, the sample index
sample:
	s_memtime s[14:15]                      // m
	s_memrealtime s[16:17]                  // r
	s_waitcnt lgkmcnt(0)                    // both reads are in before the store
	s_lshl_b32 s13, s12, 4                  // 16 i
	s_add_u32 s13, s13, s11                 // + wave_base offset + 64
	v_mov_b32 v18, s13                      // the store's offset, from the sample index
	v_mov_b32 v1, s14                       // v1..v4: the previous store's data, read 9+ instructions ago
	v_mov_b32 v2, s15
	v_mov_b32 v3, s16
	v_mov_b32 v4, s17
	global_store_dwordx4 v18, v[1:4], s[0:1]
	s_mov_b32 s5, s3                        // the loop counter: L
	s_cmp_eq_u32 s12, s4                    // the stall sample?
	s_cbranch_scc0 no_stall
	s_add_u32 s5, s5, s7                    // L + E
no_stall:
	s_cmp_eq_u32 s5, 0
	s_cbranch_scc1 done_loop
loop:
	s_sub_u32 s5, s5, 1                     // SALU only: no memory, no s_sleep (clk.s's loop)
	s_cmp_lg_u32 s5, 0
	s_cbranch_scc1 loop
done_loop:
	s_add_u32 s12, s12, 1
	s_cmp_lg_u32 s12, s2
	s_cbranch_scc1 sample
	s_endpgm
