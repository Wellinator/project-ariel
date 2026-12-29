// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceSysmodule: loading a PS5 system library by id, as specified in
 * research/libkernel-spec/modules.md (sceSysmoduleLoadModule / IsLoaded / UnloadModule; sources
 * there, evidence level 3: AnyPS5 6c1efc7 core/libs/prx/libSceSysmodule/Export.cpp:30-31, 218-280,
 * Kyty 4733b7e source/emulator/src/Libs/LibSysmodule.cpp; read, not copied).
 *
 * Every library a title can use was linked or trapped when the title was loaded (option 5A), so
 * loading is a count per id and a log line; nothing is mapped or unmapped. Errors (AnyPS5):
 * SCE_SYSMODULE_ERROR_INVALID_VALUE 0x805A1000, SCE_SYSMODULE_ERROR_UNLOADED 0x805A1001.
 * AnyPS5 also refuses ids outside its list of public ids with 0x805A1000; Ariel keeps no such
 * list yet and counts every id (Kyty answers 0 for every id): a title passes the ids it was built
 * with. The names printed are the ids the titles were seen to pass (ids_seen below).
 */
#include <stdint.h>

#include "process.h"

#define SYSMODULE_ERROR_UNLOADED ((int)0x805A1001u)

/* the library name for each id the titles pass (AnyPS5 6c1efc7 ModuleTable.hpp kModuleTable,
 * level 3), filled as the runs show them */
static const struct { uint16_t id; const char *name; } ids_seen[] = {
	{ 0x0006, "libSceFiber" },      /* research/clean-room/title-i-fiber.md, 6.6; title I */
	{ 0x00ba, "libSceRandom" },     /* ModuleTable.hpp:76; title A's entry stub */
	{ 0x010f, "libSceShare" },      /* ModuleTable.hpp:156; title C, eboot.bin+0x6882437 */
	{ 0, NULL },
};

static int g_count[0x10000];

static const char *name_of(uint16_t id)
{
	for (unsigned i = 0; ids_seen[i].name; i++)
		if (ids_seen[i].id == id)
			return ids_seen[i].name;
	return "(not in Ariel's table)";
}

int sceSysmoduleLoadModule(uint16_t id)
{
	ARIEL_CALL("%#x", id);
	int n = __atomic_add_fetch(&g_count[id], 1, __ATOMIC_RELAXED);
	printf("[sysmodule] load %#06x %s (count %d)\n", id, name_of(id), n);
	return 0;
}

int sceSysmoduleIsLoaded(uint16_t id)
{
	ARIEL_CALL("%#x", id);
	return __atomic_load_n(&g_count[id], __ATOMIC_RELAXED) >= 1 ? 0 : SYSMODULE_ERROR_UNLOADED;
}

int sceSysmoduleUnloadModule(uint16_t id)
{
	ARIEL_CALL("%#x", id);
	int c = __atomic_load_n(&g_count[id], __ATOMIC_RELAXED);
	do {
		if (c < 1)
			return SYSMODULE_ERROR_UNLOADED;
	} while (!__atomic_compare_exchange_n(&g_count[id], &c, c - 1, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED));
	printf("[sysmodule] unload %#06x %s (count %d)\n", id, name_of(id), c - 1);
	return 0;
}
