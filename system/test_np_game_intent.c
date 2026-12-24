// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/np_game_intent.c against
 * research/libSceNpGameIntent-spec.md. Run by `make -C system check`. Exit 0 = every expectation
 * held and the control failed as it must.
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

int sceNpGameIntentInitialize(const uint64_t *param);
int sceNpGameIntentTerminate(void);
int sceNpGameIntentReceiveIntent(void *info);
int sceNpGameIntentGetPropertyValueString(const void *data, const char *key, char *value, uint64_t size);

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

static uint8_t g_info[0x4148];

int main(void)
{
	char value[16] = "x";
	/* before Initialize: not initialised ahead of the argument checks (13.42 trace) */
	expect("ReceiveIntent before Initialize, null", sceNpGameIntentReceiveIntent(NULL), (int)0x80553802);
	expect("GetPropertyValueString before Initialize, null", sceNpGameIntentGetPropertyValueString(NULL, NULL, NULL, 0), (int)0x80553802);

	uint64_t param[5] = { 0x28 };   /* title A's InitParam (PSN.prx+0x5fd0..0x5fec) */
	expect("Initialize", sceNpGameIntentInitialize(param), 0);

	expect("ReceiveIntent null", sceNpGameIntentReceiveIntent(NULL), (int)0x80553804);
	*(uint64_t *)g_info = 0x560;   /* AnyPS5's helper size, not the receiver's */
	expect("ReceiveIntent size 0x560", sceNpGameIntentReceiveIntent(g_info), (int)0x80553804);
	memset(g_info, 0x5a, sizeof(g_info));
	*(uint64_t *)g_info = 0x4140;
	expect("ReceiveIntent: no intent", sceNpGameIntentReceiveIntent(g_info), (int)0x80553806);
	expect("... user id -1 at +8", *(int32_t *)(g_info + 8), -1);
	expect("... the rest left alone (+0xc)", g_info[0xc], 0x5a);
	expect("... nothing past 0x4140", g_info[0x4140], 0x5a);

	uint8_t data[64] = { 0 };
	expect("GetPropertyValueString empty key", sceNpGameIntentGetPropertyValueString(data, "", value, sizeof(value)), (int)0x80553804);
	expect("GetPropertyValueString size 0", sceNpGameIntentGetPropertyValueString(data, "k", value, 0), (int)0x80553804);
	expect("GetPropertyValueString null data", sceNpGameIntentGetPropertyValueString(NULL, "k", value, sizeof(value)), (int)0x80553804);
	expect("GetPropertyValueString: no value", sceNpGameIntentGetPropertyValueString(data, "activityId", value, sizeof(value)), (int)0x80553807);
	expect("... value emptied", value[0], 0);

	expect("Terminate", sceNpGameIntentTerminate(), 0);
	expect("ReceiveIntent after Terminate", sceNpGameIntentReceiveIntent(g_info), (int)0x80553802);

	/* control: the size check must see a wrong size (0x4138, the bytes the title clears) */
	sceNpGameIntentInitialize(param);
	*(uint64_t *)g_info = 0x4138;
	int r = sceNpGameIntentReceiveIntent(g_info);
	g_checks++;
	if (r == (int)0x80553806) {
		printf("[bad] control: size 0x4138 was taken\n");
		g_bad++;
	} else {
		printf("[game_intent] control (must fail): size 0x4138 refused with %#x: seen\n", (unsigned)r);
	}
	printf("[game_intent] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
