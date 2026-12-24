// SPDX-License-Identifier: MIT
/* Project Ariel SDK - resource descriptors (GFX10). Sources in ariel/desc.h. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ariel/desc.h"
#include "ariel/draw.h"     /* struct ariel_depth_target */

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

/* [M-ENUM] destination selects */
#define SEL_0   0u
#define SEL_1   1u
#define SEL_X   4u
#define SEL_Y   5u
#define SEL_Z   6u
#define SEL_W   7u
#define DST_SEL(x, y, z, w)     ((x) | (y) << 3 | (z) << 6 | (w) << 9)  /* [M-RSRC] WORD3 [11:0] */

/* [M-RSRC] GFX10_FORMAT */
#define GFX10_FORMAT_8_UNORM            1u
#define GFX10_FORMAT_16_UNORM           7u
#define GFX10_FORMAT_8_8_UNORM          14u
#define GFX10_FORMAT_32_UINT            20u
#define GFX10_FORMAT_32_FLOAT           22u
#define GFX10_FORMAT_8_8_8_8_UNORM      56u
#define GFX10_FORMAT_8_8_8_8_SRGB       130u
/* [M-RSRC] BC_SWIZZLE */
#define BC_SWIZZLE_XYZW 0u
#define BC_SWIZZLE_XWYZ 1u
#define BC_SWIZZLE_ZYXW 4u

/* ------------------------------------------------------------------ buffer */

int ariel_desc_buffer(struct ariel_buffer_desc *d, uint64_t va, uint64_t bytes)
{
	memset(d, 0, sizeof *d);
	if (!ariel_va_canonical(va) || !bytes || bytes > 0xFFFFFFFCull)
		return -1;
	/* [M-BUF] WORD0 BASE_ADDRESS, WORD1 BASE_ADDRESS_HI [15:0] (STRIDE 0, no swizzle),
	 * WORD2 NUM_RECORDS = size aligned to 4, WORD3: XYZW, FORMAT 32_FLOAT [18:12],
	 * RESOURCE_LEVEL [24], OOB_SELECT RAW [29:28]. The address: the low 48 bits of the canonical
	 * form, RADV's S_008F04_BASE_ADDRESS_HI(va >> 32), a 16-bit field (ac_build_buffer_descriptor()) */
	va &= ARIEL_VA_MASK;
	d->dw[0] = (uint32_t)va;
	d->dw[1] = (uint32_t)(va >> 32);
	d->dw[2] = (uint32_t)((bytes + 3) & ~3ull);
	d->dw[3] = DST_SEL(SEL_X, SEL_Y, SEL_Z, SEL_W) | GFX10_FORMAT_32_FLOAT << 12 | 1u << 24 | 3u << 28;
	return 0;
}

int ariel_desc_vertex_buffer(struct ariel_buffer_desc *d, uint64_t va, uint32_t stride, uint32_t num_records)
{
	memset(d, 0, sizeof *d);
	if (!ariel_va_canonical(va) || stride > ARIEL_VB_MAX_STRIDE || !num_records)
		return -1;
	va &= ARIEL_VA_MASK;            /* the low 48 bits, as ariel_desc_buffer() ([M-VB]: the same macro) */
	/* [M-VB] radv_write_vertex_descriptor(), static vertex input on GFX10: WORD1 BASE_ADDRESS_HI
	 * [15:0] | STRIDE [29:16]; WORD2 NUM_RECORDS (vertices when strided: RADV's
	 * DIV_ROUND_UP(size, stride); bytes with stride 0); WORD3 XYZW, FORMAT 32_UINT [18:12] (the
	 * fetch is an untyped load, the format unused), RESOURCE_LEVEL [24], OOB_SELECT [29:28] =
	 * STRUCTURED (1: index >= NUM_RECORDS is out of bounds) when strided, RAW (3) with stride 0 */
	d->dw[0] = (uint32_t)va;
	d->dw[1] = (uint32_t)(va >> 32) | stride << 16;
	d->dw[2] = num_records;
	d->dw[3] = DST_SEL(SEL_X, SEL_Y, SEL_Z, SEL_W) | GFX10_FORMAT_32_UINT << 12 | 1u << 24 | (stride ? 1u : 3u) << 28;
	return 0;
}

/* ------------------------------------------------------------------ image */

int ariel_desc_image(struct ariel_image_desc *d, const struct ariel_image_info *in, char *err, size_t errsz)
{
	memset(d, 0, sizeof *d);
	uint32_t fmt, sel, bc, bpp = 4; /* the four RGBA / R32 formats: 4 bytes */
	switch (in->format) {
	case ARIEL_TEX_R8G8B8A8_UNORM:
		fmt = GFX10_FORMAT_8_8_8_8_UNORM, sel = DST_SEL(SEL_X, SEL_Y, SEL_Z, SEL_W), bc = BC_SWIZZLE_XYZW;
		break;
	case ARIEL_TEX_B8G8R8A8_UNORM:  /* the same format, components swizzled in the descriptor */
		fmt = GFX10_FORMAT_8_8_8_8_UNORM, sel = DST_SEL(SEL_Z, SEL_Y, SEL_X, SEL_W), bc = BC_SWIZZLE_ZYXW;
		break;
	case ARIEL_TEX_R8G8B8A8_SRGB:
		fmt = GFX10_FORMAT_8_8_8_8_SRGB, sel = DST_SEL(SEL_X, SEL_Y, SEL_Z, SEL_W), bc = BC_SWIZZLE_XYZW;
		break;
	case ARIEL_TEX_R32_FLOAT:       /* (x, 0, 0, 1) */
		fmt = GFX10_FORMAT_32_FLOAT, sel = DST_SEL(SEL_X, SEL_0, SEL_0, SEL_1), bc = BC_SWIZZLE_XWYZ;
		bpp = 4;
		break;
	case ARIEL_TEX_R8_UNORM:        /* (x, 0, 0, 1): radv_desc_tex.txt word 3 0x...204, BC XWYZ */
		fmt = GFX10_FORMAT_8_UNORM, sel = DST_SEL(SEL_X, SEL_0, SEL_0, SEL_1), bc = BC_SWIZZLE_XWYZ;
		bpp = 1;
		break;
	case ARIEL_TEX_R8G8_UNORM:      /* (x, y, 0, 1): word 3 0x...22c, BC XYZW */
		fmt = GFX10_FORMAT_8_8_UNORM, sel = DST_SEL(SEL_X, SEL_Y, SEL_0, SEL_1), bc = BC_SWIZZLE_XYZW;
		bpp = 2;
		break;
	default:
		return fail(err, errsz, "image format %u not supported", in->format);
	}
	if (!in->width || !in->height || in->width > 16384 || in->height > 16384)
		return fail(err, errsz, "image size %ux%u (1..16384)", in->width, in->height);
	if (!ariel_va_canonical(in->va))
		return fail(err, errsz, "address 0x%llx is not a canonical 48-bit GPU address",
			    (unsigned long long)in->va);
	const uint32_t align = ariel_tex_sw_align(in->sw_mode);
	if (!align)
		return fail(err, errsz, "swizzle mode %u not supported (0, 22, 26, 27)", in->sw_mode);
	if (!in->va || in->va % align)
		return fail(err, errsz, "image address 0x%llx not %u-byte aligned (swizzle mode %u)",
			    (unsigned long long)in->va, align, in->sw_mode);
	const uint32_t levels = in->levels ? in->levels : 1;
	uint32_t max_levels = 1;
	for (uint32_t m = in->width > in->height ? in->width : in->height; m > 1; m >>= 1)
		max_levels++;
	if (levels > max_levels)
		return fail(err, errsz, "%u levels for %ux%u (at most %u)", levels, in->width, in->height, max_levels);
	uint32_t w1 = in->width - 1, h1 = in->height - 1;
	/* [M-TEX] WORD0 BASE_ADDRESS = va >> 8 (tile swizzle 0); WORD1 BASE_ADDRESS_HI [7:0],
	 * MIN_LOD 0, FORMAT [28:20], WIDTH_LO [31:30]; WORD2 WIDTH_HI [11:0], HEIGHT [27:14],
	 * RESOURCE_LEVEL [31]; WORD3 DST_SEL, BASE_LEVEL 0, LAST_LEVEL = levels - 1, SW_MODE [M-MIP],
	 * BC_SWIZZLE [27:25], TYPE 2D [31:28]; WORD4 DEPTH 0 (last layer), BASE_ARRAY 0;
	 * WORD5 PERF_MOD 4 [22:20], MAX_MIP = levels - 1; WORD6/7 0 (no compression). The address: the low 48
	 * bits of the canonical form, RADV's S_008F14_BASE_ADDRESS_HI(va >> 40), an 8-bit field
	 * (ac_set_mutable_tex_desc_fields()) */
	const uint64_t va48 = in->va & ARIEL_VA_MASK;
	d->dw[0] = (uint32_t)(va48 >> 8);
	d->dw[1] = (uint32_t)(va48 >> 40);
	d->dw[1] |= fmt << 20 | (w1 & 3u) << 30;
	d->dw[2] = (w1 >> 2) | h1 << 14 | 1u << 31;
	d->dw[3] = sel | (levels - 1) << 16 | in->sw_mode << 20 | bc << 25 | 9u << 28;   /* [M-MIP] */
	d->dw[5] = (levels - 1) << 4 | 4u << 20;
	d->width = in->width;
	d->height = in->height;
	d->levels = levels;
	d->sw_mode = in->sw_mode;
	if (in->sw_mode != ARIEL_SW_LINEAR) {
		/* tiled: the layout is addrlib's, carried by the .atx; the SDK only points at it */
		if (!in->size_bytes)
			return fail(err, errsz, "a tiled image needs its size (from its .atx)");
		d->size_bytes = in->size_bytes;
		return 0;
	}
	/* [M-LIN] linear chain: smallest level first; ShiftCeil sizes; pitch aligned to 256 bytes */
	const uint32_t pa = 256 / bpp;
	uint64_t off = 0;
	for (int l = (int)levels - 1; l >= 0; l--) {
		uint32_t mw = (in->width + (1u << l) - 1) >> l, mh = (in->height + (1u << l) - 1) >> l;
		d->level_offset[l] = off;
		d->level_pitch_bytes[l] = ((mw + pa - 1) & ~(pa - 1)) * bpp;
		off += (uint64_t)d->level_pitch_bytes[l] * mh;
	}
	d->pitch_bytes = d->level_pitch_bytes[0];
	d->size_bytes = off;
	if (in->size_bytes && in->size_bytes != off)
		return fail(err, errsz, "linear image size %llu, the layout gives %llu",
			    (unsigned long long)in->size_bytes, (unsigned long long)off);
	return 0;
}

uint32_t ariel_tex_sw_align(uint32_t sw_mode)
{
	switch (sw_mode) {      /* [M-SW] */
	case ARIEL_SW_LINEAR: return 256;
	case ARIEL_SW_4KB_D_X: return 4096;
	case ARIEL_SW_64KB_D_X:
	case ARIEL_SW_64KB_R_X: return 65536;
	default: return 0;
	}
}

int ariel_desc_image_set_level_range(struct ariel_image_desc *d, unsigned base, unsigned last)
{
	if (base > last || last >= d->levels)
		return -1;
	/* [M-MIP] WORD3 BASE_LEVEL [15:12], LAST_LEVEL [19:16]; MAX_MIP (WORD5) stays the image's */
	d->dw[3] = (d->dw[3] & ~0xFF000u) | base << 12 | last << 16;
	return 0;
}

int ariel_desc_image_from_depth(struct ariel_image_desc *d, const struct ariel_depth_target *dt, char *err,
				size_t errsz)
{
	memset(d, 0, sizeof *d);
	if (dt->format != ARIEL_DEPTH_D32_FLOAT && dt->format != ARIEL_DEPTH_D16_UNORM)
		return fail(err, errsz, "depth format %u", dt->format);
	/* sdk/PROPOSAL-htile.md 2A: a DEPTH_ONLY HTILE is not TC-compatible, so the texture unit cannot
	 * read it without a decompress pass the SDK does not have */
	if (dt->htile == ARIEL_HTILE_DEPTH_ONLY)
		return fail(err, errsz, "a DEPTH_ONLY HTILE target cannot be sampled (use ARIEL_HTILE_TEXTURE)");
	if (dt->va % ARIEL_DEPTH_ALIGN)
		return fail(err, errsz, "depth address 0x%llx not %u-byte aligned", (unsigned long long)dt->va,
			    ARIEL_DEPTH_ALIGN);
	struct ariel_image_info in = { .va = dt->va, .width = dt->width, .height = dt->height,
				       .format = ARIEL_TEX_R32_FLOAT };
	if (ariel_desc_image(d, &in, err, errsz))
		return -1;
	/* [M-RSRC] WORD1 FORMAT [28:20]; WORD3 SW_MODE [24:20] (radv_desc_depth.txt: 0x93800204 vs
	 * the linear 0x92000204) */
	if (dt->format == ARIEL_DEPTH_D16_UNORM)
		d->dw[1] = (d->dw[1] & ~(0x1FFu << 20)) | GFX10_FORMAT_16_UNORM << 20;
	d->dw[3] |= (uint32_t)DB_SW_MODE_64KB_Z_X << 20;
	d->sw_mode = DB_SW_MODE_64KB_Z_X;
	d->pitch_bytes = 0;
	d->level_offset[0] = 0;
	d->level_pitch_bytes[0] = 0;
	d->size_bytes = dt->size_bytes;
	if (dt->htile == ARIEL_HTILE_TEXTURE) {
		/* [M-RSRC] WORD6 META_PIPE_ALIGNED [19], COMPRESSION_EN [21], META_DATA_ADDRESS_LO [31:24] =
		 * meta va >> 8; WORD7 = meta va >> 16 (ac_descriptors.c, GFX10-11 branch with
		 * tc_compat_htile_enabled: meta_va = the HTILE, pipe_aligned 1; RADV's descriptor in
		 * desc_ref/radv_desc_depth_htile.txt) */
		const uint64_t m = dt->htile_va & ARIEL_VA_MASK;
		d->dw[6] |= 1u << 19 | 1u << 21 | (uint32_t)((m >> 8) & 0xFFu) << 24;
		d->dw[7] = (uint32_t)(m >> 16);
	}
	return 0;
}

/* ------------------------------------------------------------------ sampler */

static uint32_t lod_fixed(float v)      /* [M-SAMP] util_unsigned_fixed(CLAMP(v, 0, 15), 8) */
{
	if (!(v > 0.0f))
		return 0;
	if (v > 15.0f)
		v = 15.0f;
	return (uint32_t)(v * 256.0f);
}

int ariel_desc_sampler(struct ariel_sampler_desc *d, const struct ariel_sampler_info *in, char *err, size_t errsz)
{
	memset(d, 0, sizeof *d);
	if (in->mag > 1 || in->min > 1 || in->mip > 1)
		return fail(err, errsz, "filter mag %u min %u mip %u (nearest 0 / linear 1)", in->mag, in->min, in->mip);
	const uint32_t a[3] = { in->u, in->v, in->w };
	for (unsigned i = 0; i < 3; i++)
		if (a[i] != ARIEL_ADDRESS_REPEAT && a[i] != ARIEL_ADDRESS_MIRROR && a[i] != ARIEL_ADDRESS_CLAMP_EDGE &&
		    a[i] != ARIEL_ADDRESS_CLAMP_BORDER)
			return fail(err, errsz, "address mode %u not supported", a[i]);
	uint32_t trunc = in->min == ARIEL_FILTER_NEAREST && in->mag == ARIEL_FILTER_NEAREST;
	/* [M-SAMP] WORD0 CLAMP_X/Y/Z [8:0], TRUNC_COORD [27] (no aniso, compare, cube-wrap disable);
	 * WORD1 MIN_LOD [11:0], MAX_LOD [23:12]; WORD2 LOD_BIAS 0, XY_MAG_FILTER [21:20],
	 * XY_MIN_FILTER [23:22], MIP_FILTER [27:26] (POINT 1, LINEAR 2), ANISO_OVERRIDE 0;
	 * WORD3 BORDER_COLOR_PTR 0, BORDER_COLOR_TYPE 0 = transparent black */
	d->dw[0] = in->u | in->v << 3 | in->w << 6 | trunc << 27;
	d->dw[1] = lod_fixed(in->min_lod) | lod_fixed(in->max_lod) << 12;
	d->dw[2] = in->mag << 20 | in->min << 22 | (in->mip + 1) << 26;
	d->dw[3] = 0;
	return 0;
}

/* ------------------------------------------------------------------ resource tables */

unsigned ariel_res_stride(unsigned kind)
{
	return kind == ARIEL_RES_BUFFER || kind == ARIEL_RES_SAMPLER ? 16u : kind == ARIEL_RES_IMAGE ? 64u : 0u;
}

unsigned ariel_res_align(unsigned kind)
{
	return kind == ARIEL_RES_BUFFER || kind == ARIEL_RES_SAMPLER ? 16u : kind == ARIEL_RES_IMAGE ? 32u : 0u;
}

int ariel_resources_check(const struct ariel_resources *r, char *err, size_t errsz)
{
	if (r->num > ARIEL_RES_MAX)
		return fail(err, errsz, "%u bindings (at most %u)", r->num, ARIEL_RES_MAX);
	if (!r->num) {
		if (r->address32_hi || r->table_bytes)
			return fail(err, errsz, "no bindings, but address32_hi 0x%x / table_bytes %u set", r->address32_hi,
				    r->table_bytes);
		return 0;
	}
	if (!r->address32_hi)
		return fail(err, errsz, "bindings without address32_hi");
	if (!r->table_bytes || r->table_bytes % 16 || r->table_bytes > ARIEL_RES_MAX_TABLE_BYTES)
		return fail(err, errsz, "table_bytes %u (multiple of 16, 16..%u)", r->table_bytes,
			    ARIEL_RES_MAX_TABLE_BYTES);
	for (unsigned i = 0; i < r->num; i++) {
		const struct ariel_res_binding *b = &r->b[i];
		unsigned stride = ariel_res_stride(b->kind);
		if (!stride)
			return fail(err, errsz, "binding %u: unknown kind %u", b->binding, b->kind);
		if (!b->count)
			return fail(err, errsz, "binding %u: count 0", b->binding);
		if (b->offset % ariel_res_align(b->kind))
			return fail(err, errsz, "binding %u: offset %u not %u-byte aligned", b->binding, b->offset,
				    ariel_res_align(b->kind));
		uint64_t end = (uint64_t)b->offset + (uint64_t)b->count * stride;
		if (end > r->table_bytes)
			return fail(err, errsz, "binding %u: [%u, %llu) outside the %u-byte table", b->binding, b->offset,
				    (unsigned long long)end, r->table_bytes);
		for (unsigned j = 0; j < i; j++) {
			const struct ariel_res_binding *o = &r->b[j];
			uint64_t oend = (uint64_t)o->offset + (uint64_t)o->count * ariel_res_stride(o->kind);
			if (o->binding == b->binding)
				return fail(err, errsz, "binding %u listed twice", b->binding);
			if (b->offset < oend && o->offset < end)
				return fail(err, errsz, "bindings %u and %u overlap", o->binding, b->binding);
		}
	}
	for (unsigned i = r->num; i < ARIEL_RES_MAX; i++)
		if (r->b[i].binding || r->b[i].kind || r->b[i].count || r->b[i].offset)
			return fail(err, errsz, "unused binding entry %u is not zero", i);
	return 0;
}

static uint8_t *slot(void *table, const struct ariel_resources *r, unsigned binding, unsigned element, unsigned kind)
{
	if (!table || !r)
		return NULL;
	for (unsigned i = 0; i < r->num && i < ARIEL_RES_MAX; i++)
		if (r->b[i].binding == binding) {
			if (r->b[i].kind != kind || element >= r->b[i].count)
				return NULL;
			return (uint8_t *)table + r->b[i].offset + element * ariel_res_stride(kind);
		}
	return NULL;
}

int ariel_table_put_buffer(void *table, const struct ariel_resources *r, unsigned binding, unsigned element,
			   const struct ariel_buffer_desc *d)
{
	uint8_t *p = slot(table, r, binding, element, ARIEL_RES_BUFFER);
	if (!p)
		return -1;
	memcpy(p, d->dw, 16);
	return 0;
}

int ariel_table_put_image(void *table, const struct ariel_resources *r, unsigned binding, unsigned element,
			  const struct ariel_image_desc *d)
{
	uint8_t *p = slot(table, r, binding, element, ARIEL_RES_IMAGE);
	if (!p)
		return -1;
	memcpy(p, d->dw, 32);
	memset(p + 32, 0, 32);          /* FMASK descriptor: none (one sample) */
	return 0;
}

int ariel_table_put_sampler(void *table, const struct ariel_resources *r, unsigned binding, unsigned element,
			    const struct ariel_sampler_desc *d)
{
	uint8_t *p = slot(table, r, binding, element, ARIEL_RES_SAMPLER);
	if (!p)
		return -1;
	memcpy(p, d->dw, 16);
	return 0;
}
