/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - what an opened package is: a base title, an update or an add-on, and a PS4 title's param.sfo as the
 * param.json every reader of a title's folder looks for.
 *
 * The rules and their sources: research/pkg-install.md, section 3 (content type, flags, CATEGORY, param.sfo). They are
 * tools/pkg/pkgread.py's; shell/copy_test.sh section 13 runs both on the same packages. Hostile input, as in pkg_image.c.
 */
#ifndef ARIEL_PKG_KIND_H
#define ARIEL_PKG_KIND_H

#include "pkg_image.h"

#define PKG_PARAM_MAX (1u << 20)        /* param.sfo or param.json: Ariel's own limit, pkgread.py's */

enum pkg_kind { PKG_KIND_UNKNOWN, PKG_KIND_BASE, PKG_KIND_UPDATE, PKG_KIND_ADDON };
const char *pkg_kind_name(enum pkg_kind k);

/* false: *err says why; PKG_CONTAINER: param.sfo is missing or not valid (PS4 only). *json (may be NULL): PS4, the
 * title's id, name and version in param.json's members, malloc'd; PS5: NULL, the package has a param.json. */
bool pkg_kind_read(const struct pkg_image *im, enum pkg_kind *k, char **json, struct pkg_err *err);

#endif
