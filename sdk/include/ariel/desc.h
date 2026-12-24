/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - resource descriptors (GFX10): buffers (V#), images (T#), samplers (S#).
 *
 * The console model (PS5 / GNM, public descriptions; sdk/PROPOSAL-descriptors.md, option A
 * approved 2026-11-04): a descriptor is a small record the game builds on the CPU and writes
 * into its own memory (a resource table); the shader loads it with scalar loads through one
 * pointer in user data. There is no driver-managed descriptor pool. Each object below IS the
 * descriptor (its dwords), built once by its init call, and copied into tables as is (GNM's
 * Buffer / Texture / Sampler objects).
 *
 * Reference: RADV itself. tools/radv_desc_ref gets the exact descriptors RADV writes on the
 * gfx1013 drm-shim (VK_EXT_descriptor_buffer, vkGetDescriptorEXT) and tests/graphics/desc_ref/ keeps
 * them; tests/graphics/desc_test requires every SDK descriptor to equal RADV's bit for bit.
 *
 * Limits (each widens with a test): buffers are raw (SSBO / UBO, byte addressed); images are 2D,
 * one layer, a mip chain linear or in one of three tiled modes (sdk/PROPOSAL-mips-tiling.md,
 * approved 2026-11-05), in the formats below; samplers have no anisotropy, no depth compare, and a
 * transparent black border.
 *
 * Addresses (sdk/PROPOSAL-canonical-va.md, option A, decided 2026-11-05): every encoder takes the
 * address as the heap gave it, canonical (ariel_va_canonical(), heap.h: a va32 heap's
 * 0xffff8000_xxxxxxxx as well as a low one), and encodes its low 48 bits, which is what RADV's
 * field macros keep: S_008F04_BASE_ADDRESS_HI(va >> 32), 16 bits, for buffers
 * (ac_descriptors.c ac_build_buffer_descriptor(), radv_cmd_buffer.c
 * radv_write_vertex_descriptor()); va >> 8 and S_008F14_BASE_ADDRESS_HI(va >> 40), 8 bits, for
 * images (ac_set_mutable_tex_desc_fields()). A value that is not canonical is refused, where
 * RADV would mask it into another address; images say "address 0x... is not a canonical 48-bit
 * GPU address".
 *
 * Sources (checked 2026-11-04; Mesa 26.2.6 in ariel-mesa):
 *   [M-RSRC]  mesa src/amd/registers/gfx10-rsrc.json: SQ_BUF_RSRC_WORD0..3, SQ_IMG_RSRC_WORD0..7,
 *             SQ_IMG_SAMP_WORD0..3 fields; enum GFX10_FORMAT (8_8_8_8_UNORM 56, 8_8_8_8_SRGB 130,
 *             32_FLOAT 22), BC_SWIZZLE, OOB_SELECT (RAW 3)
 *   [M-ENUM]  mesa src/amd/registers/gfx9.json enums that sid.h uses for these fields on GFX9+:
 *             SQ_SEL_0 0, SQ_SEL_1 1, SQ_SEL_X..W 4..7; SQ_RSRC_IMG_2D 9; SQ_TEX_WRAP 0, MIRROR 1,
 *             CLAMP_LAST_TEXEL 2, CLAMP_BORDER 6; SQ_TEX_XY_FILTER_POINT 0, BILINEAR 1;
 *             SQ_TEX_Z_FILTER_NONE 0, POINT 1, LINEAR 2
 *   [M-BUF]   mesa src/amd/common/ac_descriptors.c ac_build_raw_buffer_descriptor(),
 *             ac_build_buffer_descriptor(), ac_set_buf_desc_word3(); src/amd/vulkan
 *             radv_descriptors.h radv_write_buffer_descriptor(): size aligned to 4, format 32_FLOAT,
 *             swizzle XYZW, OOB_SELECT RAW, RESOURCE_LEVEL = has_desc_resource_level (true on GFX10,
 *             ac_gpu_info.c)
 *   [M-TEX]   ac_descriptors.c ac_build_gfx10_texture_descriptor() and
 *             ac_set_mutable_tex_desc_fields(): base address >> 8, BASE_ADDRESS_HI = va >> 40,
 *             SW_MODE 0 (linear), PERF_MOD 4; ac_formats.c ac_border_color_swizzle()
 *   [M-SAMP]  ac_descriptors.c ac_build_sampler_descriptor(); radv_sampler.c
 *             radv_make_sampler_descriptor(): TRUNC_COORD when min and mag are NEAREST, LOD in
 *             unsigned 4.8 fixed point clamped to [0, 15], ANISO_OVERRIDE = 0 (single level)
 *   [M-LIN]   mesa src/amd/addrlib gfx10addrlib.cpp HwlComputeSurfaceInfoLinear(): linear pitch =
 *             width aligned to 256 bytes / bytes per pixel; GFX10 (not 10.3) has no custom pitch in
 *             the descriptor, so the texture's rows must be laid out with this pitch. A mip chain:
 *             the levels from the smallest (offset 0) to level 0, each its pitch (its width aligned
 *             the same way) times its height; level L's size is Gfx10Lib::GetMipSize(): width and
 *             height shifted right by L ROUNDED UP (ShiftCeil, gfx10addrlib.h), not down
 *   [M-MIP]   gfx10-rsrc.json: SQ_IMG_RSRC_WORD3 BASE_LEVEL [15:12], LAST_LEVEL [19:16], SW_MODE
 *             [24:20]; WORD5 MAX_MIP [7:4]. RADV (tests/graphics/desc_ref/radv_desc_tex.txt,
 *             tools/radv_desc_ref --tex): MAX_MIP = the image's levels - 1, BASE_LEVEL / LAST_LEVEL =
 *             the view's first and last level; the base address is the chain's start
 *   [M-SW]    addrlib inc/addrtypes.h AddrSwizzleMode: SW_4KB_D_X 22, SW_64KB_D_X 26, SW_64KB_R_X
 *             27; their base alignment 4096 / 65536 (RADV's VkMemoryRequirements.alignment, the
 *             reference above). RADV adds a per-image tile swizzle to word 0's low bits
 *             (ac_surface.c use_tile_swizzle()); the SDK's is always 0, RADV's too with the
 *             host-transfer usage, which is what the reference compares against
 */
#ifndef ARIEL_DESC_H
#define ARIEL_DESC_H

#include <stddef.h>
#include <stdint.h>

/* ---- buffer: V#, 16 bytes ---- */
struct ariel_buffer_desc {
	uint32_t dw[4];
};
/* A raw buffer [va, va + bytes) for storage / uniform access (bytes rounded up to 4).
 * 0 ok; -1 if va is not canonical or bytes is 0 or > 0xFFFFFFFC. */
int ariel_desc_buffer(struct ariel_buffer_desc *d, uint64_t va, uint64_t bytes);
/* A vertex buffer (Phase 3 step 5, sdk/PROPOSAL-cube.md; GNM Buffer::initAsVertexBuffer): the V# a
 * vertex shader fetches its attributes through, put into its vertex buffer table with
 * ariel_vertex_table_put() (draw.h). The same raw V# as ariel_desc_buffer() with STRIDE set,
 * NUM_RECORDS in vertices and OOB_SELECT STRUCTURED: a vertex index >= num_vertices reads 0.
 * stride 0 (every vertex reads the same element): OOB_SELECT RAW and the third argument is the
 * buffer's size in bytes, as RADV.
 *   [M-VB] mesa src/amd/vulkan/radv_cmd_buffer.c radv_write_vertex_descriptor() (static input,
 *          no per-attribute descriptors): word 3 = 0x11014FAC with a stride; fields gfx10-rsrc.json
 *          SQ_BUF_RSRC_WORD1 STRIDE [29:16], WORD3 OOB_SELECT [29:28]
 * RADV keeps this V# in its upload buffer, outside the IB dump: desc_test checks it against the
 * source, the board test (cube_test) sees STRIDE and NUM_RECORDS through their controls.
 * 0 ok; -1 if va is not canonical, stride > 16383 (the field) or the count is 0. */
#define ARIEL_VB_MAX_STRIDE             16383u
int ariel_desc_vertex_buffer(struct ariel_buffer_desc *d, uint64_t va, uint32_t stride, uint32_t num_vertices);

/* ---- image: T#, 32 bytes ---- */
enum ariel_tex_format {
	ARIEL_TEX_R8G8B8A8_UNORM = 1,
	ARIEL_TEX_B8G8R8A8_UNORM = 2,
	ARIEL_TEX_R8G8B8A8_SRGB = 3,
	ARIEL_TEX_R32_FLOAT = 4,
	ARIEL_TEX_R8_UNORM = 5,         /* GFX10_FORMAT_8_UNORM 1, (x, 0, 0, 1) as RADV */
	ARIEL_TEX_R8G8_UNORM = 6,       /* GFX10_FORMAT_8_8_UNORM 14, (x, y, 0, 1) as RADV */
};
/* SW_MODE values [M-SW]; a tiled image's mode and size come from its .atx file (tools/texc), the
 * SDK does not tile. Only these are accepted. */
#define ARIEL_SW_LINEAR                 0u
#define ARIEL_SW_4KB_D_X                22u
#define ARIEL_SW_64KB_D_X               26u
#define ARIEL_SW_64KB_R_X               27u
#define ARIEL_TEX_MAX_LEVELS            15u     /* 16384 = 2^14: 15 levels; LAST_LEVEL is 4 bits */
/* The base alignment of a mode: 256 linear, 4096, 65536; 0 for a mode not accepted. */
uint32_t ariel_tex_sw_align(uint32_t sw_mode);

/* GNM Texture::initAs2d (level 2: the call's shape; values from RADV). */
struct ariel_image_info {
	uint64_t va;                    /* canonical; aligned to ariel_tex_sw_align(sw_mode) */
	uint32_t width, height;         /* 1..16384 */
	uint32_t format;                /* enum ariel_tex_format */
	uint32_t levels;                /* 0 or 1: one level; at most floor(log2(max(w, h))) + 1 */
	uint32_t sw_mode;               /* ARIEL_SW_*; 0 (linear) as before */
	uint64_t size_bytes;            /* tiled: the chain's size from its .atx (required); linear: 0 */
};
struct ariel_image_desc {
	uint32_t dw[8];
	uint32_t width, height;
	uint32_t levels, sw_mode;
	uint32_t pitch_bytes;           /* linear: level 0's row pitch [M-LIN]; tiled: 0 */
	uint64_t size_bytes;            /* the whole chain */
	/* linear only: where level L starts (bytes from va) and its row pitch, so the game can write
	 * it [M-LIN]; tiled: 0 (the .atx data is already in place) */
	uint64_t level_offset[ARIEL_TEX_MAX_LEVELS];
	uint32_t level_pitch_bytes[ARIEL_TEX_MAX_LEVELS];
};
int ariel_desc_image(struct ariel_image_desc *d, const struct ariel_image_info *info, char *err, size_t errsz);
/* GNM Texture::setMipLevelRange: the levels the sampler may use, base <= last < levels
 * (BASE_LEVEL / LAST_LEVEL; MAX_MIP keeps the image's) [M-MIP]. 0 ok, -1 out of range. */
int ariel_desc_image_set_level_range(struct ariel_image_desc *d, unsigned base, unsigned last);

/* A depth target read as a texture (Phase 3 step 4c, sdk/PROPOSAL-texture.md option A; GNM
 * Texture::initFromDepthRenderTarget). RADV's sampled-image descriptor of a depth image without
 * HTILE = the linear R32_FLOAT one except SW_MODE 24 (64KB_Z_X); D16: FORMAT 16_UNORM
 * (tests/graphics/desc_ref/radv_desc_depth.txt, tools/radv_desc_ref --depth with RADV_DEBUG=nohiz).
 * The shader reads the depth value in .x, (x, 0, 0, 1). pitch_bytes is 0 (not linear),
 * size_bytes the target's. The target's address follows ariel_desc_image()'s rule (canonical;
 * ariel_depth_target_init() already refuses any other). */
struct ariel_depth_target;
int ariel_desc_image_from_depth(struct ariel_image_desc *d, const struct ariel_depth_target *dt, char *err,
				size_t errsz);

/* ---- sampler: S#, 16 bytes ---- */
enum ariel_filter { ARIEL_FILTER_NEAREST = 0, ARIEL_FILTER_LINEAR = 1 };
enum ariel_address {
	ARIEL_ADDRESS_REPEAT = 0,
	ARIEL_ADDRESS_MIRROR = 1,
	ARIEL_ADDRESS_CLAMP_EDGE = 2,
	ARIEL_ADDRESS_CLAMP_BORDER = 6,         /* transparent black */
};
struct ariel_sampler_info {
	uint32_t mag, min, mip;         /* enum ariel_filter (mip: between levels) */
	uint32_t u, v, w;               /* enum ariel_address */
	float min_lod, max_lod;         /* clamped to [0, 15] */
};
struct ariel_sampler_desc {
	uint32_t dw[4];
};
int ariel_desc_sampler(struct ariel_sampler_desc *d, const struct ariel_sampler_info *info, char *err, size_t errsz);

/*
 * ---- resource tables (option A + addendum, approved 2026-11-04) ----
 *
 * A shader that reads resources declares one table: its bindings, each at a byte offset, laid
 * out by the compiler as RADV lays out descriptor set 0 [R-SET], so the code equals RADV's. The
 * blob carries the layout (shader.h, .asb v4) and the loaded shader keeps it in abi.res; the
 * game allocates the table in a va32 heap (heap.h), writes the descriptors with
 * ariel_table_put_*(), and puts the table's address in the shader's argument block (user-SGPR
 * kind TABLE32, compute.h).
 *
 *   [R-SET]   mesa src/amd/vulkan radv_descriptor_set.c radv_CreateDescriptorSetLayout(): per
 *             binding, size by type (radv_constants.h RADV_BUFFER_DESC_SIZE 16,
 *             RADV_SAMPLER_DESC_SIZE 16; radv_physical_device.h radv_get_sampled_image_desc_size()
 *             = 32 + 32 for the FMASK descriptor when use_fmask, true on GFX10), alignment by type
 *             (radv_descriptors.c radv_descriptor_alignment(): buffers / samplers 16, images 32)
 *
 * The kind values are part of the .asb format: never renumber them.
 */
enum ariel_res_kind {
	ARIEL_RES_BUFFER = 1,           /* V#, 16-byte slot */
	ARIEL_RES_IMAGE = 2,            /* T# in the first 32 bytes of a 64-byte slot (the rest: FMASK, 0) */
	ARIEL_RES_SAMPLER = 3,          /* S#, 16-byte slot */
};
#define ARIEL_RES_MAX                   16u
#define ARIEL_RES_MAX_TABLE_BYTES       65536u

struct ariel_res_binding {
	uint8_t binding;                /* the shader's binding number (set 0) */
	uint8_t kind;                   /* enum ariel_res_kind */
	uint16_t count;                 /* array elements, >= 1 */
	uint32_t offset;                /* byte offset of element 0 in the table */
};
struct ariel_resources {
	uint32_t address32_hi;          /* compiled into the code; must equal the device's */
	uint32_t table_bytes;           /* table size; multiple of 16 */
	unsigned num;                   /* bindings used (0: the shader reads no resources) */
	struct ariel_res_binding b[ARIEL_RES_MAX];
};

/* Slot size and alignment of a kind [R-SET]; 0 for an unknown kind. */
unsigned ariel_res_stride(unsigned kind);
unsigned ariel_res_align(unsigned kind);
/* Checks a layout: known kinds, unique bindings, aligned offsets, slots inside the table and not
 * overlapping, address32_hi set iff there are bindings. 0 if valid; else -1 and the reason. */
int ariel_resources_check(const struct ariel_resources *r, char *err, size_t errsz);

/* Writes one descriptor into a table (CPU pointer to its first byte) at binding / element.
 * Refused (-1): no such binding, element out of range, binding of another kind. An image slot's
 * FMASK half is written as zero. */
int ariel_table_put_buffer(void *table, const struct ariel_resources *r, unsigned binding, unsigned element,
			   const struct ariel_buffer_desc *d);
int ariel_table_put_image(void *table, const struct ariel_resources *r, unsigned binding, unsigned element,
			  const struct ariel_image_desc *d);
int ariel_table_put_sampler(void *table, const struct ariel_resources *r, unsigned binding, unsigned element,
			    const struct ariel_sampler_desc *d);

#endif /* ARIEL_DESC_H */
