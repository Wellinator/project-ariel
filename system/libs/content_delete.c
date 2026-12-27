// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceContentDelete: title F's Initialize and Terminate. State and checks from
 * AnyPS5 libSceContentDelete/Export.cpp:10-18, 19-30, 64-70: a null parameter or a heap_size
 * other than 0x4000 INVALID_ARGUMENT before the already-initialized check; Terminate without
 * Initialize NOT_INITIALIZED. No content is deleted (the title imports no delete call here).
 */
#include <stddef.h>
#include <stdint.h>

#include "process.h"

#define CD_ERROR_INVALID_ARGUMENT    ((int)0x809D5001)
#define CD_ERROR_NOT_INITIALIZED     ((int)0x809D5002)
#define CD_ERROR_ALREADY_INITIALIZED ((int)0x809D5003)

struct content_delete_init_param {      /* AnyPS5 SceTypes.hpp:2004-2008, 48 bytes */
	uint8_t reserved1[8];
	size_t heap_size;
	uint8_t reserved2[32];
};
_Static_assert(offsetof(struct content_delete_init_param, heap_size) == 8, "heap_size at 8");
_Static_assert(sizeof(struct content_delete_init_param) == 48, "ContentDeleteInitParam is 48 bytes");

static int g_initialized;

int sceContentDeleteInitialize(const void *init_param)
{
	ARIEL_CALL("%p", init_param);
	if (!init_param)
		return CD_ERROR_INVALID_ARGUMENT;
	const struct content_delete_init_param *p = init_param;
	if (p->heap_size != 0x4000u)
		return CD_ERROR_INVALID_ARGUMENT;
	int expected = 0;
	if (!__atomic_compare_exchange_n(&g_initialized, &expected, 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
		return CD_ERROR_ALREADY_INITIALIZED;
	return 0;
}

int sceContentDeleteTerminate(void)
{
	ARIEL_CALL("");
	int expected = 1;
	if (!__atomic_compare_exchange_n(&g_initialized, &expected, 0, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
		return CD_ERROR_NOT_INITIALIZED;
	return 0;
}
