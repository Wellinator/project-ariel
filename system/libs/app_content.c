// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAppContent, as specified in research/libSceAppContent-spec.md: the 8
 * functions title A's executable imports (its Il2cppUserAssemblies.prx and title B import a
 * subset), and sceAppContentTemporaryDataUnmount, which title E's executable imports (AnyPS5
 * 5e58891 Export.cpp:392-402). Sources, evidence level 3 (read, not copied): AnyPS5 6c1efc7
 * core/libs/prx/libSceAppContent/Export.cpp:18-30 (codes), 115-247 (the functions),
 * core/libs/SceTypes.hpp:1521-1524, 1875-1883 (records), docs/dev/debt/libSceAppContent.md.
 *
 * The console model: the title's application content service. It reports the boot parameters and
 * the title's own parameters (param.json), mounts the title's temporary-data area at /temp0 and
 * answers for additional content (DLC) and the download-data area. Ariel: the title has no
 * additional content installed (every add-on query is NOT_FOUND), /download0 exists only when
 * param.json declares download data, /temp0 is a folder outside the dump beside /data
 * (kernel_file.c).
 */
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>

#include "process.h"

#define AC_ERROR_NOT_INITIALIZED        ((int)0x80D90001u)
#define AC_ERROR_PARAMETER              ((int)0x80D90002u)
#define AC_ERROR_BUSY                   ((int)0x80D90003u)
#define AC_ERROR_NOT_MOUNTED            ((int)0x80D90004u)
#define AC_ERROR_NOT_FOUND              ((int)0x80D90005u)

#define APPPARAM_ID_SKU_FLAG    0
#define SKU_FLAG_FULL           3       /* the full game, not a trial (AnyPS5) */
#define TEMP_OPTION_FORMAT      1u
/* AnyPS5 checks repeated init, null records and reserved bytes, and an entitlement label's
 * padding, only from this SDK version on (Export.cpp:119, 202) */
#define SDK_CHECKS_FROM         0x01500000u

struct ac_init_param { char reserved[32]; };
struct ac_boot_param { char reserved1[4]; uint32_t attr; char reserved2[32]; };
struct ac_mount_point { char data[16]; };
struct np_entitlement_label { char data[17]; char padding[3]; };
_Static_assert(sizeof(struct ac_boot_param) == 40, "SceAppContentBootParam");
_Static_assert(sizeof(struct np_entitlement_label) == 20, "SceNpUnifiedEntitlementLabel");

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_init, g_temp_mounted;

/* the PS5 SDK version the executable was built with: PT_SCE_PROCPARAM +0x14
 * (research/libkernel-spec/time_process.md). AnyPS5 reads +0x10, the PS4 SDK version; for both
 * reference titles both fields are above SDK_CHECKS_FROM, so the gate is open either way. */
static uint32_t sdk_version(void)
{
	uint32_t v = 0;
	if (g_ariel.procparam)
		memcpy(&v, (const uint8_t *)g_ariel.procparam + 0x14, 4);
	return v;
}

static bool all_zero(const char *p, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (p[i])
			return false;
	return true;
}

static bool initialized(void)
{
	pthread_mutex_lock(&g_lock);
	bool i = g_init;
	pthread_mutex_unlock(&g_lock);
	return i;
}

static bool label_ok_since(const struct np_entitlement_label *l, uint32_t gate)
{
	return sdk_version() < gate || all_zero(l->padding, sizeof l->padding);
}

static bool label_ok(const struct np_entitlement_label *l)
{
	return label_ok_since(l, SDK_CHECKS_FROM);
}

static bool is_mount(const struct ac_mount_point *m, const char *name)
{
	return !strncmp(m->data, name, sizeof m->data);
}

/* Initialize (research/clean-room/misc.md 3.3): from SDK_CHECKS_FROM on, a second call is BUSY and
 * both records must be given with their reserved bytes 0; at any SDK the boot record is required.
 * No boot attribute is modelled: the record comes back all zero. g_lock is held from the BUSY check
 * to g_init set, so of two first calls made at once exactly one answers 0. */
/* a test's pause between the BUSY check and g_init set (test_files widens the window there to see
 * two first calls at once); weak, absent in a run */
void ariel_app_content_init_hook(void) __attribute__((weak));
static int initialize_locked(bool gated, const struct ac_init_param *init, struct ac_boot_param *boot)
{
	if (gated) {
		if (g_init)
			return AC_ERROR_BUSY;
		if (ariel_app_content_init_hook)
			ariel_app_content_init_hook();
		if (!init || !boot)
			return AC_ERROR_PARAMETER;
		if (!all_zero(init->reserved, sizeof init->reserved) ||
		    !all_zero(boot->reserved1, sizeof boot->reserved1) ||
		    !all_zero(boot->reserved2, sizeof boot->reserved2))
			return AC_ERROR_PARAMETER;
	}
	if (!boot)
		return AC_ERROR_PARAMETER;
	memset(boot, 0, sizeof *boot);
	g_init = true;
	return 0;
}

int sceAppContentInitialize(const struct ac_init_param *init, struct ac_boot_param *boot)
{
	ARIEL_CALL("%p, %p", (const void *)init, (void *)boot);
	bool gated = sdk_version() >= SDK_CHECKS_FROM;
	pthread_mutex_lock(&g_lock);
	int r = initialize_locked(gated, init, boot);
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* 0: the SKU flag (full game); 1..4: param.json userDefinedParam1..4 (0 when absent) */
int sceAppContentAppParamGetInt(uint32_t id, int32_t *value)
{
	ARIEL_CALL("%u, %p", id, (void *)value);
	if (!initialized())
		return AC_ERROR_NOT_INITIALIZED;
	if (!value)
		return AC_ERROR_PARAMETER;
	if (id == APPPARAM_ID_SKU_FLAG) {
		*value = SKU_FLAG_FULL;
		return 0;
	}
	if (id >= 1 && id <= 4) {
		char key[32], v[32];
		snprintf(key, sizeof key, "userDefinedParam%u", id);
		*value = ariel_param_string(key, v, sizeof v) ? 0 : (int32_t)strtol(v, NULL, 10);
		return 0;
	}
	return AC_ERROR_PARAMETER;
}

/* no additional content is installed */
int sceAppContentAddcontMount(uint32_t service_label, const struct np_entitlement_label *label,
			      struct ac_mount_point *mp)
{
	ARIEL_CALL("%u, %p, %p", service_label, (const void *)label, (void *)mp);
	if (!initialized())
		return AC_ERROR_NOT_INITIALIZED;
	if (!label || !mp || !label_ok(label))
		return AC_ERROR_PARAMETER;
	printf("[appcontent] add-on \"%.17s\": not installed (NOT_FOUND)\n", label->data);
	return AC_ERROR_NOT_FOUND;
}

/* title F's add-on calls: no add-on is installed (NOT_FOUND), with AnyPS5's order of checks
 * (libSceAppContent/Export.cpp:469-492): the label's padding is checked from SDK 0x01500000 for
 * EnqueueDownload and from 0x03500000 for Delete and GetAddcontDownloadProgress. */
int sceAppContentAddcontEnqueueDownload(uint32_t service_label, const struct np_entitlement_label *label)
{
	ARIEL_CALL("%u, %p", service_label, (const void *)label);
	if (!initialized())
		return AC_ERROR_NOT_INITIALIZED;
	if (!label || !label_ok_since(label, 0x01500000u))
		return AC_ERROR_PARAMETER;
	printf("[appcontent] add-on \"%.17s\": download not queued (NOT_FOUND)\n", label->data);
	return AC_ERROR_NOT_FOUND;
}

int sceAppContentAddcontDelete(uint32_t service_label, const struct np_entitlement_label *label)
{
	ARIEL_CALL("%u, %p", service_label, (const void *)label);
	if (!initialized())
		return AC_ERROR_NOT_INITIALIZED;
	if (!label || !label_ok_since(label, 0x03500000u))
		return AC_ERROR_PARAMETER;
	printf("[appcontent] add-on \"%.17s\": delete not available (NOT_FOUND)\n", label->data);
	return AC_ERROR_NOT_FOUND;
}

int sceAppContentGetAddcontDownloadProgress(uint32_t service_label, const struct np_entitlement_label *label,
					    void *progress)
{
	ARIEL_CALL("%u, %p, %p", service_label, (const void *)label, progress);
	if (!initialized())
		return AC_ERROR_NOT_INITIALIZED;
	if (!progress)
		return AC_ERROR_PARAMETER;
	if (!label || !label_ok_since(label, 0x03500000u))
		return AC_ERROR_PARAMETER;
	return AC_ERROR_NOT_FOUND;
}

int sceAppContentAddcontUnmount(const struct ac_mount_point *mp)
{
	ARIEL_CALL("%p", (const void *)mp);
	if (!initialized())
		return AC_ERROR_NOT_INITIALIZED;
	if (!mp)
		return AC_ERROR_PARAMETER;
	return AC_ERROR_NOT_FOUND;
}

/* /download0's quota is param.json's downloadDataSize (MiB); a title without one gets 0 KB */
int sceAppContentDownloadDataGetAvailableSpaceKb(const struct ac_mount_point *mp, size_t *kb)
{
	ARIEL_CALL("%p, %p", (const void *)mp, (void *)kb);
	if (!initialized())
		return AC_ERROR_NOT_INITIALIZED;
	if (!mp || !kb)
		return AC_ERROR_PARAMETER;
	if (!is_mount(mp, "/download0") && !is_mount(mp, "/download1") && !is_mount(mp, "/download2"))
		return AC_ERROR_NOT_MOUNTED;
	char v[32];
	uint64_t quota_kb = 0;
	if (is_mount(mp, "/download0") && !ariel_param_string("downloadDataSize", v, sizeof v))
		quota_kb = (uint64_t)strtoull(v, NULL, 10) * 1024u;
	const char *host = ariel_mount_host("/download0");
	struct statvfs fs;
	if (quota_kb && host && !statvfs(host, &fs)) {
		uint64_t avail = (uint64_t)fs.f_bavail * fs.f_frsize / 1024u;
		*kb = (size_t)(avail < quota_kb ? avail : quota_kb);   /* used space not subtracted yet */
	} else {
		*kb = 0;
	}
	return 0;
}

int sceAppContentTemporaryDataMount2(uint32_t option, struct ac_mount_point *mp)
{
	ARIEL_CALL("%u, %p", option, (void *)mp);
	if (!initialized())
		return AC_ERROR_NOT_INITIALIZED;
	if (!mp || option > TEMP_OPTION_FORMAT)
		return AC_ERROR_PARAMETER;
	int r = 0;
	pthread_mutex_lock(&g_lock);
	if (g_temp_mounted)
		r = AC_ERROR_BUSY;
	else if (ariel_temp0_mount(option == TEMP_OPTION_FORMAT)) {
		/* no title folder (no param.json) or it cannot be made: no source gives the PS5's answer */
		pthread_mutex_unlock(&g_lock);
		ariel_stop("sceAppContentTemporaryDataMount2: /temp0 cannot be made (no sce_sys/param.json?)");
		return AC_ERROR_PARAMETER;      /* not reached */
	}
	else {
		g_temp_mounted = true;
		memset(mp->data, 0, sizeof mp->data);
		memcpy(mp->data, "/temp0", 7);
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceAppContentTemporaryDataFormat(const struct ac_mount_point *mp)
{
	ARIEL_CALL("%p", (const void *)mp);
	if (!initialized())
		return AC_ERROR_NOT_INITIALIZED;
	if (!mp)
		return AC_ERROR_PARAMETER;
	pthread_mutex_lock(&g_lock);
	int r = !g_temp_mounted || !is_mount(mp, "/temp0") ? AC_ERROR_NOT_MOUNTED : 0;
	if (!r)
		ariel_temp0_format();
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceAppContentTemporaryDataGetAvailableSpaceKb(const struct ac_mount_point *mp, size_t *kb)
{
	ARIEL_CALL("%p, %p", (const void *)mp, (void *)kb);
	if (!initialized())
		return AC_ERROR_NOT_INITIALIZED;
	if (!mp || !kb)
		return AC_ERROR_PARAMETER;
	pthread_mutex_lock(&g_lock);
	int r = !g_temp_mounted || !is_mount(mp, "/temp0") ? AC_ERROR_NOT_MOUNTED : 0;
	pthread_mutex_unlock(&g_lock);
	if (r)
		return r;
	struct statvfs fs;
	const char *host = ariel_mount_host("/temp0");
	*kb = host && !statvfs(host, &fs) ? (size_t)((uint64_t)fs.f_bavail * fs.f_frsize / 1024u) : 0;
	return 0;
}

/* AnyPS5 5e58891 Export.cpp:392-402 (6c1efc7 :249-258, the same answers): NOT_MOUNTED unless /temp0
 * is mounted and named; the mount gone, its folder and files kept for the next mount */
int sceAppContentTemporaryDataUnmount(const struct ac_mount_point *mp)
{
	ARIEL_CALL("%p", (const void *)mp);
	if (!initialized())
		return AC_ERROR_NOT_INITIALIZED;
	if (!mp)
		return AC_ERROR_PARAMETER;
	pthread_mutex_lock(&g_lock);
	int r = !g_temp_mounted || !is_mount(mp, "/temp0") ? AC_ERROR_NOT_MOUNTED : 0;
	if (!r) {
		ariel_temp0_umount();
		g_temp_mounted = false;
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}
