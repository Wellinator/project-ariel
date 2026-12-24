/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - graphics shader stages (GFX10): the vertex shader (the NGG primitive shader,
 * the PS5's geometry path, or the legacy hardware VS) and the PS.
 *
 * The console model (PS5): each shader stage is its own precompiled binary; the game
 * combines a vertex and a pixel shader at draw time and owns every register. There is no
 * "pipeline object" in between. A blob (.asb v3, shader.h) carries the code, the counts
 * and the stage registers the compiler decided; the loader recomputes what it can from
 * the counts and refuses the blob if anything disagrees, as for compute.
 *
 * Sources (checked 2026-11-04, Mesa 26.2.6):
 *   [M-G10]  src/amd/registers/gfx10.json: SPI_SHADER_PGM_RSRC1_VS 0xB128, RSRC2_VS 0xB12C,
 *            RSRC1_PS 0xB028, RSRC2_PS 0xB02C (fields below); SPI_PS_INPUT_ENA 0x286CC;
 *            SPI_SHADER_COL_FORMAT 0x28714 (8 x 4-bit SPI_SHADER_EX_FORMAT, values 0..9)
 *   [M-GCFG] src/amd/vulkan/radv_shader.c radv_postprocess_binary_config(): RSRC1 = VGPRS
 *            ((vgprs - 1) / 4 for wave64) | DX10_CLAMP | FLOAT_MODE | MEM_ORDERED (GFX10..11.7),
 *            VS: | VGPR_COMP_CNT; RSRC2 = USER_SGPR (| SCRATCH_EN, EXCP_EN, SO_*: not used here).
 *            RSRC1.SGPRS is not written on GFX10. Legacy VS / PS RSRC1 have no WGP_MODE field.
 *   [M-FSV]  src/amd/common/ac_shader_util.c ac_get_fs_input_vgpr_cnt(): input VGPRs per
 *            SPI_PS_INPUT_ADDR bit (2 per PERSP/LINEAR pair, 3 for PULL_MODEL, 1 for the rest)
 *   [M-SPI]  src/amd/vulkan/radv_shader.c radv_compute_spi_ps_input(): at least one of
 *            PERSP_* / LINEAR_* (bits 0..6) or LINE_STIPPLE_TEX (bit 7) must be enabled
 *   [M-HWVS] radv_shader.c radv_precompute_registers_hw_vs(): SPI_VS_OUT_CONFIG.VS_EXPORT_COUNT =
 *            max(params, 1) - 1 and NO_PC_EXPORT = (params == 0) on GFX10; POS0 4COMP
 */
#ifndef ARIEL_GFX_H
#define ARIEL_GFX_H

#include <stddef.h>
#include <stdint.h>
#include "ariel/compute.h"      /* RSRC1_VGPRS / FLOAT_MODE / DX10_CLAMP / IEEE_MODE positions, ABI table */

/* Stage numbers = the .asb stage field (shader.h). */
#define ARIEL_GFX_STAGE_VS              2u      /* a vertex shader: desc.hw_stage says which hardware stage */
#define ARIEL_GFX_STAGE_PS              3u

/* ---- SPI_SHADER_PGM_RSRC1_VS / _PS [M-G10]: VGPRS, SGPRS, FLOAT_MODE, DX10_CLAMP and
 * IEEE_MODE sit where they sit in COMPUTE_PGM_RSRC1 (compute.h); the rest moves. ---- */
#define VS_RSRC1_VGPR_COMP_CNT(x)       (((uint32_t)(x) & 0x3u) << 24)
#define VS_RSRC1_MEM_ORDERED            (1u << 27)
#define VS_RSRC1_FWD_PROGRESS           (1u << 28)
#define PS_RSRC1_MEM_ORDERED            (1u << 25)
#define PS_RSRC1_FWD_PROGRESS           (1u << 26)
/* ---- SPI_SHADER_PGM_RSRC2_VS / _PS [M-G10]: USER_SGPR at the same place for both ---- */
#define GFX_RSRC2_USER_SGPR(x)          (((uint32_t)(x) & 0x1Fu) << 1)

/* Mode bits a VS / PS blob may choose (everything else in RSRC1 is a computed resource field
 * or refused: PRIORITY, PRIV, CU_GROUP_*, FP16_OVFL). */
#define ARIEL_VS_MODE_ALLOWED           (RSRC1_FLOAT_MODE(0xFF) | RSRC1_DX10_CLAMP | RSRC1_IEEE_MODE | \
					 VS_RSRC1_MEM_ORDERED | VS_RSRC1_FWD_PROGRESS)
#define ARIEL_PS_MODE_ALLOWED           (RSRC1_FLOAT_MODE(0xFF) | RSRC1_DX10_CLAMP | RSRC1_IEEE_MODE | \
					 PS_RSRC1_MEM_ORDERED | PS_RSRC1_FWD_PROGRESS)

/* ---- SPI_PS_INPUT_ENA / _ADDR fields [M-G10] ---- */
#define SPI_PS_INPUT_INTERP_MASK        0x7Fu           /* PERSP_* and LINEAR_* (bits 0..6) */
#define SPI_PS_INPUT_PERSP_CENTER       (1u << 1)
#define SPI_PS_INPUT_LINE_STIPPLE_TEX   (1u << 7)
/* ---- SPI_SHADER_COL_FORMAT / Z_FORMAT values [M-G10] SPI_SHADER_EX_FORMAT ---- */
#define SPI_SHADER_ZERO                 0u
#define SPI_SHADER_FP16_ABGR            4u
#define SPI_SHADER_EX_FORMAT_MAX        9u              /* SPI_SHADER_32_ABGR */

/* Limits (what shaderc emits today; each one widens with a test). Varyings (Phase 3 step 4a,
 * sdk/PROPOSAL-texture.md): 32-bit generic locations 0..31, VS out; PS in, smooth (perspective,
 * pixel center) or flat. [M-G10] SPI_VS_OUT_CONFIG.VS_EXPORT_COUNT [5:1], SPI_PS_IN_CONTROL.NUM_INTERP
 * [5:0], SPI_PS_INPUT_CNTL_0..31. */
#define ARIEL_VS_MAX_POS_EXPORTS        1u
#define ARIEL_VS_MAX_PARAM_EXPORTS      32u
#define ARIEL_PS_MAX_INTERP             32u

/* ---- vertex input (Phase 3 step 5, sdk/PROPOSAL-cube.md 2A): the layout a VS was compiled for.
 * The fetch is part of the vertex shader (RADV's static vertex input, the PS5's fetch in the
 * shader): binding b's V# sits at byte 16 * b of the vertex buffer table, each attribute is an
 * untyped load at its offset, the stride comes from the V#. Attribute dword = the PS5's field
 * positions (level 3, docs/PS5-ALIGNMENT.md) with our values: binding [4:0], GFX10 buffer format
 * [13:5] (Mesa gfx10-rsrc.json GFX10_FORMAT_*), offset [25:14]. Bit 26 is the PS5 dword's
 * fetch-index flag (Kyty's name; its meaning there is inferred, level 3): here 1 = the attribute is
 * fetched per instance, at start instance + InstanceID (RADV's calc_vs_input_index_instance_rate(),
 * divisor 1; sdk/PROPOSAL-instancing.md 3A, per attribute as the PS5 dword). The location in
 * [31:27] is Ariel's own field, not a PS5 one (the PS5 table has one dword per input semantic, so
 * it needs none; Kyty reads nothing from those bits).
 *   [R-VSIN] Mesa radv_nir_lower_vs_inputs.c lower_load_vs_input() (desc_index = rank of the
 *            binding; can_use_untyped_load(): channels of 32 bits) */
#define ARIEL_VS_MAX_BINDINGS           16u
#define ARIEL_VS_MAX_ATTRIBS            16u
#define ARIEL_VS_MAX_STRIDE             2048u   /* radv_physical_device.c maxVertexInputBindingStride */
#define ARIEL_VS_MAX_ATTRIB_OFFSET      4095u   /* the offset field */
#define ARIEL_VS_MAX_LOCATION           31u     /* the location field */
#define ARIEL_VS_ATTRIB(binding, fmt, offset, loc) \
	(((uint32_t)(binding) & 0x1Fu) | (((uint32_t)(fmt) & 0x1FFu) << 5) | (((uint32_t)(offset) & 0xFFFu) << 14) | \
	 (((uint32_t)(loc) & 0x1Fu) << 27))
#define ARIEL_VS_ATTRIB_BINDING(a)      ((a) & 0x1Fu)
#define ARIEL_VS_ATTRIB_FORMAT(a)       (((a) >> 5) & 0x1FFu)
#define ARIEL_VS_ATTRIB_OFFSET(a)       (((a) >> 14) & 0xFFFu)
#define ARIEL_VS_ATTRIB_LOCATION(a)     ((a) >> 27)
#define ARIEL_VS_ATTRIB_INSTANCE        0x04000000u     /* bit 26: fetched per instance */
struct ariel_vertex_layout {
	uint32_t address32_hi;          /* the high half of the table address the code rebuilds (0: none) */
	unsigned num_bindings, num_attribs;
	uint16_t stride[ARIEL_VS_MAX_BINDINGS];         /* the stride the attributes were laid out for */
	uint32_t attrib[ARIEL_VS_MAX_ATTRIBS];          /* ascending locations; unused entries 0 */
};
/* Bytes one attribute of this GFX10 format reads (the 32-bit-channel formats of step 5:
 * 32 / 32_32 / 32_32_32 / 32_32_32_32 UINT, SINT, FLOAT); 0 for any other format. */
unsigned ariel_vertex_format_bytes(unsigned gfx10_format);
/* Checks a layout: none (all zero), or address32_hi set, 1..16 bindings dense from 0 each read by an
 * attribute, strides multiples of 4 up to 2048, 1..16 attributes with known formats, unique
 * ascending locations 0..31, dword-aligned offsets with the element inside the stride (a stride of
 * 0 reads one element for every vertex), unused entries 0. Bit 26 (per instance) is allowed here;
 * ariel_gfx_desc_check() requires the START_INSTANCE entry and the InstanceID VGPR with it. 0 if
 * valid; else -1 and the reason. */
int ariel_vertex_layout_check(const struct ariel_vertex_layout *l, char *err, size_t errsz);

/* ---- the NGG vertex shader (sdk/PROPOSAL-ngg.md): the PS5's geometry path. A VS blob of hardware
 * stage NGG (.asb v6) runs as the merged ES + GS stage, the "primitive shader": its code address goes
 * into the ES registers, RSRC1 / RSRC2 and the user data into the GS registers, and the blob carries
 * the registers RADV computes per NGG shader (the PS5's binaries carry theirs too, level 3).
 *   [M-G10]    gfx10.json: SPI_SHADER_PGM_RSRC1_GS 0xB228 (VGPRS, FLOAT_MODE, DX10_CLAMP, IEEE_MODE
 *              where compute has them; MEM_ORDERED 25, FWD_PROGRESS 26, WGP_MODE 27, GS_VGPR_COMP_CNT
 *              30:29), RSRC2_GS 0xB22C (USER_SGPR 5:1, ES_VGPR_COMP_CNT 17:16, OC_LDS_EN 18, LDS_SIZE
 *              26:19), RSRC4_GS 0xB204 (CU_EN 15:0, SPI_SHADER_LATE_ALLOC_GS 22:16),
 *              VGT_SHADER_STAGES_EN 0x28B54 (ES_EN 4:3 = ES_STAGE_REAL 2, PRIMGEN_EN 13,
 *              MAX_PRIMGRP_IN_WAVE 18:15, PRIMGEN_PASSTHRU_EN 25), VGT_GS_ONCHIP_CNTL 0x28A44
 *              (ES_VERTS_PER_SUBGRP 10:0, GS_PRIMS_PER_SUBGRP 21:11, GS_INST_PRIMS_IN_SUBGRP 31:22),
 *              GE_MAX_OUTPUT_PER_SUBGROUP 0x287FC, GE_NGG_SUBGRP_CNTL 0x28B4C (PRIM_AMP_FACTOR 8:0,
 *              THDS_PER_SUBGRP 17:9), VGT_GS_INSTANCE_CNT 0x28B90 (ENABLE 0, CNT 8:2,
 *              EN_MAX_VERT_OUT_PER_GS_INSTANCE 31), SPI_SHADER_IDX_FORMAT 0x28708 (1COMP = 1),
 *              VGT_PRIMITIVEID_EN 0x28A84, GE_CNTL 0x3096C (PRIM_GRP_SIZE 8:0, VERT_GRP_SIZE 17:9,
 *              BREAK_WAVE_AT_EOI 18, PACKET_TO_ONE_PA 19), GE_PC_ALLOC 0x30980 (OVERSUB_EN 0,
 *              NUM_PC_LINES 10:1)
 *   [M-NGG]    radv_shader.c radv_precompute_registers_hw_ngg(), radv_postprocess_binary_config()
 *              (NGG: GS_VGPR_COMP_CNT, ES_VGPR_COMP_CNT, WGP_MODE, LDS_SIZE); radv_cmd_buffer.c
 *              radv_emit_hw_ngg() (GFX10: GE_CNTL.VERT_GRP_SIZE = ES_VERTS_PER_SUBGRP - 5 unless 256,
 *              "a possible hang with non-tessellation cases"), radv_emit_vgt_shader_config_gfx6()
 *   [M-NGGSG]  ac_shader_util.c ac_ngg_compute_subgroup_info(): on GFX10 at least 24 - 1 + 3
 *              vertices per subgroup for triangles; RADV's max_workgroup_size is 256; primitives <=
 *              vertices <= 3 * primitives (clamp_gsprims_to_esverts())
 *   [M-NGGARG] radv_shader_args.c: "for merged shaders the user SGPRs start at 8" (s0..s7 are the
 *              ring offsets, gs_tg_info, merged_wave_info, offchip and scratch offsets, 2 unused) */
#define ARIEL_VS_HW_LEGACY              0u      /* the legacy hardware VS (.asb v3..v5): a bring-up path */
#define ARIEL_VS_HW_NGG                 1u      /* the NGG passthrough primitive shader (.asb v6) */
#define ARIEL_NGG_USER_SGPR_BASE        8u      /* [M-NGGARG] user entry n = s(8 + n) = SPI_SHADER_USER_DATA_GS_n */
#define GS_RSRC1_MEM_ORDERED            (1u << 25)
#define GS_RSRC1_FWD_PROGRESS           (1u << 26)
#define GS_RSRC1_WGP_MODE               (1u << 27)      /* the mode the code was compiled for (shader.h) */
#define GS_RSRC1_GS_VGPR_COMP_CNT(x)    (((uint32_t)(x) & 0x3u) << 29)
#define GS_RSRC2_ES_VGPR_COMP_CNT(x)    (((uint32_t)(x) & 0x3u) << 16)
#define ARIEL_NGG_MODE_ALLOWED          (RSRC1_FLOAT_MODE(0xFF) | RSRC1_DX10_CLAMP | RSRC1_IEEE_MODE | \
					 GS_RSRC1_MEM_ORDERED | GS_RSRC1_FWD_PROGRESS | GS_RSRC1_WGP_MODE)
/* The registers an NGG blob carries, in blob order. */
enum ariel_ngg_reg {
	ARIEL_NGG_VGT_SHADER_STAGES_EN,
	ARIEL_NGG_GE_CNTL,
	ARIEL_NGG_VGT_GS_ONCHIP_CNTL,
	ARIEL_NGG_GE_MAX_OUTPUT_PER_SUBGROUP,
	ARIEL_NGG_GE_NGG_SUBGRP_CNTL,
	ARIEL_NGG_VGT_GS_INSTANCE_CNT,
	ARIEL_NGG_SPI_SHADER_IDX_FORMAT,
	ARIEL_NGG_VGT_PRIMITIVEID_EN,
	ARIEL_NGG_GE_PC_ALLOC,          /* device-dependent: 0 in a blob, filled by ariel_vs_init() (draw.h;
					   sdk/PROPOSAL-ngg-late-alloc.md) */
	ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS,      /* device-dependent (late alloc), the same */
	ARIEL_NGG_NUM_REGS
};
/* VGT_SHADER_STAGES_EN of an NGG passthrough VS [M-NGG]: ES_EN REAL, PRIMGEN_EN, MAX_PRIMGRP_IN_WAVE 2,
 * PRIMGEN_PASSTHRU_EN; wave64, no tessellation, no GS, no fast launch. The only value accepted. */
#define ARIEL_NGG_STAGES_EN             ((2u << 3) | (1u << 13) | (2u << 15) | (1u << 25))
#define NGG_ONCHIP_ES_VERTS(x)          ((x) & 0x7FFu)
#define NGG_ONCHIP_GS_PRIMS(x)          (((x) >> 11) & 0x7FFu)
#define NGG_ONCHIP_GS_INST_PRIMS(x)     ((x) >> 22)
#define NGG_GE_CNTL_PRIM_GRP_SIZE(x)    ((x) & 0x1FFu)
#define NGG_GE_CNTL_VERT_GRP_SIZE(x)    (((x) >> 9) & 0x1FFu)
#define ARIEL_NGG_MIN_ESVERTS           26u     /* [M-NGGSG] 24 - 1 + 3 */
#define ARIEL_NGG_MAX_SUBGROUP          256u    /* [M-NGGSG] */

/* A vertex or pixel shader: code, counts and the stage's own registers. */
struct ariel_gfx_shader_desc {
	uint32_t stage;                 /* ARIEL_GFX_STAGE_VS / _PS */
	const uint32_t *code;
	uint32_t code_bytes;
	uint32_t vgprs;                 /* >= the input VGPRs */
	uint32_t user_sgprs;
	uint32_t mode;                  /* RSRC1 mode bits, in this stage's layout */
	struct ariel_cs_abi abi;        /* argument block -> user SGPRs (U32 / ADDR64 / TABLE32; a VS also
					   VB_TABLE32 / VERTEX_OFFSET) */
	/* VS */
	struct ariel_vertex_layout vi;  /* attributes fetched (num_attribs 0: none); VB_TABLE32 iff any,
					   and then a VERTEX_OFFSET entry too */
	uint32_t vgpr_comp_cnt;         /* legacy: 0: VertexID only .. 3: + InstanceID. NGG: GS_VGPR_COMP_CNT
					   (0: v0, the packed passthrough primitive .. 3) */
	uint32_t pos_exports;           /* POS0.. exports (4 components each) */
	uint32_t param_exports;         /* parameter exports (varyings) = popcount(param_mask) */
	uint32_t param_mask;            /* bit L = writes generic location L; parameter i = the i-th set bit
					   (radv_set_vs_output_param(): rank in slot order) */
	/* VS on the NGG path (hw_stage NGG; all zero for the legacy VS) */
	uint32_t hw_stage;              /* ARIEL_VS_HW_LEGACY / ARIEL_VS_HW_NGG */
	uint32_t es_vgpr_comp_cnt;      /* RSRC2_GS.ES_VGPR_COMP_CNT: 0 = v5 VertexID only .. 3 = + v8 InstanceID */
	uint32_t ngg[ARIEL_NGG_NUM_REGS];       /* enum ariel_ngg_reg; an NGG VS also has exactly one
					   NGG_LDS_LAYOUT user entry and no LDS */
	/* PS */
	uint32_t spi_ps_input_ena, spi_ps_input_addr;
	uint32_t col_format;            /* SPI_SHADER_COL_FORMAT, 4 bits per MRT */
	uint32_t num_interp;            /* SPI_PS_IN_CONTROL.NUM_INTERP = popcount(input_mask) */
	uint32_t input_mask;            /* bit L = reads generic location L; input i = the i-th set bit
					   (ac_nir_assign_fs_input_locations(): the attrN and CNTL_n index) */
	uint32_t flat_mask;             /* bit L = location L is flat (inside input_mask); the rest smooth */
	uint32_t z_format;              /* SPI_SHADER_Z_FORMAT (0: no depth / stencil / mask export) */
};

/* Input VGPRs the hardware loads for a PS with this SPI_PS_INPUT_ADDR [M-FSV]. */
unsigned ariel_ps_input_vgprs(uint32_t spi_ps_input_addr);

/* Checks the description against the step 1 limits and the hardware rules above;
 * 0 if valid, otherwise -1 and the reason in err. */
int ariel_gfx_desc_check(const struct ariel_gfx_shader_desc *d, char *err, size_t errsz);

/* SPI_SHADER_PGM_RSRC1/2 of the stage from the counts [M-GCFG]; -1 if out of range. An NGG VS:
 * RSRC1_GS / RSRC2_GS [M-NGG] (no LDS, so LDS_SIZE and OC_LDS_EN stay 0). */
int ariel_gfx_rsrc(const struct ariel_gfx_shader_desc *d, uint32_t rsrc[2]);

#endif /* ARIEL_GFX_H */
