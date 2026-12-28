// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceRudp, reliable UDP between players (research/libSceRudp-spec.md).
 * Class B (docs/DECISIONS.md 2026-12-24): Ariel's console is offline, so no peer exists. Only the
 * start is here: sceRudpInit, sceRudpSetEventHandler and sceRudpEnableInternalIOThread, as title I
 * calls them at start-up. The start opens no socket and sends nothing, on a console either (the
 * library works on sockets the title binds to a context later). Creating a context, and
 * everything after it, is not provided and stops by name.
 *
 * Source: title I's call sites (rank 2) for the arguments, the order and "negative is a failure".
 * No source gives the error codes or the limits, so a call outside the title's order stops by
 * name instead of answering an invented code.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>

#include "process.h"

#ifndef RUDP_MUTATION
#define RUDP_MUTATION 0         /* 1..3: one rule removed, for test_rudp's controls */
#endif

/* what the start leaves for the first context */
static struct {
	int on, io_thread;
	void *pool;             /* the library's working memory, the title's: untouched here */
	int32_t pool_size;
	void *handler, *handler_arg;
	uint32_t io_stack, io_priority;
} g_rudp;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static void stop_open(const char *fn, const char *what)
{
	char why[256];
	snprintf(why, sizeof why, "%s: %s (no source gives the console's answer; research/libSceRudp-spec.md)\n", fn, what);
	ariel_stop(why);
}

int sceRudpInit(void *pool, int32_t size)
{
	ARIEL_CALL("%p, %#x", pool, (unsigned)size);
	pthread_mutex_lock(&g_lock);
	if (g_rudp.on && RUDP_MUTATION != 1)
		stop_open("sceRudpInit", "a second Init with no End");
	if (!pool || size <= 0)
		stop_open("sceRudpInit", "no pool");
	g_rudp.on = 1;
	g_rudp.pool = pool;
	g_rudp.pool_size = size;
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* handler(event, socket, ...): never called here, since events come from contexts */
int sceRudpSetEventHandler(void *handler, void *arg)
{
	ARIEL_CALL("%p, %p", handler, arg);
	pthread_mutex_lock(&g_lock);
	if (!g_rudp.on)
		stop_open("sceRudpSetEventHandler", "before sceRudpInit");
	if (RUDP_MUTATION != 2) {
		g_rudp.handler = handler;
		g_rudp.handler_arg = arg;
	}
	pthread_mutex_unlock(&g_lock);
	return 0;
}

/* the request is kept, no thread is made: it would serve contexts, and none can exist */
int sceRudpEnableInternalIOThread(uint32_t stack_size, uint32_t priority)
{
	ARIEL_CALL("%#x, %u", stack_size, priority);
	pthread_mutex_lock(&g_lock);
	if (!g_rudp.on)
		stop_open("sceRudpEnableInternalIOThread", "before sceRudpInit");
	if (g_rudp.io_thread && RUDP_MUTATION != 3)
		stop_open("sceRudpEnableInternalIOThread", "a second time");
	g_rudp.io_thread = 1;
	g_rudp.io_stack = stack_size;
	g_rudp.io_priority = priority;
	pthread_mutex_unlock(&g_lock);
	printf("[rudp] internal I/O thread asked for: not made, there is no context for it to serve\n");
	return 0;
}
