// SPDX-License-Identifier: MIT
/*
 * Project Ariel - a reader of a font file's own tables for test_font_metrics.c and test_font_draw.c, independent of FreeType:
 * cmap (formats 4 and 12), head, hhea, hmtx, the boxes glyf keeps, and for CFF a Type 2 charstring
 * walker that collects the box of the points and, for test_font_draw.c, the path. Sources: the OpenType specification (the tables), Adobe
 * Technical Notes 5176 (CFF) and 5177 (Type 2 charstrings). For whole files known to be good: no bounds are checked.
 */
#ifndef TEST_FONT_TABLES_H
#define TEST_FONT_TABLES_H
#include <stdint.h>
#include <string.h>

struct cff_index { const uint8_t *at; unsigned count, off_size; const uint8_t *data, *end; };
struct tables {
	const uint8_t *file, *dir, *cmap, *glyf, *loca, *hmtx, *cff, *fdselect;
	unsigned upem, n_hmtx, long_loca;
	int ascent, descent, gap;       /* hhea's */
	struct cff_index chars, gsubrs, fds;
};
struct box { int any, x0, y0, x1, y1; };

static unsigned u16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static int s16(const uint8_t *p) { return (int16_t)u16(p); }
static uint32_t u32(const uint8_t *p) { return (uint32_t)u16(p) << 16 | u16(p + 2); }

static const uint8_t *table(const struct tables *t, const char *tag)
{
	for (unsigned i = 0; i < u16(t->dir + 4); i++)
		if (!memcmp(t->dir + 12 + 16 * i, tag, 4))
			return t->file + u32(t->dir + 12 + 16 * i + 8);
	return NULL;
}

static uint32_t cff_off(const uint8_t *p, unsigned size)
{
	uint32_t v = 0;
	while (size--)
		v = v << 8 | *p++;
	return v;
}
static struct cff_index cff_index(const uint8_t *p)
{
	struct cff_index x = { .at = p + 3, .count = u16(p), .off_size = p[2] };
	if (!x.count) {
		x.end = p + 2;
		return x;
	}
	x.data = x.at + (x.count + 1) * x.off_size - 1;
	x.end = x.data + cff_off(x.at + x.count * x.off_size, x.off_size);
	return x;
}
static const uint8_t *cff_item(const struct cff_index *x, unsigned i, const uint8_t **end)
{
	*end = x->data + cff_off(x->at + (i + 1) * x->off_size, x->off_size);
	return x->data + cff_off(x->at + i * x->off_size, x->off_size);
}
/* operand `n` of an operator in a DICT (escaped ones are 0xc00 | the second byte); integers only */
static int cff_dict(const uint8_t *p, const uint8_t *end, unsigned op, unsigned n, int absent)
{
	int v[48];
	unsigned c = 0;
	while (p < end) {
		unsigned b = *p++;
		if (b <= 21) {
			if (b == 12)
				b = 0xc00 | *p++;
			if (b == op)
				return v[n];
			c = 0;
		} else if (b == 28) {
			v[c++] = s16(p);
			p += 2;
		} else if (b == 29) {
			v[c++] = (int)u32(p);
			p += 4;
		} else if (b == 30) {
			v[c++] = 0;
			while ((*p & 15) != 15)
				p++;
			p++;
		} else if (b <= 246) {
			v[c++] = (int)b - 139;
		} else if (b <= 250) {
			v[c++] = ((int)b - 247) * 256 + *p++ + 108;
		} else {
			v[c++] = -((int)b - 251) * 256 - *p++ - 108;
		}
	}
	return absent;
}

/* Type 2: the points of the outline, control points included, as FreeType's box has them; each also in `path`, if there is one */
struct step { char is; double x, y; };  /* 0 a line to, 'm' a move to, 'c' one of a curve's three */
struct walk { const struct tables *t; struct cff_index subrs; double s[64], x, y; int n, stems, width_seen; double x0, y0, x1, y1; int any; char next; struct step *path; int steps; };
static void walk_point(struct walk *w, double dx, double dy)
{
	w->x += dx;
	w->y += dy;
	w->x0 = !w->any || w->x < w->x0 ? w->x : w->x0;
	w->x1 = !w->any || w->x > w->x1 ? w->x : w->x1;
	w->y0 = !w->any || w->y < w->y0 ? w->y : w->y0;
	w->y1 = !w->any || w->y > w->y1 ? w->y : w->y1;
	w->any = 1;
	if (w->path)
		w->path[w->steps++] = (struct step){ w->next, w->x, w->y };
	w->next = 0;
}
static void walk_curve(struct walk *w, double a, double b, double c, double d, double e, double f)
{
	w->next = 'c';
	walk_point(w, a, b);
	w->next = 'c';
	walk_point(w, c, d);
	w->next = 'c';
	walk_point(w, e, f);
}
static int walk_run(struct walk *w, const uint8_t *p, const uint8_t *end)  /* 1: endchar */
{
	double *s = w->s;
	while (p < end) {
		unsigned b = *p++;
		int n = w->n, i = 0;
		if (b == 28) {
			s[w->n++] = s16(p);
			p += 2;
			continue;
		}
		if (b >= 32) {
			if (b <= 246)
				s[w->n++] = (int)b - 139;
			else if (b <= 250)
				s[w->n++] = ((int)b - 247) * 256 + *p++ + 108;
			else if (b <= 254)
				s[w->n++] = -((int)b - 251) * 256 - *p++ - 108;
			else {
				s[w->n++] = (int32_t)u32(p) / 65536.0;
				p += 4;
			}
			continue;
		}
		if (b == 10 || b == 29) {
			const struct cff_index *x = b == 10 ? &w->subrs : &w->t->gsubrs;
			const uint8_t *e, *q = cff_item(x, (unsigned)((int)s[--w->n] + (x->count < 1240 ? 107 : x->count < 33900 ? 1131 : 32768)), &e);
			if (walk_run(w, q, e))
				return 1;
			continue;
		}
		if (b == 11)
			return 0;
		/* the first operator that clears the stack may have the width before its arguments */
		if (!w->width_seen && b != 12) {
			int odd = b == 1 || b == 3 || b == 18 || b == 23 || b == 19 || b == 20 ? n & 1 :
				b == 21 ? n > 2 : b == 4 || b == 22 ? n > 1 : b == 14 ? n > 0 : 0;
			w->width_seen = 1;
			i = odd;
		}
		switch (b) {
		case 1: case 3: case 18: case 23:
			w->stems += (n - i) / 2;
			break;
		case 19: case 20:
			w->stems += (n - i) / 2;
			p += (w->stems + 7) / 8;
			break;
		case 21: case 4: case 22:
			w->next = 'm';
			walk_point(w, b == 4 ? 0 : s[i], b == 22 ? 0 : b == 4 ? s[i] : s[i + 1]);
			break;
		case 5:
			for (; i + 1 < n; i += 2)
				walk_point(w, s[i], s[i + 1]);
			break;
		case 6: case 7:
			for (int h = b == 6; i < n; i++, h = !h)
				walk_point(w, h ? s[i] : 0, h ? 0 : s[i]);
			break;
		case 8: case 24:
			for (; i + 5 < n; i += 6)
				walk_curve(w, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]);
			if (b == 24)
				walk_point(w, s[i], s[i + 1]);
			break;
		case 25:
			for (; i + 7 < n; i += 2)
				walk_point(w, s[i], s[i + 1]);
			walk_curve(w, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]);
			break;
		case 26: {
			double d = 0;
			if ((n - i) & 1)
				d = s[i++];
			for (; i + 3 < n; i += 4, d = 0)
				walk_curve(w, d, s[i], s[i + 1], s[i + 2], 0, s[i + 3]);
			break;
		}
		case 27: {
			double d = 0;
			if ((n - i) & 1)
				d = s[i++];
			for (; i + 3 < n; i += 4, d = 0)
				walk_curve(w, s[i], d, s[i + 1], s[i + 2], s[i + 3], 0);
			break;
		}
		case 30: case 31:
			for (int h = b == 31; i + 3 < n; i += 4, h = !h) {
				double last = n - i == 5 ? s[i + 4] : 0;
				if (h)
					walk_curve(w, s[i], 0, s[i + 1], s[i + 2], last, s[i + 3]);
				else
					walk_curve(w, 0, s[i], s[i + 1], s[i + 2], s[i + 3], last);
			}
			break;
		case 12: {
			unsigned e = *p++;
			if (e == 34) {                  /* hflex */
				walk_curve(w, s[0], 0, s[1], s[2], s[3], 0);
				walk_curve(w, s[4], 0, s[5], -s[2], s[6], 0);
			} else if (e == 35) {           /* flex */
				walk_curve(w, s[0], s[1], s[2], s[3], s[4], s[5]);
				walk_curve(w, s[6], s[7], s[8], s[9], s[10], s[11]);
			} else if (e == 36) {           /* hflex1 */
				walk_curve(w, s[0], s[1], s[2], s[3], s[4], 0);
				walk_curve(w, s[5], 0, s[6], s[7], s[8], -(s[1] + s[3] + s[7]));
			} else if (e == 37) {           /* flex1 */
				double dx = s[0] + s[2] + s[4] + s[6] + s[8], dy = s[1] + s[3] + s[5] + s[7] + s[9];
				int across = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy);
				walk_curve(w, s[0], s[1], s[2], s[3], s[4], s[5]);
				walk_curve(w, s[6], s[7], s[8], s[9], across ? s[10] : -dx, across ? -dy : s[10]);
			}
			break;
		}
		case 14:
			return 1;
		}
		w->n = 0;
	}
	return 0;
}
static int down(double v) { int i = (int)v; return i > v ? i - 1 : i; }
static int up(double v) { return -down(-v); }

static unsigned cff_fd(const struct tables *t, unsigned glyph)
{
	const uint8_t *p = t->fdselect;
	if (!p[0])
		return p[1 + glyph];
	p += 3;                         /* format 3: ranges */
	while (u16(p + 3) <= glyph)
		p += 3;
	return p[2];
}

static void glyph_walk(const struct tables *t, unsigned glyph, struct walk *w)
{
	const uint8_t *end, *p = cff_item(&t->fds, cff_fd(t, glyph), &end);
	int size = cff_dict(p, end, 18, 0, 0), at = cff_dict(p, end, 18, 1, 0);
	int subrs = cff_dict(t->cff + at, t->cff + at + size, 19, 0, 0);
	w->t = t;
	if (subrs)
		w->subrs = cff_index(t->cff + at + subrs);
	p = cff_item(&t->chars, glyph, &end);
	walk_run(w, p, end);
}

static struct box glyph_box(const struct tables *t, unsigned glyph)
{
	struct box b = { 0 };
	if (t->glyf) {
		uint32_t at = t->long_loca ? u32(t->loca + 4 * glyph) : 2 * u16(t->loca + 2 * glyph);
		uint32_t end = t->long_loca ? u32(t->loca + 4 * glyph + 4) : 2 * u16(t->loca + 2 * glyph + 2);
		const uint8_t *g = t->glyf + at;
		if (at != end)
			b = (struct box){ 1, s16(g + 2), s16(g + 4), s16(g + 6), s16(g + 8) };
		return b;
	}
	struct walk w = { 0 };
	glyph_walk(t, glyph, &w);
	return w.any ? (struct box){ 1, down(w.x0), down(w.y0), up(w.x1), up(w.y1) } : b;
}

static struct tables tables(const uint8_t *file, unsigned face)
{
	struct tables t = { .file = file, .dir = file };
	if (!memcmp(file, "ttcf", 4))
		t.dir = file + u32(file + 12 + 4 * face);
	const uint8_t *hhea = table(&t, "hhea"), *cmap = table(&t, "cmap");
	t.upem = u16(table(&t, "head") + 18);
	t.long_loca = u16(table(&t, "head") + 50);
	t.ascent = s16(hhea + 4);
	t.descent = s16(hhea + 6);
	t.gap = s16(hhea + 8);
	t.n_hmtx = u16(hhea + 34);
	t.hmtx = table(&t, "hmtx");
	t.glyf = table(&t, "glyf");
	t.loca = table(&t, "loca");
	for (unsigned i = 0; i < u16(cmap + 2); i++) {
		const uint8_t *s = cmap + u32(cmap + 4 + 8 * i + 4);
		if (u16(s) == 12 || (u16(s) == 4 && !(t.cmap && u16(t.cmap) == 12)))
			t.cmap = s;
	}
	t.cff = table(&t, "CFF ");
	if (t.cff) {
		struct cff_index name = cff_index(t.cff + t.cff[2]), top = cff_index(name.end), strings = cff_index(top.end);
		const uint8_t *end, *d = cff_item(&top, 0, &end);
		t.gsubrs = cff_index(strings.end);
		t.chars = cff_index(t.cff + cff_dict(d, end, 17, 0, 0));
		t.fds = cff_index(t.cff + cff_dict(d, end, 0xc00 | 36, 0, 0));
		t.fdselect = t.cff + cff_dict(d, end, 0xc00 | 37, 0, 0);
	}
	return t;
}

static unsigned table_glyph(const struct tables *t, uint32_t code)
{
	const uint8_t *c = t->cmap;
	if (u16(c) == 12) {
		uint32_t a = 0, b = u32(c + 12);
		while (a < b) {
			uint32_t m = (a + b) / 2;
			const uint8_t *g = c + 16 + 12 * m;
			if (code < u32(g))
				b = m;
			else if (code > u32(g + 4))
				a = m + 1;
			else
				return u32(g + 8) + code - u32(g);
		}
		return 0;
	}
	unsigned n2 = u16(c + 6);       /* format 4, four arrays of n2 bytes */
	for (unsigned i = 0; i < n2 && code < 0x10000; i += 2) {
		if (u16(c + 14 + i) < code)
			continue;
		unsigned start = u16(c + 16 + n2 + i), delta = u16(c + 16 + 2 * n2 + i), range = u16(c + 16 + 3 * n2 + i);
		if (start > code)
			return 0;
		if (!range)
			return (code + delta) & 0xffff;
		unsigned g = u16(c + 16 + 3 * n2 + i + range + 2 * (code - start));
		return g ? (g + delta) & 0xffff : 0;
	}
	return 0;
}
static int table_advance(const struct tables *t, unsigned glyph)
{
	return (int)u16(t->hmtx + 4 * (glyph < t->n_hmtx ? glyph : t->n_hmtx - 1));
}
/* the left bearing: hmtx's, which is where a TrueType outline is put; the outline's own edge in CFF */
static int table_left(const struct tables *t, unsigned glyph, const struct box *b)
{
	if (!b->any)
		return 0;
	if (!t->glyf)
		return b->x0;
	return s16(glyph < t->n_hmtx ? t->hmtx + 4 * glyph + 2 : t->hmtx + 4 * t->n_hmtx + 2 * (glyph - t->n_hmtx));
}
#endif
