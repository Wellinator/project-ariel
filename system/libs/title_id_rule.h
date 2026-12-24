/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - a title's id by the runtime's rule, header-only so the runtime
 * (kernel_file.c writable_mounts_init: g_title_id, what ariel_title_id() returns, the folder of the
 * title's saves, /user/download/<id>, /user/temp/<id>) and the launcher (shell/launcher/launcher.c:
 * the save data dialog's details, launcher/save_list.h) name one folder by one rule.
 *
 *   ariel_param_member(json, key, out, outsz)
 *     a top-level string or number member of sce_sys/param.json, by a plain scan (the file is JSON
 *     written by the PS5 tools; no nesting of these keys was seen): the value's bytes up to its
 *     closing quote (no escapes decoded), cut to outsz - 1 bytes; 0 found and not empty, -1 not.
 *   ariel_title_id_json(json, out)
 *     param.json's titleId (ariel_param_member, ARIEL_TITLE_ID_MAX bytes with the NUL: at most 63
 *     bytes kept), or "unknown-title" when it is missing or empty, holds a '/' or starts with '.'
 *     (the id names a folder: it must not reach outside its parent). json "" (a title with
 *     param.sfo only): "unknown-title".
 *   ariel_title_id_dir(app0, out)
 *     the same from <app0>/sce_sys/param.json (read as the runtime reads it: at most
 *     ARIEL_PARAM_JSON_MAX - 1 bytes); without it, "unknown-title" when <app0>/sce_sys/param.sfo is
 *     readable; 0 with an id, -1 with none (neither file: the runtime has no title id then,
 *     ariel_title_id() NULL, and keeps no saves).
 * Ariel's own rule (no source gives the console's; the runtime's since its writable mounts).
 *
 * Control of shell/param_test only (ctl of ariel_title_id_json_): ARIEL_TID_CTL_DOT_KEPT (an id
 * starting with '.' kept).
 */
#ifndef ARIEL_TITLE_ID_RULE_H
#define ARIEL_TITLE_ID_RULE_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define ARIEL_TITLE_ID_MAX   64         /* bytes with the NUL (kernel_file.c g_title_id) */
#define ARIEL_PARAM_JSON_MAX 65536      /* sce_sys/param.json read, bytes with the NUL (kernel_file.c g_param_json) */
#define ARIEL_TITLE_ID_UNKNOWN "unknown-title"

enum { ARIEL_TID_CTL_DOT_KEPT = 1u << 0 };

static inline int ariel_param_member(const char *json, const char *key, char *out, size_t outsz)
{
	char k[64];
	snprintf(k, sizeof k, "\"%s\"", key);
	const char *s = strstr(json, k);
	if (!s)
		return -1;
	s += strlen(k);
	while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n' || *s == ':')
		s++;
	size_t n = 0;
	if (*s == '"')
		for (s++; *s && *s != '"' && n + 1 < outsz; s++)
			out[n++] = *s;
	else
		for (; ((*s >= '0' && *s <= '9') || *s == '.') && n + 1 < outsz; s++)
			out[n++] = *s;
	out[n] = 0;
	return n ? 0 : -1;
}

static inline void ariel_title_id_json_(const char *json, char out[ARIEL_TITLE_ID_MAX], unsigned ctl)
{
	if (ariel_param_member(json, "titleId", out, ARIEL_TITLE_ID_MAX) || strchr(out, '/') ||
	    (out[0] == '.' && !(ctl & ARIEL_TID_CTL_DOT_KEPT)))
		snprintf(out, ARIEL_TITLE_ID_MAX, "%s", ARIEL_TITLE_ID_UNKNOWN);
}

static inline void ariel_title_id_json(const char *json, char out[ARIEL_TITLE_ID_MAX])
{
	ariel_title_id_json_(json, out, 0);
}

static inline int ariel_title_id_dir(const char *app0, char out[ARIEL_TITLE_ID_MAX])
{
	char p[4200];
	out[0] = 0;
	if (!app0 || !app0[0])
		return -1;
	snprintf(p, sizeof p, "%s/sce_sys/param.json", app0);
	FILE *f = fopen(p, "r");
	if (!f) {
		snprintf(p, sizeof p, "%s/sce_sys/param.sfo", app0);
		if (access(p, R_OK))
			return -1;
		ariel_title_id_json("", out);
		return 0;
	}
	char *json = malloc(ARIEL_PARAM_JSON_MAX);
	if (!json) {
		fclose(f);
		return -1;
	}
	const size_t n = fread(json, 1, ARIEL_PARAM_JSON_MAX - 1, f);
	json[n] = 0;
	fclose(f);
	ariel_title_id_json(json, out);
	free(json);
	return 0;
}

#endif /* ARIEL_TITLE_ID_RULE_H */
