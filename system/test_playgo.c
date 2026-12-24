// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/playgo.c against research/libScePlayGo-spec.md.
 * Run by `make -C system check`. Exit 0 = every expectation held and the controls failed as they
 * must.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

static const char *g_table = "";       /* the host file /app0/sce_sys/playgo-chunk.dat maps to */
static const char *g_module = "";      /* ... /app0/fakelib/libScePlayGo.sprx */
static const char *g_config = "";      /* ... /app0/playgo_stub.dat */
int ariel_app0_path(const char *path, char *out, size_t outsz)
{
	const char *host = !strcmp(path, "/app0/sce_sys/playgo-chunk.dat") ? g_table :
			   !strcmp(path, "/app0/fakelib/libScePlayGo.sprx") ? g_module :
			   !strcmp(path, "/app0/playgo_stub.dat") ? g_config : NULL;
	if (!host)
		return -2;
	snprintf(out, outsz, "%s", host);
	return 0;
}

struct init { const void *buf; uint32_t size, reserved; };
struct progress { uint64_t progress, total; };
int ariel_playgo_chunk_count(const uint8_t *b, size_t n);
int scePlayGoInitialize(const struct init *init);
int scePlayGoTerminate(void);
int scePlayGoOpen(int *out, const void *param);
int scePlayGoClose(int handle);
int scePlayGoGetChunkId(int handle, uint16_t *list, uint32_t n, uint32_t *out_n);
int scePlayGoGetInstallChunkId(int handle, uint16_t *list, uint32_t n, uint32_t *out_n);
int scePlayGoGetLocus(int handle, const uint16_t *ids, uint32_t n, int8_t *loci);
int scePlayGoGetProgress(int handle, const uint16_t *ids, uint32_t n, struct progress *out);
int scePlayGoGetEta(int handle, const uint16_t *ids, uint32_t n, int64_t *eta);
int scePlayGoPrefetch(int handle, const uint16_t *ids, uint32_t n, int8_t minimum_locus);
int scePlayGoGetInstallSpeed(int handle, int32_t *speed);
int scePlayGoSetInstallSpeed(int handle, int32_t speed);
int scePlayGoGetOptionalChunk(int handle, uint32_t type, uint64_t *mask);
int scePlayGoGetSupportedOptionalChunk(int handle, uint32_t type, uint64_t *mask);
int scePlayGoPrefetchOptionalChunk(int handle, uint32_t type, const uint64_t *mask);
int scePlayGoGetToDoList(int handle, void *list, uint32_t n, uint32_t *out_n);
struct todo { uint16_t id; int8_t locus, reserved; };
int scePlayGoSetToDoList(int handle, const struct todo *list, uint32_t n);

#define NOT_INIT    (int)0x80B20005
#define ALREADY     (int)0x80B20006
#define INVALID     (int)0x80B20004
#define BAD_HANDLE  (int)0x80B20009
#define BAD_POINTER (int)0x80B2000A
#define BAD_SIZE    (int)0x80B2000B
#define BAD_CHUNK   (int)0x80B2000C
#define BAD_SPEED   (int)0x80B2000D
#define BAD_LOCUS   (int)0x80B20010
#define BAD_TYPE    (int)0x80B20024
#define BAD_SCEN    (int)0x80B20026

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* a plgx table: count at +0x0A, a different value at +0x08 so a reader of the wrong field is seen */
static void write_table(const char *path, unsigned count, unsigned at8)
{
	uint8_t b[0x120] = { 'p', 'l', 'g', 'x' };
	b[0x08] = (uint8_t)at8;
	b[0x0A] = (uint8_t)count;
	b[0x0B] = (uint8_t)(count >> 8);
	FILE *f = fopen(path, "wb");
	fwrite(b, 1, sizeof b, f);
	fclose(f);
}

/* the exit status of fn in a child (7 = ariel_stop) */
static int in_child(void (*fn)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (!p) {
		fn();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* SetToDoList's two cases with no PS5 answer, on the open handle 1 of a 3-chunk table */
static void todo_twice(void)
{
	struct todo t[3] = { { 0, 3, 0 }, { 1, 3, 0 }, { 0, 3, 0 } };
	scePlayGoSetToDoList(1, t, 3);
}

static void todo_reserved(void)
{
	struct todo t[2] = { { 0, 3, 0 }, { 1, 3, 1 } };
	scePlayGoSetToDoList(1, t, 2);
}

/* a package with neither a table nor a module (title F): in a child, since the count is read once.
 * Exit 0 = chunk 0 only, installed; 7 = ariel_stop */
static void query_none(void)
{
	static uint8_t heap[0x200000];
	struct init in = { heap, sizeof heap, 0 };
	int h;
	uint32_t n = 0;
	uint16_t list[1000], first = 0, second = 1;
	int8_t locus = 0;
	g_table = "/nonexistent/playgo-chunk.dat";
	scePlayGoInitialize(&in);
	scePlayGoOpen(&h, NULL);
	if (scePlayGoGetChunkId(h, NULL, 0, &n) || n != 1)
		_exit(10);
	memset(list, 0xff, sizeof list);
	if (scePlayGoGetChunkId(h, list, 1000, &n) || n != 1 || list[0] != 0 || list[1] != 0xffff)   /* title F's call */
		_exit(11);
	if (scePlayGoGetLocus(h, &first, 1, &locus) || locus != 3)
		_exit(12);
	if (scePlayGoGetLocus(h, &second, 1, &locus) != BAD_CHUNK)
		_exit(13);
	struct todo one = { 0, 3, 0 }, past = { 1, 3, 0 };
	if (scePlayGoSetToDoList(h, &one, 1) || scePlayGoSetToDoList(h, &past, 1) != BAD_CHUNK)
		_exit(14);
	memset(list, 0xff, sizeof list);
	if (scePlayGoGetInstallChunkId(h, list, 1000, &n) || n != 1 || list[0] != 0 || list[1] != 0xffff)
		_exit(15);
	struct progress pr = { 0, 0 };
	int64_t eta = -1;
	if (scePlayGoGetProgress(h, &first, 1, &pr) || pr.progress != pr.total || !pr.total ||
	    scePlayGoGetProgress(h, &second, 1, &pr) != BAD_CHUNK)
		_exit(16);
	if (scePlayGoGetEta(h, &first, 1, &eta) || eta != 0 || scePlayGoGetEta(h, &second, 1, &eta) != BAD_CHUNK)
		_exit(17);
	if (scePlayGoPrefetch(h, &first, 1, 3) || scePlayGoPrefetch(h, &second, 1, 3) != BAD_CHUNK)
		_exit(18);
}

/* a package with no table and a module in fakelib/: in a child, since the count is read once.
 * Exit 0 = every answer is the stand-in's default (1000 chunks, ids 0 to 999), 7 = ariel_stop */
static void query_standin(void)
{
	static uint8_t heap[0x200000];
	struct init in = { heap, sizeof heap, 0 };
	int h;
	uint32_t n = 0;
	uint16_t list[64], last = 999, past = 1000;
	int8_t locus = 0;
	g_table = "/nonexistent/playgo-chunk.dat";
	scePlayGoInitialize(&in);
	scePlayGoOpen(&h, NULL);
	if (scePlayGoGetChunkId(h, NULL, 0, &n) || n != 1000)
		_exit(10);
	memset(list, 0xff, sizeof list);
	if (scePlayGoGetChunkId(h, list, 64, &n) || n != 64 || list[0] != 0 || list[63] != 63)   /* title D's call */
		_exit(11);
	if (scePlayGoGetLocus(h, &last, 1, &locus) || locus != 3)
		_exit(12);
	if (scePlayGoGetLocus(h, &past, 1, &locus) != BAD_CHUNK)
		_exit(13);
	/* SetToDoList's upper bound taken: 1000 entries, every id once, locus 3 */
	static struct todo all[1000];
	for (uint16_t i = 0; i < 1000; i++)
		all[i] = (struct todo){ i, 3, 0 };
	if (scePlayGoSetToDoList(h, all, 1000))
		_exit(14);
}

static void write_file(const char *path, const char *text, size_t n)
{
	FILE *f = fopen(path, "wb");
	fwrite(text, 1, n, f);
	fclose(f);
}

int main(void)
{
	static uint8_t heap[0x200000];
	char path[] = "/tmp/test_playgo_XXXXXX";
	int fd = mkstemp(path);
	close(fd);
	write_table(path, 3, 7);

	/* a package with neither a chunk table nor a module in fakelib/ (title F): chunk 0 only,
	 * installed, the author's decision of 2026-12-07 (id 1 refused) */
	expect("no chunk table, no module: chunk 0 only, installed", in_child(query_none), 0);

	/* no table, but the package carries the pgo_stub module: its default layout. The module is
	 * recognised by the configuration path it holds (with its NUL), here between other bytes */
	char module[] = "/tmp/test_playgo_mod_XXXXXX", config[] = "/tmp/test_playgo_cfg_XXXXXX";
	close(mkstemp(module));
	close(mkstemp(config));
	unlink(config);
	static const char standin[] = "\x7f" "ELF....rb\0/app0/playgo_stub.dat\0french_ca";
	write_file(module, standin, sizeof standin);
	g_module = module, g_config = config;
	expect("no table, the stand-in module, no configuration: 1000 chunks", in_child(query_standin), 0);
	write_file(config, "80\n", 3);
	expect("the stand-in's configuration file: the run stops", in_child(query_standin), 7);
	unlink(config);
	/* control: a module that is not the known stand-in (the path cut by one byte) is not followed:
	 * its configuration file, present, is not looked at (no stop), and the answer is chunk 0 only */
	static const char other[] = "\x7f" "ELF....rb\0/app0/playgo_stub.da\0french_ca";
	write_file(module, other, sizeof other);
	write_file(config, "80\n", 3);
	int control0 = in_child(query_none);
	unlink(config);
	unlink(module);
	g_module = g_config = "";
	g_table = path;

	/* the parser */
	uint8_t hdr[0x0C] = { 'p', 'l', 'g', 'x', 0, 0x10, 0, 0, 1, 0, 1, 0 };
	expect("parse a one-chunk header", ariel_playgo_chunk_count(hdr, sizeof hdr), 1);
	expect("parse a short header", ariel_playgo_chunk_count(hdr, 0x0B), -1);
	hdr[0x0A] = 0;
	expect("parse count 0", ariel_playgo_chunk_count(hdr, sizeof hdr), -1);
	hdr[0x0A] = 1, hdr[3] = 'y';
	expect("parse a bad magic", ariel_playgo_chunk_count(hdr, sizeof hdr), -1);

	struct init in = { heap, sizeof heap, 0 };
	int h = 0;
	uint32_t n = 0;
	uint16_t ids[4] = { 0, 1, 2, 3 }, list[8];
	int8_t loci[4];
	struct progress pr;
	int64_t eta = -1;
	int32_t speed = -1;
	uint64_t mask = 0;

	/* before Initialize */
	expect("Open before Initialize", scePlayGoOpen(&h, NULL), NOT_INIT);
	expect("Terminate before Initialize", scePlayGoTerminate(), NOT_INIT);
	expect("GetLocus before Initialize", scePlayGoGetLocus(1, ids, 1, loci), NOT_INIT);
	struct todo t0 = { 0, 3, 0 };
	expect("SetToDoList before Initialize", scePlayGoSetToDoList(1, &t0, 1), NOT_INIT);

	/* Initialize's checks: the heap is SCE_PLAYGO_HEAP_SIZE */
	expect("Initialize null", scePlayGoInitialize(NULL), INVALID);
	struct init small = { heap, sizeof heap - 1, 0 }, nobuf = { NULL, sizeof heap, 0 }, res = { heap, sizeof heap, 1 };
	expect("Initialize a heap 1 byte short", scePlayGoInitialize(&small), INVALID);
	expect("Initialize no buffer", scePlayGoInitialize(&nobuf), INVALID);
	expect("Initialize reserved", scePlayGoInitialize(&res), INVALID);
	expect("Initialize", scePlayGoInitialize(&in), 0);
	expect("Initialize again", scePlayGoInitialize(&in), ALREADY);

	/* the handle */
	expect("GetLocus before Open", scePlayGoGetLocus(1, ids, 1, loci), BAD_HANDLE);
	expect("SetToDoList before Open", scePlayGoSetToDoList(1, &t0, 1), BAD_HANDLE);
	expect("Open null", scePlayGoOpen(NULL, NULL), BAD_POINTER);
	expect("Open", scePlayGoOpen(&h, NULL), 0);
	expect("the handle", h, 1);

	/* chunk ids, title C's sequence: the count, then the list of up to 1000 */
	expect("GetChunkId null count", scePlayGoGetChunkId(h, NULL, 0, NULL), BAD_POINTER);
	expect("GetChunkId count", scePlayGoGetChunkId(h, NULL, 0, &n), 0);
	expect("count from +0x0A, not +0x08 (control: 7)", n, 3);
	expect("GetChunkId size 0", scePlayGoGetChunkId(h, list, 0, &n), BAD_SIZE);
	expect("GetChunkId size 1001", scePlayGoGetChunkId(h, list, 1001, &n), BAD_SIZE);
	memset(list, 0xff, sizeof list);
	expect("GetChunkId 1000", scePlayGoGetChunkId(h, list, 1000, &n), 0);
	expect("ids written", n, 3);
	expect("ids 0 1 2", list[0] | list[1] << 4 | list[2] << 8, 0x210);
	expect("nothing past them", list[3], 0xffff);
	expect("GetChunkId 2 of 3", scePlayGoGetChunkId(h, list, 2, &n), 0);
	expect("2 written", n, 2);
	expect("GetInstallChunkId count", scePlayGoGetInstallChunkId(h, NULL, 0, &n), 0);
	expect("installed = all", n, 3);
	expect("GetChunkId bad handle", scePlayGoGetChunkId(2, NULL, 0, &n), BAD_HANDLE);

	/* locus */
	memset(loci, 0, sizeof loci);
	expect("GetLocus 3", scePlayGoGetLocus(h, ids, 3, loci), 0);
	expect("LOCAL_FAST each", loci[0] == 3 && loci[1] == 3 && loci[2] == 3, 1);
	expect("nothing past them", loci[3], 0);
	expect("GetLocus id 3 of 3 (the last id + 1)", scePlayGoGetLocus(h, ids + 3, 1, loci), BAD_CHUNK);
	expect("GetLocus null list", scePlayGoGetLocus(h, NULL, 1, loci), BAD_POINTER);
	expect("GetLocus null out", scePlayGoGetLocus(h, ids, 1, NULL), BAD_POINTER);
	expect("GetLocus 0", scePlayGoGetLocus(h, ids, 0, loci), BAD_SIZE);
	expect("GetLocus 1001", scePlayGoGetLocus(h, ids, 1001, loci), BAD_SIZE);

	/* progress and ETA */
	memset(&pr, 0, sizeof pr);
	expect("GetProgress", scePlayGoGetProgress(h, ids, 1, &pr), 0);
	expect("progress = total", pr.progress == pr.total && pr.total != 0, 1);
	expect("GetProgress bad id", scePlayGoGetProgress(h, ids + 3, 1, &pr), BAD_CHUNK);
	expect("GetProgress null", scePlayGoGetProgress(h, ids, 1, NULL), BAD_POINTER);
	expect("GetEta", scePlayGoGetEta(h, ids, 3, &eta), 0);
	expect("ETA 0", eta, 0);
	expect("GetEta size 0", scePlayGoGetEta(h, ids, 0, &eta), BAD_SIZE);

	/* prefetch */
	expect("Prefetch locus 3", scePlayGoPrefetch(h, ids, 1, 3), 0);
	expect("Prefetch locus 1", scePlayGoPrefetch(h, ids, 1, 1), BAD_LOCUS);
	expect("Prefetch bad id", scePlayGoPrefetch(h, ids + 3, 1, 3), BAD_CHUNK);

	/* the to-do list: nothing is left to fetch, the list is not written; the pointers before the
	 * size (a size-first reader answers BAD_SIZE to the third call) */
	uint32_t todo[4] = { 0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a, 0x5a5a5a5a };
	n = 9;
	expect("GetToDoList", scePlayGoGetToDoList(h, todo, 4, &n), 0);
	expect("no entry", n, 0);
	expect("the list untouched", todo[0], 0x5a5a5a5a);
	expect("GetToDoList null list", scePlayGoGetToDoList(h, NULL, 4, &n), BAD_POINTER);
	expect("GetToDoList null count with size 0", scePlayGoGetToDoList(h, todo, 0, NULL), BAD_POINTER);
	expect("GetToDoList size 0", scePlayGoGetToDoList(h, todo, 0, &n), BAD_SIZE);
	expect("GetToDoList size 1001", scePlayGoGetToDoList(h, todo, 1001, &n), BAD_SIZE);
	expect("GetToDoList bad handle", scePlayGoGetToDoList(2, todo, 4, &n), BAD_HANDLE);

	/* SetToDoList, title F's list: every id GetChunkId gave, locus 3 (LOCAL_FAST), reserved 0, in
	 * a buffer of 1000 entries the title fills with 0xffff first; then it reads GetToDoList */
	static struct todo tf[1000];
	memset(tf, 0xff, sizeof tf);
	expect("GetChunkId for the list", scePlayGoGetChunkId(h, list, 1000, &n), 0);
	uint32_t tfn = n;
	for (uint32_t i = 0; i < tfn; i++)
		tf[i] = (struct todo){ list[i], 3, 0 };
	expect("SetToDoList title F's list", scePlayGoSetToDoList(h, tf, tfn), 0);
	expect("the list not written", tf[0].id == 0 && tf[2].id == 2 && tf[2].locus == 3 && tf[3].id == 0xffff, 1);
	n = 9;
	expect("GetToDoList after it", scePlayGoGetToDoList(h, todo, 1000, &n), 0);
	expect("still no entry", n, 0);
	struct todo t3[3] = { { 2, 0, 0 }, { 0, 2, 0 }, { 1, 3, 0 } };
	expect("SetToDoList loci 0, 2, 3 in any order", scePlayGoSetToDoList(h, t3, 3), 0);
	expect("SetToDoList one entry", scePlayGoSetToDoList(h, t3, 1), 0);
	expect("SetToDoList bad handle", scePlayGoSetToDoList(2, t3, 3), BAD_HANDLE);
	expect("SetToDoList null list", scePlayGoSetToDoList(h, NULL, 3), BAD_POINTER);
	expect("SetToDoList null list, size 0 (pointer first)", scePlayGoSetToDoList(h, NULL, 0), BAD_POINTER);
	expect("SetToDoList size 0", scePlayGoSetToDoList(h, t3, 0), BAD_SIZE);
	static struct todo big[1001];
	expect("SetToDoList size 1001", scePlayGoSetToDoList(h, big, 1001), BAD_SIZE);
	struct todo bad[2] = { { 0, 3, 0 }, { 3, 3, 0 } };
	expect("SetToDoList id 3 of 3", scePlayGoSetToDoList(h, bad, 2), BAD_CHUNK);
	bad[1] = (struct todo){ 1, 1, 0 };
	expect("SetToDoList locus 1", scePlayGoSetToDoList(h, bad, 2), BAD_LOCUS);
	bad[1].locus = -1;
	expect("SetToDoList locus -1", scePlayGoSetToDoList(h, bad, 2), BAD_LOCUS);
	bad[1].locus = 4;
	expect("SetToDoList locus 4", scePlayGoSetToDoList(h, bad, 2), BAD_LOCUS);
	bad[0] = (struct todo){ 0, 1, 0 }, bad[1] = (struct todo){ 7, 3, 0 };
	expect("SetToDoList entry by entry (entry 0's locus first)", scePlayGoSetToDoList(h, bad, 2), BAD_LOCUS);
	bad[0] = (struct todo){ 9, 1, 0 };
	expect("SetToDoList the id before the locus", scePlayGoSetToDoList(h, bad, 1), BAD_CHUNK);
	expect("SetToDoList a repeated id: the run stops", in_child(todo_twice), 7);
	expect("SetToDoList a reserved byte: the run stops", in_child(todo_reserved), 7);
	/* control: one entry more than the title filled (an id 0xffff) must be refused, so the
	 * checks read the entries the title passes */
	int control3 = scePlayGoSetToDoList(h, tf, tfn + 1) == BAD_CHUNK;

	/* install speed */
	expect("GetInstallSpeed", scePlayGoGetInstallSpeed(h, &speed), 0);
	expect("starts FULL", speed, 2);
	expect("SetInstallSpeed 1", scePlayGoSetInstallSpeed(h, 1), 0);
	expect("GetInstallSpeed", scePlayGoGetInstallSpeed(h, &speed), 0);
	expect("TRICKLE kept", speed, 1);
	expect("SetInstallSpeed 3", scePlayGoSetInstallSpeed(h, 3), BAD_SPEED);
	expect("SetInstallSpeed -1", scePlayGoSetInstallSpeed(h, -1), BAD_SPEED);
	expect("GetInstallSpeed null", scePlayGoGetInstallSpeed(h, NULL), BAD_POINTER);

	/* optional chunks: title C asks types 1 and 0 */
	expect("GetSupportedOptionalChunk 1", scePlayGoGetSupportedOptionalChunk(h, 1, &mask), 0);
	expect("five scenarios", mask, 0x1f);
	expect("GetSupportedOptionalChunk 0", scePlayGoGetSupportedOptionalChunk(h, 0, &mask), 0);
	expect("every language", mask, -1);
	expect("GetOptionalChunk 2", scePlayGoGetOptionalChunk(h, 2, &mask), 0);
	expect("GetOptionalChunk 3", scePlayGoGetOptionalChunk(h, 3, &mask), BAD_TYPE);
	expect("GetOptionalChunk null", scePlayGoGetOptionalChunk(h, 0, NULL), BAD_POINTER);
	mask = 0x1f;
	expect("PrefetchOptionalChunk scenarios 0-4", scePlayGoPrefetchOptionalChunk(h, 1, &mask), 0);
	mask = 0x20;
	expect("PrefetchOptionalChunk scenario 5", scePlayGoPrefetchOptionalChunk(h, 1, &mask), BAD_SCEN);
	expect("PrefetchOptionalChunk languages", scePlayGoPrefetchOptionalChunk(h, 0, &mask), 0);
	expect("PrefetchOptionalChunk type 3", scePlayGoPrefetchOptionalChunk(h, 3, &mask), BAD_TYPE);

	/* Close and Terminate */
	expect("Close", scePlayGoClose(h), 0);
	expect("Close again", scePlayGoClose(h), BAD_HANDLE);
	expect("Terminate", scePlayGoTerminate(), 0);
	expect("Terminate again", scePlayGoTerminate(), NOT_INIT);
	expect("Open after Terminate", scePlayGoOpen(&h, NULL), NOT_INIT);

	/* controls: the id one past the table must be refused, and a table read at +0x08 is seen */
	int control1 = scePlayGoInitialize(&in) == 0 && scePlayGoOpen(&h, NULL) == 0 &&
		       scePlayGoGetLocus(h, ids + 3, 1, loci) != 0;
	uint8_t b[0x0C] = { 'p', 'l', 'g', 'x', 0, 0, 0, 0, 7, 0, 3, 0 };
	int control2 = ariel_playgo_chunk_count(b, sizeof b) != b[0x08];
	unlink(path);
	printf("controls: an unknown module in fakelib/ %s, the id past the table %s, the +0x08 reading %s, "
	       "the to-do entry past the title's %s\n",
	       control0 == 0 ? "is not followed" : "IS FOLLOWED",
	       control1 ? "refused" : "ACCEPTED", control2 ? "differs" : "MATCHES",
	       control3 ? "refused" : "ACCEPTED");
	if (control0 != 0 || !control1 || !control2 || !control3)
		g_bad++;
	printf("test_playgo: %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
