// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/share_play.c against research/libSceSharePlay-spec.md.
 * Run by `make -C system check`. Exit 0 = every expectation held and the controls failed as they
 * must.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceSharePlayInitialize(void *heap, size_t heap_size);
int sceSharePlayTerminate(void);
int sceSharePlayGetCurrentConnectionInfoA(void *info);
int ariel_share_play_initialized(void);

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

static int in_child(void (*fn)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		fn();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void info_null_after_init(void)
{
	sceSharePlayInitialize(NULL, 0x1800);
	sceSharePlayGetCurrentConnectionInfoA(NULL);
}
static void info_after_init(void)
{
	uint8_t b[72];
	if (sceSharePlayInitialize(NULL, 0x1800) || sceSharePlayGetCurrentConnectionInfoA(b))
		_exit(1);
}

#define INVALID_ARGS        ((int)0x810E0001u)
#define ALREADY_INITIALIZED ((int)0x810E0003u)
#define NOT_INITIALIZED     ((int)0x810E0004u)

static int32_t i32(const uint8_t *b, int off) { int32_t v; memcpy(&v, b + off, 4); return v; }

/* what title F derives from the answer (eboot.bin+0x65ae2e4, read statically): 0 = no session,
 * the two user ids looked up only when not -1 */
static int title_f_sees_no_session(const uint8_t *b)
{
	return i32(b, 0) == 0 && i32(b, 0x40) == -1 && i32(b, 0x44) == -1;
}

int main(void)
{
	static uint8_t heap[0x2000];
	uint8_t info[80];

	/* before Initialize */
	memset(info, 0xa5, sizeof info);
	expect("ConnectionInfoA before Initialize", sceSharePlayGetCurrentConnectionInfoA(info), NOT_INITIALIZED);
	expect("  the buffer untouched", info[0] == 0xa5 && info[0x47] == 0xa5, 1);
	expect("ConnectionInfoA(NULL) before Initialize is the state's error",
	       sceSharePlayGetCurrentConnectionInfoA(NULL), NOT_INITIALIZED);
	expect("Terminate before Initialize", sceSharePlayTerminate(), NOT_INITIALIZED);

	/* the heap rule: a null heap ignores the size, a heap needs 0x1800 */
	expect("Initialize(heap, 0x17ff)", sceSharePlayInitialize(heap, 0x17ff), INVALID_ARGS);
	expect("Initialize(heap, 0)", sceSharePlayInitialize(heap, 0), INVALID_ARGS);
	expect("  not set up", ariel_share_play_initialized(), 0);
	expect("Initialize(heap, 0x1800)", sceSharePlayInitialize(heap, 0x1800), 0);
	expect("Terminate", sceSharePlayTerminate(), 0);
	expect("Initialize(NULL, 0)", sceSharePlayInitialize(NULL, 0), 0);
	expect("Terminate", sceSharePlayTerminate(), 0);

	/* a null pointer after Initialize has no PS5 answer: it stops (a buffer does not) */
	expect("ConnectionInfoA(NULL) after Initialize stops", in_child(info_null_after_init), 7);
	expect("ConnectionInfoA(buffer) after Initialize does not", in_child(info_after_init), 0);

	/* title F's life: Initialize(NULL, 0x1800), the poll every frame, Terminate */
	expect("Initialize(NULL, 0x1800) (title F)", sceSharePlayInitialize(NULL, 0x1800), 0);
	expect("  set up", ariel_share_play_initialized(), 1);
	expect("a second Initialize", sceSharePlayInitialize(NULL, 0x1800), ALREADY_INITIALIZED);
	expect("a second Initialize with a small heap is the state's error",
	       sceSharePlayInitialize(heap, 1), ALREADY_INITIALIZED);
	memset(info, 0xa5, sizeof info);
	expect("ConnectionInfoA", sceSharePlayGetCurrentConnectionInfoA(info), 0);
	int zero = 1;
	for (int i = 0; i < 0x40; i++)
		zero &= info[i] == 0;
	expect("  status, mode, online ids and account ids zero", zero, 1);
	expect("  host user id -1", i32(info, 0x40), -1);
	expect("  visitor user id -1", i32(info, 0x44), -1);
	expect("  72 bytes written, not more", info[0x48] == 0xa5 && info[0x4f] == 0xa5, 1);
	expect("  title F sees no session", title_f_sees_no_session(info), 1);
	for (int f = 0; f < 3; f++)
		sceSharePlayGetCurrentConnectionInfoA(info);
	expect("  the same after more polls", title_f_sees_no_session(info), 1);
	expect("Terminate (title F)", sceSharePlayTerminate(), 0);
	expect("  down", ariel_share_play_initialized(), 0);
	expect("ConnectionInfoA after Terminate", sceSharePlayGetCurrentConnectionInfoA(info), NOT_INITIALIZED);
	expect("a second Terminate", sceSharePlayTerminate(), NOT_INITIALIZED);

	/* controls: title F's reading tells a session apart (a user id put at shadPS4's PS4 offset
	 * 0x18 instead of 0x40 would not be seen as "none"), and a status other than 0 is seen */
	uint8_t c[72];
	memset(c, 0, sizeof c);
	int32_t m1 = -1;
	memcpy(c + 0x18, &m1, 4);
	memcpy(c + 0x2c, &m1, 4);
	int control1 = !title_f_sees_no_session(c);
	sceSharePlayInitialize(NULL, 0x1800);
	sceSharePlayGetCurrentConnectionInfoA(c);
	c[0] = 1;
	int control2 = !title_f_sees_no_session(c);
	sceSharePlayTerminate();
	printf("controls: the PS4 layout %s, a session %s\n", control1 ? "told apart" : "TAKEN FOR NONE",
	       control2 ? "seen" : "NOT SEEN");
	if (!control1 || !control2)
		g_bad++;
	printf("test_share_play: %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
