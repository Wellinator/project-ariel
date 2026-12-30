/* SPDX-License-Identifier: MIT */
/* Project Ariel - the game's files inside a community package (pkg_files.h). "S n" below: research/pkg-image-format.md,
 * section n. Hostile input throughout: every place is checked against the size of what holds it, sums are written as
 * differences, nothing recurses. What the lookups rely on is proved once, by one walk over the whole table at the open. */
#include "pkg_files.h"

#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#ifdef PKGF_CONTROLS
unsigned pkgf_controls;
uint64_t pkgf_work, pkgf_outer;
#define CONTROL(bit) (pkgf_controls & (bit))
#else
#define CONTROL(bit) 0
#endif

#define B          PKG_BLOCK
#define UNIT       0x40000u          /* 256 KiB: a PS5 block's largest size, and the modulus of its places */
#define LOW        (UNIT - 1)
#define HALF       KRAKEN_HALF
#define PFS_MAGIC  0x01332A0Bu
#define INODE      0xA8u             /* unsigned, 32-bit (S 8.2) */
#define PER_TABLE  (B / INODE)       /* 390: an inode never crosses a block */
#define PER_BLOCK  (B / 4)           /* pointers in an indirect block of the PS4 inner image */
#define EVERY      64u               /* records between two kept packed places */
#define PATH_LONGEST 1023u           /* kernel_file.c, PATH_MAX_PS5 */
#define SLOTS      4
#define NOWHERE    UINT64_MAX
#define UNIT_MOST  255u              /* records of the blocks that start in one unit (walk()) */
/* What an open may do before it gives up, Ariel's own bounds; no field of the file moves them, only a longer file.
 * WORK_FREE and the image's size: the bytes it unpacks and those it copies. The lists are read once, in the order they lie in, so a
 * folder of one block costs 128 KiB however well it packs: 16,000 of them fit in the constant.
 * OUTER_FREE and OUTER_EACH per block of the image: the outer blocks it reads, each one checked and, in most packages, decrypted whole,
 * the slow part. Reading in that order needs each once, or twice where two blocks share it. */
#define WORK_FREE  (UINT64_C(2) << 30)
#define OUTER_FREE 4096u
#define OUTER_EACH 4u

static const struct { const char *code, *verdict, *text; } whys[PKGF_WHYS] = {
#define PKGF_ROW_OF(name, code, verdict, text) { code, verdict, text },
	PKGF_REASONS(PKGF_ROW_OF)
};
const char *pkgf_why_code(enum pkgf_why w) { return whys[w].code; }
const char *pkgf_why_text(enum pkgf_why w) { return whys[w].text; }
const char *pkgf_why_verdict(const struct pkgf_err *e)
{
	return e->why == PKGF_OUTER ? pkg_why_verdict(e->outer.why) : whys[e->why].verdict;
}

static bool no(struct pkgf_err *e, enum pkgf_why why, uint64_t at)
{
	*e = (struct pkgf_err){ .why = why, .at = at };
	return false;
}

/* x86-64 only, as all of system/: little-endian fields are read as they are */
static uint16_t le16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t le32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t le64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

enum { E_FOLDER = 1, E_MAP = 2 };
struct ent {
	union {
		uint64_t at;                            /* a file: its place in the unpacked image; E_MAP: its row of map[] */
		struct { uint32_t first, count; };      /* a folder's names */
	};
	uint64_t size;
	uint32_t parent, name;                          /* name: its place in names[] */
	uint16_t path;                                  /* the length of its path from uroot */
	uint8_t len, flags;
};
struct repeat { uint64_t place; uint32_t rec, from; };

struct pkg_files {
	const struct pkg_image *im;
	uint64_t packed, total;            /* the sizes of pfs_image.dat and of what it unpacks to */
	/* PS5: the block table, as the file has it */
	uint8_t *groups, *rec;
	uint32_t nrec, units;
	uint64_t *mark;                    /* the packed place before every EVERY-th record */
	struct repeat *rep;                /* by record */
	uint32_t nrep;
	/* PS4 */
	uint64_t *offset;                  /* PFSC: total / B + 1 places */
	uint32_t (*map)[17];               /* the pointers of the files that are not one run of blocks */
	uint32_t nmap, map_room;
	/* the names */
	struct ent *ent;
	uint32_t *order;                   /* each folder's range sorted: folded name, then name */
	uint32_t nent, root;
	char *names;
	uint32_t nnames, names_room;
	struct pkg_files_counts n;
};

enum sort { STORED, PACKED, FILL, ZERO, REPEATED };     /* ZERO: PS4, a block of zeros; PS5, a gap */
struct span {                 /* one block */
	uint64_t start, place;     /* in the unpacked image; in pfs_image.dat */
	uint32_t size, packed, first;
	uint8_t kind[2];
	enum sort sort;
};
struct slot { uint8_t *b; uint64_t used; struct span s; };     /* s.place NOWHERE: empty */
struct pkg_files_reader {
	const struct pkg_files *f;
	struct pkg_reader *outer;
	struct kraken_scratch *kraken;
	z_stream z;
	bool z_ready;
	uint8_t *mem, *in;
	struct slot slot[SLOTS];
	uint64_t clock, work, outer_work;  /* the two: what is left of the open's bounds */
	uint64_t outer_last;               /* pfs_image.dat's block read last, which pkg_read still holds */
	struct span last;
	uint32_t *ptr[2], ptr_block[2];    /* PS4: the pointer blocks last used, [1] the double indirect one */
};

/* ---- the PS5 block table (S 8.7) ---- */

static uint64_t rec_lo(const struct pkg_files *f, uint32_t r) { return le64(f->rec + (uint64_t)r * 9); }
static uint8_t rec_hi(const struct pkg_files *f, uint32_t r) { return f->rec[(uint64_t)r * 9 + 8]; }
static bool is_position(uint64_t v) { return v >> 18 & 1; }
static uint32_t low(uint64_t v) { return v & LOW; }
static uint32_t unpacked_low(uint64_t v) { return v >> 20 & LOW; }
static uint64_t position(const struct pkg_files *f, uint32_t r)      /* the packed place of the block after it */
{
	return ((rec_lo(f, r) >> 50 | (uint64_t)rec_hi(f, r) << 14) << 18) | low(rec_lo(f, r + 1));
}
/* the first block record at or after unit u, u <= units */
static uint32_t unit_rec(const struct pkg_files *f, uint32_t u)
{
	const uint8_t *const g = f->groups + (uint64_t)(u / 8) * 10;
	return (le32(g) & 0xFFFFFF) + (u % 8 ? g[2 + u % 8] : 0);
}

/* Steps 2 to 7: the sort and sizes of block record r, not the last one, which is a block record too. false: of no known sort. */
static bool sizes(const struct pkg_files *f, uint32_t r, struct span *s)
{
	const uint64_t v = rec_lo(f, r), after = rec_lo(f, r + 1), next = is_position(after) ? rec_lo(f, r + 2) : after;
	const uint32_t size = ((unpacked_low(next) - unpacked_low(v) - 1) & LOW) + 1, packed = (low(after) - low(v)) & LOW;
	const bool two = size > HALF;
	const uint8_t a = v >> 55 & 7, b = v >> 58 & 7;
	const bool plain = a == 1 && b == two;
	s->size = size, s->packed = packed, s->first = (uint32_t)(v >> 38 & 0x1FFFF) + 1;
	s->kind[0] = a, s->kind[1] = b;
	if (plain && s->first == (two ? HALF : size) && (packed == size || (!packed && size == UNIT))) {
		s->sort = STORED;
		s->packed = CONTROL(PKGF_C_FULL_0) ? packed : size;
	} else if (!packed) {
		s->sort = REPEATED;
	} else if (plain && s->first == 8 && packed == (two ? 16 : 8)) {
		s->sort = FILL;                 /* one byte repeated, the one its 8 bytes name (S 8.7 step 5) */
	} else {
		s->sort = PACKED;
		return packed < size && (a & 4 || a == 1) && (two ? (b & 4 || b == 1) && s->first < packed : !b && s->first == packed);
	}
	return true;
}

static int by_place(const void *a, const void *b)
{
	const struct repeat *const x = a, *const y = b;
	return x->place != y->place ? (x->place < y->place ? -1 : 1) : x->rec < y->rec ? -1 : x->rec > y->rec;
}
static int by_rec(const void *a, const void *b)
{
	const struct repeat *const x = a, *const y = b;
	return x->rec < y->rec ? -1 : x->rec > y->rec;
}

/* Step 6: for each repeated block, the last block before it at the same packed place. That block says how to unpack: the repeat's
 * own kinds and first size are not looked at. Another unpacked size is refused: no source says what the rest would be. */
static bool repeats(struct pkg_files *f, struct pkgf_err *e)
{
	uint64_t place = 0;
	uint32_t *const last = calloc(f->nrep, sizeof *last);   /* by the first repeat of a place: the last block met there */
	if (!last)
		return no(e, PKGF_MEMORY, 0);
	qsort(f->rep, f->nrep, sizeof *f->rep, by_place);
	bool ok = true;
	for (uint32_t r = 0; ok && r + 1 < f->nrec; r++) {
		struct span s, t = { 0 };
		if (is_position(rec_lo(f, r))) {
			place = position(f, r);
			continue;
		}
		(void)sizes(f, r, &s);
		uint32_t a = 0, b = f->nrep;
		while (a < b) {
			const uint32_t m = a + (b - a) / 2;
			f->rep[m].place < place ? (a = m + 1) : (b = m);
		}
		if (s.sort != REPEATED) {
			if (a < f->nrep && f->rep[a].place == place)
				last[a] = r;            /* record 0 is a position: 0 is "none yet" */
			place += s.packed;
			continue;
		}
		const struct repeat want = { .place = place, .rec = r };
		struct repeat *const p = bsearch(&want, f->rep + a, f->nrep - a, sizeof want, by_place);    /* walk() put it there */
		p->from = last[a];
		if (p->from)
			(void)sizes(f, p->from, &t);
		if (s.size != t.size)                   /* or none was met: 0 */
			ok = no(e, PKGF_REPEAT, r);
	}
	free(last);
	qsort(f->rep, f->nrep, sizeof *f->rep, by_rec);
	return ok;
}

struct starts { const uint8_t *p; uint32_t n, i; };
static uint64_t start_at(const struct starts *s, uint32_t i) { return le32(s->p + 6 * (uint64_t)i) | (uint64_t)s->p[6 * (uint64_t)i + 4] << 32; }

/* at is an edge between blocks: the starts up to it must be edges too */
static bool edge(struct starts *s, uint64_t at, struct pkgf_err *e)
{
	while (s->i < s->n && start_at(s, s->i) == at)
		s->i++;
	return s->i == s->n || start_at(s, s->i) > at || no(e, PKGF_LAYOUT_STARTS, s->i);
}
/* The blocks end at `end` and go on at `at`, where the group table puts the next one: nothing between, or a gap (step 8) of whole
 * units, with a start where the blocks go on. A start inside it must be marked as a gap's, and whole units from its beginning. */
static bool hole(struct starts *s, uint64_t end, uint64_t at, struct pkgf_err *e)
{
	if (!edge(s, end, e))
		return false;
	if (end == at)
		return true;
	if ((at - end) % UNIT)
		return no(e, PKGF_GAP, end);
	for (; s->i < s->n && start_at(s, s->i) < at; s->i++)
		if (s->p[6 * (uint64_t)s->i + 5] != 0x40 || (start_at(s, s->i) - end) % UNIT)
			return no(e, PKGF_GAP, start_at(s, s->i));
	if (s->i == s->n || start_at(s, s->i) != at)
		return no(e, PKGF_GAP, end);
	return edge(s, at, e);
}

/* The walk of S 8.7 over every record. After it, for each unit: unit_rec() is the first block that starts in it, or a
 * later one; places rise; every block lies inside both images; what no block holds is a gap. find_ps5() relies on this.
 * A unit's records are bounded, so that what one read costs is too: each block may lie in outer blocks of its own. The group table counts
 * up to 255 records over the first seven units of a group, so no writer can rely on more; known ones put at most 32 in a unit. */
static bool walk(struct pkg_files *f, struct starts *st, struct pkgf_err *e)
{
	const uint32_t last = f->nrec - 1;
	uint64_t place = 0, end = 0, high = 0;
	uint32_t unit = 0, room = 0;
	if (!is_position(rec_lo(f, 0)))
		return no(e, PKGF_RECORD_ORDER, 0);
	if (is_position(rec_lo(f, last)))          /* sizes() reads past a position */
		return no(e, PKGF_RECORD_ORDER, last);
	for (uint32_t r = 0; r <= last; r++) {
		const uint64_t v = rec_lo(f, r);
		struct span s;
		if (r % EVERY == 0)
			f->mark[r / EVERY] = place;
		if (v >> 19 & 1 && r != last)           /* set in F5's last record, and there only */
			return no(e, PKGF_RECORD_FORM, r);
		if (is_position(v)) {
			if (is_position(rec_lo(f, r + 1)))
				return no(e, PKGF_RECORD_ORDER, r);
			if (v >> 48 & 3)
				return no(e, PKGF_LAYOUT_KEY, r);
			place = position(f, r);
			/* the 64 KiB number says the same once more; before the last record F5 has 0 there */
			if (r + 1 != last && (place >= f->packed || (v >> 20 & 0xFFFFFFF) != place / B))
				return no(e, PKGF_RECORD_PLACE, r);
			continue;
		}
		if (r == last)
			break;
		if (rec_hi(f, r) >> 4)
			return no(e, PKGF_SHUFFLED, r);
		if (v >> 61 || rec_hi(f, r) & 7)        /* the predictor */
			return no(e, PKGF_RECORD_FORM, r);
		if (r == 1 && unit_rec(f, 0) != 1)
			return no(e, PKGF_LAYOUT_GROUPS, 0);
		while (unit + 1 < f->units && unit_rec(f, unit + 1) <= r)
			if (unit_rec(f, ++unit) != r)
				return no(e, PKGF_LAYOUT_GROUPS, unit);
		if (r - unit_rec(f, unit) >= UNIT_MOST)
			return no(e, PKGF_UNIT_BLOCKS, unit);
		s.start = (uint64_t)unit * UNIT + unpacked_low(v);
		if (s.start < end)
			return no(e, PKGF_LAYOUT_GROUPS, unit);
		if (!hole(st, end, s.start, e))
			return false;
		if (!sizes(f, r, &s) || (rec_hi(f, r) & 8 && s.sort != STORED))      /* bit 67: "stored", from one writer */
			return no(e, PKGF_BLOCK_SIZES, r);
		if (s.start >= f->total || s.size > f->total - s.start)
			return no(e, PKGF_TOTAL, r);
		if (place > f->packed || s.packed > f->packed - place)
			return no(e, PKGF_RECORD_PLACE, r);
		if (s.sort == REPEATED) {
			if (f->nrep == room) {
				room = room ? room * 2 : 64;
				struct repeat *const p = realloc(f->rep, room * sizeof *p);
				if (!p)
					return no(e, PKGF_MEMORY, 0);
				f->rep = p;
			}
			f->rep[f->nrep++] = (struct repeat){ .place = place, .rec = r };
			f->n.repeated++;
		} else {
			s.sort == STORED ? f->n.stored++ : s.sort == FILL ? f->n.fill++ : f->n.packed++;
			f->n.back += place < high;
		}
		end = s.start + s.size;
		place += s.packed;
		high = place > high ? place : high;
	}
	if (unpacked_low(rec_lo(f, last)) != (f->total & LOW))
		return no(e, PKGF_TOTAL, last);
	if (!hole(st, end, f->total, e))
		return false;
	if (st->i != st->n)
		return no(e, PKGF_LAYOUT_STARTS, st->i);
	while (unit < f->units)
		if (unit_rec(f, ++unit) != last)
			return no(e, PKGF_LAYOUT_GROUPS, unit);
	return !f->nrep || repeats(f, e);
}

/* n bytes of an outer file into memory of its own; the file is known to hold them */
static bool outer(struct pkg_reader *rd, uint32_t ent, uint64_t at, void *p, size_t n, struct pkgf_err *e)
{
	struct pkg_err o;
	const int64_t got = pkg_read(rd, ent, at, p, n, &o);
	if (got == (int64_t)n)
		return true;
	no(e, got < 0 ? PKGF_OUTER : PKGF_LAYOUT_SIZE, at);
	e->outer = o;
	return false;
}

static bool layout(struct pkg_files *f, struct pkg_reader *rd, uint64_t *super, struct pkgf_err *e)
{
	const struct pkg_image *const im = f->im;
	uint8_t h[16], tail[7 + 12];
	uint32_t t = 0;
	for (uint32_t i = 1; i < im->nent; i++)
		if (!im->ent[i].folder && im->ent[i].parent == im->ent[im->data].parent && !strcmp(im->ent[i].name, "naps_pkg_layout.dat"))
			t = i;
	if (!t)
		return no(e, PKGF_NO_LAYOUT, 0);
	const uint64_t size = im->ent[t].size;
	if (size < sizeof h)
		return no(e, PKGF_LAYOUT_SIZE, size);
	if (!outer(rd, t, 0, h, sizeof h, e))
		return false;
	const uint64_t a = le64(h), b = le64(h + 8);
	struct starts st = { .n = (uint32_t)(a & 0xFFFFFF) + 1 };
	f->units = a >> 32 & 0xFFFFFF;
	f->nrec = (uint32_t)(b >> 24 & 0xFFFFFF) + 2;
	if ((a >> 24 & 3) != 2 || a >> 56 || b >> 48)          /* 2: Kraken */
		return no(e, PKGF_LAYOUT_FORM, 0);
	if (a >> 26 & 3)
		return no(e, PKGF_LAYOUT_KEY, 0);
	if ((b & 0xFFFFFF) != (f->packed + B - 1) / B)
		return no(e, PKGF_LAYOUT_PACKED, b & 0xFFFFFF);
	/* no part is over 2^28 bytes: no sum here can wrap */
	const uint64_t starts = 16 + 8 * (b & 0xFFFFFF) + 8 * (a >> 28 & 15), groups = starts + 6 * (uint64_t)st.n,
	               ngroup = (f->units + 8u) >> 3, recs = (groups + 10 * ngroup + 7) & ~UINT64_C(7), end = recs + 9 * (uint64_t)f->nrec;
	/* zeros after the last record: up to a multiple of 8, then 0, 8 or 12 more [PPT]; 8 in every file seen.
	 * Any number up to that is taken, and must be zeros (below) */
	if (size < end || size - end > ((8 - end % 8) & 7) + 12)
		return no(e, PKGF_LAYOUT_SIZE, end);
	if (st.n < 2)
		return no(e, PKGF_LAYOUT_STARTS, st.n);
	if (!outer(rd, t, end, tail, (size_t)(size - end), e))
		return false;
	for (uint32_t i = 0; i < size - end; i++)
		if (tail[i])
			return no(e, PKGF_LAYOUT_SIZE, end + i);
	uint8_t *const s = malloc(6 * (size_t)st.n);
	f->groups = malloc(10 * ngroup);
	f->rec = malloc(9 * (size_t)f->nrec);
	f->mark = malloc((f->nrec / EVERY + 1) * sizeof *f->mark);
	bool ok = false;
	if (!s || !f->groups || !f->rec || !f->mark) {
		no(e, PKGF_MEMORY, 0);
		goto out;
	}
	st.p = s;
	if (!outer(rd, t, starts, s, 6 * (size_t)st.n, e) || !outer(rd, t, groups, f->groups, 10 * ngroup, e) ||
	    !outer(rd, t, recs, f->rec, 9 * (size_t)f->nrec, e))
		goto out;
	for (uint32_t i = 0; i < st.n; i++)
		if ((s[6 * (size_t)i + 5] & ~0x40) || start_at(&st, i) < (i ? start_at(&st, i - 1) : 0) || (!i && start_at(&st, 0))) {
			no(e, PKGF_LAYOUT_STARTS, i);
			goto out;
		}
	*super = start_at(&st, st.n - 2);
	f->total = start_at(&st, st.n - 1);
	if (!f->total || (f->total + UNIT - 1) / UNIT != f->units) {
		no(e, PKGF_TOTAL, f->total);
		goto out;
	}
	f->n.memory += 10 * ngroup + 9 * (uint64_t)f->nrec + 8 * (uint64_t)(f->nrec / EVERY + 1);
	ok = walk(f, &st, e);
	f->n.memory += f->nrep * sizeof *f->rep;
out:
	free(s);
	return ok;
}

/* The block that holds byte x of the unpacked image, x < total; or, in a gap, ZERO from x to where the unit or the gap ends
 * (the last unit may end past the image: no read asks for more than total). */
static void find_ps5(const struct pkg_files *f, uint64_t x, struct span *s)
{
	uint32_t unit = (uint32_t)(x / UNIT), r = 0;
	const uint32_t from = unit_rec(f, unit), to = unit_rec(f, unit + 1);
	uint32_t a = from;
	for (uint32_t b = to; a < b;) {         /* the last block of the unit that starts at or before x */
		const uint32_t m = a + (b - a) / 2, k = m + is_position(rec_lo(f, m));
		if (k < b && unpacked_low(rec_lo(f, k)) <= (x & LOW))
			r = k, a = k + 1;
		else
			b = m;
	}
	uint64_t end = (uint64_t)(unit + 1) * UNIT;
	a += is_position(rec_lo(f, a));         /* the block after it: record `to` is never a position */
	if (a < to)
		end = (uint64_t)unit * UNIT + unpacked_low(rec_lo(f, a));
	if (!r && unit && from > 1) {   /* then the block before, which can only start one unit earlier: none is longer than a unit */
		r = from - 1 - is_position(rec_lo(f, from - 1));
		if (unit_rec(f, --unit) > r)
			r = 0;
	}
	if (r) {
		(void)sizes(f, r, s);
		s->start = (uint64_t)unit * UNIT + unpacked_low(rec_lo(f, r));
	}
	if (!r || x - s->start >= s->size) {
		*s = (struct span){ .start = x, .size = (uint32_t)(end - x), .sort = ZERO };
		return;
	}
	s->place = f->mark[r / EVERY];
	for (uint32_t i = r - r % EVERY; i < r; i++) {
		struct span t;
		if (is_position(rec_lo(f, i))) {
			s->place = position(f, i);
		} else {
			(void)sizes(f, i, &t);
			s->place += t.packed;
		}
	}
	if (s->sort == REPEATED) {
		const struct repeat want = { .rec = r }, *const p = bsearch(&want, f->rep, f->nrep, sizeof want, by_rec);
		const uint64_t start = s->start;
		(void)sizes(f, p->from, s);             /* walk() found one for each */
		s->start = start, s->place = p->place;
	}
}

/* ---- the PS4 block table (S 8.6) ---- */

static bool pfsc(struct pkg_files *f, struct pkg_reader *rd, struct pkgf_err *e)
{
	uint8_t h[0x30];
	if (f->packed < sizeof h)
		return no(e, PKGF_PFSC_FORM, f->packed);
	if (!outer(rd, f->im->data, 0, h, sizeof h, e))
		return false;
	const uint32_t version = le32(h + 8);
	const uint64_t table = le64(h + 0x18), data = le64(h + 0x20), n = le64(h + 0x28) / B;
	f->total = le64(h + 0x28);
	if (memcmp(h, "PFSC", 4) || (version != 6 && version != 2) || le32(h + 0xC) != B || le64(h + 0x10) != B)
		return no(e, PKGF_PFSC_FORM, version);
	if (!n || f->total % B)
		return no(e, PKGF_PFSC_TABLE, f->total);
	if (table < sizeof h || data > f->packed || table > data || n >= (data - table) / 8)
		return no(e, PKGF_PFSC_TABLE, table);
	if (n >= UINT32_MAX)
		return no(e, PKGF_PFSC_TABLE, n);
	if (!(f->offset = malloc((n + 1) * 8)))
		return no(e, PKGF_MEMORY, 0);
	if (!outer(rd, f->im->data, table, f->offset, (n + 1) * 8, e))
		return false;
	if (f->offset[0] != data || f->offset[n] > f->packed)
		return no(e, PKGF_PFSC_TABLE, f->offset[n]);
	for (uint64_t i = 0; i < n; i++) {
		if (f->offset[i + 1] <= f->offset[i])
			return no(e, PKGF_PFSC_TABLE, i);
		const uint64_t len = f->offset[i + 1] - f->offset[i];
		len == B ? f->n.stored++ : len < B ? f->n.packed++ : f->n.zero++;
	}
	f->n.memory += (n + 1) * 8;
	return true;
}

static void find_ps4(const struct pkg_files *f, uint64_t x, struct span *s)
{
	const uint64_t k = x / B, len = f->offset[k + 1] - f->offset[k];
	*s = (struct span){ .start = k * B, .place = f->offset[k], .size = B, .packed = len < B ? (uint32_t)len : B,
	                    .sort = len == B ? STORED : len < B ? PACKED : ZERO };
}

/* ---- reading the unpacked image ---- */

static bool work(struct pkg_files_reader *rd, uint64_t n, struct pkgf_err *e)
{
	if (n > rd->work)
		return no(e, PKGF_WORK, n);
	if (rd->work != UINT64_MAX)
		rd->work -= n;
	return true;
}

/* the outer blocks of n bytes of pfs_image.dat from `at` */
static bool outer_work(struct pkg_files_reader *rd, uint64_t at, uint64_t n, struct pkgf_err *e)
{
	const uint64_t first = at / B, last = (at + n - 1) / B, blocks = last - first + (first != rd->outer_last);
	rd->outer_last = last;
	if (blocks > rd->outer_work)
		return no(e, PKGF_WORK, at);
	if (rd->outer_work != UINT64_MAX)
		rd->outer_work -= blocks;
	return true;
}

static bool inflate_block(struct pkg_files_reader *rd, const struct span *s, uint8_t *out)
{
	z_stream *const z = &rd->z;
	if (inflateReset(z) != Z_OK)
		return false;
	z->next_in = rd->in, z->avail_in = s->packed;
	z->next_out = out, z->avail_out = B;
	return inflate(z, Z_FINISH) == Z_STREAM_END && !z->avail_out && !z->avail_in;
}

/* the block unpacked, in a slot of the cache */
static const uint8_t *unpacked(struct pkg_files_reader *rd, const struct span *s, struct pkgf_err *e)
{
	const struct pkg_files *const f = rd->f;
	struct slot *old = &rd->slot[0];
	for (int i = 0; i < SLOTS; i++) {
		struct slot *const c = &rd->slot[i];
		if (c->s.place == s->place && c->s.size == s->size && c->s.packed == s->packed && c->s.first == s->first &&
		    !memcmp(c->s.kind, s->kind, 2)) {       /* not the start: repeats share one */
			c->used = ++rd->clock;
			return c->b;
		}
		if (c->used < old->used)
			old = c;
	}
	if (!work(rd, s->size, e) || !outer_work(rd, s->place, s->packed, e))
		return NULL;
	old->s.place = NOWHERE;
	if (!outer(rd->outer, f->im->data, s->place, rd->in, s->packed, e))
		return NULL;
	if (f->im->ps5) {
		const struct kraken_block k = { rd->in, s->packed, s->size, s->first, { s->kind[0], s->kind[1] } };
		const enum kraken_why why = kraken_unpack(rd->kraken, &k, old->b, UNIT);
		if (why) {
			no(e, PKGF_KRAKEN, s->start);
			e->kraken = why;
			return NULL;
		}
		if (s->sort == FILL && CONTROL(PKGF_C_FILL_ZERO))
			memset(old->b, 0, s->size);
	} else if (!inflate_block(rd, s, old->b)) {
		no(e, PKGF_ZLIB, s->start);
		return NULL;
	}
	old->s = *s, old->used = ++rd->clock;
	return old->b;
}

/* n bytes from x; x + n <= total */
static bool image_read(struct pkg_files_reader *rd, uint64_t x, uint8_t *out, uint64_t n, struct pkgf_err *e)
{
	const struct pkg_files *const f = rd->f;
	struct span *const s = &rd->last;
	while (n) {
		if (x < s->start || x - s->start >= s->size) {
			struct span t;
			f->im->ps5 ? find_ps5(f, x, &t) : find_ps4(f, x, &t);
			*s = t;
		}
		const uint64_t in = x - s->start, part = n < s->size - in ? n : s->size - in;
		if (!work(rd, part, e))
			return false;
		if (s->sort == ZERO) {
			memset(out, 0, part);
		} else if (s->sort == STORED) {
			if (!outer_work(rd, s->place + in, part, e) || !outer(rd->outer, f->im->data, s->place + in, out, part, e))
				return false;
		} else {
			const uint8_t *const b = unpacked(rd, s, e);
			if (!b)
				return false;
			memcpy(out, b + in, part);
		}
		x += part, out += part, n -= part;
	}
	return true;
}

/* one pointer of a PS4 file's indirect block, which stays in the reader (level 1: the double indirect one) */
static bool pointer(struct pkg_files_reader *rd, int level, uint32_t block, uint32_t i, uint32_t *to, struct pkgf_err *e)
{
	if (block >= rd->f->total / B)
		return no(e, PKGF_BLOCK_NUMBER, block);
	if (rd->ptr_block[level] != block) {
		rd->ptr_block[level] = UINT32_MAX;
		if (!image_read(rd, (uint64_t)block * B, (uint8_t *)rd->ptr[level], B, e))
			return false;
		rd->ptr_block[level] = block;
	}
	*to = rd->ptr[level][i];
	return true;
}

/* n bytes of a file or folder from off; off + n <= its size */
static bool ent_read(struct pkg_files_reader *rd, const struct ent *t, uint64_t at, uint64_t off, uint8_t *out, uint64_t n, struct pkgf_err *e)
{
	if (!(t->flags & E_MAP))
		return image_read(rd, at + off, out, n, e);
	const uint32_t *const map = rd->f->map[at];
	while (n) {
		uint32_t k = (uint32_t)(off / B), block = 0;
		const uint64_t in = off % B, part = n < B - in ? n : B - in;
		if (k < 12) {
			block = map[k];
		} else if ((k -= 12) < PER_BLOCK) {
			if (!pointer(rd, 0, map[12], k, &block, e))
				return false;
		} else {
			k -= PER_BLOCK;
			if (!pointer(rd, 1, map[13], k / PER_BLOCK, &block, e) || !pointer(rd, 0, block, k % PER_BLOCK, &block, e))
				return false;
		}
		if (block >= rd->f->total / B)
			return no(e, PKGF_BLOCK_NUMBER, block);
		if (!image_read(rd, (uint64_t)block * B + in, out, part, e))
			return false;
		off += part, out += part, n -= part;
	}
	return true;
}

/* ---- the inner image's inodes and folders (S 8.2 to 8.4) ---- */

struct dir {                      /* a folder's inode and, in row[], its names */
	struct ent t;
	uint64_t place, at;        /* at: what the reason is about */
	uint32_t inode, first, count;
	enum pkgf_why why;         /* its rows are not valid: told when something names the folder */
};
struct row { uint32_t inode, name; uint8_t len; bool folder; };
struct key { uint64_t word; uint32_t e; };
struct open {
	struct pkg_files *f;
	struct pkg_files_reader *rd;
	uint8_t *table, *seen;             /* the inode table; one bit per inode already named */
	uint32_t inodes;
	uint64_t claimed;
	struct dir *dir;
	uint32_t *dir_of;                  /* by inode: 1 + its place in dir[]; 0 is none */
	struct row *row;
	struct key *key;
	uint32_t ndir, dir_room, nrow, row_room;
};

static void *grow(void *p, uint32_t *room, uint32_t need, size_t each)
{
	if (need <= *room)
		return p;
	const uint32_t to = need > UINT32_MAX / 2 ? UINT32_MAX : need * 2 + 64;
	void *const q = realloc(p, to * each);
	if (q)
		*room = to;
	return q;
}

static const uint8_t *inode(const struct open *o, uint32_t n)
{
	return o->table + (CONTROL(PKGF_C_CROSS) ? (uint64_t)n * INODE : (uint64_t)(n / PER_TABLE) * B + n % PER_TABLE * INODE);
}

/* where inode n's bytes are */
static bool node(struct open *o, uint32_t n, bool folder, struct ent *t, struct pkgf_err *e)
{
	struct pkg_files *const f = o->f;
	const uint8_t *const i = inode(o, n);
	const uint16_t kind = le16(i) & 0xF000;
	if (kind != (folder ? 0x4000 : 0x8000))
		return no(e, PKGF_INODE_MODE, n);
	if (le32(i + 4) & 1)
		return no(e, PKGF_INODE_FORM, n);
	t->flags = folder ? E_FOLDER : 0;
	t->size = le64(i + 8);
	if (f->im->ps5) {                          /* +0x60 is a place in bytes; files are contiguous (S 8.7) */
		t->at = le64(i + 0x60);
		if (t->size > f->total || t->at > f->total - t->size)
			return no(e, PKGF_INODE_SIZE, n);
	} else {
		const uint32_t blocks = le32(i + 0x60), all = (uint32_t)(f->total / B);
		uint32_t p[17];
		memcpy(p, i + 0x64, sizeof p);
		if (blocks > all || t->size > (uint64_t)blocks * B || blocks > 12u + PER_BLOCK + PER_BLOCK * PER_BLOCK)
			return no(e, PKGF_INODE_SIZE, n);
		bool run = blocks < 2 || p[1] == UINT32_MAX;
		if (!run && blocks <= 12) {
			run = true;
			for (uint32_t k = 1; k < blocks; k++)
				run = run && p[k] == p[0] + k;
		}
		if (!blocks) {
			t->at = 0;
		} else if (run) {
			if (p[0] >= all || blocks > all - p[0])
				return no(e, PKGF_BLOCK_NUMBER, p[0]);
			t->at = (uint64_t)p[0] * B;
		} else {
			void *const m = grow(f->map, &f->map_room, f->nmap + 1, sizeof *f->map);
			if (!m)
				return no(e, PKGF_MEMORY, 0);
			f->map = m;
			memcpy(f->map[f->nmap], p, sizeof p);
			t->at = f->nmap++;
			t->flags |= E_MAP;
		}
	}
	return true;
}

/* one name of folder `parent`, in ent[]: a folder's `first` is its place in dir[] until its own names are added */
static bool add(struct open *o, uint32_t parent, const struct row *r, struct pkgf_err *e)
{
	struct pkg_files *const f = o->f;
	const uint32_t n = r->inode;
	struct ent t = { 0 };
	if (n >= o->inodes)
		return no(e, PKGF_INODE_NUMBER, n);
	if (o->seen[n / 8] >> n % 8 & 1)           /* a folder met twice is a loop; a file, Ariel's own bound (pkg_image.c) */
		return no(e, PKGF_TWICE, n);
	o->seen[n / 8] |= (uint8_t)(1u << n % 8);
	if (r->folder && o->dir_of[n])
		t = o->dir[o->dir_of[n] - 1].t;
	else if (!node(o, n, r->folder, &t, e))    /* a folder here is one lists() left out: this refuses it */
		return false;
	const uint64_t claim = CONTROL(PKGF_C_NO_CLAIM) ? 0 : f->im->ps5 ? t.size : (uint64_t)le32(inode(o, n) + 0x60) * B;
	if (claim > f->total - o->claimed)         /* a byte belongs to one inode: pointers that repeat are no more content */
		return no(e, PKGF_CLAIM, n);
	o->claimed += claim;
	const uint32_t path = parent ? f->ent[parent].path + 1u + r->len : 0;
	if (path > PATH_LONGEST)
		return no(e, PKGF_PATH, n);
	t.parent = parent, t.name = r->name, t.len = r->len, t.path = (uint16_t)path;
	if (r->folder)
		t.first = o->dir_of[n] - 1, t.count = 0;
	r->folder ? f->n.folders++ : f->n.files++;
	f->ent[f->nent++] = t;
	return true;
}

/* the rows of one block of a folder, to row[]; size: how much of the block the folder has */
static bool rows(struct open *o, uint32_t folder, const uint8_t *b, uint32_t size, struct pkgf_err *e)
{
	struct pkg_files *const f = o->f;
	for (uint32_t at = 0; at < size;) {
		const uint8_t *const r = b + at;
		const uint32_t left = size - at;
		if (left < 16) {                /* no room for a row: only zeros may be here */
			for (uint32_t i = 0; i < left; i++)
				if (r[i])
					return no(e, PKGF_ROW, folder);
			return true;
		}
		const uint32_t n = le32(r), type = le32(r + 4), len = le32(r + 8), row = le32(r + 12);
		if (!row)
			return true;            /* ends this block, not the folder */
		const uint32_t need = (len + 17 + 7) & ~7u;
		/* the last row takes what is left of its block when that is too little for a row's 16 bytes (observed: title Q, 64 for 56) */
		const bool fills = row == left && row > need && row - need < 16;
		if (len > left || (row != need && !fills) || row > left || type < 2 || type > 5)
			return no(e, PKGF_ROW, folder);
		const uint8_t *const name = r + 16;
		if (type <= 3) {
			if (!len || len > PKG_NAME_MAX || memchr(name, 0, len) || memchr(name, '/', len) ||
			    (name[0] == '.' && (len == 1 || (len == 2 && name[1] == '.'))))
				return no(e, PKGF_ROW_NAME, n);
			if (o->nrow == o->inodes)       /* more names than inodes: one has two, and memory is asked for each */
				return no(e, PKGF_TWICE, n);
			void *p = grow(o->row, &o->row_room, o->nrow + 1, sizeof *o->row);
			if (!p)
				return no(e, PKGF_MEMORY, 0);
			o->row = p;
			if (f->nnames > UINT32_MAX - len - 1 || !(p = grow(f->names, &f->names_room, f->nnames + len + 1, 1)))
				return no(e, PKGF_MEMORY, 0);
			f->names = p;
			memcpy(f->names + f->nnames, name, len);
			f->names[f->nnames + len] = 0;
			o->row[o->nrow++] = (struct row){ n, f->nnames, (uint8_t)len, type == 3 };
			f->nnames += len + 1;
		}
		at += row;
	}
	return true;
}

static int by_dir_place(const void *a, const void *b)
{
	const struct dir *const x = a, *const y = b;
	return x->place != y->place ? (x->place < y->place ? -1 : 1) : x->inode < y->inode ? -1 : x->inode > y->inode;
}

/* The rows of every folder of the inode table, in the order the folders lie in the image: each packed block, which holds
 * several, is then unpacked once, whatever the tree's shape. */
static bool lists(struct open *o, struct pkgf_err *e)
{
	struct pkg_files *const f = o->f;
	uint8_t *const b = malloc(B);
	bool ok = false;
	if (!b)
		return no(e, PKGF_MEMORY, 0);
	for (uint32_t n = 0; n < o->inodes; n++) {
		struct dir d = { .inode = n };
		if ((le16(inode(o, n)) & 0xF000) != 0x4000)
			continue;
		if (!node(o, n, true, &d.t, e)) {
			if (e->why == PKGF_MEMORY)
				goto out;
			continue;                       /* add() refuses it, if something names it */
		}
		void *const p = grow(o->dir, &o->dir_room, o->ndir + 1, sizeof *o->dir);
		if (!p) {
			no(e, PKGF_MEMORY, 0);
			goto out;
		}
		o->dir = p;
		d.place = d.t.flags & E_MAP ? (uint64_t)f->map[d.t.at][0] * B : d.t.at;
		o->dir[o->ndir++] = d;
	}
	if (o->ndir)
		qsort(o->dir, o->ndir, sizeof *o->dir, by_dir_place);
	for (uint32_t i = 0; i < o->ndir; i++) {
		struct dir *const d = &o->dir[i];
		d->first = o->nrow;
		o->dir_of[d->inode] = i + 1;
		for (uint64_t off = 0; off < d->t.size && !d->why; off += B) {
			const uint32_t part = d->t.size - off < B ? (uint32_t)(d->t.size - off) : B;
			if (!ent_read(o->rd, &d->t, d->t.at, off, b, part, e))
				goto out;
			if (!rows(o, d->inode, b, part, e)) {
				if (e->why != PKGF_ROW && e->why != PKGF_ROW_NAME)
					goto out;
				d->why = e->why, d->at = e->at;
			}
			if (CONTROL(PKGF_C_FOLDER_END))
				break;
		}
		d->count = o->nrow - d->first;
	}
	ok = true;
out:
	free(b);
	return ok;
}

/* the letters A to Z of eight bytes in lower case: bit 7 of each byte of `up` says that it is one */
static uint64_t fold(uint64_t v)
{
	const uint64_t ones = UINT64_C(0x0101010101010101), low7 = v & 0x7F * ones,
	               up = ~v & (low7 + (0x80 - 'A') * ones) & ~(low7 + (0x7F - 'Z') * ones) & 0x80 * ones;
	return v | up >> 2;
}
/* bytes from p as a number that orders as they do, zeros after them: a name has no zero byte, so a shorter one comes first */
static uint64_t word(const char *p, size_t left)
{
	uint64_t v = 0;
	if (left >= 8)
		memcpy(&v, p, 8);
	else
		for (size_t i = 0; i < left; i++)
			v |= (uint64_t)(uint8_t)p[i] << 8 * i;
	return __builtin_bswap64(v);
}
static int folded_order(const struct pkg_files *f, uint32_t e, const char *name, size_t len)
{
	const char *const a = f->names + f->ent[e].name;
	const size_t n = f->ent[e].len;
	for (size_t i = 0; i < n && i < len; i += 8) {
		uint64_t x = word(a + i, n - i), y = word(name + i, len - i);
		if (x != y && (x = fold(x)) != (y = fold(y)))
			return x < y ? -1 : 1;
	}
	return n < len ? -1 : n > len;
}
static int full_order(const struct pkg_files *f, uint32_t e, const char *name, size_t len)
{
	const int c = folded_order(f, e, name, len);
	return c ? c : memcmp(f->names + f->ent[e].name, name, len);
}

/* order[] of n names from `first`: by folded name, then by name (full_order()). A quicksort in three parts on eight bytes at a time:
 * only the names equal so far go on to the next eight, so long common beginnings are read once each and not once per comparison.
 * The pivots are drawn from a seed the file cannot know, so no order of names makes it slow. No recursion: the smallest part goes
 * first, so under 2 log2(n) wait. false: *twin has a name that another has. */
static bool sort_names(const struct pkg_files *f, struct key *key, uint32_t first, uint32_t n, uint32_t *twin)
{
	struct part { uint32_t from, n, at; bool exact; } wait[72], p = { 0, n, 0, false };
	uint64_t seed = (uintptr_t)key ^ (uintptr_t)&p ^ UINT64_C(0x9E3779B97F4A7C15);
	unsigned waits = 0;
	for (uint32_t i = 0; i < n; i++)
		key[i] = (struct key){ fold(word(f->names + f->ent[first + i].name, f->ent[first + i].len)), first + i };
	for (;;) {
		if (p.n < 2) {
			if (!waits)
				break;
			p = wait[--waits];
			continue;
		}
		seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
		struct key *const k = key + p.from;
		const uint64_t v = k[(seed >> 32) * p.n >> 32].word;
		uint32_t less = 0, more = p.n;
		for (uint32_t i = 0; i < more;) {
			const struct key t = k[i];
			if (t.word < v)
				k[i++] = k[less], k[less++] = t;
			else if (t.word > v)
				k[i] = k[--more], k[more] = t;
			else
				i++;
		}
		struct part q[3] = { { p.from, less, p.at, p.exact }, { p.from + less, more - less, p.at + 8, p.exact }, { p.from + more, p.n - more, p.at, p.exact } };
		if (q[1].n > 1) {
			if (!(v & 0xFF)) {              /* the names ended: equal but for case, then equal */
				if (p.exact) {
					*twin = k[less].e;
					return false;
				}
				q[1].at = 0, q[1].exact = true;
			}
			for (uint32_t i = less; i < more; i++) {
				const struct ent *const t = &f->ent[k[i].e];
				const uint64_t w = q[1].at < t->len ? word(f->names + t->name + q[1].at, t->len - q[1].at) : 0;
				k[i].word = q[1].exact ? w : fold(w);
			}
		}
		for (int i = 0; i < 2; i++)             /* the largest last, the smallest first */
			for (int j = 0; j < 2 - i; j++)
				if (q[j].n > q[j + 1].n) {
					const struct part t = q[j];
					q[j] = q[j + 1], q[j + 1] = t;
				}
		if (q[2].n > 1)
			wait[waits++] = q[2];
		if (q[1].n > 1)
			wait[waits++] = q[1];
		p = q[0];
	}
	for (uint32_t i = 0; i < n; i++)
		f->order[first + i] = key[i].e;
	return true;
}

/* The names, from the super root. ent[] is also the queue: a folder's names are added after it, each inode once. */
static bool names(struct open *o, struct pkgf_err *e)
{
	struct pkg_files *const f = o->f;
	const struct row top = { .folder = true };      /* inode 0; its name is names[0], empty */
	if (!(f->names = calloc(1, 1)))
		return no(e, PKGF_MEMORY, 0);
	f->nnames = f->names_room = 1;
	if (!lists(o, e))
		return false;
	f->ent = malloc((o->nrow + 1) * sizeof *f->ent);
	f->order = calloc(o->nrow + 1, sizeof *f->order);
	o->key = malloc((o->nrow + 1) * sizeof *o->key);
	if (!f->ent || !f->order || !o->key)
		return no(e, PKGF_MEMORY, 0);
	if (!add(o, 0, &top, e))
		return false;
	for (uint32_t d = 0; d < f->nent; d++) {
		if (!(f->ent[d].flags & E_FOLDER))
			continue;
		const struct dir *const k = &o->dir[f->ent[d].first];
		const uint32_t first = f->nent;
		uint32_t twin;
		if (k->why)
			return no(e, k->why, k->at);
		for (uint32_t i = 0; i < k->count; i++)
			if (!add(o, d, &o->row[k->first + i], e))
				return false;
		f->ent[d].first = first, f->ent[d].count = k->count;
		if (!sort_names(f, o->key, first, k->count, &twin))
			return no(e, PKGF_SAME_NAME, twin);
	}
	for (uint32_t i = f->ent[0].first, n = f->ent[0].count; n--; i++)
		if (f->ent[i].flags & E_FOLDER && !strcmp(f->names + f->ent[i].name, "uroot"))
			f->root = i;
	if (!f->root)
		return no(e, PKGF_NO_ROOT, 0);
	/* under uroot or not: a parent comes before its names, so one pass settles all */
	memset(o->seen, 0, o->inodes / 8 + 1);      /* now by number in ent[]: never more of them than inodes */
	o->seen[f->root / 8] |= (uint8_t)(1u << f->root % 8);
	for (uint32_t i = f->root + 1; i < f->nent; i++) {
		const struct ent *const t = &f->ent[i];
		if (!(o->seen[t->parent / 8] >> t->parent % 8 & 1))
			continue;
		o->seen[i / 8] |= (uint8_t)(1u << i % 8);
		if (t->flags & E_FOLDER)
			f->n.game_folders++;
		else
			f->n.game_files++, f->n.game_bytes += t->size;
	}
	return true;
}

static bool inner(struct pkg_files *f, struct pkg_files_reader *rd, uint64_t super, struct pkgf_err *e)
{
	uint8_t s[0xE0];
	const bool ps5 = f->im->ps5;
	struct open o = { .f = f, .rd = rd };
	if (super % B || super > f->total || f->total - super < 2 * B)
		return no(e, PKGF_SUPER, super);
	if (!image_read(rd, super, s, sizeof s, e))
		return false;
	if (le64(s + 8) != PFS_MAGIC)
		return no(e, PKGF_SUPER, super);
	/* not signed, not encrypted, 32-bit inodes; bit 0x10 is set in F5, and nothing here depends on it */
	const uint16_t mode = le16(s + 0x1C);
	if (le64(s) != (ps5 ? 2u : 1u) || (ps5 ? mode & ~0x10u : mode) != 8 || le32(s + 0x20) != B || le64(s + 0x48))
		return no(e, PKGF_SUPER_FORM, mode);
	const uint64_t n = le64(s + 0x30), blocks = le64(s + 0x40), room = (f->total - super) / B - 1;
	if (!n || blocks > room || n > blocks * PER_TABLE || n <= (blocks - 1) * PER_TABLE || n >= UINT32_MAX)
		return no(e, PKGF_INODE_COUNT, n);
	if (ps5 && le64(s + 0xD8) != super / B + 1)
		return no(e, PKGF_SUPER_FORM, le64(s + 0xD8));
	if (blocks * B > rd->work)                 /* before the memory is asked for */
		return no(e, PKGF_WORK, blocks);
	o.inodes = (uint32_t)n;
	o.table = malloc(blocks * B);
	o.seen = calloc(1, n / 8 + 1);
	o.dir_of = calloc(n, sizeof *o.dir_of);
	const bool ok = o.table && o.seen && o.dir_of ? image_read(rd, super + B, o.table, blocks * B, e) && names(&o, e) : no(e, PKGF_MEMORY, 0);
	free(o.table), free(o.seen), free(o.dir), free(o.dir_of), free(o.row), free(o.key);
	return ok;
}

/* ---- the interface ---- */

static void *fit(void *p, size_t n)
{
	void *const q = realloc(p, n ? n : 1);
	return q ? q : p;
}

struct pkg_files *pkg_files_open(const struct pkg_image *im, struct pkgf_err *e)
{
	struct pkg_files *const f = calloc(1, sizeof *f);
	struct pkg_reader *const outer_rd = pkg_reader_new(im);
	struct pkg_files_reader *rd = NULL;
	uint64_t super = 0;
	bool ok = false;
	no(e, PKGF_MEMORY, 0);
	if (!f || !outer_rd)
		goto out;
	f->im = im;
	f->packed = im->ent[im->data].size;
	f->n.memory = sizeof *f;
	if (!(im->ps5 ? layout(f, outer_rd, &super, e) : pfsc(f, outer_rd, e)))
		goto out;
	/* the outer inode says the unpacked size too (S 8.2, +0x10) */
	if (le64(im->inodes + im->ent[im->data].inode * PKG_INODE_SIZE + 0x10) != f->total) {
		no(e, PKGF_TOTAL, f->total);
		goto out;
	}
	if (!(rd = pkg_files_reader_new(f))) {
		no(e, PKGF_MEMORY, 0);
		goto out;
	}
	rd->work = WORK_FREE + (uint64_t)im->nblocks * B;
	rd->outer_work = OUTER_FREE + (uint64_t)im->nblocks * OUTER_EACH;
#ifdef PKGF_CONTROLS
	rd->work = pkgf_work ? pkgf_work : rd->work;
	rd->outer_work = pkgf_outer ? pkgf_outer : rd->outer_work;
#endif
	if (!inner(f, rd, super, e))
		goto out;
	f->ent = fit(f->ent, f->nent * sizeof *f->ent);         /* fewer than rows, if nothing names a folder */
	f->order = fit(f->order, f->nent * sizeof *f->order);
	f->names = fit(f->names, f->nnames);
	f->map = fit(f->map, f->nmap * sizeof *f->map);
	f->n.unpacked = f->total;
	f->n.memory += f->nent * (sizeof *f->ent + sizeof *f->order) + f->nnames + f->nmap * sizeof *f->map;
	no(e, PKGF_OK, 0);
	ok = true;
out:
	pkg_files_reader_free(rd);
	pkg_reader_free(outer_rd);
	if (ok)
		return f;
	pkg_files_close(f);
	return NULL;
}

void pkg_files_close(struct pkg_files *f)
{
	if (!f)
		return;
	free(f->groups), free(f->rec), free(f->mark), free(f->rep), free(f->offset), free(f->map);
	free(f->ent), free(f->order), free(f->names);
	free(f);
}

const struct pkg_files_counts *pkg_files_count(const struct pkg_files *f) { return &f->n; }
uint32_t pkg_files_root(const struct pkg_files *f) { return f->root; }
const char *pkg_files_name(const struct pkg_files *f, uint32_t e) { return e < f->nent ? f->names + f->ent[e].name : ""; }

bool pkg_files_stat(const struct pkg_files *f, uint32_t e, struct pkg_files_stat *st)
{
	if (e >= f->nent)
		return false;
	const struct ent *const t = &f->ent[e];
	const bool folder = t->flags & E_FOLDER;
	*st = (struct pkg_files_stat){ .size = t->size, .parent = t->parent, .folder = folder,
	                               .first = folder ? t->first : 0, .count = folder ? t->count : 0 };
	return true;
}

/* the first of a folder's sorted names that is not before `name` */
static uint32_t not_before(const struct pkg_files *f, const struct ent *d, const char *name, size_t len,
			   int (*order)(const struct pkg_files *, uint32_t, const char *, size_t))
{
	uint32_t a = d->first, b = d->first + d->count;
	while (a < b) {
		const uint32_t m = a + (b - a) / 2;
		order(f, f->order[m], name, len) < 0 ? (a = m + 1) : (b = m);
	}
	return a;
}

uint32_t pkg_files_find(const struct pkg_files *f, const char *path, bool *folded)
{
	uint32_t at = f->root;
	if (folded)
		*folded = false;
	for (const char *p = path; *p;) {
		const struct ent *const d = &f->ent[at];
		if (!(d->flags & E_FOLDER))             /* a name, or a / alone, after a file */
			return PKG_FILES_NONE;
		if (*p == '/') {
			p++;
			continue;
		}
		const size_t len = strcspn(p, "/");
		const char *const name = p;
		p += len;
		if (len == 1 && name[0] == '.')
			continue;
		if (len == 2 && name[0] == '.' && name[1] == '.') {
			if (at == f->root)
				return PKG_FILES_NONE;
			at = d->parent;
			continue;
		}
		const uint32_t end = d->first + d->count;
		uint32_t i = not_before(f, d, name, len, full_order);
		if (i == end || full_order(f, f->order[i], name, len)) {
			i = not_before(f, d, name, len, folded_order);
			if (i == end || folded_order(f, f->order[i], name, len) ||
			    (i + 1 < end && !folded_order(f, f->order[i + 1], name, len)))
				return PKG_FILES_NONE;
			if (folded)
				*folded = true;
		}
		at = f->order[i];
	}
	return at;
}

struct pkg_files_reader *pkg_files_reader_new(const struct pkg_files *f)
{
	struct pkg_files_reader *const rd = calloc(1, sizeof *rd);
	const bool ps5 = f->im->ps5;
	const size_t each = ps5 ? UNIT : B;
	if (!rd)
		return NULL;
	rd->f = f;
	rd->work = rd->outer_work = rd->outer_last = UINT64_MAX;
	rd->outer = pkg_reader_new(f->im);
	rd->mem = malloc((SLOTS + 1) * each + (ps5 ? 0 : 2 * B));
	if (ps5)
		rd->kraken = malloc(sizeof *rd->kraken);
	else
		rd->z_ready = inflateInit(&rd->z) == Z_OK;
	if (!rd->outer || !rd->mem || !(ps5 ? rd->kraken != NULL : rd->z_ready)) {
		pkg_files_reader_free(rd);
		return NULL;
	}
	for (int i = 0; i < SLOTS; i++)
		rd->slot[i] = (struct slot){ .b = rd->mem + i * each, .s.place = NOWHERE };
	rd->in = rd->mem + SLOTS * each;
	for (int i = 0; i < 2 && !ps5; i++)
		rd->ptr[i] = (uint32_t *)(rd->in + (i + 1) * B), rd->ptr_block[i] = UINT32_MAX;
	return rd;
}

void pkg_files_reader_free(struct pkg_files_reader *rd)
{
	if (!rd)
		return;
	if (rd->z_ready)
		inflateEnd(&rd->z);
	pkg_reader_free(rd->outer);
	free(rd->kraken), free(rd->mem);
	free(rd);
}

int64_t pkg_files_read(struct pkg_files_reader *rd, uint32_t ent, uint64_t off, void *buf, size_t n, struct pkgf_err *e)
{
	const struct pkg_files *const f = rd->f;
	no(e, PKGF_OK, 0);
	if (ent >= f->nent || f->ent[ent].flags & E_FOLDER) {
		no(e, PKGF_NOT_FILE, ent);
		return -1;
	}
	const struct ent *const t = &f->ent[ent];
	if (off >= t->size)
		return 0;
	if (n > t->size - off)
		n = (size_t)(t->size - off);
	return ent_read(rd, t, t->at, off, buf, n, e) ? (int64_t)n : -1;
}
