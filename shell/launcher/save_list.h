/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the launcher: the details of the saves a title's save data dialog (dialog page
 * kind 5) shows, read from each save's folder (sdk/PROPOSAL-ime-dialog-channel.md, Amendment 2, 7A: the
 * launcher reads them, the page carries only the names). No drawing: launcher/save_draw.h draws
 * them; the rules (which names are rows) are launcher/dialog_host.h's.
 *
 *   save_list_load(infos, h, root, user, title_id, ctl)
 *     infos     the caller's, one per name shown (SAVEL_INFOS_MAX at most: the rows, the new item row's too)
 *     h         the dialog host with a kind 5 up (dlg_host_save); never written here
 *     root      the system root (system/libs/root_rule.h ariel_root_rule)
 *     user      the request's user id (h->user)
 *     title_id  the running title's id (system/libs/title_id_rule.h ariel_title_id_dir: the runtime's rule, "unknown-title" fallback)
 *   returns the infos filled: mode 1 one per row (dlg_host_save_name's order; the new item row's
 *   info zero), modes 3 and 5 one when the host shows a save (dlg_host_save_pv: the first non-empty
 *   name whose record is whole), 0 otherwise.
 *
 *   save_list_has(root, user, title_id, name, len): whether that save's parameters are whole (its
 *     metadata file read with all five parameters: savedata_param.h sd_save_has; the same refusals
 *     of a name and an id as the load). The test dialog_host.h's rows use (amendment 5, 23A: a name
 *     whose parameters are not whole is not a row), given to the host by the caller
 *     (dlg_host_save_has).
 *
 * Where a save lives and what it holds are savedata_param.h's (system/libs, the runtime's writer
 * libSceSaveData uses the same helpers): the folder <root>/user/home/<user %08x>/savedata_prospero/
 * <title id>/<name> (sd_save_dir, which also refuses a name that is empty, ".", "..", or holds '/',
 * '\' or ':', and a title id that is empty, holds '/' or starts with '.': such a save is not read,
 * its record zero, mtime 0, no size), the metadata file <folder>/sce_sys/param.txt in it
 * (sd_meta_read). A file read whose five parameters are all there is taken whole (has = true, p the
 * record it gives); no file, one that cannot be read, is not a metadata file (another first line,
 * above SD_META_MAX bytes, a value that does not parse) or lacks a parameter: has = false and the
 * record zero (a partial file's fields are not shown). Nothing here reads the format itself, and
 * nothing reads the format before it (the <name>.param beside the folder): ariel-savedata-migrate
 * converts those.
 * A zero mtime is the save folder's own modification time, as the runtime answers it
 * (system/libs/savedata.c, its "spec 3.4"); without the folder it stays 0. The files are
 * read at each call (the caller calls it when a request opens; the runtime replaces the metadata
 * file whole, so a save written meanwhile is seen whole or as before).
 *
 * A save's size (amendment 5, 22A: the rows' "date and size"): the sum of st_size of the regular
 * files under the save's folder, every level, symbolic links not followed (lstat) and not counted
 * (S, shadPS4 8317cf4, sums the folder's files; the size the UI track's measure, the amendment).
 * The metadata file sce_sys/param.txt is not counted (it is Ariel's own bookkeeping, outside the
 * folder in the format before, never counted then); the icon sce_sys/icon0.png is (the title's
 * bytes). At most SAVEL_DEPTH_MAX levels (8, Ariel's bound) and SAVEL_FILES_MAX entries (4096,
 * Ariel's) are walked; past either, the size is not shown (has_size false), not cut. No folder:
 * has_size false.
 *
 * Controls of shell/save_draw_test only (ctl): SAVEL_CTL_ANY_META (a metadata file taken whole
 * without its five parameters: a partial file's fields shown, the save a row), SAVEL_CTL_META_SIZE
 * (sce_sys/param.txt counted in the size), SAVEL_CTL_NO_MTIME (no fallback to the folder's mtime),
 * SAVEL_CTL_TOP_ONLY (the size of the folder's first level only), SAVEL_CTL_FOLLOW (symbolic links
 * followed and counted).
 */
#ifndef ARIEL_LAUNCHER_SAVE_LIST_H
#define ARIEL_LAUNCHER_SAVE_LIST_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

#include "../../system/libs/savedata_param.h"
#include "dialog_host.h"

enum { SAVEL_CTL_ANY_META = 1u << 0, SAVEL_CTL_NO_MTIME = 1u << 1, SAVEL_CTL_TOP_ONLY = 1u << 2,
       SAVEL_CTL_FOLLOW = 1u << 3, SAVEL_CTL_META_SIZE = 1u << 4 };

#define SAVEL_INFOS_MAX (ARIEL_DIALOG_SAVES_MAX + 1u) /* a list's rows: 256 names and the new item row */
#define SAVEL_DEPTH_MAX 8u
#define SAVEL_FILES_MAX 4096u

struct save_info {
	struct sd_param p;      /* the save's record; zero when none was read */
	bool has;               /* a whole record was read */
	bool has_size;          /* the folder's size was counted */
	uint64_t size;          /* its files' bytes (has_size) */
};

/* The i-th name the dialog up shows (mode 1: the rows, NULL for the new item row; modes 3 and 5:
 * i 0, the save shown); NULL past them. Not NUL-terminated past *len bytes. */
static inline const char *save_list_name(const struct dlg_host *h, unsigned i, uint32_t *len)
{
	if (!dlg_host_save(h))
		return NULL;
	if (h->mode == ARIEL_SAVE_MODE_LIST)
		return dlg_host_save_name(h, i, len);
	if (i)
		return NULL;
	return dlg_host_save_pv(h, len);
}

/* The infos save_list_load fills: mode 1 the rows, modes 3 and 5 one when a save is shown. */
static inline unsigned save_list_count(const struct dlg_host *h)
{
	uint32_t len;
	if (!dlg_host_save(h))
		return 0;
	if (h->mode == ARIEL_SAVE_MODE_LIST)
		return h->save_rows;
	return save_list_name(h, 0, &len) ? 1u : 0u;
}

/* The save's folder into out (savedata_param.h sd_save_dir); false for a name or an id that is not read. */
static inline bool save_list_path_(char *out, size_t n, const char *root, int32_t user, const char *title_id,
                                   const char *name, uint32_t len)
{
	return name && !sd_save_dir(out, n, root, user, title_id, name, len);
}

/* save_list_has with the test's controls (ctl 0: sd_save_has itself) */
static inline bool save_list_has_ctl_(const char *root, int32_t user, const char *title_id, const char *name,
                                      uint32_t len, unsigned ctl)
{
	if (!name)
		return false;
	if (!(ctl & SAVEL_CTL_ANY_META))
		return sd_save_has(root, user, title_id, name, len);
	char dir[4300];
	struct sd_meta m;
	return save_list_path_(dir, sizeof dir, root, user, title_id, name, len) && !sd_meta_read(dir, &m);
}

static inline bool save_list_has(const char *root, int32_t user, const char *title_id, const char *name, uint32_t len)
{
	return save_list_has_ctl_(root, user, title_id, name, len, 0);
}

/* The bytes of the regular files under dir but skip (the save's metadata file; the header's rule); false past the
 * bounds or unreadable. */
static inline bool save_list_du_(const char *dir, const char *skip, unsigned depth, unsigned *entries, uint64_t *sum,
                                 unsigned ctl)
{
	DIR *d = opendir(dir);
	if (!d)
		return false;
	bool ok = true;
	struct dirent *e;
	while (ok && (e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		if (++*entries > SAVEL_FILES_MAX) {
			ok = false;
			break;
		}
		char p[4400];
		struct stat st;
		if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p ||
		    ((ctl & SAVEL_CTL_FOLLOW) ? stat(p, &st) : lstat(p, &st))) {
			ok = false;
			break;
		}
		if (S_ISREG(st.st_mode) && ((ctl & SAVEL_CTL_META_SIZE) || strcmp(p, skip)))
			*sum += (uint64_t)st.st_size;
		else if (S_ISDIR(st.st_mode) && !(ctl & SAVEL_CTL_TOP_ONLY))
			ok = depth + 1u < SAVEL_DEPTH_MAX && save_list_du_(p, skip, depth + 1u, entries, sum, ctl);
	}
	closedir(d);
	return ok;
}

/* One save's record from its folder's path. */
static inline void save_list_read_(struct save_info *s, const char *save, unsigned ctl)
{
	struct sd_meta m;
	struct stat st;
	memset(s, 0, sizeof *s);
	if (!sd_meta_read(save, &m) && (m.has_param || (ctl & SAVEL_CTL_ANY_META))) {
		s->p = m.p;
		s->has = true;
	}
	if (!s->p.mtime && !(ctl & SAVEL_CTL_NO_MTIME) && !stat(save, &st))
		s->p.mtime = (int64_t)st.st_mtime;
}

static inline unsigned save_list_load(struct save_info *infos, const struct dlg_host *h, const char *root, int32_t user,
                                      const char *title_id, unsigned ctl)
{
	const unsigned n = save_list_count(h);
	for (unsigned i = 0; i < n; i++) {
		uint32_t len = 0;
		const char *name = save_list_name(h, i, &len);
		memset(&infos[i], 0, sizeof infos[i]);
		char save[4300];
		if (!save_list_path_(save, sizeof save, root, user, title_id, name, len))
			continue;
		save_list_read_(&infos[i], save, ctl);
		unsigned entries = 0;
		uint64_t sum = 0;
		struct stat st;
		char meta[4400];
		snprintf(meta, sizeof meta, "%s/" SD_META_FILE, save);
		if (!stat(save, &st) && S_ISDIR(st.st_mode) && save_list_du_(save, meta, 0, &entries, &sum, ctl)) {
			infos[i].has_size = true;
			infos[i].size = sum;
		}
	}
	return n;
}

#endif
