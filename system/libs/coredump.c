// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceCoredump, the four functions title C imports and title E's fifth
 * (import-coverage class A, research/libkernel-spec/batch3.md, "Coredump"). Sources, evidence level 3 (read, not copied):
 * AnyPS5 6c1efc7 core/libs/prx/libkernel/System/src/Coredump.cpp:14-101. Nothing here was run on a
 * PS5. The NIDs are the names hashed (nid_table.c).
 *
 * The console calls the registered handler on its own thread when the process crashes, and the
 * handler writes its user data into the dump. Ariel makes no core dump: the handler is recorded
 * and never called (as in AnyPS5; Ariel's trap and fault messages are the run's record), and the
 * write calls answer as outside a handler.
 * - sceCoredumpRegisterCoredumpHandler(handler, stack_size, context): a second registration
 *   0x81180002; a null handler or a stack under 0x4000 or of 0x20000000 or more 0x81180000
 *   (INVALID_ARGUMENT); else 0 (Coredump.cpp:27-37).
 * - sceCoredumpUnregisterCoredumpHandler(): none registered 0x81180001, else 0 and the handler
 *   forgotten (:39-44; title E).
 * - sceCoredumpSetUserDataType(type): 0 (:70-73).
 * - sceCoredumpWriteUserData(data, size): null data or size over INT32_MAX INVALID_ARGUMENT, else
 *   0x81180003 (NOT_IN_COREDUMP_HANDLER) (:83-86).
 * - sceCoredumpWriteUserString(index, text, len): null text, index over 15 or len outside 0..256
 *   INVALID_ARGUMENT, else 0 (:98-101).
 */
#include <stddef.h>
#include <stdint.h>

#include "process.h"

#define COREDUMP_ERROR_INVALID_ARGUMENT         ((int)0x81180000u)
#define COREDUMP_ERROR_NOT_REGISTERED           ((int)0x81180001u)
#define COREDUMP_ERROR_ALREADY_REGISTERED       ((int)0x81180002u)
#define COREDUMP_ERROR_NOT_IN_COREDUMP_HANDLER  ((int)0x81180003u)

static uint64_t g_handler, g_context;

int sceCoredumpRegisterCoredumpHandler(uint64_t handler, size_t stack_size, uint64_t context)
{
	ARIEL_CALL("%#llx, %#zx, %#llx", (unsigned long long)handler, stack_size, (unsigned long long)context);
	if (__atomic_load_n(&g_handler, __ATOMIC_RELAXED))
		return COREDUMP_ERROR_ALREADY_REGISTERED;
	if (!handler || stack_size < 0x4000 || stack_size >= 0x20000000)
		return COREDUMP_ERROR_INVALID_ARGUMENT;
	__atomic_store_n(&g_context, context, __ATOMIC_RELAXED);
	__atomic_store_n(&g_handler, handler, __ATOMIC_RELAXED);
	printf("[coredump] handler %#llx recorded (Ariel makes no core dump; it is never called)\n",
	       (unsigned long long)handler);
	return 0;
}

/* sceCoredumpUnregisterCoredumpHandler(): none registered 0x81180001, else the handler and its
 * context forgotten and 0, so a new one may be registered (AnyPS5 6c1efc7 Coredump.cpp:39-44,
 * 5e58891 :41-46; its test core/libs/tests/GuestCoredumpUserData.cpp, 6c1efc7 :64, :104-108). The sources
 * give the value, not its SDK name: COREDUMP_ERROR_NOT_REGISTERED is Ariel's label. Title E. */
int sceCoredumpUnregisterCoredumpHandler(void)
{
	ARIEL_CALL("%s", "");
	if (!__atomic_load_n(&g_handler, __ATOMIC_RELAXED))
		return COREDUMP_ERROR_NOT_REGISTERED;
	__atomic_store_n(&g_handler, 0, __ATOMIC_RELAXED);
	__atomic_store_n(&g_context, 0, __ATOMIC_RELAXED);
	return 0;
}

int sceCoredumpSetUserDataType(int32_t type)
{
	ARIEL_CALL("%d", type);
	return 0;
}

int64_t sceCoredumpWriteUserData(const void *data, size_t size)
{
	ARIEL_CALL("%p, %#zx", data, size);
	if (!data || size > INT32_MAX)
		return COREDUMP_ERROR_INVALID_ARGUMENT;
	return COREDUMP_ERROR_NOT_IN_COREDUMP_HANDLER;
}

int sceCoredumpWriteUserString(uint32_t index, const char *text, int len)
{
	ARIEL_CALL("%u, %p, %d", index, (const void *)text, len);
	if (!text || index > 15 || len < 0 || len > 256)
		return COREDUMP_ERROR_INVALID_ARGUMENT;
	return 0;
}
