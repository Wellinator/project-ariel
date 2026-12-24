// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/user_service.c against research/libSceUserService-spec.md
 * (and of libs/np_manager.c, offline, against research/libSceNpManager-spec.md):
 * the one user, the error codes and their order, the login event, the defaults. Run by
 * `make -C system check`. Exit 0 = every expectation held and the control failed as it must.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceUserServiceInitialize(const int32_t *);
int sceUserServiceTerminate(void);
int sceUserServiceGetInitialUser(int32_t *);
int sceUserServiceGetForegroundUser(int32_t *);
int sceUserServiceGetLoginUserIdList(int32_t *);
int sceUserServiceGetEvent(void *);
int sceUserServiceGetUserName(int32_t, char *, size_t);
int sceUserServiceGetAgeLevel(int32_t, uint32_t *);
int sceUserServiceGetGamePresets(int32_t, void *);
int sceUserServiceGetAccessibilityChatTranscription(int32_t, int32_t *);
int sceUserServiceGetAccessibilityPressAndHoldDelay(int32_t, int32_t *);
int sceUserServiceGetAccessibilityTriggerEffect(int32_t, int32_t *);
int sceUserServiceGetAccessibilityVibration(int32_t, int32_t *);
int sceUserServiceGetAccessibilityZoomEnabled(int32_t, int32_t *);
int sceUserServiceGetAccessibilityZoomFollowFocus(int32_t, int32_t *);
int sceNpGetState(int32_t, uint32_t *);
int sceNpGetNpReachabilityState(int32_t, uint32_t *);
int sceNpGetAccountIdA(int32_t, uint64_t *);
int sceNpGetAccountCountryA(int32_t, void *);
int sceNpRegisterStateCallbackA(void (*)(int32_t, uint32_t, void *), void *);
int sceNpUnregisterStateCallbackA(int);
int sceNpCheckCallback(void);
int sceNpRegisterNpReachabilityStateCallback(void *, void *);
int sceNpUnregisterNpReachabilityStateCallback(void);
int sceNpCreateRequest(void);
int sceNpDeleteRequest(int);
int sceNpCheckPremium(int, const void *, void *);
int sceNpSetNpTitleId(const void *, const void *);
int sceNpNotifyPremiumFeature(const void *);
int sceNpRegisterPremiumEventCallback(void *, void *);
int sceNpHasSignedUp(int32_t, _Bool *);
int sceNpCheckNpReachability(int, int32_t);
int sceNpAbortRequest(int);
int sceNpGetOnlineId(int32_t, void *);
int sceNpCreateAsyncRequest(const void *);
int sceNpPollAsync(int, int *);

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

#define NPOOL 32

/* title F's async block (eboot.bin constant read statically): size 0x18, CPU mask 0x1fff, priority 700 */
static const uint64_t g_async_param[3] = { 0x18, 0x1fff, 700 };

static void poll_live(void)
{
	int r = 0, id = sceNpCreateAsyncRequest(g_async_param);
	sceNpPollAsync(id, &r);
}

/* title F's start-up (eboot.bin+0x65cf4a0): on 0 it copies the NUL-terminated string at offset 0,
 * on anything else it keeps an empty online id; the length it keeps */
static size_t title_f_online_id(int (*get)(int32_t, void *))
{
	char buf[0x18];
	memset(buf, 0xa5, sizeof buf);
	buf[sizeof buf - 1] = 0;
	return get(0x10000000, buf) ? 0 : strlen(buf);
}
static int online_id_signed_in(int32_t user, void *out) { (void)user; memcpy(out, "Player", 7); return 0; }
static int online_id_no_write(int32_t user, void *out) { (void)user; (void)out; return 0; }

/* CheckNpReachability (title E): the faults of one implementation against
 * research/libSceNpManager-spec.md: signed out (GetState 1, reachability 0), every request and user
 * answers SIGNED_OUT, nothing looked up (AnyPS5 Export.cpp:907-911); 0 for a correct one */
static int reach_faults(int (*fn)(int, int32_t))
{
	uint32_t state = 7, reach = 7;
	sceNpGetState(0x10000000, &state);
	sceNpGetNpReachabilityState(0x10000000, &reach);
	int want = state == 1 && reach == 0 ? (int)0x80550006u : 0;
	int req = sceNpCreateRequest(), faults = 0;
	faults += fn(req, 0x10000000) != want;
	faults += fn(req, 0x10000001) != want;
	faults += fn(req + 1000, 0x10000000) != want;     /* a request never created: not looked up */
	faults += fn(0, 0x10000000) != want;
	sceNpDeleteRequest(req);
	faults += fn(req, 0x10000000) != want;            /* a deleted one */
	return faults;
}
/* two defective stand-ins the control runs: PSN reachable (0, what title E reads as reachable),
 * and the request looked up first (KytyPS5's and shadPS4's way, not followed) */
static int reach_reachable(int request, int32_t user)
{
	(void)request;
	(void)user;
	return 0;
}
/* looks the request up in the library's own pool (AbortRequest answers 0 only for a live one),
 * then answers signed out: right for a created request, wrong for the others */
static int reach_lookup(int request, int32_t user)
{
	(void)user;
	int live = sceNpAbortRequest(request);
	return live ? live : (int)0x80550006u;
}
static int g_np_calls;
static int32_t g_np_user;
static uint32_t g_np_state;
static void *g_np_data;
static void np_cb(int32_t user, uint32_t state, void *data)
{
	g_np_calls++;
	g_np_user = user;
	g_np_state = state;
	g_np_data = data;
}
/* nine distinct state callbacks, each counting its own calls (research/clean-room/np-auth.md 6) */
static int g_np_each[9];
#define NP_CB(k) static void np_cb##k(int32_t u, uint32_t s, void *d) { (void)u; (void)s; (void)d; g_np_each[k]++; }
NP_CB(0) NP_CB(1) NP_CB(2) NP_CB(3) NP_CB(4) NP_CB(5) NP_CB(6) NP_CB(7) NP_CB(8)
static void (*const g_np_cbs[9])(int32_t, uint32_t, void *) = {
	np_cb0, np_cb1, np_cb2, np_cb3, np_cb4, np_cb5, np_cb6, np_cb7, np_cb8 };
/* a callback that registers np_cb8 from inside CheckCallback (a held lock would deadlock here) */
static int g_np_inner_id;
static void np_cb_registers(int32_t u, uint32_t s, void *d)
{
	(void)u; (void)s; (void)d;
	g_np_inner_id = sceNpRegisterStateCallbackA(np_cb8, NULL);
}
int sceCommonDialogInitialize(void);

#define E_NOT_INIT      ((int)0x80960002u)
#define E_ALREADY       ((int)0x80960003u)
#define E_ARG           ((int)0x80960005u)
#define E_NO_EVENT      ((int)0x80960007u)
#define E_NOT_LOGGED    ((int)0x80960009u)
#define E_SHORT         ((int)0x8096000au)
#define E_UNKNOWN       ((int)0x80960105u)
#define USER            0x10000000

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

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	uint32_t age = 0;

	/* control: a second user must not be logged in */
	int before = g_bad;
	expect("control (must fail): user + 1 logged in", sceUserServiceGetAgeLevel(USER + 1, &age), 0);
	int control_ok = g_bad == before + 1;
	g_bad = before;

	int32_t u = 0, list[4];
	uint8_t ev[8];
	expect("initial user before init", sceUserServiceGetInitialUser(&u), 0);
	expect("initial user id", u, USER);
	expect("initial user null", sceUserServiceGetInitialUser(NULL), E_ARG);
	u = 0;
	expect("foreground user before init", sceUserServiceGetForegroundUser(&u), 0);
	expect("foreground user = the initial user", u, USER);
	expect("foreground user null", sceUserServiceGetForegroundUser(NULL), E_ARG);
	/* control: Kyty's initial user (1) must be seen as not the answer */
	expect("control: the foreground user is not 1", u != 1, 1);
	expect("login list before init", sceUserServiceGetLoginUserIdList(list), E_NOT_INIT);
	expect("event before init", sceUserServiceGetEvent(ev), E_NOT_INIT);
	expect("terminate before init", sceUserServiceTerminate(), E_NOT_INIT);
	int32_t prio = 0xff;
	expect("init priority 0xff", sceUserServiceInitialize(&prio), E_ARG);
	prio = 0x300;
	expect("init priority 0x300", sceUserServiceInitialize(&prio), E_ARG);
	prio = 700;
	expect("init priority 700", sceUserServiceInitialize(&prio), 0);
	expect("init again", sceUserServiceInitialize(NULL), E_ALREADY);

	expect("login list null", sceUserServiceGetLoginUserIdList(NULL), E_ARG);
	expect("login list", sceUserServiceGetLoginUserIdList(list), 0);
	expect("login list [0]", list[0], USER);
	expect("login list [1..3] invalid", list[1] == -1 && list[2] == -1 && list[3] == -1, 1);

	expect("event null", sceUserServiceGetEvent(NULL), E_ARG);
	expect("event: the login", sceUserServiceGetEvent(ev), 0);
	uint32_t type; int32_t who;
	memcpy(&type, ev, 4);
	memcpy(&who, ev + 4, 4);
	expect("event type login (0)", type, 0);
	expect("event user @4", who, USER);
	expect("event: then none", sceUserServiceGetEvent(ev), E_NO_EVENT);

	char name[32];
	expect("name null", sceUserServiceGetUserName(USER, NULL, 32), E_ARG);
	expect("name unknown user", sceUserServiceGetUserName(USER + 1, name, 32), E_UNKNOWN);
	memset(name, 'x', sizeof(name));
	expect("name buffer 16", sceUserServiceGetUserName(USER, name, 16), E_SHORT);
	expect("name buffer 16 zeroed", name[0] == 0 && name[15] == 0 && name[16] == 'x', 1);
	expect("name", sceUserServiceGetUserName(USER, name, 17), 0);
	expect("name text", strcmp(name, "Player"), 0);

	expect("age, other user, null output", sceUserServiceGetAgeLevel(USER + 1, NULL), E_NOT_LOGGED);
	expect("age null", sceUserServiceGetAgeLevel(USER, NULL), E_ARG);
	expect("age", sceUserServiceGetAgeLevel(USER, &age), 0);
	expect("age unrestricted", age, 0xFFFFFFFFu);

	uint8_t presets[40];
	memset(presets, 0xAA, sizeof(presets));
	expect("presets null, other user: null first", sceUserServiceGetGamePresets(USER + 1, NULL), E_ARG);
	expect("presets other user", sceUserServiceGetGamePresets(USER + 1, presets), E_NOT_LOGGED);
	expect("presets", sceUserServiceGetGamePresets(USER, presets), 0);
	int zero = 1;
	for (int i = 8; i < 40; i++)
		zero &= presets[i] == 0;
	expect("presets fields 0", zero, 1);
	expect("presets this_size untouched", presets[0], 0xAA);

	int32_t v[6] = { 9, 9, 9, 9, 9, 9 };
	expect("chat transcription", sceUserServiceGetAccessibilityChatTranscription(USER, &v[0]), 0);
	expect("press and hold", sceUserServiceGetAccessibilityPressAndHoldDelay(USER, &v[1]), 0);
	expect("trigger effect", sceUserServiceGetAccessibilityTriggerEffect(USER, &v[2]), 0);
	expect("vibration", sceUserServiceGetAccessibilityVibration(USER, &v[3]), 0);
	expect("zoom enabled", sceUserServiceGetAccessibilityZoomEnabled(USER, &v[4]), 0);
	expect("zoom follow focus", sceUserServiceGetAccessibilityZoomFollowFocus(USER, &v[5]), 0);
	expect("the PS5 defaults 0,0,1,1,0,1", v[0] == 0 && v[1] == 0 && v[2] == 1 && v[3] == 1 && v[4] == 0 && v[5] == 1, 1);
	expect("accessibility other user", sceUserServiceGetAccessibilityVibration(USER + 1, NULL), E_NOT_LOGGED);
	expect("accessibility null", sceUserServiceGetAccessibilityVibration(USER, NULL), E_ARG);

	expect("terminate", sceUserServiceTerminate(), 0);
	expect("event after terminate", sceUserServiceGetEvent(ev), E_NOT_INIT);
	expect("init again after terminate", sceUserServiceInitialize(NULL), 0);
	expect("the login event again", sceUserServiceGetEvent(ev), 0);

	/* ---- libSceNpManager, offline (research/libSceNpManager-spec.md) ---- */
	uint32_t st = 7;
	expect("np state null", sceNpGetState(USER, NULL), (int)0x80550003u);
	expect("np state", sceNpGetState(USER, &st), 0);
	expect("np state signed out (1)", st, 1);
	st = 7;
	expect("np reachability null", sceNpGetNpReachabilityState(USER, NULL), (int)0x80550003u);
	expect("np reachability", sceNpGetNpReachabilityState(USER, &st), 0);
	expect("np reachability unavailable (0)", st, 0);
	uint64_t acct = 0x1234;
	expect("np account id: signed out", sceNpGetAccountIdA(USER, &acct), (int)0x80550006u);
	expect("np account id untouched", (long long)acct, 0x1234);
	char cc[4] = "zz";
	expect("np country null", sceNpGetAccountCountryA(USER, NULL), (int)0x80550003u);
	expect("np country: signed out", sceNpGetAccountCountryA(USER, cc), (int)0x80550006u);
	expect("np country untouched", cc[0], 'z');

	/* PSN.prx's twelve: state callbacks delivered once by CheckCallback, requests, premium */
	expect("register null callback", sceNpRegisterStateCallbackA(NULL, NULL), (int)0x80550003u);
	expect("register: id 1", sceNpRegisterStateCallbackA(np_cb, &st), 1);
	expect("register the same callback", sceNpRegisterStateCallbackA(np_cb, NULL), (int)0x80550008u);
	expect("nothing delivered before CheckCallback", g_np_calls, 0);
	expect("CheckCallback", sceNpCheckCallback(), 0);
	expect("... delivered once", g_np_calls, 1);
	expect("... initial user", g_np_user, USER);
	expect("... signed out", g_np_state, 1);
	expect("... user data", (long long)(uintptr_t)g_np_data, (long long)(uintptr_t)&st);
	sceNpCheckCallback();
	expect("not delivered twice", g_np_calls, 1);
	expect("unregister id 0", sceNpUnregisterStateCallbackA(0), (int)0x80550015u);
	expect("unregister id 2 (empty)", sceNpUnregisterStateCallbackA(2), (int)0x80550009u);
	expect("unregister", sceNpUnregisterStateCallbackA(1), 0);
	/* eight at most; a duplicate is reported before the full table; a freed id is handed out again */
	for (int k = 0; k < 8; k++)
		expect("register one of eight: the lowest free id", sceNpRegisterStateCallbackA(g_np_cbs[k], NULL), k + 1);
	expect("a ninth: CALLBACK_MAX", sceNpRegisterStateCallbackA(g_np_cbs[8], NULL), (int)0x8055001Du);
	expect("a duplicate with eight: ALREADY_REGISTERED", sceNpRegisterStateCallbackA(g_np_cbs[2], NULL),
	       (int)0x80550008u);
	expect("unregister id 9", sceNpUnregisterStateCallbackA(9), (int)0x80550015u);
	expect("unregister id 3", sceNpUnregisterStateCallbackA(3), 0);
	expect("id 3 handed out again", sceNpRegisterStateCallbackA(g_np_cbs[8], NULL), 3);
	for (int k = 1; k <= 8; k++)
		sceNpUnregisterStateCallbackA(k);
	expect("a callback unregistered before CheckCallback: CheckCallback", sceNpCheckCallback(), 0);
	int never = 0;
	for (int k = 0; k < 9; k++)
		never += g_np_each[k];
	expect("... none of them called", never, 0);
	/* a callback registering another from inside CheckCallback: no deadlock, the new one next time */
	int outer = sceNpRegisterStateCallbackA(np_cb_registers, NULL);
	expect("register the registering callback: id 1", outer, 1);
	expect("CheckCallback with a registering callback", sceNpCheckCallback(), 0);
	expect("... it registered np_cb8 (id 2)", g_np_inner_id, 2);
	expect("... np_cb8 not called in the same CheckCallback", g_np_each[8], 0);
	expect("the next CheckCallback", sceNpCheckCallback(), 0);
	expect("... np_cb8 called once", g_np_each[8], 1);
	sceNpCheckCallback();
	expect("... and not again", g_np_each[8], 1);
	sceNpUnregisterStateCallbackA(1);
	sceNpUnregisterStateCallbackA(2);
	expect("reachability callback", sceNpRegisterNpReachabilityStateCallback((void *)np_cb, NULL), 0);
	expect("a second reachability callback", sceNpRegisterNpReachabilityStateCallback((void *)np_cb, NULL), (int)0x80550008u);
	expect("unregister reachability", sceNpUnregisterNpReachabilityStateCallback(), 0);
	expect("unregister reachability again", sceNpUnregisterNpReachabilityStateCallback(), (int)0x80550009u);
	int req = sceNpCreateRequest();
	expect("request id 0x20000001 (the first)", req, 0x20000001);
	expect("CheckPremium: signed out", sceNpCheckPremium(req, NULL, NULL), (int)0x80550006u);
	static const char np_title[16] = "NPXX00000_00", np_secret[128];
	expect("SetNpTitleId", sceNpSetNpTitleId(np_title, np_secret), 0);
	expect("DeleteRequest", sceNpDeleteRequest(req), 0);
	expect("DeleteRequest again", sceNpDeleteRequest(req), (int)0x80550014u);
	expect("premium callback null", sceNpRegisterPremiumEventCallback(NULL, NULL), (int)0x80550003u);
	expect("NotifyPremiumFeature", sceNpNotifyPremiumFeature(NULL), 0);
	_Bool signed_up = 1;
	expect("HasSignedUp null", sceNpHasSignedUp(USER, NULL), (int)0x80550003u);
	expect("HasSignedUp", sceNpHasSignedUp(USER, &signed_up), 0);
	expect("... never signed up", signed_up, 0);
	int rq = sceNpCreateRequest();
	expect("CheckNpReachability: signed out", sceNpCheckNpReachability(rq, USER), (int)0x80550006u);
	expect("CheckNpReachability: an unknown request, signed out", sceNpCheckNpReachability(rq + 50, USER),
	       (int)0x80550006u);
	sceNpDeleteRequest(rq);
	expect("CheckNpReachability: no fault", reach_faults(sceNpCheckNpReachability), 0);
	/* control: the same checks run on two defective implementations must see them */
	g_checks++;
	int rf1 = reach_faults(reach_reachable), rf2 = reach_faults(reach_lookup);
	if (!rf1 || !rf2) {
		printf("[bad] control: a defective CheckNpReachability went unseen (%d, %d faults)\n", rf1, rf2);
		g_bad++;
	} else {
		printf("[user] control (must fail): CheckNpReachability reachable %d fault(s), looked up %d fault(s): seen\n",
		       rf1, rf2);
	}

	/* ---- title F's rows (2026-12-03): GetOnlineId, the async request, Poll, Abort ---- */
	unsigned char oid[20];
	memset(oid, 0xa5, sizeof oid);
	expect("GetOnlineId: signed out", sceNpGetOnlineId(USER, oid), (int)0x80550006u);
	expect("... nothing written", oid[0] == 0xa5 && oid[19] == 0xa5, 1);
	expect("GetOnlineId: an unknown user, signed out (not looked up)", sceNpGetOnlineId(0x12345, oid), (int)0x80550006u);
	expect("GetOnlineId: the invalid user", sceNpGetOnlineId(-1, oid), (int)0x80550003u);
	expect("GetOnlineId: null", sceNpGetOnlineId(USER, NULL), (int)0x80550003u);
	expect("title F keeps an empty online id", (long long)title_f_online_id(sceNpGetOnlineId), 0);
	uint64_t bad_param[3] = { 0x10, 0x1fff, 700 };
	expect("CreateAsyncRequest: null", sceNpCreateAsyncRequest(NULL), (int)0x80550003u);
	expect("CreateAsyncRequest: size 0x10", sceNpCreateAsyncRequest(bad_param), (int)0x80550011u);
	uint64_t high_param[3] = { 0x100000018ull, 0x1fff, 700 };
	expect("CreateAsyncRequest: size 0x100000018 (the size is 64-bit)", sceNpCreateAsyncRequest(high_param),
	       (int)0x80550011u);
	int a1 = sceNpCreateAsyncRequest(g_async_param);
	expect("CreateAsyncRequest (title F's block): 0x20000001", a1, 0x20000001);
	int a2 = sceNpCreateRequest();
	expect("CreateRequest shares the pool: 0x20000002", a2, 0x20000002);
	int a3 = sceNpCreateAsyncRequest(g_async_param);
	sceNpDeleteRequest(a2);
	expect("the lowest free id handed out again", sceNpCreateAsyncRequest(g_async_param), 0x20000002);
	int pool[NPOOL];
	int n = 3, last = 0;
	for (int i = 0; i < NPOOL; i++)
		pool[i] = 0;
	for (int i = 0; n < 32; i++, n++)
		pool[i] = last = sceNpCreateRequest();
	expect("the 32nd live request", last, 0x20000020);
	expect("a 33rd: REQUEST_MAX", sceNpCreateRequest(), (int)0x80550013u);
	expect("a 33rd async: REQUEST_MAX", sceNpCreateAsyncRequest(g_async_param), (int)0x80550013u);
	for (int i = 0; i < NPOOL; i++)
		if (pool[i])
			sceNpDeleteRequest(pool[i]);
	int r = 0x5a5a;
	expect("PollAsync: null result, id 0", sceNpPollAsync(0, NULL), (int)0x80550003u);
	expect("PollAsync: null result before the id (an unknown id)", sceNpPollAsync(0x20000040, NULL),
	       (int)0x80550003u);
	expect("PollAsync: id 0", sceNpPollAsync(0, &r), (int)0x80550003u);
	expect("PollAsync: id -1", sceNpPollAsync(-1, &r), (int)0x80550003u);
	expect("PollAsync: an unknown id", sceNpPollAsync(0x20000040, &r), (int)0x80550014u);
	expect("... nothing written", r, 0x5a5a);
	expect("AbortRequest: id 0", sceNpAbortRequest(0), (int)0x80550003u);
	expect("AbortRequest: id -1", sceNpAbortRequest(-1), (int)0x80550003u);
	expect("AbortRequest: an unknown id", sceNpAbortRequest(0x20000040), (int)0x80550014u);
	expect("AbortRequest: a live request", sceNpAbortRequest(a1), 0);
	expect("... it stays live (Delete finds it)", sceNpDeleteRequest(a1), 0);
	expect("DeleteRequest: id 0", sceNpDeleteRequest(0), (int)0x80550003u);
	expect("DeleteRequest: id -5", sceNpDeleteRequest(-5), (int)0x80550003u);
	expect("AbortRequest after Delete", sceNpAbortRequest(a1), (int)0x80550014u);
	sceNpDeleteRequest(a3);
	sceNpDeleteRequest(0x20000002);
	expect("PollAsync: a live request stops (no source)", in_child(poll_live), 7);
	/* control: title F's reading tells a signed-in answer, and a 0 with nothing written, apart */
	g_checks++;
	if (!title_f_online_id(online_id_signed_in) || !title_f_online_id(online_id_no_write)) {
		printf("[bad] control: title F's reading of GetOnlineId took a defective answer for none\n");
		g_bad++;
	} else {
		printf("[user] control (must fail): GetOnlineId signed in and 0-without-write seen\n");
	}

	/* ---- libSceCommonDialog (research/libSceCommonDialog-spec.md) ---- */
	expect("common dialog: first init", sceCommonDialogInitialize(), 0);
	expect("common dialog: second init ALREADY_SYSTEM_INITIALIZED", sceCommonDialogInitialize(), (int)0x80B80002u);

	printf("[user] %d checks, %d bad; control %s\n", g_checks, g_bad, control_ok ? "failed as it must" : "DID NOT FAIL");
	return g_bad || !control_ok ? 1 : 0;
}
