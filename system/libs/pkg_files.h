/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the game's files inside a community package (.pkg), PS4 and PS5, listed and read in place.
 *
 * Format: research/pkg-image-format.md, sections 8.2 to 8.7. pkg_image.h opens the outer image; this library reads
 * its uroot/pfs_image.dat: the packed blocks (PS4: a PFSC file, zlib; PS5: naps_pkg_layout.dat, Kraken) and the inner
 * image they unpack to. Nothing is written or unpacked to disk: a read unpacks the blocks it touches and no other.
 * Packed bytes come only through pkg_read, so each one was checked against its block's digest before it is unpacked.
 *
 * Threads: a struct pkg_files does not change after pkg_files_open; each thread reads through a pkg_files_reader of its
 * own. The pkg_image must outlive it. The bytes are the game's own: whether they are encrypted once more (a SELF, a
 * trophy file) is not this library's question.
 *
 * Memory: the block table stays in the form the file has. For a PS5 package 9 bytes a record, 10 a group of 2 MiB and 8 per 64 records;
 * PS4 8 a block. Names: 32 bytes and the name for each file or folder, and 4 for its place in the sorted order.
 */
#ifndef ARIEL_PKG_FILES_H
#define ARIEL_PKG_FILES_H

#include "kraken.h"
#include "pkg_image.h"

/* Every refusal: name, code for a report, verdict (the contract's, as pkg_image.h), text. */
#define PKGF_REASONS(X) \
	X(OK, "ok", "opened", "the game's files are open") \
	X(OUTER, "outer-image", "", "the outer image's reader refused (its own reason follows)") \
	X(MEMORY, "memory", "io", "no memory") \
	X(NO_LAYOUT, "no-layout", "damaged", "there is no naps_pkg_layout.dat beside pfs_image.dat") \
	X(LAYOUT_SIZE, "layout-size", "damaged", "the block table's parts do not fill its file") \
	X(LAYOUT_FORM, "layout-form", "unknown-format", "the block table's header has a value no source names") \
	X(LAYOUT_KEY, "layout-key", "unknown-format", "the block table asks for more than one key") \
	X(LAYOUT_PACKED, "layout-packed", "damaged", "the block table is of a packed image of another size") \
	X(LAYOUT_STARTS, "layout-starts", "damaged", "the table of starts is not in order, or a start is not at a block's edge") \
	X(LAYOUT_GROUPS, "layout-groups", "damaged", "the group table does not name the first block of a unit") \
	X(RECORD_FORM, "record-form", "unknown-format", "a record has a bit set that no source names") \
	X(RECORD_ORDER, "record-order", "damaged", "position and block records do not alternate as they must") \
	X(RECORD_PLACE, "record-place", "damaged", "a record's block lies outside the packed image, or its two places differ") \
	X(SHUFFLED, "shuffled", "unknown-format", "a shuffled block") \
	X(BLOCK_SIZES, "block-sizes", "damaged", "a block's sizes and kinds are of no known sort of block") \
	X(REPEAT, "repeat", "damaged", "a repeated block without the earlier block it repeats") \
	X(GAP, "gap", "damaged", "the blocks leave a hole that the table of starts does not bound") \
	X(TOTAL, "total", "damaged", "the blocks do not end at the unpacked image's size") \
	X(UNIT_BLOCKS, "unit-blocks", "damaged", "more blocks start in one 256 KiB unit than a writer can count there") \
	X(FILL_BYTE, "fill-byte", "unknown-format", "a block of one byte repeated, not zero: the sources do not agree on it") \
	X(PFSC_FORM, "pfsc-form", "unknown-format", "pfs_image.dat is not a PFSC file of a known form") \
	X(PFSC_TABLE, "pfsc-table", "damaged", "the PFSC file's block offsets are not valid") \
	X(ZLIB, "zlib", "damaged", "a zlib block does not unpack to exactly one block") \
	X(KRAKEN, "kraken", "damaged", "a Kraken block does not unpack (the decoder's reason follows)") \
	X(SUPER, "inner-superblock", "damaged", "no superblock where the inner image's must be") \
	X(SUPER_FORM, "inner-form", "unknown-format", "a form of inner image Ariel has no source for") \
	X(INODE_COUNT, "inner-inode-count", "damaged", "the inner image's number of inodes does not fit its table or the image") \
	X(WORK, "work", "damaged", "the lists of files ask for more work than a package of this size can need") \
	X(INODE_NUMBER, "inner-inode-number", "damaged", "an inode number past the table's count") \
	X(INODE_MODE, "inner-inode-mode", "damaged", "an inode is not the file or folder its row says") \
	X(INODE_FORM, "inner-inode-form", "unknown-format", "an inner file marked compressed: no source says how") \
	X(INODE_SIZE, "inner-inode-size", "damaged", "an inode's size does not fit its blocks or the image") \
	X(BLOCK_NUMBER, "inner-block-number", "damaged", "an inner block number outside the image") \
	X(CLAIM, "inner-claim", "damaged", "the inodes together claim more than the image holds") \
	X(ROW, "inner-row", "damaged", "a folder's row is not valid") \
	X(ROW_NAME, "inner-row-name", "damaged", "a folder's row has a name that is not allowed") \
	X(SAME_NAME, "inner-same-name", "damaged", "two rows of a folder have one name") \
	X(TWICE, "inner-inode-twice", "damaged", "an inode is named twice") \
	X(PATH, "inner-path", "damaged", "a path longer than a title can ask for") \
	X(NO_ROOT, "no-uroot", "damaged", "the inner image has no folder uroot") \
	X(NOT_FILE, "not-a-file", "", "not a file of this package")

enum pkgf_why {
#define PKGF_NAME(name, code, verdict, text) PKGF_##name,
	PKGF_REASONS(PKGF_NAME)
#undef PKGF_NAME
	PKGF_WHYS
};
struct pkgf_err {
	enum pkgf_why why;
	uint64_t at;               /* the record, block, inode or place it is about, by the reason; else 0 */
	struct pkg_err outer;      /* PKGF_OUTER */
	enum kraken_why kraken;    /* PKGF_KRAKEN */
};
const char *pkgf_why_code(enum pkgf_why w);
const char *pkgf_why_verdict(const struct pkgf_err *e);     /* PKGF_OUTER: the outer reader's */
const char *pkgf_why_text(enum pkgf_why w);

struct pkg_files_counts {
	uint32_t folders, files;                 /* the inner image's, its own tables, super root and uroot included */
	uint32_t game_folders, game_files;       /* under uroot, uroot not counted: the title's /app0 */
	uint64_t game_bytes;
	uint64_t unpacked;                       /* the inner image's size */
	uint32_t stored, packed, fill, zero;     /* blocks: as they are; zlib or Kraken; one byte repeated (PS5); zeros (PS4) */
	uint32_t repeated, back;                 /* PS5: with no size of their own (8.7 step 6); at a place an earlier block used */
	uint64_t memory;                         /* bytes this index holds */
};

struct pkg_files;
/* The whole block table is checked, then the inner image's inodes and folders are read. NULL and *err on a refusal.
 * The work is bounded (pkg_files.c, WORK_FREE). */
struct pkg_files *pkg_files_open(const struct pkg_image *im, struct pkgf_err *err);
void pkg_files_close(struct pkg_files *f);
const struct pkg_files_counts *pkg_files_count(const struct pkg_files *f);

/* A file or folder is a number, valid while f is open. */
#define PKG_FILES_NONE UINT32_MAX
uint32_t pkg_files_root(const struct pkg_files *f);        /* uroot: the title's folder */
struct pkg_files_stat {
	uint64_t size;
	uint32_t parent;           /* the super root is its own parent */
	bool folder;
	uint32_t first, count;     /* a folder's names are first .. first + count - 1, in the order the image has */
};
bool pkg_files_stat(const struct pkg_files *f, uint32_t e, struct pkg_files_stat *st);    /* false: no such number */
const char *pkg_files_name(const struct pkg_files *f, uint32_t e);                        /* "" for the super root */

/* A path from uroot ("a/b", a leading / allowed; "" is uroot), or PKG_FILES_NONE. As /app0 answers today
 * (kernel_file.c, app0_openat): each part exact first, then the one name equal but for ASCII case; two such names are
 * no answer. ".." never leaves uroot. *folded (may be NULL): a part was found by the second rule. */
uint32_t pkg_files_find(const struct pkg_files *f, const char *path, bool *folded);

struct pkg_files_reader;
struct pkg_files_reader *pkg_files_reader_new(const struct pkg_files *f);     /* about 3 MiB; NULL: no memory */
void pkg_files_reader_free(struct pkg_files_reader *rd);
/* Up to n bytes of file e from off: the bytes read (fewer only at the file's end), or -1 and *err; buf then holds
 * nothing of use. */
int64_t pkg_files_read(struct pkg_files_reader *rd, uint32_t e, uint64_t off, void *buf, size_t n, struct pkgf_err *err);

#ifdef PKGF_CONTROLS
/* The test's switches, never in a program of the image: one rule of the format broken or one check left out. */
enum { PKGF_C_FILL_ANY = 1, PKGF_C_FULL_0 = 2, PKGF_C_FOLDER_END = 4, PKGF_C_NO_CLAIM = 8, PKGF_C_CROSS = 16 };
extern unsigned pkgf_controls;
extern uint64_t pkgf_work, pkgf_outer;     /* not 0: the open's bounds, in bytes and in outer blocks, in place of its own */
#endif
#endif
