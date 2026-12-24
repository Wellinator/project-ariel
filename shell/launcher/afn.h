/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher's glyph table (.afn), written offline by tools/fontc next to the
 * R8 atlas it describes (sdk/PROPOSAL-launcher.md, point 3). Little-endian, packed as declared:
 *
 *   struct afn_header
 *   then nsizes times: struct afn_size, then nglyphs x struct afn_glyph (code points ascending)
 *
 * The styles come in the order fontc was given them (tools/fontc/Makefile: DESIGN.md's four).
 *
 * Every metric is in whole pixels, so text drawn at whole-pixel pen positions maps the atlas
 * 1:1 (point 4). y grows downwards; a glyph's bitmap top-left is pen + (xoff, yoff), with the pen
 * on the baseline.
 */
#ifndef ARIEL_AFN_H
#define ARIEL_AFN_H

#include <stdint.h>

#define AFN_MAGIC    "AFN2"
#define AFN_VERSION  2u

struct afn_header {
	char     magic[4];        /* "AFN2" */
	uint32_t version;         /* AFN_VERSION */
	uint32_t atlas_w, atlas_h;
	uint32_t atlas_crc32;     /* CRC-32 (zlib's) of the linear atlas, atlas_w * atlas_h bytes */
	uint16_t white_x, white_y, white_w, white_h;   /* a block of 255 for solid rectangles */
	uint32_t nsizes;          /* the text styles, at most 12 (UI_MAX_SIZES) */
};

/* One text style: an em size in one font file. Version 2 added the weight and moved the font's
 * hash here from the header: two styles may share a size in two weights (DESIGN.md, Typography). */
struct afn_size {
	uint32_t px;              /* em size in pixels */
	uint32_t weight;          /* the font file's OS/2 usWeightClass (400 regular, 600 semibold) */
	int32_t  ascent, descent, line_gap;  /* rounded; descent is negative */
	uint32_t nglyphs;
	uint8_t  font_sha256[32]; /* the font file the glyphs were rasterized from */
};

struct afn_glyph {
	uint32_t cp;              /* Unicode code point */
	uint16_t x, y, w, h;      /* the bitmap in the atlas (w or h 0: nothing to draw) */
	int16_t  xoff, yoff;      /* bitmap top-left relative to the pen on the baseline */
	int16_t  advance;         /* pen step, rounded */
	int16_t  reserved;        /* 0 */
};

_Static_assert(sizeof(struct afn_header) == 32, "afn_header layout");
_Static_assert(sizeof(struct afn_size) == 56, "afn_size layout");
_Static_assert(sizeof(struct afn_glyph) == 20, "afn_glyph layout");

#endif /* ARIEL_AFN_H */
