// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/np_auth.c (libSceNpAuth and libSceNpAuthAuthorizedApp,
 * offline) against research/clean-room/np-auth.md 3.3, written from that specification alone. Every
 * answer of each function, the precedence between answers that differ, what is never written, and
 * many threads creating requests at once. Run by `make -C system check`, which also runs it against
 * the NP_AUTH_MUTATION builds (libs/np_auth.c, its header) and requires each to fail. Exit 0 = every
 * expectation held.
 */
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceNpAuthCreateRequest(void);
int sceNpAuthCreateAsyncRequest(const void *param);
int sceNpAuthDeleteRequest(int id);
int sceNpAuthGetAuthorizationCodeV3(int id, const void *param, void *auth_code, int *issuer_id);
int sceNpAuthGetIdTokenV3(int id, const void *param, void *id_token);
int sceNpAuthPollAsync(int id, int *result);
int sceNpAuthWaitAsync(int id, int *result);
int sceNpAuthGetAuthorizedAppCode(int32_t id, const void *parameter, char *code, int32_t *issuer_id,
				  bool *authorization_required);

#define E_ARG       ((int)0x80550301u)
#define E_SIZE      ((int)0x80550302u)
#define E_NOT_FOUND ((int)0x80550306u)
#define E_ID        ((int)0x80550307u)
#define SIGNED_OUT  ((int)0x80550006u)
#define RUNNING     1
#define FINISHED    0
#define FILL        0xc3

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

static bool all_fill(const void *p, size_t n)
{
	const uint8_t *b = p;
	for (size_t i = 0; i < n; i++)
		if (b[i] != FILL)
			return false;
	return true;
}

/* the title's parameter blocks are opaque here: only their being null or not matters */
static const uint64_t g_any_param[8] = { 0x28 };

struct app_param {
	uint64_t size;
	int32_t user_id;
	uint32_t pad12;
	const void *client_id;
	const char *scope;
	uint32_t option;
	uint32_t pad36;
};
_Static_assert(sizeof(struct app_param) == 40, "SceNpAuthAuthorizedAppCodeParameter");

static void check_getters(void)
{
	uint8_t code[64], token[64];
	int issuer;
	memset(code, FILL, sizeof code);
	memset(token, FILL, sizeof token);
	memset(&issuer, FILL, sizeof issuer);

	/* a synchronous request: SIGNED_OUT at once, then started (a second start refused) */
	int sync = sceNpAuthCreateRequest();
	expect("GetAuthorizationCodeV3: null param", sceNpAuthGetAuthorizationCodeV3(sync, NULL, code, &issuer), E_ARG);
	expect("GetAuthorizationCodeV3: null code", sceNpAuthGetAuthorizationCodeV3(sync, g_any_param, NULL, &issuer), E_ARG);
	expect("GetAuthorizationCodeV3: null param before an unknown id",
	       sceNpAuthGetAuthorizationCodeV3(sync + 1000, NULL, code, &issuer), E_ARG);
	expect("GetAuthorizationCodeV3: an unknown id", sceNpAuthGetAuthorizationCodeV3(sync + 1000, g_any_param, code, &issuer),
	       E_NOT_FOUND);
	expect("GetAuthorizationCodeV3: synchronous, signed out",
	       sceNpAuthGetAuthorizationCodeV3(sync, g_any_param, code, &issuer), SIGNED_OUT);
	expect("... started: a second GetAuthorizationCodeV3", sceNpAuthGetAuthorizationCodeV3(sync, g_any_param, code, &issuer),
	       E_ARG);
	expect("... started: GetIdTokenV3", sceNpAuthGetIdTokenV3(sync, g_any_param, token), E_ARG);
	expect("... an unknown id still before 'started'", sceNpAuthGetIdTokenV3(sync + 1000, g_any_param, token), E_NOT_FOUND);
	expect("code never written", all_fill(code, sizeof code), 1);
	expect("issuer id never written", all_fill(&issuer, sizeof issuer), 1);
	int r = 0x77;
	expect("PollAsync of a synchronous request", sceNpAuthPollAsync(sync, &r), E_ID);
	expect("WaitAsync of a synchronous request", sceNpAuthWaitAsync(sync, &r), E_ID);
	expect("... result not written", r, 0x77);
	expect("DeleteRequest", sceNpAuthDeleteRequest(sync), 0);
	expect("after Delete: not found", sceNpAuthGetAuthorizationCodeV3(sync, g_any_param, code, &issuer), E_NOT_FOUND);
	expect("Delete of a dead id: 0", sceNpAuthDeleteRequest(sync), 0);
	expect("Delete of an id never handed out: 0", sceNpAuthDeleteRequest(-5), 0);

	/* GetIdTokenV3 on a fresh synchronous request, issuer id not involved */
	int sync2 = sceNpAuthCreateRequest();
	expect("GetIdTokenV3: null param", sceNpAuthGetIdTokenV3(sync2, NULL, token), E_ARG);
	expect("GetIdTokenV3: null token", sceNpAuthGetIdTokenV3(sync2, g_any_param, NULL), E_ARG);
	expect("GetIdTokenV3: synchronous, signed out", sceNpAuthGetIdTokenV3(sync2, g_any_param, token), SIGNED_OUT);
	expect("token never written", all_fill(token, sizeof token), 1);
	expect("GetAuthorizationCodeV3: a null issuer id is allowed (on a fresh request)",
	       sceNpAuthGetAuthorizationCodeV3(sceNpAuthCreateRequest(), g_any_param, code, NULL), SIGNED_OUT);
	sceNpAuthDeleteRequest(sync2);

	/* an asynchronous request: 0 at the start, RUNNING once, then FINISHED with SIGNED_OUT */
	int async = sceNpAuthCreateAsyncRequest(g_any_param);
	r = 0x77;
	expect("PollAsync: null result", sceNpAuthPollAsync(async, NULL), E_ARG);
	expect("PollAsync: null result before an unknown id", sceNpAuthPollAsync(async + 1000, NULL), E_ARG);
	expect("PollAsync: an unknown id", sceNpAuthPollAsync(async + 1000, &r), E_NOT_FOUND);
	expect("PollAsync: not started", sceNpAuthPollAsync(async, &r), E_ID);
	expect("WaitAsync: null result", sceNpAuthWaitAsync(async, NULL), E_ARG);
	expect("WaitAsync: an unknown id", sceNpAuthWaitAsync(async + 1000, &r), E_NOT_FOUND);
	expect("WaitAsync: not started", sceNpAuthWaitAsync(async, &r), E_ID);
	expect("... result not written", r, 0x77);
	expect("GetAuthorizationCodeV3: asynchronous, 0", sceNpAuthGetAuthorizationCodeV3(async, g_any_param, code, &issuer), 0);
	expect("... code never written", all_fill(code, sizeof code), 1);
	expect("... issuer id never written", all_fill(&issuer, sizeof issuer), 1);
	expect("... started: a second start", sceNpAuthGetIdTokenV3(async, g_any_param, token), E_ARG);
	expect("WaitAsync (does not count as the first poll)", sceNpAuthWaitAsync(async, &r), FINISHED);
	expect("... result SIGNED_OUT", r, SIGNED_OUT);
	r = 0x77;
	expect("the first PollAsync: RUNNING", sceNpAuthPollAsync(async, &r), RUNNING);
	expect("... nothing written", r, 0x77);
	expect("the second PollAsync: FINISHED", sceNpAuthPollAsync(async, &r), FINISHED);
	expect("... result SIGNED_OUT", r, SIGNED_OUT);
	r = 0x77;
	expect("a third PollAsync: FINISHED again", sceNpAuthPollAsync(async, &r), FINISHED);
	expect("... result SIGNED_OUT", r, SIGNED_OUT);
	sceNpAuthDeleteRequest(async);
	expect("PollAsync after Delete", sceNpAuthPollAsync(async, &r), E_NOT_FOUND);

	int async2 = sceNpAuthCreateAsyncRequest(NULL);
	expect("CreateAsyncRequest(NULL): the parameter is not read", async2 > 0, 1);
	expect("GetIdTokenV3: asynchronous, 0", sceNpAuthGetIdTokenV3(async2, g_any_param, token), 0);
	expect("... token never written", all_fill(token, sizeof token), 1);
	r = 0x77;
	expect("PollAsync after GetIdTokenV3: RUNNING", sceNpAuthPollAsync(async2, &r), RUNNING);
	expect("... then FINISHED", sceNpAuthPollAsync(async2, &r), FINISHED);
	expect("... SIGNED_OUT", r, SIGNED_OUT);
	sceNpAuthDeleteRequest(async2);
}

/* Delete takes away the request it is given and no other, wherever it stands among the live ones */
static void check_delete(void)
{
	uint8_t code[8];
	int r = 0x77;
	int started = sceNpAuthCreateAsyncRequest(g_any_param), sync = sceNpAuthCreateRequest();
	int fresh = sceNpAuthCreateAsyncRequest(g_any_param);
	expect("three live requests: the first is started", sceNpAuthGetAuthorizationCodeV3(started, g_any_param, code, NULL), 0);
	expect("Delete of the oldest", sceNpAuthDeleteRequest(started), 0);
	expect("... it is gone", sceNpAuthWaitAsync(started, &r), E_NOT_FOUND);
	expect("... the newest is live and as it was: not started", sceNpAuthWaitAsync(fresh, &r), E_ID);
	expect("Delete of the newest", sceNpAuthDeleteRequest(fresh), 0);
	expect("... it is gone", sceNpAuthWaitAsync(fresh, &r), E_NOT_FOUND);
	expect("... the synchronous one between them is live", sceNpAuthGetAuthorizationCodeV3(sync, g_any_param, code, NULL),
	       SIGNED_OUT);
	sceNpAuthDeleteRequest(sync);
}

static void check_authorized_app(void)
{
	static const uint8_t client[136];
	struct app_param p = { .size = 40, .user_id = 0x10000000, .client_id = client, .scope = "psn:s2s", .option = 0 };
	char code[32];
	int32_t issuer;
	bool required;
	memset(code, FILL, sizeof code);
	memset(&issuer, FILL, sizeof issuer);
	memset(&required, FILL, sizeof required);
	int id = sceNpAuthCreateRequest();

	expect("AppCode: null parameter", sceNpAuthGetAuthorizedAppCode(id, NULL, code, &issuer, &required), E_ARG);
	expect("AppCode: null code", sceNpAuthGetAuthorizedAppCode(id, &p, NULL, &issuer, &required), E_ARG);
	expect("AppCode: null authorizationRequired", sceNpAuthGetAuthorizedAppCode(id, &p, code, &issuer, NULL), E_ARG);
	struct app_param q = p;
	q.size = 39;
	expect("AppCode: size 39", sceNpAuthGetAuthorizedAppCode(id, &q, code, &issuer, &required), E_SIZE);
	q.size = 41;
	expect("AppCode: size 41", sceNpAuthGetAuthorizedAppCode(id, &q, code, &issuer, &required), E_SIZE);
	q.user_id = -1;
	expect("AppCode: the size before the user", sceNpAuthGetAuthorizedAppCode(id, &q, code, &issuer, &required), E_SIZE);
	q = p;
	q.user_id = -1;
	expect("AppCode: user -1", sceNpAuthGetAuthorizedAppCode(id, &q, code, &issuer, &required), E_ARG);
	q = p;
	q.client_id = NULL;
	expect("AppCode: null clientId", sceNpAuthGetAuthorizedAppCode(id, &q, code, &issuer, &required), E_ARG);
	q = p;
	q.scope = NULL;
	expect("AppCode: null scope", sceNpAuthGetAuthorizedAppCode(id, &q, code, &issuer, &required), E_ARG);
	q = p;
	q.option = 2;
	expect("AppCode: option 2", sceNpAuthGetAuthorizedAppCode(id, &q, code, &issuer, &required), E_ARG);
	q.option = 1;
	expect("AppCode: option 1, signed out", sceNpAuthGetAuthorizedAppCode(id, &q, code, &issuer, &required), SIGNED_OUT);
	q = p;
	q.user_id = 0x12345;
	expect("AppCode: any user but -1 (not looked up), signed out",
	       sceNpAuthGetAuthorizedAppCode(id, &q, code, &issuer, &required), SIGNED_OUT);
	q.option = 2;
	expect("AppCode: a bad option before an unknown id",
	       sceNpAuthGetAuthorizedAppCode(id + 1000, &q, code, &issuer, &required), E_ARG);
	expect("AppCode: an unknown id", sceNpAuthGetAuthorizedAppCode(id + 1000, &p, code, &issuer, &required), E_NOT_FOUND);
	expect("AppCode: signed out", sceNpAuthGetAuthorizedAppCode(id, &p, code, &issuer, &required), SIGNED_OUT);
	expect("AppCode: a null issuer id is allowed", sceNpAuthGetAuthorizedAppCode(id, &p, code, NULL, &required), SIGNED_OUT);
	expect("... code never written", all_fill(code, sizeof code), 1);
	expect("... issuer id never written", all_fill(&issuer, sizeof issuer), 1);
	expect("... authorizationRequired never written", all_fill(&required, sizeof required), 1);
	uint8_t c[16];
	expect("the request is not started: a V3 getter answers as for a fresh one",
	       sceNpAuthGetAuthorizationCodeV3(id, g_any_param, c, NULL), SIGNED_OUT);
	sceNpAuthDeleteRequest(id);
	int a = sceNpAuthCreateAsyncRequest(g_any_param);
	sceNpAuthGetAuthorizedAppCode(a, &p, code, &issuer, &required);
	int r = 0x77;
	expect("AppCode leaves an async request not started (PollAsync)", sceNpAuthPollAsync(a, &r), E_ID);
	sceNpAuthDeleteRequest(a);
}

/* many threads creating (and deleting) requests at once: every id unique */
#define THREADS 8
#define PER_THREAD 400
static int g_ids[THREADS][PER_THREAD];
static pthread_barrier_t g_start;
static void *creator(void *arg)
{
	int t = (int)(intptr_t)arg;
	pthread_barrier_wait(&g_start);
	for (int i = 0; i < PER_THREAD; i++) {
		g_ids[t][i] = i & 1 ? sceNpAuthCreateAsyncRequest(g_any_param) : sceNpAuthCreateRequest();
		if (i % 3 == 2)
			sceNpAuthDeleteRequest(g_ids[t][i - 1]);
	}
	return NULL;
}

static int cmp_int(const void *a, const void *b)
{
	int x = *(const int *)a, y = *(const int *)b;
	return (x > y) - (x < y);
}

static void check_ids(void)
{
	int first = sceNpAuthCreateRequest(), second = sceNpAuthCreateRequest();
	expect("ids are positive", first > 0, 1);
	expect("the next id is the one after the last", second, first + 1);
	sceNpAuthDeleteRequest(second);
	expect("a deleted id is not handed out again", sceNpAuthCreateRequest(), second + 1);

	pthread_t th[THREADS];
	pthread_barrier_init(&g_start, NULL, THREADS);
	for (int t = 0; t < THREADS; t++)
		pthread_create(&th[t], NULL, creator, (void *)(intptr_t)t);
	for (int t = 0; t < THREADS; t++)
		pthread_join(th[t], NULL);
	int *all = &g_ids[0][0], n = THREADS * PER_THREAD, dup = 0, nonpos = 0;
	qsort(all, n, sizeof *all, cmp_int);
	for (int i = 0; i < n; i++) {
		nonpos += all[i] <= 0;
		dup += i && all[i] == all[i - 1];
	}
	expect("many threads: every id positive", nonpos, 0);
	expect("many threads: every id unique", dup, 0);
}

int main(void)
{
	check_getters();
	check_delete();
	check_authorized_app();
	check_ids();
	printf("[np_auth] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
