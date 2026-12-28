// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/rudp.c against research/libSceRudp-spec.md. The library is
 * included, not linked: what the start keeps has no reader yet, so the test reads it in place.
 * Run by `make -C system check`; built again with RUDP_MUTATION 1..3 as its controls.
 */
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "libs/rudp.c"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

static uint8_t g_pool[0x400];
static int g_events;
static int on_event(int event, int socket) { (void)event; (void)socket; return ++g_events; }

/* the exit status of fn in a child (7 = ariel_stop) */
static int in_child(void (*fn)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		fn();
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static void init(void) { sceRudpInit(g_pool, sizeof g_pool); }
static void init_no_pool(void) { sceRudpInit(NULL, sizeof g_pool); }
static void set_handler(void) { sceRudpSetEventHandler((void *)on_event, NULL); }
static void enable_thread(void) { sceRudpEnableInternalIOThread(0x4000, 500); }

int main(void)
{
	expect("SetEventHandler before Init stops", in_child(set_handler), 7);
	expect("EnableInternalIOThread before Init stops", in_child(enable_thread), 7);
	expect("Init with no pool stops", in_child(init_no_pool), 7);

	/* title I's start, in its order and with its values */
	memset(g_pool, 0xcd, sizeof g_pool);
	expect("Init", sceRudpInit(g_pool, 0x400), 0);
	expect("SetEventHandler", sceRudpSetEventHandler((void *)on_event, NULL), 0);
	expect("EnableInternalIOThread", sceRudpEnableInternalIOThread(0x4000, 500), 0);
	expect("the pool is kept", g_rudp.pool == g_pool && g_rudp.pool_size == 0x400, 1);
	expect("the handler is kept", g_rudp.handler == (void *)on_event && !g_rudp.handler_arg, 1);
	expect("the thread's request is kept", g_rudp.io_stack == 0x4000 && g_rudp.io_priority == 500, 1);
	int touched = 0;
	for (size_t i = 0; i < sizeof g_pool; i++)
		touched += g_pool[i] != 0xcd;
	expect("the title's pool is untouched", touched, 0);
	expect("no event without a context", g_events, 0);

	expect("a second Init stops", in_child(init), 7);
	expect("a second EnableInternalIOThread stops", in_child(enable_thread), 7);
	printf("[rudp] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad != 0;
}
