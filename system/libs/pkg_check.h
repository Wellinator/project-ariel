/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - what pkg-check (system/pkg_check.c) and the programs that run it (shell/ariel_copy.c, shell/launcher/pkg_look.h) say to each other.
 * All are of one image, so the structures are the protocol: one word first says they agree.
 *
 *   pkg-check <the file's name>    fd 0: requests, fd 1: answers, fd 3: the package, fd 4: PKGC_ROOM bytes of shared memory
 *
 * It answers once with a struct pkgc_head, and when ready is 1 with nmeta struct pkgc_meta. Then one struct pkgc_say for each
 * struct pkgc_ask, in order, until fd 0 ends. A failure of its own: a line on stderr and its end. The passcode comes first on fd 0, PKG_PASSCODE_LEN bytes, zeros: none given.
 *
 *   pkg-check --list <the file's name>    the same for a row of a list, with nothing prepared for a copy: no PKGC_DATA, print,
 *                                         image_blocks or unchecked. A refused package gives the files of sce_sys too that it has in clear
 */
#ifndef ARIEL_PKG_CHECK_H
#define ARIEL_PKG_CHECK_H

#include <stdint.h>

#define PKGC_WORD     0x32434B50u       /* "PKC2" */
#define PKGC_ROOM     (1u << 20)        /* the shared memory: one piece of the copy */
#define PKGC_METAS    256u
#define PKGC_PASSCODE 32u
#define PKGC_LARGEST  (32u << 20)      /* a file of sce_sys: pkg_entries.h PKG_ENTRY_LARGEST */

enum { PKGC_UNKNOWN, PKGC_BASE, PKGC_UPDATE, PKGC_ADDON };      /* pkg_kind.h's */

struct pkgc_head {
	uint32_t word;
	int32_t sys;              /* verdict "io": errno, or 0 */
	uint8_t ps5, passcode;    /* passcode: it opens only with the one given */
	uint8_t ready;            /* 1: a base title that opens */
	uint8_t eboot;            /* its image has an eboot.bin */
	uint8_t known, kind;      /* known: ps5 is true or false; 0: nothing says which console's. Both also when refused, where they can be read */
	uint8_t zero[2];
	uint32_t nmeta;
	uint32_t image_blocks, unchecked;    /* the image's 64 KiB blocks, and those with no digest, which no one can check */
	uint8_t print[32];        /* the same for two files: the same image and metadata */
	char verdict[24];         /* the state contract's (sdk/PROPOSAL-pkg-install.md); "ready" */
	char why[200];            /* one line */
};
struct pkgc_meta { uint64_t size; char name[64]; };      /* a file of sce_sys: letters, digits, '.', '_' and '-' */

enum { PKGC_META = 1, PKGC_DATA };
struct pkgc_ask {
	uint32_t op, meta, n;     /* META: n bytes of file meta from at, into the shared memory */
	uint64_t at;              /* DATA: the n bytes there are the package's from at, each piece after the last; n 0: the end */
};
struct pkgc_say { uint32_t ok; char why[200]; };

#endif
