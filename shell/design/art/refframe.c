// SPDX-License-Identifier: MIT
/* Paint one frame of the Cube or Triangle sample from its own CPU reference (tests/graphics/cube_ref.h,
 * tests/graphics/tri_ref.h): the frame the board's checks compare the GPU's output against.
 * usage: refframe cube|tri W H POSE out.ppm   (build: cc -O2 -I ../../../tests/graphics refframe.c -o refframe -lm)
 * Pixels the reference leaves unjudged (within 1/32 px of an edge or a checker line) take the
 * colour of the pixel to their left. */
#define _USE_MATH_DEFINES
#include <stdio.h>
#include <stdlib.h>
#include "cube_ref.h"

#define CLEAR  0xFF202020u   /* cube_kms.c / tri_kms.c */
#define YELLOW 0xFFFFFF00u   /* tri_kms.c, B8G8R8A8 dword */
static const float k_tri[6] = { -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f };   /* tri_kms.c */

int main(int argc, char **argv)
{
	if (argc != 6) return 2;
	unsigned w = atoi(argv[2]), h = atoi(argv[3]), k = atoi(argv[4]);
	uint32_t *fb = malloc((size_t)w * h * 4);
	if (!strcmp(argv[1], "cube")) {
		struct vtx cube[NV]; uint32_t idx[NI]; float mvpf[16]; double mv[16];
		struct rtri tris[12]; struct refstats st; memset(&st, 0, sizeof st);
		build_cube(cube, idx);
		cube_frame_matrix(k, w, h, mvpf, mv);
		if (ref_tris(w, h, mvpf, mv, cube, idx, &st, tris)) return 3;
		for (unsigned y = 0; y < h; y++)
			for (unsigned x = 0; x < w; x++) {
				struct pxref p;
				if (ref_pixel(tris, true, x, y, &p, &st)) return 4;
				uint32_t v = p.cls == PX_FACE ? cube_bgra(p.color) : p.cls == PX_CLEAR ? CLEAR : 0;
				fb[(size_t)y * w + x] = v ? v : (x ? fb[(size_t)y * w + x - 1] : CLEAR);
			}
	} else {
		struct tri_ref t;
		if (tri_ref_init(&t, k_tri, w, h)) return 3;
		for (unsigned y = 0; y < h; y++)
			for (unsigned x = 0; x < w; x++) {
				double px = x + 0.5, py = y + 0.5, dmin = 1e30;
				for (unsigned i = 0; i < 3; i++) { double d = t.nx[i] * px + t.ny[i] * py + t.c[i]; if (d < dmin) dmin = d; }
				fb[(size_t)y * w + x] = dmin > 0 ? YELLOW : CLEAR;
			}
	}
	FILE *f = fopen(argv[5], "wb");
	fprintf(f, "P6\n%u %u\n255\n", w, h);
	for (size_t i = 0; i < (size_t)w * h; i++) {
		unsigned char c[3] = { fb[i] >> 16 & 255, fb[i] >> 8 & 255, fb[i] & 255 };
		fwrite(c, 1, 3, f);
	}
	fclose(f);
	return 0;
}
