// SPDX-License-Identifier: MIT
/* Project Ariel SDK - draws. See ariel/draw.h for the model, the sources and the limits. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ariel/draw.h"
#include "ariel/shader.h"

#define ALIGN_UP(x, a) (((x) + ((uint64_t)(a) - 1)) & ~((uint64_t)(a) - 1))

static int fail(char *err, size_t errsz, const char *fmt, ...)
{
	if (err && errsz) {
		va_list ap;
		va_start(ap, fmt);
		vsnprintf(err, errsz, fmt, ap);
		va_end(ap);
	}
	return -1;
}

static uint32_t fui(float f)
{
	uint32_t u;
	memcpy(&u, &f, 4);
	return u;
}

/* ------------------------------------------------------------------ device */

int ariel_gfx_device_init(struct ariel_gfx_device *g, const struct ariel_device *dev)
{
	memset(g, 0, sizeof *g);
	if (dev->gfx_ip.hw_ip_version_major != 10)
		return -1;
	g->num_se = dev->info.num_shader_engines ? dev->info.num_shader_engines : 1;
	g->sa_per_se = dev->info.num_shader_arrays_per_engine ? dev->info.num_shader_arrays_per_engine : 1;
	g->num_cu = dev->info.cu_active_number;
	/* [M-INFO] Mesa's min_good_cu_per_sa = num_cu / (SE * SA * 2) * 2 assumes "only whole WGPs can be
	 * disabled, and max - min <= 2" CUs per SA; a user's WGP map need not hold it
	 * (sdk/PROPOSAL-ngg-late-alloc.md 3A). So: the smallest SA's CU count from the kernel's per-SA
	 * bitmap (cu_bitmap[se][sa], the layout Mesa reads for <= 4 SEs, ac_gpu_info.c), equal to Mesa's
	 * value on every map within its assumption. Refused: an SA with no CU, an odd count (GFX10
	 * switches whole WGPs, 2 CUs) or counts not summing to cu_active_number. */
	if (g->num_se > 4 || g->sa_per_se > 4) {
		fprintf(stderr, "[error] ariel_gfx_device_init: %u SEs x %u SAs, the CU bitmap holds 4 x 4\n", g->num_se,
			g->sa_per_se);
		return -2;
	}
	unsigned min = ~0u, sum = 0;
	for (unsigned se = 0; se < g->num_se; se++)
		for (unsigned sa = 0; sa < g->sa_per_se; sa++) {
			unsigned n = (unsigned)__builtin_popcount(dev->info.cu_bitmap[se][sa]);
			if (!n || n % 2) {
				fprintf(stderr, "[error] ariel_gfx_device_init: SE%u.SA%u has %u CUs (cu_bitmap 0x%x): "
					"every SA needs whole WGPs, at least one\n", se, sa, n, dev->info.cu_bitmap[se][sa]);
				return -2;
			}
			sum += n;
			if (n < min)
				min = n;
		}
	if (sum != g->num_cu) {
		fprintf(stderr, "[error] ariel_gfx_device_init: the CU bitmap counts %u CUs, cu_active_number %u\n", sum,
			g->num_cu);
		return -2;
	}
	g->min_good_cu_per_sa = min;
	g->num_rb = dev->info.num_rb_pipes;
	g->pc_lines = 1024;             /* [M-INFO] CHIP_GFX1013 (as NAVI10/12) */
	return 0;
}

/* ------------------------------------------------------------------ packets */

static bool set_regs(struct ariel_cmdbuf *cb, uint32_t op, uint32_t base, uint32_t end, uint32_t reg,
		     const uint32_t *values, unsigned n, unsigned index)
{
	if (!n || reg < base || reg % 4 || reg + 4 * n > end)
		return false;
	uint32_t *p = ariel_cmd_reserve(cb, 2 + n);
	if (!p)
		return false;
	p[0] = PM4_PKT3(op, n);                                 /* body = offset + n values */
	p[1] = ((reg - base) >> 2) | (index << 28);             /* [M-REG] */
	memcpy(p + 2, values, n * 4);
	return true;
}

bool ariel_cmd_set_context_regs(struct ariel_cmdbuf *cb, uint32_t reg, const uint32_t *values, unsigned n)
{
	return set_regs(cb, PM4_OP_SET_CONTEXT_REG, ARIEL_CONTEXT_REG_BASE, ARIEL_CONTEXT_REG_END, reg,
			values, n, 0);
}

bool ariel_cmd_set_uconfig_regs(struct ariel_cmdbuf *cb, uint32_t reg, const uint32_t *values, unsigned n)
{
	return set_regs(cb, PM4_OP_SET_UCONFIG_REG, ARIEL_UCONFIG_REG_BASE, ARIEL_UCONFIG_REG_END, reg,
			values, n, 0);
}

bool ariel_cmd_event(struct ariel_cmdbuf *cb, uint32_t event_type)
{
	uint32_t *p = ariel_cmd_reserve(cb, 2);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_EVENT_WRITE, 0);
	p[1] = event_type & 0x3Fu;                              /* EVENT_INDEX 0 (OTHER) [K-NVD] */
	return true;
}

static bool ctx1(struct ariel_cmdbuf *cb, uint32_t reg, uint32_t v)
{
	return ariel_cmd_set_context_regs(cb, reg, &v, 1);
}

/* A register write in a fixed table; consecutive addresses go into one packet. */
struct reg_val {
	uint32_t reg, value;
};

static bool emit_table(struct ariel_cmdbuf *cb, const struct reg_val *t, unsigned n)
{
	bool ok = true;
	for (unsigned i = 0; i < n;) {
		unsigned j = i + 1;
		while (j < n && t[j].reg == t[j - 1].reg + 4)
			j++;
		uint32_t v[32];
		unsigned k = j - i > 32 ? 32 : j - i;
		for (unsigned m = 0; m < k; m++)
			v[m] = t[i + m].value;
		uint32_t reg = t[i].reg;
		if (reg >= ARIEL_UCONFIG_REG_BASE)
			ok &= ariel_cmd_set_uconfig_regs(cb, reg, v, k);
		else if (reg >= ARIEL_CONTEXT_REG_BASE)
			ok &= ariel_cmd_set_context_regs(cb, reg, v, k);
		else
			ok &= ariel_cmd_set_sh_regs(cb, reg, v, k);
		i += k;
	}
	return ok;
}

/* ------------------------------------------------------------------ default state */

/* SH registers of the preamble [M-PRE] gfx10_init_graphics_preamble_state(). CU masks are all
 * ones (RADV's spi_cu_en default); only the VS and PS stages are used, so the HS / ES / LS /
 * compute registers RADV also writes there are left alone (compute writes its own). */
static const struct reg_val k_preamble_sh[] = {
	{ R_SPI_SHADER_PGM_RSRC3_PS, 0x003FFFFFu },     /* CU_EN 0xffff, WAVE_LIMIT 0x3f */
	{ R_SPI_SHADER_REQ_CTRL_PS, 0x00000007u },      /* SOFT_GROUPING_EN, NUMBER_OF_REQUESTS_PER_CU 3 */
	{ R_SPI_SHADER_USER_ACCUM_PS_0 + 0, 0 },
	{ R_SPI_SHADER_USER_ACCUM_PS_0 + 4, 0 },
	{ R_SPI_SHADER_USER_ACCUM_PS_0 + 8, 0 },
	{ R_SPI_SHADER_USER_ACCUM_PS_0 + 12, 0 },
	{ R_SPI_SHADER_PGM_RSRC4_VS, 0x0000FFFFu },     /* CU_EN (CUs 16-31) */
	{ R_SPI_SHADER_REQ_CTRL_VS, 0 },
	{ R_SPI_SHADER_USER_ACCUM_VS_0 + 0, 0 },
	{ R_SPI_SHADER_USER_ACCUM_VS_0 + 4, 0 },
	{ R_SPI_SHADER_USER_ACCUM_VS_0 + 8, 0 },
	{ R_SPI_SHADER_USER_ACCUM_VS_0 + 12, 0 },
	{ R_SPI_SHADER_PGM_RSRC4_PS, 0x0000FFFFu },     /* CU_EN (CUs 16-31) */
};

/* CONTEXT / UCONFIG registers of the preamble [M-PRE]: gfx10_init_graphics_preamble_state(),
 * then radv_emit_graphics(). Values are RADV's for gfx1013 (cache policies and the binner
 * count are computed below). */
static const struct reg_val k_preamble_ctx[] = {
	{ 0x28038u, 0x00000002u },      /* DB_DFSM_CONTROL: PUNCHOUT_MODE FORCE_OFF */
	{ 0x28080u, 0 },                /* TA_BC_BASE_ADDR: no border colors (no samplers yet) */
	{ 0x28084u, 0 },                /* TA_BC_BASE_ADDR_HI */
	{ 0x28A18u, 0x42800000u },      /* VGT_HOS_MAX_TESS_LEVEL 64.0 */
	{ 0x28AACu, 0x00000001u },      /* VGT_ESGS_RING_ITEMSIZE 1 */
	{ 0x28B50u, 0xD8181E0Cu },      /* VGT_TESS_DISTRIBUTION: ISOLINE 12, TRI 30, QUAD 24, DONUT 24, TRAP 6 */
	{ 0x28C50u, 0x00000200u },      /* PA_SC_NGG_MODE_CNTL: MAX_DEALLOCS_IN_WAVE 512 */
	{ 0x28C58u, 0x0000000Eu },      /* VGT_VERTEX_REUSE_BLOCK_CNTL 14 (legacy VS reuse) */
	{ 0x30924u, 0 },                /* GE_MIN_VTX_INDX */
	{ 0x30928u, 0 },                /* GE_INDX_OFFSET */
	{ 0x30964u, 0xFFFFFFFFu },      /* GE_MAX_VTX_INDX */
	{ 0x30968u, 0 },                /* VGT_INSTANCE_BASE_ID */
	{ 0x3097Cu, 0 },                /* GE_STEREO_CNTL */
	{ 0x30988u, 0 },                /* GE_USER_VGPR_EN */
	{ 0x30A00u, 0 },                /* PA_SU_LINE_STIPPLE_VALUE */
	{ 0x30A04u, 0 },                /* PA_SC_LINE_STIPPLE_STATE */
	/* radv_emit_graphics() */
	{ 0x28838u, 0 },                /* PA_CL_NGG_CNTL: no edge flags, VERTEX_REUSE_DEPTH 0 (GFX10) */
	{ 0x28A00u, 0x00080008u },      /* PA_SU_POINT_SIZE 1.0 (12.4) */
	{ 0x28A04u, 0xFFFF0000u },      /* PA_SU_POINT_MINMAX: 0 .. 4095.9375 */
	{ 0x28830u, 0x00000041u },      /* PA_SU_SMALL_PRIM_FILTER_CNTL: ENABLE, SC_1XMSAA_COMPATIBLE_DISABLE */
	{ 0x286D4u, 0x0000086Bu },      /* SPI_INTERP_CONTROL_0: FLAT_SHADE_ENA, PNT_SPRITE (S, T, 0, 1) */
	{ 0x28BE4u, 0x0000002Du },      /* PA_SU_VTX_CNTL: PIX_CENTER 1, ROUND_TO_EVEN, 16.8 fixed point */
	{ 0x28818u, 0x0000043Fu },      /* PA_CL_VTE_CNTL: X/Y/Z scale + offset enabled, VTX_W0_FMT */
	{ 0x28828u, 0x3F800000u },      /* PA_SU_LINE_STIPPLE_SCALE 1.0 */
};

/* The registers set for a PS5 title after CLEAR_STATE, in the system preamble only (the rule:
 * research/clean-room/agc-defaults.md section 7): k_initial_ctx, generated. INITIAL_CTX_MUTATION 1 (test
 * builds only, system/Makefile) leaves its last register out, and system/test_agc_submit.c must see it. */
#include "initial_ctx.h"
#ifndef INITIAL_CTX_MUTATION
#define INITIAL_CTX_MUTATION 0
#endif

/* Step 1 fixed-function state: what RADV writes for the triangle's pipeline and render pass
 * (radv_cmd_buffer.c, one function per group) that the SDK does not expose yet. */
static const struct reg_val k_fixed_state[] = {
	/* radv_emit_framebuffer_state(): DCC watermark; colors 1-7 off; no depth / stencil buffer */
	{ 0x28424u, 0x00000418u },      /* CB_DCC_CONTROL: OVERWRITE_COMBINER_WATERMARK 6, DISABLE_CONSTANT_ENCODE_REG */
	{ 0x28CACu, 0 },                /* CB_COLOR1_INFO .. CB_COLOR7_INFO: FORMAT INVALID */
	{ 0x28CE8u, 0 },
	{ 0x28D24u, 0 },
	{ 0x28D60u, 0 },
	{ 0x28D9Cu, 0 },
	{ 0x28DD8u, 0 },
	{ 0x28E14u, 0 },
	{ 0x28040u, 0 },                /* DB_Z_INFO: FORMAT INVALID */
	{ 0x28044u, 0 },                /* DB_STENCIL_INFO: FORMAT INVALID */
	{ 0x28000u, 0 },                /* DB_RENDER_CONTROL */
	{ 0x28010u, 0 },                /* DB_RENDER_OVERRIDE2 */
	{ 0x28004u, 0x00000001u },      /* DB_COUNT_CONTROL: ZPASS_INCREMENT_DISABLE (no occlusion query) */
	{ 0x2800Cu, 0 },                /* DB_RENDER_OVERRIDE (radv_emit_viewport_state: depth clamp on) */
	/* The PS5's register default (sdk/PROPOSAL-binner.md): BINNING_MODE 2 = DISABLE_BINNING_USE_NEW_SC
	 * (Mesa gfx10.json BinningMode), every other field 0; level 3, Kyty Graphics.cpp g_cx_reg_info1
	 * entry 57 (sceAgcGetRegisterDefaults2). RADV's radv_emit_binning_state() for one 32-bpp target
	 * on gfx1013 is 0x19FC01B0 (BINNING_ALLOWED, bins 256x256, DISABLE_START_OF_PRIM, FPOVS_PER_BATCH
	 * 63, OPTIMAL_BIN_SELECTION, FLUSH_ON_BINNING_TRANSITION): the opaque layer 84.4 us against 66.6
	 * with the PS5's value, the MAX layer 237.7 against 240.4 (20261106-235329-phase5-binner-1000). */
	{ R_PA_SC_BINNER_CNTL_0, 0x00000002u },
	/* radv_emit_vgt_*: legacy VS, no GS, no primitive id */
	{ 0x28A84u, 0 },                /* VGT_PRIMITIVEID_EN */
	{ 0x28A40u, 0 },                /* VGT_GS_MODE: off */
	{ 0x28B54u, 0x00010000u },      /* VGT_SHADER_STAGES_EN: VS_STAGE_REAL, MAX_PRIMGRP_IN_WAVE 2, wave64 */
	{ 0x2820Cu, 0x0000FFFFu },      /* PA_SC_CLIPRECT_RULE: all cliprects pass */
	/* rasterization: radv_emit_rasterization_samples / line / clip / culling state */
	{ 0x28A08u, 0x00000008u },      /* PA_SU_LINE_CNTL: WIDTH 1.0 */
	{ 0x28A0Cu, 0x40FF0000u },      /* PA_SC_LINE_STIPPLE: off (REPEAT_COUNT 255, AUTO_RESET 1) */
	{ 0x28BDCu, 0 },                /* PA_SC_LINE_CNTL */
	{ 0x28810u, 0x01080000u },      /* PA_CL_CLIP_CNTL: DX_CLIP_SPACE_DEF (z 0..1), DX_LINEAR_ATTR_CLIP_ENA */
	{ 0x28814u, 0x00000240u },      /* PA_SU_SC_MODE_CNTL: no culling, CCW front, triangles both faces */
	{ 0x28B78u, 0 },                /* PA_SU_POLY_OFFSET_DB_FMT_CNTL */
	{ 0x28B7Cu, 0 },                /* PA_SU_POLY_OFFSET_CLAMP, FRONT_SCALE / OFFSET, BACK_SCALE / OFFSET */
	{ 0x28B80u, 0 },
	{ 0x28B84u, 0 },
	{ 0x28B88u, 0 },
	{ 0x28B8Cu, 0 },
	/* radv_emit_depth_stencil_state(): no test, no write */
	{ 0x28800u, 0x00700770u },      /* DB_DEPTH_CONTROL: ZFUNC / STENCILFUNC / STENCILFUNC_BF ALWAYS, all off */
	/* radv_emit_color_blend / color_write: blending off, RGBA to MRT0 */
	{ 0x28780u, 0 },                /* CB_BLEND0_CONTROL .. CB_BLEND7_CONTROL */
	{ 0x28784u, 0 },
	{ 0x28788u, 0 },
	{ 0x2878Cu, 0 },
	{ 0x28790u, 0 },
	{ 0x28794u, 0 },
	{ 0x28798u, 0 },
	{ 0x2879Cu, 0 },
	/* SX_MRT0_BLEND_OPT .. SX_MRT7: 0 = OPT_COMB_NONE in both halves, NOT RADV's value. RADV writes
	 * 0x06000600 (OPT_COMB_BLEND_DISABLED) for a target without blending and its computed RB+ word
	 * for one with it. On this board the SX obeys the word although RB+ is not allowed: with
	 * 0x06000600 a CB_BLENDn_CONTROL that enables blending does not blend (run
	 * 20261105-150727-phase3-blendprobe). PS5 command buffers write CB_BLENDn_CONTROL only (Kyty,
	 * level 3), so the state they start from must not restrict the CB: 0, the kernel's clear-state
	 * value and what radeonsi leaves on this chip (si_state.c writes the register only with
	 * rbplus_allowed). sdk/PROPOSAL-blend.md, option A. */
	{ 0x28760u, 0 },
	{ 0x28764u, 0 },
	{ 0x28768u, 0 },
	{ 0x2876Cu, 0 },
	{ 0x28770u, 0 },
	{ 0x28774u, 0 },
	{ 0x28778u, 0 },
	{ 0x2877Cu, 0 },
	{ 0x28238u, 0x0000000Fu },      /* CB_TARGET_MASK: RGBA on MRT0 */
	{ 0x28808u, 0x00CC0010u },      /* CB_COLOR_CONTROL: MODE CB_NORMAL, ROP3 COPY */
	/* radv_emit_msaa_state(): 1 sample */
	{ 0x28C38u, 0xFFFFFFFFu },      /* PA_SC_AA_MASK_X0Y0_X1Y0 */
	{ 0x28C3Cu, 0xFFFFFFFFu },      /* PA_SC_AA_MASK_X0Y1_X1Y1 */
	{ 0x28BE0u, 0 },                /* PA_SC_AA_CONFIG */
	{ 0x28A48u, 0x00000022u },      /* PA_SC_MODE_CNTL_0: VPORT_SCISSOR_ENABLE, ALTERNATE_RBS_PER_TILE */
	{ 0x28B70u, 0x00018700u },      /* DB_ALPHA_TO_MASK: off, offsets 2/2/2/2 (RADV default) */
	{ 0x28804u, 0x00130000u },      /* DB_EQAA: HIGH_QUALITY_INTERSECTIONS, INCOHERENT_EQAA_READS, STATIC_ANCHOR */
	{ 0x28C4Cu, 0x00100000u },      /* PA_SC_CONSERVATIVE_RASTERIZATION_CNTL: off (NULL_SQUAD_AA_MASK_ENABLE) */
	{ 0x28BF8u, 0 },                /* PA_SC_AA_SAMPLE_LOCS_PIXEL_X0Y0_0 */
	{ 0x28C08u, 0 },                /* .._X1Y0_0 */
	{ 0x28C18u, 0 },                /* .._X0Y1_0 */
	{ 0x28C28u, 0 },                /* .._X1Y1_0 */
	{ 0x2882Cu, 0xC0000000u },      /* PA_SU_PRIM_FILTER_CNTL: XMAX/YMAX_RIGHT_EXCLUSION */
	{ 0x28BD4u, 0 },                /* PA_SC_CENTROID_PRIORITY_0 / _1 */
	{ 0x28BD8u, 0 },
	{ 0x28A4Cu, 0x760201BCu },      /* PA_SC_MODE_CNTL_1: walk / fence / out-of-order settings */
	{ 0x3096Cu, 0x00020080u },      /* GE_CNTL [M-DRAW] gfx10_emit_ge_cntl(): PRIM_GRP_SIZE 128, VERT_GRP_SIZE 256 */
};

/* [M-TESS] ac_emit_cp_tess_rings() (ac_cmdbuf_cp.c), GFX10: VGT_TF_RING_SIZE (SIZE bits 0-15, in
 * dwords), VGT_HS_OFFCHIP_PARAM and VGT_TF_MEMORY_BASE (256-byte units) in one SET_UCONFIG_REG,
 * then VGT_TF_MEMORY_BASE_HI (0x30984, BASE_HI bits 0-7 = va >> 40). */
static bool tess_rings_ok(const struct ariel_tess_rings *t)
{
	return t->tf_base && !(t->tf_base & 0xFFu) && t->tf_base >> 48 == 0 && t->tf_size &&
	       !(t->tf_size & 3u) && t->tf_size / 4 <= 0xFFFFu;
}

static bool emit_tess_rings(struct ariel_cmdbuf *cb, const struct ariel_tess_rings *t)
{
	uint32_t v[3] = { t->tf_size / 4, t->hs_offchip_param, (uint32_t)(t->tf_base >> 8) };
	uint32_t hi = (uint32_t)(t->tf_base >> 40) & 0xFFu;
	bool ok = ariel_cmd_set_uconfig_regs(cb, R_VGT_TF_RING_SIZE, v, 3);
	ok &= ariel_cmd_set_uconfig_regs(cb, R_VGT_TF_MEMORY_BASE_HI, &hi, 1);
	return ok;
}

/* The compute half of the system's preamble ([M-PRE] gfx10_init_compute_preamble_state(), GFX10
 * branch; addresses mesa gfx10.json): CP_COHER_START_DELAY 0x20, no compute border colors, the
 * CU masks (COMPUTE_STATIC_THREAD_MGMT_SE0..3 = SH0_CU_EN | SH1_CU_EN of spi_cu_en ~0 for each SE
 * the device has, 0 beyond), USER_ACCUM 0, DISPATCH_TUNNEL 0. COMPUTE_PGM_HI, which RADV sets to
 * its shaders' 32-bit window, is left to the title (it writes it with PGM_LO). Then the dispatch
 * registers a PS5 title does not write and a dispatch reads: COMPUTE_START_X/Y/Z 0 (the title's
 * initiator has no FORCE_START_AT_000), COMPUTE_RESOURCE_LIMITS 0 (no limit) and
 * COMPUTE_TMPRING_SIZE 0 (no scratch): what RADV writes for a dispatch with no base and no scratch,
 * and what Ariel's libSceAgc hands out as defaults (system/libs/agc_regdefs.c). SH registers are not reset by CLEAR_STATE: without
 * these the title's dispatch ran on what the ring's previous user left, and title A's first
 * buffer stopped at its CS_PARTIAL_FLUSH (20261108-072658-system). Only for the system's
 * preamble: SDK programs write their own in ariel_cmd_dispatch() (compute.h). Public as
 * ariel_cmd_compute_system_preamble() (compute.h), the first IB of a compute queue's submission. */
#define R_CP_COHER_START_DELAY          0x301ECu
#define R_TA_CS_BC_BASE_ADDR            0x30E00u        /* then _HI */
#define R_COMPUTE_START_X_PRE           0xB810u         /* then START_Y, START_Z */
#define R_COMPUTE_RESOURCE_LIMITS_PRE   0xB854u         /* then STATIC_THREAD_MGMT_SE0, SE1, TMPRING_SIZE, SE2, SE3 */
#define R_COMPUTE_USER_ACCUM_0          0xB890u         /* .. _3 */
#define R_COMPUTE_DISPATCH_TUNNEL       0xB9F4u
bool ariel_cmd_compute_system_preamble(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g)
{
	uint32_t se[4];
	for (unsigned i = 0; i < 4; i++)
		se[i] = i < g->num_se ? 0xFFFFFFFFu : 0;
	uint32_t delay = 0x20, bc[2] = { 0, 0 }, start[3] = { 0, 0, 0 }, accum[4] = { 0, 0, 0, 0 }, tunnel = 0;
	uint32_t lim[6] = { 0, se[0], se[1], 0, se[2], se[3] };
	bool ok = ariel_cmd_set_uconfig_regs(cb, R_CP_COHER_START_DELAY, &delay, 1);
	ok &= ariel_cmd_set_uconfig_regs(cb, R_TA_CS_BC_BASE_ADDR, bc, 2);
	ok &= ariel_cmd_set_sh_regs(cb, R_COMPUTE_START_X_PRE, start, 3);
	ok &= ariel_cmd_set_sh_regs(cb, R_COMPUTE_RESOURCE_LIMITS_PRE, lim, 6);
	ok &= ariel_cmd_set_sh_regs(cb, R_COMPUTE_USER_ACCUM_0, accum, 4);
	ok &= ariel_cmd_set_sh_regs(cb, R_COMPUTE_DISPATCH_TUNNEL, &tunnel, 1);
	return ok;
}

/* The preamble with, for ariel_cmd_gfx_default_state(), the SDK's fixed-function state in the
 * place it has always had (before the events), so SDK programs record the same words as before
 * the split (tests/graphics/draw_ib_test, the RADV comparisons). */
static bool emit_preamble(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g,
			  const struct ariel_tess_rings *tf, bool fixed)
{
	if (tf && !tess_rings_ok(tf))
		return false;
	uint32_t *p = ariel_cmd_reserve(cb, 5);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_CONTEXT_CONTROL, 1);             /* [M-CC] [K-CS] */
	p[1] = CONTEXT_CONTROL_UPDATE;
	p[2] = CONTEXT_CONTROL_UPDATE;
	p[3] = PM4_PKT3(PM4_OP_CLEAR_STATE, 0);
	p[4] = 0;

	bool ok = emit_table(cb, k_preamble_sh, sizeof k_preamble_sh / sizeof k_preamble_sh[0]);
	if (!fixed)
		ok &= ariel_cmd_compute_system_preamble(cb, g);

	/* [M-PRE]: Z/S, HTILE, CMASK, DCC streamed and reads not allocated in L2, except CMASK/DCC
	 * on chips with at most 4 RBs (cached); color always streamed (cache_cb_gl2 is false). */
	bool small = g->num_rb <= 4;
	uint32_t meta_wr = small ? CACHE_LRU_WR : CACHE_STREAM, meta_rd = small ? CACHE_LRU_RD : CACHE_NOA;
	uint32_t db = CACHE_STREAM << 0 | CACHE_STREAM << 2 | CACHE_STREAM << 4 | CACHE_STREAM << 6 |
		      CACHE_NOA << 16 | CACHE_NOA << 18 | CACHE_NOA << 20;
	uint32_t cbc = meta_wr << 0 | CACHE_STREAM << 2 | meta_wr << 4 | CACHE_STREAM << 6 |
		       meta_rd << 16 | CACHE_NOA << 18 | meta_rd << 20 | CACHE_NOA << 22;
	ok &= ctx1(cb, R_DB_RMI_L2_CACHE_CONTROL, db);
	ok &= ctx1(cb, R_CB_RMI_GL2_CACHE_CONTROL, cbc);
	/* [M-PRE] PA_SC_BINNER_CNTL_1: MAX_ALLOC_COUNT = pbb_max_alloc_count - 1 on GFX10
	 * (pbb_max_alloc_count = pc_lines / 3 [M-INFO]), MAX_PRIM_PER_BATCH 1023 */
	ok &= ctx1(cb, R_PA_SC_BINNER_CNTL_1,
		   BINNER1_MAX_ALLOC_COUNT(g->pc_lines / 3 - 1) | BINNER1_MAX_PRIM_PER_BATCH(1023));
	ok &= emit_table(cb, k_preamble_ctx, sizeof k_preamble_ctx / sizeof k_preamble_ctx[0]);
	if (!fixed)     /* the title's initial context: the system preamble only (draw.h) */
		ok &= emit_table(cb, k_initial_ctx, sizeof k_initial_ctx / sizeof k_initial_ctx[0] - INITIAL_CTX_MUTATION);
	if (tf)
		ok &= emit_tess_rings(cb, tf);
	if (fixed)
		ok &= emit_table(cb, k_fixed_state, sizeof k_fixed_state / sizeof k_fixed_state[0]);

	/* [M-DRAW]: SQ_NON_EVENT before GE_MULTI_PRIM_IB_RESET_EN (restart off), then VGT_FLUSH:
	 * the previous user of the ring (the desktop) may have drawn with NGG. */
	ok &= ariel_cmd_event(cb, ARIEL_EVENT_SQ_NON_EVENT);
	uint32_t zero = 0;
	ok &= ariel_cmd_set_uconfig_regs(cb, R_GE_MULTI_PRIM_IB_RESET_EN, &zero, 1);
	ok &= ariel_cmd_event(cb, ARIEL_EVENT_VGT_FLUSH);
	cb->prim_hw_stage = -1;         /* CLEAR_STATE: the primitive state is gone */
	return ok;
}

bool ariel_cmd_gfx_system_preamble(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g,
				   const struct ariel_tess_rings *tf)
{
	return emit_preamble(cb, g, tf, false);
}

bool ariel_cmd_gfx_default_state(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g)
{
	return emit_preamble(cb, g, NULL, true);
}

/* ------------------------------------------------------------------ shaders */

int ariel_vs_init(struct ariel_vs *vs, const struct ariel_gfx_device *g,
		  const struct ariel_gfx_shader_desc *d, uint64_t va, char *err, size_t errsz)
{
	memset(vs, 0, sizeof *vs);
	char why[200];
	if (d->stage != ARIEL_GFX_STAGE_VS)
		return fail(err, errsz, "not a vertex shader (stage %u)", d->stage);
	if (ariel_gfx_desc_check(d, why, sizeof why))
		return fail(err, errsz, "%s", why);
	if (va % 256)
		return fail(err, errsz, "code address 0x%llx not 256-byte aligned", (unsigned long long)va);
	uint32_t rsrc[2];
	if (ariel_gfx_rsrc(d, rsrc))
		return fail(err, errsz, "RSRC1/2 out of range");
	vs->va = va;
	vs->code_bytes = d->code_bytes;
	vs->rsrc1 = rsrc[0];
	vs->rsrc2 = rsrc[1];
	vs->user_sgprs = d->user_sgprs;
	vs->abi = d->abi;
	vs->vi = d->vi;
	vs->vertex_offset_sgpr = -1;
	vs->start_instance_sgpr = -1;
	vs->ngg_lds_layout_sgpr = -1;
	for (unsigned i = 0; i < d->abi.num_user; i++) {
		if (d->abi.user[i].kind == ARIEL_CS_USER_VERTEX_OFFSET)
			vs->vertex_offset_sgpr = d->abi.user[i].sgpr;
		if (d->abi.user[i].kind == ARIEL_CS_USER_START_INSTANCE)
			vs->start_instance_sgpr = d->abi.user[i].sgpr;
		if (d->abi.user[i].kind == ARIEL_CS_USER_NGG_LDS_LAYOUT)
			vs->ngg_lds_layout_sgpr = d->abi.user[i].sgpr;
	}
	vs->hw_stage = d->hw_stage;
	vs->user_data_reg = d->hw_stage == ARIEL_VS_HW_NGG ? R_SPI_SHADER_USER_DATA_GS_0 : R_SPI_SHADER_USER_DATA_VS_0;
	/* [M-HWVS] ac_compute_late_alloc(ngg false, no culling, no scratch) on GFX10: limit
	 * min_good_cu_per_sa * 4 and CUs 2-3 masked (hw deadlock), none if <= 2 CUs per SA */
	unsigned late = 0, cu_mask = 0xFFFFu;
	if (g->min_good_cu_per_sa > 2) {
		late = g->min_good_cu_per_sa * 4;
		cu_mask &= ~(3u << 2);
	}
	vs->rsrc3 = RSRC3_VS_CU_EN(cu_mask) | RSRC3_WAVE_LIMIT(0x3F);
	vs->late_alloc = late & 0x3Fu;
	unsigned oversub = late ? g->pc_lines / 4 : 0;
	vs->ge_pc_alloc = oversub ? GE_PC_ALLOC_OVERSUB_EN | GE_PC_ALLOC_NUM_PC_LINES(oversub - 1) : 0;
	/* [M-HWVS]: VS_EXPORT_COUNT = max(params, 1) - 1, NO_PC_EXPORT = (params == 0) on GFX10;
	 * POS0 4COMP; no point size / clip distances: PA_CL_VS_OUT_CNTL 0 */
	unsigned nparams = d->param_exports ? d->param_exports : 1;
	vs->spi_vs_out_config = VS_OUT_CONFIG_EXPORT_COUNT(nparams - 1) |
				(d->param_exports ? 0 : VS_OUT_CONFIG_NO_PC_EXPORT);
	vs->spi_shader_pos_format = POS_FORMAT_4COMP;
	vs->param_mask = d->param_mask;
	vs->pa_cl_vs_out_cntl = 0;
	if (d->hw_stage == ARIEL_VS_HW_NGG) {
		/* [M-NGG] radv_precompute_registers_hw_ngg(): ac_compute_late_alloc(ngg true, no culling,
		 * no scratch) on GFX10 is the limit above capped at 64 ("Limit LATE_ALLOC_GS to prevent a
		 * hang (hw bug) on gfx10"), every CU enabled in RSRC4_GS and CUs 2-3 masked in RSRC3_GS; the
		 * same parameter-cache oversubscription. These two registers are the device's, filled here
		 * (sdk/PROPOSAL-ngg-late-alloc.md 1A): the blob carries 0 in their words (ngg_check(), 2A),
		 * so a blob loads on any CU count. The 64 cap cannot be reached on the BC-250 (40 CUs: at
		 * most 10 per SA, 40 waves); it stays as Mesa's. */
		unsigned late_gs = late > 64 ? 64 : late;
		memcpy(vs->ngg, d->ngg, sizeof vs->ngg);
		vs->ngg[ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS] = RSRC4_GS_CU_EN(0xFFFFu) | RSRC4_GS_LATE_ALLOC(late_gs);
		vs->ngg[ARIEL_NGG_GE_PC_ALLOC] = vs->ge_pc_alloc;
		vs->late_alloc = 0;     /* SPI_SHADER_LATE_ALLOC_VS is the legacy VS's register */
	}
	return 0;
}

/* ac_shader_util.c ac_get_cb_shader_mask(): components written per SPI_SHADER_COL_FORMAT value
 * (ZERO, 32_R, 32_GR, 32_AR, FP16_ABGR, UNORM16, SNORM16, UINT16, SINT16, 32_ABGR). */
static uint32_t cb_shader_mask(uint32_t col_format)
{
	static const uint8_t comp[10] = { 0x0, 0x1, 0x3, 0x9, 0xF, 0xF, 0xF, 0xF, 0xF, 0xF };
	uint32_t m = 0;
	for (unsigned i = 0; i < 8; i++)
		m |= (uint32_t)comp[(col_format >> (4 * i)) & 0xF] << (4 * i);
	return m;
}

int ariel_ps_init(struct ariel_ps *ps, const struct ariel_gfx_shader_desc *d, uint64_t va,
		  char *err, size_t errsz)
{
	memset(ps, 0, sizeof *ps);
	char why[200];
	if (d->stage != ARIEL_GFX_STAGE_PS)
		return fail(err, errsz, "not a pixel shader (stage %u)", d->stage);
	if (ariel_gfx_desc_check(d, why, sizeof why))
		return fail(err, errsz, "%s", why);
	if (va % 256)
		return fail(err, errsz, "code address 0x%llx not 256-byte aligned", (unsigned long long)va);
	if (d->col_format & ~0xFu)
		return fail(err, errsz, "SPI_SHADER_COL_FORMAT 0x%08x writes MRT1-7 (one target in step 1)",
			    d->col_format);
	uint32_t rsrc[2];
	if (ariel_gfx_rsrc(d, rsrc))
		return fail(err, errsz, "RSRC1/2 out of range");
	ps->va = va;
	ps->code_bytes = d->code_bytes;
	ps->rsrc1 = rsrc[0];
	ps->rsrc2 = rsrc[1];
	ps->user_sgprs = d->user_sgprs;
	ps->abi = d->abi;
	ps->spi_ps_input_ena = d->spi_ps_input_ena;
	ps->spi_ps_input_addr = d->spi_ps_input_addr;
	ps->spi_ps_in_control = d->num_interp & 0x3Fu;         /* NUM_INTERP; wave64, no PARAM_GEN */
	ps->spi_baryc_cntl = 0;                                 /* no FRONT_FACE_ALL_BITS / POS_FLOAT_LOCATION */
	ps->spi_shader_z_format = d->z_format;
	ps->spi_shader_col_format = d->col_format;
	ps->cb_shader_mask = cb_shader_mask(d->col_format);
	ps->input_mask = d->input_mask;
	ps->flat_mask = d->flat_mask;
	/* [M-HWFS] radv_precompute_registers_hw_fs() for a PS without Z / stencil / mask export,
	 * discard or memory writes (shaderc refuses those): Z_ORDER EARLY_Z_THEN_LATE_Z,
	 * CONSERVATIVE_Z_EXPORT ANY, DUAL_QUAD_DISABLE (has_rbplus && !rbplus_allowed on GFX10) */
	ps->db_shader_control = (1u << 4) | (1u << 15);
	ps->pa_sc_shader_control = 0;
	return 0;
}

/* Code copy with s_code_end prefetch padding, as ariel_cs_load() (compute.h [M-BIN]). */
static int load_code(struct ariel_heap *heap, const uint32_t *code, uint32_t bytes, uint64_t *va)
{
	uint64_t total = ALIGN_UP((uint64_t)bytes + ARIEL_CS_PREFETCH_PAD, 64);
	struct ariel_alloc mem;
	if (!ariel_heap_alloc(heap, total, 256, &mem))
		return -1;
	uint32_t *dst = mem.cpu;
	memcpy(dst, code, bytes);
	for (uint64_t i = bytes / 4; i < total / 4; i++)
		dst[i] = ARIEL_S_CODE_END;
	__builtin_ia32_sfence();                /* write-combined heap: drain before any submit */
	*va = mem.va;
	return 0;
}

static int parse_gfx(struct ariel_shader_blob *b, const struct ariel_device *dev, const void *blob,
		     size_t size, uint32_t stage, char *err, size_t errsz)
{
	if (ariel_shader_blob_parse(blob, size, b, err, errsz))
		return -1;
	if (b->hdr->stage != stage || b->gfx.stage != stage)
		return fail(err, errsz, "'%s' is not a %s blob", b->name, stage == ARIEL_GFX_STAGE_VS ? "VS" : "PS");
	if (b->hdr->gfx_major != dev->gfx_ip.hw_ip_version_major)
		return fail(err, errsz, "blob is for GFX %u.%u.%u, device is GFX %u.x", b->hdr->gfx_major,
			    b->hdr->gfx_minor, b->hdr->gfx_stepping, dev->gfx_ip.hw_ip_version_major);
	return ariel_blob_check_device(b, dev, err, errsz);
}

int ariel_vs_load_blob(struct ariel_vs *vs, const struct ariel_device *dev, struct ariel_heap *heap,
		       const void *blob, size_t size, char *err, size_t errsz)
{
	struct ariel_shader_blob b;
	struct ariel_gfx_device g;
	if (parse_gfx(&b, dev, blob, size, ARIEL_GFX_STAGE_VS, err, errsz))
		return -1;
	if (ariel_gfx_device_init(&g, dev))
		return fail(err, errsz, "device refused (not GFX10, or its CU bitmap: the reason is on stderr)");
	if (ariel_vs_init(vs, &g, &b.gfx, 0, err, errsz))      /* checks before touching the heap */
		return -1;
	uint64_t va;
	if (load_code(heap, b.gfx.code, b.gfx.code_bytes, &va))
		return fail(err, errsz, "heap '%s' full", heap->name);
	vs->va = va;
	return 0;
}

int ariel_ps_load_blob(struct ariel_ps *ps, const struct ariel_device *dev, struct ariel_heap *heap,
		       const void *blob, size_t size, char *err, size_t errsz)
{
	struct ariel_shader_blob b;
	if (parse_gfx(&b, dev, blob, size, ARIEL_GFX_STAGE_PS, err, errsz))
		return -1;
	if (ariel_ps_init(ps, &b.gfx, 0, err, errsz))
		return -1;
	uint64_t va;
	if (load_code(heap, b.gfx.code, b.gfx.code_bytes, &va))
		return fail(err, errsz, "heap '%s' full", heap->name);
	ps->va = va;
	return 0;
}

/* [M-NGG] radv_cmd_buffer.c radv_emit_hw_ngg(): the code address in the ES slot, RSRC1 / RSRC2 and
 * the user data in the GS registers, the per-shader context / uconfig registers from the blob, RSRC3 /
 * RSRC4_GS, and the NGG_LDS_LAYOUT user SGPR = 0 (the ESGS ring size; a VS has no GS output in LDS).
 * VGT_SHADER_STAGES_EN is RADV's radv_emit_vgt_shader_config(). */
static bool set_vs_ngg(struct ariel_cmdbuf *cb, const struct ariel_vs *vs)
{
	uint32_t pgm[2] = { (uint32_t)(vs->va >> 8), (uint32_t)(vs->va >> 40) & 0xFFu };
	uint32_t rsrc[2] = { vs->rsrc1, vs->rsrc2 };
	if (vs->ngg_lds_layout_sgpr < 0)
		return false;
	bool ok = ariel_cmd_set_sh_regs(cb, R_SPI_SHADER_PGM_LO_ES, pgm, 2);
	ok &= ariel_cmd_set_sh_regs(cb, R_SPI_SHADER_PGM_RSRC1_GS, rsrc, 2);
	ok &= ctx1(cb, R_SPI_VS_OUT_CONFIG, vs->spi_vs_out_config);
	ok &= ctx1(cb, R_SPI_SHADER_IDX_FORMAT, vs->ngg[ARIEL_NGG_SPI_SHADER_IDX_FORMAT]);
	ok &= ctx1(cb, R_SPI_SHADER_POS_FORMAT, vs->spi_shader_pos_format);
	ok &= ctx1(cb, R_PA_CL_VS_OUT_CNTL, vs->pa_cl_vs_out_cntl);
	ok &= ctx1(cb, R_VGT_PRIMITIVEID_EN, vs->ngg[ARIEL_NGG_VGT_PRIMITIVEID_EN]);
	ok &= ctx1(cb, R_GE_MAX_OUTPUT_PER_SUBGROUP, vs->ngg[ARIEL_NGG_GE_MAX_OUTPUT_PER_SUBGROUP]);
	ok &= ctx1(cb, R_GE_NGG_SUBGRP_CNTL, vs->ngg[ARIEL_NGG_GE_NGG_SUBGRP_CNTL]);
	ok &= ctx1(cb, R_VGT_GS_INSTANCE_CNT, vs->ngg[ARIEL_NGG_VGT_GS_INSTANCE_CNT]);
	ok &= ctx1(cb, R_VGT_GS_ONCHIP_CNTL, vs->ngg[ARIEL_NGG_VGT_GS_ONCHIP_CNTL]);
	/* VGT_SHADER_STAGES_EN and GE_CNTL: the primitive state (ariel_cmd_set_prim_state()) */
	ok &= ariel_cmd_set_sh_regs(cb, R_SPI_SHADER_PGM_RSRC3_GS, &vs->rsrc3, 1);
	ok &= ariel_cmd_set_sh_regs(cb, R_SPI_SHADER_PGM_RSRC4_GS, &vs->ngg[ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS], 1);
	ok &= ariel_cmd_set_uconfig_regs(cb, R_GE_PC_ALLOC, &vs->ge_pc_alloc, 1);
	uint32_t zero = 0;
	ok &= ariel_cmd_set_sh_regs(cb, vs->user_data_reg + 4u * (unsigned)vs->ngg_lds_layout_sgpr, &zero, 1);
	return ok;
}

bool ariel_cmd_set_vs(struct ariel_cmdbuf *cb, const struct ariel_vs *vs)
{
	cb->vs_hw_stage = (int8_t)vs->hw_stage;
	if (vs->hw_stage == ARIEL_VS_HW_NGG)
		return set_vs_ngg(cb, vs);
	/* [M-HWVS] radv_emit_hw_vs(): PGM_LO = va >> 8, PGM_HI.MEM_BASE = va >> 40, RSRC1, RSRC2 */
	uint32_t pgm[4] = { (uint32_t)(vs->va >> 8), (uint32_t)(vs->va >> 40) & 0xFFu, vs->rsrc1, vs->rsrc2 };
	bool ok = ariel_cmd_set_sh_regs(cb, R_SPI_SHADER_PGM_LO_VS, pgm, 4);
	ok &= ctx1(cb, R_SPI_VS_OUT_CONFIG, vs->spi_vs_out_config);
	ok &= ctx1(cb, R_SPI_SHADER_POS_FORMAT, vs->spi_shader_pos_format);
	ok &= ctx1(cb, R_PA_CL_VS_OUT_CNTL, vs->pa_cl_vs_out_cntl);
	uint32_t r3[2] = { vs->rsrc3, vs->late_alloc };
	ok &= ariel_cmd_set_sh_regs(cb, R_SPI_SHADER_PGM_RSRC3_VS, r3, 2);
	ok &= ariel_cmd_set_uconfig_regs(cb, R_GE_PC_ALLOC, &vs->ge_pc_alloc, 1);
	return ok;
}

bool ariel_cmd_set_ps(struct ariel_cmdbuf *cb, const struct ariel_ps *ps)
{
	/* [M-HWFS] radv_emit_fragment_shader() + _state(); the input table (radv_emit_ps_inputs())
	 * is ariel_cmd_set_ps_inputs(), built per (VS, PS) pair [M-PSIN] */
	uint32_t pgm[4] = { (uint32_t)(ps->va >> 8), (uint32_t)(ps->va >> 40) & 0xFFu, ps->rsrc1, ps->rsrc2 };
	bool ok = ariel_cmd_set_sh_regs(cb, R_SPI_SHADER_PGM_LO_PS, pgm, 4);
	ok &= ctx1(cb, R_SPI_PS_INPUT_ENA, ps->spi_ps_input_ena);
	ok &= ctx1(cb, R_SPI_PS_INPUT_ADDR, ps->spi_ps_input_addr);
	ok &= ctx1(cb, R_SPI_PS_IN_CONTROL, ps->spi_ps_in_control);
	ok &= ctx1(cb, R_SPI_BARYC_CNTL, ps->spi_baryc_cntl);
	uint32_t fmt[2] = { ps->spi_shader_z_format, ps->spi_shader_col_format };
	ok &= ariel_cmd_set_context_regs(cb, R_SPI_SHADER_Z_FORMAT, fmt, 2);
	ok &= ctx1(cb, R_CB_SHADER_MASK, ps->cb_shader_mask);
	ok &= ctx1(cb, R_DB_SHADER_CONTROL, ps->db_shader_control);
	ok &= ctx1(cb, R_PA_SC_SHADER_CONTROL, ps->pa_sc_shader_control);
	return ok;
}

void ariel_ps_inputs_init(struct ariel_ps_inputs *t, const struct ariel_vs *vs, const struct ariel_ps *ps)
{
	/* [M-PSIN] */
	memset(t, 0, sizeof *t);
	uint32_t m = ps->input_mask;
	while (m) {
		unsigned l = (unsigned)__builtin_ctz(m);
		m &= m - 1;
		uint32_t bit = 1u << l, w;
		if (vs->param_mask & bit) {
			w = PS_INPUT_CNTL_OFFSET(__builtin_popcount(vs->param_mask & (bit - 1)));
			if (ps->flat_mask & bit)
				w |= PS_INPUT_CNTL_FLAT_SHADE;
		} else {
			w = PS_INPUT_CNTL_OFFSET(PS_INPUT_CNTL_USE_DEFAULT) | PS_INPUT_CNTL_DEFAULT_VAL(0);
			t->defaulted |= bit;
		}
		t->cntl[t->n++] = w;
	}
}

bool ariel_cmd_set_ps_inputs(struct ariel_cmdbuf *cb, const struct ariel_ps_inputs *t)
{
	if (t->n > 32)
		return false;
	if (!t->n)
		return true;
	return ariel_cmd_set_context_regs(cb, R_SPI_PS_INPUT_CNTL_0, t->cntl, t->n);
}

static bool set_args(struct ariel_cmdbuf *cb, uint32_t reg0, const struct ariel_cs_abi *abi,
		     unsigned user_sgprs, const void *args, size_t n)
{
	if (!user_sgprs)
		return n == 0;
	if (!abi->num_user || n != abi->arg_bytes)
		return false;
	uint32_t user[ARIEL_CS_MAX_USER_SGPRS];
	int k = ariel_cs_abi_user(abi, args, n, 0, user);       /* graphics: no KERNARG_PTR / PSB (gfx.h) */
	if (k < 0 || (unsigned)k != user_sgprs)
		return false;
	/* One SET_SH_REG per run of SGPRs from the block: a VERTEX_OFFSET SGPR is not from the block
	 * (ariel_cmd_set_vertex_offset() writes it), nor is START_INSTANCE (ariel_cmd_set_start_instance())
	 * or NGG_LDS_LAYOUT (ariel_cmd_set_vs() writes it), so they are left as they were set. */
	unsigned start = 0;
	for (unsigned i = 0; i < abi->num_user; i++) {
		const struct ariel_cs_user *u = &abi->user[i];
		if (u->kind != ARIEL_CS_USER_VERTEX_OFFSET && u->kind != ARIEL_CS_USER_NGG_LDS_LAYOUT &&
		    u->kind != ARIEL_CS_USER_START_INSTANCE)
			continue;
		if (u->sgpr > start && !ariel_cmd_set_sh_regs(cb, reg0 + 4 * start, user + start, u->sgpr - start))
			return false;
		start = u->sgpr + 1u;
	}
	if ((unsigned)k > start)
		return ariel_cmd_set_sh_regs(cb, reg0 + 4 * start, user + start, (unsigned)k - start);
	return true;
}

bool ariel_cmd_set_vs_args(struct ariel_cmdbuf *cb, const struct ariel_vs *vs, const void *args, size_t n)
{
	return set_args(cb, vs->user_data_reg, &vs->abi, vs->user_sgprs, args, n);
}

bool ariel_cmd_set_ps_args(struct ariel_cmdbuf *cb, const struct ariel_ps *ps, const void *args, size_t n)
{
	return set_args(cb, R_SPI_SHADER_USER_DATA_PS_0, &ps->abi, ps->user_sgprs, args, n);
}

bool ariel_cmd_set_vertex_offset(struct ariel_cmdbuf *cb, const struct ariel_vs *vs, uint32_t base_vertex)
{
	/* RADV writes its base-vertex user SGPR before each draw (radv_emit_userdata_vertex()); a VS
	 * without one (it reads neither gl_VertexIndex nor attributes) takes no offset: refused */
	if (vs->vertex_offset_sgpr < 0)
		return false;
	return ariel_cmd_set_sh_regs(cb, vs->user_data_reg + 4u * (unsigned)vs->vertex_offset_sgpr, &base_vertex, 1);
}

bool ariel_cmd_set_start_instance(struct ariel_cmdbuf *cb, const struct ariel_vs *vs, uint32_t start_instance)
{
	/* RADV writes it next to the base vertex before a draw ([M-INST] radv_emit_userdata_vertex_internal()),
	 * one SET_SH_REG of both (tests/perf/radv_ref/inst_attr_n4_f7_ibs.txt); here its own write, the
	 * same register value. A VS without the SGPR (no instancing inputs) takes none: refused. */
	if (vs->start_instance_sgpr < 0)
		return false;
	return ariel_cmd_set_sh_regs(cb, vs->user_data_reg + 4u * (unsigned)vs->start_instance_sgpr, &start_instance, 1);
}

bool ariel_cmd_set_num_instances(struct ariel_cmdbuf *cb, uint32_t count)
{
	if (!count)
		return false;
	uint32_t *p = ariel_cmd_reserve(cb, 2);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_NUM_INSTANCES, 0);
	p[1] = count;
	cb->num_instances_set = true;
	return true;
}

/* ------------------------------------------------------------------ color target */

int ariel_color_target_init(struct ariel_color_target *rt, const struct ariel_color_target_desc *d,
			    char *err, size_t errsz)
{
	memset(rt, 0, sizeof *rt);
	if (d->format != ARIEL_COLOR_R8G8B8A8_UNORM && d->format != ARIEL_COLOR_B8G8R8A8_UNORM)
		return fail(err, errsz, "format %u (only R8G8B8A8_UNORM / B8G8R8A8_UNORM in step 1)", d->format);
	if (!d->width || !d->height || d->width > ARIEL_CB_MAX_DIM || d->height > ARIEL_CB_MAX_DIM)
		return fail(err, errsz, "size %ux%u (1..%u)", d->width, d->height, ARIEL_CB_MAX_DIM);
	if (!ariel_va_canonical(d->va))
		return fail(err, errsz, "address 0x%llx is not a canonical 48-bit GPU address", (unsigned long long)d->va);
	if (!d->va || d->va % ARIEL_CB_BASE_ALIGN)
		return fail(err, errsz, "address 0x%llx not %u-byte aligned", (unsigned long long)d->va,
			    ARIEL_CB_BASE_ALIGN);
	const unsigned bpp = 4;
	rt->width = d->width;
	rt->height = d->height;
	rt->pitch_bytes = (uint32_t)ALIGN_UP(d->width, 256 / bpp) * bpp;      /* [M-LIN] */
	rt->size_bytes = (uint64_t)rt->pitch_bytes * d->height;
	/* the low 48 bits of the canonical address, as RADV ([M-CB] ac_set_mutable_cb_surface_fields():
	 * cb_color_base = va >> 8, 64-bit; radv_gfx6_emit_fb_color_state(): CB_COLOR0_BASE its low 32
	 * bits, the _BASE_EXT registers S_028E40_BASE_256B(cb_color_base >> 32), an 8-bit field) */
	const uint64_t va48 = d->va & ARIEL_VA_MASK;
	uint32_t base = (uint32_t)(va48 >> 8), ext = (uint32_t)(va48 >> 40);
	/* [M-CB] ac_init_cb_surface() for R8G8B8A8_UNORM: FORMAT COLOR_8_8_8_8 (0xA), NUMBER_UNORM,
	 * SWAP_STD, BLEND_CLAMP (UNORM), SIMPLE_FLOAT; no CMASK / FMASK / DCC: their addresses
	 * are the color base (ac_set_mutable_cb_surface_fields), slices 0 */
	rt->cb[0] = base;               /* CB_COLOR0_BASE */
	rt->cb[1] = 0;                  /* CB_COLOR0_PITCH: unused on GFX10 */
	rt->cb[2] = 0;                  /* CB_COLOR0_SLICE: unused on GFX10 */
	rt->cb[3] = 0;                  /* CB_COLOR0_VIEW: slice 0, mip 0 */
	rt->cb[4] = (0xAu << 2) | (1u << 15) | (1u << 17);      /* CB_COLOR0_INFO = 0x00028028 */
	/* [M-FMT] B8G8R8A8: the same 8_8_8_8 format with the components swapped (= 0x00028828) */
	rt->cb[4] |= CB_INFO_COMP_SWAP(d->format == ARIEL_COLOR_B8G8R8A8_UNORM ? SWAP_ALT : SWAP_STD);
	rt->cb[5] = 0;                  /* CB_COLOR0_ATTRIB: 1 sample, 1 fragment */
	rt->cb[6] = 0x00100038u;        /* CB_COLOR0_DCC_CONTROL: RADV's value; inert, DCC_ENABLE is 0 */
	rt->cb[7] = base;               /* CB_COLOR0_CMASK */
	rt->cb[8] = 0;                  /* CB_COLOR0_CMASK_SLICE */
	rt->cb[9] = base;               /* CB_COLOR0_FMASK */
	rt->cb[10] = 0;                 /* CB_COLOR0_FMASK_SLICE */
	rt->dcc_base = 0;
	rt->base_ext = ext;
	rt->cmask_base_ext = ext;
	rt->fmask_base_ext = ext;
	rt->dcc_base_ext = 0;
	/* [M-CB] ac_init_gfx10_cb_surface(): MIP0 size - 1, one level; COLOR_SW_MODE 0 = linear,
	 * RESOURCE_TYPE 2D, CMASK_PIPE_ALIGNED, RESOURCE_LEVEL 1 (GFX10) */
	rt->attrib2 = ATTRIB2_MIP0_WIDTH(d->width - 1) | ATTRIB2_MIP0_HEIGHT(d->height - 1);
	rt->attrib3 = ATTRIB3_RESOURCE_TYPE(1) | ATTRIB3_CMASK_PIPE_ALIGNED | ATTRIB3_RESOURCE_LEVEL(1);
	return 0;
}

bool ariel_cmd_set_color_target(struct ariel_cmdbuf *cb, unsigned slot, const struct ariel_color_target *rt)
{
	if (slot >= ARIEL_CB_MAX_SLOTS)
		return false;
	bool ok = ariel_cmd_set_context_regs(cb, R_CB_COLOR0_BASE, rt->cb, 11);
	ok &= ctx1(cb, R_CB_COLOR0_DCC_BASE, rt->dcc_base);
	ok &= ctx1(cb, R_CB_COLOR0_BASE_EXT, rt->base_ext);
	ok &= ctx1(cb, R_CB_COLOR0_CMASK_BASE_EXT, rt->cmask_base_ext);
	ok &= ctx1(cb, R_CB_COLOR0_FMASK_BASE_EXT, rt->fmask_base_ext);
	ok &= ctx1(cb, R_CB_COLOR0_DCC_BASE_EXT, rt->dcc_base_ext);
	ok &= ctx1(cb, R_CB_COLOR0_ATTRIB2, rt->attrib2);
	ok &= ctx1(cb, R_CB_COLOR0_ATTRIB3, rt->attrib3);
	/* [M-CB] render area = the whole target: window scissor (0,0)-(w,h), screen scissor (w,h) */
	uint32_t win[2] = { SCISSOR_X(0) | SCISSOR_Y(0), SCISSOR_X(rt->width) | SCISSOR_Y(rt->height) };
	ok &= ariel_cmd_set_context_regs(cb, R_PA_SC_WINDOW_SCISSOR_TL, win, 2);
	ok &= ctx1(cb, R_PA_SC_SCREEN_SCISSOR_BR, SCREEN_SCISSOR_X(rt->width) | SCREEN_SCISSOR_Y(rt->height));
	return ok;
}

/* ------------------------------------------------------------------ depth target */

/* [A-Z] 64 KiB Z blocks: 2^15 elements at 2 B (256x128), 2^14 at 4 B (128x128). */
static int depth_block(uint32_t format, uint32_t *bpp, uint32_t *bw, uint32_t *bh)
{
	if (format == ARIEL_DEPTH_D32_FLOAT) {
		*bpp = 4, *bw = 128, *bh = 128;
		return 0;
	}
	if (format == ARIEL_DEPTH_D16_UNORM) {
		*bpp = 2, *bw = 256, *bh = 128;
		return 0;
	}
	return -1;
}

int ariel_depth_target_layout(uint32_t format, uint32_t width, uint32_t height, uint64_t *size_bytes,
			      uint32_t *align_bytes)
{
	uint32_t bpp, bw, bh;
	if (depth_block(format, &bpp, &bw, &bh) || !width || !height || width > ARIEL_DEPTH_MAX_DIM ||
	    height > ARIEL_DEPTH_MAX_DIM)
		return -1;
	*size_bytes = ALIGN_UP(width, bw) * ALIGN_UP(height, bh) * bpp;
	*align_bytes = ARIEL_DEPTH_ALIGN;
	return 0;
}

int ariel_depth_target_htile_layout(uint32_t width, uint32_t height, uint64_t *size_bytes,
				    uint32_t *align_bytes, uint64_t *htile_bytes)
{
	if (!width || !height || width > ARIEL_DEPTH_MAX_DIM || height > ARIEL_DEPTH_MAX_DIM)
		return -1;
	/* [A-HT] one level: whole meta blocks over the surface */
	const uint64_t h = (uint64_t)((width + ARIEL_HTILE_BLOCK_W - 1) / ARIEL_HTILE_BLOCK_W) *
			   ((height + ARIEL_HTILE_BLOCK_H - 1) / ARIEL_HTILE_BLOCK_H) * ARIEL_HTILE_BLOCK_BYTES;
	if (htile_bytes)
		*htile_bytes = h;
	*size_bytes = h + ARIEL_HTILE_SYNC_BYTES;
	*align_bytes = ARIEL_HTILE_ALIGN;
	return 0;
}

/* [M-HT] ac_htile_dword: Z only {zmask:4 minz:14 maxz:14}; Z/S {zmask:4 sr0:2 sr1:2 smem:2 unused:2
 * zdelta:6 zbase:14}; depth in 14 bits = lroundf(depth * 0x3FFF) (HTILE_*_CLEAR_REG) */
static uint32_t htile_z14(float depth)
{
	return (uint32_t)lroundf(depth * 16383.0f) & 0x3FFFu;
}

int ariel_depth_target_init(struct ariel_depth_target *dt, const struct ariel_depth_target_desc *d,
			    char *err, size_t errsz)
{
	memset(dt, 0, sizeof *dt);
	if (d->htile > ARIEL_HTILE_DEPTH_ONLY)
		return fail(err, errsz, "HTILE mode %u (ARIEL_HTILE_NONE / TEXTURE / DEPTH_ONLY)", d->htile);
	uint32_t bpp, align;
	if (depth_block(d->format, &bpp, &dt->block_w, &dt->block_h))
		return fail(err, errsz, "format %u (only D32_FLOAT / D16_UNORM in step 3)", d->format);
	if (ariel_depth_target_layout(d->format, d->width, d->height, &dt->size_bytes, &align))
		return fail(err, errsz, "size %ux%u (1..%u)", d->width, d->height, ARIEL_DEPTH_MAX_DIM);
	if (!ariel_va_canonical(d->va))
		return fail(err, errsz, "address 0x%llx is not a canonical 48-bit GPU address", (unsigned long long)d->va);
	if (!d->va || d->va % align)
		return fail(err, errsz, "address 0x%llx not %u-byte aligned", (unsigned long long)d->va, align);
	dt->va = d->va;                 /* as given (canonical): the clear and the texture view take it */
	dt->width = d->width;
	dt->height = d->height;
	dt->format = d->format;
	bool d32 = d->format == ARIEL_DEPTH_D32_FLOAT;
	/* [M-DS] no HTILE: DB_RENDER_CONTROL compression disabled (radv_gfx6_emit_fb_ds_state);
	 * DB_DEPTH_VIEW slice 0, mip 0, STENCIL_READ_ONLY (no stencil aspect); DB_DEPTH_INFO
	 * RESOURCE_LEVEL 1 (GFX10); DB_Z_INFO format, 64KB_Z_X, one level, 1 sample,
	 * ZRANGE_PRECISION (RADV passes zrange_precision = true); stencil INVALID; stencil bases =
	 * the depth base (ac_init_gfx9_ds_surface: stencil_offset 0 without a stencil plane) */
	dt->db_render_control = DB_RC_STENCIL_COMPRESS_DISABLE | DB_RC_DEPTH_COMPRESS_DISABLE;
	dt->db_depth_view = DB_DEPTH_VIEW_STENCIL_READ_ONLY;
	dt->db_depth_size_xy = DB_SIZE_X_MAX(d->width - 1) | DB_SIZE_Y_MAX(d->height - 1);
	dt->db_depth_info = DB_DEPTH_INFO_RESOURCE_LEVEL(1);
	dt->db_z_info = DB_Z_INFO_FORMAT(d32 ? DB_Z_FORMAT_32_FLOAT : DB_Z_FORMAT_16) |
			DB_Z_INFO_SW_MODE(DB_SW_MODE_64KB_Z_X) | DB_Z_INFO_ZRANGE_PRECISION;
	dt->db_stencil_info = 0;
	/* the low 48 bits of the canonical address, as RADV ([M-DS] ac_init_gfx9_ds_surface():
	 * db_depth_base = db_stencil_base = va >> 8, 64-bit; radv_gfx6_emit_fb_ds_state(): the four
	 * bases its low 32 bits, the four _BASE_HI S_028068_BASE_HI(base >> 32), an 8-bit field) */
	const uint64_t va48 = d->va & ARIEL_VA_MASK;
	dt->base = (uint32_t)(va48 >> 8);
	dt->base_hi = (uint32_t)(va48 >> 40);
	/* [M-DS] radv_emit_depth_bias_state(): D16 -16 bits; D32 -23 bits, float */
	dt->pa_su_poly_offset_db_fmt_cntl = d32 ? POLY_OFFSET_NEG_NUM_DB_BITS(-23) | POLY_OFFSET_DB_IS_FLOAT_FMT
						: POLY_OFFSET_NEG_NUM_DB_BITS(-16);
	if (d->htile == ARIEL_HTILE_NONE)
		return 0;

	/* ---- HTILE (sdk/PROPOSAL-htile.md) ---- */
	uint64_t hsize, hbytes;
	uint32_t halign;
	if (ariel_depth_target_htile_layout(d->width, d->height, &hsize, &halign, &hbytes))
		return fail(err, errsz, "HTILE size %ux%u", d->width, d->height);
	if (!ariel_va_canonical(d->htile_va))
		return fail(err, errsz, "HTILE address 0x%llx is not a canonical 48-bit GPU address",
			    (unsigned long long)d->htile_va);
	if (!d->htile_va || d->htile_va % halign)
		return fail(err, errsz, "HTILE address 0x%llx not %u-byte aligned", (unsigned long long)d->htile_va,
			    halign);
	if (!(d->clear_depth >= 0.0f && d->clear_depth <= 1.0f))
		return fail(err, errsz, "fast-clear value %g outside [0, 1]", (double)d->clear_depth);
	const bool tc = d->htile == ARIEL_HTILE_TEXTURE;
	/* [M-HT] radv_can_fast_clear_depth(): a TC-compatible HTILE fast-clears to 0.0 or 1.0 only */
	if (tc && d->clear_depth != 0.0f && d->clear_depth != 1.0f)
		return fail(err, errsz, "a TEXTURE HTILE fast-clears to 0.0 or 1.0 only (asked %g)", (double)d->clear_depth);
	dt->htile = d->htile;
	dt->htile_va = d->htile_va;
	dt->htile_bytes = hbytes;
	dt->htile_sync_va = d->htile_va + hbytes;
	dt->clear_depth = d->clear_depth;
	/* [M-HT] radv_gfx6_emit_fb_ds_state(): compression on (depth_compressed); stencil stays off */
	dt->db_render_control = DB_RC_STENCIL_COMPRESS_DISABLE;
	/* [M-HT] ac_init_gfx9_ds_surface(), htile_enabled: TILE_SURFACE_ENABLE, ALLOW_EXPCLEAR 0 (RADV's
	 * allow_expclear for a single-sample depth target is false), TILE_STENCIL_DISABLE =
	 * radv_image_tile_stencil_disabled(): no stencil and, on gfx1013 (the TC Z clear bug),
	 * not TC-compatible; DB_HTILE_SURFACE FULL_CACHE | PIPE_ALIGNED (GFX10, not GFX9's RB_ALIGNED) */
	dt->db_z_info |= DB_Z_INFO_TILE_SURFACE_ENABLE;
	if (tc) {
		/* [M-HT] ac_get_decompress_on_z_planes(): GFX9+, TC-compatible, 1 sample: 4 + 1;
		 * ac_set_mutable_ds_surface_fields(), GFX10 TC: ITERATE_FLUSH on Z, and on stencil
		 * when TILE_STENCIL_DISABLE is 0; ITERATE_256 0 (1 sample) */
		dt->db_z_info |= DB_Z_INFO_DECOMPRESS_ON_N_ZPLANES(5) | DB_Z_INFO_ITERATE_FLUSH;
		dt->db_stencil_info |= DB_STENCIL_INFO_ITERATE_FLUSH;
		/* [M-HT] radv_update_zrange_precision() + radv_update_tc_compat_zrange_metadata(): on a
		 * chip with the TC Z clear bug, ZRANGE_PRECISION 0 when the last fast clear was 0.0, else
		 * 1 (the value RADV's DB_Z_INFO carries); here the target's one fast-clear value */
		if (d->clear_depth == 0.0f)
			dt->db_z_info &= ~DB_Z_INFO_ZRANGE_PRECISION;
		/* HTILE_ZS_UNCOMPRESSED: zmask F, sr0 3, sr1 3, smem 3, zdelta 3F, zbase 3FFF;
		 * HTILE_ZS_CLEAR_REG(d): zmask 0, sr0 3, sr1 3, smem 0, zdelta 0, zbase = d in 14 bits */
		dt->htile_init_word = 0xFu | 3u << 4 | 3u << 6 | 3u << 8 | 0x3Fu << 12 | 0x3FFFu << 18;
		dt->htile_clear_word = 3u << 4 | 3u << 6 | htile_z14(d->clear_depth) << 18;
	} else {
		/* ac_get_decompress_on_z_planes(): not TC-compatible, no ALLOW_EXPCLEAR: 0 */
		dt->db_stencil_info |= DB_STENCIL_INFO_TILE_STENCIL_DISABLE;
		/* HTILE_Z_UNCOMPRESSED: zmask F, minz 0, maxz 3FFF; HTILE_Z_CLEAR_REG(d): zmask 0,
		 * minz = maxz = d in 14 bits */
		dt->htile_init_word = 0xFu | 0x3FFFu << 18;
		dt->htile_clear_word = htile_z14(d->clear_depth) << 4 | htile_z14(d->clear_depth) << 18;
	}
	/* [M-DS] db_htile_data_base = (va + meta_offset) >> 8, the low 48 bits as the depth base */
	const uint64_t hva48 = d->htile_va & ARIEL_VA_MASK;
	dt->db_htile_data_base = (uint32_t)(hva48 >> 8);
	dt->db_htile_data_base_hi = (uint32_t)(hva48 >> 40);
	dt->db_htile_surface = DB_HTILE_SURFACE_FULL_CACHE | DB_HTILE_SURFACE_PIPE_ALIGNED;
	/* the full clear value of cleared tiles (RADV: radv_set_ds_clear_metadata() + its load) */
	dt->db_depth_clear = fui(d->clear_depth);
	return 0;
}

bool ariel_cmd_set_depth_target(struct ariel_cmdbuf *cb, const struct ariel_depth_target *dt)
{
	if (!dt) {
		/* [M-DS] radv_gfx6_emit_null_ds_state() + no depth bias format */
		uint32_t zs[2] = { 0, 0 };              /* Z_INVALID, STENCIL_INVALID */
		bool ok = ariel_cmd_set_context_regs(cb, R_DB_Z_INFO, zs, 2);
		ok &= ctx1(cb, R_DB_RENDER_CONTROL, 0);
		ok &= ctx1(cb, R_DB_RENDER_OVERRIDE2, 0);
		ok &= ctx1(cb, R_PA_SU_POLY_OFFSET_DB_FMT_CNTL, 0);
		return ok;
	}
	/* [M-DS] radv_gfx6_emit_fb_ds_state(), GFX10 branch, same order */
	bool ok = ctx1(cb, R_DB_RENDER_CONTROL, dt->db_render_control);
	ok &= ctx1(cb, R_DB_DEPTH_VIEW, dt->db_depth_view);
	ok &= ctx1(cb, R_DB_HTILE_SURFACE, dt->db_htile_surface);
	ok &= ctx1(cb, R_DB_RENDER_OVERRIDE2, 0);          /* 1 sample, GFX10 (not 10.3) */
	ok &= ctx1(cb, R_DB_HTILE_DATA_BASE, dt->db_htile_data_base);
	ok &= ctx1(cb, R_DB_DEPTH_SIZE_XY, dt->db_depth_size_xy);
	uint32_t info[7] = { dt->db_depth_info, dt->db_z_info, dt->db_stencil_info,
			     dt->base, dt->base, dt->base, dt->base };
	ok &= ariel_cmd_set_context_regs(cb, R_DB_DEPTH_INFO, info, 7);
	uint32_t hi[5] = { dt->base_hi, dt->base_hi, dt->base_hi, dt->base_hi, dt->db_htile_data_base_hi };
	ok &= ariel_cmd_set_context_regs(cb, R_DB_Z_READ_BASE_HI, hi, 5);
	/* where RADV loads DB_DEPTH_CLEAR from its metadata and re-writes DB_Z_INFO under COND_EXEC:
	 * the target's fixed values instead (PROPOSAL 4A) */
	if (dt->htile)
		ok &= ctx1(cb, R_DB_DEPTH_CLEAR, dt->db_depth_clear);
	ok &= ctx1(cb, R_PA_SU_POLY_OFFSET_DB_FMT_CNTL, dt->pa_su_poly_offset_db_fmt_cntl);
	return ok;
}

/* [M-SYNC] before an HTILE fill: the DB's metadata cache flushed and the DB idle with its data
 * written (RADV: FLUSH_AND_INV_DB_META, then RELEASE_MEM FLUSH_AND_INV_DB_DATA_TS with GCR 0x40f =
 * SEQ | GL1_INV | GLV_INV | GLM_INV | GLM_WB, waited on) */
static bool htile_pre(struct ariel_cmdbuf *cb, const struct ariel_depth_target *dt)
{
	bool ok = ariel_cmd_event_write(cb, ARIEL_EVENT_FLUSH_AND_INV_DB_META);
	ok &= ariel_cmd_wait_eop(cb, ARIEL_EVENT_FLUSH_AND_INV_DB_DATA_TS,
				 RELEASE_MEM_GCR_SEQ | RELEASE_MEM_GCR_GL1_INV | RELEASE_MEM_GCR_GLV_INV |
				 RELEASE_MEM_GCR_GLM_INV | RELEASE_MEM_GCR_GLM_WB, dt->htile_sync_va);
	return ok;
}

bool ariel_cmd_init_depth_htile(struct ariel_cmdbuf *cb, const struct ariel_depth_target *dt)
{
	if (!dt->htile)
		return false;
	bool ok = htile_pre(cb, dt);
	ok &= ariel_cmd_fill(cb, dt->htile_va, dt->htile_bytes, dt->htile_init_word, true);
	ok &= ariel_cmd_event_write(cb, ARIEL_EVENT_FLUSH_AND_INV_DB_META);
	return ok;
}

void ariel_depth_control_init(struct ariel_depth_control *c, bool test, bool write, uint32_t func)
{
	/* [M-DS] radv_emit_depth_stencil_state(): Z_ENABLE [1], Z_WRITE_ENABLE [2], ZFUNC [6:4];
	 * no stencil: STENCILFUNC [10:8] / STENCILFUNC_BF [22:20] ALWAYS. Test off: RADV's
	 * vk_optimize_depth_stencil_state() turns writes off and ZFUNC to ALWAYS. */
	const uint32_t stencil_always = (ARIEL_COMPARE_ALWAYS << 8) | (ARIEL_COMPARE_ALWAYS << 20);
	if (!test || func > ARIEL_COMPARE_ALWAYS) {
		c->db_depth_control = stencil_always | (ARIEL_COMPARE_ALWAYS << 4);
		return;
	}
	c->db_depth_control = stencil_always | (1u << 1) | (write ? 1u << 2 : 0) | (func << 4);
}

bool ariel_cmd_set_depth_control(struct ariel_cmdbuf *cb, const struct ariel_depth_control *c)
{
	return ctx1(cb, R_DB_DEPTH_CONTROL, c->db_depth_control);
}

uint32_t ariel_depth_clear_word(uint32_t format, float depth)
{
	if (!(depth >= 0.0f))
		depth = 0.0f;
	if (depth > 1.0f)
		depth = 1.0f;
	if (format == ARIEL_DEPTH_D16_UNORM) {
		uint32_t u = (uint32_t)lrintf(depth * 65535.0f);
		return u | u << 16;
	}
	return fui(depth);
}

bool ariel_cmd_clear_depth_target(struct ariel_cmdbuf *cb, const struct ariel_depth_target *dt, float depth)
{
	const uint32_t word = ariel_depth_clear_word(dt->format, depth);
	if (!dt->htile)
		return ariel_cmd_fill(cb, dt->va, dt->size_bytes, word, true);
	bool ok = htile_pre(cb, dt);
	if (depth == dt->clear_depth) {
		/* the fast clear: only the metadata [M-HT] */
		ok &= ariel_cmd_fill(cb, dt->htile_va, dt->htile_bytes, dt->htile_clear_word, true);
	} else {
		/* a value the target cannot fast-clear to: the data, and the HTILE uncompressed */
		ok &= ariel_cmd_fill(cb, dt->va, dt->size_bytes, word, true);
		ok &= ariel_cmd_fill(cb, dt->htile_va, dt->htile_bytes, dt->htile_init_word, true);
	}
	ok &= ariel_cmd_event_write(cb, ARIEL_EVENT_FLUSH_AND_INV_DB_META);
	return ok;
}

/* ------------------------------------------------------------------ viewport, scissor */

bool ariel_cmd_set_viewport(struct ariel_cmdbuf *cb, float x, float y, float w, float h, float zmin, float zmax)
{
	if (!(w > 0.0f) || !(h > 0.0f) || x < 0.0f || y < 0.0f || x + w > 16384.0f || y + h > 16384.0f)
		return false;
	/* [M-VP] radv_get_viewport_xform(), same types (float halves, double depth) */
	float sx = 0.5f * w, sy = 0.5f * h;
	float tx = sx + x, ty = sy + y;
	double n = zmin, f = zmax;
	float sz = (float)(f - n), tz = (float)n;
	uint32_t vp[6] = { fui(sx), fui(tx), fui(sy), fui(ty), fui(sz), fui(tz) };
	bool ok = ariel_cmd_set_context_regs(cb, R_PA_CL_VPORT_XSCALE, vp, 6);
	uint32_t zr[2] = { fui(zmin < zmax ? zmin : zmax), fui(zmin < zmax ? zmax : zmin) };
	ok &= ariel_cmd_set_context_regs(cb, R_PA_SC_VPORT_ZMIN_0, zr, 2);

	/* [M-VP] radv_scissor_from_viewport() then ac_compute_guardband() (16.8 fixed point:
	 * max viewport 65536, offset aligned to 16 on GFX8+, at most 8176; no clip discard
	 * distance for triangles), statement by statement with the same types; Mesa's notice: this file's end. */
	int minx = (int)(tx - fabsf(sx));
	int miny = (int)(ty - fabsf(sy));
	int maxx = minx + ((int)ceilf(tx + fabsf(sx)) - minx);
	int maxy = miny + ((int)ceilf(ty + fabsf(sy)) - miny);
	int offx = (maxx + minx) / 2, offy = (maxy + miny) / 2;
	offx = offx < 0 ? 0 : offx > 8176 ? 8176 : offx;
	offy = offy < 0 ? 0 : offy > 8176 ? 8176 : offy;
	offx &= ~15;
	offy &= ~15;
	minx -= offx;
	maxx -= offx;
	miny -= offy;
	maxy -= offy;
	float scale[2], translate[2];
	translate[0] = (minx + maxx) / 2.0;
	translate[1] = (miny + maxy) / 2.0;
	scale[0] = maxx - translate[0];
	scale[1] = maxy - translate[1];
	if (minx == maxx)
		scale[0] = 0.5;
	if (miny == maxy)
		scale[1] = 0.5;
	float max_range = 65536 / 2;
	float left = (-max_range - 1 - translate[0]) / scale[0];
	float right = (max_range - translate[0]) / scale[0];
	float top = (-max_range - 1 - translate[1]) / scale[1];
	float bottom = (max_range - translate[1]) / scale[1];
	float gx = -left < right ? -left : right;
	float gy = -top < bottom ? -top : bottom;
	gx = gx > 1.0 ? gx : 1.0;
	gy = gy > 1.0 ? gy : 1.0;
	float dx = 1.0, dy = 1.0;
	dx += 0.0f / (2.0 * scale[0]);
	dy += 0.0f / (2.0 * scale[1]);
	dx = dx < gx ? dx : gx;
	dy = dy < gy ? dy : gy;
	uint32_t gb[4] = { fui(gy), fui(dy), fui(gx), fui(dx) };        /* VERT_CLIP, VERT_DISC, HORZ_CLIP, HORZ_DISC */
	ok &= ariel_cmd_set_context_regs(cb, R_PA_CL_GB_VERT_CLIP_ADJ, gb, 4);
	ok &= ctx1(cb, R_PA_SU_HARDWARE_SCREEN_OFFSET, HW_SCREEN_OFFSET_X(offx >> 4) | HW_SCREEN_OFFSET_Y(offy >> 4));
	return ok;
}

bool ariel_cmd_set_scissor(struct ariel_cmdbuf *cb, unsigned x, unsigned y, unsigned w, unsigned h)
{
	/* in this order, so a huge x + w cannot wrap past the check */
	if (x > 16384 || y > 16384 || w > 16384 - x || h > 16384 - y)
		return false;
	/* [M-VP] radv_emit_scissor_state() on GFX10: TL with WINDOW_OFFSET_DISABLE, BR exclusive.
	 * RADV also clips the scissor to the viewport; here the game's rectangle is used as given. */
	uint32_t s[2] = { SCISSOR_X(x) | SCISSOR_Y(y) | SCISSOR_WINDOW_OFFSET_DISABLE, SCISSOR_X(x + w) | SCISSOR_Y(y + h) };
	return ariel_cmd_set_context_regs(cb, R_PA_SC_VPORT_SCISSOR_0_TL, s, 2);
}

/* ------------------------------------------------------------------ the primitive state */

/* the default state's legacy values (k_fixed_state, k_draw_state above) */
#define LEGACY_VGT_SHADER_STAGES_EN     0x00010000u     /* VS_STAGE_REAL, MAX_PRIMGRP_IN_WAVE 2, wave64 */
#define LEGACY_GE_CNTL                  0x00020080u     /* gfx10_emit_ge_cntl(): PRIM_GRP 128, VERT_GRP 256 */

bool ariel_prim_state_init(struct ariel_prim_state *p, const struct ariel_vs *vs, unsigned prim_type)
{
	if (prim_type != ARIEL_PRIM_TRILIST || (vs->hw_stage != ARIEL_VS_HW_NGG && vs->hw_stage != ARIEL_VS_HW_LEGACY))
		return false;
	const bool ngg = vs->hw_stage == ARIEL_VS_HW_NGG;
	p->vgt_shader_stages_en = ngg ? vs->ngg[ARIEL_NGG_VGT_SHADER_STAGES_EN] : LEGACY_VGT_SHADER_STAGES_EN;
	p->vgt_gs_out_prim_type = VGT_GS_OUTPRIM_TRISTRIP;      /* triangles out */
	p->ge_cntl = ngg ? vs->ngg[ARIEL_NGG_GE_CNTL] : LEGACY_GE_CNTL;
	p->ge_user_vgpr_en = 0;                                 /* the preamble's [M-PRE] */
	p->vgt_primitive_type = prim_type;
	p->vs_hw_stage = vs->hw_stage;
	return true;
}

bool ariel_cmd_set_prim_state(struct ariel_cmdbuf *cb, const struct ariel_prim_state *p)
{
	if (cb->vs_hw_stage < 0 || (uint32_t)cb->vs_hw_stage != p->vs_hw_stage)
		return false;
	bool ok = ctx1(cb, R_VGT_SHADER_STAGES_EN, p->vgt_shader_stages_en);
	ok &= ctx1(cb, R_VGT_GS_OUT_PRIM_TYPE, p->vgt_gs_out_prim_type);
	ok &= ariel_cmd_set_uconfig_regs(cb, R_GE_CNTL, &p->ge_cntl, 1);
	ok &= ariel_cmd_set_uconfig_regs(cb, R_GE_USER_VGPR_EN, &p->ge_user_vgpr_en, 1);
	/* [M-DRAW] VGT_PRIMITIVE_TYPE through SET_UCONFIG_REG_INDEX, index 1 (GFX9+, ME >= 26) */
	ok &= set_regs(cb, PM4_OP_SET_UCONFIG_REG_INDEX, ARIEL_UCONFIG_REG_BASE, ARIEL_UCONFIG_REG_END,
		       R_VGT_PRIMITIVE_TYPE, &p->vgt_primitive_type, 1, 1);
	if (ok)
		cb->prim_hw_stage = (int8_t)p->vs_hw_stage;
	return ok;
}

/* a draw needs the primitive state of the current VS's stage (option 4A) */
static bool prim_ready(const struct ariel_cmdbuf *cb)
{
	return cb->prim_hw_stage >= 0 && cb->prim_hw_stage == cb->vs_hw_stage;
}

/* ------------------------------------------------------------------ draw */

bool ariel_cmd_draw_auto(struct ariel_cmdbuf *cb, unsigned vertex_count)
{
	if (!vertex_count || !prim_ready(cb))
		return false;
	/* NUM_INSTANCES 1 unless the command buffer set its own count (ariel_cmd_set_num_instances()) */
	const unsigned ni = cb->num_instances_set ? 0 : 2;
	uint32_t *p = ariel_cmd_reserve(cb, ni + 3);
	if (!p)
		return false;
	if (ni) {
		p[0] = PM4_PKT3(PM4_OP_NUM_INSTANCES, 0);
		p[1] = 1;
	}
	p[ni + 0] = PM4_PKT3(PM4_OP_DRAW_INDEX_AUTO, 1);
	p[ni + 1] = vertex_count;
	p[ni + 2] = DI_SRC_SEL_AUTO_INDEX;
	cb->index_bytes = 0;    /* the CP overwrites VGT_INDEX_TYPE [M-IDX] */
	return true;
}

/* ------------------------------------------------------------------ indexed draws */

bool ariel_cmd_set_index_size(struct ariel_cmdbuf *cb, unsigned bits)
{
	if (bits != ARIEL_INDEX_16 && bits != ARIEL_INDEX_32)
		return false;
	/* The PS5's DcbSetIndexSize (sdk/PROPOSAL-index-type.md, option A): the INDEX_TYPE packet,
	 * count 0, then VGT_INDEX_16 / VGT_INDEX_32 ([K-NVD] PACKET3_INDEX_TYPE 0x2A; [M-SID], [M-IDX]:
	 * RADV's form below GFX9, PKT3(PKT3_INDEX_TYPE, 0, 0) + the index type). On GFX10 RADV writes
	 * VGT_INDEX_TYPE with SET_UCONFIG_REG_INDEX (index 2) instead; the packet leaves the same
	 * state on the board (run 20261105-123435-phase3-idxtype). */
	uint32_t *p = ariel_cmd_reserve(cb, 2);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_INDEX_TYPE, 0);
	p[1] = bits == ARIEL_INDEX_32 ? VGT_INDEX_32 : VGT_INDEX_16;
	cb->index_bytes = (uint8_t)(bits / 8);
	return true;
}

bool ariel_cmd_draw_index(struct ariel_cmdbuf *cb, unsigned index_count, uint64_t index_va)
{
	/* a GPU address: 48 bits, sign-extended to 64 (heap.h; the va32 window is 0xffff8000_xxxxxxxx,
	 * RADV's index buffer in the reference is at 0xffff8001_00020000) */
	if (!index_count || !prim_ready(cb) || !cb->index_bytes || index_va % cb->index_bytes ||
	    !ariel_va_canonical(index_va))
		return false;
	const unsigned ni = cb->num_instances_set ? 0 : 2;     /* as draw_auto */
	uint32_t *p = ariel_cmd_reserve(cb, ni + 6);
	if (!p)
		return false;
	if (ni) {
		p[0] = PM4_PKT3(PM4_OP_NUM_INSTANCES, 0);
		p[1] = 1;
	}
	/* [M-IDX] DRAW_INDEX_2: MAX_SIZE = the indices from the first one drawn (= index_count here),
	 * the address, the count, DI_SRC_SEL_DMA */
	p[ni + 0] = PM4_PKT3(PM4_OP_DRAW_INDEX_2, 4);
	p[ni + 1] = index_count;
	p[ni + 2] = (uint32_t)index_va;
	p[ni + 3] = (uint32_t)(index_va >> 32);
	p[ni + 4] = index_count;
	p[ni + 5] = DI_SRC_SEL_DMA;
	return true;
}

/* ------------------------------------------------------------------ primitive setup */

void ariel_primitive_setup_init(struct ariel_primitive_setup *p, unsigned cull, unsigned front_face)
{
	/* [M-G10] PA_SU_SC_MODE_CNTL: the default state's POLYMODE_FRONT / BACK_PTYPE = triangles (0x240),
	 * CULL_FRONT [0], CULL_BACK [1], FACE [2] */
	p->pa_su_sc_mode_cntl = 0x240u | (cull & 0x3u) | (front_face & 0x1u) << 2;
	if ((cull & 0x3u) == 0x3u)              /* both: not offered (nothing would be drawn) */
		p->pa_su_sc_mode_cntl &= ~0x3u;
}

bool ariel_cmd_set_primitive_setup(struct ariel_cmdbuf *cb, const struct ariel_primitive_setup *p)
{
	return ctx1(cb, R_PA_SU_SC_MODE_CNTL, p->pa_su_sc_mode_cntl);
}

/* ------------------------------------------------------------------ blending */

/* [M-G10] BlendOp: the factors this step takes (dual source 15 .. 18 and BOTH_* 11, 12 refused) */
static bool blend_factor_ok(uint32_t f)
{
	return f <= ARIEL_BLEND_SRC_ALPHA_SATURATE || f == ARIEL_BLEND_CONSTANT_COLOR ||
	       f == ARIEL_BLEND_ONE_MINUS_CONSTANT_COLOR || f == ARIEL_BLEND_CONSTANT_ALPHA ||
	       f == ARIEL_BLEND_ONE_MINUS_CONSTANT_ALPHA;
}

#define CB_BLEND_EQ(src, func, dst)     ((src) | (func) << 5 | (dst) << 8)     /* the color fields' positions */
#define CB_BLEND_EQ_MASK                0x1FFFu
#define CB_BLEND_ALPHA_SHIFT            16
#define CB_BLEND_SEPARATE_ALPHA         (1u << 29)
#define CB_BLEND_ENABLE                 (1u << 30)

void ariel_blend_control_init(struct ariel_blend_control *b)
{
	b->cb_blend_control = 0;
	b->alpha_eq = 0;
}

void ariel_blend_control_set_enable(struct ariel_blend_control *b, bool enable)
{
	b->cb_blend_control = (b->cb_blend_control & ~CB_BLEND_ENABLE) | (enable ? CB_BLEND_ENABLE : 0);
}

int ariel_blend_control_set_color(struct ariel_blend_control *b, uint32_t src, uint32_t func, uint32_t dst)
{
	if (!blend_factor_ok(src) || !blend_factor_ok(dst) || func > ARIEL_BLEND_FUNC_REVERSE_SUBTRACT)
		return -1;
	b->cb_blend_control = (b->cb_blend_control & ~CB_BLEND_EQ_MASK) | CB_BLEND_EQ(src, func, dst);
	return 0;
}

int ariel_blend_control_set_alpha(struct ariel_blend_control *b, uint32_t src, uint32_t func, uint32_t dst)
{
	if (!blend_factor_ok(src) || !blend_factor_ok(dst) || func > ARIEL_BLEND_FUNC_REVERSE_SUBTRACT)
		return -1;
	b->alpha_eq = CB_BLEND_EQ(src, func, dst);
	if (b->cb_blend_control & CB_BLEND_SEPARATE_ALPHA)
		b->cb_blend_control = (b->cb_blend_control & ~(CB_BLEND_EQ_MASK << CB_BLEND_ALPHA_SHIFT)) |
				      b->alpha_eq << CB_BLEND_ALPHA_SHIFT;
	return 0;
}

void ariel_blend_control_set_separate_alpha(struct ariel_blend_control *b, bool separate)
{
	b->cb_blend_control &= ~(CB_BLEND_SEPARATE_ALPHA | CB_BLEND_EQ_MASK << CB_BLEND_ALPHA_SHIFT);
	if (separate)
		b->cb_blend_control |= CB_BLEND_SEPARATE_ALPHA | b->alpha_eq << CB_BLEND_ALPHA_SHIFT;
}

bool ariel_cmd_set_blend_control(struct ariel_cmdbuf *cb, unsigned slot, const struct ariel_blend_control *b)
{
	if (slot >= ARIEL_BLEND_SLOTS)
		return false;
	return ctx1(cb, R_CB_BLEND0_CONTROL + 4u * slot, b->cb_blend_control);
}

bool ariel_cmd_set_blend_color(struct ariel_cmdbuf *cb, float r, float g, float b, float a)
{
	const float f[4] = { r, g, b, a };
	uint32_t v[4];
	memcpy(v, f, sizeof v);
	return ariel_cmd_set_context_regs(cb, R_CB_BLEND_RED, v, 4);
}

bool ariel_cmd_set_render_target_mask(struct ariel_cmdbuf *cb, uint32_t mask)
{
	return ctx1(cb, R_CB_TARGET_MASK, mask);
}

/* ------------------------------------------------------------------ vertex buffer table */

int ariel_vertex_table_put(void *table, const struct ariel_vs *vs, unsigned binding, const struct ariel_buffer_desc *d)
{
	if (!table || binding >= vs->vi.num_bindings)
		return -1;
	uint32_t stride = (d->dw[1] >> 16) & 0x3FFFu;   /* SQ_BUF_RSRC_WORD1 STRIDE [29:16] */
	if (stride != vs->vi.stride[binding])
		return -1;
	memcpy((uint8_t *)table + 16u * binding, d->dw, 16);
	return 0;
}

/*
 * The scissor and guardband arithmetic of ariel_cmd_set_viewport() follows Mesa 26.2.6,
 * src/amd/vulkan/radv_cmd_buffer.c radv_scissor_from_viewport() and src/amd/common/ac_guardband.c
 * ac_compute_guardband(), reduced to GFX10 and to one quantization mode. Mesa's notices in those
 * files, both MIT:
 *
 * Copyright © 2016 Red Hat.
 * Copyright © 2016 Bas Nieuwenhuizen
 * based in part on anv driver which is:
 * Copyright © 2015 Intel Corporation
 * Copyright 2012 Advanced Micro Devices, Inc.
 * Copyright 2026 Valve Corporation
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */
