// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/sync_on_address.c against research/libkernel-spec/sync.md
 * (sceKernelSyncOnAddressWait / Wait64 / Wake). Run by `make -C system check`. Exit 0 = every
 * expectation held and the control failed as it must.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
/* _umtx_op's needs (batch 3, tested in test_kbatch3) */
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); _exit(7); }
int ariel_clock_gettime(int id, void *tp) { (void)id, (void)tp; return -1; }

int sceKernelSyncOnAddressWait(uint32_t *, uint32_t, unsigned *, const char *);
int sceKernelSyncOnAddressWait64(uint64_t *, uint64_t, unsigned *, const char *);
int sceKernelSyncOnAddressWake(void *, int32_t);

#define S_EFAULT ((int)0x8002000Eu)
#define S_EAGAIN ((int)0x80020023u)
#define S_ETIMEDOUT ((int)0x8002003Cu)

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

static uint32_t g_word;
static uint8_t g_unaligned[16];
static volatile int g_started;

static void *t_wait(void *arg)
{
	unsigned t = 2000000;   /* 2 s, far more than the test needs */
	__atomic_add_fetch(&g_started, 1, __ATOMIC_SEQ_CST);
	int r = sceKernelSyncOnAddressWait(arg, 0, &t, "t");
	return (void *)(intptr_t)(r ? r : (t > 0 ? 1 : 2));
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	/* control: a 64-bit word differing only in its high half must not be taken as equal */
	uint64_t w64 = 0x100000000ull;
	unsigned t = 1000;
	int control_ok = !expect("control (must fail): 64-bit high half ignored",
				 sceKernelSyncOnAddressWait64(&w64, 0, &t, "c") == S_ETIMEDOUT, 1);
	g_bad -= control_ok;

	t = 0;
	expect("timeout 0 is ETIMEDOUT at once", sceKernelSyncOnAddressWait(&g_word, 0, &t, "z"), S_ETIMEDOUT);
	t = 1000;
	expect("value differs: EAGAIN", sceKernelSyncOnAddressWait(&g_word, 7, &t, "d"), S_EAGAIN);
	expect("EAGAIN leaves the timeout", t, 1000);
	expect("null address EFAULT", sceKernelSyncOnAddressWait(NULL, 0, &t, "n"), S_EFAULT);
	t = 20000;
	expect("20 ms wait times out", sceKernelSyncOnAddressWait(&g_word, 0, &t, "w"), S_ETIMEDOUT);
	expect("time left 0 after a timeout", t, 0);
	expect("wake with nobody waiting: 0", sceKernelSyncOnAddressWake(&g_word, 1), 0);

	/* three waiters; wake 1, then count 0 (at least one), then all */
	pthread_t th[3];
	for (int i = 0; i < 3; i++)
		pthread_create(&th[i], NULL, t_wait, &g_word);
	while (__atomic_load_n(&g_started, __ATOMIC_SEQ_CST) < 3)
		usleep(1000);
	usleep(50000);
	expect("wake 1", sceKernelSyncOnAddressWake(&g_word, 1), 1);
	expect("wake count 0 wakes one", sceKernelSyncOnAddressWake(&g_word, 0), 1);
	expect("wake many: the last one", sceKernelSyncOnAddressWake(&g_word, 100), 1);
	int ok = 0;
	for (int i = 0; i < 3; i++) {
		void *r;
		pthread_join(th[i], &r);
		ok += (intptr_t)r == 1;
	}
	expect("three waiters returned 0 with time left", ok, 3);

	/* unaligned address, and a 64-bit waiter woken through the same table */
	uint32_t *ua = (uint32_t *)(void *)(g_unaligned + 1);
	pthread_t tu;
	g_started = 0;
	pthread_create(&tu, NULL, t_wait, ua);
	while (!__atomic_load_n(&g_started, __ATOMIC_SEQ_CST))
		usleep(1000);
	usleep(50000);
	expect("wake on an unaligned address", sceKernelSyncOnAddressWake(ua, 1), 1);
	void *r;
	pthread_join(tu, &r);
	expect("unaligned waiter returned 0", (intptr_t)r, 1);
	w64 = 0;
	t = 1000;
	expect("64-bit equal value waits (times out)", sceKernelSyncOnAddressWait64(&w64, 0, &t, "e"), S_ETIMEDOUT);

	printf("[soa] %d expectations, %d wrong; control %s\n", g_checks - 1, g_bad,
	       control_ok ? "failed as it must" : "DID NOT FAIL");
	return g_bad || !control_ok;
}
