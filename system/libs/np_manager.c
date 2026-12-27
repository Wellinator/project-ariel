// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNpManager, offline: the user has no PSN account and is signed out
 * (the author, 2026-11-07). Specification: research/clean-room/np-auth.md (the codes: 2; the three
 * state-callback functions: 3.1, rewritten clean-room 2026-12-21; everything else is kept code,
 * listed in its section 1). Ranks as in docs/PS5-ALIGNMENT.md. The signed-out state 1 is two
 * emulators' (rank 5); the kept functions' answers are one emulator's (rank 6) unless their comment
 * says otherwise.
 *
 * Offline is a state the PS5 itself has: a console user who never signed up for PSN, or a console
 * not connected. The title sees what such a console shows it: signed out, unreachable, no account
 * id, no country.
 */
#include <pthread.h>
#include <stdint.h>
#include <string.h>

#include "process.h"

#define NP_ERROR_INVALID_ARGUMENT       ((int)0x80550003u)
#define NP_ERROR_SIGNED_OUT             ((int)0x80550006u)

#define NP_STATE_SIGNED_OUT             1u      /* np-auth.md 3.1 (rank 5) */
#define NP_REACHABILITY_UNAVAILABLE     0u

int sceNpGetState(int32_t user, uint32_t *state)
{
	ARIEL_CALL("%#x, %p", user, (void *)state);
	if (!state)
		return NP_ERROR_INVALID_ARGUMENT;
	*state = NP_STATE_SIGNED_OUT;
	return 0;
}

int sceNpGetNpReachabilityState(int32_t user, uint32_t *state)
{
	ARIEL_CALL("%#x, %p", user, (void *)state);
	if (!state)
		return NP_ERROR_INVALID_ARGUMENT;
	*state = NP_REACHABILITY_UNAVAILABLE;
	return 0;
}

/* no account: SIGNED_OUT, nothing written, no argument checked (kept code, np-auth.md 1; rank 6) */
/* int sceNpGetAccountAge(request, user, uint8_t *age): no account, so SIGNED_OUT; a null age
 * pointer INVALID_ARGUMENT (AnyPS5 libSceNpManager/Export.cpp:1150-1155) */
int sceNpGetAccountAge(int req_id, int user_id, uint8_t *age)
{
	ARIEL_CALL("%d, %d, %p", req_id, user_id, (void *)age);
	if (!age)
		return NP_ERROR_INVALID_ARGUMENT;
	return NP_ERROR_SIGNED_OUT;
}

int sceNpGetAccountIdA(int32_t user, uint64_t *account_id)
{
	ARIEL_CALL("%#x, %p", user, (void *)account_id);
	return NP_ERROR_SIGNED_OUT;
}

int sceNpGetAccountCountryA(int32_t user, void *country)
{
	ARIEL_CALL("%#x, %p", user, country);
	if (!country)
		return NP_ERROR_INVALID_ARGUMENT;
	return NP_ERROR_SIGNED_OUT;
}

/* ---- what title A's PSN.prx imports, and titles E and F after it (np-auth.md 1 and 3.1) ---- */

#define NP_ERROR_CALLBACK_ALREADY_REGISTERED ((int)0x80550008u)   /* np-auth.md 2 */
#define NP_ERROR_CALLBACK_NOT_REGISTERED     ((int)0x80550009u)
#define NP_ERROR_REQUEST_NOT_FOUND           ((int)0x80550014u)
#define NP_ERROR_INVALID_ID                  ((int)0x80550015u)
#define NP_ERROR_CALLBACK_MAX                ((int)0x8055001Du)
#define NP_ERROR_INVALID_SIZE                ((int)0x80550011u)
#define NP_ERROR_REQUEST_MAX                 ((int)0x80550013u)
#define NP_STATE_CALLBACK_MAX 8       /* np-auth.md 4 (rank 4) */

/* Requests (title F, 2026-12-03): one pool for sceNpCreateRequest and sceNpCreateAsyncRequest,
 * ids from 0x20000001, the lowest free one handed out, a 33rd live request refused with
 * REQUEST_MAX; Poll, Abort and Delete refuse an id of 0 or less with INVALID_ARGUMENT. Kept code
 * (np-auth.md 1): firmware 13.42's module as an emulator's note reports it, run in an emulator and
 * not on a console (rank 4); a second emulator has the same base and limit. */
#define NP_FIRST_REQUEST_ID 0x20000001
#define NP_MAX_REQUESTS 32
#define NP_ASYNC_PARAM_SIZE 0x18u

typedef void (*np_state_callback_a)(int32_t user, uint32_t state, void *userdata);

static pthread_mutex_t g_np_lock = PTHREAD_MUTEX_INITIALIZER;
/* the state callbacks, by id - 1 (research/clean-room/np-auth.md 3.1): a slot is used while fn is
 * set; told is set once CheckCallback has called it; seq orders registrations, so a CheckCallback
 * calls only those made before it began */
struct np_state_slot {
	np_state_callback_a fn;
	void *userdata;
	uint64_t seq;
	int told;
};
static struct np_state_slot g_state_cb[NP_STATE_CALLBACK_MAX];
static uint64_t g_state_seq;
static void *g_reach_cb, *g_reach_user;
static int g_requests[NP_MAX_REQUESTS];        /* live ids, 0 = free */

/* int sceNpRegisterStateCallbackA(SceNpStateCallbackA, void *userdata) (research/clean-room/np-auth.md
 * 3.1, rank 4): null -> INVALID_ARGUMENT; the same function already registered -> ALREADY_REGISTERED
 * (reported before a full table); eight registered -> CALLBACK_MAX; else the lowest free id 1..8 */
int sceNpRegisterStateCallbackA(np_state_callback_a callback, void *userdata)
{
	ARIEL_CALL("%p, %p", (void *)callback, userdata);
	if (!callback)
		return NP_ERROR_INVALID_ARGUMENT;
	int answer = NP_ERROR_CALLBACK_MAX;
	pthread_mutex_lock(&g_np_lock);
	for (int i = 0; i < NP_STATE_CALLBACK_MAX; i++)
		if (g_state_cb[i].fn == callback) {
			answer = NP_ERROR_CALLBACK_ALREADY_REGISTERED;
			break;
		}
	if (answer == NP_ERROR_CALLBACK_MAX)
		for (int i = 0; i < NP_STATE_CALLBACK_MAX; i++)
			if (!g_state_cb[i].fn) {
				g_state_cb[i] = (struct np_state_slot){ callback, userdata, ++g_state_seq, 0 };
				answer = i + 1;
				break;
			}
	pthread_mutex_unlock(&g_np_lock);
	return answer;
}

/* int sceNpUnregisterStateCallbackA(int id): outside 1..8 -> INVALID_ID (rank 4); an empty id ->
 * NOT_REGISTERED; else the id is free again, 0 */
int sceNpUnregisterStateCallbackA(int id)
{
	ARIEL_CALL("%d", id);
	if (id < 1 || id > NP_STATE_CALLBACK_MAX)
		return NP_ERROR_INVALID_ID;
	pthread_mutex_lock(&g_np_lock);
	struct np_state_slot *slot = &g_state_cb[id - 1];
	int answer = slot->fn ? 0 : NP_ERROR_CALLBACK_NOT_REGISTERED;
	*slot = (struct np_state_slot){ 0 };
	pthread_mutex_unlock(&g_np_lock);
	return answer;
}

/* int sceNpCheckCallback(void): 0. Offline the state is SIGNED_OUT from the start and never changes,
 * so each callback hears it once: those registered before this call began and not yet told are
 * called here, on this thread, in ascending id, with (the initial user, SIGNED_OUT, userdata). The
 * lock is dropped around each call, so a callback may call back into this library; one registered
 * meanwhile waits for the next CheckCallback (rank 6; the order is Ariel's choice). */
int sceNpCheckCallback(void)
{
	ARIEL_CALL_HOT("");
	pthread_mutex_lock(&g_np_lock);
	uint64_t before = g_state_seq;
	for (int i = 0; i < NP_STATE_CALLBACK_MAX; i++) {
		struct np_state_slot *slot = &g_state_cb[i];
		if (!slot->fn || slot->told || slot->seq > before)
			continue;
		slot->told = 1;
		np_state_callback_a fn = slot->fn;
		void *userdata = slot->userdata;
		pthread_mutex_unlock(&g_np_lock);
		fn(ARIEL_INITIAL_USER, NP_STATE_SIGNED_OUT, userdata);
		pthread_mutex_lock(&g_np_lock);
	}
	pthread_mutex_unlock(&g_np_lock);
	return 0;
}

/* the reachability callback: one at a time; offline it is never called (reachability never
 * changes from unavailable) */
int sceNpRegisterNpReachabilityStateCallback(void *callback, void *userdata)
{
	ARIEL_CALL("%p, %p", callback, userdata);
	if (!callback)
		return NP_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_np_lock);
	int r = g_reach_cb ? NP_ERROR_CALLBACK_ALREADY_REGISTERED : 0;
	if (!r) {
		g_reach_cb = callback;
		g_reach_user = userdata;
	}
	pthread_mutex_unlock(&g_np_lock);
	return r;
}

int sceNpUnregisterNpReachabilityStateCallback(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_np_lock);
	int r = g_reach_cb ? 0 : NP_ERROR_CALLBACK_NOT_REGISTERED;
	g_reach_cb = g_reach_user = NULL;
	pthread_mutex_unlock(&g_np_lock);
	return r;
}

/* the lowest id from 0x20000001 not live, or REQUEST_MAX with 32 live */
static int request_add(void)
{
	pthread_mutex_lock(&g_np_lock);
	int free_slot = -1, id = NP_FIRST_REQUEST_ID;
	for (int i = 0; i < NP_MAX_REQUESTS; i++)
		if (!g_requests[i] && free_slot < 0)
			free_slot = i;
	if (free_slot < 0) {
		pthread_mutex_unlock(&g_np_lock);
		return NP_ERROR_REQUEST_MAX;
	}
	for (int taken = 1; taken;) {
		taken = 0;
		for (int i = 0; i < NP_MAX_REQUESTS; i++)
			if (g_requests[i] == id) {
				taken = 1;
				id++;
				break;
			}
	}
	g_requests[free_slot] = id;
	pthread_mutex_unlock(&g_np_lock);
	return id;
}

/* the slot of a live id, -1 if none; called with g_np_lock held */
static int request_find(int id)
{
	for (int i = 0; i < NP_MAX_REQUESTS; i++)
		if (id > 0 && g_requests[i] == id)
			return i;
	return -1;
}

int sceNpCreateRequest(void)
{
	ARIEL_CALL("");
	return request_add();
}

/* int sceNpCreateAsyncRequest(const SceNpCreateAsyncRequestParameter *): a 0x18-byte block whose
 * first 64-bit word is its size (kept code, np-auth.md 1: the 13.42 module's checks as an
 * emulator's note reports them, rank 4; a second emulator the same). The words at 8 and 0x10 (title F: CPU
 * mask 0x1fff, priority 700) set the console's request thread; Ariel sends nothing and runs none. */
int sceNpCreateAsyncRequest(const void *param)
{
	ARIEL_CALL("%p", param);
	if (!param)
		return NP_ERROR_INVALID_ARGUMENT;
	uint64_t size;
	memcpy(&size, param, sizeof size);
	if (size != NP_ASYNC_PARAM_SIZE)
		return NP_ERROR_INVALID_SIZE;
	return request_add();
}

int sceNpDeleteRequest(int id)
{
	ARIEL_CALL("%d", id);
	if (id <= 0)
		return NP_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_np_lock);
	int i = request_find(id);
	if (i >= 0)
		g_requests[i] = 0;
	pthread_mutex_unlock(&g_np_lock);
	return i >= 0 ? 0 : NP_ERROR_REQUEST_NOT_FOUND;
}

/* int sceNpAbortRequest(int): a live request -> 0, it stays live (kept code,
 * np-auth.md 1: rank 6). Offline no work ever runs on a request in Ariel (every
 * check answers SIGNED_OUT at once), so there is nothing to abort. */
int sceNpAbortRequest(int id)
{
	ARIEL_CALL("%d", id);
	if (id <= 0)
		return NP_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_np_lock);
	int i = request_find(id);
	pthread_mutex_unlock(&g_np_lock);
	return i >= 0 ? 0 : NP_ERROR_REQUEST_NOT_FOUND;
}

/* int sceNpPollAsync(int, int *result): the null result first, then the id (rank 4), an unknown id
 * -> REQUEST_NOT_FOUND with nothing written (rank 6). A live request has no
 * source-backed answer: the emulators disagree (one finishes it with SIGNED_OUT and notes that the
 * console answers by the title's SDK version, one refuses a request never given work with
 * INVALID_ID). It stops, named (kept code, np-auth.md 1). */
int sceNpPollAsync(int id, int *result)
{
	ARIEL_CALL("%d, %p", id, (void *)result);
	if (!result || id <= 0)
		return NP_ERROR_INVALID_ARGUMENT;
	pthread_mutex_lock(&g_np_lock);
	int i = request_find(id);
	pthread_mutex_unlock(&g_np_lock);
	if (i < 0)
		return NP_ERROR_REQUEST_NOT_FOUND;
	ariel_stop("sceNpPollAsync: a live request (no source gives the PS5's answer; "
		   "research/clean-room/np-auth.md 1)\n");
	return NP_ERROR_REQUEST_NOT_FOUND;
}

/* The title names itself to the PSN libraries: its NP title id (12 characters + NUL, 16 bytes) and
 * the 128-byte secret of sce_sys/nptitle.dat. Nothing is sent by this call; with no account no
 * later call uses them, so they are not kept. Two emulators answer 0 (kept code,
 * np-auth.md 1), neither with a null pointer. No source gives the code for a null pointer: the run stops. */
int sceNpSetNpTitleId(const void *title_id, const void *title_secret)
{
	ARIEL_CALL("%p, %p", title_id, title_secret);
	if (!title_id || !title_secret)
		ariel_stop("sceNpSetNpTitleId: a null title id or secret (no source for the console's answer)\n");
	return 0;
}

/* int sceNpCheckNpReachability(int request, SceUserServiceUserId user) (title E): no account is
 * signed in, so SIGNED_OUT, the request and the user not read (kept code,
 * np-auth.md 1: rank 6; two other emulators look the request up first). Title E reads 0 as reachable
 * and anything else as not (eboot.bin+0x49946a5). */
int sceNpCheckNpReachability(int request, int32_t user)
{
	ARIEL_CALL("%d, %#x", request, user);
	return NP_ERROR_SIGNED_OUT;
}

/* int sceNpGetOnlineId(SceUserServiceUserId, SceNpOnlineId *): no account, so no online id.
 * The invalid user (-1) or a null pointer -> INVALID_ARGUMENT; any other user SIGNED_OUT, the
 * user not looked up, nothing written (kept code, np-auth.md 1: rank 6; a
 * second emulator answers the same signed out). Title F's start-up
 * (eboot.bin+0x65cf4a0) keeps an empty online id on any non-zero answer and goes on. */
int sceNpGetOnlineId(int32_t user, void *online_id)
{
	ARIEL_CALL("%#x, %p", user, online_id);
	if (user == -1 || !online_id)
		return NP_ERROR_INVALID_ARGUMENT;
	return NP_ERROR_SIGNED_OUT;
}

/* PlayStation Plus needs the account: signed out */
int sceNpCheckPremium(int request, const void *param, void *result)
{
	ARIEL_CALL("%d, %p, %p", request, param, result);
	return NP_ERROR_SIGNED_OUT;
}

int sceNpNotifyPremiumFeature(const void *param)
{
	ARIEL_CALL_HOT("%p", param);
	return 0;
}

/* the premium event callback is accepted and never called (kept code, np-auth.md 1; rank 6) */
int sceNpRegisterPremiumEventCallback(void *callback, void *userdata)
{
	ARIEL_CALL("%p, %p", callback, userdata);
	return callback ? 0 : NP_ERROR_INVALID_ARGUMENT;
}

int sceNpUnregisterPremiumEventCallback(void)
{
	ARIEL_CALL("");
	return 0;
}

/* int sceNpHasSignedUp(SceUserServiceUserId, bool *): the user never signed up for PSN */
int sceNpHasSignedUp(int32_t user, _Bool *signed_up)
{
	ARIEL_CALL("%#x, %p", user, (void *)signed_up);
	if (!signed_up)
		return NP_ERROR_INVALID_ARGUMENT;
	*signed_up = 0;
	return 0;
}
