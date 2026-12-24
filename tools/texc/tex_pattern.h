/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the known texel pattern of the tiling checks (sdk/PROPOSAL-mips-tiling.md, step 2).
 *
 * One byte per (level, x, y, byte-in-texel), from a 32-bit integer hash (the finalizer of
 * MurmurHash3, constants as published). Every level, every texel and every byte of a texel differ,
 * so a wrong level, a wrong layout or a wrong offset changes the image's bytes. Used by the two
 * paths that must agree byte for byte:
 *   tools/radv_desc_ref --hic   RADV's host image copy (vkCopyMemoryToImageEXT) of this pattern
 *   tools/texc --pattern        texc's own placement of the same pattern
 * It is content, not hardware: nothing here is a register value.
 */
#ifndef ARIEL_TEX_PATTERN_H
#define ARIEL_TEX_PATTERN_H

#include <stdint.h>

static inline uint8_t ariel_tex_pattern_byte(unsigned level, unsigned x, unsigned y, unsigned c)
{
	uint32_t h = (uint32_t)level * 0x9E3779B1u ^ (uint32_t)x * 0x85EBCA77u ^ (uint32_t)y * 0xC2B2AE3Du ^
		     (uint32_t)c * 0x27D4EB2Fu ^ 0xA5A5A5A5u;
	h ^= h >> 16;
	h *= 0x85EBCA6Bu;
	h ^= h >> 13;
	h *= 0xC2B2AE35u;
	h ^= h >> 16;
	return (uint8_t)h;
}

/* Level L's texels: the dimension shifted right by L, rounded DOWN, at least 1. This is the
 * level's logical size (Vulkan's mip extent; addrlib gfx10addrlib.cpp asserts
 * ShiftRight(unalignedWidth, mipId) == the requested level width in its non-block-compressed
 * view). The memory addrlib reserves for a level is ShiftCeil of it (Gfx10Lib::GetMipSize(),
 * "hwMipWidth"; desc.h [M-LIN]): the extra row or column, when there is one, is padding that
 * both paths leave at 0. Which size the texture unit addresses is a board question (step 4). */
static inline unsigned ariel_tex_level_dim(unsigned dim, unsigned level)
{
	unsigned d = dim >> level;
	return d ? d : 1;
}

#endif
