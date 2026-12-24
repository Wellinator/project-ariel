// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNpSessionSignaling, offline (research/clean-room/lot4.md 2): a title may make
 * contexts, but no session, user or connection ever becomes active and no callback is ever called.
 *
 * So a call on a context has one of three ends: the library is not initialised, an argument is
 * wrong, or the answer an offline console is left with (UNAVAILABLE for what would start something,
 * "not found" for what names something started). Outputs are left alone except a new context's id.
 *
 * Title A's PSN.prx only initialises the library on the board; title F imports two of the calls.
 */
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "process.h"

/* read in the 13.60 module (rank 4) */
#define SIGNALING_ERROR_NOT_INITIALIZED       ((int)0x80553301)
#define SIGNALING_ERROR_ALREADY_INITIALIZED   ((int)0x80553302)
#define SIGNALING_ERROR_INVALID_ARGUMENT      ((int)0x80553303)
#define SIGNALING_ERROR_CONTEXT_NOT_FOUND     ((int)0x80553308)
#define SIGNALING_ERROR_GROUP_NOT_FOUND       ((int)0x8055330A)
#define SIGNALING_ERROR_CONNECTION_NOT_FOUND  ((int)0x8055330C)
/* one emulator's (rank 6) */
#define SIGNALING_ERROR_CONTEXT_LIMIT         ((int)0x80553307)
#define SIGNALING_ERROR_UNAVAILABLE           ((int)0x80552D06)

/* SIGNALING_MUTATION (test builds only, system/Makefile): 0 in every real build; each value breaks one
 * rule, and system/test_np_session_signaling.c must fail against it: 1 the lowest free id given (an
 * ended context's comes back), 2 the context looked up before the pointers, 3 a second context for
 * one user, 4 Terminate leaving the contexts live, 5 an eleventh context, 6 GetLocalNetInfo looking
 * the context up, 7 the session's mode and option not checked, 8 Terminate starting the ids again. */
#ifndef SIGNALING_MUTATION
#define SIGNALING_MUTATION 0
#endif

struct signaling_init_param {
	int32_t user;
	uint64_t pool_size;
	uint64_t affinity;
	int32_t priority;
	uint64_t stack_size;
};
_Static_assert(sizeof(struct signaling_init_param) == 40, "the init parameter");
_Static_assert(offsetof(struct signaling_init_param, pool_size) == 8, "the pool size");

struct signaling_context_param {
	int32_t user;
	struct { void *call, *user_data; } callback[3];         /* never called */
};
_Static_assert(sizeof(struct signaling_context_param) == 56, "the context parameter");

struct signaling_session_param {
	uint32_t mode, option;
};

/* one context per user, ten in all (rank 6). The live ones are the entries with an id. */
#define CONTEXTS (SIGNALING_MUTATION == 5 ? 11 : 10)
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;     /* everything below */
static bool g_up;
static struct { uint32_t id; int32_t user; } g_context[11];
static uint32_t g_ids_given;            /* ids count up from 1 for the whole run, also past Terminate */

/* the entry of a live context, or -1; id 0 finds a free entry */
static int entry_of(uint32_t id)
{
	for (int i = 0; i < CONTEXTS; i++)
		if (g_context[i].id == id)
			return i;
	return -1;
}

static bool is_live(uint32_t id)
{
	return id != 0 && entry_of(id) >= 0;
}

/* The checks every call on a context makes, in the module's order: the library, the pointers it must
 * have, the context. 0 when they pass; g_lock held. */
static int refused(bool pointers, uint32_t id)
{
	if (!g_up)
		return SIGNALING_ERROR_NOT_INITIALIZED;
	if (SIGNALING_MUTATION == 2 && !is_live(id))
		return SIGNALING_ERROR_CONTEXT_NOT_FOUND;
	if (!pointers)
		return SIGNALING_ERROR_INVALID_ARGUMENT;
	return is_live(id) ? 0 : SIGNALING_ERROR_CONTEXT_NOT_FOUND;
}

/* a call that changes nothing: the refusal, else what an offline console answers */
static int offline(bool pointers, uint32_t id, int answer)
{
	pthread_mutex_lock(&g_lock);
	int ret = refused(pointers, id);
	pthread_mutex_unlock(&g_lock);
	return ret ? ret : answer;
}

/* the pool the parameter sizes is not allocated: nothing here would use it */
int sceNpSessionSignalingInitialize(const struct signaling_init_param *param)
{
	ARIEL_CALL("%p", (const void *)param);
	int ret = 0;
	pthread_mutex_lock(&g_lock);
	if (g_up)
		ret = SIGNALING_ERROR_ALREADY_INITIALIZED;
	else if (!param || !param->pool_size)
		ret = SIGNALING_ERROR_INVALID_ARGUMENT;
	else
		g_up = true;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

int sceNpSessionSignalingTerminate(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int ret = g_up ? 0 : SIGNALING_ERROR_NOT_INITIALIZED;
	g_up = false;
	for (int i = 0; i < CONTEXTS && SIGNALING_MUTATION != 4; i++)
		g_context[i].id = 0;
	if (SIGNALING_MUTATION == 8)
		g_ids_given = 0;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* an id no context had before; 0 when all 2^32 - 1 are used up. g_lock held */
static uint32_t fresh_id(void)
{
	if (SIGNALING_MUTATION == 1) {
		uint32_t id = 1;
		while (is_live(id))
			id++;
		return id;
	}
	return g_ids_given == UINT32_MAX ? 0 : ++g_ids_given;
}

/* the user id is taken as it comes */
int sceNpSessionSignalingCreateContext2(const struct signaling_context_param *param, uint32_t *id)
{
	ARIEL_CALL("%p, %p", (const void *)param, (void *)id);
	int ret = 0;
	bool used_up = false;
	pthread_mutex_lock(&g_lock);
	if (!g_up) {
		ret = SIGNALING_ERROR_NOT_INITIALIZED;
	} else if (!param || !id) {
		ret = SIGNALING_ERROR_INVALID_ARGUMENT;
	} else {
		int room = entry_of(0);
		for (int i = 0; i < CONTEXTS && SIGNALING_MUTATION != 3; i++)
			if (g_context[i].id && g_context[i].user == param->user)
				room = -1;
		if (room < 0) {
			ret = SIGNALING_ERROR_CONTEXT_LIMIT;
		} else {
			g_context[room].id = fresh_id();
			g_context[room].user = param->user;
			used_up = !g_context[room].id;
			*id = g_context[room].id;
		}
	}
	pthread_mutex_unlock(&g_lock);
	if (used_up)
		ariel_stop("sceNpSessionSignalingCreateContext2: every 32-bit context id was given in this run "
			   "(the console's answer is not known)\n");
	return ret;
}

int sceNpSessionSignalingDestroyContext(uint32_t id)
{
	ARIEL_CALL("%u", id);
	pthread_mutex_lock(&g_lock);
	int ret = refused(true, id);
	if (!ret)
		g_context[entry_of(id)].id = 0;
	pthread_mutex_unlock(&g_lock);
	return ret;
}

/* mode 1 goes without an option and mode 2 with one (rank 6); other modes are not judged */
int sceNpSessionSignalingActivateSession(uint32_t id, const char *session, uint32_t type,
					 const struct signaling_session_param *param, uint32_t *group)
{
	ARIEL_CALL("%u, %p, %u, %p, %p", id, (const void *)session, type, (const void *)param, (void *)group);
	int ret = offline(session && param && group, id, SIGNALING_ERROR_UNAVAILABLE);
	if (ret == SIGNALING_ERROR_UNAVAILABLE && SIGNALING_MUTATION != 7 &&
	    ((param->mode == 1 && param->option != 0) || (param->mode == 2 && param->option == 0)))
		return SIGNALING_ERROR_INVALID_ARGUMENT;
	return ret;
}

int sceNpSessionSignalingActivateUser(uint32_t id, const void *peer, uint32_t *connection)
{
	ARIEL_CALL("%u, %p, %p", id, peer, (void *)connection);
	return offline(peer && connection, id, SIGNALING_ERROR_UNAVAILABLE);
}

int sceNpSessionSignalingRequestPrepare(uint32_t id, uint32_t *request)
{
	ARIEL_CALL("%u, %p", id, (void *)request);
	return offline(request != NULL, id, SIGNALING_ERROR_UNAVAILABLE);
}

int sceNpSessionSignalingDeactivate(uint32_t id, uint32_t group)
{
	ARIEL_CALL("%u, %u", id, group);
	return offline(true, id, SIGNALING_ERROR_GROUP_NOT_FOUND);
}

int sceNpSessionSignalingGetConnectionInfo(uint32_t id, uint32_t connection, uint32_t code, void *info)
{
	ARIEL_CALL_HOT("%u, %u, %u, %p", id, connection, code, info);
	return offline(info != NULL, id, SIGNALING_ERROR_CONNECTION_NOT_FOUND);
}

/* the address and the port may be left out */
int sceNpSessionSignalingGetConnectionStatus(uint32_t id, uint32_t connection, int32_t *status, uint32_t *address,
					     uint16_t *port)
{
	ARIEL_CALL_HOT("%u, %u, %p, %p, %p", id, connection, (void *)status, (void *)address, (void *)port);
	return offline(status != NULL, id, SIGNALING_ERROR_CONNECTION_NOT_FOUND);
}

/* the one call that does not look at its context (rank 6) */
int sceNpSessionSignalingGetLocalNetInfo(uint32_t id, void *info)
{
	ARIEL_CALL("%u, %p", id, info);
	int ret = offline(info != NULL, id, SIGNALING_ERROR_UNAVAILABLE);
	if (ret == SIGNALING_ERROR_CONTEXT_NOT_FOUND && SIGNALING_MUTATION != 6)
		return SIGNALING_ERROR_UNAVAILABLE;
	return ret;
}
