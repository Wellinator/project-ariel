// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the buffers of the compute-queue probe (system/cq_probe.c; sdk/PROPOSAL-compute-
 * queue.md amendment 1, F3 A), written with Ariel's libSceAgc as a title writes them. Shared with
 * system/test_agc_submit.c, which walks the same words offline as a graphics and a compute buffer.
 *
 * The includer declares, before this header, `struct cb` (AnyPS5's CommandBuffer, as the tests do),
 * `struct pair` (a register's offset and value) and these writers of libs/agc_cb.c:
 * sceAgcCbSetShRegisterRangeDirect, sceAgcCbDispatch, sceAgcCbReleaseMem, sceAgcAcbWaitRegMem,
 * sceAgcAcbCopyData, sceAgcDcbWaitRegMem, sceAgcDcbCopyData, sceAgcDcbContextStateOp_0100,
 * sceAgcDcbCondExec, sceAgcDcbWriteData, sceAgcCbNop, sceAgcDcbSetFlip, sceAgcDcbWaitUntilSafeForRendering,
 * sceAgcDcbEventWrite, sceAgcDcbSet{Cx,Sh,Uc}RegistersIndirect and their patches SetAddress and AddRegisters; and includes
 * agc_private.h (the library's label, the rendering wait's mark).
 */
#ifndef ARIEL_CQ_PROBE_CB_H
#define ARIEL_CQ_PROBE_CB_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/draw.h"
#include "../tests/graphics/pixel_pipe_stat.h"  /* the occlusion counts: DB_COUNT_CONTROL, the results' area, its checker */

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
#define CQP_UC(r) (((r) - 0x30000u) / 4u)       /* and a uconfig register's */
#define CQP_CX(r) (((r) - 0x28000u) / 4u)       /* and a context register's */

/* the state of a fill: ariel_cmd_dispatch()'s (sdk compute.c), register for register, in the
 * console's packets (SET_SH_REG and DISPATCH_DIRECT without SHADER_TYPE, agc_cb.c). The argument
 * block is copied to karg (16-byte aligned, GPU-visible), read by a shader whose table has a kernarg
 * pointer. False when the block does not fit the shader's table. */
static inline bool cqp_fill_state(struct cb *c, const struct ariel_cs *cs, uint64_t dst, uint32_t value, void *karg)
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
	return true;
}

/* the same and a dispatch of wgs workgroups of it */
static inline bool cqp_dispatch(struct cb *c, const struct ariel_cs *cs, uint64_t dst, uint32_t value, uint32_t wgs,
				void *karg)
{
	if (!cqp_fill_state(c, cs, dst, value, karg))
		return false;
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

/* a buffer of n cuts (cq_probe --cuts; agc_submit.c "A job past the kernel's IB limit"): a fill of
 * `value` into a with all its state, the user data of a second one (~value into b, its argument block
 * at karg + 64), n releases of k + 1 into *lab, each with an interrupt (context k), then the second
 * DISPATCH_DIRECT alone: its program, grid and user data are the ones set before the first release */
static inline bool cqp_cuts(struct cb *c, const struct ariel_cs *cs, uint64_t a, uint64_t b, uint32_t value,
			    uint32_t wgs, uint8_t *karg, volatile uint32_t *lab, unsigned n)
{
	if (!cqp_dispatch(c, cs, a, value, wgs, karg))
		return false;
	struct cqp_fill_args g = { b, ~value };
	memcpy(karg + 64, &g, sizeof g);
	uint32_t user[ARIEL_CS_MAX_USER_SGPRS];
	int u = ariel_cs_abi_user(&cs->abi, &g, sizeof g, (uint64_t)(uintptr_t)(karg + 64), user);
	if (u != (int)cs->user_sgprs)
		return false;
	sceAgcCbSetShRegisterRangeDirect(c, CQP_SH(R_COMPUTE_USER_DATA_0), user, (uint32_t)u);
	for (unsigned k = 0; k < n; k++)
		sceAgcCbReleaseMem(c, CQP_EV_BOTTOM_OF_PIPE_TS, 0, 1, 0, lab, CQP_DATA_VALUE32, k + 1u, 0, 1, 2, k);
	sceAgcCbDispatch(c, wgs, 1, 1, 0);
	return true;
}

/* the end of cb, whose memory is the CPU's too, as a title's command buffer, and back */
static inline struct cb cqp_open(const struct ariel_cmdbuf *cb)
{
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = cb->buf, c.cursor_up = cb->buf + cb->cdw, c.top = c.cursor_down = cb->buf + cb->max_dw;
	return c;
}
static inline void cqp_close(struct ariel_cmdbuf *cb, const struct cb *c)
{
	cb->cdw = (unsigned)(c->cursor_up - c->bottom);
}

/* release k (context k, k + 1 into *lab, an interrupt) at the end of cb */
static inline void cqp_release(struct ariel_cmdbuf *cb, volatile uint32_t *lab, unsigned k)
{
	struct cb c = cqp_open(cb);
	sceAgcCbReleaseMem(&c, CQP_EV_BOTTOM_OF_PIPE_TS, 0, 1, 0, lab, CQP_DATA_VALUE32, k + 1u, 0, 1, 2, k);
	cqp_close(cb, &c);
}

/* every register of the triangle of tests/graphics/tri_test.c on target rt. The SDK's default state
 * begins with CONTEXT_CONTROL and CLEAR_STATE: left out, the system's preamble has just done both (sdk
 * draw.c emit_preamble), and a called run may not hold them */
static inline bool cqp_tri_state(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g, const struct ariel_vs *vs,
				 const struct ariel_ps *ps, const struct ariel_color_target *rt, const float clip[6],
				 const float color[4])
{
	struct ariel_prim_state prim;
	uint32_t *b = cb->buf + cb->cdw;
	bool ok = ariel_cmd_gfx_default_state(cb, g);
	if (!ok || b[0] != PM4_PKT3(0x28u, 1) || b[3] != PM4_PKT3(0x12u, 0))    /* CONTEXT_CONTROL, CLEAR_STATE */
		return false;
	cb->cdw -= 5u;
	memmove(b, b + 5, (size_t)(cb->buf + cb->cdw - b) * 4u);
	ok &= ariel_cmd_set_color_target(cb, 0, rt);
	ok &= ariel_cmd_set_vs(cb, vs);
	ok &= ariel_prim_state_init(&prim, vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(cb, &prim);
	ok &= ariel_cmd_set_ps(cb, ps);
	ok &= ariel_cmd_set_viewport(cb, 0.0f, 0.0f, (float)rt->width, (float)rt->height, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(cb, 0, 0, rt->width, rt->height);
	ok &= ariel_cmd_set_vs_args(cb, vs, clip, 24);
	ok &= ariel_cmd_set_vertex_offset(cb, vs, 0);
	return ok && ariel_cmd_set_ps_args(cb, ps, color, 16);
}

/* two offscreen draws among n releases (cq_probe --cuts draw:N, n 8 or more): the first run sets every
 * register of the triangle of tests/graphics/tri_test.c and target rt[0]; the run before release n / 4 is
 * the draw alone; the one before release n / 2 sets target rt[1] and the second color alone; the run after
 * the last release is the second draw alone. So each draw runs with context state other runs set. The
 * dwords, 0 when the state cannot be written. */
static inline uint32_t cqp_draws(uint32_t *b, uint32_t max_dw, const struct ariel_gfx_device *g, const struct ariel_vs *vs,
				 const struct ariel_ps *ps, const struct ariel_color_target rt[2], const float clip[6],
				 const float color[2][4], volatile uint32_t *lab, unsigned n)
{
	const struct ariel_alloc mem = { (uint64_t)(uintptr_t)b, b, 0, max_dw * 4ull };
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &mem);
	bool ok = cqp_tri_state(&cb, g, vs, ps, &rt[0], clip, color[0]);
	for (unsigned k = 0; k < n; k++) {
		if (k == n / 4u)
			ok &= ariel_cmd_draw_auto(&cb, 3);
		if (k == n / 2u)
			ok &= ariel_cmd_set_color_target(&cb, 0, &rt[1]) && ariel_cmd_set_ps_args(&cb, ps, color[1], 16);
		if (cb.cdw + 8u > cb.max_dw)
			return 0;
		cqp_release(&cb, lab, k);
	}
	ok &= ariel_cmd_draw_auto(&cb, 3);
	return ok && !cb.overflow ? cb.cdw : 0;
}

/*
 * The packets title I puts in its graphics buffers whose evidence for a called IB is the board's alone
 * (agc_submit.c shown_in_called_ib), each in the title's own form, among n releases (cq_probe --cuts
 * called:<packet>:N). All passed on 2026-12-26 and are let in since.
 * Every effect is written so that the packet missing gives another result, not a fault: what it must
 * replace is there already, with other values (the decoys).
 *   LOAD_SH    LOAD_SH_REG_INDEX (0x63), sceAgcDcbSetShRegistersIndirect(buf, 8, 0), then its address and
 *              count patched, as the title does: a fill's user data over a SET_SH_REG of the decoy output,
 *              the DISPATCH_DIRECT in the same run (output 0) and in a later one (output 1); the pixel
 *              shader's user data over the decoy color, the draw in the same run (target 0) and in a later
 *              one (target 1)
 *   LOAD_UC    LOAD_UCONFIG_REG_INDEX (0x64), written and patched so: VGT_PRIMITIVE_TYPE, a triangle list
 *              over a point list, a draw in the same run (target 2) and in a later one (target 3)
 *   CLEAR      CLEAR_STATE (0x12) 1 and 2, in sceAgcDcbContextStateOp_0100's operations 3 and 2 (their
 *              COND_EXEC, RELEASE_MEM, ATOMIC_MEM and LOAD_CONTEXT_REG_INDEX with them): the state on target
 *              4, operation 3 (push), all the state again on target 5 and its draw, operation 2 (pop), then a
 *              draw that must land in target 4, each in a run of its own. With `swap` targets 4 and 5 change
 *              places: a pushed state outlives its submission (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md,
 *              push-2sub), so two submissions in a row push different targets, and a push ignored in the
 *              second brings back the first one's target
 *   LOAD_CX    LOAD_CONTEXT_REG_INDEX (0x9f) as sceAgcDcbSetCxRegistersIndirect writes it, offset and value
 *              pairs (dword 3 0x80000000), written and patched as LOAD_SH: CB_COLOR0_BASE to _FMASK_SLICE and
 *              CB_COLOR0_BASE_EXT of a target over those of target 8 (the decoy), a draw in the same run
 *              (target 6) and in a later one (target 7)
 *   WAIT_MEM   WAIT_REG_MEM64 (0x93), sceAgcDcbWaitRegMem size 1, equal, policy 3, poll 400, on a label a
 *              RELEASE_MEM behind four long dispatches writes in the same run, then in an earlier one. The
 *              GPU's clock at that release (g) and by COPY_DATA just before (t) and after (t') the wait
 *   WAIT_CPU   the same wait on a label the CPU writes, the clock before and after it
 *   ATOMIC     ATOMIC_MEM (0x1e) on the library's label, in the 22-dword block of operation `op`. The label is
 *              read by the CP right behind it, and again in a later run, as the next operation's COND_EXEC
 *              reads it: a COND_EXEC of 8 dwords on each of its two dwords over a WRITE_DATA of 1 to a slot
 *   GATE       a rendering wait, sceAgcDcbWaitUntilSafeForRendering (port 1, buffer 2): Ariel's mark, a NOP to
 *              the CP, at which the library puts its gate (agc_submit_gpu.c gate: WAIT_REG_MEM on the ME, then
 *              PFP_SYNC_ME). The clock before it (t) and after it (t'), then a fill whose user data comes by
 *              LOAD_SH_REG_INDEX from an array the CPU rewrites just before the gate opens (output 3), then
 *              the clock at its end of pipe (g). Its first value in the output: the CP went past the gate, or
 *              the PFP read the array ahead of it. The NOP of the control is the mark without its magic
 *   GATE_FLIP  the same for buffer 3 (output 4) right behind a flip of buffer 0 (sceAgcDcbSetFlip), with
 *              which buffer 3 leaves the screen. No display: the program stands in for libSceVideoOut
 *   PIXEL_PIPE EVENT_WRITE of PIXEL_PIPE_STAT_DUMP (0x46, event 0x39), sceAgcDcbEventWrite(buf, 0x39, base) and
 *              (buf, 0x39, base + 8), the title's occlusion query, around a draw of a known number of samples:
 *              the sequence of tests/graphics/pixel_pipe_stat.h, its set-up (event 0x38) in the system's preamble
 *              as for a title. Query 0: a draw not to be counted, begin, draw, end in one run; query 1: begin,
 *              draw and end each in a run of its own, then a draw not to be counted. Ignored: no word written.
 *              In the wrong place: a count that is not the draw's. Not in `all`, which is as it passed
 *   CB_DATA    EVENT_WRITE of FLUSH_AND_INV_CB_PIXEL_DATA (0x31), sceAgcDcbEventWrite(buf, 0x31, 0), which writes
 *              the color caches back. Title I writes it behind draws at four places: before a draw or a
 *              dispatch over the same target, and before a RELEASE_MEM of PS_DONE (0x30, no cache action) whose
 *              label tells another queue the target may be read. Here the last form: a draw of 1024 pixels in
 *              target 8, the event, that release, WAIT_REG_MEM64 on its label, a copy of the pixels' memory by
 *              the CP through the GL2 (DMA_DATA); then a release at BOTTOM_OF_PIPE_TS, also with no cache action,
 *              its wait and a second copy. The second is judged: no source says that a PS_DONE waits for the
 *              event's write-back, so the first is only printed. Ignored, the pixels are still in the color
 *              caches and the copy gets what was in memory before the draw:
 *                - neither release writes them back: Mesa uses other events for that (radv_cs.c:108-125);
 *                - nor does room run out: a backend's color cache holds 31 blocks of 1024 bytes
 *                  (radv_cmd_buffer.c radv_gfx10_compute_bin_size, color_tag_*), the draw writes 4096 bytes in all;
 *                - all of it is in ONE run: the system's mark behind each run is a
 *                  CACHE_FLUSH_AND_INV_TS (agc_submit_gpu.c mark), which does write them back. So an event in
 *                  a later run than its draw cannot be judged, and has nothing left to do.
 *              Whether the caches also write back by themselves is not known: the control shows it. Each
 *              submission draws another color, so pixels of the one before left in the GL2 do not pass for
 *              new. Not in `all`
 * control: the packets measured are NOPs of the same length, the rest stays.
 */
enum { CQC_ATOMIC = 1, CQC_LOAD_SH = 2, CQC_LOAD_UC = 4, CQC_CLEAR = 8, CQC_WAIT_MEM = 16, CQC_WAIT_CPU = 32,
       CQC_LOAD_CX = 64, CQC_GATE = 128, CQC_GATE_FLIP = 256, CQC_ALL = 511, CQC_PIXEL_PIPE = 512,
       CQC_CB_DATA = 1024 };
#define CQC_STEPS   33u                 /* the runs that hold something, evenly apart among the n */
#define CQC_CX_REGS 12u                 /* the pairs of a LOAD_CX array */
#define CQC_PAIRS   (30u + 4u * CQC_CX_REGS)    /* dwords of the register arrays */
#define CQC_CPU_RUN 19u                 /* the step whose release tells the CPU the wait is next */
#define CQC_FLIP_RUN 27u                /* GATE_FLIP's step */
#define CQC_QUERY_RUN 28u               /* PIXEL_PIPE's first */
#define CQC_CB_RUN  32u                 /* CB_DATA's one */
#define CQC_FILLS   5u                  /* outputs of the fills; 2 is the decoy */
#define CQC_TARGETS 9u
/* what a GATE_FLIP hands to libSceVideoOut: any port, mode and argument, looked for again at the flip */
#define CQC_PORT      1u
#define CQC_FLIP_MODE 1u
#define CQC_FLIP_ARG  0x5EEDF11Bll
#define CQC_GATE_BUFFER(g) (2u + (g))   /* the display buffer gate g waits for; the flip shows buffer 0 */
enum { CQC_G0, CQC_T0, CQC_T0B, CQC_G1, CQC_T1, CQC_T1B, CQC_T2, CQC_T2B, CQC_T3, CQC_T3B, CQC_G3, CQC_T4, CQC_T4B, CQC_G4,
       CQC_CLOCKS };
/* VGT_PRIMITIVE_TYPE's point list (mesa gfx10.json VGT_DI_PRIM_TYPE DI_PT_POINTLIST). The triangle's
 * draw with it ran on the board (tests/plans/graphics.tests uv-ucpairs-ctl, 20261107-214309-phase3) */
#define CQC_POINTLIST 1u

/* PIXEL_PIPE's two draws in target 8, a covering triangle cut by the scissor to rectangles of 24000 and 15360
 * pixels (1 sample each) apart from each other */
static const struct pps_rect k_cqc_rect[2] = { { 16, 16, 120, 200 }, { 144, 24, 96, 160 } };

/* CB_DATA: gfx10.json VGT_EVENT_TYPE FLUSH_AND_INV_CB_PIXEL_DATA 49, PS_DONE 48; its draw, whole rows of the
 * linear target 8, so that the pixels are one range of memory */
#define CQC_EV_CB_PIXEL_DATA 0x31u
#define CQC_EV_PS_DONE       0x30u
#define CQC_CB_Y     64u
#define CQC_CB_ROWS  4u
#define CQC_CB_WORDS (256u * CQC_CB_ROWS)

struct cqp_called {
	unsigned mask, n, op;           /* CQC_*; the releases; the ATOMIC's operation, 3 or 2 */
	unsigned tint;                  /* CB_DATA's color, another one in each submission */
	uint64_t copy;                  /* its two copies, CQC_CB_WORDS each, one behind the other */
	bool control, swap;
	const struct ariel_gfx_device *g;
	const struct ariel_vs *vs;
	const struct ariel_ps *ps;
	const struct ariel_cs *cs;      /* tests/compute/fill.asb: user SGPRs only */
	const struct ariel_color_target *rt;    /* CQC_TARGETS */
	const float *clip, (*color)[4]; /* 3 colors: a run's own, a later run's, the decoy */
	uint64_t out[CQC_FILLS], scratch;       /* the fills' outputs; the long dispatches' */
	uint32_t value, wgs, long_wgs;  /* outputs 0, 3 and 4 take value, 1 ~value, the decoy value ^ 1 */
	uint8_t *karg;
	uint32_t *pairs;                /* CQC_PAIRS dwords, GPU-visible */
	volatile uint64_t *wait, *clock;        /* 3 labels, CQC_CLOCKS stamps */
	volatile uint32_t *lab;
	uint32_t *gate_pairs;           /* 2 arrays of 3 pairs, uncached for the GPU: the CPU rewrites them */
	volatile uint32_t *slot;        /* the ATOMIC's 4 */
	const struct ariel_depth_target *dt;    /* PIXEL_PIPE's; never read or written: ALWAYS, no write */
	uint32_t *area[2];              /* a query's results between guards, PPS_AREA_BYTES each (cqp_area) */
};

/* the packets of opcode op in [from, cb's end) as NOPs of their length (mesa sid.h PKT3_NOP 0x10) */
static inline void cqp_ignore(struct ariel_cmdbuf *cb, unsigned from, uint32_t op)
{
	for (unsigned i = from, n; i < cb->cdw; i += n) {
		uint32_t *w = cb->buf + i;
		n = w[0] == 0xffff1000u ? 1u : ((w[0] >> 16) & 0x3fffu) + 2u;
		if (n > 1u && ((w[0] >> 8) & 0xffu) == op)
			w[0] = (w[0] & 0xffff0000u) | 0x1000u;
	}
}

/* a register array load as title I writes one: no array and no pairs, then both patched in; op its opcode */
static inline void cqp_load(struct cb *c, uint32_t op, const uint32_t *pairs, uint32_t n)
{
	const volatile struct pair *none = (const volatile struct pair *)(uintptr_t)8u;
	const volatile struct pair *at = (const volatile struct pair *)(const volatile void *)pairs;
	if (op == 0x9fu) {
		uint32_t *p = sceAgcDcbSetCxRegistersIndirect(c, none, 0);
		sceAgcSetCxRegIndirectPatchSetAddress(p, at);
		sceAgcSetCxRegIndirectPatchAddRegisters(p, n);
	} else if (op == 0x63u) {
		uint32_t *p = sceAgcDcbSetShRegistersIndirect(c, none, 0);
		sceAgcSetShRegIndirectPatchSetAddress(p, at);
		sceAgcSetShRegIndirectPatchAddRegisters(p, n);
	} else {
		uint32_t *p = sceAgcDcbSetUcRegistersIndirect(c, none, 0);
		sceAgcSetUcRegIndirectPatchSetAddress(p, at);
		sceAgcSetUcRegIndirectPatchAddRegisters(p, n);
	}
}

/* the user data of a fill, or of the pixel shader with a color, as pairs of SH offsets and values */
static inline bool cqp_user_pairs(uint32_t *to, uint32_t reg0, const struct ariel_cs_abi *abi, const void *args, size_t bytes,
				  int want)
{
	uint32_t user[ARIEL_CS_MAX_USER_SGPRS];
	if (ariel_cs_abi_user(abi, args, bytes, 0, user) != want)
		return false;
	for (int i = 0; i < want; i++)
		to[2 * i] = CQP_SH(reg0) + (uint32_t)i, to[2 * i + 1] = user[i];
	return true;
}

/* gate g's array: a fill of its output with `value`. value ^ 1 as the buffer is written, then value by the CPU
 * just before the gate opens */
static inline bool cqp_gate_pairs(const struct cqp_called *p, unsigned g, uint32_t value)
{
	const struct cqp_fill_args a = { p->out[3u + g], value };
	return cqp_user_pairs(p->gate_pairs + 6u * g, R_COMPUTE_USER_DATA_0, &p->cs->abi, &a, sizeof a, 3);
}

static inline bool cqp_called_pairs(const struct cqp_called *p)
{
	const struct cqp_fill_args a = { p->out[0], p->value }, b = { p->out[1], ~p->value };
	uint32_t *q = p->pairs;
	if (p->cs->user_sgprs != 3u || p->ps->user_sgprs != 4u)
		return false;
	q[28] = CQP_UC(R_VGT_PRIMITIVE_TYPE), q[29] = ARIEL_PRIM_TRILIST;
	for (unsigned k = 0; k < 2; k++) {
		uint32_t *x = q + 30u + 2u * CQC_CX_REGS * k;
		for (unsigned i = 0; i < CQC_CX_REGS; i++) {
			const bool ext = i == CQC_CX_REGS - 1u;
			x[2u * i] = CQP_CX(ext ? R_CB_COLOR0_BASE_EXT : R_CB_COLOR0_BASE + 4u * i);
			x[2u * i + 1u] = ext ? p->rt[6u + k].base_ext : p->rt[6u + k].cb[i];
		}
	}
	return cqp_gate_pairs(p, 0, p->value ^ 1u) && cqp_gate_pairs(p, 1, p->value ^ 1u) &&
	       cqp_user_pairs(q, R_COMPUTE_USER_DATA_0, &p->cs->abi, &a, sizeof a, 3) &&
	       cqp_user_pairs(q + 6, R_COMPUTE_USER_DATA_0, &p->cs->abi, &b, sizeof b, 3) &&
	       cqp_user_pairs(q + 12, R_SPI_SHADER_USER_DATA_PS_0, &p->ps->abi, p->color[0], 16, 4) &&
	       cqp_user_pairs(q + 20, R_SPI_SHADER_USER_DATA_PS_0, &p->ps->abi, p->color[1], 16, 4);
}

/* the GPU's clock into clock[k]: COPY_DATA by the ME, source 9, destination 5 memory (mesa sid.h
 * COPY_DATA_TIMESTAMP, COPY_DATA_DST_MEM), 64 bits, confirmed. The Dcb form's selectors start at bit 1 */
static inline void cqp_clock(struct cb *c, const struct cqp_called *p, unsigned k)
{
	sceAgcDcbCopyData(c, 5u << 1, 0, (uint64_t)(uintptr_t)&p->clock[k], CQP_COPY_SRC_TIMESTAMP << 1, 0, 0, 1, 1);
}
static inline void cqp_timed_wait(struct cb *c, const struct cqp_called *p, unsigned label, unsigned k)
{
	cqp_clock(c, p, k);
	sceAgcDcbWaitRegMem(c, 1, CQP_WAIT_EQUAL, 0, 3, &p->wait[label], 1, 0xffffffffu, 400);
	cqp_clock(c, p, k + 1u);
}
/* four long dispatches, the clock and label k's 1 at their end of pipe */
static inline bool cqp_late_label(struct cb *c, const struct cqp_called *p, unsigned label, unsigned k)
{
	bool ok = cqp_fill_state(c, p->cs, p->scratch, p->value, p->karg);
	for (unsigned i = 0; i < 4; i++)
		sceAgcCbDispatch(c, p->long_wgs, 1, 1, 0);
	sceAgcCbReleaseMem(c, CQP_EV_BOTTOM_OF_PIPE_TS, 0, 1, 0, &p->clock[k], CQP_DATA_TIMESTAMP, 0, 0, 1, 0, 0);
	/* data select 2, 64 bits (mesa sid.h EOP_DATA_SEL_VALUE_64BIT): the wait reads 64 */
	sceAgcCbReleaseMem(c, CQP_EV_BOTTOM_OF_PIPE_TS, 0, 1, 0, &p->wait[label], 2, 1, 0, 1, 0, 0);
	return ok;
}

/* the library's label as the CP reads it here, into slots i (dword 0 not 0) and i + 1 (dword 1 not 0): 8
 * dwords in each range, the one count the walk takes on that label (agc_submit.c OP_COND_EXEC) */
static inline void cqp_label_slots(struct cb *c, const struct cqp_called *p, unsigned i)
{
	static const uint32_t one = 1;
	for (unsigned k = 0; k < 2; k++) {
		sceAgcDcbCondExec(c, (const volatile uint32_t *)(uintptr_t)(ariel_agc_ctx.label_va + 4u * k), 8);
		/* the ME, destination 5 memory, confirmed (mesa ac_emit_cp_write_data): 5 dwords, then 3 */
		sceAgcDcbWriteData(c, 5u << 1, 0, (uint64_t)(uintptr_t)&p->slot[i + k], &one, 1, 0, 1);
		sceAgcCbNop(c, 3);
	}
}

/* rendering wait g, the clock around it, and the fill behind it */
static inline bool cqp_gate(struct cb *c, const struct cqp_called *p, unsigned g)
{
	const unsigned k = g ? CQC_T4 : CQC_T3;
	if (g && !sceAgcDcbSetFlip(c, CQC_PORT, 0, CQC_FLIP_MODE, CQC_FLIP_ARG))
		return false;
	cqp_clock(c, p, k);
	uint32_t *w = sceAgcDcbWaitUntilSafeForRendering(c, CQC_PORT, CQC_GATE_BUFFER(g));
	if (!w || w[1] != AGC_WAIT_MAGIC)
		return false;
	if (p->control)
		w[1] = 0;
	cqp_clock(c, p, k + 1u);
	if (!cqp_fill_state(c, p->cs, p->out[3u + g], p->value ^ 1u, p->karg))
		return false;
	cqp_load(c, 0x63u, p->gate_pairs + 6u * g, 3);
	sceAgcCbDispatch(c, p->wgs, 1, 1, 0);
	sceAgcCbReleaseMem(c, CQP_EV_BOTTOM_OF_PIPE_TS, 0, 1, 0, &p->clock[k + 2u], CQP_DATA_TIMESTAMP, 0, 0, 1, 0, 0);
	return true;
}

/* the results of a query cleared, on the CPU before the submission, and their guards */
static inline void cqp_area(uint32_t *a)
{
	for (unsigned i = 0; i < PPS_AREA_BYTES / 4u; i++)
		a[i] = i < PPS_RES_OFF / 4u || i >= (PPS_RES_OFF + PPS_BYTES) / 4u ? PPS_GUARD : 0;
}

/* a query's begin (0) or end (1), as the title writes them */
static inline void cqp_dump(struct ariel_cmdbuf *cb, const struct cqp_called *p, unsigned query, unsigned end)
{
	struct cb c = cqp_open(cb);
	sceAgcDcbEventWrite(&c, PPS_STAT_DUMP, (const volatile uint8_t *)p->area[query] + PPS_RES_OFF + 8u * end);
	cqp_close(cb, &c);
}

/* step CQC_QUERY_RUN + r */
static inline bool cqp_query(struct ariel_cmdbuf *cb, const struct cqp_called *p, unsigned r)
{
	static const uint32_t count = PPS_COUNT_CONTROL;
	const struct pps_rect *q = &k_cqc_rect[r != 0];
	struct ariel_depth_control dc;
	bool ok = true;
	if (r == 0) {
		ariel_depth_control_init(&dc, true, false, ARIEL_COMPARE_ALWAYS);
		ok = cqp_tri_state(cb, p->g, p->vs, p->ps, &p->rt[8], k_pps_tri, p->color[0]) &&
		     ariel_cmd_set_depth_target(cb, p->dt) && ariel_cmd_set_depth_control(cb, &dc) &&
		     ariel_cmd_set_context_regs(cb, PPS_R_DB_COUNT_CONTROL, &count, 1);
	}
	if (r < 2u)
		ok = ok && ariel_cmd_set_scissor(cb, q->x, q->y, q->w, q->h) && ariel_cmd_set_ps_args(cb, p->ps, p->color[r], 16);
	if (r == 0)
		ok = ok && ariel_cmd_draw_auto(cb, 3);
	if (r < 2u)
		cqp_dump(cb, p, r, 0);
	if (r == 0 || r == 2u)
		ok = ok && ariel_cmd_draw_auto(cb, 3);
	if (r == 0 || r == 3u)
		cqp_dump(cb, p, r != 0, 1);
	return ok && (r != 3u || ariel_cmd_draw_auto(cb, 3));
}

/* step CQC_CB_RUN; false also when target 8 is not 256 pixels a row, with nothing between the rows */
static inline bool cqp_cb_data(struct ariel_cmdbuf *cb, const struct cqp_called *p)
{
	const struct ariel_color_target *rt = &p->rt[8];
	const uint64_t from = ((uint64_t)rt->cb[0] | (uint64_t)rt->base_ext << 32) * 256u + (uint64_t)CQC_CB_Y * rt->pitch_bytes;
	bool ok = rt->width == 256u && rt->pitch_bytes == 1024u &&
		  cqp_tri_state(cb, p->g, p->vs, p->ps, rt, k_pps_tri, p->color[p->tint]) &&
		  ariel_cmd_set_scissor(cb, 0, CQC_CB_Y, 256, CQC_CB_ROWS) && ariel_cmd_draw_auto(cb, 3);
	const unsigned event = cb->cdw;
	struct cb c = cqp_open(cb);
	sceAgcDcbEventWrite(&c, CQC_EV_CB_PIXEL_DATA, NULL);
	cqp_close(cb, &c);
	if (p->control)
		cqp_ignore(cb, event, PPS_OP_EVENT_WRITE);
	for (unsigned k = 0; k < 2; k++) {
		c = cqp_open(cb);
		if (k == 0)                     /* the title's words but for the address and the value */
			sceAgcCbReleaseMem(&c, CQC_EV_PS_DONE, 0, 1, 0, &p->wait[0], CQP_DATA_VALUE32, 1, 0, 0, 0, 0);
		else
			sceAgcCbReleaseMem(&c, CQP_EV_BOTTOM_OF_PIPE_TS, 0, 1, 0, &p->wait[1], CQP_DATA_VALUE32, 1, 0, 0, 0, 0);
		sceAgcDcbWaitRegMem(&c, 1, CQP_WAIT_EQUAL, 0, 3, &p->wait[k], 1, 0xffffffffu, 400);
		cqp_close(cb, &c);
		ok = ok && ariel_cmd_copy(cb, p->copy + k * CQC_CB_WORDS * 4u, from, CQC_CB_WORDS * 4u, true);
	}
	return ok;
}

/* what step s puts before its release */
static inline bool cqp_called_step(struct ariel_cmdbuf *cb, const struct cqp_called *p, unsigned s)
{
	const unsigned from = cb->cdw, m = p->mask;
	struct ariel_prim_state points;
	bool ok = true;
	uint32_t op = 0;                /* the packet measured in this step */
	struct cb c;
	if (s == 0)
		return cqp_tri_state(cb, p->g, p->vs, p->ps, &p->rt[0], p->clip, p->color[2]);
	if ((s <= 6u && !(m & CQC_LOAD_SH)) || (s >= 7u && s <= 9u && !(m & CQC_LOAD_UC)) ||
	    (s >= 10u && s <= 15u && !(m & CQC_CLEAR)) || (s >= 16u && s <= 18u && !(m & CQC_WAIT_MEM)) ||
	    (s == 20u && !(m & CQC_WAIT_CPU)) || ((s == 21u || s == 22u) && !(m & CQC_ATOMIC)) ||
	    (s >= 23u && s <= 25u && !(m & CQC_LOAD_CX)) || (s == 26u && !(m & CQC_GATE)) ||
	    (s == CQC_FLIP_RUN && !(m & CQC_GATE_FLIP)) || (s >= CQC_QUERY_RUN && s < CQC_CB_RUN && !(m & CQC_PIXEL_PIPE)) ||
	    (s == CQC_CB_RUN && !(m & CQC_CB_DATA)))
		return true;
	switch (s) {
	case 1:
	case 2:
		op = 0x63u;
		c = cqp_open(cb);
		ok = cqp_fill_state(&c, p->cs, p->out[2], p->value ^ 1u, p->karg);
		cqp_load(&c, op, p->pairs + (s == 1u ? 0 : 6), 3);
		if (s == 1u)
			sceAgcCbDispatch(&c, p->wgs, 1, 1, 0);
		cqp_close(cb, &c);
		break;
	case 3:
		c = cqp_open(cb);
		sceAgcCbDispatch(&c, p->wgs, 1, 1, 0);
		cqp_close(cb, &c);
		break;
	case 4:
	case 5:
		op = 0x63u;
		ok = ariel_cmd_set_color_target(cb, 0, &p->rt[s - 4u]) && ariel_cmd_set_ps_args(cb, p->ps, p->color[2], 16);
		c = cqp_open(cb);
		cqp_load(&c, op, p->pairs + (s == 4u ? 12 : 20), 4);
		cqp_close(cb, &c);
		ok &= s == 5u || ariel_cmd_draw_auto(cb, 3);
		break;
	case 7:
	case 8:
		op = 0x64u;
		ok = ariel_cmd_set_color_target(cb, 0, &p->rt[s - 5u]) && ariel_cmd_set_ps_args(cb, p->ps, p->color[s - 7u], 16) &&
		     ariel_prim_state_init(&points, p->vs, ARIEL_PRIM_TRILIST);
		points.vgt_primitive_type = CQC_POINTLIST;
		ok = ok && ariel_cmd_set_prim_state(cb, &points);
		c = cqp_open(cb);
		cqp_load(&c, op, p->pairs + 28, 1);
		cqp_close(cb, &c);
		ok &= s == 8u || ariel_cmd_draw_auto(cb, 3);
		break;
	case 6:
	case 9:
	case 13:
	case 25:
		ok = ariel_cmd_draw_auto(cb, 3);
		break;
	case 10:
		ok = cqp_tri_state(cb, p->g, p->vs, p->ps, &p->rt[4u + p->swap], p->clip, p->color[2]);
		break;
	case 11:
	case 14:
		op = 0x12u;
		c = cqp_open(cb);
		sceAgcDcbContextStateOp_0100(&c, s == 11u ? 3 : 2);
		cqp_close(cb, &c);
		break;
	case 12:
		ok = cqp_tri_state(cb, p->g, p->vs, p->ps, &p->rt[5u - p->swap], p->clip, p->color[0]);
		break;
	case 15:                                /* the color is an SH register: the pop does not touch it */
		ok = ariel_cmd_set_ps_args(cb, p->ps, p->color[1], 16) && ariel_cmd_draw_auto(cb, 3);
		break;
	case 16:
	case 17:
	case 18:
		op = 0x93u;
		c = cqp_open(cb);
		if (s != 18u)
			ok = cqp_late_label(&c, p, s - 16u, s == 16u ? CQC_G0 : CQC_G1);
		if (s != 17u)
			cqp_timed_wait(&c, p, s == 16u ? 0 : 1, s == 16u ? CQC_T0 : CQC_T1);
		cqp_close(cb, &c);
		break;
	case 20:
		op = 0x93u;
		c = cqp_open(cb);
		cqp_timed_wait(&c, p, 2, CQC_T2);
		cqp_close(cb, &c);
		break;
	case 21: {                              /* the block: dwords 0-21 of operation 3, 3-24 of operation 2 */
		op = 0x1eu;
		c = cqp_open(cb);
		uint32_t *w = sceAgcDcbContextStateOp_0100(&c, p->op);
		if (p->op == 2u)
			memmove(w, w + 3, 22u * 4u);
		cb->cdw = from + 22u;
		c = cqp_open(cb);
		cqp_label_slots(&c, p, 0);
		cqp_close(cb, &c);
		break;
	}
	case 22:
		c = cqp_open(cb);
		cqp_label_slots(&c, p, 2);
		cqp_close(cb, &c);
		break;
	case 23:
	case 24:
		op = 0x9fu;
		ok = ariel_cmd_set_color_target(cb, 0, &p->rt[8]) && ariel_cmd_set_ps_args(cb, p->ps, p->color[s - 23u], 16);
		c = cqp_open(cb);
		cqp_load(&c, op, p->pairs + 30u + 2u * CQC_CX_REGS * (s - 23u), CQC_CX_REGS);
		cqp_close(cb, &c);
		ok &= s == 24u || ariel_cmd_draw_auto(cb, 3);
		break;
	case 26:
	case CQC_FLIP_RUN:
		c = cqp_open(cb);
		ok = cqp_gate(&c, p, s - 26u);
		cqp_close(cb, &c);
		break;
	case CQC_QUERY_RUN:
	case CQC_QUERY_RUN + 1u:
	case CQC_QUERY_RUN + 2u:
	case CQC_QUERY_RUN + 3u:
		op = PPS_OP_EVENT_WRITE;
		ok = cqp_query(cb, p, s - CQC_QUERY_RUN);
		break;
	case CQC_CB_RUN:
		ok = cqp_cb_data(cb, p);
		break;
	}
	if (op && p->control)
		cqp_ignore(cb, from, op);
	return ok;
}

/* the buffer; its dwords, 0 when it cannot be written (n below CQC_STEPS, a shader's table, no room) */
static inline uint32_t cqp_called(uint32_t *b, uint32_t max_dw, const struct cqp_called *p)
{
	const struct ariel_alloc mem = { (uint64_t)(uintptr_t)b, b, 0, max_dw * 4ull };
	const unsigned apart = p->n / CQC_STEPS;
	struct ariel_cmdbuf cb;
	if (!apart || !cqp_called_pairs(p))
		return 0;
	ariel_cmd_begin(&cb, &mem);
	for (unsigned k = 0; k < p->n; k++) {
		if (k % apart == 0 && k / apart < CQC_STEPS && !cqp_called_step(&cb, p, k / apart))
			return 0;
		if (cb.overflow || cb.cdw + 8u > cb.max_dw)
			return 0;
		cqp_release(&cb, p->lab, k);
	}
	return cb.cdw;
}

/* the packets measured by the cases of `mask` (opcode, dword 1), let into a called IB for them whatever
 * agc_submit.c shown_in_called_ib says */
static inline bool cqp_called_op(unsigned mask, uint32_t op, uint32_t body)
{
	return (op == PPS_OP_EVENT_WRITE && body == (PPS_EVENT_INDEX | PPS_STAT_DUMP) && (mask & CQC_PIXEL_PIPE)) ||
	       (op == PPS_OP_EVENT_WRITE && body == CQC_EV_CB_PIXEL_DATA && (mask & CQC_CB_DATA)) ||
	       (op == 0x63u && (mask & CQC_LOAD_SH)) || (op == 0x64u && (mask & CQC_LOAD_UC)) ||
	       (op == 0x12u && (mask & CQC_CLEAR)) || (op == 0x1eu && (mask & (CQC_CLEAR | CQC_ATOMIC))) ||
	       (op == 0x93u && (mask & (CQC_WAIT_MEM | CQC_WAIT_CPU))) || (op == 0x9fu && (mask & CQC_LOAD_CX));
}

#endif /* ARIEL_CQ_PROBE_CB_H */
