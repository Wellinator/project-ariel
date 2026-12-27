// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceContentSearch: title F's Init and Term. State and checks from AnyPS5
 * libSceContentSearch/Export.cpp:19-23, 134-142, 229-235: an initialised library answers
 * ALREADY_INITIALIZED before the parameter is looked at; a null parameter, or a memory size of
 * zero or not a multiple of 16384, INVALID_ARGUMENT; Terminate without Init NOT_INITIALIZED.
 */
#include <stddef.h>
#include <stdint.h>

#include "process.h"

#define CS_ERROR_NOT_INITIALIZED     ((int)0x809D1001)
#define CS_ERROR_ALREADY_INITIALIZED ((int)0x809D1002)
#define CS_ERROR_INVALID_ARGUMENT    ((int)0x809D1003)

struct content_search_init_param {      /* AnyPS5 SceTypes.hpp:1945 */
	size_t memory_size;
};
_Static_assert(sizeof(struct content_search_init_param) == 8, "ContentSearchInitParam is 8 bytes");

static int g_initialized;

int sceContentSearchInit(const void *init_param)
{
	ARIEL_CALL("%p", init_param);
	if (__atomic_load_n(&g_initialized, __ATOMIC_SEQ_CST))
		return CS_ERROR_ALREADY_INITIALIZED;
	if (!init_param)
		return CS_ERROR_INVALID_ARGUMENT;
	const struct content_search_init_param *p = init_param;
	if (p->memory_size == 0 || p->memory_size % 16384u != 0)
		return CS_ERROR_INVALID_ARGUMENT;
	int expected = 0;
	if (!__atomic_compare_exchange_n(&g_initialized, &expected, 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
		return CS_ERROR_ALREADY_INITIALIZED;
	return 0;
}

int sceContentSearchTerm(void)
{
	ARIEL_CALL("");
	int expected = 1;
	if (!__atomic_compare_exchange_n(&g_initialized, &expected, 0, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
		return CS_ERROR_NOT_INITIALIZED;
	return 0;
}
