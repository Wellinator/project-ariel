// SPDX-License-Identifier: MIT
// Project Ariel - power track S11: per-WGP health test (research/bc250-cu-count/facts.md section 5,
// "Detection (a per-CU test)"). Hand-written GFX10 ISA (wave64), the hwid.s pattern.
//
// Every lane runs a fixed workload whose answer the CPU computes on its own
// (wgp_health_analyze.h, wh_ref_init() and wh_expect()):
//   g    = wave_global * 64 + lane                     (wave_global = wg * waves_per_wg + wave)
//   seed = g & 0xFFFF
//   f    = float(seed); iters x  f = fma(f, 1 - 2^-11, 0.5)     VALU float (v_fma_f32, one rounding)
//   i    = seed;        iters x  i = i * 0x9E3779B1 + 0x7F4A7C15; i ^= i >> 15   VALU integer
//   lds  = LDS word written by lane (lane + 17) & 63 of the same wave: its i ^ 0x5A5A5A5A ^ its g
//          (ds_write_b32, s_waitcnt, ds_read_b32: the read crosses lanes)
//   gl   = in[seed ^ 0x5555]                           (global_load_dword from the host's table)
// and stores { f ^ g, i ^ g, lds, gl ^ i ^ g } (global_store_dwordx4) at
// data + wave_global * 1024 + lane * 16. g (< 2^22 for the test's at most 65536 waves) makes every
// lane's four words unique in the dispatch, although the seeds repeat every 1024 waves: a stale
// LDS word or a store landing in another wave's slot cannot match.
// Lane 0 then writes the wave's header { HW_ID1, HW_ID2, wg, wave | 0xA5180000 } at
// hdr + wave_global * 16. HW_ID1 / HW_ID2: s_getreg ids 23 / 24 (LLVM SIDefines.h ID_HW_ID1/2),
// fields as in hwid.s (Linux gc_10_1_0_sh_mask.h SQ_WAVE_HW_ID1, Mesa gfx10.json).
//
// LDS: GFX9+ DS instructions do not read M0 (LLVM GCNSubtarget.h, ldsRequiresM0Init() is
// getGeneration() < GFX9), so M0 is not set. s_waitcnt lgkmcnt(0) waits until the write has
// completed before the read is issued, so the read does not rely on any DS ordering rule; no
// barrier is needed because each wave reads only its own 256-byte slot. Float mode: the blob's FLOAT_MODE 0 (round to nearest even;
// f32 denormals flushed, which the chain never meets: f stays in [0.5, 65536)).
//
// Register inputs (user-SGPR table: s0=addr64@0 s2=u32@8 s3=u32@12 s4=addr64@16 s6=addr64@24;
// a u32 second, so that blob_test --generic's table corruptions apply):
//   s[0:1]  header base       s2      iters          s3      waves per workgroup (block / 64)
//   s[4:5]  data base         s[6:7]  input table (65536 dwords)
//   s8      workgroup id X (RSRC2.TGID_X_EN, right after the 8 user SGPRs)
//   v0      thread id X in the workgroup (TIDIG_COMP_CNT 0)
// Uses v0..v20 -> 21 VGPRs; s0..s20.
.text
.globl ariel_wgp_health
ariel_wgp_health:
	s_getreg_b32 s9, hwreg(HW_REG_HW_ID1)   // where this wave runs
	s_getreg_b32 s10, hwreg(HW_REG_HW_ID2)
	v_readfirstlane_b32 s11, v0             // thread id of lane 0
	s_lshr_b32 s11, s11, 6                  // wave index in the workgroup (wave64)
	s_mul_i32 s12, s8, s3                   // wg * waves_per_wg
	s_add_u32 s12, s12, s11                 // wave_global
	v_and_b32 v1, 63, v0                    // lane
	s_lshl_b32 s13, s12, 6
	v_or_b32 v3, s13, v1                    // g = wave_global * 64 + lane
	v_and_b32 v2, 0xffff, v3                // seed
	v_cvt_f32_u32 v12, v2                   // f (exact: seed < 2^24)
	v_mov_b32 v13, v2                       // i
	s_mov_b32 s15, 0x3f7fe000               // 1 - 2^-11
	s_mov_b32 s16, 0x9e3779b1
	s_mov_b32 s17, 0x7f4a7c15
	s_mov_b32 s14, s2                       // iteration counter
	s_cmp_eq_u32 s14, 0
	s_cbranch_scc1 chain_done
chain:
	v_fma_f32 v12, v12, s15, 0.5            // f = fma(f, A, 0.5)
	v_mul_lo_u32 v13, v13, s16              // i *= 0x9E3779B1
	v_add_nc_u32 v13, s17, v13              // i += 0x7F4A7C15
	v_lshrrev_b32 v5, 15, v13
	v_xor_b32 v13, v13, v5                  // i ^= i >> 15
	s_sub_u32 s14, s14, 1
	s_cmp_lg_u32 s14, 0
	s_cbranch_scc1 chain
chain_done:
	// LDS: this wave's slot is 256 bytes at wave * 256
	s_lshl_b32 s19, s11, 8
	v_lshlrev_b32 v7, 2, v1
	v_add_nc_u32 v7, s19, v7                // own word
	v_xor_b32 v9, 0x5a5a5a5a, v13
	v_xor_b32 v9, v9, v3                    // ^ g: the word is this lane's alone
	ds_write_b32 v7, v9
	v_add_nc_u32 v8, 17, v1
	v_and_b32 v8, 63, v8
	v_lshlrev_b32 v8, 2, v8
	v_add_nc_u32 v8, s19, v8                // word of lane (lane + 17) & 63
	s_waitcnt lgkmcnt(0)
	ds_read_b32 v14, v8
	// global load
	v_xor_b32 v10, 0x5555, v2
	v_lshlrev_b32 v10, 2, v10
	global_load_dword v15, v10, s[6:7]
	// data offset
	s_lshl_b32 s20, s12, 10
	v_lshlrev_b32 v11, 4, v1
	v_add_nc_u32 v11, s20, v11
	s_waitcnt vmcnt(0) lgkmcnt(0)
	v_xor_b32 v15, v15, v13                 // gl ^ i
	v_xor_b32 v15, v15, v3                  // ^ g
	v_xor_b32 v12, v12, v3                  // f ^ g
	v_xor_b32 v13, v13, v3                  // i ^ g
	global_store_dwordx4 v11, v[12:15], s[4:5]
	// header (lane 0)
	s_lshl_b32 s18, s12, 4
	s_or_b32 s11, s11, 0xa5180000           // wave | magic
	v_mov_b32 v20, s18
	v_mov_b32 v16, s9
	v_mov_b32 v17, s10
	v_mov_b32 v18, s8
	v_mov_b32 v19, s11
	s_mov_b64 exec, 1                       // lane 0 writes the header; the wave ends next
	global_store_dwordx4 v20, v[16:19], s[0:1]
	s_endpgm
