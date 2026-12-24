/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - PM4 command buffer recorder (GFX10).
 *
 * The game writes packets straight into heap memory (normally the GTT upload
 * heap) and submits the GPU address: no API translation, no validation. The
 * recorder only tracks the write pointer and refuses to overflow.
 *
 * Synchronization is explicit and owned by the SDK, not by the kernel fence:
 *   - ariel_cmd_release_mem(): end-of-pipe event that can write back / invalidate
 *     caches and then write a value or a GPU timestamp to memory;
 *   - ariel_cmd_acquire_mem_all(): make memory written by earlier work visible to
 *     later work (cache write-back + invalidate over the whole address range).
 *
 * Sources (checked 2026-11-04):
 *   [K-NVD]   linux drivers/gpu/drm/amd/amdgpu/nvd.h  (PACKET3_RELEASE_MEM 0x49,
 *             PACKET3_ACQUIRE_MEM 0x58 and their GCR fields)
 *   [K-GFX10] linux drivers/gpu/drm/amd/amdgpu/gfx_v10_0.c:
 *             gfx_v10_0_ring_emit_fence() (RELEASE_MEM layout and flags),
 *             gfx_v10_0_emit_mem_sync() (ACQUIRE_MEM layout and full-range values)
 *   [K-ENUM]  linux drivers/gpu/drm/amd/include/navi10_enum.h (VGT event types)
 *   [M-SID]   mesa src/amd/common/sid.h (EVENT_INDEX 5 = TS events)
 *   [M-INFO]  mesa src/amd/common/ac_gpu_info.c (clock_crystal_freq = gpu_counter_freq, kHz)
 */
#ifndef ARIEL_CMDBUF_H
#define ARIEL_CMDBUF_H

#include <stdbool.h>
#include <stdint.h>
#include "ariel/heap.h"
#include "ariel/pm4.h"

/* ---- opcodes [K-NVD] ---- */
#define PM4_OP_RELEASE_MEM              0x49u
#define PM4_OP_ACQUIRE_MEM              0x58u

/* ---- VGT event types [K-ENUM] ---- */
#define ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS  0x14u
#define ARIEL_EVENT_BOTTOM_OF_PIPE_TS       0x28u
#define ARIEL_EVENT_INDEX_TS                5u    /* [M-SID], [K-GFX10] */
/* DB events (mesa src/amd/registers/gfx10.json VGT_EVENT_TYPE): the DB data flush as an
 * end-of-pipe TS event, and the HTILE metadata cache flush (an EVENT_WRITE of its own on GFX10,
 * radv_cs.c) */
#define ARIEL_EVENT_FLUSH_AND_INV_DB_DATA_TS 0x2Bu
#define ARIEL_EVENT_FLUSH_AND_INV_DB_META   0x2Cu

/* ---- WRITE_DATA, WAIT_REG_MEM, PFP_SYNC_ME (mesa src/amd/common/sid.h; the field values as
 * RADV's IB decodes them, tests/graphics/radv_ref/htile_tc_clear1_ibs.txt) ---- */
#define PM4_OP_WRITE_DATA               0x37u
#define   WRITE_DATA_DST_SEL_MEM        (5u << 8)       /* WRITE_DATA_DST_SEL(5): MEMORY */
#define   WRITE_DATA_WR_CONFIRM         (1u << 20)
#define PM4_OP_WAIT_REG_MEM             0x3Cu
#define   WAIT_REG_MEM_FUNC_EQUAL       3u
#define   WAIT_REG_MEM_SPACE_MEM        (1u << 4)       /* WAIT_REG_MEM_MEM_SPACE(1) */
#define PM4_OP_PFP_SYNC_ME              0x42u

/* ---- RELEASE_MEM dword 1 [K-NVD] ---- */
#define RELEASE_MEM_EVENT_TYPE(x)       ((uint32_t)(x) << 0)
#define RELEASE_MEM_EVENT_INDEX(x)      ((uint32_t)(x) << 8)
#define RELEASE_MEM_GCR_GLM_WB          (1u << 12)
#define RELEASE_MEM_GCR_GLM_INV         (1u << 13)
#define RELEASE_MEM_GCR_GLV_INV         (1u << 14)
#define RELEASE_MEM_GCR_GL1_INV         (1u << 15)
#define RELEASE_MEM_GCR_GL2_INV         (1u << 20)
#define RELEASE_MEM_GCR_GL2_WB          (1u << 21)
#define RELEASE_MEM_GCR_SEQ             (1u << 22)
#define RELEASE_MEM_CACHE_POLICY(x)     ((uint32_t)(x) << 25)   /* 3 = bypass */
/* ---- RELEASE_MEM dword 2 [K-NVD] ---- */
#define RELEASE_MEM_DST_SEL(x)          ((uint32_t)(x) << 16)   /* 0 = MC (memory), 1 = TC/L2 */
#define RELEASE_MEM_INT_SEL(x)          ((uint32_t)(x) << 24)   /* 0 = none */
#define   RELEASE_MEM_INT_SEL_DATA_CONFIRM 3u   /* SEND_DATA_AND_WRITE_CONFIRM (RADV's IB decode) */
#define RELEASE_MEM_DATA_SEL(x)         ((uint32_t)(x) << 29)
#define   RELEASE_MEM_DATA_NONE         0u
#define   RELEASE_MEM_DATA_32           1u
#define   RELEASE_MEM_DATA_64           2u
#define   RELEASE_MEM_DATA_GPU_CLOCK    3u    /* 64-bit GPU counter, gpu_counter_freq kHz */

/* The flush the kernel uses for its own fence [K-GFX10]: write back L2 and the
 * GLM metadata cache ("GLM_INV must be set with GLM_WB"). */
#define ARIEL_GCR_RELEASE_WB            (RELEASE_MEM_GCR_SEQ | RELEASE_MEM_GCR_GL2_WB | \
					 RELEASE_MEM_GCR_GLM_INV | RELEASE_MEM_GCR_GLM_WB)

/* ---- ACQUIRE_MEM GCR_CNTL [K-NVD] ---- */
#define ACQUIRE_GCR_GLI_INV(x)          ((uint32_t)(x) << 0)
#define ACQUIRE_GCR_GLM_WB(x)           ((uint32_t)(x) << 4)
#define ACQUIRE_GCR_GLM_INV(x)          ((uint32_t)(x) << 5)
#define ACQUIRE_GCR_GLK_INV(x)          ((uint32_t)(x) << 7)
#define ACQUIRE_GCR_GLV_INV(x)          ((uint32_t)(x) << 8)
#define ACQUIRE_GCR_GL1_INV(x)          ((uint32_t)(x) << 9)
#define ACQUIRE_GCR_GL2_INV(x)          ((uint32_t)(x) << 14)
#define ACQUIRE_GCR_GL2_WB(x)           ((uint32_t)(x) << 15)
/* Same set as gfx_v10_0_emit_mem_sync() [K-GFX10]: write back and invalidate everything. */
#define ARIEL_GCR_ACQUIRE_ALL           (ACQUIRE_GCR_GL2_INV(1) | ACQUIRE_GCR_GL2_WB(1) | \
					 ACQUIRE_GCR_GLM_INV(1) | ACQUIRE_GCR_GLM_WB(1) | \
					 ACQUIRE_GCR_GL1_INV(1) | ACQUIRE_GCR_GLV_INV(1) | \
					 ACQUIRE_GCR_GLK_INV(1) | ACQUIRE_GCR_GLI_INV(1))

struct ariel_cmdbuf {
	uint32_t *buf;          /* CPU view of the command memory */
	uint64_t va;            /* GPU address of buf[0] */
	unsigned max_dw;
	unsigned cdw;           /* dwords written */
	bool overflow;          /* set once any emit did not fit; the buffer is then unusable */
	uint8_t index_bytes;    /* index size set by ariel_cmd_set_index_size() (2 / 4); 0 = none since
				   the start or the last non-indexed draw (draw.h) */
	bool num_instances_set; /* ariel_cmd_set_num_instances() was recorded in this command buffer:
				   the draws then emit no NUM_INSTANCES of their own (draw.h) */
	int8_t vs_hw_stage;     /* the hardware stage of the last ariel_cmd_set_vs() (ARIEL_VS_HW_*); -1 none */
	int8_t prim_hw_stage;   /* the VS stage of the last ariel_cmd_set_prim_state(); -1 none since the
				   start or the last ariel_cmd_gfx_default_state() (CLEAR_STATE) (draw.h) */
};

/* Records into a heap allocation (size must be a multiple of 4). */
void ariel_cmd_begin(struct ariel_cmdbuf *cb, const struct ariel_alloc *mem);
/* Pads to 'pad_dw' and returns the dword count to submit, or -1 on overflow. */
int  ariel_cmd_end(struct ariel_cmdbuf *cb, unsigned pad_dw);

/* Low level: reserve n dwords and return a pointer to them (NULL on overflow). */
uint32_t *ariel_cmd_reserve(struct ariel_cmdbuf *cb, unsigned n);

/* CP DMA fill of [va, va+bytes) through L2 (see pm4.h). */
bool ariel_cmd_fill(struct ariel_cmdbuf *cb, uint64_t va, uint64_t bytes, uint32_t value, bool cp_sync);
/* CP DMA copy through L2; src, dst and bytes must be multiples of DMA_DATA_COPY_ALIGN. */
bool ariel_cmd_copy(struct ariel_cmdbuf *cb, uint64_t dst, uint64_t src, uint64_t bytes, bool cp_sync);

/* End-of-pipe event: optional cache actions (gcr: RELEASE_MEM_GCR_* bits),
 * then writes 'data' (DATA_32/DATA_64) or the GPU clock (DATA_GPU_CLOCK)
 * to 'addr' through memory (DST_SEL=MC), no interrupt. */
bool ariel_cmd_release_mem(struct ariel_cmdbuf *cb, uint32_t event, uint32_t gcr,
			   uint32_t data_sel, uint64_t addr, uint64_t data);

/* Convenience: "all earlier work is done and its writes are in memory",
 * then write a 32-bit value. This is a user-space fence the CPU can poll. */
static inline bool ariel_cmd_signal(struct ariel_cmdbuf *cb, uint64_t addr, uint32_t value)
{
	return ariel_cmd_release_mem(cb, ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS, ARIEL_GCR_RELEASE_WB,
				     RELEASE_MEM_DATA_32, addr, value);
}

/* Convenience: 64-bit GPU timestamp at the bottom of the pipe (8-byte aligned addr). */
static inline bool ariel_cmd_timestamp(struct ariel_cmdbuf *cb, uint64_t addr)
{
	return ariel_cmd_release_mem(cb, ARIEL_EVENT_BOTTOM_OF_PIPE_TS, 0,
				     RELEASE_MEM_DATA_GPU_CLOCK, addr, 0);
}

/* ---- GPU timestamps: RADV's two forms (sdk/PROPOSAL-telemetry.md, option 1A) ----
 * mesa 26.2.6 src/amd/vulkan/radv_query.c radv_write_timestamp() (vkCmdWriteTimestamp2):
 *   TOP_OF_PIPE: ac_emit_cp_copy_data(COPY_DATA_TIMESTAMP, COPY_DATA_DST_MEM, ...,
 *                AC_CP_COPY_DATA_WR_CONFIRM | AC_CP_COPY_DATA_COUNT_SEL): the CP writes the counter
 *                when it reaches the packet, not waiting for earlier work;
 *   BOTTOM_OF_PIPE: RELEASE_MEM BOTTOM_OF_PIPE_TS, EOP_DST_SEL_MEM,
 *                EOP_INT_SEL_SEND_DATA_AFTER_WR_CONFIRM, EOP_DATA_SEL_TIMESTAMP, no GCR: written
 *                after all earlier work has left the pipe.
 * The words are checked against RADV's on the gfx1013 drm-shim (tests/perf/radv_ref/ts_*,
 * tests/perf/ts_ib_test.c). Field values: mesa src/amd/common/sid.h (PKT3_COPY_DATA 0x40 and its
 * COPY_DATA_* fields, EOP_*); ac_cmdbuf_cp.c ac_emit_cp_copy_data() (layout). No flush is added:
 * RADV adds one only for pending barrier bits or the flush_before_timestamp_write drirc option. */
#define PM4_OP_COPY_DATA                0x40u
#define   COPY_DATA_SRC_SEL(x)          ((uint32_t)(x) & 0xFu)
#define   COPY_DATA_SRC_TIMESTAMP       9u      /* GPU_CLOCK_COUNT */
#define   COPY_DATA_DST_SEL(x)          (((uint32_t)(x) & 0xFu) << 8)
#define   COPY_DATA_DST_MEM             5u
#define   COPY_DATA_COUNT_SEL           (1u << 16)      /* 64 bits */
#define   COPY_DATA_WR_CONFIRM          (1u << 20)

enum ariel_ts_where {
	ARIEL_TS_TOP_OF_PIPE,           /* COPY_DATA: when the CP reaches it */
	ARIEL_TS_BOTTOM_OF_PIPE,        /* RELEASE_MEM: after all earlier work */
};
/* Writes the 64-bit GPU counter (gpu_counter_freq kHz; ariel_gpu_ticks_to_ns(), device.h) to 'va'
 * (8-byte aligned). Returns false on overflow or a misaligned 'va'.
 * ariel_cmd_timestamp() above is the older frame-fence form (CACHE_POLICY bypass, no interrupt
 * select), kept for the Phase 1 tests; it is the control of tests/perf/ts_ib_test.c. */
bool ariel_cmd_write_timestamp(struct ariel_cmdbuf *cb, uint64_t va, enum ariel_ts_where where);

/* Cache write-back + invalidate over the whole address range (ACQUIRE_MEM). */
bool ariel_cmd_acquire_mem_all(struct ariel_cmdbuf *cb, uint32_t gcr_cntl);

/* EVENT_WRITE of a non-TS event (EVENT_INDEX 0). */
bool ariel_cmd_event_write(struct ariel_cmdbuf *cb, uint32_t event_type);
/* RADV's "wait for this end-of-pipe event" (radv_cs.c, GFX10 path; the packets of
 * tests/graphics/radv_ref/htile_tc_clear1_ibs.txt): WRITE_DATA 0 to 'word' (ME, confirmed), RELEASE_MEM
 * 'event' with 'gcr' writing 1 to it in RADV's form (CACHE_POLICY LRU, INT_SEL send data and write
 * confirm: with the frame fence's form a FLUSH_AND_INV_DB_DATA_TS never wrote on the board),
 * WAIT_REG_MEM (ME) until it is 1, PFP_SYNC_ME. 'word' is a dword of the game's memory that nothing
 * else writes meanwhile. */
bool ariel_cmd_wait_eop(struct ariel_cmdbuf *cb, uint32_t event, uint32_t gcr, uint64_t word);

#endif /* ARIEL_CMDBUF_H */
