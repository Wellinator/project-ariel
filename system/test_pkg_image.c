/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the outer image of a community package (libs/pkg_image.h), on packages this test builds.
 *
 * The writer (test_pkg_writer.h) is a second reading of research/pkg-image-format.md (sections 4 to 9): it makes PS4 and PS5
 * packages, encrypted and in clear, their digests included. A package is never whole anywhere: its metadata blocks
 * are in memory, its data blocks are made from their number and encrypted when they are read, so a file that needs
 * double indirect blocks costs no disk. Writer and reader share the document, so this test cannot see a mistake of
 * the document itself; two public packages were opened by hand for that (tools/pkg/README.md).
 *
 * 1. good:    every kind opens, lists, reads (whole, any range) and verifies; the double indirect case too.
 * 2. control: each row of the document's "Controls" table (section 9) fails, with its own reason.
 * 3. hostile: damaged packages whose digests are right, so that only the check under test can refuse them; each is
 *             the package that opens in 1, with one thing changed.
 * 4. noise:   seeded random damage (a crash or a sanitizer report is the failure).
 * 5. program: ./pkg_outer on files, its exit codes and its silence about names.
 *
 *   test_pkg_image [--write DIR]     --write: only write the program's sample files into DIR
 */
#define _GNU_SOURCE
#include "libs/pkg_image.h"

#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "test_pkg_writer.h"

/* ---- the checks ---- */

static const char *label(const struct w *w)
{
	static char t[96];
	snprintf(t, sizeof t, "%s %s%s, %u data blocks", w->ps5 ? "PS5" : "PS4", w->kind == ENCRYPTED ? "encrypted" : w->kind == MARKER ? "marker" : "clear",
		 w->new_crypt ? " new crypt" : "", w->ndata);
	return t;
}
static struct pkg_image *open_w(struct w *w, const char *pass, struct pkg_err *e)
{
	const struct pkg_src s = { w_read, w, w->size };
	w->high = w->reads = 0;
	return pkg_open(&s, pass, e);
}
/* the open must end with this reason */
static void refuses(const char *group, struct w *w, const char *pass, enum pkg_why want, const char *what)
{
	struct pkg_err e;
	struct pkg_image *im = open_w(w, pass, &e);
	expect(group, !im && e.why == want, "%s, %s: %s, not %s", label(w), what, im ? "opened" : pkg_why_code(e.why), pkg_why_code(want));
	pkg_close(im);
}
static bool same(const struct w *w, uint64_t off, const uint8_t *b, size_t n)
{
	static uint8_t d[B];
	static uint32_t have = UINT32_MAX;       /* data() depends on k alone */
	for (size_t i = 0; i < n;) {
		const uint32_t k = (uint32_t)((off + i) / B), in = (uint32_t)((off + i) % B);
		const size_t part = n - i < B - in ? n - i : B - in;
		if (have != k)
			data(w, k, d), have = k;
		if (memcmp(b + i, d + in, part))
			return false;
		i += part;
	}
	return true;
}

static void good(struct w *w)
{
	struct pkg_err e;
	build(w);
	struct pkg_image *im = open_w(w, w->pass, &e);
	expect("good", im, "%s does not open: %s at %llu", label(w), pkg_why_code(e.why), (unsigned long long)e.at);
	if (!im)
		return;
	expect("good", im->ps5 == w->ps5 && im->encrypted == (w->kind == ENCRYPTED) && im->nblocks == w->n && im->nent == (w->ps5 ? 5 : 4), "%s: its header or its count of names", label(w));
	const struct pkg_ent *const t = &im->ent[im->data];
	const uint64_t size = (uint64_t)(w->ndata - 1) * B + w->tail;
	expect("good", !strcmp(t->name, "pfs_image.dat") && t->size == size && t->inode == 3 && !strcmp(im->ent[t->parent].name, "uroot"), "%s: the row of pfs_image.dat", label(w));

	struct pkg_reader *rd = pkg_reader_new(im);
	static uint8_t b[3 * B + 100];
	uint64_t off = 0;
	int64_t got;
	bool ok = true;
	while ((got = pkg_read(rd, im->data, off, b, 2 * B + 77, &e)) > 0) {
		ok &= same(w, off, b, (size_t)got);
		off += (uint64_t)got;
	}
	expect("good", ok && !got && off == size, "%s: read whole, %llu bytes of %llu, equal %d", label(w), (unsigned long long)off, (unsigned long long)size, ok);
	/* ranges: around each change of pointer level, then any */
	const uint32_t edge[] = { 0, 12, 12 + PB, 12 + 2 * PB, w->ndata - 1 };
	unsigned seed = 7;
	ok = true;
	for (int i = 0; i < 60; i++) {
		const size_t n = (size_t)rand_r(&seed) % sizeof b;
		off = i < 5 ? (uint64_t)edge[i] * B - (edge[i] > 0) * 5 : (((uint64_t)rand_r(&seed) << 16) ^ (uint64_t)rand_r(&seed)) % (size + B);
		const uint64_t want = off >= size ? 0 : size - off < n ? size - off : n;
		got = pkg_read(rd, im->data, off, b, n, &e);
		ok &= got == (int64_t)want && same(w, off, b, (size_t)want);
	}
	expect("good", ok, "%s: ranges", label(w));
	expect("good", !pkg_read(rd, im->data, UINT64_MAX, b, sizeof b, &e) && pkg_read(rd, 0, 0, b, 1, &e) < 0 && pkg_read(rd, im->nent, 0, b, 1, &e) < 0,
	       "%s: an offset past the end gives 0 bytes, a folder and a number past the list an error", label(w));
	uint32_t n;
	const bool v = pkg_verify(im, &n, &e);
	/* PS4: all but the superblock (its own check), the zero block and the block this writer keeps for the PS5's layout file */
	expect("good", v && n == (w->ps5 ? w->n : w->n - 3), "%s: verify: %s, %u of %u", label(w), pkg_why_code(e.why), n, w->n);
	pkg_reader_free(rd);
	pkg_close(im);
}

/* one byte flipped in data block k: that block fails, its neighbours read, verify finds it */
static void flipped_block(struct w *w, uint32_t k)
{
	struct pkg_err e;
	uint8_t b[16];
	uint32_t n;
	w->flip[0] = w->base + (uint64_t)data_at(w, k) * B + 40000, w->flip_with[0] = 0x10;
	struct pkg_image *im = open_w(w, w->pass, &e);
	struct pkg_reader *rd = im ? pkg_reader_new(im) : NULL;
	expect("control", rd, "%s: opens with block %u damaged", label(w), k);
	if (rd) {
		const int64_t r = pkg_read(rd, im->data, (uint64_t)k * B, b, 16, &e);
		expect("control", r == -1 && e.why == PKG_BLOCK_DIGEST && e.at == data_at(w, k), "%s: a byte of block %u: %s at %llu", label(w), k, pkg_why_code(e.why), (unsigned long long)e.at);
		for (uint32_t j = k ? k - 1 : 1; j <= k + 1 && j < w->ndata; j += 2)
			expect("control", pkg_read(rd, im->data, (uint64_t)j * B, b, 16, &e) == 16 && same(w, (uint64_t)j * B, b, 16), "%s: block %u beside the damaged one", label(w), j);
		expect("control", !pkg_verify(im, &n, &e) && e.why == PKG_BLOCK_DIGEST && e.at == data_at(w, k), "%s: verify finds block %u", label(w), k);
	}
	pkg_reader_free(rd);
	pkg_close(im);
	w->flip[0] = 0;
}

static void controls(void)
{
	for (int ps5 = 0; ps5 < 2; ps5++) {
		struct w w = { .ps5 = ps5, .ndata = 14 };
		char one[] = ZEROS;
		one[31] = '1';
		build(&w);
		refuses("control", &w, one, PKG_PASSCODE, "one passcode character");
		refuses("control", &w, "0000", PKG_PASS_FORM, "a short passcode");
		refuses("control", &w, ZEROS "0", PKG_PASS_FORM, "a long passcode");
		pkg_controls = PKG_C_NO_CHECK1;       /* forced past it: on PS4 the sign key is wrong too, so check 2 sees it first */
		refuses("control", &w, one, ps5 ? PKG_TABLE_DIGEST : PKG_ICV, "one passcode character, check 1 off");
		pkg_controls = PKG_C_NO_CHECK1 | PKG_C_NO_CHECK2;
		refuses("control", &w, one, PKG_TABLE_DIGEST, "one passcode character, checks 1 and 2 off");
		pkg_controls = PKG_C_SWAP_KEYS;
		refuses("control", &w, NULL, PKG_TABLE_DIGEST, "tweak and data keys swapped");
		if (ps5) {
			pkg_controls = PKG_C_NO_BIT47;
			refuses("control", &w, NULL, PKG_TABLE_DIGEST, "bit 47 left out");
		} else {
			pkg_controls = PKG_C_NEW_CRYPT;
			refuses("control", &w, NULL, PKG_ICV, "new crypt with its bit clear");
			pkg_controls = PKG_C_NEW_CRYPT | PKG_C_NO_CHECK2;
			refuses("control", &w, NULL, PKG_TABLE_DIGEST, "new crypt with its bit clear, check 2 off");
		}
		pkg_controls = 0;
		flipped_block(&w, 3);
		flipped_block(&w, 13);
		w.flip[0] = w.base + (uint64_t)w.ind * B + 3, w.flip_with[0] = 1;
		struct pkg_err e;
		uint8_t b[8];
		struct pkg_image *im = open_w(&w, NULL, &e);
		struct pkg_reader *rd = im ? pkg_reader_new(im) : NULL;
		expect("control", rd && pkg_read(rd, im->data, 11 * B, b, 8, &e) == 8 && pkg_read(rd, im->data, 12 * B, b, 8, &e) < 0 && e.at == w.ind && e.why == PKG_BLOCK_DIGEST,
		       "%s: a byte of the indirect block", label(&w));
		pkg_reader_free(rd), pkg_close(im);
		/* checks 4 and 5 apart: with 4 off a PS5 block still fails, at 5 */
		if (ps5) {
			pkg_controls = PKG_C_NO_CHECK4;
			w.flip[0] = w.base + (uint64_t)w.root * B + 9;
			refuses("control", &w, NULL, PKG_IMAGE_DIGEST, "a byte of a folder, check 4 off");
			pkg_controls = 0;
			w.flip[0] = w.base + (uint64_t)w.zero * B + 9;     /* no inode uses it: only the full check sees it */
			im = open_w(&w, NULL, &e);
			uint32_t n;
			expect("control", im && !pkg_verify(im, &n, &e) && e.why == PKG_IMAGE_DIGEST && e.at == w.zero, "PS5: a byte of a block no inode uses");
			pkg_close(im);
			w.flip[0] = w.base + (uint64_t)w.sb * B + 0x5A0;   /* after what the ICV covers */
			refuses("control", &w, NULL, PKG_IMAGE_DIGEST, "a byte of the superblock's block after the superblock");
		}
		w.flip[0] = w.base + (uint64_t)w.table * B + 77;
		refuses("control", &w, NULL, PKG_TABLE_DIGEST, "a byte of the inode table");
		w.flip[0] = w.base + (uint64_t)w.sb * B + 0x5F;
		refuses("control", &w, NULL, PKG_ICV, "a byte of the superblock");
		w.flip[0] = 5, w.flip_with[0] = 0x80;
		if (ps5) {
			refuses("control", &w, NULL, PKG_STORE, "the store mark");
			/* no key can have been computed: nothing after the first block was read, the content id included */
			expect("control", w.reads == 1 && w.high <= 0x60, "the store mark: %llu reads up to %#llx", (unsigned long long)w.reads, (unsigned long long)w.high);
			w.flip_with[0] = 1;
			refuses("control", &w, NULL, PKG_FIRST_BYTE, "byte 5 with another value");
			w.flip[0] = 1, w.flip_with[0] = 'F' ^ 'L';
			refuses("control", &w, NULL, PKG_DELTA, "the magic of an update of changed blocks");
			w.flip[1] = 5, w.flip_with[1] = 0x80;
			refuses("control", &w, NULL, PKG_STORE, "the same with the store mark");
		}
		unbuild(&w);
	}
	/* a clear PS5 image, one character of its marker changed; then with the digests that cover it made again */
	struct w w = { .ps5 = true, .kind = MARKER, .ndata = 3 };
	build(&w);
	w.flip[0] = w.base + (uint64_t)w.sb * B + 0x374, w.flip_with[0] = 1;
	refuses("control", &w, NULL, PKG_ICV, "one character of the marker");
	w.flip[0] = 0;
	w.clear[w.sb][0x374] ^= 1;
	icv(&w);
	digests_40a(&w);
	w.cached = UINT32_MAX;
	refuses("control", &w, NULL, PKG_TABLE_DIGEST, "one character of the marker, digests made again");
	unbuild(&w);
}

static void hostile(void)
{
	static const struct { enum hurt h; enum pkg_why want; const char *what; int only; } t[] = {   /* only: 1 PS4, 2 PS5 */
		{ H_INODE_PAST, PKG_INODE_NUMBER, "a row's inode is the count", 0 },
		{ H_ROOT_COUNT, PKG_INODE_NUMBER, "more inodes than a block holds", 0 },
		{ H_COUNT_0, PKG_INODE_NUMBER, "no inodes", 0 },
		{ H_COUNT_MAX, PKG_INODE_NUMBER, "2^64 - 1 inodes", 0 },
		{ H_ROW_PAST, PKG_ROW, "a row past the block's end", 0 },
		{ H_ROW_SIZE, PKG_ROW, "a row size that is not its name's", 0 },
		{ H_ROW_LEN, PKG_ROW, "a name length that wraps the row size", 0 },
		{ H_ROW_TYPE, PKG_ROW, "a row type 6", 0 },
		{ H_ROW_TAIL, PKG_ROW, "bytes after the last row that fits", 0 },
		{ H_NAME_SLASH, PKG_ROW_NAME, "a name with /", 0 },
		{ H_NAME_NUL, PKG_ROW_NAME, "a name with a zero byte", 0 },
		{ H_NAME_DOTS, PKG_ROW_NAME, "a file named ..", 0 },
		{ H_NAME_EMPTY, PKG_ROW_NAME, "an empty name", 0 },
		{ H_NAME_LONG, PKG_ROW_NAME, "a name of 256 bytes", 0 },
		{ H_TWICE, PKG_TWICE, "a file named twice", 0 },
		{ H_LOOP, PKG_TWICE, "a folder met twice", 0 },
		{ H_KIND, PKG_INODE_MODE, "a file's inode in a folder's row", 0 },
		{ H_MODE, PKG_INODE_MODE, "an inode that is neither", 0 },
		{ H_BLOCK_PAST, PKG_BLOCK_NUMBER, "a block number past the image", 0 },
		{ H_BLOCK_SUPER, PKG_BLOCK_NUMBER, "the superblock as a folder's block", 0 },
		{ H_SIZE_MAX, PKG_INODE_SIZE_BAD, "a size of 2^64 - 1", 0 },
		{ H_SIZE_OVER, PKG_INODE_SIZE_BAD, "a size one byte over its blocks", 0 },
		{ H_BLOCKS_MAX, PKG_INODE_SIZE_BAD, "2^32 - 1 blocks", 0 },
		{ H_RUN, PKG_NO_DIGEST, "a run of blocks in a signed image", 0 },
		{ H_NO_DATA, PKG_NO_DATA, "no uroot", 0 },
		{ H_TABLE_PAST, PKG_BLOCK_NUMBER, "the inode table's block over 32 bits", 0 },
		{ H_TABLE_2, PKG_FORM, "an inode table of two blocks", 0 },
		{ H_SUPER_ROOT, PKG_FORM, "a super root that is not inode 0", 0 },
		{ H_BLOCK_SIZE, PKG_FORM, "blocks of 32 KiB", 0 },
		{ H_MODE_64, PKG_FORM, "64-bit inodes", 0 },
		{ H_VERSION, PKG_VERSION, "image version 3", 0 },
		{ H_PFS_MAGIC, PKG_NO_SUPER, "no superblock magic", 0 },
		{ H_CLAIM, PKG_INODE_SIZE_BAD, "inodes that claim more blocks than the image has", 0 },
		{ H_KEYS_SHORT, PKG_ENTRY_KEYS, "entry 0x10 too short for its digests", 0 },
		{ H_KEYS_GONE, PKG_ENTRY_KEYS, "no entry 0x10", 0 },
		{ H_KEYS_FLAG, PKG_ENTRY_KEYS, "entry 0x10 marked encrypted", 0 },
		{ H_KEYS_TWICE, PKG_ENTRY_KEYS, "entry 0x10 twice", 0 },
		{ H_KEYS_ID, PKG_ENTRY_KEYS, "entry 0x10 of another content id", 0 },
		{ H_ENTRY_40A, PKG_IMAGE_DIGEST, "one digest of entry 0x40A", 2 },
		{ H_40A_SHORT, PKG_ENTRY_DIGESTS, "entry 0x40A one digest short", 2 },
		{ H_40A_GONE, PKG_ENTRY_DIGESTS, "no entry 0x40A", 2 },
	};
	for (size_t i = 0; i < sizeof t / sizeof *t; i++)
		for (int ps5 = 0; ps5 < 2; ps5++) {
			struct w w = { .ps5 = ps5, .ndata = 14, .hurt = t[i].h };
			if (t[i].only && t[i].only != ps5 + 1)
				continue;
			build(&w);
			refuses("hostile", &w, NULL, t[i].want, t[i].what);
			unbuild(&w);
		}
	static const enum hurt fine[] = { H_OK_FULL, H_OK_FULL8, H_OK_TWO };
	for (int i = 0; i < 6; i++) {
		struct w w = { .ps5 = i & 1, .ndata = 14, .hurt = fine[i / 2] };
		struct pkg_err e;
		build(&w);
		struct pkg_image *im = open_w(&w, NULL, &e);
		expect("hostile", im, "%s, an unusual folder %d: %s", label(&w), i / 2, pkg_why_code(e.why));
		pkg_close(im), unbuild(&w);
	}
	struct w deep = { .ndata = 14, .hurt = H_DEEP, .extra = PB * PB + 2 * PB };
	build(&deep);
	refuses("hostile", &deep, NULL, PKG_DEEP, "more blocks than double indirect reaches");
	unbuild(&deep);
	struct w folder = { .ndata = 14, .hurt = H_FOLDER_LONG, .extra = 40 };     /* so that the claim alone would pass */
	build(&folder);
	refuses("hostile", &folder, NULL, PKG_INODE_SIZE_BAD, "a folder of 17 blocks");
	unbuild(&folder);
	/* the block just read, asked for again with another digest, or as a block of the other kind (PS5: another tweak) */
	for (int i = 0; i < 3; i++) {
		struct w v = { .ps5 = i > 0, .ndata = 14, .hurt = i < 2 ? H_SAME_BLOCK : H_OTHER_TWEAK };
		struct pkg_err x;
		uint8_t c[8];
		build(&v);
		struct pkg_image *vi = open_w(&v, NULL, &x);
		struct pkg_reader *vr = vi ? pkg_reader_new(vi) : NULL;
		expect("hostile", vr && pkg_read(vr, vi->data, 0, c, 8, &x) == 8 && pkg_read(vr, i < 2 ? vi->data : 1, i < 2 ? B : 0, c, 8, &x) < 0 &&
		       x.why == PKG_BLOCK_DIGEST, "%s: the cached block given %s", label(&v), i < 2 ? "for another digest" : "for another tweak");
		pkg_reader_free(vr), pkg_close(vi), unbuild(&v);
	}
	/* a pointer inside an indirect block: seen when it is read */
	struct w w = { .ndata = 14, .hurt = H_IND_PAST };
	struct pkg_err e;
	uint8_t b[8];
	build(&w);
	struct pkg_image *im = open_w(&w, NULL, &e);
	struct pkg_reader *rd = im ? pkg_reader_new(im) : NULL;
	expect("hostile", rd && pkg_read(rd, im->data, 12 * B, b, 8, &e) < 0 && e.why == PKG_BLOCK_NUMBER && e.at == w.n, "an indirect block's pointer past the image");
	pkg_reader_free(rd), pkg_close(im), unbuild(&w);
	/* the source: a cut file, a read that fails at each point */
	for (int ps5 = 0; ps5 < 2; ps5++) {
		struct w v = { .ps5 = ps5, .ndata = 2 };
		build(&v);
		const uint64_t whole = v.size;
		v.size = whole - 1;
		refuses("hostile", &v, NULL, PKG_CUT, "the last byte missing");
		v.size = 0x5F;
		refuses("hostile", &v, NULL, PKG_MAGIC, "95 bytes");
		v.size = whole;
		im = open_w(&v, NULL, &e);
		const int reads = (int)v.reads;
		expect("hostile", im, "%s: opens before its reads fail", label(&v));
		pkg_close(im);
		for (v.fail_at = 1; v.fail_at <= reads; v.fail_at++)
			refuses("hostile", &v, NULL, PKG_IO, "a read that fails");
		v.fail_at = 0;
		/* the container's own numbers, big-endian: sums that would wrap */
		uint8_t *const h = ps5 ? v.post : v.head;
		static const struct { uint32_t at; int bytes; uint64_t v; enum pkg_why want; const char *what; } c[] = {
			{ 0x18, 4, 0xFFFFFFFF, PKG_CONTAINER, "the entry table at 2^32 - 1" },
			{ 0x18, 4, 0, PKG_CONTAINER, "the entry table before the entries' area" },
			{ 0x10, 4, 0xFFFFFFFF, PKG_CONTAINER, "2^32 - 1 entries" },
			{ 0x20, 8, UINT64_MAX, PKG_CUT, "the entries' area at 2^64 - 1" },
			{ 0x28, 8, UINT64_MAX - 0x1FFF, PKG_CUT, "an entries' area that wraps to 0" },
			{ 0x2014, 4, 0xFFFFFFFF, PKG_CONTAINER, "an entry of 2^32 - 1 bytes" },
			{ 0x410, 8, UINT64_MAX - 0xFFFF, PKG_CUT, "the image at 2^64 - 65536" },
			{ 0x418, 8, UINT64_MAX - 0xFFFF, PKG_CUT, "an image size that wraps" },
			{ 0x430, 8, UINT64_MAX, PKG_CUT, "a package size of 2^64 - 1" },
			{ 0x04, 4, 7, PKG_TYPE, "container type 7" },
			{ 0x04, 4, 0x40000007, PKG_TYPE, "container type 7 with the INTERNAL bit" },
			{ 0x04, 4, 0x20000001, PKG_TYPE, "a bit of the type that is not known" },
			{ 0x04, 4, 0x40020001, PKG_TYPE, "a PS5 container with the INTERNAL bit" },
		};
		for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
			uint8_t keep[8];
			memcpy(keep, h + c[i].at, 8);
			c[i].bytes == 4 ? b32(h + c[i].at, (uint32_t)c[i].v) : b64(h + c[i].at, c[i].v);
			refuses("hostile", &v, NULL, c[i].want, c[i].what);
			memcpy(h + c[i].at, keep, 8);
		}
		if (ps5) {
			static const struct { uint32_t at; uint64_t v; enum pkg_why want; const char *what; } f[] = {
				{ 0x20, 0, PKG_PLACE, "the superblock before the image" },
				{ 0x20, UINT64_MAX - 0xFFFF, PKG_PLACE, "the superblock at 2^64 - 65536" },
				{ 0x20, B + 1, PKG_PLACE, "the superblock between blocks" },
				{ 0x58, UINT64_MAX - 0xFFF, PKG_CUT, "the container at 2^64 - 4096" },
				{ 0x18, B, PKG_PLACE, "another image size in the first block" },
			};
			for (size_t i = 0; i < sizeof f / sizeof *f; i++) {
				uint8_t keep[8];
				memcpy(keep, v.head + f[i].at, 8);
				p64(v.head + f[i].at, f[i].v);
				refuses("hostile", &v, NULL, f[i].want, f[i].what);
				memcpy(v.head + f[i].at, keep, 8);
			}
		} else {
			b32(v.head + 4, 0x40000001);
			im = open_w(&v, NULL, &e);
			expect("hostile", im, "%s: the INTERNAL bit of the type: %s", label(&v), pkg_why_code(e.why));
			pkg_close(im);
			b32(v.head + 4, 0x20001);
			refuses("hostile", &v, NULL, PKG_ALONE, "a PS5 container alone");
		}
		unbuild(&v);
	}
}

static void noisy(void)
{
	unsigned seed = 20261229;
	int opened = 0, refused = 0;
	for (int i = 0; i < 600; i++) {
		struct w w = { .ps5 = i & 1, .ndata = 1, .seed = seed + (unsigned)i / 2, .hurt = i % 3 ? H_NOISE : H_NONE };
		struct pkg_err e;
		uint32_t n;
		uint8_t b[32];
		build(&w);
		if (w.hurt == H_NONE)      /* the headers instead: nothing covers them */
			for (int f = 0; f < 3; f++) {
				static const uint32_t span[] = { 0x60, 0x440, 0x60 };
				w.flip[f] = 1 + (unsigned)rand_r(&seed) % (span[f] - 1) + (f == 2 ? 0x2000 : 0) + (f && w.ps5 ? w.base + (uint64_t)w.n * B : 0);
				w.flip_with[f] = (uint8_t)rand_r(&seed);
			}
		struct pkg_image *im = open_w(&w, NULL, &e);
		im ? opened++ : refused++;
		if (im) {
			struct pkg_reader *rd = pkg_reader_new(im);
			for (uint32_t k = 0; k < im->nent; k++)
				(void)pkg_read(rd, k, im->ent[k].size / 2, b, sizeof b, &e);
			(void)pkg_verify(im, &n, &e);
			pkg_reader_free(rd);
		}
		pkg_close(im);
		unbuild(&w);
	}
	expect("noise", opened > 20 && refused > 20, "%d opened, %d refused: the noise reaches one side only", opened, refused);
	printf("[pkg_image] noise: %d opened, %d refused\n", opened, refused);
}

static void save(struct w *w, const char *dir, const char *name)
{
	char p[512];
	static uint8_t b[B];
	snprintf(p, sizeof p, "%s/%s", dir, name);
	FILE *f = fopen(p, "wb");
	for (uint64_t at = 0; f && at < w->size;) {
		const size_t n = w->size - at < B ? (size_t)(w->size - at) : B;
		w_read(w, at, b, n);
		fwrite(b, 1, n, f);
		at += n;
	}
	if (!f || fclose(f))
		expect("program", false, "writing %s", name);
}
static void samples(const char *dir)
{
	struct w a = { .ndata = 3 }, b = { .ps5 = true, .ndata = 3, .pass = OTHER }, c = { .ps5 = true, .kind = MARKER, .ndata = 3 };
	build(&a), build(&b), build(&c);
	save(&a, dir, "ps4.pkg"), save(&b, dir, "ps5.pkg"), save(&c, dir, "clear.pkg");
	c.flip[0] = 5, c.flip_with[0] = 0x80;
	save(&c, dir, "store.pkg");
	c.flip[0] = c.base + (uint64_t)data_at(&c, 1) * B + 1;
	save(&c, dir, "bad-block.pkg");
	unbuild(&a), unbuild(&b), unbuild(&c);
}
static void run(const char *dir, const char *args, int want, const char *text)
{
	char cmd[1024], out[4096];
	snprintf(cmd, sizeof cmd, "cd %s && \"$OLDPWD\"/pkg_outer %s 2>&1", dir, args);
	FILE *f = popen(cmd, "r");
	out[f ? fread(out, 1, sizeof out - 1, f) : 0] = 0;
	const int s = f ? pclose(f) : -1;
	expect("program", WIFEXITED(s) && WEXITSTATUS(s) == want && strstr(out, text), "pkg_outer %s: status %#x, wanted %d and \"%s\":\n%s", args, s, want, text, out);
	expect("program", !strstr(out, "SECRET") && !strstr(out, ".pkg"), "pkg_outer %s names the content id or the file", args);
}
static void program(void)
{
	char dir[] = "/tmp/test-pkg-image-XXXXXX", cmd[128];
	if (!mkdtemp(dir)) {
		expect("program", false, "no folder under /tmp");
		return;
	}
	samples(dir);
	run(dir, "ps4.pkg --verify", 0, "verdict opened");
	run(dir, "ps4.pkg", 0, "pfs_image.dat");
	run(dir, "ps5.pkg", 1, "verdict encrypted-image: passcode");
	run(dir, "ps5.pkg --passcode " OTHER, 0, "naps_pkg_layout.dat");
	run(dir, "clear.pkg --verify", 0, "10 of 10 blocks checked");
	run(dir, "store.pkg", 1, "verdict encrypted-store: store");
	run(dir, "bad-block.pkg", 0, "verdict opened");
	run(dir, "bad-block.pkg --verify", 1, "verdict damaged: block-digest");
	run(dir, "none", 2, "No such file");
	run(dir, "", 2, "usage:");
	snprintf(cmd, sizeof cmd, "rm -r %s", dir);
	expect("program", !system(cmd), "removing the folder");
}

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "--write")) {
		samples(argv[2]);
		return fails != 0;
	}
	for (int ps5 = 0; ps5 < 2; ps5++) {
		struct w t[] = {
			{ .ndata = 1 }, { .ndata = 12, .tail = B }, { .ndata = 13 }, { .ndata = 40, .pass = OTHER },
			{ .ndata = 14, .kind = CLEAR }, { .ndata = 14, .kind = ps5 ? MARKER : ENCRYPTED, .new_crypt = !ps5 },
			/* 229 MiB: over 114 the double indirect block, and two pages of it */
			{ .ndata = 12 + 2 * PB + 3 },
		};
		for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
			t[i].ps5 = ps5;
			good(&t[i]);
			if (t[i].ndata > 12 + 2 * PB)
				flipped_block(&t[i], 12 + 2 * PB + 1);
			unbuild(&t[i]);
		}
	}
	struct w w = { .ndata = 12 + PB + 9, .hurt = H_L2_PAST };       /* a pointer of the second level */
	struct pkg_err e;
	uint8_t b[8];
	build(&w);
	struct pkg_image *im = open_w(&w, NULL, &e);
	struct pkg_reader *rd = im ? pkg_reader_new(im) : NULL;
	expect("hostile", rd && pkg_read(rd, im->data, (12ull + PB + 4) * B, b, 8, &e) == 8 && pkg_read(rd, im->data, (12ull + PB + 5) * B, b, 8, &e) < 0 && e.why == PKG_BLOCK_NUMBER,
	       "a double indirect pointer past the image");
	pkg_reader_free(rd), pkg_close(im), unbuild(&w);
	controls();
	hostile();
	noisy();
	program();
	printf("[pkg_image] %d checks, %d bad\n", checks, fails);
	return fails != 0;
}
