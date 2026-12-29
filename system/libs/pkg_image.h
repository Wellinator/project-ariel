/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the outer image of a community package (.pkg), PS4 and PS5, opened and read in place.
 *
 * Every offset, key step and check: research/pkg-image-format.md (sections 4 to 9); the container's fields:
 * research/pkg-install.md, section 3. No Sony key: the image's keys come from the content id, a passcode and the
 * superblock. A store package is refused before any key is computed. Nothing is written or unpacked: a read
 * decrypts the 64 KiB blocks it needs and checks each one's digest before a byte of it is given.
 *
 * Here because /app0 is served by this folder's libraries (kernel_file.c), and libcrypto is already linked
 * there. What pfs_image.dat holds (PFSC, the block table, the inner image) is not read here.
 *
 * Threads: a struct pkg_image does not change after pkg_open; each thread reads through a pkg_reader of its own.
 * The source's read function must then accept calls from several threads (pkg_fd_read does).
 */
#ifndef ARIEL_PKG_IMAGE_H
#define ARIEL_PKG_IMAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define PKG_BLOCK        0x10000u
#define PKG_INODE_SIZE   0x2C8u                          /* signed, 32-bit: the outer images' form */
#define PKG_MAX_INODES   (PKG_BLOCK / PKG_INODE_SIZE)    /* the inode table is one block (pkg_image.c, super()) */
#define PKG_NAME_MAX     255u                            /* Ariel's own limit */
#define PKG_PASSCODE_LEN 32u

/* Why a package was refused or a read stopped. pkg_why_code / _verdict / _text name each one; the verdicts are the
 * state contract's (sdk/PROPOSAL-pkg-install.md). */
enum pkg_why {
	PKG_OK, PKG_STORE, PKG_DELTA, PKG_MAGIC, PKG_FIRST_BYTE, PKG_ALONE, PKG_CUT, PKG_CONTAINER, PKG_TYPE,
	PKG_ENTRY_KEYS, PKG_ENTRY_DIGESTS, PKG_PLACE, PKG_NO_SUPER, PKG_VERSION, PKG_FORM, PKG_PASS_FORM,
	PKG_PASSCODE, PKG_ICV, PKG_TABLE_DIGEST, PKG_BLOCK_DIGEST, PKG_IMAGE_DIGEST, PKG_INODE_NUMBER,
	PKG_INODE_MODE, PKG_INODE_SIZE_BAD, PKG_BLOCK_NUMBER, PKG_NO_DIGEST, PKG_DEEP, PKG_ROW, PKG_ROW_NAME,
	PKG_TWICE, PKG_NO_DATA, PKG_IO, PKG_MEMORY, PKG_CRYPTO, PKG_WHYS
};
struct pkg_err {
	enum pkg_why why;
	uint64_t at;      /* the block, inode or file offset it is about, by the reason; else 0 */
	int sys;          /* PKG_IO: errno */
};
const char *pkg_why_code(enum pkg_why w);
const char *pkg_why_verdict(enum pkg_why w);
const char *pkg_why_text(enum pkg_why w);

/* The package's bytes: read exactly n at `at`, 0 or an errno. The library never asks past `size`. */
struct pkg_src {
	int (*read)(void *ctx, uint64_t at, void *buf, size_t n);
	void *ctx;
	uint64_t size;
};
int pkg_fd_read(void *fd /* int * */, uint64_t at, void *buf, size_t n);

/* One name of the outer image. ent[0] is the super root, with no name. */
struct pkg_ent {
	uint32_t inode, blocks;
	uint64_t size;
	uint8_t parent;     /* index in ent[] */
	bool folder;
	char name[PKG_NAME_MAX + 1];
};

struct pkg_image {
	struct pkg_src src;
	bool ps5, encrypted, marker;
	uint64_t base;            /* the image's place in the file */
	uint32_t nblocks, super;  /* 64 KiB blocks in the image; the superblock's */
	uint32_t table;           /* the inode table's block */
	uint32_t ninodes, nent, data;   /* data: the index in ent[] of uroot/pfs_image.dat */
	uint64_t digests;         /* PS5: entry 0x40A's place in the file */
	uint8_t sign[32];         /* PS4: the key of the block digests */
	uint8_t xts[32];          /* data key, then tweak key: libcrypto's order */
	uint8_t table_digest[32];
	uint8_t inodes[PKG_BLOCK];
	struct pkg_ent ent[PKG_MAX_INODES];
};

/* Opens the image: section 7's order, then checks 1 to 5 of section 9 on what the open reads. passcode: 32 ASCII
 * characters, NULL for the community's default (32 zeros). NULL and *err on a refusal. The source must outlive it. */
struct pkg_image *pkg_open(const struct pkg_src *src, const char *passcode, struct pkg_err *err);
void pkg_close(struct pkg_image *im);

struct pkg_reader;
struct pkg_reader *pkg_reader_new(const struct pkg_image *im);      /* NULL: no memory */
void pkg_reader_free(struct pkg_reader *rd);

/* Up to n bytes of file ent[e] from off: the bytes read (fewer only at the file's end), or -1 and *err. */
int64_t pkg_read(struct pkg_reader *rd, uint32_t e, uint64_t off, void *buf, size_t n, struct pkg_err *err);

/* Every block: PS5, all of the image's against entry 0x40A (check 5), the files' against their pointers too
 * (check 4); PS4, every block a file or folder uses (check 4). *checked: how many different blocks. */
bool pkg_verify(const struct pkg_image *im, uint32_t *checked, struct pkg_err *err);

/* For a copy that checks each block of the image as its bytes pass, in any order: every block's digest, read once from the
 * package (32 bytes a block kept), so that nothing is read twice. One thread. The pkg_image must outlive it. */
struct pkg_map;
struct pkg_map *pkg_map_new(const struct pkg_image *im, struct pkg_err *err);
void pkg_map_free(struct pkg_map *m);
/* Block n's PKG_BLOCK bytes as they are in the file, which are overwritten. false: not what the package says. A block
 * no digest covers (pkg_map_has false) is let pass: PS4 only, the superblock, which has its own, and a block that no file or
 * folder uses. */
bool pkg_map_block(struct pkg_map *m, uint32_t n, uint8_t *b, struct pkg_err *err);
bool pkg_map_has(const struct pkg_map *m, uint32_t n);
/* one value for all the digests: two packages with the same one have the same image */
bool pkg_map_print(const struct pkg_map *m, uint8_t out[32]);

#ifdef PKG_CONTROLS
/* The test's switches, never in a program of the image: one rule of the format broken or one check left out. */
enum { PKG_C_NO_CHECK1 = 1, PKG_C_NO_CHECK2 = 2, PKG_C_SWAP_KEYS = 4, PKG_C_NO_BIT47 = 8, PKG_C_NEW_CRYPT = 16,
       PKG_C_NO_CHECK4 = 32 };
extern unsigned pkg_controls;
#endif
#endif
