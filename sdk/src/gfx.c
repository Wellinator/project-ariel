// SPDX-License-Identifier: MIT
/* Project Ariel SDK - graphics shader stages. See ariel/gfx.h for the rules and sources. */
#include <stdarg.h>
#include <stdio.h>

#include "ariel/gfx.h"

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

unsigned ariel_vertex_format_bytes(unsigned f)
{
	/* Mesa gfx10-rsrc.json: GFX10_FORMAT_32_UINT 20, _SINT 21, _FLOAT 22; 32_32_* 62..64;
	 * 32_32_32_* 72..74; 32_32_32_32_* 75..77 */
	if (f >= 20 && f <= 22)
		return 4;
	if (f >= 62 && f <= 64)
		return 8;
	if (f >= 72 && f <= 74)
		return 12;
	if (f >= 75 && f <= 77)
		return 16;
	return 0;
}

int ariel_vertex_layout_check(const struct ariel_vertex_layout *l, char *err, size_t errsz)
{
	if (l->num_bindings > ARIEL_VS_MAX_BINDINGS || l->num_attribs > ARIEL_VS_MAX_ATTRIBS)
		return fail(err, errsz, "%u vertex bindings / %u attributes (at most %u / %u)", l->num_bindings,
			    l->num_attribs, ARIEL_VS_MAX_BINDINGS, ARIEL_VS_MAX_ATTRIBS);
	for (unsigned i = l->num_bindings; i < ARIEL_VS_MAX_BINDINGS; i++)
		if (l->stride[i])
			return fail(err, errsz, "unused vertex binding %u has stride %u", i, l->stride[i]);
	for (unsigned i = l->num_attribs; i < ARIEL_VS_MAX_ATTRIBS; i++)
		if (l->attrib[i])
			return fail(err, errsz, "unused vertex attribute entry %u is 0x%08x", i, l->attrib[i]);
	if (!l->num_attribs) {
		if (l->num_bindings || l->address32_hi)
			return fail(err, errsz, "vertex bindings or address32_hi without attributes");
		return 0;
	}
	if (!l->num_bindings || !l->address32_hi)
		return fail(err, errsz, "vertex attributes without bindings or address32_hi");
	uint32_t used = 0;
	int last = -1;
	for (unsigned i = 0; i < l->num_attribs; i++) {
		uint32_t a = l->attrib[i];
		unsigned b = ARIEL_VS_ATTRIB_BINDING(a), off = ARIEL_VS_ATTRIB_OFFSET(a), loc = ARIEL_VS_ATTRIB_LOCATION(a);
		unsigned bytes = ariel_vertex_format_bytes(ARIEL_VS_ATTRIB_FORMAT(a));
		if (!bytes)
			return fail(err, errsz, "vertex attribute %u: GFX10 format %u (32-bit-channel formats only)", loc,
				    ARIEL_VS_ATTRIB_FORMAT(a));
		if ((int)loc <= last)
			return fail(err, errsz, "vertex attribute locations must be unique and ascending (%u after %d)", loc,
				    last);
		if (b >= l->num_bindings)
			return fail(err, errsz, "vertex attribute %u: binding %u of %u", loc, b, l->num_bindings);
		if (off % 4 || (l->stride[b] && off + bytes > l->stride[b]))
			return fail(err, errsz, "vertex attribute %u: offset %u (dword-aligned, %u bytes inside the %u-byte "
				    "stride)", loc, off, bytes, l->stride[b]);
		last = (int)loc;
		used |= 1u << b;
	}
	for (unsigned b = 0; b < l->num_bindings; b++) {
		if (l->stride[b] % 4 || l->stride[b] > ARIEL_VS_MAX_STRIDE)
			return fail(err, errsz, "vertex binding %u: stride %u (a multiple of 4, at most %u)", b, l->stride[b],
				    ARIEL_VS_MAX_STRIDE);
		if (!(used & (1u << b)))
			return fail(err, errsz, "vertex binding %u has no attribute", b);
	}
	return 0;
}

/* The registers of an NGG passthrough vertex shader [M-NGG] [M-NGGSG]: what a blob may carry. The two
 * that depend on the device (GE_PC_ALLOC, RSRC4_GS) are not the blob's: its words must be 0 and
 * ariel_vs_init() fills them from the device (sdk/PROPOSAL-ngg-late-alloc.md 1A, 2A). */
static int ngg_check(const struct ariel_gfx_shader_desc *d, char *err, size_t errsz)
{
	const uint32_t *r = d->ngg;
	if (r[ARIEL_NGG_VGT_SHADER_STAGES_EN] != ARIEL_NGG_STAGES_EN)
		return fail(err, errsz, "VGT_SHADER_STAGES_EN 0x%08x: an NGG passthrough VS is 0x%08x (ES_EN REAL, "
			    "PRIMGEN_EN, PRIMGEN_PASSTHRU_EN, MAX_PRIMGRP_IN_WAVE 2)", r[ARIEL_NGG_VGT_SHADER_STAGES_EN],
			    ARIEL_NGG_STAGES_EN);
	uint32_t oc = r[ARIEL_NGG_VGT_GS_ONCHIP_CNTL];
	unsigned es = NGG_ONCHIP_ES_VERTS(oc), prims = NGG_ONCHIP_GS_PRIMS(oc), inst = NGG_ONCHIP_GS_INST_PRIMS(oc);
	if (es < ARIEL_NGG_MIN_ESVERTS || es > ARIEL_NGG_MAX_SUBGROUP || !prims || prims > es || es > 3 * prims ||
	    inst != prims)
		return fail(err, errsz, "VGT_GS_ONCHIP_CNTL 0x%08x: %u vertices / %u primitives / %u instanced primitives "
			    "per subgroup (vertices %u..%u, primitives <= vertices <= 3 * primitives, one GS instance)", oc,
			    es, prims, inst, ARIEL_NGG_MIN_ESVERTS, ARIEL_NGG_MAX_SUBGROUP);
	if (r[ARIEL_NGG_GE_MAX_OUTPUT_PER_SUBGROUP] != es)
		return fail(err, errsz, "GE_MAX_OUTPUT_PER_SUBGROUP %u: a VS outputs one vertex per input vertex (%u)",
			    r[ARIEL_NGG_GE_MAX_OUTPUT_PER_SUBGROUP], es);
	if (r[ARIEL_NGG_GE_NGG_SUBGRP_CNTL] != 1)
		return fail(err, errsz, "GE_NGG_SUBGRP_CNTL 0x%x: PRIM_AMP_FACTOR 1, THDS_PER_SUBGRP 0 (1)",
			    r[ARIEL_NGG_GE_NGG_SUBGRP_CNTL]);
	if (r[ARIEL_NGG_VGT_GS_INSTANCE_CNT] & ~(0x7Fu << 2))
		return fail(err, errsz, "VGT_GS_INSTANCE_CNT 0x%x: ENABLE, EN_MAX_VERT_OUT_PER_GS_INSTANCE or a reserved "
			    "bit set (only CNT [8:2])", r[ARIEL_NGG_VGT_GS_INSTANCE_CNT]);
	if (r[ARIEL_NGG_SPI_SHADER_IDX_FORMAT] != 1)
		return fail(err, errsz, "SPI_SHADER_IDX_FORMAT %u: IDX0 1COMP (1)", r[ARIEL_NGG_SPI_SHADER_IDX_FORMAT]);
	if (r[ARIEL_NGG_VGT_PRIMITIVEID_EN])
		return fail(err, errsz, "VGT_PRIMITIVEID_EN 0x%x: 0 (no primitive id)", r[ARIEL_NGG_VGT_PRIMITIVEID_EN]);
	uint32_t gc = r[ARIEL_NGG_GE_CNTL];
	unsigned want_vert = es != 256 ? es - 5 : 256;  /* [M-NGG] the GFX10 workaround */
	if (gc >> 18 || NGG_GE_CNTL_PRIM_GRP_SIZE(gc) != prims || NGG_GE_CNTL_VERT_GRP_SIZE(gc) != want_vert)
		return fail(err, errsz, "GE_CNTL 0x%08x: PRIM_GRP_SIZE %u / VERT_GRP_SIZE %u (expected %u / %u = "
			    "ES_VERTS_PER_SUBGRP - 5, the GFX10 workaround; no other bit)", gc, NGG_GE_CNTL_PRIM_GRP_SIZE(gc),
			    NGG_GE_CNTL_VERT_GRP_SIZE(gc), prims, want_vert);
	if (r[ARIEL_NGG_GE_PC_ALLOC] || r[ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS])
		return fail(err, errsz, "GE_PC_ALLOC 0x%x / SPI_SHADER_PGM_RSRC4_GS 0x%x: the device's registers, filled by "
			    "the loader; the blob's words must be 0 (rebuild the blob with tools/asb_pack.py)",
			    r[ARIEL_NGG_GE_PC_ALLOC], r[ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS]);
	if (d->es_vgpr_comp_cnt > 3)
		return fail(err, errsz, "ES_VGPR_COMP_CNT %u (0..3)", d->es_vgpr_comp_cnt);
	/* v0..v4 are the GS inputs, VertexID is v5, InstanceID v8 [M-NGGARG] */
	if (d->vgprs < 6 + d->es_vgpr_comp_cnt)
		return fail(err, errsz, "%u VGPRs, but an NGG VS has its VertexID in v5 and ES_VGPR_COMP_CNT %u loads "
			    "up to v%u", d->vgprs, d->es_vgpr_comp_cnt, 5 + d->es_vgpr_comp_cnt);
	return 0;
}

unsigned ariel_ps_input_vgprs(uint32_t a)
{
	/* [M-FSV], bit by bit: PERSP_SAMPLE/CENTER/CENTROID 2, PULL_MODEL 3, LINEAR_* 2,
	 * then LINE_STIPPLE_TEX, POS_X/Y/Z/W, FRONT_FACE, ANCILLARY, SAMPLE_COVERAGE, POS_FIXED_PT 1 */
	static const unsigned n[16] = { 2, 2, 2, 3, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
	unsigned c = 0;
	for (unsigned i = 0; i < 16; i++)
		if (a & (1u << i))
			c += n[i];
	return c;
}

int ariel_gfx_desc_check(const struct ariel_gfx_shader_desc *d, char *err, size_t errsz)
{
	bool vs = d->stage == ARIEL_GFX_STAGE_VS;
	if (!vs && d->stage != ARIEL_GFX_STAGE_PS)
		return fail(err, errsz, "stage %u is not VS (%u) or PS (%u)", d->stage, ARIEL_GFX_STAGE_VS,
			    ARIEL_GFX_STAGE_PS);
	if (!d->code || !d->code_bytes || d->code_bytes % 4)
		return fail(err, errsz, "no code, or code size not a multiple of 4");
	if (!d->vgprs || d->vgprs > 256 || d->user_sgprs > ARIEL_CS_MAX_USER_SGPRS)
		return fail(err, errsz, "vgprs %u (1..256) or user_sgprs %u (0..%u) out of range", d->vgprs,
			    d->user_sgprs, ARIEL_CS_MAX_USER_SGPRS);
	if (d->hw_stage > ARIEL_VS_HW_NGG || (d->hw_stage && !vs))
		return fail(err, errsz, "hardware stage %u (legacy VS %u or NGG %u, a vertex shader's field)",
			    d->hw_stage, ARIEL_VS_HW_LEGACY, ARIEL_VS_HW_NGG);
	bool ngg = d->hw_stage == ARIEL_VS_HW_NGG;
	uint32_t allowed = ngg ? ARIEL_NGG_MODE_ALLOWED : vs ? ARIEL_VS_MODE_ALLOWED : ARIEL_PS_MODE_ALLOWED;
	if (d->mode & ~allowed)
		return fail(err, errsz, "mode bits 0x%08x outside the %s list (0x%08x)", d->mode & ~allowed,
			    ngg ? "NGG VS" : vs ? "VS" : "PS", allowed);
	if (!d->abi.num_user && d->user_sgprs)
		return fail(err, errsz, "%u user SGPRs but no user-SGPR table (graphics stages need one)",
			    d->user_sgprs);
	char why[160];
	if (ariel_cs_abi_check(&d->abi, d->user_sgprs, why, sizeof why))
		return fail(err, errsz, "user-SGPR table: %s", why);
	bool has_vb = false, has_vo = false, has_ngg = false, has_si = false;
	for (unsigned i = 0; i < d->abi.num_user; i++) {
		unsigned k = d->abi.user[i].kind;
		has_vb |= k == ARIEL_CS_USER_VB_TABLE32;
		has_vo |= k == ARIEL_CS_USER_VERTEX_OFFSET;
		has_ngg |= k == ARIEL_CS_USER_NGG_LDS_LAYOUT;
		has_si |= k == ARIEL_CS_USER_START_INSTANCE;
		if (k != ARIEL_CS_USER_U32 && k != ARIEL_CS_USER_ADDR64 && k != ARIEL_CS_USER_TABLE32 &&
		    ((k != ARIEL_CS_USER_VB_TABLE32 && k != ARIEL_CS_USER_VERTEX_OFFSET &&
		      k != ARIEL_CS_USER_START_INSTANCE) || !vs) &&
		    (k != ARIEL_CS_USER_NGG_LDS_LAYOUT || !ngg))
			return fail(err, errsz, "user entry %u: kind %u (graphics stages take u32 / addr64 / table32; "
				    "a VS also vb_table32 / vertex_offset / start_instance; an NGG VS also ngg_lds_layout)",
				    i, k);
	}
	if (has_ngg != ngg)
		return fail(err, errsz, "an NGG vertex shader has exactly one NGG_LDS_LAYOUT user entry (hardware stage "
			    "%u, %s)", d->hw_stage, has_ngg ? "has one" : "has none");
	if (ariel_vertex_layout_check(&d->vi, why, sizeof why))
		return fail(err, errsz, "vertex input: %s", why);
	if (!vs && d->vi.num_attribs)
		return fail(err, errsz, "vertex input in a PS");
	if (has_vb != (d->vi.num_attribs > 0) || d->abi.vb_address32_hi != d->vi.address32_hi)
		return fail(err, errsz, "a VB_TABLE32 entry iff vertex attributes (%s, %u attributes), with the "
			    "layout's address32_hi", has_vb ? "has one" : "has none", d->vi.num_attribs);
	if (has_vb && !has_vo)
		return fail(err, errsz, "vertex attributes without a VERTEX_OFFSET entry (the fetch adds it to VertexID)");
	/* per-instance attributes (sdk/PROPOSAL-instancing.md 3A): the fetch index is start instance +
	 * InstanceID, so the START_INSTANCE SGPR and the InstanceID VGPR must both be there (RADV:
	 * needs_base_instance and needs_instance_id; VGPR_COMP_CNT / ES_VGPR_COMP_CNT 3 loads v3 / v8) */
	bool per_instance = false;
	for (unsigned i = 0; i < d->vi.num_attribs; i++)
		per_instance |= !!(d->vi.attrib[i] & ARIEL_VS_ATTRIB_INSTANCE);
	if (per_instance && !has_si)
		return fail(err, errsz, "a per-instance vertex attribute without a START_INSTANCE entry");
	if ((per_instance || has_si) && (ngg ? d->es_vgpr_comp_cnt : d->vgpr_comp_cnt) != 3)
		return fail(err, errsz, "a start instance or per-instance attribute with %s %u (3 loads InstanceID)",
			    ngg ? "ES_VGPR_COMP_CNT" : "VGPR_COMP_CNT", ngg ? d->es_vgpr_comp_cnt : d->vgpr_comp_cnt);
	if (vs) {
		if (d->spi_ps_input_ena || d->spi_ps_input_addr || d->col_format || d->num_interp || d->z_format ||
		    d->input_mask || d->flat_mask)
			return fail(err, errsz, "PS fields set in a VS");
		if (d->vgpr_comp_cnt > 3)
			return fail(err, errsz, "VGPR_COMP_CNT %u (0..3)", d->vgpr_comp_cnt);
		if (ngg) {
			if (ngg_check(d, err, errsz))
				return -1;
		} else {
			if (d->es_vgpr_comp_cnt)
				return fail(err, errsz, "NGG fields set in a legacy VS");
			for (unsigned i = 0; i < ARIEL_NGG_NUM_REGS; i++)
				if (d->ngg[i])
					return fail(err, errsz, "NGG fields set in a legacy VS");
			if (d->vgprs < d->vgpr_comp_cnt + 1)
				return fail(err, errsz, "%u VGPRs, but VGPR_COMP_CNT %u loads %u input VGPRs", d->vgprs,
					    d->vgpr_comp_cnt, d->vgpr_comp_cnt + 1);
		}
		if (!d->pos_exports || d->pos_exports > ARIEL_VS_MAX_POS_EXPORTS)
			return fail(err, errsz, "%u position exports (1..%u supported)", d->pos_exports,
				    ARIEL_VS_MAX_POS_EXPORTS);
		if (d->param_exports > ARIEL_VS_MAX_PARAM_EXPORTS)
			return fail(err, errsz, "%u parameter exports (at most %u supported yet)", d->param_exports,
				    ARIEL_VS_MAX_PARAM_EXPORTS);
		if ((unsigned)__builtin_popcount(d->param_mask) != d->param_exports)
			return fail(err, errsz, "param_mask 0x%08x has %u locations, param_exports is %u", d->param_mask,
				    (unsigned)__builtin_popcount(d->param_mask), d->param_exports);
		return 0;
	}
	if (d->vgpr_comp_cnt || d->pos_exports || d->param_exports || d->param_mask || d->es_vgpr_comp_cnt)
		return fail(err, errsz, "VS fields set in a PS");
	for (unsigned i = 0; i < ARIEL_NGG_NUM_REGS; i++)
		if (d->ngg[i])
			return fail(err, errsz, "VS fields set in a PS");
	if (d->spi_ps_input_ena & ~0xFFFFu || d->spi_ps_input_addr & ~0xFFFFu)
		return fail(err, errsz, "SPI_PS_INPUT_ENA/ADDR 0x%x/0x%x: bits above 15", d->spi_ps_input_ena,
			    d->spi_ps_input_addr);
	if (!(d->spi_ps_input_ena & (SPI_PS_INPUT_INTERP_MASK | SPI_PS_INPUT_LINE_STIPPLE_TEX)))
		return fail(err, errsz, "SPI_PS_INPUT_ENA 0x%x enables no PERSP / LINEAR / LINE_STIPPLE_TEX "
			    "input (the hardware needs one)", d->spi_ps_input_ena);
	if (d->spi_ps_input_addr != d->spi_ps_input_ena)
		return fail(err, errsz, "SPI_PS_INPUT_ADDR 0x%x != ENA 0x%x (as RADV, they must be equal)",
			    d->spi_ps_input_addr, d->spi_ps_input_ena);
	unsigned in = ariel_ps_input_vgprs(d->spi_ps_input_addr);
	if (d->vgprs < in)
		return fail(err, errsz, "%u VGPRs, but SPI_PS_INPUT_ADDR 0x%x loads %u input VGPRs", d->vgprs,
			    d->spi_ps_input_addr, in);
	if (!d->col_format)
		return fail(err, errsz, "SPI_SHADER_COL_FORMAT 0: the PS exports no color");
	for (unsigned i = 0; i < 8; i++)
		if (((d->col_format >> (4 * i)) & 0xF) > SPI_SHADER_EX_FORMAT_MAX)
			return fail(err, errsz, "SPI_SHADER_COL_FORMAT 0x%08x: MRT%u format %u > %u", d->col_format,
				    i, (d->col_format >> (4 * i)) & 0xF, SPI_SHADER_EX_FORMAT_MAX);
	if (d->num_interp > ARIEL_PS_MAX_INTERP)
		return fail(err, errsz, "%u interpolants (at most %u supported yet)", d->num_interp,
			    ARIEL_PS_MAX_INTERP);
	if ((unsigned)__builtin_popcount(d->input_mask) != d->num_interp)
		return fail(err, errsz, "input_mask 0x%08x has %u locations, NUM_INTERP is %u", d->input_mask,
			    (unsigned)__builtin_popcount(d->input_mask), d->num_interp);
	if (d->flat_mask & ~d->input_mask)
		return fail(err, errsz, "flat_mask 0x%08x is not inside input_mask 0x%08x", d->flat_mask, d->input_mask);
	/* [M-SPI] smooth inputs need the perspective center barycentrics (I, J); with none,
	 * LINE_STIPPLE_TEX (the least input VGPRs), as RADV */
	bool smooth = (d->input_mask & ~d->flat_mask) != 0;
	uint32_t want = smooth ? SPI_PS_INPUT_PERSP_CENTER : SPI_PS_INPUT_LINE_STIPPLE_TEX;
	if (d->spi_ps_input_ena != want)
		return fail(err, errsz, "SPI_PS_INPUT_ENA 0x%x, but %s inputs need 0x%x (smooth: PERSP_CENTER only; "
			    "none: LINE_STIPPLE_TEX)", d->spi_ps_input_ena, smooth ? "smooth" : "no smooth", want);
	if (d->z_format)
		return fail(err, errsz, "SPI_SHADER_Z_FORMAT %u: depth / stencil / mask export not supported yet",
			    d->z_format);
	return 0;
}

int ariel_gfx_rsrc(const struct ariel_gfx_shader_desc *d, uint32_t rsrc[2])
{
	if (ariel_gfx_desc_check(d, NULL, 0))
		return -1;
	/* [M-GCFG]: wave64 VGPR granule 4; SGPRS not written on GFX10; mode = the compiler's */
	rsrc[0] = RSRC1_VGPRS((d->vgprs - 1) / 4) | d->mode;
	rsrc[1] = GFX_RSRC2_USER_SGPR(d->user_sgprs);
	if (d->hw_stage == ARIEL_VS_HW_NGG) {
		/* [M-NGG] RSRC1_GS / RSRC2_GS: no LDS (LDS_SIZE 0), not a tessellation stage (OC_LDS_EN 0) */
		rsrc[0] |= GS_RSRC1_GS_VGPR_COMP_CNT(d->vgpr_comp_cnt);
		rsrc[1] |= GS_RSRC2_ES_VGPR_COMP_CNT(d->es_vgpr_comp_cnt);
	} else if (d->stage == ARIEL_GFX_STAGE_VS) {
		rsrc[0] |= VS_RSRC1_VGPR_COMP_CNT(d->vgpr_comp_cnt);
	}
	return 0;
}
