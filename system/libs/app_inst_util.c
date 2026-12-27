// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAppInstUtil, the two calls a homebrew store makes to remove an app from
 * the system (sdk/PROPOSAL-homebrew-install.md, option 3A; research/libSceAppInstUtil-spec.md).
 *
 * The apps such a store installs are registered by Ariel's launcher as a link
 * <root>/user/app/<title id> -> the app's folder under a homebrew scan root in /data (option 2A,
 * the role ShadowMountPlus plays on a jailbroken console). The store removes the app's files itself
 * and then asks the system to forget the title (title H src/platform/ps5/title_registry.cpp:38-43,
 * v1.000.116): sceAppInstUtilInitialize, then sceAppInstUtilAppUnInstall(title id).
 *
 *   sceAppInstUtilInitialize()        0 (AnyPS5 5e58891 libSceAppInstUtil/Export.cpp:24-28 counts
 *                                     references and answers 0; title H checks only for 0)
 *   sceAppInstUtilAppUnInstall(id)    a registration (a link whose text names a folder under
 *                                     <root>/data) is removed: 0, as title H and ShadowMountPlus
 *                                     read success. Anything else has no source for its answer
 *                                     (AnyPS5 answers 0 without doing anything: "not implemented"),
 *                                     so Ariel stops the run naming it: no call to Initialize, a
 *                                     null or malformed id, an id with no registration, and a real
 *                                     folder (a dump: never removed here).
 */
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "process.h"

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_refs;

int sceAppInstUtilInitialize(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	g_refs++;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* four capitals and five digits: the title id form title H checks before an uninstall
 * (PROPOSAL-install.md, eboot.bin+0x6b2d0) and the one ShadowMountPlus registers */
static bool title_id_ok(const char *id)
{
	for (int i = 0; i < 9; i++)
		if (i < 4 ? !(id[i] >= 'A' && id[i] <= 'Z') : !(id[i] >= '0' && id[i] <= '9'))
			return false;
	return id[9] == 0;
}

int sceAppInstUtilAppUnInstall(const char *title_id)
{
	ARIEL_CALL("\"%s\"", title_id ? title_id : "(null)");
	char why[512];
	pthread_mutex_lock(&g_lock);
	const int refs = g_refs;
	pthread_mutex_unlock(&g_lock);
	if (!refs) {
		printf("[appinst] sceAppInstUtilAppUnInstall before sceAppInstUtilInitialize; answering -1\n");
		return -1;
	}
	if (!title_id || strnlen(title_id, 16) != 9 || !title_id_ok(title_id)) {
		snprintf(why, sizeof why, "sceAppInstUtilAppUnInstall(\"%.16s\"): not a title id; no source for the answer",
		         title_id ? title_id : "(null)");
		printf("[appinst] %s\n", why);
		return -1;
	}
	char console[64], link[1024], data[1024], text[1024];
	snprintf(console, sizeof console, "/user/app/%s", title_id);
	struct stat st;
	if (ariel_root_path(link, sizeof link, console) || ariel_root_path(data, sizeof data, "/data/") ||
	    lstat(link, &st)) {
		snprintf(why, sizeof why, "sceAppInstUtilAppUnInstall(\"%s\"): the title is not installed; no source for the answer",
		         title_id);
		printf("[appinst] %s\n", why);
		return -1;
	}
	ssize_t n = S_ISLNK(st.st_mode) ? readlink(link, text, sizeof text - 1) : -1;
	if (n > 0)
		text[n] = 0;
	if (n <= 0 || (size_t)n >= sizeof text - 1 || strncmp(text, data, strlen(data)) || strstr(text, "/../")) {
		snprintf(why, sizeof why, "sceAppInstUtilAppUnInstall(\"%s\"): %s is %s, not a registration of a homebrew "
		         "folder; Ariel removes only those", title_id, console, S_ISLNK(st.st_mode) ? "a link elsewhere" : "a folder (a dump)");
		printf("[appinst] %s\n", why);
		return -1;
	}
	if (unlink(link)) {
		snprintf(why, sizeof why, "sceAppInstUtilAppUnInstall(\"%s\"): the registration could not be removed: %s",
		         title_id, strerror(errno));
		printf("[appinst] %s\n", why);
		return -1;
	}
	printf("[appinst] %s uninstalled: the registration %s -> %s removed (the app's files are the store's)\n",
	       title_id, console, text);
	return 0;
}
