// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNpGameIntent, how the system hands a title an "intent" (launch into an
 * activity, join a session) (research/libSceNpGameIntent-spec.md). Functions are added as the title
 * reaches them. The NP is offline (the author's decision, 2026-11-07): no intent ever arrives.
 *
 * Source: AnyPS5 6c1efc7 core/libs/prx/libSceNpGameIntent/Export.cpp and its note
 * docs/dev/debt/libSceNpGameIntent.md, which records firmware 13.42 traces: before Initialize,
 * ReceiveIntent and GetPropertyValueString answer 0x80553802 ahead of any argument check; a null
 * pointer, an empty key or a zero size answers 0x80553804; ReceiveIntent wants info->size 0x4140.
 * Level 3.
 */
#include <stdint.h>
#include <stdio.h>

#include "process.h"

/* AnyPS5 Export.cpp:11-14 (as signed decimals there) */
#define GAME_INTENT_ERROR_NOT_INITIALIZED  ((int)0x80553802)
#define GAME_INTENT_ERROR_INVALID_ARGUMENT ((int)0x80553804)
#define GAME_INTENT_ERROR_INTENT_NOT_FOUND ((int)0x80553806)
#define GAME_INTENT_ERROR_VALUE_NOT_FOUND  ((int)0x80553807)
#define GAME_INTENT_INFO_SIZE 0x4140       /* firmware 13.42 trace; title A's PSN.prx sets the same */

static int g_initialized;   /* the title's PSN code calls these from one thread at a time */

/* int sceNpGameIntentInitialize(const SceNpGameIntentInitParam *): the parameter (title A passes a
 * 0x28-byte one whose first word is its size, the rest zero) is not checked (AnyPS5) */
int sceNpGameIntentInitialize(const uint64_t *param)
{
	ARIEL_CALL("%p (size %#lx)", (const void *)param, param ? (unsigned long)param[0] : 0ul);
	__atomic_store_n(&g_initialized, 1, __ATOMIC_RELEASE);
	return 0;
}

/* int sceNpGameIntentTerminate(void) (NID 0HBYxYAjmf0, named by hash) */
int sceNpGameIntentTerminate(void)
{
	ARIEL_CALL("");
	__atomic_store_n(&g_initialized, 0, __ATOMIC_RELEASE);
	return 0;
}

/* int sceNpGameIntentReceiveIntent(SceNpGameIntentInfo *info): offline no intent is waiting. The
 * user id at +8 becomes -1; the rest of the 0x4140 bytes, whose layout no source gives on the PS5,
 * is left as the title set it (title A clears it first) */
int sceNpGameIntentReceiveIntent(void *info)
{
	ARIEL_CALL_HOT("%p", info);
	if (!__atomic_load_n(&g_initialized, __ATOMIC_ACQUIRE))
		return GAME_INTENT_ERROR_NOT_INITIALIZED;
	if (!info || *(uint64_t *)info != GAME_INTENT_INFO_SIZE)
		return GAME_INTENT_ERROR_INVALID_ARGUMENT;
	*(int32_t *)((uint8_t *)info + 8) = -1;
	return GAME_INTENT_ERROR_INTENT_NOT_FOUND;
}

/* int sceNpGameIntentGetPropertyValueString(const SceNpGameIntentData *data, const char *key,
 * char *value, size_t size): with no intent there is no property; the value becomes "" */
int sceNpGameIntentGetPropertyValueString(const void *data, const char *key, char *value, uint64_t size)
{
	ARIEL_CALL_HOT("%p, \"%s\", %p, %#lx", data, key ? key : "(null)", (void *)value, (unsigned long)size);
	if (!__atomic_load_n(&g_initialized, __ATOMIC_ACQUIRE))
		return GAME_INTENT_ERROR_NOT_INITIALIZED;
	if (!data || !key || !key[0] || !value || !size)
		return GAME_INTENT_ERROR_INVALID_ARGUMENT;
	value[0] = 0;
	return GAME_INTENT_ERROR_VALUE_NOT_FOUND;
}
