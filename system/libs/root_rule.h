/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the system root's rule (sdk/PROPOSAL-storage-layout.md, option 1A), header-only
 * so the runtime (kernel_file.c, ariel_root_resolve) and the launcher (shell/launcher/launcher.c,
 * its default library <root>/user/app, option 3A) resolve one root by one rule.
 *
 * $ARIEL_ROOT when it is an absolute path, else <home>/ariel-lab/root; it holds the console's top
 * level (user/, system_data/, data/). <home> is the owner's: under sudo (euid 0 with SUDO_UID,
 * sudo(8)'s variable) the home of that user from the password database, not root's $HOME, so the
 * launcher (run with sudo) and a headless run see one tree. Returns 1 when run with sudo (the
 * owner filled in), else 0.
 */
#ifndef ARIEL_ROOT_RULE_H
#define ARIEL_ROOT_RULE_H

#include <errno.h>
#include <pwd.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>

static inline bool ariel_root_parse_id(const char *s, unsigned long *v)
{
	char *end;
	if (!s || !*s)
		return false;
	errno = 0;
	*v = strtoul(s, &end, 10);
	return !errno && !*end && *v < 0xffffffffu;
}

static inline int ariel_root_rule(const char *root_env, const char *home, const char *sudo_uid,
				  const char *sudo_gid, uid_t euid, char *out, size_t n, uid_t *own_uid,
				  gid_t *own_gid)
{
	unsigned long u, g;
	const bool sudo = euid == 0 && ariel_root_parse_id(sudo_uid, &u) && u != 0;
	char pw_home[1024] = "";
	if (sudo) {
		struct passwd pw, *res = NULL;
		char buf[4096];
		if (!getpwuid_r((uid_t)u, &pw, buf, sizeof buf, &res) && res && res->pw_dir[0] == '/')
			snprintf(pw_home, sizeof pw_home, "%s", res->pw_dir);
		*own_uid = (uid_t)u;
		*own_gid = ariel_root_parse_id(sudo_gid, &g) ? (gid_t)g : (res ? res->pw_gid : 0);
	}
	if (root_env && root_env[0] == '/')
		snprintf(out, n, "%s", root_env);
	else if (pw_home[0])
		snprintf(out, n, "%s/ariel-lab/root", pw_home);
	else
		snprintf(out, n, "%s/ariel-lab/root", home && home[0] == '/' ? home : "/tmp");
	return sudo;
}

#endif /* ARIEL_ROOT_RULE_H */
