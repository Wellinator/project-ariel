/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the boot's layer as quads (launcher/boot.h; DESIGN.md "Boot"). Header-only: used by launcher/home.h
 * (scene_boot) and shell/ui_test (--boot K, the layer drawn by the GPU offscreen).
 */
#ifndef ARIEL_LAUNCHER_BOOT_SCENE_H
#define ARIEL_LAUNCHER_BOOT_SCENE_H

#include <string.h>
#include "boot.h"
#include "layout.h"
#include "library.h"
#include "ui.h"

/* The boot's layer into l (launcher/boot.h), alpha k / 2048: the lockup's box composed in the image atlas and the
 * four deep rectangles around it (the box's corner texel), none overlapping, so the layer fades as one picture. */
static inline void boot_scene(struct ui_list *l, const struct lib_geom *g, unsigned w, unsigned h, int ox, unsigned k)
{
	const struct boot_box b = boot_box_for(ui_grid_h(w, h));        /* the grid fitted to the screen (layout.h) */
	unsigned tx, ty;
	lib_boot_xy(g, &tx, &ty);
	const float c[4] = { 1, 1, 1, (float)k / 2048.0f };
	const int bx = ox + b.x, by = ui_grid_oy(w, h) + b.y, bw = (int)b.w, bh = (int)b.h;
	const int r[4][4] = { { 0, 0, (int)w, by }, { 0, by + bh, (int)w, (int)h - by - bh }, { 0, by, bx, bh },
	                      { bx + bw, by, (int)w - bx - bw, bh } };
	for (unsigned i = 0; i < 4; i++)
		if (r[i][2] > 0 && r[i][3] > 0) {
			struct ui_quad q = { .x = r[i][0], .y = r[i][1], .w = r[i][2], .h = r[i][3], .u = tx, .v = ty,
			                     .solid = true };
			memcpy(q.rgba, c, sizeof q.rgba);
			ui_push(l, q);
		}
	ui_image_quad(l, bx, by, bw, bh, tx, ty, c);
}

#endif /* ARIEL_LAUNCHER_BOOT_SCENE_H */
