// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libScePlayGo, the title's view of its own installation
 * (research/libScePlayGo-spec.md). Class B of the coverage table (docs/DECISIONS.md 2026-11-09):
 * the answer of a console where the title is FULLY INSTALLED: every chunk of the package's chunk
 * table is local (LOCAL_FAST), nothing is pending, the ETA is 0.
 *
 * Sources (level 4 and 5, docs/PS5-ALIGNMENT.md): the error codes and constants of pgo_stub
 * c95dec777563 library.h (a replacement module for PS5 targets) and Kyty 4733b7e Errno.h (PS4,
 * the same codes 0x80B20001-0x80B20011); the order of the checks of pgo_stub library.cpp; the
 * chunk count of sce_sys/playgo-chunk.dat at +0x0A (AnyPS5 6c1efc7 docs/dev/debt/libScePlayGo.md,
 * identified on four dumps). Where they disagree the spec says which one is followed and why.
 */
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "process.h"

int ariel_app0_path(const char *path, char *out, size_t outsz);

/* pgo_stub library.h; Kyty Errno.h for the first seventeen */
#define PG_ERROR_INVALID_ARGUMENT     ((int)0x80B20004)
#define PG_ERROR_NOT_INITIALIZED      ((int)0x80B20005)
#define PG_ERROR_ALREADY_INITIALIZED  ((int)0x80B20006)
#define PG_ERROR_BAD_HANDLE           ((int)0x80B20009)
#define PG_ERROR_BAD_POINTER          ((int)0x80B2000A)
#define PG_ERROR_BAD_SIZE             ((int)0x80B2000B)
#define PG_ERROR_BAD_CHUNK_ID         ((int)0x80B2000C)
#define PG_ERROR_BAD_SPEED            ((int)0x80B2000D)
#define PG_ERROR_BAD_LOCUS            ((int)0x80B20010)
#define PG_ERROR_BAD_OPTIONAL_TYPE    ((int)0x80B20024)
#define PG_ERROR_BAD_SCENARIO_CONFIGURATION ((int)0x80B20026)

#define PG_HEAP_SIZE      0x200000u    /* SCE_PLAYGO_HEAP_SIZE; title C passes exactly this */
#define PG_LIST_MAX       1000u        /* "counts outside 1..1000" (pgo_stub README, on the original) */
#define PG_HANDLE         1
#define PG_LOCUS_NOT_DOWNLOADED 0
#define PG_LOCUS_LOCAL_SLOW     2
#define PG_LOCUS_LOCAL_FAST     3
#define PG_SPEED_SUSPENDED 0
#define PG_SPEED_FULL      2
#define PG_TYPE_LANGUAGE   0
#define PG_TYPE_SCENARIO   1
#define PG_TYPE_LAST       2
#define PG_SCENARIO_ALL    0x1Full      /* SCE_PLAYGO_MAX_SCENARIO 5 (pgo_stub); AnyPS5 0x1F */

struct pg_init_params { const void *buf; uint32_t size; uint32_t reserved; };
struct pg_progress { uint64_t progress; uint64_t total; };
_Static_assert(sizeof(struct pg_init_params) == 16 && sizeof(struct pg_progress) == 16, "library.h");

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_initialized, g_opens, g_speed = PG_SPEED_FULL;
static int g_chunks = -1;              /* the package's chunk count, read once */

/* How many chunks sce_sys/playgo-chunk.dat declares, or -1: the magic is "plgx" (or "plgo"), the u16
 * at +0x0A is the count, the ids run 0..count-1 (AnyPS5's note; the other fields: not decoded). */
int ariel_playgo_chunk_count(const uint8_t *b, size_t n)
{
	if (n < 0x0C || (memcmp(b, "plgx", 4) && memcmp(b, "plgo", 4)))
		return -1;
	int count = b[0x0A] | b[0x0B] << 8;
	return count ? count : -1;
}

/* A dump whose libraries had been replaced may carry, in fakelib/, a libScePlayGo that a loader
 * on a PS5 puts in place of the console's. The one known is pgo_stub (the spec, "A package with
 * the pgo_stub stand-in"): it holds the path of its configuration file, and without that file it
 * answers PG_STANDIN_CHUNKS chunks, ids 0 to 999. Ariel never loads the module; it reads it only
 * to recognise it. The chunk count such a package sees on a console, or -1 when the package has
 * no such module. A configuration file stops the run: its format is not read yet. */
#define PG_STANDIN_MODULE "/app0/fakelib/libScePlayGo.sprx"
#define PG_STANDIN_CONFIG "/app0/playgo_stub.dat"
#define PG_STANDIN_CHUNKS 1000         /* pgo_stub b26083f (0.5) library.cpp:15 kDefaultChunkCount */
#define PG_STANDIN_MAX    0x100000     /* the module of title D is 14390 bytes */

static int standin_chunk_count(void)
{
	static uint8_t b[PG_STANDIN_MAX];
	static const char key[] = PG_STANDIN_CONFIG;
	char path[1024];
	if (ariel_app0_path(PG_STANDIN_MODULE, path, sizeof path))
		return -1;
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	size_t n = 0;
	for (ssize_t k; n < sizeof b && (k = read(fd, b + n, sizeof b - n)) > 0; n += (size_t)k)
		;
	close(fd);
	int found = 0;
	for (size_t i = 0; !found && i + sizeof key <= n; i++)
		found = !memcmp(b + i, key, sizeof key);
	if (!found)
		return -1;
	if (!ariel_app0_path(PG_STANDIN_CONFIG, path, sizeof path) && !access(path, F_OK))
		ariel_stop("libScePlayGo: the package has no chunk table and configures its replacement "
			   "module by playgo_stub.dat, which Ariel does not read yet\n");
	return PG_STANDIN_CHUNKS;
}

/* A package with neither a chunk table nor a replacement module (title F's dump, 2026-12-07) is
 * taken as fully installed with one chunk, id 0, the chunk every package has: both AnyPS5
 * versions list chunk 0 alone for a dump with no PlayGo files (6c1efc7 Export.cpp:49, 1891347
 * :53); other ids are refused here (6c1efc7 stops unless the user answers, 1891347 accepts ids
 * below 1000). The author's decisions of 2026-12-07 (docs/DECISIONS.md): first "fully
 * installed" with 1000 chunks listed (pgo_stub's default), then chunk 0 only, after title F,
 * offered 1000 chunks, opened re_chunk_000..160.pak (its package has
 * re_chunk_000.pak alone) and overwrote one of its own rwlocks (run-20261207-ninth; with one chunk
 * it went on, run-20261207-tenth). No console run says what it answers there: a known deviation
 * (docs/PS5-ALIGNMENT.md). */
#define PG_NO_TABLE_CHUNKS 1

/* under the lock: the chunk count. The package's table first; without one, what the package's own
 * replacement module answers; with neither, PG_NO_TABLE_CHUNKS (the spec, "Without a chunk
 * table") */
static int chunk_count(void)
{
	if (g_chunks >= 0)
		return g_chunks;
	char path[1024];
	uint8_t b[0x100];
	ssize_t n = -1;
	if (!ariel_app0_path("/app0/sce_sys/playgo-chunk.dat", path, sizeof path)) {
		int fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd >= 0) {
			n = read(fd, b, sizeof b);
			close(fd);
		}
	}
	int count = n > 0 ? ariel_playgo_chunk_count(b, (size_t)n) : -1;
	if (count < 0) {
		count = standin_chunk_count();
		if (count < 0) {
			count = PG_NO_TABLE_CHUNKS;
			printf("[playgo] no chunk table and no replacement module: taken as fully installed, chunk 0 "
			       "only (the author's decision of 2026-12-07, not a console's answer)\n");
		} else {
			printf("[playgo] no chunk table; the package's replacement module (fakelib/, pgo_stub, "
			       "no playgo_stub.dat) answers %d chunks, all installed\n", count);
		}
	} else {
		printf("[playgo] the package has %d chunk%s, all installed\n", count, count == 1 ? "" : "s");
	}
	g_chunks = count;
	return count;
}

/* under the lock: initialisation, then the handle (pgo_stub's order for every function but
 * Initialize, Terminate and Open) */
static int check_handle(int handle)
{
	if (!g_initialized)
		return PG_ERROR_NOT_INITIALIZED;
	return handle == PG_HANDLE && g_opens > 0 ? 0 : PG_ERROR_BAD_HANDLE;
}

/* under the lock: a list of chunk ids, null first, then the count, then each id */
static int check_list(const uint16_t *ids, uint32_t n)
{
	if (!ids)
		return PG_ERROR_BAD_POINTER;
	if (n == 0 || n > PG_LIST_MAX)
		return PG_ERROR_BAD_SIZE;
	int count = chunk_count();
	for (uint32_t i = 0; i < n; i++)
		if (ids[i] >= count)
			return PG_ERROR_BAD_CHUNK_ID;
	return 0;
}

static int locked_handle(int handle)
{
	pthread_mutex_lock(&g_lock);
	int r = check_handle(handle);
	pthread_mutex_unlock(&g_lock);
	return r;
}

int scePlayGoInitialize(const struct pg_init_params *init)
{
	ARIEL_CALL("%p", (const void *)init);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (g_initialized)
		r = PG_ERROR_ALREADY_INITIALIZED;
	else if (!init || !init->buf || init->reserved || init->size < PG_HEAP_SIZE)
		r = PG_ERROR_INVALID_ARGUMENT;
	else {
		g_initialized = 1;
		g_opens = 0;
		g_speed = PG_SPEED_FULL;
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int scePlayGoTerminate(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int r = g_initialized ? 0 : PG_ERROR_NOT_INITIALIZED;
	g_initialized = g_opens = 0;
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* int scePlayGoOpen(ScePlayGoHandle *, const void *param): param is not read (title C passes
 * NULL); every open answers the one handle */
int scePlayGoOpen(int *out, const void *param)
{
	ARIEL_CALL("%p, %p", (void *)out, param);
	pthread_mutex_lock(&g_lock);
	int r = !g_initialized ? PG_ERROR_NOT_INITIALIZED : !out ? PG_ERROR_BAD_POINTER : 0;
	if (!r) {
		g_opens++;
		*out = PG_HANDLE;
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int scePlayGoClose(int handle)
{
	ARIEL_CALL("%d", handle);
	pthread_mutex_lock(&g_lock);
	int r = check_handle(handle);
	if (!r)
		g_opens--;
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* GetChunkId and GetInstallChunkId: a null list asks for the count; every chunk is installed, so
 * both list the same ids */
static int chunk_ids(int handle, uint16_t *list, uint32_t n, uint32_t *out_n)
{
	pthread_mutex_lock(&g_lock);
	int r = check_handle(handle);
	if (!r && !out_n)
		r = PG_ERROR_BAD_POINTER;
	if (!r && list && (n == 0 || n > PG_LIST_MAX))
		r = PG_ERROR_BAD_SIZE;
	if (!r) {
		uint32_t count = (uint32_t)chunk_count();
		if (!list) {
			*out_n = count;
		} else {
			uint32_t k = count < n ? count : n;
			for (uint32_t i = 0; i < k; i++)
				list[i] = (uint16_t)i;
			*out_n = k;
		}
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int scePlayGoGetChunkId(int handle, uint16_t *list, uint32_t n, uint32_t *out_n)
{
	ARIEL_CALL("%d, %p, %u, %p", handle, (void *)list, n, (void *)out_n);
	return chunk_ids(handle, list, n, out_n);
}

int scePlayGoGetInstallChunkId(int handle, uint16_t *list, uint32_t n, uint32_t *out_n)
{
	ARIEL_CALL("%d, %p, %u, %p", handle, (void *)list, n, (void *)out_n);
	return chunk_ids(handle, list, n, out_n);
}

/* the per-chunk queries: handle, the output pointer, the list; then the answer for each id */
static int chunk_query(int handle, const uint16_t *ids, uint32_t n, const void *out)
{
	pthread_mutex_lock(&g_lock);
	int r = check_handle(handle);
	if (!r && !out)
		r = PG_ERROR_BAD_POINTER;
	if (!r)
		r = check_list(ids, n);
	pthread_mutex_unlock(&g_lock);
	return r;
}

int scePlayGoGetLocus(int handle, const uint16_t *ids, uint32_t n, int8_t *loci)
{
	ARIEL_CALL("%d, %p, %u, %p", handle, (const void *)ids, n, (void *)loci);
	int r = chunk_query(handle, ids, n, loci);
	for (uint32_t i = 0; !r && i < n; i++)
		loci[i] = PG_LOCUS_LOCAL_FAST;
	return r;
}

/* the sizes are not known; installed means progress = total (title C sums both over its chunks) */
int scePlayGoGetProgress(int handle, const uint16_t *ids, uint32_t n, struct pg_progress *out)
{
	ARIEL_CALL("%d, %p, %u, %p", handle, (const void *)ids, n, (void *)out);
	int r = chunk_query(handle, ids, n, out);
	if (!r)
		out->progress = out->total = 1;
	return r;
}

int scePlayGoGetEta(int handle, const uint16_t *ids, uint32_t n, int64_t *eta)
{
	ARIEL_CALL("%d, %p, %u, %p", handle, (const void *)ids, n, (void *)eta);
	int r = chunk_query(handle, ids, n, eta);
	if (!r)
		*eta = 0;
	return r;
}

/* nothing to fetch: the list and the locus are checked, nothing is queued */
int scePlayGoPrefetch(int handle, const uint16_t *ids, uint32_t n, int8_t minimum_locus)
{
	ARIEL_CALL("%d, %p, %u, %d", handle, (const void *)ids, n, minimum_locus);
	pthread_mutex_lock(&g_lock);
	int r = check_handle(handle);
	if (!r)
		r = check_list(ids, n);
	if (!r && minimum_locus != PG_LOCUS_NOT_DOWNLOADED && minimum_locus != PG_LOCUS_LOCAL_SLOW &&
	    minimum_locus != PG_LOCUS_LOCAL_FAST)
		r = PG_ERROR_BAD_LOCUS;
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* the chunks still to fetch, in the order the title asked for with SetToDoList: none, every chunk
 * is installed. Both pointers are checked before the size (the original, as pgo_stub's README
 * describes it); the list is not written. An entry is { u16 chunk id; s8 locus; s8 reserved } */
int scePlayGoGetToDoList(int handle, void *list, uint32_t n, uint32_t *out_n)
{
	ARIEL_CALL("%d, %p, %u, %p", handle, list, n, (void *)out_n);
	int r = locked_handle(handle);
	if (!r && (!list || !out_n))
		r = PG_ERROR_BAD_POINTER;
	if (!r && (n == 0 || n > PG_LIST_MAX))
		r = PG_ERROR_BAD_SIZE;
	if (!r)
		*out_n = 0;
	return r;
}

/* SceTodo: { u16 chunk id; s8 locus; s8 reserved } (pgo_stub library.h) */
struct pg_todo {
	uint16_t chunk_id;
	int8_t locus;
	int8_t reserved;
};
_Static_assert(sizeof(struct pg_todo) == 4, "a to-do entry is 4 bytes");

static uint8_t g_todo_seen[0x10000 / 8];   /* under the lock: the ids of one SetToDoList list */

/* the chunks the title wants first, in its order. Every chunk is installed, so the list is checked
 * and dropped: GetToDoList answers no entry. The checks every source shares, in their order: the
 * library and the handle, a null list, then the count (pointers before the count, 1..1000: the
 * original as pgo_stub's README describes it), then per entry the chunk id, then its locus (0, 2
 * or 3). A repeated id and a nonzero reserved byte are refused by pgo_stub alone (0x80B2000C,
 * 0x80B20004) and taken by AnyPS5 and rps5e: no answer, a named stop */
int scePlayGoSetToDoList(int handle, const struct pg_todo *list, uint32_t n)
{
	ARIEL_CALL("%d, %p, %u", handle, (const void *)list, n);
	const char *open_case = NULL;
	pthread_mutex_lock(&g_lock);
	int r = check_handle(handle);
	if (!r && !list)
		r = PG_ERROR_BAD_POINTER;
	if (!r && (n == 0 || n > PG_LIST_MAX))
		r = PG_ERROR_BAD_SIZE;
	if (!r) {
		int count = chunk_count();
		memset(g_todo_seen, 0, sizeof g_todo_seen);
		for (uint32_t i = 0; i < n && !r && !open_case; i++) {
			struct pg_todo e = list[i];
			uint8_t bit = (uint8_t)(1u << (e.chunk_id & 7u));
			if (e.chunk_id >= count)
				r = PG_ERROR_BAD_CHUNK_ID;
			else if (g_todo_seen[e.chunk_id >> 3] & bit)
				open_case = "a chunk id listed twice";
			else if (e.locus != PG_LOCUS_NOT_DOWNLOADED && e.locus != PG_LOCUS_LOCAL_SLOW &&
				 e.locus != PG_LOCUS_LOCAL_FAST)
				r = PG_ERROR_BAD_LOCUS;
			else if (e.reserved)
				open_case = "an entry with its reserved byte set";
			g_todo_seen[e.chunk_id >> 3] |= bit;
		}
	}
	pthread_mutex_unlock(&g_lock);
	if (open_case) {
		char why[256];
		snprintf(why, sizeof why, "scePlayGoSetToDoList: %s (the sources disagree, no PS5 answer; "
			 "research/libScePlayGo-spec.md)\n", open_case);
		ariel_stop(why);
	}
	return r;
}

int scePlayGoGetInstallSpeed(int handle, int32_t *speed)
{
	ARIEL_CALL("%d, %p", handle, (void *)speed);
	pthread_mutex_lock(&g_lock);
	int r = check_handle(handle);
	if (!r && !speed)
		r = PG_ERROR_BAD_POINTER;
	if (!r)
		*speed = g_speed;
	pthread_mutex_unlock(&g_lock);
	return r;
}

int scePlayGoSetInstallSpeed(int handle, int32_t speed)
{
	ARIEL_CALL("%d, %d", handle, speed);
	pthread_mutex_lock(&g_lock);
	int r = check_handle(handle);
	if (!r && (speed < PG_SPEED_SUSPENDED || speed > PG_SPEED_FULL))
		r = PG_ERROR_BAD_SPEED;
	if (!r)
		g_speed = speed;
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* optional chunks (type 0 languages, 1 scenarios, 2 the reserved type): every one is supported
 * and installed; scenarios are the five bits of SCE_PLAYGO_MAX_SCENARIO */
static int optional_mask(int handle, uint32_t type, uint64_t *mask)
{
	int r = locked_handle(handle);
	if (!r && !mask)
		r = PG_ERROR_BAD_POINTER;
	if (!r && type > PG_TYPE_LAST)
		r = PG_ERROR_BAD_OPTIONAL_TYPE;
	if (!r)
		*mask = type == PG_TYPE_SCENARIO ? PG_SCENARIO_ALL : ~0ull;
	return r;
}

int scePlayGoGetOptionalChunk(int handle, uint32_t type, uint64_t *mask)
{
	ARIEL_CALL("%d, %u, %p", handle, type, (void *)mask);
	return optional_mask(handle, type, mask);
}

int scePlayGoGetSupportedOptionalChunk(int handle, uint32_t type, uint64_t *mask)
{
	ARIEL_CALL("%d, %u, %p", handle, type, (void *)mask);
	return optional_mask(handle, type, mask);
}

/* every optional chunk is installed: the request is checked, nothing is queued */
int scePlayGoPrefetchOptionalChunk(int handle, uint32_t type, const uint64_t *mask)
{
	ARIEL_CALL("%d, %u, %p", handle, type, (const void *)mask);
	int r = locked_handle(handle);
	if (!r && !mask)
		r = PG_ERROR_BAD_POINTER;
	if (!r && type > PG_TYPE_LAST)
		r = PG_ERROR_BAD_OPTIONAL_TYPE;
	if (!r && type == PG_TYPE_SCENARIO && (*mask & ~PG_SCENARIO_ALL))
		r = PG_ERROR_BAD_SCENARIO_CONFIGURATION;
	return r;
}
