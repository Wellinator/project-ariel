/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel SDK - texture blobs (.atx): textures laid out offline in the hardware's layout
 * (sdk/PROPOSAL-mips-tiling.md, approved 2026-11-05, options 1A and 3A).
 *
 * The console model (PS5 / GNM, level 2: public descriptions, not verified): textures ship as
 * pre-tiled asset files made by offline tools (GNF on the PS4); the game copies the bytes into its
 * own memory and points a Texture at them. Nothing is tiled at runtime. Here the offline tool is
 * tools/texc, which lays every texel out with Mesa's addrlib (ac_surface_addr_from_coord(), the
 * code RADV uses), with the swizzle mode addrlib prefers for a sampled image as RADV asks for it,
 * and tile swizzle 0. The SDK does not tile: it checks the header, as it checks an .asb, and
 * fills an ariel_image_info for ariel_desc_image() (desc.h).
 *
 * Use:
 *   struct ariel_image_info ii; const void *data;
 *   ariel_texture_blob_parse(blob, size, &ii, &data, err, sizeof err);
 *   ii.va = <an address aligned to ariel_tex_sw_align(ii.sw_mode)>;
 *   memcpy(<that address's CPU mapping>, data, ii.size_bytes);
 *   ariel_desc_image(&tex, &ii, err, sizeof err);
 *
 * .atx v1, little-endian (all fields are checked, see ariel_texture_blob_parse()):
 *   struct ariel_atx_header (432 bytes), zero padding, the data at data_offset (512), size_bytes
 *   long: the whole chain exactly as the texture unit reads it from the image's base address.
 *   The per-level table is for tools and tests (the hardware finds every level from width, height,
 *   levels and SW_MODE): offset and size are the byte range level L's texels occupy, which for
 *   tiled levels inside the mip tail overlap; pitch_bytes is the row pitch for a linear chain and
 *   0 for a tiled one. A linear chain's table must equal the SDK's own layout (desc.h [M-LIN]).
 */
#ifndef ARIEL_TEXTURE_H
#define ARIEL_TEXTURE_H

#include <stddef.h>
#include <stdint.h>

#include "ariel/desc.h"

#define ARIEL_ATX_MAGIC         0x31585441u     /* "ATX1" */
#define ARIEL_ATX_VERSION       1u
#define ARIEL_ATX_DATA_OFFSET   512u            /* v1: the data starts here */

struct ariel_atx_level {
	uint64_t offset;                /* first byte of the level's texels, from the chain's start */
	uint64_t size;                  /* last byte + 1 - offset */
	uint32_t pitch_bytes;           /* linear: the row pitch; tiled: 0 */
	uint32_t reserved;              /* 0 */
};

struct ariel_atx_header {
	uint32_t magic, version, header_bytes;  /* "ATX1", 1, sizeof(struct ariel_atx_header) */
	uint32_t format;                /* enum ariel_tex_format: RGBA8, BGRA8, sRGB RGBA8, R8, R8G8 */
	uint32_t width, height;         /* 1..16384 */
	uint32_t levels;                /* 1..floor(log2(max(w, h))) + 1 */
	uint32_t sw_mode;               /* ARIEL_SW_*: 0 (linear), 22, 26, 27 */
	uint32_t align;                 /* = ariel_tex_sw_align(sw_mode) */
	uint32_t tile_swizzle;          /* 0 (v1): the address bits RADV may XOR in are not used */
	uint32_t data_offset;           /* ARIEL_ATX_DATA_OFFSET */
	uint32_t reserved0;             /* 0 */
	uint64_t size_bytes;            /* the chain's bytes, a multiple of align */
	uint32_t data_crc32;            /* CRC-32 (ariel_crc32(), shader.h) of the data */
	uint32_t reserved1;             /* 0 */
	struct ariel_atx_level level[ARIEL_TEX_MAX_LEVELS];    /* levels..14 all 0 */
	uint32_t reserved2;             /* 0 */
	uint32_t header_crc32;          /* CRC-32 of bytes 0..427 */
};
_Static_assert(sizeof(struct ariel_atx_header) == 432, "atx v1 header layout");

/* Checks a .atx blob (no device needed) and fills *info (va = 0: the caller places the data) and
 * *data (points into the blob, size_bytes long). 0 ok; otherwise the reason in err and -1. The
 * blob needs no particular alignment. */
int ariel_texture_blob_parse(const void *blob, size_t bytes, struct ariel_image_info *info, const void **data,
			     char *err, size_t errsz);

#endif
