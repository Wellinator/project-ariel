/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - draws on the GFX ring (GFX10, legacy hardware VS + PS).
 *
 * The console model (PS5 / GNM, public descriptions; sdk/PROPOSAL-draw.md, option A approved
 * 2026-11-04): the command buffer is a stateful recorder. At the start of each command buffer
 * the game puts the GPU in a known state (ariel_cmd_gfx_default_state(), GNM's
 * initializeDefaultHardwareState()), then binds shaders, their arguments, a color target, a
 * viewport and a scissor, and each draw only emits the primitive type and the draw packet.
 * Every object (shader, color target) carries its register values, computed once on the CPU;
 * the cmd calls only copy them into packets.
 *
 * The GFX ring is shared with Mesa (the desktop): registers hold what the previous user left.
 * CLEAR_STATE resets every CONTEXT register to the kernel's golden values (the clear-state
 * buffer the kernel loads at ring start, which includes PA_SC_TILE_STEERING_OVERRIDE); SH and
 * UCONFIG registers are not reset, so the default state writes every one a draw depends on.
 * A submission that draws without ariel_cmd_gfx_default_state() first is a bug the SDK cannot
 * see; tests/graphics/draw_ib_test checks the recorded IB against RADV's.
 *
 * Reference: RADV itself. tools/radv_draw_ref records the same triangle with RADV (legacy VS,
 * gfx1013 drm-shim built from the board's device info) and tests/graphics/radv_ref/ keeps the IBs it
 * submitted. Every register below has the value RADV writes for that draw, from the function
 * named next to it; device-dependent values are computed from the kernel's device info with
 * Mesa's formula. tests/graphics/draw_ib_test replays both IBs on top of the kernel's clear state and
 * requires equal registers at the draw, except the documented ABI differences.
 *
 * Step 1 limits (each widens with a test): one color target (slot 0), linear, R8G8B8A8_UNORM or
 * B8G8R8A8_UNORM, in VRAM; triangle lists; one instance; depth without HTILE (step 3), no
 * stencil, no MSAA, no culling; blending since sdk/PROPOSAL-blend.md;
 * varyings: generic locations, smooth or flat (step 4a). The primitive binner is off, the PS5's
 * register default (PA_SC_BINNER_CNTL_0 0x2, DISABLE_BINNING_USE_NEW_SC; sdk/PROPOSAL-binner.md):
 * the opaque full-screen layer is 21 % cheaper than with RADV's BINNING_ALLOWED
 * (20261106-235329-phase5-binner-1000). A title that wants the binner writes the register.
 *
 * Sources (checked 2026-11-04; Mesa 26.2.6 in ariel-mesa, kernel master = 7.2 for these files):
 *   [K-NVD]   linux drivers/gpu/drm/amd/amdgpu/nvd.h: CLEAR_STATE 0x12, CONTEXT_CONTROL 0x28,
 *             DRAW_INDEX_AUTO 0x2D, NUM_INSTANCES 0x2F, EVENT_WRITE 0x46 (EVENT_TYPE [5:0],
 *             EVENT_INDEX [11:8]), SET_CONTEXT_REG 0x69 (start 0xa000 dwords), SET_UCONFIG_REG
 *             0x79 (start 0xc000 dwords), SET_UCONFIG_REG_INDEX 0x7A; DRAW_INDEX_2 0x27 and
 *             INDEX_TYPE 0x2A (pm4.h), re-read 2026-11-05 on master
 *   [K-CS]    linux drivers/gpu/drm/amd/amdgpu/gfx_v10_0.c gfx_v10_0_cp_gfx_start(): the clear
 *             state = CONTEXT_CONTROL 0x80000000 0x80000000, the context values of
 *             clearstate_gfx10.h, PA_SC_TILE_STEERING_OVERRIDE, then CLEAR_STATE
 *             (tests/graphics/kernel/clearstate_gfx10.h, unchanged since 2019, commit 1f43631b)
 *   [M-CC]    mesa build/src/amd/common/amd_cp_packets_gfx11.h: CONTEXT_CONTROL dword 1 bit 31
 *             UPDATE_LOAD_ENABLES, dword 2 bit 31 UPDATE_SHADOW_ENABLES; radv_queue.c
 *             radv_emit_graphics(): CONTEXT_CONTROL (both bits) + CLEAR_STATE when has_clear_state
 *             (GFX7..GFX10.3, ac_gpu_info.c)
 *   [M-PRE]   mesa src/amd/common/ac_cmdbuf.c gfx10_init_graphics_preamble_state() and
 *             radv_queue.c radv_emit_graphics(): the preamble registers
 *   [M-TESS]  mesa src/amd/common/ac_cmdbuf_cp.c ac_emit_cp_tess_rings() (radv_queue.c
 *             radv_emit_tess_factor_ring()): the tessellation ring registers, GFX10 branch
 *   [M-REG]   mesa src/amd/common/ac_cmdbuf.h __ac_cmdbuf_set_reg_seq(): offset dword =
 *             (reg - base) >> 2 | index << 28; sid.h SI_CONTEXT_REG_OFFSET 0x28000,
 *             CIK_UCONFIG_REG_OFFSET 0x30000
 *   [M-G10]   mesa src/amd/registers/gfx10.json: addresses, fields, enums
 *   [M-HWVS]  mesa radv_shader.c radv_precompute_registers_hw_vs(), radv_cmd_buffer.c
 *             radv_emit_hw_vs(); ac_shader_util.c ac_compute_late_alloc()
 *   [M-HWFS]  mesa radv_shader.c radv_precompute_registers_hw_fs(), radv_cmd_buffer.c
 *             radv_emit_fragment_shader(), radv_emit_fragment_shader_state()
 *   [M-CB]    mesa src/amd/common/ac_descriptors.c ac_init_cb_surface(), ac_init_gfx10_cb_surface(),
 *             ac_set_mutable_cb_surface_fields(); radv_cmd_buffer.c radv_emit_framebuffer_state()
 *             and the render-area scissors in radv_CmdBeginRendering()
 *   [M-FMT]   mesa src/amd/common/ac_formats.c ac_translate_colorswap(): 4 channels ZYXW ->
 *             SWAP_ALT. RADV's B8G8R8A8 reference (tests/graphics/radv_ref/tri_bgra_*) differs from the
 *             R8G8B8A8 one only in CB_COLOR0_INFO.COMP_SWAP (same SPI_SHADER_COL_FORMAT)
 *   [M-LIN]   mesa src/amd/addrlib/src/gfx10/gfx10addrlib.cpp HwlComputeSurfaceInfoLinear():
 *             linear pitch = width aligned to 256 / bytes-per-pixel, base aligned to 256 bytes.
 *             GFX10 (not 10.3) has no custom pitch: the CB derives it from MIP0_WIDTH [M-CB]
 *   [M-VP]    mesa radv_pipeline_graphics.c radv_get_viewport_xform(); radv_cmd_buffer.c
 *             radv_emit_viewport_state(), radv_emit_scissor_state(), radv_emit_guardband_state(),
 *             radv_scissor_from_viewport(); src/amd/common/ac_guardband.c ac_compute_guardband()
 *   [M-INFO]  mesa src/amd/common/ac_gpu_info.c: min_good_cu_per_sa = num_cu / (SE * SA * 2) * 2
 *             on GFX10, "only whole WGPs ... can be disabled, and max - min <= 2"; Ariel takes the
 *             smallest SA's count from cu_bitmap instead, the same value under that assumption and
 *             Mesa's late-alloc safety rule outside it (a user's WGP map, sdk/PROPOSAL-ngg-late-alloc.md
 *             3A); max_render_backends = num_rb_pipes; pc_lines = 1024 for CHIP_GFX1013;
 *             pbb_max_alloc_count = pc_lines / 3 on GFX10
 *   [M-DRAW]  mesa radv_cmd_buffer.c: radv_cs_emit_draw_packet() (DRAW_INDEX_AUTO, count,
 *             DI_SRC_SEL_AUTO_INDEX), VGT_PRIMITIVE_TYPE through SET_UCONFIG_REG_INDEX index 1,
 *             gfx10_emit_ge_cntl(), radv_emit_primitive_restart() (SQ_NON_EVENT first:
 *             has_prim_restart_sync_bug on GFX10), VGT_FLUSH when the last VGT shader changes
 *             from NGG (or none) to legacy (has_vgt_flush_ngg_legacy_bug on GFX10)
 *   [M-INST]  mesa radv_cmd_buffer.c (sdk/PROPOSAL-instancing.md): PKT3(PKT3_NUM_INSTANCES, 0, 0) +
 *             the count before a draw, only when it changed (last_num_instances, -1 at the start);
 *             radv_emit_userdata_vertex_internal(): base vertex then start instance, one SET_SH_REG
 *             (gfx1013 drm-shim: tests/perf/radv_ref/inst_*_ibs.txt)
 *   [K-ENUM]  linux drivers/gpu/drm/amd/include/navi10_enum.h: VGT_FLUSH 0x24, SQ_NON_EVENT 0x26
 *
 * Depth (Phase 3 step 3, sdk/PROPOSAL-depth.md, option A approved 2026-11-05): a depth target
 * object (GNM DepthRenderTarget) and a depth-control object (GNM DepthStencilControl), no HTILE
 * yet, no stencil. Reference: tests/graphics/radv_ref/tri_depth* (RADV_DEBUG=nohiz).
 *   [A-Z]     mesa src/amd/addrlib/src/gfx10/gfx10addrlib.cpp ValidateSwModeParams() (no linear
 *             depth), HwlGetPreferredSurfaceSetting() (depth: Gfx10ZSwModeMask = 64KB_Z_X |
 *             VAR_Z_X); RADV picks 64KB_Z_X (SW_MODE 24). One level = 64 KiB blocks of 128x128
 *             (4 B) / 256x128 (2 B) pixels, base 64 KiB aligned (radv_ref/tri_depth_sizes.txt)
 *   [M-DS]    mesa src/amd/common/ac_descriptors.c ac_init_gfx9_ds_surface(),
 *             ac_set_mutable_ds_surface_fields(); radv_image_view.c radv_initialise_ds_surface();
 *             radv_cmd_buffer.c radv_gfx6_emit_fb_ds_state() (GFX10 order),
 *             radv_gfx6_emit_null_ds_state(), radv_emit_depth_stencil_state(),
 *             radv_emit_depth_bias_state() (PA_SU_POLY_OFFSET_DB_FMT_CNTL per format)
 *
 * HTILE (sdk/PROPOSAL-htile.md, approved 2026-11-05: 1A 2A 3A 4A 5A): a separate buffer the depth
 * target points at, two of RADV's modes, the fast clear by CP DMA fill of RADV's HTILE words, the
 * fast-clear value fixed in the target. Reference: tests/graphics/radv_ref/htile_* (RADV's default HTILE).
 *   [A-HT]    mesa src/amd/addrlib/src/gfx10/gfx10addrlib.cpp HwlComputeHtileInfo(): one level,
 *             64KB_Z_X, pipe-aligned: size = ceil(w / meta w) * ceil(h / meta h) * meta block,
 *             base aligned to max(meta block, 1 << (pipesLog2 + 11)); the meta block measured by
 *             `texc --depth-layout` (tests/graphics/desc_ref/depth_layout.txt): 1024x512 px, 32 KiB, the
 *             same for D16 and D32 and both modes; alignment 32 KiB
 *   [M-HT]    mesa src/amd/common/ac_descriptors.h ac_htile_dword, HTILE_Z_* / HTILE_ZS_* words;
 *             ac_descriptors.c ac_init_gfx9_ds_surface() (htile_enabled), ac_get_decompress_on_z_planes(),
 *             ac_set_mutable_ds_surface_fields(); radv_image.h radv_image_tile_stencil_disabled(),
 *             radv_get_htile_initial_value(); meta/radv_meta_clear.c radv_get_htile_fast_clear_value(),
 *             radv_can_fast_clear_depth(); radv_cmd_buffer.c radv_update_zrange_precision(),
 *             radv_update_tc_compat_zrange_metadata(); ac_gpu_info.c
 *             has_htile_tc_z_clear_bug_without_stencil / _with_stencil (gfx1013: both)
 *   [M-SYNC]  RADV's sequence around an HTILE fill (radv_ref/htile_tc_clear1_ibs.txt; radv_cs.c):
 *             EVENT_WRITE FLUSH_AND_INV_DB_META, RELEASE_MEM FLUSH_AND_INV_DB_DATA_TS + WAIT_REG_MEM
 *             (the DB idle), PFP_SYNC_ME; the fill; FLUSH_AND_INV_DB_META again before the draw
 */
#ifndef ARIEL_DRAW_H
#define ARIEL_DRAW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ariel/compute.h"
#include "ariel/gfx.h"

/* ---- packets [K-NVD] ---- */
#define PM4_OP_CLEAR_STATE              0x12u
#define PM4_OP_CONTEXT_CONTROL          0x28u
#define PM4_OP_DRAW_INDEX_AUTO          0x2Du
#define PM4_OP_NUM_INSTANCES            0x2Fu
#define PM4_OP_SET_CONTEXT_REG          0x69u
#define PM4_OP_SET_UCONFIG_REG          0x79u
#define PM4_OP_SET_UCONFIG_REG_INDEX    0x7Au
#define ARIEL_CONTEXT_REG_BASE          0x28000u        /* [M-REG] = 0xa000 dwords [K-NVD] */
#define ARIEL_CONTEXT_REG_END           0x29000u        /* [K-NVD] END 0xa400 dwords */
#define ARIEL_UCONFIG_REG_BASE          0x30000u        /* [M-REG] = 0xc000 dwords [K-NVD] */
#define ARIEL_UCONFIG_REG_END           0x40000u        /* mesa sid.h CIK_UCONFIG_REG_END */
#define CONTEXT_CONTROL_UPDATE          (1u << 31)      /* [M-CC] both dwords, as [K-CS] */
#define ARIEL_EVENT_VGT_FLUSH           0x24u           /* [K-ENUM] */
#define ARIEL_EVENT_SQ_NON_EVENT        0x26u           /* [K-ENUM] */
#define DI_SRC_SEL_AUTO_INDEX           2u              /* [M-G10] VGT_DRAW_INITIATOR.SOURCE_SELECT */

/* ---- primitive types [M-G10] VGT_DI_PRIM_TYPE, VGT_GS_OUTPRIM_TYPE ---- */
#define ARIEL_PRIM_TRILIST              4u
#define VGT_GS_OUTPRIM_TRISTRIP         2u

/* ---- SH registers [M-G10] ---- */
#define R_SPI_SHADER_PGM_RSRC4_PS       0xB004u
#define R_SPI_SHADER_PGM_RSRC3_PS       0xB01Cu
#define R_SPI_SHADER_PGM_LO_PS          0xB020u         /* then HI, RSRC1, RSRC2 */
#define R_SPI_SHADER_USER_DATA_PS_0     0xB030u
#define R_SPI_SHADER_REQ_CTRL_PS        0xB0C0u
#define R_SPI_SHADER_USER_ACCUM_PS_0    0xB0C8u         /* .. _3 */
#define R_SPI_SHADER_PGM_RSRC4_VS       0xB104u
#define R_SPI_SHADER_PGM_RSRC3_VS       0xB118u         /* then SPI_SHADER_LATE_ALLOC_VS */
#define R_SPI_SHADER_PGM_LO_VS          0xB120u         /* then HI, RSRC1, RSRC2 */
#define R_SPI_SHADER_USER_DATA_VS_0     0xB130u
#define R_SPI_SHADER_REQ_CTRL_VS        0xB1C0u
#define R_SPI_SHADER_USER_ACCUM_VS_0    0xB1C8u         /* .. _3 */
/* the NGG vertex shader (gfx.h [M-G10]): the merged ES + GS stage */
#define R_SPI_SHADER_PGM_RSRC4_GS       0xB204u
#define R_SPI_SHADER_PGM_RSRC3_GS       0xB21Cu
#define R_SPI_SHADER_PGM_RSRC1_GS       0xB228u         /* then RSRC2_GS */
#define R_SPI_SHADER_USER_DATA_GS_0     0xB230u
#define R_SPI_SHADER_PGM_LO_ES          0xB320u         /* then HI_ES */
#define ARIEL_GFX_MAX_USER_SGPRS        16u             /* USER_DATA_*_0.._15 */

/* ---- CONTEXT registers [M-G10] (the ones whose values are computed) ---- */
#define R_PA_SC_SCREEN_SCISSOR_BR       0x28034u
#define R_DB_RMI_L2_CACHE_CONTROL       0x2807Cu
#define R_PA_SC_WINDOW_SCISSOR_TL       0x28204u        /* then _BR */
#define R_PA_SU_HARDWARE_SCREEN_OFFSET  0x28234u
#define R_CB_SHADER_MASK                0x2823Cu
#define R_PA_SC_VPORT_SCISSOR_0_TL      0x28250u        /* then _BR */
#define R_PA_SC_VPORT_ZMIN_0            0x282D0u        /* then ZMAX_0 */
#define R_CB_RMI_GL2_CACHE_CONTROL      0x28410u
#define R_PA_CL_VPORT_XSCALE            0x2843Cu        /* XOFFSET, YSCALE, YOFFSET, ZSCALE, ZOFFSET */
#define R_SPI_PS_INPUT_CNTL_0           0x28644u        /* .. _31 0x286C0 */
#define R_SPI_VS_OUT_CONFIG             0x286C4u
#define R_SPI_PS_INPUT_ENA              0x286CCu
#define R_SPI_PS_INPUT_ADDR             0x286D0u
#define R_SPI_PS_IN_CONTROL             0x286D8u
#define R_SPI_BARYC_CNTL                0x286E0u
#define R_SPI_SHADER_IDX_FORMAT         0x28708u
#define R_SPI_SHADER_POS_FORMAT         0x2870Cu
#define R_SPI_SHADER_Z_FORMAT           0x28710u        /* then SPI_SHADER_COL_FORMAT */
#define R_DB_SHADER_CONTROL             0x2880Cu
#define R_PA_CL_VS_OUT_CNTL             0x2881Cu
#define R_GE_MAX_OUTPUT_PER_SUBGROUP     0x287FCu
#define R_VGT_GS_ONCHIP_CNTL            0x28A44u
#define R_VGT_GS_OUT_PRIM_TYPE          0x28A6Cu
#define R_VGT_PRIMITIVEID_EN            0x28A84u
#define R_GE_NGG_SUBGRP_CNTL            0x28B4Cu
#define R_VGT_SHADER_STAGES_EN          0x28B54u
#define R_VGT_GS_INSTANCE_CNT           0x28B90u
#define R_PA_CL_GB_VERT_CLIP_ADJ        0x28BE8u        /* VERT_DISC, HORZ_CLIP, HORZ_DISC */
#define R_PA_SC_SHADER_CONTROL          0x28C40u
#define R_PA_SC_BINNER_CNTL_0           0x28C44u
#define R_PA_SC_BINNER_CNTL_1           0x28C48u
#define R_CB_COLOR0_BASE                0x28C60u        /* .. FMASK_SLICE 0x28C88: 11 registers */
#define R_CB_COLOR0_DCC_BASE            0x28C94u
#define R_CB_COLOR0_BASE_EXT            0x28E40u
#define R_CB_COLOR0_CMASK_BASE_EXT      0x28E60u
#define R_CB_COLOR0_FMASK_BASE_EXT      0x28E80u
#define R_CB_COLOR0_DCC_BASE_EXT        0x28EA0u
#define R_CB_COLOR0_ATTRIB2             0x28EC0u
#define R_CB_COLOR0_ATTRIB3             0x28EE0u
#define R_DB_RENDER_CONTROL             0x28000u
#define R_DB_DEPTH_VIEW                 0x28008u
#define R_DB_RENDER_OVERRIDE2           0x28010u
#define R_DB_HTILE_DATA_BASE            0x28014u
#define R_DB_DEPTH_CLEAR                0x2802Cu
#define R_DB_DEPTH_SIZE_XY              0x2801Cu
#define R_DB_DEPTH_INFO                 0x2803Cu        /* DB_RESERVED_REG_2 in gfx10.json; then
							   DB_Z_INFO, DB_STENCIL_INFO, Z_READ, STENCIL_READ,
							   Z_WRITE, STENCIL_WRITE _BASE */
#define R_DB_Z_INFO                     0x28040u
#define R_DB_Z_READ_BASE_HI             0x28068u        /* then STENCIL_READ, Z_WRITE, STENCIL_WRITE, HTILE _HI */
#define R_DB_DEPTH_CONTROL              0x28800u
#define R_DB_HTILE_SURFACE              0x28ABCu
#define R_PA_SU_POLY_OFFSET_DB_FMT_CNTL 0x28B78u
/* ---- UCONFIG registers [M-G10] ---- */
#define R_VGT_PRIMITIVE_TYPE            0x30908u
#define R_GE_MULTI_PRIM_IB_RESET_EN     0x3092Cu
/* [M-TESS] the tessellation rings (mesa gfx10.json: 0x30938 VGT_TF_RING_SIZE, 0x3093C
 * VGT_HS_OFFCHIP_PARAM, 0x30940 VGT_TF_MEMORY_BASE, 0x30984 VGT_TF_MEMORY_BASE_HI) */
#define R_VGT_TF_RING_SIZE              0x30938u
#define R_VGT_HS_OFFCHIP_PARAM          0x3093Cu
#define R_VGT_TF_MEMORY_BASE            0x30940u
#define R_VGT_TF_MEMORY_BASE_HI         0x30984u
#define R_GE_CNTL                       0x3096Cu
#define R_GE_PC_ALLOC                   0x30980u
#define R_GE_USER_VGPR_EN               0x30988u

/* ---- fields [M-G10] ---- */
#define SCISSOR_X(x)                    ((uint32_t)(x) & 0x7FFFu)       /* TL_X / BR_X [14:0] */
#define SCISSOR_Y(y)                    (((uint32_t)(y) & 0x7FFFu) << 16)
#define SCISSOR_WINDOW_OFFSET_DISABLE   (1u << 31)
#define SCREEN_SCISSOR_X(x)             ((uint32_t)(x) & 0xFFFFu)       /* [15:0] */
#define SCREEN_SCISSOR_Y(y)             (((uint32_t)(y) & 0xFFFFu) << 16)
#define HW_SCREEN_OFFSET_X(x)           ((uint32_t)(x) & 0x1FFu)        /* in 16-pixel units */
#define HW_SCREEN_OFFSET_Y(y)           (((uint32_t)(y) & 0x1FFu) << 16)
#define ATTRIB2_MIP0_HEIGHT(h)          ((uint32_t)(h) & 0x3FFFu)
#define ATTRIB2_MIP0_WIDTH(w)           (((uint32_t)(w) & 0x3FFFu) << 14)
#define ATTRIB3_RESOURCE_TYPE(t)        (((uint32_t)(t) & 0x3u) << 24)  /* 1 = 2D */
#define ATTRIB3_CMASK_PIPE_ALIGNED      (1u << 26)
#define ATTRIB3_RESOURCE_LEVEL(l)       (((uint32_t)(l) & 0x7u) << 27)
#define VS_OUT_CONFIG_EXPORT_COUNT(n)   (((uint32_t)(n) & 0x1Fu) << 1)
#define VS_OUT_CONFIG_NO_PC_EXPORT      (1u << 7)
#define PS_INPUT_CNTL_OFFSET(o)         ((uint32_t)(o) & 0x3Fu)         /* [5:0]; 0x20 = no parameter */
#define PS_INPUT_CNTL_DEFAULT_VAL(v)    (((uint32_t)(v) & 0x3u) << 8)   /* 0 = (0, 0, 0, 0) */
#define PS_INPUT_CNTL_FLAT_SHADE        (1u << 10)
#define PS_INPUT_CNTL_USE_DEFAULT       0x20u
#define POS_FORMAT_4COMP                4u                              /* SPI_SHADER_4COMP */
#define RSRC3_VS_CU_EN(m)               ((uint32_t)(m) & 0xFFFFu)       /* the same field in RSRC3_GS */
#define RSRC4_GS_CU_EN(m)               ((uint32_t)(m) & 0xFFFFu)
#define RSRC4_GS_LATE_ALLOC(n)          (((uint32_t)(n) & 0x7Fu) << 16)
#define RSRC3_WAVE_LIMIT(w)             (((uint32_t)(w) & 0x3Fu) << 16)
#define GE_PC_ALLOC_OVERSUB_EN          (1u << 0)
#define GE_PC_ALLOC_NUM_PC_LINES(n)     (((uint32_t)(n) & 0x3FFu) << 1)
#define BINNER1_MAX_ALLOC_COUNT(n)      ((uint32_t)(n) & 0xFFFFu)
#define BINNER1_MAX_PRIM_PER_BATCH(n)   (((uint32_t)(n) & 0xFFFFu) << 16)
#define CACHE_LRU_WR 0u                 /* WritePolicy */
#define CACHE_STREAM 1u
#define CACHE_LRU_RD 0u                 /* ReadPolicy */
#define CACHE_NOA    1u

/* ---- color targets ---- */
#define ARIEL_COLOR_R8G8B8A8_UNORM      1u      /* bytes R, G, B, A in memory */
#define ARIEL_COLOR_B8G8R8A8_UNORM      2u      /* bytes B, G, R, A: the scanout's DRM XRGB8888 order */
#define CB_INFO_COMP_SWAP(s)            (((uint32_t)(s) & 0x3u) << 11) /* [M-G10] SurfaceSwap */
#define SWAP_STD                        0u
#define SWAP_ALT                        1u      /* [M-FMT] ac_translate_colorswap(): ZYXW (BGRA) */
#define ARIEL_CB_BASE_ALIGN             256u    /* [M-LIN] */
#define ARIEL_CB_MAX_DIM                16384u  /* MIP0_WIDTH / HEIGHT are 14 bits (size - 1) */
#define ARIEL_CB_MAX_SLOTS              1u      /* step 1 */

/* The device facts the graphics state depends on, from the kernel's device info [M-INFO]. */
struct ariel_gfx_device {
	unsigned num_se, sa_per_se, num_cu;
	unsigned min_good_cu_per_sa;
	unsigned num_rb;                /* render backends (num_rb_pipes) */
	unsigned pc_lines;              /* parameter cache lines (1024 on gfx1013) */
};
/* 0 on success; -1 if the device is not GFX10 (the values below are GFX10's); -2 (the reason on
 * stderr) if its per-SA CU bitmap has an SA with no CU or an odd count, or does not sum to
 * cu_active_number. Computed once per device open: the CU count changes only at boot (patch 0005's
 * read-only module parameter). */
int ariel_gfx_device_init(struct ariel_gfx_device *g, const struct ariel_device *dev);

/* A loaded vertex shader: code address and every register it programs. hw_stage (gfx.h) says which
 * hardware stage the code was compiled for, and so which registers ariel_cmd_set_vs() writes:
 *   NGG (the PS5's geometry path, .asb v6): the code address in SPI_SHADER_PGM_LO / HI_ES, RSRC1..4
 *     and the user data in the GS registers, and the registers the blob carries (ngg[]);
 *   legacy (.asb v3..v5, the bring-up path): the VS registers.
 * The game uses one VS object and the same calls for both, as a PS5 title sets its vertex shader. */
struct ariel_vs {
	uint64_t va;                    /* 256-byte aligned */
	uint32_t code_bytes;
	uint32_t hw_stage;              /* ARIEL_VS_HW_LEGACY / ARIEL_VS_HW_NGG */
	uint32_t rsrc1, rsrc2;          /* SPI_SHADER_PGM_RSRC1/2_VS, or _GS for NGG (gfx.h) */
	uint32_t rsrc3, late_alloc;     /* SPI_SHADER_PGM_RSRC3_VS / _GS; SPI_SHADER_LATE_ALLOC_VS (legacy) */
	uint32_t ngg[ARIEL_NGG_NUM_REGS];       /* NGG: the blob's registers (enum ariel_ngg_reg), with
					   GE_PC_ALLOC and RSRC4_GS the device's (ariel_vs_init()) */
	uint32_t user_data_reg;         /* register of user entry 0: SPI_SHADER_USER_DATA_VS_0 or _GS_0 */
	int ngg_lds_layout_sgpr;        /* NGG: the NGG_LDS_LAYOUT user SGPR (set_vs writes it 0); else -1 */
	uint32_t ge_pc_alloc;
	uint32_t spi_vs_out_config, spi_shader_pos_format, pa_cl_vs_out_cntl;
	uint32_t param_mask;            /* generic locations written; parameter i = the i-th set bit */
	unsigned user_sgprs;
	struct ariel_cs_abi abi;        /* argument block -> the user data registers from user_data_reg */
	struct ariel_vertex_layout vi;  /* the vertex input the code fetches (gfx.h; none: num_attribs 0) */
	int vertex_offset_sgpr;         /* the VERTEX_OFFSET user SGPR, -1 if the VS has none */
	int start_instance_sgpr;        /* the START_INSTANCE user SGPR, -1 if the VS has none */
};

/* A loaded pixel shader. */
struct ariel_ps {
	uint64_t va;
	uint32_t code_bytes;
	uint32_t rsrc1, rsrc2;
	uint32_t spi_ps_input_ena, spi_ps_input_addr, spi_ps_in_control, spi_baryc_cntl;
	uint32_t spi_shader_z_format, spi_shader_col_format;
	uint32_t cb_shader_mask, db_shader_control, pa_sc_shader_control;
	uint32_t input_mask, flat_mask; /* generic locations read (input i = the i-th set bit), flat ones */
	unsigned user_sgprs;
	struct ariel_cs_abi abi;        /* argument block -> SPI_SHADER_USER_DATA_PS_0.. */
};

/* ---- the vertex buffer table (Phase 3 step 5, sdk/PROPOSAL-cube.md 1A) ----
 * A VS that fetches attributes reads binding b's V# at byte 16 * b of its vertex buffer table
 * (RADV: desc_index * 16 in the table at user SGPR AC_UD_VS_VERTEX_BUFFERS; the PS5's vertex
 * buffer table). The game allocates the table (16 * vs->vi.num_bindings bytes) in a va32 heap
 * and puts its 64-bit address in the VS's argument block (user entry VB_TABLE32). This writes one
 * V# (ariel_desc_vertex_buffer()) at binding b. Refused (-1): b is not a binding of the VS, or the
 * V#'s stride is not the one the attributes were laid out for (vs->vi.stride[b]). */
int ariel_vertex_table_put(void *table, const struct ariel_vs *vs, unsigned binding, const struct ariel_buffer_desc *d);

/* Pure: the registers of a checked VS / PS description whose code is (or will be) at 'va'. */
int ariel_vs_init(struct ariel_vs *vs, const struct ariel_gfx_device *g,
		  const struct ariel_gfx_shader_desc *d, uint64_t va, char *err, size_t errsz);
int ariel_ps_init(struct ariel_ps *ps, const struct ariel_gfx_shader_desc *d, uint64_t va,
		  char *err, size_t errsz);

/* Parse an .asb blob (VS: v3..v5 legacy, v6 NGG; PS: v3 / v4), check its stage and target, copy the
 * code (with the prefetch padding, as compute) into 'heap', and compute the registers. An NGG blob's
 * device-dependent registers (RSRC4_GS late alloc, GE_PC_ALLOC) are 0 in the blob and filled from
 * this device by ariel_vs_init() (sdk/PROPOSAL-ngg-late-alloc.md). 0 on success. */
int ariel_vs_load_blob(struct ariel_vs *vs, const struct ariel_device *dev, struct ariel_heap *heap,
		       const void *blob, size_t size, char *err, size_t errsz);
int ariel_ps_load_blob(struct ariel_ps *ps, const struct ariel_device *dev, struct ariel_heap *heap,
		       const void *blob, size_t size, char *err, size_t errsz);

/* A color target, described once (GNM RenderTarget). Linear: the row pitch is not free on
 * GFX10, it is width aligned to 64 pixels (256 bytes) [M-LIN]; pitch_bytes returns it.
 * The address is the one the heap gave: canonical (ariel_va_canonical(), heap.h), any other value
 * is refused ("address 0x... is not a canonical 48-bit GPU address"). Its low 48 bits are encoded
 * as RADV does, [M-CB] ac_descriptors.c ac_set_mutable_cb_surface_fields(): cb_color_base =
 * va >> 8 (64-bit; CMASK and FMASK the same without those surfaces); radv_cmd_buffer.c
 * radv_gfx6_emit_fb_color_state(), GFX10: CB_COLOR0_BASE = its low 32 bits, CB_COLOR0_BASE_EXT /
 * _CMASK_BASE_EXT / _FMASK_BASE_EXT = S_028E40_BASE_256B(cb_color_base >> 32), the 8-bit field
 * BASE_256B [7:0] [M-G10] = va bits 47..40. */
struct ariel_color_target_desc {
	uint64_t va;                    /* 256-byte aligned, canonical */
	uint32_t width, height;         /* 1..16384 */
	uint32_t format;                /* ARIEL_COLOR_* */
};
struct ariel_color_target {
	uint32_t width, height, pitch_bytes;
	uint64_t size_bytes;            /* pitch_bytes * height */
	uint32_t cb[11];                /* CB_COLOR0_BASE .. CB_COLOR0_FMASK_SLICE */
	uint32_t dcc_base, base_ext, cmask_base_ext, fmask_base_ext, dcc_base_ext;
	uint32_t attrib2, attrib3;
};
int ariel_color_target_init(struct ariel_color_target *rt, const struct ariel_color_target_desc *d,
			    char *err, size_t errsz);

/* ---- depth targets [A-Z] [M-DS] ---- */
#define ARIEL_DEPTH_D32_FLOAT           1u      /* DB_Z_INFO.FORMAT Z_32_FLOAT */
#define ARIEL_DEPTH_D16_UNORM           2u      /* Z_16 */
#define ARIEL_DEPTH_ALIGN               65536u  /* one 64 KiB Z block */
#define ARIEL_DEPTH_MAX_DIM             16384u  /* DB_DEPTH_SIZE_XY X_MAX / Y_MAX: 14 bits (size - 1) */
#define DB_Z_FORMAT_16                  1u
#define DB_Z_FORMAT_32_FLOAT            3u
#define DB_SW_MODE_64KB_Z_X             24u
#define DB_Z_INFO_FORMAT(f)             ((uint32_t)(f) & 0x3u)
#define DB_Z_INFO_SW_MODE(m)            (((uint32_t)(m) & 0x1Fu) << 4)
#define DB_Z_INFO_ZRANGE_PRECISION      (1u << 31)
#define DB_Z_INFO_ITERATE_FLUSH         (1u << 11)      /* [M-G10] DB_Z_INFO / DB_STENCIL_INFO [11] */
#define DB_Z_INFO_DECOMPRESS_ON_N_ZPLANES(n) (((uint32_t)(n) & 0xFu) << 23)
#define DB_Z_INFO_TILE_SURFACE_ENABLE   (1u << 29)
#define DB_STENCIL_INFO_ITERATE_FLUSH   (1u << 11)
#define DB_STENCIL_INFO_TILE_STENCIL_DISABLE (1u << 29)
#define DB_HTILE_SURFACE_FULL_CACHE     (1u << 1)       /* [M-G10] */
#define DB_HTILE_SURFACE_PIPE_ALIGNED   (1u << 18)
#define DB_DEPTH_INFO_RESOURCE_LEVEL(l) (((uint32_t)(l) & 0xFu) << 28)
#define DB_DEPTH_VIEW_STENCIL_READ_ONLY (1u << 25)
#define DB_RC_STENCIL_COMPRESS_DISABLE  (1u << 5)
#define DB_RC_DEPTH_COMPRESS_DISABLE    (1u << 6)
#define DB_SIZE_X_MAX(x)                ((uint32_t)(x) & 0x3FFFu)
#define DB_SIZE_Y_MAX(y)                (((uint32_t)(y) & 0x3FFFu) << 16)
#define POLY_OFFSET_NEG_NUM_DB_BITS(n)  ((uint32_t)(n) & 0xFFu)
#define POLY_OFFSET_DB_IS_FLOAT_FMT     (1u << 8)

/* A depth target, described once (GNM DepthRenderTarget). GFX10 depth is never linear: the
 * surface is 64KB_Z_X, so the CPU cannot address pixel (x, y) in it [A-Z]. No HTILE, no stencil.
 * The address follows the color target's rule: canonical, any other value refused, the low 48
 * bits encoded as RADV does, [M-DS] ac_descriptors.c ac_init_gfx9_ds_surface(): db_depth_base =
 * va >> 8, db_stencil_base = (va + stencil_offset) >> 8 (64-bit; the offset is 0 without a
 * stencil plane); radv_cmd_buffer.c radv_gfx6_emit_fb_ds_state(), GFX10: DB_Z_READ_BASE /
 * DB_STENCIL_READ_BASE / DB_Z_WRITE_BASE / DB_STENCIL_WRITE_BASE = the low 32 bits, the four
 * _BASE_HI = S_028068_BASE_HI(base >> 32), the 8-bit field BASE_HI [7:0] [M-G10] = va bits
 * 47..40; DB_HTILE_DATA_BASE and its _HI are 0 without HTILE. */
/* HTILE modes (sdk/PROPOSAL-htile.md 2A), each what RADV picks for the same use [M-HT]:
 *   TEXTURE     TC-compatible (RADV: a SAMPLED depth image): the texture unit reads the compressed
 *               surface (ariel_desc_image_from_depth()); on gfx1013 the Z/S encoding with
 *               TILE_STENCIL_DISABLE 0 and ZRANGE_PRECISION from the fast-clear value (the TC Z
 *               clear bug); fast clear only to 0.0 or 1.0 (radv_is_fast_clear_depth_allowed())
 *   DEPTH_ONLY  not TC-compatible (RADV: a depth image without SAMPLED): the Z-only encoding
 *               (TILE_STENCIL_DISABLE 1), any fast-clear value in [0, 1], cannot be sampled */
#define ARIEL_HTILE_NONE                0u
#define ARIEL_HTILE_TEXTURE             1u
#define ARIEL_HTILE_DEPTH_ONLY          2u
#define ARIEL_HTILE_ALIGN               32768u  /* [A-HT] */
#define ARIEL_HTILE_BLOCK_W             1024u   /* [A-HT] pixels per meta block */
#define ARIEL_HTILE_BLOCK_H             512u
#define ARIEL_HTILE_BLOCK_BYTES         32768u
/* After addrlib's HTILE the SDK keeps one dword it waits on before an HTILE fill ([M-SYNC]: RADV
 * waits on a dword of its own, and keeps 12 bytes of its metadata after its HTILE). Counted in
 * what ariel_depth_target_htile_layout() reports. */
#define ARIEL_HTILE_SYNC_BYTES          256u

struct ariel_depth_target_desc {
	uint64_t va;                    /* ARIEL_DEPTH_ALIGN aligned, canonical */
	uint32_t width, height;         /* 1..16384 */
	uint32_t format;                /* ARIEL_DEPTH_* */
	uint32_t htile;                 /* ARIEL_HTILE_* (NONE: the target of step 3, unchanged) */
	uint64_t htile_va;              /* ARIEL_HTILE_ALIGN aligned, canonical: the allocation of
					   ariel_depth_target_htile_layout() */
	float clear_depth;              /* the fast-clear value in [0, 1] (TEXTURE: 0.0 or 1.0), fixed
					   (PROPOSAL 4A): DB_DEPTH_CLEAR and ZRANGE_PRECISION */
};
struct ariel_depth_target {
	uint64_t va;
	uint32_t width, height, format;
	uint32_t block_w, block_h;      /* 128x128 (D32), 256x128 (D16) */
	uint64_t size_bytes;            /* the allocation; also what the clear fills */
	uint32_t db_render_control, db_depth_view, db_depth_size_xy;
	uint32_t db_depth_info, db_z_info, db_stencil_info;
	uint32_t base, base_hi;         /* va >> 8, va >> 40: Z and stencil, read and write */
	uint32_t pa_su_poly_offset_db_fmt_cntl;
	/* HTILE (all 0 with ARIEL_HTILE_NONE) */
	uint32_t htile;
	uint64_t htile_va;
	uint64_t htile_bytes;           /* addrlib's HTILE: what the fills write */
	uint64_t htile_sync_va;         /* htile_va + htile_bytes: the SDK's wait dword */
	float clear_depth;
	uint32_t db_htile_data_base, db_htile_data_base_hi, db_htile_surface, db_depth_clear;
	uint32_t htile_init_word;       /* "uncompressed, Z range [0, 1]" [M-HT] */
	uint32_t htile_clear_word;      /* "cleared to clear_depth" [M-HT] */
};
/* Size and alignment to allocate before describing the target (GNM: the init reports them).
 * 0 on success, -1 for an unknown format or size. */
int ariel_depth_target_layout(uint32_t format, uint32_t width, uint32_t height, uint64_t *size_bytes,
			      uint32_t *align_bytes);
/* The HTILE buffer's size and alignment (both modes, both formats): addrlib's HTILE [A-HT] plus
 * ARIEL_HTILE_SYNC_BYTES; *htile_bytes (may be NULL) gets addrlib's part alone. 0 / -1. */
int ariel_depth_target_htile_layout(uint32_t width, uint32_t height, uint64_t *size_bytes,
				    uint32_t *align_bytes, uint64_t *htile_bytes);
int ariel_depth_target_init(struct ariel_depth_target *dt, const struct ariel_depth_target_desc *d,
			    char *err, size_t errsz);

/* The depth test (GNM DepthStencilControl), depth only in step 3. Compare functions are the
 * hardware's CompareFrag values [M-G10]. */
#define ARIEL_COMPARE_NEVER             0u
#define ARIEL_COMPARE_LESS              1u
#define ARIEL_COMPARE_EQUAL             2u
#define ARIEL_COMPARE_LEQUAL            3u
#define ARIEL_COMPARE_GREATER           4u
#define ARIEL_COMPARE_NOTEQUAL          5u
#define ARIEL_COMPARE_GEQUAL            6u
#define ARIEL_COMPARE_ALWAYS            7u
struct ariel_depth_control {
	uint32_t db_depth_control;
};
/* test off = the default state's value (everything ALWAYS, nothing enabled), whatever 'write'
 * and 'func' say: the DB only writes depth with the test on. */
void ariel_depth_control_init(struct ariel_depth_control *c, bool test, bool write, uint32_t func);

/* ---- recording ---- */

/* CONTEXT_CONTROL + CLEAR_STATE + RADV's GFX10 preamble + the step 1 fixed-function state
 * (depth / stencil off, blending off with RGBA writes to MRT0 and SX_MRT0..7_BLEND_OPT 0, no
 * culling, legacy VS stages,
 * VGT_FLUSH for the NGG -> legacy switch). Once per command buffer, before any other draw
 * state. It is ariel_cmd_gfx_system_preamble(cb, g, NULL) with the fixed-function state written
 * before the preamble's closing events. */
bool ariel_cmd_gfx_default_state(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g);

/* The tessellation rings the system writes for a title (sceAgcDriverSetTFRing and
 * sceAgcDriverSetHsOffchipParam on the PS5): the TF ring's GPU address, 256-byte aligned and
 * below 2^48, its size in bytes (a multiple of 4, at most 0xFFFF dwords: VGT_TF_RING_SIZE.SIZE),
 * and VGT_HS_OFFCHIP_PARAM as written (OFFCHIP_BUFFERING bits 0-8, OFFCHIP_GRANULARITY 9-10 on
 * GFX10.1). */
struct ariel_tess_rings {
	uint64_t tf_base;
	uint32_t tf_size;
	uint32_t hs_offchip_param;
};
/* What every user of the GFX ring writes first, and nothing a program could choose
 * (sdk/PROPOSAL-title-submit.md, 1A and 3A): CONTEXT_CONTROL + CLEAR_STATE + RADV's GFX10
 * preamble (the RMI cache controls, PA_SC_BINNER_CNTL_1, the SH / context / uconfig preamble
 * registers, and its compute half: the CU masks and the dispatch registers a title does not write,
 * ariel_cmd_compute_system_preamble(), compute.h), then, when 'tf' is given, the tessellation rings ([M-TESS] ac_emit_cp_tess_rings),
 * then the title's initial context (92 context registers at the version 11 defaults Ariel's libSceAgc
 * hands out, not measured on a console: research/clean-room/agc-defaults.md section 7;
 * sdk/src/initial_ctx.h; not in ariel_cmd_gfx_default_state()),
 * then SQ_NON_EVENT, GE_MULTI_PRIM_IB_RESET_EN 0 and VGT_FLUSH. The system's preamble before a
 * PS5 title's own command buffer, which writes the rest of its state itself. False (nothing
 * written) for a 'tf' outside the limits above. */
bool ariel_cmd_gfx_system_preamble(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g,
				   const struct ariel_tess_rings *tf);
/* The vertex shader (GNM setVsShader). VGT_SHADER_STAGES_EN and GE_CNTL are not written here: they
 * belong to the primitive state (ariel_prim_state, as AGC's sceAgcCreatePrimState holds them), set
 * after the VS. A legacy VS after an NGG VS in the same command buffer needs the default state
 * again (its VGT_FLUSH is what the NGG -> legacy switch needs on GFX10), then its own primitive
 * state. */
bool ariel_cmd_set_vs(struct ariel_cmdbuf *cb, const struct ariel_vs *vs);
bool ariel_cmd_set_ps(struct ariel_cmdbuf *cb, const struct ariel_ps *ps);
/* The stage's argument block (exactly abi.arg_bytes) through its user-SGPR table. The VS's
 * VERTEX_OFFSET, START_INSTANCE and NGG_LDS_LAYOUT SGPRs are not part of the block: these writes
 * leave them alone. */
bool ariel_cmd_set_vs_args(struct ariel_cmdbuf *cb, const struct ariel_vs *vs, const void *args, size_t n);
bool ariel_cmd_set_ps_args(struct ariel_cmdbuf *cb, const struct ariel_ps *ps, const void *args, size_t n);
/* The base vertex (sdk/PROPOSAL-cube.md 3A): one SET_SH_REG of the VS's VERTEX_OFFSET SGPR, as RADV
 * writes its base vertex before each draw (radv_cmd_buffer.c radv_emit_userdata_vertex()). The fetch
 * index and gl_VertexIndex are VertexID + base_vertex (the hardware does not add it: RADV keeps
 * GE_INDX_OFFSET 0). A VS that has the SGPR must get it before its first draw (nothing else writes
 * it); false if the VS has none. The PS5's enbl_start_vertex_offset. */
bool ariel_cmd_set_vertex_offset(struct ariel_cmdbuf *cb, const struct ariel_vs *vs, uint32_t base_vertex);
/* The start instance (sdk/PROPOSAL-instancing.md 2A): one SET_SH_REG of the VS's START_INSTANCE SGPR
 * (RADV writes it with the base vertex before a draw, radv_emit_userdata_vertex_internal()). A
 * per-instance attribute is fetched at start_instance + InstanceID, gl_InstanceIndex reads the same
 * sum. A VS that has the SGPR must get it before its first draw; false if the VS has none. The
 * PS5's enbl_start_instance_offset. */
bool ariel_cmd_set_start_instance(struct ariel_cmdbuf *cb, const struct ariel_vs *vs, uint32_t start_instance);
/* The instance count (sdk/PROPOSAL-instancing.md 1A): the PS5's NUM_INSTANCES packet, its own call
 * as in a PS5 command buffer (level 3, Kyty: header 0xC0002F00, then the count); the same two dwords
 * RADV emits before a draw ([M-INST] radv_cmd_buffer.c: PKT3(PKT3_NUM_INSTANCES, 0, 0), count).
 * State: it holds for every later draw of this command buffer, and those draws then emit no
 * NUM_INSTANCES of their own; a command buffer that never sets it keeps the draws' NUM_INSTANCES 1.
 * count 0 is refused (Kyty reads 0 as 1; RADV never emits 0 for a draw it records). */
bool ariel_cmd_set_num_instances(struct ariel_cmdbuf *cb, uint32_t count);
/* Slot 0 only in step 1. Also sets the window and screen scissors to the target's extent (the
 * render area, as RADV at vkCmdBeginRendering). */
bool ariel_cmd_set_color_target(struct ariel_cmdbuf *cb, unsigned slot, const struct ariel_color_target *rt);
/* The depth target (NULL = none: RADV's "no depth / stencil" values, as the default state). The
 * render area stays the color target's. */
bool ariel_cmd_set_depth_target(struct ariel_cmdbuf *cb, const struct ariel_depth_target *dt);
bool ariel_cmd_set_depth_control(struct ariel_cmdbuf *cb, const struct ariel_depth_control *c);
/* Without HTILE: the whole surface (size_bytes, padding included) set to 'depth' in [0, 1]: D32 its
 * float bits, D16 round(depth * 65535) in both halves of each dword. A uniform value does not
 * depend on the swizzle. CP DMA with CP_SYNC, so later draws in the same submission see it.
 * With HTILE (PROPOSAL 3A), after [M-SYNC]'s wait for the DB: depth == the target's clear_depth is
 * the fast clear (only the HTILE, filled with htile_clear_word); any other value is a full clear
 * (the surface as above, the HTILE with htile_init_word). Then FLUSH_AND_INV_DB_META. */
bool ariel_cmd_clear_depth_target(struct ariel_cmdbuf *cb, const struct ariel_depth_target *dt, float depth);
/* The HTILE set to htile_init_word (RADV's layout transition from UNDEFINED), with [M-SYNC] around
 * it: once before the target's first use (a clear also leaves it valid). False without HTILE. */
bool ariel_cmd_init_depth_htile(struct ariel_cmdbuf *cb, const struct ariel_depth_target *dt);
/* The dword the clear writes (for checks). */
uint32_t ariel_depth_clear_word(uint32_t format, float depth);

/* ---- VS outputs -> PS inputs (Phase 3 step 4a, sdk/PROPOSAL-texture.md option A) ----
 * GNM's split: each blob says which locations it writes / reads; the game builds the table for a
 * (VS, PS) pair once (Gnm::generatePsShaderUsageTable) and writes it after the PS
 * (setPsShaderUsage). RADV computes the same words at draw time:
 *   [M-PSIN] radv_cmd_buffer.c radv_emit_ps_inputs(), input_mask_to_ps_inputs(),
 *            offset_to_ps_input(): entry i = the PS's i-th location L; OFFSET = rank of L among
 *            the VS's outputs (radv_shader_info.c radv_set_vs_output_param()), FLAT_SHADE unless
 *            interpolated; L not written by the VS: OFFSET 0x20, DEFAULT_VAL 0 = (0, 0, 0, 0) */
struct ariel_ps_inputs {
	unsigned n;                     /* = the PS's num_interp */
	uint32_t cntl[32];              /* SPI_PS_INPUT_CNTL_0..n-1 */
	uint32_t defaulted;             /* locations the PS reads and the VS does not write */
};
void ariel_ps_inputs_init(struct ariel_ps_inputs *t, const struct ariel_vs *vs, const struct ariel_ps *ps);
/* SPI_PS_INPUT_CNTL_0..n-1 (nothing if n == 0). After ariel_cmd_set_ps(), whenever the VS or the
 * PS changes: a PS with inputs drawn without it reads whatever table was left. */
bool ariel_cmd_set_ps_inputs(struct ariel_cmdbuf *cb, const struct ariel_ps_inputs *t);

/* Viewport 0, as VkViewport (y down, depth 0..1), plus the guard band computed from it. */
bool ariel_cmd_set_viewport(struct ariel_cmdbuf *cb, float x, float y, float w, float h, float zmin, float zmax);
/* Scissor 0, in pixels (exclusive bottom-right). */
bool ariel_cmd_set_scissor(struct ariel_cmdbuf *cb, unsigned x, unsigned y, unsigned w, unsigned h);
/* ---- the primitive state (sdk/PROPOSAL-prim-state.md, options 1A-5A, approved 2026-11-06) ----
 * The PS5's AGC builds a primitive state from the VS and the primitive type
 * (sceAgcCreatePrimState: context VGT_SHADER_STAGES_EN, VGT_GS_OUT_PRIM_TYPE; uconfig GE_CNTL,
 * GE_USER_VGPR_EN, VGT_PRIMITIVE_TYPE), the title sets it with the register-set calls, and its draw
 * call emits the draw alone (level 3, Kyty Graphics.cpp GraphicsCreatePrimState,
 * GraphicsDcbDrawIndexAuto). The SDK does the same: the object holds the five values, set once
 * where the state changes; the draws emit only NUM_INSTANCES (when needed) and the draw packet.
 * Why (tools/radv-compare/README/draw-cost.md, "Where the draw cost goes", run 20261106-161649-phase5-drawregs-1000):
 * rewriting VGT_PRIMITIVE_TYPE before every draw cost ~15.7 ns a draw, VGT_GS_OUT_PRIM_TYPE ~5.9 ns.
 * Values [M-DRAW]: the NGG VS's VGT_SHADER_STAGES_EN and GE_CNTL from its blob (as set_vs wrote them
 * before), the legacy VS's from the default state (VS_STAGE_REAL, GE_CNTL 0x00020080);
 * GE_USER_VGPR_EN 0 (the preamble's); VGT_GS_OUT_PRIM_TYPE TRISTRIP (triangles out); and
 * VGT_PRIMITIVE_TYPE through SET_UCONFIG_REG_INDEX index 1, RADV's GFX10 form (option 3A,
 * ac_cmdbuf_set_ucfg_reg_idx()). ARIEL_PRIM_TRILIST is the only type accepted. */
struct ariel_prim_state {
	uint32_t vgt_shader_stages_en, vgt_gs_out_prim_type;      /* context */
	uint32_t ge_cntl, ge_user_vgpr_en, vgt_primitive_type;    /* uconfig */
	uint32_t vs_hw_stage;                                     /* ARIEL_VS_HW_* it was built for */
};
/* false (p untouched) for a type other than ARIEL_PRIM_TRILIST or a VS of an unknown stage. */
bool ariel_prim_state_init(struct ariel_prim_state *p, const struct ariel_vs *vs, unsigned prim_type);
/* The five registers (sceAgcDcbSetCxRegistersIndirect + SetUcRegistersIndirect). After
 * ariel_cmd_gfx_default_state() (whose CLEAR_STATE forgets it) and ariel_cmd_set_vs(); again
 * whenever the VS changes stage or the primitive type changes. Refused (false, nothing recorded):
 * no VS set, or the object built for the other hardware stage than the last ariel_cmd_set_vs(). */
bool ariel_cmd_set_prim_state(struct ariel_cmdbuf *cb, const struct ariel_prim_state *p);

/* NUM_INSTANCES 1 unless ariel_cmd_set_num_instances() was recorded in this command buffer,
 * DRAW_INDEX_AUTO: the draw alone (the primitive state is set by ariel_cmd_set_prim_state()).
 * Refused (false): no primitive state since the default state, or one built for the other
 * hardware stage than the last VS (option 4A), count 0. A non-indexed draw overwrites
 * VGT_INDEX_TYPE (RADV: "non-indexed draws overwrite VGT_INDEX_TYPE", it forgets the index type):
 * after it, ariel_cmd_set_index_size() is needed again before a draw_index. */
bool ariel_cmd_draw_auto(struct ariel_cmdbuf *cb, unsigned vertex_count);

/* ---- indexed draws (Phase 3 step 5, sdk/PROPOSAL-cube.md; GNM setIndexSize + drawIndex) ----
 *   [M-IDX] mesa radv_cmd_buffer.c radv_emit_draw_registers(): the index type (VGT_INDEX_TYPE,
 *           UCONFIG 0x3090C, INDEX_TYPE [1:0] the only field on GFX10: VGT_INDEX_16 0,
 *           VGT_INDEX_32 1) is a SET_UCONFIG_REG_INDEX write, index 2, on GFX9+, and the INDEX_TYPE
 *           packet (sid.h PKT3_INDEX_TYPE 0x2A, "GFX6-8": PKT3(PKT3_INDEX_TYPE, 0, 0), then the
 *           index type) below GFX9;
 *           radv_cs_emit_draw_indexed_packet(): DRAW_INDEX_2 (sid.h 0x27) = MAX_SIZE, INDEX_BASE_LO,
 *           INDEX_BASE_HI, INDEX_COUNT, VGT_DRAW_INITIATOR DI_SRC_SEL_DMA (0)
 * The PS5 emits the same DRAW_INDEX_2 and sets the size with the INDEX_TYPE packet (level 3, Kyty
 * GraphicsDcbSetIndexSize: the header with count 0, then the index size). So does the SDK
 * (sdk/PROPOSAL-index-type.md, option A, decided 2026-11-05; pm4.h PM4_OP_INDEX_TYPE): on the
 * board's GFX10 CP the packet sets the size both ways and leaves the state of RADV's register
 * write (run 20261105-123435-phase3-idxtype). tests/graphics/draw_ib_test reads the packet as a write of
 * VGT_INDEX_TYPE and compares the value with RADV's; the packet form is the one documented
 * difference. */
#define PM4_OP_DRAW_INDEX_2             0x27u
#define R_VGT_INDEX_TYPE                0x3090Cu        /* what the INDEX_TYPE packet sets */
#define VGT_INDEX_16                    0u              /* [M-G10] VGT_INDEX_TYPE_MODE */
#define VGT_INDEX_32                    1u
#define DI_SRC_SEL_DMA                  0u
#define ARIEL_INDEX_16                  16u
#define ARIEL_INDEX_32                  32u
/* The INDEX_TYPE packet: two dwords, PM4_PKT3(PM4_OP_INDEX_TYPE, 0) and VGT_INDEX_16 / _32 (the
 * PS5's DcbSetIndexSize). The recorder remembers the size for draw_index's checks. bits = 16 or
 * 32; anything else is refused and nothing is recorded. */
bool ariel_cmd_set_index_size(struct ariel_cmdbuf *cb, unsigned bits);
/* NUM_INSTANCES as draw_auto, DRAW_INDEX_2 with MAX_SIZE = index_count (the PS5's value; RADV's
 * when the buffer holds exactly the drawn indices): the draw alone. Refused (false): the primitive
 * state as draw_auto, no index size set since the last draw_auto / the start of the command
 * buffer, index_va not aligned to the index size or not a canonical 48-bit GPU address
 * (ariel_va_canonical(), heap.h), count 0. */
bool ariel_cmd_draw_index(struct ariel_cmdbuf *cb, unsigned index_count, uint64_t index_va);

/* ---- primitive setup (Phase 3 step 5, proposal 6A; GNM PrimitiveSetup + setPrimitiveSetup) ----
 * PA_SU_SC_MODE_CNTL [M-G10]: CULL_FRONT [0], CULL_BACK [1], FACE [2] (1 = clockwise is front),
 * POLYMODE_FRONT_PTYPE [7:5] / _BACK_PTYPE [10:8] = 2 (triangles), PROVOKING_VTX_LAST [19] = 0:
 * the default state's 0x240 plus the cull and front-face bits. RADV's values (radv_ref/cube_*):
 * cull back 0x242, cull front 0x241, front face CW 0x246 (with cull back). */
#define R_PA_SU_SC_MODE_CNTL            0x28814u
#define ARIEL_CULL_NONE                 0u
#define ARIEL_CULL_FRONT                1u
#define ARIEL_CULL_BACK                 2u
#define ARIEL_FRONT_CCW                 0u
#define ARIEL_FRONT_CW                  1u
struct ariel_primitive_setup {
	uint32_t pa_su_sc_mode_cntl;
};
/* cull = ARIEL_CULL_* (NONE, FRONT, BACK; both is not offered), front_face = ARIEL_FRONT_*;
 * other values are masked to their field. */
void ariel_primitive_setup_init(struct ariel_primitive_setup *p, unsigned cull, unsigned front_face);
bool ariel_cmd_set_primitive_setup(struct ariel_cmdbuf *cb, const struct ariel_primitive_setup *p);

/* ---- blending (sdk/PROPOSAL-blend.md, option A, approved 2026-11-05; GNM BlendControl +
 * setBlendControl, setBlendColor, setRenderTargetMask) ----
 * The PS5's form: the blend object carries CB_BLENDn_CONTROL and nothing else, the blend color and
 * the write mask are their own calls, each one SET_CONTEXT_REG (level 3, Kyty: CB_BLENDn_CONTROL
 * one register per packet, header 0xC0016900; the color four registers from CB_BLEND_RED,
 * 0xC0046900; CB_TARGET_MASK alone).
 *   [M-G10] gfx10.json CB_BLEND0_CONTROL 0x28780 (.. CB_BLEND7_CONTROL, 4 apart): COLOR_SRCBLEND
 *           [4:0], COLOR_COMB_FCN [7:5], COLOR_DESTBLEND [12:8], ALPHA_SRCBLEND [20:16],
 *           ALPHA_COMB_FCN [23:21], ALPHA_DESTBLEND [28:24], SEPARATE_ALPHA_BLEND 29, ENABLE 30;
 *           enums BlendOp (the factors) and CombFunc (the functions), the values below;
 *           CB_BLEND_RED / GREEN / BLUE / ALPHA 0x28414 .. 0x28420 (floats); CB_TARGET_MASK 0x28238
 *           (TARGETn_ENABLE: 4 bits per slot, R G B A from bit 0)
 *   [M-BLEND] mesa radv_pipeline_graphics.h radv_translate_blend_factor() (the _GFX6 codes of the
 *           constant factors below GFX11), radv_translate_blend_function();
 *           radv_pipeline_graphics.c radv_translate_blend_equation(); radv_cmd_buffer.c
 *           radv_emit_blend_constants_state() (one write of 4), radv_emit_cb_render_state()
 * The equation is encoded as the game gives it. RADV rewrites two cases before encoding (MIN / MAX
 * get both factors ONE; func(src * DST, dst * 0) becomes func(src * 0, dst * SRC)); the SDK does
 * not: on this board MIN and MAX apply the factors (min / max of src * S and dst * D, run
 * 20261105-150727-phase3-blendprobe), so a game wanting Vulkan's or D3D's MIN / MAX gives ONE, ONE.
 * SX_MRTn_BLEND_OPT (0x28760 ..): not part of the object. The board reads it even with RB+ not
 * allowed (same run): 0x06000600 (RADV's value for a target without blending) turns the blend off,
 * 0 (OPT_COMB_NONE: the kernel's clear state, what radeonsi leaves on this chip) gives the image of
 * RADV's computed word bit for bit. The default state writes 0 to all eight, so a command buffer
 * that only writes CB_BLENDn_CONTROL, as PS5 command buffers do, blends.
 * Not here yet: dual-source factors (15 .. 18), BOTH_* (11, 12), logic ops, more than one color
 * target bound, formats other than R8G8B8A8 / B8G8R8A8 UNORM, RADV's RB+ hint. */
#define R_CB_TARGET_MASK                0x28238u
#define R_CB_BLEND_RED                  0x28414u
#define R_SX_MRT0_BLEND_OPT             0x28760u
#define R_CB_BLEND0_CONTROL             0x28780u
#define ARIEL_BLEND_ZERO                     0u
#define ARIEL_BLEND_ONE                      1u
#define ARIEL_BLEND_SRC_COLOR                2u
#define ARIEL_BLEND_ONE_MINUS_SRC_COLOR      3u
#define ARIEL_BLEND_SRC_ALPHA                4u
#define ARIEL_BLEND_ONE_MINUS_SRC_ALPHA      5u
#define ARIEL_BLEND_DST_ALPHA                6u
#define ARIEL_BLEND_ONE_MINUS_DST_ALPHA      7u
#define ARIEL_BLEND_DST_COLOR                8u
#define ARIEL_BLEND_ONE_MINUS_DST_COLOR      9u
#define ARIEL_BLEND_SRC_ALPHA_SATURATE       10u
#define ARIEL_BLEND_CONSTANT_COLOR           13u
#define ARIEL_BLEND_ONE_MINUS_CONSTANT_COLOR 14u
#define ARIEL_BLEND_CONSTANT_ALPHA           19u
#define ARIEL_BLEND_ONE_MINUS_CONSTANT_ALPHA 20u
#define ARIEL_BLEND_FUNC_ADD                 0u      /* src * S + dst * D        (COMB_DST_PLUS_SRC) */
#define ARIEL_BLEND_FUNC_SUBTRACT            1u      /* src * S - dst * D        (COMB_SRC_MINUS_DST) */
#define ARIEL_BLEND_FUNC_MIN                 2u      /* min(src * S, dst * D)    (COMB_MIN_DST_SRC) */
#define ARIEL_BLEND_FUNC_MAX                 3u      /* max(src * S, dst * D)    (COMB_MAX_DST_SRC) */
#define ARIEL_BLEND_FUNC_REVERSE_SUBTRACT    4u      /* dst * D - src * S        (COMB_DST_MINUS_SRC) */
#define ARIEL_BLEND_SLOTS                    8u
struct ariel_blend_control {
	uint32_t cb_blend_control;      /* CB_BLENDn_CONTROL: what ariel_cmd_set_blend_control() writes */
	uint32_t alpha_eq;              /* the alpha equation as given (src | func << 5 | dst << 8): in the
					   word only while separate alpha is on */
};
/* The word 0: blending off, the default state's value (the equation fields ZERO / ADD / ZERO mean
 * nothing while ENABLE is 0). */
void ariel_blend_control_init(struct ariel_blend_control *b);
/* ENABLE. The equation fields stay in the word either way, as given. */
void ariel_blend_control_set_enable(struct ariel_blend_control *b, bool enable);
/* result = func(src_color * 'src' factor, dst_color * 'dst' factor); factors ARIEL_BLEND_*, func
 * ARIEL_BLEND_FUNC_*. -1 (nothing changed) for any other value. Without separate alpha the
 * hardware uses this equation for the alpha channel too. */
int ariel_blend_control_set_color(struct ariel_blend_control *b, uint32_t src, uint32_t func, uint32_t dst);
/* The alpha channel's own equation; in effect only with separate alpha on. */
int ariel_blend_control_set_alpha(struct ariel_blend_control *b, uint32_t src, uint32_t func, uint32_t dst);
/* SEPARATE_ALPHA_BLEND: the game's flag (GNM setSeparateAlphaEnable), not derived from the two
 * equations. Off: the alpha fields are written as 0 (as RADV writes them when it does not set the
 * bit). */
void ariel_blend_control_set_separate_alpha(struct ariel_blend_control *b, bool separate);
/* CB_BLEND<slot>_CONTROL, one SET_CONTEXT_REG of one register; slot 0 .. 7, else false. */
bool ariel_cmd_set_blend_control(struct ariel_cmdbuf *cb, unsigned slot, const struct ariel_blend_control *b);
/* CB_BLEND_RED .. ALPHA, one SET_CONTEXT_REG of four: the constant of the CONSTANT_* factors. Never
 * written by the default state (the kernel's clear state leaves 0, as with RADV). */
bool ariel_cmd_set_blend_color(struct ariel_cmdbuf *cb, float r, float g, float b, float a);
/* CB_TARGET_MASK, the whole register: bits 4 * slot .. 4 * slot + 3 = write R, G, B, A of that
 * target (the default state: 0x0000000F). Only this register: with a mask of 0 the pixel shader
 * still runs and CB_COLOR_CONTROL stays CB_NORMAL (RADV, which knows the whole pipeline, also
 * disables the CB and the shader's color export). */
bool ariel_cmd_set_render_target_mask(struct ariel_cmdbuf *cb, uint32_t mask);

/* Low level. */
bool ariel_cmd_set_context_regs(struct ariel_cmdbuf *cb, uint32_t reg, const uint32_t *values, unsigned n);
bool ariel_cmd_set_uconfig_regs(struct ariel_cmdbuf *cb, uint32_t reg, const uint32_t *values, unsigned n);
bool ariel_cmd_event(struct ariel_cmdbuf *cb, uint32_t event_type);    /* EVENT_WRITE, index 0 */

#endif /* ARIEL_DRAW_H */
