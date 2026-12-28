/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the occlusion count packets of gfx1013: the words, the recorded cases and the
 * checker shared by the board test (pixel_pipe_stat_test.c) and its offline check
 * (pixel_pipe_stat_check.c, which also compares the words with system/libs' own).
 *
 * Sources (read 2026-12-23):
 *   [M-SID]  mesa 26.2.6 src/amd/common/sid.h: PKT3_EVENT_WRITE 0x46; EVENT_INDEX 1 for ZPASS_DONE;
 *            PIXEL_PIPE_STATE_CNTL_COUNTER_ID << 3, _STRIDE << 9 (2 = 128 bits), _INSTANCE_EN_LO << 11,
 *            _INSTANCE_EN_HI >> 21
 *   [M-G10]  mesa src/amd/registers/gfx10.json: VGT_EVENT_TYPE ZPASS_DONE 21, PIXEL_PIPE_STAT_CONTROL
 *            56, PIXEL_PIPE_STAT_DUMP 57; DB_COUNT_CONTROL (0x28004) fields
 *   [M-QRY]  mesa src/amd/vulkan/radv_query.c radv_emit_event_write(): EVENT_WRITE, 4 dwords, event,
 *            address: ZPASS_DONE below GFX11, PIXEL_PIPE_STAT_DUMP from it; begin at the address, end
 *            at + 8, bit 63 set in a written result, 16 bytes per backend
 *   [M-CNT]  mesa src/amd/vulkan/radv_cmd_buffer.c radv_emit_occlusion_query_state(): the value for a
 *            precise query on GFX10, 1 sample; without DISABLE_CONSERVATIVE_ZPASS_COUNTS for any other
 *   [V-QRY]  Vulkan specification, "Occlusion Queries": without VK_QUERY_CONTROL_PRECISE_BIT "an
 *            implementation may generate any non-zero result value for the query if the count of
 *            passing samples is non-zero"
 *   [P-PRE]  PAL (MIT) c5e80007 gfx9QueueContexts.cpp, the universal preamble: PIXEL_PIPE_STAT_CONTROL,
 *            event index "pixel_pipe_stat_control_or_dump" (1), PixelPipeStatControl { counter_id 6 bits
 *            at 3, stride 2 at 9, instance_enable 24 at 11 }: count 0, 128 bits, the enabled backends,
 *            "To emulate the deprecated ZPASS_DONE"
 *   [P-CNT]  PAL gfx9UniversalCmdBuffer.cpp UpdateDbCountControl(): both bits for every query;
 *            PERFECT_ZPASS_COUNTS has partially covered tiles walked in detail, and on GFX10 the second
 *            bit "must be set to match GFX9's PERFECT_ZPASS_COUNTS behavior"
 *   [P-QRY]  PAL gfx9OcclusionQueryPool.cpp Begin() / End(): PIXEL_PIPE_STAT_DUMP, the same index
 */
#ifndef ARIEL_PIXEL_PIPE_STAT_H
#define ARIEL_PIXEL_PIPE_STAT_H

#include <stdbool.h>
#include <stdint.h>
#include "ariel/cmdbuf.h"
#include "ariel/draw.h"

#define PPS_OP_EVENT_WRITE      0x46u           /* [M-SID] */
#define PPS_EVENT_INDEX         (1u << 8)       /* [M-SID] [P-PRE] */
#define PPS_ZPASS_DONE          0x15u           /* [M-G10] */
#define PPS_STAT_CONTROL        0x38u
#define PPS_STAT_DUMP           0x39u
#define PPS_R_DB_COUNT_CONTROL  0x28004u
/* [M-CNT] PERFECT_ZPASS_COUNTS [1], DISABLE_CONSERVATIVE_ZPASS_COUNTS [2], ZPASS_ENABLE [11:8] = 1,
 * SLICE_EVEN_ENABLE [27:24] = 1, SLICE_ODD_ENABLE [31:28] = 1, SAMPLE_RATE 0 */
#define PPS_COUNT_CONTROL       0x11000106u
/* The register defaults the titles start from (system/libs/agc_regdefs.c): bit 2 clear, RADV's value
 * for a query that need not be precise [M-CNT]. No source read says what is then counted in a
 * partially covered tile, nor that it is at least the exact count; only that it is not 0 when samples
 * pass, which RADV relies on [V-QRY]. */
#define PPS_COUNT_CONTROL_TITLE 0x11000102u

#define PPS_RBS                 16u             /* the BC-250: enabled_rb_pipes_mask 0xffff */
#define PPS_WORDS               (2u * PPS_RBS)
#define PPS_BYTES               (8u * PPS_WORDS)
#define PPS_READY               (1ull << 63)    /* [M-QRY] */

/* The result memory: guard, the 256 bytes, guard; the guards keep PPS_GUARD. */
#define PPS_GUARD               0xA5C31E77u
#define PPS_AREA_BYTES          4096u
#define PPS_RES_OFF             1024u

/* The draw: one triangle that covers the whole target, cut by the scissor to a rectangle that stays
 * clear of its edges, so the pixels (= samples, 1 per pixel) are exactly the rectangle's. */
#define PPS_W                   512u
#define PPS_H                   512u
#define PPS_RECT_X              16u
#define PPS_RECT_Y              16u
#define PPS_RECT_W              480u
#define PPS_RECT_H              448u
#define PPS_SAMPLES             ((uint64_t)PPS_RECT_W * PPS_RECT_H)     /* 215040 */
/* The same draw with every edge of the rectangle on an odd pixel, so that no edge lies on a 2 x 2 quad
 * or on a tile of any size: partially covered tiles along all four. */
#define PPS_EDGE_X              19u
#define PPS_EDGE_Y              21u
#define PPS_EDGE_W              474u
#define PPS_EDGE_H              436u
#define PPS_EDGE_SAMPLES        ((uint64_t)PPS_EDGE_W * PPS_EDGE_H)     /* 206664 */
static const float k_pps_tri[6] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };

/* ---- the packets ---- */
static inline bool pps_event(struct ariel_cmdbuf *cb, uint32_t event, uint64_t v)
{
	uint32_t *p = ariel_cmd_reserve(cb, 4);
	if (!p)
		return false;
	p[0] = PM4_PKT3(PPS_OP_EVENT_WRITE, 2);
	p[1] = PPS_EVENT_INDEX | event;
	p[2] = (uint32_t)v;
	p[3] = (uint32_t)(v >> 32);
	return true;
}

static inline bool pps_control(struct ariel_cmdbuf *cb, uint32_t rb_mask)
{
	return pps_event(cb, PPS_STAT_CONTROL, 0ull << 3 | 2ull << 9 | (uint64_t)rb_mask << 11);
}

/* ---- the cases ---- */
enum pps_case {
	PPS_CONTROL,            /* the control word alone */
	PPS_DUMP,               /* control, clear, dump, draw, dump + 8 */
	PPS_DUMP_TWICE,         /* the same, a second control word before the last dump */
	PPS_ZPASS,              /* clear, ZPASS_DONE, draw, ZPASS_DONE + 8: no control word */
	PPS_CONTROL_ZPASS,      /* the same after a control word */
	PPS_DUMP_NO_CONTROL,    /* PPS_DUMP without the control word */
	PPS_DUMP_TITLE_COUNT,   /* PPS_DUMP with the titles' DB_COUNT_CONTROL */
	PPS_BEGIN,              /* PPS_DUMP without the last dump */
	PPS_END,                /* a submission of its own: the system's preamble, control, dump + 8 */
};
enum pps_draw {
	PPS_DRAW_FULL,          /* the rectangle, z 0.25 LESS 1.0 */
	PPS_DRAW_HALF,          /* its left half */
	PPS_DRAW_FAIL,          /* the rectangle, z 0.75 LESS 0.25: every sample fails */
	PPS_DRAW_NO_DUMP,       /* PPS_DRAW_FULL with both dumps left out */
	PPS_DRAW_EDGE,          /* the unaligned rectangle, z 0.25 LESS 1.0 */
};

struct pps_scene {
	const struct ariel_gfx_device *g;
	const struct ariel_vs *vs;
	const struct ariel_ps *ps;
	const struct ariel_color_target *rt;
	const struct ariel_depth_target *dt;
	uint64_t color_va;
	uint64_t area_va;       /* PPS_AREA_BYTES */
	uint32_t rb_mask;
	uint32_t fill;          /* the color target's bytes before the draw */
};

struct pps_rect {
	unsigned x, y, w, h;
};
static inline struct pps_rect pps_rect(enum pps_draw d)
{
	if (d == PPS_DRAW_EDGE)
		return (struct pps_rect){ PPS_EDGE_X, PPS_EDGE_Y, PPS_EDGE_W, PPS_EDGE_H };
	return (struct pps_rect){ PPS_RECT_X, PPS_RECT_Y, d == PPS_DRAW_HALF ? PPS_RECT_W / 2 : PPS_RECT_W, PPS_RECT_H };
}

/* the samples that pass, and the count the checker is asked for (the controls': the full draw's) */
static inline uint64_t pps_samples(enum pps_draw d)
{
	const struct pps_rect r = pps_rect(d);
	return d == PPS_DRAW_FAIL ? 0 : (uint64_t)r.w * r.h;
}
static inline uint64_t pps_asked(enum pps_draw d)
{
	return d == PPS_DRAW_EDGE ? PPS_EDGE_SAMPLES : PPS_SAMPLES;
}

/* Records one case. The control word comes right after the default state, as in the system's preamble
 * (system/libs/agc_submit_gpu.c preamble()). CONTEXT_CONTROL is ariel_cmd_gfx_default_state()'s (update
 * bits only: no shadow enable). */
static inline bool pps_record(struct ariel_cmdbuf *cb, const struct pps_scene *s, enum pps_case c, enum pps_draw d)
{
	if (c == PPS_CONTROL)
		return pps_control(cb, s->rb_mask);
	if (c == PPS_END)       /* what the system writes before a title's buffer (agc_submit_gpu.c), less the
				 * internal register defaults of the title's version */
		return ariel_cmd_gfx_system_preamble(cb, s->g, NULL) && pps_control(cb, s->rb_mask) &&
		       pps_event(cb, PPS_STAT_DUMP, s->area_va + PPS_RES_OFF + 8) && !cb->overflow;
	const bool zpass = c == PPS_ZPASS || c == PPS_CONTROL_ZPASS;
	const uint32_t event = zpass ? PPS_ZPASS_DONE : PPS_STAT_DUMP;
	const uint64_t res = s->area_va + PPS_RES_OFF;
	const float z = d == PPS_DRAW_FAIL ? 0.75f : 0.25f, zclear = d == PPS_DRAW_FAIL ? 0.25f : 1.0f;
	const float color[4] = { 1, 0, 0, 1 };
	float args[7];
	for (unsigned i = 0; i < 6; i++)
		args[i] = k_pps_tri[i];
	args[6] = z;
	struct ariel_depth_control dc;
	struct ariel_prim_state pst;
	const uint32_t count = c == PPS_DUMP_TITLE_COUNT ? PPS_COUNT_CONTROL_TITLE : PPS_COUNT_CONTROL;
	const struct pps_rect rc = pps_rect(d);
	ariel_depth_control_init(&dc, true, true, ARIEL_COMPARE_LESS);
	if (!ariel_prim_state_init(&pst, s->vs, ARIEL_PRIM_TRILIST))
		return false;

	bool ok = ariel_cmd_fill(cb, s->color_va, s->rt->size_bytes, s->fill, true);
	ok &= ariel_cmd_fill(cb, s->area_va, PPS_AREA_BYTES, PPS_GUARD, true);
	ok &= ariel_cmd_clear_depth_target(cb, s->dt, zclear);
	ok &= ariel_cmd_gfx_default_state(cb, s->g);
	if (c != PPS_ZPASS && c != PPS_DUMP_NO_CONTROL)
		ok &= pps_control(cb, s->rb_mask);
	ok &= ariel_cmd_set_color_target(cb, 0, s->rt);
	ok &= ariel_cmd_set_depth_target(cb, s->dt);
	ok &= ariel_cmd_set_depth_control(cb, &dc);
	ok &= ariel_cmd_set_vs(cb, s->vs);
	ok &= ariel_cmd_set_prim_state(cb, &pst);
	ok &= ariel_cmd_set_ps(cb, s->ps);
	ok &= ariel_cmd_set_viewport(cb, 0.0f, 0.0f, (float)PPS_W, (float)PPS_H, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(cb, rc.x, rc.y, rc.w, rc.h);
	ok &= ariel_cmd_set_context_regs(cb, PPS_R_DB_COUNT_CONTROL, &count, 1);
	ok &= ariel_cmd_set_vs_args(cb, s->vs, args, sizeof args);
	ok &= ariel_cmd_set_vertex_offset(cb, s->vs, 0);
	ok &= ariel_cmd_set_ps_args(cb, s->ps, color, sizeof color);

	ok &= ariel_cmd_fill(cb, res, PPS_BYTES, 0, true);
	if (d != PPS_DRAW_NO_DUMP)
		ok &= pps_event(cb, event, res);
	ok &= ariel_cmd_draw_auto(cb, 3);
	if (c == PPS_DUMP_TWICE)
		ok &= pps_control(cb, s->rb_mask);
	if (d != PPS_DRAW_NO_DUMP && c != PPS_BEGIN)
		ok &= pps_event(cb, event, res + 8);
	return ok && !cb->overflow;
}

/* ---- the checker ---- */
enum pps_verdict {
	PPS_OK,
	PPS_NOT_READY,          /* bit 63 missing in one of the 32 words */
	PPS_WRONG_COUNT,        /* the sum differs from `want`, or a backend's end is below its begin */
	PPS_GUARD_CHANGED,      /* a write outside the 256 bytes */
};
static const char *const k_pps_verdict[] = { "ok", "not ready", "wrong count", "guard changed" };

struct pps_result {
	uint32_t ready;                 /* bit w: word w has bit 63 */
	unsigned nready, guard_bad;     /* guard dwords changed */
	bool backwards;
	uint64_t delta[PPS_RBS], sum;
};

/* area: PPS_AREA_BYTES as pps_record() left them. */
static inline enum pps_verdict pps_check(const uint32_t *area, uint64_t want, struct pps_result *r)
{
	const uint32_t *w = area + PPS_RES_OFF / 4;
	*r = (struct pps_result){ 0 };
	for (unsigned i = 0; i < PPS_AREA_BYTES / 4; i++)
		if (i < PPS_RES_OFF / 4 || i >= (PPS_RES_OFF + PPS_BYTES) / 4)
			r->guard_bad += area[i] != PPS_GUARD;
	for (unsigned b = 0; b < PPS_RBS; b++) {
		uint64_t v[2];
		for (unsigned e = 0; e < 2; e++) {
			const unsigned k = 2 * b + e;
			v[e] = (uint64_t)w[2 * k] | (uint64_t)w[2 * k + 1] << 32;
			if (v[e] & PPS_READY) {
				r->ready |= 1u << k;
				r->nready++;
			}
			v[e] &= ~PPS_READY;
		}
		r->backwards |= v[1] < v[0];
		r->delta[b] = v[1] - v[0];
		r->sum += r->delta[b];
	}
	return r->guard_bad ? PPS_GUARD_CHANGED : r->nready != PPS_WORDS ? PPS_NOT_READY :
	       r->backwards || r->sum != want ? PPS_WRONG_COUNT : PPS_OK;
}

/* Whether the answer `v`, to a check for pps_asked(d), is the one the case must give. */
#define PPS_BEGIN_WORDS         0x55555555u     /* pps_result.ready: every begin, no end */
static inline bool pps_accept(enum pps_case c, enum pps_draw d, enum pps_verdict v, const struct pps_result *r)
{
	if (c == PPS_DUMP_NO_CONTROL)
		return true;            /* recorded: what the counters were set to is not known */
	if (c == PPS_BEGIN)
		return v == PPS_NOT_READY && r->ready == PPS_BEGIN_WORDS;
	if (c == PPS_DUMP_TITLE_COUNT)  /* recorded, but for [V-QRY] */
		return v == PPS_OK || (v == PPS_WRONG_COUNT && !r->backwards && r->sum);
	if (d == PPS_DRAW_NO_DUMP)
		return v == PPS_NOT_READY && !r->nready;
	if (d == PPS_DRAW_HALF || d == PPS_DRAW_FAIL)
		return v == PPS_WRONG_COUNT && !r->backwards && r->sum == pps_samples(d);
	return v == PPS_OK;
}

#endif /* ARIEL_PIXEL_PIPE_STAT_H */
