// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceUserService, as specified in research/libSceUserService-spec.md (the 14
 * functions title A imports; B and A's CommonDialog.prx import a subset). Sources there, evidence
 * level 3: AnyPS5 6c1efc7 core/libs/prx/libSceUserService/UserService.hpp:9-34, Export.cpp:30-80,
 * 298-475, core/libs/SceTypes.hpp:2260-2279, docs/dev/debt/libSceUserService.md:145-151 (values
 * its authors measured on a PS5 or read from firmware disassembly); Kyty 4733b7e
 * source/emulator/src/Libs/LibUserService.cpp. Read, not copied.
 *
 * The console model: the system owns the users; a title asks who launched it (the initial user),
 * who is logged in, and reads that user's settings. Ariel has no user accounts yet (PRODUCT.md), so
 * there is exactly one user, the initial one, ARIEL_INITIAL_USER (process.h; libScePad maps it to
 * pad port 0), always logged in, with every setting at the PS5's default where one was measured.
 */
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "process.h"

/* error codes (UserService.hpp:15-27; the negative decimals there are 0x80960005, 7, 9, 0xa) */
#define US_ERROR_NOT_INITIALIZED        ((int)0x80960002u)
#define US_ERROR_ALREADY_INITIALIZED    ((int)0x80960003u)
#define US_ERROR_INVALID_ARGUMENT       ((int)0x80960005u)
#define US_ERROR_NO_EVENT               ((int)0x80960007u)
#define US_ERROR_NOT_LOGGED_IN          ((int)0x80960009u)
#define US_ERROR_BUFFER_TOO_SHORT       ((int)0x8096000au)
#define US_ERROR_UNKNOWN_USER           ((int)0x80960105u)   /* measured on a PS5 13.60, name unknown */

#define US_USER_ID_INVALID      (-1)
#define US_PRIORITY_MIN         0x100
#define US_PRIORITY_MAX         0x2FF
#define US_MAX_USER_NAME_LENGTH 16
#define US_EVENT_LOGIN          0u
#define US_AGE_UNRESTRICTED     0xFFFFFFFFu  /* measured on a PS5 13.60: no parental restriction */

/* Ariel's one user's name: Ariel has no accounts; AnyPS5's initial user is named the same */
#define ARIEL_USER_NAME "Player"

struct us_init_param { int32_t priority; };
struct us_login_list { int32_t user_id[4]; };
struct us_event { uint32_t event_type; int32_t user_id; };
struct us_game_presets {
	uint64_t this_size;
	uint32_t difficulty, priority;
	uint32_t invert_vertical_1st, invert_horizontal_1st, invert_vertical_3rd, invert_horizontal_3rd;
	uint32_t display_sub_titles, audio_language;
};
_Static_assert(sizeof(struct us_event) == 8, "SceUserServiceEvent");
_Static_assert(sizeof(struct us_login_list) == 16, "SceUserServiceLoginUserIdList");
_Static_assert(sizeof(struct us_game_presets) == 40, "SceUserServiceGamePresets");

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_init;
static bool g_login_event;      /* the initial user's login, queued at Initialize */

static bool logged_in(int user) { return user == ARIEL_INITIAL_USER; }

int sceUserServiceInitialize(const struct us_init_param *p)
{
	ARIEL_CALL("%p (priority %d)", (const void *)p, p ? p->priority : -1);
	if (p && (p->priority < US_PRIORITY_MIN || p->priority > US_PRIORITY_MAX))
		return US_ERROR_INVALID_ARGUMENT;
	int r = 0;
	pthread_mutex_lock(&g_lock);
	if (g_init)
		r = US_ERROR_ALREADY_INITIALIZED;
	else
		g_init = g_login_event = true;
	pthread_mutex_unlock(&g_lock);
	if (r == 0)
		printf("[user] one user, %#x \"%s\", logged in\n", ARIEL_INITIAL_USER, ARIEL_USER_NAME);
	return r;
}

int sceUserServiceTerminate(void)
{
	ARIEL_CALL("");
	int r = 0;
	pthread_mutex_lock(&g_lock);
	if (!g_init)
		r = US_ERROR_NOT_INITIALIZED;
	else
		g_init = g_login_event = false;
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceUserServiceGetInitialUser(int32_t *user)
{
	ARIEL_CALL("%p", (void *)user);
	if (!user)
		return US_ERROR_INVALID_ARGUMENT;
	*user = ARIEL_INITIAL_USER;
	return 0;
}

/* the user in front of the screen: Ariel's only user (AnyPS5 Export.cpp:492-498, level 3: the
 * initial user, null INVALID_ARGUMENT); not tied to Initialize there either. Title H reads it at
 * eboot+0xafa24 and +0xb62d8 (a negative result skips its use). */
int sceUserServiceGetForegroundUser(int32_t *user)
{
	ARIEL_CALL("%p", (void *)user);
	if (!user)
		return US_ERROR_INVALID_ARGUMENT;
	*user = ARIEL_INITIAL_USER;
	return 0;
}

int sceUserServiceGetLoginUserIdList(struct us_login_list *list)
{
	ARIEL_CALL("%p", (void *)list);
	pthread_mutex_lock(&g_lock);
	bool init = g_init;
	pthread_mutex_unlock(&g_lock);
	if (!init)
		return US_ERROR_NOT_INITIALIZED;
	if (!list)
		return US_ERROR_INVALID_ARGUMENT;
	list->user_id[0] = ARIEL_INITIAL_USER;
	list->user_id[1] = list->user_id[2] = list->user_id[3] = US_USER_ID_INVALID;
	return 0;
}

int sceUserServiceGetEvent(struct us_event *ev)
{
	ARIEL_CALL_HOT("%p", (void *)ev);
	int r = 0;
	pthread_mutex_lock(&g_lock);
	if (!g_init)
		r = US_ERROR_NOT_INITIALIZED;
	else if (!ev)
		r = US_ERROR_INVALID_ARGUMENT;
	else if (!g_login_event)
		r = US_ERROR_NO_EVENT;
	else {
		ev->event_type = US_EVENT_LOGIN;
		ev->user_id = ARIEL_INITIAL_USER;
		g_login_event = false;
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceUserServiceGetUserName(int32_t user, char *name, size_t size)
{
	ARIEL_CALL("%#x, %p, %zu", user, (void *)name, size);
	if (!name)
		return US_ERROR_INVALID_ARGUMENT;
	if (user != ARIEL_INITIAL_USER)
		return US_ERROR_UNKNOWN_USER;
	if (size < US_MAX_USER_NAME_LENGTH + 1) {
		memset(name, 0, size);
		return US_ERROR_BUFFER_TOO_SHORT;
	}
	strncpy(name, ARIEL_USER_NAME, size);
	return 0;
}

int sceUserServiceGetAgeLevel(int32_t user, uint32_t *age)
{
	ARIEL_CALL("%#x, %p", user, (void *)age);
	if (!logged_in(user))
		return US_ERROR_NOT_LOGGED_IN;  /* measured: with or without an output */
	if (!age)
		return US_ERROR_INVALID_ARGUMENT;
	*age = US_AGE_UNRESTRICTED;
	return 0;
}

int sceUserServiceGetGamePresets(int32_t user, struct us_game_presets *p)
{
	ARIEL_CALL("%#x, %p", user, (void *)p);
	if (!p)
		return US_ERROR_INVALID_ARGUMENT;       /* before the user (13.42 disassembly) */
	if (!logged_in(user))
		return US_ERROR_NOT_LOGGED_IN;
	/* 0 = "not specified" in every field; this_size is the title's and is left as written */
	memset((uint8_t *)p + offsetof(struct us_game_presets, difficulty), 0,
	       sizeof(*p) - offsetof(struct us_game_presets, difficulty));
	return 0;
}

/* the six accessibility settings: a PS5 (13.60) with defaults reports 0, 0, 1, 1, 0, 1 */
static int accessibility(int32_t user, int32_t *out, int32_t value)
{
	if (!logged_in(user))
		return US_ERROR_NOT_LOGGED_IN;
	if (!out)
		return US_ERROR_INVALID_ARGUMENT;
	*out = value;
	return 0;
}

int sceUserServiceGetAccessibilityChatTranscription(int32_t user, int32_t *v)
{
	ARIEL_CALL("%#x, %p", user, (void *)v);
	return accessibility(user, v, 0);
}

int sceUserServiceGetAccessibilityPressAndHoldDelay(int32_t user, int32_t *v)
{
	ARIEL_CALL("%#x, %p", user, (void *)v);
	return accessibility(user, v, 0);
}

int sceUserServiceGetAccessibilityTriggerEffect(int32_t user, int32_t *v)
{
	ARIEL_CALL("%#x, %p", user, (void *)v);
	return accessibility(user, v, 1);
}

int sceUserServiceGetAccessibilityVibration(int32_t user, int32_t *v)
{
	ARIEL_CALL("%#x, %p", user, (void *)v);
	return accessibility(user, v, 1);
}

int sceUserServiceGetAccessibilityZoomEnabled(int32_t user, int32_t *v)
{
	ARIEL_CALL("%#x, %p", user, (void *)v);
	return accessibility(user, v, 0);
}

int sceUserServiceGetAccessibilityZoomFollowFocus(int32_t user, int32_t *v)
{
	ARIEL_CALL("%#x, %p", user, (void *)v);
	return accessibility(user, v, 1);
}
