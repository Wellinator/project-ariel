// SPDX-License-Identifier: MIT
/* Project Ariel - the frame-rate counter's picture (libs/fps_overlay.c), no board.
 *
 * The text pixels of "8 fps" and "0 fps" are counted by hand from the seven segments (research/clean-room/
 * final-sweep.md 3.2): 8 = 23 cells, 0 = 20, f = 15, p = 17, s = 19, each cell 4 x 4 pixels. Controls: the
 * "0 fps" picture against the "8 fps" answer must fail; FPS_MUTATION 1 (the 8 without a segment) and 2
 * (the two upper verticals swapped) must each fail this test. */
#include <stdio.h>
#include <string.h>
#include "libs/fps_overlay.h"

#define PITCH 256u                      /* wider than the counter: the columns past it must stay */
#define SENTINEL 0x12345678u

static uint32_t g_px[ARIEL_FPS_H * PITCH];
static int g_fail, g_pass;

static void check(int ok, const char *what)
{
	printf("[%s] %s\n", ok ? "ok" : "FAIL", what);
	ok ? g_pass++ : g_fail++;
}

static void draw(unsigned fps)
{
	for (unsigned i = 0; i < ARIEL_FPS_H * PITCH; i++)
		g_px[i] = SENTINEL;
	ariel_fps_draw(g_px, PITCH, ARIEL_FPS_W, ARIEL_FPS_H, fps);
}

/* text pixels, other pixels that are neither box nor text, pixels past the width touched */
static void count(unsigned *text, unsigned *bad, unsigned *outside, unsigned *max_x)
{
	*text = *bad = *outside = *max_x = 0;
	for (unsigned y = 0; y < ARIEL_FPS_H; y++)
		for (unsigned x = 0; x < PITCH; x++) {
			uint32_t v = g_px[y * PITCH + x];
			if (x >= ARIEL_FPS_W) {
				*outside += v != SENTINEL;
			} else if (v == ARIEL_FPS_TEXT) {
				(*text)++;
				if (x > *max_x)
					*max_x = x;
			} else if (v != ARIEL_FPS_BOX) {
				(*bad)++;
			}
		}
}

int main(void)
{
	unsigned text, bad, outside, max_x;
	static uint32_t a[ARIEL_FPS_H * PITCH];

	draw(8);
	count(&text, &bad, &outside, &max_x);
	check(text == 1184, "\"8 fps\": 1184 text pixels (74 cells of 4 x 4, counted by hand)");
	check(bad == 0, "every pixel of the 192 x 48 counter is the box or the text");
	check(outside == 0, "the pixels past the counter's width in the pitch are untouched");
	/* '8' starts in column 0 of its cell: x = margin 12, its first row at y = (48 - 28) / 2 */
	check(g_px[10 * PITCH + 12] == ARIEL_FPS_TEXT && g_px[10 * PITCH + 11] == ARIEL_FPS_BOX &&
	      g_px[9 * PITCH + 12] == ARIEL_FPS_BOX, "the '8' at (12, 10), the box left of it and above it");

	draw(0);
	count(&text, &bad, &outside, &max_x);
	check(text == 1136, "\"0 fps\": 1136 text pixels (71 cells)");
	check(text != 1184, "control: the \"0 fps\" picture fails the \"8 fps\" answer");

	/* the 5 has its upper left and lower right verticals and not the other two: rows 1 and 5 of the
	 * cell (y = 14 and 30), columns 0 and 4 (x = 12 and 28) */
	draw(5);
	check(g_px[14 * PITCH + 12] == ARIEL_FPS_TEXT && g_px[14 * PITCH + 28] == ARIEL_FPS_BOX &&
	      g_px[30 * PITCH + 12] == ARIEL_FPS_BOX && g_px[30 * PITCH + 28] == ARIEL_FPS_TEXT,
	      "the 5: upper left and lower right, not upper right nor lower left");
	int same = 0;
	for (unsigned i = 0; i < 10; i++) {
		draw(i);
		memcpy(a, g_px, sizeof a);
		for (unsigned j = i + 1; j < 10; j++) {
			draw(j);
			same += !memcmp(a, g_px, sizeof a);
		}
	}
	check(same == 0, "the ten digits differ from each other");

	draw(999);
	count(&text, &bad, &outside, &max_x);
	check(max_x < ARIEL_FPS_W - ARIEL_FPS_MARGIN + 4u && bad == 0 && outside == 0,
	      "\"999 fps\" fits: the last text column inside the counter");
	memcpy(a, g_px, sizeof a);
	draw(5000);
	check(!memcmp(a, g_px, sizeof a), "5000 is drawn as 999");
	draw(998);
	check(memcmp(a, g_px, sizeof a) != 0, "998 differs from 999");
	draw(60);
	memcpy(a, g_px, sizeof a);
	draw(61);
	check(memcmp(a, g_px, sizeof a) != 0, "60 and 61 differ");

	printf("test_fps: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 3 : 0;
}
