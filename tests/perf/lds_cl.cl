// SPDX-License-Identifier: MIT
// Project Ariel - Phase 4: the LDS test kernel in OpenCL C (LLVM), same computation and argument
// block as lds.comp: { u64 dst; u32 seed; }. -nogpulib: the work-group barrier is spelled as
// LLVM's device library spells it (release fence, s_barrier, acquire fence, workgroup scope).
#ifndef LDS_WORDS
#define LDS_WORDS 256
#endif

static inline void wg_barrier(void)
{
	__builtin_amdgcn_fence(__ATOMIC_RELEASE, "workgroup");
	__builtin_amdgcn_s_barrier();
	__builtin_amdgcn_fence(__ATOMIC_ACQUIRE, "workgroup");
}

// the mixer is lowbias32 of github.com/skeeto/hash-prospector (Unlicense)
static inline uint hash(uint x)
{
	x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
	return x;
}

__attribute__((reqd_work_group_size(256, 1, 1)))
__kernel void ariel_lds(__global uint *dst, uint seed)
{
	__local uint s[LDS_WORDS];
	uint l = __builtin_amdgcn_workitem_id_x(), wg = __builtin_amdgcn_workgroup_id_x();
	for (uint i = l; i < LDS_WORDS; i += 256u)
		s[i] = hash(wg * LDS_WORDS + i + seed);
	wg_barrier();
	uint acc = 0u;
	for (uint i = l; i < LDS_WORDS; i += 256u)
		acc = acc * 31u + s[(i + 64u) & (LDS_WORDS - 1)];
	wg_barrier();
	s[l] = acc;
	wg_barrier();
	for (uint st = 128u; st > 0u; st >>= 1) {
		if (l < st)
			s[l] += s[l + st];
		wg_barrier();
	}
	dst[wg * 256u + l] = acc ^ s[0];
}
