/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the title loader: reading a PS5 executable or module file.
 *
 * Three forms are read the same way (sdk/PROPOSAL-title-loader.md, facts):
 * - a SELF (PS5 magic 54 14 f5 ee) or a fake SELF with the PS4 magic 4f 15 3d 1d: a 32-byte header
 *   (u16 segment count at 24), 32-byte segment entries (u64 properties, offset, compressed size,
 *   uncompressed size), then the ELF header; an entry with properties bit 0x800 holds the bytes of
 *   ELF program header (properties >> 20) & 0xfff. Only plaintext entries are taken (compressed
 *   size == uncompressed size). Kyty 4733b7e source/emulator/src/Loader/Elf.cpp (load_self,
 *   LoadSegment), level 3; the PS5 magic observed (tools/ps5scan/ps5scan.py).
 * - a plain ELF: program header bytes at p_offset.
 * Types (Kyty Elf.h): ET_DYNEXEC 0xfe10 (an executable), ET_DYNAMIC 0xfe18 (a module).
 */
#ifndef ARIEL_LOADER_IMAGE_H
#define ARIEL_LOADER_IMAGE_H

#include <elf.h>
#include <stddef.h>
#include <stdint.h>

#define ET_SCE_DYNEXEC          0xfe10u
#define ET_SCE_DYNAMIC          0xfe18u
#define PT_SCE_PROCPARAM        0x61000001u
#define PT_SCE_MODULE_PARAM     0x61000002u

struct ps5_seg {
	uint64_t props, off, csz, usz;
};

struct ps5_image {
	uint8_t *data;          /* the whole file */
	size_t size;
	const char *kind;       /* "SELF (PS5)", "SELF (PS4 magic)", "ELF" */
	size_t ehdr_off;        /* where the ELF header is in the file */
	const Elf64_Ehdr *eh;
	const Elf64_Phdr *ph;
	unsigned phnum;
	const struct ps5_seg *segs; /* SELF only */
	unsigned nsegs;
};

/* Reads the file and checks the container. 0 ok, -1 refused (the reason printed). */
int ps5_image_open(struct ps5_image *im, const char *path);
void ps5_image_close(struct ps5_image *im);
/* The file bytes of program header 'pid' (p_filesz of them), or NULL when the file carries none
 * for it; *bad is set when the entry exists but is not plaintext. */
const uint8_t *ps5_image_seg(const struct ps5_image *im, unsigned pid, int *bad);

#endif
