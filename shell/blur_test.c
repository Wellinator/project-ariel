/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the blurred backdrop on the GPU (the board, offscreen: the render node, no screen, no sudo;
 * launcher/backdrop.h "the blurred backdrop", launcher/ui_gpu.h ui_gpu_record_blur). A title's frame (the screen and
 * the 116 % box's margin, backdrop_frame) of the synthetic picture shell/design/measure/backdrop-src.png goes into
 * both slots of the backdrop texture; the two compute passes make each slot's blurred picture, one frame a slot, as
 * the launcher records them; the pictures read back are judged in every pixel against back_blur_ref, the same passes
 * on the CPU in the same float operations. The scratch copy is made in its own heap, released and made again between
 * the two slots (launcher/ui_gpu.h ui_gpu_blur_scratch_off / _on, as the launcher does around a title), with a small
 * heap holding the freed address meanwhile (the kernel hands the same one out again otherwise: the board's first run,
 * 2026-11-19), so slot 1 is made through the tables pointed at a new address (the same address: exit 1).
 *
 *   blur_test [--size WxH] [--page F] [--control skip-across]
 *
 * --page F: the look of the title page's sweep at factor F (launcher/backdrop.h back_look_page, f = o = F: 0 the Home's,
 * 1 the page's at rest, between them the frames the launcher makes while the page opens or closes and does not judge
 * on screen); the passes set up for the Home's look first and moved to F's (ui_gpu_blur_look), as the launcher does.
 *
 * Tolerance 1 a channel: the GPU's float operations may round differently from the CPU's in the last bit (its
 * reciprocal for a division, a multiply-add fused or not, a constant folded in another precision), and a last-bit
 * change moves an 8-bit result only when the value lies within about 1e-5 of a half level; it never adds up to 2
 * through these passes (a few dozen operations a pixel, each within 1 ulp; the scratch copy's 16 bits are rounded
 * from float as the CPU rounds them, a last-bit change there moves a value by 1 / 65535). Counted and reported: the
 * pixels off by one, the largest difference.
 * Also judged: the texture outside the two blurred pictures (the frames, and the rows past each picture's width) is
 * what was written before the passes (no stray store), and the time from the submit to the fence of the frame that
 * runs the two passes.
 *
 * Control (exit 0 when the checks see the planted defect: some byte beyond the tolerance):
 *   skip-across   pass 1 (down and across) left out: pass 2 reads a scratch copy nobody wrote
 *
 * Exit: 0 ok; 1 setup; 2 fence timeout (GPU hang); 3 pixels wrong or the control not seen; 5 a stray store.
 */
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher/library.h"
#include "launcher/ui_gpu.h"

#define TIMEOUT_NS  3000000000ull
#define SLOT_BYTES  (1u << 20)

static void *read_all(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		fprintf(stderr, "[error] cannot open %s\n", path);
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = n > 0 ? malloc((size_t)n) : NULL;
	if (!p || fread(p, 1, (size_t)n, f) != (size_t)n) {
		fprintf(stderr, "[error] cannot read %s\n", path);
		fclose(f);
		free(p);
		return NULL;
	}
	fclose(f);
	*len = (size_t)n;
	return p;
}

int main(int argc, char **argv)
{
	unsigned w = 2560, h = 1080;
	int skip = -1;
	double page = -1;
	static const struct option opts[] = { { "size", required_argument, NULL, 's' },
	                                       { "control", required_argument, NULL, 'c' },
	                                       { "page", required_argument, NULL, 'p' }, { NULL, 0, NULL, 0 } };
	for (int o; (o = getopt_long(argc, argv, "", opts, NULL)) != -1;) {
		switch (o) {
		case 's':
			if (sscanf(optarg, "%ux%u", &w, &h) != 2 || w < 64 || h < 64 || w > 4096 || h > 2160)
				return 1;
			break;
		case 'p':
			if (sscanf(optarg, "%lf", &page) != 1 || page < 0 || page > 1)
				return 1;
			break;
		case 'c':
			if (strcmp(optarg, "skip-across")) {
				fprintf(stderr, "[error] control: skip-across\n");
				return 1;
			}
			skip = 0;
			break;
		default:
			return 1;
		}
	}
	struct back_look look = back_look_aurora;
	if (page >= 0)
		back_look_page(&back_look_aurora, &back_page_aurora, page, page, &look);
	const struct back_look *lk = &look;
	struct back_geom bg;
	if (back_geom_of(&bg, w, h, lk))
		return 1;
	/* the picture and its frame, and the CPU's blurred picture (the reference) */
	const char *src_path = "shell/design/measure/backdrop-src.png";
	size_t len = 0;
	char err[256] = "";
	void *png = read_all(src_path, &len);
	struct png_image im;
	if (!png || png_decode(png, len, &im, err, sizeof err)) {
		fprintf(stderr, "[error] %s: %s\n", src_path, err);
		return 1;
	}
	free(png);
	uint8_t *frame = malloc(back_frame_bytes(w, h)), *want = malloc((size_t)w * h * 4);
	if (!frame || !want || backdrop_frame(im.rgba, im.w, im.h, frame, w, h)) {
		fprintf(stderr, "[error] the frame\n");
		return 1;
	}
	png_free(&im);
	struct timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	if (back_blur_ref(frame, &bg, lk, want))
		return 1;
	clock_gettime(CLOCK_MONOTONIC, &t1);
	printf("[cfg] %ux%u: the frame %ux%u (margin %u, %u), the reduced copy %ux%u (a reduction of %u), the kernel %u "
	       "taps; the CPU's reference in %.0f ms\n", w, h, bg.fw, bg.fh, bg.mx, bg.my, bg.lw, bg.lh, bg.step, 2 * bg.r + 1,
	       (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6);
	if (page >= 0)
		printf("[cfg] the title page's sweep at %.3f: blur %.4f px (design), brightness %.4f, saturate %.4f, hue-rotate "
		       "%.4f deg, opacity %.4f, .scrim %.4f\n", page, lk->blur, lk->bright, lk->sat, lk->hue_deg, lk->opacity,
		       1 - lk->scrim_off);

	/* ---- the device ---- */
	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, tables = { 0 }, upload = { 0 }, readback = { 0 }, hold = { 0 };
	struct ariel_ring ring;
	uint8_t *tex = NULL;
	void *blob[2] = { NULL, NULL };
	size_t blen[2];
	static const char *const bp[2] = { "shell/ui_blur_across.asb", "shell/ui_blur_comp.asb" };
	for (unsigned i = 0; i < 2; i++)
		if (!(blob[i] = read_all(bp[i], &blen[i])))
			return 1;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	const uint64_t tex_bytes = ((uint64_t)back_tex_w(w) * 4 + 255) / 256 * 256 * back_tex_h(h);
	static struct ui_gpu u;
	memset(&u, 0, sizeof u);
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, tex_bytes + (8u << 20), true) ||
	    ariel_heap_create_va32(&d, &tables, "tables-va32", ARIEL_HEAP_VRAM, 1u << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 * SLOT_BYTES + (1u << 20), true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 1u << 20, true))
		goto out;
	if (ui_gpu_init_back_tex(&u, &vram, w, h, err, sizeof err) ||
	    ui_gpu_init_blur(&u, &d, &vram, &tables, (const void *const *)blob, blen, w, h, &back_look_aurora, err,
	                     sizeof err) ||
	    (page >= 0 && ui_gpu_blur_look(&u, lk) && snprintf(err, sizeof err, "the page's look does not fit"))) {
		fprintf(stderr, "[error] blur: %s\n", err);
		goto out;
	}
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, SLOT_BYTES, NULL))
		goto out;
	const size_t pitch = u.bdesc.pitch_bytes, tb = pitch * u.bdesc.height;
	tex = malloc(tb);
	if (!tex)
		goto out;
	/* the whole texture a marker (0x5A), then the frame into both slots: what the passes must leave alone */
	memset(u.btex.cpu, 0x5A, tb);
	for (unsigned s = 0; s < 2; s++)
		if (ui_gpu_update_back(&u, s, frame, w, h)) {
			fprintf(stderr, "[error] the frame into slot %u\n", s);
			goto out;
		}
	uint8_t *before = malloc(tb);
	if (!before)
		goto out;
	memcpy(before, u.btex.cpu, tb);
	printf("[cfg] the texture %ux%u (pitch %zu B) at 0x%" PRIx64 "; the scratch copy %ux%u from (%u, %u), %" PRIu64
	       " B in its heap at 0x%" PRIx64 "; the passes' arguments %u, %u B%s\n", u.bdesc.width, u.bdesc.height, pitch,
	       u.btex.va, bg.cw, bg.ch, bg.cx, bg.cy, u.sc_bytes, u.blur_sc.va, u.bcs[0].abi.arg_bytes,
	       u.bcs[1].abi.arg_bytes, skip >= 0 ? "; control skip-across" : "");

	bool all_ok = true, seen = true;
	uint64_t stray = 0;
	for (unsigned s = 0; s < 2; s++) {
		if (s) {        /* the scratch heap back to the kernel and made again, as around a title */
			const uint64_t va0 = u.blur_sc.va;
			ui_gpu_blur_scratch_off(&u);
			/* a small heap takes the freed address first (the kernel hands it out again otherwise), so the copy is made
			 * at another one and only tables pointed at it give the right picture */
			if (ariel_heap_create(&d, &hold, "va-hold", ARIEL_HEAP_VRAM, 2u << 20, true) ||
			    u.has_sc || ui_gpu_blur_scratch_on(&u, err, sizeof err)) {
				fprintf(stderr, "[error] the scratch copy made again: %s\n", err);
				goto out_b;
			}
			printf("[cfg] the scratch heap released and made again: 0x%" PRIx64 " -> 0x%" PRIx64 " (the old address "
			       "held by a 2 MiB heap at 0x%" PRIx64 ")%s\n", va0, u.blur_sc.va, hold.va,
			       u.blur_sc.va == va0 ? "; [ERROR] the same address" : "");
			if (u.blur_sc.va == va0)
				goto out_b;
		}
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out_b;
		}
		if (!ui_gpu_record_blur_skip(&u, &fr, s, skip)) {
			fprintf(stderr, "[error] recording the passes\n");
			goto out_b;
		}
		clock_gettime(CLOCK_MONOTONIC, &t0);
		if (ariel_ring_submit(&ring, &fr))
			goto out_b;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] slot %u: the fence did not signal (GPU hang?)\n", s);
			rc = 2;
			goto out_b;
		}
		clock_gettime(CLOCK_MONOTONIC, &t1);
		const double gms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
		memcpy(tex, u.btex.cpu, tb);
		/* the slot's blurred picture against the reference */
		const unsigned y0 = back_soft_y(s, h);
		uint64_t off1 = 0, wrong = 0;
		unsigned maxd = 0, shown = 0;
		for (unsigned y = 0; y < h; y++)
			for (unsigned x = 0; x < w; x++) {
				const uint8_t *g = tex + (size_t)(y0 + y) * pitch + (size_t)x * 4, *e = want + ((size_t)y * w + x) * 4;
				for (unsigned c = 0; c < 4; c++) {
					const unsigned dd = (unsigned)abs((int)g[c] - (int)e[c]);
					maxd = dd > maxd ? dd : maxd;
					off1 += dd == 1;
					if (dd > 1) {
						wrong++;
						if (shown++ < 6 && skip < 0)
							printf("[px] slot %u (%u, %u) channel %u: %u, expected %u\n", s, x, y, c, g[c], e[c]);
					}
				}
			}
		/* the rest of the texture: only this slot's picture (and the other slot's, made before) may have changed */
		uint64_t moved = 0;
		const size_t rowb = (size_t)u.bdesc.width * 4;
		for (unsigned y = 0; y < u.bdesc.height; y++) {
			bool pic = false;       /* a row of a picture made so far (slots 0..s): its first w pixels may change */
			for (unsigned k = 0; k <= s; k++)
				pic |= y >= back_soft_y(k, h) && y < back_soft_y(k, h) + h;
			const size_t from = pic ? (size_t)w * 4 : 0;
			if (from < rowb)
				moved += memcmp(tex + (size_t)y * pitch + from, before + (size_t)y * pitch + from, rowb - from) != 0;
		}
		stray += moved;
		printf("[blur] slot %u: the two passes in %.2f ms (submit to fence); %u x %u px, %" PRIu64 " bytes off by 1, %"
		       PRIu64 " beyond the tolerance, largest difference %u; rows changed outside the picture: %" PRIu64 "\n", s,
		       gms, w, h, off1, wrong, maxd, moved);
		all_ok &= !wrong;
		seen &= wrong != 0;
	}
	if (skip >= 0) {
		printf("%s control skip-across: the checks saw the planted defect in %s slot\n", seen && !stray ? "[ok]" :
		       "[ERROR]", seen ? "every" : "not every");
		rc = seen && !stray ? 0 : 3;
	} else {
		if (all_ok && !stray)
			printf("[ok] the GPU's blurred backdrop as back_blur_ref in both slots: every byte within 1, nothing "
			       "outside the pictures changed\n");
		rc = stray ? 5 : all_ok ? 0 : 3;
	}
out_b:
	free(before);
out:
	free(tex);
	free(frame);
	free(want);
	for (unsigned i = 0; i < 2; i++)
		free(blob[i]);
	ui_gpu_blur_scratch_off(&u);
	ariel_heap_destroy(&hold);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&tables);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
