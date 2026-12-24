// SPDX-License-Identifier: MIT
/* Project Ariel SDK - PM4 command buffer recorder. See ariel/cmdbuf.h. */
#include <string.h>

#include "ariel/cmdbuf.h"

void ariel_cmd_begin(struct ariel_cmdbuf *cb, const struct ariel_alloc *mem)
{
	cb->buf = mem->cpu;
	cb->va = mem->va;
	cb->max_dw = (unsigned)(mem->size / 4);
	cb->cdw = 0;
	cb->overflow = false;
	cb->index_bytes = 0;
	cb->num_instances_set = false;
	cb->vs_hw_stage = -1;
	cb->prim_hw_stage = -1;
}

uint32_t *ariel_cmd_reserve(struct ariel_cmdbuf *cb, unsigned n)
{
	if (cb->overflow || n > cb->max_dw - cb->cdw) {
		cb->overflow = true;
		return NULL;
	}
	uint32_t *p = cb->buf + cb->cdw;
	cb->cdw += n;
	return p;
}

int ariel_cmd_end(struct ariel_cmdbuf *cb, unsigned pad_dw)
{
	if (cb->overflow)
		return -1;
	unsigned rem = cb->cdw % pad_dw;
	if (rem && pad_dw - rem > cb->max_dw - cb->cdw) {
		cb->overflow = true;
		return -1;
	}
	cb->cdw = ariel_pm4_pad(cb->buf, cb->cdw, pad_dw);
	return (int)cb->cdw;
}

bool ariel_cmd_fill(struct ariel_cmdbuf *cb, uint64_t va, uint64_t bytes, uint32_t value, bool cp_sync)
{
	unsigned need = ariel_pm4_fill_dw(bytes);
	uint32_t *p = ariel_cmd_reserve(cb, need);
	if (!p)
		return false;
	int n = ariel_pm4_fill(p, need, va, bytes, value, cp_sync);
	if (n != (int)need) {
		cb->overflow = true;
		return false;
	}
	return true;
}

bool ariel_cmd_copy(struct ariel_cmdbuf *cb, uint64_t dst, uint64_t src, uint64_t bytes, bool cp_sync)
{
	unsigned need = ariel_pm4_fill_dw(bytes);
	uint32_t *p = ariel_cmd_reserve(cb, need);
	if (!p)
		return false;
	if (ariel_pm4_copy(p, need, dst, src, bytes, cp_sync) != (int)need) {
		cb->overflow = true;
		return false;
	}
	return true;
}

bool ariel_cmd_release_mem(struct ariel_cmdbuf *cb, uint32_t event, uint32_t gcr,
			   uint32_t data_sel, uint64_t addr, uint64_t data)
{
	/* Layout and flag set as in gfx_v10_0_ring_emit_fence() [K-GFX10]:
	 * header(count 6) | event+GCR | DATA_SEL/INT_SEL/DST_SEL | addr lo | addr hi |
	 * data lo | data hi | int ctx id (0). */
	uint32_t *p = ariel_cmd_reserve(cb, 8);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_RELEASE_MEM, 6);
	p[1] = gcr | RELEASE_MEM_CACHE_POLICY(3) |
	       RELEASE_MEM_EVENT_TYPE(event) | RELEASE_MEM_EVENT_INDEX(ARIEL_EVENT_INDEX_TS);
	p[2] = RELEASE_MEM_DATA_SEL(data_sel) | RELEASE_MEM_INT_SEL(0) | RELEASE_MEM_DST_SEL(0);
	p[3] = (uint32_t)addr;
	p[4] = (uint32_t)(addr >> 32);
	p[5] = (uint32_t)data;
	p[6] = (uint32_t)(data >> 32);
	p[7] = 0;
	return true;
}

bool ariel_cmd_write_timestamp(struct ariel_cmdbuf *cb, uint64_t va, enum ariel_ts_where where)
{
	if (va & 7u)
		return false;
	uint32_t *p;
	switch (where) {
	case ARIEL_TS_TOP_OF_PIPE:
		/* COPY_DATA: header (count 4) | control | src lo | src hi | dst lo | dst hi
		 * (ac_emit_cp_copy_data(); ENGINE_SEL 0 = ME, as RADV's) */
		if (!(p = ariel_cmd_reserve(cb, 6)))
			return false;
		p[0] = PM4_PKT3(PM4_OP_COPY_DATA, 4);
		p[1] = COPY_DATA_SRC_SEL(COPY_DATA_SRC_TIMESTAMP) | COPY_DATA_DST_SEL(COPY_DATA_DST_MEM) |
		       COPY_DATA_COUNT_SEL | COPY_DATA_WR_CONFIRM;
		p[2] = 0;
		p[3] = 0;
		p[4] = (uint32_t)va;
		p[5] = (uint32_t)(va >> 32);
		return true;
	case ARIEL_TS_BOTTOM_OF_PIPE:
		/* RELEASE_MEM, RADV's words: no GCR, CACHE_POLICY 0 (LRU), INT_SEL 3, DST_SEL 0 (memory) */
		if (!(p = ariel_cmd_reserve(cb, 8)))
			return false;
		p[0] = PM4_PKT3(PM4_OP_RELEASE_MEM, 6);
		p[1] = RELEASE_MEM_EVENT_TYPE(ARIEL_EVENT_BOTTOM_OF_PIPE_TS) |
		       RELEASE_MEM_EVENT_INDEX(ARIEL_EVENT_INDEX_TS);
		p[2] = RELEASE_MEM_DATA_SEL(RELEASE_MEM_DATA_GPU_CLOCK) |
		       RELEASE_MEM_INT_SEL(RELEASE_MEM_INT_SEL_DATA_CONFIRM) | RELEASE_MEM_DST_SEL(0);
		p[3] = (uint32_t)va;
		p[4] = (uint32_t)(va >> 32);
		p[5] = 0;
		p[6] = 0;
		p[7] = 0;
		return true;
	}
	return false;
}

bool ariel_cmd_event_write(struct ariel_cmdbuf *cb, uint32_t event_type)
{
	uint32_t *p = ariel_cmd_reserve(cb, 2);
	if (!p)
		return false;
	p[0] = PM4_PKT3(0x46u /* EVENT_WRITE [K-NVD] */, 0);
	p[1] = event_type & 0x3Fu;
	return true;
}

bool ariel_cmd_wait_eop(struct ariel_cmdbuf *cb, uint32_t event, uint32_t gcr, uint64_t word)
{
	uint32_t *p = ariel_cmd_reserve(cb, 5);
	if (!p)
		return false;
	/* WRITE_DATA: header (count 3) | control | addr lo | addr hi | data; ENGINE_SEL 0 = ME */
	p[0] = PM4_PKT3(PM4_OP_WRITE_DATA, 3);
	p[1] = WRITE_DATA_DST_SEL_MEM | WRITE_DATA_WR_CONFIRM;
	p[2] = (uint32_t)word;
	p[3] = (uint32_t)(word >> 32);
	p[4] = 0;
	/* RELEASE_MEM in RADV's form (htile_tc_clear1_ibs.txt: dword 1 CACHE_POLICY 0 = LRU, dword 2
	 * INT_SEL 3 = SEND_DATA_AND_WRITE_CONFIRM, DST_SEL 0 = memory controller), not the frame fence's:
	 * on the board FLUSH_AND_INV_DB_DATA_TS with INT_SEL 0 and CACHE_POLICY 3 never wrote its data
	 * and the wait below hung (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md, run 20261105-195126-phase3-htilediag) */
	if (!(p = ariel_cmd_reserve(cb, 8)))
		return false;
	p[0] = PM4_PKT3(PM4_OP_RELEASE_MEM, 6);
	p[1] = gcr | RELEASE_MEM_EVENT_TYPE(event) | RELEASE_MEM_EVENT_INDEX(ARIEL_EVENT_INDEX_TS);
	p[2] = RELEASE_MEM_DATA_SEL(RELEASE_MEM_DATA_32) | RELEASE_MEM_INT_SEL(RELEASE_MEM_INT_SEL_DATA_CONFIRM) |
	       RELEASE_MEM_DST_SEL(0);
	p[3] = (uint32_t)word;
	p[4] = (uint32_t)(word >> 32);
	p[5] = 1;
	p[6] = 0;
	p[7] = 0;
	/* WAIT_REG_MEM: header (count 5) | function, space, engine ME | addr lo | addr hi | ref |
	 * mask | poll interval (RADV's 4) */
	if (!(p = ariel_cmd_reserve(cb, 9)))
		return false;
	p[0] = PM4_PKT3(PM4_OP_WAIT_REG_MEM, 5);
	p[1] = WAIT_REG_MEM_FUNC_EQUAL | WAIT_REG_MEM_SPACE_MEM;
	p[2] = (uint32_t)word;
	p[3] = (uint32_t)(word >> 32);
	p[4] = 1;
	p[5] = 0xFFFFFFFFu;
	p[6] = 4;
	p[7] = PM4_PKT3(PM4_OP_PFP_SYNC_ME, 0);
	p[8] = 0;
	return true;
}

bool ariel_cmd_acquire_mem_all(struct ariel_cmdbuf *cb, uint32_t gcr_cntl)
{
	/* Layout and full-range values as in gfx_v10_0_emit_mem_sync() [K-GFX10]. */
	uint32_t *p = ariel_cmd_reserve(cb, 8);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_ACQUIRE_MEM, 6);
	p[1] = 0;            /* CP_COHER_CNTL */
	p[2] = 0xffffffffu;  /* CP_COHER_SIZE */
	p[3] = 0x00ffffffu;  /* CP_COHER_SIZE_HI */
	p[4] = 0;            /* CP_COHER_BASE */
	p[5] = 0;            /* CP_COHER_BASE_HI */
	p[6] = 0x0000000Au;  /* POLL_INTERVAL */
	p[7] = gcr_cntl;     /* GCR_CNTL */
	return true;
}
