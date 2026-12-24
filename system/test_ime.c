// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/ime.c against research/clean-room/misc-ime.md. Run by
 * `make -C system check`. Exit 0 = every expectation held and the control failed as it must.
 */
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceImeKeyboardOpen(int32_t user, const void *param);
int sceImeKeyboardClose(int32_t user);
int sceImeKeyboardGetResourceId(int32_t user, uint32_t *ids);
int sceImeKeyboardGetInfo(uint32_t resource, void *info);
int sceImeUpdate(void *handler);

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
	uint8_t param[32] = { 0 }, info[36];
	uint32_t ids[7] = { 9, 9, 9, 9, 9, 9, 0x77 };

	expect("Update, nothing open, null handler (measured)", sceImeUpdate(NULL), (int)0x80BC0002);
	expect("KeyboardOpen user -1 (measured)", sceImeKeyboardOpen(-1, param), (int)0x80BC0010);
	expect("KeyboardOpen null param", sceImeKeyboardOpen(0x1001, NULL), (int)0x80BC0031);
	expect("GetInfo, nothing open", sceImeKeyboardGetInfo(0, info), (int)0x80BC0002);
	expect("KeyboardClose, not open", sceImeKeyboardClose(0x1001), (int)0x80BC0002);
	/* no keyboard open for the user: NOT_OPENED and nothing written (a PS5, firmware 11.60:
	 * research/clean-room/misc-ime.md section 7, I1) */
	expect("GetResourceId user -1, nothing open (measured)", sceImeKeyboardGetResourceId(-1, ids), (int)0x80BC0002);
	expect("GetResourceId null array, nothing open (measured)", sceImeKeyboardGetResourceId(0x1001, NULL), (int)0x80BC0002);
	expect("GetResourceId, nothing open", sceImeKeyboardGetResourceId(0x1001, ids), (int)0x80BC0002);
	expect("... the array as it was", ids[0] == 9 && ids[5] == 9 && ids[6] == 0x77, 1);
	expect("KeyboardOpen", sceImeKeyboardOpen(0x1001, param), 0);
	expect("GetResourceId null array, open", sceImeKeyboardGetResourceId(0x1001, NULL), (int)0x80BC0031);
	expect("GetResourceId user -1, another open", sceImeKeyboardGetResourceId(-1, ids), (int)0x80BC0002);
	expect("... the array as it was", ids[0], 9);
	expect("KeyboardOpen again", sceImeKeyboardOpen(0x1001, param), (int)0x80BC0001);
	expect("Update null handler", sceImeUpdate(NULL), (int)0x80BC0022);
	expect("Update: no event", sceImeUpdate((void *)main), 0);
	expect("GetResourceId: no device", sceImeKeyboardGetResourceId(0x1001, ids), (int)0x80BC0004);
	expect("... user written", ids[0], 0x1001);
	expect("... resource ids 0", ids[1] | ids[5], 0);
	expect("... 24 bytes only", ids[6], 0x77);
	expect("GetResourceId another user", sceImeKeyboardGetResourceId(0x1002, ids), (int)0x80BC0002);
	expect("GetInfo: no resource", sceImeKeyboardGetInfo(0, info), (int)0x80BC0023);
	expect("KeyboardClose", sceImeKeyboardClose(0x1001), 0);
	expect("Update after close", sceImeUpdate((void *)main), (int)0x80BC0002);

	/* control: the close check must see a keyboard still open */
	sceImeKeyboardOpen(0x1003, param);
	int r = sceImeUpdate((void *)main);
	g_checks++;
	if (r == (int)0x80BC0002) {
		printf("[bad] control: an open keyboard read as closed\n");
		g_bad++;
	} else {
		printf("[ime] control (must fail): with a keyboard open Update answers %#x, not NOT_OPENED: seen\n", (unsigned)r);
	}
	printf("[ime] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
