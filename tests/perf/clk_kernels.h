// SPDX-License-Identifier: MIT
/*
 * Project Ariel - power track, S7: the clocked kernels in S3b's interface (alu.comp -DARIEL_CLOCK's
 * 32-byte block in s0..s7, research/bc250-power-clock-under-load.md "The kernel"; S7's lds.comp
 * -DARIEL_CLOCK and mem.comp, research/bc250-power-characterization.md 5.1), each known by the name
 * in its blob header and its code's CRC-32 (the header's code_crc32, which ariel_shader_blob_parse()
 * checks against the code), with the bytes one workgroup writes at dst.
 *
 * Shared by pm_sample --load / --soak (which sizes its destination by the row) and alu_test --clock
 * (which accepts the alu_aco_clock row only: its destination and its CPU check are the ALU
 * kernel's). A blob in the interface that is not in this table is refused by both; a kernel
 * rebuilt with other code is refused until its row is updated (tests/perf/pm_words_test.py runs
 * every row's blob through pm_sample --check-only, the Makefile every row through alu_test --clock).
 * The iteration count does not change any row: each kernel's footprint is fixed by its workgroup
 * (alu.comp and lds.comp write dst[wg * 64 + l] once; mem.comp's loop wraps inside its slice,
 * chunk j mod MEM_CHUNKS).
 */
#ifndef ARIEL_PERF_CLK_KERNELS_H
#define ARIEL_PERF_CLK_KERNELS_H

#include <stdint.h>
#include <string.h>

#include "alu_ref.h"            /* ALU_WG */

struct clk_kernel {
	const char *name;
	uint32_t code_crc32;
	uint32_t dst_wg_bytes;
	const char *src;
};

static const struct clk_kernel clk_kernels[] = {
	{ "alu_aco_clock", 0x343B9CDFu, ALU_WG * 4u, "alu.comp -DARIEL_CLOCK: one dword per thread, dst[wg * 64 + l]" },
	{ "lds_aco_clock", 0x7070ABA0u, ALU_WG * 4u, "lds.comp -DARIEL_CLOCK: dst[wg * 64 + l] = acc" },
	{ "mem_aco_clock", 0x7042D629u, 128u * 256u,
	  "mem.comp: the slice dst + wg * MEM_SLICE, MEM_SLICE = MEM_CHUNKS 128 x 256 bytes" },
};

/* The ALU clock kernel's row: the only one alu_test --clock accepts. */
#define CLK_KERNEL_ALU (&clk_kernels[0])

/* The row whose name and code CRC-32 both match, NULL if none. */
static inline const struct clk_kernel *clk_kernel_find(const char *name, uint32_t code_crc32)
{
	for (unsigned i = 0; i < sizeof clk_kernels / sizeof clk_kernels[0]; i++)
		if (!strcmp(name, clk_kernels[i].name) && code_crc32 == clk_kernels[i].code_crc32)
			return &clk_kernels[i];
	return NULL;
}

#endif
