// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNpAuth and libSceNpAuthAuthorizedApp, offline (the author, 2026-11-07;
 * class B, 2026-11-13): the user has no PSN account and is signed out, so every request that would
 * reach PSN ends with SCE_NP_ERROR_SIGNED_OUT and no authorization code, id token or issuer id is
 * ever written. Specification: research/clean-room/np-auth.md (3.3, rewritten clean-room
 * 2026-12-21). Ranks as in docs/PS5-ALIGNMENT.md: the codes and the offline answer of the two V3
 * getters are two emulators' (rank 5); the request ids (from 1, never reused, no bound: A2), the
 * unread CreateAsyncRequest parameter (A3), Delete of a dead id answering 0 (A4), the first poll of
 * a started request answering RUNNING (A1) and GetAuthorizedAppCode's checks (its option maximum 1:
 * A5) are one emulator's (rank 6), kept as Ariel's choices. Both libraries live here because
 * GetAuthorizedAppCode looks its request up among libSceNpAuth's.
 *
 * NP_AUTH_MUTATION (0 in every real build) breaks one answer for the test's library controls
 * (system/Makefile builds 1..7): 1 a synchronous getter answers 0; 2 a started request may be
 * started again; 3 the first poll of a started request answers FINISHED; 4 Delete of an id that is
 * not live answers REQUEST_NOT_FOUND; 5 GetAuthorizedAppCode starts the request; 6 the next id is
 * read and written without the lock (two threads may get the same id); 7 Delete drops the newest
 * entry of the table instead of the request it was given.
 */
#include <limits.h>
#include <pthread.h>
#include <unistd.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include "process.h"

#ifndef NP_AUTH_MUTATION
#define NP_AUTH_MUTATION 0
#endif

#define NP_AUTH_ERROR_INVALID_ARGUMENT  ((int)0x80550301u)
#define NP_AUTH_ERROR_INVALID_SIZE      ((int)0x80550302u)
#define NP_AUTH_ERROR_ABORTED           ((int)0x80550304u)
#define NP_AUTH_ERROR_REQUEST_NOT_FOUND ((int)0x80550306u)
#define NP_AUTH_ERROR_INVALID_ID        ((int)0x80550307u)
#define NP_ERROR_SIGNED_OUT             ((int)0x80550006u)

#define NP_AUTH_POLL_FINISHED 0
#define NP_AUTH_POLL_RUNNING  1

#define NP_USER_ID_INVALID (-1)
#define AUTHORIZED_APP_PARAM_SIZE 40u
#define AUTHORIZED_APP_OPTION_MAX 1u

/* SceNpAuthAuthorizedAppCodeParameter, 40 bytes (rank 6); clientId is an opaque 136-byte record
 * Ariel never reads */
struct authorized_app_code_param {
	uint64_t size;
	int32_t user_id;
	uint32_t pad12;
	const void *client_id;
	const char *scope;
	uint32_t option;
	uint32_t pad36;
};
_Static_assert(sizeof(struct authorized_app_code_param) == 40, "the parameter is 40 bytes");

/* one live request */
struct auth_request {
	int id;
	bool async;
	bool started;           /* a V3 getter accepted it */
	bool polled;            /* PollAsync has answered RUNNING once since it started */
	bool aborted;           /* AbortRequest was called (AnyPS5 Export.cpp:58-70) */
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct auth_request *g_reqs;     /* the live requests, in no order (Delete moves the last into the gap) */
static size_t g_nreqs, g_capreqs;
static int g_last_id;                   /* the last id handed out, 0 before the first */

/* the live request with this id, NULL if none; g_lock held */
static struct auth_request *find(int id)
{
	for (size_t i = 0; i < g_nreqs; i++)
		if (g_reqs[i].id == id)
			return &g_reqs[i];
	return NULL;
}

static int create(bool async)
{
	int racy = 0;
	if (NP_AUTH_MUTATION == 6) {
		racy = __atomic_load_n(&g_last_id, __ATOMIC_RELAXED) + 1;
		usleep(20);
		__atomic_store_n(&g_last_id, racy, __ATOMIC_RELAXED);
	}
	pthread_mutex_lock(&g_lock);
	if (g_last_id == INT_MAX) {
		pthread_mutex_unlock(&g_lock);
		ariel_stop("libSceNpAuth: every request id up to INT_MAX handed out (the console's answer "
			   "is not known; research/clean-room/np-auth.md 3.3)\n");
		return NP_AUTH_ERROR_INVALID_ARGUMENT;
	}
	if (g_nreqs == g_capreqs) {
		size_t cap = g_capreqs ? g_capreqs * 2 : 16;
		struct auth_request *grown = realloc(g_reqs, cap * sizeof *grown);
		if (!grown) {
			pthread_mutex_unlock(&g_lock);
			ariel_stop("libSceNpAuth: out of memory for a request\n");
			return NP_AUTH_ERROR_INVALID_ARGUMENT;
		}
		g_reqs = grown;
		g_capreqs = cap;
	}
	int id = NP_AUTH_MUTATION == 6 ? racy : ++g_last_id;
	g_reqs[g_nreqs++] = (struct auth_request){ .id = id, .async = async };
	pthread_mutex_unlock(&g_lock);
	return id;
}

/* int sceNpAuthCreateRequest(void): a new synchronous request's id */
int sceNpAuthCreateRequest(void)
{
	ARIEL_CALL("");
	return create(false);
}

/* int sceNpAuthCreateAsyncRequest(const SceNpAuthCreateAsyncRequestParameter *): a new asynchronous
 * request's id; the parameter (the request thread's settings) is not read (A3) */
int sceNpAuthCreateAsyncRequest(const void *param)
{
	ARIEL_CALL("%p", param);
	return create(true);
}

/* int sceNpAuthDeleteRequest(int): the request is gone; 0 whether it was live or not (A4) */
int sceNpAuthDeleteRequest(int id)
{
	ARIEL_CALL("%d", id);
	pthread_mutex_lock(&g_lock);
	struct auth_request *r = find(id);
	if (r) {
		const struct auth_request last = g_reqs[--g_nreqs];
		if (NP_AUTH_MUTATION != 7)
			*r = last;
	}
	pthread_mutex_unlock(&g_lock);
	if (!r && NP_AUTH_MUTATION == 4)
		return NP_AUTH_ERROR_REQUEST_NOT_FOUND;
	return 0;
}

/* int sceNpAuthAbortRequest(int): an unknown id REQUEST_NOT_FOUND; an unstarted request or a
 * started asynchronous one is marked aborted (AnyPS5 Export.cpp:58-70); a synchronous one that
 * already started has nothing to abort; 0 either way for a known id. */
int sceNpAuthAbortRequest(int id)
{
	ARIEL_CALL("%d", id);
	pthread_mutex_lock(&g_lock);
	struct auth_request *r = find(id);
	int answer = 0;
	if (!r) {
		answer = NP_AUTH_ERROR_REQUEST_NOT_FOUND;
	} else if (!r->started) {
		r->aborted = true;
	} else if (r->async) {
		r->aborted = true;
		r->polled = true;
	}
	pthread_mutex_unlock(&g_lock);
	return answer;
}

/* the V3 getters' shared part, once the output was seen not null: an unknown id, then a started
 * request, then the start (SIGNED_OUT now for a synchronous one, later for an asynchronous one) */
static int start(int id)
{
	pthread_mutex_lock(&g_lock);
	struct auth_request *r = find(id);
	int answer;
	if (!r) {
		answer = NP_AUTH_ERROR_REQUEST_NOT_FOUND;
	} else if (r->started && NP_AUTH_MUTATION != 2) {
		answer = NP_AUTH_ERROR_INVALID_ARGUMENT;
	} else if (r->aborted) {
		answer = NP_AUTH_ERROR_ABORTED;
	} else {
		r->started = true;
		r->polled = false;
		answer = r->async || NP_AUTH_MUTATION == 1 ? 0 : NP_ERROR_SIGNED_OUT;
	}
	pthread_mutex_unlock(&g_lock);
	return answer;
}

/* int sceNpAuthGetAuthorizationCodeV3(int, const SceNpAuthGetAuthorizationCodeParameterV3 *,
 * SceNpAuthorizationCode *, int *issuerId): nothing is ever written */
int sceNpAuthGetAuthorizationCodeV3(int id, const void *param, void *auth_code, int *issuer_id)
{
	ARIEL_CALL("%d, %p, %p, %p", id, param, auth_code, (void *)issuer_id);
	if (!param || !auth_code)
		return NP_AUTH_ERROR_INVALID_ARGUMENT;
	return start(id);
}

/* int sceNpAuthGetIdTokenV3(int, const SceNpAuthGetIdTokenParameterV3 *, SceNpIdToken *) */
int sceNpAuthGetIdTokenV3(int id, const void *param, void *id_token)
{
	ARIEL_CALL("%d, %p, %p", id, param, id_token);
	if (!param || !id_token)
		return NP_AUTH_ERROR_INVALID_ARGUMENT;
	return start(id);
}

/* the asynchronous result of a started request; poll: whether this is PollAsync (its first answer
 * after the start is RUNNING, A1) */
static int async_result(int id, int *result, bool poll)
{
	if (!result)
		return NP_AUTH_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_lock);
	struct auth_request *r = find(id);
	int answer;
	if (!r) {
		answer = NP_AUTH_ERROR_REQUEST_NOT_FOUND;
	} else if (!r->async || !r->started) {
		answer = NP_AUTH_ERROR_INVALID_ID;
	} else if (r->aborted) {
		*result = NP_AUTH_ERROR_ABORTED;
		answer = NP_AUTH_POLL_FINISHED;
	} else if (poll && !r->polled && NP_AUTH_MUTATION != 3) {
		r->polled = true;
		answer = NP_AUTH_POLL_RUNNING;
	} else {
		*result = NP_ERROR_SIGNED_OUT;
		answer = NP_AUTH_POLL_FINISHED;
	}
	pthread_mutex_unlock(&g_lock);
	return answer;
}

/* int sceNpAuthPollAsync(int, int *result): RUNNING 1 once, then FINISHED 0 with SIGNED_OUT */
int sceNpAuthPollAsync(int id, int *result)
{
	ARIEL_CALL_HOT("%d, %p", id, (void *)result);
	return async_result(id, result, true);
}

/* int sceNpAuthWaitAsync(int, int *result): the result is already there offline, no wait */
int sceNpAuthWaitAsync(int id, int *result)
{
	ARIEL_CALL("%d, %p", id, (void *)result);
	return async_result(id, result, false);
}

/* int sceNpAuthGetAuthorizedAppCode(int32_t, const SceNpAuthAuthorizedAppCodeParameter *, char *code,
 * int32_t *issuerId, bool *authorizationRequired) (libSceNpAuthAuthorizedApp): the argument checks,
 * then the request, then SIGNED_OUT; nothing written, the request not started (the user service is
 * not asked: only -1 is refused) */
int sceNpAuthGetAuthorizedAppCode(int32_t id, const void *parameter, char *code, int32_t *issuer_id,
				  bool *authorization_required)
{
	ARIEL_CALL("%d, %p, %p, %p, %p", id, parameter, (void *)code, (void *)issuer_id,
		   (void *)authorization_required);
	const struct authorized_app_code_param *p = parameter;
	if (!p || !code || !authorization_required)
		return NP_AUTH_ERROR_INVALID_ARGUMENT;
	if (p->size != AUTHORIZED_APP_PARAM_SIZE)
		return NP_AUTH_ERROR_INVALID_SIZE;
	if (p->user_id == NP_USER_ID_INVALID || !p->client_id || !p->scope || p->option > AUTHORIZED_APP_OPTION_MAX)
		return NP_AUTH_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_lock);
	struct auth_request *r = find(id);
	if (r && NP_AUTH_MUTATION == 5)
		r->started = true;
	pthread_mutex_unlock(&g_lock);
	return r ? NP_ERROR_SIGNED_OUT : NP_AUTH_ERROR_REQUEST_NOT_FOUND;
}
