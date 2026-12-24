// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/game_update.c against research/libSceGameUpdate-spec.md.
 * Run by `make -C system check`. Exit 0 = every expectation held and the control failed as it must.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceGameUpdateInitialize(void);
int sceGameUpdateTerminate(void);
int sceGameUpdateCreateRequest(void);
int sceGameUpdateDeleteRequest(int id);
int sceGameUpdateCheck(int id, const void *param, void *result);
int sceGameUpdateGetAddcontLatestVersion(uint32_t service_label, const void *label, void *info);

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

int main(void)
{
	uint8_t param[0x30] = { 0 }, result[0x30], info[0x30], label[20] = { 0 };
	*(uint64_t *)param = 0x30;
	memset(result, 0x5a, sizeof(result));
	*(uint64_t *)result = 0x30;
	*(uint64_t *)info = 0x30;

	expect("CreateRequest before Initialize", sceGameUpdateCreateRequest(), (int)0x80412801);
	expect("Terminate before Initialize", sceGameUpdateTerminate(), (int)0x80412801);
	expect("Check id 0 comes first", sceGameUpdateCheck(0, NULL, NULL), (int)0x80412805);
	expect("Check before Initialize", sceGameUpdateCheck(0x20000000, param, result), (int)0x80412801);
	expect("Addcont null before Initialize", sceGameUpdateGetAddcontLatestVersion(0, NULL, info), (int)0x80412803);
	expect("Addcont before Initialize", sceGameUpdateGetAddcontLatestVersion(0, label, info), (int)0x80412801);

	expect("Initialize", sceGameUpdateInitialize(), 0);
	expect("Initialize again", sceGameUpdateInitialize(), (int)0x80412802);
	int id = sceGameUpdateCreateRequest();
	expect("first request id", id, 0x20000000);
	expect("Check null result", sceGameUpdateCheck(id, param, NULL), (int)0x80412803);
	*(uint64_t *)param = 0x28;
	expect("Check param size 0x28", sceGameUpdateCheck(id, param, result), (int)0x80412804);
	*(uint64_t *)param = 0x30;
	*(uint32_t *)(param + 8) = 1;
	expect("Check option 1", sceGameUpdateCheck(id, param, result), (int)0x80412803);
	*(uint32_t *)(param + 8) = 0;
	param[0x2c] = 1;
	expect("Check reserved word", sceGameUpdateCheck(id, param, result), (int)0x80412803);
	param[0x2c] = 0;
	expect("Check: no update", sceGameUpdateCheck(id, param, result), 0);
	expect("... found 0", result[8], 0);
	expect("... addcont_found 0", result[9], 0);
	expect("... content_version untouched", result[0xc], 0x5a);
	expect("Check unknown request", sceGameUpdateCheck(id + 1, param, result), (int)0x80412805);

	int more[8];
	for (int i = 1; i < 8; i++)
		more[i] = sceGameUpdateCreateRequest();
	expect("eighth request", more[7], 0x20000007);
	expect("ninth request", sceGameUpdateCreateRequest(), (int)0x80412806);
	expect("DeleteRequest", sceGameUpdateDeleteRequest(id), 0);
	expect("a freed slot takes the next id, not the freed one", sceGameUpdateCreateRequest(), 0x20000008);
	expect("DeleteRequest again", sceGameUpdateDeleteRequest(id), (int)0x80412805);

	info[8] = 1;
	expect("Addcont", sceGameUpdateGetAddcontLatestVersion(0, label, info), 0);
	expect("... found 0", info[8], 0);

	expect("Terminate", sceGameUpdateTerminate(), 0);
	expect("Initialize after Terminate", sceGameUpdateInitialize(), 0);
	expect("requests were dropped", sceGameUpdateDeleteRequest(0x20000001), (int)0x80412805);

	/* control: a result whose size word is wrong must be refused, not answered */
	int r2 = sceGameUpdateCreateRequest();
	*(uint64_t *)result = 0x2f;
	int r = sceGameUpdateCheck(r2, param, result);
	g_checks++;
	if (r == 0) {
		printf("[bad] control: a 0x2f-byte result was answered\n");
		g_bad++;
	} else {
		printf("[game_update] control (must fail): a 0x2f-byte result refused with %#x: seen\n", (unsigned)r);
	}
	printf("[game_update] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
