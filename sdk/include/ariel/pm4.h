/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - PM4 definitions and small emit helpers.
 *
 * RULE: no value here comes from memory. Every constant cites its source.
 * Sources checked on 2026-11-04 (master/main branches):
 *   [K-NVD]  linux: drivers/gpu/drm/amd/amdgpu/nvd.h       (PM4 for the Navi/GFX10 family)
 *   [M-SID]  mesa:  src/amd/common/sid.h                   (PKT3, PKT3_NOP_PAD)
 *   [M-CPDMA]mesa:  src/amd/vulkan/radv_cp_dma.c           (how RADV emits DMA_DATA)
 *   [M-CS]   mesa:  src/amd/vulkan/winsys/amdgpu/radv_amdgpu_cs.c (IB padding with NOP)
 *   [M-INFO] mesa:  src/amd/common/ac_gpu_info.c           (ib_pad_dw_mask, cp_dma_use_L2)
 * Verified on the board in Phase 0 (run 20261104-125203-phase0).
 */
#ifndef ARIEL_PM4_H
#define ARIEL_PM4_H

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

/* Type-3 header: TYPE[31:30]=3 | COUNT[29:16] | OPCODE[15:8] | PREDICATE[0]
 * COUNT = (number of body dwords) - 1.  [K-NVD] PACKET3(); [M-SID] PKT3(). */
#define PM4_TYPE3               3u
#define PM4_PKT3(op, count) \
	((PM4_TYPE3 << 30) | (((uint32_t)(count) & 0x3FFFu) << 16) | (((uint32_t)(op) & 0xFFu) << 8))

/* Opcodes. [K-NVD], [M-SID]. */
#define PM4_OP_NOP              0x10u
/* The index size (the PS5's DcbSetIndexSize): one body dword, VGT_INDEX_16 0 / VGT_INDEX_32 1.
 * [K-NVD] PACKET3_INDEX_TYPE; [M-SID] PKT3_INDEX_TYPE ("GFX6-8": RADV emits it below GFX9,
 * radv_cmd_buffer.c radv_emit_draw_registers()). On the board's GFX10 CP it leaves the state of a
 * VGT_INDEX_TYPE write (run 20261105-123435-phase3-idxtype). Used by ariel/draw.h. */
#define PM4_OP_INDEX_TYPE       0x2Au
#define PM4_OP_DMA_DATA         0x50u

/* Header-only NOP (COUNT=0x3fff == -1, no body). GFX7+. [M-SID], [M-CS]. */
#define PM4_NOP_PAD             PM4_PKT3(PM4_OP_NOP, 0x3FFFu)

/* GFX/compute IB padding: multiple of 8 dwords. [M-INFO]. */
#define PM4_GFX_IB_PAD_DW       8u

/* ---- DMA_DATA (GFX7+), layout [K-NVD] ------------------------------------
 *   header | CONTROL | SRC_LO/DATA | SRC_HI | DST_LO | DST_HI | COMMAND|BYTE_COUNT */
#define DMA_DATA_BODY_DW        6u
#define DMA_DATA_ENGINE(x)      ((uint32_t)(x) << 0)   /* 0 = ME, 1 = PFP */
#define   DMA_DATA_ENGINE_ME    0u
#define DMA_DATA_DST_SEL(x)     ((uint32_t)(x) << 20)
#define   DMA_DATA_DST_ADDR_L2  3u                     /* DST_ADDR using L2 */
#define DMA_DATA_SRC_SEL(x)     ((uint32_t)(x) << 29)
#define   DMA_DATA_SRC_DATA     2u                     /* immediate value */
#define   DMA_DATA_SRC_ADDR_L2  3u                     /* SRC_ADDR using L2 (copies; RADV CP_DMA_USE_L2) */
/* Copies: keep src/dst/size 32-byte aligned (RADV realigns CP DMA copies to
 * SI_CPDMA_ALIGNMENT = 32 in radv_cp_dma.c). */
#define DMA_DATA_COPY_ALIGN     32u
#define DMA_DATA_CP_SYNC        (1u << 31)             /* CP waits for the DMA */
#define DMA_DATA_BYTE_COUNT_MASK 0x03FFFFFFu           /* [25:0] */
/* Conservative per-packet size (well below BYTE_COUNT's limit); see Phase 0. */
#define DMA_DATA_CHUNK_BYTES    (1u << 20)

/* Pad an IB to a multiple of pad_dw with one NOP ([M-CS]). Returns the new length. */
static inline unsigned ariel_pm4_pad(uint32_t *ib, unsigned n, unsigned pad_dw)
{
	unsigned rem = n % pad_dw;
	if (!rem)
		return n;
	unsigned fill = pad_dw - rem;
	if (fill == 1) {
		ib[n++] = PM4_NOP_PAD;
	} else {
		ib[n++] = PM4_PKT3(PM4_OP_NOP, fill - 2);   /* body = fill-1 dwords */
		for (unsigned i = 0; i < fill - 1; i++)
			ib[n++] = 0;
	}
	return n;
}

/* Dwords needed by ariel_pm4_fill() for 'bytes'; UINT_MAX when that does not fit an unsigned (a
 * wrapped count would pass the callers' room check). */
static inline unsigned ariel_pm4_fill_dw(uint64_t bytes)
{
	const uint64_t dw = (bytes / DMA_DATA_CHUNK_BYTES + (bytes % DMA_DATA_CHUNK_BYTES != 0)) *
			    (uint64_t)(1 + DMA_DATA_BODY_DW);
	return dw > UINT_MAX ? UINT_MAX : (unsigned)dw;
}

/* Emit DMA_DATA packets that fill [va, va+bytes) with 'value' through L2.
 * 'sync_last' sets CP_SYNC on the final packet (needed before a fence or any
 * packet that depends on the data). Returns dwords written, or -1 if it does
 * not fit or 'bytes' is not a multiple of 4. */
static inline int ariel_pm4_fill(uint32_t *ib, unsigned max_dw, uint64_t va, uint64_t bytes,
				 uint32_t value, bool sync_last)
{
	unsigned n = 0;
	if (bytes % 4 || ariel_pm4_fill_dw(bytes) > max_dw)
		return -1;
	while (bytes) {
		uint32_t chunk = bytes > DMA_DATA_CHUNK_BYTES ? DMA_DATA_CHUNK_BYTES : (uint32_t)bytes;
		bool last = (bytes == chunk);
		ib[n++] = PM4_PKT3(PM4_OP_DMA_DATA, DMA_DATA_BODY_DW - 1);
		ib[n++] = DMA_DATA_ENGINE(DMA_DATA_ENGINE_ME) |
			  DMA_DATA_DST_SEL(DMA_DATA_DST_ADDR_L2) |
			  DMA_DATA_SRC_SEL(DMA_DATA_SRC_DATA) |
			  (last && sync_last ? DMA_DATA_CP_SYNC : 0);
		ib[n++] = value;
		ib[n++] = 0;
		ib[n++] = (uint32_t)va;
		ib[n++] = (uint32_t)(va >> 32);
		ib[n++] = chunk & DMA_DATA_BYTE_COUNT_MASK;
		va += chunk;
		bytes -= chunk;
	}
	return (int)n;
}

/* Emit DMA_DATA packets that copy [src, src+bytes) to [dst, dst+bytes), both
 * through L2. All three must be multiples of DMA_DATA_COPY_ALIGN. Returns
 * dwords written or -1. */
static inline int ariel_pm4_copy(uint32_t *ib, unsigned max_dw, uint64_t dst, uint64_t src,
				 uint64_t bytes, bool sync_last)
{
	unsigned n = 0;
	if ((dst | src | bytes) % DMA_DATA_COPY_ALIGN || ariel_pm4_fill_dw(bytes) > max_dw)
		return -1;
	while (bytes) {
		uint32_t chunk = bytes > DMA_DATA_CHUNK_BYTES ? DMA_DATA_CHUNK_BYTES : (uint32_t)bytes;
		bool last = (bytes == chunk);
		ib[n++] = PM4_PKT3(PM4_OP_DMA_DATA, DMA_DATA_BODY_DW - 1);
		ib[n++] = DMA_DATA_ENGINE(DMA_DATA_ENGINE_ME) |
			  DMA_DATA_DST_SEL(DMA_DATA_DST_ADDR_L2) |
			  DMA_DATA_SRC_SEL(DMA_DATA_SRC_ADDR_L2) |
			  (last && sync_last ? DMA_DATA_CP_SYNC : 0);
		ib[n++] = (uint32_t)src;
		ib[n++] = (uint32_t)(src >> 32);
		ib[n++] = (uint32_t)dst;
		ib[n++] = (uint32_t)(dst >> 32);
		ib[n++] = chunk & DMA_DATA_BYTE_COUNT_MASK;
		src += chunk;
		dst += chunk;
		bytes -= chunk;
	}
	return (int)n;
}

#endif /* ARIEL_PM4_H */
