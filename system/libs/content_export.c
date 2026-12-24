// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceContentExport, the title's way to hand a file it made (a picture, a
 * clip) to the console's media library, as specified in research/libSceContentExport-spec.md.
 * Class B (docs/DECISIONS.md 2026-12-03): the library is set up, nothing is ever exported (Ariel
 * has no media library; no export session function is supplied).
 *
 * Title F's two rows: Init2 and Term. The init block is 0x30 bytes (malloc and free functions,
 * user data, buffer size, two reserved words), as AnyPS5 1891347 core/libs/SceTypes.hpp and
 * shadPS4 8317cf4 content_export.h (PS4) both lay it out; Term before Init answers 0x809D3004,
 * whose meaning ("not initialized") AnyPS5 reads in the firmware module (FromData's preamble,
 * docs/dev/debt/libSceContentExport.md, rank 4); that Term answers it, and that Init2 answers 0,
 * is the two emulators' code agreeing (independence not known: rank 6, 5 if independent; title
 * F ignores both results). Both accept title F's block
 * (allocators set, the rest 0), and any buffer size from 0x100. The other Init2 paths have no
 * PS5 answer and stop the run, named: no block, a missing allocator, a reserved word set or a
 * second Init (AnyPS5 throws, only shadPS4's PS4 code answers), a buffer size of 1 to 0xff
 * (shadPS4 refuses it, AnyPS5 takes it).
 */
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "process.h"

#define CE_ERROR_NOT_INITIALIZED ((int)0x809D3004u)

/* SceContentExportInitParam2 */
struct ce_init_param2 {
	void *malloc_func;
	void *free_func;
	void *user_data;
	uint64_t buffer_size;
	int64_t reserved0;
	int64_t reserved1;
};
_Static_assert(sizeof(struct ce_init_param2) == 0x30, "the init block is 0x30 bytes");

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_initialized;
static struct ce_init_param2 g_param;   /* the title's allocator, kept as passed */

static void stop_open(const char *fn, const char *what)
{
	char why[256];
	snprintf(why, sizeof why, "%s: %s (no source gives the PS5's answer; "
		 "research/libSceContentExport-spec.md)\n", fn, what);
	ariel_stop(why);
}

int ariel_content_export_initialized(void)
{
	pthread_mutex_lock(&g_lock);
	int on = g_initialized;
	pthread_mutex_unlock(&g_lock);
	return on;
}

int sceContentExportInit2(const void *init_param)
{
	ARIEL_CALL("%p", init_param);
	if (!init_param)
		stop_open("sceContentExportInit2", "no init block");
	struct ce_init_param2 p = *(const struct ce_init_param2 *)init_param;
	if (!p.malloc_func || !p.free_func)
		stop_open("sceContentExportInit2", "a missing allocator function");
	if (p.reserved0 || p.reserved1)
		stop_open("sceContentExportInit2", "a reserved word set");
	if (p.buffer_size && p.buffer_size < 0x100)
		stop_open("sceContentExportInit2", "a buffer size from 1 to 0xff");
	pthread_mutex_lock(&g_lock);
	int again = g_initialized;
	if (!again) {
		g_initialized = 1;
		g_param = p;
	}
	pthread_mutex_unlock(&g_lock);
	if (again)
		stop_open("sceContentExportInit2", "called a second time without sceContentExportTerm");
	printf("[contentexport] initialised (allocator %p / %p, user data %p); Ariel has no media "
	       "library, nothing is exported\n", p.malloc_func, p.free_func, p.user_data);
	return 0;
}

/* no export session ever exists, so Term never finds one busy */
int sceContentExportTerm(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int on = g_initialized;
	g_initialized = 0;
	pthread_mutex_unlock(&g_lock);
	return on ? 0 : CE_ERROR_NOT_INITIALIZED;
}
