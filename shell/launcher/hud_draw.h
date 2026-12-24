/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the performance HUD drawn on the CPU into the overlay plane's
 * buffer (TODO/now.md T3; the model: launcher/hud.h; the plane: sdk/PROPOSAL-overlay-plane.md, its
 * ARGB8888 buffers premultiplied, alpha 0 = transparent). Header-only with no device, so
 * shell/hud_test draws it on the CPU.
 *
 * The look: "Three columns", the author's choice of 2026-12-18 on the impeccable decision page
 * (.impeccable/surfaces/shell-launcher-hud-draw-h.md, the direction contract; the sketch
 * .impeccable/mocks/decision/hud2-columns.html). It replaces the MangoHud-style panel of 2026-11-18
 * and the top bar "C · the edges" of the same morning, both rejected by the author that day as
 * "monochromatic, overloaded, badly positioned, fonts out of harmony". His answers: one design for
 * the three levels, colour by group and by state, fewer numbers, one corner, one type scale.
 *   - one plate in a corner of the screen (the user's, launcher/hud_opacity.h; the top left by default, (HUD_X,
 *     HUD_Y) = (96, 64) as it always was): deep-trench (#020A10) at alpha .80, 16 px radius (rounded.drawing-panel),
 *     no edge; 28 px at the sides, 20 at the top, 22 at the bottom. Level 1 as wide as its one line; levels 2 and 3
 *     HUD_W (780) wide, 197 and HUD_H (345) high. The buffer is HUD_W x HUD_H, transparent outside the plate, the
 *     plate in its corner of it (hud_box: the buffer's outer edges 96 px from the screen's side and 64 from its top
 *     or bottom, so the plate's are too, at every size and level)
 *   - its size (the author, 2026-12-19): Large / Medium / Small = 100 / 80 / 60 %, Medium by default. The measures
 *     here and below are Large's (the HUD_* macros); a size's are Large's times its percent, rounded to the nearest
 *     whole pixel (struct hud_geom, hud_geom_of: plates 780 / 624 / 468 wide), its line heights its own styles'.
 *     Large is the drawing of 2026-12-18 bit for bit (hud_test hashes it against that code's)
 *   - its own type, the HUD's table (shell/font/hud.afn, tools/fontc HUD_STYLES; the one exception
 *     to DESIGN.md's 28 Pixel Floor and Four Entries rules, the author's desk scale of 2026-11-18):
 *     Lead 40/600 (each column's lead value), Value 24/600 (every other number), Unit 24/400 (units,
 *     inline labels and the trace's caption: one size beside the numbers), Group 18/600 (the column
 *     names, capitals); at Medium 32/600, 20/600, 20/400, 14/600 and at Small 24/600, 16/600, 16/400,
 *     12/600, each size's own styles (hud_styles: no text resampled; lines 38 / 27 / 19 and 29 / 21 / 16,
 *     Large's ratios 1.2 and 4/3 rounded)
 *   - levels 2 and 3: three columns read across like a table, FRAME | GPU | HEAT, HUD_COL_W (220) wide
 *     and HUD_COL_GAP (32) apart; each headed by a 3 px rule in its group's hue and, 10 px under it,
 *     its name in Group in that hue (frame #7CC4F4, GPU #B4A2F6, heat #E3CFA2: hues that name a
 *     group, never a state, so none is amber, coral or mint); then its lead value in Lead with its
 *     unit, then rows in Value with the unit in Unit after them and, where the unit does not name
 *     the number, a label in Unit before it. FRAME: the FPS; the last screen time (ms); "1% low"
 *     (fps); level 3 "p99" (ms). GPU: GPU % (launcher/hud.h, GPU time over screen time); the applied
 *     clock (MHz; then "limited" in tide-dim while the temperature limit holds it); the CUs ("CU");
 *     level 3 "latency" (ms, submission to the screen, p50). HEAT: the temperature (°C); "limit"
 *     (the user's limit, °C). Gone from the HUD: the p50 and the GPU time's p50 / max (the trace's
 *     area shows the GPU time)
 *   - level 1: one line, the FPS in Lead with "fps", then 32 px after the widest "000 fps" the
 *     temperature in Value with "°C" (the author kept the temperature at level 1)
 *   - level 3: the trace under the columns across the plate's width (724 x 64), its caption over
 *     it: "frame time, last 200" at the left and "N vbl late · max X ms" right-aligned, in Unit,
 *     the words tide-dim, the numbers foam-ink. The last HUD_GRAPH_SAMPLES (200) screen times,
 *     oldest to newest, sample s at s / 200 of the width; 0 at the bottom, the top at the largest
 *     sample and never under 50 ms (the rules of 2026-11-17: a stall rises to the top, MangoHud's
 *     fixed 0..50 ms with its 49.9 clamp is a control); a 2 px line in the frame hue over an area of
 *     each sample's GPU time in the GPU hue at .38 (a gap at a sample of unknown GPU time), one 1 px
 *     reference in foam-ink at .18 at 33.3 ms (two vblanks at 60 Hz); no axes. The picture still on
 *     the screen is the last sample only once it is late (launcher/hud.h: live, its time so far)
 *   - colour: values foam-ink; units, labels, "limited" and the caption's words tide-dim; mint
 *     never (DESIGN.md: focus only). States on top of the hues, only where they carry meaning:
 *     amber (#F2B84B, hud-held-2) on the heat column's lead while the temperature is within
 *     HUD_WARN_C (5) of the user's limit (hud.h hud_heat_warn); coral (#F2726B, hud-held-3) while
 *     the picture on the screen is late, on the last screen time, the trace's live segment, the
 *     caption's late count and its max when the live sample is the max
 *   - fixed places: every item starts at a fixed x (a column's edge, or after its fixed label);
 *     numbers are left-aligned there, with tabular digits, so only a value's own unit moves when its
 *     count of digits changes; level 1's temperature sits after the widest "000 fps"
 *   - a value with no data yet reads "--" in tide-dim (its unit kept, so a lone "--" is still named);
 *     a value cut at its cap reads ">999" / ">9999"
 *
 * Composition: launcher/canvas.h (straight colours over the canvas in premultiplied form, in
 * floats, rounded to 8 bits once at the store).
 *
 * Opacity (the author, 2026-12-18; launcher/hud_opacity.h): the model's opacity scales the whole HUD,
 * plate and text together, once the drawing is in 8 bits (hud_fade: each premultiplied channel
 * times the percent, rounded); at 100 nothing is touched, so the HUD is the same bit for bit.
 *
 * Two ways to draw (2026-11-17, after 20261117-195319-shell-kms: the float drawing took 7.7 to 25 ms
 * a picture on the board, the panel's rounded rectangle about 70 % of it on the CPU):
 *   hud_draw()   the float canvas, cleared, the plate and everything; hud_store() converts it.
 *                The reference (hud_test's checks, the --png previews)
 *   hud_draw8()  what the launcher runs once per title picture: the plate drawn once with the
 *                float canvas and kept as ARGB8888 (again when the level's plate size changes),
 *                copied to the destination, then the rules, values, labels and trace blended on it
 *                in the 8-bit mode (launcher/canvas.h). hud_test compares it with hud_draw() at
 *                every level (within the 8-bit mode's rounding)
 *
 * Controls of hud_test only: HUD_DRAW_CTL_FIXED draws MangoHud's fixed 0..50 ms scale with the
 * 49.9 clamp (the plateau); HUD_DRAW_CTL_FLOW places level 1's temperature after the FPS as drawn
 * (it moves with the FPS's digits); HUD_DRAW_CTL_ONE_INK draws the late and warn states in their
 * plain inks (no colour); HUD_DRAW_CTL_STALE_PANEL keeps the plate on a size change;
 * HUD_DRAW_CTL_GPU_SCREEN draws the area from the screen time instead of the GPU time;
 * HUD_DRAW_CTL_NO_FADE draws every opacity at 100;
 * HUD_DRAW_CTL_ONE_HUE draws the rules and the column names in tide-dim; HUD_DRAW_CTL_WARN_AT draws
 * the warning only at the limit itself; HUD_DRAW_CTL_LARGE_TYPE draws every size with Large's styles;
 * HUD_DRAW_CTL_NO_ANCHOR keeps the plate at the buffer's top left whatever the corner.
 */
#ifndef ARIEL_LAUNCHER_HUD_DRAW_H
#define ARIEL_LAUNCHER_HUD_DRAW_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "canvas.h"
#include "hud.h"
#include "hud_opacity.h"
#include "ui.h"

/* The HUD's roles of type, and its sizes (launcher/hud_opacity.h HUDSET_SIZE: Large / Medium / Small = 100 / 80 /
 * 60 %; the author, 2026-12-19). Each size has its own four styles in the HUD's table, so no text is ever resampled. */
enum hud_style { HUD_ST_LEAD, HUD_ST_VALUE, HUD_ST_UNIT, HUD_ST_GROUP, HUD_NSTYLES };
enum hud_size { HUD_SIZE_LARGE, HUD_SIZE_MEDIUM, HUD_SIZE_SMALL, HUD_NSIZES };
static const unsigned hud_size_pct[HUD_NSIZES] = { 100, 80, 60 };
/* The table's styles, in fontc's order (tools/fontc/Makefile HUD_STYLES): Large's four, Medium's four, then Small's
 * three; Small's Lead is 24/600, Large's Value, so it is that style (fontc refuses two styles of one size and weight,
 * and the glyphs would be the same bytes). */
#define HUD_NTABLE 11
/* Each size's roles: px / weight, the line height (the next baseline) and the table's style. The line heights keep
 * Large's ratios to the px, rounded: Lead 48 / 40 = 1.2, Value and Unit 32 / 24 and Group 24 / 18 = 4 / 3. */
static const struct { unsigned px, weight, line, style; const char *name; } hud_styles[HUD_NSIZES][HUD_NSTYLES] = {
	[HUD_SIZE_LARGE] = {
		[HUD_ST_LEAD]  = { 40, 600, 48, 0, "Lead" },
		[HUD_ST_VALUE] = { 24, 600, 32, 1, "Value" },
		[HUD_ST_UNIT]  = { 24, 400, 32, 2, "Unit" },
		[HUD_ST_GROUP] = { 18, 600, 24, 3, "Group" },
	},
	[HUD_SIZE_MEDIUM] = {
		[HUD_ST_LEAD]  = { 32, 600, 38, 4, "Medium Lead" },
		[HUD_ST_VALUE] = { 20, 600, 27, 5, "Medium Value" },
		[HUD_ST_UNIT]  = { 20, 400, 27, 6, "Medium Unit" },
		[HUD_ST_GROUP] = { 14, 600, 19, 7, "Medium Group" },
	},
	[HUD_SIZE_SMALL] = {
		[HUD_ST_LEAD]  = { 24, 600, 29, 1, "Small Lead" },
		[HUD_ST_VALUE] = { 16, 600, 21, 8, "Small Value" },
		[HUD_ST_UNIT]  = { 16, 400, 21, 9, "Small Unit" },
		[HUD_ST_GROUP] = { 12, 600, 16, 10, "Small Group" },
	},
};

/* The HUD's font is the HUD's table: every size's every role at its px / weight. 0, or -1 with a reason in err. */
static inline int hud_font_ok(const struct ui_font *f, char *err, size_t errsz)
{
	if (f->nsizes != HUD_NTABLE) {
		snprintf(err, errsz, "%u styles, the HUD's table has %u", f->nsizes, (unsigned)HUD_NTABLE);
		return -1;
	}
	for (unsigned z = 0; z < HUD_NSIZES; z++)
		for (unsigned s = 0; s < HUD_NSTYLES; s++) {
			const unsigned t = hud_styles[z][s].style;
			if (f->size[t]->px != hud_styles[z][s].px || f->size[t]->weight != hud_styles[z][s].weight) {
				snprintf(err, errsz, "style %u (%s) is %u px / %u, the HUD's table says %u px / %u", t,
				         hud_styles[z][s].name, f->size[t]->px, f->size[t]->weight, hud_styles[z][s].px,
				         hud_styles[z][s].weight);
				return -1;
			}
		}
	return 0;
}

/* Large's geometry (the three columns of 2026-12-18, as they were before the sizes; the other sizes are these scaled,
 * hud_geom_of), the buffers' size (Large's level 3, the largest plate) and the screen's margins. */
#define HUD_X          96     /* DESIGN.md spacing.edge: the plate's side margin at every size and corner */
#define HUD_Y          64     /* its top or bottom margin */
#define HUD_PAD_X      28
#define HUD_PAD_TOP    20
#define HUD_PAD_BOT    22
#define HUD_RADIUS     16     /* rounded.drawing-panel */
#define HUD_NCOLS      3
#define HUD_COL_W      220
#define HUD_COL_GAP    32
#define HUD_W          (2 * HUD_PAD_X + HUD_NCOLS * HUD_COL_W + (HUD_NCOLS - 1) * HUD_COL_GAP)
#define HUD_RULE_H     3      /* a column's rule */
#define HUD_RULE_GAP   10     /* the rule to the column's name */
#define HUD_GROUP_LINE 24     /* Group's line height */
#define HUD_LEAD_LINE  48     /* Lead's */
#define HUD_ROW_LINE   32     /* Value's and Unit's */
#define HUD_LINE_GAP   2      /* between the name, the lead and the rows */
#define HUD_LABEL_GAP  8      /* a label to its value */
#define HUD_UNIT_GAP   6      /* a value to its unit: Unit's space advance */
#define HUD_TAIL_GAP   8      /* a unit to "limited" */
#define HUD_L1_GAP     32     /* level 1: "000 fps" to the temperature */
#define HUD_NAME_Y     (HUD_PAD_TOP + HUD_RULE_H + HUD_RULE_GAP)
#define HUD_LEAD_Y     (HUD_NAME_Y + HUD_GROUP_LINE + HUD_LINE_GAP)
#define HUD_ROWS_Y     (HUD_LEAD_Y + HUD_LEAD_LINE + HUD_LINE_GAP)
#define HUD_ROW_STEP   (HUD_ROW_LINE + HUD_LINE_GAP)
#define HUD_ROW_Y(i)   (HUD_ROWS_Y + (i) * HUD_ROW_STEP)
#define HUD_ROWS_2     2      /* the most rows of a column at level 2 (FRAME, GPU) */
#define HUD_ROWS_3     3      /* at level 3 */
#define HUD_KEY_GAP    16     /* the rows to the trace's caption */
#define HUD_KEY_Y      (HUD_ROW_Y(HUD_ROWS_3) - HUD_LINE_GAP + HUD_KEY_GAP)
#define HUD_KEY_LINE   HUD_ROW_LINE
#define HUD_GRAPH_GAP  2      /* the caption's line box to the trace */
#define HUD_GRAPH_SAMPLES 200   /* MangoHud's frametime_data (src/overlay.cpp); one window with level 2 (HUD_BARS) */
#define HUD_GRAPH_MS   50.0     /* the scale's floor: MangoHud's default 0..50 ms (src/hud_elements.cpp, frame_timing) */
#define HUD_REF_MS     33.3333  /* the reference line: two vblanks at 60 Hz */
#define HUD_LINE_PX    2
#define HUD_GRAPH_X    HUD_PAD_X
#define HUD_GRAPH_W    (HUD_W - 2 * HUD_PAD_X)
#define HUD_GRAPH_H    64
#define HUD_GRAPH_Y    (HUD_KEY_Y + HUD_KEY_LINE + HUD_GRAPH_GAP)
#define HUD_H          (HUD_GRAPH_Y + HUD_GRAPH_H + HUD_PAD_BOT)
#define HUD_H1         (HUD_PAD_TOP + HUD_LEAD_LINE + HUD_PAD_BOT)
#define HUD_H2         (HUD_ROW_Y(HUD_ROWS_2) - HUD_LINE_GAP + HUD_PAD_BOT)

_Static_assert(HUD_GRAPH_SAMPLES == HUD_BARS, "the graph's samples and level 2's pictures are one window");
_Static_assert(HUD_W == 780 && HUD_GRAPH_W == 724, "28 + 3 x 220 + 2 x 32 + 28; the trace across the columns");
_Static_assert(HUD_H1 == 90 && HUD_H2 == 197 && HUD_H == 345,
               "level 1 20 + 48 + 22; level 2 two rows; level 3 three rows, the caption and the 64 px trace");

enum { HUD_DRAW_CTL_FIXED = 1u << 0, HUD_DRAW_CTL_FLOW = 1u << 1, HUD_DRAW_CTL_STALE_PANEL = 1u << 3,
       HUD_DRAW_CTL_ONE_INK = 1u << 4, HUD_DRAW_CTL_GPU_SCREEN = 1u << 5, HUD_DRAW_CTL_ONE_HUE = 1u << 6,
       HUD_DRAW_CTL_WARN_AT = 1u << 7, HUD_DRAW_CTL_NO_FADE = 1u << 8, HUD_DRAW_CTL_LARGE_TYPE = 1u << 9,
       HUD_DRAW_CTL_NO_ANCHOR = 1u << 10 };

/* One size's geometry, in pixels: Large's values above times the size's percent, rounded to the nearest (half up);
 * the line heights are the size's styles' (hud_styles). Large is the macros themselves (hud_test checks it). */
struct hud_geom {
	unsigned size;                  /* enum hud_size */
	int pad_x, pad_top, pad_bot, radius, col_w, col_gap, w;
	int rule_h, rule_gap, group_line, lead_line, row_line, line_gap, label_gap, unit_gap, tail_gap, l1_gap;
	int name_y, lead_y, rows_y, row_step, key_gap, key_y, key_line, graph_gap, line_px;
	int graph_x, graph_w, graph_h, graph_y, h, h1, h2;
};

static inline int hud_sc(int v, unsigned pct) { return (v * (int)pct + 50) / 100; }

/* The size of a percent (100, 80, 60; anything else Large). */
static inline unsigned hud_size_of(unsigned pct)
{
	return pct == 80u ? HUD_SIZE_MEDIUM : pct == 60u ? HUD_SIZE_SMALL : HUD_SIZE_LARGE;
}

static inline void hud_geom_of(struct hud_geom *g, unsigned size)
{
	size = size < HUD_NSIZES ? size : HUD_SIZE_LARGE;
	const unsigned p = hud_size_pct[size];
	g->size = size;
	g->pad_x = hud_sc(HUD_PAD_X, p);
	g->pad_top = hud_sc(HUD_PAD_TOP, p);
	g->pad_bot = hud_sc(HUD_PAD_BOT, p);
	g->radius = hud_sc(HUD_RADIUS, p);
	g->col_w = hud_sc(HUD_COL_W, p);
	g->col_gap = hud_sc(HUD_COL_GAP, p);
	g->w = 2 * g->pad_x + HUD_NCOLS * g->col_w + (HUD_NCOLS - 1) * g->col_gap;
	g->rule_h = hud_sc(HUD_RULE_H, p);
	g->rule_gap = hud_sc(HUD_RULE_GAP, p);
	g->group_line = (int)hud_styles[size][HUD_ST_GROUP].line;
	g->lead_line = (int)hud_styles[size][HUD_ST_LEAD].line;
	g->row_line = (int)hud_styles[size][HUD_ST_VALUE].line;
	g->line_gap = hud_sc(HUD_LINE_GAP, p);
	g->label_gap = hud_sc(HUD_LABEL_GAP, p);
	g->unit_gap = hud_sc(HUD_UNIT_GAP, p);
	g->tail_gap = hud_sc(HUD_TAIL_GAP, p);
	g->l1_gap = hud_sc(HUD_L1_GAP, p);
	g->name_y = g->pad_top + g->rule_h + g->rule_gap;
	g->lead_y = g->name_y + g->group_line + g->line_gap;
	g->rows_y = g->lead_y + g->lead_line + g->line_gap;
	g->row_step = g->row_line + g->line_gap;
	g->key_gap = hud_sc(HUD_KEY_GAP, p);
	g->key_y = g->rows_y + HUD_ROWS_3 * g->row_step - g->line_gap + g->key_gap;
	g->key_line = g->row_line;
	g->graph_gap = hud_sc(HUD_GRAPH_GAP, p);
	g->line_px = hud_sc(HUD_LINE_PX, p);
	g->graph_x = g->pad_x;
	g->graph_w = g->w - 2 * g->pad_x;
	g->graph_h = hud_sc(HUD_GRAPH_H, p);
	g->graph_y = g->key_y + g->key_line + g->graph_gap;
	g->h = g->graph_y + g->graph_h + g->pad_bot;
	g->h1 = g->pad_top + g->lead_line + g->pad_bot;
	g->h2 = g->rows_y + HUD_ROWS_2 * g->row_step - g->line_gap + g->pad_bot;
}

/* The HUD's rectangle on a w x hgt screen at a corner (hud_opacity.h enum hud_corner): HUD_W x HUD_H, Large's level 3
 * (every size's and level's plate fits in it), its outer edges HUD_X from the side and HUD_Y from the top or bottom;
 * the plate sits in its corner of it (hud_draw, hud_draw8), so the plate's own edges keep those margins at every size
 * and level. false: the screen is too small for it (no HUD). */
static inline bool hud_box(unsigned corner, unsigned w, unsigned hgt, unsigned *x, unsigned *y)
{
	if (w < HUD_X + HUD_W || hgt < HUD_Y + HUD_H)
		return false;
	corner = corner < HUD_NCORNERS ? corner : HUD_TOP_LEFT;
	*x = (corner & 1u) ? w - HUD_X - HUD_W : HUD_X;
	*y = (corner & 2u) ? hgt - HUD_Y - HUD_H : HUD_Y;
	return true;
}

/* Colours, straight RGBA in 0..1 */
#define hud_rgba cv_rgba
#define HUD_HEX CV_HEX
static const struct hud_rgba hud_glass = HUD_HEX(0x020A10u, 0.80f);   /* the plate: deep-trench at .80 */
static const struct hud_rgba hud_ink = HUD_HEX(0xEAF7F5u, 1.0f);      /* foam-ink */
static const struct hud_rgba hud_dim = HUD_HEX(0x93B7BAu, 1.0f);      /* tide-dim */
static const struct hud_rgba hud_late = HUD_HEX(0xF2726Bu, 1.0f);     /* hud-held-3: late */
static const struct hud_rgba hud_warn = HUD_HEX(0xF2B84Bu, 1.0f);     /* hud-held-2: near the limit */
static const struct hud_rgba hud_hue[HUD_NCOLS] = {
	HUD_HEX(0x7CC4F4u, 1.0f),       /* hud-frame */
	HUD_HEX(0xB4A2F6u, 1.0f),       /* hud-gpu-hue */
	HUD_HEX(0xE3CFA2u, 1.0f),       /* hud-heat */
};
static const struct hud_rgba hud_gpu = HUD_HEX(0xB4A2F6u, 0.38f);     /* the GPU time's area */
static const struct hud_rgba hud_ref = HUD_HEX(0xEAF7F5u, 0.18f);     /* the 33.3 ms reference */
static const char *const hud_col_names[HUD_NCOLS] = { "FRAME", "GPU", "HEAT" };

#define HUD_MAX_NUMS 16

struct hud_canvas {
	struct canvas cv;               /* over 'store'; its font (the HUD's table), the drawn glyphs' extent */
	float store[HUD_H * HUD_W][4];  /* premultiplied */
	int num_x0[HUD_MAX_NUMS];       /* each value's pen x, in drawing order */
	unsigned nnums;
	unsigned w, h;                  /* the plate drawn */
	unsigned ox, oy;                /* its top-left in the HUD_W x HUD_H rectangle (the corner's: 0, 0 at the top left) */
	struct hud_geom g;              /* the size drawn (hud_layout) */
	unsigned used;                  /* the table's styles drawn since hud_layout, a bit each (hud_test) */
	unsigned ctl;
	uint32_t panel8[HUD_H * HUD_W]; /* hud_draw8: the plate alone, ARGB8888 */
	unsigned panel_w, panel_h, panel_size;  /* its size (0: not drawn yet) and the size's geometry it was drawn at */
	unsigned opa;                   /* the model's opacity as last drawn, percent (hud_fade) */
};

/* The table's style of a role at the size drawn (HUD_DRAW_CTL_LARGE_TYPE, a control: Large's at every size). */
static inline unsigned hud_st(const struct hud_canvas *c, unsigned role)
{
	return hud_styles[(c->ctl & HUD_DRAW_CTL_LARGE_TYPE) ? HUD_SIZE_LARGE : c->g.size][role].style;
}

static inline int hud_tw(const struct hud_canvas *c, unsigned role, const char *s)
{
	return ui_text_width(c->cv.font, hud_st(c, role), s);
}

#define HUD_DEG "\xc2\xb0" "C"  /* U+00B0 C */

/* Level 1's temperature's x: after the widest "000 fps" and the gap. */
static inline int hud_l1_temp_x(const struct hud_canvas *c)
{
	return c->g.pad_x + hud_tw(c, HUD_ST_LEAD, "000") + c->g.unit_gap + hud_tw(c, HUD_ST_UNIT, "fps") + c->g.l1_gap;
}

/* The plate's size at a level (0 x 0: off), at the canvas's size (c->g). */
static inline void hud_panel_size(const struct hud_canvas *c, unsigned level, unsigned *w, unsigned *h)
{
	const struct hud_geom *g = &c->g;
	*w = level == HUD_OFF ? 0u
	   : level == HUD_FPS ? (unsigned)(hud_l1_temp_x(c) + hud_tw(c, HUD_ST_VALUE, "000") + g->unit_gap +
	                                   hud_tw(c, HUD_ST_UNIT, HUD_DEG) + g->pad_x)
	                      : (unsigned)g->w;
	*h = level == HUD_OFF ? 0u : level == HUD_FPS ? (unsigned)g->h1 : level == HUD_TIMES ? (unsigned)g->h2 : (unsigned)g->h;
}

/* Column i's left edge. */
static inline int hud_col_x(const struct hud_geom *g, unsigned i) { return g->pad_x + (int)i * (g->col_w + g->col_gap); }

/* A row's top (i from 0). */
static inline int hud_row_y(const struct hud_geom *g, unsigned i) { return g->rows_y + (int)i * g->row_step; }

static inline void hud_fill(struct hud_canvas *c, int x, int y, int w, int h, const struct hud_rgba *s)
{
	cv_fill(&c->cv, x, y, w, h, s);
}

static inline int hud_text(struct hud_canvas *c, unsigned role, int x, int baseline, const char *s,
                           const struct hud_rgba *col)
{
	const unsigned st = hud_st(c, role);
	c->used |= 1u << st;
	return cv_text(&c->cv, st, x, baseline, s, col);
}

static inline int hud_baseline(const struct hud_canvas *c, unsigned role, int y, int line)
{
	return cv_baseline(c->cv.font, hud_st(c, role), y, line);
}

#define HUD_NONE "--"   /* no data yet */

/* An item at x on a baseline: the label in Unit (NULL: none), the value in 'style' and 'col' (HUD_NONE
 * in tide-dim), then its unit in Unit (NULL: none). Returns the pen after the unit. */
static inline int hud_item(struct hud_canvas *c, int x, int baseline, const char *label, unsigned style, const char *v,
                           const char *unit, const struct hud_rgba *col)
{
	if (label)
		x = hud_text(c, HUD_ST_UNIT, x, baseline, label, &hud_dim) + c->g.label_gap;
	if (c->nnums < HUD_MAX_NUMS)
		c->num_x0[c->nnums++] = x;
	x = hud_text(c, style, x, baseline, v, strcmp(v, HUD_NONE) ? col : &hud_dim);
	if (unit)
		x = hud_text(c, HUD_ST_UNIT, x + c->g.unit_gap, baseline, unit, &hud_dim);
	return x;
}

/* milliseconds: one decimal below 1 s, whole ms up to 9999, then ">9999"; 0: no data */
static inline void hud_ms(char *o, size_t n, uint64_t ns)
{
	const double ms = ns / 1e6;
	if (!ns)
		snprintf(o, n, HUD_NONE);
	else if (ms < 999.95)
		snprintf(o, n, "%.1f", ms);
	else if (ms <= 9999.0)
		snprintf(o, n, "%.0f", ms);
	else
		snprintf(o, n, ">9999");
}

/* a count up to 999, then ">999" */
static inline void hud_count(char *o, size_t n, double v)
{
	if (v > 999.0)
		snprintf(o, n, ">999");
	else
		snprintf(o, n, "%.0f", v);
}

/* a reading: the number, or HUD_NONE */
static inline void hud_known(char *o, size_t n, bool known, long v)
{
	if (known)
		snprintf(o, n, "%ld", v);
	else
		snprintf(o, n, HUD_NONE);
}

/* The graph's min and max: over its samples, the newest HUD_GRAPH_SAMPLES bars, the live one
 * included; 0, 0 with none. */
static inline void hud_graph_range(const struct hud_model *m, uint64_t *lo, uint64_t *hi)
{
	const unsigned first = m->nbars > HUD_GRAPH_SAMPLES ? m->nbars - HUD_GRAPH_SAMPLES : 0u;
	*lo = *hi = 0;
	for (unsigned i = first; i < m->nbars; i++) {
		const uint64_t t = m->bar[i].screen_ns;
		*lo = i == first || t < *lo ? t : *lo;
		*hi = t > *hi ? t : *hi;
	}
}

/* Sample s's column: the x axis 0..HUD_GRAPH_SAMPLES over the graph's width, sample s at s. */
static inline int hud_graph_x(const struct hud_geom *g, unsigned s)
{
	return g->graph_x + (int)(s * (unsigned)g->graph_w / HUD_GRAPH_SAMPLES);
}

/* The scale's top in ms: the graph's largest sample, never under HUD_GRAPH_MS. */
static inline double hud_graph_top_ms(uint64_t hi)
{
	return hi / 1e6 > HUD_GRAPH_MS ? hi / 1e6 : HUD_GRAPH_MS;
}

/* A time's top row in the graph: 0 at the bottom, hud_graph_top_ms(hi) at the top.
 * HUD_DRAW_CTL_FIXED (a control): MangoHud's default, 0..50 ms with a time above it drawn at 49.9
 * (TransformForward_Custom), the plateau. */
static inline int hud_graph_y(const struct hud_geom *g, uint64_t ns, unsigned ctl, uint64_t hi)
{
	double ms = ns / 1e6, b = hud_graph_top_ms(hi);
	if (ctl & HUD_DRAW_CTL_FIXED) {
		b = HUD_GRAPH_MS;
		if (ms > HUD_GRAPH_MS)
			ms = HUD_GRAPH_MS - 0.1;
	}
	double u = ms / b;
	u = u < 0.0 ? 0.0 : u > 1.0 ? 1.0 : u;
	return g->graph_y + g->graph_h - g->line_px - (int)lround(u * (g->graph_h - g->line_px));
}

/* The layout for the model: the size's geometry, the plate's size and its place in the rectangle (the corner's:
 * right-aligned for the right corners, bottom-aligned for the bottom ones; HUD_DRAW_CTL_NO_ANCHOR, a control: always
 * at the top left). */
static inline void hud_layout(struct hud_canvas *c, const struct hud_model *m)
{
	c->nnums = 0;
	c->used = 0;
	hud_geom_of(&c->g, hud_size_of(m->size));
	hud_panel_size(c, m->level, &c->w, &c->h);
	const unsigned corner = (c->ctl & HUD_DRAW_CTL_NO_ANCHOR) || m->corner >= HUD_NCORNERS ? HUD_TOP_LEFT : m->corner;
	c->ox = (corner & 1u) ? HUD_W - c->w : 0u;
	c->oy = (corner & 2u) ? HUD_H - c->h : 0u;
}

static inline void hud_content(struct hud_canvas *c, const struct hud_model *m);

/* The whole HUD's rectangle (w x h from dst, ARGB8888 premultiplied, pitch in pixels) at pct percent: every channel
 * times pct / 100, rounded to nearest (0..255 stays 0..255; 100 and a value outside 1..99 leave it as it is). */
static inline void hud_fade(uint32_t *dst, unsigned pitch, unsigned w, unsigned h, unsigned pct)
{
	if (!pct || pct >= 100u)
		return;
	for (unsigned y = 0; y < h; y++) {
		uint32_t *row = dst + (size_t)y * pitch;
		for (unsigned x = 0; x < w; x++) {
			const uint32_t p = row[x];
			if (!p)
				continue;
			uint32_t o = 0;
			for (unsigned k = 0; k < 32; k += 8)
				o |= ((((p >> k) & 0xffu) * pct + 50u) / 100u) << k;
			row[x] = o;
		}
	}
}

static inline unsigned hud_opa_of(const struct hud_canvas *c, const struct hud_model *m)
{
	return (c->ctl & HUD_DRAW_CTL_NO_FADE) || !m->opacity ? 100u : m->opacity;
}

/* The whole HUD for the model into the float canvas (cleared first): the plate at its corner's place, the canvas the
 * rectangle from it to the far corner (c->ox, c->oy; hud_store places it); hud_store() applies the opacity. */
static inline void hud_draw(struct hud_canvas *c, const struct hud_model *m)
{
	c->opa = hud_opa_of(c, m);
	hud_layout(c, m);
	c->cv.px = c->store;
	c->cv.px8 = NULL;
	c->cv.w = HUD_W - c->ox;
	c->cv.h = HUD_H - c->oy;
	cv_clear(&c->cv);
	if (!c->h)
		return;
	cv_panel(&c->cv, 0, 0, c->w, c->h, (float)c->g.radius, &hud_glass, NULL);
	hud_content(c, m);
}

/* The canvas into an ARGB8888 buffer of HUD_W x HUD_H (premultiplied, the plane's), pitch in pixels: the plate at its
 * place, transparent around it. */
static inline void hud_store(const struct hud_canvas *c, uint32_t *dst, unsigned pitch)
{
	if (c->ox || c->oy)
		for (unsigned y = 0; y < HUD_H; y++)
			memset(dst + (size_t)y * pitch, 0, HUD_W * 4u);
	cv_store(&c->cv, dst + (size_t)c->oy * pitch + c->ox, pitch);
	hud_fade(dst, pitch, HUD_W, HUD_H, c->opa);
}

/* The whole HUD into dst (HUD_W x HUD_H, ARGB8888, pitch in pixels) with the kept plate and the
 * 8-bit mode: what the launcher draws on every title picture. */
static inline void hud_draw8(struct hud_canvas *c, const struct hud_model *m, uint32_t *dst, unsigned pitch)
{
	hud_layout(c, m);
	const unsigned w = c->w, h = c->h, ox = c->ox, oy = c->oy;
	if (!c->panel_w || ((c->panel_w != w || c->panel_h != h || c->panel_size != c->g.size) &&
	                    !(c->ctl & HUD_DRAW_CTL_STALE_PANEL))) {
		c->cv.px = c->store;
		c->cv.px8 = NULL;
		c->cv.w = HUD_W;
		c->cv.h = HUD_H;
		cv_clear(&c->cv);
		if (h)
			cv_panel(&c->cv, 0, 0, w, h, (float)c->g.radius, &hud_glass, NULL);
		cv_store(&c->cv, c->panel8, HUD_W);
		c->panel_w = w ? w : 1u;        /* 1: drawn, the empty plate of HUD_OFF */
		c->panel_h = h;
		c->panel_size = c->g.size;
	}
	for (unsigned y = 0; y < HUD_H; y++) {
		uint32_t *row = dst + (size_t)y * pitch;
		if (!ox && !oy) {
			memcpy(row, c->panel8 + (size_t)y * HUD_W, HUD_W * 4u);
			continue;
		}
		memset(row, 0, HUD_W * 4u);     /* the plate kept at the top left of panel8, transparent past it */
		if (y >= oy)
			memcpy(row + ox, c->panel8 + (size_t)(y - oy) * HUD_W, (HUD_W - ox) * 4u);
	}
	if (!h)
		return;
	c->cv.px8 = dst + (size_t)oy * pitch + ox;
	c->cv.pitch8 = pitch;
	c->cv.w = HUD_W - ox;
	c->cv.h = HUD_H - oy;
	cv_text_reset(&c->cv);
	hud_layout(c, m);
	hud_content(c, m);
	c->cv.px8 = NULL;
	c->opa = hud_opa_of(c, m);
	hud_fade(dst + (size_t)oy * pitch + ox, pitch, w, h, c->opa);   /* the plate's box: outside it the rectangle is transparent */
}

/* The trace (level 3): the caption, the GPU time's area, the reference, the line. */
static inline void hud_trace(struct hud_canvas *c, const struct hud_model *m, const struct hud_rgba *late_ink)
{
	char v[32], v2[32];
	const struct hud_geom *g = &c->g;
	const unsigned n = m->nbars < HUD_GRAPH_SAMPLES ? m->nbars : (unsigned)HUD_GRAPH_SAMPLES;
	const unsigned first = m->nbars - n;
	const unsigned s0 = HUD_GRAPH_SAMPLES - n;
	uint64_t lo = 0, hi = 0;
	hud_graph_range(m, &lo, &hi);

	/* the caption: what the trace is at the left; the vblanks late and the max at the right, the
	 * words tide-dim, the numbers foam-ink (coral while late: the count, and the max when the live
	 * sample is the max) */
	const int kb = hud_baseline(c, HUD_ST_UNIT, g->key_y, g->key_line);
	hud_text(c, HUD_ST_UNIT, g->pad_x, kb, "frame time, last 200", &hud_dim);
	const bool gr = m->nbars > 1;
	if (gr)
		hud_count(v, sizeof v, m->late_vblanks);
	else
		snprintf(v, sizeof v, HUD_NONE);
	hud_ms(v2, sizeof v2, hi);
	static const char late_w[] = " vbl late \xc2\xb7 max ", ms_w[] = " ms";
	const int cw = hud_tw(c, HUD_ST_UNIT, v) + hud_tw(c, HUD_ST_UNIT, late_w) + hud_tw(c, HUD_ST_UNIT, v2) +
	               hud_tw(c, HUD_ST_UNIT, ms_w);
	int kx = g->w - g->pad_x - cw;
	const bool live_max = late_ink && n && m->bar[m->nbars - 1].live && m->bar[m->nbars - 1].screen_ns == hi;
	kx = hud_text(c, HUD_ST_UNIT, kx, kb, v, !gr ? &hud_dim : late_ink && m->late_vblanks ? late_ink : &hud_ink);
	kx = hud_text(c, HUD_ST_UNIT, kx, kb, late_w, &hud_dim);
	kx = hud_text(c, HUD_ST_UNIT, kx, kb, v2, !hi ? &hud_dim : live_max ? late_ink : &hud_ink);
	hud_text(c, HUD_ST_UNIT, kx, kb, ms_w, &hud_dim);
	if (n < 2)
		return;                         /* a line needs two samples */

	/* the GPU time as an area under the line, on the line's scale (a GPU time above the top drawn
	 * at the top): column by column between two samples of known GPU time, from the joined height
	 * down to the graph's bottom; a sample of unknown GPU time leaves its two segments empty.
	 * HUD_DRAW_CTL_GPU_SCREEN (a control): the area under the screen time instead */
	const int gbot = g->graph_y + g->graph_h;
	int gx = 0, gy = 0;
	bool gprev = false;
	for (unsigned i = first; i < m->nbars; i++) {
		const struct hud_bar *b = &m->bar[i];
		const bool scr = (c->ctl & HUD_DRAW_CTL_GPU_SCREEN) != 0, known = scr || b->gpu_known;
		const int x = hud_graph_x(g, s0 + (i - first));
		const int y = known ? hud_graph_y(g, scr ? b->screen_ns : b->gpu_ns, c->ctl, hi) : 0;
		if (known && gprev)
			for (int cx = gx + 1; cx <= x; cx++) {
				const int yt = gy + (y - gy) * (cx - gx) / (x - gx);
				hud_fill(c, cx, yt, 1, gbot - yt, &hud_gpu);
			}
		else if (known)
			hud_fill(c, x, y, 1, gbot - y, &hud_gpu);
		gx = x;
		gy = y;
		gprev = known;
	}

	/* the reference at two vblanks of 60 Hz, 1 px, over the area and under the line */
	const int ry = hud_graph_y(g, (uint64_t)(HUD_REF_MS * 1e6), c->ctl, hi) + g->line_px - 1;
	hud_fill(c, g->graph_x, ry, g->graph_w, 1, &hud_ref);

	/* the line, the newest sample the last (the live one, when the picture on the screen is
	 * late, its segment in coral); joined column by column, line_px thick */
	int px = 0, py = 0;
	for (unsigned i = first; i < m->nbars; i++) {
		const int x = hud_graph_x(g, s0 + (i - first)), y = hud_graph_y(g, m->bar[i].screen_ns, c->ctl, hi);
		const struct hud_rgba *ink = late_ink && m->bar[i].live ? late_ink : &hud_hue[0];
		if (i == first)
			hud_fill(c, x, y, 1, g->line_px, ink);
		for (int cx = px + 1; i != first && cx <= x; cx++) {   /* each column: from the last one's y to its own */
			const int ya = py + (y - py) * (cx - 1 - px) / (x - px), yb = py + (y - py) * (cx - px) / (x - px);
			const int y0 = ya < yb ? ya : yb, y1 = ya < yb ? yb : ya;
			hud_fill(c, cx, y0, 1, y1 - y0 + g->line_px, ink);
		}
		px = x;
		py = y;
	}
}

/* Everything over the plate. */
static inline void hud_content(struct hud_canvas *c, const struct hud_model *m)
{
	char v[32];
	const struct hud_geom *g = &c->g;
	const struct hud_machine *mc = &m->mach;
	const bool any = m->any;                       /* a picture was ever seen */
	const bool plain = (c->ctl & HUD_DRAW_CTL_ONE_INK) != 0;
	const struct hud_rgba *late_ink = (m->late && !plain) ? &hud_late : NULL;
	const bool warn = !plain && ((c->ctl & HUD_DRAW_CTL_WARN_AT)
	                             ? mc->temp_known && mc->limit_known && hud_deg(mc->temp_mc) >= mc->limit_c
	                             : hud_heat_warn(mc));
	char fps[16], temp[16];
	if (any)
		hud_count(fps, sizeof fps, m->fps);
	else
		snprintf(fps, sizeof fps, HUD_NONE);
	hud_known(temp, sizeof temp, mc->temp_known, hud_deg(mc->temp_mc));

	if (m->level < HUD_TIMES) {
		/* level 1: the FPS, then the temperature at a fixed place after the widest "000 fps" */
		const int b = hud_baseline(c, HUD_ST_LEAD, g->pad_top, g->lead_line);
		const int end = hud_item(c, g->pad_x, b, NULL, HUD_ST_LEAD, fps, "fps", &hud_ink);
		const int tx = (c->ctl & HUD_DRAW_CTL_FLOW) ? end + g->l1_gap : hud_l1_temp_x(c);
		hud_item(c, tx, b, NULL, HUD_ST_VALUE, temp, HUD_DEG, warn ? &hud_warn : &hud_ink);
		return;
	}

	/* the columns' heads: the rule and the name in the group's hue */
	for (unsigned i = 0; i < HUD_NCOLS; i++) {
		const struct hud_rgba *hue = (c->ctl & HUD_DRAW_CTL_ONE_HUE) ? &hud_dim : &hud_hue[i];
		hud_fill(c, hud_col_x(g, i), g->pad_top, g->col_w, g->rule_h, hue);
		hud_text(c, HUD_ST_GROUP, hud_col_x(g, i), hud_baseline(c, HUD_ST_GROUP, g->name_y, g->group_line),
		         hud_col_names[i], hue);
	}
	const int lb = hud_baseline(c, HUD_ST_LEAD, g->lead_y, g->lead_line);
	int rb[HUD_ROWS_3];
	for (unsigned r = 0; r < HUD_ROWS_3; r++)
		rb[r] = hud_baseline(c, HUD_ST_VALUE, hud_row_y(g, r), g->row_line);
	const bool l3 = m->level >= HUD_GRAPH;
	const bool st = m->times.times > 0;

	/* FRAME: the FPS; the last screen time (coral while the picture on the screen is late: the time
	 * counting is the stall); the 1% low; level 3 the p99 */
	int x = hud_col_x(g, 0);
	hud_item(c, x, lb, NULL, HUD_ST_LEAD, fps, "fps", &hud_ink);
	hud_ms(v, sizeof v, m->last_ns);
	hud_item(c, x, rb[0], NULL, HUD_ST_VALUE, v, "ms", late_ink ? late_ink : &hud_ink);
	if (st)
		hud_count(v, sizeof v, m->times.low1_fps);
	else
		snprintf(v, sizeof v, HUD_NONE);
	hud_item(c, x, rb[1], "1% low", HUD_ST_VALUE, v, "fps", &hud_ink);
	if (l3) {
		hud_ms(v, sizeof v, st ? m->times.p99_ns : 0);
		hud_item(c, x, rb[2], "p99", HUD_ST_VALUE, v, "ms", &hud_ink);
	}

	/* GPU: GPU %; the applied clock and "limited"; the CUs; level 3 the latency p50 */
	x = hud_col_x(g, 1);
	hud_known(v, sizeof v, m->gpu_pct_known, (long)m->gpu_pct);
	hud_item(c, x, lb, NULL, HUD_ST_LEAD, v, "%", &hud_ink);
	hud_known(v, sizeof v, mc->clock_known, mc->clock_mhz);
	const int ce = hud_item(c, x, rb[0], NULL, HUD_ST_VALUE, v, "MHz", &hud_ink);
	if (mc->clock_known && mc->limited)
		hud_text(c, HUD_ST_UNIT, ce + g->tail_gap, rb[0], "limited", &hud_dim);
	hud_known(v, sizeof v, mc->cus_known, (long)mc->cus);
	hud_item(c, x, rb[1], NULL, HUD_ST_VALUE, v, "CU", &hud_ink);
	if (l3) {
		hud_ms(v, sizeof v, m->nbars > 1 ? m->latency_p50_ns : 0);
		hud_item(c, x, rb[2], "latency", HUD_ST_VALUE, v, "ms", &hud_ink);
	}

	/* HEAT: the temperature (amber near the user's limit); the limit */
	x = hud_col_x(g, 2);
	hud_item(c, x, lb, NULL, HUD_ST_LEAD, temp, HUD_DEG, warn ? &hud_warn : &hud_ink);
	hud_known(v, sizeof v, mc->limit_known, mc->limit_c);
	hud_item(c, x, rb[0], "limit", HUD_ST_VALUE, v, HUD_DEG, &hud_ink);

	if (l3)
		hud_trace(c, m, late_ink);
}

#endif
