// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/np_session_signaling.c against
 * research/clean-room/lot4.md 2. Run by `make -C system check`, which also builds the library with
 * SIGNALING_MUTATION 1 to 8 (its header) and requires this test to fail against each. Exit 0 =
 * every expectation held.
 */
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

struct ss_init_param { int32_t user_id; uint64_t pool_size, affinity; int32_t priority; uint64_t stack_size; };
int sceNpSessionSignalingInitialize(const struct ss_init_param *p);
int sceNpSessionSignalingTerminate(void);
int sceNpSessionSignalingCreateContext2(const int32_t *param, uint32_t *id);
int sceNpSessionSignalingDestroyContext(uint32_t id);
int sceNpSessionSignalingActivateSession(uint32_t id, const char *session, uint32_t type, const uint32_t *p, uint32_t *group);
int sceNpSessionSignalingActivateUser(uint32_t id, const void *peer, uint32_t *connection);
int sceNpSessionSignalingDeactivate(uint32_t id, uint32_t group);
int sceNpSessionSignalingRequestPrepare(uint32_t id, uint32_t *request);
int sceNpSessionSignalingGetConnectionInfo(uint32_t id, uint32_t connection, uint32_t code, void *info);
int sceNpSessionSignalingGetConnectionStatus(uint32_t id, uint32_t connection, int32_t *status, uint32_t *address, uint16_t *port);
int sceNpSessionSignalingGetLocalNetInfo(uint32_t id, void *info);

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

#define E_NOT_INIT   ((int)0x80553301)
#define E_INIT       ((int)0x80553302)
#define E_ARGUMENT   ((int)0x80553303)
#define E_LIMIT      ((int)0x80553307)
#define E_CONTEXT    ((int)0x80553308)
#define E_GROUP      ((int)0x8055330A)
#define E_CONNECTION ((int)0x8055330C)
#define E_OFFLINE    ((int)0x80552D06)

/* an id this test never comes near: the library counts up from its first one */
#define NEVER_GIVEN 0x7fff0000u

/* a ContextParam2: the user id first, 56 bytes */
static int make_context(int32_t user, uint32_t *id)
{
	int32_t param[14] = { user };
	return sceNpSessionSignalingCreateContext2(param, id);
}

/* every call that takes a context: made with each pointer in turn null (null_arg 1, 2, ...), or none
 * (0). `offline` is its answer when nothing is wrong. */
enum { C_SESSION, C_USER, C_PREPARE, C_DEACTIVATE, C_INFO, C_STATUS, C_LOCAL, CALLS };
static const struct { const char *name; int pointers, offline; } k_call[CALLS] = {
	[C_SESSION] = { "ActivateSession", 3, E_OFFLINE },
	[C_USER] = { "ActivateUser", 2, E_OFFLINE },
	[C_PREPARE] = { "RequestPrepare", 1, E_OFFLINE },
	[C_DEACTIVATE] = { "Deactivate", 0, E_GROUP },
	[C_INFO] = { "GetConnectionInfo", 1, E_CONNECTION },
	[C_STATUS] = { "GetConnectionStatus", 1, E_CONNECTION },
	[C_LOCAL] = { "GetLocalNetInfo", 1, E_OFFLINE },
};

#define KEPT 0xC3C3C3C3u        /* what the outputs hold before a call: no call writes one */
static int call_on(int which, uint32_t id, int null_arg)
{
	uint32_t out[8], mode1[2] = { 1, 0 };
	for (int i = 0; i < 8; i++)
		out[i] = KEPT;
	void *p[4] = { NULL, out, out, out };
	if (null_arg)
		p[null_arg] = NULL;
	int ret = 0;
	switch (which) {
	case C_SESSION:
		ret = sceNpSessionSignalingActivateSession(id, p[1] ? "party" : NULL, 0, p[2] ? mode1 : NULL, p[3]);
		break;
	case C_USER: ret = sceNpSessionSignalingActivateUser(id, p[1], p[2]); break;
	case C_PREPARE: ret = sceNpSessionSignalingRequestPrepare(id, p[1]); break;
	case C_DEACTIVATE: ret = sceNpSessionSignalingDeactivate(id, 5); break;
	case C_INFO: ret = sceNpSessionSignalingGetConnectionInfo(id, 5, 1, p[1]); break;
	case C_STATUS: ret = sceNpSessionSignalingGetConnectionStatus(id, 5, p[1], NULL, NULL); break;
	case C_LOCAL: ret = sceNpSessionSignalingGetLocalNetInfo(id, p[1]); break;
	}
	int same = 1;
	for (int i = 0; i < 8; i++)
		same &= out[i] == KEPT;
	expect("no output written", same, 1);
	return ret;
}

/* every call and DestroyContext on an id that is not live */
static void expect_dead(const char *what, uint32_t id)
{
	char t[128];
	for (int c = 0; c < CALLS; c++) {
		snprintf(t, sizeof t, "%s on %s", k_call[c].name, what);
		expect(t, call_on(c, id, 0), c == C_LOCAL ? E_OFFLINE : E_CONTEXT);
		for (int n = 1; n <= k_call[c].pointers; n++) {
			snprintf(t, sizeof t, "%s on %s, pointer %d null: the pointer first", k_call[c].name, what, n);
			expect(t, call_on(c, id, n), E_ARGUMENT);
		}
	}
	snprintf(t, sizeof t, "DestroyContext on %s", what);
	expect(t, sceNpSessionSignalingDestroyContext(id), E_CONTEXT);
}

int main(void)
{
	struct ss_init_param ip = { 0 };
	int32_t cp[14] = { 0x1001 };
	uint32_t id = 0, second = 0, out = KEPT;
	char t[128];

	/* before Initialize, wrong arguments included */
	expect("CreateContext2 before Initialize", make_context(0x1001, &id), E_NOT_INIT);
	expect("CreateContext2 before Initialize, nulls", sceNpSessionSignalingCreateContext2(NULL, NULL), E_NOT_INIT);
	expect("DestroyContext before Initialize", sceNpSessionSignalingDestroyContext(1), E_NOT_INIT);
	for (int c = 0; c < CALLS; c++)
		for (int n = 0; n <= k_call[c].pointers; n++) {
			snprintf(t, sizeof t, "%s before Initialize (pointer %d null)", k_call[c].name, n);
			expect(t, call_on(c, 1, n), E_NOT_INIT);
		}
	expect("Terminate before Initialize", sceNpSessionSignalingTerminate(), E_NOT_INIT);
	expect("Initialize null", sceNpSessionSignalingInitialize(NULL), E_ARGUMENT);
	expect("Initialize pool 0", sceNpSessionSignalingInitialize(&ip), E_ARGUMENT);
	ip.pool_size = 0x80000;                 /* title A's */
	expect("Initialize", sceNpSessionSignalingInitialize(&ip), 0);
	expect("Initialize again", sceNpSessionSignalingInitialize(&ip), E_INIT);
	expect("Initialize again, null: the state first", sceNpSessionSignalingInitialize(NULL), E_INIT);

	/* one context */
	expect("CreateContext2 null id", sceNpSessionSignalingCreateContext2(cp, NULL), E_ARGUMENT);
	expect("CreateContext2 null parameter", sceNpSessionSignalingCreateContext2(NULL, &out), E_ARGUMENT);
	expect("... its id untouched", out, KEPT);
	expect("CreateContext2", make_context(0x1001, &id), 0);
	expect("... an id that is not 0", id != 0, 1);
	const uint32_t first = id;              /* the run's first id: what a count begun again would give */
	expect("a second context for the same user", make_context(0x1001, &out), E_LIMIT);
	expect("... the id untouched", out, KEPT);
	for (int c = 0; c < CALLS; c++)
		for (int n = 0; n <= k_call[c].pointers; n++) {
			snprintf(t, sizeof t, "%s on a live context (pointer %d null)", k_call[c].name, n);
			expect(t, call_on(c, id, n), n ? E_ARGUMENT : k_call[c].offline);
		}
	expect_dead("id 0", 0);
	expect_dead("an id never given", NEVER_GIVEN);

	/* the session parameter: mode, option */
	static const struct { uint32_t mode, option; int want; } k_mode[] = {
		{ 1, 0, E_OFFLINE }, { 1, 1, E_ARGUMENT }, { 1, 0x80000000u, E_ARGUMENT }, { 2, 0, E_ARGUMENT },
		{ 2, 1, E_OFFLINE }, { 0, 0, E_OFFLINE }, { 0, 1, E_OFFLINE }, { 3, 0, E_OFFLINE }, { 3, 1, E_OFFLINE },
	};
	for (size_t i = 0; i < sizeof k_mode / sizeof *k_mode; i++) {
		uint32_t sp[2] = { k_mode[i].mode, k_mode[i].option };
		snprintf(t, sizeof t, "ActivateSession mode %u, option %#x", sp[0], sp[1]);
		expect(t, sceNpSessionSignalingActivateSession(id, "party", 0, sp, &out), k_mode[i].want);
		snprintf(t, sizeof t, "ActivateSession mode %u, option %#x, a dead id: the context first", sp[0], sp[1]);
		expect(t, sceNpSessionSignalingActivateSession(NEVER_GIVEN, "party", 0, sp, &out), E_CONTEXT);
	}
	expect("... no group written", out, KEPT);

	/* its end, and the same user's next one */
	expect("DestroyContext", sceNpSessionSignalingDestroyContext(id), 0);
	expect_dead("a destroyed context", id);
	expect("the user's next context", make_context(0x1001, &second), 0);
	expect("... another id, not 0", second != 0 && second != id, 1);
	expect_dead("the first context, the second live", id);

	/* ten users at most; any user id is taken; a place freed is a place to use */
	uint32_t ids[10] = { second };
	for (int i = 1; i < 10; i++) {
		snprintf(t, sizeof t, "context %d, another user", i + 1);
		expect(t, make_context(i == 1 ? -1 : i == 2 ? 0 : 0x1001 + i, &ids[i]), 0);
		for (int k = 0; k < i; k++)
			expect("... an id of its own", ids[k] != ids[i], 1);
	}
	expect("an eleventh user", make_context(0x2001, &out), E_LIMIT);
	expect("... the id untouched", out, KEPT);
	expect("DestroyContext, one of ten", sceNpSessionSignalingDestroyContext(ids[4]), 0);
	expect("the eleventh user again", make_context(0x2001, &out), 0);
	expect("... not the id just freed", out != ids[4], 1);
	expect("the others still live", call_on(C_DEACTIVATE, ids[9], 0), E_GROUP);

	/* Terminate ends them all; the ids go on */
	expect("Terminate", sceNpSessionSignalingTerminate(), 0);
	expect("a call after Terminate", call_on(C_PREPARE, out, 0), E_NOT_INIT);
	expect("Terminate again", sceNpSessionSignalingTerminate(), E_NOT_INIT);
	expect("Initialize after Terminate", sceNpSessionSignalingInitialize(&ip), 0);
	expect_dead("a context from before Terminate", out);
	expect("a user's context after Terminate", make_context(0x1001, &id), 0);
	int again = id == out || id == first;
	for (int i = 0; i < 10; i++)
		again |= id == ids[i];
	expect("... an id not given before Terminate", again, 0);

	printf("[signaling] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
