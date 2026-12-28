// SPDX-License-Identifier: MIT
/*
 * Project Ariel - does the board take a pixel wave with no live lane that ends with an export that has done and
 * enables no component, `exp mrtN off, off, off, off done (compr) vm`? A title ends 1059 of its 1773 pixel
 * programs so; measured before: `exp null ... done` is fine, no export at all freezes the board
 * (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md). Render node, no screen, no sudo (gfx-ok), no compute.
 *
 *   nolane_test --form null|mrt0|mrt0-rgb|mrt1|mrt1-w32|mrt4|mask1|mask2|depth1|depth2
 *               --draw live|dead|split|quads|many [--control alive] [--vs tri_uv_vs.asb] [--ps FILE]
 *
 * --ps: the form's own blob, nothing else: the plan names it so that it is shipped to the board.
 *
 * The forms (which target, which registers, how many of the title's programs), the draws and the checker:
 * nolane/nolane.h; the shaders: nolane/nolane_fs.s. ONE submission a run: the fills, one draw (many: 65) into the
 * form's color targets and a D32 depth target (LESS, writes on, no HTILE), then the frame's fence. If the fence does
 * not come back the program says so and ends: nothing more is submitted.
 *
 * Judged, exactly: every pixel of the five targets (the form's: the color where a lane lived, the fill elsewhere;
 * the others: the fill), the guard after each, and the depth surface by value (as many dwords hold the draw's
 * depth as pixels lived, the rest the clear).
 *
 * --control alive (with --draw dead): the same shader and state with no lane killed, judged as "dead": exit 0
 * only if the checker finds all 215040 pixels of each target and of the depth wrong. "Nothing written" is then a
 * measurement and not a draw that never ran.
 *
 * Not seen by this test: that a wave took the no-lane path. A wave that ran the other path with exec = 0 would
 * write nothing either. That rests on the code: s_andn2 leaves SCC 0 when no lane is left, and nl_code_bad()
 * demands the one s_cbranch_scc0.
 *
 * Exit codes: 0 ok (or control seen), 1 setup or a refused shader (nothing ran on the GPU), 2 the fence did not
 * signal (hang), 3 wrong pixels, depth, or a control not seen.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"
#include "nolane/nolane.h"

#define TIMEOUT_NS      3000000000ull
#define SLOT_BYTES      (256u << 10)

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

static double now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

int main(int argc, char **argv)
{
	const char *vs_path = "tests/graphics/tri_uv_vs.asb", *ps_path = NULL;
	const struct nl_form *f = NULL;
	int draw = -1;
	bool bad = false, alive = false;
	static const struct option lo[] = {
		{ "form", required_argument, 0, 'f' },
		{ "draw", required_argument, 0, 'd' },
		{ "control", required_argument, 0, 'C' },
		{ "vs", required_argument, 0, 'v' },
		{ "ps", required_argument, 0, 'p' },
		{ 0, 0, 0, 0 },
	};
	int o;
	while ((o = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (o) {
		case 'f':
			f = NULL;
			for (unsigned i = 0; i < NL_FORMS; i++)
				if (!strcmp(optarg, k_nl_form[i].name))
					f = &k_nl_form[i];
			break;
		case 'd':
			draw = -1;
			for (int i = 0; i < NL_DRAWS; i++)
				if (!strcmp(optarg, k_nl_draw[i]))
					draw = i;
			break;
		case 'C': alive = !strcmp(optarg, "alive"); bad |= !alive; break;
		case 'v': vs_path = optarg; break;
		case 'p': ps_path = optarg; break;
		default: bad = true; break;
		}
	}
	if (bad || !f || draw < 0 || optind != argc || (alive && draw != NL_DEAD)) {
		printf("usage: %s --form", argv[0]);
		for (unsigned i = 0; i < NL_FORMS; i++)
			printf("%s%s", i ? "|" : " ", k_nl_form[i].name);
		printf(" --draw live|dead|split|quads|many [--control alive (with --draw dead)] [--vs FILE] [--ps FILE]\n");
		return 1;
	}
	if (!ps_path)
		ps_path = f->blob;

	/* the shader's shape before anything else: a path without an export would freeze the board */
	static uint32_t vs_blob[4096], ps_blob[4096];
	char err[256] = "";
	struct ariel_shader_blob b;
	const size_t vs_size = read_file(vs_path, vs_blob, sizeof vs_blob), ps_size = read_file(ps_path, ps_blob, sizeof ps_blob);
	if (!vs_size || !ps_size || ariel_shader_blob_parse(ps_blob, ps_size, &b, err, sizeof err)) {
		fprintf(stderr, "[error] shader files: %s\n", err);
		return 1;
	}
	const char *why = nl_code_bad(b.gfx.code, b.gfx.code_bytes / 4, f);
	if (why) {
		fprintf(stderr, "[error] %s REFUSED, nothing was submitted: %s\n", ps_path, why);
		return 1;
	}
	printf("[nolane] form %s (%u of the title's programs), draw %s%s: no-lane export 0x%08x 0x00000000, COL_FORMAT 0x%x, "
	       "Z_FORMAT 0x%x, CB_SHADER_MASK 0x%x, DB_SHADER_CONTROL 0x%x, wave%u\n", f->name, f->programs, k_nl_draw[draw],
	       alive ? ", CONTROL: no lane killed" : "", f->end_exp, f->col_format, f->z_format, f->shader_mask,
	       f->db_shader_control, f->in_control & NL_PS_W32_EN ? 32u : 64u);
	printf("[nolane] shader shape ok: two paths, each ends right after an export with done\n");

	int rc = 1;
	struct ariel_device dev;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	if (ariel_device_open(&dev, NULL, true))
		return 1;
	ariel_device_print(&dev);
	struct ariel_gfx_device g;
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_depth_target dt;
	struct ariel_alloc area, depth;
	struct ariel_frame fr;
	struct nl_result r;
	uint32_t *img = NULL;
	uint64_t zsize;
	uint32_t zalign;
	if (ariel_gfx_device_init(&g, &dev) || ariel_depth_target_layout(ARIEL_DEPTH_D32_FLOAT, NL_W, NL_H, &zsize, &zalign) ||
	    ariel_heap_create(&dev, &vram, "vram", ARIEL_HEAP_VRAM, 16u << 20, true) ||
	    ariel_heap_create(&dev, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2u << 20, true) ||
	    ariel_heap_create(&dev, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 2u << 20, true)) {
		fprintf(stderr, "[error] device or heaps\n");
		goto out;
	}
	if (ariel_vs_load_blob(&vs, &dev, &vram, vs_blob, vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(&ps, &dev, &vram, ps_blob, ps_size, err, sizeof err) || vs.abi.arg_bytes != sizeof k_nl_tri ||
	    ps.abi.arg_bytes != sizeof(struct nl_args)) {
		fprintf(stderr, "[error] shaders: %s\n", err[0] ? err : "not tri_uv_vs / nolane_fs");
		goto out;
	}
	nl_ps(&ps, f);
	if (!ariel_heap_alloc(&vram, NL_AREA_BYTES, 1u << 16, &area) || !ariel_heap_alloc(&vram, zsize, zalign, &depth) ||
	    !(img = malloc(NL_AREA_BYTES + zsize))) {
		fprintf(stderr, "[error] memory\n");
		goto out;
	}
	const struct ariel_depth_target_desc zd = { .va = depth.va, .width = NL_W, .height = NL_H,
						    .format = ARIEL_DEPTH_D32_FLOAT, .htile = ARIEL_HTILE_NONE };
	if (ariel_depth_target_init(&dt, &zd, err, sizeof err) || ariel_ring_init(&ring, &dev, &upload, &readback, 1, SLOT_BYTES, NULL)) {
		fprintf(stderr, "[error] depth target or ring: %s\n", err);
		goto out;
	}
	const struct nl_scene s = { .g = &g, .vs = &vs, .ps = &ps, .dt = &dt, .area_va = area.va };
	if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
		rc = 2;
		goto out;
	}
	if (!nl_record(&fr.cb, &s, f, alive ? NL_LIVE : (enum nl_draw)draw)) {
		fprintf(stderr, "[error] recording failed\n");
		goto out;
	}
	printf("[nolane] submitting %u dwords: form %s, draw %s\n", fr.cb.cdw, f->name, k_nl_draw[draw]);
	fflush(stdout);         /* a hang must leave the name of its submission */
	const double t0 = now_ms();
	if (ariel_ring_submit(&ring, &fr))
		goto out;
	if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
		fprintf(stderr, "[ERROR] form %s, draw %s: THE FENCE DID NOT COME BACK in %.0f s (GPU hang). Nothing more is "
			"submitted; do not run another case.\n", f->name, k_nl_draw[draw], TIMEOUT_NS / 1e9);
		rc = 2;
		goto out;
	}
	printf("[nolane] fence signalled after %.1f ms\n", now_ms() - t0);

	memcpy(img, area.cpu, NL_AREA_BYTES);
	memcpy((uint8_t *)img + NL_AREA_BYTES, depth.cpu, zsize);
	const bool ok = nl_check(img, img + NL_AREA_BYTES / 4, zsize / 4, f, (enum nl_draw)draw, &r);
	printf("[nolane] color, %u of 5 targets drawn: %" PRIu64 " missing, %" PRIu64 " stray, %" PRIu64 " guard dwords changed\n",
	       f->mrts, r.missing, r.stray, r.guard);
	printf("[nolane] depth: %" PRIu64 " pixels written, asked for %" PRIu64 "; %" PRIu64 " clear, %" PRIu64 " other\n", r.z_drawn,
	       r.z_want, r.z_clear, r.z_other);
	if (r.t >= 0)
		printf("[nolane] first difference: target %d (%d, %d) holds 0x%08x, asked for 0x%08x\n", r.t, r.x, r.y, r.got, r.want);
	if (alive) {
		const uint64_t n = (uint64_t)NL_RW * NL_RH;
		const bool seen = !ok && !r.missing && r.stray == n * f->mrts && !r.guard && r.z_drawn == n && !r.z_other;
		rc = seen ? 0 : 3;
		printf("%s control: the checker, asked for \"nothing written\", %s\n", seen ? "[ok]" : "[ERROR]",
		       seen ? "found every pixel of the draw" : "did not answer as it must");
	} else {
		rc = ok ? 0 : 3;
		printf("%s form %s, draw %s: %s\n", ok ? "[ok]" : "[ERROR]", f->name, k_nl_draw[draw],
		       ok ? "the fence came back, colors and depth exact" : "see above");
	}

out:
	free(img);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&dev);
	printf("[end] exit code %d\n", rc);
	return rc;
}
