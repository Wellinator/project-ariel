// SPDX-License-Identifier: MIT
// Project Ariel - title F, 2026-12-23: the flat apertures (tests/compute/lds_aperture_test.c).
//
// One workgroup = 64 threads = one wave64, 1 KiB of LDS (RSRC2.LDS_SIZE 2 granules).
// Register inputs (5 user SGPRs, ariel_cmd_dispatch):
//   s[0:1]  output buffer VA
//   s2      mode: bit 0 = run part (c); bit 1 = the mutant (b): its flat store uses s3:s4;
//           bit 2 = the control of (c): its flat store uses {s3, s4 + lane*4} instead of
//           {0x80000000, 256 + lane*4}
//   s3      mutant address high dword (a mapped global buffer's)
//   s4      mutant address low dword
//   v0      thread id X (RSRC2.TIDIG_COMP_CNT 0)
// Output dwords:
//   [0:1] src_shared_base (s_mov_b64)   [2:3] src_private_base (s_mov_b64)
//   [4:5] src_shared_limit              [6:7] src_private_limit
//   [8]   src_shared_base (s_mov_b32)   [9]   src_private_base (s_mov_b32)
//   [10]  (b)'s address high dword      [11]  (b)'s address low base
//   [64 .. 320) the whole 1 KiB of LDS read back with ds_read_b32 at the end
// LDS: every dword first set to the sentinel 0x5E5E5E5E with ds_write_b32.
//   (b) flat_store_dword {hi = (b)'s high dword, lo = base + lane*4}, value 0xB0000000 | lane
//   (c) flat_store_dword {hi = 0x80000000, lo = 256 + lane*4}, value 0xC0000000 | lane
//       (mode bit 2: {hi = s3, lo = s4 + lane*4}, a mapped global buffer, the control)
// Operands: src_shared_base / src_private_base / *_limit are the gfx9+ aperture operands (LLVM
// AMDGPU SIDefines.h, inline operand encodings 235..238; AMDGPUUsage.rst "Memory Spaces", flat
// address apertures). gfx10 counts flat stores in vscnt and flat LDS access in lgkmcnt (LLVM
// AMDGPUUsage.rst, memory model GFX10), so every flat store is followed by both waits.
// Uses v0..v12 -> 13 VGPRs.
.text
.globl lds_aperture
lds_aperture:
	s_mov_b64 s[6:7], src_shared_base
	s_mov_b64 s[8:9], src_private_base
	s_mov_b64 s[10:11], src_shared_limit
	s_mov_b64 s[12:13], src_private_limit
	s_mov_b32 s14, src_shared_base
	s_mov_b32 s15, src_private_base

	// (b)'s address: the shared base's high dword, low base 0; the mutant takes s3:s4
	s_mov_b32 s16, s7
	s_mov_b32 s17, 0
	s_bitcmp1_b32 s2, 1
	s_cselect_b32 s16, s3, s16
	s_cselect_b32 s17, s4, s17

	// part (a): the apertures, written by every lane (same value, same address)
	v_mov_b32 v1, 0
	v_mov_b32 v2, s6
	global_store_dword v1, v2, s[0:1] offset:0
	v_mov_b32 v2, s7
	global_store_dword v1, v2, s[0:1] offset:4
	v_mov_b32 v2, s8
	global_store_dword v1, v2, s[0:1] offset:8
	v_mov_b32 v2, s9
	global_store_dword v1, v2, s[0:1] offset:12
	v_mov_b32 v2, s10
	global_store_dword v1, v2, s[0:1] offset:16
	v_mov_b32 v2, s11
	global_store_dword v1, v2, s[0:1] offset:20
	v_mov_b32 v2, s12
	global_store_dword v1, v2, s[0:1] offset:24
	v_mov_b32 v2, s13
	global_store_dword v1, v2, s[0:1] offset:28
	v_mov_b32 v2, s14
	global_store_dword v1, v2, s[0:1] offset:32
	v_mov_b32 v2, s15
	global_store_dword v1, v2, s[0:1] offset:36
	v_mov_b32 v2, s16
	global_store_dword v1, v2, s[0:1] offset:40
	v_mov_b32 v2, s17
	global_store_dword v1, v2, s[0:1] offset:44

	// LDS sentinel: 4 dwords per lane cover all 256 dwords
	v_lshlrev_b32 v3, 2, v0                 // lane * 4
	v_mov_b32 v4, 0x5e5e5e5e
	ds_write_b32 v3, v4 offset:0
	ds_write_b32 v3, v4 offset:256
	ds_write_b32 v3, v4 offset:512
	ds_write_b32 v3, v4 offset:768
	s_waitcnt lgkmcnt(0)

	// part (b)
	v_add_nc_u32 v5, s17, v3
	v_mov_b32 v6, s16
	v_or_b32 v7, 0xb0000000, v0
	flat_store_dword v[5:6], v7
	s_waitcnt vmcnt(0) lgkmcnt(0)
	s_waitcnt_vscnt null, 0x0

	// part (c), only with mode bit 0
	s_bitcmp1_b32 s2, 0
	s_cbranch_scc0 skip_c
	v_add_nc_u32 v8, 0x100, v3
	v_bfrev_b32 v9, 1                       // 0x80000000, as the title builds it (s_brev_b32 s70, 1)
	s_bitcmp1_b32 s2, 2
	s_cbranch_scc0 c_store
	v_add_nc_u32 v8, s4, v3                 // the control of (c): the global buffer, lo s4 + lane*4
	v_mov_b32 v9, s3
c_store:
	v_or_b32 v10, 0xc0000000, v0
	flat_store_dword v[8:9], v10
	s_waitcnt vmcnt(0) lgkmcnt(0)
	s_waitcnt_vscnt null, 0x0
skip_c:

	// the whole LDS back to out[64 + i]
	v_add_nc_u32 v11, 0x100, v3             // output byte offset 256 + lane * 4
	ds_read_b32 v12, v3 offset:0
	s_waitcnt lgkmcnt(0)
	global_store_dword v11, v12, s[0:1] offset:0
	ds_read_b32 v12, v3 offset:256
	s_waitcnt lgkmcnt(0)
	global_store_dword v11, v12, s[0:1] offset:256
	ds_read_b32 v12, v3 offset:512
	s_waitcnt lgkmcnt(0)
	global_store_dword v11, v12, s[0:1] offset:512
	ds_read_b32 v12, v3 offset:768
	s_waitcnt lgkmcnt(0)
	global_store_dword v11, v12, s[0:1] offset:768
	s_endpgm
