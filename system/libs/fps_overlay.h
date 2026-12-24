/* SPDX-License-Identifier: MIT */
/* Project Ariel - the frame-rate counter's picture (fps_overlay.c). */
#ifndef ARIEL_FPS_OVERLAY_H
#define ARIEL_FPS_OVERLAY_H

#include <stdint.h>

#define ARIEL_FPS_W       192u          /* "999 fps": 7 cells of 6 x 4 px, less one gap, + margins */
#define ARIEL_FPS_H       48u
#define ARIEL_FPS_SCALE   4u
#define ARIEL_FPS_MARGIN  12u
#define ARIEL_FPS_BOX     0xc00f0f0fu   /* premultiplied: rgb 0x14 at alpha 0xc0 */
#define ARIEL_FPS_TEXT    0xffe8e8e8u

/* the counter "<fps> fps" over the whole w x h buffer (pitch in pixels) */
void ariel_fps_draw(uint32_t *px, unsigned pitch_px, unsigned w, unsigned h, unsigned fps);

#endif
