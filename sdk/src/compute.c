// SPDX-License-Identifier: MIT
/* Project Ariel SDK - compute dispatch. See ariel/compute.h for the model and sources. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ariel/compute.h"

#define ALIGN_UP(x, a) (((x) + ((uint64_t)(a) - 1)) & ~((uint64_t)(a) - 1))

static int abi_fail(char *err, size_t errsz, const char *fmt, ...)
{
	if (err && errsz) {
		va_list ap;
		va_start(ap, fmt);
		vsnprintf(err, errsz, fmt, ap);
		va_end(ap);
	}
	return -1;
}

unsigned ariel_cs_user_size(unsigned kind)
{
	switch (kind) {
	case ARIEL_CS_USER_PRIVATE_SEGMENT_BUFFER: return 4;
	case ARIEL_CS_USER_KERNARG_PTR:            return 2;
	case ARIEL_CS_USER_U32:                    return 1;
	case ARIEL_CS_USER_ADDR64:                 return 2;
	case ARIEL_CS_USER_TABLE32:                return 1;
	case ARIEL_CS_USER_VB_TABLE32:             return 1;
	case ARIEL_CS_USER_VERTEX_OFFSET:          return 1;
	case ARIEL_CS_USER_NGG_LDS_LAYOUT:         return 1;
	case ARIEL_CS_USER_START_INSTANCE:         return 1;
	default:                                   return 0;
	}
}

int ariel_cs_abi_check(const struct ariel_cs_abi *abi, unsigned user_sgprs, char *err, size_t errsz)
{
	char why[160];
	if (ariel_resources_check(&abi->res, why, sizeof why))
		return abi_fail(err, errsz, "resource table: %s", why);
	if (!abi->num_user)
		return abi->res.num || abi->vb_address32_hi ? abi_fail(err, errsz, "resource bindings or a vertex "
									"table but no user-SGPR table") : 0;
	if (abi->num_user > ARIEL_CS_MAX_USER_SGPRS)
		return abi_fail(err, errsz, "user-SGPR table has %u entries (max %u)", abi->num_user,
				ARIEL_CS_MAX_USER_SGPRS);
	if (abi->arg_bytes > ARIEL_CS_MAX_ARG_BYTES || abi->arg_bytes % 4)
		return abi_fail(err, errsz, "argument block of %u bytes (multiple of 4, max %u)",
				abi->arg_bytes, ARIEL_CS_MAX_ARG_BYTES);
	if (!abi->arg_align || abi->arg_align & (abi->arg_align - 1) || abi->arg_align > 256)
		return abi_fail(err, errsz, "argument alignment %u (power of two, max 256)", abi->arg_align);
	unsigned next = 0, kernarg = 0, psb = 0, table = 0, vb = 0, vo = 0, ngg = 0, si = 0;
	for (unsigned i = 0; i < abi->num_user; i++) {
		const struct ariel_cs_user *u = &abi->user[i];
		unsigned n = ariel_cs_user_size(u->kind);
		/* the start instance follows the base vertex directly (RADV's vertex group) */
		if (u->kind == ARIEL_CS_USER_START_INSTANCE && (!i || abi->user[i - 1].kind != ARIEL_CS_USER_VERTEX_OFFSET))
			return abi_fail(err, errsz, "user entry %u: START_INSTANCE not right after VERTEX_OFFSET", i);
		si += u->kind == ARIEL_CS_USER_START_INSTANCE;
		if (!n)
			return abi_fail(err, errsz, "user entry %u: unknown kind %u", i, u->kind);
		if (u->sgpr != next)
			return abi_fail(err, errsz, "user entry %u starts at s%u, expected s%u (gap or overlap)",
					i, u->sgpr, next);
		next += n;
		if (u->kind == ARIEL_CS_USER_U32 || u->kind == ARIEL_CS_USER_ADDR64) {
			if (u->arg_offset % 4 || (unsigned)u->arg_offset + n * 4 > abi->arg_bytes)
				return abi_fail(err, errsz, "user entry %u: argument [%u, +%u) not 4-aligned or "
						"outside the %u-byte block", i, u->arg_offset, n * 4, abi->arg_bytes);
		} else if (u->kind == ARIEL_CS_USER_TABLE32 || u->kind == ARIEL_CS_USER_VB_TABLE32) {
			/* the whole 64-bit address is in the block: the SDK checks its high half */
			if (u->arg_offset % 8 || (unsigned)u->arg_offset + 8 > abi->arg_bytes)
				return abi_fail(err, errsz, "user entry %u: table address [%u, +8) not 8-aligned or "
						"outside the %u-byte block", i, u->arg_offset, abi->arg_bytes);
			table += u->kind == ARIEL_CS_USER_TABLE32;
			vb += u->kind == ARIEL_CS_USER_VB_TABLE32;
		} else if (u->arg_offset) {
			return abi_fail(err, errsz, "user entry %u: arg_offset %u on a kind that takes none",
					i, u->arg_offset);
		}
		kernarg += u->kind == ARIEL_CS_USER_KERNARG_PTR;
		vo += u->kind == ARIEL_CS_USER_VERTEX_OFFSET;
		ngg += u->kind == ARIEL_CS_USER_NGG_LDS_LAYOUT;
		psb += u->kind == ARIEL_CS_USER_PRIVATE_SEGMENT_BUFFER;
	}
	if (kernarg > 1 || psb > 1 || table > 1 || vb > 1 || vo > 1 || ngg > 1 || si > 1)
		return abi_fail(err, errsz, "more than one KERNARG_PTR, PRIVATE_SEGMENT_BUFFER, TABLE32, VB_TABLE32, "
				"VERTEX_OFFSET, NGG_LDS_LAYOUT or START_INSTANCE entry");
	if (!vb != !abi->vb_address32_hi)
		return abi_fail(err, errsz, "%s", vb ? "VB_TABLE32 entry but no vertex table address32_hi"
						     : "vertex table address32_hi set but no VB_TABLE32 entry");
	if (!table != !abi->res.num)
		return abi_fail(err, errsz, "%s", table ? "TABLE32 entry but no resource bindings"
							: "resource bindings but no TABLE32 entry");
	if (kernarg && !abi->arg_bytes)
		return abi_fail(err, errsz, "KERNARG_PTR with an empty argument block");
	if (next != user_sgprs)
		return abi_fail(err, errsz, "user-SGPR table covers %u SGPRs, shader has %u", next, user_sgprs);
	return 0;
}

int ariel_cs_abi_user(const struct ariel_cs_abi *abi, const void *args, size_t arg_bytes,
		      uint64_t kernarg_va, uint32_t user[ARIEL_CS_MAX_USER_SGPRS])
{
	if (!abi->num_user || arg_bytes != abi->arg_bytes || (arg_bytes && !args))
		return -1;
	const uint8_t *a = args;
	unsigned n = 0;
	for (unsigned i = 0; i < abi->num_user; i++) {
		const struct ariel_cs_user *u = &abi->user[i];
		unsigned sz = ariel_cs_user_size(u->kind);
		if (!sz || u->sgpr != n || n + sz > ARIEL_CS_MAX_USER_SGPRS)
			return -1;      /* ariel_cs_abi_check() refuses these at load time */
		switch (u->kind) {
		case ARIEL_CS_USER_PRIVATE_SEGMENT_BUFFER:
			memset(user + n, 0, 16);        /* no scratch: never read (SCRATCH_EN 0) */
			break;
		case ARIEL_CS_USER_KERNARG_PTR:
			user[n] = (uint32_t)kernarg_va;
			user[n + 1] = (uint32_t)(kernarg_va >> 32);
			break;
		case ARIEL_CS_USER_TABLE32:
		case ARIEL_CS_USER_VB_TABLE32: {
			uint64_t va;
			memcpy(&va, a + u->arg_offset, 8);
			uint32_t hi = u->kind == ARIEL_CS_USER_TABLE32 ? abi->res.address32_hi : abi->vb_address32_hi;
			if ((uint32_t)(va >> 32) != hi || !hi)
				return -1;      /* outside the window the code assumes */
			user[n] = (uint32_t)va;
			break;
		}
		case ARIEL_CS_USER_VERTEX_OFFSET:
			user[n] = 0;            /* not from the block: ariel_cmd_set_vertex_offset() */
			break;
		case ARIEL_CS_USER_NGG_LDS_LAYOUT:
			user[n] = 0;            /* not from the block: ariel_cmd_set_vs() writes it 0 */
			break;
		case ARIEL_CS_USER_START_INSTANCE:
			user[n] = 0;            /* not from the block: ariel_cmd_set_start_instance() */
			break;
		default:                                /* USER_U32 / USER_ADDR64 */
			memcpy(user + n, a + u->arg_offset, sz * 4);
			break;
		}
		n += sz;
	}
	return (int)n;
}

int ariel_cs_rsrc(const struct ariel_cs_desc *d, uint32_t rsrc[3])
{
	if (!d->code || !d->code_bytes || d->code_bytes % 4 || !d->vgprs || d->vgprs > 256 ||
	    d->user_sgprs > ARIEL_CS_MAX_USER_SGPRS || d->tidig_comp_cnt > 2 ||
	    !d->block[0] || !d->block[1] || !d->block[2] || d->block[0] > 0xFFFF ||
	    d->block[1] > 0xFFFF || d->block[2] > 0xFFFF || d->lds_bytes > ARIEL_CS_MAX_LDS_BYTES)
		return -1;
	if (d->has_mode && (d->mode & ~ARIEL_RSRC1_MODE_ALLOWED))
		return -1;
	if (ariel_cs_abi_check(&d->abi, d->user_sgprs, NULL, 0))
		return -1;
	for (unsigned i = 0; i < d->abi.num_user; i++)  /* vertex shader entries */
		if (d->abi.user[i].kind == ARIEL_CS_USER_VB_TABLE32 || d->abi.user[i].kind == ARIEL_CS_USER_VERTEX_OFFSET ||
		    d->abi.user[i].kind == ARIEL_CS_USER_NGG_LDS_LAYOUT || d->abi.user[i].kind == ARIEL_CS_USER_START_INSTANCE)
			return -1;
	/* [M-RADV]: VGPR granule 4 (wave64) or 8 (wave32); SGPRS is unused on GFX10.
	 * Mode bits: the shader's own (the compiler chose them), else the default
	 * (DX10_CLAMP below GFX11.7, MEM_ORDERED on GFX10..11.7, as RADV). */
	rsrc[0] = RSRC1_VGPRS((d->vgprs - 1) / (d->wave32 ? 8 : 4)) |
		  (d->has_mode ? d->mode : ARIEL_RSRC1_MODE_DEFAULT);
	rsrc[1] = RSRC2_USER_SGPR(d->user_sgprs) | RSRC2_TIDIG_COMP_CNT(d->tidig_comp_cnt) |
		  (d->tgid_x ? RSRC2_TGID_X_EN : 0) | (d->tgid_y ? RSRC2_TGID_Y_EN : 0) |
		  (d->tgid_z ? RSRC2_TGID_Z_EN : 0) |
		  /* [M-LDS] ac_shader_encode_lds_size(): align to the granule, count granules */
		  RSRC2_LDS_SIZE((d->lds_bytes + ARIEL_CS_LDS_GRANULE - 1) / ARIEL_CS_LDS_GRANULE);
	rsrc[2] = 0;                    /* no shared VGPRs */
	return 0;
}

int ariel_cs_load(struct ariel_cs *cs, const struct ariel_device *dev, struct ariel_heap *heap,
		  const struct ariel_cs_desc *d)
{
	memset(cs, 0, sizeof *cs);
	uint32_t rsrc[3];
	if (ariel_cs_rsrc(d, rsrc)) {
		fprintf(stderr, "[error] cs_load: invalid shader description\n");
		return -1;
	}
	/* Code + prefetch padding, filled with s_code_end [M-BIN]. */
	uint64_t total = ALIGN_UP((uint64_t)d->code_bytes + ARIEL_CS_PREFETCH_PAD, 64);
	struct ariel_alloc mem;
	if (!ariel_heap_alloc(heap, total, 256, &mem)) {     /* PGM_LO holds VA >> 8 */
		fprintf(stderr, "[error] cs_load: heap '%s' full\n", heap->name);
		return -1;
	}
	uint32_t *dst = mem.cpu;
	memcpy(dst, d->code, d->code_bytes);
	for (uint64_t i = d->code_bytes / 4; i < total / 4; i++)
		dst[i] = ARIEL_S_CODE_END;
	/* The heap mapping is write-combined: drain the WC buffers before any submit. */
	__builtin_ia32_sfence();

	unsigned waves_per_tg = (d->block[0] * d->block[1] * d->block[2] + (d->wave32 ? 31 : 63)) /
				(d->wave32 ? 32 : 64);
	cs->va = mem.va;
	cs->code_bytes = d->code_bytes;
	cs->wave32 = d->wave32;
	cs->user_sgprs = d->user_sgprs;
	memcpy(cs->block, d->block, sizeof cs->block);
	cs->lds_bytes = d->lds_bytes;
	cs->rsrc1 = rsrc[0];
	cs->rsrc2 = rsrc[1];
	cs->rsrc3 = rsrc[2];
	cs->abi = d->abi;

	/* [M-LIM] */
	unsigned num_se = dev->info.num_shader_engines ? dev->info.num_shader_engines : 1;
	unsigned cu_per_se = dev->info.cu_active_number / num_se;
	unsigned tg_per_cu = waves_per_tg == 1 ? 2 : 1;
	cs->resource_limits = LIMITS_WAVES_PER_SH(0) | LIMITS_CU_GROUP_COUNT(tg_per_cu - 1) |
			      (waves_per_tg % 4 == 0 ? LIMITS_SIMD_DEST_CNTL : 0) |
			      ((cu_per_se % 4) && waves_per_tg == 1 ? LIMITS_FORCE_SIMD_DIST : 0);
	/* All CUs of every present SE, as RADV with spi_cu_en = ~0 [M-CB]. */
	cs->cu_mask = 0xFFFFFFFFu;
	cs->num_se = num_se;
	return 0;
}

bool ariel_cmd_set_sh_regs(struct ariel_cmdbuf *cb, uint32_t reg, const uint32_t *values, unsigned n)
{
	/* the whole run inside the SH range [K-NVD] and n inside the header's COUNT[29:16] */
	if (!n || n > 0x3FFFu || reg < ARIEL_SH_REG_BASE || reg % 4 || reg >= ARIEL_SH_REG_END ||
	    n > (ARIEL_SH_REG_END - reg) / 4)
		return false;
	uint32_t *p = ariel_cmd_reserve(cb, 2 + n);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_SET_SH_REG, n);              /* body = offset + n values [M-CB] */
	p[1] = (reg - ARIEL_SH_REG_BASE) >> 2;
	memcpy(p + 2, values, n * 4);
	return true;
}

bool ariel_cmd_cs_partial_flush(struct ariel_cmdbuf *cb)
{
	uint32_t *p = ariel_cmd_reserve(cb, 2);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_EVENT_WRITE, 0);
	p[1] = ARIEL_EVENT_CS_PARTIAL_FLUSH | (ARIEL_EVENT_INDEX_PARTIAL_FLUSH << 8);   /* [K-NVD] fields */
	return true;
}

bool ariel_cmd_dispatch(struct ariel_cmdbuf *cb, const struct ariel_cs *cs, const uint32_t *user,
			unsigned x, unsigned y, unsigned z)
{
	if (!x || !y || !z || (cs->user_sgprs && !user))
		return false;
	bool ok = true;
	/* START_X/Y/Z = 0, NUM_THREAD_X/Y/Z = full workgroup (NUM_THREAD_FULL[15:0]) */
	uint32_t grid[6] = { 0, 0, 0, cs->block[0], cs->block[1], cs->block[2] };
	ok &= ariel_cmd_set_sh_regs(cb, R_COMPUTE_START_X, grid, 6);
	/* PGM_HI is DATA[7:0] (gfx10.json COMPUTE_PGM_HI), masked as draw.c's SPI_SHADER_PGM_HI_*: a
	 * va32 heap's canonical high bits must not reach the reserved bits */
	uint32_t pgm[2] = { (uint32_t)(cs->va >> 8), (uint32_t)(cs->va >> 40) & 0xFFu };
	ok &= ariel_cmd_set_sh_regs(cb, R_COMPUTE_PGM_LO, pgm, 2);
	uint32_t rsrc[2] = { cs->rsrc1, cs->rsrc2 };
	ok &= ariel_cmd_set_sh_regs(cb, R_COMPUTE_PGM_RSRC1, rsrc, 2);
	/* RESOURCE_LIMITS, STATIC_THREAD_MGMT_SE0, SE1, TMPRING_SIZE (0: no scratch), SE2, SE3 */
	uint32_t lim[6] = {
		cs->resource_limits,
		cs->cu_mask,
		cs->num_se > 1 ? cs->cu_mask : 0,
		0,
		cs->num_se > 2 ? cs->cu_mask : 0,
		cs->num_se > 3 ? cs->cu_mask : 0,
	};
	ok &= ariel_cmd_set_sh_regs(cb, R_COMPUTE_RESOURCE_LIMITS, lim, 6);
	ok &= ariel_cmd_set_sh_regs(cb, R_COMPUTE_PGM_RSRC3, &cs->rsrc3, 1);
	if (cs->user_sgprs)
		ok &= ariel_cmd_set_sh_regs(cb, R_COMPUTE_USER_DATA_0, user, cs->user_sgprs);
	if (!ok)
		return false;

	uint32_t *p = ariel_cmd_reserve(cb, 5);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PM4_OP_DISPATCH_DIRECT, 3) | PM4_SHADER_TYPE_COMPUTE;    /* [M-RADV] */
	p[1] = x;
	p[2] = y;
	p[3] = z;
	p[4] = CS_INIT_COMPUTE_SHADER_EN | CS_INIT_ORDER_MODE | (cs->wave32 ? CS_INIT_CS_W32_EN : 0);
	return true;
}

bool ariel_frame_dispatch(struct ariel_frame *fr, const struct ariel_cs *cs, const void *args,
			  size_t arg_bytes, unsigned x, unsigned y, unsigned z)
{
	const struct ariel_cs_abi *abi = &cs->abi;
	if (!abi->num_user || arg_bytes != abi->arg_bytes || (arg_bytes && !args))
		return false;
	bool kernarg = false;
	for (unsigned i = 0; i < abi->num_user; i++)
		kernarg |= abi->user[i].kind == ARIEL_CS_USER_KERNARG_PTR;
	uint64_t kva = 0;
	if (kernarg) {
		/* The GPU reads this through the scalar cache; ariel_ring_begin()'s
		 * ACQUIRE_MEM invalidates it (GLK_INV), so a reused slot is never stale. */
		unsigned align = abi->arg_align > ARIEL_CS_KERNARG_MIN_ALIGN ? abi->arg_align
									      : ARIEL_CS_KERNARG_MIN_ALIGN;
		struct ariel_alloc ka;
		if (!ariel_frame_alloc(fr, arg_bytes, align, &ka))
			return false;
		memcpy(ka.cpu, args, arg_bytes);
		__builtin_ia32_sfence();        /* write-combined upload heap: drain before submit */
		kva = ka.va;
	}
	uint32_t user[ARIEL_CS_MAX_USER_SGPRS];
	int n = ariel_cs_abi_user(abi, args, arg_bytes, kva, user);
	if (n < 0 || (unsigned)n != cs->user_sgprs)
		return false;
	return ariel_cmd_dispatch(&fr->cb, cs, user, x, y, z);
}
