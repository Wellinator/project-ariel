/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - compute dispatch on the GFX ring (GFX10).
 *
 * The console model: a shader is a precompiled binary plus the register values
 * that describe it (resources, user SGPRs, workgroup size). The game copies the
 * code into its heap once and, per dispatch, writes those registers and fires
 * DISPATCH_DIRECT. Nothing is compiled or validated at run time.
 *
 * Every dispatch writes ALL the compute state it depends on (CU masks, scratch,
 * limits, start offsets): the GFX ring is shared with other processes (Mesa)
 * and SH registers keep whatever the previous user left.
 *
 * Sources (checked 2026-11-04):
 *   [M-G10]  mesa src/amd/registers/gfx10.json: register byte addresses and fields
 *            (COMPUTE_STATIC_THREAD_MGMT_SE0..3 appear there as COMPUTE_DESTINATION_EN_SE0..3)
 *   [K-OFF]  linux drivers/gpu/drm/amd/include/asic_reg/gc/gc_10_1_0_offset.h: dword offsets
 *            relative to GC segment 0 (base 0x1260): e.g. mmCOMPUTE_PGM_LO 0x1bac ->
 *            (0x1260 + 0x1bac) * 4 = 0xB830. All addresses below match [M-G10] this way.
 *   [K-NVD]  linux drivers/gpu/drm/amd/amdgpu/nvd.h: SET_SH_REG 0x76 (start 0x2c00 dwords),
 *            DISPATCH_DIRECT 0x15, EVENT_WRITE 0x46
 *   [K-ENUM] linux drivers/gpu/drm/amd/include/navi10_enum.h: CS_PARTIAL_FLUSH = 0x7
 *   [M-SID]  mesa src/amd/common/sid.h: SI_SH_REG_OFFSET 0xB000, PKT3_SHADER_TYPE_S(x) = x << 1
 *   [M-CB]   mesa src/amd/common/ac_cmdbuf.h: SET_SH_REG body[0] = (reg - 0xB000) >> 2;
 *            CS_PARTIAL_FLUSH uses EVENT_INDEX 4; ac_cmdbuf.c gfx10_init_compute_preamble_state()
 *            (STATIC_THREAD_MGMT_SE0..3 = CU enable masks)
 *   [M-RADV] mesa src/amd/vulkan/radv_cmd_buffer.c: DISPATCH_DIRECT | SHADER_TYPE_S(1), body
 *            x, y, z, initiator; radv_device.c: initiator = COMPUTE_SHADER_EN | ORDER_MODE;
 *            radv_shader.c: RSRC1.VGPRS = (vgprs - 1) / (wave32 ? 8 : 4), DX10_CLAMP below GFX11.7
 *   [M-LIM]  mesa radv_pipeline_compute.c radv_get_compute_resource_limits() and ac_gpu_info.c
 *            ac_get_compute_resource_limits(): SIMD_DEST_CNTL if waves/TG % 4 == 0;
 *            FORCE_SIMD_DIST if CUs/SE % 4 and 1 wave/TG; WAVES_PER_SH 0 (no limit) on GFX10;
 *            CU_GROUP_COUNT = TGs per CU - 1, with 2 TGs per CU when 1 wave/TG on GFX10+
 *   [M-BIN]  mesa src/amd/common/ac_binary.c ac_align_shader_binary_for_prefetch() and
 *            ac_gpu_info.c instr_prefetch_distance = 3 on GFX10: the SQ prefetches up to
 *            3 x 64 bytes past the PC, so code is padded by 192 bytes (we pad with s_code_end,
 *            0xbf9f0000, the end marker ACO appends in aco_assembler.cpp).
 *   [L-KD]   llvm-project llvmorg-22.1.8 llvm/include/llvm/Support/AMDHSAKernelDescriptor.h:
 *            COMPUTE_PGM_RSRC1 DEBUG_MODE (22), BULKY (24), CDBG_USER (25), FP16_OVFL (26),
 *            reserved 27..28; same positions as [M-G10] for every field both list
 *   [M-LDS]  mesa src/amd/common/ac_shader_util.h: ac_shader_get_lds_alloc_granularity() = 512 bytes
 *            on GFX7..GFX10 (1024 from GFX10.3), ac_shader_encode_lds_size() = align(bytes, 512) / 512
 *            for compute; ac_gpu_info.c lds_size_per_workgroup = 64 KiB (GFX7+); radv_shader.c
 *            radv_postprocess_binary_config() puts it in COMPUTE_PGM_RSRC2.LDS_SIZE (bits 23:15)
 *   [L-LDS]  llvm-project llvmorg-22.1.8 llvm/docs/AMDGPUUsage.rst, kernel descriptor
 *            GRANULATED_LDS_SIZE: "Must be 0. CP uses the rounded value from the dispatch packet
 *            [...] CP writes directly to COMPUTE_PGM_RSRC2.LDS_SIZE": for LLVM code the loader
 *            (here, in place of the HSA runtime and CP) derives LDS_SIZE from the byte count
 *   [L-USE]  llvm-project llvmorg-22.1.8 llvm/docs/AMDGPUUsage.rst, "SGPR Register Set Up Order":
 *            private segment buffer (4), dispatch ptr (2), queue ptr (2), kernarg segment ptr (2),
 *            dispatch id (2), flat scratch init (2), private segment size (1), then the system
 *            SGPRs (work-group id X/Y/Z, work-group info, scratch wave offset)
 */
#ifndef ARIEL_COMPUTE_H
#define ARIEL_COMPUTE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ariel/cmdbuf.h"
#include "ariel/desc.h"
#include "ariel/heap.h"
#include "ariel/ring.h"

/* ---- packets ---- */
#define PM4_OP_EVENT_WRITE              0x46u   /* [K-NVD] */
#define PM4_OP_DISPATCH_DIRECT          0x15u   /* [K-NVD] */
#define PM4_OP_SET_SH_REG               0x76u   /* [K-NVD] */
#define PM4_SHADER_TYPE_COMPUTE         (1u << 1)   /* [M-SID] PKT3_SHADER_TYPE_S(1) */
#define ARIEL_SH_REG_BASE               0xB000u     /* [M-SID] SI_SH_REG_OFFSET */
#define ARIEL_SH_REG_END                0xC000u     /* [M-SID] SI_SH_REG_END; [K-NVD] 0x3000 dwords */
#define ARIEL_EVENT_CS_PARTIAL_FLUSH    0x07u       /* [K-ENUM] */
#define ARIEL_EVENT_INDEX_PARTIAL_FLUSH 4u          /* [M-CB] */

/* ---- SH registers, byte addresses [M-G10] = [K-OFF] ---- */
#define R_COMPUTE_START_X               0xB810u /* then START_Y, START_Z, NUM_THREAD_X/Y/Z */
#define R_COMPUTE_PGM_LO                0xB830u /* code VA >> 8 (256-byte aligned) */
#define R_COMPUTE_PGM_HI                0xB834u /* code VA >> 40 */
#define R_COMPUTE_PGM_RSRC1             0xB848u
#define R_COMPUTE_PGM_RSRC2             0xB84Cu
#define R_COMPUTE_RESOURCE_LIMITS       0xB854u /* then STATIC_THREAD_MGMT_SE0, SE1, TMPRING_SIZE, SE2, SE3 */
#define R_COMPUTE_PGM_RSRC3             0xB8A0u
#define R_COMPUTE_USER_DATA_0           0xB900u
#define ARIEL_CS_MAX_USER_SGPRS         16u

/* ---- COMPUTE_DISPATCH_INITIATOR fields [M-G10] ---- */
#define CS_INIT_COMPUTE_SHADER_EN       (1u << 0)
#define CS_INIT_FORCE_START_AT_000      (1u << 2)
#define CS_INIT_ORDER_MODE              (1u << 6)
#define CS_INIT_CS_W32_EN               (1u << 15)

/* ---- COMPUTE_RESOURCE_LIMITS fields [M-G10] ---- */
#define LIMITS_WAVES_PER_SH(x)          ((uint32_t)(x) & 0x3FFu)
#define LIMITS_SIMD_DEST_CNTL           (1u << 22)
#define LIMITS_FORCE_SIMD_DIST          (1u << 23)
#define LIMITS_CU_GROUP_COUNT(x)        (((uint32_t)(x) & 0x7u) << 24)

/* ---- COMPUTE_PGM_RSRC1 fields [M-G10] ---- */
#define RSRC1_VGPRS(x)                  ((uint32_t)(x) & 0x3Fu)
#define RSRC1_SGPRS_MASK                (0xFu << 6)     /* unused on GFX10: always 0 */
#define RSRC1_FLOAT_MODE(x)             (((uint32_t)(x) & 0xFFu) << 12)
#define RSRC1_DX10_CLAMP                (1u << 21)
#define RSRC1_IEEE_MODE                 (1u << 23)
#define RSRC1_WGP_MODE                  (1u << 29)
#define RSRC1_MEM_ORDERED               (1u << 30)
#define RSRC1_FWD_PROGRESS              (1u << 31)

/* RSRC1 mode bits a shader may choose (everything else in RSRC1 is either a
 * resource field the loader computes, or refused: PRIORITY, PRIV, DEBUG_MODE,
 * BULKY, CDBG_USER, FP16_OVFL, reserved bits [M-G10] [L-KD]). */
#define ARIEL_RSRC1_MODE_ALLOWED        (RSRC1_FLOAT_MODE(0xFF) | RSRC1_DX10_CLAMP | RSRC1_IEEE_MODE | \
					 RSRC1_WGP_MODE | RSRC1_MEM_ORDERED | RSRC1_FWD_PROGRESS)
/* Mode used when a description does not choose one: what RADV sets on GFX10
 * [M-RADV], and what every step 1/2 shader ran with. */
#define ARIEL_RSRC1_MODE_DEFAULT        (RSRC1_DX10_CLAMP | RSRC1_MEM_ORDERED)
/* ---- COMPUTE_PGM_RSRC2 fields [M-G10] ---- */
#define RSRC2_SCRATCH_EN                (1u << 0)
#define RSRC2_USER_SGPR(x)              (((uint32_t)(x) & 0x1Fu) << 1)
#define RSRC2_TGID_X_EN                 (1u << 7)
#define RSRC2_TGID_Y_EN                 (1u << 8)
#define RSRC2_TGID_Z_EN                 (1u << 9)
#define RSRC2_TIDIG_COMP_CNT(x)         (((uint32_t)(x) & 0x3u) << 11)
#define RSRC2_LDS_SIZE(x)               (((uint32_t)(x) & 0x1FFu) << 15)

/* LDS (shared memory) per workgroup [M-LDS]: allocated in 512-byte granules on GFX10. */
#define ARIEL_CS_LDS_GRANULE            512u
#define ARIEL_CS_MAX_LDS_BYTES          (64u << 10)

/* Instruction prefetch padding [M-BIN]. */
#define ARIEL_CS_PREFETCH_PAD           (3u * 64u)
#define ARIEL_S_CODE_END                0xbf9f0000u

/*
 * User-SGPR ABI: what each user SGPR holds, independent of the compiler.
 *
 * A shader takes one argument block (bytes, laid out like a C struct). The
 * table says how the block reaches the shader: some SGPRs get values copied
 * from it (USER_U32 / USER_ADDR64, at arg_offset), or the block is copied into
 * frame memory and its address goes into two SGPRs (KERNARG_PTR, the LLVM/HSA
 * way). The same argument block then works for a hand-written shader with its
 * arguments in SGPRs and for an LLVM kernel that loads them from memory; the
 * PS5 does the same with its shader resource tables (one pointer in user data).
 *
 * Entries cover s0.. in order, without gaps. The kind values are part of the
 * .asb format (shader.h): never renumber them.
 */
enum ariel_cs_user_kind {
	ARIEL_CS_USER_NONE = 0,
	ARIEL_CS_USER_PRIVATE_SEGMENT_BUFFER = 1,   /* 4 SGPRs [L-USE]; zeroed: no scratch yet */
	ARIEL_CS_USER_KERNARG_PTR = 2,              /* 2 SGPRs: address of the argument block */
	ARIEL_CS_USER_U32 = 3,                      /* 1 SGPR = args[arg_offset .. +4) */
	ARIEL_CS_USER_ADDR64 = 4,                   /* 2 SGPRs = args[arg_offset .. +8) (lo, hi) */
	/* 1 SGPR = the low 32 bits of the u64 at args[arg_offset .. +8): the address of the shader's
	 * resource table (desc.h). Its high 32 bits must equal abi.res.address32_hi, the constant the
	 * code rebuilds the address with; ariel_cs_abi_user() refuses any other value. */
	ARIEL_CS_USER_TABLE32 = 5,
	/* Vertex shaders only (Phase 3 step 5, sdk/PROPOSAL-cube.md 1A / 3A; .asb v5):
	 * VB_TABLE32 = 1 SGPR, the low 32 bits of the u64 at args[arg_offset .. +8): the vertex buffer
	 * table (one V# per binding, gfx.h ariel_vertex_table_put()); its high half must equal
	 * abi.vb_address32_hi. RADV's AC_UD_VS_VERTEX_BUFFERS. */
	ARIEL_CS_USER_VB_TABLE32 = 6,
	/* VERTEX_OFFSET = 1 SGPR, not from the argument block: the base vertex the fetch adds to
	 * VertexID (gl_VertexIndex = VertexID + it), written by ariel_cmd_set_vertex_offset() (draw.h).
	 * RADV's AC_UD_VS_BASE_VERTEX_START_INSTANCE; the PS5's enbl_start_vertex_offset. */
	ARIEL_CS_USER_VERTEX_OFFSET = 7,
	/* NGG vertex shaders only (.asb v6, sdk/PROPOSAL-ngg.md): 1 SGPR, not from the argument block.
	 * RADV's AC_UD_NGG_LDS_LAYOUT (radv_shader_args.c declare_ngg_sgprs()): where a geometry
	 * shader's output starts in LDS. A VS has no such output: ariel_cmd_set_vs() writes it 0, as RADV
	 * does (radv_cmd_buffer.c radv_emit_hw_ngg(): the ESGS ring size, 0 without a GS). */
	ARIEL_CS_USER_NGG_LDS_LAYOUT = 8,
	/* Vertex shaders only (sdk/PROPOSAL-instancing.md 2A): 1 SGPR, not from the argument block: the
	 * start instance (firstInstance), right after the VERTEX_OFFSET entry (RADV's order:
	 * radv_shader_args.c declare_vs_specific_input_sgprs(), base_vertex then start_instance). A
	 * per-instance attribute fetches at start instance + InstanceID, gl_InstanceIndex reads it too.
	 * Written by ariel_cmd_set_start_instance() (draw.h). The PS5's enbl_start_instance_offset. */
	ARIEL_CS_USER_START_INSTANCE = 9,
};
#define ARIEL_CS_MAX_ARG_BYTES          4096u
#define ARIEL_CS_KERNARG_MIN_ALIGN      16u     /* HSA kernarg segment alignment */

struct ariel_cs_user {
	uint8_t kind;                   /* enum ariel_cs_user_kind */
	uint8_t sgpr;                   /* first SGPR */
	uint16_t arg_offset;            /* USER_U32 / USER_ADDR64 only, else 0 */
};

struct ariel_cs_abi {
	unsigned num_user;              /* 0: no table, raw user dwords (ariel_cmd_dispatch) */
	struct ariel_cs_user user[ARIEL_CS_MAX_USER_SGPRS];
	unsigned arg_bytes;             /* size of the argument block */
	unsigned arg_align;             /* its alignment (power of two) */
	struct ariel_resources res;     /* resource table layout (num 0: none); TABLE32 iff num > 0 */
	uint32_t vb_address32_hi;       /* VS: the high half of the vertex buffer table's address the code
					   assumes; set iff there is a VB_TABLE32 entry */
};

/* SGPRs one entry of 'kind' occupies; 0 for an unknown kind. */
unsigned ariel_cs_user_size(unsigned kind);

/* Checks a table against a user-SGPR count: known kinds, contiguous from s0,
 * covers exactly 'user_sgprs', arguments inside the block, at most one
 * KERNARG_PTR / PRIVATE_SEGMENT_BUFFER / TABLE32 / VB_TABLE32 / VERTEX_OFFSET / NGG_LDS_LAYOUT, a TABLE32 entry iff
 * the resource layout has bindings, a VB_TABLE32 entry iff vb_address32_hi is set, and the layout
 * itself (ariel_resources_check()). Which stage may use VB_TABLE32 / VERTEX_OFFSET / NGG_LDS_LAYOUT
 * is the stage's check (VS only, the last one NGG only: gfx.h). 0 if valid (or no table); otherwise -1 and the reason in err.
 * Pure function. */
int  ariel_cs_abi_check(const struct ariel_cs_abi *abi, unsigned user_sgprs, char *err, size_t errsz);

/* Builds the user-SGPR values from the argument block. kernarg_va is where a
 * copy of the block lives in GPU memory (used only by a KERNARG_PTR entry).
 * Returns the number of SGPRs written to 'user', or -1 if arg_bytes is wrong or
 * a TABLE32 / VB_TABLE32 address is outside the shader's 32-bit window. A
 * VERTEX_OFFSET SGPR is not from the block: it is written as 0 here and the
 * callers leave it out of their writes (ariel_cmd_set_vertex_offset() owns it). */
int  ariel_cs_abi_user(const struct ariel_cs_abi *abi, const void *args, size_t arg_bytes,
		       uint64_t kernarg_va, uint32_t user[ARIEL_CS_MAX_USER_SGPRS]);

/* A loaded compute shader: where its code lives and how to program it. */
struct ariel_cs {
	uint64_t va;                    /* code address, 256-byte aligned */
	uint32_t code_bytes;
	uint32_t rsrc1, rsrc2, rsrc3;
	uint32_t resource_limits;
	uint32_t cu_mask;               /* STATIC_THREAD_MGMT_SE*: CUs allowed in each SE */
	unsigned num_se;
	unsigned user_sgprs;            /* COMPUTE_USER_DATA_0.. -> s0.. */
	unsigned block[3];              /* threads per workgroup */
	unsigned lds_bytes;             /* LDS per workgroup (RSRC2.LDS_SIZE holds it in granules) */
	bool wave32;
	struct ariel_cs_abi abi;        /* user-SGPR table (num_user 0: raw user dwords) */
};

/* Describes a shader before loading (what a blob header carries). */
struct ariel_cs_desc {
	const uint32_t *code;
	uint32_t code_bytes;
	unsigned vgprs;                 /* VGPRs used (>= 1) */
	unsigned user_sgprs;
	bool tgid_x, tgid_y, tgid_z;    /* workgroup id in the SGPRs after the user SGPRs */
	unsigned tidig_comp_cnt;        /* 0: v0 = x; 1: + v1 = y; 2: + v2 = z */
	unsigned block[3];
	unsigned lds_bytes;             /* LDS per workgroup, 0..ARIEL_CS_MAX_LDS_BYTES */
	bool wave32;
	/* RSRC1 mode bits (FLOAT_MODE, IEEE_MODE, WGP_MODE, ...), only from
	 * ARIEL_RSRC1_MODE_ALLOWED. has_mode false: ARIEL_RSRC1_MODE_DEFAULT. */
	bool has_mode;
	uint32_t mode;
	struct ariel_cs_abi abi;        /* optional user-SGPR table */
};

/* Checks a description and computes its COMPUTE_PGM_RSRC1/2/3. Pure function (no
 * device), shared by the loader and the blob parser. Resource fields (VGPRS,
 * USER_SGPR, TGID_*, TIDIG_COMP_CNT, LDS_SIZE = lds_bytes in 512-byte granules
 * [M-LDS]; SCRATCH_EN and RSRC3 stay 0) come from the counts, mode bits from
 * d->mode. 0 on success, -1 if invalid. */
int  ariel_cs_rsrc(const struct ariel_cs_desc *d, uint32_t rsrc[3]);

/* Copies the code (plus s_code_end prefetch padding) into 'heap' (VRAM or GTT)
 * and computes RSRC1/2/3 and the resource limits for this device. The only time
 * the code is touched by the CPU. 0 on success. */
int  ariel_cs_load(struct ariel_cs *cs, const struct ariel_device *dev, struct ariel_heap *heap,
		   const struct ariel_cs_desc *d);

/* Programs the full compute state and emits DISPATCH_DIRECT for x*y*z workgroups.
 * 'user' holds cs->user_sgprs dwords. */
bool ariel_cmd_dispatch(struct ariel_cmdbuf *cb, const struct ariel_cs *cs, const uint32_t *user,
			unsigned x, unsigned y, unsigned z);

/* Dispatch through the shader's user-SGPR table: 'args' is the argument block
 * (exactly cs->abi.arg_bytes). If the table has a KERNARG_PTR, the block is
 * copied into the frame's scratch (valid until the frame's fence) and its
 * address goes into those SGPRs; a PRIVATE_SEGMENT_BUFFER is zeroed. */
bool ariel_frame_dispatch(struct ariel_frame *fr, const struct ariel_cs *cs, const void *args,
			  size_t arg_bytes, unsigned x, unsigned y, unsigned z);

/* Waits until every earlier dispatch has finished (EVENT_WRITE CS_PARTIAL_FLUSH). */
bool ariel_cmd_cs_partial_flush(struct ariel_cmdbuf *cb);

/* Low level: SET_SH_REG of n consecutive registers starting at byte address 'reg'. */
bool ariel_cmd_set_sh_regs(struct ariel_cmdbuf *cb, uint32_t reg, const uint32_t *values, unsigned n);

/* The system's preamble for a compute queue (sdk/PROPOSAL-compute-queue/proposal.md, 4A): the first IB of
 * every compute submission, as ariel_cmd_gfx_system_preamble() (draw.h) is for the graphics ring,
 * whose compute half is this same function. RADV's radv_emit_compute(device, cs, true)
 * (radv_queue.c) = ac_init_compute_preamble_state(), GFX10 branch (ac_cmdbuf.c): CP_COHER_START_DELAY
 * 0x20, TA_CS_BC_BASE_ADDR / _HI 0 (no compute border colours), the CU masks
 * (COMPUTE_STATIC_THREAD_MGMT_SE0..3: ~0 for each SE the device has, 0 beyond), COMPUTE_USER_ACCUM_0..3
 * 0, COMPUTE_DISPATCH_TUNNEL 0; then COMPUTE_START_X/Y/Z 0. Not written: COMPUTE_PGM_HI (RADV's
 * 32-bit shader window; a PS5 title writes it with PGM_LO). Added: COMPUTE_RESOURCE_LIMITS 0 and
 * COMPUTE_TMPRING_SIZE 0, the PS5's register defaults (draw.c). Only SET_SH_REG and SET_UCONFIG_REG,
 * both accepted by the MEC (RADV emits them on its compute queues). Checked register by register
 * against RADV in tests/graphics/draw_ib_test section 13. False if the buffer is full. */
struct ariel_gfx_device;
bool ariel_cmd_compute_system_preamble(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g);

#endif /* ARIEL_COMPUTE_H */
