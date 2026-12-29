// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the occlusion count packets on the board: PIXEL_PIPE_STAT_CONTROL (0x38), which the
 * system writes at the end of every title's graphics preamble, and PIXEL_PIPE_STAT_DUMP (0x39), which
 * titles write. Render node, no screen, no sudo (gfx-ok), no compute.
 *
 *   pixel_pipe_stat_test --case zpass-first|no-control|control|dump|edge|edge-title|zpass|dump-twice|
 *                               two-submissions
 *                        [--control half|depth-fail|no-dump] [--vs tri_z_vs.asb] [--ps tri_fs.asb]
 *
 * The words, their sources, the recorded cases and the checker: pixel_pipe_stat.h. The draw covers
 * exactly 480 x 448 = 215040 pixels at 1 sample (a covering triangle cut by the scissor).
 *   no-control   the dumps of "dump" with no control word in the submission. Recorded, not judged (only the
 *                fence and the pixels are): the 64 dwords are printed. With the set-up unknown a dump may
 *                also write past the 256 bytes: 16 results of at most 256 bits (sid.h) are 512, inside the
 *                test's own 4096-byte area
 *   control      the control word alone; the fence must signal
 *   dump         control word, 256 bytes cleared, DUMP at the base, the draw, DUMP at base + 8:
 *                bit 63 in all 32 words and the sum over 16 backends of end - begin = 215040
 *   edge         "dump" with an unaligned rectangle, 474 x 436 = 206664: the count exact
 *   edge-title   "edge" with the titles' DB_COUNT_CONTROL (0x11000102): every word written, no end below its
 *                begin, the sum not 0 (pixel_pipe_stat.h [V-QRY]); how it compares with 206664 is recorded
 *   dump-twice   "dump" with a second control word between the dumps
 *   zpass-first  ZPASS_DONE (RADV's event on GFX10) around the same draw; this process writes no control word
 *   zpass        the same, then a second submission with a control word before it: both 215040, the same
 *                words written. The count per backend is compared and printed, not judged.
 *   two-submissions  as in a title, a submission boundary and a whole preamble between the dumps: the first
 *                submission is "dump" without its last dump (the 16 begins written, no end); the second is the
 *                system's preamble (CLEAR_STATE included), the control word and the dump at base + 8: 215040
 * The second submission of a case is sent only if everything judged in the first was right.
 * The control word's state outlives a submission and a process (measured 2026-12-24), and nothing reads
 * it back. So "before any control word" holds only for a zpass-first run after a power cycle and before
 * any title or other case of this plan (no-control: any but zpass-first, which writes none); the uptime is printed, the rest is the operator's.
 * In every case that draws, each pixel of the color target is checked too: the rectangle drawn (none of
 * it for depth-fail) and nothing else, which counts the same samples without the DB's counters.
 *
 * Controls (with --case dump; exit 0 only if the checker, still asked for the full draw, refuses):
 *   half         half the rectangle: "wrong count", the sum exactly 107520
 *   depth-fail   every sample fails the depth test: "wrong count", the sum exactly 0
 *   no-dump      the dumps left out: "not ready", 0 of 32 words (the buffer as cleared)
 *
 * Pixel shader: tri_fs, one path, `exp mrt0 ... done`, then s_endpgm.
 *
 * Exit codes: 0 ok (or control seen), 1 setup, 2 fence timeout (hang), 3 wrong count, a missing word,
 * wrong pixels or a control not seen, 4 right only after a further submission (the fence did not cover the
 * dumps), 5 a guard changed.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "ariel/shader.h"
#include "pixel_pipe_stat.h"

#define TIMEOUT_NS      3000000000ull
#define SLOT_BYTES      (256u << 10)
#define COLOR_FILL      0x3C5A0000u
#define COLOR_DRAWN     0xFF0000FFu     /* (1, 0, 0, 1) as R8G8B8A8_UNORM */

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

static void print_result(const char *what, const struct pps_result *r, enum pps_verdict v, uint64_t want)
{
	printf("[pps] %s: %u of %u words ready (mask 0x%08x), guards %u changed: %s\n", what, r->nready, PPS_WORDS, r->ready,
	       r->guard_bad, k_pps_verdict[v]);
	if (r->nready != PPS_WORDS)
		return;         /* no sum and no differences to show */
	printf("[pps] %s: sum %" PRIu64 ", asked for %" PRIu64 "\n", what, r->sum, want);
	printf("[pps] %s: per backend", what);
	for (unsigned b = 0; b < PPS_RBS; b++)
		printf(" %" PRId64, (int64_t)r->delta[b]);
	printf("%s\n", r->backwards ? "  (an end below its begin)" : "");
}

/* wrong pixels: the scissored rectangle must hold the draw's color (the fill for depth-fail), the rest
 * the fill */
static uint64_t wrong_pixels(const uint32_t *px, unsigned row_dw, enum pps_draw d)
{
	const struct pps_rect r = pps_rect(d);
	uint64_t bad = 0;
	for (unsigned y = 0; y < PPS_H; y++)
		for (unsigned x = 0; x < row_dw; x++) {
			const bool in = x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
			bad += px[(uint64_t)y * row_dw + x] != (in && d != PPS_DRAW_FAIL ? COLOR_DRAWN : COLOR_FILL);
		}
	return bad;
}

/* one submission and its fence: 0, 1 or 2 */
static int submit(struct ariel_ring *ring, const struct pps_scene *s, const char *what, int c, enum pps_draw d)
{
	struct ariel_frame fr;
	if (ariel_ring_begin(ring, &fr, TIMEOUT_NS))
		return 2;
	if (c >= 0 && !pps_record(&fr.cb, s, (enum pps_case)c, d)) {
		fprintf(stderr, "[error] %s: recording failed\n", what);
		return 1;
	}
	printf("[pps] %s: submitting %u dwords\n", what, fr.cb.cdw);
	fflush(stdout);         /* a hang must leave the name of its submission */
	if (ariel_ring_submit(ring, &fr))
		return 1;
	if (ariel_ring_wait_frame(ring, &fr, TIMEOUT_NS)) {
		fprintf(stderr, "[ERROR] %s: the fence did not signal (GPU hang?)\n", what);
		return 2;
	}
	printf("[pps] %s: fence signalled\n", what);
	return 0;
}

int main(int argc, char **argv)
{
	const char *vs_path = "tests/graphics/tri_z_vs.asb", *ps_path = "tests/graphics/tri_fs.asb", *name = NULL;
	enum pps_draw draw = PPS_DRAW_FULL;
	int cases[2] = { -1, -1 };
	bool bad = false, edge = false;
	static const struct option lo[] = {
		{ "case", required_argument, 0, 'c' },
		{ "control", required_argument, 0, 'C' },
		{ "vs", required_argument, 0, 'v' },
		{ "ps", required_argument, 0, 'f' },
		{ 0, 0, 0, 0 },
	};
	int o;
	while ((o = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (o) {
		case 'c':
			name = optarg;
			cases[1] = -1;
			edge = !strncmp(optarg, "edge", 4);
			if (!strcmp(optarg, "control"))
				cases[0] = PPS_CONTROL;
			else if (!strcmp(optarg, "dump") || !strcmp(optarg, "edge"))
				cases[0] = PPS_DUMP;
			else if (!strcmp(optarg, "edge-title"))
				cases[0] = PPS_DUMP_TITLE_COUNT;
			else if (!strcmp(optarg, "no-control"))
				cases[0] = PPS_DUMP_NO_CONTROL;
			else if (!strcmp(optarg, "two-submissions"))
				cases[0] = PPS_BEGIN, cases[1] = PPS_END;
			else if (!strcmp(optarg, "dump-twice"))
				cases[0] = PPS_DUMP_TWICE;
			else if (!strcmp(optarg, "zpass-first"))
				cases[0] = PPS_ZPASS;
			else if (!strcmp(optarg, "zpass"))
				cases[0] = PPS_ZPASS, cases[1] = PPS_CONTROL_ZPASS;
			else
				bad = true;
			break;
		case 'C':
			if (!strcmp(optarg, "half"))
				draw = PPS_DRAW_HALF;
			else if (!strcmp(optarg, "depth-fail"))
				draw = PPS_DRAW_FAIL;
			else if (!strcmp(optarg, "no-dump"))
				draw = PPS_DRAW_NO_DUMP;
			else
				bad = true;
			break;
		case 'v': vs_path = optarg; break;
		case 'f': ps_path = optarg; break;
		default: bad = true; break;
		}
	}
	const bool ctl = draw != PPS_DRAW_FULL;
	if (bad || !name || optind != argc || (ctl && (edge || cases[0] != PPS_DUMP))) {
		printf("usage: %s --case zpass-first|no-control|control|dump|edge|edge-title|zpass|dump-twice|two-submissions "
		       "[--control half|depth-fail|no-dump (with --case dump)] [--vs FILE] [--ps FILE]\n", argv[0]);
		return 1;
	}
	if (edge)
		draw = PPS_DRAW_EDGE;

	int rc = 1;
	struct ariel_device dev;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	if (ariel_device_open(&dev, NULL, true))
		return 1;
	ariel_device_print(&dev);
	struct ariel_gfx_device g;
	char err[256] = "";
	static uint32_t vs_blob[4096], ps_blob[4096];
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_color_target rt;
	struct ariel_depth_target dt;
	struct ariel_alloc color, depth, area;
	uint64_t zsize;
	uint32_t zalign;
	const uint32_t rb_mask = dev.info.enabled_rb_pipes_mask;
	printf("[pps] enabled render backends: mask 0x%x\n", rb_mask);
	if (rb_mask != (1u << PPS_RBS) - 1u) {
		fprintf(stderr, "[error] the test and the titles' 16 results need 16 enabled backends (mask 0xffff)\n");
		goto out;
	}
	if (ariel_gfx_device_init(&g, &dev) ||
	    ariel_depth_target_layout(ARIEL_DEPTH_D32_FLOAT, PPS_W, PPS_H, &zsize, &zalign) ||
	    ariel_heap_create(&dev, &vram, "vram", ARIEL_HEAP_VRAM, 16u << 20, true) ||
	    ariel_heap_create(&dev, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2u << 20, true) ||
	    ariel_heap_create(&dev, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 2u << 20, true)) {
		fprintf(stderr, "[error] device or heaps\n");
		goto out;
	}
	size_t vs_size = read_file(vs_path, vs_blob, sizeof vs_blob), ps_size = read_file(ps_path, ps_blob, sizeof ps_blob);
	if (!vs_size || !ps_size || ariel_vs_load_blob(&vs, &dev, &vram, vs_blob, vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(&ps, &dev, &vram, ps_blob, ps_size, err, sizeof err) || vs.abi.arg_bytes != 28 ||
	    ps.abi.arg_bytes != 16) {
		fprintf(stderr, "[error] shaders: %s\n", err[0] ? err : "not tri_z_vs / tri_fs");
		goto out;
	}
	if (!ariel_heap_alloc(&vram, (uint64_t)PPS_W * PPS_H * 4, 1u << 16, &color) ||
	    !ariel_heap_alloc(&vram, zsize, zalign, &depth) || !ariel_heap_alloc(&vram, PPS_AREA_BYTES, 4096, &area)) {
		fprintf(stderr, "[error] VRAM\n");
		goto out;
	}
	const struct ariel_color_target_desc rd = { .va = color.va, .width = PPS_W, .height = PPS_H,
						    .format = ARIEL_COLOR_R8G8B8A8_UNORM };
	const struct ariel_depth_target_desc zd = { .va = depth.va, .width = PPS_W, .height = PPS_H,
						    .format = ARIEL_DEPTH_D32_FLOAT, .htile = ARIEL_HTILE_NONE };
	if (ariel_color_target_init(&rt, &rd, err, sizeof err) || ariel_depth_target_init(&dt, &zd, err, sizeof err) ||
	    rt.size_bytes > color.size || ariel_ring_init(&ring, &dev, &upload, &readback, 1, SLOT_BYTES, NULL)) {
		fprintf(stderr, "[error] targets or ring: %s\n", err);
		goto out;
	}
	const struct pps_scene sc = { .g = &g, .vs = &vs, .ps = &ps, .rt = &rt, .dt = &dt, .color_va = color.va,
				      .area_va = area.va, .rb_mask = rb_mask, .fill = COLOR_FILL };

	if (cases[0] == PPS_ZPASS || cases[0] == PPS_DUMP_NO_CONTROL) {
		FILE *f = fopen("/proc/uptime", "r");
		double up = 0;
		if (f && fscanf(f, "%lf", &up) == 1)
			printf("[pps] uptime %.0f s; \"before any control word\" holds only if no title and no other case of this "
			       "plan but zpass-first ran since power on (not checked)\n", up);
		if (f)
			fclose(f);
	}

	const uint64_t want = pps_asked(draw);
	static uint32_t got[PPS_AREA_BYTES / 4];
	struct pps_result r[2];
	unsigned n = 0;
	bool late = false, wrong = false, guard = false;
	/* a second submission only after a first with nothing wrong */
	for (; n < 2 && cases[n] >= 0 && !guard && !wrong && !late; n++) {
		const enum pps_case c = (enum pps_case)cases[n];
		const char *what = cases[n] == PPS_CONTROL_ZPASS ? "zpass after the control word" :
				   cases[n] == PPS_ZPASS ? "zpass without a control word" :
				   cases[n] == PPS_BEGIN ? "begin and draw" :
				   cases[n] == PPS_END ? "end, after a whole preamble" : name;
		int e = submit(&ring, &sc, what, cases[n], draw);
		if (e) {
			rc = e;
			goto out;
		}
		if (cases[n] == PPS_CONTROL) {
			printf("[ok] the control word alone: the fence signalled\n");
			rc = 0;
			goto out;
		}
		memcpy(got, area.cpu, sizeof got);
		enum pps_verdict v = pps_check(got, want, &r[n]);
		print_result(what, &r[n], v, want);
		if (v == PPS_NOT_READY && draw != PPS_DRAW_NO_DUMP && !pps_accept(c, draw, v, &r[n])) {
			/* results the fence did not cover: one empty submission writes the L2 back again */
			e = submit(&ring, &sc, "an empty submission", -1, draw);
			if (e) {
				rc = e;
				goto out;
			}
			memcpy(got, area.cpu, sizeof got);
			v = pps_check(got, want, &r[n]);
			print_result("read again", &r[n], v, want);
			late = true;
		}
		const uint64_t px = wrong_pixels(color.cpu, rt.pitch_bytes / 4, draw);
		printf("[pps] %s: color target: %" PRIu64 " wrong pixels of %u\n", what, px, PPS_W * PPS_H);
		const bool accept = pps_accept(c, draw, v, &r[n]);
		guard |= v == PPS_GUARD_CHANGED && !accept;
		wrong |= !accept || px;
		if (c == PPS_DUMP_NO_CONTROL) {
			printf("[pps] %s: recorded, not judged; the 64 dwords:\n", what);
			for (unsigned i = 0; i < PPS_BYTES / 4; i++)
				printf("%s%08x%s", i % 8 ? " " : "[pps]   ", got[PPS_RES_OFF / 4 + i], i % 8 == 7 ? "\n" : "");
		}
		if (c == PPS_DUMP_TITLE_COUNT && accept)
			printf("[pps] %s: recorded: the sum less the exact count is %" PRId64 "\n", what, (int64_t)(r[n].sum - want));
	}
	if (n == 1 && cases[1] >= 0)
		printf("[pps] stopped after the first submission: the second was not sent\n");
	if (n == 2 && cases[0] == PPS_ZPASS) {
		const bool layout = r[0].ready == r[1].ready;
		printf("[pps] zpass before / after: words written 0x%08x / 0x%08x (%s), counts per backend %s\n", r[0].ready,
		       r[1].ready, layout ? "the same" : "DIFFERENT",
		       memcmp(r[0].delta, r[1].delta, sizeof r[0].delta) ? "differ (recorded, not judged)" : "the same");
		wrong |= !layout;
	}
	rc = guard ? 5 : wrong ? 3 : late ? 4 : 0;
	if (ctl)
		printf("%s control: the checker, asked for the full draw, %s\n", rc ? "[ERROR]" : "[ok]",
		       rc ? "did not answer as it must" : "refused as it must");
	else
		printf("%s %s: %s\n", rc ? "[ERROR]" : "[ok]", name,
		       rc == 0 && cases[0] == PPS_DUMP_NO_CONTROL ? "the fence signalled, the pixels right; the dumps recorded" :
		       rc == 0 && cases[0] == PPS_DUMP_TITLE_COUNT ? "every word written, the count not 0, the pixels right" :
		       rc == 0 ? "every word written, the count exact, the pixels right" :
		       rc == 4 ? "right, but only after a further submission" : "see above");

out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&dev);
	printf("[end] exit code %d\n", rc);
	return rc;
}
