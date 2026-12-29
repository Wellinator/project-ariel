/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the files a package keeps in its container and not in its image: param.json (PS4: param.sfo), the icons,
 * the PlayGo tables. pkg_mount.c shows them in the title's sce_sys.
 *
 * Format: research/pkg-install.md, section 3, "The container's own files": an entry's name is in the name table (entry
 * 0x200), its digest in entry 0x1, one per row in the table's order. Only clear entries (flags 1, bit 31 clear) with a name
 * are listed; without a name table, the two ids that section names (0x2000, 0x1200). Hostile input, as in pkg_image.c.
 */
#ifndef ARIEL_PKG_ENTRIES_H
#define ARIEL_PKG_ENTRIES_H

#include "pkg_image.h"

#define PKG_ENTRIES_MAX   128u           /* files listed; the next ones are left out. This and the next three: Ariel's own bounds */
#define PKG_ENTRY_LARGEST (32u << 20)    /* a larger one refuses the package: each is read whole once, for its digest */
#define PKG_ENTRIES_BYTES (96u << 20)    /* all the listed ones together: they are read while the title waits to start. The largest
                                          * seen in a real game's package: 46 MiB, 15 files */
#define PKG_ENTRIES_ROWS  4096u

struct pkg_entry {
	uint64_t at;                     /* its place in the package's file */
	uint32_t size;
	char name[PKG_NAME_MAX + 1];     /* a path inside sce_sys: 'a' or 'a/b', each part a valid file name */
};

/* The entries of an opened package, into list[PKG_ENTRIES_MAX]; *n: how many. Every one listed matched its digest, when the
 * package has them. false: *err says why (PKG_CONTAINER, at: the entry's id; PKG_CUT; PKG_IO; PKG_MEMORY; PKG_CRYPTO). */
bool pkg_entries_read(const struct pkg_image *im, struct pkg_entry *list, uint32_t *n, struct pkg_err *err);

#endif
