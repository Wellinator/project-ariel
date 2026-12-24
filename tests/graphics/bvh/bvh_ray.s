// SPDX-License-Identifier: MIT
// Project Ariel - does gfx1013 execute image_bvh_intersect_ray (32-bit node pointer, non-a16)?
// One wave64 (tests/graphics/bvh_test.c; plan tests/plans/graphics-bvh.tests). Hand-written GFX10 ISA.
//
// Lane i reads its 64-byte ray record rec[i] = { node, ray_extent, origin.xyz, dir.xyz,
// inv_dir.xyz, 5 pad } into v[4:14], the instruction's address operand in LLVM's order for the
// 32-bit, non-a16 form: node_ptr, ray_extent, ray_origin (3), ray_dir (3), ray_inv_dir (3), 11
// dwords (LLVM llvmorg-22.1.8 SIISelLowering.cpp lowering of amdgcn_image_bvh_intersect_ray:
// NumVAddrDwords 11, NodePtr, RayExtent, packLanes(RayOrigin, RayDir, RayInvDir);
// IntrinsicsAMDGPU.td int_amdgcn_image_bvh_intersect_ray). One contiguous VGPR range, no NSA: ACO
// does the same below GFX10_3 (Mesa 26.2.6 aco_select_nir_intrinsics.cpp
// visit_bvh64_intersect_ray_amd, "GFX10: cannot use NSA").
// The 4 result dwords go to out[i] (16 bytes). s8 = mode: 0 runs the instruction; 1 (the
// copy control) skips it and stores v[4:7] (the record's first 4 dwords) instead, so the
// dispatch, the loads, the stores and the readback are proven without the instruction.
//
// Register inputs (bvh_ray.json user table):
//   s[0:1] ray records (64-bit VA)   s[2:3] output (64-bit VA)
//   s[4:7] the BVH resource descriptor (4 dwords, bvh_test.c builds it as RADV does)
//   s8     mode
//   v0     thread id X (TIDIG_COMP_CNT 0)
.text
.globl ariel_bvh_ray
ariel_bvh_ray:
	v_lshlrev_b32 v1, 6, v0                 // record offset: 64 bytes a lane
	v_lshlrev_b32 v2, 4, v0                 // output offset: 16 bytes a lane
	global_load_dwordx4 v[4:7], v1, s[0:1]
	global_load_dwordx4 v[8:11], v1, s[0:1] offset:16
	global_load_dwordx3 v[12:14], v1, s[0:1] offset:32
	s_waitcnt vmcnt(0)
	s_cmp_eq_u32 s8, 0
	s_cbranch_scc0 copy
	image_bvh_intersect_ray v[16:19], v[4:14], s[4:7]
	s_waitcnt vmcnt(0)
	global_store_dwordx4 v2, v[16:19], s[2:3]
	s_endpgm
copy:
	global_store_dwordx4 v2, v[4:7], s[2:3]
	s_endpgm
