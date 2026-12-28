/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a pixel wave with no live lane that ends with `exp mrtN off, off, off, off done (compr) vm`:
 * the program forms, the draws, the recorder and the checker shared by nolane_test (the board) and
 * nolane_check (CPU only).
 *
 * The forms (k_nl_form) are those of a title's 1059 pixel programs with that ending, counted 2026-12-26 with
 * tools/shader_export_scan.py: the target of the empty export and the context registers of the shader header
 * that carries the program (its cx_registers table). In every one of them the target's own format is not 0,
 * KILL_ENABLE is set, SPI_BARYC_CNTL is 0x01000000 and PA_SC_SHADER_CONTROL 0.
 * Register addresses and fields: Mesa 26.2.6 src/amd/registers/gfx10.json. DB_SHADER_CONTROL: Z_EXPORT_ENABLE
 * [0], Z_ORDER [5:4] 1 = EARLY_Z_THEN_LATE_Z, KILL_ENABLE [6], MASK_EXPORT_ENABLE [8],
 * ALPHA_TO_MASK_DISABLE [11], DUAL_QUAD_DISABLE [15] (clear in the title's words; RADV sets it).
 * SPI_SHADER_EX_FORMAT: 1 = 32_R, 4 = FP16_ABGR, 9 = 32_ABGR. SPI_PS_IN_CONTROL: BC_OPTIMIZE_DISABLE [14],
 * PS_W32_EN [15]. EXP: enables [3:0], target [9:4] (0-7 color, 8 mrtz, 9 null), COMPR [10], DONE [11],
 * VM [12], bits 31:26 = 0x3e (LLVM 22 SIInstrFormats.td, class EXPe).
 */
#ifndef ARIEL_NOLANE_H
#define ARIEL_NOLANE_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "ariel/draw.h"

/* ---- the forms ---- */
#define NL_BC_OPTIMIZE_DISABLE  (1u << 14)
#define NL_PS_W32_EN            (1u << 15)
#define NL_BARYC_CNTL           (1u << 24)      /* FRONT_FACE_ALL_BITS */
#define NL_TARGETS              5u

struct nl_form {
	const char *name, *blob;
	unsigned programs;              /* of the 1059; 0: not a form of the title */
	unsigned mrts;
	uint32_t end_exp;               /* the first dword of the no-lane export */
	uint32_t z_format, col_format, shader_mask, db_shader_control;
	uint32_t in_control;            /* bits of SPI_PS_IN_CONTROL besides NUM_INTERP, most common in the form */
};

static const struct nl_form k_nl_form[] = {
	{ "null", "tests/graphics/nolane_null_fs.asb", 0, 1, 0xF8001890u, 0, 0x4u, 0xFu, 0x50u, 0 },
	{ "mrt0", "tests/graphics/nolane_mrt0_fs.asb", 54, 1, 0xF8001C00u, 0, 0x4u, 0xFu, 0x50u, 0 },
	/* the same code: CB_SHADER_MASK without alpha */
	{ "mrt0-rgb", "tests/graphics/nolane_mrt0_fs.asb", 1, 1, 0xF8001C00u, 0, 0x4u, 0x7u, 0x50u, 0 },
	{ "mrt1", "tests/graphics/nolane_mrt1_fs.asb", 360, 2, 0xF8001C10u, 0, 0x44u, 0xFFu, 0x50u, NL_BC_OPTIMIZE_DISABLE },
	{ "mrt1-w32", "tests/graphics/nolane_mrt1_w32_fs.asb", 4, 2, 0xF8001C10u, 0, 0x44u, 0xFFu, 0x50u, NL_PS_W32_EN },
	{ "mrt4", "tests/graphics/nolane_mrt4_fs.asb", 597, 5, 0xF8001C40u, 0, 0x44444u, 0xFFFFFu, 0x50u,
	  NL_BC_OPTIMIZE_DISABLE },
	{ "mask1", "tests/graphics/nolane_mask1_fs.asb", 24, 1, 0xF8001880u, 9, 0x4u, 0xFu, 0x950u, 0 },
	{ "mask2", "tests/graphics/nolane_mask2_fs.asb", 16, 2, 0xF8001880u, 9, 0x44u, 0xFFu, 0x950u, NL_BC_OPTIMIZE_DISABLE },
	{ "depth1", "tests/graphics/nolane_depth1_fs.asb", 1, 1, 0xF8001880u, 1, 0x4u, 0xFu, 0x51u, 0 },
	{ "depth2", "tests/graphics/nolane_depth2_fs.asb", 2, 2, 0xF8001880u, 1, 0x44u, 0xFFu, 0x51u, 0 },
};
#define NL_FORMS                (sizeof k_nl_form / sizeof k_nl_form[0])

/* ---- the shape of a program: nolane_fs.s and nothing else ----
 * NULL if every path of `c` ends right after an export with done; else what is wrong. It walks no control flow: it
 * demands two s_endpgm, one branch (s_cbranch_scc0 to the instruction after the first of them) and no other SOPP
 * instruction, each s_endpgm after an export with done, and the last block word for word. An operand dword that
 * looks like a SOPP instruction makes it refuse, never accept. */
#define NL_S_ENDPGM             0xBF810000u     /* SOPP op 1 (LLVM SOPInstructions.td) */
#define NL_S_CBRANCH_SCC0       0xBF84u         /* SOPP op 4: the high half */
static inline const char *nl_code_bad(const uint32_t *c, unsigned n, const struct nl_form *f)
{
	/* exec = 0: s_mov_b64 exec, 0 / s_mov_b32 exec_lo, 0 */
	const uint32_t zero = f->in_control & NL_PS_W32_EN ? 0xBEFE0380u : 0xBEFE0480u;
	unsigned end[2] = { 0, 0 }, ends = 0, branch = 0, branches = 0;
	for (unsigned i = 0; i < n; i++) {
		if (c[i] >> 23 != 0x17Fu)       /* SOPP: bits 31:23 */
			continue;
		if (c[i] == NL_S_ENDPGM) {
			if (ends < 2)
				end[ends] = i;
			ends++;
		} else if (c[i] >> 16 == NL_S_CBRANCH_SCC0) {
			branch = i;
			branches++;
		} else
			return "a SOPP instruction that is neither s_endpgm nor s_cbranch_scc0";
	}
	if (ends != 2 || branches != 1)
		return "not two s_endpgm and one branch";
	if (end[1] != n - 1 || end[0] < 2 || end[1] != end[0] + 4)
		return "the last block is not three instructions";
	if (branch > end[0] || branch + 1 + (int16_t)(c[branch] & 0xFFFFu) != end[0] + 1)
		return "the branch does not go to the last block";
	const uint32_t live = c[end[0] - 2];
	if (live >> 26 != 0x3Eu || !(live >> 11 & 1u) || (live & 0x3FFu) != 0xFu)
		return "the live path does not end with exp mrt0 ... done";
	if (c[end[0] + 1] != zero || c[end[0] + 2] != f->end_exp || c[end[0] + 3])
		return "the last block is not exec = 0 and the form's export";
	if (f->end_exp >> 26 != 0x3Eu || !(f->end_exp >> 11 & 1u))
		return "the form's own export has no done";
	return NULL;
}

/* ---- the draws ----
 * One triangle that covers the target (512 x 512), cut by the scissor to 480 x 448 at (16, 16): 215040 pixels.
 * tri_uv_vs gives vertex 1 weight 1, so attr0.y = (x + 0.5) / 1024 at pixel column x, whatever y is, and the
 * shader kills fract(attr0.y * scale) < threshold. Every column is at least half a pixel from a threshold: 2^-11
 * of attr0.y, some 2^12 times the rounding of FP32 there. */
#define NL_W                    512u
#define NL_H                    512u
#define NL_X                    16u
#define NL_Y                    16u
#define NL_RW                   480u
#define NL_RH                   448u
#define NL_LAST_X               256u            /* NL_MANY: the last, live draw's left edge */
#define NL_SPLIT_X              259u            /* odd: the line cuts 2 x 2 quads */
#define NL_MANY_DRAWS           64u
static const float k_nl_tri[6] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };

enum nl_draw {
	NL_LIVE,        /* no lane killed */
	NL_DEAD,        /* every lane killed */
	NL_SPLIT,       /* killed left of column 259: whole waves dead, whole waves live, the line's waves mixed */
	NL_QUADS,       /* killed in columns 0..2 of every 8: a dead quad, half of the next, two live ones */
	NL_MANY,        /* 64 times NL_DEAD, then NL_LIVE on the right part (x >= 256), one command buffer */
	NL_DRAWS,
};
static const char *const k_nl_draw[] = { "live", "dead", "split", "quads", "many" };
struct nl_args {
	float scale, threshold;
};
static const struct nl_args k_nl_args[] = {
	[NL_LIVE] = { 1.0f, 0.0f }, [NL_DEAD] = { 1.0f, 2.0f }, [NL_SPLIT] = { 1.0f, NL_SPLIT_X / 1024.0f },
	[NL_QUADS] = { 128.0f, 3.0f / 8.0f }, [NL_MANY] = { 1.0f, 2.0f },
};

/* whether pixel (x, y) must hold the draw's color */
static inline bool nl_drawn(enum nl_draw d, unsigned x, unsigned y)
{
	if (x < NL_X || x >= NL_X + NL_RW || y < NL_Y || y >= NL_Y + NL_RH)
		return false;
	return d == NL_LIVE || (d == NL_SPLIT && x >= NL_SPLIT_X) || (d == NL_QUADS && x % 8 >= 3) ||
	       (d == NL_MANY && x >= NL_LAST_X);
}

/* ---- memory: five color targets, a guard after each, then the depth surface ---- */
#define NL_GUARD_BYTES          65536u
#define NL_COLOR_BYTES          (NL_W * NL_H * 4u)
#define NL_STRIDE               (NL_COLOR_BYTES + NL_GUARD_BYTES)
#define NL_AREA_BYTES           (NL_TARGETS * NL_STRIDE)
#define NL_GUARD                0x5AC3A53Cu
static inline uint32_t nl_fill(unsigned t) { return 0x3C5A1100u + t; }
/* nolane_fs.s's colors as R8G8B8A8_UNORM: every channel 0 or 1, one per target */
static const uint32_t k_nl_color[NL_TARGETS] = { 0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u, 0xFF00FFFFu, 0xFFFF00FFu };
/* D32: the clear, the rasterized depth (0 through a viewport 0.25 .. 1), the exported one */
#define NL_Z_CLEAR              1.0f
#define NL_Z_RASTER             0.25f
#define NL_Z_CLEAR_W            0x3F800000u
#define NL_Z_RASTER_W           0x3E800000u
#define NL_Z_EXPORT_W           0x3F000000u     /* 0.5 */

static inline uint32_t nl_color(const struct nl_form *f, unsigned t, bool drawn)
{
	uint32_t m = 0;
	if (drawn && t < f->mrts)
		for (unsigned c = 0; c < 4; c++)
			m |= f->shader_mask >> (4 * t + c) & 1u ? 0xFFu << (8 * c) : 0;
	return (nl_fill(t) & ~m) | (k_nl_color[t] & m);
}

/* ---- the recorder ---- */
struct nl_scene {
	const struct ariel_gfx_device *g;
	const struct ariel_vs *vs;
	const struct ariel_ps *ps;      /* nl_ps() applied */
	const struct ariel_depth_target *dt;
	uint64_t area_va;               /* NL_AREA_BYTES, 256-byte aligned */
};

/* The registers the title's shader header sets, over what the loader computed: ariel_cmd_set_ps() then writes them.
 * The SDK has no kill, no second target and no depth / mask export yet: test code, not an SDK call. */
static inline void nl_ps(struct ariel_ps *ps, const struct nl_form *f)
{
	ps->spi_shader_z_format = f->z_format;
	ps->spi_shader_col_format = f->col_format;
	ps->cb_shader_mask = f->shader_mask;
	ps->db_shader_control = f->db_shader_control;
	ps->spi_ps_in_control |= f->in_control;
	ps->spi_baryc_cntl = NL_BARYC_CNTL;
	ps->pa_sc_shader_control = 0;
}

/* Color target t: the SDK's words for slot 0 at the registers of slot t. CB_COLORt_* are 0x3C bytes apart, the
 * _EXT and ATTRIB2 / 3 registers 4 (gfx10.json). Compared with RADV's five targets in nolane_check. */
static inline bool nl_color_target(struct ariel_cmdbuf *cb, unsigned t, const struct ariel_color_target *rt)
{
	const struct {
		uint32_t reg, v;
	} one[] = {
		{ R_CB_COLOR0_BASE_EXT, rt->base_ext }, { R_CB_COLOR0_CMASK_BASE_EXT, rt->cmask_base_ext },
		{ R_CB_COLOR0_FMASK_BASE_EXT, rt->fmask_base_ext }, { R_CB_COLOR0_DCC_BASE_EXT, rt->dcc_base_ext },
		{ R_CB_COLOR0_ATTRIB2, rt->attrib2 }, { R_CB_COLOR0_ATTRIB3, rt->attrib3 },
	};
	bool ok = ariel_cmd_set_context_regs(cb, R_CB_COLOR0_BASE + 0x3Cu * t, rt->cb, 11);
	ok &= ariel_cmd_set_context_regs(cb, R_CB_COLOR0_DCC_BASE + 0x3Cu * t, &rt->dcc_base, 1);
	for (unsigned i = 0; i < sizeof one / sizeof one[0]; i++)
		ok &= ariel_cmd_set_context_regs(cb, one[i].reg + 4u * t, &one[i].v, 1);
	return ok;
}

static inline bool nl_record(struct ariel_cmdbuf *cb, const struct nl_scene *s, const struct nl_form *f, enum nl_draw d)
{
	struct ariel_color_target rt[NL_TARGETS];
	struct ariel_prim_state pst;
	struct ariel_ps_inputs in;
	struct ariel_depth_control dc;
	char err[160];
	bool ok = true;
	for (unsigned t = 0; t < NL_TARGETS; t++) {
		const uint64_t va = s->area_va + t * NL_STRIDE;
		const struct ariel_color_target_desc rd = { .va = va, .width = NL_W, .height = NL_H,
							    .format = ARIEL_COLOR_R8G8B8A8_UNORM };
		if (ariel_color_target_init(&rt[t], &rd, err, sizeof err) || rt[t].size_bytes != NL_COLOR_BYTES)
			return false;
		ok &= ariel_cmd_fill(cb, va, NL_COLOR_BYTES, nl_fill(t), true);
		ok &= ariel_cmd_fill(cb, va + NL_COLOR_BYTES, NL_GUARD_BYTES, NL_GUARD, true);
	}
	if (!ariel_prim_state_init(&pst, s->vs, ARIEL_PRIM_TRILIST))
		return false;
	ariel_ps_inputs_init(&in, s->vs, s->ps);
	ariel_depth_control_init(&dc, true, true, ARIEL_COMPARE_LESS);

	ok &= ariel_cmd_clear_depth_target(cb, s->dt, NL_Z_CLEAR);
	ok &= ariel_cmd_gfx_default_state(cb, s->g);
	ok &= ariel_cmd_set_color_target(cb, 0, &rt[0]);        /* and the window and screen scissors */
	for (unsigned t = 1; t < f->mrts; t++)
		ok &= nl_color_target(cb, t, &rt[t]);
	ok &= ariel_cmd_set_render_target_mask(cb, (uint32_t)((1ull << 4 * f->mrts) - 1));
	ok &= ariel_cmd_set_depth_target(cb, s->dt);
	ok &= ariel_cmd_set_depth_control(cb, &dc);
	ok &= ariel_cmd_set_vs(cb, s->vs);
	ok &= ariel_cmd_set_prim_state(cb, &pst);
	ok &= ariel_cmd_set_ps(cb, s->ps);
	ok &= ariel_cmd_set_ps_inputs(cb, &in);
	ok &= ariel_cmd_set_viewport(cb, 0.0f, 0.0f, (float)NL_W, (float)NL_H, NL_Z_RASTER, 1.0f);
	ok &= ariel_cmd_set_scissor(cb, NL_X, NL_Y, NL_RW, NL_RH);
	ok &= ariel_cmd_set_vs_args(cb, s->vs, k_nl_tri, sizeof k_nl_tri);
	ok &= ariel_cmd_set_vertex_offset(cb, s->vs, 0);
	ok &= ariel_cmd_set_ps_args(cb, s->ps, &k_nl_args[d], sizeof k_nl_args[d]);
	for (unsigned i = 0; i < (d == NL_MANY ? NL_MANY_DRAWS : 1u); i++)
		ok &= ariel_cmd_draw_auto(cb, 3);
	if (d == NL_MANY) {
		ok &= ariel_cmd_set_scissor(cb, NL_LAST_X, NL_Y, NL_X + NL_RW - NL_LAST_X, NL_RH);
		ok &= ariel_cmd_set_ps_args(cb, s->ps, &k_nl_args[NL_LIVE], sizeof k_nl_args[NL_LIVE]);
		ok &= ariel_cmd_draw_auto(cb, 3);
	}
	return ok && !cb->overflow;
}

/* ---- the checker ---- */
struct nl_result {
	uint64_t missing;       /* pixels, over the form's targets, that must hold the color and hold another word */
	uint64_t stray;         /* pixels of any target that must hold the fill (killed, outside, not a target) */
	uint64_t guard;         /* guard dwords changed */
	uint64_t z_drawn, z_clear, z_other;     /* depth dwords: the draw's value, the clear, anything else */
	uint64_t z_want;        /* what z_drawn must be: the drawn pixels */
	int x, y, t;            /* the first wrong pixel, t -1 if none */
	uint32_t got, want;
};

/* The depth surface is 64KB_Z_X, not addressed by pixel here: its dwords are counted by value, one per pixel (no
 * HTILE, 1 sample), so a killed pixel that wrote its depth is a count above z_want. */
static inline bool nl_check(const uint32_t *area, const uint32_t *depth, uint64_t depth_dw, const struct nl_form *f,
			    enum nl_draw d, struct nl_result *r)
{
	*r = (struct nl_result){ .t = -1 };
	for (unsigned t = 0; t < NL_TARGETS; t++) {
		const uint32_t *p = area + (uint64_t)t * NL_STRIDE / 4;
		for (unsigned y = 0; y < NL_H; y++)
			for (unsigned x = 0; x < NL_W; x++) {
				const bool in = nl_drawn(d, x, y);
				const uint32_t got = p[y * NL_W + x], want = nl_color(f, t, in);
				r->z_want += !t && in;
				if (got == want)
					continue;
				if (r->t < 0)
					r->t = (int)t, r->x = (int)x, r->y = (int)y, r->got = got, r->want = want;
				if (in && t < f->mrts)
					r->missing++;
				else
					r->stray++;
			}
		for (unsigned i = 0; i < NL_GUARD_BYTES / 4; i++)
			r->guard += p[NL_COLOR_BYTES / 4 + i] != NL_GUARD;
	}
	const uint32_t z = f->z_format == 1 ? NL_Z_EXPORT_W : NL_Z_RASTER_W;
	for (uint64_t i = 0; i < depth_dw; i++) {
		r->z_drawn += depth[i] == z;
		r->z_clear += depth[i] == NL_Z_CLEAR_W;
	}
	r->z_other = depth_dw - r->z_drawn - r->z_clear;
	return !r->missing && !r->stray && !r->guard && r->z_drawn == r->z_want && !r->z_other;
}

#endif /* ARIEL_NOLANE_H */
