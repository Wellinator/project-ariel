/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - power track, S7: the perf-counter register sequence of gfx1013 (GFX10), shared by
 * pc_sample (the external sampler, research/bc250-power-characterization.md 4.2 option A) and
 * pm_sample --counters (the in-IB counting of branch B, 4.2.1). Every register, field and
 * event below has its source; nothing here is assumed.
 *
 * Sources (the survey research/bc250-perfcounters-gfx1013.md sections 2-4, and):
 *   [M-SI]   mesa 26.2.6 src/gallium/drivers/radeonsi/si_perfcounter.c: si_pc_query_resume()
 *            :229-272 (DISABLE_AND_RESET, si_pc_emit_shaders(), si_inhibit_clockgating(1), per group
 *            si_pc_emit_instance() + si_pc_emit_select(), broadcast, si_pc_emit_start()),
 *            si_pc_query_suspend() :274-310 (si_pc_emit_stop(), per SE / instance
 *            si_pc_emit_instance() + si_pc_emit_read(), broadcast, si_inhibit_clockgating(0)),
 *            si_pc_emit_instance() :69-94, si_pc_emit_select() :105-131, si_pc_emit_start()
 *            :133-145, si_pc_emit_stop() :149-177, si_pc_emit_read() :179-206
 *   [M-CB]   mesa src/amd/common/ac_cmdbuf.h :298-345 (SET_UCONFIG_REG body, the RESET_FILTER_CAM
 *            "perfctr" form on GFX10's GFX ring), :372-383 (EVENT_WRITE: EVENT_INDEX 0 for these
 *            events); ac_cmdbuf_cp.c :237-264 (COPY_DATA layout), :588-603 (RLC_PERFMON_CLK_CNTL)
 *   [M-SID]  mesa src/amd/common/sid.h :98-114 (COPY_DATA 0x40, SRC_SEL PERF 4 / TIMESTAMP 9,
 *            DST_SEL MEM 5, COUNT_SEL bit 16, WR_CONFIRM bit 20), :215 (SET_UCONFIG_REG 0x79),
 *            :284 (PKT3_RESET_FILTER_CAM_S: header bit 2), :128 (EVENT_WRITE 0x46)
 *   [M-G10]  mesa src/amd/common/ac_perfcounter_gfx10.c: gfx10_GRBM :144-161 (explicit select and
 *            counter lists), gfx10_GL2C :555-579 (selects 0x36E00/08/10/14, SELECT1 0x36E04/0C,
 *            two SPM modules), gfx10_SQ :685-719 (selects 0x36700 + 4n, select_or
 *            SQC_BANK_MASK(15), counters 0x34700 stride 8, AC_PC_BLOCK_SE)
 *   [M-REG]  mesa build amdgfxregs.h (from registers/gfx10.json): R_030800_GRBM_GFX_INDEX and its
 *            fields, R_036020_CP_PERFMON_CNTL (PERFMON_STATE [3:0], PERFMON_SAMPLE_ENABLE bit 10),
 *            R_036780_SQ_PERFCOUNTER_CTRL, R_037390_RLC_PERFMON_CLK_CNTL, V_028A90_PERFCOUNTER_*
 *   [K-OFF]  linux drivers/gpu/drm/amd/include/asic_reg/gc/gc_10_1_0_offset.h (byte address =
 *            (mm + 0xA000) * 4, BASE_IDX 1; mmGRBM_GFX_INDEX 0x2200 BASE_IDX 1 -> (0x2200 + 0xA000)
 *            * 4 = 0x30800): mmCP_PERFMON_CNTL 0x3808, mmGRBM_PERFCOUNTER0/1_SELECT 0x3840/41,
 *            _LO 0x3040 / 0x3043, mmSQ_PERFCOUNTER0_SELECT 0x39c0, _LO 0x31c0 (stride 2),
 *            mmSQ_PERFCOUNTER_CTRL 0x39e0, CTRL2 0x39e2 (0x39e1, byte 0x36784, is not defined on
 *            GC 10.1), mmGL2C_PERFCOUNTER0..3_SELECT 0x3b80/82/84/85, SELECT1 0x3b81/83,
 *            _LO 0x3380 (stride 2), mmRLC_PERFMON_CLK_CNTL 0x3ce4
 *   [K-ENUM] linux drivers/gpu/drm/amd/include/navi10_enum.h: GRBM_PERF_SEL_COUNT 0x0 :15602,
 *            GUI_ACTIVE 0x2 :15604; SQ_PERF_SEL_BUSY_CYCLES 0x3, WAVES 0x4, INSTS_EXP 0x38,
 *            INSTS_LDS 0x3b, INSTS_SALU 0x3c, INSTS_SMEM 0x3d, INSTS_VALU 0x40, INSTS_TEX 0x44
 *            :13193-13258; GL2C_PERF_SEL_BUSY 0x2, REQ 0x3, HIT 0x22, MISS 0x23 :15299-15332;
 *            PERFCOUNTER_START 0x17, STOP 0x18, SAMPLE 0x1b :14179-14183;
 *            CP_PERFMON_STATE_DISABLE_AND_RESET 0, START_COUNTING 1 :15809-15810
 *   [K-SH]   linux .../gc/gc_10_1_0_sh_mask.h: GRBM_GFX_INDEX fields :27814-27819 (INSTANCE_INDEX 0,
 *            SA_INDEX 8, SE_INDEX 16, SA_BROADCAST 29, INSTANCE_BROADCAST 30, SE_BROADCAST 31),
 *            CP_PERFMON_CNTL :30929-30932, SQ_PERFCOUNTER0_SELECT :31594-31597 (PERF_SEL 0,
 *            SQC_BANK_MASK 12, SPM_MODE 20, PERF_MODE 28; no SIMD mask on GFX10),
 *            SQ_PERFCOUNTER_CTRL :31738-31746 (PS..CS_EN bits 0-6), RLC_PERFMON_CLK_CNTL :32604
 *   [R-PC]   mesa src/amd/vulkan/radv_perfcounter.c :535 (selects through the RESET_FILTER_CAM
 *            form), :550-589 (COPY_DATA PERF -> memory, COUNT_SEL | WR_CONFIRM), :18-35 (on GFX10
 *            only SQ_PERFCOUNTER_CTRL is written)
 *
 * The sequence, and where it departs from radeonsi's (each departure with its reason):
 *
 *   begin  CP_PERFMON_CNTL = DISABLE_AND_RESET; SQ_PERFCOUNTER_CTRL = 0x7f (with the SQ block);
 *          RLC_PERFMON_CLK_CNTL = 1 (unless --noclk, run 0b's K-d); GRBM_GFX_INDEX = broadcast;
 *          every select (one SET_UCONFIG_REG each, [M-SI] si_pc_emit_select), GL2C's SELECT1 = 0;
 *          EVENT_WRITE PERFCOUNTER_START; CP_PERFMON_CNTL = START_COUNTING.         [M-SI] resume
 *          - radeonsi writes SQ_PERFCOUNTER_CTRL and the next register (0x36784 = 0xffffffff) in one
 *            packet; 0x36784 is SQ_PERFCOUNTER_MASK only on gfx7-9 [M-REG] and no register on GC 10.1
 *            [K-OFF]: only CTRL is written, as RADV does on GFX10 [R-PC] :18-35.
 *          - GRBM_GFX_INDEX is written to broadcast before the selects; radeonsi writes it only when
 *            a group names an SE or instance, relying on the broadcast left by the driver. The value
 *            is radeonsi's own broadcast word (si_pc_emit_instance(-1, -1)).
 *          - radeonsi's start writes a "query begun" dword (COPY_DATA IMM): no register, not needed.
 *   sample COPY_DATA timestamp (top of pipe) -> cp_s; EVENT_WRITE PERFCOUNTER_SAMPLE;
 *          CP_PERFMON_CNTL = START_COUNTING | PERFMON_SAMPLE_ENABLE (never_stop_sq_perf_counters,
 *          GFX10: ac_gpu_info.c :1044-1045, [M-SI] :170-175); per (SE, instance), radeonsi's order:
 *          GRBM_GFX_INDEX = that SE / instance with SA broadcast, then a 64-bit COPY_DATA of each
 *          counter; GRBM_GFX_INDEX = broadcast; COPY_DATA timestamp -> cp_e.        [M-SI] suspend
 *          - radeonsi's stop first waits for its own earlier work (RELEASE_MEM BOTTOM_OF_PIPE +
 *            WAIT_REG_MEM) and then sends EVENT_WRITE PERFCOUNTER_STOP: the end of one query. The
 *            sampler keeps one counting window open across all its samples ("no wait for idle", the
 *            design's 4.2): neither the wait nor the STOP event is sent. Whether the counters then
 *            keep counting across samples is K-b's exact count (8.1).
 *          - COPY_DATA has WR_CONFIRM (RADV's form [R-PC]; radeonsi's has none): the copy is in
 *            memory before the CP goes on.
 *          - radeonsi's suspend also writes RLC_PERFMON_CLK_CNTL = 0; the sampler keeps it at 1 until
 *            its end (one window).
 *   end    CP_PERFMON_CNTL = DISABLE_AND_RESET; RLC_PERFMON_CLK_CNTL = 0; GRBM_GFX_INDEX =
 *          broadcast. The design's section 11: every case ends with the counters at DISABLE_AND_RESET
 *          and GRBM_GFX_INDEX at broadcast.
 *
 *   RESET_FILTER_CAM: on GFX10's GFX ring the ME's register CAM "can skip register writes" ([M-CB]
 *   :329-334). Mesa's perf-counter writes go through the form that sets the header's bit 2 (RADV's
 *   selects [R-PC] :535, the SPM and SQTT setup in ac_spm.c and radv_sqtt.c); radeonsi's
 *   si_pc_emit_select() does not. Here the selects and every CP_PERFMON_CNTL write set it: the
 *   sampler writes CP_PERFMON_CNTL = 0x401 again in every sample, the same value each time, and a
 *   skipped write there would be a sample not taken. GRBM_GFX_INDEX, SQ_PERFCOUNTER_CTRL and
 *   RLC_PERFMON_CLK_CNTL are written as both drivers write them (no bit).
 *
 * Never written, by construction (pc_ib_check() refuses an IB that holds any of it): any packet but
 * SET_UCONFIG_REG / EVENT_WRITE (the two perf-counter events) / COPY_DATA / NOP; any SET_UCONFIG_REG
 * register outside the list pc_reg_allowed(); CONTEXT_CONTROL (0x28, the packet that froze this board,
 * docs/BOARD-FACTS/hardware-ngg-cp-shaders.md); SET_SH_REG (so not COMPUTE_PERFCOUNT_ENABLE, which
 * radeonsi does not write on GFX10 either: ac_cmdbuf.c's GFX10 compute preamble has no such write);
 * SPI_CONFIG_CNTL (RADV writes it, radeonsi does not).
 *
 * Uncertain on gfx1013 (no source on this chip; each judged on the board by run 0a / 0b):
 *   - the Mesa table is Navi1x's; Mesa and the kernel have no gfx1013 exception (survey section 6);
 *   - every kernel-only event ID (GRBM COUNT, SQ BUSY_CYCLES / INSTS_EXP / INSTS_TEX, GL2C BUSY /
 *     HIT) rests on navi10_enum.h alone;
 *   - whether compute waves are counted by SQ without COMPUTE_PERFCOUNT_ENABLE (K-b sees it);
 *   - whether START_COUNTING | SAMPLE_ENABLE repeated with no STOP takes a fresh sample each time
 *     and never resets the counts (K-b's exact count and data check 7.2's non-decreasing counters);
 *   - whether the SQ counters are 64 bits wide (LO + HI are read, as both drivers do).
 */
#ifndef ARIEL_PERF_PC_REGS_H
#define ARIEL_PERF_PC_REGS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "ariel/cmdbuf.h"

/* ---- packets [M-SID], [M-CB] ---- */
#define PC_OP_NOP               0x10u
#define PC_OP_CONTEXT_CONTROL   0x28u   /* never emitted; named only to refuse it (mesa sid.h) */
#define PC_OP_COPY_DATA         0x40u
#define PC_OP_EVENT_WRITE       0x46u
#define PC_OP_SET_UCONFIG_REG   0x79u
#define PC_RESET_FILTER_CAM     (1u << 2)       /* header bit 2, PKT3_RESET_FILTER_CAM_S */
#define PC_UCONFIG_BASE         0x30000u        /* CIK_UCONFIG_REG_OFFSET, mesa sid.h */
#define PC_UCONFIG_END          0x40000u        /* CIK_UCONFIG_REG_END */
#define PC_CD_SRC_PERF          4u              /* COPY_DATA_PERF */
#define PC_CD_SRC_TIMESTAMP     9u              /* COPY_DATA_TIMESTAMP */
#define PC_CD_DST_MEM           5u              /* COPY_DATA_DST_MEM */
#define PC_CD_COUNT_SEL         (1u << 16)
#define PC_CD_WR_CONFIRM        (1u << 20)

/* ---- registers, byte addresses ([M-REG], [M-G10]; [K-OFF] dword offsets in the comments) ---- */
#define PC_GRBM_GFX_INDEX       0x30800u        /* mm 0x2200, BASE_IDX 1 */
#define PC_CP_PERFMON_CNTL      0x36020u        /* mm 0x3808 */
#define PC_SQ_PERFCOUNTER_CTRL  0x36780u        /* mm 0x39e0 */
#define PC_RLC_PERFMON_CLK_CNTL 0x37390u        /* mm 0x3ce4 */
#define PC_GRBM_SEL0            0x36100u        /* mm 0x3840 */
#define PC_GRBM_SEL1            0x36104u        /* mm 0x3841 */
#define PC_GRBM_LO0             0x34100u        /* mm 0x3040 */
#define PC_GRBM_LO1             0x3410Cu        /* mm 0x3043: not stride 8, [M-G10] explicit list */
#define PC_SQ_SEL(n)            (0x36700u + 4u * (n))   /* mm 0x39c0 + n */
#define PC_SQ_LO(n)             (0x34700u + 8u * (n))   /* mm 0x31c0 + 2n */
#define PC_GL2C_SEL0            0x36E00u        /* mm 0x3b80 */
#define PC_GL2C_SEL1            0x36E08u        /* mm 0x3b82 */
#define PC_GL2C_SEL2            0x36E10u        /* mm 0x3b84 */
#define PC_GL2C_SEL3            0x36E14u        /* mm 0x3b85 */
#define PC_GL2C_SEL0_1          0x36E04u        /* mm 0x3b81, GL2C_PERFCOUNTER0_SELECT1 */
#define PC_GL2C_SEL1_1          0x36E0Cu        /* mm 0x3b83, GL2C_PERFCOUNTER1_SELECT1 */
#define PC_GL2C_LO(n)           (0x34E00u + 8u * (n))   /* mm 0x3380 + 2n */

/* ---- fields and values [M-REG], [K-SH], [K-ENUM] ---- */
#define PC_GFX_INDEX_INSTANCE(x) ((uint32_t)(x) & 0xFFu)
#define PC_GFX_INDEX_SE(x)      (((uint32_t)(x) & 0xFFu) << 16)
#define PC_GFX_INDEX_SA_BCAST   (1u << 29)
#define PC_GFX_INDEX_INST_BCAST (1u << 30)
#define PC_GFX_INDEX_SE_BCAST   (1u << 31)
#define PC_GFX_INDEX_BROADCAST  (PC_GFX_INDEX_SE_BCAST | PC_GFX_INDEX_INST_BCAST | PC_GFX_INDEX_SA_BCAST)
#define PC_PERFMON_DISABLE_AND_RESET 0u
#define PC_PERFMON_START_COUNTING    1u
#define PC_PERFMON_SAMPLE_ENABLE     (1u << 10)
#define PC_SQ_CTRL_ALL_STAGES   0x7Fu           /* ac_pc_shader_type_bits[0], PS..CS_EN */
#define PC_SQ_SELECT_OR         (15u << 12)     /* S_036700_SQC_BANK_MASK(15) */
#define PC_EV_PERFCOUNTER_START  0x17u
#define PC_EV_PERFCOUNTER_SAMPLE 0x1Bu

enum pc_block { PC_BLOCK_GRBM = 0, PC_BLOCK_SQ = 1, PC_BLOCK_GL2C = 2 };

/* The one counter pass of the design's 4.2 ("Counters"), in counter-slot order. */
static const uint32_t pc_grbm_events[2] = { 0x0 /* COUNT */, 0x2 /* GUI_ACTIVE */ };
static const uint32_t pc_sq_events[8] = { 0x3 /* BUSY_CYCLES */, 0x4 /* WAVES */, 0x40 /* INSTS_VALU */,
					  0x3C /* INSTS_SALU */, 0x3D /* INSTS_SMEM */, 0x3B /* INSTS_LDS */,
					  0x44 /* INSTS_TEX */, 0x38 /* INSTS_EXP */ };
static const uint32_t pc_gl2c_events[4] = { 0x2 /* BUSY */, 0x3 /* REQ */, 0x22 /* HIT */, 0x23 /* MISS */ };
static const uint32_t pc_gl2c_sel[4] = { PC_GL2C_SEL0, PC_GL2C_SEL1, PC_GL2C_SEL2, PC_GL2C_SEL3 };
static const char *const pc_grbm_names[2] = { "COUNT", "GUI_ACTIVE" };
static const char *const pc_sq_names[8] = { "BUSY_CYCLES", "WAVES", "INSTS_VALU", "INSTS_SALU",
					    "INSTS_SMEM", "INSTS_LDS", "INSTS_TEX", "INSTS_EXP" };
static const char *const pc_gl2c_names[4] = { "BUSY", "REQ", "HIT", "MISS" };

#define PC_SE_MAX       8u      /* sanity bounds on the kernel's counts (refused outside) */
#define PC_GL2C_MAX     64u

struct pc_cfg {
	unsigned n_se;          /* drm_amdgpu_info_device.num_shader_engines */
	unsigned n_gl2c;        /* drm_amdgpu_info_device.num_tcc_blocks */
	bool all;               /* GRBM + SQ + GL2C; false: GRBM only (run 0a) */
	bool clk_inhibit;       /* RLC_PERFMON_CLK_CNTL = 1 during the window (false: K-d's noclk) */
};

/* One 64-bit value a sample holds (the PCS1 file's descriptor). */
struct pc_desc {
	uint32_t block, select, gfx_index, lo_reg;
};

static inline bool pc_cfg_ok(const struct pc_cfg *c)
{
	return c->n_se >= 1 && c->n_se <= PC_SE_MAX && c->n_gl2c >= 1 && c->n_gl2c <= PC_GL2C_MAX;
}

static inline uint32_t pc_gfx_index(unsigned se, unsigned inst)
{
	/* si_pc_emit_instance(se, instance): SA broadcast always on GFX10 */
	return PC_GFX_INDEX_SA_BCAST | PC_GFX_INDEX_SE(se) | PC_GFX_INDEX_INSTANCE(inst);
}

/* The values of one sample, in the order the sample IB copies them; fills d (may be NULL).
 * radeonsi's read order [M-SI] :288-305: per group, per SE (SQ: 0..n_se-1; a global block: SE 0),
 * per instance (GL2C: 0..n_gl2c-1; else 0), each counter slot. */
static inline unsigned pc_values(const struct pc_cfg *c, struct pc_desc *d)
{
	unsigned n = 0;
	for (unsigned i = 0; i < 2; i++, n++)
		if (d)
			d[n] = (struct pc_desc){ PC_BLOCK_GRBM, pc_grbm_events[i], pc_gfx_index(0, 0),
						 i ? PC_GRBM_LO1 : PC_GRBM_LO0 };
	if (!c->all)
		return n;
	for (unsigned se = 0; se < c->n_se; se++)
		for (unsigned i = 0; i < 8; i++, n++)
			if (d)
				d[n] = (struct pc_desc){ PC_BLOCK_SQ, pc_sq_events[i], pc_gfx_index(se, 0), PC_SQ_LO(i) };
	for (unsigned in = 0; in < c->n_gl2c; in++)
		for (unsigned i = 0; i < 4; i++, n++)
			if (d)
				d[n] = (struct pc_desc){ PC_BLOCK_GL2C, pc_gl2c_events[i], pc_gfx_index(0, in),
							 PC_GL2C_LO(i) };
	return n;
}

/* ---- emitters (each false on overflow) ---- */
static inline bool pc_set_ucfg(struct ariel_cmdbuf *cb, uint32_t reg, uint32_t value, bool cam)
{
	uint32_t *p = ariel_cmd_reserve(cb, 3);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PC_OP_SET_UCONFIG_REG, 1) | (cam ? PC_RESET_FILTER_CAM : 0);
	p[1] = (reg - PC_UCONFIG_BASE) >> 2;
	p[2] = value;
	return true;
}

static inline bool pc_event(struct ariel_cmdbuf *cb, uint32_t ev)
{
	uint32_t *p = ariel_cmd_reserve(cb, 2);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PC_OP_EVENT_WRITE, 0);
	p[1] = ev & 0x3Fu;      /* EVENT_TYPE [5:0], EVENT_INDEX 0 [M-CB] :372-383 */
	return true;
}

static inline bool pc_copy(struct ariel_cmdbuf *cb, uint32_t src_sel, uint32_t src_dw, uint64_t dst)
{
	uint32_t *p = ariel_cmd_reserve(cb, 6);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PC_OP_COPY_DATA, 4);
	p[1] = src_sel | (PC_CD_DST_MEM << 8) | PC_CD_COUNT_SEL | PC_CD_WR_CONFIRM;
	p[2] = src_dw;
	p[3] = 0;
	p[4] = (uint32_t)dst;
	p[5] = (uint32_t)(dst >> 32);
	return true;
}

static inline bool pc_cntl(struct ariel_cmdbuf *cb, uint32_t v)
{
	return pc_set_ucfg(cb, PC_CP_PERFMON_CNTL, v, true);
}

/* The begin IB's packets. */
static inline bool pc_emit_begin(struct ariel_cmdbuf *cb, const struct pc_cfg *c)
{
	bool ok = pc_cntl(cb, PC_PERFMON_DISABLE_AND_RESET);
	if (c->all)
		ok &= pc_set_ucfg(cb, PC_SQ_PERFCOUNTER_CTRL, PC_SQ_CTRL_ALL_STAGES, false);
	if (c->clk_inhibit)
		ok &= pc_set_ucfg(cb, PC_RLC_PERFMON_CLK_CNTL, 1, false);
	ok &= pc_set_ucfg(cb, PC_GRBM_GFX_INDEX, PC_GFX_INDEX_BROADCAST, false);
	ok &= pc_set_ucfg(cb, PC_GRBM_SEL0, pc_grbm_events[0], true);
	ok &= pc_set_ucfg(cb, PC_GRBM_SEL1, pc_grbm_events[1], true);
	if (c->all) {
		for (unsigned i = 0; i < 8; i++)
			ok &= pc_set_ucfg(cb, PC_SQ_SEL(i), pc_sq_events[i] | PC_SQ_SELECT_OR, true);
		for (unsigned i = 0; i < 4; i++)
			ok &= pc_set_ucfg(cb, pc_gl2c_sel[i], pc_gl2c_events[i], true);
		ok &= pc_set_ucfg(cb, PC_GL2C_SEL0_1, 0, true);       /* num_spm_modules 2 [M-G10] */
		ok &= pc_set_ucfg(cb, PC_GL2C_SEL1_1, 0, true);
	}
	ok &= pc_event(cb, PC_EV_PERFCOUNTER_START);
	ok &= pc_cntl(cb, PC_PERFMON_START_COUNTING);
	return ok;
}

/* One sample: the values to dst (8 bytes each, pc_values() order), the CP timestamps to ts and
 * ts + 8 (before the sample event, after the last copy). */
static inline bool pc_emit_sample(struct ariel_cmdbuf *cb, const struct pc_cfg *c, uint64_t ts, uint64_t dst)
{
	bool ok = pc_copy(cb, PC_CD_SRC_TIMESTAMP, 0, ts);
	ok &= pc_event(cb, PC_EV_PERFCOUNTER_SAMPLE);
	ok &= pc_cntl(cb, PC_PERFMON_START_COUNTING | PC_PERFMON_SAMPLE_ENABLE);
	ok &= pc_set_ucfg(cb, PC_GRBM_GFX_INDEX, pc_gfx_index(0, 0), false);
	ok &= pc_copy(cb, PC_CD_SRC_PERF, PC_GRBM_LO0 >> 2, dst);
	ok &= pc_copy(cb, PC_CD_SRC_PERF, PC_GRBM_LO1 >> 2, dst + 8);
	dst += 16;
	if (c->all) {
		for (unsigned se = 0; se < c->n_se; se++) {
			ok &= pc_set_ucfg(cb, PC_GRBM_GFX_INDEX, pc_gfx_index(se, 0), false);
			for (unsigned i = 0; i < 8; i++, dst += 8)
				ok &= pc_copy(cb, PC_CD_SRC_PERF, PC_SQ_LO(i) >> 2, dst);
		}
		for (unsigned in = 0; in < c->n_gl2c; in++) {
			ok &= pc_set_ucfg(cb, PC_GRBM_GFX_INDEX, pc_gfx_index(0, in), false);
			for (unsigned i = 0; i < 4; i++, dst += 8)
				ok &= pc_copy(cb, PC_CD_SRC_PERF, PC_GL2C_LO(i) >> 2, dst);
		}
	}
	ok &= pc_set_ucfg(cb, PC_GRBM_GFX_INDEX, PC_GFX_INDEX_BROADCAST, false);
	ok &= pc_copy(cb, PC_CD_SRC_TIMESTAMP, 0, ts + 8);
	return ok;
}

/* The end IB's packets: the state section 11 requires at the end of every case. */
static inline bool pc_emit_end(struct ariel_cmdbuf *cb)
{
	bool ok = pc_cntl(cb, PC_PERFMON_DISABLE_AND_RESET);
	ok &= pc_set_ucfg(cb, PC_RLC_PERFMON_CLK_CNTL, 0, false);
	ok &= pc_set_ucfg(cb, PC_GRBM_GFX_INDEX, PC_GFX_INDEX_BROADCAST, false);
	return ok;
}

/* Upper bound of a sample IB's dwords (before padding). */
static inline unsigned pc_sample_dw(const struct pc_cfg *c)
{
	unsigned v = pc_values(c, NULL);
	unsigned idx = 2 + (c->all ? c->n_se + c->n_gl2c : 0);
	return 6 + 2 + 3 + idx * 3 + v * 6 + 6;
}

/* ---- the safety check every IB passes before it is submitted ---- */
static inline bool pc_reg_allowed(uint32_t r)
{
	if (r == PC_GRBM_GFX_INDEX || r == PC_CP_PERFMON_CNTL || r == PC_SQ_PERFCOUNTER_CTRL ||
	    r == PC_RLC_PERFMON_CLK_CNTL || r == PC_GRBM_SEL0 || r == PC_GRBM_SEL1 ||
	    r == PC_GL2C_SEL0_1 || r == PC_GL2C_SEL1_1)
		return true;
	for (unsigned i = 0; i < 4; i++)
		if (r == pc_gl2c_sel[i])
			return true;
	return r >= PC_SQ_SEL(0) && r <= PC_SQ_SEL(7) && !(r & 3u);
}

enum pc_ib_kind { PC_IB_BEGIN, PC_IB_SAMPLE, PC_IB_END };

/*
 * Walks every type-3 packet of ib[0..n) (an IB of pc_sample's, or the span a caller emitted with
 * pc_emit_*()). Refused (false, why set): another packet type or opcode than NOP, SET_UCONFIG_REG
 * (one register each), EVENT_WRITE (PERFCOUNTER_START or _SAMPLE, EVENT_INDEX 0), COPY_DATA (register
 * or timestamp source, memory destination); a register outside pc_reg_allowed(); a
 * truncated packet; no GRBM_GFX_INDEX write, or a last one that is not broadcast; for PC_IB_END a
 * last CP_PERFMON_CNTL write that is not DISABLE_AND_RESET (or none).
 */
static inline bool pc_ib_check(const uint32_t *ib, unsigned n, enum pc_ib_kind kind, char *why, size_t wn)
{
	bool idx_seen = false, cntl_seen = false;
	uint32_t last_idx = 0, last_cntl = 0;
	for (unsigned i = 0; i < n;) {
		const uint32_t h = ib[i];
		if (h >> 30 != 3u) {
			snprintf(why, wn, "dword %u: not a type-3 packet (0x%08x)", i, h);
			return false;
		}
		const uint32_t op = (h >> 8) & 0xFFu, cnt = (h >> 16) & 0x3FFFu;
		if (h == PM4_NOP_PAD) {                 /* header-only NOP */
			i++;
			continue;
		}
		if (i + 2 + cnt > n) {
			snprintf(why, wn, "dword %u: packet 0x%02x runs past the IB end", i, op);
			return false;
		}
		const uint32_t *b = ib + i + 1;
		switch (op) {
		case PC_OP_NOP:
			break;
		case PC_OP_EVENT_WRITE:
			if (cnt != 0 || (b[0] != PC_EV_PERFCOUNTER_START && b[0] != PC_EV_PERFCOUNTER_SAMPLE)) {
				snprintf(why, wn, "dword %u: EVENT_WRITE 0x%08x, not PERFCOUNTER_START / _SAMPLE", i, b[0]);
				return false;
			}
			break;
		case PC_OP_SET_UCONFIG_REG: {
			if (cnt != 1) {
				snprintf(why, wn, "dword %u: SET_UCONFIG_REG of %u registers (one only)", i, cnt);
				return false;
			}
			const uint32_t reg = PC_UCONFIG_BASE + ((b[0] & 0xFFFFu) << 2);
			if ((b[0] >> 16) || !pc_reg_allowed(reg)) {
				snprintf(why, wn, "dword %u: SET_UCONFIG_REG of 0x%05x, not a perf-counter register here",
					 i, reg);
				return false;
			}
			if (reg == PC_GRBM_GFX_INDEX)
				idx_seen = true, last_idx = b[1];
			if (reg == PC_CP_PERFMON_CNTL)
				cntl_seen = true, last_cntl = b[1];
			break;
		}
		case PC_OP_COPY_DATA: {
			const uint32_t src = b[0] & 0xFu, dst = (b[0] >> 8) & 0xFu;
			if (cnt != 4 || (src != PC_CD_SRC_PERF && src != PC_CD_SRC_TIMESTAMP) || dst != PC_CD_DST_MEM) {
				snprintf(why, wn, "dword %u: COPY_DATA other than a register or timestamp to memory", i);
				return false;
			}
			break;
		}
		default:
			snprintf(why, wn, "dword %u: packet opcode 0x%02x not allowed%s", i, op,
				 op == PC_OP_CONTEXT_CONTROL ? " (CONTEXT_CONTROL)" : "");
			return false;
		}
		i += 2 + cnt;
	}
	if (!idx_seen || last_idx != PC_GFX_INDEX_BROADCAST) {
		snprintf(why, wn, "GRBM_GFX_INDEX %s", idx_seen ? "not left at broadcast" : "never written");
		return false;
	}
	if (kind == PC_IB_END && (!cntl_seen || last_cntl != PC_PERFMON_DISABLE_AND_RESET)) {
		snprintf(why, wn, "the end IB does not leave CP_PERFMON_CNTL at DISABLE_AND_RESET");
		return false;
	}
	return true;
}

#endif /* ARIEL_PERF_PC_REGS_H */
