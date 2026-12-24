// SPDX-License-Identifier: MIT
/* Project Ariel SDK - .atx texture blobs (ariel/texture.h). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ariel/shader.h"   /* ariel_crc32() */
#include "ariel/texture.h"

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

static uint32_t fmt_bpp(uint32_t format)
{
	switch (format) {       /* the formats tools/texc writes */
	case ARIEL_TEX_R8G8B8A8_UNORM:
	case ARIEL_TEX_B8G8R8A8_UNORM:
	case ARIEL_TEX_R8G8B8A8_SRGB: return 4;
	case ARIEL_TEX_R8G8_UNORM: return 2;
	case ARIEL_TEX_R8_UNORM: return 1;
	default: return 0;
	}
}

int ariel_texture_blob_parse(const void *blob, size_t bytes, struct ariel_image_info *info, const void **data,
			     char *err, size_t errsz)
{
	memset(info, 0, sizeof *info);
	*data = NULL;
	struct ariel_atx_header h;
	if (!blob)
		return fail(err, errsz, "blob is NULL");
	if (bytes < sizeof h)
		return fail(err, errsz, "blob too small for an .atx header (%zu bytes)", bytes);
	memcpy(&h, blob, sizeof h);
	if (h.magic != ARIEL_ATX_MAGIC)
		return fail(err, errsz, "bad magic 0x%08x (not an .atx blob)", h.magic);
	if (h.version != ARIEL_ATX_VERSION)
		return fail(err, errsz, "unsupported version %u (loader knows %u)", h.version, ARIEL_ATX_VERSION);
	if (h.header_bytes != sizeof h)
		return fail(err, errsz, "header_bytes %u, expected %zu", h.header_bytes, sizeof h);
	const uint32_t hcrc = ariel_crc32(&h, sizeof h - 4);
	if (hcrc != h.header_crc32)
		return fail(err, errsz, "header CRC-32 0x%08x, header says 0x%08x (corrupted header)", hcrc,
			    h.header_crc32);
	if (h.reserved0 || h.reserved1 || h.reserved2)
		return fail(err, errsz, "reserved header fields not 0");
	const uint32_t bpp = fmt_bpp(h.format);
	if (!bpp)
		return fail(err, errsz, "format %u not in a .atx (RGBA8 1, BGRA8 2, sRGB RGBA8 3, R8 5, R8G8 6)",
			    h.format);
	if (!h.width || !h.height || h.width > 16384 || h.height > 16384)
		return fail(err, errsz, "size %ux%u outside 1..16384", h.width, h.height);
	uint32_t max_levels = 1;
	for (uint32_t m = h.width > h.height ? h.width : h.height; m > 1; m >>= 1)
		max_levels++;
	if (!h.levels || h.levels > max_levels)
		return fail(err, errsz, "%u levels for %ux%u (1..%u)", h.levels, h.width, h.height, max_levels);
	const uint32_t align = ariel_tex_sw_align(h.sw_mode);
	if (!align)
		return fail(err, errsz, "swizzle mode %u not supported (0, 22, 26, 27)", h.sw_mode);
	if (h.align != align)
		return fail(err, errsz, "alignment %u, swizzle mode %u needs %u", h.align, h.sw_mode, align);
	if (h.tile_swizzle)
		return fail(err, errsz, "tile swizzle %u (a .atx v1 has 0)", h.tile_swizzle);
	if (h.data_offset != ARIEL_ATX_DATA_OFFSET)
		return fail(err, errsz, "data_offset %u, expected %u", h.data_offset, ARIEL_ATX_DATA_OFFSET);
	if (!h.size_bytes || h.size_bytes % align)
		return fail(err, errsz, "size %llu is 0 or not a multiple of the alignment %u",
			    (unsigned long long)h.size_bytes, align);
	/* bytes >= the header only: a blob of 432..511 bytes would wrap bytes - data_offset */
	if (bytes < h.data_offset || h.size_bytes > bytes - h.data_offset)
		return fail(err, errsz, "data [%u, +%llu) runs past the end of the blob (%zu bytes)", h.data_offset,
			    (unsigned long long)h.size_bytes, bytes);
	for (uint32_t l = 0; l < ARIEL_TEX_MAX_LEVELS; l++) {
		const struct ariel_atx_level *lv = &h.level[l];
		if (l >= h.levels) {
			if (lv->offset || lv->size || lv->pitch_bytes || lv->reserved)
				return fail(err, errsz, "level %u beyond the chain's %u is not 0", l, h.levels);
			continue;
		}
		if (lv->reserved)
			return fail(err, errsz, "level %u: reserved field not 0", l);
		if (!lv->size || lv->offset > h.size_bytes || lv->size > h.size_bytes - lv->offset)
			return fail(err, errsz, "level %u: range [%llu, +%llu) outside the chain's %llu bytes", l,
				    (unsigned long long)lv->offset, (unsigned long long)lv->size,
				    (unsigned long long)h.size_bytes);
		if (h.sw_mode != ARIEL_SW_LINEAR && lv->pitch_bytes)
			return fail(err, errsz, "level %u: a pitch in a tiled chain", l);
	}
	const uint8_t *d = (const uint8_t *)blob + h.data_offset;
	const uint32_t dcrc = ariel_crc32(d, (size_t)h.size_bytes);
	if (dcrc != h.data_crc32)
		return fail(err, errsz, "data CRC-32 0x%08x, header says 0x%08x (corrupted data)", dcrc, h.data_crc32);

	struct ariel_image_info ii = {
		.va = 0, .width = h.width, .height = h.height, .format = h.format, .levels = h.levels,
		.sw_mode = h.sw_mode, .size_bytes = h.size_bytes,
	};
	if (h.sw_mode == ARIEL_SW_LINEAR) {
		/* a linear chain must be laid out by the SDK's own rule (desc.h [M-LIN]), which is the one
		 * the descriptor's hardware addressing and RADV's layout agree on */
		struct ariel_image_desc ld;
		struct ariel_image_info li = ii;
		li.va = 1ull << 16;
		char e2[160];
		if (ariel_desc_image(&ld, &li, e2, sizeof e2))
			return fail(err, errsz, "linear chain: %s", e2);
		for (uint32_t l = 0; l < h.levels; l++) {
			const uint32_t mh = (h.height >> l) ? (h.height >> l) : 1;
			const uint32_t mw = (h.width >> l) ? (h.width >> l) : 1;
			const uint64_t want = (uint64_t)ld.level_pitch_bytes[l] * (mh - 1) + (uint64_t)mw * bpp;
			if (h.level[l].offset != ld.level_offset[l] || h.level[l].pitch_bytes != ld.level_pitch_bytes[l] ||
			    h.level[l].size != want)
				return fail(err, errsz,
					    "linear level %u at %llu, pitch %u, %llu bytes; the SDK's layout gives %llu, %u, %llu",
					    l, (unsigned long long)h.level[l].offset, h.level[l].pitch_bytes,
					    (unsigned long long)h.level[l].size, (unsigned long long)ld.level_offset[l],
					    ld.level_pitch_bytes[l], (unsigned long long)want);
		}
	}
	*info = ii;
	*data = d;
	return 0;
}
