// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 3 step 1, part 2b: the triangle's command buffer against RADV's, CPU only.
 *
 *   draw_ib_test tri_vs.asb tri_fs.asb tri_z_vs.asb tri_uv_vs.asb tri_uv_fs.asb tri_tex_vs.asb tri_tex_fs.asb
 *                cube_vs.asb radv_ref/
 *
 * RADV recorded the same draw (tools/radv_draw_ref: legacy VS, gfx1013 drm-shim built from the
 * board's device info, 2560x1080 linear R8G8B8A8_UNORM target) and radv_ref/ keeps the preamble
 * and main IBs it submitted, as raw dwords. This test records the triangle with the SDK
 * (sdk/include/ariel/draw.h), at the same code and target addresses as RADV, and replays both
 * IBs on a register model:
 *   - CLEAR_STATE loads the kernel's clear state (kernel/clearstate_gfx10.h, the values
 *     gfx_v10_0_cp_gfx_start() loads, plus PA_SC_TILE_STEERING_OVERRIDE from the board's device
 *     info); context registers outside it, and every SH / UCONFIG register, start UNKNOWN: they
 *     hold whatever the previous user of the ring (the desktop) left;
 *   - SET_CONTEXT_REG / SET_SH_REG / SET_UCONFIG_REG(_INDEX) write; the state is taken at the
 *     first DRAW_INDEX_AUTO or DRAW_INDEX_2 (Phase 3 step 5: the cube, section 8);
 *   - the INDEX_TYPE packet (0x2A, the PS5's index size, what ariel_cmd_set_index_size() emits:
 *     sdk/PROPOSAL-index-type.md) is a write of VGT_INDEX_TYPE = its body dword, the equivalence
 *     the board showed (run 20261105-123435-phase3-idxtype); the body's bits outside INDEX_TYPE
 *     [1:0] (no field there on GFX10, gfx10.json) must be 0. RADV writes the register
 *     (SET_UCONFIG_REG_INDEX, index 2), so the value is compared register for register and the
 *     packet form is one documented difference, exactly one, in every indexed draw.
 * Then every register is compared. A difference passes only if it is in the documented list
 * (the ABI difference in user SGPRs; state of stages and of compute that the draw does not use;
 * the form of the index-size packet);
 * a register the draw depends on that is UNKNOWN in ours is a failure (stale state from the
 * previous user). Also: packet order (CLEAR_STATE before any context write, SQ_NON_EVENT before
 * GE_MULTI_PRIM_IB_RESET_EN, VGT_FLUSH before the draw), the draw packets, the register
 * addresses the SDK uses (named from gfx10.json), the linear pitch rule against RADV's row
 * pitch at two widths, and the argument checks.
 *
 * Controls (each must make the comparison fail, for that reason): one context packet dropped,
 * one value changed, CLEAR_STATE dropped, the default state dropped, PS arguments changed,
 * an SH register left to the previous user. The index-size packet: the other size, the packet
 * left out, a nonzero reserved bit (seen by its own check: the IB compared with itself).
 *
 * Target addresses (sdk/PROPOSAL-canonical-va.md, option A, scope yes): the color and depth
 * targets are at RADV's own addresses, canonical high ones (0xffff8001_xxxxxxxx on the drm-shim),
 * passed as RADV has them; the address registers must be RADV's (the comparisons above) and hold
 * the low 48 bits; a non-canonical address is refused, a low one encodes as before.
 *
 * The default state's SX_MRT0..7_BLEND_OPT (sdk/PROPOSAL-blend.md, option A): the SDK writes 0 where
 * RADV writes 0x06000600 for a target without blending and its RB+ word for one with it (the board
 * obeys the register; with RADV's "disabled" value a command buffer that only writes
 * CB_BLENDn_CONTROL, as PS5 ones do, would not blend). In every comparison: the eight registers
 * must be written 0 by the SDK (anything else is unexpected, RADV's own value included), and where
 * RADV's value differs that is one expected difference each, counted (8 per draw).
 * Section 10, blending: the NGG triangle with a blend control, the blend color and the target mask
 * built by the SDK's calls against RADV's blend references (radv_ref/blend_*).
 *
 * Exit codes: 0 ok, 1 setup (files), 3 a check failed.
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/draw.h"
#include "ariel/shader.h"
#include "kernel/clearstate_defs.h"
#include "kernel/clearstate_gfx10.h"

/* The board's device info (docker/mesa/gfx1013_device.inc, from amdgpu_dump_states on the BC-250,
 * run 20261104-185938-tools-mesa): the values the SDK reads and the drm-shim gave RADV. */
#define BOARD_SE                2
#define BOARD_SA_PER_SE         2
#define BOARD_CU                24
#define BOARD_RB                16
#define BOARD_TILE_STEERING     1187840u
#define R_PA_SC_TILE_STEERING_OVERRIDE 0x2835Cu

/* RADV's addresses in the reference (tri_ibs.txt): code at PGM_LO/HI, target at CB_COLOR0_BASE/_EXT.
 * The registers hold the low 48 bits; RADV's addresses on the drm-shim are canonical high ones
 * (bit 47 set: 0xffff8001_00200000 for the target). The target is given to the SDK in that form,
 * the only one it takes (heap.h ariel_va_canonical()); the shader code addresses are not checked
 * by the SDK (PGM_HI is masked to its field) and stay as the registers read. */
#define VA48(x)                 ((x) & 0xFFFFFFFFFFFFull)                       /* the bits the hardware gets */
#define VA_CANON(x)             ((uint64_t)((int64_t)((uint64_t)(x) << 16) >> 16)) /* sign-extended from bit 47 */
#define RADV_VS_VA              ((0x80ull << 40) | (0x10ull << 8))
#define RADV_PS_VA              ((0x80ull << 40) | (0x12ull << 8))
#define RADV_RT_VA              VA_CANON((0x80ull << 40) | (0x01002000ull << 8))
_Static_assert(RADV_RT_VA == 0xffff800100200000ull, "RADV's color target address");
#define RT_W                    2560u
#define RT_H                    1080u

static const struct {
	uint32_t addr;
	const char *name;
} k_names[] = {
#include "radv_ref/tri_regs.inc"
};

static unsigned g_fail;

static void check(bool ok, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	printf(ok ? "[ok]   " : "[FAIL] ");
	vprintf(fmt, ap);
	printf("\n");
	va_end(ap);
	g_fail += !ok;
}

static const char *reg_name(uint32_t addr)
{
	size_t lo = 0, hi = sizeof k_names / sizeof k_names[0];
	while (lo < hi) {
		size_t mid = (lo + hi) / 2;
		if (k_names[mid].addr < addr)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo < sizeof k_names / sizeof k_names[0] && k_names[lo].addr == addr ? k_names[lo].name : "?";
}

/* ------------------------------------------------------------------ register model */

enum { UNKNOWN = 0, CLEARED = 1, WRITTEN = 2 };
#define INDEX_TYPE_FIELD 0x3u   /* gfx10.json VGT_INDEX_TYPE: INDEX_TYPE [1:0], the only field on GFX10 */
#define N_SH    1024u   /* 0xB000 .. 0xC000 */
#define N_CTX   1024u   /* 0x28000 .. 0x29000 */
#define N_UC    16384u  /* 0x30000 .. 0x40000 */

struct model {
	uint32_t sh[N_SH], ctx[N_CTX], uc[N_UC];
	uint8_t sh_st[N_SH], ctx_st[N_CTX], uc_st[N_UC];
	unsigned packets;
	int clear_state_at;             /* packet index, -1 if none */
	int first_ctx_write_at;
	int last_sq_non_event_at, ge_reset_write_at, vgt_flush_at;
	unsigned prim_type_index;       /* index field of the VGT_PRIMITIVE_TYPE write */
	unsigned index_type_op;         /* the packet of the last VGT_INDEX_TYPE write (0: none): a SET_UCONFIG
					   opcode or PM4_OP_INDEX_TYPE */
	unsigned index_type_index;      /* its index field when it is SET_UCONFIG_REG_INDEX */
	uint32_t index_type_rsvd;       /* INDEX_TYPE packets: body bits outside INDEX_TYPE [1:0], or-ed */
	bool have_ni;
	uint32_t num_instances;
	bool drawn;
	unsigned draw_op;               /* DRAW_INDEX_AUTO or DRAW_INDEX_2 */
	uint32_t draw_count, draw_initiator;
	uint32_t max_size;              /* DRAW_INDEX_2 */
	uint64_t index_base;
	unsigned other[256];            /* other packets before the draw, by opcode */
	unsigned events[64];            /* event types seen before the draw, by type */
	/* HTILE (sdk/PROPOSAL-htile.md): what RADV keeps in memory and reads back. WRITE_DATA to memory
	 * (last value per dword); COND_EXEC on such a dword runs or skips its next EXEC_COUNT dwords;
	 * LOAD_CONTEXT_REG_INDEX loads context registers from such dwords. A read of a dword the IB
	 * never wrote is an error (the model cannot know it). */
	struct { uint64_t va; uint32_t v; } mem[32];
	unsigned nmem, cond_run, cond_skipped, loads;
	/* DMA_DATA immediate fills (contiguous chunks of one value merged), with the packet index */
	struct { uint64_t va, bytes; uint32_t v; int at; } fill[16];
	unsigned nfill;
	int meta_at[16], wait_at[16];   /* FLUSH_AND_INV_DB_META events, WAIT_REG_MEM packets */
	unsigned nmeta, nwait;
};

static bool mem_get(const struct model *m, uint64_t va, uint32_t *v)
{
	for (unsigned i = m->nmem; i-- > 0;)
		if (m->mem[i].va == va) {
			*v = m->mem[i].v;
			return true;
		}
	return false;
}

static void clear_state(struct model *m)
{
	/* [K-CS]: the context values of the clear-state buffer, plus the tile steering override */
	for (const struct cs_section_def *s = gfx10_cs_data; s->section; s++)
		for (const struct cs_extent_def *e = s->section; e->extent; e++)
			for (unsigned i = 0; i < e->reg_count; i++) {
				unsigned k = e->reg_index - 0xa000u + i;
				if (k < N_CTX) {
					m->ctx[k] = e->extent[i];
					m->ctx_st[k] = CLEARED;
				}
			}
	unsigned k = (R_PA_SC_TILE_STEERING_OVERRIDE - ARIEL_CONTEXT_REG_BASE) / 4;
	m->ctx[k] = BOARD_TILE_STEERING;
	m->ctx_st[k] = CLEARED;
}

static void model_init(struct model *m)
{
	memset(m, 0, sizeof *m);
	m->clear_state_at = m->first_ctx_write_at = -1;
	m->last_sq_non_event_at = m->ge_reset_write_at = m->vgt_flush_at = -1;
}

/* Replays an IB; stops after the first draw. 0 ok, -1 malformed. */
static int replay(struct model *m, const uint32_t *ib, unsigned n, char *err, size_t errsz)
{
	unsigned i = 0;
	while (i < n && !m->drawn) {
		uint32_t h = ib[i];
		if (h >> 30 != 3) {
			snprintf(err, errsz, "dword %u = 0x%08x is not a type-3 header", i, h);
			return -1;
		}
		unsigned cnt = (h >> 16) & 0x3FFFu, op = (h >> 8) & 0xFFu;
		unsigned body = cnt == 0x3FFFu ? 0 : cnt + 1;
		if (i + 1 + body > n) {
			snprintf(err, errsz, "packet at %u runs past the end", i);
			return -1;
		}
		const uint32_t *b = ib + i + 1;
		unsigned pk = m->packets++;
		switch (op) {
		case PM4_OP_CLEAR_STATE:
			clear_state(m);
			if (m->clear_state_at < 0)
				m->clear_state_at = (int)pk;
			break;
		case PM4_OP_SET_CONTEXT_REG:
		case PM4_OP_SET_SH_REG:
		case PM4_OP_SET_UCONFIG_REG:
		case PM4_OP_SET_UCONFIG_REG_INDEX: {
			if (body < 2) {
				snprintf(err, errsz, "SET packet at %u without values", i);
				return -1;
			}
			unsigned off = b[0] & 0xFFFFu;
			for (unsigned k = 0; k < body - 1; k++) {
				unsigned idx = off + k;
				uint32_t *v;
				uint8_t *st;
				if (op == PM4_OP_SET_CONTEXT_REG) {
					if (idx >= N_CTX)
						goto range;
					v = &m->ctx[idx];
					st = &m->ctx_st[idx];
					if (m->first_ctx_write_at < 0)
						m->first_ctx_write_at = (int)pk;
				} else if (op == PM4_OP_SET_SH_REG) {
					if (idx >= N_SH)
						goto range;
					v = &m->sh[idx];
					st = &m->sh_st[idx];
				} else {
					if (idx >= N_UC)
						goto range;
					v = &m->uc[idx];
					st = &m->uc_st[idx];
					uint32_t addr = ARIEL_UCONFIG_REG_BASE + idx * 4;
					if (addr == R_GE_MULTI_PRIM_IB_RESET_EN)
						m->ge_reset_write_at = (int)pk;
					if (addr == R_VGT_PRIMITIVE_TYPE)
						m->prim_type_index = op == PM4_OP_SET_UCONFIG_REG_INDEX ? b[0] >> 28 : 0;
					if (addr == R_VGT_INDEX_TYPE) {
						m->index_type_op = op;
						m->index_type_index = op == PM4_OP_SET_UCONFIG_REG_INDEX ? b[0] >> 28 : 0;
					}
				}
				*v = b[1 + k];
				*st = WRITTEN;
			}
			break;
range:
			snprintf(err, errsz, "SET packet at %u: register index 0x%x out of range", i, off);
			return -1;
		}
		case PM4_OP_WRITE_DATA:         /* control | addr lo | addr hi | data... (sid.h; DST_SEL [11:8]) */
			m->other[op]++;
			if (body >= 4 && ((b[0] >> 8) & 0xFu) == 5u) {
				const uint64_t va = b[1] | (uint64_t)b[2] << 32;
				for (unsigned k = 0; k + 3 < body && m->nmem < 32; k++) {
					m->mem[m->nmem].va = va + 4 * k;
					m->mem[m->nmem++].v = b[3 + k];
				}
			}
			break;
		case 0x22u: {                   /* COND_EXEC (GFX10): addr lo | addr hi | 0 | EXEC_COUNT [13:0] */
			uint32_t v;
			m->other[op]++;
			if (body != 4 || !mem_get(m, b[0] | (uint64_t)b[1] << 32, &v)) {
				snprintf(err, errsz, "COND_EXEC at %u on a dword the IB did not write", i);
				return -1;
			}
			/* radv_update_zrange_precision(): the packet "eventually skips the following
			 * SET_CONTEXT_REG": skipped when the dword is 0 (radv_update_tc_compat_zrange_metadata()
			 * writes UINT_MAX to run it) */
			if (!v) {
				m->cond_skipped++;
				i += 1 + body + (b[3] & 0x3FFFu);
				continue;
			}
			m->cond_run++;
			break;
		}
		case 0x9Fu: {                   /* LOAD_CONTEXT_REG_INDEX: addr lo (INDEX [1:0]) | addr hi | reg
						   offset [15:0] | NUM_DWORDS [13:0] (radv_cmd_buffer.c, the decode in
						   radv_ref/htile_tc_ibs.txt) */
			m->other[op]++;
			const uint64_t va = (b[0] & ~3u) | (uint64_t)b[1] << 32;
			const unsigned reg = b[2] & 0xFFFFu, nd = body == 4 ? b[3] & 0x3FFFu : 0;
			for (unsigned k = 0; k < nd; k++) {
				uint32_t v;
				if (reg + k >= N_CTX || !mem_get(m, va + 4 * k, &v)) {
					snprintf(err, errsz, "LOAD_CONTEXT_REG_INDEX at %u from a dword the IB did not write", i);
					return -1;
				}
				m->ctx[reg + k] = v;
				m->ctx_st[reg + k] = WRITTEN;
			}
			m->loads++;
			break;
		}
		case PM4_OP_DMA_DATA:           /* pm4.h layout: an immediate fill has SRC_SEL DATA */
			m->other[op]++;
			if (body == DMA_DATA_BODY_DW && ((b[0] >> 29) & 3u) == DMA_DATA_SRC_DATA) {
				const uint64_t va = b[3] | (uint64_t)b[4] << 32, n = b[5] & DMA_DATA_BYTE_COUNT_MASK;
				if (m->nfill && m->fill[m->nfill - 1].v == b[1] &&
				    m->fill[m->nfill - 1].va + m->fill[m->nfill - 1].bytes == va)
					m->fill[m->nfill - 1].bytes += n;
				else if (m->nfill < 16) {
					m->fill[m->nfill].va = va;
					m->fill[m->nfill].bytes = n;
					m->fill[m->nfill].v = b[1];
					m->fill[m->nfill++].at = (int)pk;
				}
			}
			break;
		case PM4_OP_WAIT_REG_MEM:
			m->other[op]++;
			if (m->nwait < 16)
				m->wait_at[m->nwait++] = (int)pk;
			break;
		case PM4_OP_EVENT_WRITE: {
			unsigned ev = body ? b[0] & 0x3Fu : 0;
			if (ev == ARIEL_EVENT_FLUSH_AND_INV_DB_META && m->nmeta < 16)
				m->meta_at[m->nmeta++] = (int)pk;
			m->events[ev]++;
			if (ev == ARIEL_EVENT_SQ_NON_EVENT)
				m->last_sq_non_event_at = (int)pk;
			if (ev == ARIEL_EVENT_VGT_FLUSH)
				m->vgt_flush_at = (int)pk;
			break;
		}
		case PM4_OP_INDEX_TYPE: {       /* the PS5's index size = a write of VGT_INDEX_TYPE (header comment) */
			if (body != 1) {
				snprintf(err, errsz, "INDEX_TYPE at %u with %u body dwords (1)", i, body);
				return -1;
			}
			unsigned idx = (R_VGT_INDEX_TYPE - ARIEL_UCONFIG_REG_BASE) / 4;
			m->uc[idx] = b[0];
			m->uc_st[idx] = WRITTEN;
			m->index_type_op = op;
			m->index_type_index = 0;
			m->index_type_rsvd |= b[0] & ~INDEX_TYPE_FIELD;
			break;
		}
		case PM4_OP_NUM_INSTANCES:
			m->have_ni = body == 1;
			m->num_instances = body ? b[0] : 0;
			break;
		case PM4_OP_DRAW_INDEX_AUTO:
			m->drawn = true;
			m->draw_op = op;
			m->draw_count = body > 0 ? b[0] : 0;
			m->draw_initiator = body > 1 ? b[1] : 0;
			break;
		case PM4_OP_DRAW_INDEX_2:       /* MAX_SIZE, INDEX_BASE_LO, _HI, INDEX_COUNT, DRAW_INITIATOR */
			if (body != 5) {
				snprintf(err, errsz, "DRAW_INDEX_2 at %u with %u body dwords (5)", i, body);
				return -1;
			}
			m->drawn = true;
			m->draw_op = op;
			m->max_size = b[0];
			m->index_base = b[1] | (uint64_t)b[2] << 32;
			m->draw_count = b[3];
			m->draw_initiator = b[4];
			break;
		case PM4_OP_CONTEXT_CONTROL:
			break;
		default:
			m->other[op]++;
			break;
		}
		i += 1 + body;
	}
	return 0;
}

/* ------------------------------------------------------------------ comparison */

#define SH_USER_DATA_VS_0       R_SPI_SHADER_USER_DATA_VS_0
#define SH_USER_DATA_PS_0       R_SPI_SHADER_USER_DATA_PS_0
#define R_RSRC2_VS              0xB12Cu
#define R_RSRC2_PS              0xB02Cu
#define RSRC2_USER_SGPR_MASK    (0x1Fu << 1)

#define R_RSRC2_GS              (R_SPI_SHADER_PGM_RSRC1_GS + 4)
/* The comparison mode: false = the legacy VS (sections 3 to 8), true = the NGG vertex stage
 * (section 9): the vertex shader's user data and RSRC2 are the GS registers, the ES program address
 * is ours to write, and our ABI is RADV's (no USER_SGPR difference). */
static bool g_ngg;

/* The two PS5 choices of the default NGG blob (sdk/PROPOSAL-ngg.md "Decision"), each with the exact
 * values: RADV's for 128 vertices / primitives per subgroup and WGP mode, ours by the same formulas
 * for 64 and CU mode (gfx10.json: VGT_GS_ONCHIP_CNTL ES_VERTS [10:0] GS_PRIMS [21:11] GS_INST_PRIMS
 * [31:22]; GE_CNTL PRIM_GRP_SIZE [8:0] VERT_GRP_SIZE [17:9] = vertices - 5 on GFX10). */
static const char *ngg_ps5_why(uint32_t addr, uint32_t radv, uint32_t ours)
{
	if (addr == R_SPI_SHADER_PGM_RSRC1_GS && radv == (ours | GS_RSRC1_WGP_MODE) && !(ours & GS_RSRC1_WGP_MODE))
		return "CU mode, as PS5 vertex shaders (RADV's rule: WGP mode for an NGG VS without LDS)";
	if (addr == R_VGT_GS_ONCHIP_CNTL && radv == (128u | 128u << 11 | 128u << 22) && ours == (64u | 64u << 11 | 64u << 22))
		return "64 vertices / primitives per subgroup, the PS5's (RADV 128)";
	if (addr == R_GE_MAX_OUTPUT_PER_SUBGROUP && radv == 128u && ours == 64u)
		return "64 vertices per subgroup, the PS5's (RADV 128)";
	if (addr == R_GE_CNTL && radv == (128u | 123u << 9) && ours == (64u | 59u << 9))
		return "PRIM_GRP_SIZE 64, VERT_GRP_SIZE 64 - 5 (RADV 128, 128 - 5)";
	return NULL;
}

/* Expected differences of one case only, each with both exact values (section 10: what RADV's
 * equation rewrite and its pipeline-wide view of a zero write mask change). */
static struct {
	uint32_t addr, radv, ours;
	const char *why;
} g_extra[8];
static unsigned g_nextra;

static const char *extra_why(uint32_t addr, uint32_t radv, uint32_t ours)
{
	for (unsigned i = 0; i < g_nextra; i++)
		if (g_extra[i].addr == addr && g_extra[i].radv == radv && g_extra[i].ours == ours)
			return g_extra[i].why;
	return NULL;
}

/* RADV links the pixel shader to the write mask and drops the color components the mask does not
 * write, so its PS reads that many arguments less than ours (compiled alone): the last
 * g_ps_dropped arguments of our PS have no counterpart. */
static unsigned g_ps_dropped;

static bool ends_with(const char *s, const char *suf)
{
	size_t a = strlen(s), b = strlen(suf);
	return a >= b && !strcmp(s + a - b, suf);
}

/* Registers RADV writes that the SDK deliberately leaves alone, with the reason. */
static const char *allowed_missing(const char *name)
{
	/* NGG: the ES program address is the vertex shader's, never left alone; the legacy VS is the
	 * stage not used, and RADV's preamble writes the high half of the code address of every stage
	 * (SPI_SHADER_PGM_HI_*: its shaders all live in one 32-bit window), the VS's included */
	if (g_ngg && ends_with(name, "_ES"))
		return NULL;
	if (g_ngg && !strcmp(name, "SPI_SHADER_PGM_HI_VS"))
		return "stage not used: the NGG vertex shader's code address is in the ES registers";
	if (strstr(name, "ESGS") || strstr(name, "LSHS") || ends_with(name, "_ES") || ends_with(name, "_HS") ||
	    ends_with(name, "_LS"))
		return g_ngg ? "stage not used: no geometry or tessellation stage (the ESGS ring is a GS's)"
			     : "stage not used: VGT_SHADER_STAGES_EN enables only the legacy VS";
	if (!strncmp(name, "COMPUTE_", 8) || !strcmp(name, "CP_COHER_START_DELAY") ||
	    !strncmp(name, "TA_CS_BC_BASE_ADDR", 18))
		return "compute state: ariel_cmd_dispatch() writes what a dispatch needs";
	return NULL;
}

struct result {
	unsigned same, same_written, expected, unexpected;
	unsigned index_form;            /* of the expected ones: the index-size packet form (0 or 1) */
	unsigned ps5;                   /* of the expected ones: the default NGG blob's two PS5 choices */
	unsigned sx;                    /* of the expected ones: SX_MRTn_BLEND_OPT 0 where RADV has another value */
	unsigned extra;                 /* of the expected ones: the case's own list (g_extra) */
	unsigned binner;                /* of the expected ones: PA_SC_BINNER_CNTL_0, the PS5's default against RADV's */
	char first[160];                /* first unexpected difference */
};

static void note(struct result *r, bool verbose, const char *what, uint32_t addr, uint32_t a, uint32_t b,
		 const char *why)
{
	if (why) {
		r->expected++;
		if (verbose)
			printf("       expected %-8s 0x%05x %-36s RADV 0x%08x ours 0x%08x: %s\n", what, addr,
			       reg_name(addr), a, b, why);
		return;
	}
	r->unexpected++;
	if (!r->first[0])
		snprintf(r->first, sizeof r->first, "%s 0x%05x %s (RADV 0x%08x, ours 0x%08x)", what, addr,
			 reg_name(addr), a, b);
	if (verbose)
		printf("[FAIL] %-8s 0x%05x %-36s RADV 0x%08x ours 0x%08x\n", what, addr, reg_name(addr), a, b);
}

static void cmp_space(struct result *r, bool verbose, uint32_t base, unsigned count, const uint32_t *av,
		      const uint8_t *as, const uint32_t *bv, const uint8_t *bs, const struct model *ra,
		      const struct model *ou)
{
	for (unsigned i = 0; i < count; i++) {
		uint32_t addr = base + 4 * i;
		const char *nm = reg_name(addr);
		/* user data: compared by argument position below */
		const uint32_t vs_user = g_ngg ? R_SPI_SHADER_USER_DATA_GS_0 : SH_USER_DATA_VS_0;
		if ((addr >= vs_user && addr < vs_user + 64) || (addr >= SH_USER_DATA_PS_0 && addr < SH_USER_DATA_PS_0 + 64))
			continue;
		if (!as[i] && !bs[i])
			continue;
		if (as[i] && !bs[i]) {
			note(r, verbose, "missing", addr, av[i], 0, allowed_missing(nm));
			continue;
		}
		if (!as[i] && bs[i]) {
			note(r, verbose, "extra", addr, 0, bv[i], NULL);
			continue;
		}
		if (av[i] == bv[i]) {
			r->same++;
			r->same_written += as[i] == WRITTEN || bs[i] == WRITTEN;
			continue;
		}
		const char *why = NULL;
		if ((addr == R_RSRC2_VS || addr == R_RSRC2_PS) &&
		    (av[i] & ~RSRC2_USER_SGPR_MASK) == (bv[i] & ~RSRC2_USER_SGPR_MASK))
			why = "USER_SGPR only: no ring offsets in our ABI (tools/shaderc README)";
		if (!why && g_ngg) {
			why = ngg_ps5_why(addr, av[i], bv[i]);
			r->ps5 += why != NULL;
		}
		if (!why && addr >= R_SX_MRT0_BLEND_OPT && addr < R_SX_MRT0_BLEND_OPT + 4 * ARIEL_BLEND_SLOTS &&
		    bs[i] == WRITTEN && bv[i] == 0) {
			why = "SX_MRTn_BLEND_OPT 0 (OPT_COMB_NONE), not RADV's RB+ word: the board obeys it, and a command "
			      "buffer that only writes CB_BLENDn_CONTROL must blend (sdk/PROPOSAL-blend.md)";
			r->sx++;
		}
		if (!why && addr == R_PA_SC_BINNER_CNTL_0 && bv[i] == 0x00000002u &&
		    (av[i] == 0x19FC01B0u || av[i] == 0x19FC0240u)) {
			why = "the binner off, the PS5's register default (DISABLE_BINNING_USE_NEW_SC; sdk/PROPOSAL-binner.md); "
			      "RADV keeps BINNING_ALLOWED on this chip";
			r->binner++;
		}
		if (!why) {
			why = extra_why(addr, av[i], bv[i]);
			r->extra += why != NULL;
		}
		note(r, verbose, "differs", addr, av[i], bv[i], why);
	}
	(void)ra;
	(void)ou;
}

/* User data: RADV's SGPRs before the arguments (ring offsets; before Phase 3 step 5 also the base
 * vertex) shift its arguments by the difference of the two RSRC2.USER_SGPR counts; the arguments
 * themselves must be equal (the VS's base vertex included: RADV's firstVertex, ours
 * ariel_cmd_set_vertex_offset()) and ours must write nothing past them. */
/* A user-data argument compared by meaning (the cube): ours = RADV's + delta, for a documented
 * reason. RADV's VS reads its UBO from the union descriptor set (texture, sampler, UBO at 80); ours
 * from its own table, the UBO at 0, so our table address points 80 bytes further. */
static struct {
	uint32_t reg0;
	unsigned k;
	uint32_t delta;
	const char *why;
} g_user_meaning;

static void cmp_user(struct result *r, bool verbose, const struct model *a, const struct model *b,
		     uint32_t reg0, uint32_t rsrc2)
{
	unsigned ia = (rsrc2 - ARIEL_SH_REG_BASE) / 4, i0 = (reg0 - ARIEL_SH_REG_BASE) / 4;
	unsigned na = (a->sh[ia] >> 1) & 0x1F, nb = (b->sh[ia] >> 1) & 0x1F;
	const unsigned dropped = reg0 == SH_USER_DATA_PS_0 ? g_ps_dropped : 0, nb_all = nb;
	if (!a->sh_st[ia] || !b->sh_st[ia] || dropped > nb || na < nb - dropped) {
		note(r, verbose, "user", rsrc2, na, nb, NULL);
		return;
	}
	nb -= dropped;
	unsigned shift = na - nb;
	for (unsigned k = 0; k < 16; k++) {
		unsigned ib = i0 + k;
		if (k >= nb && k < nb_all) {
			/* ours, written; RADV's linked PS does not read it */
			note(r, verbose, "argument", reg0 + 4 * k, 0, b->sh[ib],
			     b->sh_st[ib] ? "an argument RADV's PS does not read: its link dropped the color components the "
					    "write mask does not write" : NULL);
			continue;
		}
		if (k < nb) {
			unsigned iaa = i0 + shift + k;
			/* that argument must be RADV's + delta (RADV's value itself would point at another
			 * descriptor) */
			if (g_user_meaning.why && reg0 == g_user_meaning.reg0 && k == g_user_meaning.k)
				note(r, verbose, "argument", reg0 + 4 * k, a->sh[iaa], b->sh[ib],
				     a->sh_st[iaa] && b->sh_st[ib] && b->sh[ib] == a->sh[iaa] + g_user_meaning.delta
					     ? g_user_meaning.why : NULL);
			else if (!a->sh_st[iaa] || !b->sh_st[ib] || a->sh[iaa] != b->sh[ib])
				note(r, verbose, "argument", reg0 + 4 * k, a->sh[iaa], b->sh[ib], NULL);
			else
				r->same++, r->same_written++;
		} else if (b->sh_st[ib]) {
			note(r, verbose, "extra", reg0 + 4 * k, 0, b->sh[ib], NULL);
		}
	}
	if (verbose)
		printf("       user data %s: RADV's arguments start %u SGPRs later (%u vs %u user SGPRs)\n",
		       reg_name(reg0), shift, na, nb);
}

static void compare(struct result *r, bool verbose, const struct model *a, const struct model *b)
{
	memset(r, 0, sizeof *r);
	cmp_space(r, verbose, ARIEL_SH_REG_BASE, N_SH, a->sh, a->sh_st, b->sh, b->sh_st, a, b);
	cmp_space(r, verbose, ARIEL_CONTEXT_REG_BASE, N_CTX, a->ctx, a->ctx_st, b->ctx, b->ctx_st, a, b);
	cmp_space(r, verbose, ARIEL_UCONFIG_REG_BASE, N_UC, a->uc, a->uc_st, b->uc, b->uc_st, a, b);
	if (g_ngg)
		cmp_user(r, verbose, a, b, R_SPI_SHADER_USER_DATA_GS_0, R_RSRC2_GS);
	else
		cmp_user(r, verbose, a, b, SH_USER_DATA_VS_0, R_RSRC2_VS);
	cmp_user(r, verbose, a, b, SH_USER_DATA_PS_0, R_RSRC2_PS);
	/* draw packets */
	if (!b->drawn || a->draw_op != b->draw_op)
		note(r, verbose, "drawop", 0, a->draw_op, b->draw_op, NULL);
	else if (a->draw_count != b->draw_count || a->draw_initiator != b->draw_initiator)
		note(r, verbose, "draw", 0, a->draw_count, b->draw_count, NULL);
	else if (a->draw_op == PM4_OP_DRAW_INDEX_2 && a->max_size != b->max_size)
		note(r, verbose, "maxsize", 0, a->max_size, b->max_size, NULL);
	else if (a->draw_op == PM4_OP_DRAW_INDEX_2 && a->index_base != b->index_base)
		note(r, verbose, "indexva", 0, (uint32_t)a->index_base, (uint32_t)b->index_base, NULL);
	if (!b->have_ni || a->num_instances != b->num_instances)
		note(r, verbose, "instances", 0, a->num_instances, b->num_instances, NULL);
	if (a->prim_type_index != b->prim_type_index)
		note(r, verbose, "primidx", R_VGT_PRIMITIVE_TYPE, a->prim_type_index, b->prim_type_index, NULL);
	/* the index size: its value is compared above (VGT_INDEX_TYPE); here the packet that wrote it.
	 * The one documented difference: RADV's register write (SET_UCONFIG_REG_INDEX, index 2 [M-IDX])
	 * against the SDK's INDEX_TYPE packet. Any other pair of forms is unexpected. */
	if (a->index_type_op != b->index_type_op) {
		bool ps5 = a->index_type_op == PM4_OP_SET_UCONFIG_REG_INDEX && a->index_type_index == 2 &&
			   b->index_type_op == PM4_OP_INDEX_TYPE;
		note(r, verbose, "packet", R_VGT_INDEX_TYPE, a->index_type_op, b->index_type_op,
		     ps5 ? "the index size by the PS5's INDEX_TYPE packet (0x2A), RADV's by SET_UCONFIG_REG_INDEX (0x7A): "
			   "the same state on the board (sdk/PROPOSAL-index-type.md)" : NULL);
		r->index_form += ps5;
	} else if (a->index_type_index != b->index_type_index) {
		note(r, verbose, "idxindex", R_VGT_INDEX_TYPE, a->index_type_index, b->index_type_index, NULL);
	}
	if (b->index_type_rsvd)
		note(r, verbose, "reserved", R_VGT_INDEX_TYPE, 0, b->index_type_rsvd, NULL);
	/* SX_MRT0..7_BLEND_OPT: written 0 by the SDK, whatever RADV has (RADV's own "blending off" value
	 * is the state in which a CB_BLENDn_CONTROL alone does not blend) */
	for (unsigned k = 0; k < ARIEL_BLEND_SLOTS; k++) {
		const unsigned i = (R_SX_MRT0_BLEND_OPT - ARIEL_CONTEXT_REG_BASE) / 4 + k;
		if (b->ctx_st[i] != WRITTEN || b->ctx[i] != 0)
			note(r, verbose, "sx", R_SX_MRT0_BLEND_OPT + 4 * k, a->ctx[i], b->ctx[i], NULL);
	}
	/* order */
	if (b->clear_state_at < 0 || (b->first_ctx_write_at >= 0 && b->first_ctx_write_at < b->clear_state_at))
		note(r, verbose, "noclear", 0, 0, 0, NULL);
	if (b->vgt_flush_at < 0)
		note(r, verbose, "noflush", 0, ARIEL_EVENT_VGT_FLUSH, 0, NULL);
	if (b->ge_reset_write_at < 0 || b->last_sq_non_event_at != b->ge_reset_write_at - 1)
		note(r, verbose, "nosqne", 0, ARIEL_EVENT_SQ_NON_EVENT, 0, NULL);
}

/* ------------------------------------------------------------------ recording */

static uint32_t *read_words(const char *path, unsigned *n)
{
	FILE *f = fopen(path, "r");
	if (!f) {
		perror(path);
		return NULL;
	}
	unsigned cap = 1024, k = 0;
	uint32_t *w = malloc(cap * 4);
	unsigned v;
	while (w && fscanf(f, "%x", &v) == 1) {
		if (k == cap)
			w = realloc(w, (cap *= 2) * 4);
		if (w)
			w[k++] = v;
	}
	fclose(f);
	*n = k;
	return w;
}

static size_t read_file(const char *path, void *buf, size_t max)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		return 0;
	}
	size_t n = fread(buf, 1, max, f);
	fclose(f);
	return n;
}

static unsigned row_pitch(const char *path)
{
	FILE *f = fopen(path, "r");
	if (!f)
		return 0;
	char line[256];
	unsigned w, h, sz, p = 0;
	while (fgets(line, sizeof line, f))
		if (sscanf(line, "[img] %ux%u linear, %u bytes, row pitch %u", &w, &h, &sz, &p) == 4)
			break;
	fclose(f);
	return p;
}

/* The triangle as a game records it. Arguments = RADV's push constants (radv_draw_ref.c):
 * VS v0, v1, v2; the PS reads its color from the first 16 bytes of the same block. */
static const float k_pc[8] = { -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f, 0.0f, 0.0f };

enum ctl {
	CTL_NONE, CTL_NO_DEFAULT, CTL_PS_ARGS, CTL_NO_SET_VS, CTL_NO_VERTEX_OFFSET, CTL_VERTEX_OFFSET_1,
};

static int record(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g, const struct ariel_vs *vs,
		  const struct ariel_ps *ps, const struct ariel_color_target *rt, enum ctl ctl)
{
	bool ok = true;
	if (ctl != CTL_NO_DEFAULT)
		ok &= ariel_cmd_gfx_default_state(cb, g);
	ok &= ariel_cmd_set_color_target(cb, 0, rt);
	if (ctl != CTL_NO_SET_VS)
		ok &= ariel_cmd_set_vs(cb, vs);
	{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md); with no VS it is refused */
		struct ariel_prim_state pst;
		ok &= ariel_prim_state_init(&pst, vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(cb, &pst);
	}
	ok &= ariel_cmd_set_ps(cb, ps);
	ok &= ariel_cmd_set_viewport(cb, 0.0f, 0.0f, (float)rt->width, (float)rt->height, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(cb, 0, 0, rt->width, rt->height);
	ok &= ariel_cmd_set_vs_args(cb, vs, k_pc, 24);
	/* the base vertex: RADV's firstVertex (vkCmdDraw(3, 1, 0, 0)) */
	if (ctl != CTL_NO_VERTEX_OFFSET)
		ok &= ariel_cmd_set_vertex_offset(cb, vs, ctl == CTL_VERTEX_OFFSET_1 ? 1u : 0u);
	float color[4] = { k_pc[0], k_pc[1], k_pc[2], k_pc[3] };
	if (ctl == CTL_PS_ARGS)
		color[3] = 1.0f;
	ok &= ariel_cmd_set_ps_args(cb, ps, color, 16);
	ok &= ariel_cmd_draw_auto(cb, 3);
	return ok ? (int)cb->cdw : -1;
}

/* Phase 3 step 3: the same triangle with tri_z_vs (28-byte arguments: v0, v1, v2, z = RADV's
 * push constants, z = 0), a depth target and a depth test, as radv_draw_ref --depth records it. */
enum zctl { ZCTL_NONE, ZCTL_NO_DEPTH_CONTROL, ZCTL_NO_DEPTH_TARGET };

static int record_depth(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g, const struct ariel_vs *vs,
			const struct ariel_ps *ps, const struct ariel_color_target *rt,
			const struct ariel_depth_target *dt, const struct ariel_depth_control *dc, enum zctl ctl)
{
	bool ok = ariel_cmd_gfx_default_state(cb, g);
	ok &= ariel_cmd_set_color_target(cb, 0, rt);
	if (ctl != ZCTL_NO_DEPTH_TARGET)
		ok &= ariel_cmd_set_depth_target(cb, dt);
	if (ctl != ZCTL_NO_DEPTH_CONTROL)
		ok &= ariel_cmd_set_depth_control(cb, dc);
	ok &= ariel_cmd_set_vs(cb, vs);
	{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
		struct ariel_prim_state pst;
		ok &= ariel_prim_state_init(&pst, vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(cb, &pst);
	}
	ok &= ariel_cmd_set_ps(cb, ps);
	ok &= ariel_cmd_set_viewport(cb, 0.0f, 0.0f, (float)rt->width, (float)rt->height, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(cb, 0, 0, rt->width, rt->height);
	ok &= ariel_cmd_set_vs_args(cb, vs, k_pc, 28);
	ok &= ariel_cmd_set_vertex_offset(cb, vs, 0);
	ok &= ariel_cmd_set_ps_args(cb, ps, k_pc, 16);
	ok &= ariel_cmd_draw_auto(cb, 3);
	return ok ? (int)cb->cdw : -1;
}

/* Phase 3 step 4: a VS with varyings, a PS reading them (and, for tri_tex, a texture through its
 * table), the (VS, PS) input table, as radv_draw_ref records tri_uv / tri_tex. 'psa' = the PS's
 * argument block (n bytes). */
enum ioctl { IOCTL_NONE, IOCTL_NO_INPUTS };

static int record_io(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g, const struct ariel_vs *vs,
		     const struct ariel_ps *ps, const struct ariel_ps_inputs *in, const struct ariel_color_target *rt,
		     const void *psa, size_t n, enum ioctl ctl)
{
	bool ok = ariel_cmd_gfx_default_state(cb, g);
	ok &= ariel_cmd_set_color_target(cb, 0, rt);
	ok &= ariel_cmd_set_vs(cb, vs);
	{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
		struct ariel_prim_state pst;
		ok &= ariel_prim_state_init(&pst, vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(cb, &pst);
	}
	ok &= ariel_cmd_set_ps(cb, ps);
	if (ctl != IOCTL_NO_INPUTS)
		ok &= ariel_cmd_set_ps_inputs(cb, in);
	ok &= ariel_cmd_set_viewport(cb, 0.0f, 0.0f, (float)rt->width, (float)rt->height, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(cb, 0, 0, rt->width, rt->height);
	ok &= ariel_cmd_set_vs_args(cb, vs, k_pc, 24);
	ok &= ariel_cmd_set_vertex_offset(cb, vs, 0);
	ok &= ariel_cmd_set_ps_args(cb, ps, psa, n);
	ok &= ariel_cmd_draw_auto(cb, 3);
	return ok ? (int)cb->cdw : -1;
}

static bool load_ref(struct model *m, const char *dir, const char *name)
{
	char path[512], e[160];
	unsigned np = 0, nm = 0;
	snprintf(path, sizeof path, "%s/%s_preamble.hex", dir, name);
	uint32_t *p = read_words(path, &np);
	snprintf(path, sizeof path, "%s/%s_main.hex", dir, name);
	uint32_t *q = read_words(path, &nm);
	bool ok = p && q && np && nm;
	model_init(m);
	if (ok && (replay(m, p, np, e, sizeof e) || replay(m, q, nm, e, sizeof e))) {
		printf("[FAIL] RADV %s IBs: %s\n", name, e);
		ok = false;
	}
	free(p);
	free(q);
	return ok && m->drawn;
}

/* Removes the packet that writes 'reg' (first one); returns the new length or -1. */
static int drop_packet(uint32_t *ib, unsigned n, uint32_t reg, uint32_t op_base, unsigned op)
{
	for (unsigned i = 0; i < n;) {
		uint32_t h = ib[i];
		unsigned cnt = (h >> 16) & 0x3FFFu, o = (h >> 8) & 0xFFu, body = cnt == 0x3FFFu ? 0 : cnt + 1;
		if (o == op && body >= 2) {
			uint32_t first = op_base + (ib[i + 1] & 0xFFFFu) * 4;
			if (reg >= first && reg < first + 4 * (body - 1)) {
				memmove(ib + i, ib + i + 1 + body, (n - i - 1 - body) * 4);
				return (int)(n - 1 - body);
			}
		}
		i += 1 + body;
	}
	return -1;
}

/* The header index of the first packet with opcode 'op' (-1: none); *count = how many there are. */
static int find_packet(const uint32_t *ib, unsigned n, unsigned op, unsigned *count)
{
	int at = -1;
	*count = 0;
	for (unsigned i = 0; i < n;) {
		uint32_t h = ib[i];
		unsigned cnt = (h >> 16) & 0x3FFFu, o = (h >> 8) & 0xFFu, body = cnt == 0x3FFFu ? 0 : cnt + 1;
		if (o == op) {
			if (at < 0)
				at = (int)i;
			(*count)++;
		}
		i += 1 + body;
	}
	return at;
}

/* Changes the value of the LAST write of 'reg' by xor (the one the draw sees when the default
 * state wrote it first). */
static bool poke_last(uint32_t *ib, unsigned n, uint32_t reg, uint32_t op_base, unsigned op, uint32_t x)
{
	uint32_t *at = NULL;
	for (unsigned i = 0; i < n;) {
		uint32_t h = ib[i];
		unsigned cnt = (h >> 16) & 0x3FFFu, o = (h >> 8) & 0xFFu, body = cnt == 0x3FFFu ? 0 : cnt + 1;
		if (o == op && body >= 2) {
			uint32_t first = op_base + (ib[i + 1] & 0xFFFFu) * 4;
			if (reg >= first && reg < first + 4 * (body - 1))
				at = &ib[i + 2 + (reg - first) / 4];
		}
		i += 1 + body;
	}
	if (at)
		*at ^= x;
	return at != NULL;
}

/* Changes the value written to 'reg' (first write) by xor. */
static bool poke(uint32_t *ib, unsigned n, uint32_t reg, uint32_t op_base, unsigned op, uint32_t x)
{
	for (unsigned i = 0; i < n;) {
		uint32_t h = ib[i];
		unsigned cnt = (h >> 16) & 0x3FFFu, o = (h >> 8) & 0xFFu, body = cnt == 0x3FFFu ? 0 : cnt + 1;
		if (o == op && body >= 2) {
			uint32_t first = op_base + (ib[i + 1] & 0xFFFFu) * 4;
			if (reg >= first && reg < first + 4 * (body - 1)) {
				ib[i + 2 + (reg - first) / 4] ^= x;
				return true;
			}
		}
		i += 1 + body;
	}
	return false;
}

static bool run(struct model *m, const uint32_t *ib, unsigned n)
{
	char err[160];
	model_init(m);
	if (replay(m, ib, n, err, sizeof err)) {
		printf("[FAIL] replay: %s\n", err);
		return false;
	}
	return true;
}

static struct model g_radv, g_ours, g_ctl, g_radv_bgra, g_radv_z;

/* ------------------------------------------------------------------ 8. the cube */

/* RADV's addresses in radv_ref/cube_ibs.txt: the vertex buffer table (SPI_SHADER_USER_DATA_VS_2),
 * descriptor set 0 (VS_4 and PS_2), the index buffer (DRAW_INDEX_2), all in the va32 window except
 * the index buffer; the depth image as tri_depth (DB_Z_READ_BASE 0x0100e000). */
#define CUBE_VB_TABLE   0xffff800000042008ull
#define CUBE_SET0       0xffff800000041000ull
#define CUBE_UBO_OFF    80u             /* binding 2 in RADV's union set (texture 0..63, sampler 64..79) */
#define CUBE_INDEX_VA   0xffff800100020000ull
#define CUBE_DS_VA      VA_CANON((0x80ull << 40) | (0x0100e000ull << 8))        /* 0xffff8001_00e00000 */

struct cube_rec {
	unsigned cull, front, index_bits, vertex_offset;
	bool no_vertex_offset, draw_auto, no_index_size, auto_then_index;
	uint64_t vs_table;              /* the VS's resource table address */
	/* instancing (section 12, sdk/PROPOSAL-instancing.md): instances != 0 records
	 * ariel_cmd_set_num_instances(instances); set_first records ariel_cmd_set_start_instance() */
	unsigned instances, first_instance;
	bool set_first;
};

static int record_cube(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g, const struct ariel_vs *vs,
		       const struct ariel_ps *ps, const struct ariel_ps_inputs *in, const struct ariel_color_target *rt,
		       const struct ariel_depth_target *dt, const struct cube_rec *c)
{
	struct ariel_depth_control dc;
	ariel_depth_control_init(&dc, true, true, ARIEL_COMPARE_LESS);
	struct ariel_primitive_setup prim;
	ariel_primitive_setup_init(&prim, c->cull, c->front);
	/* the VS's argument block: vertex buffer table (u64), then its resource table (u64) */
	uint64_t vsa[2] = { CUBE_VB_TABLE, c->vs_table };
	uint64_t psa = CUBE_SET0;
	bool ok = ariel_cmd_gfx_default_state(cb, g);
	ok &= ariel_cmd_set_color_target(cb, 0, rt);
	ok &= ariel_cmd_set_depth_target(cb, dt);
	ok &= ariel_cmd_set_depth_control(cb, &dc);
	ok &= ariel_cmd_set_primitive_setup(cb, &prim);
	ok &= ariel_cmd_set_vs(cb, vs);
	{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
		struct ariel_prim_state pst;
		ok &= ariel_prim_state_init(&pst, vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(cb, &pst);
	}
	ok &= ariel_cmd_set_ps(cb, ps);
	ok &= ariel_cmd_set_ps_inputs(cb, in);
	ok &= ariel_cmd_set_viewport(cb, 0.0f, 0.0f, (float)rt->width, (float)rt->height, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(cb, 0, 0, rt->width, rt->height);
	ok &= ariel_cmd_set_vs_args(cb, vs, vsa, sizeof vsa);
	if (!c->no_vertex_offset)
		ok &= ariel_cmd_set_vertex_offset(cb, vs, c->vertex_offset);
	if (c->set_first)
		ok &= ariel_cmd_set_start_instance(cb, vs, c->first_instance);
	if (c->instances)
		ok &= ariel_cmd_set_num_instances(cb, c->instances);
	ok &= ariel_cmd_set_ps_args(cb, ps, &psa, sizeof psa);
	if (c->draw_auto) {
		ok &= ariel_cmd_draw_auto(cb, 36);
		return ok ? (int)cb->cdw : -1;
	}
	if (!c->no_index_size)
		ok &= ariel_cmd_set_index_size(cb, c->index_bits);
	if (c->auto_then_index)
		ok &= ariel_cmd_draw_auto(cb, 36);
	if (!ok)
		return -1;
	if (!ariel_cmd_draw_index(cb, 36, CUBE_INDEX_VA))
		return -2;              /* refused by draw_index */
	return (int)cb->cdw;
}

static uint32_t g_cube_ib[16384], g_cube_ctl[16384];

static int cube_ib(uint32_t *buf, const struct ariel_gfx_device *g, const struct ariel_vs *vs, const struct ariel_ps *ps,
		   const struct ariel_ps_inputs *in, const struct ariel_color_target *rt, const struct ariel_depth_target *dt,
		   const struct cube_rec *c)
{
	struct ariel_cmdbuf cb;
	struct ariel_alloc m = { .va = 0x200000, .cpu = buf, .size = sizeof g_cube_ib };
	ariel_cmd_begin(&cb, &m);
	return record_cube(&cb, g, vs, ps, in, rt, dt, c);
}

/* compare one recorded IB with a RADV reference; returns the unexpected count (-1: no run) */
static int cube_cmp(const char *refdir, const char *ref, const uint32_t *ib, int n, struct result *cr, bool verbose)
{
	if (n <= 0 || !load_ref(&g_radv_z, refdir, ref) || !run(&g_ctl, ib, (unsigned)n))
		return -1;
	compare(cr, verbose, &g_radv_z, &g_ctl);
	return (int)cr->unexpected;
}

static void test_cube(const uint32_t *vblob, size_t vsize, const uint32_t *pblob, size_t psize,
		      const struct ariel_gfx_device *g, const struct ariel_color_target *rt, const char *refdir)
{
	char err[256] = "";
	struct ariel_shader_blob vb, pb;
	struct ariel_vs vs;
	struct ariel_ps ps;
	bool ok = vsize && psize && !ariel_shader_blob_parse(vblob, vsize, &vb, err, sizeof err) &&
		  !ariel_shader_blob_parse(pblob, psize, &pb, err, sizeof err) &&
		  !ariel_vs_init(&vs, g, &vb.gfx, RADV_VS_VA, err, sizeof err) &&
		  !ariel_ps_init(&ps, &pb.gfx, RADV_PS_VA, err, sizeof err);
	check(ok && vs.vi.num_bindings == 1 && vs.vi.stride[0] == 20 && vs.vertex_offset_sgpr == 1 &&
	      vs.abi.arg_bytes == 16 && vs.user_sgprs == 3 && vs.rsrc1 == 0x082c0002u,
	      "cube_vs: binding 0 stride 20, s0 VB_TABLE32 s1 VERTEX_OFFSET s2 TABLE32, 16-byte arguments, "
	      "RSRC1 0x%08x (RADV 0x082c0002)%s%s", ok ? vs.rsrc1 : 0, ok ? "" : ": ", ok ? "" : err);
	if (!ok)
		return;
	struct ariel_depth_target dt;
	struct ariel_depth_target_desc zd = { .va = CUBE_DS_VA, .width = RT_W, .height = RT_H, .format = ARIEL_DEPTH_D32_FLOAT };
	ok = !ariel_depth_target_init(&dt, &zd, err, sizeof err);
	struct ariel_ps_inputs in;
	ariel_ps_inputs_init(&in, &vs, &ps);
	check(ok && in.n == 1 && !in.cntl[0], "depth target at RADV's address; input table 1 entry 0x%08x", in.cntl[0]);
	if (!ok)
		return;
	/* primitive setup values = RADV's (radv_ref/cube_*_vs_cube.txt) */
	struct ariel_primitive_setup p[4];
	ariel_primitive_setup_init(&p[0], ARIEL_CULL_BACK, ARIEL_FRONT_CCW);
	ariel_primitive_setup_init(&p[1], ARIEL_CULL_NONE, ARIEL_FRONT_CCW);
	ariel_primitive_setup_init(&p[2], ARIEL_CULL_FRONT, ARIEL_FRONT_CCW);
	ariel_primitive_setup_init(&p[3], ARIEL_CULL_BACK, ARIEL_FRONT_CW);
	check(p[0].pa_su_sc_mode_cntl == 0x242u && p[1].pa_su_sc_mode_cntl == 0x240u && p[2].pa_su_sc_mode_cntl == 0x241u &&
	      p[3].pa_su_sc_mode_cntl == 0x246u, "primitive setup: back 0x%03x, none 0x%03x, front 0x%03x, back + CW 0x%03x "
	      "(RADV 0x242, 0x240, 0x241, 0x246)", p[0].pa_su_sc_mode_cntl, p[1].pa_su_sc_mode_cntl, p[2].pa_su_sc_mode_cntl,
	      p[3].pa_su_sc_mode_cntl);

	g_user_meaning.reg0 = R_SPI_SHADER_USER_DATA_VS_0;
	g_user_meaning.k = 2;
	g_user_meaning.delta = CUBE_UBO_OFF;
	g_user_meaning.why = "the VS's own table: its UBO at 0 = RADV's union set + 80 (binding 2's offset there)";
	const struct cube_rec base = { .cull = ARIEL_CULL_BACK, .front = ARIEL_FRONT_CCW, .index_bits = 16,
				       .vs_table = CUBE_SET0 + CUBE_UBO_OFF };
	struct result cr;
	/* the reference and its five one-change variants: 0 unexpected each */
	const struct {
		const char *ref, *what;
		struct cube_rec c;
	} var[] = {
		{ "cube", "the cube", base },
		{ "cube_nocull", "no culling", { ARIEL_CULL_NONE, ARIEL_FRONT_CCW, 16, 0, .vs_table = base.vs_table } },
		{ "cube_front", "cull front", { ARIEL_CULL_FRONT, ARIEL_FRONT_CCW, 16, 0, .vs_table = base.vs_table } },
		{ "cube_cw", "front face CW", { ARIEL_CULL_BACK, ARIEL_FRONT_CW, 16, 0, .vs_table = base.vs_table } },
		{ "cube_u32", "32-bit indices", { ARIEL_CULL_BACK, ARIEL_FRONT_CCW, 32, 0, .vs_table = base.vs_table } },
		{ "cube_vo4", "vertex offset 4", { ARIEL_CULL_BACK, ARIEL_FRONT_CCW, 16, 4, .vs_table = base.vs_table } },
	};
	int n0 = -1;
	for (unsigned k = 0; k < sizeof var / sizeof var[0]; k++) {
		int n = cube_ib(k ? g_cube_ctl : g_cube_ib, g, &vs, &ps, &in, rt, &dt, &var[k].c);
		if (!k)
			n0 = n;
		int u = cube_cmp(refdir, var[k].ref, k ? g_cube_ctl : g_cube_ib, n, &cr, k == 0);
		/* the index-size packet form: expected, and exactly once */
		check(u == 0 && cr.index_form == 1, "%s (%s): %u registers equal, %u expected differences (%u: the "
		      "index-size packet form), %d unexpected%s%s", var[k].what, var[k].ref, u >= 0 ? cr.same : 0,
		      u >= 0 ? cr.expected : 0, u >= 0 ? cr.index_form : 0, u, u > 0 ? "; first: " : "", u > 0 ? cr.first : "");
	}
	if (n0 <= 0)
		return;
	/* the index-size packet in the recorded IB (sdk/PROPOSAL-index-type.md): the PS5's two dwords,
	 * once; then its three controls, each on a copy of the IB */
	{
		unsigned cnt = 0;
		int at = find_packet(g_cube_ib, (unsigned)n0, PM4_OP_INDEX_TYPE, &cnt);
		bool one = at >= 0 && cnt == 1 && g_cube_ib[at] == 0xC0002A00u && g_cube_ib[at + 1] == VGT_INDEX_16 &&
			   g_ctl.index_type_op == PM4_OP_INDEX_TYPE;       /* g_ctl: the last variant's replay */
		check(one, "the cube's index size: %u INDEX_TYPE packet, 0x%08x 0x%08x (the PS5's 0xC0002A00, then "
		      "VGT_INDEX_16 0); no SET_UCONFIG_REG_INDEX write of VGT_INDEX_TYPE (last write by packet 0x%02x)", cnt,
		      at >= 0 ? g_cube_ib[at] : 0, at >= 0 ? g_cube_ib[at + 1] : 0, g_ctl.index_type_op);
		if (one) {
			/* the other size */
			memcpy(g_cube_ctl, g_cube_ib, (size_t)n0 * 4);
			g_cube_ctl[at + 1] = VGT_INDEX_32;
			int u = cube_cmp(refdir, "cube", g_cube_ctl, n0, &cr, false);
			check(u == 1 && strstr(cr.first, "differs") && strstr(cr.first, "VGT_INDEX_TYPE"),
			      "control: the packet with the other size (body 1, 32-bit) -> %d unexpected (first: %s)", u,
			      u > 0 ? cr.first : "-");
			/* the packet left out: VGT_INDEX_TYPE is the previous user's */
			memcpy(g_cube_ctl, g_cube_ib, (size_t)at * 4);
			memcpy(g_cube_ctl + at, g_cube_ib + at + 2, (size_t)(n0 - at - 2) * 4);
			u = cube_cmp(refdir, "cube", g_cube_ctl, n0 - 2, &cr, false);
			check(u > 0 && strstr(cr.first, "missing") && strstr(cr.first, "VGT_INDEX_TYPE") && !g_ctl.index_type_op,
			      "control: the packet left out -> %d unexpected (first: %s)", u, u > 0 ? cr.first : "-");
			/* a nonzero reserved bit (the lowest and the highest outside INDEX_TYPE [1:0]): against RADV
			 * the value differs too, so the reserved-bit check is shown alone, the IB against itself
			 * (0 unexpected for the unchanged IB, exactly the reserved bits for the changed one) */
			const char *why = g_user_meaning.why;
			g_user_meaning.why = NULL;      /* against itself the arguments are equal, not + 80 */
			struct result self;
			bool clean = run(&g_ctl, g_cube_ib, (unsigned)n0);
			if (clean)
				compare(&self, false, &g_ctl, &g_ctl);
			clean = clean && !self.unexpected && !self.expected;
			unsigned seen = 0, seen_radv = 0;
			static const unsigned k_bit[2] = { 2, 31 };
			for (unsigned k = 0; k < 2; k++) {
				memcpy(g_cube_ctl, g_cube_ib, (size_t)n0 * 4);
				g_cube_ctl[at + 1] |= 1u << k_bit[k];
				if (!run(&g_ctl, g_cube_ctl, (unsigned)n0))
					continue;
				compare(&self, false, &g_ctl, &g_ctl);
				seen += self.unexpected == 1 && strstr(self.first, "reserved") && g_ctl.index_type_rsvd == 1u << k_bit[k];
				g_user_meaning.why = why;
				seen_radv += cube_cmp(refdir, "cube", g_cube_ctl, n0, &cr, false) == 2;
				g_user_meaning.why = NULL;
			}
			g_user_meaning.why = why;
			check(clean && seen == 2 && seen_radv == 2,
			      "control: a reserved body bit (bit 2, bit 31): the IB against itself, unchanged %s; changed -> "
			      "1 unexpected, the reserved check, in %u of 2 (last: %s); against RADV 2 unexpected (value + "
			      "reserved) in %u of 2", clean ? "0 differences" : "NOT clean", seen, self.first[0] ? self.first : "-",
			      seen_radv);
		}
	}
	/* controls against RADV's cube, each must be seen */
	const struct {
		const char *what;
		struct cube_rec c;
	} ctl[] = {
		{ "CULL_BACK dropped (no culling)", { ARIEL_CULL_NONE, ARIEL_FRONT_CCW, 16, 0, .vs_table = base.vs_table } },
		{ "FACE flipped (CW)", { ARIEL_CULL_BACK, ARIEL_FRONT_CW, 16, 0, .vs_table = base.vs_table } },
		{ "32-bit index size against the 16-bit reference", { ARIEL_CULL_BACK, ARIEL_FRONT_CCW, 32, 0, .vs_table = base.vs_table } },
		{ "ariel_cmd_set_vertex_offset() not called", { ARIEL_CULL_BACK, ARIEL_FRONT_CCW, 16, 0, .no_vertex_offset = true,
								 .vs_table = base.vs_table } },
		{ "the draw left as DRAW_INDEX_AUTO", { ARIEL_CULL_BACK, ARIEL_FRONT_CCW, 16, 0, .draw_auto = true,
							 .vs_table = base.vs_table } },
		{ "the VS table at RADV's set address (UBO at 0 there: another descriptor)", { ARIEL_CULL_BACK, ARIEL_FRONT_CCW,
		  16, 0, .vs_table = CUBE_SET0 } },
	};
	for (unsigned k = 0; k < sizeof ctl / sizeof ctl[0]; k++) {
		int n = cube_ib(g_cube_ctl, g, &vs, &ps, &in, rt, &dt, &ctl[k].c);
		int u = cube_cmp(refdir, "cube", g_cube_ctl, n, &cr, false);
		check(u > 0, "control: %s -> %d unexpected (first: %s)", ctl[k].what, u, u > 0 ? cr.first : "-");
	}
	/* MAX_SIZE + 1 in the recorded packet: DRAW_INDEX_2 is the last packet, MAX_SIZE its first body dword */
	{
		memcpy(g_cube_ctl, g_cube_ib, (size_t)n0 * 4);
		bool at = n0 >= 6 && (g_cube_ctl[n0 - 6] >> 8 & 0xFFu) == PM4_OP_DRAW_INDEX_2;
		if (at)
			g_cube_ctl[n0 - 5] += 1;
		int u = at ? cube_cmp(refdir, "cube", g_cube_ctl, n0, &cr, false) : -1;
		check(u > 0, "control: DRAW_INDEX_2 MAX_SIZE 36 -> 37 -> %d unexpected (first: %s)", u, u > 0 ? cr.first : "-");
		memcpy(g_cube_ctl, g_cube_ib, (size_t)n0 * 4);
		if (at)
			g_cube_ctl[n0 - 4] += 2;        /* INDEX_BASE_LO: one 16-bit index later */
		u = at ? cube_cmp(refdir, "cube", g_cube_ctl, n0, &cr, false) : -1;
		check(u > 0, "control: index address + 2 -> %d unexpected (first: %s)", u, u > 0 ? cr.first : "-");
	}
	/* the index-size rules (draw.h): refused, not recorded */
	{
		struct cube_rec c = base;
		c.no_index_size = true;
		int r1 = cube_ib(g_cube_ctl, g, &vs, &ps, &in, rt, &dt, &c);
		c = base;
		c.auto_then_index = true;
		int r2 = cube_ib(g_cube_ctl, g, &vs, &ps, &in, rt, &dt, &c);
		struct ariel_cmdbuf cb;
		struct ariel_alloc m = { .va = 0x200000, .cpu = g_cube_ctl, .size = sizeof g_cube_ctl };
		ariel_cmd_begin(&cb, &m);
		struct ariel_prim_state pst;
		bool pre = ariel_cmd_set_vs(&cb, &vs) && ariel_prim_state_init(&pst, &vs, ARIEL_PRIM_TRILIST) &&
			   ariel_cmd_set_prim_state(&cb, &pst);
		bool a16 = pre && ariel_cmd_set_index_size(&cb, 16) && !ariel_cmd_draw_index(&cb, 36, CUBE_INDEX_VA + 1);
		bool a32 = ariel_cmd_set_index_size(&cb, 32) && !ariel_cmd_draw_index(&cb, 36, CUBE_INDEX_VA + 2);
		bool bad = !ariel_cmd_set_index_size(&cb, 8) && !ariel_cmd_draw_index(&cb, 0, CUBE_INDEX_VA) &&
			   !ariel_cmd_draw_index(&cb, 36, 0x0001000000000000ull);
		check(r1 == -2 && r2 == -2 && a16 && a32 && bad,
		      "draw_index refused: no index size set, the size not set again after a draw_auto, an address not "
		      "aligned to 2 / 4, size 8, count 0, a non-canonical address");
		/* what set_index_size records: the PS5's two dwords (Kyty GraphicsDcbSetIndexSize: the header
		 * with count 0, then the size), nothing else; a refused size records nothing */
		ariel_cmd_begin(&cb, &m);
		bool p16 = ariel_cmd_set_index_size(&cb, ARIEL_INDEX_16) && cb.cdw == 2 && cb.index_bytes == 2 &&
			   g_cube_ctl[0] == 0xC0002A00u && g_cube_ctl[0] == PM4_PKT3(PM4_OP_INDEX_TYPE, 0) && g_cube_ctl[1] == 0;
		bool p32 = ariel_cmd_set_index_size(&cb, ARIEL_INDEX_32) && cb.cdw == 4 && cb.index_bytes == 4 &&
			   g_cube_ctl[2] == 0xC0002A00u && g_cube_ctl[3] == 1;
		bool p8 = !ariel_cmd_set_index_size(&cb, 8) && !ariel_cmd_set_index_size(&cb, 0) && cb.cdw == 4 &&
			  cb.index_bytes == 4 && !cb.overflow;
		check(p16 && p32 && p8, "ariel_cmd_set_index_size: 16 -> 0x%08x 0x%08x, 32 -> 0x%08x 0x%08x (the PS5's "
		      "INDEX_TYPE packet 0xC0002A00, body 0 / 1), index_bytes 2 / 4; 8 and 0 refused, nothing recorded",
		      g_cube_ctl[0], g_cube_ctl[1], g_cube_ctl[2], g_cube_ctl[3]);
	}
	/* the vertex buffer table: ariel_vertex_table_put() */
	{
		uint32_t table[8] = { 0 };
		struct ariel_buffer_desc d, d24;
		bool e = !ariel_desc_vertex_buffer(&d, 0xffff800000100000ull, 20, 24) &&
			 !ariel_desc_vertex_buffer(&d24, 0xffff800000100000ull, 24, 24);
		bool put = e && !ariel_vertex_table_put(table, &vs, 0, &d) && !memcmp(table, d.dw, 16) && !table[4];
		bool refused = e && ariel_vertex_table_put(table, &vs, 1, &d) && ariel_vertex_table_put(table, &vs, 0, &d24) &&
			       ariel_vertex_table_put(NULL, &vs, 0, &d);
		check(put && refused, "vertex table: binding 0's V# at byte 0; refused: binding 1 (the VS has one), "
		      "stride 24 (the VS was laid out for 20), no table");
	}
	g_user_meaning.why = NULL;
}


/* ------------------------------------------------------------------ 9. the NGG vertex stage */
/* sdk/PROPOSAL-ngg.md: every step 1-5 draw recorded with its vertex shader compiled for the NGG
 * path, against RADV's NGG passthrough references (RADV_DEBUG=nonggc: tests/graphics/radv_ref/ngg_*_nonggc).
 * Two blobs per vertex shader:
 *   NAME_radv  RADV's configuration (128 vertices / primitives per subgroup, WGP mode): the state
 *              must equal RADV's with nothing the legacy comparison did not already expect, less
 *              the ABI ones (the NGG VS has RADV's argument layout: no USER_SGPR difference);
 *   NAME       the default, the PS5's two choices (64 per subgroup, CU mode): the same, plus exactly
 *              four differences, each with the exact value RADV's formulas give for 64 and for
 *              CU mode (ngg_ps5_why()). */
#define N_NGG_DRAWS 5u

static bool ngg_vs_init(struct ariel_vs *vs, const struct ariel_gfx_device *g, const uint32_t *blob, size_t size,
			char *err, size_t errsz)
{
	struct ariel_shader_blob b;
	if (!size || ariel_shader_blob_parse(blob, size, &b, err, errsz))
		return false;
	if (b.version != ARIEL_ASB_VERSION_6 || b.gfx.hw_stage != ARIEL_VS_HW_NGG) {
		snprintf(err, errsz, "'%s' is not an NGG vertex shader (v%u, hardware stage %u)", b.name, b.version,
			 b.gfx.hw_stage);
		return false;
	}
	return !ariel_vs_init(vs, g, &b.gfx, RADV_VS_VA, err, errsz);
}

static void test_ngg(const struct ariel_gfx_device *g, const struct ariel_color_target *rt,
		     const uint32_t ngg_blob[2][N_NGG_DRAWS][4096], const size_t ngg_size[2][N_NGG_DRAWS],
		     const uint32_t *legacy_blob, size_t legacy_size, const uint32_t *ps_blob, size_t ps_size,
		     const uint32_t *ups_blob, size_t ups_size, const uint32_t *tps_blob, size_t tps_size,
		     const char *refdir, const char *tag, const struct ariel_gfx_device *ctl_g)
{
	/* tag NULL: the board's 24-CU device, every check. tag set (sdk/PROPOSAL-ngg-late-alloc.md check
	 * 5): the same five draws on another CU map against RADV's references made on that map
	 * (radv_ref/cuNN, tools/radv_draw_ref `make ngg_cu`), then the control: the cube's default VS
	 * loaded for ctl_g (the 24-CU device) must differ from that reference in RSRC4_GS. */
	static const char *const k_ref[N_NGG_DRAWS] = { "ngg_tri_nonggc", "ngg_tri_depth_nonggc", "ngg_tri_uv_nonggc",
							"ngg_tri_tex_nonggc", "ngg_cube_nonggc" };
	static const char *const k_what[N_NGG_DRAWS] = { "the triangle", "the triangle + D32 depth", "tri_uv (varyings)",
							 "tri_tex (texture in the PS)", "the cube" };
	static const char *const k_cfg[2] = { "RADV's configuration (128 per subgroup, WGP mode)",
					      "the default (64 per subgroup, CU mode: the PS5's)" };
	char err[256] = "";
	struct ariel_shader_blob pb[3];
	struct ariel_ps ps, ups, tps;
	bool ok = !ariel_shader_blob_parse(ps_blob, ps_size, &pb[0], err, sizeof err) &&
		  !ariel_shader_blob_parse(ups_blob, ups_size, &pb[1], err, sizeof err) &&
		  !ariel_shader_blob_parse(tps_blob, tps_size, &pb[2], err, sizeof err) &&
		  !ariel_ps_init(&ps, &pb[0].gfx, RADV_PS_VA, err, sizeof err) &&
		  !ariel_ps_init(&ups, &pb[1].gfx, RADV_PS_VA, err, sizeof err) &&
		  !ariel_ps_init(&tps, &pb[2].gfx, RADV_PS_VA, err, sizeof err);
	struct ariel_vs vs[2][N_NGG_DRAWS];
	for (unsigned c = 0; c < 2 && ok; c++)
		for (unsigned d = 0; d < N_NGG_DRAWS && ok; d++)
			ok = ngg_vs_init(&vs[c][d], g, ngg_blob[c][d], ngg_size[c][d], err, sizeof err);
	check(ok, "NGG: five vertex shaders in two configurations and three pixel shaders loaded%s%s", ok ? "" : ": ",
	      ok ? "" : err);
	if (!ok)
		return;
	if (!tag) {
	/* the blobs themselves: RSRC1_GS / RSRC2_GS by hand from gfx10.json for the cube
	 * (RADV: tests/graphics/radv_ref/ngg_cube_nonggc_ibs.txt 0x0a2c0002 / 0x00000008):
	 *   RSRC1 = VGPRS (12 - 1) / 4 = 2 | FLOAT_MODE 0xc0 << 12 | DX10_CLAMP (21) | MEM_ORDERED (25)
	 *           | WGP_MODE (27, RADV's configuration only) | GS_VGPR_COMP_CNT 0
	 *   RSRC2 = USER_SGPR 4 << 1 (vertex buffer table, base vertex, resource table, ngg_lds_layout) */
	const struct ariel_vs *cr0 = &vs[0][4], *cd0 = &vs[1][4];
	check(cr0->rsrc1 == 0x0a2c0002u && cr0->rsrc2 == 0x8u && cd0->rsrc1 == 0x022c0002u && cd0->rsrc2 == 0x8u &&
	      cr0->user_data_reg == R_SPI_SHADER_USER_DATA_GS_0 && cr0->ngg_lds_layout_sgpr == 3 &&
	      cr0->vertex_offset_sgpr == 1 && cr0->rsrc3 == 0x003ffff3u &&
	      cr0->ngg[ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS] == 0x0018ffffu,
	      "cube_vs NGG: RSRC1_GS 0x%08x (RADV 0x0a2c0002) / default 0x%08x (CU mode), RSRC2_GS 0x%x, RSRC3_GS 0x%08x, "
	      "RSRC4_GS 0x%08x, user data from SPI_SHADER_USER_DATA_GS_0: s8 VB_TABLE32, s9 VERTEX_OFFSET, s10 TABLE32, "
	      "s11 NGG_LDS_LAYOUT", cr0->rsrc1, cd0->rsrc1, cr0->rsrc2, cr0->rsrc3,
	      cr0->ngg[ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS]);
	/* sdk/PROPOSAL-ngg-late-alloc.md 1A: the device's late alloc, filled by the loader. The same blob on
	 * 6 / 8 / 10 / 2 CUs in the smallest SA (24 CUs, 36 or a map with 8 per SA, 40, an SA of one WGP):
	 * ac_compute_late_alloc(ngg) = min * 4 (cap 64, not reachable at 40 CUs), none at <= 2 CUs per SA;
	 * RSRC4_GS = CU_EN 0xffff | LATE_ALLOC_GS << 16; GE_PC_ALLOC = OVERSUB_EN | (1024 / 4 - 1) << 1 with
	 * late alloc, else 0; RSRC3_GS = CU_EN 0xffff without CUs 2-3 when late alloc is on, | WAVE_LIMIT
	 * 0x3f << 16. */
	{
		static const struct { unsigned min; uint32_t rsrc4, pc, rsrc3; } k[] = {
			{ 6, 0x0018ffffu, 0x1ffu, 0x003ffff3u }, { 8, 0x0020ffffu, 0x1ffu, 0x003ffff3u },
			{ 10, 0x0028ffffu, 0x1ffu, 0x003ffff3u }, { 2, 0x0000ffffu, 0u, 0x003fffffu },
		};
		struct ariel_shader_blob b;
		char why[200] = "";
		bool parsed = !ariel_shader_blob_parse(ngg_blob[1][4], ngg_size[1][4], &b, why, sizeof why);
		check(parsed && !b.gfx.ngg[ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS] && !b.gfx.ngg[ARIEL_NGG_GE_PC_ALLOC],
		      "the cube's NGG blob carries 0 in GE_PC_ALLOC / RSRC4_GS (the loader's registers)%s%s",
		      parsed ? "" : ": ", parsed ? "" : why);
		for (unsigned i = 0; parsed && i < sizeof k / sizeof k[0]; i++) {
			struct ariel_gfx_device g2 = *g;
			struct ariel_vs x;
			g2.min_good_cu_per_sa = k[i].min;
			int r = ariel_vs_init(&x, &g2, &b.gfx, RADV_VS_VA, why, sizeof why);
			check(!r && x.ngg[ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS] == k[i].rsrc4 && x.ge_pc_alloc == k[i].pc &&
			      x.ngg[ARIEL_NGG_GE_PC_ALLOC] == k[i].pc && x.rsrc3 == k[i].rsrc3,
			      "NGG blob on %u CUs in the smallest SA: RSRC4_GS 0x%08x, GE_PC_ALLOC 0x%x, RSRC3_GS 0x%08x "
			      "(expected 0x%08x / 0x%x / 0x%08x)%s%s", k[i].min, x.ngg[ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS],
			      x.ge_pc_alloc, x.rsrc3, k[i].rsrc4, k[i].pc, k[i].rsrc3, r ? ": " : "", r ? why : "");
		}
		/* the refusal still sees a real mismatch (a compile-time field, a device value in the blob);
		 * control: the same description restored loads */
		static const struct { unsigned reg; uint32_t val; const char *what; } bad[] = {
			{ ARIEL_NGG_GE_CNTL, 64u | 60u << 9, "GE_CNTL VERT_GRP_SIZE 60 (the GFX10 workaround is 59)" },
			{ ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS, 0x0018ffffu, "RSRC4_GS 0x0018ffff in the blob" },
			{ ARIEL_NGG_GE_PC_ALLOC, 0x1ffu, "GE_PC_ALLOC 0x1ff in the blob" },
		};
		for (unsigned i = 0; parsed && i < sizeof bad / sizeof bad[0]; i++) {
			struct ariel_gfx_shader_desc d = b.gfx;
			struct ariel_vs x;
			d.ngg[bad[i].reg] = bad[i].val;
			why[0] = 0;
			bool refused = ariel_vs_init(&x, g, &d, RADV_VS_VA, why, sizeof why) != 0;
			check(refused, "an NGG blob with %s is refused: %s", bad[i].what, refused ? why : "ACCEPTED");
		}
		struct ariel_vs x;
		check(parsed && !ariel_vs_init(&x, g, &b.gfx, RADV_VS_VA, why, sizeof why),
		      "control: the same blob unchanged loads");
	}
	}

	struct ariel_depth_target dtz, dtc;
	struct ariel_depth_target_desc zd = { .va = VA_CANON((0x80ull << 40) | (0x0100e000ull << 8)), .width = RT_W,
					      .height = RT_H, .format = ARIEL_DEPTH_D32_FLOAT };
	struct ariel_depth_target_desc cd = zd;
	cd.va = CUBE_DS_VA;
	struct ariel_depth_control dc;
	ariel_depth_control_init(&dc, true, true, ARIEL_COMPARE_LESS);
	if (ariel_depth_target_init(&dtz, &zd, err, sizeof err) || ariel_depth_target_init(&dtc, &cd, err, sizeof err)) {
		check(false, "NGG: depth targets: %s", err);
		return;
	}
	const uint64_t tab = ((uint64_t)tps.abi.res.address32_hi << 32) | 0x00041000u;
	const struct cube_rec base = { .cull = ARIEL_CULL_BACK, .front = ARIEL_FRONT_CCW, .index_bits = 16,
				       .vs_table = CUBE_SET0 + CUBE_UBO_OFF };
	static uint32_t ib[2][N_NGG_DRAWS][16384];
	int n[2][N_NGG_DRAWS];
	struct result cr;
	g_ngg = true;
	for (unsigned c = 0; c < 2; c++)
		for (unsigned d = 0; d < N_NGG_DRAWS; d++) {
			const struct ariel_vs *v = &vs[c][d];
			struct ariel_cmdbuf cb;
			struct ariel_alloc m = { .va = 0x200000, .cpu = ib[c][d], .size = sizeof ib[c][d] };
			struct ariel_ps_inputs in;
			ariel_cmd_begin(&cb, &m);
			g_user_meaning.why = NULL;
			switch (d) {
			case 0:
				n[c][d] = record(&cb, g, v, &ps, rt, CTL_NONE);
				break;
			case 1:
				n[c][d] = record_depth(&cb, g, v, &ps, rt, &dtz, &dc, ZCTL_NONE);
				break;
			case 2:
				ariel_ps_inputs_init(&in, v, &ups);
				n[c][d] = record_io(&cb, g, v, &ups, &in, rt, NULL, 0, IOCTL_NONE);
				break;
			case 3:
				ariel_ps_inputs_init(&in, v, &tps);
				n[c][d] = record_io(&cb, g, v, &tps, &in, rt, &tab, 8, IOCTL_NONE);
				break;
			default:
				ariel_ps_inputs_init(&in, v, &tps);
				n[c][d] = record_cube(&cb, g, v, &tps, &in, rt, &dtc, &base);
				/* the VS's table argument, as in section 8, now at SPI_SHADER_USER_DATA_GS_2 */
				g_user_meaning.reg0 = R_SPI_SHADER_USER_DATA_GS_0;
				g_user_meaning.k = 2;
				g_user_meaning.delta = CUBE_UBO_OFF;
				g_user_meaning.why = "the VS's own table: its UBO at 0 = RADV's union set + 80 (binding 2's offset there)";
				break;
			}
			bool ran = n[c][d] > 0 && load_ref(&g_radv_z, refdir, k_ref[d]) && run(&g_ctl, ib[c][d], (unsigned)n[c][d]);
			if (ran)
				compare(&cr, !tag && c == 1 && d == 4, &g_radv_z, &g_ctl);
			/* RADV's configuration: none of the four; the default: exactly the four */
			check(ran && !cr.unexpected && cr.ps5 == (c ? 4u : 0u),
			      "%sNGG %s, %s: %u registers equal, %u expected differences (%u of them the PS5's two choices), "
			      "%u unexpected%s%s", tag ? tag : "", k_what[d], k_cfg[c], ran ? cr.same : 0, ran ? cr.expected : 0,
			      ran ? cr.ps5 : 0, ran ? cr.unexpected : 0, ran && cr.unexpected ? "; first: " : "",
			      ran && cr.unexpected ? cr.first : "");
		}
	if (tag) {
		/* the control: the cube's default VS with the 24-CU device's late alloc, the rest unchanged */
		struct ariel_shader_blob cb24;
		struct ariel_vs v24;
		struct ariel_cmdbuf cb;
		struct ariel_ps_inputs in;
		static uint32_t ib24[16384];
		struct ariel_alloc m = { .va = 0x200000, .cpu = ib24, .size = sizeof ib24 };
		bool seen = !ariel_shader_blob_parse(ngg_blob[1][4], ngg_size[1][4], &cb24, err, sizeof err) &&
			    !ariel_vs_init(&v24, ctl_g, &cb24.gfx, RADV_VS_VA, err, sizeof err);
		int len = -1;
		if (seen) {
			ariel_cmd_begin(&cb, &m);
			ariel_ps_inputs_init(&in, &v24, &tps);
			g_user_meaning.reg0 = R_SPI_SHADER_USER_DATA_GS_0;
			g_user_meaning.k = 2;
			g_user_meaning.delta = CUBE_UBO_OFF;
			g_user_meaning.why = "the VS's own table: its UBO at 0 = RADV's union set + 80 (binding 2's offset there)";
			len = record_cube(&cb, ctl_g, &v24, &tps, &in, rt, &dtc, &base);
		}
		seen = seen && len > 0 && load_ref(&g_radv_z, refdir, k_ref[4]) && run(&g_ctl, ib24, (unsigned)len);
		if (seen) {
			compare(&cr, false, &g_radv_z, &g_ctl);
			seen = cr.unexpected == 1 && strstr(cr.first, "SPI_SHADER_PGM_RSRC4_GS") != NULL;
		}
		check(seen, "%scontrol: the cube's VS loaded for the 24-CU device -> %u unexpected (first: %s)", tag,
		      seen ? cr.unexpected : 0, seen ? cr.first : "-");
		g_user_meaning.why = NULL;
		g_ngg = false;
		return;
	}
	/* ---- controls on the cube, each must be seen against RADV's NGG cube ---- */
	if (n[0][4] > 0 && n[1][4] > 0 && load_ref(&g_radv_z, refdir, k_ref[4])) {
		const unsigned lds = R_SPI_SHADER_USER_DATA_GS_0 + 4u * (unsigned)vs[0][4].ngg_lds_layout_sgpr;
		const struct {
			const char *what;
			unsigned cfg;           /* which IB: 0 RADV's configuration, 1 the default */
			uint32_t reg, base, op, x;
			bool drop;
		} k[] = {
			{ "PRIMGEN_PASSTHRU_EN cleared", 0, R_VGT_SHADER_STAGES_EN, ARIEL_CONTEXT_REG_BASE,
			  PM4_OP_SET_CONTEXT_REG, 1u << 25, false },
			{ "GE_CNTL.VERT_GRP_SIZE 128 (the GFX10 workaround dropped)", 0, R_GE_CNTL, ARIEL_UCONFIG_REG_BASE,
			  PM4_OP_SET_UCONFIG_REG, (123u ^ 128u) << 9, false },
			{ "ES_VERTS_PER_SUBGRP 32 in RADV's configuration", 0, R_VGT_GS_ONCHIP_CNTL, ARIEL_CONTEXT_REG_BASE,
			  PM4_OP_SET_CONTEXT_REG, 128u ^ 32u, false },
			{ "ES_VERTS_PER_SUBGRP 32 in the default (not the PS5's 64)", 1, R_VGT_GS_ONCHIP_CNTL,
			  ARIEL_CONTEXT_REG_BASE, PM4_OP_SET_CONTEXT_REG, 64u ^ 32u, false },
			{ "GS_VGPR_COMP_CNT 1 in the default", 1, R_SPI_SHADER_PGM_RSRC1_GS, ARIEL_SH_REG_BASE, PM4_OP_SET_SH_REG,
			  1u << 29, false },
			{ "the SPI_SHADER_PGM_LO_ES / HI_ES packet dropped (no code address in the ES slot)", 0,
			  R_SPI_SHADER_PGM_LO_ES, ARIEL_SH_REG_BASE, PM4_OP_SET_SH_REG, 0, true },
			{ "the NGG_LDS_LAYOUT user SGPR not written", 0, lds, ARIEL_SH_REG_BASE, PM4_OP_SET_SH_REG, 0, true },
			{ "the SPI_SHADER_PGM_RSRC4_GS packet dropped", 0, R_SPI_SHADER_PGM_RSRC4_GS, ARIEL_SH_REG_BASE,
			  PM4_OP_SET_SH_REG, 0, true },
		};
		g_user_meaning.reg0 = R_SPI_SHADER_USER_DATA_GS_0;
		g_user_meaning.why = "the VS's own table: its UBO at 0 = RADV's union set + 80 (binding 2's offset there)";
		for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
			int len = n[k[i].cfg][4];
			memcpy(g_cube_ctl, ib[k[i].cfg][4], (size_t)len * 4);
			if (k[i].drop)
				len = drop_packet(g_cube_ctl, (unsigned)len, k[i].reg, k[i].base, k[i].op);
			else if (!poke_last(g_cube_ctl, (unsigned)len, k[i].reg, k[i].base, k[i].op, k[i].x))
				len = -1;
			bool seen = len > 0 && run(&g_ctl, g_cube_ctl, (unsigned)len);
			if (seen) {
				compare(&cr, false, &g_radv_z, &g_ctl);
				seen = cr.unexpected > 0;
			}
			check(seen, "control: NGG cube, %s -> %u unexpected (first: %s)", k[i].what, seen ? cr.unexpected : 0,
			      seen ? cr.first : "-");
		}
		/* recorded controls: the user data written to the legacy VS registers; the legacy VS bound */
		struct ariel_vs wrong = vs[0][4], legacy;
		struct ariel_shader_blob lb;
		struct ariel_ps_inputs in;
		wrong.user_data_reg = R_SPI_SHADER_USER_DATA_VS_0;
		bool lok = legacy_size && !ariel_shader_blob_parse(legacy_blob, legacy_size, &lb, err, sizeof err) &&
			   !ariel_vs_init(&legacy, g, &lb.gfx, RADV_VS_VA, err, sizeof err) &&
			   legacy.hw_stage == ARIEL_VS_HW_LEGACY;
		const struct {
			const char *what;
			const struct ariel_vs *v;
		} rc[] = {
			{ "the user data written to SPI_SHADER_USER_DATA_VS_n", &wrong },
			{ "the legacy cube VS bound (code address and RSRC in the VS registers)", &legacy },
		};
		for (unsigned i = 0; i < sizeof rc / sizeof rc[0]; i++) {
			struct ariel_cmdbuf cb;
			struct ariel_alloc m = { .va = 0x200000, .cpu = g_cube_ctl, .size = sizeof g_cube_ctl };
			ariel_cmd_begin(&cb, &m);
			ariel_ps_inputs_init(&in, rc[i].v, &tps);
			int len = lok ? record_cube(&cb, g, rc[i].v, &tps, &in, rt, &dtc, &base) : -1;
			bool seen = len > 0 && run(&g_ctl, g_cube_ctl, (unsigned)len);
			if (seen) {
				compare(&cr, false, &g_radv_z, &g_ctl);
				seen = cr.unexpected > 0;
			}
			check(seen, "control: NGG cube, %s -> %u unexpected (first: %s)", rc[i].what, seen ? cr.unexpected : 0,
			      seen ? cr.first : "-");
		}
		/* the comparison modes themselves: the NGG IB judged by the legacy rules, and the legacy
		 * reference against the NGG IB, must both be full of differences */
		g_ngg = false;
		bool seen = run(&g_ctl, ib[0][4], (unsigned)n[0][4]);
		if (seen) {
			compare(&cr, false, &g_radv_z, &g_ctl);
			seen = cr.unexpected > 0;
		}
		check(seen, "control: the NGG cube compared by the legacy rules -> %u unexpected", seen ? cr.unexpected : 0);
		g_ngg = true;
		seen = load_ref(&g_radv_z, refdir, "cube") && run(&g_ctl, ib[0][4], (unsigned)n[0][4]);
		if (seen) {
			compare(&cr, false, &g_radv_z, &g_ctl);
			seen = cr.unexpected > 0;
		}
		check(seen, "control: the NGG cube against RADV's legacy cube -> %u unexpected (first: %s)",
		      seen ? cr.unexpected : 0, seen ? cr.first : "-");
	} else {
		check(false, "NGG controls: no IB or reference");
	}
	g_ngg = false;
	g_user_meaning.why = NULL;
}

/* ------------------------------------------------------------------ 10. blending */

/* The triangle of record() plus the blend calls (sdk/PROPOSAL-blend.md): a blend control in 'slot',
 * the blend color RADV's references have (0.25, 0.5, 0.75, 1.0), the target mask. */
struct blend_rec {
	const struct ariel_blend_control *bc;   /* NULL: none */
	unsigned slot;
	bool color;
	bool has_mask;
	uint32_t mask;
};

static int record_blend(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g, const struct ariel_vs *vs,
			const struct ariel_ps *ps, const struct ariel_color_target *rt, const struct blend_rec *b)
{
	bool ok = ariel_cmd_gfx_default_state(cb, g);
	ok &= ariel_cmd_set_color_target(cb, 0, rt);
	ok &= ariel_cmd_set_vs(cb, vs);
	{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
		struct ariel_prim_state pst;
		ok &= ariel_prim_state_init(&pst, vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(cb, &pst);
	}
	ok &= ariel_cmd_set_ps(cb, ps);
	ok &= ariel_cmd_set_viewport(cb, 0.0f, 0.0f, (float)rt->width, (float)rt->height, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(cb, 0, 0, rt->width, rt->height);
	ok &= ariel_cmd_set_vs_args(cb, vs, k_pc, 24);
	ok &= ariel_cmd_set_vertex_offset(cb, vs, 0);
	ok &= ariel_cmd_set_ps_args(cb, ps, k_pc, 16);
	if (b->bc)
		ok &= ariel_cmd_set_blend_control(cb, b->slot, b->bc);
	if (b->color)
		ok &= ariel_cmd_set_blend_color(cb, 0.25f, 0.5f, 0.75f, 1.0f);
	if (b->has_mask)
		ok &= ariel_cmd_set_render_target_mask(cb, b->mask);
	ok &= ariel_cmd_draw_auto(cb, 3);
	return ok ? (int)cb->cdw : -1;
}

/* one equation: color (src, func, dst), alpha the same unless 'sep' */
struct blend_eq {
	uint32_t cs, cf, cd;
	bool sep;
	uint32_t as, af, ad;
};

static bool blend_build(struct ariel_blend_control *b, const struct blend_eq *e)
{
	ariel_blend_control_init(b);
	bool ok = !ariel_blend_control_set_color(b, e->cs, e->cf, e->cd);
	if (e->sep) {
		ok &= !ariel_blend_control_set_alpha(b, e->as, e->af, e->ad);
		ariel_blend_control_set_separate_alpha(b, true);
	}
	ariel_blend_control_set_enable(b, true);
	return ok;
}

static void test_blend(const struct ariel_gfx_device *g, const struct ariel_color_target *rt,
		       const struct ariel_color_target *rtb, const uint32_t *vs_radv_blob, size_t vs_radv_size,
		       const uint32_t *vs_def_blob, size_t vs_def_size, const uint32_t *ps_blob, size_t ps_size,
		       const char *refdir)
{
	enum { A = ARIEL_BLEND_FUNC_ADD };
	char err[256] = "";
	struct ariel_shader_blob pb;
	struct ariel_ps ps;
	struct ariel_vs vs_radv, vs_def;
	bool ok = !ariel_shader_blob_parse(ps_blob, ps_size, &pb, err, sizeof err) &&
		  !ariel_ps_init(&ps, &pb.gfx, RADV_PS_VA, err, sizeof err) &&
		  ngg_vs_init(&vs_radv, g, vs_radv_blob, vs_radv_size, err, sizeof err) &&
		  ngg_vs_init(&vs_def, g, vs_def_blob, vs_def_size, err, sizeof err);
	check(ok, "blending: tri_vs in RADV's configuration and in the default, tri_fs loaded%s%s", ok ? "" : ": ",
	      ok ? "" : err);
	if (!ok)
		return;

	/* ---- the object: words by hand from gfx10.json (the fields' positions in draw.h) ---- */
	{
		struct ariel_blend_control b;
		ariel_blend_control_init(&b);
		bool w0 = b.cb_blend_control == 0;
		/* the PS5's default word (Kyty g_cx_reg_info1, level 3): off, ONE / ZERO, separate alpha
		 * with ONE / ZERO = 1 | 1 << 16 | 1 << 29 */
		bool e1 = !ariel_blend_control_set_color(&b, ARIEL_BLEND_ONE, A, ARIEL_BLEND_ZERO) &&
			  !ariel_blend_control_set_alpha(&b, ARIEL_BLEND_ONE, A, ARIEL_BLEND_ZERO);
		bool before = b.cb_blend_control == 0x00000001u;        /* alpha set, separate off: not in the word */
		ariel_blend_control_set_separate_alpha(&b, true);
		bool ps5 = b.cb_blend_control == 0x20010001u;
		ariel_blend_control_set_enable(&b, true);
		bool en = b.cb_blend_control == 0x60010001u;
		/* separate on first, then the alpha equation: the same word; off again: the alpha fields 0 */
		ariel_blend_control_set_alpha(&b, ARIEL_BLEND_DST_ALPHA, ARIEL_BLEND_FUNC_SUBTRACT,
					      ARIEL_BLEND_ONE_MINUS_CONSTANT_ALPHA);
		bool late = b.cb_blend_control == (0x60000001u | 6u << 16 | 1u << 21 | 20u << 24);
		ariel_blend_control_set_separate_alpha(&b, false);
		bool off = b.cb_blend_control == 0x40000001u;
		ariel_blend_control_set_separate_alpha(&b, true);
		bool back = b.cb_blend_control == (0x60000001u | 6u << 16 | 1u << 21 | 20u << 24);
		ariel_blend_control_set_enable(&b, false);
		bool dis = b.cb_blend_control == (0x20000001u | 6u << 16 | 1u << 21 | 20u << 24);
		check(w0 && e1 && before && ps5 && en && late && off && back && dis,
		      "blend control: init = 0; ONE / ZERO with separate alpha ONE / ZERO, off = 0x20010001 (the PS5's default "
		      "word); the alpha equation enters the word only with separate alpha, in either call order; disabling "
		      "keeps the equation fields");
		/* refusals: dual source, BOTH_*, the gaps of the enum, a function past the last; nothing changes */
		static const uint32_t badf[] = { 11, 12, 15, 16, 17, 18, 21, 31, 32, 0xFFFFFFFFu };
		unsigned refused = 0, kept = 0;
		ariel_blend_control_init(&b);
		ariel_blend_control_set_color(&b, ARIEL_BLEND_SRC_ALPHA, A, ARIEL_BLEND_ONE_MINUS_SRC_ALPHA);
		ariel_blend_control_set_separate_alpha(&b, true);
		const struct ariel_blend_control ref = b;
		for (unsigned i = 0; i < sizeof badf / sizeof badf[0]; i++) {
			refused += ariel_blend_control_set_color(&b, badf[i], A, ARIEL_BLEND_ONE) == -1;
			refused += ariel_blend_control_set_color(&b, ARIEL_BLEND_ONE, A, badf[i]) == -1;
			refused += ariel_blend_control_set_alpha(&b, badf[i], A, ARIEL_BLEND_ONE) == -1;
			refused += ariel_blend_control_set_alpha(&b, ARIEL_BLEND_ONE, A, badf[i]) == -1;
			kept += !memcmp(&b, &ref, sizeof b);
		}
		bool fn = ariel_blend_control_set_color(&b, ARIEL_BLEND_ONE, 5, ARIEL_BLEND_ONE) == -1 &&
			  ariel_blend_control_set_alpha(&b, ARIEL_BLEND_ONE, 7, ARIEL_BLEND_ONE) == -1 && !memcmp(&b, &ref, sizeof b);
		/* control: every listed factor and function is accepted */
		static const uint32_t goodf[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 13, 14, 19, 20 };
		unsigned acc = 0;
		for (unsigned i = 0; i < sizeof goodf / sizeof goodf[0]; i++)
			for (uint32_t f = 0; f <= ARIEL_BLEND_FUNC_REVERSE_SUBTRACT; f++)
				acc += !ariel_blend_control_set_color(&b, goodf[i], f, goodf[i]) &&
				       !ariel_blend_control_set_alpha(&b, goodf[i], f, goodf[i]);
		check(refused == 40 && kept == 10 && fn && acc == 75,
		      "blend control setters: %u of 40 bad factors refused with the object unchanged (dual source 15..18, "
		      "BOTH_* 11 / 12, 21, 31, 32, ~0), functions 5 and 7 refused; control: %u of 75 listed (factor, function) "
		      "pairs accepted", refused, acc);
	}
	/* ---- the packets: the PS5's forms (Kyty, level 3: 0xC0016900 offset 0x1E0 + slot; 0xC0046900
	 * offset 0x105; CB_TARGET_MASK 0x8E alone) ---- */
	{
		uint32_t w[32] = { 0 };
		struct ariel_cmdbuf cb;
		struct ariel_alloc m = { .va = 0x200000, .cpu = w, .size = sizeof w };
		struct ariel_blend_control b;
		ariel_blend_control_init(&b);
		b.cb_blend_control = 0x65010504u;
		ariel_cmd_begin(&cb, &m);
		bool r = ariel_cmd_set_blend_control(&cb, 0, &b) && ariel_cmd_set_blend_control(&cb, 3, &b) &&
			 ariel_cmd_set_blend_color(&cb, 0.25f, 0.5f, 0.75f, 1.0f) && ariel_cmd_set_render_target_mask(&cb, 0x7u);
		static const uint32_t want[] = { 0xC0016900u, 0x1E0u, 0x65010504u, 0xC0016900u, 0x1E3u, 0x65010504u,
						 0xC0046900u, 0x105u, 0x3E800000u, 0x3F000000u, 0x3F400000u, 0x3F800000u,
						 0xC0016900u, 0x08Eu, 0x00000007u };
		bool same = r && cb.cdw == sizeof want / sizeof want[0] && !memcmp(w, want, sizeof want);
		unsigned before = cb.cdw;
		bool slot8 = !ariel_cmd_set_blend_control(&cb, 8, &b) && cb.cdw == before;
		check(same && slot8,
		      "blend packets: CB_BLEND0_CONTROL and CB_BLEND3_CONTROL one register each (0xC0016900, offsets 0x1E0 / "
		      "0x1E3), the blend color one write of four (0xC0046900, 0x105), CB_TARGET_MASK alone (0x08E): %u dwords "
		      "as expected; slot 8 refused, nothing recorded", cb.cdw);
	}

	/* ---- the draws against RADV ---- */
#define EQ(s_, f_, d_)                  { .cs = (s_), .cf = (f_), .cd = (d_), .sep = false, .as = 0, .af = 0, .ad = 0 }
#define EQ_SEP(s_, f_, d_, as_, af_, ad_) { .cs = (s_), .cf = (f_), .cd = (d_), .sep = true, .as = (as_), .af = (af_), .ad = (ad_) }
#define EQ_ALPHA        EQ_SEP(ARIEL_BLEND_SRC_ALPHA, A, ARIEL_BLEND_ONE_MINUS_SRC_ALPHA, ARIEL_BLEND_ONE, A, \
			       ARIEL_BLEND_ONE_MINUS_SRC_ALPHA)
	const struct blend_eq eq_alpha = EQ_ALPHA;
	static const struct {
		const char *name, *ref;
		bool blend;
		struct blend_eq eq;
		uint32_t word;                  /* the object's CB_BLENDn_CONTROL, by hand */
		bool has_mask;
		uint32_t mask;
		unsigned ps_dropped;
		bool bgra, def_blob;
		unsigned nextra;
		struct {
			uint32_t addr, radv, ours;
			const char *why;
		} extra[4];
	} k_case[] = {
		{ .name = "alpha (SRC_ALPHA, ONE_MINUS_SRC_ALPHA; alpha ONE, ONE_MINUS_SRC_ALPHA)", .ref = "blend_alpha",
		  .blend = true, .eq = EQ_ALPHA, .word = 0x65010504u },
		{ .name = "premultiplied (ONE, ONE_MINUS_SRC_ALPHA, no separate alpha)", .ref = "blend_premul", .blend = true,
		  .eq = EQ(ARIEL_BLEND_ONE, A, ARIEL_BLEND_ONE_MINUS_SRC_ALPHA), .word = 0x40000501u },
		{ .name = "additive (ONE, ONE)", .ref = "blend_add", .blend = true,
		  .eq = EQ(ARIEL_BLEND_ONE, A, ARIEL_BLEND_ONE), .word = 0x40000101u },
		{ .name = "MAX / MIN with ONE, ONE (the factors RADV normalizes to)", .ref = "blend_minmax", .blend = true,
		  .eq = EQ_SEP(ARIEL_BLEND_ONE, ARIEL_BLEND_FUNC_MAX, ARIEL_BLEND_ONE, ARIEL_BLEND_ONE, ARIEL_BLEND_FUNC_MIN,
			       ARIEL_BLEND_ONE), .word = 0x61410161u },
		{ .name = "the constant color and alpha in all four factors", .ref = "blend_const", .blend = true,
		  .eq = EQ_SEP(ARIEL_BLEND_CONSTANT_COLOR, A, ARIEL_BLEND_ONE_MINUS_CONSTANT_ALPHA, ARIEL_BLEND_CONSTANT_ALPHA, A,
			       ARIEL_BLEND_ONE_MINUS_CONSTANT_COLOR), .word = 0x6E13140Du },
		{ .name = "SRC_ALPHA_SATURATE, ONE; alpha ONE, ZERO", .ref = "blend_srcsat", .blend = true,
		  .eq = EQ_SEP(ARIEL_BLEND_SRC_ALPHA_SATURATE, A, ARIEL_BLEND_ONE, ARIEL_BLEND_ONE, A, ARIEL_BLEND_ZERO),
		  .word = 0x6001010Au },
		/* RADV: alpha SUBTRACT(src * DST_ALPHA, dst * ZERO) rewritten as REVERSE_SUBTRACT(src * ZERO,
		 * dst * SRC_ALPHA) (radv_blend_remove_dst()): ALPHA_SRCBLEND 0, ALPHA_COMB_FCN 4, ALPHA_DESTBLEND 4 */
		{ .name = "REVERSE_SUBTRACT(DST_COLOR, SRC_COLOR); alpha SUBTRACT(DST_ALPHA, ZERO), as given",
		  .ref = "blend_revsub", .blend = true,
		  .eq = EQ_SEP(ARIEL_BLEND_DST_COLOR, ARIEL_BLEND_FUNC_REVERSE_SUBTRACT, ARIEL_BLEND_SRC_COLOR,
			       ARIEL_BLEND_DST_ALPHA, ARIEL_BLEND_FUNC_SUBTRACT, ARIEL_BLEND_ZERO), .word = 0x60260288u,
		  .nextra = 1,
		  .extra = { { R_CB_BLEND0_CONTROL, 0x64800288u, 0x60260288u,
			       "the alpha equation as the game gives it; RADV commutes func(src * DST, dst * 0) into "
			       "func(src * 0, dst * SRC) (radv_blend_remove_dst(), the same result)" } } },
		{ .name = "alpha, write mask RGB (0x7)", .ref = "blend_alpha_mask7", .blend = true, .eq = EQ_ALPHA,
		  .word = 0x65010504u, .has_mask = true, .mask = 0x7u },
		{ .name = "no blending, write mask RG (0x3)", .ref = "blend_mask3", .blend = false, .has_mask = true,
		  .mask = 0x3u, .ps_dropped = 2 },
		{ .name = "no blending, write mask 0", .ref = "blend_mask0", .blend = false, .has_mask = true, .mask = 0,
		  .ps_dropped = 4, .nextra = 3,
		  /* RADV also picks a larger bin size (PA_SC_BINNER_CNTL_0 0x19FC0240) when the pipeline writes
		   * no color; ours is the PS5's binner-off word in every case (the general rule above) */
		  .extra = { { R_CB_SHADER_MASK, 0x00000000u, 0x0000000Fu,
			       "the PS still exports its color: set_render_target_mask() writes CB_TARGET_MASK only" },
			     { R_SPI_SHADER_Z_FORMAT + 4, 0x00000000u, 0x00000004u,
			       "SPI_SHADER_COL_FORMAT, the same: the export format stays FP16_ABGR" },
			     { 0x28808u, 0x00CC0000u, 0x00CC0010u,
			       "CB_COLOR_CONTROL stays CB_NORMAL (RADV: CB_DISABLE with no component written)" } } },
		{ .name = "alpha into a B8G8R8A8 target", .ref = "blend_alpha_bgra", .blend = true, .eq = EQ_ALPHA,
		  .word = 0x65010504u, .bgra = true },
		{ .name = "alpha with the default NGG blob (64 per subgroup, CU mode)", .ref = "blend_alpha", .blend = true,
		  .eq = EQ_ALPHA, .word = 0x65010504u, .def_blob = true },
	};
	enum { N_CASE = sizeof k_case / sizeof k_case[0] };
	static uint32_t ib[N_CASE][8192];
	int n[N_CASE];
	struct result cr;
	g_ngg = true;
	g_user_meaning.why = NULL;
	for (unsigned c = 0; c < N_CASE; c++) {
		struct ariel_blend_control bc;
		const bool built = !k_case[c].blend || (blend_build(&bc, &k_case[c].eq) && bc.cb_blend_control == k_case[c].word);
		const struct blend_rec br = { .bc = k_case[c].blend ? &bc : NULL, .color = k_case[c].blend,
					      .has_mask = k_case[c].has_mask, .mask = k_case[c].mask };
		struct ariel_cmdbuf cb;
		struct ariel_alloc m = { .va = 0x200000, .cpu = ib[c], .size = sizeof ib[c] };
		ariel_cmd_begin(&cb, &m);
		n[c] = record_blend(&cb, g, k_case[c].def_blob ? &vs_def : &vs_radv, &ps, k_case[c].bgra ? rtb : rt, &br);
		g_nextra = k_case[c].nextra;
		for (unsigned i = 0; i < g_nextra; i++) {
			g_extra[i].addr = k_case[c].extra[i].addr;
			g_extra[i].radv = k_case[c].extra[i].radv;
			g_extra[i].ours = k_case[c].extra[i].ours;
			g_extra[i].why = k_case[c].extra[i].why;
		}
		g_ps_dropped = k_case[c].ps_dropped;
		bool ran = built && n[c] > 0 && load_ref(&g_radv_z, refdir, k_case[c].ref) && run(&g_ctl, ib[c], (unsigned)n[c]);
		if (ran)
			compare(&cr, c == 0, &g_radv_z, &g_ctl);
		/* the blend word really is in both: RADV's written, ours written, the hand value */
		const unsigned bi = (R_CB_BLEND0_CONTROL - ARIEL_CONTEXT_REG_BASE) / 4;
		const bool word = !k_case[c].blend ||
				  (ran && g_ctl.ctx_st[bi] == WRITTEN && g_ctl.ctx[bi] == k_case[c].word &&
				   g_radv_z.ctx_st[bi] == WRITTEN && (k_case[c].nextra || g_radv_z.ctx[bi] == k_case[c].word));
		check(ran && word && !cr.unexpected && cr.sx == ARIEL_BLEND_SLOTS && cr.extra == k_case[c].nextra &&
		      cr.ps5 == (k_case[c].def_blob ? 4u : 0u) && cr.binner == 1,
		      "blend %s: CB_BLEND0_CONTROL 0x%08x; %u registers equal, %u expected differences (%u SX_MRTn_BLEND_OPT, "
		      "%u of this case, %u the PS5's NGG choices, %u the PS5's binner), %u unexpected%s%s", k_case[c].name,
		      k_case[c].blend ? bc.cb_blend_control : 0u, ran ? cr.same : 0, ran ? cr.expected : 0, ran ? cr.sx : 0,
		      ran ? cr.extra : 0, ran ? cr.ps5 : 0, ran ? cr.binner : 0, ran ? cr.unexpected : 0,
		      ran && cr.unexpected ? "; first: " : "",
		      ran && cr.unexpected ? cr.first : (built ? "" : "  (the object's word is not the hand value)"));
		g_nextra = 0;
		g_ps_dropped = 0;
	}

	/* ---- controls, each must be seen ---- */
	static uint32_t t[8192];
	/* the binner rule sees only the PS5's word: ours changed to RADV's disabled form (0x10040123,
	 * radv_get_disabled_binning_state() on GFX10) is an unexpected difference */
	if (n[0] > 0 && load_ref(&g_radv_z, refdir, "blend_alpha") && run(&g_ctl, ib[0], (unsigned)n[0])) {
		const unsigned bi = (R_PA_SC_BINNER_CNTL_0 - ARIEL_CONTEXT_REG_BASE) / 4;
		struct result c1, c2;
		compare(&c1, false, &g_radv_z, &g_ctl);
		const bool written = g_ctl.ctx_st[bi] == WRITTEN && g_ctl.ctx[bi] == 0x00000002u;
		g_ctl.ctx[bi] = 0x10040123u;
		compare(&c2, false, &g_radv_z, &g_ctl);
		check(written && c1.binner == 1 && !c1.unexpected && c2.binner == 0 && c2.unexpected == 1 &&
		      strstr(c2.first, "PA_SC_BINNER_CNTL_0"),
		      "control: PA_SC_BINNER_CNTL_0 written 0x2 (%s), the PS5's binner counted %u; as 0x10040123 it is %u "
		      "unexpected difference%s%s", written ? "yes" : "NO", c1.binner, c2.unexpected,
		      c2.unexpected ? ": " : "", c2.unexpected ? c2.first : "");
	}
	/* on the alpha IB against RADV's alpha */
	if (n[0] > 0 && load_ref(&g_radv_z, refdir, "blend_alpha")) {
		static const struct {
			const char *what;
			uint32_t reg, x;
		} pk[] = {
			{ "the source factor SRC_ALPHA -> ONE_MINUS_SRC_ALPHA", R_CB_BLEND0_CONTROL, 0x1u },
			{ "the color function ADD -> SUBTRACT", R_CB_BLEND0_CONTROL, 1u << 5 },
			{ "SEPARATE_ALPHA_BLEND dropped", R_CB_BLEND0_CONTROL, 1u << 29 },
			{ "ENABLE dropped", R_CB_BLEND0_CONTROL, 1u << 30 },
			{ "the blend color's green changed", R_CB_BLEND_RED + 4, 0x00400000u },
			{ "SX_MRT0_BLEND_OPT left at RADV's 'blending off' 0x06000600 (the state that does not blend)",
			  R_SX_MRT0_BLEND_OPT, 0x06000600u },
			{ "SX_MRT0_BLEND_OPT = RADV's own word for this blend, 0x01510154 (equal to RADV, still not 0)",
			  R_SX_MRT0_BLEND_OPT, 0x01510154u },
			{ "SX_MRT5_BLEND_OPT 0x06000600 (a slot with no target bound)", R_SX_MRT0_BLEND_OPT + 20, 0x06000600u },
		};
		for (unsigned k = 0; k < sizeof pk / sizeof pk[0]; k++) {
			memcpy(t, ib[0], (size_t)n[0] * 4);
			bool seen = poke_last(t, (unsigned)n[0], pk[k].reg, ARIEL_CONTEXT_REG_BASE, PM4_OP_SET_CONTEXT_REG, pk[k].x) &&
				    run(&g_ctl, t, (unsigned)n[0]);
			if (seen) {
				compare(&cr, false, &g_radv_z, &g_ctl);
				seen = cr.unexpected > 0;
			}
			check(seen, "control: blend alpha, %s -> %u unexpected (first: %s)", pk[k].what, seen ? cr.unexpected : 0,
			      seen ? cr.first : "-");
		}
		/* recorded differently */
		struct ariel_blend_control bc;
		blend_build(&bc, &eq_alpha);
		static const struct {
			const char *what;
			struct blend_rec br;
		} rc[] = {
			{ "the blend color not written", { .color = false } },
			{ "the blend control written to slot 1", { .slot = 1, .color = true } },
			{ "no blend control", { .color = true } },
		};
		for (unsigned k = 0; k < sizeof rc / sizeof rc[0]; k++) {
			struct blend_rec br = rc[k].br;
			br.bc = k == 2 ? NULL : &bc;
			struct ariel_cmdbuf cb;
			struct ariel_alloc m = { .va = 0x200000, .cpu = t, .size = sizeof t };
			ariel_cmd_begin(&cb, &m);
			int nn = record_blend(&cb, g, &vs_radv, &ps, rt, &br);
			bool seen = nn > 0 && run(&g_ctl, t, (unsigned)nn);
			if (seen) {
				compare(&cr, false, &g_radv_z, &g_ctl);
				seen = cr.unexpected > 0;
			}
			check(seen, "control: blend alpha, %s -> %u unexpected (first: %s)", rc[k].what, seen ? cr.unexpected : 0,
			      seen ? cr.first : "-");
		}
	} else {
		check(false, "blend controls: the alpha IB or RADV's reference is missing");
	}
	/* the mask in the wrong slot, against RADV's alpha + mask 7 */
	if (load_ref(&g_radv_z, refdir, "blend_alpha_mask7")) {
		struct ariel_blend_control bc;
		blend_build(&bc, &eq_alpha);
		const struct blend_rec br = { .bc = &bc, .color = true, .has_mask = true, .mask = 0x7u << 4 };
		struct ariel_cmdbuf cb;
		struct ariel_alloc m = { .va = 0x200000, .cpu = t, .size = sizeof t };
		ariel_cmd_begin(&cb, &m);
		int nn = record_blend(&cb, g, &vs_radv, &ps, rt, &br);
		bool seen = nn > 0 && run(&g_ctl, t, (unsigned)nn);
		if (seen) {
			compare(&cr, false, &g_radv_z, &g_ctl);
			seen = cr.unexpected > 0 && strstr(cr.first, "CB_TARGET_MASK");
		}
		check(seen, "control: the write mask 0x7 in slot 1's bits -> %u unexpected (first: %s)", seen ? cr.unexpected : 0,
		      seen ? cr.first : "-");
	}
	/* the cases with their own expected lists, compared without them */
	for (unsigned c = 0; c < N_CASE; c++) {
		if (!k_case[c].nextra && !k_case[c].ps_dropped)
			continue;
		bool seen = n[c] > 0 && load_ref(&g_radv_z, refdir, k_case[c].ref) && run(&g_ctl, ib[c], (unsigned)n[c]);
		if (seen) {
			compare(&cr, false, &g_radv_z, &g_ctl);         /* g_nextra 0, g_ps_dropped 0 */
			seen = cr.unexpected > 0;
		}
		check(seen, "control: blend %s compared without its own expected list -> %u unexpected (first: %s)",
		      k_case[c].ref, seen ? cr.unexpected : 0, seen ? cr.first : "-");
	}
	/* the default state alone: a draw without blending whose SX_MRT0 is RADV's value equals RADV in
	 * that register and must still fail (this is the state in which a PS5 command buffer's blend does
	 * nothing) */
	if (load_ref(&g_radv_z, refdir, "ngg_tri_nonggc")) {
		const struct blend_rec none = { 0 };
		struct ariel_cmdbuf cb;
		struct ariel_alloc m = { .va = 0x200000, .cpu = t, .size = sizeof t };
		ariel_cmd_begin(&cb, &m);
		int nn = record_blend(&cb, g, &vs_radv, &ps, rt, &none);
		bool base = nn > 0 && run(&g_ctl, t, (unsigned)nn);
		if (base) {
			compare(&cr, false, &g_radv_z, &g_ctl);
			base = !cr.unexpected && cr.sx == ARIEL_BLEND_SLOTS;
		}
		bool seen = base && poke_last(t, (unsigned)nn, R_SX_MRT0_BLEND_OPT, ARIEL_CONTEXT_REG_BASE, PM4_OP_SET_CONTEXT_REG,
					      0x06000600u) && run(&g_ctl, t, (unsigned)nn);
		if (seen) {
			compare(&cr, false, &g_radv_z, &g_ctl);
			seen = cr.unexpected == 1 && strstr(cr.first, "sx") && cr.sx == ARIEL_BLEND_SLOTS - 1;
		}
		check(base && seen,
		      "control: the triangle without blending is RADV's with the 8 SX differences; with SX_MRT0_BLEND_OPT at "
		      "RADV's 0x06000600 the register equals RADV's and the comparison still fails: %u unexpected (%s)",
		      seen ? cr.unexpected : 0, seen ? cr.first : "-");
	}
	g_ngg = false;
}

/* ------------------------------------------------------------------ 11. HTILE */

/* sdk/PROPOSAL-htile.md step 1: the NGG depth triangle (RADV's configuration, as ngg_tri_depth_nonggc)
 * with HTILE against RADV's default-HTILE references. RADV's metadata reads are resolved by the
 * model (COND_EXEC, LOAD_CONTEXT_REG_INDEX on the dwords its own WRITE_DATA set), so the state is the
 * one the GPU sees. RADV fills the HTILE with a compute shader: its value is in COMPUTE_USER_DATA
 * (TC: radv_meta_clear.c clear_htile_mask(): USER_DATA_2/3 = va, 4 = value & mask, 5 = ~mask, the
 * bits it keeps; depth-only: the buffer fill, USER_DATA_5 = the value); ours is a CP DMA fill. */
#define R_DB_HTILE_DATA_BASE_HI_ 0x28078u
static uint32_t ctxv(const struct model *m, uint32_t reg)
{
	return m->ctx[(reg - ARIEL_CONTEXT_REG_BASE) / 4];
}
static uint32_t shv(const struct model *m, uint32_t reg)
{
	return m->sh[(reg - ARIEL_SH_REG_BASE) / 4];
}

/* ours: before each HTILE fill a FLUSH_AND_INV_DB_META and a WAIT_REG_MEM since the previous
 * fill (or the start); after the last fill a FLUSH_AND_INV_DB_META before the draw ([M-SYNC]) */
static bool htile_sync_ok(const struct model *m, uint64_t hva, unsigned *nh)
{
	int prev = -1, last = -1;
	*nh = 0;
	for (unsigned f = 0; f < m->nfill; f++) {
		if (m->fill[f].va != hva)
			continue;
		bool meta = false, wait = false;
		for (unsigned k = 0; k < m->nmeta; k++)
			meta |= m->meta_at[k] > prev && m->meta_at[k] < m->fill[f].at;
		for (unsigned k = 0; k < m->nwait; k++)
			wait |= m->wait_at[k] > prev && m->wait_at[k] < m->fill[f].at;
		if (!meta || !wait)
			return false;
		prev = last = m->fill[f].at;
		(*nh)++;
	}
	bool after = false;
	for (unsigned k = 0; k < m->nmeta; k++)
		after |= m->meta_at[k] > last;
	return *nh && after;
}

static int record_htile(struct ariel_cmdbuf *cb, const struct ariel_gfx_device *g, const struct ariel_vs *vs,
			const struct ariel_ps *ps, const struct ariel_color_target *rt,
			const struct ariel_depth_target *dt, const struct ariel_depth_control *dc, bool clear, float z)
{
	/* RADV: the layout transition (HTILE init), then loadOp CLEAR's fast clear, then the draw */
	bool ok = ariel_cmd_init_depth_htile(cb, dt);
	if (clear)
		ok &= ariel_cmd_clear_depth_target(cb, dt, z);
	if (!ok)
		return -1;
	return record_depth(cb, g, vs, ps, rt, dt, dc, ZCTL_NONE);
}

static void test_htile(const struct ariel_gfx_device *g, const struct ariel_color_target *rt, const uint32_t *vblob,
		       size_t vsize, const uint32_t *ps_blob, size_t ps_size, const char *refdir)
{
	char err[256] = "";
	struct ariel_shader_blob pb;
	struct ariel_ps ps;
	struct ariel_vs vs;
	if (ariel_shader_blob_parse(ps_blob, ps_size, &pb, err, sizeof err) ||
	    ariel_ps_init(&ps, &pb.gfx, RADV_PS_VA, err, sizeof err) || !ngg_vs_init(&vs, g, vblob, vsize, err, sizeof err)) {
		check(false, "HTILE: shaders: %s", err);
		return;
	}
	static const struct {
		const char *ref, *what;
		uint32_t mode, fmt;
		float clear_depth;
		bool clear;
		bool depth_clear_expected;      /* RADV's DB_DEPTH_CLEAR is its never-written metadata (0) */
	} k[] = {
		{ "htile_tc", "TC, loadOp LOAD", ARIEL_HTILE_TEXTURE, ARIEL_DEPTH_D32_FLOAT, 1.0f, false, true },
		{ "htile_tc_clear1", "TC, fast clear 1.0", ARIEL_HTILE_TEXTURE, ARIEL_DEPTH_D32_FLOAT, 1.0f, true, false },
		{ "htile_tc_clear0", "TC, fast clear 0.0 (ZRANGE_PRECISION 0)", ARIEL_HTILE_TEXTURE, ARIEL_DEPTH_D32_FLOAT,
		  0.0f, true, false },
		{ "htile_do", "depth-only, loadOp LOAD", ARIEL_HTILE_DEPTH_ONLY, ARIEL_DEPTH_D32_FLOAT, 0.0f, false, false },
		{ "htile_do_clear05", "depth-only, fast clear 0.5", ARIEL_HTILE_DEPTH_ONLY, ARIEL_DEPTH_D32_FLOAT, 0.5f, true,
		  false },
		{ "htile_tc16", "D16 TC, loadOp LOAD", ARIEL_HTILE_TEXTURE, ARIEL_DEPTH_D16_UNORM, 1.0f, false, true },
	};
	struct ariel_depth_control dc;
	ariel_depth_control_init(&dc, true, true, ARIEL_COMPARE_LESS);
	static uint32_t ib[16384], ctl[16384];
	struct result cr;
	g_ngg = true;
	for (unsigned c = 0; c < sizeof k / sizeof k[0]; c++) {
		if (!load_ref(&g_radv_z, refdir, k[c].ref)) {
			check(false, "HTILE %s: RADV reference %s not loaded", k[c].what, k[c].ref);
			continue;
		}
		/* RADV's addresses: the depth surface and the HTILE right after it */
		const uint64_t hva = VA_CANON((uint64_t)ctxv(&g_radv_z, R_DB_HTILE_DATA_BASE_HI_) << 40 |
					      (uint64_t)ctxv(&g_radv_z, R_DB_HTILE_DATA_BASE) << 8);
		struct ariel_depth_target_desc zd = { .va = VA_CANON((0x80ull << 40) | (0x0100e000ull << 8)), .width = RT_W,
						      .height = RT_H, .format = k[c].fmt, .htile = k[c].mode, .htile_va = hva,
						      .clear_depth = k[c].clear_depth };
		struct ariel_depth_target dt;
		if (ariel_depth_target_init(&dt, &zd, err, sizeof err)) {
			check(false, "HTILE %s: target: %s", k[c].what, err);
			continue;
		}
		struct ariel_cmdbuf cb;
		struct ariel_alloc m = { .va = 0x200000, .cpu = ib, .size = sizeof ib };
		ariel_cmd_begin(&cb, &m);
		int n = record_htile(&cb, g, &vs, &ps, rt, &dt, &dc, k[c].clear, k[c].clear_depth);
		g_nextra = 0;
		if (k[c].depth_clear_expected)
			g_extra[g_nextra++] = (typeof(g_extra[0])){ R_DB_DEPTH_CLEAR, 0u, dt.db_depth_clear,
				"DB_DEPTH_CLEAR: RADV's is its clear-value metadata before any clear (0, loaded by "
				"LOAD_CONTEXT_REG_INDEX); ours the target's fixed fast-clear value. No tile is in the "
				"cleared state, so neither is used (PROPOSAL 4A)" };
		bool ran = n > 0 && run(&g_ctl, ib, (unsigned)n);
		if (ran)
			compare(&cr, false, &g_radv_z, &g_ctl);
		check(ran && !cr.unexpected && cr.extra == g_nextra,
		      "HTILE %s: %u registers equal, %u expected differences (%u of this case), %u unexpected%s%s; RADV's "
		      "COND_EXEC run %u / skipped %u, %u register load(s)", k[c].what, ran ? cr.same : 0,
		      ran ? cr.expected : 0, ran ? cr.extra : 0, ran ? cr.unexpected : 0,
		      ran && cr.unexpected ? "; first: " : "", ran && cr.unexpected ? cr.first : "", g_radv_z.cond_run,
		      g_radv_z.cond_skipped, g_radv_z.loads);
		if (!ran)
			continue;
		/* the HTILE words: ours (the last fill of the HTILE, over exactly addrlib's bytes) against
		 * RADV's last fill dispatch, at the same address */
		const bool tc = k[c].mode == ARIEL_HTILE_TEXTURE;
		const uint64_t rva = shv(&g_radv_z, R_COMPUTE_USER_DATA_0 + 8) |
				     (uint64_t)shv(&g_radv_z, R_COMPUTE_USER_DATA_0 + 12) << 32;
		const uint32_t rval = shv(&g_radv_z, R_COMPUTE_USER_DATA_0 + (tc ? 16 : 20));
		const uint32_t keep = tc ? shv(&g_radv_z, R_COMPUTE_USER_DATA_0 + 20) : 0;
		int lf = -1;
		for (unsigned f = 0; f < g_ctl.nfill; f++)
			if (g_ctl.fill[f].va == hva)
				lf = (int)f;
		const uint32_t ours = lf >= 0 ? g_ctl.fill[lf].v : 0;
		const uint32_t want = k[c].clear ? dt.htile_clear_word : dt.htile_init_word;
		check(lf >= 0 && rva == hva && g_ctl.fill[lf].bytes == dt.htile_bytes && ours == want &&
		      (ours & ~keep) == rval,
		      "HTILE %s: the fill word 0x%08x over %llu bytes at RADV's HTILE address; RADV's value 0x%08x%s%s",
		      k[c].what, ours, lf >= 0 ? (unsigned long long)g_ctl.fill[lf].bytes : 0ull, rval,
		      keep ? " with these bits kept: " : "", keep ? (keep == 0x3F0u ? "0x3f0 (sr0, sr1, smem: ours writes "
		      "RADV's own full Z/S word, no stencil)" : "?") : "");
		unsigned nh = 0;
		const bool sync = htile_sync_ok(&g_ctl, hva, &nh);
		check(sync && nh == (k[c].clear ? 2u : 1u), "HTILE %s: %u fill(s) of the HTILE (the init%s), each after "
		      "FLUSH_AND_INV_DB_META and a WAIT_REG_MEM, FLUSH_AND_INV_DB_META after the last (RADV's sequence)",
		      k[c].what, nh, k[c].clear ? " and the fast clear" : "");
		if (c == 1) {
			/* the RELEASE_MEM of the DB wait, dword by dword against RADV's (the board hung with the
			 * frame fence's form of it, run 20261105-195126-phase3-htilediag): the first
			 * FLUSH_AND_INV_DB_DATA_TS one in each IB, its event / GCR / cache policy dword and its
			 * DATA_SEL / INT_SEL / DST_SEL dword */
			uint32_t want[2] = { 0, 0 }, got[2] = { 0, 0 };
			unsigned nm = 0;
			char path[512];
			snprintf(path, sizeof path, "%s/%s_main.hex", refdir, k[c].ref);
			uint32_t *q = read_words(path, &nm);
			const uint32_t *ibs[2] = { q, ib };
			const unsigned ns[2] = { q ? nm : 0, (unsigned)n };
			uint32_t *out[2] = { want, got };
			for (unsigned s = 0; s < 2; s++)
				for (unsigned i = 0; i < ns[s];) {
					unsigned cnt = (ibs[s][i] >> 16) & 0x3FFFu, op = (ibs[s][i] >> 8) & 0xFFu;
					if (op == PM4_OP_RELEASE_MEM && (ibs[s][i + 1] & 0x3Fu) == ARIEL_EVENT_FLUSH_AND_INV_DB_DATA_TS) {
						out[s][0] = ibs[s][i + 1];
						out[s][1] = ibs[s][i + 2];
						break;
					}
					i += 1 + (cnt == 0x3FFFu ? 0 : cnt + 1);
				}
			free(q);
			/* GCR [23:12] compared apart: RADV's first wait (before its compute init) has 0x400 (SEQ),
			 * its wait before the clear 0x40f (SEQ | GL1_INV | GLV_INV | GLM_INV | GLM_WB, for its
			 * shader's reads); ours is 0x40f for both */
			const uint32_t gcr_mask = 0xFFFu << 12;
			check(want[0] && (want[0] & ~gcr_mask) == (got[0] & ~gcr_mask) && want[1] == got[1] &&
			      ((got[0] >> 12) & 0xFFFu) == 0x40fu,
			      "HTILE %s: the DB wait's RELEASE_MEM = RADV's: 0x%08x 0x%08x (RADV's first 0x%08x 0x%08x; GCR ours "
			      "0x40f = RADV's before its clear)", k[c].what, got[0], got[1], want[0], want[1]);
			/* control: the frame fence's form of the same packet (CACHE_POLICY 3, INT_SEL 0), the one
			 * that hung, fails the same comparison */
			const uint32_t old1 = (got[0] & ~(3u << 25)) | RELEASE_MEM_CACHE_POLICY(3), old2 = got[1] & ~(7u << 24);
			check((want[0] & ~gcr_mask) != (old1 & ~gcr_mask) && want[1] != old2,
			      "control: the frame fence's form 0x%08x 0x%08x differs from RADV's in both dwords", old1, old2);
			/* control: the last WAIT_REG_MEM (before the fast clear) made a NOP of the same length */
			memcpy(ctl, ib, (size_t)n * 4);
			int at = -1;
			for (unsigned i = 0; i < (unsigned)n;) {
				unsigned cnt = (ctl[i] >> 16) & 0x3FFFu, op = (ctl[i] >> 8) & 0xFFu;
				if (op == PM4_OP_WAIT_REG_MEM)
					at = (int)i;
				i += 1 + (cnt == 0x3FFFu ? 0 : cnt + 1);
			}
			unsigned nh2 = 0;
			bool seen = at >= 0;
			if (seen) {
				ctl[at] = PM4_PKT3(PM4_OP_NOP, (ctl[at] >> 16) & 0x3FFFu);
				seen = run(&g_ctl, ctl, (unsigned)n) && !htile_sync_ok(&g_ctl, hva, &nh2);
			}
			check(seen, "control: HTILE %s with the wait before the fast clear removed: the sequence check fails",
			      k[c].what);
		}

		/* ---- controls, each must be seen ---- */
		if (c == 1 || c == 2 || c == 4) {
			const struct {
				const char *what;
				uint32_t reg, x;
			} pk[] = {
				{ "TILE_SURFACE_ENABLE dropped", R_DB_Z_INFO, DB_Z_INFO_TILE_SURFACE_ENABLE },
				{ "ZRANGE_PRECISION inverted", R_DB_Z_INFO, DB_Z_INFO_ZRANGE_PRECISION },
				{ "TILE_STENCIL_DISABLE flipped", R_DB_Z_INFO + 4, DB_STENCIL_INFO_TILE_STENCIL_DISABLE },
				{ "DB_DEPTH_CLEAR != the fast-clear value", R_DB_DEPTH_CLEAR, 0x00400000u },
			};
			for (unsigned p = 0; p < sizeof pk / sizeof pk[0]; p++) {
				memcpy(ctl, ib, (size_t)n * 4);
				bool seen = poke_last(ctl, (unsigned)n, pk[p].reg, ARIEL_CONTEXT_REG_BASE, PM4_OP_SET_CONTEXT_REG,
						      pk[p].x) && run(&g_ctl, ctl, (unsigned)n);
				if (seen) {
					compare(&cr, false, &g_radv_z, &g_ctl);
					seen = cr.unexpected > 0;
				}
				check(seen, "control: HTILE %s, %s -> %u unexpected (first: %s)", k[c].what, pk[p].what,
				      seen ? cr.unexpected : 0, seen ? cr.first : "-");
			}
		}
	}
	/* control: the other encoding's clear word in a TC target is not RADV's value */
	{
		struct ariel_depth_target_desc zd = { .va = VA_CANON((0x80ull << 40) | (0x0100e000ull << 8)), .width = RT_W,
						      .height = RT_H, .format = ARIEL_DEPTH_D32_FLOAT,
						      .htile = ARIEL_HTILE_DEPTH_ONLY, .htile_va = 0x100000000ull,
						      .clear_depth = 1.0f };
		struct ariel_depth_target dz;
		bool seen = !ariel_depth_target_init(&dz, &zd, NULL, 0) && load_ref(&g_radv_z, refdir, "htile_tc_clear1") &&
			    (dz.htile_clear_word & ~shv(&g_radv_z, R_COMPUTE_USER_DATA_0 + 20)) !=
				    shv(&g_radv_z, R_COMPUTE_USER_DATA_0 + 16);
		check(seen, "control: the Z-only clear word 0x%08x against RADV's TC clear 1.0 is seen", dz.htile_clear_word);
	}
	/* control: the model without COND_EXEC (every conditional write applied, as reg_diff.py shows
	 * it) makes RADV's TC LOAD state differ from ours in DB_Z_INFO */
	{
		bool seen = false;
		unsigned np = 0, nm = 0;
		char path[512];
		snprintf(path, sizeof path, "%s/htile_tc_main.hex", refdir);
		uint32_t *q = read_words(path, &nm);
		snprintf(path, sizeof path, "%s/htile_tc_preamble.hex", refdir);
		uint32_t *p = read_words(path, &np);
		if (p && q) {
			/* the COND_EXEC replaced by NOPs of the same length: its write always applies */
			for (unsigned i = 0; i < nm;) {
				unsigned cnt = (q[i] >> 16) & 0x3FFFu, op = (q[i] >> 8) & 0xFFu, body = cnt == 0x3FFFu ? 0 : cnt + 1;
				if (op == 0x22u)
					q[i] = PM4_PKT3(PM4_OP_NOP, cnt);
				i += 1 + body;
			}
			char e[160];
			model_init(&g_radv_z);
			if (!replay(&g_radv_z, p, np, e, sizeof e) && !replay(&g_radv_z, q, nm, e, sizeof e))
				seen = (ctxv(&g_radv_z, R_DB_Z_INFO) & DB_Z_INFO_ZRANGE_PRECISION) == 0;
		}
		free(p);
		free(q);
		check(seen, "control: RADV's TC LOAD state with its COND_EXEC ignored has ZRANGE_PRECISION 0 (what "
		      "reg_diff.py shows; the GPU skips that write): the model's COND_EXEC is what keeps it 1");
	}
	g_nextra = 0;
	g_ngg = false;
}

/* ------------------------------------------------------------------ 12. instanced draws */
/* sdk/PROPOSAL-instancing.md step 3: the NGG cube with ariel_cmd_set_num_instances() and
 * ariel_cmd_set_start_instance() against RADV's vkCmdDrawIndexed(36, N, 0, 0, F) on the drm-shim
 * (tests/perf/radv_ref/inst_*: tools/radv_draw_ref make instancing). Blobs: cube_vs (NGG, from the
 * section 9 set), cube_inst_vs (a per-instance attribute, binding 1) and cube_iid_vs
 * (gl_InstanceIndex), each in RADV's configuration and the default. The model compares the
 * registers and the NUM_INSTANCES the draw sees (compare(): "instances"). */
static void test_inst(const struct ariel_gfx_device *g, const struct ariel_color_target *rt,
		      const uint32_t *cube_radv, size_t cube_radv_size, const uint32_t inst_blob[2][2][4096],
		      const size_t inst_size[2][2], const uint32_t *tps_blob, size_t tps_size, const char *refdir4)
{
	char err[256] = "";
	struct ariel_shader_blob pb;
	struct ariel_ps tps, tps13;
	struct ariel_vs cube, vs[2][2];         /* [shader: inst, iid][config: RADV's, default] */
	/* the PS code where RADV's shader arena put it: PGM_LO_PS 0x12 after the 284-byte VS of the cube
	 * and cube_inst, 0x13 after cube_iid's 312 bytes (tests/perf/radv_ref/inst_iid_n4_diff.txt) */
	bool ok = !ariel_shader_blob_parse(tps_blob, tps_size, &pb, err, sizeof err) &&
		  !ariel_ps_init(&tps, &pb.gfx, RADV_PS_VA, err, sizeof err) &&
		  !ariel_ps_init(&tps13, &pb.gfx, RADV_PS_VA + 0x100, err, sizeof err) &&
		  ngg_vs_init(&cube, g, cube_radv, cube_radv_size, err, sizeof err);
	for (unsigned s = 0; s < 2 && ok; s++)
		for (unsigned c = 0; c < 2 && ok; c++)
			ok = ngg_vs_init(&vs[s][c], g, inst_blob[s][c], inst_size[s][c], err, sizeof err);
	check(ok, "instancing: cube_vs, cube_inst_vs and cube_iid_vs (both configurations) loaded%s%s", ok ? "" : ": ",
	      ok ? "" : err);
	if (!ok)
		return;
	/* the blobs: RSRC2_GS = RADV's 0x0003000a (USER_SGPR 5, ES_VGPR_COMP_CNT 3: v8 = InstanceID); the
	 * start instance at s10 = USER_DATA_GS_2, after the base vertex (s9), the table at GS_3 */
	bool lay = true;
	for (unsigned s = 0; s < 2; s++)
		for (unsigned c = 0; c < 2; c++)
			lay &= vs[s][c].rsrc2 == 0x0003000au && vs[s][c].vertex_offset_sgpr == 1 &&
			       vs[s][c].start_instance_sgpr == 2 && vs[s][c].ngg_lds_layout_sgpr == 4;
	lay &= cube.start_instance_sgpr < 0;
	check(lay && (vs[0][0].vi.attrib[2] & ARIEL_VS_ATTRIB_INSTANCE) && !(vs[0][0].vi.attrib[0] & ARIEL_VS_ATTRIB_INSTANCE) &&
	      vs[0][0].vi.num_bindings == 2 && vs[0][0].vi.stride[1] == 16 && vs[1][0].vi.num_bindings == 1,
	      "instancing blobs: RSRC2_GS 0x%08x (RADV 0x0003000a), s9 VERTEX_OFFSET, s10 START_INSTANCE, s12 NGG_LDS_LAYOUT; "
	      "cube_inst location 2 per instance (bit 26) from binding 1 (stride 16); cube_vs has no START_INSTANCE",
	      vs[0][0].rsrc2);

	struct ariel_depth_target dtc;
	struct ariel_depth_target_desc cd = { .va = CUBE_DS_VA, .width = RT_W, .height = RT_H, .format = ARIEL_DEPTH_D32_FLOAT };
	if (ariel_depth_target_init(&dtc, &cd, err, sizeof err)) {
		check(false, "instancing: depth target: %s", err);
		return;
	}
	static const char *const k_cfg[2] = { "RADV's configuration", "the default (the PS5's)" };
	struct inst_case {
		const char *ref, *what;
		int shader;                     /* -1 cube_vs (RADV's configuration only), 0 inst, 1 iid */
		unsigned instances, first;
	};
	static const struct inst_case k_case[] = {
		{ "inst_cube_n4", "the cube VS, 4 instances", -1, 4, 0 },
		{ "inst_attr_n4", "a per-instance attribute, 4 instances", 0, 4, 0 },
		{ "inst_attr_n4_f7", "a per-instance attribute, 4 instances from 7", 0, 4, 7 },
		{ "inst_attr_n1000", "a per-instance attribute, 1000 instances", 0, 1000, 0 },
		{ "inst_iid_n4", "gl_InstanceIndex, 4 instances", 1, 4, 0 },
		{ "inst_iid_n4_f7", "gl_InstanceIndex, 4 instances from 7", 1, 4, 7 },
	};
	static uint32_t ib[16384];
	struct result cr;
	g_ngg = true;
	for (unsigned k = 0; k < sizeof k_case / sizeof k_case[0]; k++)
		for (unsigned c = 0; c < (k_case[k].shader < 0 ? 1u : 2u); c++) {
			const struct ariel_vs *v = k_case[k].shader < 0 ? &cube : &vs[k_case[k].shader][c];
			struct cube_rec rec = { .cull = ARIEL_CULL_BACK, .front = ARIEL_FRONT_CCW, .index_bits = 16,
						.vs_table = CUBE_SET0 + CUBE_UBO_OFF, .instances = k_case[k].instances,
						.first_instance = k_case[k].first, .set_first = k_case[k].shader >= 0 };
			const struct ariel_ps *ps = k_case[k].shader == 1 ? &tps13 : &tps;
			struct ariel_ps_inputs in;
			ariel_ps_inputs_init(&in, v, ps);
			g_user_meaning.reg0 = R_SPI_SHADER_USER_DATA_GS_0;
			g_user_meaning.k = k_case[k].shader < 0 ? 2 : 3;
			g_user_meaning.delta = CUBE_UBO_OFF;
			g_user_meaning.why = "the VS's own table: its UBO at 0 = RADV's union set + 80 (binding 2's offset there)";
			int n = cube_ib(ib, g, v, ps, &in, rt, &dtc, &rec);
			bool ran = n > 0 && load_ref(&g_radv_z, refdir4, k_case[k].ref) && run(&g_ctl, ib, (unsigned)n);
			if (ran)
				compare(&cr, false, &g_radv_z, &g_ctl);
			unsigned nni = 0;
			if (ran)
				find_packet(ib, (unsigned)n, PM4_OP_NUM_INSTANCES, &nni);
			check(ran && !cr.unexpected && cr.ps5 == (c ? 4u : 0u) && nni == 1 &&
			      g_ctl.num_instances == k_case[k].instances,
			      "instancing, %s, %s: %u registers equal, %u expected differences (%u the PS5's choices), "
			      "%u unexpected; NUM_INSTANCES %u, one packet (%u)%s%s", k_case[k].what, k_cfg[c], ran ? cr.same : 0,
			      ran ? cr.expected : 0, ran ? cr.ps5 : 0, ran ? cr.unexpected : 0, ran ? g_ctl.num_instances : 0,
			      nni, ran && cr.unexpected ? "; first: " : "", ran && cr.unexpected ? cr.first : "");
		}

	/* ---- controls, each must be seen against RADV's reference ---- */
	struct ctl {
		const char *what, *ref;
		struct cube_rec rec;
		bool use_vo7;                   /* the start instance written into the base vertex instead */
	};
	const struct cube_rec b4 = { .cull = ARIEL_CULL_BACK, .front = ARIEL_FRONT_CCW, .index_bits = 16,
				     .vs_table = CUBE_SET0 + CUBE_UBO_OFF, .instances = 4, .set_first = true };
	struct ctl ctl[3] = {
		{ "no ariel_cmd_set_num_instances() (the draws' NUM_INSTANCES 1)", "inst_attr_n4", b4, false },
		{ "start instance 0", "inst_attr_n4_f7", b4, false },
		{ "7 written as the base vertex, start instance 0", "inst_attr_n4_f7", b4, true },
	};
	ctl[0].rec.instances = 0;
	ctl[2].rec.vertex_offset = 7;
	for (unsigned i = 0; i < 3; i++) {
		struct ariel_ps_inputs in;
		ariel_ps_inputs_init(&in, &vs[0][0], &tps);
		int n = cube_ib(ib, g, &vs[0][0], &tps, &in, rt, &dtc, &ctl[i].rec);
		bool seen = n > 0 && load_ref(&g_radv_z, refdir4, ctl[i].ref) && run(&g_ctl, ib, (unsigned)n);
		if (seen) {
			compare(&cr, false, &g_radv_z, &g_ctl);
			seen = cr.unexpected > 0;
		}
		check(seen, "control: %s against %s -> %u unexpected (first: %s)", ctl[i].what, ctl[i].ref,
		      seen ? cr.unexpected : 0, seen ? cr.first : "-");
	}
	/* the recorder's rules */
	{
		static uint32_t buf[4096];      /* room for the default state (the CLEAR_STATE case) */
		struct ariel_cmdbuf cb;
		struct ariel_alloc m = { .va = 0x200000, .cpu = buf, .size = sizeof buf };
		unsigned before_vs = 0;
		ariel_cmd_begin(&cb, &m);
		/* the primitive state's rules (sdk/PROPOSAL-prim-state.md, 4A): each refusal records nothing */
		struct ariel_prim_state pst, other;
		bool pinit = ariel_prim_state_init(&pst, &cube, ARIEL_PRIM_TRILIST) &&
			     !ariel_prim_state_init(&other, &cube, ARIEL_PRIM_TRILIST + 1);
		other = pst;
		other.vs_hw_stage ^= 1u;                /* built for the other hardware stage */
		bool p_novs = !ariel_cmd_set_prim_state(&cb, &pst) && cb.cdw == 0;
		bool p_nostate = ariel_cmd_set_vs(&cb, &cube) && (before_vs = cb.cdw, !ariel_cmd_draw_auto(&cb, 3)) &&
				 cb.cdw == before_vs;
		bool p_other = !ariel_cmd_set_prim_state(&cb, &other) && cb.cdw == before_vs &&
			       !ariel_cmd_draw_auto(&cb, 3) && cb.cdw == before_vs;
		/* the five registers, in order: VGT_SHADER_STAGES_EN, VGT_GS_OUT_PRIM_TYPE (context),
		 * GE_CNTL, GE_USER_VGPR_EN, VGT_PRIMITIVE_TYPE (uconfig, the last one with index 1) */
		bool p_set = ariel_cmd_set_prim_state(&cb, &pst) && cb.cdw == before_vs + 15 &&
			     buf[before_vs + 0] == PM4_PKT3(PM4_OP_SET_CONTEXT_REG, 1) &&
			     buf[before_vs + 1] == (R_VGT_SHADER_STAGES_EN - ARIEL_CONTEXT_REG_BASE) / 4 &&
			     buf[before_vs + 2] == pst.vgt_shader_stages_en &&
			     buf[before_vs + 4] == (R_VGT_GS_OUT_PRIM_TYPE - ARIEL_CONTEXT_REG_BASE) / 4 &&
			     buf[before_vs + 5] == VGT_GS_OUTPRIM_TRISTRIP &&
			     buf[before_vs + 7] == (R_GE_CNTL - ARIEL_UCONFIG_REG_BASE) / 4 &&
			     buf[before_vs + 10] == (R_GE_USER_VGPR_EN - ARIEL_UCONFIG_REG_BASE) / 4 && buf[before_vs + 11] == 0 &&
			     buf[before_vs + 12] == PM4_PKT3(PM4_OP_SET_UCONFIG_REG_INDEX, 1) &&
			     buf[before_vs + 13] == ((R_VGT_PRIMITIVE_TYPE - ARIEL_UCONFIG_REG_BASE) / 4 | 1u << 28) &&
			     buf[before_vs + 14] == ARIEL_PRIM_TRILIST;
		/* the draw alone: NUM_INSTANCES 1 + DRAW_INDEX_AUTO, no register */
		unsigned at = cb.cdw;
		bool p_draw = ariel_cmd_draw_auto(&cb, 3) && cb.cdw == at + 5 && buf[at] == PM4_PKT3(PM4_OP_NUM_INSTANCES, 0) &&
			      buf[at + 2] == PM4_PKT3(PM4_OP_DRAW_INDEX_AUTO, 1);
		/* CLEAR_STATE forgets it: after the default state a draw is refused until it is set again */
		at = cb.cdw;
		bool p_clear = ariel_cmd_gfx_default_state(&cb, g) && (at = cb.cdw, !ariel_cmd_draw_auto(&cb, 3)) && cb.cdw == at &&
			       ariel_cmd_set_prim_state(&cb, &pst) && ariel_cmd_draw_auto(&cb, 3);
		check(pinit && p_novs && p_nostate && p_other && p_set && p_draw && p_clear,
		      "primitive state: init refuses a type other than TRILIST; set_prim_state with no VS refused, a draw "
		      "with no primitive state refused, an object for the other VS stage refused (nothing recorded); "
		      "the five registers as 15 dwords (VGT_PRIMITIVE_TYPE with index 1); the draw alone (5 dwords); "
		      "refused again after the default state's CLEAR_STATE until set again "
		      "[init %d novs %d nostate %d other %d set %d draw %d clear %d]",
		      pinit, p_novs, p_nostate, p_other, p_set, p_draw, p_clear);
		/* draw after draw, as tests/perf/cubes --mode draws: each one is the start instance (SET_SH_REG, 3
		 * dwords) and DRAW_INDEX_2 (6), nothing else (RADV's draw: tools/radv-compare/radv_ref/cu_draws_*, the two user
		 * SGPRs and DRAW_INDEX_2). Control: a set_prim_state between the draws is seen (15 more dwords). */
		{
			const struct ariel_vs *iv = &vs[0][0];
			struct ariel_prim_state ip;
			ariel_cmd_begin(&cb, &m);
			bool ok2 = ariel_cmd_set_vs(&cb, iv) && ariel_prim_state_init(&ip, iv, ARIEL_PRIM_TRILIST) &&
				   ariel_cmd_set_prim_state(&cb, &ip) && ariel_cmd_set_num_instances(&cb, 1) &&
				   ariel_cmd_set_index_size(&cb, 16);
			unsigned d0 = cb.cdw;
			ok2 &= ariel_cmd_set_start_instance(&cb, iv, 0) && ariel_cmd_draw_index(&cb, 36, CUBE_INDEX_VA);
			unsigned d1n = cb.cdw;
			ok2 &= ariel_cmd_set_start_instance(&cb, iv, 1) && ariel_cmd_draw_index(&cb, 36, CUBE_INDEX_VA);
			unsigned d2n = cb.cdw;
			bool nine = ok2 && d1n - d0 == 9 && d2n - d1n == 9 && buf[d1n] == PM4_PKT3(PM4_OP_SET_SH_REG, 1) &&
				    buf[d1n + 3] == PM4_PKT3(PM4_OP_DRAW_INDEX_2, 4) && buf[d1n + 8] == DI_SRC_SEL_DMA;
			ok2 &= ariel_cmd_set_start_instance(&cb, iv, 2) && ariel_cmd_set_prim_state(&cb, &ip) &&
			       ariel_cmd_draw_index(&cb, 36, CUBE_INDEX_VA);
			bool ctl_seen = ok2 && cb.cdw - d2n == 9 + 15;
			check(nine && ctl_seen, "draw after draw: %u and %u dwords, start instance (SET_SH_REG) + DRAW_INDEX_2, "
			      "no register write (Ariel's draw was 15 dwords); control: a set_prim_state between draws seen "
			      "(%u dwords)", d1n - d0, d2n - d1n, cb.cdw - d2n);
		}
		ariel_cmd_begin(&cb, &m);
		bool rpre = ariel_cmd_set_vs(&cb, &cube) && ariel_cmd_set_prim_state(&cb, &pst);
		bool r0 = !ariel_cmd_set_num_instances(&cb, 0);
		unsigned base = cb.cdw;
		bool rsi = !ariel_cmd_set_start_instance(&cb, &cube, 3) && cb.cdw == base;
		bool set = ariel_cmd_set_num_instances(&cb, 5) && cb.cdw == base + 2 && buf[base] == 0xC0002F00u && buf[base + 1] == 5;
		unsigned before = cb.cdw;
		bool d1 = ariel_cmd_draw_auto(&cb, 3), d2 = ariel_cmd_draw_auto(&cb, 3);
		unsigned nni = 0;
		find_packet(buf + before, cb.cdw - before, PM4_OP_NUM_INSTANCES, &nni);
		ariel_cmd_begin(&cb, &m);
		bool fresh = ariel_cmd_set_vs(&cb, &cube) && ariel_cmd_set_prim_state(&cb, &pst) && ariel_cmd_draw_auto(&cb, 3);
		unsigned nfresh = 0;
		find_packet(buf, cb.cdw, PM4_OP_NUM_INSTANCES, &nfresh);
		check(rpre && r0 && rsi && set && d1 && d2 && nni == 0 && fresh && nfresh == 1,
		      "recorder: count 0 refused, a start instance on a VS without the SGPR refused (nothing recorded); "
		      "set_num_instances(5) = c0002f00 00000005, two later draws emit no NUM_INSTANCES (%u); a new "
		      "command buffer's draw emits NUM_INSTANCES 1 again (%u)", nni, nfresh);
	}
}

/* ---- 13. the compute queue's preamble (sdk/PROPOSAL-compute-queue/proposal.md, 4A) ----
 * The registers of radv_emit_compute() (radv_queue.c): SH 0xB800..0xBA00 and the uconfig
 * CP_COHER_START_DELAY, TA_CS_BC_BASE_ADDR / _HI (gfx10.json). Only SET_SH_REG / SET_UCONFIG_REG
 * are read; any other packet is counted by opcode. */
#define CS_SH_LO        0xB800u
#define CS_SH_N         128u
#define CS_N            (CS_SH_N + 3u)
static const uint32_t k_cs_uc[3] = { 0x301ECu, 0x30E00u, 0x30E04u };

struct cs_regs {
	uint32_t v[CS_N];
	bool set[CS_N];
	unsigned other[256];    /* packets other than SET_SH_REG / SET_UCONFIG_REG, by opcode */
	bool bad;               /* not a walk of type-3 packets to the end */
};

static uint32_t cs_addr(unsigned i)
{
	return i < CS_SH_N ? CS_SH_LO + 4 * i : k_cs_uc[i - CS_SH_N];
}

static int cs_index(uint32_t addr)
{
	if (addr >= CS_SH_LO && addr < CS_SH_LO + 4 * CS_SH_N)
		return (int)((addr - CS_SH_LO) / 4);
	for (unsigned k = 0; k < 3; k++)
		if (addr == k_cs_uc[k])
			return (int)(CS_SH_N + k);
	return -1;
}

static void cs_walk(struct cs_regs *r, const uint32_t *ib, unsigned n)
{
	memset(r, 0, sizeof *r);
	for (unsigned i = 0; i < n;) {
		uint32_t h = ib[i];
		if (h >> 30 != 3) {
			r->bad = true;
			return;
		}
		unsigned op = (h >> 8) & 0xFFu, cnt = (h >> 16) & 0x3FFFu;
		if (cnt == 0x3FFFu) {           /* header-only NOP */
			r->other[op]++;
			i++;
			continue;
		}
		unsigned body = cnt + 1;
		if (i + 1 + body > n) {
			r->bad = true;
			return;
		}
		if (op == 0x76u || op == 0x79u) {       /* [K-NVD] SET_SH_REG, SET_UCONFIG_REG */
			uint32_t base = (op == 0x76u ? 0xB000u : 0x30000u) + 4 * (ib[i + 1] & 0xFFFFu);
			for (unsigned k = 1; k < body; k++) {
				int x = cs_index(base + 4 * (k - 1));
				if (x >= 0) {
					r->v[x] = ib[i + 1 + k];
					r->set[x] = true;
				}
			}
		} else
			r->other[op]++;
		i += 1 + body;
	}
}

/* why = the reason a difference at 'addr' is expected, or NULL. Returns the unexpected count. */
typedef const char *(*cs_why_fn)(uint32_t addr, bool in_a, bool in_b, uint32_t vb);
static unsigned cs_cmp(const struct cs_regs *a, const struct cs_regs *b, cs_why_fn why, bool verbose,
		       unsigned *same, unsigned *expected, char *first, size_t firstsz)
{
	unsigned bad = 0;
	*same = *expected = 0;
	first[0] = 0;
	for (unsigned i = 0; i < CS_N; i++) {
		if (!a->set[i] && !b->set[i])
			continue;
		if (a->set[i] && b->set[i] && a->v[i] == b->v[i]) {
			(*same)++;
			continue;
		}
		uint32_t addr = cs_addr(i);
		const char *w = why(addr, a->set[i], b->set[i], b->v[i]);
		char line[200];
		snprintf(line, sizeof line, "%s 0x%05x %s: reference %s0x%08x, checked %s0x%08x", w ? "expected" : "UNEXPECTED",
			 addr, reg_name(addr), a->set[i] ? "" : "(none) ", a->v[i], b->set[i] ? "" : "(none) ", b->v[i]);
		if (verbose)
			printf("  %s%s%s\n", line, w ? ": " : "", w ? w : "");
		if (w)
			(*expected)++;
		else if (!bad++)
			snprintf(first, firstsz, "%s", line);
	}
	return bad;
}

static const char *cs_why_ours(uint32_t addr, bool in_radv, bool in_ours, uint32_t v)
{
	if (addr == 0xB834u && in_radv && !in_ours)
		return "COMPUTE_PGM_HI: RADV's 32-bit shader window; a PS5 title writes it with PGM_LO (draw.c)";
	if ((addr == 0xB854u || addr == 0xB860u) && !in_radv && in_ours && v == 0)
		return "0, no limit and no scratch (draw.c): RADV writes it per dispatch";
	return NULL;
}

static const char *cs_why_queue(uint32_t addr, bool in_gfx, bool in_cq, uint32_t v)
{
	(void)v;
	if (addr == 0xB828u && !in_gfx && in_cq)
		return "COMPUTE_PIPELINESTAT_ENABLE: the initial flush's START_PIPELINE_STATS (radv_queue.c), not "
		       "radv_emit_compute()";
	return NULL;
}

static const char *cs_why_none(uint32_t addr, bool a, bool b, uint32_t v)
{
	(void)addr, (void)a, (void)b, (void)v;
	return NULL;
}

/* Our compute preamble for 'g' into buf; its length in dwords, or -1. */
static int cs_record(uint32_t *buf, size_t bytes, const struct ariel_gfx_device *g)
{
	struct ariel_alloc a = { .va = 0x100000u, .cpu = buf, .size = bytes };
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &a);
	return ariel_cmd_compute_system_preamble(&cb, g) ? (int)cb.cdw : -1;
}

/* the SET_SH_REG packet whose first register is 'reg': its header's index, or -1 */
static int cs_find_sh(const uint32_t *ib, unsigned n, uint32_t reg)
{
	for (unsigned i = 0; i + 1 < n; i += 2 + ((ib[i] >> 16) & 0x3FFFu))
		if (((ib[i] >> 8) & 0xFFu) == 0x76u && 0xB000u + 4 * (ib[i + 1] & 0xFFFFu) == reg)
			return (int)i;
	return -1;
}

static void test_compute_preamble(const struct ariel_gfx_device *g, const uint32_t *pre, unsigned npre,
				  const char *refdir4)
{
	struct cs_regs radv, cq, ours, ctl;
	char path[512], first[256];
	unsigned same, expected, bad;

	/* RADV, gfx1013: the compute block of the graphics preamble (radv_emit_compute(device, cs, false),
	 * radv_queue.c radv_init_graphics_state()). On GFX10 'false' changes no register: is_compute_queue
	 * only decides RESET_FILTER_CAM on the SET_*_PAIRS packets (ac_pm4.c need_reset_filter_cam()), GFX11+. */
	cs_walk(&radv, pre, npre);
	unsigned nr = 0;
	for (unsigned i = 0; i < CS_N; i++)
		nr += radv.set[i];
	check(!radv.bad && nr == 16, "compute preamble: RADV's gfx1013 preamble writes 16 compute-block registers (%u)", nr);

	/* RADV, a GFX10 compute queue (navi10: gfx1013 has none in Mesa, cq_gfx1013_run.txt) */
	snprintf(path, sizeof path, "%s/cq_navi10_preamble.hex", refdir4);
	unsigned ncq = 0;
	uint32_t *cqib = read_words(path, &ncq);
	check(cqib && ncq, "compute preamble: %s read (%u dwords)", path, ncq);
	if (!cqib || !ncq)
		return;
	cs_walk(&cq, cqib, ncq);
	bad = cs_cmp(&radv, &cq, cs_why_queue, true, &same, &expected, first, sizeof first);
	check(!cq.bad && !bad && same == 16 && expected == 1,
	      "compute preamble: RADV's GFX10 compute queue writes the gfx1013 compute block (%u equal, %u expected "
	      "difference, %u unexpected%s%s)", same, expected, bad, bad ? "; first: " : "", first);
	check(cq.other[0x58] == 1 && cq.other[0x10] == 1,
	      "compute preamble: and besides it only the initial ACQUIRE_MEM and a NOP (%u, %u): the submission's "
	      "cache flush, not the preamble's state", cq.other[0x58], cq.other[0x10]);
	free(cqib);

	/* ours against RADV's gfx1013 block (rule 5) */
	static uint32_t buf[256], c[256];
	int n = cs_record(buf, sizeof buf, g);
	check(n > 0, "compute preamble: ariel_cmd_compute_system_preamble() records (%d dwords)", n);
	if (n <= 0)
		return;
	cs_walk(&ours, buf, (unsigned)n);
	unsigned nother = 0;
	for (unsigned op = 0; op < 256; op++)
		nother += ours.other[op];
	check(!ours.bad && !nother, "compute preamble: only SET_SH_REG / SET_UCONFIG_REG, walked to its end (%u other)",
	      nother);
	bad = cs_cmp(&radv, &ours, cs_why_ours, true, &same, &expected, first, sizeof first);
	check(!bad && same == 15 && expected == 3,
	      "compute preamble: SDK vs RADV gfx1013, %u registers equal, %u expected differences, %u unexpected%s%s",
	      same, expected, bad, bad ? "; first: " : "", first);
	/* and the graphics preamble's compute half is this same function: its words appear there unchanged */
	static uint32_t gbuf[4096];
	struct ariel_alloc ga = { .va = 0x200000u, .cpu = gbuf, .size = sizeof gbuf };
	struct ariel_cmdbuf gcb;
	ariel_cmd_begin(&gcb, &ga);
	bool grec = ariel_cmd_gfx_system_preamble(&gcb, g, NULL), inside = false;
	for (unsigned i = 0; grec && !inside && i + (unsigned)n <= gcb.cdw; i++)
		inside = !memcmp(gbuf + i, buf, (size_t)n * 4);
	check(inside, "compute preamble: its %d words appear unchanged in ariel_cmd_gfx_system_preamble()", n);

	/* controls: each defect must be seen */
	memcpy(c, buf, (size_t)n * 4);
	int at = cs_find_sh(c, (unsigned)n, 0xB9F4u);
	if (at >= 0)
		c[at + 2] = 1;
	cs_walk(&ctl, c, (unsigned)n);
	bad = cs_cmp(&radv, &ctl, cs_why_ours, false, &same, &expected, first, sizeof first);
	check(at >= 0 && bad == 1, "control: COMPUTE_DISPATCH_TUNNEL 0 -> 1 is one unexpected (%u; %s)", bad, first);

	memcpy(c, buf, (size_t)n * 4);
	at = cs_find_sh(c, (unsigned)n, 0xB890u);
	if (at >= 0)
		c[at + 1] = (0xB8A0u - 0xB000u) / 4;    /* the USER_ACCUM packet moved off its registers */
	cs_walk(&ctl, c, (unsigned)n);
	bad = cs_cmp(&radv, &ctl, cs_why_ours, false, &same, &expected, first, sizeof first);
	check(at >= 0 && bad == 8, "control: COMPUTE_USER_ACCUM_0..3 not written is 4 missing + 4 extra (%u; %s)", bad,
	      first);

	struct ariel_gfx_device g4 = *g;
	g4.num_se = 4;
	n = cs_record(c, sizeof c, &g4);
	cs_walk(&ctl, c, n > 0 ? (unsigned)n : 0);
	bad = cs_cmp(&radv, &ctl, cs_why_ours, false, &same, &expected, first, sizeof first);
	check(n > 0 && bad == 2, "control: a 4-SE device's CU masks (SE2, SE3 ~0) are two unexpected (%u; %s)", bad, first);

	bad = cs_cmp(&radv, &ours, cs_why_none, false, &same, &expected, first, sizeof first);
	check(bad == 3, "control: with no expected differences the three are unexpected (%u)", bad);
}

int main(int argc, char **argv)
{
	if (argc != 25) {
		printf("usage: %s tri_vs_legacy.asb tri_fs.asb tri_z_vs_legacy.asb tri_uv_vs_legacy.asb tri_uv_fs.asb "
		       "tri_tex_vs_legacy.asb tri_tex_fs.asb cube_vs_legacy.asb radv_ref/\n"
		       "       then the NGG vertex shaders: tri_vs_radv.asb tri_z_vs_radv.asb tri_uv_vs_radv.asb "
		       "tri_tex_vs_radv.asb cube_vs_radv.asb\n"
		       "       tri_vs.asb tri_z_vs.asb tri_uv_vs.asb tri_tex_vs.asb cube_vs.asb\n"
		       "       then instancing: cube_inst_vs_radv.asb cube_inst_vs.asb cube_iid_vs_radv.asb cube_iid_vs.asb "
		       "../perf/radv_ref/\n", argv[0]);
		return 1;
	}
	/* section 12: [shader: inst, iid][config: RADV's, default] */
	static uint32_t inst_blob[2][2][4096];
	size_t inst_size[2][2];
	for (unsigned s = 0; s < 2; s++)
		for (unsigned c = 0; c < 2; c++)
			inst_size[s][c] = read_file(argv[20 + s * 2 + c], inst_blob[s][c], sizeof inst_blob[s][c]);
	/* sections 1 to 8 use the legacy vertex shaders (the Phase 3 bring-up path, NAME_legacy.asb);
	 * section 9 the NGG ones, in RADV's configuration (NAME_radv.asb) and the default (NAME.asb) */
	static uint32_t ngg_blob[2][N_NGG_DRAWS][4096];
	size_t ngg_size[2][N_NGG_DRAWS];
	for (unsigned c = 0; c < 2; c++)
		for (unsigned d = 0; d < N_NGG_DRAWS; d++)
			ngg_size[c][d] = read_file(argv[10 + c * N_NGG_DRAWS + d], ngg_blob[c][d], sizeof ngg_blob[c][d]);
	static uint32_t vs_blob[4096], ps_blob[4096], vsz_blob[4096], io_blob[4][4096], cube_blob[4096];
	size_t cube_size = read_file(argv[8], cube_blob, sizeof cube_blob);
	argv[8] = argv[9];      /* below, argv[8] is the reference directory (as before step 5) */
	size_t vs_size = read_file(argv[1], vs_blob, sizeof vs_blob);
	size_t ps_size = read_file(argv[2], ps_blob, sizeof ps_blob);
	size_t vsz_size = read_file(argv[3], vsz_blob, sizeof vsz_blob);
	size_t io_size[4];
	for (unsigned k = 0; k < 4; k++)
		io_size[k] = read_file(argv[4 + k], io_blob[k], sizeof io_blob[k]);
	const char *refdir = argv[8];
	argv[3] = argv[8];      /* below, argv[3] is the reference directory (as before step 3) */
	char path[512];
	unsigned npre = 0, nmain = 0;
	snprintf(path, sizeof path, "%s/tri_preamble.hex", argv[3]);
	uint32_t *pre = read_words(path, &npre);
	snprintf(path, sizeof path, "%s/tri_main.hex", argv[3]);
	uint32_t *mainib = read_words(path, &nmain);
	if (!vs_size || !ps_size || !vsz_size || !pre || !mainib || !npre || !nmain)
		return 1;

	/* ---- 1. the SDK's register addresses carry the names gfx10.json gives them ---- */
	static const struct {
		uint32_t addr;
		const char *name;
	} k_addr[] = {
		{ R_SPI_SHADER_PGM_RSRC4_PS, "SPI_SHADER_PGM_RSRC4_PS" },
		{ R_SPI_SHADER_PGM_RSRC3_PS, "SPI_SHADER_PGM_RSRC3_PS" },
		{ R_SPI_SHADER_PGM_LO_PS, "SPI_SHADER_PGM_LO_PS" },
		{ R_SPI_SHADER_USER_DATA_PS_0, "SPI_SHADER_USER_DATA_PS_0" },
		{ R_SPI_SHADER_REQ_CTRL_PS, "SPI_SHADER_REQ_CTRL_PS" },
		{ R_SPI_SHADER_USER_ACCUM_PS_0, "SPI_SHADER_USER_ACCUM_PS_0" },
		{ R_SPI_SHADER_PGM_RSRC4_VS, "SPI_SHADER_PGM_RSRC4_VS" },
		{ R_SPI_SHADER_PGM_RSRC3_VS, "SPI_SHADER_PGM_RSRC3_VS" },
		{ R_SPI_SHADER_PGM_RSRC3_VS + 4, "SPI_SHADER_LATE_ALLOC_VS" },
		{ R_SPI_SHADER_PGM_LO_VS, "SPI_SHADER_PGM_LO_VS" },
		{ R_SPI_SHADER_USER_DATA_VS_0, "SPI_SHADER_USER_DATA_VS_0" },
		{ R_SPI_SHADER_REQ_CTRL_VS, "SPI_SHADER_REQ_CTRL_VS" },
		{ R_SPI_SHADER_USER_ACCUM_VS_0, "SPI_SHADER_USER_ACCUM_VS_0" },
		{ R_PA_SC_SCREEN_SCISSOR_BR, "PA_SC_SCREEN_SCISSOR_BR" },
		{ R_DB_RMI_L2_CACHE_CONTROL, "DB_RMI_L2_CACHE_CONTROL" },
		{ R_PA_SC_WINDOW_SCISSOR_TL, "PA_SC_WINDOW_SCISSOR_TL" },
		{ R_PA_SU_HARDWARE_SCREEN_OFFSET, "PA_SU_HARDWARE_SCREEN_OFFSET" },
		{ R_CB_SHADER_MASK, "CB_SHADER_MASK" },
		{ R_PA_SC_VPORT_SCISSOR_0_TL, "PA_SC_VPORT_SCISSOR_0_TL" },
		{ R_PA_SC_VPORT_ZMIN_0, "PA_SC_VPORT_ZMIN_0" },
		{ R_CB_RMI_GL2_CACHE_CONTROL, "CB_RMI_GL2_CACHE_CONTROL" },
		{ R_PA_CL_VPORT_XSCALE, "PA_CL_VPORT_XSCALE" },
		{ R_SPI_VS_OUT_CONFIG, "SPI_VS_OUT_CONFIG" },
		{ R_SPI_PS_INPUT_ENA, "SPI_PS_INPUT_ENA" },
		{ R_SPI_PS_INPUT_ADDR, "SPI_PS_INPUT_ADDR" },
		{ R_SPI_PS_IN_CONTROL, "SPI_PS_IN_CONTROL" },
		{ R_SPI_BARYC_CNTL, "SPI_BARYC_CNTL" },
		{ R_SPI_SHADER_POS_FORMAT, "SPI_SHADER_POS_FORMAT" },
		{ R_SPI_SHADER_Z_FORMAT, "SPI_SHADER_Z_FORMAT" },
		{ R_DB_SHADER_CONTROL, "DB_SHADER_CONTROL" },
		{ R_PA_CL_VS_OUT_CNTL, "PA_CL_VS_OUT_CNTL" },
		{ R_VGT_GS_OUT_PRIM_TYPE, "VGT_GS_OUT_PRIM_TYPE" },
		{ R_PA_CL_GB_VERT_CLIP_ADJ, "PA_CL_GB_VERT_CLIP_ADJ" },
		{ R_PA_SC_SHADER_CONTROL, "PA_SC_SHADER_CONTROL" },
		{ R_PA_SC_BINNER_CNTL_1, "PA_SC_BINNER_CNTL_1" },
		{ R_CB_COLOR0_BASE, "CB_COLOR0_BASE" },
		{ R_CB_TARGET_MASK, "CB_TARGET_MASK" },
		{ R_CB_BLEND_RED, "CB_BLEND_RED" },
		{ R_CB_BLEND_RED + 12, "CB_BLEND_ALPHA" },
		{ R_SX_MRT0_BLEND_OPT, "SX_MRT0_BLEND_OPT" },
		{ R_SX_MRT0_BLEND_OPT + 28, "SX_MRT7_BLEND_OPT" },
		{ R_CB_BLEND0_CONTROL, "CB_BLEND0_CONTROL" },
		{ R_CB_BLEND0_CONTROL + 28, "CB_BLEND7_CONTROL" },
		{ R_CB_COLOR0_BASE + 40, "CB_COLOR0_FMASK_SLICE" },
		{ R_CB_COLOR0_DCC_BASE, "CB_COLOR0_DCC_BASE" },
		{ R_CB_COLOR0_BASE_EXT, "CB_COLOR0_BASE_EXT" },
		{ R_CB_COLOR0_CMASK_BASE_EXT, "CB_COLOR0_CMASK_BASE_EXT" },
		{ R_CB_COLOR0_FMASK_BASE_EXT, "CB_COLOR0_FMASK_BASE_EXT" },
		{ R_CB_COLOR0_DCC_BASE_EXT, "CB_COLOR0_DCC_BASE_EXT" },
		{ R_CB_COLOR0_ATTRIB2, "CB_COLOR0_ATTRIB2" },
		{ R_CB_COLOR0_ATTRIB3, "CB_COLOR0_ATTRIB3" },
		{ R_VGT_PRIMITIVE_TYPE, "VGT_PRIMITIVE_TYPE" },
		{ R_GE_MULTI_PRIM_IB_RESET_EN, "GE_MULTI_PRIM_IB_RESET_EN" },
		{ R_GE_CNTL, "GE_CNTL" },
		{ R_GE_PC_ALLOC, "GE_PC_ALLOC" },
		{ R_PA_SC_TILE_STEERING_OVERRIDE, "PA_SC_TILE_STEERING_OVERRIDE" },
		{ R_DB_RENDER_CONTROL, "DB_RENDER_CONTROL" },
		{ R_DB_DEPTH_VIEW, "DB_DEPTH_VIEW" },
		{ R_DB_RENDER_OVERRIDE2, "DB_RENDER_OVERRIDE2" },
		{ R_DB_HTILE_DATA_BASE, "DB_HTILE_DATA_BASE" },
		{ R_DB_DEPTH_SIZE_XY, "DB_DEPTH_SIZE_XY" },
		{ R_DB_DEPTH_INFO, "DB_RESERVED_REG_2" },       /* DB_DEPTH_INFO in RADV (sid.h) */
		{ R_DB_Z_INFO, "DB_Z_INFO" },
		{ R_DB_DEPTH_INFO + 24, "DB_STENCIL_WRITE_BASE" },
		{ R_DB_Z_READ_BASE_HI, "DB_Z_READ_BASE_HI" },
		{ R_DB_Z_READ_BASE_HI + 16, "DB_HTILE_DATA_BASE_HI" },
		{ R_DB_DEPTH_CONTROL, "DB_DEPTH_CONTROL" },
		{ R_DB_HTILE_SURFACE, "DB_HTILE_SURFACE" },
		{ R_PA_SU_POLY_OFFSET_DB_FMT_CNTL, "PA_SU_POLY_OFFSET_DB_FMT_CNTL" },
	};
	unsigned bad_names = 0;
	for (unsigned i = 0; i < sizeof k_addr / sizeof k_addr[0]; i++)
		if (strcmp(reg_name(k_addr[i].addr), k_addr[i].name)) {
			printf("[FAIL] 0x%05x is %s in gfx10.json, the SDK calls it %s\n", k_addr[i].addr,
			       reg_name(k_addr[i].addr), k_addr[i].name);
			bad_names++;
		}
	check(!bad_names, "%zu SDK register addresses match their gfx10.json names",
	      sizeof k_addr / sizeof k_addr[0]);

	/* ---- 2. objects: device, shaders at RADV's code addresses, target at RADV's address ---- */
	struct ariel_device dev;
	memset(&dev, 0, sizeof dev);
	dev.gfx_ip.hw_ip_version_major = 10;
	dev.info.num_shader_engines = BOARD_SE;
	dev.info.num_shader_arrays_per_engine = BOARD_SA_PER_SE;
	dev.info.cu_active_number = BOARD_CU;
	for (unsigned se = 0; se < BOARD_SE; se++)      /* the board's factory report: 6 CUs (WGPs 0-2) per SA */
		for (unsigned sa = 0; sa < BOARD_SA_PER_SE; sa++)
			dev.info.cu_bitmap[se][sa] = 0x3fu;
	dev.info.num_rb_pipes = BOARD_RB;
	struct ariel_gfx_device g;
	int gi = ariel_gfx_device_init(&g, &dev);
	check(!gi && g.min_good_cu_per_sa == 6,
	      "device: min_good_cu_per_sa %u (24 CUs / (2 SE x 2 SA x 2) x 2 = 6)", g.min_good_cu_per_sa);
	/* sdk/PROPOSAL-ngg-late-alloc.md 3A: the smallest SA's CU count from cu_bitmap. WGP masks per SA
	 * (SE0.SA0, SE0.SA1, SE1.SA0, SE1.SA1; WGP w = CU bits 2w, 2w + 1, patch 0005's map). Mesa's
	 * num_cu / 8 * 2 agrees on the first three and gives 8 on the last two (its assumption, max - min
	 * <= 2 CUs per SA, does not hold there). */
	{
		static const struct { uint8_t wgp[4]; unsigned min; } k[] = {
			{ { 0x07, 0x07, 0x07, 0x07 }, 6 }, { { 0x1f, 0x0f, 0x1f, 0x0f }, 8 },
			{ { 0x1b, 0x0f, 0x1f, 0x0f }, 8 }, { { 0x1f, 0x03, 0x1f, 0x1f }, 4 },
			{ { 0x1f, 0x01, 0x1f, 0x1f }, 2 },
		};
		for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
			struct ariel_device d2 = dev;
			struct ariel_gfx_device g2;
			unsigned n = 0;
			for (unsigned j = 0; j < 4; j++) {
				uint32_t cu = 0;
				for (unsigned w = 0; w < 5; w++)
					if (k[i].wgp[j] & (1u << w))
						cu |= 3u << (2 * w);
				d2.info.cu_bitmap[j / 2][j % 2] = cu;
				n += (unsigned)__builtin_popcount(cu);
			}
			d2.info.cu_active_number = n;
			int r = ariel_gfx_device_init(&g2, &d2);
			check(!r && g2.min_good_cu_per_sa == k[i].min,
			      "device: WGP map 0x%02x,0x%02x,0x%02x,0x%02x (%u CUs): min_good_cu_per_sa %u (expected %u)",
			      k[i].wgp[0], k[i].wgp[1], k[i].wgp[2], k[i].wgp[3], n, r ? 0 : g2.min_good_cu_per_sa, k[i].min);
		}
		/* refused: an SA with no CU, an odd count, a bitmap not summing to cu_active_number */
		static const struct { uint32_t cu[4]; unsigned active; const char *what; } bad[] = {
			{ { 0x3f, 0x00, 0x3f, 0x3f }, 18, "an SA with no CU" },
			{ { 0x3f, 0x1f, 0x3f, 0x3f }, 23, "an odd count (5 CUs in an SA)" },
			{ { 0x3f, 0x3f, 0x3f, 0x3f }, 26, "24 CUs in the bitmap, cu_active_number 26" },
		};
		for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
			struct ariel_device d2 = dev;
			struct ariel_gfx_device g2;
			for (unsigned j = 0; j < 4; j++)
				d2.info.cu_bitmap[j / 2][j % 2] = bad[i].cu[j];
			d2.info.cu_active_number = bad[i].active;
			check(ariel_gfx_device_init(&g2, &d2) == -2, "device: %s is refused (-2)", bad[i].what);
		}
	}

	struct ariel_shader_blob vb, pb;
	char err[200];
	if (ariel_shader_blob_parse(vs_blob, vs_size, &vb, err, sizeof err) ||
	    ariel_shader_blob_parse(ps_blob, ps_size, &pb, err, sizeof err)) {
		printf("[FAIL] blob: %s\n", err);
		return 3;
	}
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_color_target rt;
	int e1 = ariel_vs_init(&vs, &g, &vb.gfx, RADV_VS_VA, err, sizeof err);
	int e2 = e1 ? -1 : ariel_ps_init(&ps, &pb.gfx, RADV_PS_VA, err, sizeof err);
	struct ariel_color_target_desc rd = { .va = RADV_RT_VA, .width = RT_W, .height = RT_H,
					      .format = ARIEL_COLOR_R8G8B8A8_UNORM };
	int e3 = e2 ? -1 : ariel_color_target_init(&rt, &rd, err, sizeof err);
	check(!e1 && !e2 && !e3, "VS, PS and color target initialized%s%s", e1 || e2 || e3 ? ": " : "",
	      e1 || e2 || e3 ? err : "");
	if (e1 || e2 || e3)
		return 3;

	/* linear pitch rule [M-LIN] against RADV's row pitch, at 2560 and 1000 pixels */
	snprintf(path, sizeof path, "%s/tri_run.txt", argv[3]);
	unsigned p2560 = row_pitch(path);
	snprintf(path, sizeof path, "%s/tri_run_1000.txt", argv[3]);
	unsigned p1000 = row_pitch(path);
	struct ariel_color_target t1000;
	struct ariel_color_target_desc d1000 = rd;
	d1000.width = 1000;
	d1000.height = 8;
	ariel_color_target_init(&t1000, &d1000, NULL, 0);
	check(p2560 == rt.pitch_bytes && p1000 == t1000.pitch_bytes,
	      "linear row pitch = RADV's: 2560 px -> %u (RADV %u), 1000 px -> %u (RADV %u)", rt.pitch_bytes,
	      p2560, t1000.pitch_bytes, p1000);

	/* argument checks */
	struct ariel_color_target bad;
	struct ariel_color_target_desc bd = rd;
	bd.va += 128;
	bool r1 = ariel_color_target_init(&bad, &bd, NULL, 0) != 0;
	bd = rd;
	bd.format = 3;
	bool r2 = ariel_color_target_init(&bad, &bd, NULL, 0) != 0;
	bd = rd;
	bd.width = 16385;
	bool r3 = ariel_color_target_init(&bad, &bd, NULL, 0) != 0;
	struct ariel_vs vx;
	struct ariel_ps px;
	bool r4 = ariel_vs_init(&vx, &g, &pb.gfx, RADV_VS_VA, NULL, 0) != 0;     /* PS as VS */
	bool r5 = ariel_ps_init(&px, &vb.gfx, RADV_PS_VA, NULL, 0) != 0;        /* VS as PS */
	bool r6 = ariel_vs_init(&vx, &g, &vb.gfx, RADV_VS_VA + 64, NULL, 0) != 0;
	check(r1 && r2 && r3 && r4 && r5 && r6,
	      "refused: unaligned target, other format, 16385 wide, PS bound as VS, VS as PS, unaligned code");

	/* the target's address (sdk/PROPOSAL-canonical-va.md): RADV's canonical high address, as given
	 * above, encodes its low 48 bits ([M-CB]: CB_COLOR0_BASE = va >> 8, the three _BASE_EXT the
	 * 8-bit BASE_256B = va >> 40); section 3 compares the same registers with RADV's IB */
	check(rt.cb[0] == (uint32_t)(VA48(RADV_RT_VA) >> 8) && rt.cb[7] == rt.cb[0] && rt.cb[9] == rt.cb[0] &&
	      rt.base_ext == (uint32_t)(VA48(RADV_RT_VA) >> 40) && rt.cmask_base_ext == rt.base_ext &&
	      rt.fmask_base_ext == rt.base_ext && rt.cb[0] == 0x01002000u && rt.base_ext == 0x80u,
	      "color target at the canonical 0x%016llx: CB_COLOR0_BASE 0x%08x, _BASE_EXT 0x%02x = the low 48 bits "
	      "(>> 8, >> 40), CMASK / FMASK the same (RADV: 0x01002000, 0x80)", (unsigned long long)RADV_RT_VA, rt.cb[0],
	      rt.base_ext);
	{
		/* a low address (below the hole): every word as before the rule; against the high one only the
		 * three _BASE_EXT differ (bit 47) */
		struct ariel_color_target lo, x;
		struct ariel_color_target_desc ld = rd;
		ld.va = VA48(RADV_RT_VA) & ~(1ull << 47);
		bool lok = !ariel_color_target_init(&lo, &ld, err, sizeof err);
		memcpy(&x, &lo, sizeof x);
		x.base_ext = x.cmask_base_ext = x.fmask_base_ext = rt.base_ext;
		check(lok && lo.cb[0] == (uint32_t)(ld.va >> 8) && !lo.base_ext && !lo.cmask_base_ext && !lo.fmask_base_ext &&
		      !memcmp(&x, &rt, sizeof rt),
		      "color target at the low 0x%016llx: CB_COLOR0_BASE 0x%08x, _BASE_EXT 0; every other word equal to the "
		      "high address's", (unsigned long long)ld.va, lok ? lo.cb[0] : 0);
		/* refused, each for the address form: RADV's address masked to 48 bits (the old callers' form:
		 * bit 47 set, high half 0 = in the kernel's hole), and the proposal's three values */
		static const uint64_t k_bad[4] = { VA48(RADV_RT_VA), 0x0000800000000000ull, 0xFFFF000000000000ull,
						   0x0001000000000000ull };
		unsigned refused = 0;
		for (unsigned k = 0; k < 4; k++) {
			ld.va = k_bad[k];
			char why[160] = "";
			refused += ariel_color_target_init(&bad, &ld, why, sizeof why) != 0 &&
				   strstr(why, "is not a canonical 48-bit GPU address") != NULL;
		}
		/* controls: an unaligned canonical address is refused for another reason; the first value's
		 * canonical form is the accepted target above */
		char why[160] = "";
		ld.va = RADV_RT_VA + 128;
		bool other = ariel_color_target_init(&bad, &ld, why, sizeof why) != 0 && !strstr(why, "canonical");
		check(refused == 4 && other && VA_CANON(k_bad[0]) == RADV_RT_VA,
		      "color target refused as \"not a canonical 48-bit GPU address\": %u of 4 (0x0000800100200000 = RADV's "
		      "masked to 48 bits, 0x0000800000000000, 0xffff000000000000, 0x0001000000000000); control: the canonical "
		      "address + 128 is refused as \"%s\"", refused, why);
	}

	/* ---- 3. record and replay both ---- */
	static uint32_t buf[8192];
	struct ariel_alloc mem = { .va = 0x200000, .cpu = buf, .size = sizeof buf };
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &mem);
	int n = record(&cb, &g, &vs, &ps, &rt, CTL_NONE);
	check(n > 0, "triangle recorded: %d dwords", n);
	if (n <= 0)
		return 3;
	if (!run(&g_radv, pre, npre))
		return 3;
	{       /* the main IB continues on the preamble's state */
		char e[160];
		if (replay(&g_radv, mainib, nmain, e, sizeof e)) {
			printf("[FAIL] RADV main IB: %s\n", e);
			return 3;
		}
	}
	check(g_radv.drawn && g_radv.clear_state_at >= 0, "RADV reference replayed: CLEAR_STATE, %u packets, draw of %u",
	      g_radv.packets, g_radv.draw_count);
	if (!run(&g_ours, buf, (unsigned)n))
		return 3;

	struct result res;
	printf("---- register state at the draw, RADV vs SDK ----\n");
	compare(&res, true, &g_radv, &g_ours);
	check(!res.unexpected && res.sx == ARIEL_BLEND_SLOTS,
	      "%u registers equal (%u written by RADV or the SDK, the rest from the clear state), "
	      "%u expected differences (%u of them SX_MRT0..7_BLEND_OPT: 0, RADV 0x06000600), %u unexpected", res.same,
	      res.same_written, res.expected, res.sx, res.unexpected);
	check(g_ours.clear_state_at == 1 && g_ours.first_ctx_write_at > g_ours.clear_state_at,
	      "CLEAR_STATE is the second packet (after CONTEXT_CONTROL), before every context write");
	check(g_ours.vgt_flush_at >= 0 && g_ours.last_sq_non_event_at == g_ours.ge_reset_write_at - 1,
	      "VGT_FLUSH before the draw; SQ_NON_EVENT right before GE_MULTI_PRIM_IB_RESET_EN");
	unsigned others = 0;
	for (unsigned i = 0; i < 256; i++)
		others += g_ours.other[i];
	check(!others, "no other packet types in our IB");
	printf("       RADV packets the SDK does not emit: ACQUIRE_MEM x%u (ariel_ring_begin() starts every IB with "
	       "one), WRITE_DATA x%u (RADV's gfx9_fence_va init, radv_BeginCommandBuffer), DMA_DATA x%u "
	       "(L2 prefetch of shader code), EVENT PIPELINESTAT_START x%u (statistics queries)\n",
	       g_radv.other[PM4_OP_ACQUIRE_MEM], g_radv.other[0x37], g_radv.other[PM4_OP_DMA_DATA],
	       g_radv.events[0x19]);

	/* ---- 4. controls: each defect must be seen ---- */
	static uint32_t c[8192];
	struct result cr;
	for (unsigned k = 0;; k++) {
		const char *what = NULL;
		int len = -1;
		memcpy(c, buf, n * 4);
		switch (k) {
		case 0:
			what = "the CB_COLOR0_BASE.. packet dropped";
			len = drop_packet(c, n, R_CB_COLOR0_BASE, ARIEL_CONTEXT_REG_BASE, PM4_OP_SET_CONTEXT_REG);
			break;
		case 1:
			what = "CB_TARGET_MASK changed (0xF -> 0x7)";
			len = poke(c, n, 0x28238u, ARIEL_CONTEXT_REG_BASE, PM4_OP_SET_CONTEXT_REG, 0x8) ? n : -1;
			break;
		case 2:
			what = "the SPI_SHADER_PGM_RSRC3_VS / LATE_ALLOC packet dropped (left to the previous user)";
			len = drop_packet(c, n, R_SPI_SHADER_PGM_RSRC3_VS, ARIEL_SH_REG_BASE, PM4_OP_SET_SH_REG);
			break;
		case 3:
			what = "CLEAR_STATE dropped";
			for (unsigned i = 0; i < (unsigned)n;) {
				unsigned cnt = (c[i] >> 16) & 0x3FFFu, body = cnt == 0x3FFFu ? 0 : cnt + 1;
				if (((c[i] >> 8) & 0xFFu) == PM4_OP_CLEAR_STATE) {
					memmove(c + i, c + i + 1 + body, (n - i - 1 - body) * 4);
					len = n - 1 - (int)body;
					break;
				}
				i += 1 + body;
			}
			break;
		case 4:
			what = "PA_CL_VPORT_XSCALE off by one ulp";
			len = poke(c, n, R_PA_CL_VPORT_XSCALE, ARIEL_CONTEXT_REG_BASE, PM4_OP_SET_CONTEXT_REG, 1) ? n : -1;
			break;
		case 5:
			what = "CB_COLOR0_BASE_EXT 0x80 -> 0x00 (the target's address bits 47..40 dropped)";
			len = poke_last(c, n, R_CB_COLOR0_BASE_EXT, ARIEL_CONTEXT_REG_BASE, PM4_OP_SET_CONTEXT_REG, 0x80) ? n : -1;
			break;
		case 6:
			what = "CB_COLOR0_BASE off by 256 bytes";
			len = poke_last(c, n, R_CB_COLOR0_BASE, ARIEL_CONTEXT_REG_BASE, PM4_OP_SET_CONTEXT_REG, 1) ? n : -1;
			break;
		default:
			break;
		}
		if (k > 6)
			break;
		bool seen = false;
		if (len > 0 && run(&g_ctl, c, (unsigned)len)) {
			compare(&cr, false, &g_radv, &g_ctl);
			seen = cr.unexpected > 0;
		}
		check(seen, "control: %s -> %u unexpected (first: %s)", what, seen ? cr.unexpected : 0,
		      seen ? cr.first : "-");
	}
	/* recorded controls: no default state; different PS arguments; VS never bound */
	const struct {
		enum ctl c;
		const char *what;
	} rc[] = {
		{ CTL_NO_DEFAULT, "no ariel_cmd_gfx_default_state()" },
		{ CTL_PS_ARGS, "PS color argument changed (alpha 1.0)" },
		{ CTL_NO_SET_VS, "ariel_cmd_set_vs() not called (since sdk/PROPOSAL-prim-state.md 4A: the recorder refuses it)" },
		/* Phase 3 step 5: the base vertex SGPR (s0 of tri_vs) is part of the state */
		{ CTL_NO_VERTEX_OFFSET, "ariel_cmd_set_vertex_offset() not called (s0 left to the previous user)" },
		{ CTL_VERTEX_OFFSET_1, "vertex offset 1 instead of RADV's firstVertex 0" },
	};
	for (unsigned k = 0; k < sizeof rc / sizeof rc[0]; k++) {
		ariel_cmd_begin(&cb, &mem);
		int len = record(&cb, &g, &vs, &ps, &rt, rc[k].c);
		bool seen = false;
		if (rc[k].c == CTL_NO_SET_VS) {
			/* no VS: set_prim_state and the draw refuse, so no IB comes out at all */
			check(len < 0, "control: %s -> %s", rc[k].what, len < 0 ? "refused, no IB" : "NOT refused");
			continue;
		}
		if (len > 0 && run(&g_ctl, buf, (unsigned)len)) {
			compare(&cr, false, &g_radv, &g_ctl);
			seen = cr.unexpected > 0;
		}
		check(seen, "control: %s -> %u unexpected (first: %s)", rc[k].what, seen ? cr.unexpected : 0,
		      seen ? cr.first : "-");
	}

	/* ---- 5. B8G8R8A8_UNORM target (the scanout's byte order): RADV's IBs for the same draw ---- */
	printf("---- B8G8R8A8_UNORM target, RADV vs SDK ----\n");
	unsigned bpre_n = 0, bmain_n = 0;
	snprintf(path, sizeof path, "%s/tri_bgra_preamble.hex", argv[3]);
	uint32_t *bpre = read_words(path, &bpre_n);
	snprintf(path, sizeof path, "%s/tri_bgra_main.hex", argv[3]);
	uint32_t *bmain = read_words(path, &bmain_n);
	if (!bpre || !bmain || !bpre_n || !bmain_n)
		return 1;
	struct ariel_color_target rtb;
	struct ariel_color_target_desc rdb = rd;
	rdb.format = ARIEL_COLOR_B8G8R8A8_UNORM;
	snprintf(path, sizeof path, "%s/tri_bgra_run.txt", argv[3]);
	unsigned pbgra = row_pitch(path);
	bool bok = !ariel_color_target_init(&rtb, &rdb, err, sizeof err);
	check(bok && pbgra == rtb.pitch_bytes && (rtb.cb[4] ^ rt.cb[4]) == CB_INFO_COMP_SWAP(SWAP_ALT),
	      "B8G8R8A8 target: pitch %u (RADV %u), CB_COLOR0_INFO 0x%08x = R8G8B8A8's with COMP_SWAP = SWAP_ALT",
	      rtb.pitch_bytes, pbgra, rtb.cb[4]);
	{
		char e[160];
		model_init(&g_radv_bgra);
		if (replay(&g_radv_bgra, bpre, bpre_n, e, sizeof e) || replay(&g_radv_bgra, bmain, bmain_n, e, sizeof e)) {
			printf("[FAIL] RADV B8G8R8A8 IBs: %s\n", e);
			return 3;
		}
	}
	ariel_cmd_begin(&cb, &mem);
	int nb = record(&cb, &g, &vs, &ps, &rtb, CTL_NONE);
	bool bran = nb > 0 && run(&g_ctl, buf, (unsigned)nb);
	if (bran)
		compare(&cr, false, &g_radv_bgra, &g_ctl);
	check(bran && g_radv_bgra.drawn && !cr.unexpected,
	      "B8G8R8A8: %u registers equal, %u expected differences (the same list as above), %u unexpected%s%s",
	      bran ? cr.same : 0, bran ? cr.expected : 0, bran ? cr.unexpected : 0,
	      bran && cr.unexpected ? "; first: " : "", bran && cr.unexpected ? cr.first : "");
	/* control: the R8G8B8A8 IB against RADV's B8G8R8A8 one must differ (in CB_COLOR0_INFO) */
	compare(&cr, false, &g_radv_bgra, &g_ours);
	check(cr.unexpected > 0 && strstr(cr.first, "CB_COLOR0_INFO"),
	      "control: the R8G8B8A8 IB against RADV's B8G8R8A8 -> %u unexpected (first: %s)", cr.unexpected,
	      cr.first[0] ? cr.first : "-");

	/* ---- 6. depth (Phase 3 step 3): RADV's IBs for the triangle + D32 / D16, no HTILE ---- */
	printf("---- depth target (64KB_Z_X, no HTILE) + test LESS / writes on, RADV vs SDK ----\n");
	struct ariel_shader_blob zb;
	struct ariel_vs vsz;
	bool zok = !ariel_shader_blob_parse(vsz_blob, vsz_size, &zb, err, sizeof err) &&
		   !ariel_vs_init(&vsz, &g, &zb.gfx, RADV_VS_VA, err, sizeof err);
	check(zok && vsz.abi.arg_bytes == 28 && vsz.user_sgprs == 8, "tri_z_vs: 28-byte arguments, 8 user SGPRs (the base vertex + 7)%s%s",
	      zok ? "" : ": ", zok ? "" : err);
	if (!zok)
		return 3;
	/* RADV's depth image address (tri_depth_ibs.txt: DB_Z_READ_BASE 0x0100e000, _HI 0x80), in its
	 * canonical form (0xffff8001_00e00000), as the color target's */
	const uint64_t radv_ds_va = VA_CANON((0x80ull << 40) | (0x0100e000ull << 8));
	struct ariel_depth_control dc;
	ariel_depth_control_init(&dc, true, true, ARIEL_COMPARE_LESS);
	struct ariel_depth_control doff;
	ariel_depth_control_init(&doff, false, true, ARIEL_COMPARE_LESS);
	check(dc.db_depth_control == 0x00700716u && doff.db_depth_control == 0x00700770u,
	      "depth control: LESS + writes 0x%08x (RADV 0x00700716), test off 0x%08x (= the default state's)",
	      dc.db_depth_control, doff.db_depth_control);
	static const struct {
		const char *ref;
		uint32_t format;
		const char *name;
	} zcase[] = {
		{ "tri_depth", ARIEL_DEPTH_D32_FLOAT, "D32_FLOAT" },
		{ "tri_depth16", ARIEL_DEPTH_D16_UNORM, "D16_UNORM" },
	};
	struct ariel_depth_target dts[2];
	static uint32_t zib[2][8192];
	int zn[2] = { -1, -1 };
	for (unsigned k = 0; k < 2; k++) {
		struct ariel_depth_target_desc zd = { .va = radv_ds_va, .width = RT_W, .height = RT_H,
						      .format = zcase[k].format };
		bool ini = !ariel_depth_target_init(&dts[k], &zd, err, sizeof err);
		struct ariel_cmdbuf zc;
		struct ariel_alloc zm = { .va = 0x200000, .cpu = zib[k], .size = sizeof zib[k] };
		ariel_cmd_begin(&zc, &zm);
		zn[k] = ini ? record_depth(&zc, &g, &vsz, &ps, &rt, &dts[k], &dc, ZCTL_NONE) : -1;
		bool ran = zn[k] > 0 && load_ref(&g_radv_z, refdir, zcase[k].ref) && run(&g_ctl, zib[k], (unsigned)zn[k]);
		if (ran)
			compare(&cr, k == 0, &g_radv_z, &g_ctl);
		check(ran && !cr.unexpected,
		      "%s: %u registers equal, %u expected differences, %u unexpected%s%s", zcase[k].name,
		      ran ? cr.same : 0, ran ? cr.expected : 0, ran ? cr.unexpected : 0,
		      ran && cr.unexpected ? "; first: " : "", ran && cr.unexpected ? cr.first : (ini ? "" : err));
	}
	/* controls on the D32 IB: each defect must be seen against RADV's D32 */
	if (zn[0] > 0 && load_ref(&g_radv_z, refdir, "tri_depth")) {
		const struct {
			const char *what;
			uint32_t reg, x;
		} zp[] = {
			{ "ZFUNC LESS -> NEVER", R_DB_DEPTH_CONTROL, ARIEL_COMPARE_LESS << 4 },
			{ "Z_WRITE_ENABLE off", R_DB_DEPTH_CONTROL, 1u << 2 },
			{ "SW_MODE 24 -> 0 (linear)", R_DB_Z_INFO, DB_Z_INFO_SW_MODE(DB_SW_MODE_64KB_Z_X) },
			{ "DEPTH_COMPRESS_DISABLE dropped", R_DB_RENDER_CONTROL, DB_RC_DEPTH_COMPRESS_DISABLE },
			{ "DB_Z_WRITE_BASE off by 256 bytes", R_DB_DEPTH_INFO + 20, 1 },
			{ "DB_DEPTH_SIZE_XY X_MAX off by one", R_DB_DEPTH_SIZE_XY, 1 },
			/* the address bits 47..40, where a canonical high address differs from a low one */
			{ "DB_Z_READ_BASE_HI 0x80 -> 0x00", R_DB_Z_READ_BASE_HI, 0x80 },
			{ "DB_STENCIL_READ_BASE_HI 0x80 -> 0x00", R_DB_Z_READ_BASE_HI + 4, 0x80 },
			{ "DB_Z_WRITE_BASE_HI 0x80 -> 0x00", R_DB_Z_READ_BASE_HI + 8, 0x80 },
			{ "DB_STENCIL_WRITE_BASE_HI 0x80 -> 0x00", R_DB_Z_READ_BASE_HI + 12, 0x80 },
		};
		for (unsigned k = 0; k < sizeof zp / sizeof zp[0]; k++) {
			memcpy(c, zib[0], zn[0] * 4);
			bool seen = poke_last(c, zn[0], zp[k].reg, ARIEL_CONTEXT_REG_BASE, PM4_OP_SET_CONTEXT_REG, zp[k].x) &&
				    run(&g_ctl, c, (unsigned)zn[0]);
			if (seen) {
				compare(&cr, false, &g_radv_z, &g_ctl);
				seen = cr.unexpected > 0;
			}
			check(seen, "control: %s -> %u unexpected (first: %s)", zp[k].what, seen ? cr.unexpected : 0,
			      seen ? cr.first : "-");
		}
		const struct {
			enum zctl z;
			const char *what;
		} zr[] = {
			{ ZCTL_NO_DEPTH_TARGET, "ariel_cmd_set_depth_target() not called" },
			{ ZCTL_NO_DEPTH_CONTROL, "ariel_cmd_set_depth_control() not called" },
		};
		for (unsigned k = 0; k < sizeof zr / sizeof zr[0]; k++) {
			struct ariel_cmdbuf zc;
			ariel_cmd_begin(&zc, &mem);
			int len = record_depth(&zc, &g, &vsz, &ps, &rt, &dts[0], &dc, zr[k].z);
			bool seen = len > 0 && run(&g_ctl, buf, (unsigned)len);
			if (seen) {
				compare(&cr, false, &g_radv_z, &g_ctl);
				seen = cr.unexpected > 0;
			}
			check(seen, "control: %s -> %u unexpected (first: %s)", zr[k].what, seen ? cr.unexpected : 0,
			      seen ? cr.first : "-");
		}
		/* the D16 IB against RADV's D32 one: must differ in DB_Z_INFO (FORMAT) */
		bool seen = zn[1] > 0 && run(&g_ctl, zib[1], (unsigned)zn[1]);
		if (seen) {
			compare(&cr, false, &g_radv_z, &g_ctl);
			seen = cr.unexpected == 2 && strstr(cr.first, "DB_Z_INFO");
		}
		check(seen, "control: the D16 IB against RADV's D32 -> %u unexpected (first: %s; RADV: 2 registers)",
		      cr.unexpected, cr.first[0] ? cr.first : "-");
	} else {
		check(false, "D32 controls: no IB or reference");
	}
	/* set_depth_target(NULL) after a depth target = no depth. RADV's own null state
	 * (radv_gfx6_emit_null_ds_state) writes only DB_Z_INFO / DB_STENCIL_INFO (INVALID),
	 * DB_RENDER_CONTROL and DB_RENDER_OVERRIDE2, so the surface registers keep the last target's
	 * values, inert with Z_INVALID. The SDK does the same: the no-depth triangle must equal RADV's
	 * except EXACTLY these 11 registers, each of which must differ (still the D32 target's). */
	{
		static const uint32_t k_stale[11] = {
			R_DB_DEPTH_VIEW, R_DB_DEPTH_SIZE_XY, R_DB_DEPTH_INFO, R_DB_DEPTH_INFO + 12, R_DB_DEPTH_INFO + 16,
			R_DB_DEPTH_INFO + 20, R_DB_DEPTH_INFO + 24, R_DB_Z_READ_BASE_HI, R_DB_Z_READ_BASE_HI + 4,
			R_DB_Z_READ_BASE_HI + 8, R_DB_Z_READ_BASE_HI + 12,
		};
		struct ariel_cmdbuf zc;
		ariel_cmd_begin(&zc, &mem);
		bool ok = ariel_cmd_gfx_default_state(&zc, &g) && ariel_cmd_set_depth_target(&zc, &dts[0]) &&
			  ariel_cmd_set_depth_control(&zc, &dc) && ariel_cmd_set_depth_target(&zc, NULL) &&
			  ariel_cmd_set_depth_control(&zc, &doff);
		unsigned pre_dw = zc.cdw;
		/* then the step 1 triangle without its default state (already recorded above) */
		int len = ok ? record(&zc, &g, &vs, &ps, &rt, CTL_NO_DEFAULT) : -1;
		bool ran = len > (int)pre_dw && run(&g_ctl, buf, (unsigned)len);
		unsigned stale = 0;
		if (ran) {
			for (unsigned k = 0; k < 11; k++) {
				unsigned i = (k_stale[k] - ARIEL_CONTEXT_REG_BASE) / 4;
				stale += g_ctl.ctx_st[i] && g_ctl.ctx[i] != g_radv.ctx[i];
				g_ctl.ctx[i] = g_radv.ctx[i];
				g_ctl.ctx_st[i] = g_radv.ctx_st[i];
			}
			compare(&cr, false, &g_radv, &g_ctl);
		}
		check(ran && stale == 11 && !cr.unexpected,
		      "set_depth_target(NULL) + test off after a D32 target: the no-depth triangle = RADV's except the "
		      "%u (of 11) surface registers RADV's null state also leaves, %u other unexpected%s%s", stale,
		      ran ? cr.unexpected : 0, ran && cr.unexpected ? "; first: " : "", ran && cr.unexpected ? cr.first : "");
	}
	/* layout = RADV's VkMemoryRequirements at ten format / size pairs */
	{
		snprintf(path, sizeof path, "%s/tri_depth_sizes.txt", refdir);
		FILE *f = fopen(path, "r");
		unsigned rows = 0, good = 0;
		char line[256], fmt[32];
		unsigned w, h, al;
		unsigned long long sz;
		while (f && fgets(line, sizeof line, f))
			if (sscanf(line, "[depth] %31s %ux%u optimal, %llu bytes, alignment %u", fmt, &w, &h, &sz, &al) == 5) {
				uint32_t format = !strcmp(fmt, "D32_SFLOAT") ? ARIEL_DEPTH_D32_FLOAT : ARIEL_DEPTH_D16_UNORM;
				uint64_t s;
				uint32_t a;
				rows++;
				if (!ariel_depth_target_layout(format, w, h, &s, &a) && s == sz && a == al)
					good++;
				else
					printf("[FAIL] layout %s %ux%u: ours %llu / %u, RADV %llu / %u\n", fmt, w, h,
					       (unsigned long long)s, a, sz, al);
			}
		if (f)
			fclose(f);
		check(rows == 10 && good == rows, "depth layout = RADV's size and alignment at %u of %u sizes", good, rows);
	}
	/* argument checks and clear words */
	{
		struct ariel_depth_target bz;
		struct ariel_depth_target_desc zd = { .va = radv_ds_va, .width = RT_W, .height = RT_H,
						      .format = ARIEL_DEPTH_D32_FLOAT };
		struct ariel_depth_target_desc b1 = zd, b2 = zd, b3 = zd;
		b1.va += 32768;
		b2.format = 3;
		b3.height = 16385;
		bool z1 = ariel_depth_target_init(&bz, &b1, NULL, 0) != 0;
		bool z2 = ariel_depth_target_init(&bz, &b2, NULL, 0) != 0;
		bool z3 = ariel_depth_target_init(&bz, &b3, NULL, 0) != 0;
		check(z1 && z2 && z3, "depth target refused: 32 KiB-aligned address, unknown format, 16385 high");
		/* the address (sdk/PROPOSAL-canonical-va.md), as the color target's: RADV's canonical high
		 * address encodes its low 48 bits ([M-DS]: the four bases = va >> 8, the four _BASE_HI the
		 * 8-bit BASE_HI = va >> 40; compared with RADV's IB above); a low one as before the rule */
		struct ariel_depth_target lo, x;
		struct ariel_depth_target_desc ld = zd;
		ld.va = VA48(radv_ds_va) & ~(1ull << 47);
		bool lok = !ariel_depth_target_init(&lo, &ld, err, sizeof err);
		memcpy(&x, &lo, sizeof x);
		x.va = dts[0].va;
		x.base_hi = dts[0].base_hi;
		check(dts[0].va == radv_ds_va && dts[0].base == (uint32_t)(VA48(radv_ds_va) >> 8) &&
		      dts[0].base_hi == (uint32_t)(VA48(radv_ds_va) >> 40) && dts[0].base == 0x0100e000u && dts[0].base_hi == 0x80u &&
		      lok && lo.base == dts[0].base && !lo.base_hi && !memcmp(&x, &dts[0], sizeof x),
		      "depth target at the canonical 0x%016llx: bases 0x%08x, _BASE_HI 0x%02x = the low 48 bits (RADV: "
		      "0x0100e000, 0x80); at the low 0x%016llx: _BASE_HI 0, every other word equal",
		      (unsigned long long)radv_ds_va, dts[0].base, dts[0].base_hi, (unsigned long long)ld.va);
		static const uint64_t k_bad[4] = { VA48(radv_ds_va), 0x0000800000000000ull, 0xFFFF000000000000ull,
						   0x0001000000000000ull };
		unsigned refused = 0;
		for (unsigned k = 0; k < 4; k++) {
			ld.va = k_bad[k];
			char why[160] = "";
			refused += ariel_depth_target_init(&bz, &ld, why, sizeof why) != 0 &&
				   strstr(why, "is not a canonical 48-bit GPU address") != NULL;
		}
		char why[160] = "";
		bool other = ariel_depth_target_init(&bz, &b1, why, sizeof why) != 0 && !strstr(why, "canonical");
		check(refused == 4 && other && VA_CANON(k_bad[0]) == radv_ds_va,
		      "depth target refused as \"not a canonical 48-bit GPU address\": %u of 4 (0x0000800100e00000 = RADV's "
		      "masked to 48 bits, 0x0000800000000000, 0xffff000000000000, 0x0001000000000000); control: the canonical "
		      "address + 32 KiB is refused as \"%s\"", refused, why);
		uint32_t w1 = ariel_depth_clear_word(ARIEL_DEPTH_D32_FLOAT, 1.0f);
		uint32_t w2 = ariel_depth_clear_word(ARIEL_DEPTH_D16_UNORM, 1.0f);
		uint32_t w3 = ariel_depth_clear_word(ARIEL_DEPTH_D16_UNORM, 0.25f);
		check(w1 == 0x3F800000u && w2 == 0xFFFFFFFFu && w3 == 0x40004000u,
		      "clear words: D32 1.0 0x%08x, D16 1.0 0x%08x, D16 0.25 0x%08x (16383.75 -> 16384)", w1, w2, w3);
	}

	/* ---- 7. varyings (Phase 3 step 4a) and a texture in the PS (4b): tri_uv / tri_tex ---- */
	printf("---- varyings (tri_uv: smooth + flat) and a texture in the PS (tri_tex), RADV vs SDK ----\n");
	{
		struct ariel_shader_blob ib[4];
		struct ariel_vs uvs, tvs;
		struct ariel_ps ups, tps;
		bool lok = true;
		for (unsigned k = 0; k < 4 && lok; k++)
			lok = io_size[k] && !ariel_shader_blob_parse(io_blob[k], io_size[k], &ib[k], err, sizeof err);
		lok = lok && !ariel_vs_init(&uvs, &g, &ib[0].gfx, RADV_VS_VA, err, sizeof err) &&
		      !ariel_ps_init(&ups, &ib[1].gfx, RADV_PS_VA, err, sizeof err) &&
		      !ariel_vs_init(&tvs, &g, &ib[2].gfx, RADV_VS_VA, err, sizeof err) &&
		      !ariel_ps_init(&tps, &ib[3].gfx, RADV_PS_VA, err, sizeof err);
		check(lok && uvs.param_mask == 0x3 && ups.input_mask == 0x3 && ups.flat_mask == 0x2 &&
		      tvs.param_mask == 0x1 && tps.input_mask == 0x1 && !tps.flat_mask && tps.abi.res.num == 2,
		      "tri_uv VS params 0x%x, PS inputs 0x%x flat 0x%x; tri_tex VS 0x%x, PS 0x%x with a 2-binding table%s%s",
		      lok ? uvs.param_mask : 0, lok ? ups.input_mask : 0, lok ? ups.flat_mask : 0,
		      lok ? tvs.param_mask : 0, lok ? tps.input_mask : 0, lok ? "" : ": ", lok ? "" : err);
		if (!lok)
			return 3;
		struct ariel_ps_inputs uin, tin;
		ariel_ps_inputs_init(&uin, &uvs, &ups);
		ariel_ps_inputs_init(&tin, &tvs, &tps);
		check(uin.n == 2 && uin.cntl[0] == 0x00000000u && uin.cntl[1] == 0x00000401u && !uin.defaulted &&
		      tin.n == 1 && tin.cntl[0] == 0 && !tin.defaulted,
		      "input tables: tri_uv %u entries 0x%08x 0x%08x (RADV 0x00000000 0x00000401), tri_tex %u entry 0x%08x",
		      uin.n, uin.cntl[0], uin.cntl[1], tin.n, tin.cntl[0]);
		/* ariel_ps_inputs_init() on its own: holes, the default value, all 32, none */
		{
			struct ariel_vs v = { .param_mask = 0x29 };             /* locations 0, 3, 5 */
			struct ariel_ps q = { .input_mask = 0xA8, .flat_mask = 0x08 };  /* 3 flat, 5, 7 */
			struct ariel_ps_inputs t;
			ariel_ps_inputs_init(&t, &v, &q);
			bool h = t.n == 3 && t.cntl[0] == (1u | PS_INPUT_CNTL_FLAT_SHADE) && t.cntl[1] == 2u &&
				 t.cntl[2] == PS_INPUT_CNTL_USE_DEFAULT && t.defaulted == 0x80;
			struct ariel_vs va = { .param_mask = ~0u };
			struct ariel_ps qa = { .input_mask = ~0u, .flat_mask = 0x80000000u };
			ariel_ps_inputs_init(&t, &va, &qa);
			bool all = t.n == 32 && !t.defaulted && t.cntl[31] == (31u | PS_INPUT_CNTL_FLAT_SHADE);
			for (unsigned i = 0; i < 31; i++)
				all &= t.cntl[i] == i;
			struct ariel_vs vn = { 0 };
			struct ariel_ps qn = { 0 };
			ariel_ps_inputs_init(&t, &vn, &qn);
			bool none = !t.n;
			check(h && all && none, "ariel_ps_inputs_init: VS {0,3,5} x PS {3 flat,5,7} = 0x401, 0x2, default "
			      "(location 7); 32 x 32 = 0..31; no inputs = empty table");
		}
		/* tri_tex's table: RADV's descriptor set address (tri_tex_ibs.txt: SPI_SHADER_USER_DATA_PS_2
		 * 0x00041000) in the va32 window */
		uint64_t tab = ((uint64_t)tps.abi.res.address32_hi << 32) | 0x00041000u;
		static uint32_t iob[2][8192];
		int ion[2];
		const struct {
			const char *ref, *what;
			const struct ariel_vs *vs;
			const struct ariel_ps *ps;
			const struct ariel_ps_inputs *in;
			const void *psa;
			size_t n;
		} ic[2] = {
			{ "tri_uv", "tri_uv (smooth + flat)", &uvs, &ups, &uin, NULL, 0 },
			{ "tri_tex", "tri_tex (texture at a smooth uv)", &tvs, &tps, &tin, &tab, 8 },
		};
		for (unsigned k = 0; k < 2; k++) {
			struct ariel_cmdbuf ioc;
			struct ariel_alloc im = { .va = 0x200000, .cpu = iob[k], .size = sizeof iob[k] };
			ariel_cmd_begin(&ioc, &im);
			ion[k] = record_io(&ioc, &g, ic[k].vs, ic[k].ps, ic[k].in, &rt, ic[k].psa, ic[k].n, IOCTL_NONE);
			bool ran = ion[k] > 0 && load_ref(&g_radv_z, refdir, ic[k].ref) && run(&g_ctl, iob[k], (unsigned)ion[k]);
			if (ran)
				compare(&cr, k == 0, &g_radv_z, &g_ctl);
			check(ran && !cr.unexpected, "%s: %u registers equal, %u expected differences, %u unexpected%s%s",
			      ic[k].what, ran ? cr.same : 0, ran ? cr.expected : 0, ran ? cr.unexpected : 0,
			      ran && cr.unexpected ? "; first: " : "", ran && cr.unexpected ? cr.first : "");
		}
		/* controls on tri_uv: each defect must be seen against RADV's tri_uv */
		if (ion[0] > 0 && load_ref(&g_radv_z, refdir, "tri_uv")) {
			struct ariel_ps_inputs sw = uin, nf = uin, dv;
			sw.cntl[0] = uin.cntl[1];
			sw.cntl[1] = uin.cntl[0];
			nf.cntl[1] &= ~PS_INPUT_CNTL_FLAT_SHADE;
			ariel_ps_inputs_init(&dv, &vs, &ups);           /* step 1's VS: writes no varying */
			const struct {
				const char *what;
				const struct ariel_vs *vs;
				const struct ariel_ps_inputs *in;
				enum ioctl c;
			} cc[] = {
				{ "input table entries swapped", &uvs, &sw, IOCTL_NONE },
				{ "FLAT_SHADE dropped on input 1", &uvs, &nf, IOCTL_NONE },
				{ "ariel_cmd_set_ps_inputs() not called", &uvs, &uin, IOCTL_NO_INPUTS },
				{ "table built with tri_vs (no outputs: both inputs DEFAULT_VAL)", &uvs, &dv, IOCTL_NONE },
				{ "tri_vs bound instead (NO_PC_EXPORT, no parameters)", &vs, &dv, IOCTL_NONE },
			};
			check(dv.defaulted == 0x3 && dv.cntl[0] == PS_INPUT_CNTL_USE_DEFAULT &&
			      dv.cntl[1] == PS_INPUT_CNTL_USE_DEFAULT, "tri_vs x tri_uv_fs: both inputs default (0x%x)",
			      dv.defaulted);
			for (unsigned k = 0; k < sizeof cc / sizeof cc[0]; k++) {
				struct ariel_cmdbuf ioc;
				ariel_cmd_begin(&ioc, &mem);
				int len = record_io(&ioc, &g, cc[k].vs, &ups, cc[k].in, &rt, NULL, 0, cc[k].c);
				bool seen = len > 0 && run(&g_ctl, buf, (unsigned)len);
				if (seen) {
					compare(&cr, false, &g_radv_z, &g_ctl);
					seen = cr.unexpected > 0;
				}
				check(seen, "control: %s -> %u unexpected (first: %s)", cc[k].what, seen ? cr.unexpected : 0,
				      seen ? cr.first : "-");
			}
			memcpy(c, iob[0], ion[0] * 4);
			bool seen = poke_last(c, ion[0], R_SPI_PS_IN_CONTROL, ARIEL_CONTEXT_REG_BASE, PM4_OP_SET_CONTEXT_REG, 1) &&
				    run(&g_ctl, c, (unsigned)ion[0]);
			if (seen) {
				compare(&cr, false, &g_radv_z, &g_ctl);
				seen = cr.unexpected > 0;
			}
			check(seen, "control: NUM_INTERP 2 -> 3 -> %u unexpected (first: %s)", seen ? cr.unexpected : 0,
			      seen ? cr.first : "-");
			/* the tri_tex IB against RADV's tri_uv: must differ (other shaders, one input) */
			seen = ion[1] > 0 && run(&g_ctl, iob[1], (unsigned)ion[1]);
			if (seen) {
				compare(&cr, false, &g_radv_z, &g_ctl);
				seen = cr.unexpected > 0;
			}
			check(seen, "control: the tri_tex IB against RADV's tri_uv -> %u unexpected", cr.unexpected);
		} else {
			check(false, "tri_uv controls: no IB or reference");
		}
		/* control on tri_tex: another table address is seen (the PS argument) */
		if (ion[1] > 0 && load_ref(&g_radv_z, refdir, "tri_tex")) {
			uint64_t other = tab + 0x100;
			struct ariel_cmdbuf ioc;
			ariel_cmd_begin(&ioc, &mem);
			int len = record_io(&ioc, &g, &tvs, &tps, &tin, &rt, &other, 8, IOCTL_NONE);
			bool seen = len > 0 && run(&g_ctl, buf, (unsigned)len);
			if (seen) {
				compare(&cr, false, &g_radv_z, &g_ctl);
				seen = cr.unexpected > 0;
			}
			check(seen, "control: tri_tex with the table 256 bytes off -> %u unexpected (first: %s)",
			      seen ? cr.unexpected : 0, seen ? cr.first : "-");
		}
	}

	/* ---- 8. the cube (Phase 3 step 5b): vertex input, indexed draw, a UBO in the VS, culling ---- */
	printf("---- the cube: vertex buffer table, 16-bit indices, UBO in the VS, cull back, D32 depth, RADV vs SDK ----\n");
	test_cube(cube_blob, cube_size, io_blob[3], io_size[3], &g, &rt, refdir);

	/* ---- 9. the NGG vertex stage (sdk/PROPOSAL-ngg.md): every draw above, RADV vs SDK ---- */
	printf("---- the NGG vertex stage: the five draws in RADV's configuration and in the default, RADV vs SDK ----\n");
	test_ngg(&g, &rt, (const uint32_t (*)[N_NGG_DRAWS][4096])ngg_blob, (const size_t (*)[N_NGG_DRAWS])ngg_size,
		 cube_blob, cube_size, ps_blob, ps_size, io_blob[1], io_size[1], io_blob[3], io_size[3], refdir, NULL, NULL);
	/* the same draws on other CU maps (sdk/PROPOSAL-ngg-late-alloc.md check 5): RADV on the drm-shim's
	 * gfx1013 with the map's cu_bitmap (tools/radv_draw_ref `make ngg_cu`), Ariel's loader on the same
	 * device info; 36 = the board's v4 map 0x1f,0x0f,0x1f,0x0f, 40 = every WGP */
	{
		static const struct { const char *dir, *tag; uint32_t cu[4]; } k_cu[] = {
			{ "cu36", "36 CUs: ", { 0x3ffu, 0xffu, 0x3ffu, 0xffu } },
			{ "cu40", "40 CUs: ", { 0x3ffu, 0x3ffu, 0x3ffu, 0x3ffu } },
		};
		for (unsigned i = 0; i < sizeof k_cu / sizeof k_cu[0]; i++) {
			struct ariel_device dcu = dev;
			struct ariel_gfx_device gcu;
			char dir[512];
			unsigned n = 0;
			for (unsigned j = 0; j < 4; j++) {
				dcu.info.cu_bitmap[j / 2][j % 2] = k_cu[i].cu[j];
				n += (unsigned)__builtin_popcount(k_cu[i].cu[j]);
			}
			dcu.info.cu_active_number = n;
			snprintf(dir, sizeof dir, "%s/%s", refdir, k_cu[i].dir);
			printf("---- the NGG vertex stage on %u CUs (radv_ref/%s), RADV vs SDK ----\n", n, k_cu[i].dir);
			bool gok = !ariel_gfx_device_init(&gcu, &dcu);
			check(gok, "device: %u CUs, min_good_cu_per_sa %u", n, gok ? gcu.min_good_cu_per_sa : 0);
			if (gok)
				test_ngg(&gcu, &rt, (const uint32_t (*)[N_NGG_DRAWS][4096])ngg_blob,
					 (const size_t (*)[N_NGG_DRAWS])ngg_size, cube_blob, cube_size, ps_blob, ps_size, io_blob[1],
					 io_size[1], io_blob[3], io_size[3], dir, k_cu[i].tag, &g);
		}
	}

	/* ---- 10. blending (sdk/PROPOSAL-blend.md): the blend control, the blend color, the target mask ---- */
	printf("---- blending: CB_BLENDn_CONTROL, the blend color, CB_TARGET_MASK against RADV's blend references ----\n");
	test_blend(&g, &rt, &rtb, ngg_blob[0][0], ngg_size[0][0], ngg_blob[1][0], ngg_size[1][0], ps_blob, ps_size, refdir);

	/* ---- 11. HTILE (sdk/PROPOSAL-htile.md): the NGG depth triangle against RADV's default HTILE ---- */
	printf("---- HTILE: TC-compatible and depth-only, init and fast clear, against RADV's htile_* references ----\n");
	test_htile(&g, &rt, ngg_blob[0][1], ngg_size[0][1], ps_blob, ps_size, refdir);

	/* ---- 12. instanced draws (sdk/PROPOSAL-instancing.md): the count, the start instance ---- */
	printf("---- instanced draws: NUM_INSTANCES, the start instance, per-instance attributes, against RADV's inst_* ----\n");
	test_inst(&g, &rt, ngg_blob[0][4], ngg_size[0][4], (const uint32_t (*)[2][4096])inst_blob,
		  (const size_t (*)[2])inst_size, io_blob[3], io_size[3], argv[24]);

	/* ---- 13. the compute queue's preamble (sdk/PROPOSAL-compute-queue/proposal.md, 4A) ---- */
	printf("---- the compute queue's preamble: ariel_cmd_compute_system_preamble() against RADV's compute block ----\n");
	test_compute_preamble(&g, pre, npre, argv[24]);

	printf(g_fail ? "[FAIL] %u check(s) failed\n" : "[ok] all checks passed\n", g_fail);
	free(bpre);
	free(bmain);
	free(pre);
	free(mainib);
	return g_fail ? 3 : 0;
}
