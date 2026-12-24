// SPDX-License-Identifier: MIT
// Project Ariel - Phase 2, step 3 probe / step 4 shader: the fill in OpenCL C for LLVM.
// Build (step 3 probe, see tests/compute/README.md):
//   clang -x cl -cl-std=CL2.0 -target amdgcn-amd-amdhsa -mcpu=gfx1013 -mwavefrontsize64 -nogpulib -O2 fill_cl.cl -o fill_cl.co
// Same job as tests/compute/fill.s: dst[wg * 64 + tid] = value, one wave64 per workgroup.
// -nogpulib: no ROCm device libraries; use the compiler builtins directly.
__attribute__((reqd_work_group_size(64, 1, 1)))
__kernel void ariel_fill(__global uint *dst, uint value)
{
	uint i = __builtin_amdgcn_workgroup_id_x() * 64u + __builtin_amdgcn_workitem_id_x();
	dst[i] = value;
}
