// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the buffers of the compute-queue probe (system/cq_probe.c; sdk/PROPOSAL-compute-
 * queue.md amendment 1, F3 A), written with Ariel's libSceAgc as a title writes them. Shared with
 * system/test_agc_submit.c, which walks the same words offline as a graphics and a compute buffer.
 *
 * The includer declares, before this header, `struct cb` (AnyPS5's CommandBuffer, as the tests do)
 * and these writers of libs/agc_cb.c: sceAgcCbSetShRegisterRangeDirect, sceAgcCbDispatch,
 * sceAgcCbReleaseMem, sceAgcAcbWaitRegMem, sceAgcAcbCopyData.
 */
#ifndef ARIEL_CQ_PROBE_CB_H
#define ARIEL_CQ_PROBE_CB_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "ariel/compute.h"

/* RELEASE_MEM: gfx10.json VGT_EVENT_TYPE BOTTOM_OF_PIPE_TS (40, title A's and test_submit's);
 * DST_SEL 1 TC_L2; mesa sid.h EOP_DATA_SEL_VALUE_32BIT 1, EOP_DATA_SEL_TIMESTAMP 3 */
#define CQP_EV_BOTTOM_OF_PIPE_TS 0x28u
#define CQP_DATA_VALUE32         1u
#define CQP_DATA_TIMESTAMP       3u
/* COPY_DATA on the compute queue: mesa sid.h COPY_DATA_TIMESTAMP 9, COPY_DATA_TC_L2 2, the words
 * title C writes (agc_cb.c sceAgcAcbCopyData) */
#define CQP_COPY_SRC_TIMESTAMP   9u
#define CQP_COPY_DST_TC_L2       2u
/* WAIT_REG_MEM compare 3 = equal (mesa sid.h WAIT_REG_MEM_EQUAL) */
#define CQP_WAIT_EQUAL           3u

/* the fill's argument block (tests/compute/compute_test.c): { u64 dst; u32 value; } */
struct cqp_fill_args {
	uint64_t dst;
	uint32_t value;
} __attribute__((packed));
_Static_assert(sizeof(struct cqp_fill_args) == 12, "the fill's argument block");

#define CQP_SH(r) (((r) - 0xB000u) / 4u)        /* SetShRegisterRangeDirect's offset: SH dwords */

/* a dispatch of wgs workgroups of the fill: ariel_cmd_dispatch()'s state (sdk compute.c), register
 * for register, in the console's packets (SET_SH_REG and DISPATCH_DIRECT without SHADER_TYPE,
 * agc_cb.c). The argument block is copied to karg (16-byte aligned, GPU-visible), read by a shader
 * whose table has a kernarg pointer. False when the block does not fit the shader's table. */
static inline bool cqp_dispatch(struct cb *c, const struct ariel_cs *cs, uint64_t dst, uint32_t value, uint32_t wgs,
				void *karg)
{
	struct cqp_fill_args a = { dst, value };
	memcpy(karg, &a, sizeof a);
	uint32_t user[ARIEL_CS_MAX_USER_SGPRS];
	int n = ariel_cs_abi_user(&cs->abi, &a, sizeof a, (uint64_t)(uintptr_t)karg, user);
	if (n != (int)cs->user_sgprs)
		return false;
	uint32_t grid[6] = { 0, 0, 0, cs->block[0], cs->block[1], cs->block[2] };
	uint32_t pgm[2] = { (uint32_t)(cs->va >> 8), (uint32_t)(cs->va >> 40) };
	uint32_t rsrc[2] = { cs->rsrc1, cs->rsrc2 };
	uint32_t lim[6] = { cs->resource_limits, cs->cu_mask, cs->num_se > 1 ? cs->cu_mask : 0, 0,
			    cs->num_se > 2 ? cs->cu_mask : 0, cs->num_se > 3 ? cs->cu_mask : 0 };
	sceAgcCbSetShRegisterRangeDirect(c, CQP_SH(R_COMPUTE_START_X), grid, 6);
	sceAgcCbSetShRegisterRangeDirect(c, CQP_SH(R_COMPUTE_PGM_LO), pgm, 2);
	sceAgcCbSetShRegisterRangeDirect(c, CQP_SH(R_COMPUTE_PGM_RSRC1), rsrc, 2);
	sceAgcCbSetShRegisterRangeDirect(c, CQP_SH(R_COMPUTE_RESOURCE_LIMITS), lim, 6);
	sceAgcCbSetShRegisterRangeDirect(c, CQP_SH(R_COMPUTE_PGM_RSRC3), &cs->rsrc3, 1);
	sceAgcCbSetShRegisterRangeDirect(c, CQP_SH(R_COMPUTE_USER_DATA_0), user, (uint32_t)n);
	sceAgcCbDispatch(c, wgs, 1, 1, 0);      /* initiator 0x41: COMPUTE_SHADER_EN | ORDER_MODE, wave64 */
	return true;
}

/* part 2's two buffers. Graphics g: four times a spacing dispatch of `cs` (wgs workgroups into
 * scratch, its argument block at karg + 64 k), a RELEASE_MEM of the GPU timestamp into gts[8 k],
 * a RELEASE_MEM of 1 into lab[16 k]. Compute c: four times WAIT_REG_MEM lab[16 k] == 1, then
 * COPY_DATA of the GPU timestamp (64 bits, confirmed) into cts[8 k], or into cts[0] every time for
 * the control. Labels 64 bytes apart. */
static inline bool cqp_waits(struct cb *g, struct cb *c, const struct ariel_cs *cs, uint64_t scratch, uint32_t wgs,
			     uint8_t *karg, volatile uint32_t *lab, volatile uint64_t *gts, volatile uint64_t *cts,
			     bool control)
{
	for (unsigned k = 0; k < 4; k++) {
		if (!cqp_dispatch(g, cs, scratch, 0x1000u + k, wgs, karg + 64u * k))
			return false;
		sceAgcCbReleaseMem(g, CQP_EV_BOTTOM_OF_PIPE_TS, 0, 1, 0, &gts[k * 8], CQP_DATA_TIMESTAMP, 0, 0, 1, 0, 0);
		sceAgcCbReleaseMem(g, CQP_EV_BOTTOM_OF_PIPE_TS, 0, 1, 0, &lab[k * 16], CQP_DATA_VALUE32, 1, 0, 1, 0, 0);
		sceAgcAcbWaitRegMem(c, 0, CQP_WAIT_EQUAL, 0, &lab[k * 16], 1, 0xffffffffu, 10);
		sceAgcAcbCopyData(c, CQP_COPY_DST_TC_L2, 0, (uint64_t)(uintptr_t)&cts[(control ? 0 : k) * 8],
				  CQP_COPY_SRC_TIMESTAMP, 0, 0, 1, 1);
	}
	return true;
}

#endif /* ARIEL_CQ_PROBE_CB_H */
