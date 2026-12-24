// SPDX-License-Identifier: MIT
/* Project Ariel SDK - shader blobs. See ariel/shader.h for the format. */
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "ariel/shader.h"

/* Every RSRC1 bit the loader either computes (VGPRS, SGPRS) or lets a v2 blob choose. */
#define RSRC1_KNOWN (RSRC1_VGPRS(0x3F) | RSRC1_SGPRS_MASK | ARIEL_RSRC1_MODE_ALLOWED)

uint32_t ariel_crc32(const void *data, size_t n)
{
	const uint8_t *p = data;
	uint32_t c = 0xFFFFFFFFu;
	for (size_t i = 0; i < n; i++) {
		c ^= p[i];
		for (int k = 0; k < 8; k++)
			c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
	}
	return ~c;
}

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

/* v4 / v5 / v6: the resource section into 'res'. Every v4 blob has bindings; a v5 / v6 VS ('v5') may
 * have none (then the section is all zero, which ariel_resources_check() requires). */
static int parse_res(const struct ariel_asb_header_v4 *h, bool v5, struct ariel_resources *res, char *err,
		     size_t errsz)
{
	memset(res, 0, sizeof *res);
	if (h->reserved2)
		return fail(err, errsz, "reserved resource word is 0x%x (must be 0)", h->reserved2);
	if ((!v5 && !h->num_res) || h->num_res > ARIEL_RES_MAX)
		return fail(err, errsz, "v%u blob with %u resource bindings (%u..%u)", h->version, h->num_res, v5 ? 0 : 1,
			    ARIEL_RES_MAX);
	res->address32_hi = h->address32_hi;
	res->table_bytes = h->table_bytes;
	res->num = h->num_res;
	for (unsigned i = 0; i < ARIEL_RES_MAX; i++) {
		res->b[i].binding = h->res[i].binding;
		res->b[i].kind = h->res[i].kind;
		res->b[i].count = h->res[i].count;
		res->b[i].offset = h->res[i].offset;
	}
	char why[160];
	if (ariel_resources_check(res, why, sizeof why))
		return fail(err, errsz, "resource table: %s", why);
	return 0;
}

/* v5: the vertex-input section into 'vi'. */
static int parse_vi(const struct ariel_asb_header_v5 *h, struct ariel_vertex_layout *vi, char *err, size_t errsz)
{
	memset(vi, 0, sizeof *vi);
	if (h->reserved3 || h->reserved4 || h->reserved5[0] || h->reserved5[1] || h->reserved5[2])
		return fail(err, errsz, "reserved words of the vertex section are not 0");
	if (h->num_bindings > ARIEL_VS_MAX_BINDINGS || h->num_attribs > ARIEL_VS_MAX_ATTRIBS)
		return fail(err, errsz, "vertex section: %u bindings / %u attributes (at most %u / %u)", h->num_bindings,
			    h->num_attribs, ARIEL_VS_MAX_BINDINGS, ARIEL_VS_MAX_ATTRIBS);
	vi->address32_hi = h->vi_address32_hi;
	vi->num_bindings = h->num_bindings;
	vi->num_attribs = h->num_attribs;
	memcpy(vi->stride, h->stride, sizeof vi->stride);
	memcpy(vi->attrib, h->attrib, sizeof vi->attrib);
	char why[160];
	if (ariel_vertex_layout_check(vi, why, sizeof why))
		return fail(err, errsz, "vertex input: %s", why);
	return 0;
}

/* v3 .. v6: a VS or PS. The common checks (magic, sizes, CRCs, code) are done by the caller;
 * 'res' is the v4 resource layout (zero for v3), 'vi' the v5 vertex layout (zero before v5),
 * 'h6' the v6 header of an NGG vertex shader (NULL before v6), 'name' the version's name field. */
static int parse_gfx(const struct ariel_asb_header_v3 *h, const char *name, const struct ariel_resources *res,
		     const struct ariel_vertex_layout *vi, const struct ariel_asb_header_v6 *h6, const uint32_t *code,
		     struct ariel_shader_blob *out, uint32_t header_crc, char *err, size_t errsz)
{
	bool vs = h->stage == ARIEL_ASB_STAGE_VS;
	bool ngg = h6 != NULL;
	if (ngg) {
		if (h6->reserved6 || h6->reserved7 || h6->reserved8)
			return fail(err, errsz, "reserved words of the NGG section are not 0");
		if (h6->hw_stage != ARIEL_VS_HW_NGG)
			return fail(err, errsz, "hardware stage %u in a v6 blob (NGG %u; the legacy VS is v3..v5)",
				    h6->hw_stage, ARIEL_VS_HW_NGG);
		if (h6->user_sgpr_base != ARIEL_NGG_USER_SGPR_BASE)
			return fail(err, errsz, "user SGPR base %u (the merged stage's user SGPRs start at s%u)",
				    h6->user_sgpr_base, ARIEL_NGG_USER_SGPR_BASE);
	}
	if (h->flags & ARIEL_ASB_FLAG_WAVE32)
		return fail(err, errsz, "wave32 graphics stages are not supported yet (wave64, as RADV)");
	if (h->flags)
		return fail(err, errsz, "unknown flags 0x%x", h->flags);
	if (h->block[0] || h->block[1] || h->block[2] || h->tgid_mask || h->tidig_comp_cnt || h->lds_bytes ||
	    h->rsrc3)
		return fail(err, errsz, "compute fields (workgroup, TGID, TIDIG, LDS, RSRC3) set in a %s blob",
			    vs ? "VS" : "PS");
	if (h->reserved)
		return fail(err, errsz, "reserved header word is 0x%x (must be 0)", h->reserved);
	if (memchr(name, 0, sizeof h->name) == NULL)
		return fail(err, errsz, "name is not NUL-terminated");
	if (h->num_user > ARIEL_ASB_MAX_USER)
		return fail(err, errsz, "user-SGPR table has %u entries (0..%u)", h->num_user, ARIEL_ASB_MAX_USER);
	for (unsigned i = h->num_user; i < ARIEL_ASB_MAX_USER; i++)
		if (h->user[i].kind || h->user[i].sgpr || h->user[i].arg_offset)
			return fail(err, errsz, "unused user entry %u is not zero", i);
	const uint32_t *r = h->stage_regs;
	for (unsigned i = vs ? 4 : 7; i < 8; i++)
		if (r[i])
			return fail(err, errsz, "stage word %u is 0x%x (must be 0 for a %s)", i, r[i], vs ? "VS" : "PS");

	struct ariel_gfx_shader_desc *d = &out->gfx;
	d->stage = h->stage;
	d->code = code;
	d->code_bytes = h->code_bytes;
	d->vgprs = h->vgprs;
	d->user_sgprs = h->user_sgprs;
	uint32_t allowed = ngg ? ARIEL_NGG_MODE_ALLOWED : vs ? ARIEL_VS_MODE_ALLOWED : ARIEL_PS_MODE_ALLOWED;
	uint32_t computed = RSRC1_VGPRS(0x3F) | RSRC1_SGPRS_MASK |
			    (ngg ? GS_RSRC1_GS_VGPR_COMP_CNT(3) : vs ? VS_RSRC1_VGPR_COMP_CNT(3) : 0);
	if (h->rsrc1 & ~(allowed | computed))
		return fail(err, errsz, "RSRC1 0x%08x has bits 0x%08x outside the resource fields and the "
			    "allowed %s mode bits", h->rsrc1, h->rsrc1 & ~(allowed | computed),
			    ngg ? "NGG VS" : vs ? "VS" : "PS");
	d->mode = h->rsrc1 & allowed;
	d->abi.num_user = h->num_user;
	d->abi.arg_bytes = h->arg_bytes;
	d->abi.arg_align = h->arg_align;
	for (unsigned i = 0; i < h->num_user; i++) {
		d->abi.user[i].kind = h->user[i].kind;
		d->abi.user[i].sgpr = h->user[i].sgpr;
		d->abi.user[i].arg_offset = h->user[i].arg_offset;
	}
	d->abi.res = *res;
	d->abi.vb_address32_hi = vi->address32_hi;
	d->vi = *vi;
	if (vs) {
		d->vgpr_comp_cnt = r[0];
		d->pos_exports = r[1];
		d->param_exports = r[2];
		d->param_mask = r[3];
		if (ngg) {
			d->hw_stage = ARIEL_VS_HW_NGG;
			d->es_vgpr_comp_cnt = h6->es_vgpr_comp_cnt;
			memcpy(d->ngg, h6->ngg, sizeof d->ngg);
		}
	} else {
		d->spi_ps_input_ena = r[0];
		d->spi_ps_input_addr = r[1];
		d->col_format = r[2];
		d->num_interp = r[3];
		d->z_format = r[4];
		d->input_mask = r[5];
		d->flat_mask = r[6];
	}
	if (ariel_gfx_desc_check(d, err, errsz))
		return -1;
	/* the step 5 entries exist only in v5, and a v5 blob has at least one of them */
	bool step5 = false;
	for (unsigned i = 0; i < h->num_user; i++)
		step5 |= h->user[i].kind == ARIEL_CS_USER_VB_TABLE32 || h->user[i].kind == ARIEL_CS_USER_VERTEX_OFFSET;
	if (!ngg && step5 != (h->version == ARIEL_ASB_VERSION_5))
		return fail(err, errsz, "%s", step5 ? "VB_TABLE32 / VERTEX_OFFSET user entries need a v5 or v6 blob"
						    : "v5 blob without a VB_TABLE32 or VERTEX_OFFSET user entry");
	uint32_t rsrc[2];
	if (ariel_gfx_rsrc(d, rsrc))
		return fail(err, errsz, "resource counts out of range");
	if (rsrc[0] != h->rsrc1 || rsrc[1] != h->rsrc2)
		return fail(err, errsz, "RSRC mismatch: header 0x%08x/0x%08x, loader computes 0x%08x/0x%08x",
			    h->rsrc1, h->rsrc2, rsrc[0], rsrc[1]);
	out->hdr = (const struct ariel_asb_header *)h;
	out->version = h->version;
	out->header_crc32 = header_crc;
	memcpy(out->name, name, sizeof out->name);
	return 0;
}

int ariel_shader_blob_parse(const void *blob, size_t size, struct ariel_shader_blob *out,
			    char *err, size_t errsz)
{
	memset(out, 0, sizeof *out);
	if (!blob || (uintptr_t)blob % 4)
		return fail(err, errsz, "blob pointer is NULL or not 4-byte aligned");
	if (size < sizeof(struct ariel_asb_header))
		return fail(err, errsz, "blob too small for a header (%zu bytes)", size);
	const struct ariel_asb_header *h = blob;
	const struct ariel_asb_header_v2 *h2 = blob;
	if (h->magic != ARIEL_ASB_MAGIC)
		return fail(err, errsz, "bad magic 0x%08x (not an .asb blob)", h->magic);
	if (h->version < ARIEL_ASB_VERSION_1 || h->version > ARIEL_ASB_VERSION_6)
		return fail(err, errsz, "unsupported version %u (loader knows 1..%u)", h->version,
			    ARIEL_ASB_VERSION);
	bool v2 = h->version == ARIEL_ASB_VERSION_2, v3 = h->version == ARIEL_ASB_VERSION_3;
	bool v6 = h->version == ARIEL_ASB_VERSION_6;
	bool v5 = h->version == ARIEL_ASB_VERSION_5 || v6;     /* v6 = v5 + the NGG section */
	bool v4 = h->version == ARIEL_ASB_VERSION_4 || v5;     /* v5 = v4 + the vertex section */
	const struct ariel_asb_header_v3 *h3 = blob;
	const struct ariel_asb_header_v4 *h4 = blob;
	const struct ariel_asb_header_v5 *h5 = blob;
	const struct ariel_asb_header_v6 *h6 = blob;
	size_t hbytes = v6 ? sizeof *h6 : v5 ? sizeof *h5 : v4 ? sizeof *h4 : v3 ? sizeof *h3 : v2 ? sizeof *h2 : sizeof *h;
	if (h->header_bytes != hbytes)
		return fail(err, errsz, "header_bytes %u, expected %zu for version %u", h->header_bytes,
			    hbytes, h->version);
	if (size < hbytes)
		return fail(err, errsz, "blob too small for a v%u header (%zu bytes)", h->version, size);
	uint32_t want_crc = v6 ? h6->header_crc32 : v5 ? h5->header_crc32 : v4 ? h4->header_crc32 :
			    v3 ? h3->header_crc32 : v2 ? h2->header_crc32 : h->header_crc32;
	uint32_t hcrc = ariel_crc32(h, hbytes - 4);
	if (hcrc != want_crc)
		return fail(err, errsz, "header CRC-32 0x%08x, header says 0x%08x (corrupted header)",
			    hcrc, want_crc);
	if (v3 && h->stage != ARIEL_ASB_STAGE_VS && h->stage != ARIEL_ASB_STAGE_PS)
		return fail(err, errsz, "stage %u in a v3 blob (VS %u or PS %u)", h->stage, ARIEL_ASB_STAGE_VS,
			    ARIEL_ASB_STAGE_PS);
	if (!v3 && !v4 && h->stage != ARIEL_ASB_STAGE_COMPUTE)
		return fail(err, errsz, "stage %u in a v%u blob (compute only; graphics stages are v3)",
			    h->stage, h->version);
	if (v5 && h->stage != ARIEL_ASB_STAGE_VS)
		return fail(err, errsz, "stage %u in a v%u blob (vertex shaders only, VS %u)", h->stage, h->version,
			    ARIEL_ASB_STAGE_VS);
	if (v4 && h->stage != ARIEL_ASB_STAGE_COMPUTE && h->stage != ARIEL_ASB_STAGE_VS &&
	    h->stage != ARIEL_ASB_STAGE_PS)
		return fail(err, errsz, "stage %u in a v4 blob (compute %u, VS %u or PS %u)", h->stage,
			    ARIEL_ASB_STAGE_COMPUTE, ARIEL_ASB_STAGE_VS, ARIEL_ASB_STAGE_PS);
	if (h->flags & ~ARIEL_ASB_FLAG_WAVE32)
		return fail(err, errsz, "unknown flags 0x%x", h->flags);
	if (h->code_offset % ARIEL_ASB_CODE_ALIGN || h->code_offset < h->header_bytes)
		return fail(err, errsz, "code_offset %u not %u-aligned or overlaps the header",
			    h->code_offset, ARIEL_ASB_CODE_ALIGN);
	if (!h->code_bytes || h->code_bytes % 4)
		return fail(err, errsz, "code_bytes %u is 0 or not a multiple of 4", h->code_bytes);
	if ((uint64_t)h->code_offset + h->code_bytes > size)
		return fail(err, errsz, "code [%u, +%u) runs past the end of the blob (%zu bytes)",
			    h->code_offset, h->code_bytes, size);
	const uint8_t *code = (const uint8_t *)blob + h->code_offset;
	uint32_t crc = ariel_crc32(code, h->code_bytes);
	if (crc != h->code_crc32)
		return fail(err, errsz, "code CRC-32 0x%08x, header says 0x%08x (corrupted code)", crc, h->code_crc32);
	if (h->scratch_bytes)
		return fail(err, errsz, "scratch (%u bytes) not supported yet", h->scratch_bytes);
	struct ariel_resources res;
	struct ariel_vertex_layout vi;
	memset(&res, 0, sizeof res);
	memset(&vi, 0, sizeof vi);
	if (v4 && parse_res(h4, v5, &res, err, errsz))
		return -1;
	if (v5 && parse_vi(h5, &vi, err, errsz))
		return -1;
	if (v3 || (v4 && h->stage != ARIEL_ASB_STAGE_COMPUTE))
		return parse_gfx(h3, v4 ? h4->name : h3->name, &res, &vi, v6 ? h6 : NULL, (const uint32_t *)code, out,
				 want_crc, err, errsz);
	/* compute: v4 is v2 plus the resource section (the stage words must be 0) */
	if (v4)
		for (unsigned i = 0; i < 8; i++)
			if (h4->stage_regs[i])
				return fail(err, errsz, "stage word %u is 0x%x (must be 0 for compute)", i,
					    h4->stage_regs[i]);
	bool tab = v2 || v4;
	/* LDS: v2 only (v1 defined the field as 0); the RSRC check below then requires
	 * RSRC2.LDS_SIZE to encode exactly this byte count. */
	if (h->lds_bytes && !tab)
		return fail(err, errsz, "LDS (%u bytes) in a v1 blob: not supported (v2 only)", h->lds_bytes);
	if (h->lds_bytes > ARIEL_CS_MAX_LDS_BYTES)
		return fail(err, errsz, "LDS %u bytes > %u per workgroup", h->lds_bytes, ARIEL_CS_MAX_LDS_BYTES);
	if (h->tgid_mask & ~7u)
		return fail(err, errsz, "bad tgid_mask 0x%x", h->tgid_mask);
	uint64_t threads = (uint64_t)h->block[0] * h->block[1] * h->block[2];
	if (!threads || threads > ARIEL_ASB_MAX_BLOCK)
		return fail(err, errsz, "workgroup %ux%ux%u: 1..%u threads allowed",
			    h->block[0], h->block[1], h->block[2], ARIEL_ASB_MAX_BLOCK);
	const char *name = v4 ? h4->name : v2 ? h2->name : h->name;
	if (memchr(name, 0, sizeof h->name) == NULL)
		return fail(err, errsz, "name is not NUL-terminated");

	struct ariel_cs_desc *d = &out->desc;
	d->code = (const uint32_t *)code;
	d->code_bytes = h->code_bytes;
	d->vgprs = h->vgprs;
	d->user_sgprs = h->user_sgprs;
	d->tgid_x = h->tgid_mask & ARIEL_ASB_TGID_X;
	d->tgid_y = h->tgid_mask & ARIEL_ASB_TGID_Y;
	d->tgid_z = h->tgid_mask & ARIEL_ASB_TGID_Z;
	d->tidig_comp_cnt = h->tidig_comp_cnt;
	memcpy(d->block, h->block, sizeof d->block);
	d->lds_bytes = h->lds_bytes;
	d->wave32 = h->flags & ARIEL_ASB_FLAG_WAVE32;

	if (tab) {
		/* Mode bits: the compiler's choice, but only from the explicit list. */
		uint32_t unknown = h->rsrc1 & ~RSRC1_KNOWN;
		if (unknown)
			return fail(err, errsz, "RSRC1 0x%08x has bits 0x%08x outside the resource fields "
				    "and the allowed mode bits", h->rsrc1, unknown);
		d->has_mode = true;
		d->mode = h->rsrc1 & ARIEL_RSRC1_MODE_ALLOWED;

		if (h2->reserved)
			return fail(err, errsz, "reserved header word is 0x%x (must be 0)", h2->reserved);
		if (!h2->num_user || h2->num_user > ARIEL_ASB_MAX_USER)
			return fail(err, errsz, "user-SGPR table has %u entries (1..%u)", h2->num_user,
				    ARIEL_ASB_MAX_USER);
		for (unsigned i = h2->num_user; i < ARIEL_ASB_MAX_USER; i++)
			if (h2->user[i].kind || h2->user[i].sgpr || h2->user[i].arg_offset)
				return fail(err, errsz, "unused user entry %u is not zero", i);
		d->abi.num_user = h2->num_user;
		d->abi.arg_bytes = h2->arg_bytes;
		d->abi.arg_align = h2->arg_align;
		for (unsigned i = 0; i < h2->num_user; i++) {
			d->abi.user[i].kind = h2->user[i].kind;
			d->abi.user[i].sgpr = h2->user[i].sgpr;
			d->abi.user[i].arg_offset = h2->user[i].arg_offset;
		}
		d->abi.res = res;
		char why[160];
		if (ariel_cs_abi_check(&d->abi, h->user_sgprs, why, sizeof why))
			return fail(err, errsz, "user-SGPR table: %s", why);
		for (unsigned i = 0; i < d->abi.num_user; i++)
			if (d->abi.user[i].kind == ARIEL_CS_USER_VB_TABLE32 ||
			    d->abi.user[i].kind == ARIEL_CS_USER_VERTEX_OFFSET ||
			    d->abi.user[i].kind == ARIEL_CS_USER_NGG_LDS_LAYOUT ||
			    d->abi.user[i].kind == ARIEL_CS_USER_START_INSTANCE)
				return fail(err, errsz, "user entry %u: kind %u is for vertex shaders", i, d->abi.user[i].kind);
	}

	/* Trust but verify: recompute the registers from the counts (compute.h). */
	uint32_t rsrc[3];
	if (ariel_cs_rsrc(d, rsrc))
		return fail(err, errsz, "resource counts out of range (vgprs %u, user_sgprs %u, tidig %u)",
			    h->vgprs, h->user_sgprs, h->tidig_comp_cnt);
	if (rsrc[0] != h->rsrc1 || rsrc[1] != h->rsrc2 || rsrc[2] != h->rsrc3)
		return fail(err, errsz, "RSRC mismatch: header 0x%08x/0x%08x/0x%08x, loader computes "
			    "0x%08x/0x%08x/0x%08x", h->rsrc1, h->rsrc2, h->rsrc3, rsrc[0], rsrc[1], rsrc[2]);
	out->hdr = h;
	out->version = h->version;
	out->header_crc32 = want_crc;
	memcpy(out->name, name, sizeof out->name);
	return 0;
}

int ariel_cs_load_blob(struct ariel_cs *cs, const struct ariel_device *dev, struct ariel_heap *heap,
		       const void *blob, size_t size, char *err, size_t errsz)
{
	struct ariel_shader_blob b;
	if (ariel_shader_blob_parse(blob, size, &b, err, errsz))
		return -1;
	if (b.hdr->stage != ARIEL_ASB_STAGE_COMPUTE)
		return fail(err, errsz, "'%s' is a graphics stage, not a compute shader", b.name);
	/* The kernel reports the GFX IP major.minor (10.0 on the BC-250), not the
	 * stepping, so only the major version is checked against the device. */
	if (b.hdr->gfx_major != dev->gfx_ip.hw_ip_version_major)
		return fail(err, errsz, "blob is for GFX %u.%u.%u, device is GFX %u.x", b.hdr->gfx_major,
			    b.hdr->gfx_minor, b.hdr->gfx_stepping, dev->gfx_ip.hw_ip_version_major);
	if (ariel_blob_check_device(&b, dev, err, errsz))
		return -1;
	if (ariel_cs_load(cs, dev, heap, &b.desc))
		return fail(err, errsz, "ariel_cs_load failed");
	return 0;
}

int ariel_blob_check_device(const struct ariel_shader_blob *b, const struct ariel_device *dev, char *err,
			    size_t errsz)
{
	const struct ariel_resources *r = b->hdr->stage == ARIEL_ASB_STAGE_COMPUTE ? &b->desc.abi.res : &b->gfx.abi.res;
	if (r->num && r->address32_hi != dev->address32_hi)
		return fail(err, errsz, "'%s' was compiled for resource tables at 0x%08x_xxxxxxxx, the device's "
			    "32-bit window is at 0x%08x_xxxxxxxx", b->name, r->address32_hi, dev->address32_hi);
	uint32_t vhi = b->hdr->stage == ARIEL_ASB_STAGE_COMPUTE ? 0 : b->gfx.vi.address32_hi;
	if (vhi && vhi != dev->address32_hi)
		return fail(err, errsz, "'%s' was compiled for a vertex buffer table at 0x%08x_xxxxxxxx, the device's "
			    "32-bit window is at 0x%08x_xxxxxxxx", b->name, vhi, dev->address32_hi);
	return 0;
}
