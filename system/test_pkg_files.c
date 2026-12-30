/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the game's files inside a community package (libs/pkg_files.h), on packages this test builds.
 *
 * The writer below makes an inner image from a list of files, packs it (PS4: PFSC and zlib; PS5: the block table and
 * test_kraken.c's encoder) and gives it to the outer writer (test_pkg_writer.h). It is a second reading of
 * research/pkg-image-format.md, 8.2 to 8.7, so this test cannot see a mistake of the document; two public packages were
 * opened by hand for that (tools/pkg/README.md).
 *
 * 1. good:    every file of both kinds of package, whole and by ranges; the lists; the paths; the counts.
 * 2. deep:    a PS4 file past the first indirect block (1 GiB of zeros and a few blocks that are not).
 * 3. threads: four readers at once over one index.
 * 4. gaps:    units left out as a public builder leaves them, by every way its starts can name them.
 * 5. blocks:  packed bytes shared by blocks that read them in different ways, repeats, the zeros after the table.
 * 6. failed:  a read that fails leaves nothing behind that a later one takes for good (PS4's pointer blocks).
 * 7. work:    what the open counts, to the byte, and that folders in any order cost their size once.
 * 8. names:   200,000 long names equal but for case at their beginning: found, and sorted in the time others take, or little more.
 * 9. hostile: one thing wrong, the digests right, so only the check under test can refuse it; each has its own reason,
 *             and every reason of pkg_files.h but MEMORY must have been met.
 * 10. control: a rule broken by a switch (PKGF_CONTROLS), seen failing.
 * 11. noise:   seeded random damage (a crash or a sanitizer report is the failure).
 * 12. program: ./pkg_outer --files, --names, --read.
 *
 *   test_pkg_files [GROUP]     one group alone, by its name above
 */
#define _GNU_SOURCE
#include "libs/pkg_files.h"
#include "test_pkg_writer.h"

#include <pthread.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#define U 0x40000u
#define COUNT(a) (sizeof (a) / sizeof *(a))

size_t test_kraken_pack(const uint8_t *p, uint32_t size, uint8_t *to, uint32_t *first, uint8_t kind[2]);

static int fails, checks;
#define expect(group, ok, ...) do { checks++; if (!(ok)) { fails++; printf("[bad] %s: ", group); printf(__VA_ARGS__); puts(""); } } while (0)
static bool met[PKGF_WHYS];

static uint32_t rnd(uint64_t *s, uint32_t n)
{
	*s = *s * 6364136223846793005u + 1442695040888963407u;
	return (uint32_t)((*s >> 32) * n >> 32);
}
static uint64_t get64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

/* ---- the writer ---- */

enum style { NOISE, TEXT, NIL, FILLED, MIXED };
enum form { RUN, DIRECT };                /* PS4: how the inode says where its blocks are; DIRECT: scattered */
struct file {
	uint32_t parent;
	bool folder;
	char name[256];
	uint64_t size;
	enum style style;
	enum form form;
	uint64_t at;                      /* its place in the image; DIRECT: of its first block */
	uint32_t blocks;
	uint8_t *right;                   /* what it holds; given: made by the caller */
	bool given;
};
enum bad {
	OK,
	/* the block table of PS5 */
	L_NONE, L_ZEROS, L_CODEC, L_KEYS, L_PACKED, L_COUNT, L_TAIL, L_TAIL_32, L_ORDER, L_FIRST, L_EDGE, L_MARK, L_GROUP, L_GROUP_BACK, L_GROUP_END, L_NO_POSITION,
	L_TWO, L_BLOCK, L_FAR, L_KEY, L_SHUFFLED, L_PREDICTOR, L_BIT19, L_MARK_KRAKEN, L_KIND, L_SPLIT, L_REPEAT, L_REPEAT_EARLY, L_REPEAT_SIZE, L_OK_REPEAT_FIRST, L_OK_REPEAT_KIND,
	L_GAP, L_GAP_PART, L_GAP_BEGIN, L_GAP_INSIDE, L_GAP_INSIDE_PART, L_OK_GAP_INSIDE, L_OK_GAP_MARK, L_OK_GAP_START, L_OK_IN_GAP, L_OK_OVER_GAP,
	L_LAST, L_LAST_POSITION, L_INODE, L_OK_STORED, L_OK_NO_TAIL, L_PREDICTOR_LOW, L_STORED_FIRST, L_SPLIT_ALL, L_PAST_PACKED, L_PAST_TOTAL, L_UNIT, L_OK_UNIT,
	K_BYTE, K_FILL, K_FILL_HALF,
	/* PFSC */
	Z_MAGIC, Z_VERSION, Z_HALF, Z_PLACE, Z_LENGTH, Z_COUNT, Z_FALL, Z_FIRST, Z_LAST, Z_BYTE, Z_SHORT, Z_LONG,
	/* the inner image of both */
	I_MAGIC, I_VERSION, I_MODE, I_ROOT, I_NONE, I_COUNT, I_COUNT_FEW, I_TABLE, I_TABLE_PLACE, I_PAST, I_KIND, I_PACKED, I_SIZE, I_PLACE, I_CLAIM, I_ROW, I_ROW_TAIL, I_OK_ROW_TAIL, I_OK_ROW_FILLS, I_ROW_FILLS, I_ROW_TYPE, I_ROW_WRAP, I_NAME,
	I_DOTS, I_NUL, I_SAME, I_TWICE, I_LOOP, I_PATH, I_OK_PATH, I_NO_ROOT, I_INDIRECT, I_WORK, I_ROWS
};
struct item { uint64_t from, place; uint32_t size, packed, first; uint8_t a, b; char sort; uint32_t rec; };   /* sort: s, k, f, or r */
struct title {
	bool ps5, small;
	enum bad bad;
	uint64_t gap;                     /* PS5: bytes left out of the block table, before the superblock */
	int slots;                        /* PS5: a gap of one unit after 28 files in the first unit, 30 in a later one; SLOT_ below */
	bool each;                        /* PS5: every file starts a block */
	bool apart;                       /* the folders lie in another order than their inodes */
	int stored;                       /* 1: nothing packed; 2: PS4, only its first block, so no other lies at a block's edge */
	uint32_t foot;                    /* PS5: zeros after the table, past a multiple of 8, + 1; 0: up to a multiple of 16 */
	uint32_t nfile, room;
	struct file *file;
	uint32_t seen_sort[5];            /* blocks: stored, packed, one byte, zeros, repeated */
	/* made by make() */
	uint8_t *img;
	uint64_t total, super, gap_at;
	uint8_t *packed, *table;
	uint64_t npacked, cap;
	uint64_t *start;                  /* the table of starts; MARK: its mark is 0x40 */
	struct { uint64_t at, size; } hole[64];
	uint32_t nhole;
	uint32_t ntable, at_starts, at_groups, at_recs, nrec, nstart, nitem;
	struct item *item;
	struct w w;
	uint8_t *pkg;                     /* the whole package */
	uint64_t size;
	uint64_t flip;                    /* a byte of pkg changed when it is read; 0 is none */
	int fail_at, reads;
};

#define MARK (UINT64_C(1) << 63)
enum { SLOT_NONE = 1, SLOT_MARKED, SLOT_PLAIN };      /* the gap's own start: not in the table (ProsperoPkgTool), marked, with mark 0 */

static uint32_t new_file(struct title *t, uint32_t parent, bool folder, const char *name, uint64_t size, enum style style)
{
	if (t->nfile == t->room) {
		t->room = t->room * 2 + 16;
		t->file = realloc(t->file, t->room * sizeof *t->file);
	}
	struct file *const f = &t->file[t->nfile];
	*f = (struct file){ .parent = parent, .folder = folder, .size = size, .style = style };
	snprintf(f->name, sizeof f->name, "%s", name);
	return t->nfile++;
}
static void content(uint8_t *p, uint64_t n, enum style style, uint64_t seed)
{
	static const char *const word[] = { "block ", "table ", "of ", "a ", "package ", "folder\n", "0x40000 ", "the " };
	for (uint64_t at = 0; at < n;) {
		const uint64_t part = style == MIXED && n - at > 50000 ? 50000 : n - at;
		const enum style s = style == MIXED ? at / 50000 % 4 : style;
		if (s == NOISE)
			for (uint64_t i = 0; i < part; i++)
				p[at + i] = (uint8_t)rnd(&seed, 256);
		else if (s == TEXT)
			for (uint64_t i = 0; i < part;) {
				const char *const w = word[rnd(&seed, 8)];
				for (const char *c = w; *c && i < part; c++)
					p[at + i++] = (uint8_t)*c;
			}
		else
			memset(p + at, s == FILLED ? 0xA5 : 0, part);
		at += part;
	}
}
static uint64_t up(uint64_t v, uint64_t to) { return (v + to - 1) / to * to; }

static uint32_t rows_of(struct title *t, uint32_t d, uint8_t *b)       /* bytes used; b NULL: only count */
{
	uint32_t at = 0;
	for (uint32_t i = 0; i < t->nfile + 2; i++) {
		const bool dot = i < 2;
		const struct file *const f = dot ? NULL : &t->file[i - 2];
		if (!dot && (i == 2 || f->parent != d))
			continue;
		const char *const name = dot ? (i ? ".." : ".") : f->name;
		const uint32_t row_size = ((uint32_t)strlen(name) + 24) / 8 * 8;
		if (at % B + row_size > B)
			at = (uint32_t)up(at, B);       /* a row of size 0 ends the block */
		if (b)
			row(b, at, dot ? (i ? t->file[d].parent : d) : i - 2, dot ? 4 + i : f->folder ? 3 : 2, name);
		at += row_size;
	}
	return at;
}

static uint8_t *inode_at(struct title *t, uint32_t i) { return t->img + t->super + B + i / 390 * B + i % 390 * 0xA8; }
static uint8_t *row_at(struct title *t, uint32_t i)         /* the row that names file i */
{
	uint8_t *const d = t->img + t->file[t->file[i].parent].at;
	for (uint32_t at = 0;; ) {
		uint32_t in, type, len, size;
		memcpy(&in, d + at, 4), memcpy(&type, d + at + 4, 4), memcpy(&len, d + at + 8, 4), memcpy(&size, d + at + 12, 4);
		if (!size) {
			at = (uint32_t)up(at + 1, B);
			continue;
		}
		if (in == i && type < 4)
			return d + at;
		at += size;
	}
}

/* the inner image: PS5 the files, a gap, the superblock, the inodes, the folders; PS4 the superblock first */
static void image(struct title *t)
{
	const uint32_t tables = (t->nfile + 389) / 390;
	uint64_t at = 0, folders = 0, unit = 0;
	uint32_t in_unit = 0;
	for (uint32_t i = 0; i < t->nfile; i++)
		if (t->file[i].folder)
			folders += t->file[i].size = up(rows_of(t, i, NULL), B);
	if (!t->ps5)
		at = (1 + tables) * B + folders;
	for (uint32_t i = 0; i < t->nfile; i++) {
		struct file *const f = &t->file[i];
		if (f->folder)
			continue;
		if (t->slots && f->size) {
			if (at / U != unit)
				unit = at / U, in_unit = 0;
			if (in_unit == (unit ? 30 : 28)) {
				t->hole[t->nhole].at = at, t->hole[t->nhole++].size = U;
				at += U, unit = at / U, in_unit = 0;
			}
			in_unit++;
		}
		f->at = at;
		f->blocks = (uint32_t)(up(f->size, B) / B);
		at += t->ps5 ? f->size : (uint64_t)f->blocks * B;
		if (!t->ps5 && f->form == DIRECT && f->blocks > 12)
			at += B * (1 + (f->blocks > 12 + 16384 ? 1 + (f->blocks - 12 - 16384 + 16383) / 16384 : 0));
	}
	t->gap_at = at;
	if (t->gap)
		t->hole[t->nhole].at = at, t->hole[t->nhole++].size = t->gap;
	if (t->ps5)
		at = up(at + t->gap, B), t->super = at, at += (1 + tables) * B;
	t->total = t->ps5 ? at + folders : at;
	t->img = mmap(NULL, t->total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	if (t->img == MAP_FAILED)
		abort();
	at = t->super + (1 + tables) * B;
	if (t->gap)        /* between the gap and the superblock */
		content(t->img + t->gap_at + t->gap, t->super - t->gap_at - t->gap, NOISE, 4);
	for (uint32_t k = 0, i = 0; k < t->nfile; k++, i = t->apart ? (uint32_t)((uint64_t)k * 389 % t->nfile) : k)
		if (t->file[i].folder) {
			t->file[i].at = at, t->file[i].blocks = (uint32_t)(t->file[i].size / B);
			rows_of(t, i, t->img + at);
			at += t->file[i].size;
		}
	uint8_t *const s = t->img + t->super;
	p64(s, t->ps5 ? 2 : 1), p64(s + 8, 0x01332A0B), p16(s + 0x1C, t->ps5 ? 0x18 : 8), p32(s + 0x20, B);
	p64(s + 0x30, t->nfile), p64(s + 0x38, t->total / B), p64(s + 0x40, tables), p64(s + 0xD8, t->super / B + 1);
	for (uint32_t i = 0; i < t->nfile; i++) {
		struct file *const f = &t->file[i];
		uint8_t *const n = inode_at(t, i);
		p16(n, f->folder ? 0x416D : 0x816D), p16(n + 2, 1), p32(n + 4, 0x20010), p64(n + 8, f->size), p64(n + 16, f->size);
		if (t->ps5) {
			p64(n + 0x60, f->at);
		} else {
			p32(n + 0x60, f->blocks);
			const uint32_t first = (uint32_t)(f->at / B);
			if (f->form == RUN) {
				p32(n + 0x64, first);
				if (f->blocks > 1)
					p32(n + 0x68, UINT32_MAX);
			} else {          /* the blocks in falling order, then the pointer blocks */
				const uint32_t ind = first + f->blocks;
				for (uint32_t k = 0; k < f->blocks; k++) {
					uint8_t *const to = k < 12 ? n + 0x64 + 4 * k : k < 12 + 16384 ? t->img + (uint64_t)ind * B + 4 * (k - 12) :
					                    t->img + (uint64_t)(ind + 2 + (k - 12 - 16384) / 16384) * B + 4 * ((k - 12 - 16384) % 16384);
					p32(to, first + f->blocks - 1 - k);
				}
				if (f->blocks > 12)
					p32(n + 0x64 + 48, ind);
				if (f->blocks > 12 + 16384) {
					p32(n + 0x64 + 52, ind + 1);
					for (uint32_t j = 0; j <= (f->blocks - 12 - 16384 - 1) / 16384; j++)
						p32(t->img + (uint64_t)(ind + 1) * B + 4 * j, ind + 2 + j);
				}
			}
		}
		if (f->folder || !f->size)
			continue;
		if (!f->given)
			content(f->right = malloc(f->size), f->size, f->style, i + 1);
		if (f->style == NIL)       /* the image is zeros already */
			continue;
		for (uint32_t k = 0; k < f->blocks; k++) {
			const uint64_t part = f->size - (uint64_t)k * B < B ? f->size - (uint64_t)k * B : B;
			memcpy(t->img + f->at + (t->ps5 || f->form == RUN ? (uint64_t)k : (uint64_t)(f->blocks - 1 - k)) * B, f->right + (uint64_t)k * B, part);
		}
	}
}

static uint8_t *room(struct title *t, uint64_t n)
{
	if (t->npacked + n > t->cap) {
		t->cap = 2 * (t->npacked + n) + B;
		t->packed = realloc(t->packed, t->cap);
	}
	return t->packed + t->npacked;
}
static bool same_bytes(const uint8_t *p, uint64_t n) { return n < 2 || (p[0] == p[1] && !memcmp(p, p + 1, n - 1)); }

/* ---- PS4: PFSC (8.6) ---- */

static void pack_ps4(struct title *t)
{
	const uint64_t n = t->total / B, data = up(0x400 + 8 * (n + 1), B);
	static uint8_t nil[256];
	static uint64_t nil_size;
	memset(room(t, data), 0, data);
	t->npacked = data;
	uint64_t *const off = malloc((n + 1) * 8);
	for (uint64_t k = 0; k < n; k++) {
		const uint8_t *const p = t->img + k * B;
		const bool zeros = !p[0] && same_bytes(p, B);
		uLongf len = 2 * B;
		off[k] = t->npacked;
		uint8_t *const to = room(t, 2 * B);
		if (t->stored && (k || t->stored == 1)) {
			memcpy(to, p, B);
			t->npacked += B;
			t->seen_sort[0]++;
			continue;
		}
		if (zeros && k % 5 == 2 && !t->small && n < 5000) {     /* larger than a block: a block of zeros. What lies there must not matter */
			memset(to, 0xEE, B + 16);
			t->npacked += B + 16;
			t->seen_sort[3]++;
			continue;
		}
		if (zeros && nil_size) {
			memcpy(to, nil, len = nil_size);
		} else {
			compress2(to, &len, p, B, 6);
			if (zeros && len <= sizeof nil)
				memcpy(nil, to, nil_size = len);
		}
		if (len >= B)
			memcpy(to, p, len = B), t->seen_sort[0]++;
		else
			t->seen_sort[1]++;
		t->npacked += len;
		if (len < B && (t->bad == Z_LONG || t->bad == Z_SHORT) && k == t->file[3].at / B) {
			if (t->bad == Z_LONG)
				t->packed[t->npacked++] = 0;          /* a byte after the stream */
			else {                                       /* a whole stream of one byte less */
				len = 2 * B;
				compress2(to, &len, p, B - 1, 6);
				t->npacked = off[k] + len;
			}
		}
	}
	off[n] = t->npacked;
	uint8_t *const h = t->packed;
	memcpy(h, "PFSC", 4), p32(h + 8, 6), p32(h + 0xC, B), p64(h + 0x10, B), p64(h + 0x18, 0x400), p64(h + 0x20, data), p64(h + 0x28, t->total);
	const uint64_t file3 = t->nfile > 3 ? t->file[3].at / B : 0;
	switch (t->bad) {
	case Z_MAGIC: h[0] = 'p'; break;
	case Z_VERSION: h[8] = 3; break;
	case Z_HALF: p32(h + 0xC, B / 2); break;
	case Z_PLACE: p64(h + 0x18, UINT64_MAX - 7); break;
	case Z_LENGTH: p64(h + 0x28, t->total + 1); break;
	case Z_COUNT: p64(h + 0x28, UINT64_MAX - 0xFFFF); break;
	case Z_FALL: off[2] = off[1]; break;
	case Z_FIRST: p64(h + 0x20, data - 8); break;
	case Z_LAST: off[n] = UINT64_MAX; break;
	case Z_BYTE: h[off[file3] + 20] ^= 0x55; break;
	default: break;
	}
	memcpy(h + 0x400, off, (n + 1) * 8);
	free(off);
}

/* ---- PS5: the block table (8.7) ---- */

static void record(uint8_t *to, unsigned __int128 v) { memcpy(to, &v, 9); }
static void one_byte(uint8_t *p, uint32_t size, uint8_t v)      /* research/kraken-spec.md: one array of one symbol */
{
	const uint64_t h = (uint64_t)2 << 36 | (uint64_t)(size - 1) << 18 | 3;
	for (int i = 0; i < 5; i++)
		p[i] = (uint8_t)(h >> 8 * (4 - i));
	p[5] = 0, p[6] = (uint8_t)(0x40 | v >> 2), p[7] = (uint8_t)(v << 6);
}

static int by_value(const void *a, const void *b)
{
	const uint64_t x = *(const uint64_t *)a & ~MARK, y = *(const uint64_t *)b & ~MARK;
	return x < y ? -1 : x > y;
}
static void plan_ps5(struct title *t)        /* the starts, the blocks and their packed bytes */
{
	uint64_t *const start = t->start = malloc((t->nfile + 2 * t->nhole + 6) * sizeof *start);
	const uint64_t gap_end = t->gap_at + t->gap;
	uint32_t ns = 0;
	start[ns++] = 0;
	for (uint32_t i = 0; i < t->nfile; i++) {       /* a block starts with some of the files */
		const struct file *const f = &t->file[i];
		if (!f->folder && f->at && f->size && (t->each || t->slots || i % 12 == 3 || f->size > U) && f->at > start[ns - 1])
			start[ns++] = f->at;
	}
	if (t->gap) {
		start[ns++] = t->gap_at | MARK;
		if (gap_end < t->super)
			start[ns++] = gap_end;
	}
	for (uint32_t i = 0; t->slots > SLOT_NONE && i < t->nhole; i++)
		start[ns++] = t->hole[i].at | (t->slots == SLOT_MARKED ? MARK : 0);
	start[ns++] = t->super, start[ns++] = t->total | MARK;
	qsort(start, ns, sizeof *start, by_value);
	t->nstart = ns;
	t->item = malloc((t->total / U + ns + t->nhole + 1) * sizeof *t->item);
	room(t, 1);
	for (uint32_t i = 0; i + 1 < ns; i++)
		for (uint64_t at = start[i] & ~MARK, size; at < (start[i + 1] & ~MARK); at += size) {
			size = (start[i + 1] & ~MARK) - at;
			bool gap = false;
			for (uint32_t h = 0; h < t->nhole; h++) {
				gap = gap || (at >= t->hole[h].at && at - t->hole[h].at < t->hole[h].size);
				if (at < t->hole[h].at && t->hole[h].at - at < size)
					size = t->hole[h].at - at;
			}
			if (gap)
				continue;
			size = size < U ? size : U;
			const uint8_t *const p = t->img + at;
			struct item *const m = &t->item[t->nitem];
			*m = (struct item){ .from = at, .size = (uint32_t)size, .place = t->npacked };
			const bool two = m->size > U / 2;
			uint32_t j = t->nitem > 300 ? t->nitem - 300 : 0;
			const bool one = !t->stored && m->size > 16 && !p[0] && same_bytes(p, m->size);      /* any other byte: matches, as ProsperoPkgTool's */
			for (; !t->stored && !one && j < t->nitem; j++)
				if (t->item[j].size == m->size && t->item[j].sort != 'r' && !memcmp(t->img + t->item[j].from, p, m->size))
					break;
			if (!t->stored && !one && j < t->nitem) {                /* the same as an earlier block: at its place, with its sizes or, every other one, none */
				const uint64_t from = m->from;
				*m = t->item[j];
				m->from = from;
				if (t->nitem % 2 && m->sort != 's')
					m->sort = 'r';
				t->seen_sort[4]++;
			} else {
				uint8_t *const to = room(t, U + 16), k[2] = { 1, two };
				size_t n = 0;
				if (one) {
					const uint32_t h = two ? U / 2 : m->size;
					one_byte(to, h, p[0]);
					if (two)
						one_byte(to + 8, m->size - h, p[0]);
					n = two ? 16 : 8, m->first = 8, m->sort = 'f', t->seen_sort[2]++;
				} else if (!t->stored && m->size >= 64 && (n = test_kraken_pack(p, m->size, to, &m->first, k))) {
					m->sort = 'k', t->seen_sort[1]++;
				} else {
					memcpy(to, p, n = m->size);
					k[0] = 1, k[1] = two;
					m->first = two ? U / 2 : m->size, m->sort = 's', t->seen_sort[0]++;
				}
				m->a = k[0], m->b = k[1], m->packed = (uint32_t)n;
				t->npacked += n;
				if (t->nitem % 40 == 39)      /* a hole in the packed image: a position record must follow */
					memset(room(t, 5000), 0xDD, 5000), t->npacked += 5000;
			}
			t->nitem++;
		}
}

static void table_ps5(struct title *t)       /* the block table of t->item[] and t->start[] */
{
	uint64_t *const start = t->start;
	const uint32_t ns = t->nstart;
	const uint32_t units = (uint32_t)(up(t->total, U) / U), ng = (units + 8) >> 3, blocks = (uint32_t)(up(t->npacked, B) / B);
	t->at_starts = 16 + 8 * blocks, t->at_groups = t->at_starts + 6 * ns, t->at_recs = (uint32_t)up(t->at_groups + 10 * ng, 8);
	t->table = calloc(1, t->at_recs + 9 * (2 * (size_t)t->nitem + 2) + 64);
	uint8_t *const r = t->table + t->at_recs;
	uint64_t place = 0;
	uint32_t n = 0;
	for (uint32_t i = 0; i < t->nitem; i++) {
		struct item *const m = &t->item[i];
		if (!i || m->place != place)
			record(r + 9 * n++, (place & (U - 1)) | 1u << 18 | (uint64_t)(m->place / B) << 20 | (unsigned __int128)(m->place / U) << 50);
		m->rec = n;
		record(r + 9 * n++, (m->place & (U - 1)) | (m->from & (U - 1)) << 20 | (uint64_t)(m->first - 1) << 38 | (uint64_t)m->a << 55 | (uint64_t)m->b << 58);
		place = m->place + (m->sort == 'r' ? 0 : m->packed);
	}
	record(r + 9 * n++, (place & (U - 1)) | 1u << 18 | (unsigned __int128)(place / U) << 50);
	record(r + 9 * n++, (place & (U - 1)) | 1u << 19 | (t->total & (U - 1)) << 20);
	t->nrec = n;
	p64(t->table, (ns - 1) | 2u << 24 | (uint64_t)units << 32), p64(t->table + 8, blocks | (uint64_t)(n - 2) << 24);
	for (uint32_t i = 0; i < ns; i++) {
		uint8_t *const s = t->table + t->at_starts + 6 * i;
		memcpy(s, &start[i], 5);
		s[5] = start[i] & MARK ? 0x40 : 0;
	}
	for (uint32_t u = 0, i = 0, first = 0; u < 8 * ng; u++) {
		while (i < t->nitem && t->item[i].from < (uint64_t)u * U)
			i++;
		const uint32_t v = i < t->nitem && u < units ? t->item[i].rec : n - 1;
		uint8_t *const g = t->table + t->at_groups + 10 * (u / 8);
		if (u % 8 == 0)
			first = v, memcpy(g, &v, 3);
		else if (v - first > 255)
			abort();                    /* the format cannot hold it: too many small blocks in this test's title */
		else
			g[2 + u % 8] = (uint8_t)(v - first);
	}
	t->ntable = t->foot ? (uint32_t)up(t->at_recs + 9 * n, 8) + t->foot - 1 : (uint32_t)up(t->at_recs + 9 * n, 16);
}

static struct item *item_of(struct title *t, char sort, uint32_t size)      /* the first of a sort, of this size or any (0) */
{
	for (uint32_t i = 0; i < t->nitem; i++)
		if (t->item[i].sort == sort && (!size || t->item[i].size == size))
			return &t->item[i];
	abort();
}
/* the block that holds byte `from` becomes two, the second from there; both stored, as the block was */
static void cut(struct title *t, uint64_t from)
{
	uint32_t i = 0;
	while (from - t->item[i].from >= t->item[i].size)
		i++;
	if (t->item[i].sort != 's' || t->item[i].from >= from)
		abort();
	t->item = realloc(t->item, (t->nitem + 1) * sizeof *t->item);
	memmove(&t->item[i + 1], &t->item[i], (t->nitem++ - i) * sizeof *t->item);
	struct item *const a = &t->item[i], *const b = a + 1;
	const uint32_t n = (uint32_t)(from - a->from);
	b->from += n, b->place += n, b->size -= n, a->size = n;
	for (struct item *m = a; m <= b; m++)
		m->packed = m->size, m->b = m->size > U / 2, m->first = m->b ? U / 2 : m->size;
}
/* before the table is made of them */
static void hurt_items(struct title *t)
{
	struct item *m;
	switch (t->bad) {
	case L_REPEAT_EARLY: {      /* the block and its repeat change places in the table */
		m = item_of(t, 'r', 0);
		uint32_t i = 0;
		while (t->item[i].place != m->place)
			i++;
		m->sort = 'k', t->item[i].sort = 'r';
		break;
	}
	case L_REPEAT_SIZE:
		m = item_of(t, 'r', 0);
		for (uint32_t i = 0; i < t->nitem && &t->item[i] < m; i++)
			if (t->item[i].sort == 'k' && t->item[i].size != m->size)
				m->place = t->item[i].place;
		break;
	case L_PAST_PACKED:
		m = item_of(t, 's', 0);
		m->place = up(t->npacked, B) - m->size + 1;
		break;
	case L_PAST_TOTAL: cut(t, t->total / U * U + 8), cut(t, t->total / U * U + 16); break;
	case L_UNIT: case L_OK_UNIT:     /* 256 or 255 blocks start in unit 7, whose number the group table does not bound; one does already */
		for (uint32_t i = 0; i < (t->bad == L_UNIT ? 255 : 254); i++)
			cut(t, 7 * U + 1 + i);
		break;
	case K_FILL: case K_FILL_HALF:
		m = item_of(t, 'f', U);
		for (uint64_t x = m->from + (t->bad == K_FILL ? 0 : U / 2); x < m->from + m->size; x++)      /* what the files there now hold */
			for (uint32_t i = 3; i < t->nfile; i++)
				if (!t->file[i].folder && x >= t->file[i].at && x - t->file[i].at < t->file[i].size)
					t->file[i].right[x - t->file[i].at] = 0xA5;
		one_byte(t->packed + m->place + 8, U / 2, 0xA5);
		if (t->bad == K_FILL)
			one_byte(t->packed + m->place, U / 2, 0xA5);
		break;
	default: break;
	}
}
static void pack_ps5(struct title *t)
{
	plan_ps5(t);
	hurt_items(t);
	table_ps5(t);
}
static void hurt_table(struct title *t)
{
	uint8_t *const h = t->table, *const s = h + t->at_starts, *const g = h + t->at_groups, *const r = h + t->at_recs;
	const uint32_t last = t->nrec - 1;
#define REC(i) (r + 9 * (size_t)(i))
	switch (t->bad) {
	case L_CODEC: h[3] = 1; break;
	case L_KEYS: h[3] |= 4; break;
	case L_PACKED: h[8]++; break;
	case L_COUNT: p16(h, (uint16_t)(h[0] | h[1] << 8) + 9); break;
	case L_TAIL: t->ntable = (uint32_t)up(t->at_recs + 9 * t->nrec + 1, 16), h[t->ntable - 1] = 1; if (t->ntable > up(t->at_recs + 9 * t->nrec, 16)) abort(); break;
	case L_TAIL_32: t->ntable += 16; break;
	case L_ORDER: p32(s + 6, UINT32_MAX); break;
	case L_FIRST: p32(s, 1); break;
	case L_EDGE: s[6]++; break;
	case L_MARK: s[6 + 5] = 0x20; break;
	case L_GROUP: g[3]++; break;
	case L_GROUP_BACK: g[4]--; break;
	case L_GROUP_END: g[10 * ((up(t->total, U) / U) / 8) + 2 + (up(t->total, U) / U) % 8]--; break;
	case L_NO_POSITION: r[2] &= (uint8_t)~4; break;
	case L_TWO: REC(1)[2] |= 4; break;
	case L_BLOCK: REC(0)[2] ^= 0x20; break;
	case L_FAR: REC(0)[8] = 0x80; break;
	case L_KEY: REC(0)[6] |= 1; break;
	case L_SHUFFLED: REC(1)[8] |= 0x10; break;
	case L_PREDICTOR: REC(1)[8] |= 1; break;
	case L_BIT19: REC(1)[2] |= 8; break;
	case L_MARK_KRAKEN: REC(item_of(t, 'k', 0)->rec)[8] |= 8; break;
	case L_OK_STORED: REC(item_of(t, 's', U)->rec)[8] |= 8; break;
	case L_KIND: REC(item_of(t, 'k', 0)->rec)[6] &= 0x7F, REC(item_of(t, 'k', 0)->rec)[7] &= (uint8_t)~3; break;
	case L_SPLIT: memset(REC(item_of(t, 'k', U)->rec) + 5, 0xFF, 1), REC(item_of(t, 'k', U)->rec)[6] |= 0x7F; break;
	case L_REPEAT: {          /* the position before a repeat points where no block starts */
		uint8_t *const p = REC(item_of(t, 'r', 0)->rec);
		p[0] ^= 1;
		memcpy(p + 9, p, 2), p[9 + 2] = (uint8_t)((p[9 + 2] & ~3) | (p[2] & 3));
		break;
	}
	case L_OK_REPEAT_FIRST: REC(item_of(t, 'r', 0)->rec)[5] ^= 0x10; break;
	case L_OK_REPEAT_KIND: REC(item_of(t, 'r', 0)->rec)[7] ^= 4; break;
	/* the starts of `gap`: its own, at nstart - 4, and where the blocks go on, at nstart - 3 */
	case L_GAP: memcpy(s + 6 * (t->nstart - 3), s + 6 * (t->nstart - 4), 5); break;
	case L_OK_GAP_MARK: s[6 * (t->nstart - 4) + 5] = 0; break;
	case L_OK_GAP_START: memcpy(s + 6 * (t->nstart - 4), s + 6 * (t->nstart - 5), 6); break;
	case L_OK_GAP_INSIDE: case L_GAP_INSIDE: case L_GAP_INSIDE_PART: {
		uint8_t *const p = s + 6 * (t->nstart - 4);
		p32(p, (uint32_t)t->gap_at + U + (t->bad == L_GAP_INSIDE_PART ? 8 : 0));
		p[5] = t->bad == L_GAP_INSIDE ? 0 : 0x40;
		break;
	}
	case L_GAP_BEGIN: REC(1)[2] |= 0x80, p32(s + 6, 8); break;       /* the first block 8 bytes later, and a start there */
	case L_LAST_POSITION: {      /* the last position becomes a block, the last record a position: the table ends inside the last block */
		uint8_t *const p = REC(last - 1);
		p64(p, (get64(p) & 0x3FFFF) | (get64(p + 9) & (uint64_t)0x3FFFF << 20) | (uint64_t)1 << 55), p[8] = 0;
		p[9 + 2] |= 4;
		break;
	}
	case L_PREDICTOR_LOW: REC(1)[7] |= 0x20; break;
	case L_STORED_FIRST: REC(item_of(t, 's', 0)->rec)[4] ^= 0x40; break;
	case L_SPLIT_ALL: {          /* the first half has all the packed bytes */
		const struct item *const m = item_of(t, 'k', U);
		uint8_t *const p = REC(m->rec);
		p64(p, (get64(p) & ~((uint64_t)0x1FFFF << 38)) | (uint64_t)(m->packed - 1) << 38);
		break;
	}
	case L_PAST_TOTAL: {         /* the last block starts past the end, and so the one before ends there */
		uint8_t *const p = REC(t->item[t->nitem - 1].rec);
		p64(p, (get64(p) & ~((uint64_t)0x3FFFF << 20)) | (t->total % U + 8) << 20);
		break;
	}
	case L_LAST: REC(last)[2] ^= 0x10; break;
	case L_OK_NO_TAIL: t->ntable = t->at_recs + 9 * t->nrec; break;
	case K_BYTE: t->packed[item_of(t, 'k', 0)->place + 9] ^= 0x60, t->packed[item_of(t, 'k', 0)->place + 8] ^= 0x60; break;
	default: break;
	}
}

/* files 3 and 4 are in folder 2 (uroot), 5 is a folder, 6 in it (small_title) */
static void hurt_image(struct title *t)
{
	uint8_t *const s = t->img + t->super;
	switch (t->bad) {
	case I_MAGIC: s[8] ^= 1; break;
	case I_VERSION: s[0] = 3; break;
	case I_MODE: s[0x1C] |= 4; break;
	case I_ROOT: s[0x48] = 1; break;
	case I_NONE: p64(s + 0x30, 0); break;
	case I_COUNT: p64(s + 0x30, 391); break;
	case I_COUNT_FEW: p64(s + 0x40, 2); break;
	case I_ROWS:       /* the rest of the table's inodes, which nothing names, each a folder with uroot's rows */
		p64(s + 0x30, 390);
		for (uint32_t i = t->nfile; i < 390; i++)
			memcpy(inode_at(t, i), inode_at(t, 2), 0xA8);
		break;
	case I_TABLE: p64(s + 0x40, UINT64_MAX), p64(s + 0x30, UINT64_MAX); break;
	case I_TABLE_PLACE: s[0xD8]++; break;
	case I_PAST: p32(row_at(t, 3), t->nfile); break;
	case I_KIND: p32(row_at(t, 3) + 4, 3); break;
	case I_PACKED: inode_at(t, 3)[4] |= 1; break;
	case I_SIZE: p64(inode_at(t, 3) + 8, UINT64_MAX); break;
	case I_PLACE: t->ps5 ? p64(inode_at(t, 3) + 0x60, UINT64_MAX - 5) : p32(inode_at(t, 3) + 0x64, UINT32_MAX - 1); break;
	case I_CLAIM:      /* each fits in the image, two of them do not */
		for (uint32_t i = 3; i < 5; i++) {
			uint8_t *const n = inode_at(t, i);
			p64(n + 8, t->total - B);
			if (t->ps5)
				p64(n + 0x60, 0);
			else
				p32(n + 0x60, (uint32_t)(t->total / B - 1)), p32(n + 0x64, 1), p32(n + 0x68, UINT32_MAX);
		}
		break;
	case I_ROW: row_at(t, 3)[12] += 8; break;
	case I_OK_ROW_FILLS: row_at(t, t->nfile - 1)[12] += 8; break;
	case I_ROW_FILLS: row_at(t, t->nfile - 1)[12] += 16; break;
	case I_ROW_TAIL: t->img[t->file[t->file[t->nfile - 1].parent].at + B - 3] = 1; break;
	case I_ROW_TYPE: row_at(t, 3)[4] = 6; break;
	case I_ROW_WRAP: p32(row_at(t, 3) + 8, 0xFFFFFFF0), p32(row_at(t, 3) + 12, 8); break;
	case I_NAME: row_at(t, 3)[17] = '/'; break;
	case I_NUL: row_at(t, 3)[17] = 0; break;
	case I_DOTS: row_at(t, 3)[8] = 2, memcpy(row_at(t, 3) + 16, "..", 2); break;       /* same row size: the name has 1 to 7 letters */
	case I_SAME: memcpy(row_at(t, 4) + 16, t->file[3].name, 4); break;
	case I_TWICE: p32(row_at(t, 4), 3); break;
	case I_LOOP: p32(row_at(t, 5), 2); break;
	case I_NO_ROOT: row_at(t, 2)[16] = 'x'; break;
	case L_OK_IN_GAP: case L_OK_OVER_GAP: {      /* a file inside the gap; one that begins before it and ends after it */
		struct file *const f = &t->file[3];
		const uint64_t before = t->bad == L_OK_OVER_GAP ? 1000 : 0;
		if (before)
			f->size = t->gap + 2 * before;
		p64(inode_at(t, 3) + 0x60, t->gap_at + 10 - before), p64(inode_at(t, 3) + 8, f->size);
		free(f->right);
		memcpy(f->right = malloc(f->size), t->img + t->gap_at + 10 - before, f->size);
		break;
	}
	case I_INDIRECT: p32(t->img + t->file[4].at + (uint64_t)t->file[4].blocks * B + 4, (uint32_t)(t->total / B)); break;
	case I_WORK: p64(inode_at(t, 5) + 0x60, t->file[3].at), p64(inode_at(t, 5) + 8, t->file[3].size), p64(inode_at(t, 3) + 8, 1); break;
	default: break;
	}
}

static void wrap(struct title *t)        /* pfs_image.dat and the block table into a package */
{
	const uint64_t whole = up(t->npacked, B);
	memset(room(t, whole - t->npacked), 0, whole - t->npacked);
	t->w = (struct w){ .ps5 = t->ps5, .kind = t->ps5 ? MARKER : ENCRYPTED, .ndata = (uint32_t)(whole / B), .tail = B, .content = t->packed, .table_file = t->bad == L_ZEROS ? NULL : t->table,
	                   .table_size = t->ntable, .unpacked = t->total + (t->bad == L_INODE ? B : 0), .hurt = t->bad == L_NONE ? H_NO_LAYOUT : H_NONE };
	if (t->ps5 && !t->small)
		t->w.kind = ENCRYPTED;
	build(&t->w);
	t->size = t->w.size;
	t->pkg = malloc(t->size);
	for (uint64_t at = 0; at < t->size; at += B)
		w_read(&t->w, at, t->pkg + at, t->size - at < B ? t->size - at : B);
	unbuild(&t->w);
}
static void finish(struct title *t)      /* from the inner image to the package */
{
	if (t->ps5)
		pack_ps5(t), hurt_table(t);
	else
		pack_ps4(t);
	wrap(t);
}
static void make(struct title *t)
{
	image(t);
	hurt_image(t);
	finish(t);
}
static void unmake(struct title *t)
{
	for (uint32_t i = 0; i < t->nfile; i++)
		if (!t->file[i].given || t->file[i].style != NIL)
			free(t->file[i].right);
	munmap(t->img, t->total);
	free(t->file), free(t->packed), free(t->table), free(t->item), free(t->start), free(t->pkg);
	*t = (struct title){ 0 };
}
static int t_read(void *ctx, uint64_t at, void *buf, size_t n)       /* from several threads when fail_at is 0 */
{
	struct title *const t = ctx;
	if (t->fail_at && ++t->reads == t->fail_at)
		return EIO;
	if (at > t->size || n > t->size - at) {
		expect("hostile", false, "a read past the end of the file");
		return EIO;
	}
	memcpy(buf, t->pkg + at, n);
	if (t->flip && t->flip >= at && t->flip - at < n)
		((uint8_t *)buf)[t->flip - at] ^= 0x40;
	return 0;
}

/* ---- titles ---- */

static void base(struct title *t)      /* 0 the super root, 1 the path table, 2 uroot */
{
	new_file(t, 0, true, "", 0, NIL);
	new_file(t, 0, false, t->ps5 ? "inode_flat_path_table" : "flat_path_table", 96, NOISE);
	new_file(t, 0, true, "uroot", 0, NIL);
}
static void small_title(struct title *t)
{
	t->small = true;
	base(t);
	new_file(t, 2, false, "text", 100000, TEXT);
	new_file(t, 2, false, "info", 14 * B - 9, NOISE);
	t->file[4].form = DIRECT;
	const uint32_t d = new_file(t, 2, true, "sub", 0, NIL);
	new_file(t, d, false, "zeros", 300000, NIL);
	new_file(t, d, false, "words", 2 * U, TEXT);
	new_file(t, d, false, "again", 2 * U, TEXT);          /* the same bytes as `words` */
	for (int i = 7; i < 9; i++) {
		t->file[i].given = true;
		content(t->file[i].right = malloc(2 * U), 2 * U, TEXT, 8);
	}
}

static void large_title(struct title *t)
{
	char name[256];
	base(t);
	uint32_t d = new_file(t, 2, true, "Data", 0, NIL);
	new_file(t, d, false, "stored.bin", 5 * U + 1234, NOISE);                  /* full stored blocks: packed size 0 in the table */
	new_file(t, d, false, "text.bin", 4 * U + 77, TEXT);
	new_file(t, d, false, "zeros.bin", 6 * U + 1, NIL);
	new_file(t, d, false, "filled.bin", 3 * U + 5000, FILLED);
	new_file(t, d, false, "mixed.bin", 9 * U + 4321, MIXED);
	t->file[t->nfile - 1].form = DIRECT;                                        /* PS4: over 12 blocks, through the indirect one */
	new_file(t, d, false, "direct.bin", 9 * B + 3, TEXT);
	t->file[t->nfile - 1].form = DIRECT;
	new_file(t, d, false, "empty", 0, NIL);
	new_file(t, d, false, "one", 1, NOISE);
	new_file(t, d, false, "block", B, TEXT);
	new_file(t, d, false, "README", 10, TEXT);
	new_file(t, d, false, "readme", 20, TEXT);
	new_file(t, d, false, "Mixed Case.TXT", 30, TEXT);
	for (int i = 0; i < 3; i++) {                                               /* three times the same bytes */
		snprintf(name, sizeof name, "same%d", i);
		const uint32_t n = new_file(t, d, false, name, 3 * U + 5, TEXT);
		struct file *const f = &t->file[n];
		f->given = true;
		content(f->right = malloc(f->size), f->size, MIXED, 999);
	}
	const uint32_t many = new_file(t, 2, true, "many", 0, NIL);                 /* a folder over 64 KiB */
	for (int i = 0; i < 3000; i++) {
		snprintf(name, sizeof name, "file-%04d%.*s", i * 7919 % 3000, i % 40, "-with-a-longer-name-with-a-longer-name-with");
		new_file(t, many, false, name, (uint64_t)(i * 37 % 3000), i % 3 ? TEXT : NOISE);
	}
	for (int i = 0; i < 40; i++) {                                              /* 40 levels, a file in each */
		snprintf(name, sizeof name, "level%d", i);
		d = new_file(t, i ? d : 2, true, name, 0, NIL);
		new_file(t, d, false, "here", (uint64_t)i * 10 + 1, TEXT);
	}
	memset(name, 'n', 255), name[255] = 0;
	new_file(t, 2, false, name, 100, TEXT);                                     /* the longest name */
	new_file(t, 2, true, "nothing", 0, NIL);
}

/* ---- the checks ---- */

static struct pkg_files *open_t(struct title *t, struct pkg_image **im, struct pkgf_err *e)
{
	const struct pkg_src s = { t_read, t, t->size };
	struct pkg_err o;
	*im = pkg_open(&s, NULL, &o);
	if (!*im) {
		*e = (struct pkgf_err){ .why = PKGF_OUTER, .outer = o };
		return NULL;
	}
	return pkg_files_open(*im, e);
}
static uint32_t find_file(const struct pkg_files *f, const struct title *t, uint32_t i)
{
	static _Thread_local char path[4096];
	size_t at = sizeof path - 1;
	path[at] = 0;
	for (uint32_t k = i; k != 2; k = t->file[k].parent) {
		const size_t n = strlen(t->file[k].name);
		at -= n, memcpy(path + at, t->file[k].name, n);
		path[--at] = '/';
	}
	return pkg_files_find(f, path + at, NULL);
}
static bool in_game(const struct title *t, uint32_t i)
{
	while (i > 2)
		i = t->file[i].parent;
	return i == 2;
}
/* how many files do not read as they must */
static int wrong(const struct pkg_files *f, const struct title *t, struct pkg_files_reader *rd, uint8_t *b, size_t piece, struct pkgf_err *first)
{
	int bad = 0;
	*first = (struct pkgf_err){ 0 };
	for (uint32_t i = 3; i < t->nfile; i++) {
		const struct file *const w = &t->file[i];
		struct pkg_files_stat st = { 0 };
		struct pkgf_err e;
		if (w->folder || !in_game(t, i))
			continue;
		const uint32_t n = find_file(f, t, i);
		bool ok = pkg_files_stat(f, n, &st) && !st.folder && st.size == w->size && !strcmp(pkg_files_name(f, n), w->name);
		uint64_t off = 0;
		int64_t got = 0;
		while (ok && (got = pkg_files_read(rd, n, off, b, piece, &e)) > 0) {
			ok = !memcmp(b, w->right + off, (size_t)got);
			off += (uint64_t)got;
		}
		if (got < 0 && !first->why)
			*first = e;
		bad += !(ok && !got && off == w->size);
	}
	return bad;
}

static void good(void)
{
	for (int ps5 = 0; ps5 < 2; ps5++) {
		struct title t = { .ps5 = ps5, .gap = ps5 ? 2 * U : 0 };
		struct pkg_image *im;
		struct pkgf_err e;
		const char *const what = ps5 ? "PS5" : "PS4";
		large_title(&t);
		make(&t);
		struct pkg_files *const f = open_t(&t, &im, &e);
		expect("good", f, "%s does not open: %s at %llu", what, pkgf_why_code(e.why), (unsigned long long)e.at);
		if (!f)
			return;
		struct pkg_files_reader *const rd = pkg_files_reader_new(f);
		uint8_t *const b = malloc(3 * U);
		int bad = wrong(f, &t, rd, b, 3 * U - 11, &e);
		expect("good", !bad, "%s: %d files read whole are not right (%s)", what, bad, pkgf_why_code(e.why));
		const struct pkg_files_counts *const n = pkg_files_count(f);
		uint32_t files = 0, folders = 0;
		uint64_t bytes = 0;
		for (uint32_t i = 3; i < t.nfile; i++)
			if (in_game(&t, i))
				t.file[i].folder ? folders++ : (files++, bytes += t.file[i].size);
		expect("good", n->files + n->folders == t.nfile && n->game_files == files && n->game_folders == folders && n->game_bytes == bytes && n->unpacked == t.total, "%s: counts", what);
		expect("good", n->stored && n->packed && (ps5 ? n->fill == t.seen_sort[2] && n->repeated && n->back && n->repeated + n->back == t.seen_sort[4] : n->zero == t.seen_sort[3] && n->zero),
		       "%s: sorts of block: %u stored, %u packed, %u of one byte, %u zeros, %u repeated, %u back; written %u again", what, n->stored, n->packed, n->fill, n->zero, n->repeated, n->back, t.seen_sort[4]);
		/* ranges of the large files, around the edges of blocks */
		uint64_t seed = 11;
		bad = 0;
		for (int i = 0; i < 1500; i++) {
			const uint32_t k = 4 + rnd(&seed, 6);
			const struct file *const w = &t.file[k];
			const uint64_t off = i % 2 ? rnd(&seed, (uint32_t)w->size + 100) : up(rnd(&seed, (uint32_t)w->size), i % 4 ? B : U) - rnd(&seed, 3);
			const size_t len = rnd(&seed, i % 8 ? 3000 : 3 * U), want = off >= w->size ? 0 : w->size - off < len ? w->size - off : len;
			const int64_t got = pkg_files_read(rd, find_file(f, &t, k), off, b, len, &e);
			bad += got != (int64_t)want || memcmp(b, w->right + (want ? off : 0), want);
		}
		expect("good", !bad, "%s: %d of 1500 ranges", what, bad);
		/* a list: each name of the large folder once, in the image's order */
		struct pkg_files_stat st, one;
		const uint32_t many = pkg_files_find(f, "many", NULL);
		uint32_t at = 0;
		bool ok = pkg_files_stat(f, many, &st) && st.folder && st.count == 3000;
		for (uint32_t i = 3; ok && i < t.nfile; i++)
			if (!strcmp(t.file[t.file[i].parent].name, "many"))
				ok = !strcmp(pkg_files_name(f, st.first + at), t.file[i].name) && pkg_files_stat(f, st.first + at++, &one) && one.parent == many;
		expect("good", ok && at == 3000, "%s: the list of a folder over 64 KiB", what);
		expect("good", pkg_files_stat(f, pkg_files_find(f, "nothing", NULL), &st) && st.folder && !st.count, "%s: an empty folder", what);
		/* paths */
		const uint32_t root = pkg_files_root(f), data = pkg_files_find(f, "Data", NULL), mixed = pkg_files_find(f, "/Data/Mixed Case.TXT", NULL);
		const struct { const char *path; uint32_t want; bool folded; } p[] = {
			{ "", root, false }, { "/", root, false }, { ".", root, false }, { "..", PKG_FILES_NONE, false }, { "Data/..", root, false }, { "Data/../..", PKG_FILES_NONE, false },
			{ "data", data, true }, { "Data//", data, false }, { "./Data/./", data, false }, { "DATA/mixed case.txt", mixed, true }, { "Data/Mixed Case.TXT", mixed, false },
			{ "Data/Mixed Case.TXT/", PKG_FILES_NONE, false }, { "Data/one/..", PKG_FILES_NONE, false }, { "Data/Mixed Case.TX", PKG_FILES_NONE, false }, { "Data/Mixed Case.TXTx", PKG_FILES_NONE, false },
			{ "Data/ReadMe", PKG_FILES_NONE, false }, { "none", PKG_FILES_NONE, false }, { "many/file-", PKG_FILES_NONE, false }, { "uroot", PKG_FILES_NONE, false },
		};
		expect("good", data != PKG_FILES_NONE && mixed != PKG_FILES_NONE, "%s: two paths", what);
		for (size_t i = 0; i < COUNT(p); i++) {
			bool folded = false;
			const uint32_t got = pkg_files_find(f, p[i].path, &folded);
			expect("good", got == p[i].want && (got == PKG_FILES_NONE || folded == p[i].folded), "%s: the path \"%s\": %u, not %u", what, p[i].path, got, p[i].want);
		}
		const uint32_t big = pkg_files_find(f, "Data/README", NULL), little = pkg_files_find(f, "Data/readme", NULL);
		expect("good", pkg_files_stat(f, big, &st) && st.size == 10 && pkg_files_stat(f, little, &st) && st.size == 20, "%s: two names equal but for case, each asked for exactly", what);
		met[PKGF_NOT_FILE] = pkg_files_read(rd, data, 0, b, 1, &e) < 0 && e.why == PKGF_NOT_FILE && pkg_files_read(rd, t.nfile, 0, b, 1, &e) < 0 && e.why == PKGF_NOT_FILE;
		expect("good", met[PKGF_NOT_FILE] && !pkg_files_read(rd, big, 10, b, 1, &e) && !pkg_files_read(rd, big, UINT64_MAX, b, 1, &e), "%s: a folder, a number past the list, an offset past the end", what);
		printf("[pkg_files] %s: %u files, %u folders, %llu bytes in a package of %llu; %u stored, %u packed, %u of one byte, %u zeros, %u repeated, %u back; index %llu bytes\n",
		       what, n->files, n->folders, (unsigned long long)n->unpacked, (unsigned long long)t.size, n->stored, n->packed, n->fill, n->zero, n->repeated, n->back, (unsigned long long)n->memory);
		free(b);
		pkg_files_reader_free(rd), pkg_files_close(f), pkg_close(im), unmake(&t);
	}
}

static void deep(void)
{
	struct title t = { 0 };
	const uint32_t blocks = 12 + 2 * 16384 + 3, k[] = { 0, 11, 12, 12 + 16383, 12 + 16384, 12 + 2 * 16384 - 1, 12 + 2 * 16384, 12 + 2 * 16384 + 2 };
	base(&t);
	new_file(&t, 2, false, "deep", (uint64_t)blocks * B, NIL);
	t.file[3].form = DIRECT;
	t.file[3].given = true;                   /* the image is zeros; what is not is put there by hand */
	image(&t);
	for (size_t i = 0; i < COUNT(k); i++)
		memset(t.img + t.file[3].at + (uint64_t)(blocks - 1 - k[i]) * B, (int)i + 1, B);
	finish(&t);
	struct pkg_image *im;
	struct pkgf_err e = { 0 };
	struct pkg_files *const f = open_t(&t, &im, &e);
	struct pkg_files_reader *const rd = f ? pkg_files_reader_new(f) : NULL;
	expect("deep", rd, "does not open: %s", pkgf_why_code(e.why));
	for (size_t i = 0; rd && i < COUNT(k); i++) {
		uint8_t b[3];
		const uint64_t at = (uint64_t)k[i] * B;
		const int64_t got = pkg_files_read(rd, pkg_files_find(f, "deep", NULL), at ? at - 1 : 0, b, 3, &e);
		const uint8_t before = i && k[i] == k[i - 1] + 1 ? (uint8_t)i : 0, me = (uint8_t)(i + 1);
		expect("deep", got == 3 && b[0] == (at ? before : me) && b[1] == me && b[2] == me, "block %u: %lld, %u %u %u", k[i], (long long)got, b[0], b[1], b[2]);
	}
	pkg_files_reader_free(rd), pkg_files_close(f), pkg_close(im);
	unmake(&t);
}

struct job { const struct pkg_files *f; const struct title *t; uint64_t seed; int bad, done; };
static void *reads(void *p)
{
	struct job *const j = p;
	struct pkg_files_reader *const rd = pkg_files_reader_new(j->f);
	uint8_t *const b = malloc(U);
	for (; rd && j->done < 1500; j->done++) {
		const uint32_t k = 3 + rnd(&j->seed, j->done % 2 ? 7 : j->t->nfile - 3);
		const struct file *const w = &j->t->file[k];
		struct pkgf_err e;
		if (w->folder || !w->size)
			continue;
		const uint64_t off = rnd(&j->seed, (uint32_t)w->size);
		const size_t len = 1 + rnd(&j->seed, 5000), want = w->size - off < len ? w->size - off : len;
		j->bad += pkg_files_read(rd, find_file(j->f, j->t, k), off, b, len, &e) != (int64_t)want || memcmp(b, w->right + off, want);
	}
	free(b);
	pkg_files_reader_free(rd);
	return NULL;
}
static void threads(void)
{
	for (int ps5 = 0; ps5 < 2; ps5++) {
		struct title t = { .ps5 = ps5 };
		struct pkg_image *im;
		struct pkgf_err e;
		large_title(&t);
		make(&t);
		struct pkg_files *const f = open_t(&t, &im, &e);
		struct job j[4];
		pthread_t th[4];
		expect("threads", f, "does not open: %s", pkgf_why_code(e.why));
		for (int i = 0; f && i < 4; i++) {
			j[i] = (struct job){ f, &t, 100 + (uint64_t)i, 0, 0 };
			pthread_create(&th[i], NULL, reads, &j[i]);
		}
		for (int i = 0; f && i < 4; i++) {
			pthread_join(th[i], NULL);
			expect("threads", !j[i].bad && j[i].done == 1500, "%s, thread %d: %d of %d reads are wrong", ps5 ? "PS5" : "PS4", i, j[i].bad, j[i].done);
		}
		pkg_files_close(f), pkg_close(im), unmake(&t);
	}
}

static void small(struct title *t, bool ps5, enum bad bad)
{
	*t = (struct title){ .ps5 = ps5, .bad = bad };
	small_title(t);
	if (bad == L_GAP || (bad >= L_GAP_INSIDE && bad <= L_OK_OVER_GAP))
		t->gap = 2 * U;
	else if (bad == L_GAP_PART)
		t->gap = 2 * U + 100;
	if (bad == I_PATH || bad == I_OK_PATH) {
		char name[256];
		uint32_t d = 2;
		memset(name, 'p', 255), name[255] = 0;
		for (int i = 0; i < 4; i++) {    /* 4 names of 255 and their /: 1024 bytes; or one byte less */
			name[i == 3 && bad == I_OK_PATH ? 254 : 255] = 0;
			d = new_file(t, d, i < 3, name, i < 3 ? 0 : 50, TEXT);
		}
	}
	if (bad == I_ROW_TAIL || bad == I_OK_ROW_TAIL || bad == I_OK_ROW_FILLS || bad == I_ROW_FILLS) {     /* a folder whose rows leave 8 bytes of its block (the last case: 16): 2 of 24, 255 of 256, one of 200 (192) */
		char name[256];
		const uint32_t d = new_file(t, 2, true, "full", 0, NIL);
		for (int i = 0; i < 256; i++) {
			snprintf(name, sizeof name, "%03d%0*d", i, i < 255 ? 236 : bad == I_ROW_FILLS ? 165 : 173, 0);
			new_file(t, d, false, name, 0, NIL);
		}
	}
	if (bad == L_UNIT || bad == L_OK_UNIT)
		new_file(t, 2, false, "large", 9 * U, NOISE);
	t->stored = bad == L_UNIT || bad == L_OK_UNIT || bad == L_PAST_TOTAL;
	if (bad == I_WORK)          /* a folder of over 2 GiB of zeros: some 200 KiB in the package */
		t->file[3].size = UINT64_C(9) << 28, t->file[3].style = NIL, t->file[3].given = true;
	make(t);
}
/* opens the package and reads every file: the first reason met, OK if every byte is right; *files: how many are not */
static struct pkgf_err outcome(struct title *t, int *files)
{
	struct pkg_image *im;
	struct pkgf_err e;
	struct pkg_files *const f = open_t(t, &im, &e);
	*files = -1;
	if (f) {
		struct pkg_files_reader *const rd = pkg_files_reader_new(f);
		uint8_t *const b = malloc(U);
		*files = wrong(f, t, rd, b, 100000, &e);
		free(b);
		pkg_files_reader_free(rd);
	}
	pkg_files_close(f), pkg_close(im);
	return e;
}

static double seconds(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec;
}

/* ---- the layouts a public builder writes, and what the open counts ---- */

/* 400 small files, a gap of one unit after every 28 or 30 that start in one; every third is empty or over a block */
static void gaps(void)
{
	for (int slots = SLOT_NONE; slots <= SLOT_PLAIN; slots++) {
		struct title t = { .ps5 = true, .slots = slots };
		char name[32];
		int files;
		base(&t);
		for (int i = 0; i < 400; i++) {
			snprintf(name, sizeof name, "small-%03d", i);
			new_file(&t, 2, false, name, i % 50 == 7 ? 0 : i % 90 == 11 ? 3 * U + 5 : 200 + (uint64_t)i, i % 3 ? TEXT : NOISE);
		}
		make(&t);
		const struct pkgf_err e = outcome(&t, &files);
		expect("gaps", t.nhole >= 8 && !e.why && !files, "%u gaps, starts of kind %d: %s at %llu, %d files wrong", t.nhole, slots, pkgf_why_code(e.why), (unsigned long long)e.at, files);
		unmake(&t);
	}
}

static void blocks(void)
{
	/* three files of the same bytes, one block each, at one place: the second read as differences (kind bit 2), the third a repeat, of the
	 * last block there and not of the first. Each asked for after another, so a cache that knows them by their place alone gives the wrong one.
	 * A fourth says its first half is a byte longer, which it is not: refused, whatever the cache has */
	struct title t = { .ps5 = true, .each = true };
	struct pkg_image *im;
	struct pkgf_err e;
	base(&t);
	for (int i = 0; i < 4; i++) {
		const uint32_t n = new_file(&t, 2, false, (const char *[]){ "one", "two", "three", "four" }[i], U, TEXT);
		t.file[n].given = true;
		content(t.file[n].right = malloc(U), U, TEXT, 5);
	}
	image(&t);
	plan_ps5(&t);
	struct item *m[4];
	for (uint32_t i = 0, n = 0; i < t.nitem; i++)
		if (n < 4 && t.item[i].from == t.file[3 + n].at)
			m[n++] = &t.item[i];
	m[1]->sort = 'k', m[1]->a |= 2, m[1]->b |= 2, m[2]->sort = 'r', m[3]->sort = 'k', m[3]->first++;
	struct kraken_scratch *const s = malloc(sizeof *s);
	const struct kraken_block k = { t.packed + m[1]->place, m[1]->packed, U, m[1]->first, { m[1]->a, m[1]->b } };
	expect("blocks", m[1]->place == m[0]->place && m[2]->place == m[0]->place && !kraken_unpack(s, &k, t.file[4].right, U) && memcmp(t.file[3].right, t.file[4].right, U),
	       "the bytes do not read as two different blocks");
	free(s);
	memcpy(t.file[5].right, t.file[4].right, U);
	table_ps5(&t);
	wrap(&t);
	struct pkg_files *const f = open_t(&t, &im, &e);
	struct pkg_files_reader *const rd = f ? pkg_files_reader_new(f) : NULL;
	uint8_t *const b = malloc(U);
	expect("blocks", rd, "blocks at one place: %s", pkgf_why_code(e.why));
	static const uint8_t order[] = { 3, 4, 3, 5, 3, 5, 4 };
	for (size_t i = 0; rd && i < COUNT(order); i++)
		expect("blocks", pkg_files_read(rd, find_file(f, &t, order[i]), 0, b, U, &e) == U && !memcmp(b, t.file[order[i]].right, U), "read %zu, file %u, is another block's", i, order[i]);
	expect("blocks", rd && pkg_files_read(rd, find_file(f, &t, 3), 0, b, U, &e) == U && pkg_files_read(rd, find_file(f, &t, 6), 0, b, U, &e) < 0 && e.why == PKGF_KRAKEN,
	       "a wrong first size, after the same bytes with the right one: %s", pkgf_why_code(e.why));
	free(b);
	pkg_files_reader_free(rd), pkg_files_close(f), pkg_close(im), unmake(&t);

	/* the zeros after the table: up to a multiple of 8, then the footer. Seven tables, so that each way to that multiple is met */
	unsigned pads = 0;
	for (uint32_t extra = 0; extra < 8; extra++)
		for (int i = 0; i < 4; i++) {
			static const uint32_t foot[] = { 0, 8, 12, 13 };
			int files;
			t = (struct title){ .ps5 = true, .small = true, .stored = 1, .foot = foot[i] + 1 };
			base(&t);
			new_file(&t, 2, false, "text", 5 + extra * U, TEXT);
			make(&t);
			pads |= 1u << -(9 * t.nrec) % 8;
			e = outcome(&t, &files);
			expect("blocks", foot[i] < 13 ? !e.why && !files : e.why == PKGF_LAYOUT_SIZE, "%u zeros, then %u: %s", -(9 * t.nrec) % 8, foot[i], pkgf_why_code(e.why));
			unmake(&t);
		}
	expect("blocks", pads == 0xFF, "the ends met: %#x", pads);
}

static void failed(void)
{
	struct title t = { .stored = 2 };
	struct pkg_image *im;
	struct pkgf_err e;
	uint8_t b[64];
	int refused = 0, bad = 0;
	base(&t);
	new_file(&t, 2, false, "one", 20 * B, NOISE), new_file(&t, 2, false, "two", 20 * B, NOISE);
	t.file[3].form = t.file[4].form = DIRECT;
	make(&t);
	struct pkg_files *const f = open_t(&t, &im, &e);
	expect("failed", f, "does not open: %s", pkgf_why_code(e.why));
	for (int n = 1; f && n < 20; n++) {
		struct pkg_files_reader *const rd = pkg_files_reader_new(f);
		for (int i = 0; i < 3; i++) {       /* one, two with a read that fails, one again */
			const uint32_t k = i == 1 ? 4 : 3;
			t.fail_at = i == 1 ? n : 0, t.reads = 0;
			const int64_t got = pkg_files_read(rd, find_file(f, &t, k), 19 * B + 7, b, sizeof b, &e);
			i == 1 && got < 0 ? refused++ : (bad += got != sizeof b || memcmp(b, t.file[k].right + 19 * B + 7, sizeof b));
		}
		pkg_files_reader_free(rd);
	}
	expect("failed", refused >= 3 && !bad, "%d reads failed, %d after or without a failure are wrong", refused, bad);
	t.fail_at = 0;
	pkg_files_close(f), pkg_close(im), unmake(&t);
}

/* the least value of one of the open's two bounds that opens a package, found by halves */
static uint64_t least(struct title *t, uint64_t *bound)
{
	struct pkg_image *im;
	struct pkgf_err e;
	uint64_t a = 1, b = UINT64_C(1) << 32;
	while (a < b) {
		*bound = a + (b - a) / 2;
		struct pkg_files *const f = open_t(t, &im, &e);
		expect("work", f || e.why == PKGF_WORK, "%s", pkgf_why_code(e.why));
		f ? (b = *bound) : (a = *bound + 1);
		pkg_files_close(f), pkg_close(im);
	}
	*bound = 0;
	return a;
}
/* folder `sub` (5) of small_title moved over other bytes, all zeros */
static uint64_t least_with(uint64_t *bound, int stored, bool in_gap, uint64_t size)
{
	struct title t = { .ps5 = true, .gap = 2 * U, .stored = stored, .each = true };
	small_title(&t);
	image(&t);
	p64(inode_at(&t, 5) + 0x60, in_gap ? t.gap_at : t.file[6].at), p64(inode_at(&t, 5) + 8, size);
	finish(&t);
	const uint64_t n = least(&t, bound);
	unmake(&t);
	return n;
}
static void work(void)
{
	const uint64_t one = least_with(&pkgf_work, 0, true, B), four = least_with(&pkgf_work, 0, true, 4 * B), packed = least_with(&pkgf_work, 0, false, B),
	               plain = least_with(&pkgf_outer, 1, true, B), stored = least_with(&pkgf_outer, 1, false, B),
	               plain_k = least_with(&pkgf_outer, 0, true, B), packed_k = least_with(&pkgf_outer, 0, false, B);
	expect("work", four - one == 3 * B, "3 blocks more of a gap count %llu bytes", (unsigned long long)(four - one));
	expect("work", packed - one == U, "a block of 256 KiB unpacked for 64 KiB of it counts %llu bytes more than a gap", (unsigned long long)(packed - one));
	expect("work", stored - plain >= 1 && stored - plain <= 3, "64 KiB of a stored block count %llu outer blocks", (unsigned long long)(stored - plain));
	expect("work", packed_k - plain_k >= 1 && packed_k - plain_k <= 2, "a packed block of 16 bytes counts %llu outer blocks", (unsigned long long)(packed_k - plain_k));

	/* folders in no order of the tree or of the inodes, four in each packed block: read in one of those, each block would be unpacked for each */
	struct title t = { .ps5 = true, .small = true, .apart = true };
	struct pkg_image *im;
	struct pkgf_err e;
	uint32_t top = 2, mid = 2;
	base(&t);
	for (int i = 0; i < 640; i++) {
		char name[32];
		snprintf(name, sizeof name, "d%03d", i);
		const uint32_t n = new_file(&t, i % 32 ? i % 8 ? mid : top : 2, true, name, 0, NIL);
		top = i % 32 ? top : n, mid = i % 8 ? mid : n;
		new_file(&t, n, false, "f", 300, TEXT);
	}
	if (t.nfile % 389 == 0)
		abort();                /* then not every folder has a place */
	make(&t);
	const uint64_t need = least(&t, &pkgf_work), outer = least(&t, &pkgf_outer), lists = t.total - t.super;
	expect("work", need + B >= 2 * lists && need < 2 * lists + 4 * U, "lists of %llu bytes, each given and unpacked once, count %llu", (unsigned long long)lists, (unsigned long long)need);
	expect("work", outer <= t.w.n, "%llu outer blocks read, of %u", (unsigned long long)outer, t.w.n);
	pkgf_work = U + 0xE0 + 2 * B;        /* the superblock, and 2 blocks: the table has 4, refused before its memory is asked for */
	struct pkg_files *const f = open_t(&t, &im, &e);
	expect("work", !f && e.why == PKGF_WORK && e.at == (t.nfile + 389) / 390, "a table over the bound: %s at %llu", pkgf_why_code(e.why), (unsigned long long)e.at);
	pkgf_work = 0;
	pkg_files_close(f), pkg_close(im), unmake(&t);
}

/* one folder of names that differ at their end alone (alike), or at once: the seconds of processor time its open took */
static double long_names(bool alike)
{
	enum { N = 200000 };
	struct title t = { .ps5 = true, .small = true, .stored = 1 };
	struct pkg_image *im;
	struct pkgf_err e;
	uint64_t seed = 77;
	char name[256];
	const uint32_t inodes = (N + 3 + 389) / 390;
	base(&t);
	/* the superblock, a table with room and the rows are written here: image() is for names by the thousand */
	const uint32_t d = new_file(&t, 2, true, "names", 0, NIL), per = (B - 48) / 272;
	image(&t);
	const uint64_t size = (uint64_t)(N / per + 3) * B, place = up(t.total, U) + (uint64_t)inodes * B;
	uint8_t *const img = mmap(NULL, place + size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	munmap(t.img, t.total);
	t.img = img, t.super = up(t.gap_at, B), t.total = place + size;
	uint8_t *const s = img + t.super;
	p64(s, 2), p64(s + 8, 0x01332A0B), p16(s + 0x1C, 0x18), p32(s + 0x20, B), p64(s + 0x30, N + 4), p64(s + 0x40, (N + 4 + 389) / 390), p64(s + 0xD8, t.super / B + 1);
	uint64_t at = place;
	for (uint32_t i = 0; i < 4; i++) {
		uint8_t *const n = inode_at(&t, i);
		p16(n, i == 1 ? 0x816D : 0x416D);
		if (i != 1)
			p64(n + 8, i == d ? size - 2 * B : B), p64(n + 0x60, at), at += i == d ? 0 : B;
	}
	row(img + place, 0, 1, 2, "inode_flat_path_table"), row(img + place, 40, 2, 3, "uroot"), row(img + place + B, 0, d, 3, "names");
	for (uint32_t i = 0; i < N; i++) {
		memset(name, 'a', 255), name[255] = 0;
		for (int k = 0; k < 240; k += 5)
			name[k] = rnd(&seed, 2) ? 'A' : 'a';
		const unsigned long long own = i * UINT64_C(2654435761) % 0xFFFFFFFF;
		if (alike)
			snprintf(name + 240, 16, "%015llx", own);
		else
			snprintf(name, 9, "%08llx", own), name[8] = 'a';
		p16(inode_at(&t, 4 + i), 0x816D);
		row(img + at + (uint64_t)(i / per) * B, i % per * 272, 4 + i, 2, name);
	}
	finish(&t);
	im = NULL;
	const clock_t from = clock();
	struct pkg_files *const f = open_t(&t, &im, &e);
	const double took = (double)(clock() - from) / CLOCKS_PER_SEC;
	expect("names", f, "does not open: %s at %llu", pkgf_why_code(e.why), (unsigned long long)e.at);
	struct pkg_files_stat st = { 0 };
	const uint32_t dir = f ? pkg_files_find(f, "names", NULL) : 0;
	int bad = 0;
	if (f)
		pkg_files_stat(f, dir, &st);
	for (uint32_t i = 0; f && alike && i < N; i += 7) {
		char path[300];
		bool folded;
		const char *const n = pkg_files_name(f, st.first + i);
		snprintf(path, sizeof path, "names/%s", n);
		bad += pkg_files_find(f, path, &folded) != st.first + i || folded;
		path[6] ^= 0x20;
		bad += pkg_files_find(f, path, &folded) != st.first + i || !folded;
	}
	expect("names", st.count == N && !bad, "%u names, %d not found", st.count, bad);
	printf("[pkg_files] %d names of 255 bytes in one folder, %s: opened in %.2f s of processor time\n", N, alike ? "alike in 240" : "each its own from the start", took);
	pkg_files_close(f), pkg_close(im);
	unmake(&t);
	return took;
}
static void names(void)
{
	/* against each other, not against the clock: the machine may be slow or busy. 5 times as long when each comparison read whole names */
	const double apart = long_names(false), alike = long_names(true);
#if !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
	expect("names", alike < 3 * apart, "names alike take %.2f s, others %.2f", alike, apart);
#else
	(void)apart, (void)alike;
#endif
}

static void hostile(void)
{
	static const struct { enum bad bad; int only; enum pkgf_why want; const char *what; } c[] = {      /* only: 4 PS4, 5 PS5 */
		{ OK, 0, PKGF_OK, "nothing wrong" },
		{ L_OK_STORED, 5, PKGF_OK, "the stored mark on a stored block" },
		{ L_OK_NO_TAIL, 5, PKGF_OK, "a table that ends at its last record" },
		{ L_OK_REPEAT_FIRST, 5, PKGF_OK, "a repeat with another first size: the block it repeats has the right one" },
		{ L_OK_REPEAT_KIND, 5, PKGF_OK, "a repeat with other kinds" },
		{ L_OK_GAP_MARK, 5, PKGF_OK, "a gap whose start has mark 0" },
		{ L_OK_GAP_START, 5, PKGF_OK, "a gap whose own start is not in the table" },
		{ L_OK_GAP_INSIDE, 5, PKGF_OK, "a marked start one unit inside a gap" },
		{ L_OK_IN_GAP, 5, PKGF_OK, "a file inside a gap" },
		{ L_OK_OVER_GAP, 5, PKGF_OK, "a file from before a gap to after it" },
		{ L_OK_UNIT, 5, PKGF_OK, "255 blocks in one unit" },
		{ I_OK_PATH, 0, PKGF_OK, "a path of 1023 bytes" },
		{ I_OK_ROW_TAIL, 0, PKGF_OK, "a folder with 8 zeros after its last row, to its block's end" },
		{ I_OK_ROW_FILLS, 0, PKGF_OK, "a last row 8 bytes longer, to its block's end" },
		{ L_NONE, 5, PKGF_NO_LAYOUT, "no block table" },
		{ L_ZEROS, 5, PKGF_LAYOUT_FORM, "a block table of zeros" },
		{ L_CODEC, 5, PKGF_LAYOUT_FORM, "another codec" },
		{ L_KEYS, 5, PKGF_LAYOUT_KEY, "two keys" },
		{ L_KEY, 5, PKGF_LAYOUT_KEY, "a position with key 1" },
		{ L_PACKED, 5, PKGF_LAYOUT_PACKED, "one packed block more" },
		{ L_COUNT, 5, PKGF_LAYOUT_SIZE, "more starts than the file has room for" },
		{ L_TAIL, 5, PKGF_LAYOUT_SIZE, "a byte after the last record" },
		{ L_TAIL_32, 5, PKGF_LAYOUT_SIZE, "16 bytes more after the last record" },
		{ L_ORDER, 5, PKGF_LAYOUT_STARTS, "starts out of order" },
		{ L_FIRST, 5, PKGF_LAYOUT_STARTS, "a first start that is not 0" },
		{ L_EDGE, 5, PKGF_LAYOUT_STARTS, "a start inside a block" },
		{ L_MARK, 5, PKGF_LAYOUT_STARTS, "a start's mark with another value" },
		{ L_GROUP, 5, PKGF_LAYOUT_GROUPS, "a unit's block one later" },
		{ L_GROUP_BACK, 5, PKGF_GAP, "a unit's block one earlier: a block of the unit before moves up, and leaves a hole" },
		{ L_GROUP_END, 5, PKGF_LAYOUT_GROUPS, "the unit after the last one" },
		{ L_NO_POSITION, 5, PKGF_RECORD_ORDER, "no position first" },
		{ L_TWO, 5, PKGF_RECORD_ORDER, "two positions" },
		{ L_BLOCK, 5, PKGF_RECORD_PLACE, "a position whose two places differ" },
		{ L_FAR, 5, PKGF_RECORD_PLACE, "a position past the packed image" },
		{ L_SHUFFLED, 5, PKGF_SHUFFLED, "a shuffled block" },
		{ L_PREDICTOR, 5, PKGF_RECORD_FORM, "a predictor" },
		{ L_BIT19, 5, PKGF_RECORD_FORM, "bit 19 before the last record" },
		{ L_MARK_KRAKEN, 5, PKGF_BLOCK_SIZES, "the stored mark on a Kraken block" },
		{ L_KIND, 5, PKGF_BLOCK_SIZES, "kind 0" },
		{ L_SPLIT, 5, PKGF_BLOCK_SIZES, "a first half larger than the block" },
		{ L_REPEAT, 5, PKGF_REPEAT, "a repeat of no block" },
		{ L_REPEAT_EARLY, 5, PKGF_REPEAT, "a repeat before the block it repeats" },
		{ L_REPEAT_SIZE, 5, PKGF_REPEAT, "a repeat of a block of another size" },
		{ L_GAP, 5, PKGF_GAP, "a gap with no start where it ends" },
		{ L_GAP_INSIDE, 5, PKGF_GAP, "a start inside a gap, not marked" },
		{ L_GAP_INSIDE_PART, 5, PKGF_GAP, "a marked start inside a gap, not at a whole unit" },
		{ L_GAP_BEGIN, 5, PKGF_GAP, "a first block 8 bytes late" },
		{ L_LAST_POSITION, 5, PKGF_RECORD_ORDER, "a position as the last record" },
		{ L_PREDICTOR_LOW, 5, PKGF_RECORD_FORM, "a predictor, its lowest bit" },
		{ L_STORED_FIRST, 5, PKGF_BLOCK_SIZES, "a stored block with another first size" },
		{ L_SPLIT_ALL, 5, PKGF_BLOCK_SIZES, "a first half with all the packed bytes" },
		{ L_PAST_PACKED, 5, PKGF_RECORD_PLACE, "a block one byte past the packed image" },
		{ L_PAST_TOTAL, 5, PKGF_TOTAL, "a block past the unpacked image's end" },
		{ L_UNIT, 5, PKGF_UNIT_BLOCKS, "256 blocks in one unit" },
		{ K_FILL, 5, PKGF_OK, "a block of one byte repeated that is not zero" },
		{ K_FILL_HALF, 5, PKGF_OK, "the same, its second half alone" },
		{ L_GAP_PART, 5, PKGF_GAP, "a gap that is not whole units" },
		{ L_LAST, 5, PKGF_TOTAL, "a last record at another place" },
		{ L_INODE, 0, PKGF_TOTAL, "another unpacked size in the outer inode" },
		{ K_BYTE, 5, PKGF_KRAKEN, "a damaged Kraken block with a right digest" },
		{ Z_MAGIC, 4, PKGF_PFSC_FORM, "no PFSC magic" },
		{ Z_VERSION, 4, PKGF_PFSC_FORM, "PFSC version 3" },
		{ Z_HALF, 4, PKGF_PFSC_FORM, "PFSC blocks of 32 KiB" },
		{ Z_PLACE, 4, PKGF_PFSC_TABLE, "the offsets at 2^64 - 8" },
		{ Z_LENGTH, 4, PKGF_PFSC_TABLE, "a length that is not whole blocks" },
		{ Z_COUNT, 4, PKGF_PFSC_TABLE, "2^48 blocks" },
		{ Z_FALL, 4, PKGF_PFSC_TABLE, "a block of 0 bytes" },
		{ Z_FIRST, 4, PKGF_PFSC_TABLE, "a first block that is not where the header says" },
		{ Z_LAST, 4, PKGF_PFSC_TABLE, "an offset past the packed image" },
		{ Z_BYTE, 4, PKGF_ZLIB, "a damaged zlib block with a right digest" },
		{ Z_SHORT, 4, PKGF_ZLIB, "a zlib block one byte short" },
		{ Z_LONG, 4, PKGF_ZLIB, "a byte after a zlib stream" },
		{ I_MAGIC, 0, PKGF_SUPER, "no inner superblock magic" },
		{ I_VERSION, 0, PKGF_SUPER_FORM, "inner version 3" },
		{ I_MODE, 0, PKGF_SUPER_FORM, "an encrypted inner image" },
		{ I_ROOT, 0, PKGF_SUPER_FORM, "a super root that is not inode 0" },
		{ I_TABLE_PLACE, 5, PKGF_SUPER_FORM, "the inode table elsewhere" },
		{ I_NONE, 0, PKGF_INODE_COUNT, "no inodes" },
		{ I_COUNT, 0, PKGF_INODE_COUNT, "more inodes than the table holds" },
		{ I_COUNT_FEW, 0, PKGF_INODE_COUNT, "a table one block longer than its inodes need" },
		{ I_TABLE, 0, PKGF_INODE_COUNT, "2^64 - 1 blocks of inodes" },
		{ I_PAST, 0, PKGF_INODE_NUMBER, "a row's inode is the count" },
		{ I_KIND, 0, PKGF_INODE_MODE, "a file's inode in a folder's row" },
		{ I_PACKED, 0, PKGF_INODE_FORM, "a compressed inner file" },
		{ I_SIZE, 0, PKGF_INODE_SIZE, "a size of 2^64 - 1" },
		{ I_PLACE, 5, PKGF_INODE_SIZE, "a place near 2^64" },
		{ I_PLACE, 4, PKGF_BLOCK_NUMBER, "a block number near 2^32" },
		{ I_INDIRECT, 4, PKGF_BLOCK_NUMBER, "an indirect block's pointer past the image" },
		{ I_CLAIM, 0, PKGF_CLAIM, "two files that are each nearly the whole image" },
		{ I_ROW, 0, PKGF_ROW, "a row size that is not its name's" },
		{ I_ROW_FILLS, 0, PKGF_ROW, "a last row 16 bytes longer, to its block's end: a row had room there" },
		{ I_ROW_TAIL, 0, PKGF_ROW, "a byte after the last row that has room" },
		{ I_ROW_TYPE, 0, PKGF_ROW, "a row type 6" },
		{ I_ROW_WRAP, 0, PKGF_ROW, "a name length that wraps the row size" },
		{ I_NAME, 0, PKGF_ROW_NAME, "a name with /" },
		{ I_NUL, 0, PKGF_ROW_NAME, "a name with a zero byte" },
		{ I_DOTS, 0, PKGF_ROW_NAME, "a file named .." },
		{ I_SAME, 0, PKGF_SAME_NAME, "two files of one name" },
		{ I_TWICE, 0, PKGF_TWICE, "a file's inode twice" },
		{ I_LOOP, 0, PKGF_TWICE, "a folder inside itself" },
		{ I_ROWS, 0, PKGF_TWICE, "more names than inodes, in folders nothing names" },
		{ I_PATH, 0, PKGF_PATH, "a path of 1024 bytes" },
		{ I_NO_ROOT, 0, PKGF_NO_ROOT, "no uroot" },
		{ I_WORK, 5, PKGF_WORK, "a folder of 2.25 GiB" },
	};
	struct title t;
	int files;
	for (size_t i = 0; i < COUNT(c); i++)
		for (int ps5 = 0; ps5 < 2; ps5++) {
			if (c[i].only && c[i].only != 4 + ps5)
				continue;
			small(&t, ps5, c[i].bad);
			const double from = seconds();
			const struct pkgf_err e = outcome(&t, &files);
			const double took = seconds() - from;
			expect("hostile", e.why == c[i].want && (e.why || !files), "%s, %s: %s (at %llu; %s; %d files wrong), not %s", ps5 ? "PS5" : "PS4", c[i].what, pkgf_why_code(e.why),
			       (unsigned long long)e.at, pkg_why_code(e.outer.why), files, pkgf_why_code(c[i].want));
			met[e.why] = true;
			if (c[i].bad == I_WORK)
				printf("[pkg_files] a package of %llu bytes that asks for the most work: refused after %.2f s\n", (unsigned long long)t.size, took);
			unmake(&t);
		}
	/* the digests come first: a damaged block is refused by the outer reader and never reaches a decoder */
	for (int ps5 = 0; ps5 < 2; ps5++) {
		small(&t, ps5, OK);
		const uint64_t k = ps5 ? item_of(&t, 'k', 0)->place : get64(t.packed + 0x400 + 8 * (t.file[3].at / B));
		uint64_t at = 0;
		for (uint64_t i = B; ps5 && i + B <= t.size && !at; i += B)      /* in clear: the block of the package that holds it */
			at = !memcmp(t.pkg + i, t.packed + k / B * B, B) ? i + k % B + 9 : 0;
		if (!ps5)       /* encrypted: found by its number, data_at() */
			at = t.w.base + (uint64_t)data_at(&t.w, (uint32_t)(k / B)) * B + k % B + 9;
		t.flip = at;
		const struct pkgf_err e = outcome(&t, &files);
		expect("hostile", at && e.why == PKGF_OUTER && e.outer.why == PKG_BLOCK_DIGEST, "%s, a byte of a packed block: %s, %s", ps5 ? "PS5" : "PS4", pkgf_why_code(e.why), pkg_why_code(e.outer.why));
		met[e.why] = true;
		t.flip = 0;
		/* a source whose reads fail, each in turn */
		t.fail_at = 1 << 30, t.reads = 0;
		(void)outcome(&t, &files);
		const int n = t.reads;
		int bad = 0;
		for (t.fail_at = 1; t.fail_at <= n; t.fail_at += 1 + n / 60) {
			t.reads = 0;
			const struct pkgf_err x = outcome(&t, &files);
			bad += x.why != PKGF_OUTER || x.outer.why != PKG_IO;
		}
		expect("hostile", !bad, "%s: %d of the failed reads are not told", ps5 ? "PS5" : "PS4", bad);
		unmake(&t);
	}
	for (int i = PKGF_OK + 1; i < PKGF_WHYS; i++)
		expect("hostile", met[i] || i == PKGF_MEMORY || i == PKGF_NOT_FILE, "the reason %s was never met", pkgf_why_code(i));
}

static void control(void)
{
	struct title t;
	int files;
	struct pkgf_err e;
	small(&t, true, OK);
	pkgf_controls = PKGF_C_FULL_0;
	e = outcome(&t, &files);
	expect("control", e.why || files > 0, "a full stored block that does not advance: not seen");
	pkgf_controls = 0;
	unmake(&t);
	for (int ps5 = 0; ps5 < 2; ps5++) {
		small(&t, ps5, I_CLAIM);
		pkgf_controls = PKGF_C_NO_CLAIM;
		e = outcome(&t, &files);
		expect("control", e.why != PKGF_CLAIM && files > 0, "claims not summed: %s, %d files wrong", pkgf_why_code(e.why), files);
		pkgf_controls = 0;
		unmake(&t);
		t = (struct title){ .ps5 = ps5 };
		large_title(&t);
		make(&t);
		pkgf_controls = PKGF_C_FOLDER_END;
		(void)outcome(&t, &files);
		expect("control", files > 500, "a folder that ends at its first row of size 0: %d files missing", files);
		pkgf_controls = PKGF_C_CROSS;
		e = outcome(&t, &files);
		expect("control", e.why || files > 0, "inodes that cross blocks: not seen");
		pkgf_controls = 0;
		unmake(&t);
	}
	small(&t, true, K_FILL);
	pkgf_controls = PKGF_C_FILL_ZERO;
	e = outcome(&t, &files);
	expect("control", !e.why && files == 1, "a block of one byte that is not zero, read as zeros: %s, %d files wrong", pkgf_why_code(e.why), files);
	pkgf_controls = 0;
	unmake(&t);
}

/* random damage with the digests made again: to the block table, the packed bytes, the inner image's tables */
static void noisy(void)
{
	uint64_t seed = 20261229;
	int opened = 0, refused = 0, right = 0;
	for (int i = 0; i < 400; i++) {
		struct title t = { .ps5 = i & 1, .small = true };
		int files;
		base(&t);
		new_file(&t, 2, false, "text", 100000, TEXT);
		new_file(&t, 2, false, "info", 14 * B - 9, TEXT);
		t.file[4].form = DIRECT;
		new_file(&t, new_file(&t, 2, true, "sub", 0, NIL), false, "zeros", 300000, NIL);
		image(&t);
		if (i % 3 == 0) {
			uint8_t *at[6];
			static const uint32_t span[6] = { 0xE0, 0xA8, 24, 0xE0, 0xA8, 24 };
			for (int k = 0; k < 6; k++)        /* found before any is damaged */
				at[k] = k % 3 == 0 ? t.img + t.super : k % 3 == 1 ? inode_at(&t, rnd(&seed, t.nfile)) : row_at(&t, 2 + rnd(&seed, t.nfile - 2));
			for (int k = 0; k < 3; k++) {
				const uint32_t which = rnd(&seed, 6);
				at[which][rnd(&seed, span[which])] = (uint8_t)(rnd(&seed, 3) ? rnd(&seed, 256) : 255);
			}
		}
		if (i % 3 != 0) {        /* finish(), with damage in the middle */
			t.bad = OK;
			t.ps5 ? pack_ps5(&t) : pack_ps4(&t);
			for (int k = 0; k < 2; k++) {
				const bool table = i % 3 == 1;
				uint8_t *const p = table && t.ps5 ? t.table : t.packed;
				const uint32_t span = table ? t.ps5 ? t.ntable : 0x400 + 8 * 40 : (uint32_t)t.npacked, from = !t.ps5 && !table ? 0x10000 : 0;
				p[from + rnd(&seed, span - from)] ^= (uint8_t)(1u << rnd(&seed, 8));
			}
			wrap(&t);
		} else {
			finish(&t);
		}
		const struct pkgf_err e = outcome(&t, &files);
		e.why ? refused++ : files ? opened++ : right++;
		unmake(&t);
	}
	expect("noise", refused > 50 && opened + right > 20, "%d refused, %d opened: the noise reaches one side only", refused, opened + right);
	printf("[pkg_files] noise: %d refused, %d opened with other bytes, %d opened and right\n", refused, opened, right);
}

static void run(const char *dir, const char *args, int want, const char *text, bool names)
{
	char cmd[1024];
	static char out[1 << 20];
	snprintf(cmd, sizeof cmd, "./pkg_outer %s/%s 2>&1", dir, args);
	FILE *const f = popen(cmd, "r");
	out[f ? fread(out, 1, sizeof out - 1, f) : 0] = 0;
	const int s = f ? pclose(f) : -1;
	expect("program", WIFEXITED(s) && WEXITSTATUS(s) == want && strstr(out, text), "pkg_outer %s: status %#x, wanted %d and \"%s\":\n%.2000s", args, s, want, text, out);
	expect("program", !!strstr(out, "Mixed Case") == names, "pkg_outer %s: a file's name is %s", args, names ? "missing" : "there");
}
static void program(void)
{
	char dir[] = "/tmp/test-pkg-files-XXXXXX", p[64], cmd[128], text[128];
	if (!mkdtemp(dir)) {
		expect("program", false, "no folder under /tmp");
		return;
	}
	for (int ps5 = 0; ps5 < 2; ps5++) {
		struct title t = { .ps5 = ps5 };
		large_title(&t);
		make(&t);
		snprintf(p, sizeof p, "%s/ps%d", dir, 4 + ps5);
		FILE *const f = fopen(p, "wb");
		expect("program", f && fwrite(t.pkg, 1, t.size, f) == t.size, "writing a package");
		if (f)
			fclose(f);
		uint32_t files = 0;
		for (uint32_t i = 0; i < t.nfile; i++)
			files += !t.file[i].folder;
		snprintf(text, sizeof text, "read: %u files, ", files);
		run(dir, ps5 ? "ps5 --files" : "ps4 --files", 0, "inner image: ", false);
		run(dir, ps5 ? "ps5 --read" : "ps4 --read", 0, text, false);
		run(dir, ps5 ? "ps5 --names" : "ps4 --names", 0, "  level0/level1/level2/level3/here\n", true);
		run(dir, ps5 ? "ps5" : "ps4", 0, "verdict opened", false);
		unmake(&t);
	}
	struct title t;
	small(&t, true, L_SHUFFLED);
	snprintf(p, sizeof p, "%s/bad", dir);
	FILE *const f = fopen(p, "wb");
	if (f)
		fwrite(t.pkg, 1, t.size, f), fclose(f);
	run(dir, "bad", 0, "verdict opened", false);
	run(dir, "bad --files", 1, "verdict unknown-format: shuffled", false);
	unmake(&t);
	snprintf(cmd, sizeof cmd, "rm -r %s", dir);
	expect("program", !system(cmd), "removing the folder");
}

int main(int argc, char **argv)
{
	static const struct { const char *name; void (*run)(void); } g[] = {
		{ "good", good }, { "deep", deep }, { "threads", threads }, { "gaps", gaps }, { "blocks", blocks }, { "failed", failed }, { "work", work }, { "names", names }, { "hostile", hostile }, { "control", control }, { "noise", noisy }, { "program", program },
	};
	setvbuf(stdout, NULL, _IOLBF, 0);
	for (size_t i = 0; i < COUNT(g); i++)
		if (argc < 2 || !strcmp(argv[1], g[i].name)) {
			const double from = seconds();
			g[i].run();
			fprintf(stderr, "[pkg_files] %s: %.1f s\n", g[i].name, seconds() - from);
		}
	printf("[pkg_files] %d checks, %d bad\n", checks, fails);
	return fails != 0;
}
