// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 3 step 5d: the textured cube rotating on screen.
 *
 *   sudo cube_kms [--seconds S] [--control no-draw] [--vs cube_vs.asb] [--ps tri_tex_fs.asb]
 *   cube_kms --dry-run [--size WxH] [--frames N]       (CPU only: make check)
 *
 * The draw of cube_test (step 5c) into the scanout buffers themselves: two linear XRGB8888
 * framebuffers, each an ariel_color_target in B8G8R8A8_UNORM, as tri_kms; one D32 depth target in
 * VRAM cleared every frame. Each frame the model turns (yaw 0.75 degree per frame, pitch swinging
 * between +28 and -28 degrees), so every face comes into view.
 *
 * Every frame: a free buffer (ariel_display_acquire()); GPU: clear to dark gray, clear depth, the
 * cube (vertex buffer table, the matrix in the VS's UBO, 16-bit draw_index, cull back, D32 LESS);
 * CPU: waits for the fence, spot-checks the center of every checker cell of every visible face
 * (up to 48 samples) and a 5x5 grid against the reference (cube_ref.h; a sample within 1/32 px of
 * an edge or checker line is skipped); flip at the next vblank. Frame 0 (shown with a modeset) and
 * the last frame are checked in every pixel. Objective verdict as tri_kms: the checks, flips
 * delivered, drmModeGetCrtc (after the modeset, every 10 s, at the end).
 *
 * --control no-draw: everything but DRAW_INDEX_2; passes only if every frame's spot check and both
 * full checks see the missing cube.
 *
 * --dry-run: no device and no screen; the reference and the two checks over every pose of the
 * rotation, against each other (dry_run() below). Default 2560x1080 (the board's mode), 1440 frames.
 *
 * Exit codes: 0 ok (or control detected), 1 setup (a reference error included), 2 GPU fence timeout
 * (hang), 3 pixels wrong (or the control not detected, or the dry run failed), 4 scanout check
 * failed, 9 a flip event never arrived.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/desc.h"
#include "ariel/device.h"
#include "ariel/display.h"
#include "ariel/draw.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "cube_ref.h"
#include "frame_dump.h"

#define TIMEOUT_NS      3000000000ull
#define FLIP_TIMEOUT_MS 1000
#define NBUF            2u
#define SLOT_BYTES      (64u << 10)
#define CLEAR           0xFF202020u     /* B8G8R8A8: dark gray, alpha 1 */

static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

/* the rotation (cube_frame_matrix) and the BGRA byte order (cube_bgra) are in cube_ref.h, shared
 * with cube_test --poses / --bgra, which checks the same poses offscreen */
static uint32_t expect(const struct pxref *p)
{
	return p->cls == PX_FACE ? cube_bgra(p->color) : CLEAR;
}

struct full {
	uint64_t judged, cube, wrong, skipped, ref_err;
};

#define SPOT_REF_ERR    (~0u)   /* spot_check(): the reference itself failed (not a pixel verdict) */

/* ref_err counts pixels whose reference failed (a uv outside its face's region: a setup error,
 * never a verdict about the GPU); they are not judged. */
static void full_check(struct full *s, const uint32_t *img, unsigned w, unsigned h, unsigned pitch,
		       const struct rtri tris[12])
{
	memset(s, 0, sizeof *s);
	struct refstats st;
	memset(&st, 0, sizeof st);
	for (unsigned y = 0; y < h; y++)
		for (unsigned x = 0; x < w; x++) {
			struct pxref p;
			if (ref_pixel(tris, true, x, y, &p, &st)) {
				s->ref_err++;
				continue;
			}
			if (p.cls == PX_SKIP) {
				s->skipped++;
				continue;
			}
			s->judged++;
			s->cube += p.cls == PX_FACE;
			s->wrong += img[(uint64_t)y * (pitch / 4) + x] != expect(&p);
		}
}

/* the cell centers of the visible faces and a 5x5 grid; returns the number wrong (1 if nothing
 * could be judged), or SPOT_REF_ERR if the reference failed at a sample */
static unsigned spot_check(const volatile uint8_t *px, unsigned w, unsigned h, unsigned pitch, const struct rtri tris[12],
			   const float mvpf[16], unsigned *cube_samples, unsigned *fx, unsigned *fy, uint32_t *got)
{
	unsigned bad = 0, n = 0;
	struct refstats st;
	memset(&st, 0, sizeof st);
	*cube_samples = 0;
	for (unsigned s = 0; s < 25 + 6 * 16; s++) {
		double x, y;
		if (s < 25) {
			x = (w - 1) * (s % 5) / 4.0;
			y = (h - 1) * (s / 5) / 4.0;
		} else {
			unsigned f = (s - 25) / 16, c = (s - 25) % 16;
			if (!tris[2 * f].front)
				continue;
			double a = ((c % 4) + 0.5) / 2.0 - 1.0, b = 1.0 - ((c / 4) + 0.5) / 2.0, p[3], cl[4];
			for (unsigned i = 0; i < 3; i++)
				p[i] = CUBE_S * (k_face[f][0][i] + a * k_face[f][1][i] + b * k_face[f][2][i]);
			for (unsigned r = 0; r < 4; r++)
				cl[r] = mvpf[r] * p[0] + mvpf[4 + r] * p[1] + mvpf[8 + r] * p[2] + mvpf[12 + r];
			x = cl[0] / cl[3] * (w / 2.0) + w / 2.0;
			y = cl[1] / cl[3] * (h / 2.0) + h / 2.0;
		}
		if (x < 0 || y < 0 || x >= w || y >= h)
			continue;
		struct pxref r;
		if (ref_pixel(tris, true, (unsigned)x, (unsigned)y, &r, &st))
			return SPOT_REF_ERR;
		if (r.cls == PX_SKIP)
			continue;
		n++;
		*cube_samples += r.cls == PX_FACE;
		uint32_t v = *(const volatile uint32_t *)(px + (uint64_t)(unsigned)y * pitch + (unsigned)x * 4u);
		if (v != expect(&r) && !bad++) {
			*fx = (unsigned)x;
			*fy = (unsigned)y;
			*got = v;
		}
	}
	return n ? bad : 1;
}

/* --dry-run: no device, no screen. The CPU side of the test over every pose the rotation reaches
 * (yaw repeats every 480 frames, pitch every 720: 1440 frames), at the given mode size:
 *  - ref_tris() must succeed on every frame (a failure on screen would be a setup error, exit 1);
 *  - against a framebuffer holding only the clear color (what --control no-draw leaves) the spot
 *    check must see the missing cube on every frame: this is the control, and the condition the
 *    no-draw case needs to pass;
 *  - on every DRY_PAINT_EVERY-th frame the framebuffer is painted from the reference (not-judged
 *    pixels left clear): the full check and the spot check must then find nothing wrong, and the
 *    full check of the clear-only framebuffer must find every cube pixel wrong.
 * It says nothing about the GPU: it shows that the reference and the two checks agree with each
 * other at every pose, so a failure on screen is the draw's. */
#define DRY_FRAMES      CUBE_POSES
#define DRY_PAINT_EVERY 180u

static int dry_run(unsigned w, unsigned h, unsigned nframes)
{
	const unsigned pitch = w * 4;
	const size_t npx = (size_t)w * h;
	uint32_t *clr = malloc(npx * 4), *fb = malloc(npx * 4);
	if (!clr || !fb) {
		free(clr);
		free(fb);
		return 1;
	}
	for (size_t i = 0; i < npx; i++)
		clr[i] = CLEAR;
	struct vtx cube[NV];
	uint32_t idx[NI];
	build_cube(cube, idx);
	unsigned ref_fail = 0, ref_err = 0, unseen = 0, smin = ~0u, smax = 0, tmin = 12, tmax = 0, painted = 0, paint_bad = 0;
	uint64_t cube_min = ~0ull;
	for (unsigned k = 0; k < nframes; k++) {
		float mvpf[16];
		double mv[16];
		struct rtri tris[12];
		struct refstats st;
		cube_frame_matrix(k, w, h, mvpf, mv);
		if (ref_tris(w, h, mvpf, mv, cube, idx, &st, tris)) {
			if (!ref_fail++)
				printf("[ERROR] dry run: reference setup fails at frame %u\n", k);
			continue;
		}
		tmin = st.front_tris < tmin ? st.front_tris : tmin;
		tmax = st.front_tris > tmax ? st.front_tris : tmax;
		unsigned cs = 0, fx = 0, fy = 0;
		uint32_t got = 0;
		unsigned bad = spot_check((const volatile uint8_t *)clr, w, h, pitch, tris, mvpf, &cs, &fx, &fy, &got);
		if (bad == SPOT_REF_ERR) {
			ref_err++;
			continue;
		}
		if (!bad || !cs) {
			if (!unseen++)
				printf("[ERROR] dry run: frame %u, the spot check does not see a missing cube\n", k);
		}
		smin = cs < smin ? cs : smin;
		smax = cs > smax ? cs : smax;
		if (k % DRY_PAINT_EVERY)
			continue;
		memset(&st, 0, sizeof st);
		for (unsigned y = 0; y < h; y++)
			for (unsigned x = 0; x < w; x++) {
				struct pxref p;
				ref_err += ref_pixel(tris, true, x, y, &p, &st) != 0;
				fb[(size_t)y * w + x] = p.cls == PX_SKIP ? CLEAR : expect(&p);
			}
		struct full f, fc;
		full_check(&f, fb, w, h, pitch, tris);
		full_check(&fc, clr, w, h, pitch, tris);
		bad = spot_check((const volatile uint8_t *)fb, w, h, pitch, tris, mvpf, &cs, &fx, &fy, &got);
		bool ok = !f.wrong && f.cube && !f.ref_err && !bad && cs && fc.wrong == fc.cube;
		if (!ok && !paint_bad++)
			printf("[ERROR] dry run: frame %u painted from the reference: full check %" PRIu64 " wrong of %" PRIu64
			       " cube px, spot check %u wrong; clear-only: %" PRIu64 " wrong of %" PRIu64 "\n", k, f.wrong, f.cube,
			       bad, fc.wrong, fc.cube);
		painted++;
		cube_min = f.cube < cube_min ? f.cube : cube_min;
	}
	free(clr);
	free(fb);
	bool ok = !ref_fail && !ref_err && !unseen && !paint_bad && painted;
	printf("%s dry run %ux%u, %u frames: reference setup failed on %u, reference errors %u; clear-only framebuffer "
	       "(control): missing cube seen on %u of %u frames (%u..%u cube samples judged per frame, %u..%u front "
	       "triangles); %u frames painted from the reference: %u disagree with the full / spot checks (fewest judged "
	       "cube px %" PRIu64 ")\n", ok ? "[ok]" : "[ERROR]", w, h, nframes, ref_fail, ref_err, nframes - ref_fail - unseen,
	       nframes, smin, smax, tmin, tmax, painted, paint_bad, painted ? cube_min : 0);
	printf("[end] exit code %d\n", ok ? 0 : 3);
	return ok ? 0 : 3;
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

struct gfx {
	struct ariel_gfx_device g;
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_ps_inputs in;
	struct ariel_color_target rt[NBUF];
	struct ariel_depth_target dt;
	struct ariel_alloc ubuf, ibuf, vbt, vst, pst;
};

static int render(struct ariel_ring *ring, const struct gfx *gx, const struct ariel_scanout *fb, unsigned b,
		  const float mvpf[16], bool draw, unsigned w, unsigned h)
{
	memcpy(gx->ubuf.cpu, mvpf, 64);
	__atomic_thread_fence(__ATOMIC_SEQ_CST);        /* WC VRAM write before the submit */
	struct ariel_frame fr;
	if (ariel_ring_begin(ring, &fr, TIMEOUT_NS))
		return 2;
	const struct ariel_color_target *rt = &gx->rt[b];
	struct ariel_depth_control dc;
	ariel_depth_control_init(&dc, true, true, ARIEL_COMPARE_LESS);
	struct ariel_primitive_setup prim;
	ariel_primitive_setup_init(&prim, ARIEL_CULL_BACK, ARIEL_FRONT_CCW);
	const uint64_t vsa[2] = { gx->vbt.va, gx->vst.va }, psa = gx->pst.va;
	bool ok = ariel_cmd_fill(&fr.cb, fb->mem.va, rt->size_bytes, CLEAR, true);
	ok &= ariel_cmd_clear_depth_target(&fr.cb, &gx->dt, 1.0f);
	ok &= ariel_cmd_gfx_default_state(&fr.cb, &gx->g);
	ok &= ariel_cmd_set_color_target(&fr.cb, 0, rt);
	ok &= ariel_cmd_set_depth_target(&fr.cb, &gx->dt);
	ok &= ariel_cmd_set_depth_control(&fr.cb, &dc);
	ok &= ariel_cmd_set_primitive_setup(&fr.cb, &prim);
	ok &= ariel_cmd_set_vs(&fr.cb, &gx->vs);
	{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
		struct ariel_prim_state pst;
		ok &= ariel_prim_state_init(&pst, &gx->vs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(&fr.cb, &pst);
	}
	ok &= ariel_cmd_set_ps(&fr.cb, &gx->ps);
	ok &= ariel_cmd_set_ps_inputs(&fr.cb, &gx->in);
	ok &= ariel_cmd_set_viewport(&fr.cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(&fr.cb, 0, 0, w, h);
	ok &= ariel_cmd_set_vs_args(&fr.cb, &gx->vs, vsa, sizeof vsa);
	ok &= ariel_cmd_set_vertex_offset(&fr.cb, &gx->vs, 0);
	ok &= ariel_cmd_set_ps_args(&fr.cb, &gx->ps, &psa, sizeof psa);
	ok &= ariel_cmd_set_index_size(&fr.cb, ARIEL_INDEX_16);
	if (draw)
		ok &= ariel_cmd_draw_index(&fr.cb, NI, gx->ibuf.va);
	if (!ok) {
		fprintf(stderr, "[error] recording failed\n");
		return 1;
	}
	if (ariel_ring_submit(ring, &fr))
		return 1;
	if (ariel_ring_wait_frame(ring, &fr, TIMEOUT_NS)) {
		fprintf(stderr, "[ERROR] frame fence did not signal (GPU hang?)\n");
		return 2;
	}
	return 0;
}

int main(int argc, char **argv)
{
	double seconds = 20;
	bool no_draw = false, bad_args = false, dry = false;
	uint32_t htile = ARIEL_HTILE_NONE;      /* --htile (sdk/PROPOSAL-htile.md): the depth target's HTILE */
	unsigned dry_w = 2560, dry_h = 1080, dry_frames = DRY_FRAMES;
	const char *vs_path = "tests/graphics/cube_vs.asb", *ps_path = "tests/graphics/tri_tex_fs.asb";
	static const struct option lo[] = {
		{ "seconds", required_argument, 0, 's' }, { "control", required_argument, 0, 'c' },
		{ "vs", required_argument, 0, 'v' }, { "ps", required_argument, 0, 'f' },
		{ "dry-run", no_argument, 0, 'd' }, { "size", required_argument, 0, 'z' },
		{ "frames", required_argument, 0, 'n' }, { "htile", required_argument, 0, 'H' }, { 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 's': seconds = atof(optarg); break;
		case 'c': no_draw = !strcmp(optarg, "no-draw"); bad_args |= !no_draw; break;
		case 'v': vs_path = optarg; break;
		case 'f': ps_path = optarg; break;
		case 'd': dry = true; break;
		case 'z': bad_args |= sscanf(optarg, "%ux%u", &dry_w, &dry_h) != 2; break;
		case 'n': dry_frames = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'H':
			htile = !strcmp(optarg, "texture") ? ARIEL_HTILE_TEXTURE :
				!strcmp(optarg, "depth-only") ? ARIEL_HTILE_DEPTH_ONLY : 99u;
			bad_args |= htile == 99u;
			break;
		default: bad_args = true; break;
		}
	}
	if (bad_args || seconds <= 0 || seconds > 600 || dry_w < 64 || dry_h < 64 || dry_w > 8192 || dry_h > 8192 ||
	    !dry_frames) {
		printf("usage: %s [--seconds (0, 600]] [--control no-draw] [--vs FILE] [--ps FILE] [--htile texture|depth-only]\n"
		       "       %s --dry-run [--size WxH (64..8192)] [--frames N]\n", argv[0], argv[0]);
		return 1;
	}
	if (dry)
		return dry_run(dry_w, dry_h, dry_frames);
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	int rc = 1;
	struct ariel_device d;
	struct ariel_display ds = { 0 };
	struct ariel_heap vram = { 0 }, tables = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	amdgpu_bo_list_handle list = NULL;
	static struct gfx gx;
	uint32_t *img = NULL;
	char err[256] = "";

	if (ariel_device_open(&d, NULL, false))         /* primary node: KMS needs DRM master */
		return 1;
	ariel_device_print(&d);
	if (ariel_display_open(&ds, &d))
		goto out;
	unsigned w = ds.width, h = ds.height;
	if (ariel_gfx_device_init(&gx.g, &d)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	uint64_t zsize;
	uint32_t zalign;
	if (ariel_depth_target_layout(ARIEL_DEPTH_D32_FLOAT, w, h, &zsize, &zalign) ||
	    ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, zsize + (8 << 20), true) ||
	    ariel_heap_create_va32(&d, &tables, "tables-va32", ARIEL_HEAP_VRAM, 1u << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 2 << 20, true))
		goto out;
	static uint32_t vs_blob[4096], ps_blob[4096];
	size_t vs_size = read_file(vs_path, vs_blob, sizeof vs_blob), ps_size = read_file(ps_path, ps_blob, sizeof ps_blob);
	if (!vs_size || !ps_size)
		goto out;
	if (ariel_vs_load_blob(&gx.vs, &d, &vram, vs_blob, vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(&gx.ps, &d, &vram, ps_blob, ps_size, err, sizeof err)) {
		fprintf(stderr, "[error] shader blob refused: %s\n", err);
		goto out;
	}
	const struct ariel_resources *vr = &gx.vs.abi.res, *pr = &gx.ps.abi.res;
	if (gx.vs.vi.num_bindings != 1 || gx.vs.vi.stride[0] != sizeof(struct vtx) || gx.vs.abi.arg_bytes != 16 ||
	    vr->num != 1 || pr->num != 2 || gx.ps.abi.arg_bytes != 8) {
		fprintf(stderr, "[error] blobs: expected cube_vs and tri_tex_fs\n");
		goto out;
	}
	ariel_ps_inputs_init(&gx.in, &gx.vs, &gx.ps);
	struct ariel_alloc zm, vbuf, texm, hm = { 0 };
	uint64_t hsize = 0;
	uint32_t halign = 0;
	/* the HTILE: its own allocation (the PS5 shape), fast-cleared to 1.0 every frame */
	if (htile && (ariel_depth_target_htile_layout(w, h, &hsize, &halign, NULL) ||
		      !ariel_heap_alloc(&vram, hsize, halign, &hm))) {
		fprintf(stderr, "[error] HTILE allocation\n");
		goto out;
	}
	struct ariel_image_desc tex_d;
	struct ariel_image_info ti = { .va = 1u << 16, .width = TEX_W, .height = TEX_H, .format = ARIEL_TEX_R8G8B8A8_UNORM };
	if (ariel_desc_image(&tex_d, &ti, err, sizeof err) || !ariel_heap_alloc(&vram, zsize, zalign, &zm) ||
	    !ariel_heap_alloc(&vram, NV * sizeof(struct vtx), 256, &vbuf) || !ariel_heap_alloc(&vram, NI * 2, 256, &gx.ibuf) ||
	    !ariel_heap_alloc(&vram, 256, 256, &gx.ubuf) || !ariel_heap_alloc(&vram, tex_d.size_bytes, 1u << 16, &texm) ||
	    !ariel_heap_alloc(&tables, 16, 256, &gx.vbt) || !ariel_heap_alloc(&tables, vr->table_bytes, 256, &gx.vst) ||
	    !ariel_heap_alloc(&tables, pr->table_bytes, 256, &gx.pst))
		goto out;
	struct ariel_depth_target_desc zd = { .va = zm.va, .width = w, .height = h, .format = ARIEL_DEPTH_D32_FLOAT,
					      .htile = htile, .htile_va = hm.va, .clear_depth = 1.0f };
	if (htile)
		printf("[cfg] HTILE %s, %llu B at 0x%llx, fast clear 1.0 every frame\n",
		       htile == ARIEL_HTILE_TEXTURE ? "TEXTURE" : "DEPTH_ONLY", (unsigned long long)hsize,
		       (unsigned long long)hm.va);
	ti.va = texm.va;
	if (ariel_depth_target_init(&gx.dt, &zd, err, sizeof err) || ariel_desc_image(&tex_d, &ti, err, sizeof err)) {
		fprintf(stderr, "[error] depth target / texture: %s\n", err);
		goto out;
	}
	struct vtx cube[NV];
	uint32_t idx[NI];
	build_cube(cube, idx);
	memcpy(vbuf.cpu, cube, sizeof cube);
	uint16_t *ip = gx.ibuf.cpu;
	for (unsigned i = 0; i < NI; i++)
		ip[i] = (uint16_t)idx[i];
	volatile uint32_t *tp = texm.cpu;
	for (unsigned y = 0; y < TEX_H; y++)
		for (unsigned x = 0; x < tex_d.pitch_bytes / 4; x++)
			tp[y * (tex_d.pitch_bytes / 4) + x] = x < TEX_W ? k_col[x / 4][((x % 4) + y) & 1] : 0;
	struct ariel_buffer_desc vbd, ubd;
	struct ariel_sampler_desc smp;
	struct ariel_sampler_info si = { .mag = ARIEL_FILTER_NEAREST, .min = ARIEL_FILTER_NEAREST, .mip = ARIEL_FILTER_NEAREST,
					 .u = ARIEL_ADDRESS_CLAMP_EDGE, .v = ARIEL_ADDRESS_CLAMP_EDGE,
					 .w = ARIEL_ADDRESS_CLAMP_EDGE };
	if (ariel_desc_vertex_buffer(&vbd, vbuf.va, sizeof(struct vtx), NV) || ariel_desc_buffer(&ubd, gx.ubuf.va, 64) ||
	    ariel_desc_sampler(&smp, &si, err, sizeof err) || ariel_vertex_table_put(gx.vbt.cpu, &gx.vs, 0, &vbd) ||
	    ariel_table_put_buffer(gx.vst.cpu, vr, 2, 0, &ubd) || ariel_table_put_image(gx.pst.cpu, pr, 0, 0, &tex_d) ||
	    ariel_table_put_sampler(gx.pst.cpu, pr, 1, 0, &smp)) {
		fprintf(stderr, "[error] descriptors / tables: %s\n", err[0] ? err : "a table write refused");
		goto out;
	}
	if (ariel_display_buffers(&ds, NBUF, NULL) || ariel_display_bo_list(&ds, NULL, 0, &list))
		goto out;
	for (unsigned b = 0; b < NBUF; b++) {
		struct ariel_color_target_desc rd = { .va = ds.fb[b].mem.va, .width = w, .height = h,
						      .format = ARIEL_COLOR_B8G8R8A8_UNORM };
		if (ariel_color_target_init(&gx.rt[b], &rd, err, sizeof err) || gx.rt[b].pitch_bytes != ds.fb[b].pitch ||
		    gx.rt[b].size_bytes > ds.fb[b].mem.size) {
			fprintf(stderr, "[error] scanout buffer %u as a color target: %s\n", b, err[0] ? err : "pitch / size");
			goto out;
		}
	}
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, SLOT_BYTES, list))
		goto out;
	img = malloc(gx.rt[0].size_bytes);
	if (!img)
		goto out;
	printf("[cfg] %ux%u @ %.3f Hz, %u scanout buffers B8G8R8A8, pitch %u B; D32 depth at 0x%" PRIx64 "; the cube turning "
	       "0.75 degree per frame, %.0f s%s\n", w, h, ds.refresh_hz, NBUF, gx.rt[0].pitch_bytes, zd.va, seconds,
	       no_draw ? "  CONTROL: no draw" : "");

	struct frame_dump fdump;        /* ARIEL_FRAME_DUMP: frames written for a picture of the run (frame_dump.h) */
	if (frame_dump_setup(&fdump, "cube"))
		goto out;

	/* ---- frame 0: draw, check every pixel, show with a modeset ---- */
	float mvpf[16];
	double mv[16];
	struct rtri tris[12];
	struct refstats st;
	cube_frame_matrix(0, w, h, mvpf, mv);
	if (ref_tris(w, h, mvpf, mv, cube, idx, &st, tris)) {
		fprintf(stderr, "[error] reference setup\n");
		goto out;
	}
	int r = render(&ring, &gx, &ds.fb[0], 0, mvpf, !no_draw, w, h);
	if (r) {
		rc = r;
		goto out;
	}
	memcpy(img, ds.fb[0].mem.cpu, gx.rt[0].size_bytes);
	struct full f0, f1;
	full_check(&f0, img, w, h, gx.rt[0].pitch_bytes, tris);
	if (f0.ref_err) {
		fprintf(stderr, "[error] reference: %" PRIu64 " pixels of frame 0 with a uv outside their face's region\n",
			f0.ref_err);
		goto out;
	}
	printf("[cube] frame 0, every pixel: %" PRIu64 " judged (%" PRIu64 " on the cube), %" PRIu64 " wrong, %" PRIu64
	       " not judged\n", f0.judged, f0.cube, f0.wrong, f0.skipped);
	if (ariel_display_modeset(&ds, 0))
		goto out;
	if (!ariel_display_check_scanout(&ds, "after modeset")) {
		rc = 4;
		goto out;
	}
	fflush(stdout);

	/* ---- the rotation ---- */
	unsigned frames = 1, bad_frames = 0, scan_fail = 0, last_b = 0, cube_samples = 0;
	uint64_t t_start = ariel_now_ns(), next_check = t_start + 10000000000ull;
	uint64_t t_end = t_start + (uint64_t)(seconds * 1e9), flips0 = ds.flips_completed, samples_total = 0;
	while (!g_stop && ariel_now_ns() < t_end) {
		int b = ariel_display_acquire(&ds, FLIP_TIMEOUT_MS);
		if (b < 0) {
			rc = 9;
			goto out;
		}
		cube_frame_matrix(frames, w, h, mvpf, mv);
		if (ref_tris(w, h, mvpf, mv, cube, idx, &st, tris)) {
			fprintf(stderr, "[error] reference setup, frame %u\n", frames);
			goto out;
		}
		r = render(&ring, &gx, &ds.fb[b], (unsigned)b, mvpf, !no_draw, w, h);
		if (r) {
			rc = r;
			goto out;
		}
		unsigned fx = 0, fy = 0;
		uint32_t got = 0;
		unsigned sbad = spot_check(ds.fb[b].mem.cpu, w, h, gx.rt[b].pitch_bytes, tris, mvpf, &cube_samples, &fx, &fy,
					   &got);
		if (sbad == SPOT_REF_ERR) {
			fprintf(stderr, "[error] reference: a spot sample of frame %u with a uv outside its face's region\n",
				frames);
			goto out;
		}
		if (sbad && !bad_frames++)
			printf("%s frame %u: first wrong sample at (%u, %u) = 0x%08x\n", no_draw ? "[info]" : "[ERROR]", frames,
			       fx, fy, got);
		samples_total += cube_samples;
		const uint64_t ms = (ariel_now_ns() - t_start) / 1000000u;
		if (frame_dump_due(&fdump, ms))         /* the frame just checked, before its flip */
			frame_dump_write(&fdump, ds.fb[b].mem.cpu, w, h, gx.rt[b].pitch_bytes, ms);
		if (ariel_display_flip(&ds, (unsigned)b, frames, FLIP_TIMEOUT_MS)) {
			rc = 9;
			goto out;
		}
		last_b = (unsigned)b;
		frames++;
		if (ariel_now_ns() >= next_check) {
			next_check += 10000000000ull;
			scan_fail += !ariel_display_check_scanout(&ds, "periodic");
		}
	}
	while (ds.queued >= 0)
		if (ariel_display_dispatch(&ds, FLIP_TIMEOUT_MS)) {
			rc = 9;
			goto out;
		}
	scan_fail += !ariel_display_check_scanout(&ds, "end");
	double wall = (ariel_now_ns() - t_start) / 1e9;

	/* ---- the last frame, on screen now: every pixel (tris = the last frame's) ---- */
	memcpy(img, ds.fb[last_b].mem.cpu, gx.rt[last_b].size_bytes);
	full_check(&f1, img, w, h, gx.rt[last_b].pitch_bytes, tris);
	if (f1.ref_err) {
		fprintf(stderr, "[error] reference: %" PRIu64 " pixels of the last frame with a uv outside their face's "
			"region\n", f1.ref_err);
		goto out;
	}
	printf("[cube] last frame (%u, buffer %u), every pixel: %" PRIu64 " judged (%" PRIu64 " on the cube), %" PRIu64
	       " wrong\n", frames - 1, last_b, f1.judged, f1.cube, f1.wrong);
	uint64_t flips = ds.flips_completed - flips0;
	printf("[flip] %u frames drawn, %" PRIu64 " flips delivered in %.2f s (%.1f per second; the mode allows %.1f); "
	       "spot check wrong on %u of %u frames (%" PRIu64 " cube samples judged); scanout check failures: %u\n", frames,
	       flips, wall, wall > 0 ? flips / wall : 0.0, ds.refresh_hz, bad_frames, frames - 1, samples_total, scan_fail);

	bool full_ok = !f0.wrong && !f1.wrong && f0.cube && f1.cube;
	if (no_draw) {
		bool seen = bad_frames == frames - 1 && f0.wrong == f0.cube && f1.wrong == f1.cube && f0.cube;
		printf("%s control (no draw): missing cube seen on %u of %u frames and in both full checks: %s\n",
		       seen ? "[ok]" : "[ERROR]", bad_frames, frames - 1, seen ? "yes" : "NO");
		rc = seen ? 0 : 3;
	} else if (!full_ok || bad_frames) {
		fprintf(stderr, "[ERROR] pixels wrong (full checks %s, %u frames with a wrong spot sample)\n",
			full_ok ? "ok" : "FAILED", bad_frames);
		rc = 3;
	} else {
		printf("[ok] the cube was on screen: frame 0 and the last frame correct in every judged pixel, the spot check "
		       "correct on all %u frames before their flip\n", frames - 1);
		rc = 0;
	}
	if (scan_fail && !rc)
		rc = 4;

out:
	if (ds.dev)
		ariel_display_close(&ds);
	if (list)
		amdgpu_bo_list_destroy(list);
	free(img);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&tables);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
