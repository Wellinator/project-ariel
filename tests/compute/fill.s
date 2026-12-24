// SPDX-License-Identifier: MIT
// Project Ariel - Phase 2, step 1: compute fill, hand-written GFX10 ISA (wave64).
//
// One workgroup = 64 threads = one wave; each thread stores one dword:
//   dst[(wg * 64 + tid)] = value
//
// Register inputs (programmed by ariel_cmd_dispatch, see sdk/include/ariel/compute.h):
//   s[0:1]  COMPUTE_USER_DATA_0/1: destination base address (64-bit VA)
//   s2      COMPUTE_USER_DATA_2:   fill value
//   s3      workgroup id X (RSRC2.TGID_X_EN, placed right after the 3 user SGPRs)
//   v0      thread id X in the workgroup (RSRC2.TIDIG_COMP_CNT = 0)
// Uses v0..v2 -> 3 VGPRs.
.text
.globl ariel_fill
ariel_fill:
	s_lshl_b32 s4, s3, 6                    // s4 = wg * 64
	v_add_nc_u32 v1, s4, v0                 // v1 = global thread index
	v_lshlrev_b32 v1, 2, v1                 // byte offset
	v_mov_b32 v2, s2                        // value
	global_store_dword v1, v2, s[0:1]       // SADDR form: 64-bit base in SGPRs + 32-bit VGPR offset
	s_endpgm
