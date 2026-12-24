// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceGameUpdate (title A's PSN.prx), research/clean-room/misc.md 3.5.
 *
 * The NP is offline (the author's decision, 2026-11-07): no patch service is asked, and every
 * check answers "no update", what the module answers when its service reports 0x80412883 (rank 6).
 * Requests: 8 at once, ids from 0x20000000, a ninth refused (rank 4, the PS5 3.20 module as read by
 * a third party). A new id follows the last one handed out, skipping ids in use, and wraps from
 * 0x2FFFFFFF to 0x20000000 (rank 6); the counter is kept across Terminate.
 */
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "process.h"

#define GU_ERROR_NOT_INITIALIZED        ((int)0x80412801u)
#define GU_ERROR_ALREADY_INITIALIZED    ((int)0x80412802u)
#define GU_ERROR_INVALID_ARGUMENT       ((int)0x80412803u)
#define GU_ERROR_INVALID_SIZE           ((int)0x80412804u)
#define GU_ERROR_REQUEST_NOT_FOUND      ((int)0x80412805u)
#define GU_ERROR_TOO_MANY_REQUESTS      ((int)0x80412806u)

#define GU_REQUESTS     8
#define GU_ID_FIRST     0x20000000
#define GU_ID_LAST      0x2FFFFFFF

/* the check parameter, the check result and the add-on version info: 0x30 bytes each */
struct gu_check_param { uint64_t size; uint32_t option; uint32_t reserved[9]; };
struct gu_check_result { uint64_t size; uint8_t found, addcont_found; uint8_t pad[2]; char content_version[11]; uint8_t reserved[25]; };
struct gu_addcont_info { uint64_t size; uint8_t found; char content_version[11]; uint8_t reserved[28]; };
_Static_assert(sizeof(struct gu_check_param) == 0x30, "check parameter");
_Static_assert(sizeof(struct gu_check_result) == 0x30, "check result");
_Static_assert(sizeof(struct gu_addcont_info) == 0x30, "add-on version info");

static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static bool g_up;
static int32_t g_req[GU_REQUESTS];      /* 0: a free slot */
static int32_t g_prev_id = GU_ID_FIRST - 1;

static bool id_in_use(int32_t id)
{
	for (int i = 0; i < GU_REQUESTS; i++)
		if (g_req[i] == id)
			return true;
	return false;
}

/* the slot of a request id, or an error: a non-positive id first, then the initialization, then
 * the id itself; under g_mx */
static int lookup(int32_t id, int *slot)
{
	if (id <= 0)
		return GU_ERROR_REQUEST_NOT_FOUND;
	if (!g_up)
		return GU_ERROR_NOT_INITIALIZED;
	for (int i = 0; i < GU_REQUESTS; i++)
		if (g_req[i] == id) {
			*slot = i;
			return 0;
		}
	return GU_ERROR_REQUEST_NOT_FOUND;
}

int sceGameUpdateInitialize(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_mx);
	int r = g_up ? GU_ERROR_ALREADY_INITIALIZED : 0;
	g_up = true;
	pthread_mutex_unlock(&g_mx);
	return r;
}

int sceGameUpdateTerminate(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_mx);
	int r = GU_ERROR_NOT_INITIALIZED;
	if (g_up) {
		memset(g_req, 0, sizeof g_req);
		g_up = false;
		r = 0;
	}
	pthread_mutex_unlock(&g_mx);
	return r;
}

int sceGameUpdateCreateRequest(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_mx);
	int r;
	int free_slot = -1;
	for (int i = 0; i < GU_REQUESTS && free_slot < 0; i++)
		if (!g_req[i])
			free_slot = i;
	if (!g_up) {
		r = GU_ERROR_NOT_INITIALIZED;
	} else if (free_slot < 0) {
		r = GU_ERROR_TOO_MANY_REQUESTS;
	} else {
		int32_t id = g_prev_id;
		do
			id = id >= GU_ID_LAST ? GU_ID_FIRST : id + 1;
		while (id_in_use(id));          /* at most 7 ids are in use: ends */
		g_req[free_slot] = g_prev_id = id;
		r = id;
	}
	pthread_mutex_unlock(&g_mx);
	return r;
}

int sceGameUpdateDeleteRequest(int id)
{
	ARIEL_CALL("%#x", (unsigned)id);
	pthread_mutex_lock(&g_mx);
	int slot = -1;
	int r = lookup(id, &slot);
	if (!r)
		g_req[slot] = 0;
	pthread_mutex_unlock(&g_mx);
	return r;
}

/* no update: found and addcont_found 0, nothing else of the result written. Option 1 is refused:
 * its condition on the console is a platform test Ariel does not model. */
int sceGameUpdateCheck(int id, const struct gu_check_param *param, struct gu_check_result *result)
{
	ARIEL_CALL("%#x, %p, %p", (unsigned)id, (const void *)param, (void *)result);
	if (id <= 0)
		return GU_ERROR_REQUEST_NOT_FOUND;
	if (!param || !result)
		return GU_ERROR_INVALID_ARGUMENT;
	if (param->size != sizeof *param || result->size != sizeof *result)
		return GU_ERROR_INVALID_SIZE;
	if (param->option)
		return GU_ERROR_INVALID_ARGUMENT;
	for (int i = 0; i < 9; i++)
		if (param->reserved[i])
			return GU_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_mx);
	int slot = -1;
	int r = lookup(id, &slot);
	pthread_mutex_unlock(&g_mx);
	if (r)
		return r;
	result->found = 0;
	result->addcont_found = 0;
	return 0;
}

/* no add-on update; the label (20 bytes) and the service label are not read */
int sceGameUpdateGetAddcontLatestVersion(uint32_t service_label, const void *label, struct gu_addcont_info *info)
{
	ARIEL_CALL("%u, %p, %p", service_label, label, (void *)info);
	if (!info || !label)
		return GU_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_mx);
	bool up = g_up;
	pthread_mutex_unlock(&g_mx);
	if (!up)
		return GU_ERROR_NOT_INITIALIZED;
	info->found = 0;
	return 0;
}
