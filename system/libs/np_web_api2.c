// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNpWebApi2, the PS5's PSN web API client (research/libSceNpWebApi2-spec.md).
 * Functions are added as the title reaches them. The NP is offline and the user signed out (the
 * author's decisions, 2026-11-07 and 2026-11-10): what a title creates locally works; nothing
 * reaches a network and no push event ever arrives.
 *
 * Sources, level 3 (docs/PS5-ALIGNMENT.md): AnyPS5 6c1efc7 core/libs/prx/libSceNpWebApi2/
 * Export.cpp (a PS5 emulator; ids from one counter, :20) and, for the names of the error codes,
 * shadPS4 4788f0b src/core/libraries/np/np_error.h:546-574 (a PS4 emulator). Where the two give
 * the same answer Ariel gives it; where they differ (an unknown id that only one of them checks)
 * the run stops with the call's name, since the console's answer is not known.
 *
 * sceNpWebApi2Initialize creates a library context with a memory pool over a libSceHttp2 context
 * (AnyPS5 Export.cpp:29-34 and :118-121): ids count up from 1, shared with the library's other
 * handles; nothing is checked.
 *
 * sceNpWebApi2CreateUserContext(libCtxId, userId): a user context on a library context, for one
 * user (AnyPS5 Export.cpp:87-91): the next id of the same counter. An unknown library context
 * stops the run.
 *
 * Push events (AnyPS5 Export.cpp:133-236; shadPS4 np_web_api2.cpp:229-376): a push handle and a
 * filter belong to a library context, a callback to a user context and a filter. All take the
 * next id of the counter. Callbacks are kept and never called: a signed-out console receives no
 * push event.
 *
 * Requests and push contexts (2026-12-01, title E): a request is created and kept locally on a
 * user context; sending it answers NOT_SIGNED_IN, since the user is signed out and nothing reaches
 * PSN. A push context is a PSN registration: its create answers NOT_SIGNED_IN as well, so none
 * ever exists. The error names come from title E's own error-name table (rank 2 of
 * docs/PS5-ALIGNMENT.md, "When the sources disagree": its eboot.bin logs every 0x80553401..
 * 0x8055341c result by SCE name, jump table at 0xda91d2c, checker at 0xb64a6e0); shadPS4 8317cf4
 * np_error.h:552-553 uses the same names. AnyPS5 1891347 answers 0x80553406 (its "UNAVAILABLE",
 * title E's REQUEST_NOT_FOUND) for a send and a push context create; Ariel follows rank 2's names
 * and shadPS4's place (np_web_api2_internal.cpp:716-771): a send of a signed-out user answers
 * NOT_SIGNED_IN 0x80553407 (research/libSceNpWebApi2-spec.md, "Requests and push contexts").
 *
 * WEBAPI2_MUTATION (test builds only, system/Makefile): 0 in every real build. 1..4 each break one
 * answer so that test_net must fail: 1 a send answers 0x80553406 instead of 0x80553407; 2
 * CreateRequest skips the user-context check; 3 a deleted user context keeps its requests; 4
 * DeleteRequest does not free its slot.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>

#include "process.h"

#ifndef WEBAPI2_MUTATION
#define WEBAPI2_MUTATION 0
#endif

#define WEBAPI2_ERROR_INVALID_ARGUMENT       ((int)0x80553402)  /* both sources */
#define WEBAPI2_ERROR_LIB_CONTEXT_NOT_FOUND  ((int)0x80553404)  /* AnyPS5 "INVALID_CONTEXT" */
/* the next four: names from title E's error-name table (eboot.bin, jump table 0xda91d2c) and
 * shadPS4 8317cf4 np_error.h:552-553; AnyPS5 1891347 Export.cpp:22 calls 0x80553406 "UNAVAILABLE" */
#define WEBAPI2_ERROR_USER_CONTEXT_NOT_FOUND ((int)0x80553405)
#define WEBAPI2_ERROR_REQUEST_NOT_FOUND      ((int)0x80553406)
#define WEBAPI2_ERROR_NOT_SIGNED_IN          ((int)0x80553407)
#define WEBAPI2_ERROR_INVALID_CONTENT_PARAMETER ((int)0x80553408)
#define WEBAPI2_ERROR_HANDLE_NOT_FOUND       ((int)0x8055340D)  /* AnyPS5 "INVALID_HANDLE" */

#define WEBAPI2_MAX_CONTEXTS 16
#define WEBAPI2_MAX_IDS      1024   /* ids of the shared counter an object other than a request can
				     * take (Ariel's table, not the console's) */
#define WEBAPI2_MAX_REQUESTS 64     /* live requests (Ariel's table, not the console's) */

enum { K_FREE, K_LIB, K_USER, K_HANDLE, K_FILTER, K_CALLBACK, K_PUSH_CTX_CALLBACK };

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
/* The library's one counter (AnyPS5 Export.cpp:93 in 5e58891): every object, requests included,
 * takes its next value. Requests live in their own table of slots keyed by their int64 id
 * (g_req), so they never index g_id and a title that creates one request per web call can go on
 * past WEBAPI2_MAX_IDS. The other kinds index g_id by their id: once requests have pushed the
 * counter past WEBAPI2_MAX_IDS, take() answers 0 and the call stops naming Ariel's limit
 * (stop_full), so such an object always has an in-range id or the run stops; it never gets a
 * wrong one. */
static int64_t g_next = 1;
/* indexed by the library context's id, which comes from the shared counter */
static struct { int http2_context; uint64_t pool_size; } g_ctx[WEBAPI2_MAX_IDS + 1];
/* owner: the library context (user, handle, filter) or the user context (callbacks);
 * aux: the user (user context), the handle (filter) or the filter (callbacks) */
static struct { int kind; int owner; int aux; void *fn; void *arg; } g_id[WEBAPI2_MAX_IDS + 1];
/* live requests: id 0 is a free slot; user_ctx owns it (freed with it) */
static struct { int64_t id; int user_ctx; int sent; int aborted; } g_req[WEBAPI2_MAX_REQUESTS];

static int is(int id, int kind)
{
	return id > 0 && id <= WEBAPI2_MAX_IDS && g_id[id].kind == kind;
}

/* the next id for an object of <kind>; 0 when Ariel's table is full. Called with the lock held. */
static int take(int kind, int owner, int aux)
{
	if (g_next > WEBAPI2_MAX_IDS)
		return 0;
	int id = (int)g_next++;
	g_id[id].kind = kind;
	g_id[id].owner = owner;
	g_id[id].aux = aux;
	g_id[id].fn = NULL;
	g_id[id].arg = NULL;
	return id;
}

static void stop_full(const char *fn)
{
	char why[160];
	snprintf(why, sizeof why, "%s: more than %d web API ids in Ariel (the console's limit is not known)\n",
		 fn, WEBAPI2_MAX_IDS);
	ariel_stop(why);
}

static void stop_unknown(const char *fn, const char *what)
{
	char why[256];
	snprintf(why, sizeof why, "%s: %s (the sources disagree; the console's answer is not known)\n", fn, what);
	ariel_stop(why);
}

/* int sceNpWebApi2Initialize(int libHttpCtxId, size_t poolSize) */
int sceNpWebApi2Initialize(int http2_context, uint64_t pool_size)
{
	ARIEL_CALL("%d, %#lx", http2_context, (unsigned long)pool_size);
	pthread_mutex_lock(&g_lock);
	int live = 0;   /* Ariel's bound counts the live library contexts, not every id (C5) */
	for (int i = 1; i <= WEBAPI2_MAX_IDS; i++)
		live += g_id[i].kind == K_LIB;
	int id = live < WEBAPI2_MAX_CONTEXTS ? take(K_LIB, 0, 0) : 0;
	if (id) {
		g_ctx[id].http2_context = http2_context;
		g_ctx[id].pool_size = pool_size;
	}
	pthread_mutex_unlock(&g_lock);
	if (!id && live >= WEBAPI2_MAX_CONTEXTS)
		ariel_stop("sceNpWebApi2Initialize: more than 16 live contexts in Ariel (the console's limit is not "
			   "known)\n");
	if (!id)
		stop_full("sceNpWebApi2Initialize");
	printf("[webapi2] library context %d: pool %#lx bytes, http2 context %d\n", id, (unsigned long)pool_size,
	       http2_context);
	return id;
}

/* int sceNpWebApi2CreateUserContext(int libCtxId, SceUserServiceUserId userId) */
int sceNpWebApi2CreateUserContext(int lib_ctx, int user)
{
	ARIEL_CALL("%d, %#x", lib_ctx, (unsigned)user);
	pthread_mutex_lock(&g_lock);
	int known = is(lib_ctx, K_LIB);
	int id = known ? take(K_USER, lib_ctx, user) : 0;
	pthread_mutex_unlock(&g_lock);
	if (!known)
		ariel_stop("sceNpWebApi2CreateUserContext: an unknown library context (the console's answer is not known)\n");
	if (!id)
		stop_full("sceNpWebApi2CreateUserContext");
	printf("[webapi2] user context %d: library context %d, user %#x\n", id, lib_ctx, (unsigned)user);
	return id;
}

/* removes a user context, its callbacks and its requests. Called with the lock held. */
static void drop_user(int user_ctx)
{
	for (int i = 1; i <= WEBAPI2_MAX_IDS; i++)
		if ((g_id[i].kind == K_CALLBACK || g_id[i].kind == K_PUSH_CTX_CALLBACK) && g_id[i].owner == user_ctx)
			g_id[i].kind = K_FREE;
	for (int i = 0; i < WEBAPI2_MAX_REQUESTS && WEBAPI2_MUTATION != 3; i++)
		if (g_req[i].id && g_req[i].user_ctx == user_ctx)
			g_req[i].id = 0;
	g_id[user_ctx].kind = K_FREE;
}

/* int sceNpWebApi2DeleteUserContext(int userCtxId): AnyPS5 answers 0 for any id, shadPS4
 * USER_CONTEXT_NOT_FOUND for an unknown one; a known one is removed with its callbacks and its
 * requests */
int sceNpWebApi2DeleteUserContext(int user_ctx)
{
	ARIEL_CALL("%d", user_ctx);
	pthread_mutex_lock(&g_lock);
	int known = is(user_ctx, K_USER);
	if (known)
		drop_user(user_ctx);
	pthread_mutex_unlock(&g_lock);
	if (!known)
		stop_unknown("sceNpWebApi2DeleteUserContext", "an unknown user context");
	printf("[webapi2] user context %d deleted\n", user_ctx);
	return 0;
}

/* int sceNpWebApi2Terminate(int libCtxId): an unknown library context answers
 * LIB_CONTEXT_NOT_FOUND (both sources); a known one goes with every object it owns (its user
 * contexts' callbacks and requests included, through drop_user) */
int sceNpWebApi2Terminate(int lib_ctx)
{
	ARIEL_CALL("%d", lib_ctx);
	pthread_mutex_lock(&g_lock);
	int known = is(lib_ctx, K_LIB);
	if (known) {
		for (int i = 1; i <= WEBAPI2_MAX_IDS; i++)
			if (g_id[i].kind == K_USER && g_id[i].owner == lib_ctx)
				drop_user(i);
		for (int i = 1; i <= WEBAPI2_MAX_IDS; i++)
			if ((g_id[i].kind == K_HANDLE || g_id[i].kind == K_FILTER) && g_id[i].owner == lib_ctx)
				g_id[i].kind = K_FREE;
		g_id[lib_ctx].kind = K_FREE;
	}
	pthread_mutex_unlock(&g_lock);
	if (!known)
		return WEBAPI2_ERROR_LIB_CONTEXT_NOT_FOUND;
	printf("[webapi2] library context %d terminated\n", lib_ctx);
	return 0;
}

/* int sceNpWebApi2PushEventCreateHandle(int libCtxId) */
int sceNpWebApi2PushEventCreateHandle(int lib_ctx)
{
	ARIEL_CALL("%d", lib_ctx);
	pthread_mutex_lock(&g_lock);
	int known = is(lib_ctx, K_LIB);
	int id = known ? take(K_HANDLE, lib_ctx, 0) : 0;
	pthread_mutex_unlock(&g_lock);
	if (!known)
		return WEBAPI2_ERROR_LIB_CONTEXT_NOT_FOUND;
	if (!id)
		stop_full("sceNpWebApi2PushEventCreateHandle");
	printf("[webapi2] push handle %d: library context %d\n", id, lib_ctx);
	return id;
}

/* int sceNpWebApi2PushEventDeleteHandle(int libCtxId, int handleId): both sources check the
 * library context, then that the handle is one of its own. Its filters stay (neither source
 * removes them with the handle). */
int sceNpWebApi2PushEventDeleteHandle(int lib_ctx, int handle)
{
	ARIEL_CALL("%d, %d", lib_ctx, handle);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (!is(lib_ctx, K_LIB))
		r = WEBAPI2_ERROR_LIB_CONTEXT_NOT_FOUND;
	else if (!is(handle, K_HANDLE) || g_id[handle].owner != lib_ctx)
		r = WEBAPI2_ERROR_HANDLE_NOT_FOUND;
	else
		g_id[handle].kind = K_FREE;
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* int sceNpWebApi2PushEventCreateFilter(int libCtxId, int handleId, const char *npServiceName,
 *     SceNpServiceLabel npServiceLabel, const SceNpWebApi2PushEventFilterParameter *filterParam,
 *     size_t filterParamNum): AnyPS5 checks nothing; shadPS4 refuses a null or empty parameter
 * list and wants a known handle. The parameters are not kept: no push event arrives. */
int sceNpWebApi2PushEventCreateFilter(int lib_ctx, int handle, const char *service, uint32_t label,
				      const void *params, uint64_t count)
{
	ARIEL_CALL("%d, %d, \"%s\", %#x, %p, %lu", lib_ctx, handle, service ? service : "(null)", label, params,
		   (unsigned long)count);
	if (!params || !count)
		stop_unknown("sceNpWebApi2PushEventCreateFilter", "no filter parameter");
	pthread_mutex_lock(&g_lock);
	int known = is(lib_ctx, K_LIB) && is(handle, K_HANDLE) && g_id[handle].owner == lib_ctx;
	int id = known ? take(K_FILTER, lib_ctx, handle) : 0;
	pthread_mutex_unlock(&g_lock);
	if (!known)
		stop_unknown("sceNpWebApi2PushEventCreateFilter", "an unknown library context or push handle");
	if (!id)
		stop_full("sceNpWebApi2PushEventCreateFilter");
	printf("[webapi2] push filter %d: library context %d, handle %d, service \"%s\" label %#x, %lu parameter(s)\n",
	       id, lib_ctx, handle, service ? service : "(null)", label, (unsigned long)count);
	return id;
}

/* int sceNpWebApi2PushEventDeleteFilter(int libCtxId, int filterId) */
int sceNpWebApi2PushEventDeleteFilter(int lib_ctx, int filter)
{
	ARIEL_CALL("%d, %d", lib_ctx, filter);
	pthread_mutex_lock(&g_lock);
	int known = is(lib_ctx, K_LIB) && is(filter, K_FILTER) && g_id[filter].owner == lib_ctx;
	if (known)
		g_id[filter].kind = K_FREE;
	pthread_mutex_unlock(&g_lock);
	if (!known)
		stop_unknown("sceNpWebApi2PushEventDeleteFilter", "an unknown library context or filter");
	return 0;
}

/* both register functions: a null callback answers INVALID_ARGUMENT before any id is looked
 * at (AnyPS5's note, from emulating firmware 13.42's module; shadPS4 the same); the filter must
 * belong to the user context's library context */
static int register_callback(const char *fn, int kind, int user_ctx, int filter, void *cb, void *arg)
{
	if (!cb)
		return WEBAPI2_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_lock);
	int known = is(user_ctx, K_USER) && is(filter, K_FILTER) && g_id[filter].owner == g_id[user_ctx].owner;
	int id = known ? take(kind, user_ctx, filter) : 0;
	if (id) {
		g_id[id].fn = cb;
		g_id[id].arg = arg;
	}
	pthread_mutex_unlock(&g_lock);
	if (!known)
		stop_unknown(fn, "an unknown user context or filter");
	if (!id)
		stop_full(fn);
	printf("[webapi2] %s callback %d: user context %d, filter %d (never called: signed out, no push event)\n",
	       kind == K_CALLBACK ? "push event" : "push context", id, user_ctx, filter);
	return id;
}

static int unregister_callback(const char *fn, int kind, int user_ctx, int cb)
{
	pthread_mutex_lock(&g_lock);
	int known = is(user_ctx, K_USER) && is(cb, kind) && g_id[cb].owner == user_ctx;
	if (known)
		g_id[cb].kind = K_FREE;
	pthread_mutex_unlock(&g_lock);
	if (!known)
		stop_unknown(fn, "an unknown user context or callback");
	return 0;
}

/* int sceNpWebApi2PushEventRegisterCallback(int userCtxId, int filterId,
 *     SceNpWebApi2PushEventCallback cbFunc, void *pUserArg) */
int sceNpWebApi2PushEventRegisterCallback(int user_ctx, int filter, void *cb, void *arg)
{
	ARIEL_CALL("%d, %d, %p, %p", user_ctx, filter, cb, arg);
	return register_callback("sceNpWebApi2PushEventRegisterCallback", K_CALLBACK, user_ctx, filter, cb, arg);
}

/* int sceNpWebApi2PushEventUnregisterCallback(int userCtxId, int callbackId) */
int sceNpWebApi2PushEventUnregisterCallback(int user_ctx, int cb)
{
	ARIEL_CALL("%d, %d", user_ctx, cb);
	return unregister_callback("sceNpWebApi2PushEventUnregisterCallback", K_CALLBACK, user_ctx, cb);
}

/* int sceNpWebApi2PushEventRegisterPushContextCallback(int userCtxId, int filterId,
 *     SceNpWebApi2PushEventPushContextCallback cbFunc, void *pUserArg) */
int sceNpWebApi2PushEventRegisterPushContextCallback(int user_ctx, int filter, void *cb, void *arg)
{
	ARIEL_CALL("%d, %d, %p, %p", user_ctx, filter, cb, arg);
	return register_callback("sceNpWebApi2PushEventRegisterPushContextCallback", K_PUSH_CTX_CALLBACK, user_ctx,
				 filter, cb, arg);
}

/* int sceNpWebApi2PushEventUnregisterPushContextCallback(int userCtxId, int callbackId) */
int sceNpWebApi2PushEventUnregisterPushContextCallback(int user_ctx, int cb)
{
	ARIEL_CALL("%d, %d", user_ctx, cb);
	return unregister_callback("sceNpWebApi2PushEventUnregisterPushContextCallback", K_PUSH_CTX_CALLBACK,
				   user_ctx, cb);
}

/* ---- requests (2026-12-01, title E; research/libSceNpWebApi2-spec.md, "Requests and push
 * contexts"). Nothing is sent: the user is signed out, so a send answers NOT_SIGNED_IN and no
 * request ever has a response. */

/* SceNpWebApi2ContentParameter: title E passes &{length, "application/json; charset=utf-8"}
 * (eboot.bin 0xb624896 and 10 copies); the same layout in both emulators */
struct webapi2_content_parameter {
	uint64_t content_length;     /* @0 */
	const char *content_type;    /* @8 */
};

/* the slot of a live request, or -1. Called with the lock held. */
static int req_slot(int64_t req)
{
	if (req <= 0)
		return -1;
	for (int i = 0; i < WEBAPI2_MAX_REQUESTS; i++)
		if (g_req[i].id == req)
			return i;
	return -1;
}

/* int sceNpWebApi2CreateRequest(int userCtxId, const char *pApiGroup, const char *pPath,
 *     SceNpWebApiHttpMethod method, const SceNpWebApi2ContentParameter *pContentParameter,
 *     int64_t *pRequestId). Checks in order (both emulators; AnyPS5's note: firmware 13.42's
 * module read in disassembly): a null string INVALID_ARGUMENT; a content parameter with a
 * length and no type INVALID_CONTENT_PARAMETER; a null pRequestId stops (AnyPS5 INVALID_ARGUMENT,
 * shadPS4 succeeds without writing; title E never passes null); an unknown user context
 * USER_CONTEXT_NOT_FOUND (AnyPS5 1891347 Export.cpp:88-90, shadPS4 8317cf4
 * np_web_api2_internal.cpp:583-596). Else the next id of the shared counter (> 0: title E's test
 * at eboot.bin 0xb623da8, 0xb623f63); the strings are not kept, nothing is sent. */
int sceNpWebApi2CreateRequest(int user_ctx, const char *api_group, const char *path, const char *method,
			      const void *content_parameter, int64_t *request_id)
{
	ARIEL_CALL("%d, \"%s\", \"%s\", \"%s\", %p, %p", user_ctx, api_group ? api_group : "(null)",
		   path ? path : "(null)", method ? method : "(null)", content_parameter, (void *)request_id);
	if (!api_group || !path || !method)
		return WEBAPI2_ERROR_INVALID_ARGUMENT;
	const struct webapi2_content_parameter *cp = content_parameter;
	if (cp && cp->content_length != 0 && !cp->content_type)
		return WEBAPI2_ERROR_INVALID_CONTENT_PARAMETER;
	if (!request_id)
		stop_unknown("sceNpWebApi2CreateRequest", "a null request id pointer");
	pthread_mutex_lock(&g_lock);
	if (!is(user_ctx, K_USER) && WEBAPI2_MUTATION != 2) {
		pthread_mutex_unlock(&g_lock);
		return WEBAPI2_ERROR_USER_CONTEXT_NOT_FOUND;
	}
	int slot = -1;
	for (int i = 0; i < WEBAPI2_MAX_REQUESTS && slot < 0; i++)
		if (!g_req[i].id)
			slot = i;
	int64_t id = 0;
	if (slot >= 0) {
		id = g_next++;
		g_req[slot].id = id;
		g_req[slot].user_ctx = user_ctx;
		g_req[slot].sent = 0;
		g_req[slot].aborted = 0;
	}
	pthread_mutex_unlock(&g_lock);
	if (slot < 0) {
		char why[160];
		snprintf(why, sizeof why, "sceNpWebApi2CreateRequest: more than %d live requests in Ariel (the "
			 "console's limit is not known)\n", WEBAPI2_MAX_REQUESTS);
		ariel_stop(why);
	}
	*request_id = id;
	printf("[webapi2] request %lld: user context %d, %s %s %s, content %s (kept locally, never sent)\n",
	       (long long)id, user_ctx, method, api_group, path,
	       cp && cp->content_type ? cp->content_type : "(none)");
	return 0;
}

/* int sceNpWebApi2AddHttpRequestHeader(int64_t requestId, const char *pFieldName,
 *     const char *pValue): null strings INVALID_ARGUMENT, an unknown request REQUEST_NOT_FOUND
 * (both emulators); a request already sent stops (shadPS4 AFTER_SEND 0x8055341a, AnyPS5
 * accepts). The header is not kept: nothing is sent. */
int sceNpWebApi2AddHttpRequestHeader(int64_t req, const char *name, const char *value)
{
	ARIEL_CALL("%lld, \"%s\", \"%s\"", (long long)req, name ? name : "(null)", value ? value : "(null)");
	if (!name || !value)
		return WEBAPI2_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_lock);
	int slot = req_slot(req);
	int sent = slot >= 0 && g_req[slot].sent;
	pthread_mutex_unlock(&g_lock);
	if (slot < 0)
		return WEBAPI2_ERROR_REQUEST_NOT_FOUND;
	if (sent)
		stop_unknown("sceNpWebApi2AddHttpRequestHeader", "a header on a request already sent");
	return 0;
}

/* int sceNpWebApi2SendRequest(int64_t requestId, const void *pData, size_t dataSize,
 *     SceNpWebApi2ResponseInformationOption *pRespInfoOption): an unknown request
 * REQUEST_NOT_FOUND (shadPS4); else the request is marked sent and the answer is NOT_SIGNED_IN
 * (the user is signed out; shadPS4 8317cf4 np_web_api2_internal.cpp:716-771; AnyPS5 1891347
 * Export.cpp:269-281 answers 0x80553406: the sources disagree, rank 2's names decided, spec);
 * pRespInfoOption is not written. Title E (eboot.bin 0xb624a24) logs the code by name and gives
 * up, no retry. */
int sceNpWebApi2SendRequest(int64_t req, const void *data, uint64_t size, void *response_info_option)
{
	ARIEL_CALL("%lld, %p, %#lx, %p", (long long)req, data, (unsigned long)size, response_info_option);
	pthread_mutex_lock(&g_lock);
	int slot = req_slot(req);
	if (slot >= 0)
		g_req[slot].sent = 1;
	pthread_mutex_unlock(&g_lock);
	if (slot < 0)
		return WEBAPI2_ERROR_REQUEST_NOT_FOUND;
	printf("[webapi2] request %lld: not sent, the user is signed out (NOT_SIGNED_IN)\n", (long long)req);
	return WEBAPI2_MUTATION == 1 ? WEBAPI2_ERROR_REQUEST_NOT_FOUND : WEBAPI2_ERROR_NOT_SIGNED_IN;
}

/* the response calls: argument checks as shadPS4, then an unknown request REQUEST_NOT_FOUND; a
 * known one has no response (its send answered NOT_SIGNED_IN, or it was never sent) and stops:
 * AnyPS5 1891347 answers 0x80553406 (Export.cpp:353-365, :376-379), shadPS4 8317cf4 reads its
 * own state. Title E reads only after a send >= 0 and the headers only after a 0x82xxxxxx send
 * error, so offline it never gets here. */
static int response_call(const char *fn, int args_ok, int64_t req)
{
	if (!args_ok)
		return WEBAPI2_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_lock);
	int slot = req_slot(req);
	pthread_mutex_unlock(&g_lock);
	if (slot < 0)
		return WEBAPI2_ERROR_REQUEST_NOT_FOUND;
	stop_unknown(fn, "a request with no response (every send answers NOT_SIGNED_IN)");
	return 0;
}

/* int sceNpWebApi2ReadData(int64_t requestId, void *pData, size_t size) */
int sceNpWebApi2ReadData(int64_t req, void *data, uint64_t size)
{
	ARIEL_CALL("%lld, %p, %#lx", (long long)req, data, (unsigned long)size);
	return response_call("sceNpWebApi2ReadData", data && size, req);
}

/* int sceNpWebApi2GetHttpResponseHeaderValueLength(int64_t requestId, const char *pFieldName,
 *     size_t *pValueLength) */
int sceNpWebApi2GetHttpResponseHeaderValueLength(int64_t req, const char *name, uint64_t *len)
{
	ARIEL_CALL("%lld, \"%s\", %p", (long long)req, name ? name : "(null)", (void *)len);
	return response_call("sceNpWebApi2GetHttpResponseHeaderValueLength", name && len, req);
}

/* int sceNpWebApi2GetHttpResponseHeaderValue(int64_t requestId, const char *pFieldName,
 *     char *pValue, size_t valueSize) */
int sceNpWebApi2GetHttpResponseHeaderValue(int64_t req, const char *name, char *value, uint64_t size)
{
	ARIEL_CALL("%lld, \"%s\", %p, %#lx", (long long)req, name ? name : "(null)", (void *)value,
		   (unsigned long)size);
	return response_call("sceNpWebApi2GetHttpResponseHeaderValue", name && value && size, req);
}

/* int sceNpWebApi2AbortRequest(int64_t requestId): an unknown request REQUEST_NOT_FOUND (both
 * emulators; title E's libSceNpCppWebApi.prx maps this code to success at 55 sites: the request
 * is already gone); else 0, the request marked aborted and kept until it is deleted */
int sceNpWebApi2AbortRequest(int64_t req)
{
	ARIEL_CALL("%lld", (long long)req);
	pthread_mutex_lock(&g_lock);
	int slot = req_slot(req);
	if (slot >= 0)
		g_req[slot].aborted = 1;
	pthread_mutex_unlock(&g_lock);
	return slot < 0 ? WEBAPI2_ERROR_REQUEST_NOT_FOUND : 0;
}

/* int sceNpWebApi2DeleteRequest(int64_t requestId): an unknown request REQUEST_NOT_FOUND
 * (AnyPS5 1891347 Export.cpp:250-258, shadPS4); else the request is freed, 0 */
int sceNpWebApi2DeleteRequest(int64_t req)
{
	ARIEL_CALL("%lld", (long long)req);
	pthread_mutex_lock(&g_lock);
	int slot = req_slot(req);
	if (slot >= 0 && WEBAPI2_MUTATION != 4)
		g_req[slot].id = 0;
	pthread_mutex_unlock(&g_lock);
	return slot < 0 ? WEBAPI2_ERROR_REQUEST_NOT_FOUND : 0;
}

/* ---- push contexts: a push context is a PSN registration, so for a signed-out user its create
 * answers NOT_SIGNED_IN and none ever exists (Ariel's reading; AnyPS5 1891347 refuses with
 * 0x80553406, shadPS4 8317cf4 succeeds with a local id: the sources disagree, spec). */

/* int sceNpWebApi2PushEventCreatePushContext(int userCtxId, SceNpWebApi2PushEventPushContextId
 *     *pPushCtxId): null INVALID_ARGUMENT (both), an unknown user context USER_CONTEXT_NOT_FOUND
 * (shadPS4 8317cf4 np_web_api2_internal.cpp:353-370), else NOT_SIGNED_IN with the 37 bytes
 * untouched. Title E (eboot.bin 0xb64b71f) zeroes them first and skips Start on any negative. */
int sceNpWebApi2PushEventCreatePushContext(int user_ctx, void *push_ctx_id)
{
	ARIEL_CALL("%d, %p", user_ctx, push_ctx_id);
	if (!push_ctx_id)
		return WEBAPI2_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_lock);
	int known = is(user_ctx, K_USER);
	pthread_mutex_unlock(&g_lock);
	if (!known)
		return WEBAPI2_ERROR_USER_CONTEXT_NOT_FOUND;
	printf("[webapi2] push context on user context %d: not created, the user is signed out (NOT_SIGNED_IN)\n",
	       user_ctx);
	return WEBAPI2_ERROR_NOT_SIGNED_IN;
}

/* Start and Delete: null INVALID_ARGUMENT (both emulators); any other id stops: no push context
 * can exist, since every create refuses (shadPS4 answers PUSH_CONTEXT_NOT_FOUND 0x8055341c,
 * AnyPS5 0). Title E calls Start only after a create >= 0 and Delete only for an id whose first
 * byte is non-zero. */
static int push_context_call(const char *fn, const void *push_ctx_id)
{
	if (!push_ctx_id)
		return WEBAPI2_ERROR_INVALID_ARGUMENT;
	stop_unknown(fn, "a push context id, while none can exist (every create answers NOT_SIGNED_IN)");
	return 0;
}

/* int sceNpWebApi2PushEventStartPushContextCallback(int userCtxId,
 *     const SceNpWebApi2PushEventPushContextId *pPushCtxId) */
int sceNpWebApi2PushEventStartPushContextCallback(int user_ctx, const void *push_ctx_id)
{
	ARIEL_CALL("%d, %p", user_ctx, push_ctx_id);
	return push_context_call("sceNpWebApi2PushEventStartPushContextCallback", push_ctx_id);
}

/* int sceNpWebApi2PushEventDeletePushContext(int userCtxId,
 *     const SceNpWebApi2PushEventPushContextId *pPushCtxId) */
int sceNpWebApi2PushEventDeletePushContext(int user_ctx, const void *push_ctx_id)
{
	ARIEL_CALL("%d, %p", user_ctx, push_ctx_id);
	return push_context_call("sceNpWebApi2PushEventDeletePushContext", push_ctx_id);
}
