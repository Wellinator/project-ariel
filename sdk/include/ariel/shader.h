/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - shader blobs (".asb"): a precompiled binary plus what the
 * hardware needs to know about it.
 *
 * The console model (PSSL binaries on the PS5): the compiler runs offline and
 * writes the code together with its resource usage and register values. The
 * game only loads, checks and copies; it never compiles or patches code. The
 * loader does not care which compiler made a blob (hand-written ISA, LLVM, later
 * ACO): everything it needs is in the header.
 *
 * Layout (all fields little-endian uint32 unless noted):
 *
 *   0   header: struct ariel_asb_header (v1, 128 bytes) or
 *               struct ariel_asb_header_v2 (v2, 208 bytes)
 *   256 code (code_bytes, a multiple of 4); code_offset says where. The entry
 *       point is the first byte of the code.
 *
 * Both versions share the first 96 bytes (up to rsrc3). The header carries the
 * raw resource counts (VGPRs, user SGPRs, workgroup size, ...) and the
 * RSRC1/2/3 values the offline tool derived from them. The loader recomputes
 * RSRC1/2/3 (ariel_cs_rsrc(), compute.h) and refuses the blob if they differ:
 * a packer bug can never turn into a dispatch with the wrong state.
 *
 *   v1: RSRC1 mode bits are the SDK default (DX10_CLAMP | MEM_ORDERED); the
 *       user SGPRs are raw dwords supplied by the caller.
 *   v2: RSRC1 mode bits come from the header, only from
 *       ARIEL_RSRC1_MODE_ALLOWED (FLOAT_MODE, DX10_CLAMP, IEEE_MODE, WGP_MODE,
 *       MEM_ORDERED, FWD_PROGRESS); any other RSRC1 bit outside the resource
 *       fields is refused. RSRC2/3 must equal the computed values exactly. A
 *       generic user-SGPR table ("SGPR n holds X", compute.h ariel_cs_abi) and
 *       the argument block size replace any compiler-specific layout. The
 *       workgroup ids still come from TGID_* in RSRC2.
 *
 * CRC-32s (IEEE 802.3, as zlib) cover the code and the header (every byte
 * before header_crc32): fields like the workgroup size or the user table reach
 * the hardware without passing through RSRC, so they need their own check.
 *
 * LDS (v2 only): lds_bytes is the shared memory per workgroup in bytes, at most
 * 64 KiB; RSRC2.LDS_SIZE must encode it in 512-byte granules (compute.h
 * [M-LDS]), so a wrong byte count or field is refused by the RSRC check. A v1
 * blob with lds_bytes != 0 is refused (v1 defined the field as 0).
 *
 * WGP_MODE (RSRC1 bit 29) is a property of the code, not a free switch: ACO
 * and LLVM emit different waits around s_barrier for WGP and CU mode (LLVM
 * AMDGPUUsage, memory model GFX10: WGP mode needs explicit L0 management for
 * work-group synchronization, CU mode does not; tests/perf/README/lds.md "LDS"). The
 * loader accepts either value because nothing in the code tells it which mode
 * it was compiled for. The guarantee lives in the tools that write blobs:
 * the bit comes only from the compiler, and asb_pack.py --cu-mode (WGP -> CU,
 * inferred safe: the extra waits stay) is the only change allowed. CU -> WGP
 * is never done.
 *
 * v3 (graphics, Phase 3): one blob per stage, VS or PS, as the PS5 ships one binary per
 * shader stage; the game pairs them at draw time. The v2 table, plus the stage's own
 * registers (struct ariel_asb_header_v3 below, rules in gfx.h). RSRC1/2 are recomputed from
 * the counts with the stage's bit layout and must match.
 *
 * v4 (Phase 3 step 2): v3 plus a resource-table layout, for any stage (struct
 * ariel_asb_header_v4 below).
 *
 * v5 (Phase 3 step 5): a VS with vertex attributes and / or a base vertex: v4 plus the vertex
 * layout the code was compiled for (struct ariel_asb_header_v5 below).
 *
 * v6 (after Phase 3, sdk/PROPOSAL-ngg.md): a VS on the NGG path, the PS5's geometry path: v5 plus
 * the NGG section (struct ariel_asb_header_v6 below). A legacy VS stays v3..v5.
 *
 * Writer: tools/asb_pack.py. Not supported yet (refused): scratch, NGG culling, geometry and
 * tessellation stages.
 */
#ifndef ARIEL_SHADER_H
#define ARIEL_SHADER_H

#include <stddef.h>
#include <stdint.h>
#include "ariel/compute.h"
#include "ariel/gfx.h"

#define ARIEL_ASB_MAGIC         0x31425341u     /* "ASB1" */
#define ARIEL_ASB_VERSION_1     1u
#define ARIEL_ASB_VERSION_2     2u
#define ARIEL_ASB_VERSION_3     3u              /* graphics stages (VS, PS) */
#define ARIEL_ASB_VERSION_4     4u              /* any stage, with a resource table */
#define ARIEL_ASB_VERSION_5     5u              /* VS with vertex input / a base vertex */
#define ARIEL_ASB_VERSION_6     6u              /* VS on the NGG path */
#define ARIEL_ASB_VERSION       ARIEL_ASB_VERSION_6     /* newest; v1..v5 are still accepted */
#define ARIEL_ASB_STAGE_COMPUTE 1u
#define ARIEL_ASB_STAGE_VS      2u              /* = ARIEL_GFX_STAGE_VS (gfx.h): v3..v5 the legacy hardware
						   VS, v6 the NGG primitive shader */
#define ARIEL_ASB_STAGE_PS      3u              /* = ARIEL_GFX_STAGE_PS */
#define ARIEL_ASB_FLAG_WAVE32   (1u << 0)
#define ARIEL_ASB_TGID_X        (1u << 0)
#define ARIEL_ASB_TGID_Y        (1u << 1)
#define ARIEL_ASB_TGID_Z        (1u << 2)
#define ARIEL_ASB_CODE_ALIGN    256u
#define ARIEL_ASB_MAX_BLOCK     1024u           /* threads per workgroup */
#define ARIEL_ASB_MAX_USER      16u             /* user-SGPR table entries (v2) */

/* The fields both versions share, at the same offsets (bytes 0..95). */
#define ARIEL_ASB_COMMON_FIELDS                                                          \
	uint32_t magic, version, header_bytes, stage;                                    \
	uint32_t gfx_major, gfx_minor, gfx_stepping, flags; /* target: 10.1.3 = gfx1013 */ \
	uint32_t code_offset, code_bytes, code_crc32, vgprs;                             \
	uint32_t sgprs, user_sgprs, lds_bytes, scratch_bytes; /* sgprs: informational */   \
	uint32_t block[3], tgid_mask;                                                    \
	uint32_t tidig_comp_cnt, rsrc1, rsrc2, rsrc3

struct ariel_asb_header {               /* v1 */
	ARIEL_ASB_COMMON_FIELDS;
	char name[28];                          /* NUL-terminated */
	uint32_t header_crc32;                  /* CRC-32 of bytes 0..123 */
};
_Static_assert(sizeof(struct ariel_asb_header) == 128, "asb v1 header layout");

/* One user-SGPR table entry; kind = enum ariel_cs_user_kind (compute.h). */
struct ariel_asb_user {
	uint8_t kind, sgpr;
	uint16_t arg_offset;
};

struct ariel_asb_header_v2 {
	ARIEL_ASB_COMMON_FIELDS;
	uint32_t arg_bytes, arg_align;          /* argument block (kernarg) size and alignment */
	uint32_t num_user, reserved;            /* used table entries; reserved = 0 */
	struct ariel_asb_user user[ARIEL_ASB_MAX_USER]; /* unused entries all zero */
	char name[28];                          /* NUL-terminated */
	uint32_t header_crc32;                  /* CRC-32 of bytes 0..203 */
};
_Static_assert(sizeof(struct ariel_asb_header_v2) == 208, "asb v2 header layout");
_Static_assert(offsetof(struct ariel_asb_header_v2, rsrc3) == offsetof(struct ariel_asb_header, rsrc3) &&
	       offsetof(struct ariel_asb_header_v2, arg_bytes) == 96, "asb common prefix");

/* v3: a graphics stage. The v2 fields up to the user table, then 8 stage words, then the name.
 * In the common part, block / tgid_mask / tidig_comp_cnt / lds_bytes / scratch_bytes / rsrc3
 * must be 0; rsrc1 / rsrc2 are SPI_SHADER_PGM_RSRC1/2 of the stage (gfx.h). Stage words:
 *   VS: [0] VGPR_COMP_CNT, [1] position exports, [2] parameter exports, [3] parameter location
 *       mask (bit L = writes generic location L), [4..7] 0
 *   PS: [0] SPI_PS_INPUT_ENA, [1] SPI_PS_INPUT_ADDR, [2] SPI_SHADER_COL_FORMAT,
 *       [3] NUM_INTERP, [4] SPI_SHADER_Z_FORMAT, [5] input location mask, [6] flat location
 *       mask, [7] 0
 * Words [3] (VS) and [5], [6] (PS) were 0 before Phase 3 step 4a (sdk/PROPOSAL-texture.md):
 * an older loader refuses a blob with varyings instead of misreading it. */
struct ariel_asb_header_v3 {
	ARIEL_ASB_COMMON_FIELDS;
	uint32_t arg_bytes, arg_align;
	uint32_t num_user, reserved;
	struct ariel_asb_user user[ARIEL_ASB_MAX_USER];
	uint32_t stage_regs[8];
	char name[28];
	uint32_t header_crc32;                  /* CRC-32 of bytes 0..235 */
};
_Static_assert(sizeof(struct ariel_asb_header_v3) == 240, "asb v3 header layout");
_Static_assert(offsetof(struct ariel_asb_header_v3, user) == offsetof(struct ariel_asb_header_v2, user),
	       "asb v3 shares the v2 table");

/* v4 (resource tables, desc.h; sdk/PROPOSAL-descriptors.md addendum): any stage (compute, VS,
 * PS). The v3 fields up to stage_regs (compute: stage_regs all 0, the compute fields as in v2;
 * VS / PS: as in v3), then the resource section, then the name. The code starts at 512 (the
 * header is 384 bytes). A v4 blob always has bindings and exactly one TABLE32 user entry: a
 * shader without resources stays v2 / v3.
 *   address32_hi  the constant the code rebuilds the table address with; the loader refuses the
 *                 blob if it differs from the device's (ariel_device.address32_hi)
 *   table_bytes, num_res, res[]  the layout (struct ariel_resources), checked by
 *                 ariel_resources_check(); unused entries all zero */
struct ariel_asb_res {
	uint8_t binding, kind;
	uint16_t count;
	uint32_t offset;
};
struct ariel_asb_header_v4 {
	ARIEL_ASB_COMMON_FIELDS;
	uint32_t arg_bytes, arg_align;
	uint32_t num_user, reserved;
	struct ariel_asb_user user[ARIEL_ASB_MAX_USER];
	uint32_t stage_regs[8];
	uint32_t address32_hi, table_bytes, num_res, reserved2;
	struct ariel_asb_res res[ARIEL_RES_MAX];
	char name[28];
	uint32_t header_crc32;                  /* CRC-32 of bytes 0..379 */
};
_Static_assert(sizeof(struct ariel_asb_header_v4) == 384, "asb v4 header layout");
_Static_assert(offsetof(struct ariel_asb_header_v4, stage_regs) == offsetof(struct ariel_asb_header_v3, stage_regs),
	       "asb v4 shares the v3 fields");
#define ARIEL_ASB_V4_CODE_OFFSET        512u

/* v5 (Phase 3 step 5, sdk/PROPOSAL-cube.md 2A): a VS with the step 5 ABI, i.e. a user table with a
 * VB_TABLE32 and / or VERTEX_OFFSET entry (compute.h). The v4 fields up to the name (the resource
 * section may be empty: all zero when the VS has no TABLE32), then the vertex-input section in the
 * bytes v4 left free before the code, which still starts at 512. A v4 loader refuses it by version;
 * a VS without those entries stays v3 / v4. Section (gfx.h struct ariel_vertex_layout, rules in
 * ariel_vertex_layout_check()):
 *   vi_address32_hi  the high half the code rebuilds the vertex buffer table address with (0 when
 *                    the VS fetches nothing, only reads gl_VertexIndex); checked against the device
 *   num_bindings, num_attribs, stride[], attrib[]  the layout; unused entries zero */
struct ariel_asb_header_v5 {
	ARIEL_ASB_COMMON_FIELDS;
	uint32_t arg_bytes, arg_align;
	uint32_t num_user, reserved;
	struct ariel_asb_user user[ARIEL_ASB_MAX_USER];
	uint32_t stage_regs[8];
	uint32_t address32_hi, table_bytes, num_res, reserved2;
	struct ariel_asb_res res[ARIEL_RES_MAX];
	char name[28];
	uint32_t reserved3;                     /* 0 (v4's header_crc32 position) */
	uint32_t vi_address32_hi, num_bindings, num_attribs, reserved4;
	uint16_t stride[ARIEL_VS_MAX_BINDINGS];
	uint32_t attrib[ARIEL_VS_MAX_ATTRIBS];
	uint32_t reserved5[3];
	uint32_t header_crc32;                  /* CRC-32 of bytes 0..507 */
};
_Static_assert(sizeof(struct ariel_asb_header_v5) == 512, "asb v5 header layout");
_Static_assert(offsetof(struct ariel_asb_header_v5, name) == offsetof(struct ariel_asb_header_v4, name) &&
	       offsetof(struct ariel_asb_header_v5, vi_address32_hi) == 384, "asb v5 = v4 + the vertex section");

/* v6 (sdk/PROPOSAL-ngg.md 1A / 3A): a vertex shader compiled for the NGG path. The blob names its
 * hardware stage and carries the registers its code needs, as a PS5 binary carries its "special"
 * registers (level 3). The v5 fields (the resource and the vertex-input sections may both be empty,
 * all zero), then the NGG section at 512; the code starts at 768. In the common part rsrc1 / rsrc2
 * are SPI_SHADER_PGM_RSRC1_GS / RSRC2_GS, and stage word 0 is GS_VGPR_COMP_CNT (gfx.h). The user
 * table counts from s8 (SPI_SHADER_USER_DATA_GS_0) and has exactly one NGG_LDS_LAYOUT entry.
 *   hw_stage         ARIEL_VS_HW_NGG (1); the legacy VS (0) is not a v6 blob
 *   user_sgpr_base   8, the SGPR of user entry 0 (the merged stage's 8 system SGPRs come first)
 *   es_vgpr_comp_cnt RSRC2_GS.ES_VGPR_COMP_CNT
 *   ngg[]            the register values, enum ariel_ngg_reg (gfx.h); rules in ariel_gfx_desc_check() */
struct ariel_asb_header_v6 {
	ARIEL_ASB_COMMON_FIELDS;
	uint32_t arg_bytes, arg_align;
	uint32_t num_user, reserved;
	struct ariel_asb_user user[ARIEL_ASB_MAX_USER];
	uint32_t stage_regs[8];
	uint32_t address32_hi, table_bytes, num_res, reserved2;
	struct ariel_asb_res res[ARIEL_RES_MAX];
	char name[28];
	uint32_t reserved3;
	uint32_t vi_address32_hi, num_bindings, num_attribs, reserved4;
	uint16_t stride[ARIEL_VS_MAX_BINDINGS];
	uint32_t attrib[ARIEL_VS_MAX_ATTRIBS];
	uint32_t reserved5[3];
	uint32_t reserved6;                     /* 0 (v5's header_crc32 position) */
	uint32_t hw_stage, user_sgpr_base, es_vgpr_comp_cnt, reserved7;
	uint32_t ngg[ARIEL_NGG_NUM_REGS];
	uint32_t reserved8;
	uint32_t header_crc32;                  /* CRC-32 of bytes 0..571 */
};
_Static_assert(sizeof(struct ariel_asb_header_v6) == 576, "asb v6 header layout");
_Static_assert(offsetof(struct ariel_asb_header_v6, reserved5) == offsetof(struct ariel_asb_header_v5, reserved5) &&
	       offsetof(struct ariel_asb_header_v6, hw_stage) == 512, "asb v6 = v5 + the NGG section");
#define ARIEL_ASB_V6_CODE_OFFSET        768u

/* A parsed blob: points into the caller's buffer (no copy, no allocation).
 * hdr is valid for the common fields only (version decides the rest). Compute blobs
 * (v1, v2) fill desc; graphics blobs (v3) fill gfx. */
struct ariel_shader_blob {
	const struct ariel_asb_header *hdr;
	uint32_t version;
	uint32_t header_crc32;
	struct ariel_cs_desc desc;      /* compute: ready for ariel_cs_load() */
	struct ariel_gfx_shader_desc gfx;       /* VS / PS */
	char name[28];
};

/* CRC-32 (IEEE 802.3, reflected, poly 0xEDB88320), identical to zlib.crc32. */
uint32_t ariel_crc32(const void *data, size_t n);

/* Checks the blob's structure and limits (no device needed). 0 on success;
 * otherwise writes the reason to err (if given) and returns -1. The code must
 * be 4-byte aligned in memory: keep the whole blob 4-byte aligned. */
int ariel_shader_blob_parse(const void *blob, size_t size, struct ariel_shader_blob *out,
			    char *err, size_t errsz);

/* Parses, checks the target against the device, loads the code into 'heap' and
 * verifies the header's RSRC1/2/3 against the loader's own computation. */
int ariel_cs_load_blob(struct ariel_cs *cs, const struct ariel_device *dev, struct ariel_heap *heap,
		       const void *blob, size_t size, char *err, size_t errsz);

/* Device checks shared by every loader: a blob with a resource table must have been compiled
 * for the device's 32-bit window (address32_hi). 0 ok; -1 and the reason. */
int ariel_blob_check_device(const struct ariel_shader_blob *b, const struct ariel_device *dev, char *err,
			    size_t errsz);

#endif /* ARIEL_SHADER_H */
