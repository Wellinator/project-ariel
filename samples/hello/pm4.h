/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - minimal PM4 definitions for Phase 0.
 *
 * RULE: no value here comes from memory. Every constant cites its source.
 * Sources checked on 2026-11-04 (master/main branches):
 *   [K-NVD]  linux: drivers/gpu/drm/amd/amdgpu/nvd.h       (PM4 for the Navi/GFX10 family)
 *   [M-SID]  mesa:  src/amd/common/sid.h                   (PKT3, PKT3_NOP_PAD)
 *   [M-CPDMA]mesa:  src/amd/vulkan/radv_cp_dma.c           (how RADV emits DMA_DATA)
 *   [M-CS]   mesa:  src/amd/vulkan/winsys/amdgpu/radv_amdgpu_cs.c (IB padding with NOP)
 *   [M-INFO] mesa:  src/amd/common/ac_gpu_info.c           (ib_pad_dw_mask, cp_dma_use_L2)
 */
#ifndef ARIEL_PM4_H
#define ARIEL_PM4_H

#include <stdint.h>

/* Type-3 header: TYPE[31:30]=3 | COUNT[29:16] | OPCODE[15:8] | PREDICATE[0]
 * COUNT = (number of body dwords) - 1.
 * [K-NVD] PACKET3(op, n); [M-SID] PKT3(op, count, predicate). */
#define PM4_TYPE3               3u
#define PM4_PKT3(op, count) \
	((PM4_TYPE3 << 30) | (((uint32_t)(count) & 0x3FFFu) << 16) | (((uint32_t)(op) & 0xFFu) << 8))

/* Opcodes. [K-NVD] PACKET3_NOP=0x10, PACKET3_DMA_DATA=0x50; same in [M-SID]. */
#define PM4_OP_NOP              0x10u
#define PM4_OP_DMA_DATA         0x50u

/* Header-only NOP (COUNT=0x3fff == -1, no body). Valid on GFX7+.
 * [M-SID] PKT3_NOP_PAD; used in [M-CS] radv_amdgpu_cs_emit_pkt3_nop(). */
#define PM4_NOP_PAD             PM4_PKT3(PM4_OP_NOP, 0x3FFFu)

/* GFX/compute IB padding: multiple of 8 dwords.
 * [M-INFO] ac_ip_type_dw_padding_minus_1[AMD_IP_GFX] = 0x7. */
#define PM4_GFX_IB_PAD_DW       8u

/* ---- DMA_DATA (GFX7+) ----------------------------------------------------
 * Layout [K-NVD]:
 *   1. header
 *   2. CONTROL
 *   3. SRC_ADDR_LO or DATA [31:0]
 *   4. SRC_ADDR_HI [31:0]
 *   5. DST_ADDR_LO [31:0]
 *   6. DST_ADDR_HI
 *   7. COMMAND [31:26] | BYTE_COUNT [25:0]
 * Body = 6 dwords -> COUNT = 5. [M-CPDMA] emits PKT3(PKT3_DMA_DATA, 5, 0). */
#define DMA_DATA_BODY_DW        6u

/* CONTROL [K-NVD] */
#define DMA_DATA_ENGINE(x)      ((uint32_t)(x) << 0)   /* 0 = ME, 1 = PFP */
#define   DMA_DATA_ENGINE_ME    0u
#define DMA_DATA_DST_SEL(x)     ((uint32_t)(x) << 20)
#define   DMA_DATA_DST_ADDR_DAS 0u                     /* DST_ADDR using DAS */
#define   DMA_DATA_DST_ADDR_L2  3u                     /* DST_ADDR using L2 */
#define DMA_DATA_SRC_SEL(x)     ((uint32_t)(x) << 29)
#define   DMA_DATA_SRC_DATA     2u                     /* dword 3 is the immediate value */
#define DMA_DATA_CP_SYNC        (1u << 31)             /* CP waits for the DMA to finish */

/* COMMAND [K-NVD]: SAS/DAS=0 -> memory; SAIC/DAIC=0 -> address increments.
 * None of these bits are set (same as the RADV clear in [M-CPDMA]). */
#define DMA_DATA_BYTE_COUNT_MASK 0x03FFFFFFu           /* [25:0] */

/*
 * Why DST_SEL = L2: RADV uses DST_ADDR_USING_L2 on GFX9+ when
 * info->cp_dma_use_L2 is true, and [M-INFO] defines
 * cp_dma_use_L2 = gfx_level >= GFX7 && !GFX12. gfx1013 is GFX10 -> L2.
 * The L2 write-back to memory (which the display reads) is done by the
 * fence the kernel emits after our IB: gfx_v10_0_ring_emit_fence() in
 * drivers/gpu/drm/amd/amdgpu/gfx_v10_0.c uses RELEASE_MEM with
 * GCR_GL2_WB | GLM_WB | GLM_INV and CACHE_FLUSH_AND_INV_TS_EVENT.
 *
 * Why CP_SYNC on the last packet: CP DMA is asynchronous to the rest of
 * the CP. Without the sync, the fence's RELEASE_MEM could be processed
 * before the DMA finishes. Same mechanism as radv_cp_dma_wait_for_idle()
 * in [M-CPDMA].
 */

#endif /* ARIEL_PM4_H */
