// SPDX-License-Identifier: MIT
// Project Ariel - Phase 4: ALU-heavy compute, the OpenCL C side (LLVM, asb_pack.py --elf).
// Same computation and argument block as alu.comp: { u64 dst; u32 iters; u32 seed; float a; }
// -nogpulib: builtins only (__builtin_fmaf = llvm.fma.f32, always fused).
#pragma OPENCL FP_CONTRACT OFF

__attribute__((reqd_work_group_size(64, 1, 1)))
__kernel void ariel_alu(__global uint *dst, uint iters, uint seed, float a)
{
	uint i = __builtin_amdgcn_workgroup_id_x() * 64u + __builtin_amdgcn_workitem_id_x();
	uint h = i * 0x9E3779B9u + seed;
	float x0 = (float)(i & 1023u) * (1.0f / 1024.0f);
	float x1 = x0 + 0.125f, x2 = x0 + 0.25f, x3 = x0 + 0.375f;
	float x4 = x0 + 0.5f, x5 = x0 + 0.625f, x6 = x0 + 0.75f, x7 = x0 + 0.875f;
	float a0 = a, a1 = a - 1.0f / 4096.0f, a2 = a - 2.0f / 4096.0f, a3 = a - 3.0f / 4096.0f;
	float a4 = a - 4.0f / 4096.0f, a5 = a - 5.0f / 4096.0f, a6 = a - 6.0f / 4096.0f, a7 = a - 7.0f / 4096.0f;
	for (uint j = 0u; j < iters; j++) {
		h = h * 1664525u + 1013904223u;
		float r = (float)(h >> 8) * (1.0f / 16777216.0f);
		float q = r * 0.5f;
		x0 = __builtin_fmaf(__builtin_fmaf(x0, a0, r), a0, q);
		x1 = __builtin_fmaf(__builtin_fmaf(x1, a1, r), a1, q);
		x2 = __builtin_fmaf(__builtin_fmaf(x2, a2, r), a2, q);
		x3 = __builtin_fmaf(__builtin_fmaf(x3, a3, r), a3, q);
		x4 = __builtin_fmaf(__builtin_fmaf(x4, a4, r), a4, q);
		x5 = __builtin_fmaf(__builtin_fmaf(x5, a5, r), a5, q);
		x6 = __builtin_fmaf(__builtin_fmaf(x6, a6, r), a6, q);
		x7 = __builtin_fmaf(__builtin_fmaf(x7, a7, r), a7, q);
	}
	dst[i] = as_uint(x0) ^ as_uint(x1) ^ as_uint(x2) ^ as_uint(x3) ^ as_uint(x4) ^ as_uint(x5) ^
		 as_uint(x6) ^ as_uint(x7);
}
