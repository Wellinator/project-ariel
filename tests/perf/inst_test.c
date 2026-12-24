// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 4: instanced cubes on the board, per pixel (sdk/PROPOSAL-instancing.md
 * step 4).
 *
 *   inst_test [--size WxH] [--instances N] [--first-instance F] [--iters K] [--ref-only]
 *             [--control count1|start0] [--vs FILE] [--ps FILE]
 *
 * ONE draw of N cubes: tests/graphics' cube (24 vertices, 36 16-bit indices, the matrix in the VS's UBO,
 * the 24x4 checker texture in the PS, back faces culled, D32 depth LESS), through
 * tests/perf/cube_inst.vert, whose location 2 comes per instance from binding 1 (stride 16: xyz the
 * instance's offset, w = 1.0, the uv scale). The SDK's instancing calls (draw.h):
 * ariel_cmd_set_num_instances(N), ariel_cmd_set_start_instance(F); the per-instance buffer holds
 * F + N entries and instance i reads entry F + i (the fetch index start instance + InstanceID).
 * Entries 0 .. F-1 are decoys (each grid offset moved by half a spacing in x and y), so a draw
 * that ignored the start instance would place cubes elsewhere.
 *
 * The reference per pixel: tests/perf/inst_ref.h (tests/graphics/cube_ref.h's rules per instance; the
 * tolerances and why: there). Every judged pixel must be exactly its texel's color, outside the
 * cubes the clear color exactly; depth is not judged (cube_test judges it for the same pipeline).
 * Each instance must have at least MIN_PX judged pixels in every iteration (a missing instance
 * cannot pass as a small one). Iteration k: yaw 35 + 47 k degrees, pitch +24 / -24 (even / odd).
 *
 * --ref-only: no device; the references and their statistics, and the controls' predictions: the
 * start0 geometry (entries 0 .. N-1) and the count1 one (one instance) must each differ from the
 * correct reference in at least MIN_PX judged pixels. For make check.
 *
 * Controls (exit 0 only if the check sees the defect, i.e. some judged pixel is wrong):
 *   count1   ariel_cmd_set_num_instances(1): only instance 0 drawn
 *   start0   ariel_cmd_set_start_instance(0) with --first-instance F > 0: entries 0 .. N-1 read
 *
 * Exit codes: 0 ok (or control detected), 1 setup, 2 fence timeout (hang), 3 pixels wrong (or a
 * control not detected, or the reference's own checks failed).
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/desc.h"
#include "ariel/device.h"
#include "ariel/draw.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"
#include "inst_ref.h"

#define TIMEOUT_NS      3000000000ull
#define SLOT_BYTES      (256u << 10)
#define MAX_ITERS       16u
#define MAX_FIRST       64u
#define MIN_PX          100u
#define ALIGN_UP(x, a)  (((x) + ((uint64_t)(a) - 1)) & ~((uint64_t)(a) - 1))

enum control { CTL_NONE, CTL_COUNT1, CTL_START0 };

struct inst4 {
	float x, y, z, w;
};

/* the per-instance buffer: entries 0 .. F-1 decoys, F .. F+N-1 the grid */
static void fill_instances(struct inst4 *e, unsigned n, unsigned first)
{
	for (unsigned j = 0; j < first + n; j++) {
		float o[3];
		inst_grid_offset(j < first ? j % n : j - first, n, o);
		const float d = j < first ? (float)(INST_SPACING / 2) : 0.0f;
		e[j] = (struct inst4){ o[0] + d, o[1] + d, o[2], 1.0f };
	}
}

/* the offsets the reference draws: instance i reads entry base + i */
static void ref_offsets(const struct inst4 *e, unsigned n, unsigned base, float off[][3])
{
	for (unsigned i = 0; i < n; i++)
		off[i][0] = e[base + i].x, off[i][1] = e[base + i].y, off[i][2] = e[base + i].z;
}

static void iter_matrix(unsigned k, unsigned w, unsigned h, float mvpf[16], double mv[16])
{
	double mvp[16];
	inst_build_mvp(mvp, mv, (double)w / h, 35.0 + 47.0 * k, (k & 1) ? -24.0 : 24.0, INST_D);
	cube_mvp_floats(mvp, mvpf);
}

/* judged pixels per instance; returns the smallest count */
static uint64_t per_instance(const struct pxref *px, size_t npx, unsigned n, uint64_t cnt[INST_MAX])
{
	memset(cnt, 0, INST_MAX * sizeof cnt[0]);
	for (size_t i = 0; i < npx; i++)
		if (px[i].cls == PX_FACE)
			cnt[px[i].tri / 12]++;
	uint64_t mn = UINT64_MAX;
	for (unsigned i = 0; i < n; i++)
		mn = cnt[i] < mn ? cnt[i] : mn;
	return mn;
}

static const char *ref_err(int e)
{
	return e == -1 ? "a vertex at or behind the near plane, a degenerate triangle, or a facing that disagrees with "
			 "the geometry" : "a uv outside its face's region";
}

static void print_ref(unsigned k, const struct refstats *st, uint64_t tie, const uint64_t cnt[INST_MAX], unsigned n)
{
	uint64_t judged = 0;
	for (unsigned f = 0; f < 6; f++)
		judged += st->judged_face[f];
	printf("[ref] iteration %u: %u front triangles, w %.3f .. %.3f; judged %" PRIu64 " cube px, clear %" PRIu64
	       "; not judged: %" PRIu64 " edge, %" PRIu64 " checker, %" PRIu64 " depth tie; per instance", k,
	       st->front_tris, st->wmin, st->wmax, judged, st->clear, st->skip_edge, st->skip_checker, tie);
	for (unsigned i = 0; i < n; i++)
		printf(" %" PRIu64, cnt[i]);
	printf("\n");
}

/* judged pixels where two references expect different values (one judged, the other judged or
 * clear) */
static uint64_t ref_differ(const struct pxref *a, const struct pxref *b, size_t npx)
{
	uint64_t d = 0;
	for (size_t i = 0; i < npx; i++)
		if (a[i].cls != PX_SKIP && b[i].cls != PX_SKIP &&
		    (a[i].cls != b[i].cls || (a[i].cls == PX_FACE && a[i].color != b[i].color)))
			d++;
	return d;
}

static struct rtri g_tris[INST_NT], g_tris2[INST_NT];

static int ref_only(unsigned w, unsigned h, unsigned n, unsigned first, unsigned iters)
{
	struct pxref *px = malloc((size_t)w * h * sizeof *px), *p2 = malloc((size_t)w * h * sizeof *p2);
	if (!px || !p2)
		return 1;
	struct vtx v[NV];
	uint32_t idx[NI];
	build_cube(v, idx);
	static struct inst4 e[MAX_FIRST + INST_MAX];
	fill_instances(e, n, first);
	float off[INST_MAX][3], off0[INST_MAX][3];
	ref_offsets(e, n, first, off);
	ref_offsets(e, n, 0, off0);
	int rc = 0;
	for (unsigned k = 0; k < iters && !rc; k++) {
		double mv[16];
		float mvpf[16];
		iter_matrix(k, w, h, mvpf, mv);
		struct refstats st, st2;
		uint64_t tie, tie2, cnt[INST_MAX];
		int er = inst_build_ref(px, w, h, mvpf, mv, v, idx, (const float (*)[3])off, n, &st, g_tris, &tie);
		if (er) {
			fprintf(stderr, "[ERROR] reference: %s\n", ref_err(er));
			rc = 3;
			break;
		}
		const uint64_t mn = per_instance(px, (size_t)w * h, n, cnt);
		print_ref(k, &st, tie, cnt, n);
		if (mn < MIN_PX) {
			printf("[ERROR] iteration %u: an instance has %" PRIu64 " judged px (< %u)\n", k, mn, MIN_PX);
			rc = 3;
		}
		/* the controls' predictions */
		if (n > 1) {
			er = inst_build_ref(p2, w, h, mvpf, mv, v, idx, (const float (*)[3])off, 1, &st2, g_tris2, &tie2);
			const uint64_t d1 = er ? 0 : ref_differ(px, p2, (size_t)w * h);
			printf("[%s] iteration %u: control count1 (one instance) differs in %" PRIu64 " judged px\n",
			       d1 >= MIN_PX ? "ok" : "ERROR", k, d1);
			rc = d1 >= MIN_PX ? rc : 3;
		}
		if (first) {
			er = inst_build_ref(p2, w, h, mvpf, mv, v, idx, (const float (*)[3])off0, n, &st2, g_tris2, &tie2);
			const uint64_t d0 = er ? 0 : ref_differ(px, p2, (size_t)w * h);
			printf("[%s] iteration %u: control start0 (entries 0 .. %u) differs in %" PRIu64 " judged px%s\n",
			       d0 >= MIN_PX ? "ok" : "ERROR", k, n - 1, d0, er ? " (its reference failed)" : "");
			rc = d0 >= MIN_PX ? rc : 3;
		}
	}
	free(px);
	free(p2);
	printf("%s reference only, %ux%u, %u instances from %u, %u iteration(s)\n[end] exit code %d\n",
	       rc ? "[ERROR]" : "[ok]", w, h, n, first, iters, rc);
	return rc;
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

int main(int argc, char **argv)
{
	unsigned w = 1000, h = 600, n = 16, first = 0, iters = 2;
	bool refonly = false, bad = false;
	enum control ctl = CTL_NONE;
	const char *vs_path = "tests/perf/cube_inst_vs.asb", *ps_path = "tests/perf/tri_tex_fs.asb";   /* tests/perf/Makefile INSTB */
	static const struct option lo[] = {
		{ "size", required_argument, 0, 's' }, { "instances", required_argument, 0, 'n' },
		{ "first-instance", required_argument, 0, 'f' }, { "iters", required_argument, 0, 'i' },
		{ "ref-only", no_argument, 0, 'R' }, { "control", required_argument, 0, 'C' },
		{ "vs", required_argument, 0, 'v' }, { "ps", required_argument, 0, 'p' }, { 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 's': bad |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'n': n = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'f': first = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'R': refonly = true; break;
		case 'C':
			ctl = !strcmp(optarg, "count1") ? CTL_COUNT1 : !strcmp(optarg, "start0") ? CTL_START0 : CTL_NONE;
			bad |= ctl == CTL_NONE;
			break;
		case 'v': vs_path = optarg; break;
		case 'p': ps_path = optarg; break;
		default: bad = true; break;
		}
	}
	bad |= !w || !h || w > 4096 || h > 4096 || !n || n > INST_MAX || first > MAX_FIRST || !iters || iters > MAX_ITERS;
	bad |= (ctl == CTL_COUNT1 && n < 2) || (ctl == CTL_START0 && !first) || (refonly && ctl);
	if (bad) {
		printf("usage: %s [--size WxH] [--instances 1..%u] [--first-instance 0..%u] [--iters 1..%u] [--ref-only] "
		       "[--control count1 (N > 1)|start0 (F > 0)] [--vs FILE] [--ps FILE]\n", argv[0], INST_MAX, MAX_FIRST,
		       MAX_ITERS);
		return 1;
	}
	if (refonly)
		return ref_only(w, h, n, first, iters);

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 }, tables = { 0 };
	struct ariel_ring ring;
	struct pxref *px = malloc((size_t)w * h * sizeof *px);
	if (!px || ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	struct ariel_gfx_device g;
	char err[256] = "";
	if (ariel_gfx_device_init(&g, &d)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	struct ariel_color_target rt;
	struct ariel_color_target_desc rd = { .va = ARIEL_CB_BASE_ALIGN, .width = w, .height = h,
					      .format = ARIEL_COLOR_R8G8B8A8_UNORM };
	uint64_t zsize;
	uint32_t zalign;
	if (ariel_color_target_init(&rt, &rd, err, sizeof err) ||
	    ariel_depth_target_layout(ARIEL_DEPTH_D32_FLOAT, w, h, &zsize, &zalign)) {
		fprintf(stderr, "[error] targets: %s\n", err[0] ? err : "depth layout refused");
		goto out;
	}
	const uint64_t zoff = ALIGN_UP(rt.size_bytes, zalign), region = zoff + zsize;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, region + (8 << 20), true) ||
	    ariel_heap_create_va32(&d, &tables, "tables-va32", ARIEL_HEAP_VRAM, 1u << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 2 << 20, true))
		goto out;
	static uint32_t vs_blob[4096], ps_blob[4096];
	size_t vs_size = read_file(vs_path, vs_blob, sizeof vs_blob), ps_size = read_file(ps_path, ps_blob, sizeof ps_blob);
	struct ariel_vs vs;
	struct ariel_ps ps;
	if (!vs_size || !ps_size || ariel_vs_load_blob(&vs, &d, &vram, vs_blob, vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(&ps, &d, &vram, ps_blob, ps_size, err, sizeof err)) {
		fprintf(stderr, "[error] shader blob refused: %s\n", err);
		goto out;
	}
	const struct ariel_resources *vr = &vs.abi.res, *pr = &ps.abi.res;
	if (vs.vi.num_bindings != 2 || vs.vi.stride[0] != sizeof(struct vtx) || vs.vi.stride[1] != sizeof(struct inst4) ||
	    !(vs.vi.attrib[2] & ARIEL_VS_ATTRIB_INSTANCE) || vs.start_instance_sgpr < 0 || vs.abi.arg_bytes != 16 ||
	    vr->num != 1 || vr->b[0].binding != 2 || ps.abi.arg_bytes != 8 || pr->num != 2) {
		fprintf(stderr, "[error] blobs: expected cube_inst_vs (bindings 0 / 20 and 1 / 16, location 2 per instance, "
			"a START_INSTANCE SGPR, UBO binding 2) and tri_tex_fs\n");
		goto out;
	}
	struct ariel_ps_inputs in;
	ariel_ps_inputs_init(&in, &vs, &ps);

	/* ---- memory ---- */
	struct ariel_alloc area, vbuf, nbuf, ibuf, ubuf, texm, vbt, vst, pst;
	struct ariel_image_desc tex_d;
	struct ariel_image_info ti = { .va = 1u << 16, .width = TEX_W, .height = TEX_H, .format = ARIEL_TEX_R8G8B8A8_UNORM };
	if (ariel_desc_image(&tex_d, &ti, err, sizeof err)) {
		fprintf(stderr, "[error] texture: %s\n", err);
		goto out;
	}
	if (!ariel_heap_alloc(&vram, region, zalign, &area) || !ariel_heap_alloc(&vram, NV * sizeof(struct vtx), 256, &vbuf) ||
	    !ariel_heap_alloc(&vram, (first + n) * sizeof(struct inst4), 256, &nbuf) ||
	    !ariel_heap_alloc(&vram, NI * 2, 256, &ibuf) || !ariel_heap_alloc(&vram, 256, 256, &ubuf) ||
	    !ariel_heap_alloc(&vram, tex_d.size_bytes, 1u << 16, &texm) ||
	    !ariel_heap_alloc(&tables, 16u * vs.vi.num_bindings, 256, &vbt) ||
	    !ariel_heap_alloc(&tables, vr->table_bytes, 256, &vst) || !ariel_heap_alloc(&tables, pr->table_bytes, 256, &pst))
		goto out;
	rd.va = area.va;
	struct ariel_depth_target dt;
	struct ariel_depth_target_desc zd = { .va = area.va + zoff, .width = w, .height = h, .format = ARIEL_DEPTH_D32_FLOAT,
					      .clear_depth = 1.0f };
	ti.va = texm.va;
	if (ariel_color_target_init(&rt, &rd, err, sizeof err) || ariel_depth_target_init(&dt, &zd, err, sizeof err) ||
	    ariel_desc_image(&tex_d, &ti, err, sizeof err)) {
		fprintf(stderr, "[error] targets: %s\n", err);
		goto out;
	}
	struct vtx cv[NV];
	uint32_t cidx[NI];
	build_cube(cv, cidx);
	memcpy(vbuf.cpu, cv, sizeof cv);
	uint16_t *ip = ibuf.cpu;
	for (unsigned i = 0; i < NI; i++)
		ip[i] = (uint16_t)cidx[i];
	static struct inst4 ent[MAX_FIRST + INST_MAX];
	fill_instances(ent, n, first);
	memcpy(nbuf.cpu, ent, (first + n) * sizeof ent[0]);
	volatile uint32_t *tp = texm.cpu;
	for (unsigned y = 0; y < TEX_H; y++)
		for (unsigned x = 0; x < tex_d.pitch_bytes / 4; x++)
			tp[y * (tex_d.pitch_bytes / 4) + x] = x < TEX_W ? k_col[x / 4][((x % 4) + y) & 1] : 0xDEADBEEFu;
	struct ariel_buffer_desc vbd, nbd, ubd;
	struct ariel_sampler_desc smp;
	struct ariel_sampler_info si = { .mag = ARIEL_FILTER_NEAREST, .min = ARIEL_FILTER_NEAREST, .mip = ARIEL_FILTER_NEAREST,
					 .u = ARIEL_ADDRESS_CLAMP_EDGE, .v = ARIEL_ADDRESS_CLAMP_EDGE,
					 .w = ARIEL_ADDRESS_CLAMP_EDGE };
	if (ariel_desc_vertex_buffer(&vbd, vbuf.va, sizeof(struct vtx), NV) ||
	    ariel_desc_vertex_buffer(&nbd, nbuf.va, sizeof(struct inst4), first + n) || ariel_desc_buffer(&ubd, ubuf.va, 64) ||
	    ariel_desc_sampler(&smp, &si, err, sizeof err)) {
		fprintf(stderr, "[error] descriptors: %s\n", err);
		goto out;
	}
	if (ariel_vertex_table_put(vbt.cpu, &vs, 0, &vbd) || ariel_vertex_table_put(vbt.cpu, &vs, 1, &nbd) ||
	    ariel_table_put_buffer(vst.cpu, vr, 2, 0, &ubd) || ariel_table_put_image(pst.cpu, pr, 0, 0, &tex_d) ||
	    ariel_table_put_sampler(pst.cpu, pr, 1, 0, &smp)) {
		fprintf(stderr, "[error] table writes refused\n");
		goto out;
	}
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, SLOT_BYTES, NULL))
		goto out;
	const unsigned draw_n = ctl == CTL_COUNT1 ? 1u : n, draw_first = ctl == CTL_START0 ? 0u : first;
	printf("[cfg] color %ux%u R8G8B8A8 at 0x%" PRIx64 ", depth D32 at 0x%" PRIx64 "; %u instances, first instance %u "
	       "(%u entries of 16 bytes at 0x%" PRIx64 ", V# %08x %08x %08x %08x); grid spacing %.2f, camera at %.1f; "
	       "%u iteration(s)%s%s\n", w, h, rd.va, zd.va, n, first, first + n, nbuf.va, nbd.dw[0], nbd.dw[1], nbd.dw[2],
	       nbd.dw[3], INST_SPACING, INST_D, iters, ctl ? "  CONTROL: " : "",
	       ctl == CTL_COUNT1 ? "count1 (set_num_instances(1))" : ctl == CTL_START0 ? "start0 (set_start_instance(0))" : "");

	float off[INST_MAX][3];
	ref_offsets(ent, n, first, off);
	unsigned bad_iters = 0;
	for (unsigned k = 0; k < iters; k++) {
		const uint32_t clear = 0x3C5A0000u ^ (k * 0x9E37u);
		double mv[16];
		float mvpf[16];
		iter_matrix(k, w, h, mvpf, mv);
		memcpy(ubuf.cpu, mvpf, sizeof mvpf);
		struct refstats st;
		uint64_t tie, cnt[INST_MAX];
		int er = inst_build_ref(px, w, h, mvpf, mv, cv, cidx, (const float (*)[3])off, n, &st, g_tris, &tie);
		if (er) {
			fprintf(stderr, "[error] reference: %s\n", ref_err(er));
			goto out;
		}
		const uint64_t mn = per_instance(px, (size_t)w * h, n, cnt);
		print_ref(k, &st, tie, cnt, n);
		if (mn < MIN_PX) {
			fprintf(stderr, "[error] iteration %u: an instance has %" PRIu64 " judged px (< %u): setup\n", k, mn, MIN_PX);
			goto out;
		}
		__atomic_thread_fence(__ATOMIC_SEQ_CST);        /* WC VRAM writes before the submit */

		struct ariel_depth_control dc;
		ariel_depth_control_init(&dc, true, true, ARIEL_COMPARE_LESS);
		struct ariel_primitive_setup prim;
		ariel_primitive_setup_init(&prim, ARIEL_CULL_BACK, ARIEL_FRONT_CCW);
		const uint64_t vsa[2] = { vbt.va, vst.va };
		const uint64_t psa = pst.va;
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		bool ok = ariel_cmd_fill(&fr.cb, area.va, rt.size_bytes, clear, true);
		ok &= ariel_cmd_clear_depth_target(&fr.cb, &dt, 1.0f);
		ok &= ariel_cmd_gfx_default_state(&fr.cb, &g);
		ok &= ariel_cmd_set_color_target(&fr.cb, 0, &rt);
		ok &= ariel_cmd_set_depth_target(&fr.cb, &dt);
		ok &= ariel_cmd_set_depth_control(&fr.cb, &dc);
		ok &= ariel_cmd_set_primitive_setup(&fr.cb, &prim);
		ok &= ariel_cmd_set_vs(&fr.cb, &vs);
		{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
			struct ariel_prim_state pst;
			ok &= ariel_prim_state_init(&pst, &vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(&fr.cb, &pst);
		}
		ok &= ariel_cmd_set_ps(&fr.cb, &ps);
		ok &= ariel_cmd_set_ps_inputs(&fr.cb, &in);
		ok &= ariel_cmd_set_viewport(&fr.cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
		ok &= ariel_cmd_set_scissor(&fr.cb, 0, 0, w, h);
		ok &= ariel_cmd_set_vs_args(&fr.cb, &vs, vsa, sizeof vsa);
		ok &= ariel_cmd_set_vertex_offset(&fr.cb, &vs, 0);
		ok &= ariel_cmd_set_start_instance(&fr.cb, &vs, draw_first);
		ok &= ariel_cmd_set_num_instances(&fr.cb, draw_n);
		ok &= ariel_cmd_set_ps_args(&fr.cb, &ps, &psa, sizeof psa);
		ok &= ariel_cmd_set_index_size(&fr.cb, 16);
		ok &= ariel_cmd_draw_index(&fr.cb, NI, ibuf.va);
		if (!ok) {
			fprintf(stderr, "[error] recording failed\n");
			goto out;
		}
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] iteration %u: draw frame fence did not signal (GPU hang?)\n", k);
			rc = 2;
			goto out;
		}

		uint64_t judged = 0, wrong = 0, cube_wrong = 0, out_wrong = 0, inst_wrong[INST_MAX] = { 0 };
		unsigned shown = 0;
		const volatile uint32_t *ci = area.cpu;
		const unsigned row_dw = rt.pitch_bytes / 4;
		for (unsigned y = 0; y < h; y++)
			for (unsigned x = 0; x < w; x++) {
				const struct pxref *p = &px[(size_t)y * w + x];
				if (p->cls == PX_SKIP)
					continue;
				const uint32_t want = p->cls == PX_FACE ? p->color : clear, got = ci[(uint64_t)y * row_dw + x];
				judged++;
				if (got == want)
					continue;
				wrong++;
				if (p->cls == PX_FACE) {
					cube_wrong++;
					inst_wrong[p->tri / 12]++;
				} else {
					out_wrong++;
				}
				if (shown++ < 6 && !ctl)
					printf("[px]  (%u, %u) %s %u: 0x%08x, expected 0x%08x\n", x, y,
					       p->cls == PX_FACE ? "instance" : "outside", p->cls == PX_FACE ? p->tri / 12u : 0u,
					       got, want);
			}
		unsigned inst_bad = 0;
		for (unsigned i = 0; i < n; i++)
			inst_bad += inst_wrong[i] > 0;
		printf("[%s] iteration %u: %" PRIu64 " judged px, %" PRIu64 " wrong (%" PRIu64 " on cubes, in %u of %u instances; "
		       "%" PRIu64 " outside)\n", wrong ? (ctl ? "info" : "ERROR") : "ok", k, judged, wrong, cube_wrong, inst_bad, n,
		       out_wrong);
		bad_iters += wrong > 0;
	}
	if (ctl) {
		rc = bad_iters ? 0 : 3;
		printf("%s control %s: wrong pixels in %u of %u iterations%s\n", rc ? "[ERROR]" : "[ok]",
		       ctl == CTL_COUNT1 ? "count1" : "start0", bad_iters, iters, rc ? ": the check MISSED it" : "");
	} else {
		rc = bad_iters ? 3 : 0;
		printf("%s %u instanced cubes in one draw (first instance %u), every judged pixel exact in %u of %u iterations\n",
		       rc ? "[ERROR]" : "[ok]", n, first, iters - bad_iters, iters);
	}
out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&tables);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	free(px);
	printf("[end] exit code %d\n", rc);
	return rc;
}
