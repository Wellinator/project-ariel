/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's quads on the GPU (sdk/PROPOSAL-launcher.md, point 2), with the
 * SDK's existing calls only: the ui_vs / ui_fs blobs (shell/aco/), the R8 atlas from its .atx,
 * a nearest sampler, straight alpha (the font atlas test's blend: color SRC_ALPHA, ADD,
 * ONE_MINUS_SRC_ALPHA; alpha ONE, ADD, ONE_MINUS_SRC_ALPHA, separate), and per frame the
 * vertices in the ring slot's scratch, one V# in that slot's vertex buffer table, one draw_auto.
 *
 * Images (sdk/PROPOSAL-game-library.md, decision 4A): ui_gpu_init_img() adds the ui_img_fs blob
 * and one linear RGBA8 texture (the image atlas of launcher/library.h, written row by row at the
 * SDK's pitch) with its own PS table and the same nearest sampler. A frame records up to
 * UI_GPU_MAX_DRAWS draws (the background quads, the images, the text), each with its own vertex
 * buffer table, since every table of a frame is read when the frame runs.
 *
 * The backdrop (launcher/backdrop.h): ui_gpu_init_back() adds a second linear RGBA8 texture, two
 * slots (the cross-fade's two pictures, one draw) of a title's frame (the screen and the 116 % box's
 * margin) and its blurred picture (backdrop.h back_tex_w / back_frame_y), with its own PS table for
 * the same image PS and sampler; ui_gpu_update_back() writes a title's frame into a slot between
 * frames (the launcher waits for each frame, so no frame that samples it is in flight). A draw
 * names its source: UI_SRC_FONT, UI_SRC_ATLAS or UI_SRC_BACK.
 *
 * The blur (backdrop.h, "the blurred backdrop"; the author's choice 2026-11-19, "CPU processes, GPU draws"):
 * ui_gpu_init_blur() adds the two compute shaders (ui_blur_across / _comp, shell/ui_blur_*.comp), the parameters
 * (back_blur_par) and the two passes' resource tables, made once, and the scratch copy (16 bits a channel, cut to
 * what the screen reads: backdrop.h back_scratch_bytes) in a VRAM heap of its own, which ui_gpu_blur_scratch_off()
 * gives back to the kernel while a title runs and ui_gpu_blur_scratch_on() makes again (the tables pointed at its new
 * address); ui_gpu_record_blur() records the two dispatches that make a slot's blurred picture from its frame, at the
 * start of the frame after ui_gpu_update_back, each followed by the barrier RADV records between a compute write and
 * a later shader read (radv_cmd_buffer.c: the source stage's CS_PARTIAL_FLUSH, then for VK_ACCESS_2_SHADER_READ the
 * destination's RADV_CMD_FLAG_INV_VCACHE, which gfx10_cs_emit_cache_flush writes as GCR_CNTL GLV_INV | GL1_INV in an
 * ACQUIRE_MEM): the vector stores go through to GL2, so the readers' L0 and L1 are what must drop old lines.
 *
 * The light shafts (launcher/shafts.h): ui_gpu_init_shafts() adds the ui_shafts_fs blob and the two passes' blend
 * controls; ui_gpu_record_shafts() records both passes over the whole screen (one quad each, the pixel's position in
 * its uv, the pass in its colour), the uniform buffer in the frame's own scratch, its V# in the ring slot's PS table,
 * each frame.
 *
 * The marine dust (launcher/dust.h): ui_gpu_init_dust() adds its VS and PS (ui_dust_vs / ui_dust_fs), their blend
 * control, and in VRAM the quad's six corners and the motes (made once: static); ui_gpu_record_dust() records one
 * instanced draw, a mote an instance (NUM_INSTANCES n, then back to 1 for the draws after it), the uniform buffer in
 * the frame's scratch, its V# in the ring slot's VS and PS tables, each frame.
 *
 * The eased move (launcher/move.h): ui_gpu_init_move() adds the ui_move_vs blob (pixels, each corner an anchor from /
 * to and an offset, the factor in a uniform buffer: shell/ui_move.vert) for the launcher's three layers, with the same
 * two PSs and blend; ui_gpu_record_move() records one layer, a draw for each run of quads with the same clip (its
 * scissor), its uniform buffer in the frame's scratch.
 */
#ifndef ARIEL_LAUNCHER_UI_GPU_H
#define ARIEL_LAUNCHER_UI_GPU_H

#include <stdio.h>
#include <string.h>
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/draw.h"
#include "ariel/desc.h"
#include "ariel/texture.h"
#include "ui.h"
#include "shafts.h"
#include "dust.h"
#include "backdrop.h"
#include "ariel/compute.h"
#include "ariel/shader.h"
#include "ariel/cmdbuf.h"

#define UI_GPU_MAX_SLOTS 4
#define UI_GPU_MAX_DRAWS 7     /* the four layers, the shafts' two passes and the boot's layer (draw 6) */

enum ui_src { UI_SRC_FONT, UI_SRC_ATLAS, UI_SRC_BACK };

struct ui_gpu {
	struct ariel_vs vs;
	struct ariel_prim_state prim;   /* built once from the VS (sdk/PROPOSAL-prim-state.md) */
	struct ariel_ps ps;
	struct ariel_ps_inputs in;
	struct ariel_blend_control bc;
	struct ariel_image_desc img;
	struct ariel_sampler_desc smp;
	struct ariel_alloc atlas, pst, vbt[UI_GPU_MAX_SLOTS][UI_GPU_MAX_DRAWS];
	struct ariel_image_info ii;
	/* images (ui_gpu_init_img) */
	bool has_img;
	struct ariel_ps ips;
	struct ariel_ps_inputs iin;
	struct ariel_image_desc idesc;
	struct ariel_alloc itex, ipst;
	/* the backdrop (ui_gpu_init_back; its texture alone: ui_gpu_init_back_tex, the blur's test) */
	bool has_back, has_btex;
	struct ariel_image_desc bdesc;
	struct ariel_alloc btex, bpst;
	/* the blur (ui_gpu_init_blur) */
	bool has_blur;
	struct ariel_cs bcs[2];                         /* ui_blur_across, ui_blur_comp */
	struct ariel_alloc blur_par, blur_tab[2];       /* the parameters; a table a pass */
	struct back_geom bgeom;
	/* the scratch copy, in its own heap (ui_gpu_blur_scratch_on / _off: released while a title runs) */
	bool has_sc;
	struct ariel_device *bdev;
	struct ariel_heap blur_heap;
	struct ariel_alloc blur_sc;
	uint64_t sc_bytes;
	/* the light shafts (ui_gpu_init_shafts) */
	bool has_shafts;
	struct ariel_ps sps;
	struct ariel_ps_inputs sin;
	struct ariel_blend_control sbc[2];
	struct ariel_alloc stab[UI_GPU_MAX_SLOTS];      /* its PS table per ring slot (a TABLE32: the tables heap) */
	/* the marine dust (ui_gpu_init_dust) */
	bool has_dust;
	struct ariel_vs dvs;
	struct ariel_prim_state dprim;
	struct ariel_ps dps;
	struct ariel_ps_inputs din;
	struct ariel_blend_control dbc;
	struct ariel_alloc dbuf, dvbt;                  /* the corners and the motes; their vertex buffer table */
	struct ariel_alloc dvst[UI_GPU_MAX_SLOTS], dpst[UI_GPU_MAX_SLOTS];      /* the VS's and PS's tables a slot */
	unsigned dn;                                    /* the motes */
	/* the eased move (ui_gpu_init_move): the launcher's three layers through ui_move_vs, the factor in a uniform
	 * buffer, with ui_fs's and ui_img_fs's counterparts that apply a window's mask (their tables the same) */
	bool has_move;
	struct ariel_vs mvs;
	struct ariel_prim_state mprim;
	struct ariel_ps mps, mips;                      /* ui_move_fs, ui_move_img_fs */
	struct ariel_ps_inputs min, miin;               /* ui_move_vs with ui_move_fs, with ui_move_img_fs */
	struct ariel_alloc mvst[UI_GPU_MAX_SLOTS][UI_GPU_MAX_DRAWS];    /* its VS table a slot and draw */
	unsigned nslots;
};

/* Loads the blobs, uploads the atlas, writes the PS table. nslots: the ring's frames in flight. */
static inline int ui_gpu_init(struct ui_gpu *u, struct ariel_device *d, struct ariel_heap *vram,
                              struct ariel_heap *tables, unsigned nslots, const void *vs_blob, size_t vs_len,
                              const void *ps_blob, size_t ps_len, const void *atx, size_t atx_len,
                              char *err, size_t errsz)
{
	memset(u, 0, sizeof(*u));
	if (nslots < 1 || nslots > UI_GPU_MAX_SLOTS) {
		snprintf(err, errsz, "%u ring slots (1..%u)", nslots, UI_GPU_MAX_SLOTS);
		return -1;
	}
	if (ariel_vs_load_blob(&u->vs, d, vram, vs_blob, vs_len, err, errsz) ||
	    ariel_ps_load_blob(&u->ps, d, vram, ps_blob, ps_len, err, errsz))
		return -1;
	const struct ariel_resources *r = &u->ps.abi.res;
	if (u->vs.vi.num_bindings != 1 || u->vs.vi.stride[0] != sizeof(struct ui_vtx) || u->vs.abi.arg_bytes != 8 ||
	    u->vs.vertex_offset_sgpr < 0 || u->ps.abi.arg_bytes != 8 || u->ps.abi.user[0].kind != ARIEL_CS_USER_TABLE32 ||
	    r->num != 2) {
		snprintf(err, errsz, "blobs: expected ui_vs (one binding of 32 bytes, 8-byte args) and ui_fs (one TABLE32, "
		         "2 bindings)");
		return -1;
	}
	ariel_ps_inputs_init(&u->in, &u->vs, &u->ps);
	if (!ariel_prim_state_init(&u->prim, &u->vs, ARIEL_PRIM_TRILIST)) {
		snprintf(err, errsz, "ui_vs: no primitive state for its hardware stage");
		return -1;
	}

	const void *data;
	if (ariel_texture_blob_parse(atx, atx_len, &u->ii, &data, err, errsz))
		return -1;
	if (u->ii.format != ARIEL_TEX_R8_UNORM || u->ii.levels != 1) {
		snprintf(err, errsz, "the atlas must be R8 with one level");
		return -1;
	}
	if (!ariel_heap_alloc(vram, u->ii.size_bytes, 1u << 16, &u->atlas) ||
	    !ariel_heap_alloc(tables, r->table_bytes, 256, &u->pst)) {
		snprintf(err, errsz, "heap full");
		return -1;
	}
	for (unsigned s = 0; s < nslots; s++)
		for (unsigned k = 0; k < UI_GPU_MAX_DRAWS; k++)
			if (!ariel_heap_alloc(tables, 16, 256, &u->vbt[s][k])) {
				snprintf(err, errsz, "heap full");
				return -1;
			}
	u->nslots = nslots;
	memcpy(u->atlas.cpu, data, u->ii.size_bytes);
	u->ii.va = u->atlas.va;
	struct ariel_sampler_info si = { .mag = ARIEL_FILTER_NEAREST, .min = ARIEL_FILTER_NEAREST,
	                                 .mip = ARIEL_FILTER_NEAREST, .u = ARIEL_ADDRESS_CLAMP_EDGE,
	                                 .v = ARIEL_ADDRESS_CLAMP_EDGE, .w = ARIEL_ADDRESS_CLAMP_EDGE };
	if (ariel_desc_image(&u->img, &u->ii, err, errsz) || ariel_desc_sampler(&u->smp, &si, err, errsz))
		return -1;
	if (ariel_table_put_image(u->pst.cpu, r, 0, 0, &u->img) || ariel_table_put_sampler(u->pst.cpu, r, 1, 0, &u->smp)) {
		snprintf(err, errsz, "table writes refused");
		return -1;
	}
	ariel_blend_control_init(&u->bc);
	if (ariel_blend_control_set_color(&u->bc, ARIEL_BLEND_SRC_ALPHA, ARIEL_BLEND_FUNC_ADD,
	                                  ARIEL_BLEND_ONE_MINUS_SRC_ALPHA) ||
	    ariel_blend_control_set_alpha(&u->bc, ARIEL_BLEND_ONE, ARIEL_BLEND_FUNC_ADD, ARIEL_BLEND_ONE_MINUS_SRC_ALPHA)) {
		snprintf(err, errsz, "blend equation refused");
		return -1;
	}
	ariel_blend_control_set_separate_alpha(&u->bc, true);
	ariel_blend_control_set_enable(&u->bc, true);
	__atomic_thread_fence(__ATOMIC_SEQ_CST);        /* WC VRAM writes before any submit */
	return 0;
}

/* The image PS and the image atlas: rgba w x h, rows packed (copied to the texture at its pitch). */
static inline int ui_gpu_init_img(struct ui_gpu *u, struct ariel_device *d, struct ariel_heap *vram,
                                  struct ariel_heap *tables, const void *ps_blob, size_t ps_len, const uint8_t *rgba,
                                  unsigned w, unsigned h, char *err, size_t errsz)
{
	if (ariel_ps_load_blob(&u->ips, d, vram, ps_blob, ps_len, err, errsz))
		return -1;
	const struct ariel_resources *r = &u->ips.abi.res;
	if (u->ips.abi.arg_bytes != 8 || u->ips.abi.user[0].kind != ARIEL_CS_USER_TABLE32 || r->num != 2) {
		snprintf(err, errsz, "blob: expected ui_img_fs (one TABLE32, 2 bindings)");
		return -1;
	}
	ariel_ps_inputs_init(&u->iin, &u->vs, &u->ips);
	struct ariel_image_info ii = { .width = w, .height = h, .format = ARIEL_TEX_R8G8B8A8_UNORM, .levels = 1,
	                               .sw_mode = ARIEL_SW_LINEAR };
	struct ariel_image_desc probe;
	ii.va = 1u << 16;               /* any aligned address: the layout first, then the allocation */
	if (ariel_desc_image(&probe, &ii, err, errsz))
		return -1;
	if (!ariel_heap_alloc(vram, probe.size_bytes, ariel_tex_sw_align(ARIEL_SW_LINEAR) > 256 ?
	                      ariel_tex_sw_align(ARIEL_SW_LINEAR) : 256, &u->itex) ||
	    !ariel_heap_alloc(tables, r->table_bytes, 256, &u->ipst)) {
		snprintf(err, errsz, "heap full (image atlas %ux%u, %llu bytes)", w, h, (unsigned long long)probe.size_bytes);
		return -1;
	}
	ii.va = u->itex.va;
	if (ariel_desc_image(&u->idesc, &ii, err, errsz))
		return -1;
	for (unsigned y = 0; y < h; y++)
		memcpy((uint8_t *)u->itex.cpu + (size_t)y * u->idesc.pitch_bytes, rgba + (size_t)y * w * 4, (size_t)w * 4);
	if (ariel_table_put_image(u->ipst.cpu, r, 0, 0, &u->idesc) || ariel_table_put_sampler(u->ipst.cpu, r, 1, 0, &u->smp)) {
		snprintf(err, errsz, "image table writes refused");
		return -1;
	}
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	u->has_img = true;
	return 0;
}

/* A new image atlas of the same size into the texture (the library read again): only while no
 * frame that samples it is in flight (the launcher waits for each frame before the next). */
static inline int ui_gpu_update_img(struct ui_gpu *u, const uint8_t *rgba, unsigned w, unsigned h)
{
	if (!u->has_img || w != u->idesc.width || h != u->idesc.height)
		return -1;
	for (unsigned y = 0; y < h; y++)
		memcpy((uint8_t *)u->itex.cpu + (size_t)y * u->idesc.pitch_bytes, rgba + (size_t)y * w * 4, (size_t)w * 4);
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	return 0;
}

/* The part (x, y) w x h of the atlas alone (a package's picture, launcher/pkg_draw.h), under the same condition. */
static inline void ui_gpu_update_img_part(struct ui_gpu *u, const uint8_t *rgba, unsigned aw, unsigned x, unsigned y, unsigned w, unsigned h)
{
	if (!u->has_img || aw != u->idesc.width || x + w > aw || y + h > u->idesc.height)
		return;
	for (unsigned r = y; r < y + h; r++)
		memcpy((uint8_t *)u->itex.cpu + (size_t)r * u->idesc.pitch_bytes + (size_t)x * 4, rgba + ((size_t)r * aw + x) * 4, (size_t)w * 4);
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
}

/* The backdrop's texture at a screen of w x h, two slots of a frame and its blurred picture each (back_tex_w x
 * back_tex_h: launcher/backdrop.h), after ui_gpu_init_img (its PS); the frames written by ui_gpu_update_back, the
 * blurred pictures by the GPU (ui_gpu_record_blur). ui_gpu_init_back_tex: the texture alone, no image PS (shell/blur_test). */
static inline int ui_gpu_init_back_tex(struct ui_gpu *u, struct ariel_heap *vram, unsigned w, unsigned h, char *err,
                                       size_t errsz)
{
	struct ariel_image_info ii = { .width = back_tex_w(w), .height = back_tex_h(h), .format = ARIEL_TEX_R8G8B8A8_UNORM,
	                               .levels = 1, .sw_mode = ARIEL_SW_LINEAR };
	struct ariel_image_desc probe;
	ii.va = 1u << 16;
	if (ariel_desc_image(&probe, &ii, err, errsz))
		return -1;
	if (!ariel_heap_alloc(vram, probe.size_bytes, ariel_tex_sw_align(ARIEL_SW_LINEAR) > 256 ?
	                      ariel_tex_sw_align(ARIEL_SW_LINEAR) : 256, &u->btex)) {
		snprintf(err, errsz, "heap full (backdrop %ux%u, %llu bytes)", w, h, (unsigned long long)probe.size_bytes);
		return -1;
	}
	ii.va = u->btex.va;
	if (ariel_desc_image(&u->bdesc, &ii, err, errsz))
		return -1;
	u->has_btex = true;
	return 0;
}

static inline int ui_gpu_init_back(struct ui_gpu *u, struct ariel_heap *vram, struct ariel_heap *tables, unsigned w,
                                   unsigned h, char *err, size_t errsz)
{
	if (!u->has_img) {
		snprintf(err, errsz, "the backdrop needs the image PS first");
		return -1;
	}
	const struct ariel_resources *r = &u->ips.abi.res;
	if (ui_gpu_init_back_tex(u, vram, w, h, err, errsz))
		return -1;
	if (!ariel_heap_alloc(tables, r->table_bytes, 256, &u->bpst)) {
		snprintf(err, errsz, "heap full (the backdrop's table)");
		return -1;
	}
	if (ariel_table_put_image(u->bpst.cpu, r, 0, 0, &u->bdesc) || ariel_table_put_sampler(u->bpst.cpu, r, 1, 0, &u->smp)) {
		snprintf(err, errsz, "backdrop table writes refused");
		return -1;
	}
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	u->has_back = true;
	return 0;
}

/* A title's frame (backdrop_frame at a screen of w x h: fw x fh, rows packed) into slot 0 or 1 of the texture: only
 * while no frame that samples that slot is in flight. Its blurred picture is the GPU's: ui_gpu_record_blur in the next
 * frame. */
static inline int ui_gpu_update_back(struct ui_gpu *u, unsigned slot, const uint8_t *rgba, unsigned w, unsigned h)
{
	const unsigned fw = back_tex_w(w), fh = h + 2 * back_margin(h);
	if (!u->has_btex || slot > 1 || fw != u->bdesc.width || back_tex_h(h) != u->bdesc.height)
		return -1;
	for (unsigned y = 0; y < fh; y++)
		memcpy((uint8_t *)u->btex.cpu + ((size_t)back_frame_y(slot, h) + y) * u->bdesc.pitch_bytes,
		       rgba + (size_t)y * fw * 4, (size_t)fw * 4);
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	return 0;
}

/* The two passes' tables (across: the texture, the scratch copy; compose: the scratch copy, the texture; each with
 * the parameters at binding 2), written again each time the scratch copy is made (its heap's address changes). */
static inline int ui_gpu_blur_tables(struct ui_gpu *u, char *err, size_t errsz)
{
	const uint64_t tb = (uint64_t)u->bdesc.pitch_bytes * u->bdesc.height, sb = u->sc_bytes;
	const struct { uint64_t in, in_b, out, out_b; } t[2] = {
		{ u->btex.va, tb, u->blur_sc.va, sb }, { u->blur_sc.va, sb, u->btex.va, tb },
	};
	for (unsigned i = 0; i < 2; i++) {
		const struct ariel_resources *r = &u->bcs[i].abi.res;
		struct ariel_buffer_desc bi, bo, bp;
		if (ariel_desc_buffer(&bi, t[i].in, t[i].in_b) || ariel_desc_buffer(&bo, t[i].out, t[i].out_b) ||
		    ariel_desc_buffer(&bp, u->blur_par.va, sizeof(struct back_blur_par)) ||
		    ariel_table_put_buffer(u->blur_tab[i].cpu, r, 0, 0, &bi) ||
		    ariel_table_put_buffer(u->blur_tab[i].cpu, r, 1, 0, &bo) ||
		    ariel_table_put_buffer(u->blur_tab[i].cpu, r, 2, 0, &bp)) {
			snprintf(err, errsz, "the blur's table %u", i);
			return -1;
		}
	}
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	return 0;
}

/* The scratch copy made: its own VRAM heap (sc_bytes, back_scratch_bytes: what any deviation down to 0 needs), the
 * tables pointed at it. Between frames only (the launcher waits for each frame). Already made: 0. */
static inline int ui_gpu_blur_scratch_on(struct ui_gpu *u, char *err, size_t errsz)
{
	if (u->has_sc)
		return 0;
	if (!u->has_blur) {
		snprintf(err, errsz, "the blur is not set up");
		return -1;
	}
	if (errsz)
		err[0] = 0;
	memset(&u->blur_heap, 0, sizeof u->blur_heap);
	if (ariel_heap_create(u->bdev, &u->blur_heap, "blur-scratch", ARIEL_HEAP_VRAM, u->sc_bytes, true)) {
		snprintf(err, errsz, "the blur's scratch heap (%llu bytes)", (unsigned long long)u->sc_bytes);
		return -1;
	}
	if (!ariel_heap_alloc(&u->blur_heap, u->sc_bytes, 256, &u->blur_sc) || ui_gpu_blur_tables(u, err, errsz)) {
		if (!err[0])
			snprintf(err, errsz, "the blur's scratch copy");
		ariel_heap_destroy(&u->blur_heap);
		return -1;
	}
	u->has_sc = true;
	return 0;
}

/* The scratch copy released (its heap back to the kernel: a title runs). Between frames only. */
static inline void ui_gpu_blur_scratch_off(struct ui_gpu *u)
{
	if (!u->has_sc)
		return;
	ariel_heap_destroy(&u->blur_heap);
	memset(&u->blur_sc, 0, sizeof u->blur_sc);
	u->has_sc = false;
}

/* The blur's two compute shaders (blobs: ui_blur_across, ui_blur_comp), after ui_gpu_init_back: the geometry and
 * parameters for the screen w x h and look lk, the parameters in VRAM, the two passes' tables, and the scratch copy
 * (ui_gpu_blur_scratch_on). */
static inline int ui_gpu_init_blur(struct ui_gpu *u, struct ariel_device *d, struct ariel_heap *vram,
                                   struct ariel_heap *tables, const void *const blob[2], const size_t len[2], unsigned w,
                                   unsigned h, const struct back_look *lk, char *err, size_t errsz)
{
	static const unsigned args[2] = { 8 + 11 * 4, 8 + 12 * 4 };    /* the table, then the push words */
	if (!u->has_btex) {
		snprintf(err, errsz, "the blur needs the backdrop's texture first");
		return -1;
	}
	if (back_geom_of(&u->bgeom, w, h, lk) || !(u->sc_bytes = back_scratch_bytes(w, h, lk))) {
		snprintf(err, errsz, "the blur's kernel passes %u taps", BACK_TAPS_MAX);
		return -1;
	}
	for (unsigned i = 0; i < 2; i++) {
		if (ariel_cs_load_blob(&u->bcs[i], d, vram, blob[i], len[i], err, errsz))
			return -1;
		const struct ariel_cs_abi *ab = &u->bcs[i].abi;
		if (ab->arg_bytes != args[i] || ab->res.num != 3 || ab->res.b[0].kind != ARIEL_RES_BUFFER ||
		    ab->res.b[1].kind != ARIEL_RES_BUFFER || ab->res.b[2].kind != ARIEL_RES_BUFFER ||
		    u->bcs[i].block[0] != 8 || u->bcs[i].block[1] != 8) {
			snprintf(err, errsz, "blob %u: not the blur's interface (a table of three buffers, %u bytes of arguments, "
			         "8 x 8 threads)", i, args[i]);
			return -1;
		}
	}
	if (!ariel_heap_alloc(vram, sizeof(struct back_blur_par), 256, &u->blur_par)) {
		snprintf(err, errsz, "heap full");
		return -1;
	}
	struct back_blur_par par;
	back_blur_par_of(&par, &u->bgeom, lk);
	memcpy(u->blur_par.cpu, &par, sizeof par);
	for (unsigned i = 0; i < 2; i++)
		if (!ariel_heap_alloc(tables, u->bcs[i].abi.res.table_bytes, 256, &u->blur_tab[i])) {
			snprintf(err, errsz, "the blur's table %u", i);
			return -1;
		}
	u->bdev = d;
	u->has_blur = true;
	return ui_gpu_blur_scratch_on(u, err, errsz);
}

/* The blur's look from the next recording on (the title page's sweep: launcher/backdrop.h back_look_page): the
 * geometry and the parameters made again; the parameters' buffer is written by the CPU, so no frame that reads it may
 * be in flight (the launcher waits for each frame). Refused (-1) when the kernel or the scratch copy would not fit. */
static inline int ui_gpu_blur_look(struct ui_gpu *u, const struct back_look *lk)
{
	struct back_geom g;
	if (!u->has_blur || back_geom_of(&g, u->bgeom.w, u->bgeom.h, lk) || back_scratch_of(&g) > u->sc_bytes)
		return -1;
	u->bgeom = g;
	struct back_blur_par par;
	back_blur_par_of(&par, &g, lk);
	memcpy(u->blur_par.cpu, &par, sizeof par);
	return 0;
}

/* After a compute write, before a later read by a shader (the header's note: RADV's barrier). */
static inline bool ui_gpu_blur_barrier(struct ariel_cmdbuf *cb)
{
	return ariel_cmd_cs_partial_flush(cb) &&
	       ariel_cmd_acquire_mem_all(cb, ACQUIRE_GCR_GLV_INV(1) | ACQUIRE_GCR_GL1_INV(1));
}

/* The two passes that make slot's blurred picture from its frame (ui_gpu_update_back), into fr, before anything of
 * the frame samples it. skip: a test's control, that pass left out (-1: none). Refused without the scratch copy. */
static inline bool ui_gpu_record_blur_skip(struct ui_gpu *u, struct ariel_frame *fr, unsigned slot, int skip)
{
	if (!u->has_blur || !u->has_sc || slot > 1)
		return false;
	const struct back_geom *g = &u->bgeom;
	const unsigned pitch = u->bdesc.pitch_bytes / 4;
	const uint32_t push[2][12] = {
		{ g->fw, g->fh, pitch, back_frame_y(slot, g->h) * pitch, g->lw, g->step, g->r, g->cx, g->cy, g->cw, g->ch },
		{ g->w, g->h, g->mx, g->my, g->lw, g->lh, back_soft_y(slot, g->h) * pitch, pitch, g->r, g->cx, g->cy, g->cw },
	};
	const unsigned gx[2] = { (g->cw + 7) / 8, (g->w + 7) / 8 }, gy[2] = { (g->ch + 7) / 8, (g->h + 7) / 8 };
	bool ok = true;
	for (unsigned i = 0; i < 2; i++) {
		if ((int)i == skip)
			continue;
		uint8_t a[64];
		memcpy(a, &u->blur_tab[i].va, 8);
		memcpy(a + 8, push[i], u->bcs[i].abi.arg_bytes - 8);
		ok &= ariel_frame_dispatch(fr, &u->bcs[i], a, u->bcs[i].abi.arg_bytes, gx[i], gy[i], 1);
		ok &= ui_gpu_blur_barrier(&fr->cb);
	}
	return ok;
}

static inline bool ui_gpu_record_blur(struct ui_gpu *u, struct ariel_frame *fr, unsigned slot)
{
	return ui_gpu_record_blur_skip(u, fr, slot, -1);
}

/* The shafts' PS (one TABLE32, one buffer: the uniform buffer) and its two blend controls (launcher/shafts.h
 * shafts_eq); refused if the SDK's word for a pass is not shafts_word(), the reference's. */
static inline int ui_gpu_init_shafts(struct ui_gpu *u, struct ariel_device *d, struct ariel_heap *vram,
                                     struct ariel_heap *tables, const void *ps_blob, size_t ps_len, char *err,
                                     size_t errsz)
{
	if (ariel_ps_load_blob(&u->sps, d, vram, ps_blob, ps_len, err, errsz))
		return -1;
	const struct ariel_resources *r = &u->sps.abi.res;
	if (u->sps.abi.arg_bytes != 8 || u->sps.abi.user[0].kind != ARIEL_CS_USER_TABLE32 || r->num != 1 ||
	    r->b[0].kind != ARIEL_RES_BUFFER) {
		snprintf(err, errsz, "blob: expected ui_shafts_fs (one TABLE32, one buffer)");
		return -1;
	}
	ariel_ps_inputs_init(&u->sin, &u->vs, &u->sps);
	for (unsigned s = 0; s < u->nslots; s++)
		if (!ariel_heap_alloc(tables, r->table_bytes, 256, &u->stab[s])) {
			snprintf(err, errsz, "heap full");
			return -1;
		}
	for (unsigned p = 0; p < 2; p++) {
		ariel_blend_control_init(&u->sbc[p]);
		if (ariel_blend_control_set_color(&u->sbc[p], shafts_eq[p].src, ARIEL_BLEND_FUNC_ADD, shafts_eq[p].dst)) {
			snprintf(err, errsz, "shafts: blend equation %u refused", p);
			return -1;
		}
		ariel_blend_control_set_enable(&u->sbc[p], true);
		if (u->sbc[p].cb_blend_control != shafts_word(p)) {
			snprintf(err, errsz, "shafts: pass %u's word 0x%08x, the reference's 0x%08x", p,
			         u->sbc[p].cb_blend_control, shafts_word(p));
			return -1;
		}
	}
	u->has_shafts = true;
	return 0;
}

/* The dust's VS and PS (each one TABLE32 with the uniform buffer; the VS's binding 0 the corners at vertex rate,
 * binding 1 the motes at instance rate, a START_INSTANCE SGPR), its blend control (refused if the SDK's word is not
 * dust_word(), the reference's), and the n motes m copied once to VRAM after the six corners. */
static inline int ui_gpu_init_dust(struct ui_gpu *u, struct ariel_device *d, struct ariel_heap *vram,
                                   struct ariel_heap *tables, const void *vs_blob, size_t vs_len, const void *ps_blob,
                                   size_t ps_len, const struct dust_mote *m, unsigned n, char *err, size_t errsz)
{
	if (ariel_vs_load_blob(&u->dvs, d, vram, vs_blob, vs_len, err, errsz) ||
	    ariel_ps_load_blob(&u->dps, d, vram, ps_blob, ps_len, err, errsz))
		return -1;
	const struct ariel_resources *vr = &u->dvs.abi.res, *pr = &u->dps.abi.res;
	if (u->dvs.vi.num_bindings != 2 || u->dvs.vi.stride[0] != 8 || u->dvs.vi.stride[1] != sizeof(struct dust_mote) ||
	    !(u->dvs.vi.attrib[1] & ARIEL_VS_ATTRIB_INSTANCE) || !(u->dvs.vi.attrib[3] & ARIEL_VS_ATTRIB_INSTANCE) ||
	    u->dvs.start_instance_sgpr < 0 || u->dvs.vertex_offset_sgpr < 0 || u->dvs.abi.arg_bytes != 16 ||
	    vr->num != 1 || vr->b[0].kind != ARIEL_RES_BUFFER || u->dps.abi.arg_bytes != 8 ||
	    u->dps.abi.user[0].kind != ARIEL_CS_USER_TABLE32 || pr->num != 1 || pr->b[0].kind != ARIEL_RES_BUFFER || !n) {
		snprintf(err, errsz, "blobs: expected ui_dust_vs (bindings 0 / 8 and 1 / 48 per instance, a START_INSTANCE "
		         "SGPR, one buffer) and ui_dust_fs (one TABLE32, one buffer)");
		return -1;
	}
	ariel_ps_inputs_init(&u->din, &u->dvs, &u->dps);
	if (!ariel_prim_state_init(&u->dprim, &u->dvs, ARIEL_PRIM_TRILIST)) {
		snprintf(err, errsz, "ui_dust_vs: no primitive state for its hardware stage");
		return -1;
	}
	const uint64_t corners = 6 * 2 * sizeof(float), bytes = corners + (uint64_t)n * sizeof(struct dust_mote);
	if (!ariel_heap_alloc(vram, bytes, 256, &u->dbuf) ||
	    !ariel_heap_alloc(tables, 16u * u->dvs.vi.num_bindings, 256, &u->dvbt)) {
		snprintf(err, errsz, "heap full (dust)");
		return -1;
	}
	for (unsigned s = 0; s < u->nslots; s++)
		if (!ariel_heap_alloc(tables, vr->table_bytes, 256, &u->dvst[s]) ||
		    !ariel_heap_alloc(tables, pr->table_bytes, 256, &u->dpst[s])) {
			snprintf(err, errsz, "heap full (dust tables)");
			return -1;
		}
	static const float c[12] = { 0, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 1 };     /* two triangles */
	memcpy(u->dbuf.cpu, c, sizeof c);
	memcpy((uint8_t *)u->dbuf.cpu + corners, m, (size_t)n * sizeof(struct dust_mote));
	struct ariel_buffer_desc cb, mb;
	if (ariel_desc_vertex_buffer(&cb, u->dbuf.va, 8, 6) ||
	    ariel_desc_vertex_buffer(&mb, u->dbuf.va + corners, sizeof(struct dust_mote), n) ||
	    ariel_vertex_table_put(u->dvbt.cpu, &u->dvs, 0, &cb) || ariel_vertex_table_put(u->dvbt.cpu, &u->dvs, 1, &mb)) {
		snprintf(err, errsz, "dust: vertex table writes refused");
		return -1;
	}
	ariel_blend_control_init(&u->dbc);
	if (ariel_blend_control_set_color(&u->dbc, DUST_SRC, ARIEL_BLEND_FUNC_ADD, DUST_DST) ||
	    ariel_blend_control_set_alpha(&u->dbc, DUST_ASRC, ARIEL_BLEND_FUNC_ADD, DUST_ADST)) {
		snprintf(err, errsz, "dust: blend equation refused");
		return -1;
	}
	ariel_blend_control_set_separate_alpha(&u->dbc, true);
	ariel_blend_control_set_enable(&u->dbc, true);
	if (u->dbc.cb_blend_control != dust_word()) {
		snprintf(err, errsz, "dust: the word 0x%08x, the reference's 0x%08x", u->dbc.cb_blend_control, dust_word());
		return -1;
	}
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	u->dn = n;
	u->has_dust = true;
	return 0;
}

/* Records the dust (one draw, u->dn instances) over the w x h screen with the uniform buffer *ubo; NUM_INSTANCES back
 * to 1 after it (the instance count is state for every later draw of the command buffer). */
static inline bool ui_gpu_record_dust(struct ui_gpu *u, struct ariel_frame *fr, const struct dust_ubo *ubo, unsigned w,
                                      unsigned h)
{
	if (!u->has_dust || fr->slot >= u->nslots)
		return false;
	struct ariel_alloc ub;
	struct ariel_buffer_desc ubd;
	if (!ariel_frame_alloc(fr, sizeof *ubo, 256, &ub) || ariel_desc_buffer(&ubd, ub.va, sizeof *ubo) ||
	    ariel_table_put_buffer(u->dvst[fr->slot].cpu, &u->dvs.abi.res, 0, 0, &ubd) ||
	    ariel_table_put_buffer(u->dpst[fr->slot].cpu, &u->dps.abi.res, 0, 0, &ubd))
		return false;
	memcpy(ub.cpu, ubo, sizeof *ubo);
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	const uint64_t vsa[2] = { u->dvbt.va, u->dvst[fr->slot].va }, psa = u->dpst[fr->slot].va;
	bool ok = ariel_cmd_set_vs(&fr->cb, &u->dvs);
	ok &= ariel_cmd_set_prim_state(&fr->cb, &u->dprim);
	ok &= ariel_cmd_set_ps(&fr->cb, &u->dps);
	ok &= ariel_cmd_set_ps_inputs(&fr->cb, &u->din);
	ok &= ariel_cmd_set_viewport(&fr->cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(&fr->cb, 0, 0, w, h);
	ok &= ariel_cmd_set_vs_args(&fr->cb, &u->dvs, vsa, sizeof vsa);
	ok &= ariel_cmd_set_vertex_offset(&fr->cb, &u->dvs, 0);
	ok &= ariel_cmd_set_start_instance(&fr->cb, &u->dvs, 0);
	ok &= ariel_cmd_set_ps_args(&fr->cb, &u->dps, &psa, sizeof psa);
	ok &= ariel_cmd_set_blend_control(&fr->cb, 0, &u->dbc);
	ok &= ariel_cmd_set_num_instances(&fr->cb, u->dn);
	ok &= ariel_cmd_draw_auto(&fr->cb, 6);
	ok &= ariel_cmd_set_num_instances(&fr->cb, 1);
	return ok;
}

/* Do PSs a and b read the same table (the same bindings at the same offsets, the same size)? */
static inline bool ui_gpu_same_table(const struct ariel_ps *a, const struct ariel_ps *b)
{
	const struct ariel_resources *x = &a->abi.res, *y = &b->abi.res;
	if (a->abi.arg_bytes != b->abi.arg_bytes || x->table_bytes != y->table_bytes || x->num != y->num)
		return false;
	for (unsigned i = 0; i < x->num; i++)
		if (x->b[i].binding != y->b[i].binding || x->b[i].kind != y->b[i].kind || x->b[i].count != y->b[i].count ||
		    x->b[i].offset != y->b[i].offset)
			return false;
	return true;
}

/* The eased move's VS (shell/ui_move.vert, launcher/ui.h struct ui_mvtx) and its two PSs with a window's mask
 * (shell/ui_move.frag, ui_move_img.frag; ps_blob, ips_blob): after ui_gpu_init_img, each PS reading the table of the
 * PS it stands for (ui_fs's, ui_img_fs's), the VS's inputs to both and a VS table (the uniform buffer's V#) a ring
 * slot and draw. */
static inline int ui_gpu_init_move(struct ui_gpu *u, struct ariel_device *d, struct ariel_heap *vram,
                                   struct ariel_heap *tables, const void *vs_blob, size_t vs_len, const void *ps_blob,
                                   size_t ps_len, const void *ips_blob, size_t ips_len, char *err, size_t errsz)
{
	if (!u->has_img) {
		snprintf(err, errsz, "move: the image PS first");
		return -1;
	}
	if (ariel_vs_load_blob(&u->mvs, d, vram, vs_blob, vs_len, err, errsz) ||
	    ariel_ps_load_blob(&u->mps, d, vram, ps_blob, ps_len, err, errsz) ||
	    ariel_ps_load_blob(&u->mips, d, vram, ips_blob, ips_len, err, errsz))
		return -1;
	const struct ariel_resources *vr = &u->mvs.abi.res;
	if (u->mvs.vi.num_bindings != 1 || u->mvs.vi.stride[0] != sizeof(struct ui_mvtx) || u->mvs.abi.arg_bytes != 16 ||
	    u->mvs.vertex_offset_sgpr < 0 || vr->num != 1 || vr->b[0].kind != ARIEL_RES_BUFFER) {
		snprintf(err, errsz, "blob: expected ui_move_vs (one binding of 84 bytes, a vertex table and one buffer)");
		return -1;
	}
	if (!ui_gpu_same_table(&u->mps, &u->ps) || !ui_gpu_same_table(&u->mips, &u->ips)) {
		snprintf(err, errsz, "blobs: expected ui_move_fs and ui_move_img_fs (the tables of ui_fs and ui_img_fs)");
		return -1;
	}
	ariel_ps_inputs_init(&u->min, &u->mvs, &u->mps);
	ariel_ps_inputs_init(&u->miin, &u->mvs, &u->mips);
	if (!ariel_prim_state_init(&u->mprim, &u->mvs, ARIEL_PRIM_TRILIST)) {
		snprintf(err, errsz, "ui_move_vs: no primitive state for its hardware stage");
		return -1;
	}
	for (unsigned s = 0; s < u->nslots; s++)
		for (unsigned k = 0; k < UI_GPU_MAX_DRAWS; k++)
			if (!ariel_heap_alloc(tables, vr->table_bytes, 256, &u->mvst[s][k])) {
				snprintf(err, errsz, "heap full (move tables)");
				return -1;
			}
	u->has_move = true;
	return 0;
}

#define UI_GPU_MAX_RUNS 8      /* the scissors of one layer (launcher/ui.h ui_runs) */

/* Records draw k of moving quads (ui_vertices_move of list l, nv vertices) into frame fr with the factor in *ubo, as
 * ui_gpu_record_draw() (blend on; src the font atlas or the image atlas): one draw a run of quads with the same clip
 * (ui_runs), its scissor the clip's lines (the whole screen without one), from its first vertex (the VS's base vertex).
 * The buffer lives in the frame's scratch, its V# in the slot's and draw's VS table. */
static inline bool ui_gpu_record_move(struct ui_gpu *u, struct ariel_frame *fr, unsigned k, const struct ui_list *l,
                                      const struct ui_mvtx *v, unsigned nv, unsigned w, unsigned h, enum ui_src src,
                                      const struct ui_move_ubo *ubo)
{
	if (!nv)
		return true;
	const bool img = src == UI_SRC_ATLAS;
	struct ui_run runs[UI_GPU_MAX_RUNS];
	const unsigned nr = ui_runs(l, runs, UI_GPU_MAX_RUNS);
	if (!u->has_move || k >= UI_GPU_MAX_DRAWS || src == UI_SRC_BACK || fr->slot >= u->nslots || !nr ||
	    nv != 6 * l->n)
		return false;
	struct ariel_alloc vb, ub;
	struct ariel_buffer_desc vbd, ubd;
	if (!ariel_frame_alloc(fr, (uint64_t)nv * sizeof(*v), 256, &vb) || !ariel_frame_alloc(fr, sizeof *ubo, 256, &ub) ||
	    ariel_desc_vertex_buffer(&vbd, vb.va, sizeof(*v), nv) ||
	    ariel_vertex_table_put(u->vbt[fr->slot][k].cpu, &u->mvs, 0, &vbd) || ariel_desc_buffer(&ubd, ub.va, sizeof *ubo) ||
	    ariel_table_put_buffer(u->mvst[fr->slot][k].cpu, &u->mvs.abi.res, 0, 0, &ubd))
		return false;
	memcpy(vb.cpu, v, (size_t)nv * sizeof(*v));
	memcpy(ub.cpu, ubo, sizeof *ubo);
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	const uint64_t vsa[2] = { u->vbt[fr->slot][k].va, u->mvst[fr->slot][k].va }, psa = img ? u->ipst.va : u->pst.va;
	bool ok = ariel_cmd_set_vs(&fr->cb, &u->mvs);
	ok &= ariel_cmd_set_prim_state(&fr->cb, &u->mprim);
	ok &= ariel_cmd_set_ps(&fr->cb, img ? &u->mips : &u->mps);
	ok &= ariel_cmd_set_ps_inputs(&fr->cb, img ? &u->miin : &u->min);
	ok &= ariel_cmd_set_viewport(&fr->cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
	ok &= ariel_cmd_set_vs_args(&fr->cb, &u->mvs, vsa, sizeof vsa);
	ok &= ariel_cmd_set_ps_args(&fr->cb, img ? &u->mips : &u->mps, &psa, sizeof psa);
	ok &= ariel_cmd_set_blend_control(&fr->cb, 0, &u->bc);
	for (unsigned i = 0; i < nr; i++) {
		unsigned y0 = 0, y1 = h;
		if (runs[i].clip) {
			y0 = runs[i].y0 < 0 ? 0 : runs[i].y0 > (int)h ? h : (unsigned)runs[i].y0;
			y1 = runs[i].y1 < (int)y0 ? y0 : runs[i].y1 > (int)h ? h : (unsigned)runs[i].y1;
		}
		if (y1 == y0)
			continue;
		ok &= ariel_cmd_set_scissor(&fr->cb, 0, y0, w, y1 - y0);
		ok &= ariel_cmd_set_vertex_offset(&fr->cb, &u->mvs, 6 * runs[i].first);
		ok &= ariel_cmd_draw_auto(&fr->cb, 6 * runs[i].n);
	}
	return ok;
}

/* Records draw k (0..UI_GPU_MAX_DRAWS-1, each draw of a frame its own) of quads into frame fr, over
 * the color target already bound by the caller (and the default state already emitted); src: the font
 * atlas (the solid PS), the image atlas or the backdrop (the image PS). blend false: the control "blend off". */
static inline bool ui_gpu_record_draw(struct ui_gpu *u, struct ariel_frame *fr, unsigned k, const struct ui_vtx *v,
                                      unsigned nv, unsigned w, unsigned h, bool blend, enum ui_src src)
{
	if (!nv)
		return true;
	const bool img = src != UI_SRC_FONT;
	if (k >= UI_GPU_MAX_DRAWS || (img && !u->has_img) || (src == UI_SRC_BACK && !u->has_back))
		return false;
	struct ariel_alloc vb;
	struct ariel_buffer_desc vbd;
	if (fr->slot >= UI_GPU_MAX_SLOTS || !ariel_frame_alloc(fr, (uint64_t)nv * sizeof(*v), 256, &vb) ||
	    ariel_desc_vertex_buffer(&vbd, vb.va, sizeof(*v), nv) ||
	    ariel_vertex_table_put(u->vbt[fr->slot][k].cpu, &u->vs, 0, &vbd))
		return false;
	memcpy(vb.cpu, v, (size_t)nv * sizeof(*v));
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	const uint64_t vsa = u->vbt[fr->slot][k].va, psa = src == UI_SRC_BACK ? u->bpst.va : img ? u->ipst.va : u->pst.va;
	bool ok = ariel_cmd_set_vs(&fr->cb, &u->vs);
	ok &= ariel_cmd_set_prim_state(&fr->cb, &u->prim);
	ok &= ariel_cmd_set_ps(&fr->cb, img ? &u->ips : &u->ps);
	ok &= ariel_cmd_set_ps_inputs(&fr->cb, img ? &u->iin : &u->in);
	ok &= ariel_cmd_set_viewport(&fr->cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(&fr->cb, 0, 0, w, h);
	ok &= ariel_cmd_set_vs_args(&fr->cb, &u->vs, &vsa, sizeof vsa);
	ok &= ariel_cmd_set_vertex_offset(&fr->cb, &u->vs, 0);
	ok &= ariel_cmd_set_ps_args(&fr->cb, img ? &u->ips : &u->ps, &psa, sizeof psa);
	if (blend)
		ok &= ariel_cmd_set_blend_control(&fr->cb, 0, &u->bc);
	ok &= ariel_cmd_draw_auto(&fr->cb, nv);
	return ok;
}

/* Records the shafts' two passes (draws k and k + 1) over the whole w x h screen with the uniform buffer *ubo, after
 * the backdrop's draw. The buffer lives in the frame's scratch, its V# in the slot's PS table (written each frame). */
static inline bool ui_gpu_record_shafts(struct ui_gpu *u, struct ariel_frame *fr, unsigned k,
                                        const struct shafts_ubo *ubo, unsigned w, unsigned h)
{
	if (!u->has_shafts || k + 1 >= UI_GPU_MAX_DRAWS || fr->slot >= UI_GPU_MAX_SLOTS)
		return false;
	const struct ariel_resources *r = &u->sps.abi.res;
	struct ariel_alloc ub, vb;
	const struct ariel_alloc *tab = &u->stab[fr->slot];
	struct ariel_buffer_desc ubd;
	if (fr->slot >= u->nslots || !ariel_frame_alloc(fr, sizeof *ubo, 256, &ub) ||
	    !ariel_frame_alloc(fr, 12 * sizeof(struct ui_vtx), 256, &vb) || ariel_desc_buffer(&ubd, ub.va, sizeof *ubo) ||
	    ariel_table_put_buffer(tab->cpu, r, 0, 0, &ubd))
		return false;
	memcpy(ub.cpu, ubo, sizeof *ubo);
	struct ui_vtx *v = vb.cpu;
	const float fw = (float)w, fh = (float)h;
	for (unsigned p = 0; p < 2; p++) {
		const float m = (float)p;
		const struct ui_vtx c[4] = {
			{ -1.0f, -1.0f, 0.0f, 0.0f, { m, 0, 0, 0 } }, { 1.0f, -1.0f, fw, 0.0f, { m, 0, 0, 0 } },
			{ -1.0f, 1.0f, 0.0f, fh, { m, 0, 0, 0 } }, { 1.0f, 1.0f, fw, fh, { m, 0, 0, 0 } },
		};
		static const unsigned o[6] = { 0, 1, 2, 2, 1, 3 };
		for (unsigned i = 0; i < 6; i++)
			v[p * 6 + i] = c[o[i]];
	}
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
	bool ok = true;
	for (unsigned p = 0; p < 2; p++) {
		struct ariel_buffer_desc pd;
		if (ariel_desc_vertex_buffer(&pd, vb.va + p * 6 * sizeof(struct ui_vtx), sizeof(struct ui_vtx), 6) ||
		    ariel_vertex_table_put(u->vbt[fr->slot][k + p].cpu, &u->vs, 0, &pd))
			return false;
		__atomic_thread_fence(__ATOMIC_SEQ_CST);
		const uint64_t vsa = u->vbt[fr->slot][k + p].va, psa = tab->va;
		ok &= ariel_cmd_set_vs(&fr->cb, &u->vs);
		ok &= ariel_cmd_set_prim_state(&fr->cb, &u->prim);
		ok &= ariel_cmd_set_ps(&fr->cb, &u->sps);
		ok &= ariel_cmd_set_ps_inputs(&fr->cb, &u->sin);
		ok &= ariel_cmd_set_viewport(&fr->cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
		ok &= ariel_cmd_set_scissor(&fr->cb, 0, 0, w, h);
		ok &= ariel_cmd_set_vs_args(&fr->cb, &u->vs, &vsa, sizeof vsa);
		ok &= ariel_cmd_set_vertex_offset(&fr->cb, &u->vs, 0);
		ok &= ariel_cmd_set_ps_args(&fr->cb, &u->sps, &psa, sizeof psa);
		ok &= ariel_cmd_set_blend_control(&fr->cb, 0, &u->sbc[p]);
		ok &= ariel_cmd_draw_auto(&fr->cb, 6);
	}
	return ok;
}

/* One draw of the font atlas's quads (the MVP's single draw a frame). */
static inline bool ui_gpu_record(struct ui_gpu *u, struct ariel_frame *fr, const struct ui_vtx *v, unsigned nv,
                                 unsigned w, unsigned h, bool blend)
{
	return ui_gpu_record_draw(u, fr, 0, v, nv, w, h, blend, UI_SRC_FONT);
}

#endif /* ARIEL_LAUNCHER_UI_GPU_H */
