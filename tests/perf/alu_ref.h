/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - Phase 4: CPU reference for the ALU kernel (alu.comp, alu_cl.cl).
 *
 * Bit-exact by construction, in two arithmetic modes:
 *
 *   ALU_FUSED  t = fma(x, a, r): one rounding (C fmaf, IEEE 754 fusedMultiplyAdd). What
 *              LLVM emits for OpenCL fma (v_fma_f32 / v_fmac_f32), and ACO for OpFmaKHR.
 *   ALU_SPLIT  t = (x * a) + r, the product rounded to float first. What ACO emits for GLSL
 *              fma() on gfx10 (v_mad_f32 / v_mac_f32): Mesa splits ffma_weak into fmul + fadd
 *              (ac_nir.c: "gfx10 and older prefer MAD for F32"), and ACO's optimizer folds
 *              v_mul_f32 + v_add_f32 into v_mad_f32 only when FP32 denormals are flushed
 *              (aco_optimizer.cpp, no no-contract check: ACO treats the pair and v_mad_f32 as
 *              the same arithmetic in that mode; v_mad_f32 always flushes denormals,
 *              aco_ir.h enum fp_denorm).
 *
 * Every other operation is exact or correctly rounded in both: u32 multiply/add (mod 2^32),
 * u32 -> float of a 24-bit value (exact), scaling by 2^-24 / 0.5 / 2^-10 (exact), float add
 * (correctly rounded, round-to-nearest-even in both FLOAT_MODEs: round bits 0).
 *
 * The premise "no denormals" is checked, not assumed: with 0 < a_k < 1 every accumulator stays
 * bounded and non-negative (x' = a_k^2 x + (a_k + 1/2) r, r in [0, 1)) and its smallest positive
 * value is tracked; alu_ref_thread() reports
 * it so the caller can require it to be >= FLT_MIN (2^-126). If it holds, FTZ (ACO, FLOAT_MODE
 * 0xc0) and denormal-preserving (LLVM, 0xf0) modes give the same results for the same
 * instructions, and the only difference left is which instruction each compiler chose.
 *
 * Compile with -ffp-contract=off (the Makefile does): the split mode must not be fused by
 * the C compiler.
 */
#ifndef ARIEL_ALU_REF_H
#define ARIEL_ALU_REF_H

#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

enum alu_arith { ALU_FUSED = 0, ALU_SPLIT = 1 };

/* The argument block both compilers take (alu.comp push constants, alu_cl.cl kernargs). */
struct alu_args {
	uint64_t dst;
	uint32_t iters;
	uint32_t seed;
	float a;
} __attribute__((packed));
_Static_assert(sizeof(struct alu_args) == 20, "alu argument block");

#define ALU_WG          64u     /* threads per workgroup (local_size_x / reqd_work_group_size) */
#define ALU_FMA_PER_IT  16u     /* 8 accumulators x 2 */
#define ALU_FLOP_PER_IT (2u * ALU_FMA_PER_IT)

static inline float alu_madd(float x, float a, float r, enum alu_arith m)
{
	if (m == ALU_FUSED)
		return fmaf(x, a, r);
	volatile float p = x * a;       /* rounded to float, never fused (and -ffp-contract=off) */
	return p + r;
}

static inline uint32_t alu_bits(float f)
{
	uint32_t u;
	memcpy(&u, &f, 4);
	return u;
}

/* Result of thread i (XOR of the 8 accumulators' bit patterns); *min_pos gets the smallest positive accumulator value seen (if not NULL),
 * *nonfinite is set if any value was NaN/inf. */
static inline uint32_t alu_ref_thread(uint32_t i, uint32_t iters, uint32_t seed, float a, enum alu_arith m,
				   float *min_pos, int *nonfinite)
{
	uint32_t h = i * 0x9E3779B9u + seed;
	float x[8];
	x[0] = (float)(i & 1023u) * (1.0f / 1024.0f);
	for (int k = 1; k < 8; k++)
		x[k] = x[0] + 0.125f * (float)k;        /* 0.125, 0.25, ... 0.875: exact constants */
	float ak[8];
	for (int k = 0; k < 8; k++)
		ak[k] = a - (float)k * (1.0f / 4096.0f);    /* exact (see alu.comp) */
	float mn = FLT_MAX;
	int bad = 0;
	for (uint32_t j = 0; j < iters; j++) {
		h = h * 1664525u + 1013904223u;
		float r = (float)(h >> 8) * (1.0f / 16777216.0f);
		float q = r * 0.5f;
		for (int k = 0; k < 8; k++) {
			float t = alu_madd(x[k], ak[k], r, m);
			x[k] = alu_madd(t, ak[k], q, m);
			if (min_pos) {
				if (t > 0 && t < mn) mn = t;
				if (x[k] > 0 && x[k] < mn) mn = x[k];
				bad |= !isfinite(t) || !isfinite(x[k]);
			}
		}
	}
	if (min_pos)
		*min_pos = mn;
	if (nonfinite)
		*nonfinite = bad;
	uint32_t out = 0;
	for (int k = 0; k < 8; k++)
		out ^= alu_bits(x[k]);
	return out;
}

#endif /* ARIEL_ALU_REF_H */
