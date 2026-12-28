// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of the network library initialisers PSN.prx calls in order
 * (libs/net.c, ssl.c, http2.c, np_web_api2.c) against research/libSceNet-spec.md,
 * libSceSsl-spec.md, libSceHttp2-spec.md and libSceNpWebApi2-spec.md. Run by `make -C system check`.
 * Exit 0 = every expectation held and the control failed as it must.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }
uint64_t sceKernelGetProcessTimeCounter(void) { return 0; }   /* for kernel_apr.c; kernel_time.c is not part of this test */
/* libSceHttp2's asynchronous threads take the title's TLS (test_http2.c tests them); not run here */
void ariel_title_tls_init(void)
{
	ariel_stop("test_net: ariel_title_tls_init is not part of this test\n");
}

/* libSceHttp2's sceHttp2CreateCookieBox maps its pool (test_http2.c tests it); not called here */
int sceKernelMapNamedFlexibleMemory(void **addr, size_t len, int prot, int flags, const char *name)
{
	(void)addr; (void)len; (void)prot; (void)flags; (void)name;
	ariel_stop("test_net: sceKernelMapNamedFlexibleMemory is not part of this test\n");
	return 0;
}

int sceNetPoolCreate(const char *name, int size, int flags);
int sceNetPoolDestroy(int memid);
int sceNetGetMemoryPoolStats(int memid, void *stats);
int sceNetGetMacAddress(void *addr, int flags);
int ariel_net_host_mac(const char *sysfs, uint8_t mac[6], char *ifname, size_t ifname_len);
int sceNetCtlGetInfo(int code, void *info);
int sceNetCtlGetState(int *state);
int sceNetCtlRegisterCallback(void (*func)(int event, void *arg), void *arg, int *cid);
int sceNetCtlUnregisterCallback(int cid);
int sceNetCtlCheckCallback(void);
int sceNetCtlGetNatInfo(void *info);
int sceNetCtlInit(void);
void sceNetCtlTerm(void);
int sceNetCtlGetResult(int event, int *result);
struct ariel_net_link { char ifname[IF_NAMESIZE]; uint32_t addr; int wireless; uint32_t mask; int has_mask; };
int ariel_net_ctl_link(const char *route, const struct ifaddrs *list, const char *sysfs,
		       struct ariel_net_link *out);
extern const char *ariel_net_ctl_route, *ariel_net_ctl_sysfs;
extern const struct ifaddrs *ariel_net_ctl_ifaddrs;
int sceNetResolverCreate(const char *name, int memid, int flags);
int sceNetResolverDestroy(int rid);
int sceNetResolverStartNtoa(int rid, const char *hostname, void *addr, int timeout, int retry, int flags);
extern const char *ariel_net_resolv_conf;
extern int (*ariel_net_resolver_lookup)(const char *name, uint32_t *addr, int max, int *n);
extern int (*ariel_net_resolver_reverse)(uint32_t addr, char *name, size_t len);
int sceNetResolverGetError(int rid, int *status);
int sceNetResolverStartNtoaMultipleRecords(int rid, const char *hostname, void *info, int timeout, int retry,
					   int flags);
int sceNetResolverStartAton(int rid, const void *addr, char *hostname, int len, int timeout, int retry, int flags);
int *sceNetErrnoLoc(void);
int sceRandomGetRandomNumber(void *buf, size_t size);
int sceRemoteplayInitialize(void *heap, size_t heap_size);
int sceRemoteplayGetConnectionStatus(int user, int *status);
int sceSslInit(uint64_t pool_size);
int sceSslTerm(int id);
int sceHttp2Init(int net_pool, int ssl_context, uint64_t pool_size, int max_requests);
int sceNpWebApi2Initialize(int http2_context, uint64_t pool_size);
int sceNpWebApi2CreateUserContext(int lib_ctx, int user);
int sceNpWebApi2DeleteUserContext(int user_ctx);
int sceNpWebApi2Terminate(int lib_ctx);
int sceNpWebApi2PushEventCreateHandle(int lib_ctx);
int sceNpWebApi2PushEventDeleteHandle(int lib_ctx, int handle);
int sceNpWebApi2PushEventCreateFilter(int lib_ctx, int handle, const char *service, uint32_t label,
				      const void *params, uint64_t count);
int sceNpWebApi2PushEventDeleteFilter(int lib_ctx, int filter);
int sceNpWebApi2PushEventRegisterCallback(int user_ctx, int filter, void *cb, void *arg);
int sceNpWebApi2PushEventUnregisterCallback(int user_ctx, int cb);
int sceNpWebApi2PushEventRegisterPushContextCallback(int user_ctx, int filter, void *cb, void *arg);
int sceNpWebApi2PushEventUnregisterPushContextCallback(int user_ctx, int cb);
int sceNpWebApi2CreateRequest(int user_ctx, const char *api_group, const char *path, const char *method,
			      const void *content_parameter, int64_t *request_id);
int sceNpWebApi2AddHttpRequestHeader(int64_t req, const char *name, const char *value);
int sceNpWebApi2SendRequest(int64_t req, const void *data, uint64_t size, void *response_info_option);
int sceNpWebApi2ReadData(int64_t req, void *data, uint64_t size);
int sceNpWebApi2GetHttpResponseHeaderValueLength(int64_t req, const char *name, uint64_t *len);
int sceNpWebApi2GetHttpResponseHeaderValue(int64_t req, const char *name, char *value, uint64_t size);
int sceNpWebApi2AbortRequest(int64_t req);
int sceNpWebApi2DeleteRequest(int64_t req);
int sceNpWebApi2PushEventCreatePushContext(int user_ctx, void *push_ctx_id);
int sceNpWebApi2PushEventStartPushContextCallback(int user_ctx, const void *push_ctx_id);
int sceNpWebApi2PushEventDeletePushContext(int user_ctx, const void *push_ctx_id);
int sceHttp2Term(int ctx);
int sceHttp2CreateTemplate(int ctx, const char *user_agent, int version, int auto_proxy);
int sceHttp2DeleteTemplate(int tmpl);
int sceHttp2CreateRequestWithURL(int tmpl, const char *method, const char *url, uint64_t content_length);
int sceHttp2DeleteRequest(int req);
int sceHttp2SetConnectTimeOut(int id, uint32_t usec);
int sceHttp2SetSendTimeOut(int id, uint32_t usec);
int sceHttp2SetRecvTimeOut(int id, uint32_t usec);
int sceHttp2SetResolveTimeOut(int id, uint32_t usec);
int sceHttp2SetResolveRetry(int id, int32_t retry);
int sceHttp2SetRedirectCallback(int id, void *cb, void *arg);
int sceHttp2AddRequestHeader(int id, const char *name, const char *value, uint32_t mode);
int sceHttp2GetMemoryPoolStats(int ctx, void *stats);
const char *ariel_http2_header(int id, const char *name, int *count);
long long ariel_http2_timeout(int id, int which);

/* one libSceHttp2 call in a fork; the exit status: 7 when the call stops the run, else 0 */
enum { T_TEMPLATE_V0, T_TEMPLATE_PROXY2, T_TEMPLATE_OK, T_TIMEOUT_ZERO, T_TIMEOUT_CTX, T_RETRY_NEG,
       T_HEADER_UPGRADE, T_HEADER_CRLF, T_HEADER_TE };
static int stop_status(int which, int id)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		switch (which) {
		case T_TEMPLATE_V0: sceHttp2CreateTemplate(id, "UA", 0, 1); break;
		case T_TEMPLATE_PROXY2: sceHttp2CreateTemplate(id, "UA", 2, 2); break;
		case T_TEMPLATE_OK: sceHttp2CreateTemplate(id, "UA", 3, 0); break;
		case T_TIMEOUT_ZERO: sceHttp2SetSendTimeOut(id, 0); break;
		case T_TIMEOUT_CTX: sceHttp2SetConnectTimeOut(id, 1); break;
		case T_RETRY_NEG: sceHttp2SetResolveRetry(id, -1); break;
		case T_HEADER_UPGRADE: sceHttp2AddRequestHeader(id, "Upgrade", "h2c", 0); break;
		case T_HEADER_CRLF: sceHttp2AddRequestHeader(id, "X-B", "a\r\nb", 0); break;
		case T_HEADER_TE: sceHttp2AddRequestHeader(id, "TE", "trailers", 0); break;
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int user_ctx_status(int lib_ctx)   /* the exit status: 7 when the call stops the run */
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0)
		_exit(sceNpWebApi2CreateUserContext(lib_ctx, 0x1001) > 0 ? 0 : 1);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* C5: in a fork, <users> user contexts on lib_ctx, then <libs> library contexts; the exit status:
 * 0 when every call answered an id, 7 when one stopped the run */
static int many_ids_status(int lib_ctx, int users, int libs)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		for (int i = 0; i < users; i++)
			if (sceNpWebApi2CreateUserContext(lib_ctx, 0x1001) <= 0)
				_exit(1);
		for (int i = 0; i < libs; i++)
			if (sceNpWebApi2Initialize(1, 0x1000) <= 0)
				_exit(1);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* one libSceNpWebApi2 push-event call in a fork, on ids a, b; the exit status: 7 when it stops */
static char g_filter_param[32];
enum { W_FILTER, W_FILTER_NULL, W_FILTER_EMPTY, W_DEL_FILTER, W_CB, W_UNREG_CB, W_UNREG_PCB, W_DEL_USER };
static int webapi_status(int which, int a, int b)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		switch (which) {
		case W_FILTER: sceNpWebApi2PushEventCreateFilter(a, b, "svc", 0, g_filter_param, 1); break;
		case W_FILTER_NULL: sceNpWebApi2PushEventCreateFilter(a, b, "svc", 0, NULL, 1); break;
		case W_FILTER_EMPTY: sceNpWebApi2PushEventCreateFilter(a, b, "svc", 0, g_filter_param, 0); break;
		case W_DEL_FILTER: sceNpWebApi2PushEventDeleteFilter(a, b); break;
		case W_CB: sceNpWebApi2PushEventRegisterCallback(a, b, (void *)webapi_status, NULL); break;
		case W_UNREG_CB: sceNpWebApi2PushEventUnregisterCallback(a, b); break;
		case W_UNREG_PCB: sceNpWebApi2PushEventUnregisterPushContextCallback(a, b); break;
		case W_DEL_USER: sceNpWebApi2DeleteUserContext(a); break;
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* a NetCtl callback that counts its events and reads the state from inside, as title C's does */
struct ctl_seen {
	int calls, event, state, state_result, unregister_self, unregister_result, cid;
};
static void ctl_callback(int event, void *arg)
{
	struct ctl_seen *s = arg;
	s->calls++;
	s->event = event;
	s->state = -1;
	s->state_result = sceNetCtlGetState(&s->state);
	if (s->unregister_self)
		s->unregister_result = sceNetCtlUnregisterCallback(s->cid);
}

/* ---- the board's link from fake inputs (net_ctl.c, sdk/PROPOSAL-net.md step 2) ---- */
static char g_fake_dir[] = "/tmp/ariel-test-netctl-XXXXXX";
static char g_route_none[128], g_route_eth[128], g_route_two[128], g_route_nodef[128];
static struct sockaddr_in g_sin[3], g_mask[3];
static struct ifaddrs g_ifa[3];

static void write_file(const char *path, const char *text)
{
	FILE *f = fopen(path, "w");
	fputs(text, f);
	fclose(f);
}

/* lo 127.0.0.1/8, eth0 192.168.1.20/24 (up), wlan0 10.0.0.7/16 (up, wireless in the fake sysfs);
 * four route tables in the kernel's format */
static void fake_inputs(void)
{
	if (!mkdtemp(g_fake_dir)) {
		expect("mkdtemp", 0, 1);
		return;
	}
	const char *names[3] = { "lo", "eth0", "wlan0" };
	const char *ips[3] = { "127.0.0.1", "192.168.1.20", "10.0.0.7" };
	const char *masks[3] = { "255.0.0.0", "255.255.255.0", "255.255.0.0" };
	for (int i = 0; i < 3; i++) {
		g_sin[i].sin_family = AF_INET;
		inet_pton(AF_INET, ips[i], &g_sin[i].sin_addr);
		g_mask[i].sin_family = AF_INET;
		inet_pton(AF_INET, masks[i], &g_mask[i].sin_addr);
		g_ifa[i].ifa_netmask = (struct sockaddr *)&g_mask[i];
		g_ifa[i].ifa_name = (char *)names[i];
		g_ifa[i].ifa_flags = IFF_UP | (i == 0 ? IFF_LOOPBACK : 0);
		g_ifa[i].ifa_addr = (struct sockaddr *)&g_sin[i];
		g_ifa[i].ifa_next = i < 2 ? &g_ifa[i + 1] : NULL;
	}
	char path[192];
	snprintf(path, sizeof path, "%s/wlan0", g_fake_dir);
	mkdir(path, 0755);
	snprintf(path, sizeof path, "%s/wlan0/wireless", g_fake_dir);
	mkdir(path, 0755);
	const char *head = "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n";
	char text[512];
	snprintf(g_route_none, sizeof g_route_none, "%s/route-none", g_fake_dir);
	write_file(g_route_none, head);
	snprintf(g_route_nodef, sizeof g_route_nodef, "%s/route-nodef", g_fake_dir);
	snprintf(text, sizeof text, "%seth0\t0001A8C0\t00000000\t0001\t0\t0\t0\t00FFFFFF\t0\t0\t0\n", head);
	write_file(g_route_nodef, text);
	snprintf(g_route_eth, sizeof g_route_eth, "%s/route-eth", g_fake_dir);
	snprintf(text, sizeof text, "%seth0\t00000000\t0101A8C0\t0003\t0\t0\t100\t00000000\t0\t0\t0\n"
		 "eth0\t0001A8C0\t00000000\t0001\t0\t0\t100\t00FFFFFF\t0\t0\t0\n", head);
	write_file(g_route_eth, text);
	snprintf(g_route_two, sizeof g_route_two, "%s/route-two", g_fake_dir);
	snprintf(text, sizeof text, "%seth0\t00000000\t0101A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
		 "tun9\t00000000\t00000000\t0001\t0\t0\t5\t00000000\t0\t0\t0\n"
		 "wlan0\t00000000\t0100000A\t0003\t0\t0\t50\t00000000\t0\t0\t0\n", head);
	write_file(g_route_two, text);
	ariel_net_ctl_ifaddrs = g_ifa;
	ariel_net_ctl_sysfs = g_fake_dir;
	ariel_net_ctl_route = g_route_none;
}

/* the exit status of one NetCtl call on a connected console in a fork: 7 when it stops */
static int ctl_stops(int which)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		unsigned char info[256];
		struct { uint32_t size; int32_t stun, nat; uint32_t mapped; } nat = { 16, 0, 0, 0 };
		if (which == 0)
			sceNetCtlGetInfo(16, info);
		else if (which == 2)
			sceNetCtlGetInfo(15, info);
		else
			sceNetCtlGetNatInfo(&nat);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* GetInfo 14 IP_ADDRESS and 15 NETMASK on eth0 (192.168.1.20/24, then a /32 netmask, the 15-character
 * text): the faults of one implementation against research/libSceNetCtl-spec.md, 0 for a correct
 * one. Each answer is the 16-byte member at the start of the info: the dotted text, zero bytes up to
 * byte 15, bytes 16..255 as they were; and it reads back through inet_pton(AF_INET) as the
 * interface's value, as title E reads it. */
static int addr_faults(int (*fn)(int, void *))
{
	const char *route = ariel_net_ctl_route;
	struct in_addr mask = g_mask[1].sin_addr;
	ariel_net_ctl_route = g_route_eth;
	int faults = 0;
	const struct { int code; const char *mask, *want; } c[3] = {
		{ 14, "255.255.255.0", "192.168.1.20" },
		{ 15, "255.255.255.0", "255.255.255.0" },
		{ 15, "255.255.255.255", "255.255.255.255" },     /* 15 characters: the NUL is byte 15 */
	};
	for (int k = 0; k < 3; k++) {
		inet_pton(AF_INET, c[k].mask, &g_mask[1].sin_addr);
		unsigned char info[256];
		memset(info, 0xee, sizeof info);
		size_t n = strlen(c[k].want);
		struct in_addr back = { 0 }, want;
		inet_pton(AF_INET, c[k].want, &want);
		faults += fn(c[k].code, info) != 0;
		faults += memcmp(info, c[k].want, n + 1) != 0;
		int pad = 0, rest = 0;
		for (size_t i = n + 1; i < 16; i++)
			pad |= info[i] != 0;
		for (size_t i = 16; i < sizeof info; i++)
			rest |= info[i] != 0xee;
		faults += pad + rest;
		faults += inet_pton(AF_INET, (const char *)info, &back) != 1 || back.s_addr != want.s_addr;
	}
	g_mask[1].sin_addr = mask;
	ariel_net_ctl_route = route;
	return faults;
}

/* five defective stand-ins the control runs: the address as a 32-bit word (the device and link
 * codes' form), the text without its NUL, the netmask answered with the address, the text and NUL
 * only (the padding left as it was), the whole 256-byte info cleared first */
static int addr_as_word(int code, void *info)
{
	if (code != 14 && code != 15)
		return sceNetCtlGetInfo(code, info);
	uint32_t w = code == 14 ? g_sin[1].sin_addr.s_addr : g_mask[1].sin_addr.s_addr;
	memcpy(info, &w, sizeof w);
	return 0;
}
static int addr_no_nul(int code, void *info)
{
	int r = sceNetCtlGetInfo(code, info);
	if (!r && (code == 14 || code == 15))
		((char *)info)[strlen(info)] = 'x';
	return r;
}
static int mask_is_addr(int code, void *info)
{
	return sceNetCtlGetInfo(code == 15 ? 14 : code, info);
}
static int addr_no_padding(int code, void *info)
{
	char member[16];
	int r = sceNetCtlGetInfo(code, member);
	if (!r)
		memcpy(info, member, strlen(member) + 1);
	return r;
}
static int addr_clears_all(int code, void *info)
{
	memset(info, 0, 256);
	return sceNetCtlGetInfo(code, info);
}

static void check_net_ctl_link(void)
{
	struct ariel_net_link k;
	memset(&k, 0, sizeof k);
	expect("no route file: no link", ariel_net_ctl_link("/nonexistent/route", g_ifa, g_fake_dir, &k), 0);
	expect("a header only: no link", ariel_net_ctl_link(g_route_none, g_ifa, g_fake_dir, &k), 0);
	expect("eth0's default route: a link", ariel_net_ctl_link(g_route_eth, g_ifa, g_fake_dir, &k), 1);
	expect("... eth0, 192.168.1.20, wired", !strcmp(k.ifname, "eth0") && k.addr == g_sin[1].sin_addr.s_addr &&
	       !k.wireless, 1);
	expect("the default route with the lowest metric, among interfaces with an address",
	       ariel_net_ctl_link(g_route_two, g_ifa, g_fake_dir, &k), 1);
	expect("... wlan0 (metric 50; tun9 has no address), wireless", !strcmp(k.ifname, "wlan0") && k.wireless, 1);
	expect("eth0 down: no link", (g_ifa[1].ifa_flags = 0,
	       ariel_net_ctl_link(g_route_eth, g_ifa, g_fake_dir, &k)), 0);
	g_ifa[1].ifa_flags = IFF_UP;

	/* the library on a connected console */
	ariel_net_ctl_route = g_route_eth;
	int st = -1, cid = -1;
	expect("connected: state", sceNetCtlGetState(&st), 0);
	expect("connected: IPOBTAINED 3", st, 3);
	struct ctl_seen a = { 0 };
	sceNetCtlRegisterCallback(ctl_callback, &a, &cid);
	sceNetCtlCheckCallback();
	expect("connected: the first event is IPOBTAINED 3, the state read inside 3", a.calls == 1 &&
	       a.event == 3 && a.state == 3, 1);
	unsigned char info[256];
	memset(info, 0xee, sizeof info);
	expect("GetInfo link (4)", sceNetCtlGetInfo(4, info), 0);
	expect("... 1, connected; byte 4 untouched", info[0] == 1 && info[1] == 0 && info[2] == 0 && info[3] == 0 &&
	       info[4] == 0xee, 1);
	expect("GetInfo device (1)", sceNetCtlGetInfo(1, info), 0);
	expect("... 0, wired", info[0] == 0 && info[1] == 0, 1);
	ariel_net_ctl_route = g_route_two;
	expect("on wlan0: device 1, wireless", sceNetCtlGetInfo(1, info) == 0 && info[0] == 1, 1);
	/* codes 14 IP_ADDRESS and 15 NETMASK: the dotted text of the route's interface */
	memset(info, 0xee, sizeof info);
	expect("on wlan0: GetInfo IP address (14)", sceNetCtlGetInfo(14, info), 0);
	expect("... \"10.0.0.7\", zero up to byte 15, byte 16 untouched",
	       !memcmp(info, "10.0.0.7\0\0\0\0\0\0\0\0", 16) && info[16] == 0xee, 1);
	expect("on wlan0: GetInfo netmask (15)", sceNetCtlGetInfo(15, info) == 0 &&
	       !memcmp(info, "255.255.0.0\0\0\0\0\0", 16) && info[16] == 0xee, 1);
	ariel_net_ctl_route = g_route_eth;
	expect("on eth0: addresses 14 and 15, no fault", addr_faults(sceNetCtlGetInfo), 0);
	g_checks++;
	int fa = addr_faults(addr_as_word), fb = addr_faults(addr_no_nul), fc = addr_faults(mask_is_addr),
	    fd = addr_faults(addr_no_padding), fe = addr_faults(addr_clears_all);
	if (!fa || !fb || !fc || !fd || !fe) {
		printf("[bad] control: a defective GetInfo 14 / 15 went unseen (%d, %d, %d, %d, %d faults)\n", fa, fb,
		       fc, fd, fe);
		g_bad++;
	} else {
		printf("[net] control (must fail): GetInfo 14 / 15 as a word %d fault(s), no NUL %d, the netmask as "
		       "the address %d, no padding %d, all 256 bytes cleared %d: seen\n", fa, fb, fc, fd, fe);
	}
	g_ifa[1].ifa_netmask = NULL;
	expect("eth0 with no netmask: code 15 stops", ctl_stops(2), 7);
	expect("... code 14 still answers", sceNetCtlGetInfo(14, info) == 0 && !strcmp((char *)info, "192.168.1.20"), 1);
	g_ifa[1].ifa_netmask = (struct sockaddr *)&g_mask[1];
	ariel_net_ctl_route = g_route_two;
	expect("a code no title asked (16) stops", ctl_stops(0), 7);
	expect("the NAT info on a connected console stops", ctl_stops(1), 7);
	expect("the code range still checked first", sceNetCtlGetInfo(22, info), (int)0x80412106);

	/* the cable pulled: one DISCONNECTED event, then the link back: IPOBTAINED */
	ariel_net_ctl_route = g_route_nodef;
	sceNetCtlCheckCallback();
	expect("no default route: the callback hears DISCONNECTED 1, the state 0", a.calls == 2 && a.event == 1 &&
	       a.state == 0, 1);
	expect("no default route: GetInfo NOT_CONNECTED", sceNetCtlGetInfo(4, info), (int)0x80412108);
	ariel_net_ctl_route = g_route_eth;
	sceNetCtlCheckCallback();
	expect("the route back: IPOBTAINED 3", a.calls == 3 && a.event == 3, 1);
	sceNetCtlUnregisterCallback(cid);

	/* control: a host with no default route expected IP obtained must fail */
	ariel_net_ctl_route = g_route_nodef;
	g_checks++;
	sceNetCtlGetState(&st);
	if (st == 3) {
		printf("[bad] control: a host with no default route answered IP obtained\n");
		g_bad++;
	} else {
		printf("[net] control (must fail): no default route gives state %d, not 3: seen\n", st);
	}
	ariel_net_ctl_route = g_route_none;
}

/* ---- the resolver (net.c, sdk/PROPOSAL-net.md 3A) ---- */
static int g_fake_gai;
static unsigned g_fake_sleep_ms;
static int g_fake_count = 1;          /* addresses the fake name has: 203.0.113.9, .10, ... */
static int fake_lookup(const char *name, uint32_t *addr, int max, int *n)
{
	(void)name;
	if (g_fake_sleep_ms)
		usleep(g_fake_sleep_ms * 1000);
	if (g_fake_gai)
		return g_fake_gai;
	int k = 0;
	for (; k < g_fake_count && k < max; k++)
		addr[k] = htonl(0xcb007109u + (uint32_t)k);
	*n = k;
	return 0;
}

/* the reverse lookup replaced: g_fake_gai's answer, else g_fake_name */
static const char *g_fake_name = "host.example.test";
static int fake_reverse(uint32_t addr, char *name, size_t len)
{
	(void)addr;
	if (g_fake_sleep_ms)
		usleep(g_fake_sleep_ms * 1000);
	if (g_fake_gai)
		return g_fake_gai;
	snprintf(name, len, "%s", g_fake_name);
	return 0;
}

static int resolver_stops(int rid, int which)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint32_t a;
		if (which == 0) {
			sceNetResolverStartNtoa(rid, "example.test", &a, 0, 0, 1);
		} else {
			g_fake_gai = EAI_FAIL;
			sceNetResolverStartNtoa(rid, "example.test", &a, 0, 0, 0);
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* sceNetResolverStartNtoa's refusals (research/clean-room/lot6-tests.md, 8.1): EINVAL for the arguments,
 * then EBADF for the id. No row is valid on the live id, so nothing is ever looked up */
typedef int (*ntoa_call)(int, const char *, void *, int, int, int);
enum { NTOA_TIMEOUT = 1, NTOA_RETRY = 2, NTOA_FLAGS = 4, NTOA_NULL = 8, NTOA_ORDER = 16, NTOA_ID = 32, NTOA_WROTE = 64 };
static int ntoa_faults(ntoa_call f, int live, int destroyed, int report)
{
	static const struct { const char *what; int kind, name, out, timeout, retry, flags; } row[] = {
		{ "StartNtoa timeout -1", NTOA_TIMEOUT, 1, 1, -1, 2, 0 },
		{ "StartNtoa timeout 1, the shortest refused", NTOA_TIMEOUT, 1, 1, 1, 0, 0 },
		{ "StartNtoa timeout 999999, the longest refused", NTOA_TIMEOUT, 1, 1, 999999, 0, 0 },
		{ "StartNtoa retry -1", NTOA_RETRY, 1, 1, 3000000, -1, 0 },
		{ "StartNtoa flag 0x2", NTOA_FLAGS, 1, 1, 0, 0, 0x2 },
		{ "StartNtoa the high flag bit", NTOA_FLAGS, 1, 1, 0, 0, INT32_MIN },
		{ "StartNtoa flag 0x400 beside 0x10000", NTOA_FLAGS, 1, 1, 0, 1, 0x10400 },
		{ "StartNtoa null name", NTOA_NULL, 0, 1, 0, 0, 0 },    /* the null pointers: rank 6 */
		{ "StartNtoa null output", NTOA_NULL, 1, 0, 2000000, 0, 0 },
		{ "StartNtoa valid but for the id", NTOA_ID, 1, 1, 1000000, 3, 0 },
	};
	const int ids[3] = { live, 0x7a11, destroyed };         /* alive, never given, destroyed */
	int faults = 0;
	for (unsigned k = 0; k < sizeof row / sizeof *row; k++)
		for (int i = row[k].kind == NTOA_ID; i < 3; i++) {
			uint32_t out = 0x3c3c3c3c;
			int bsd = row[k].kind == NTOA_ID ? 9 : 22, want = (int)(0x80410100u | (unsigned)bsd);
			*sceNetErrnoLoc() = 0;
			int r = f(ids[i], row[k].name ? "printer.example" : NULL, row[k].out ? &out : NULL, row[k].timeout,
				  row[k].retry, row[k].flags);
			int cell = *sceNetErrnoLoc();
			faults |= r == want && cell == bsd ? 0 : i && bsd == 22 ? NTOA_ORDER : row[k].kind;
			faults |= out == 0x3c3c3c3c ? 0 : NTOA_WROTE;
			if (report) {
				expect(row[k].what, r, want);
				expect("... its errno cell", cell, bsd);
			}
		}
	return faults;
}
/* stand-ins; g_ntoa_live tells them the live id. They answer 0 themselves where the library would look up */
static int g_ntoa_live;
static int ntoa_id_first(int id, const char *n, void *a, int t, int r, int fl)
{
	return id == g_ntoa_live ? sceNetResolverStartNtoa(id, n, a, t, r, fl) : sceNetResolverStartNtoa(id, "x", &(int){ 0 }, 0, 0, 0);
}
static int ntoa_short_taken(int id, const char *n, void *a, int t, int r, int fl)
{
	if (t > 0 && t < 1000000 && id == g_ntoa_live)
		return 0;
	return sceNetResolverStartNtoa(id, n, a, t, r, fl);
}
static int ntoa_any_flag(int id, const char *n, void *a, int t, int r, int fl)
{
	if ((fl & ~0x10001) && id == g_ntoa_live)
		return 0;
	return sceNetResolverStartNtoa(id, n, a, t, r, fl);
}

static void check_resolver(void)
{
	char dns[192], nodns[192];
	snprintf(dns, sizeof dns, "%s/resolv-dns", g_fake_dir);
	write_file(dns, "# fake\nsearch lan\nnameserver 192.168.1.1\n");
	snprintf(nodns, sizeof nodns, "%s/resolv-none", g_fake_dir);
	write_file(nodns, "# no server\nsearch lan\n");

	expect("create with flags 1: EINVAL", sceNetResolverCreate("r", 1, 1), (int)0x80410116);
	int r1 = sceNetResolverCreate("r1", 1, 0), r2 = sceNetResolverCreate("r2", 1, 0);
	expect("ids from 1024", r1 == 1024 && r2 == 1025, 1);
	expect("destroy 1025", sceNetResolverDestroy(r2), 0);
	expect("destroy it again: EBADF", sceNetResolverDestroy(r2), (int)0x80410109);
	expect("destroy 5: EBADF", sceNetResolverDestroy(5), (int)0x80410109);
	expect("the lowest free id again", (r2 = sceNetResolverCreate("r2", 1, 0)), 1025);

	uint32_t a = 0xeeeeeeee;
	/* StartNtoa's refusals: r1 alive, one id never given, one destroyed */
	int r3 = sceNetResolverCreate("r3", 1, 0);
	expect("a third resolver, destroyed", sceNetResolverDestroy(r3), 0);
	expect("StartNtoa: no refusal missed", ntoa_faults(sceNetResolverStartNtoa, r1, r3, 1), 0);
	g_ntoa_live = r1;
	expect("control (the id first): seen", ntoa_faults(ntoa_id_first, r1, r3, 0), NTOA_ORDER);
	expect("control (short timeouts taken): seen", ntoa_faults(ntoa_short_taken, r1, r3, 0), NTOA_TIMEOUT);
	expect("control (an unknown flag ignored): seen", ntoa_faults(ntoa_any_flag, r1, r3, 0), NTOA_FLAGS);
	expect("the asynchronous flag stops", resolver_stops(r1, 0), 7);

	/* the board's own resolver: a literal and /etc/hosts' localhost (no DNS needed) */
	expect("\"127.0.0.1\"", sceNetResolverStartNtoa(r1, "127.0.0.1", &a, 0, 0, 0), 0);
	expect("... 127.0.0.1 in network order", a, htonl(0x7f000001u));
	a = 0;
	expect("\"localhost\" (timeout 1 s, 1 retry)", sceNetResolverStartNtoa(r1, "localhost", &a, 1000000, 1, 0), 0);
	expect("... 127.0.0.1", a, htonl(0x7f000001u));

	/* the failures by case, from a fake lookup */
	int (*host)(const char *, uint32_t *, int, int *) = ariel_net_resolver_lookup;
	ariel_net_resolver_lookup = fake_lookup;
	ariel_net_resolv_conf = dns;
	g_fake_gai = 0;
	expect("fake: found", sceNetResolverStartNtoa(r2, "example.test", &a, 0, 0, 0) == 0 &&
	       a == htonl(0xcb007109u), 1);
	g_fake_gai = EAI_NONAME;
	*sceNetErrnoLoc() = 0;
	expect("no such name: RESOLVER_ENOHOST", sceNetResolverStartNtoa(r2, "nx.test", &a, 0, 0, 0), (int)0x804101E6);
	expect("... errno ENOENT 2", *sceNetErrnoLoc(), 2);
	g_fake_gai = EAI_NODATA;
	expect("no address for the name: RESOLVER_ENOHOST", sceNetResolverStartNtoa(r2, "nx.test", &a, 0, 0, 0),
	       (int)0x804101E6);
	g_fake_gai = EAI_AGAIN;
	expect("no answer: RESOLVER_ETIMEDOUT", sceNetResolverStartNtoa(r2, "slow.test", &a, 0, 0, 0), (int)0x804101E2);
	expect("... errno ETIMEDOUT 60", *sceNetErrnoLoc(), 60);
	ariel_net_resolv_conf = nodns;
	expect("no DNS server, no such name: RESOLVER_ENODNS", sceNetResolverStartNtoa(r2, "nx.test", &a, 0, 0, 0),
	       (int)0x804101E1);
	g_fake_gai = EAI_NONAME;
	expect("no DNS server, no answer: RESOLVER_ENODNS", sceNetResolverStartNtoa(r2, "nx.test", &a, 0, 0, 0),
	       (int)0x804101E1);
	ariel_net_resolv_conf = dns;
	expect("another failure (EAI_FAIL) stops", resolver_stops(r2, 1), 7);

	/* the title's time: a lookup slower than timeout x (retry + 1) answers ETIMEDOUT at that time */
	g_fake_gai = 0;
	g_fake_sleep_ms = 1500;
	struct timeval t0, t1;
	gettimeofday(&t0, NULL);
	a = 0xeeeeeeee;
	int r = sceNetResolverStartNtoa(r2, "slow.test", &a, 1000000, 0, 0);
	gettimeofday(&t1, NULL);
	long ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_usec - t0.tv_usec) / 1000;
	expect("1 s and no retry, a 1.5 s lookup: RESOLVER_ETIMEDOUT", r, (int)0x804101E2);
	expect("... after 1 s (900-1400 ms)", ms >= 900 && ms <= 1400, 1);
	expect("... the result untouched", a, 0xeeeeeeee);
	gettimeofday(&t0, NULL);
	expect("1 s and 1 retry: found", sceNetResolverStartNtoa(r2, "slow.test", &a, 1000000, 1, 0), 0);
	gettimeofday(&t1, NULL);
	ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_usec - t0.tv_usec) / 1000;
	expect("... after the lookup's 1.5 s (1400-1900 ms)", ms >= 1400 && ms <= 1900, 1);
	g_fake_sleep_ms = 0;

	/* control: AnyPS5's single answer (ENODNS for every failure) must not pass the ENOHOST check */
	g_fake_gai = EAI_NONAME;
	g_checks++;
	r = sceNetResolverStartNtoa(r2, "nx.test", &a, 0, 0, 0);
	if (r == (int)0x804101E1) {
		printf("[bad] control: a missing name answered ENODNS with a DNS server configured\n");
		g_bad++;
	} else {
		printf("[net] control (must fail): ENODNS for a missing name is not the answer (%#x): seen\n",
		       (unsigned)r);
	}
	ariel_net_resolver_lookup = host;
	ariel_net_resolv_conf = "/etc/resolv.conf";
	sceNetResolverDestroy(r1);
	sceNetResolverDestroy(r2);
}

/* ---- class B, step 3: the resolver's status, several addresses, a reverse lookup ---- */
static int resolver3_stops(int rid, int which)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint8_t info[384];
		char name[64];
		uint32_t a = htonl(0xc0000201u);
		if (which == 0)
			sceNetResolverStartNtoaMultipleRecords(rid, "example.test", info, 0, 0, 1);
		else if (which == 1)
			sceNetResolverStartNtoaMultipleRecords(rid, "example.test", info, -1, 0, 0);
		else if (which == 2)
			sceNetResolverStartAton(rid, &a, name, sizeof name, 0, 0, 1);
		else if (which == 3)
			sceNetResolverStartAton(rid, &a, name, sizeof name, 999999, 0, 0);
		else    /* "host.example.test" is 17 bytes, 18 with its end */
			sceNetResolverStartAton(rid, &a, name, 17, 0, 0, 0);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int all_bytes(const uint8_t *p, size_t n, uint8_t v)
{
	for (size_t i = 0; i < n; i++)
		if (p[i] != v)
			return 0;
	return 1;
}

static uint32_t rec_u32(const uint8_t *info, size_t off)
{
	uint32_t v;
	memcpy(&v, info + off, 4);
	return v;
}

static void check_resolver_step3(void)
{
	char dns[192], nodns[192];
	snprintf(dns, sizeof dns, "%s/resolv-dns", g_fake_dir);
	snprintf(nodns, sizeof nodns, "%s/resolv-none", g_fake_dir);
	int r1 = sceNetResolverCreate("r1", 1, 0), r2 = sceNetResolverCreate("r2", 1, 0);

	/* the status: 0 for a new resolver; its refusals */
	int st = 0x5eed;
	expect("GetError of a new resolver: 0", sceNetResolverGetError(r1, &st), 0);
	expect("... status 0", st, 0);
	expect("GetError with a null status: EINVAL", sceNetResolverGetError(r1, NULL), (int)0x80410116);
	expect("... null before the id (id 5): EINVAL", sceNetResolverGetError(5, NULL), (int)0x80410116);
	st = 0x5eed;
	expect("GetError of id 5: EBADF", sceNetResolverGetError(5, &st), (int)0x80410109);
	expect("... the status untouched", st, 0x5eed);

	int (*host)(const char *, uint32_t *, int, int *) = ariel_net_resolver_lookup;
	int (*host_rev)(uint32_t, char *, size_t) = ariel_net_resolver_reverse;
	ariel_net_resolver_lookup = fake_lookup;
	ariel_net_resolver_reverse = fake_reverse;
	ariel_net_resolv_conf = dns;

	/* StartNtoa's answer becomes the status, per resolver; a refusal leaves it */
	uint32_t a = 0;
	g_fake_gai = EAI_NONAME;
	sceNetResolverStartNtoa(r2, "nx.test", &a, 0, 0, 0);
	sceNetResolverGetError(r2, &st);
	expect("after a missing name: status RESOLVER_ENOHOST", st, (int)0x804101E6);
	sceNetResolverGetError(r1, &st);
	expect("... another resolver's status still 0", st, 0);
	sceNetResolverStartNtoa(r2, "nx.test", &a, -1, 0, 0);
	sceNetResolverGetError(r2, &st);
	expect("... a refused call (timeout -1) leaves it", st, (int)0x804101E6);
	g_fake_gai = 0;
	sceNetResolverStartNtoa(r2, "ok.test", &a, 0, 0, 0);
	sceNetResolverGetError(r2, &st);
	expect("after a found name: status 0", st, 0);
	g_fake_gai = EAI_AGAIN;
	sceNetResolverStartNtoa(r2, "slow.test", &a, 0, 0, 0);
	sceNetResolverGetError(r2, &st);
	expect("after no answer: status RESOLVER_ETIMEDOUT", st, (int)0x804101E2);
	sceNetResolverDestroy(r2);
	expect("a destroyed resolver: EBADF", sceNetResolverGetError(r2, &st), (int)0x80410109);
	r2 = sceNetResolverCreate("r2", 1, 0);
	st = 0x5eed;
	sceNetResolverGetError(r2, &st);
	expect("the same id created again: status 0", st, 0);

	/* several addresses: 3, then 12 capped at ten records */
	uint8_t info[384];
	memset(info, 0xee, sizeof info);
	g_fake_gai = 0;
	g_fake_count = 3;
	expect("MultipleRecords, 3 addresses: 0",
	       sceNetResolverStartNtoaMultipleRecords(r1, "three.test", info, 0, 0, 0), 0);
	expect("... count 3", (int)rec_u32(info, 320), 3);
	expect("... count4 3", (int)rec_u32(info, 324), 3);
	int recs_ok = 1;
	for (int k = 0; k < 3; k++)
		recs_ok &= rec_u32(info, 32u * k) == htonl(0xcb007109u + (uint32_t)k) &&
			all_bytes(info + 32 * k + 4, 12, 0) && rec_u32(info, 32u * k + 16) == 2 &&
			all_bytes(info + 32 * k + 20, 12, 0);
	expect("... each record: the address, 12 bytes 0, family 2, 12 bytes 0", recs_ok, 1);
	expect("... records 4 to 10 all 0", all_bytes(info + 96, 320 - 96, 0), 1);
	expect("... the reserved words after the counts 0", all_bytes(info + 328, 384 - 328, 0), 1);
	g_fake_count = 12;
	memset(info, 0xee, sizeof info);
	sceNetResolverStartNtoaMultipleRecords(r1, "twelve.test", info, 1000000, 1, 0);
	expect("12 addresses: count 10", (int)rec_u32(info, 320), 10);
	expect("... count4 10", (int)rec_u32(info, 324), 10);
	expect("... the tenth record the tenth address", rec_u32(info, 32 * 9), htonl(0xcb007109u + 9));
	g_fake_count = 1;
	memset(info, 0xee, sizeof info);
	expect("MultipleRecords, null name: EINVAL",
	       sceNetResolverStartNtoaMultipleRecords(r1, NULL, info, 0, 0, 0), (int)0x80410116);
	expect("... null info: EINVAL", sceNetResolverStartNtoaMultipleRecords(r1, "a.test", NULL, 0, 0, 0),
	       (int)0x80410116);
	expect("... id 5: EBADF", sceNetResolverStartNtoaMultipleRecords(5, "a.test", info, 0, 0, 0),
	       (int)0x80410109);
	g_fake_gai = EAI_NONAME;
	expect("... a missing name: RESOLVER_ENOHOST",
	       sceNetResolverStartNtoaMultipleRecords(r1, "nx.test", info, 0, 0, 0), (int)0x804101E6);
	sceNetResolverGetError(r1, &st);
	expect("... the status RESOLVER_ENOHOST", st, (int)0x804101E6);
	expect("... info untouched by the failures", all_bytes(info, sizeof info, 0xee), 1);
	g_fake_gai = 0;
	expect("MultipleRecords flags 1 stops", resolver3_stops(r1, 0), 7);
	expect("MultipleRecords timeout -1 stops", resolver3_stops(r1, 1), 7);

	/* the reverse lookup */
	char name[64];
	uint32_t ip = htonl(0xc0000201u);  /* 192.0.2.1 */
	memset(name, 0xee, sizeof name);
	expect("Aton: 0", sceNetResolverStartAton(r2, &ip, name, sizeof name, 0, 0, 0), 0);
	expect("... the name with its end", !strcmp(name, "host.example.test"), 1);
	expect("... the bytes after it untouched", all_bytes((uint8_t *)name + 18, sizeof name - 18, 0xee), 1);
	sceNetResolverGetError(r2, &st);
	expect("... status 0", st, 0);
	memset(name, 0xee, sizeof name);
	expect("Aton, len 18 (the name and its end): 0", sceNetResolverStartAton(r2, &ip, name, 18, 0, 0, 0), 0);
	expect("Aton, len 17 stops", resolver3_stops(r2, 4), 7);
	memset(name, 0xee, sizeof name);
	expect("Aton, null address: EINVAL", sceNetResolverStartAton(r2, NULL, name, sizeof name, 0, 0, 0),
	       (int)0x80410116);
	expect("... null name: EINVAL", sceNetResolverStartAton(r2, &ip, NULL, sizeof name, 0, 0, 0),
	       (int)0x80410116);
	expect("... len 0: EINVAL", sceNetResolverStartAton(r2, &ip, name, 0, 0, 0, 0), (int)0x80410116);
	expect("... len -1: EINVAL", sceNetResolverStartAton(r2, &ip, name, -1, 0, 0, 0), (int)0x80410116);
	expect("... id 5: EBADF", sceNetResolverStartAton(5, &ip, name, sizeof name, 0, 0, 0), (int)0x80410109);
	g_fake_gai = EAI_NONAME;
	*sceNetErrnoLoc() = 0;
	expect("... no name for the address: RESOLVER_ENOHOST",
	       sceNetResolverStartAton(r2, &ip, name, sizeof name, 0, 0, 0), (int)0x804101E6);
	expect("... errno ENOENT 2", *sceNetErrnoLoc(), 2);
	sceNetResolverGetError(r2, &st);
	expect("... the status RESOLVER_ENOHOST", st, (int)0x804101E6);
	ariel_net_resolv_conf = nodns;
	expect("... and no DNS server: RESOLVER_ENODNS",
	       sceNetResolverStartAton(r2, &ip, name, sizeof name, 0, 0, 0), (int)0x804101E1);
	ariel_net_resolv_conf = dns;
	expect("... the name untouched by the failures", all_bytes((uint8_t *)name, sizeof name, 0xee), 1);
	g_fake_gai = 0;
	expect("Aton flags 1 stops", resolver3_stops(r2, 2), 7);
	expect("Aton timeout 999999 stops", resolver3_stops(r2, 3), 7);
	g_fake_sleep_ms = 1500;
	struct timeval t0, t1;
	gettimeofday(&t0, NULL);
	int r = sceNetResolverStartAton(r2, &ip, name, sizeof name, 1000000, 0, 0);
	gettimeofday(&t1, NULL);
	long ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_usec - t0.tv_usec) / 1000;
	g_fake_sleep_ms = 0;
	expect("Aton, a 1.5 s lookup in 1 s: RESOLVER_ETIMEDOUT", r, (int)0x804101E2);
	expect("... after 1 s (900-1400 ms)", ms >= 900 && ms <= 1400, 1);

	/* the board's own lookups: /etc/hosts' localhost both ways */
	ariel_net_resolver_lookup = host;
	ariel_net_resolver_reverse = host_rev;
	ariel_net_resolv_conf = "/etc/resolv.conf";
	memset(info, 0xee, sizeof info);
	expect("host: MultipleRecords \"localhost\": 0",
	       sceNetResolverStartNtoaMultipleRecords(r1, "localhost", info, 0, 0, 0), 0);
	expect("... the first 127.0.0.1, family 2, count >= 1",
	       rec_u32(info, 0) == htonl(0x7f000001u) && rec_u32(info, 16) == 2 && (int)rec_u32(info, 320) >= 1, 1);
	ip = htonl(0x7f000001u);
	memset(name, 0, sizeof name);
	expect("host: Aton 127.0.0.1: 0", sceNetResolverStartAton(r1, &ip, name, sizeof name, 0, 0, 0), 0);
	expect("... a name starting \"localhost\"", !strncmp(name, "localhost", 9), 1);

	/* control: the address's text, which a lookup without a name required gives, must not pass */
	char text[64];
	g_checks++;
	struct sockaddr_in sa;
	memset(&sa, 0, sizeof sa);
	sa.sin_family = AF_INET;
	sa.sin_addr.s_addr = htonl(0x7f000001u);
	getnameinfo((const struct sockaddr *)&sa, sizeof sa, text, sizeof text, NULL, 0, NI_NUMERICHOST);
	if (!strncmp(text, "localhost", 9)) {
		printf("[bad] control: the numeric text of 127.0.0.1 passed the name check\n");
		g_bad++;
	} else {
		printf("[net] control (must fail): the address's text \"%s\" is not a name: seen\n", text);
	}
	sceNetResolverDestroy(r1);
	sceNetResolverDestroy(r2);
}

/* GetResult (title E): the faults of one implementation against research/libSceNetCtl-spec.md,
 * each stop seen in a fork (exit 7); 0 for a correct one */
static int result_stops(int (*fn)(int, int *), int event)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		int r = -1;
		fn(event, &r);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int result_faults(int (*fn)(int, int *))
{
	int faults = fn(1, NULL) != (int)0x80412107, r;
	for (int ev = 1; ev <= 3; ev++) {
		r = -1;
		faults += fn(ev, &r) != 0 || r != 0;
	}
	faults += result_stops(fn, 0) != 7;
	faults += result_stops(fn, 4) != 7;
	return faults;
}

/* two defective stand-ins the control runs: one that leaves the error code unwritten, one that
 * answers event 0, the type title E passes, with no source */
static int result_no_write(int event, int *result)
{
	return result ? (event >= 1 && event <= 3 ? 0 : sceNetCtlGetResult(event, result)) : (int)0x80412107;
}
static int result_any_event(int event, int *result)
{
	(void)event;
	if (!result)
		return (int)0x80412107;
	*result = 0;
	return 0;
}

/* the callback slots (research/clean-room/lot6-tests.md, 8.2). Slot 0 holds `first`, which has had its
 * event; slots 1 to 7 are free, and are free again at the end */
typedef int (*slot_call)(void (*)(int, void *), void *, int *);
enum { SLOT_LOWEST = 1, SLOT_FULL = 2, SLOT_REMOVE = 4, SLOT_EVENTS = 8 };
static int events_are(const struct ctl_seen *s, int n, int want)
{
	int same = 0;
	for (int i = 0; i < n; i++)
		same += s[i].calls == want && (!want || s[i].event == 1);       /* 1: DISCONNECTED */
	return same == n;
}
static int slot_faults(slot_call reg, const struct ctl_seen *first, struct ctl_seen *removed, int report)
{
	struct ctl_seen s[8] = { 0 }, again[3] = { 0 };         /* s[i] goes in slot i */
	const int first_calls = first->calls;
	int id, lowest = 1, full, events = 1, gone = 1;
	for (int i = 1; i < 8; i++) {
		id = -1;
		lowest &= reg(ctl_callback, &s[i], &id) == 0 && id == i;
	}
	id = 0x2b2b;
	full = reg(ctl_callback, removed, &id) == (int)0x80412103 && id == 0x2b2b;
	events &= events_are(&s[1], 7, 0);
	events &= sceNetCtlCheckCallback() == 0 && events_are(&s[1], 7, 1);
	events &= sceNetCtlCheckCallback() == 0 && events_are(&s[1], 7, 1);

	/* freed 6, 3, 5: the first freed, the lowest and the last freed are three different slots */
	static const int freed[3] = { 6, 3, 5 }, sorted[3] = { 3, 5, 6 }, outside[] = { -1, 8, INT32_MIN, INT32_MAX, 263 };
	for (int i = 0; i < 3; i++)
		gone &= sceNetCtlUnregisterCallback(freed[i]) == 0 &&
			sceNetCtlUnregisterCallback(freed[i]) == (int)0x80412104;
	for (unsigned i = 0; i < sizeof outside / sizeof *outside; i++)
		gone &= sceNetCtlUnregisterCallback(outside[i]) == (int)0x80412105;
	/* `removed` goes in and out of a slot with no check between: it must never run */
	id = -1;
	reg(ctl_callback, removed, &id);
	gone &= sceNetCtlUnregisterCallback(id) == 0;
	/* checked while its slot is still empty: a new callback there would hide a library that keeps
	 * calling the removed one (NET_CTL_MUTATION 1, libs/net_ctl.c) */
	events &= sceNetCtlCheckCallback() == 0 && removed->calls == 0;
	for (int i = 0; i < 3; i++) {
		id = -1;
		lowest &= reg(ctl_callback, &again[i], &id) == 0 && id == sorted[i];
	}
	/* new callbacks in used slots start with no event seen; the others, the removed ones too, get none */
	events &= sceNetCtlCheckCallback() == 0 && events_are(again, 3, 1) && events_are(&s[1], 7, 1);
	events &= sceNetCtlCheckCallback() == 0 && events_are(again, 3, 1) && events_are(&s[1], 7, 1);
	events &= first->calls == first_calls && removed->calls == 0;
	for (int i = 1; i < 8; i++)
		sceNetCtlUnregisterCallback(i);
	if (report) {
		expect("slots: the id is the lowest free slot", lowest, 1);
		expect("slots: a ninth callback: 0x80412103, its id untouched", full, 1);
		expect("slots: unregister, taken, empty and outside", gone, 1);
		expect("slots: one event for each callback, none twice", events, 1);
	}
	return (lowest ? 0 : SLOT_LOWEST) | (full ? 0 : SLOT_FULL) | (gone ? 0 : SLOT_REMOVE) | (events ? 0 : SLOT_EVENTS);
}
static int slot_highest(void (*cb)(int, void *), void *arg, int *id)
{
	int got[8], n = 0;
	while (n < 8 && sceNetCtlRegisterCallback(cb, arg, &got[n]) == 0)
		n++;
	if (!n)
		return (int)0x80412103;
	*id = got[n - 1];
	while (--n)
		sceNetCtlUnregisterCallback(got[n - 1]);
	return 0;
}
static int slot_writes(void (*cb)(int, void *), void *arg, int *id)
{
	int r = sceNetCtlRegisterCallback(cb, arg, id);
	if (r)
		*id = 8;
	return r;
}

/* the exit status of one sceNetCtlInit in a fork: 7 when it stops, 0 when it answers 0 */
static int init_in_fork(void)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0)
		_exit(sceNetCtlInit() ? 1 : 0);
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* sceNetCtlInit with title I's own order: Init, GetInfo(14) later, Term at its shutdown. The caller
 * ran every other function without Init first. */
static void check_net_ctl_init(void)
{
	const char *route = ariel_net_ctl_route;
	struct ctl_seen a = { 0 };
	int cid = -1;
	char info[256];
	expect("a callback registered before Init", sceNetCtlRegisterCallback(ctl_callback, &a, &cid), 0);
	expect("Init", sceNetCtlInit(), 0);
	expect("Init runs no callback", a.calls, 0);
	expect("the callback registered before Init is checked", sceNetCtlCheckCallback() == 0 && a.calls == 1, 1);
	expect("a second Init with no Term stops", init_in_fork(), 7);
	memset(info, 0x5a, sizeof info);
	expect("after Init, no link: GetInfo(14) NOT_CONNECTED", sceNetCtlGetInfo(14, info), (int)0x80412108);
	expect("... the info untouched", info[0] == 0x5a && info[255] == 0x5a, 1);
	ariel_net_ctl_route = g_route_eth;
	expect("after Init, a link: GetInfo(14)", sceNetCtlGetInfo(14, info) == 0 && !strcmp(info, "192.168.1.20"), 1);
	ariel_net_ctl_route = route;
	sceNetCtlTerm();
	expect("Init after Term answers", init_in_fork(), 0);
	expect("the callback is still registered", sceNetCtlUnregisterCallback(cid), 0);
}

/* libSceNetCtl's callbacks, state and NAT info with no link (research/libSceNetCtl-spec.md) */
static void check_net_ctl(void)
{
	int st = 7, cid = -1;
	expect("netctl state null", sceNetCtlGetState(NULL), (int)0x80412107);
	expect("netctl state", sceNetCtlGetState(&st), 0);
	expect("netctl state: disconnected", st, 0);

	/* title C's shape: one callback with its object, then a worker that checks */
	struct ctl_seen a = { 0 }, b = { 0 };
	expect("register null func", sceNetCtlRegisterCallback(NULL, &a, &cid), (int)0x80412107);
	expect("register null id", sceNetCtlRegisterCallback(ctl_callback, &a, NULL), (int)0x80412107);
	expect("register", sceNetCtlRegisterCallback(ctl_callback, &a, &cid), 0);
	expect("first id is slot 0", cid, 0);
	a.cid = cid;
	expect("nothing runs at register", a.calls, 0);
	expect("check", sceNetCtlCheckCallback(), 0);
	expect("first check: one event", a.calls, 1);
	expect("the event is DISCONNECTED", a.event, 1);
	expect("GetState from inside the callback", a.state_result, 0);
	expect("which says disconnected", a.state, 0);
	expect("second check", sceNetCtlCheckCallback(), 0);
	expect("no change, no second event", a.calls, 1);

	/* the callback slots; `b` is a callback removed before its first event */
	expect("slots: no rule broken", slot_faults(sceNetCtlRegisterCallback, &a, &b, 1), 0);
	expect("slots: the removed callback never ran", b.calls, 0);
	expect("control (the highest free slot): seen", slot_faults(slot_highest, &a, &b, 0) & SLOT_LOWEST, SLOT_LOWEST);
	expect("control (the id written on a refusal): seen", slot_faults(slot_writes, &a, &b, 0), SLOT_FULL);
	ctl_callback(1, &b);                    /* one event too many */
	expect("control (a counter one event ahead): seen", events_are(&b, 1, 0), 0);

	/* a callback that unregisters itself from inside the check */
	struct ctl_seen c = { .unregister_self = 1 };
	for (int i = 1; i < 8; i++)
		sceNetCtlUnregisterCallback(i);
	expect("register the self-removing one", sceNetCtlRegisterCallback(ctl_callback, &c, &c.cid), 0);
	sceNetCtlCheckCallback();
	expect("it ran once", c.calls, 1);
	expect("and unregistered itself", c.unregister_result, 0);
	expect("its slot is free", sceNetCtlUnregisterCallback(c.cid), (int)0x80412104);

	/* NAT info: 16 bytes, the size word checked, then no link */
	struct { uint32_t size; int32_t stun, nat; uint32_t mapped; } nat = { 16, 5, 6, 7 };
	expect("nat null", sceNetCtlGetNatInfo(NULL), (int)0x80412107);
	nat.size = 12;
	expect("nat size 12", sceNetCtlGetNatInfo(&nat), (int)0x80412111);
	nat.size = 16;
	expect("nat: not connected", sceNetCtlGetNatInfo(&nat), (int)0x80412108);
	expect("nat untouched", nat.stun == 5 && nat.nat == 6 && nat.mapped == 7, 1);

	/* GetResult (title E): events 1 to 3 carry no error, 0 written; a null code INVALID_ADDR before
	 * the event is read; another event type stops (AnyPS5 Export.cpp:1161-1169) */
	int res = -1;
	expect("result null", sceNetCtlGetResult(1, NULL), (int)0x80412107);
	expect("result null, event 0: INVALID_ADDR first", sceNetCtlGetResult(0, NULL), (int)0x80412107);
	expect("result of DISCONNECTED", sceNetCtlGetResult(1, &res), 0);
	expect("its error code 0 written", res, 0);
	res = -1;
	expect("result of event 2", sceNetCtlGetResult(2, &res) == 0 && res == 0, 1);
	res = -1;
	expect("result of IPOBTAINED", sceNetCtlGetResult(3, &res) == 0 && res == 0, 1);
	expect("result of event 0 (title E's) stops", result_stops(sceNetCtlGetResult, 0), 7);
	expect("result of event 4 stops", result_stops(sceNetCtlGetResult, 4), 7);
	expect("result of event -1 stops", result_stops(sceNetCtlGetResult, -1), 7);
	expect("control: result of event 1 in a fork does not stop", result_stops(sceNetCtlGetResult, 1), 0);
	expect("GetResult: no fault", result_faults(sceNetCtlGetResult), 0);
	/* control: the same checks run on two defective implementations must see them */
	g_checks++;
	int f1 = result_faults(result_no_write), f2 = result_faults(result_any_event);
	if (!f1 || !f2) {
		printf("[bad] control: a defective GetResult went unseen (%d, %d faults)\n", f1, f2);
		g_bad++;
	} else {
		printf("[net] control (must fail): GetResult unwritten %d fault(s), event 0 answered %d fault(s): seen\n",
		       f1, f2);
	}

	/* Term is a no-op: the callbacks stay */
	sceNetCtlTerm();
	expect("after Term, slot 0 is still registered", sceNetCtlUnregisterCallback(0), 0);
	expect("and the state still answers", sceNetCtlGetState(&st), 0);

	/* control: the "one event per change" check must see a callback run twice */
	g_checks++;
	struct ctl_seen d = { 0 };
	int dcid = -1;
	sceNetCtlRegisterCallback(ctl_callback, &d, &dcid);
	sceNetCtlCheckCallback();
	ctl_callback(1, &d);            /* the defect: a second delivery of the same event */
	if (d.calls == 1) {
		printf("[bad] control: a second delivery went unseen\n");
		g_bad++;
	} else {
		printf("[net] control (must fail): a second delivery gives %d calls, not 1: seen\n", d.calls);
	}
	sceNetCtlUnregisterCallback(dcid);

	check_net_ctl_init();
}

/* a fake /sys/class/net entry: type, ifindex, address, and the "device" / "wireless" entries */
static void fake_if(const char *root, const char *name, const char *type, int index, const char *addr,
		    int device, int wireless)
{
	char path[256];
	snprintf(path, sizeof path, "%s/%s", root, name);
	mkdir(path, 0755);
	const char *files[3] = { "type", "ifindex", "address" };
	char idx[16];
	snprintf(idx, sizeof idx, "%d", index);
	const char *vals[3] = { type, idx, addr };
	for (int i = 0; i < 3; i++) {
		snprintf(path, sizeof path, "%s/%s/%s", root, name, files[i]);
		FILE *f = fopen(path, "w");
		fprintf(f, "%s\n", vals[i]);
		fclose(f);
	}
	if (device) {
		snprintf(path, sizeof path, "%s/%s/device", root, name);
		mkdir(path, 0755);
	}
	if (wireless) {
		snprintf(path, sizeof path, "%s/%s/phy80211", root, name);
		mkdir(path, 0755);
	}
}

/* the board's wired adapter among bridges, wireless, a non-Ethernet link and a bad address */
static void check_host_mac(void)
{
	char root[] = "/tmp/ariel-test-net-XXXXXX";
	if (!mkdtemp(root)) {
		expect("mkdtemp", 0, 1);
		return;
	}
	uint8_t mac[6] = { 0 };
	char name[32] = "";
	expect("an empty tree: no wired adapter", ariel_net_host_mac(root, mac, name, sizeof name), -1);
	fake_if(root, "lo", "772", 1, "00:00:00:00:00:00", 0, 0);
	fake_if(root, "docker0", "1", 2, "02:42:00:00:00:01", 0, 0);      /* a bridge: no device */
	fake_if(root, "wlan0", "1", 3, "10:20:30:40:50:60", 1, 1);        /* wireless */
	fake_if(root, "ib0", "32", 4, "aa:bb:cc:dd:ee:ff", 1, 0);         /* not Ethernet */
	/* control: only those, the check must see no adapter */
	g_checks++;
	if (ariel_net_host_mac(root, mac, name, sizeof name) == 0) {
		printf("[bad] control: a bridge, a wireless or a non-Ethernet link was taken (%s)\n", name);
		g_bad++;
	} else {
		printf("[net] control (must fail): bridge, wireless and non-Ethernet links give no address: seen\n");
	}
	fake_if(root, "enp9s0", "1", 6, "0a:1b:2c:3d:4e:5f", 1, 0);
	fake_if(root, "enp3s0", "1", 5, "00:11:22:33:44:55", 1, 0);       /* the lowest ifindex */
	fake_if(root, "enp1s0", "1", 4, "00:11:22:33:44", 1, 0);          /* five bytes: skipped */
	expect("a wired adapter found", ariel_net_host_mac(root, mac, name, sizeof name), 0);
	expect("... the lowest ifindex (enp3s0)", strcmp(name, "enp3s0"), 0);
	expect("... its six bytes", memcmp(mac, "\x00\x11\x22\x33\x44\x55", 6), 0);
	char cmd[64];
	snprintf(cmd, sizeof cmd, "rm -rf %s", root);
	if (system(cmd))
		printf("[net] note: %s left behind\n", root);
}

/* ---- libSceNet sockets on the kernel's (research/libSceNet-spec/sockets-resolver.md, "Sockets") ---- */
int *sceNetErrnoLoc(void);
int sceNetSocket(const char *name, int family, int type, int protocol);
int sceNetSocketClose(int s);
int sceNetConnect(int s, const void *addr, uint32_t addrlen);
int64_t sceNetSend(int s, const void *buf, size_t len, int flags);
int64_t sceNetRecv(int s, void *buf, size_t len, int flags);
int sceNetSetsockopt(int s, int level, int optname, const void *optval, uint32_t optlen);
int ariel_socket(int family, int type, int protocol);
int ariel_bind(int d, const void *addr, uint32_t len);
int ariel_listen(int d, int backlog);
int ariel_accept(int d, void *addr, uint32_t *len);
int ariel_connect(int d, const void *addr, uint32_t len);
int ariel_getsockname(int d, void *addr, uint32_t *len);
int ariel_getsockopt(int d, int level, int name, void *val, uint32_t *len);
int64_t ariel_send(int d, const void *buf, size_t n, int flags);
int64_t ariel_recv(int d, void *buf, size_t n, int flags);
int ariel_close(int d);

/* a FreeBSD sockaddr_in: {len 16, family 2, port, address}, both in network order */
static void bsd_in(uint8_t a[16], const uint8_t ip[4], uint16_t port_be)
{
	memset(a, 0, 16);
	a[0] = 16;
	a[1] = 2;
	memcpy(a + 2, &port_be, 2);
	memcpy(a + 4, ip, 4);
}

/* the exit status of one call in a fork: 7 when it stops the run */
static int stops(int which)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (which == 0)
			sceNetSocket("unix", 1, 1, 0);
		else
			sceNetSocket("cloexec", 2, 1 | 0x10000000, 0);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static long ms_since(const struct timespec *t0)
{
	struct timespec t1;
	clock_gettime(CLOCK_MONOTONIC, &t1);
	return (t1.tv_sec - t0->tv_sec) * 1000 + (t1.tv_nsec - t0->tv_nsec) / 1000000;
}

/* the exit status of a connect in a fork: 7 when it stops the run */
static int connect_stops(int s, const uint8_t *addr)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceNetConnect(s, addr, 16);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the connect timeout, SOL_SOCKET 0x1109 (net.c; AnyPS5 2f9ad54 note :89, measured on a PS5).
 * live: the address of a listener that accepts. A connect that never completes: a loopback
 * listener with backlog 0 whose accept queue is full (Linux drops the SYN; the client retries
 * for seconds). */
static void check_connect_timeout(const uint8_t *live)
{
	static const uint8_t lo[4] = { 127, 0, 0, 1 };
	uint8_t full[16];
	uint32_t fl = 16;

	int t = sceNetSocket("timeout", 2, 1, 0);
	*sceNetErrnoLoc() = 0;
	expect("0x1109 in 2 bytes: EINVAL", sceNetSetsockopt(t, 0xffff, 0x1109, &(int){ 1000 }, 2),
	       (int)0x80410116);
	expect("errno cell 22", *sceNetErrnoLoc(), 22);
	expect("0x1109 null: EINVAL", sceNetSetsockopt(t, 0xffff, 0x1109, NULL, 4), (int)0x80410116);
	expect("0x1109 -1: EINVAL", sceNetSetsockopt(t, 0xffff, 0x1109, &(int){ -1 }, 4), (int)0x80410116);
	int f = open("/dev/null", O_RDONLY);
	expect("0x1109 on a file: ENOTSOCK", sceNetSetsockopt(f, 0xffff, 0x1109, &(int){ 1000 }, 4),
	       (int)0x80410126);
	close(f);
	expect("0x1109 on a closed descriptor: EBADF",
	       sceNetSetsockopt(f, 0xffff, 0x1109, &(int){ 1000 }, 4), (int)0x80410109);

	/* in time: a listener that accepts, 1 s */
	expect("0x1109 1 s", sceNetSetsockopt(t, 0xffff, 0x1109, &(int){ 1000000 }, 4), 0);
	expect("connect within 1 s", sceNetConnect(t, live, 16), 0);
	ariel_close(t);
	t = sceNetSocket("no limit", 2, 1, 0);
	expect("0x1109 0 = no limit", sceNetSetsockopt(t, 0xffff, 0x1109, &(int){ 0 }, 4), 0);
	expect("connect with no limit", sceNetConnect(t, live, 16), 0);
	ariel_close(t);

	/* a listener that never completes a connection: fill its queue */
	int fd = ariel_socket(2, 1, 0);
	bsd_in(full, lo, 0);
	expect("full listener bind", ariel_bind(fd, full, 16), 0);
	expect("full listener listen 0", ariel_listen(fd, 0), 0);
	expect("full listener name", ariel_getsockname(fd, full, &fl), 0);
	struct sockaddr_in fs = { .sin_family = AF_INET };
	memcpy(&fs.sin_port, full + 2, 2);
	memcpy(&fs.sin_addr, lo, 4);
	int filler[8], nfill = 0, hangs = 0;
	while (nfill < 8 && !hangs) {
		int h = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
		filler[nfill++] = h;
		if (connect(h, (struct sockaddr *)&fs, sizeof fs) && errno == EINPROGRESS) {
			struct pollfd p = { .fd = h, .events = POLLOUT };
			hangs = poll(&p, 1, 100) == 0;
		}
	}
	printf("[net] the backlog-0 listener stops completing after %d connections\n", nfill - 1);
	expect("a connection that does not complete was made", hangs, 1);

	t = sceNetSocket("expires", 2, 1, 0);
	expect("0x1109 200 ms", sceNetSetsockopt(t, 0xffff, 0x1109, &(int){ 200000 }, 4), 0);
	struct timespec t0;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	*sceNetErrnoLoc() = 0;
	expect("the time runs out: EAGAIN 0x80410123", sceNetConnect(t, full, 16), (int)0x80410123);
	long waited = ms_since(&t0);
	printf("[net] the 0x1109 200 ms connect timeout waited %ld ms\n", waited);
	expect("waited 180-1000 ms", waited >= 180 && waited <= 1000, 1);
	expect("errno cell 35", *sceNetErrnoLoc(), 35);
	int so = -1;
	uint32_t sl = 4;
	expect("SO_ERROR 0 after it", ariel_getsockopt(t, 0xffff, 0x1007, &so, &sl) == 0 && so == 0, 1);
	expect("the socket is still blocking", fcntl(t, F_GETFL) & O_NONBLOCK, 0);
	clock_gettime(CLOCK_MONOTONIC, &t0);
	expect("the next connect: EADDRINUSE 0x80410130", sceNetConnect(t, full, 16), (int)0x80410130);
	expect("errno cell 48", *sceNetErrnoLoc(), 48);
	expect("... at once (under 100 ms)", ms_since(&t0) < 100, 1);
	expect("a connect after that stops the run", connect_stops(t, full), 7);

	/* the state belongs to that socket: a new one on the same descriptor connects */
	int old = t;
	ariel_close(t);
	t = sceNetSocket("reused", 2, 1, 0);
	printf("[net] the new socket's descriptor %d, the expired one's %d\n", t, old);
	expect("same descriptor again", t, old);
	expect("a reused descriptor starts clean: connect", sceNetConnect(t, live, 16), 0);
	ariel_close(t);

	/* non-blocking: no wait, the kernel's EINPROGRESS 36 (0x80410124), not EAGAIN */
	t = sceNetSocket("nbio", 2, 1, 0);
	expect("0x1109 200 ms (non-blocking)", sceNetSetsockopt(t, 0xffff, 0x1109, &(int){ 200000 }, 4), 0);
	expect("non-blocking on", sceNetSetsockopt(t, 0xffff, 0x1200, &(int){ 1 }, 4), 0);
	expect("non-blocking connect: EINPROGRESS", sceNetConnect(t, full, 16), (int)0x80410124);
	ariel_close(t);
	for (int i = 0; i < nfill; i++)
		close(filler[i]);
	ariel_close(fd);
}

static void check_net_sockets(void)
{
	static const uint8_t lo[4] = { 127, 0, 0, 1 }, far[4] = { 192, 0, 2, 1 };
	uint8_t a[16];
	uint32_t al = 16;

	/* a listener made with libkernel's calls, port 0 */
	int l = ariel_socket(2, 1, 0);
	bsd_in(a, lo, 0);
	expect("listener bind", ariel_bind(l, a, 16), 0);
	expect("listener listen", ariel_listen(l, 4), 0);
	expect("listener name", ariel_getsockname(l, a, &al), 0);

	int s = sceNetSocket("client", 2, 1, 0);
	expect("sceNetSocket: a descriptor", s >= 0, 1);
	expect("TCP_NODELAY", sceNetSetsockopt(s, 6, 1, &(int){ 1 }, 4), 0);
	expect("connect to the loopback listener", sceNetConnect(s, a, 16), 0);
	int c = ariel_accept(l, NULL, NULL);
	expect("accepted", c >= 0, 1);
	char buf[8] = { 0 };
	expect("sceNetSend 4", sceNetSend(s, "ping", 4, 0), 4);
	expect("libkernel recv of it", ariel_recv(c, buf, sizeof buf, 0), 4);
	expect("bytes", memcmp(buf, "ping", 4), 0);
	expect("libkernel send back", ariel_send(c, "pong", 4, 0), 4);
	memset(buf, 0, sizeof buf);
	expect("sceNetRecv 4", sceNetRecv(s, buf, sizeof buf, 0), 4);
	expect("bytes back", memcmp(buf, "pong", 4), 0);

	/* the console's non-blocking switch (0x1200), then an empty receive: EAGAIN 35 */
	expect("non-blocking on", sceNetSetsockopt(s, 0xffff, 0x1200, &(int){ 1 }, 4), 0);
	*sceNetErrnoLoc() = 0;
	expect("empty receive EAGAIN", sceNetRecv(s, buf, sizeof buf, 0), (int)0x80410123);
	expect("errno cell 35", *sceNetErrnoLoc(), 35);
	expect("libkernel errno 35 too", ariel_thread()->errno_bsd, 35);

	/* the library's microsecond timeouts (0x1105 send, 0x1106 receive, an int) land as
	 * libkernel's SO_SNDTIMEO 0x1005 / SO_RCVTIMEO 0x1006 timevals (AnyPS5 Export.cpp:604-608,
	 * GuestSceNet.cpp:1070-1085). Values in whole 20 ms so Linux's jiffies (HZ 100, 250, 1000)
	 * read them back exactly. */
	int64_t tv[2] = { -1, -1 };
	uint32_t tl = 16;
	expect("0x1106 100 ms", sceNetSetsockopt(s, 0xffff, 0x1106, &(int){ 100000 }, 4), 0);
	expect("0x1105 2.5 s", sceNetSetsockopt(s, 0xffff, 0x1105, &(int){ 2500000 }, 4), 0);
	expect("SO_RCVTIMEO reads {0, 100000}", ariel_getsockopt(s, 0xffff, 0x1006, tv, &tl) == 0 &&
	       tl == 16 && tv[0] == 0 && tv[1] == 100000, 1);
	expect("SO_SNDTIMEO reads {2, 500000}", ariel_getsockopt(s, 0xffff, 0x1005, tv, &tl) == 0 &&
	       tl == 16 && tv[0] == 2 && tv[1] == 500000, 1);
	*sceNetErrnoLoc() = 0;
	expect("0x1106 in 2 bytes: EINVAL", sceNetSetsockopt(s, 0xffff, 0x1106, &(int){ 40000 }, 2),
	       (int)0x80410116);
	expect("errno cell 22", *sceNetErrnoLoc(), 22);
	expect("0x1106 null: EINVAL", sceNetSetsockopt(s, 0xffff, 0x1106, NULL, 4), (int)0x80410116);
	expect("0x1105 -1: EINVAL", sceNetSetsockopt(s, 0xffff, 0x1105, &(int){ -1 }, 4),
	       (int)0x80410116);
	expect("the refused calls left SO_RCVTIMEO",
	       ariel_getsockopt(s, 0xffff, 0x1006, tv, &tl) == 0 &&
	       tv[0] == 0 && tv[1] == 100000, 1);
	expect("the refused calls left SO_SNDTIMEO",
	       ariel_getsockopt(s, 0xffff, 0x1005, tv, &tl) == 0 &&
	       tv[0] == 2 && tv[1] == 500000, 1);
	/* the receive timeout at work: blocking again, nothing to read, EAGAIN after about 100 ms */
	expect("non-blocking off", sceNetSetsockopt(s, 0xffff, 0x1200, &(int){ 0 }, 4), 0);
	struct timespec t0, t1;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	expect("blocking receive times out: EAGAIN", sceNetRecv(s, buf, sizeof buf, 0),
	       (int)0x80410123);
	clock_gettime(CLOCK_MONOTONIC, &t1);
	long waited = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000;
	printf("[net] the 0x1106 100 ms receive timeout waited %ld ms\n", waited);
	expect("waited 80-600 ms", waited >= 80 && waited <= 600, 1);
	expect("0x1106 0 = none", sceNetSetsockopt(s, 0xffff, 0x1106, &(int){ 0 }, 4), 0);
	expect("SO_RCVTIMEO reads {0, 0}", ariel_getsockopt(s, 0xffff, 0x1006, tv, &tl) == 0 &&
	       tv[0] == 0 && tv[1] == 0, 1);
	expect("0x1105 0 = none", sceNetSetsockopt(s, 0xffff, 0x1105, &(int){ 0 }, 4), 0);
	expect("non-blocking on again", sceNetSetsockopt(s, 0xffff, 0x1200, &(int){ 1 }, 4), 0);

	check_connect_timeout(a);

	/* past loopback: the board's network (sdk/PROPOSAL-net.md step 2). A UDP connect to
	 * 192.0.2.1 (TEST-NET-1, no packet sent) answers as the host does: 0 with a default route,
	 * ENETUNREACH 0x80410133 / errno 51 without one */
	int hd = socket(AF_INET, SOCK_DGRAM, 0);
	struct sockaddr_in hs = { .sin_family = AF_INET, .sin_port = htons(9) };
	memcpy(&hs.sin_addr, far, 4);
	int host_errno = connect(hd, (struct sockaddr *)&hs, sizeof hs) ? errno : 0;
	close(hd);
	printf("[net] the host's UDP connect to 192.0.2.1: %s\n", host_errno ? strerror(host_errno) : "0");
	int u = sceNetSocket("far", 2, 2, 0);
	bsd_in(a, far, htons(9));
	*sceNetErrnoLoc() = 0;
	int far_answer = sceNetConnect(u, a, 16);
	if (host_errno == ENETUNREACH) {
		expect("no default route: connect past loopback ENETUNREACH", far_answer, (int)0x80410133);
		expect("errno cell 51", *sceNetErrnoLoc(), 51);
	} else {
		expect("connect past loopback: the host's 0", far_answer, host_errno == 0 ? 0 : -1);
	}
	/* an address too short for its family: EINVAL 22, base | errno */
	expect("connect with 8 bytes: 0x80410116", sceNetConnect(u, a, 8), (int)0x80410116);
	expect("errno cell 22", *sceNetErrnoLoc(), 22);

	/* refusals before a descriptor is made */
	expect("family 99", sceNetSocket("x", 99, 1, 0), (int)0x8041012F);
	expect("errno cell 47", *sceNetErrnoLoc(), 47);
	expect("type 5 (seqpacket)", sceNetSocket("x", 2, 5, 0), (int)0x8041012B);
	expect("AF_UNIX stops", stops(0), 7);
	expect("a type with flag bits stops", stops(1), 7);

	/* one descriptor table: each library closes the other's socket */
	expect("sceNetSocketClose of libkernel's socket", sceNetSocketClose(c), 0);
	expect("libkernel close of sceNetSocket's", ariel_close(u), 0);
	expect("closed twice EBADF", sceNetSocketClose(c), (int)0x80410109);
	int f = open("/dev/null", O_RDONLY);
	expect("a file is not a socket: EBADF", sceNetSocketClose(f), (int)0x80410109);
	close(f);
	expect("close the client", sceNetSocketClose(s), 0);
	ariel_close(l);

	/* control: libkernel's own answer (-1, errno 22) must not pass the check above */
	int k = ariel_socket(2, 1, 0);
	int kernel_answer = ariel_connect(k, a, 8);
	ariel_close(k);
	g_checks++;
	if (kernel_answer == (int)0x80410116) {
		printf("[bad] control: libkernel's answer passed libSceNet's check\n");
		g_bad++;
	} else {
		printf("[net] control (must fail): without the error base the connect answers %d: seen\n",
		       kernel_answer);
	}
}

/* ---- class B, step 1: the rest of the socket calls and the address text
 * (research/libSceNet-spec/class-b-steps-1-3.md, "Class B, step 1") ---- */
int sceNetBind(int s, const void *addr, uint32_t addrlen);
int sceNetListen(int s, int backlog);
int sceNetAccept(int s, void *addr, uint32_t *addrlen);
int sceNetGetsockname(int s, void *addr, uint32_t *addrlen);
int sceNetGetsockopt(int s, int level, int optname, void *optval, uint32_t *optlen);
int64_t sceNetSendto(int s, const void *buf, size_t len, int flags, const void *to, uint32_t tolen);
int64_t sceNetRecvfrom(int s, void *buf, size_t len, int flags, void *from, uint32_t *fromlen);
int sceNetInetPton(int af, const char *src, void *dst);
const char *sceNetInetNtop(int af, const void *src, char *dst, uint32_t size);

/* the exit status of an IPv6 sceNetInetPton into a null destination, in a fork */
static int pton6_null_stops(void)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceNetInetPton(28, "::1", NULL);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the exit status of libkernel's getsockopt of 0x1106, in a fork: 7 when it stops */
static int kernel_getsockopt_stops(int s)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		int v;
		uint32_t l = 4;
		ariel_getsockopt(s, 0xffff, 0x1106, &v, &l);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void control(const char *what, int defect_seen)
{
	g_checks++;
	if (!defect_seen) {
		printf("[bad] control: %s\n", what);
		g_bad++;
	} else {
		printf("[net] control (must differ): %s: seen\n", what);
	}
}

/* ---- address text (research/clean-room/lot5.md section 2), also alone: `test_net text` ----
 * The oracle is the host's inet_pton on the plain address; the addresses are RFC 5737's and RFC 3849's
 * documentation ranges. */
#define TEXT_INK   0xC7       /* fills a destination: in no address used below */
#define TEXT_ERRNO 71         /* in both errno cells before a call: no code of these calls */

static int text_cells_are(int err)
{
	return ariel_thread()->errno_net == err && ariel_thread()->errno_bsd == err;
}

static void text_cells_set(void)
{
	ariel_thread()->errno_net = ariel_thread()->errno_bsd = TEXT_ERRNO;
}

/* one conversion against the plain address it must equal (NULL: not an address): the answer, the
 * destination with the byte after it, and the errno cells */
static void text_reads(const char *what, int af, const char *text, const char *plain)
{
	uint8_t got[17], want[17];
	size_t n = af == 28 ? 16 : 4;
	memset(got, TEXT_INK, sizeof got);
	memset(want, TEXT_INK, sizeof want);
	if (plain && inet_pton(af == 28 ? AF_INET6 : AF_INET, plain, want) != 1)
		expect("text: the test's own address is one", 0, 1);
	text_cells_set();
	int r = sceNetInetPton(af, text, got);
	char line[128];
	snprintf(line, sizeof line, "text: %s: answer", what);
	expect(line, r, plain != NULL);
	snprintf(line, sizeof line, "text: %s: %zu bytes, no more", what, plain ? n : 0);
	expect(line, memcmp(got, want, sizeof got), 0);
	snprintf(line, sizeof line, "text: %s: errno left alone", what);
	expect(line, text_cells_are(TEXT_ERRNO), 1);
}

/* the text of an address: exactly its size is enough, one less is refused with nothing written */
static void text_writes(int af, const char *text)
{
	uint8_t addr[16];
	char out[64], ink[64], line[128];
	uint32_t need = (uint32_t)strlen(text) + 1;
	inet_pton(af == 28 ? AF_INET6 : AF_INET, text, addr);
	memset(ink, TEXT_INK, sizeof ink);
	memcpy(out, ink, sizeof out);
	text_cells_set();
	snprintf(line, sizeof line, "text: ntop %s in %u bytes", text, need);
	expect(line, sceNetInetNtop(af, addr, out, need) == out && !strcmp(out, text) &&
	       !memcmp(out + need, ink, sizeof out - need) && text_cells_are(TEXT_ERRNO), 1);
	memcpy(out, ink, sizeof out);
	snprintf(line, sizeof line, "text: ntop %s one byte short: ENOSPC", text);
	expect(line, sceNetInetNtop(af, addr, out, need - 1) == NULL && text_cells_are(28), 1);
	snprintf(line, sizeof line, "text: ntop %s one byte short: buffer kept", text);
	expect(line, memcmp(out, ink, sizeof out), 0);
}

static void check_net_text(void)
{
	/* the six bytes that end dotted text, most with something after them */
	static const struct { const char *what, *text; } k_end[] = {
		{ "ended by a space", "203.0.113.9 and more" }, { "ended by TAB", "203.0.113.9\t" },
		{ "ended by LF", "203.0.113.9\n.77" }, { "ended by VT", "203.0.113.9\v8" },
		{ "ended by FF", "203.0.113.9\f\xA0" }, { "ended by CR", "203.0.113.9\r\n" },
	};
	for (size_t i = 0; i < sizeof k_end / sizeof k_end[0]; i++)
		text_reads(k_end[i].what, 2, k_end[i].text, "203.0.113.9");
	text_reads("plain", 2, "198.51.100.23", "198.51.100.23");
	text_reads("the lowest", 2, "0.0.0.0", "0.0.0.0");
	text_reads("the highest", 2, "255.255.255.255", "255.255.255.255");

	static const struct { const char *what, *text; } k_not[] = {
		{ "a space before", " 203.0.113.9" }, { "a TAB before", "\t203.0.113.9" },
		{ "a VT before", "\v203.0.113.9" }, { "0x01 after", "203.0.113.9\x01" },
		{ "0xA0 after", "203.0.113.9\xA0" }, { "a letter after", "203.0.113.9z" },
		{ "three parts", "203.0.113" }, { "five parts", "203.0.113.9.4" }, { "a part of 256", "203.0.256.9" },
		{ "a zero-led part", "203.0.113.09" }, { "a doubled zero", "203.00.113.9" },
		{ "an empty part", "203..113.9" }, { "a dot at the end", "203.0.113.9." }, { "hexadecimal", "0xcb.0.113.9" },
		{ "a space inside", "203.0. 113.9" }, { "nothing", "" }, { "only a space", " " },
		{ "longer than any address", "203.0.113.9000000000000000000000000000000000000000000000000000" },
		{ "IPv6 text", "2001:db8::a7" },
	};
	for (size_t i = 0; i < sizeof k_not / sizeof k_not[0]; i++)
		text_reads(k_not[i].what, 2, k_not[i].text, NULL);

	static const struct { const char *what, *text, *plain; } k_six[] = {
		{ "v6 compressed", "2001:db8::a7", "2001:db8:0:0:0:0:0:a7" },
		{ "v6 in full", "2001:DB8:10:20:30:40:50:60", "2001:db8:10:20:30:40:50:60" },
		{ "v6 all zero", "::", "0:0:0:0:0:0:0:0" },
		{ "v6 dotted tail", "64:ff9b::198.51.100.23", "64:ff9b::c633:6417" },
		{ "v6 dotted tail then FF", "64:ff9b::198.51.100.23\fx", "64:ff9b::c633:6417" },
		{ "v6 dotted tail then a space", "2001:db8:1:2:3:4:198.51.100.23 ::", "2001:db8:1:2:3:4:c633:6417" },
		{ "v6 the longest text", "2001:0db8:ffff:ffff:ffff:ffff:255.255.255.255",
		  "2001:db8:ffff:ffff:ffff:ffff:ffff:ffff" },
		{ "v6 zero-led tail", "64:ff9b::198.51.100.023", NULL },
		{ "v6 hexadecimal then a space", "2001:db8::a7 ", NULL },
		{ "v6 hexadecimal then LF", "2001:db8::a7\n", NULL },
		{ "v6 hexadecimal, a space, a dot", "2001:db8::a7 1.2", NULL },
		{ "v6 a space before", " 2001:db8::a7", NULL },
		{ "v6 two gaps", "2001::db8::a7", NULL }, { "v6 nine groups", "1:2:3:4:5:6:7:8:9", NULL },
		{ "v6 seven groups", "1:2:3:4:5:6:7", NULL }, { "v6 five digits", "2001:db8::10000", NULL },
		{ "v6 not hexadecimal", "2001:db8::g", NULL }, { "v6 IPv4 text", "198.51.100.23", NULL },
		{ "v6 nothing", "", NULL },
	};
	for (size_t i = 0; i < sizeof k_six / sizeof k_six[0]; i++)
		text_reads(k_six[i].what, 28, k_six[i].text, k_six[i].plain);

	/* a null destination, and the errors */
	uint8_t addr[16] = { 0 };
	char out[64];
	memset(out, TEXT_INK, sizeof out);
	expect("text: IPv4 into null: 1", sceNetInetPton(2, "203.0.113.9", NULL), 1);
	expect("text: no IPv4 address into null: 0", sceNetInetPton(2, "203.0.113", NULL), 0);
	expect("text: no IPv6 address into null: 0 (Ariel's reading)", sceNetInetPton(28, "2001:db8", NULL), 0);
	expect("text: IPv6 into null stops", pton6_null_stops(), 7);
	text_cells_set();
	expect("text: pton null text: EINVAL", sceNetInetPton(2, NULL, addr) == (int)0x80410116 && text_cells_are(22), 1);
	text_cells_set();
	expect("text: pton family 10 (the host's IPv6): EAFNOSUPPORT",
	       sceNetInetPton(10, "2001:db8::a7", addr) == (int)0x8041012F && text_cells_are(47), 1);
	text_cells_set();
	expect("text: ntop null address: EINVAL", !sceNetInetNtop(2, NULL, out, sizeof out) && text_cells_are(22), 1);
	text_cells_set();
	expect("text: ntop null buffer: EINVAL", !sceNetInetNtop(28, addr, NULL, sizeof out) && text_cells_are(22), 1);
	text_cells_set();
	expect("text: ntop family 10: EAFNOSUPPORT", !sceNetInetNtop(10, addr, out, sizeof out) && text_cells_are(47), 1);
	text_cells_set();
	expect("text: ntop size 0: ENOSPC", !sceNetInetNtop(28, addr, out, 0) && text_cells_are(28), 1);
	int kept = 1;
	for (size_t i = 0; i < sizeof out; i++)
		kept &= (uint8_t)out[i] == TEXT_INK;
	expect("text: a refused ntop leaves the buffer", kept, 1);

	static const char *const k_canon[] = { "2001:db8::a7", "2001:db8:10:20:30:40:50:60", "::",
					       "2001:db8:0:1:1:1:1:1", "::ffff:198.51.100.23" };
	text_writes(2, "198.51.100.23");
	text_writes(2, "0.0.0.0");
	for (size_t i = 0; i < sizeof k_canon / sizeof k_canon[0]; i++)
		text_writes(28, k_canon[i]);

	/* there and back: a 32-bit xorshift run, some of the IPv6 groups cleared so that gaps appear */
	uint32_t x = 20261222;
	int lost = 0;
	for (int i = 0; i < 600; i++) {
		uint8_t from[16], back[16];
		for (int b = 0; b < 16; b++) {
			x ^= x << 13, x ^= x >> 17, x ^= x << 5;
			from[b] = (uint8_t)(x >> 11);
		}
		for (int g = 0; g < 8; g++)
			if (i >> g & 1)
				from[2 * g] = from[2 * g + 1] = 0;
		for (int six = 0; six < 2; six++) {
			memset(back, TEXT_INK, sizeof back);
			if (!sceNetInetNtop(six ? 28 : 2, from, out, sizeof out) ||
			    sceNetInetPton(six ? 28 : 2, out, back) != 1 || memcmp(from, back, six ? 16 : 4))
				lost++;
		}
	}
	expect("text: 1200 addresses there and back", lost, 0);

	struct in_addr host;
	control("the host's inet_pton refuses \"203.0.113.9 and more\", which the library takes",
		inet_pton(AF_INET, k_end[0].text, &host) == 0);
}

static void check_net_b1(void)
{
	static const uint8_t lo[4] = { 127, 0, 0, 1 };
	uint8_t a[16], b[16];
	uint32_t al = 16, bl = 16;

	/* a stream listener made with the library's calls */
	int l = sceNetSocket("b1 listener", 2, 1, 0);
	bsd_in(a, lo, 0);
	expect("sceNetBind", sceNetBind(l, a, 16), 0);
	*sceNetErrnoLoc() = 0;
	expect("bound twice: EINVAL", sceNetBind(l, a, 16), (int)0x80410116);
	expect("errno cell 22", *sceNetErrnoLoc(), 22);
	expect("sceNetGetsockname with a null address: EINVAL", sceNetGetsockname(l, NULL, &al),
	       (int)0x80410116);
	expect("sceNetGetsockname with a null length: EINVAL", sceNetGetsockname(l, a, NULL),
	       (int)0x80410116);
	memset(a, 0, sizeof a);
	expect("sceNetGetsockname", sceNetGetsockname(l, a, &al), 0);
	expect("... 16 bytes, family 2, a port, 127.0.0.1", al == 16 && a[0] == 16 && a[1] == 2 &&
	       (a[2] | a[3]) && !memcmp(a + 4, lo, 4), 1);
	expect("sceNetListen", sceNetListen(l, 4), 0);
	expect("accept with an address and no length: EINVAL (no wait)", sceNetAccept(l, b, NULL),
	       (int)0x80410116);
	int c = sceNetSocket("b1 client", 2, 1, 0);
	expect("connect to it", sceNetConnect(c, a, 16), 0);
	memset(b, 0xee, sizeof b);
	int k = sceNetAccept(l, b, &bl);
	expect("sceNetAccept: a descriptor", k >= 0, 1);
	expect("... the peer: 16 bytes, family 2, 127.0.0.1", bl == 16 && b[0] == 16 && b[1] == 2 &&
	       !memcmp(b + 4, lo, 4), 1);
	expect("accepted socket sends", sceNetSend(k, "b1", 2, 0), 2);
	char buf[8] = { 0 };
	expect("the client receives", sceNetRecv(c, buf, sizeof buf, 0), 2);

	/* the library's options read back as ints of microseconds */
	int v = -1;
	uint32_t vl = 4;
	expect("0x1109 on a fresh socket reads 0", sceNetGetsockopt(c, 0xffff, 0x1109, &v, &vl) == 0 && v == 0 &&
	       vl == 4, 1);
	expect("0x1106 100 ms", sceNetSetsockopt(c, 0xffff, 0x1106, &(int){ 100000 }, 4), 0);
	expect("0x1105 2.5 s", sceNetSetsockopt(c, 0xffff, 0x1105, &(int){ 2500000 }, 4), 0);
	expect("0x1109 5 s", sceNetSetsockopt(c, 0xffff, 0x1109, &(int){ 5000000 }, 4), 0);
	vl = 8;
	expect("0x1106 reads 100000", sceNetGetsockopt(c, 0xffff, 0x1106, &v, &vl) == 0 && v == 100000 && vl == 4, 1);
	expect("0x1105 reads 2500000", sceNetGetsockopt(c, 0xffff, 0x1105, &v, &vl) == 0 && v == 2500000, 1);
	expect("0x1109 reads 5000000", sceNetGetsockopt(c, 0xffff, 0x1109, &v, &vl) == 0 && v == 5000000, 1);
	vl = 2;
	expect("0x1106 into 2 bytes: EINVAL", sceNetGetsockopt(c, 0xffff, 0x1106, &v, &vl), (int)0x80410116);
	vl = 4;
	expect("a null value: EINVAL", sceNetGetsockopt(c, 0xffff, 0x1008, NULL, &vl), (int)0x80410116);
	expect("a null length: EINVAL", sceNetGetsockopt(c, 0xffff, 0x1008, &v, NULL), (int)0x80410116);
	expect("SO_TYPE (libkernel's table): stream", sceNetGetsockopt(c, 0xffff, 0x1008, &v, &vl) == 0 && v == 1, 1);
	control("libkernel's getsockopt has no 0x1106 (it stops the run)", kernel_getsockopt_stops(c) == 7);
	uint32_t kl = 16;
	control("libkernel's getsockname answers EFAULT 14 for a null address, not the library's EINVAL",
		ariel_getsockname(l, NULL, &kl) == -1 && ariel_thread()->errno_bsd == 14);
	sceNetSocketClose(k);
	sceNetSocketClose(c);

	/* a datagram socket cannot listen: EOPNOTSUPP 45 */
	int u1 = sceNetSocket("b1 udp 1", 2, 2, 0), u2 = sceNetSocket("b1 udp 2", 2, 2, 0);
	expect("listen on a datagram socket: EOPNOTSUPP", sceNetListen(u1, 1), (int)0x8041012D);
	bsd_in(a, lo, 0);
	al = 16;
	expect("bind the receiver", sceNetBind(u1, a, 16), 0);
	expect("its name", sceNetGetsockname(u1, a, &al), 0);
	bsd_in(b, lo, 0);
	expect("bind the sender", sceNetBind(u2, b, 16), 0);
	bl = 16;
	expect("the sender's name", sceNetGetsockname(u2, b, &bl), 0);
	expect("sendto without an address but with a length: EINVAL", sceNetSendto(u2, "x", 1, 0, NULL, 16),
	       (int)0x80410116);
	expect("sendto with no data but a length: EINVAL", sceNetSendto(u2, NULL, 1, 0, a, 16), (int)0x80410116);
	expect("sceNetSendto 3", sceNetSendto(u2, "abc", 3, 0, a, 16), 3);
	uint8_t from[16];
	uint32_t fl = 16;
	expect("recvfrom with an address and no length: EINVAL", sceNetRecvfrom(u1, buf, sizeof buf, 0, from, NULL),
	       (int)0x80410116);
	expect("recvfrom with no buffer but a length: EINVAL", sceNetRecvfrom(u1, NULL, 8, 0, from, &fl),
	       (int)0x80410116);
	memset(buf, 0, sizeof buf);
	expect("sceNetRecvfrom 3", sceNetRecvfrom(u1, buf, sizeof buf, 0, from, &fl), 3);
	expect("... the bytes", memcmp(buf, "abc", 3), 0);
	expect("... from the sender's address", fl == 16 && !memcmp(from + 2, b + 2, 6), 1);
	sceNetSocketClose(u1);
	sceNetSocketClose(u2);
	sceNetSocketClose(l);

	check_net_text();
}

/* ---- epoll (net.c, research/libSceNet-spec/class-b-steps-1-3.md "Class B, step 2") ---- */
int sceNetEpollCreate(const char *name, int flags);
int sceNetEpollDestroy(int eid);
int sceNetEpollControl(int eid, int op, int id, const void *event);
int sceNetEpollWait(int eid, void *events, int maxevents, int timeout);
int sceNetResolverCreate(const char *name, int memid, int flags);
int sceNetResolverDestroy(int rid);

struct ep_ev { uint32_t events, reserved; uint64_t ident, data; };

/* the exit status of one control call in a fork: 7 when it stops the run */
static int epoll_ctl_stops(int eid, int op, int id, uint32_t events)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		struct ep_ev e = { events, 0, 0, 0 };
		sceNetEpollControl(eid, op, id, &e);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

struct ep_waiter { int eid, r; };
static void *ep_wait_thread(void *arg)
{
	struct ep_waiter *w = arg;
	struct ep_ev e;
	w->r = sceNetEpollWait(w->eid, &e, 1, -1);
	return NULL;
}

static void check_net_epoll(void)
{
	static const uint8_t lo[4] = { 127, 0, 0, 1 };
	enum { EINV = (int)0x80410116, EBAD = (int)0x80410109 };
	struct ep_ev in = { 0x1, 0, 0, 0x1122334455667788ull }, ev[4];

	*sceNetErrnoLoc() = 0;
	expect("epoll create, null name: EINVAL", sceNetEpollCreate(NULL, 0), EINV);
	expect("errno cell 22", *sceNetErrnoLoc(), 22);
	expect("epoll create, flags 1: EINVAL", sceNetEpollCreate("x", 1), EINV);
	int ep = sceNetEpollCreate("ep", 0), ep2 = sceNetEpollCreate("ep2", 0);
	expect("epoll ids from 0x4000, the refusals used none", ep, 0x4000);
	expect("the next id 0x4001", ep2, 0x4001);

	/* two bound datagram sockets on loopback */
	uint8_t a[16], b[16];
	uint32_t al = 16, bl = 16;
	int u1 = sceNetSocket("ep udp 1", 2, 2, 0), u2 = sceNetSocket("ep udp 2", 2, 2, 0);
	bsd_in(a, lo, 0);
	bsd_in(b, lo, 0);
	sceNetBind(u1, a, 16);
	sceNetGetsockname(u1, a, &al);
	sceNetBind(u2, b, 16);
	sceNetGetsockname(u2, b, &bl);

	/* the module's order: op and event before the epoll id */
	expect("op 4 on no epoll: EINVAL (op first)", sceNetEpollControl(0x7777, 4, u1, &in), EINV);
	expect("op 0: EINVAL", sceNetEpollControl(ep, 0, u1, &in), EINV);
	expect("add with no event on no epoll: EINVAL (event first)", sceNetEpollControl(0x7777, 1, u1, NULL),
	       EINV);
	struct ep_ev zero = { 0, 0, 0, 0 };
	expect("add with mask 0: EINVAL", sceNetEpollControl(ep, 1, u1, &zero), EINV);
	expect("modify with mask 0 on no epoll: EINVAL", sceNetEpollControl(0x7777, 2, u1, &zero), EINV);
	expect("delete on no epoll: EBADF", sceNetEpollControl(0x7777, 3, u1, NULL), EBAD);
	expect("add on no epoll: EBADF", sceNetEpollControl(0x7777, 1, u1, &in), EBAD);
	int f = open("/dev/null", O_RDONLY);
	expect("add a file: EBADF", sceNetEpollControl(ep, 1, f, &in), EBAD);
	close(f);
	expect("add a closed descriptor: EBADF", sceNetEpollControl(ep, 1, f, &in), EBAD);
	expect("add -1: EBADF", sceNetEpollControl(ep, 1, -1, &in), EBAD);
	/* in forks, on an epoll of their own (a fork shares the kernel's epoll with its parent) */
	int epx = sceNetEpollCreate("epx", 0);
	expect("event bit 0x4 stops the run", epoll_ctl_stops(epx, 1, u1, 0x5), 7);
	expect("... control: IN|OUT|ERR|HUP does not stop", epoll_ctl_stops(epx, 1, u1, 0x1b), 0);
	int rid = sceNetResolverCreate("ep resolver", 1, 0);
	expect("a resolver in an epoll stops the run", epoll_ctl_stops(epx, 1, rid, 0x1), 7);
	sceNetResolverDestroy(rid);
	expect("destroy epx", sceNetEpollDestroy(epx), 0);

	/* IN: nothing queued, then a datagram */
	expect("add u1 for IN", sceNetEpollControl(ep, 1, u1, &in), 0);
	expect("add it again: EADDRINUSE", sceNetEpollControl(ep, 1, u1, &in), (int)0x80410130);
	expect("wait, null array: EINVAL", sceNetEpollWait(ep, NULL, 4, 0), EINV);
	expect("wait, maxevents 0: EINVAL", sceNetEpollWait(ep, ev, 0, 0), EINV);
	expect("wait on no epoll: EBADF", sceNetEpollWait(0x7777, ev, 4, 0), EBAD);
	expect("wait 0 with nothing ready: 0", sceNetEpollWait(ep, ev, 4, 0), 0);
	struct timespec t0;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	expect("wait 100 ms with nothing ready: 0", sceNetEpollWait(ep, ev, 4, 100000), 0);
	long waited = ms_since(&t0);
	printf("[net] the 100 ms epoll wait took %ld ms\n", waited);
	expect("... 80-600 ms", waited >= 80 && waited <= 600, 1);
	expect("a datagram to u1", sceNetSendto(u2, "ep", 2, 0, a, 16), 2);
	memset(ev, 0xee, sizeof ev);
	expect("wait: 1 ready", sceNetEpollWait(ep, ev, 4, 1000000), 1);
	expect("... events IN, reserved 0, ident u1, the registration's data", ev[0].events == 1 &&
	       ev[0].reserved == 0 && ev[0].ident == (uint64_t)u1 && ev[0].data == in.data, 1);
	expect("... the next slot untouched", ev[1].events, (long long)0xeeeeeeeeu);
	expect("the other epoll sees nothing", sceNetEpollWait(ep2, ev, 4, 0), 0);

	/* OUT (0x2, Linux's EPOLLOUT is 0x4): a datagram socket can always send */
	struct ep_ev out = { 0x2, 0, 0, 7 };
	expect("modify u1 to OUT", sceNetEpollControl(ep, 2, u1, &out), 0);
	expect("wait: 1 ready", sceNetEpollWait(ep, ev, 4, 0), 1);
	expect("... OUT only, data 7", ev[0].events == 2 && ev[0].data == 7, 1);
	expect("modify u2, not registered: ENOENT", sceNetEpollControl(ep, 2, u2, &out), (int)0x80410102);
	expect("delete u1", sceNetEpollControl(ep, 3, u1, NULL), 0);
	expect("wait after the delete: 0 (u1 still holds a datagram)", sceNetEpollWait(ep, ev, 4, 0), 0);
	expect("delete it again: ENOENT", sceNetEpollControl(ep, 3, u1, NULL), (int)0x80410102);

	/* maxevents caps the count; a closed socket leaves the set */
	struct ep_ev o1 = { 0x2, 0, 0, 1 }, o2 = { 0x2, 0, 0, 2 };
	sceNetEpollControl(ep, 1, u1, &o1);
	sceNetEpollControl(ep, 1, u2, &o2);
	expect("two writable, maxevents 1: 1", sceNetEpollWait(ep, ev, 1, 0), 1);
	expect("two writable, maxevents 4: 2", sceNetEpollWait(ep, ev, 4, 0), 2);
	expect("... u1 and u2 with their data", (ev[0].ident == (uint64_t)u1 && ev[0].data == 1 &&
		ev[1].ident == (uint64_t)u2 && ev[1].data == 2) || (ev[1].ident == (uint64_t)u1 &&
		ev[1].data == 1 && ev[0].ident == (uint64_t)u2 && ev[0].data == 2), 1);
	sceNetSocketClose(u2);
	expect("u2 closed: 1 left", sceNetEpollWait(ep, ev, 4, 0) == 1 && ev[0].ident == (uint64_t)u1, 1);

	/* destroy while a thread waits with no limit: the wait answers EBADF */
	sceNetEpollControl(ep, 3, u1, NULL);
	struct ep_waiter w = { ep, 12345 };
	pthread_t th;
	pthread_create(&th, NULL, ep_wait_thread, &w);
	usleep(100000);
	expect("the waiter is still waiting", w.r, 12345);
	expect("destroy the epoll it waits on", sceNetEpollDestroy(ep), 0);
	struct timespec dl;
	clock_gettime(CLOCK_REALTIME, &dl);
	dl.tv_sec += 2;
	int joined = pthread_timedjoin_np(th, NULL, &dl) == 0;
	expect("the waiter returns within 2 s", joined, 1);
	if (!joined) {
		pthread_cancel(th);
		pthread_join(th, NULL);
	}
	expect("... EBADF", w.r, EBAD);
	expect("destroy it again: EBADF", sceNetEpollDestroy(ep), EBAD);
	expect("wait on it: EBADF", sceNetEpollWait(ep, ev, 4, 0), EBAD);
	expect("destroy ep2", sceNetEpollDestroy(ep2), 0);
	expect("ids are not reused: 0x4003", ep = sceNetEpollCreate("ep3", 0), 0x4003);
	sceNetEpollDestroy(ep);
	sceNetSocketClose(u1);
	control("Linux's own bit 0x2 is EPOLLPRI, not OUT (the library translates the mask)", EPOLLOUT != 0x2);
}

/* ---- sceNetGetSockInfo (research/libSceNet-spec/class-b-steps-4-6.md, "Class B, step 4") ---- */
int sceNetGetSockInfo(int s, void *info, int n, int flags);

/* the record's fields a check reads (AnyPS5 Export.cpp:2244-2275) */
struct si_rec {
	char name[32];
	int32_t pid, s;
	int8_t type, policy, priority, r8;
	int32_t rq, sq;
	uint32_t ladr, radr;
	uint16_t lport, rport, lvport, rvport;
	int32_t state, flags, bps[6], rbuf, sbuf, r6[8], drops[3], r[2];
};

/* the exit status of a sceNetGetSockInfo in a fork: 7 when it stops the run */
static int sockinfo_stops(int s)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		struct si_rec r;
		sceNetGetSockInfo(s, &r, 1, 0);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* every byte of the fields without a source is 0 (name, pid, policy, send queue, virtual ports,
 * state, rates, drops, waits, reserved) */
static int si_unsourced_zero(const struct si_rec *r)
{
	static const char z[32];
	return !memcmp(r->name, z, 32) && !r->pid && !r->policy && !r->r8 && !r->sq && !r->lvport &&
	       !r->rvport && !r->state && !memcmp(r->bps, z, sizeof r->bps) && !memcmp(r->r6, z, sizeof r->r6) &&
	       !memcmp(r->drops, z, sizeof r->drops) && !r->r[0] && !r->r[1];
}

static void check_net_sockinfo(void)
{
	static const uint8_t lo[4] = { 127, 0, 0, 1 };
	enum { EINV = (int)0x80410116, EBAD = (int)0x80410109, EAFN = (int)0x8041012F };
	_Static_assert(sizeof(struct si_rec) == 0xA0, "the record");
	struct si_rec rec[2];

	/* a listener (libkernel's calls), a sceNetSocket client, the accepted end */
	uint8_t a[16], c[16];
	uint32_t al = 16, cl = 16;
	int lsn = ariel_socket(2, 1, 0);
	bsd_in(a, lo, 0);
	ariel_bind(lsn, a, 16);
	ariel_listen(lsn, 4);
	ariel_getsockname(lsn, a, &al);
	int cli = sceNetSocket("si client", 2, 1, 0);
	expect("si: client connects", sceNetConnect(cli, a, 16), 0);
	int srv = ariel_accept(lsn, c, &cl);
	expect("si: accepted", srv >= 0, 1);

	/* the order of the refusals */
	*sceNetErrnoLoc() = 0;
	expect("si: flags 1 EINVAL", sceNetGetSockInfo(srv, rec, 1, 1), EINV);
	expect("... errno cell 22", *sceNetErrnoLoc(), 22);
	expect("si: flags 0x80 EINVAL", sceNetGetSockInfo(srv, rec, 1, 0x80), EINV);
	expect("si: flags 0x41 on a closed descriptor: EINVAL (flags first)", sceNetGetSockInfo(4095, rec, 1, 0x41),
	       EINV);
	expect("si: null info EINVAL", sceNetGetSockInfo(srv, NULL, 1, 0), EINV);
	memset(rec, 0xee, sizeof rec);
	expect("si: n 0 answers 0", sceNetGetSockInfo(srv, rec, 0, 0), 0);
	expect("... nothing written", (uint8_t)rec[0].name[0] == 0xee && rec[0].s == (int32_t)0xeeeeeeee, 1);
	expect("si: n -1 EINVAL", sceNetGetSockInfo(srv, rec, -1, 0), EINV);
	expect("si: a closed descriptor EBADF", sceNetGetSockInfo(4095, rec, 1, 0), EBAD);
	int f = open("/dev/null", O_RDONLY);
	expect("si: a file EBADF", sceNetGetSockInfo(f, rec, 1, 0), EBAD);
	close(f);
	int s6 = sceNetSocket("si v6", 28, 1, 0);
	expect("si: an AF_INET6 socket EAFNOSUPPORT", sceNetGetSockInfo(s6, rec, 1, 0), EAFN);
	sceNetSocketClose(s6);
	int sp[2];
	socketpair(AF_UNIX, SOCK_STREAM, 0, sp);
	expect("si: an AF_UNIX socket EAFNOSUPPORT", sceNetGetSockInfo(sp[0], rec, 1, 0), EAFN);
	close(sp[0]);
	close(sp[1]);
	expect("si: s -1 (the list) stops", sockinfo_stops(-1), 7);
	expect("si: a listening socket stops", sockinfo_stops(lsn), 7);

	/* the accepted end: nothing queued, then 10 bytes */
	memset(rec, 0xee, sizeof rec);
	expect("si: the accepted end, n 2: 1 record", sceNetGetSockInfo(srv, rec, 2, 0), 1);
	expect("... the second slot untouched", rec[1].s == (int32_t)0xeeeeeeee && (uint8_t)rec[1].name[31] == 0xee,
	       1);
	expect("... s", rec[0].s, srv);
	expect("... type stream 1, priority 0x10", rec[0].type == 1 && rec[0].priority == 0x10, 1);
	expect("... receive queue 0", rec[0].rq, 0);
	expect("... flags SELF only (blocking)", rec[0].flags, 1);
	uint16_t lport, cport;
	memcpy(&lport, a + 2, 2);
	expect("... local 127.0.0.1, the listener's port (network order)",
	       rec[0].ladr == htonl(0x7f000001) && rec[0].lport == lport, 1);
	uint8_t ca[16];
	uint32_t cal = 16;
	ariel_getsockname(cli, ca, &cal);
	memcpy(&cport, ca + 2, 2);
	expect("... remote 127.0.0.1, the client's port", rec[0].radr == htonl(0x7f000001) && rec[0].rport == cport, 1);
	int rb = 0, sb = 0;
	uint32_t ol = 4;
	ariel_getsockopt(srv, 0xffff, 0x1002, &rb, &ol);
	ol = 4;
	ariel_getsockopt(srv, 0xffff, 0x1001, &sb, &ol);
	expect("... buffers as libkernel's getsockopt reads them", rec[0].rbuf == rb && rec[0].sbuf == sb && rb > 0, 1);
	expect("... the fields without a source 0", si_unsourced_zero(&rec[0]), 1);
	expect("si: 10 bytes from the client", sceNetSend(cli, "0123456789", 10, 0), 10);
	usleep(20000);
	expect("si: receive queue 10", sceNetGetSockInfo(srv, rec, 1, 0x40) == 1 ? rec[0].rq : -1, 10);
	char buf[16];
	ariel_recv(srv, buf, 4, 0);
	expect("si: after reading 4, 6", sceNetGetSockInfo(srv, rec, 1, 0) == 1 ? rec[0].rq : -1, 6);
	int one = 1;
	sceNetSetsockopt(srv, 0xffff, 0x1200, &one, 4);
	expect("si: non-blocking: flags SELF | NONBLOCK", sceNetGetSockInfo(srv, rec, 1, 0) == 1 ? rec[0].flags : -1,
	       0x200001);
	expect("si: the client end, nothing queued", sceNetGetSockInfo(cli, rec, 1, 0) == 1 && rec[0].rq == 0 &&
	       rec[0].lport == cport && rec[0].rport == lport, 1);

	/* a datagram socket: empty 0; one datagram queued stops (the console counts payload + 16) */
	uint8_t u[16], v[16];
	uint32_t ul = 16;
	int u1 = sceNetSocket("si udp 1", 2, 2, 0), u2 = sceNetSocket("si udp 2", 2, 2, 0);
	bsd_in(u, lo, 0);
	sceNetBind(u1, u, 16);
	sceNetGetsockname(u1, u, &ul);
	expect("si: a bound datagram socket, empty", sceNetGetSockInfo(u1, rec, 1, 0), 1);
	uint16_t uport;
	memcpy(&uport, u + 2, 2);
	expect("... type 2, queue 0, no peer, its port", rec[0].type == 2 && rec[0].rq == 0 && rec[0].radr == 0 &&
	       rec[0].rport == 0 && rec[0].lport == uport, 1);
	bsd_in(v, lo, 0);
	sceNetBind(u2, v, 16);
	expect("si: a datagram to it", sceNetSendto(u2, "0123456789", 10, 0, u, 16), 10);
	usleep(20000);
	expect("si: a datagram queued stops", sockinfo_stops(u1), 7);
	int q = -1;
	ioctl(u1, FIONREAD, &q);
	control("the board's FIONREAD on that datagram socket is not the console's 26 (10 + 16)", q != 26);
	sceNetSocketClose(u1);
	sceNetSocketClose(u2);
	sceNetSocketClose(cli);
	ariel_close(srv);
	ariel_close(lsn);
}

/* ---- the interruptible wait (sdk/PROPOSAL-net-abort.md step 1, kernel_socket.c) ----
 * A call blocked in another thread is woken by ariel_socket_wake (libSceNet's abort, step 2) and
 * answers EINTR. Each blocked call runs with a 2 s guard: if the wake does not end it, the test
 * says so and frees it with shutdown, so a defect (the control: the old kernel_socket.c) cannot
 * hang the test. */
int ariel_socket_wake(int d);
int ariel_setsockopt(int d, int level, int name, const void *val, uint32_t len);

enum { BL_RECV, BL_SEND, BL_ACCEPT, BL_CONNECT };
struct blocked {
	int kind, s;
	void *buf;
	size_t n;
	const uint8_t *addr;
	int64_t r;
	int err;
	int done;
};

static void *blocked_thread(void *p)
{
	struct blocked *b = p;
	*sceNetErrnoLoc() = 0;
	ariel_thread()->errno_bsd = 0;
	if (b->kind == BL_RECV)
		b->r = sceNetRecv(b->s, b->buf, b->n, 0);
	else if (b->kind == BL_SEND)
		b->r = sceNetSend(b->s, b->buf, b->n, 0);
	else if (b->kind == BL_CONNECT)
		b->r = sceNetConnect(b->s, b->addr, 16);
	else
		b->r = ariel_accept(b->s, NULL, NULL);
	b->err = b->kind == BL_ACCEPT ? ariel_thread()->errno_bsd : *sceNetErrnoLoc();
	__atomic_store_n(&b->done, 1, __ATOMIC_RELEASE);
	return NULL;
}

/* start the call, let it block for ms, wake its socket: the number of calls woken; *ran = the
 * call was still running just before the wake */
static int block_then_wake(struct blocked *b, pthread_t *th, int ms, int *ran)
{
	b->done = 0;
	pthread_create(th, NULL, blocked_thread, b);
	usleep((useconds_t)ms * 1000);
	*ran = !__atomic_load_n(&b->done, __ATOMIC_ACQUIRE);
	return ariel_socket_wake(b->s);
}

/* the guard: 1 when the call ended within 2 s of the wake */
static int blocked_end(struct blocked *b, pthread_t th)
{
	int ended = 0;
	for (int i = 0; i < 200 && !ended; i++) {
		ended = __atomic_load_n(&b->done, __ATOMIC_ACQUIRE);
		if (!ended)
			usleep(10000);
	}
	if (!ended)
		shutdown(b->s, SHUT_RDWR);
	pthread_join(th, NULL);
	return ended;
}

/* a connected stream pair on loopback: the client a libSceNet socket, the server accepted */
static void stream_pair(int *cli, int *srv, int *lis)
{
	static const uint8_t lo[4] = { 127, 0, 0, 1 };
	uint8_t a[16];
	uint32_t al = 16;
	*lis = ariel_socket(2, 1, 0);
	bsd_in(a, lo, 0);
	ariel_bind(*lis, a, 16);
	ariel_listen(*lis, 4);
	ariel_getsockname(*lis, a, &al);
	*cli = sceNetSocket("wait", 2, 1, 0);
	sceNetConnect(*cli, a, 16);
	*srv = ariel_accept(*lis, NULL, NULL);
}

struct slow_peer {
	int s, pieces, gap_ms;
	size_t each;
};

/* sends pieces of each bytes, gap_ms apart (pieces < 0: reads everything until the end) */
static void *slow_peer_thread(void *p)
{
	struct slow_peer *sp = p;
	static char buf[1 << 16];
	if (sp->pieces < 0) {
		while (read(sp->s, buf, sizeof buf) > 0)
			usleep(1000);
		return NULL;
	}
	memset(buf, 'w', sizeof buf);
	for (int i = 0; i < sp->pieces; i++) {
		usleep((useconds_t)sp->gap_ms * 1000);
		ssize_t r = write(sp->s, buf, sp->each);
		(void)r;
	}
	return NULL;
}

static void check_net_wait(void)
{
	static const uint8_t lo[4] = { 127, 0, 0, 1 };
	struct blocked b;
	pthread_t th;
	int ran, c, s, l;
	char buf[64];

	signal(SIGPIPE, SIG_IGN);       /* a guard's shutdown must not end the test at a later write */
	stream_pair(&c, &s, &l);
	expect("wait: a connected pair", c >= 0 && s >= 0, 1);
	expect("a wake with no call waiting wakes 0", ariel_socket_wake(c), 0);
	expect("a wake of a closed descriptor wakes 0", ariel_socket_wake(9999), 0);

	/* a blocked receive: EINTR 0x80410104, errno 4; the socket still works afterwards */
	memset(&b, 0, sizeof b);
	b.kind = BL_RECV, b.s = c, b.buf = buf, b.n = sizeof buf;
	expect("a blocked receive: one call woken", block_then_wake(&b, &th, 150, &ran), 1);
	expect("... it was waiting (150 ms, nothing sent)", ran, 1);
	expect("... it ends within 2 s of the wake", blocked_end(&b, th), 1);
	expect("... EINTR 0x80410104", b.r, (int)0x80410104);
	expect("... errno cell 4", b.err, 4);
	expect("the peer sends 3 bytes", write(s, "abc", 3), 3);
	expect("the same socket receives them", sceNetRecv(c, buf, sizeof buf, 0), 3);
	expect("a wake after the call ended wakes 0", ariel_socket_wake(c), 0);

	/* the 0x1106 receive timeout of 1 s: the wake ends it first, EINTR and not EAGAIN */
	expect("0x1106 1 s", sceNetSetsockopt(c, 0xffff, 0x1106, &(int){ 1000000 }, 4), 0);
	struct timespec t0;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	expect("a receive with a timeout: one call woken", block_then_wake(&b, &th, 150, &ran), 1);
	expect("... it ends within 2 s of the wake", blocked_end(&b, th), 1);
	long waited = ms_since(&t0);
	expect("... EINTR, not the timeout's EAGAIN", b.r, (int)0x80410104);
	expect("... before the 1 s timeout (under 900 ms)", waited < 900, 1);
	/* the timeout itself still answers EAGAIN, now from the wait */
	expect("0x1106 100 ms", sceNetSetsockopt(c, 0xffff, 0x1106, &(int){ 100000 }, 4), 0);
	clock_gettime(CLOCK_MONOTONIC, &t0);
	expect("a receive that times out: EAGAIN 0x80410123", sceNetRecv(c, buf, sizeof buf, 0), (int)0x80410123);
	waited = ms_since(&t0);
	printf("[net] the 100 ms receive timeout waited %ld ms\n", waited);
	expect("... after 80-600 ms", waited >= 80 && waited <= 600, 1);
	expect("0x1106 off", sceNetSetsockopt(c, 0xffff, 0x1106, &(int){ 0 }, 4), 0);

	/* MSG_WAITALL on a stream fills the buffer from three pieces 50 ms apart */
	struct slow_peer sp = { s, 3, 50, 10 };
	pthread_t pt;
	pthread_create(&pt, NULL, slow_peer_thread, &sp);
	expect("MSG_WAITALL: 30 bytes from 3 pieces", sceNetRecv(c, buf, 30, 0x40), 30);
	pthread_join(pt, NULL);

	/* a blocking stream send sends everything (a reader drains it slowly) */
	size_t big = 4u << 20;
	char *data = malloc(big);
	memset(data, 's', big);
	struct slow_peer rd = { s, -1, 0, 0 };
	int s2 = dup(s);
	rd.s = s2;
	pthread_create(&pt, NULL, slow_peer_thread, &rd);
	expect("a blocking stream send of 4 MiB sends it all", sceNetSend(c, data, big, 0), (long long)big);
	shutdown(c, SHUT_WR);
	pthread_join(pt, NULL);
	close(s2);
	ariel_close(c);
	ariel_close(s);

	/* a blocked send (nobody reads): woken, it answers the bytes it had sent (kern_sendit) */
	stream_pair(&c, &s, &l);
	ariel_setsockopt(c, 0xffff, 0x1001, &(int){ 4096 }, 4);
	size_t huge = 32u << 20;
	char *hd = malloc(huge);
	memset(hd, 'h', huge);
	memset(&b, 0, sizeof b);
	b.kind = BL_SEND, b.s = c, b.buf = hd, b.n = huge;
	expect("a blocked send: one call woken", block_then_wake(&b, &th, 200, &ran), 1);
	expect("... it was waiting (nobody reads)", ran, 1);
	expect("... it ends within 2 s of the wake", blocked_end(&b, th), 1);
	printf("[net] the woken send had sent %lld of %zu bytes\n", (long long)b.r, huge);
	expect("... it answers the bytes sent, some and not all", b.r > 0 && b.r < (int64_t)huge, 1);
	free(hd);
	free(data);
	ariel_close(c);
	ariel_close(s);

	/* a blocked accept: no timeout (FreeBSD's accept ignores SO_RCVTIMEO), woken EINTR */
	struct timeval tv = { 0, 100000 };
	expect("the listener's SO_RCVTIMEO 100 ms", ariel_setsockopt(l, 0xffff, 0x1006, &tv, 16), 0);
	memset(&b, 0, sizeof b);
	b.kind = BL_ACCEPT, b.s = l;
	expect("a blocked accept: one call woken", block_then_wake(&b, &th, 400, &ran), 1);
	expect("... still waiting after 400 ms (no timeout)", ran, 1);
	expect("... it ends within 2 s of the wake", blocked_end(&b, th), 1);
	expect("... -1, errno 4", b.r == -1 && b.err == 4, 1);
	ariel_close(l);

	/* a blocked connect (a backlog-0 listener with a full queue, as check_connect_timeout):
	 * woken EINTR, the attempt going on: the next connect EALREADY (FreeBSD kern_connectat) */
	uint8_t full[16];
	uint32_t fl = 16;
	int fd = ariel_socket(2, 1, 0);
	bsd_in(full, lo, 0);
	ariel_bind(fd, full, 16);
	ariel_listen(fd, 0);
	ariel_getsockname(fd, full, &fl);
	struct sockaddr_in fs = { .sin_family = AF_INET };
	memcpy(&fs.sin_port, full + 2, 2);
	memcpy(&fs.sin_addr, lo, 4);
	int filler[8], nfill = 0, hangs = 0;
	while (nfill < 8 && !hangs) {
		int h = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
		filler[nfill++] = h;
		if (connect(h, (struct sockaddr *)&fs, sizeof fs) && errno == EINPROGRESS) {
			struct pollfd p = { .fd = h, .events = POLLOUT };
			hangs = poll(&p, 1, 100) == 0;
		}
	}
	expect("wait: a connection that does not complete was made", hangs, 1);
	int t = sceNetSocket("blocked connect", 2, 1, 0);
	memset(&b, 0, sizeof b);
	b.kind = BL_CONNECT, b.s = t, b.addr = full;
	expect("a blocked connect: one call woken", block_then_wake(&b, &th, 200, &ran), 1);
	expect("... it was waiting", ran, 1);
	expect("... it ends within 2 s of the wake", blocked_end(&b, th), 1);
	expect("... EINTR 0x80410104", b.r, (int)0x80410104);
	expect("... the socket is still blocking", fcntl(t, F_GETFL) & O_NONBLOCK, 0);
	expect("the next connect: EALREADY 0x80410125", sceNetConnect(t, full, 16), (int)0x80410125);
	ariel_close(t);
	for (int i = 0; i < nfill; i++)
		close(filler[i]);
	ariel_close(fd);
}

/* ---- sceNetSocketAbort (sdk/PROPOSAL-net-abort.md step 2, net.c) ---- */
int sceNetSocketAbort(int s, int flags);
int sceNetEpollCreate(const char *name, int flags);
int sceNetEpollControl(int eid, int op, int id, const void *event);
int sceNetEpollWait(int eid, void *events, int maxevents, int timeout);

/* start the call, let it block for ms, abort its socket: the abort's answer */
static int block_then_abort(struct blocked *b, pthread_t *th, int ms, int *ran)
{
	b->done = 0;
	pthread_create(th, NULL, blocked_thread, b);
	usleep((useconds_t)ms * 1000);
	*ran = !__atomic_load_n(&b->done, __ATOMIC_ACQUIRE);
	return sceNetSocketAbort(b->s, 0);
}

struct abort_waiter { int eid; };
static void *abort_ep_thread(void *p)
{
	uint8_t ev[24 * 4];
	sceNetEpollWait(((struct abort_waiter *)p)->eid, ev, 4, -1);
	return NULL;
}

/* the exit status of an abort in a fork: 7 when it stops the run. which 0: flags 1; 1: flags 0
 * with nothing blocked (does not stop); 2: the socket in an epoll a thread waits on; 3: another
 * socket in that epoll (does not stop) */
static int abort_stops(int which)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		int s = sceNetSocket("abort", 2, 2, 0), other = sceNetSocket("other", 2, 2, 0);
		if (which <= 1) {
			sceNetSocketAbort(s, which == 0 ? 1 : 0);
			_exit(0);
		}
		int eid = sceNetEpollCreate("abort", 0);
		uint8_t ev[24] = { 1 };
		sceNetEpollControl(eid, 1, which == 2 ? s : other, ev);
		struct abort_waiter w = { eid };
		pthread_t th;
		pthread_create(&th, NULL, abort_ep_thread, &w);
		usleep(100000);
		sceNetSocketAbort(s, 0);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void check_net_abort(void)
{
	struct blocked b;
	pthread_t th;
	int ran, c, s, l;
	char buf[64];

	expect("abort of a closed descriptor: EBADF 0x80410109", sceNetSocketAbort(9999, 0), (int)0x80410109);
	int f = open("/dev/null", O_RDONLY);
	expect("abort of a file: EBADF", sceNetSocketAbort(f, 0), (int)0x80410109);
	close(f);
	expect("abort of -1: EBADF", sceNetSocketAbort(-1, 0), (int)0x80410109);

	stream_pair(&c, &s, &l);
	*sceNetErrnoLoc() = 0;
	expect("abort with nothing blocked: ENOTBLK 0x8041010F", sceNetSocketAbort(c, 0), (int)0x8041010F);
	expect("... errno cell 15", *sceNetErrnoLoc(), 15);
	expect("... the socket still sends", sceNetSend(c, "ok", 2, 0), 2);
	expect("... and the peer reads it", read(s, buf, sizeof buf), 2);

	/* a blocked receive: the abort answers 0, the receive EINTR; the socket stays */
	memset(&b, 0, sizeof b);
	b.kind = BL_RECV, b.s = c, b.buf = buf, b.n = sizeof buf;
	expect("abort of a blocked receive: 0", block_then_abort(&b, &th, 150, &ran), 0);
	expect("... the receive was waiting", ran, 1);
	expect("... it ends within 2 s", blocked_end(&b, th), 1);
	expect("... EINTR 0x80410104", b.r, (int)0x80410104);
	expect("... errno cell 4", b.err, 4);
	expect("the peer sends 5 bytes after the abort", write(s, "after", 5), 5);
	expect("the aborted socket still receives them", sceNetRecv(c, buf, sizeof buf, 0), 5);
	expect("... and still sends", sceNetSend(c, "back", 4, 0), 4);
	expect("... the peer reads 4", read(s, buf, sizeof buf), 4);
	expect("a second abort, nothing blocked: ENOTBLK", sceNetSocketAbort(c, 0), (int)0x8041010F);

	/* a blocked send (nobody reads): the bytes it had sent */
	ariel_setsockopt(c, 0xffff, 0x1001, &(int){ 4096 }, 4);
	size_t huge = 32u << 20;
	char *hd = malloc(huge);
	memset(hd, 'h', huge);
	memset(&b, 0, sizeof b);
	b.kind = BL_SEND, b.s = c, b.buf = hd, b.n = huge;
	expect("abort of a blocked send: 0", block_then_abort(&b, &th, 200, &ran), 0);
	expect("... the send was waiting", ran, 1);
	expect("... it ends within 2 s", blocked_end(&b, th), 1);
	expect("... it answers the bytes sent, some and not all", b.r > 0 && b.r < (int64_t)huge, 1);
	free(hd);
	ariel_close(s);
	ariel_close(c);

	/* title A's sequence (PSN.prx +0x1fea5): Abort(fd, 0), the answer ignored, then SocketClose */
	stream_pair(&c, &s, &l);
	memset(&b, 0, sizeof b);
	b.kind = BL_RECV, b.s = c, b.buf = buf, b.n = sizeof buf;
	b.done = 0;
	pthread_create(&th, NULL, blocked_thread, &b);
	usleep(150000);
	sceNetSocketAbort(c, 0);
	expect("A's sequence: the close after the abort answers 0", sceNetSocketClose(c), 0);
	expect("... the receive ended within 2 s", blocked_end(&b, th), 1);
	expect("... EINTR", b.r, (int)0x80410104);
	ariel_close(s);
	ariel_close(l);

	expect("abort with flags 1 stops", abort_stops(0), 7);
	expect("abort control: flags 0, nothing blocked, does not stop", abort_stops(1), 0);
	expect("abort of a socket in a waited-on epoll stops", abort_stops(2), 7);
	expect("abort control: another socket in that epoll does not stop", abort_stops(3), 0);
}

/* ---- byte order (net.c, research/libSceNet-spec/class-b-steps-4-6.md "Class B, step 6") ----
 * Declared with 32-bit registers, as a caller sees them: a 16-bit argument may carry upper bits
 * and the answer must come back zero-extended. */
uint32_t sceNetHtonl(uint32_t host32);
uint32_t sceNetHtons(uint32_t host16);
uint32_t sceNetNtohl(uint32_t net32);
uint32_t sceNetNtohs(uint32_t net16);

/* What is wanted of the four calls, said once for both widths, and the function under test an argument:
 * the same judge takes the library's calls and three broken ones (below), which it must see. */
#define WRONG_VALUE  1u         /* not what this machine's own htonl family answers */
#define WRONG_MEMORY 2u         /* the answer's bytes in memory are not the most significant first */
#define WRONG_UPPER  4u         /* a 16-bit call moved by the upper half of its register, or answering in it */
#define WRONG_ERRNO  8u         /* the libSceNet errno cell written */

typedef uint32_t (*order_fn)(uint32_t);
struct order_call { const char *name; order_fn call, host; int bytes; };

static uint32_t host_htonl(uint32_t v) { return htonl(v); }
static uint32_t host_ntohl(uint32_t v) { return ntohl(v); }
static uint32_t host_htons(uint32_t v) { return htons((uint16_t)v); }
static uint32_t host_ntohs(uint32_t v) { return ntohs((uint16_t)v); }

static unsigned order_wrong(const struct order_call *c, uint32_t v)
{
	const int cell = 0x5ce7;        /* no errno value: the cell is only watched */
	const uint32_t low = c->bytes == 2 ? v & 0xffffu : v;
	unsigned wrong = 0;
	uint8_t mem[4];

	*sceNetErrnoLoc() = cell;
	const uint32_t got = c->call(low);
	if (got != c->host(low))
		wrong |= WRONG_VALUE;
	if (c->bytes == 2) {
		const uint16_t half = (uint16_t)got;
		memcpy(mem, &half, sizeof half);
		if (got >> 16 || c->call(v) != got)
			wrong |= WRONG_UPPER;
	} else {
		memcpy(mem, &got, sizeof got);
	}
	for (int i = 0; i < c->bytes; i++)
		if (mem[i] != (uint8_t)(low >> 8 * (c->bytes - 1 - i)))
			wrong |= WRONG_MEMORY;
	if (*sceNetErrnoLoc() != cell)
		wrong |= WRONG_ERRNO;
	return wrong;
}

/* the values: each byte position alone with every value it can hold; four different bytes, none its own
 * mirror; and a run of a full-period generator (the constants of ISO C's example rand(), C11 7.22.2.2)
 * from a fixed seed. In a 16-bit call the upper positions are the bits it must not see. */
static unsigned order_judge(const struct order_call *c)
{
	unsigned wrong = 0;
	for (int shift = 0; shift < 32; shift += 8)
		for (uint32_t b = 0; b < 256; b++)
			wrong |= order_wrong(c, b << shift);
	wrong |= order_wrong(c, 0x1d2e4b87u);
	uint32_t v = 20261222u;
	for (int i = 0; i < 2000; i++) {
		v = v * 1103515245u + 12345u;
		wrong |= order_wrong(c, v);
	}
	return wrong;
}

/* the broken calls */
static uint32_t broken_same(uint32_t v) { return v; }
static uint32_t broken_upper(uint32_t v) { return (v & 0xffff0000u) | htons((uint16_t)v); }
static uint32_t broken_errno(uint32_t v) { *sceNetErrnoLoc() = 0; return htonl(v); }

static void check_net_byteorder(void)
{
	static const struct order_call k_real[] = {
		{ "sceNetNtohs", sceNetNtohs, host_ntohs, 2 }, { "sceNetHtons", sceNetHtons, host_htons, 2 },
		{ "sceNetNtohl", sceNetNtohl, host_ntohl, 4 }, { "sceNetHtonl", sceNetHtonl, host_htonl, 4 },
	};
	static const struct { struct order_call c; unsigned sees; } k_broken[] = {
		{ { "32 bits not reversed", broken_same, host_htonl, 4 }, WRONG_VALUE | WRONG_MEMORY },
		{ { "16 bits not reversed", broken_same, host_ntohs, 2 }, WRONG_VALUE | WRONG_MEMORY | WRONG_UPPER },
		{ { "the upper 16 bits kept", broken_upper, host_htons, 2 }, WRONG_UPPER },
		{ { "the errno cell cleared", broken_errno, host_htonl, 4 }, WRONG_ERRNO },
	};
	char t[128];
	const int cell = *sceNetErrnoLoc();
	for (size_t i = 0; i < sizeof k_real / sizeof *k_real; i++) {
		snprintf(t, sizeof t, "%s: what is wrong (1 value, 2 memory, 4 upper bits, 8 errno)", k_real[i].name);
		expect(t, order_judge(&k_real[i]), 0);
	}
	for (size_t i = 0; i < sizeof k_broken / sizeof *k_broken; i++) {
		snprintf(t, sizeof t, "byte order mutant, %s: seen for what it is", k_broken[i].c.name);
		expect(t, order_judge(&k_broken[i].c), k_broken[i].sees);
	}
	*sceNetErrnoLoc() = cell;
}

/* title E's lot (research/libSceNet-spec/title-e.md): sceNetShutdown, sceNetEtherNtostr and the
 * two IPv6 constants */
int sceNetShutdown(int s, int how);
int sceNetEtherNtostr(const void *n, char *str, size_t len);
extern const uint8_t ariel_in6addr_any[16], ariel_in6addr_loopback[16];

static void check_net_title_e(void)
{
	static const uint8_t lo[4] = { 127, 0, 0, 1 };
	uint8_t a[16];
	uint32_t al = 16;
	char buf[8];

	/* sceNetShutdown on a loopback pair: AnyPS5 GuestNetSocketState.cpp:37-38 (how -1 and 3
	 * EINVAL, a closed socket EBADF) and GuestNetKernelForwards.cpp:188 (SHUT_WR 0) */
	int l = ariel_socket(2, 1, 0);
	bsd_in(a, lo, 0);
	ariel_bind(l, a, 16);
	ariel_listen(l, 4);
	ariel_getsockname(l, a, &al);
	int s = sceNetSocket("shutdown", 2, 1, 0);
	expect("shutdown: connect", sceNetConnect(s, a, 16), 0);
	int c = ariel_accept(l, NULL, NULL);
	*sceNetErrnoLoc() = 0;
	expect("shutdown how -1: EINVAL", sceNetShutdown(s, -1), (int)0x80410116);
	expect("... errno cell 22", *sceNetErrnoLoc(), 22);
	expect("shutdown how 3: EINVAL", sceNetShutdown(s, 3), (int)0x80410116);
	expect("shutdown how 3 of no descriptor: EINVAL first", sceNetShutdown(-1, 3), (int)0x80410116);
	expect("shutdown descriptor -1: EBADF", sceNetShutdown(-1, 1), (int)0x80410109);
	int fd = open("/dev/null", O_RDONLY);
	expect("shutdown of a file: EBADF", sceNetShutdown(fd, 2), (int)0x80410109);
	close(fd);
	int lone = sceNetSocket("lone", 2, 1, 0);
	expect("shutdown of an unconnected stream: ENOTCONN 57", sceNetShutdown(lone, 2), (int)0x80410139);
	sceNetSocketClose(lone);
	expect("shutdown SHUT_WR", sceNetShutdown(s, 1), 0);
	expect("... the peer reads the end", ariel_recv(c, buf, sizeof buf, 0), 0);
	expect("... the other way still open", ariel_send(c, "pong", 4, 0), 4);
	expect("... read back", sceNetRecv(s, buf, sizeof buf, 0), 4);
	expect("shutdown SHUT_RD", sceNetShutdown(s, 0), 0);
	expect("... a read answers the end at once", sceNetRecv(s, buf, sizeof buf, 0), 0);
	expect("shutdown SHUT_RDWR", sceNetShutdown(s, 2), 0);
	sceNetSocketClose(s);
	expect("shutdown of a closed socket: EBADF", sceNetShutdown(s, 1), (int)0x80410109);
	ariel_close(c);
	ariel_close(l);

	/* sceNetEtherNtostr: AnyPS5 Export.cpp:2878-2889 */
	static const uint8_t mac[6] = { 0x00, 0x1a, 0x2b, 0xc4, 0xfe, 0x09 };
	char text[32];
	memset(text, 'Z', sizeof text);
	*sceNetErrnoLoc() = 123;
	expect("ether ntostr", sceNetEtherNtostr(mac, text, sizeof text), 0);
	expect("... lower-case text", strcmp(text, "00:1a:2b:c4:fe:09"), 0);
	expect("... 18 bytes written, the 19th untouched", text[18], 'Z');
	expect("... the errno cell untouched", *sceNetErrnoLoc(), 123);
	memset(text, 'Z', sizeof text);
	expect("ether ntostr len 18", sceNetEtherNtostr(mac, text, 18), 0);
	expect("... the text", strcmp(text, "00:1a:2b:c4:fe:09"), 0);
	memset(text, 'Z', sizeof text);
	expect("ether ntostr len 17: EINVAL", sceNetEtherNtostr(mac, text, 17), (int)0x80410116);
	expect("... errno cell 22", *sceNetErrnoLoc(), 22);
	expect("... nothing written", text[0], 'Z');
	expect("ether ntostr null address: EINVAL", sceNetEtherNtostr(NULL, text, 18), (int)0x80410116);
	expect("ether ntostr null text: EINVAL", sceNetEtherNtostr(mac, NULL, 18), (int)0x80410116);
	char upper[18];
	snprintf(upper, sizeof upper, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
	control("upper-case digits fail the text check", strcmp(upper, "00:1a:2b:c4:fe:09") != 0);

	/* in6addr_any (::) and in6addr_loopback (::1), RFC 4291 2.5.2-2.5.3, network order */
	char t6[INET6_ADDRSTRLEN];
	expect("in6addr_any is the host's", memcmp(ariel_in6addr_any, &in6addr_any, 16), 0);
	expect("in6addr_loopback is the host's", memcmp(ariel_in6addr_loopback, &in6addr_loopback, 16), 0);
	expect("in6addr_any reads ::", strcmp(inet_ntop(AF_INET6, ariel_in6addr_any, t6, sizeof t6), "::"), 0);
	expect("in6addr_loopback reads ::1",
	       strcmp(inet_ntop(AF_INET6, ariel_in6addr_loopback, t6, sizeof t6), "::1"), 0);
	expect("both 4-byte aligned", ((uintptr_t)ariel_in6addr_any | (uintptr_t)ariel_in6addr_loopback) & 3, 0);
	uint8_t host_order[16] = { 0 };
	host_order[12] = 1;   /* the last 32-bit word 1 in the host's (little-endian) order */
	control("::1 with its last word in host order fails the loopback check",
		memcmp(host_order, &in6addr_loopback, 16) != 0);
}

/* ---- libSceNpWebApi2 requests and push contexts (2026-12-01, title E;
 * research/libSceNpWebApi2-spec.md, "Requests and push contexts"). Run inside the full test and
 * alone (`test_net webapi2`, the WEBAPI2_MUTATION builds). Every id is read relative to the
 * library's shared counter, so the block works in either place. */
enum { WR_CREATE_NULL_ID, WR_CREATE, WR_HEADER, WR_READ, WR_LENGTH, WR_VALUE, WR_PUSH_START, WR_PUSH_DELETE,
       WR_PUSH_START_NULL };
static int webapi_req_status(int which, int user_ctx, int64_t req)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		char b[64] = { 1 };
		uint64_t len = 0;
		int64_t id = 0;
		switch (which) {
		case WR_CREATE_NULL_ID: sceNpWebApi2CreateRequest(user_ctx, "g", "/p", "GET", NULL, NULL); break;
		case WR_CREATE: sceNpWebApi2CreateRequest(user_ctx, "g", "/p", "GET", NULL, &id); break;
		case WR_HEADER: sceNpWebApi2AddHttpRequestHeader(req, "X-A", "1"); break;
		case WR_READ: sceNpWebApi2ReadData(req, b, sizeof b); break;
		case WR_LENGTH: sceNpWebApi2GetHttpResponseHeaderValueLength(req, "X-A", &len); break;
		case WR_VALUE: sceNpWebApi2GetHttpResponseHeaderValue(req, "X-A", b, sizeof b); break;
		case WR_PUSH_START: sceNpWebApi2PushEventStartPushContextCallback(user_ctx, b); break;
		case WR_PUSH_DELETE: sceNpWebApi2PushEventDeletePushContext(user_ctx, b); break;
		case WR_PUSH_START_NULL: sceNpWebApi2PushEventStartPushContextCallback(user_ctx, NULL); break;
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* in a fork: <live> requests on user_ctx at once; with <reuse>, then one deleted (the 10th) and
 * one more created, which must take the next id of the counter. The exit status: 0 when every
 * call answered as it must, 7 when one stopped the run, 1..3 for a wrong answer. */
static int webapi_live_status(int user_ctx, int live, int reuse)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		int64_t id = 0, prev = 0, tenth = 0;
		for (int i = 0; i < live; i++) {
			if (sceNpWebApi2CreateRequest(user_ctx, "g", "/p", "GET", NULL, &id) != 0)
				_exit(1);
			if (prev && id != prev + 1)
				_exit(2);
			prev = id;
			if (i == 9)
				tenth = id;
		}
		if (reuse) {
			if (sceNpWebApi2DeleteRequest(tenth) != 0)
				_exit(1);
			if (sceNpWebApi2CreateRequest(user_ctx, "g", "/p", "GET", NULL, &id) != 0 || id != prev + 1)
				_exit(3);
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* in a fork: requests made and deleted until the last one is 1023, then a user context (must be
 * 1024, the last id of Ariel's table), a request past it (1025, sent and deleted), then with
 * <other> another user context, which must stop naming Ariel's limit. The exit status: 0 when
 * every call answered as it must, 7 when one stopped, 1..5 for a wrong answer. */
static int webapi_past_1024_status(int lib_ctx, int user_ctx, int other)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		int64_t id = 0, prev = 0;
		do {
			if (sceNpWebApi2CreateRequest(user_ctx, "g", "/p", "GET", NULL, &id) != 0 || id <= 0)
				_exit(1);
			if (!prev && id > 1000)
				_exit(4);   /* the block must start well below the table's end */
			if (prev && id != prev + 1)
				_exit(2);
			if (sceNpWebApi2DeleteRequest(id) != 0)
				_exit(1);
			prev = id;
		} while (id < 1023);
		if (sceNpWebApi2CreateUserContext(lib_ctx, 0x1001) != 1024)
			_exit(3);
		if (sceNpWebApi2CreateRequest(user_ctx, "g", "/p", "GET", NULL, &id) != 0 || id != 1025)
			_exit(5);
		if (sceNpWebApi2SendRequest(id, NULL, 0, NULL) != (int)0x80553407 || sceNpWebApi2DeleteRequest(id) != 0)
			_exit(5);
		if (other)
			sceNpWebApi2CreateUserContext(lib_ctx, 0x1001);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int all_bytes_are(const uint8_t *p, size_t n, uint8_t v)
{
	for (size_t i = 0; i < n; i++)
		if (p[i] != v)
			return 0;
	return 1;
}

static void check_webapi2_requests(void)
{
	enum { INV = (int)0x80553402, UNF = (int)0x80553405, RNF = (int)0x80553406, NSI = (int)0x80553407,
	       ICP = (int)0x80553408 };
	const int64_t unknown = 999999;
	int checks0 = g_checks;
	struct { uint64_t length; const char *type; } json = { 16, "application/json; charset=utf-8" },
						      no_type = { 5, NULL }, empty = { 0, NULL };

	int lib = sceNpWebApi2Initialize(1, 0x1000);
	int u = sceNpWebApi2CreateUserContext(lib, 0x1001);
	expect("webapi2 requests: a user context follows its library context", u, lib + 1);

	/* ids: the next values of the shared counter, > 0 (title E's test, eboot.bin 0xb623da8) */
	int64_t r1 = -1, r2 = -1, r3 = -1, r = -5;
	expect("CreateRequest", sceNpWebApi2CreateRequest(u, "g", "/p", "GET", NULL, &r1), 0);
	expect("the request: the next id of the shared counter", r1, u + 1);
	expect("a request id is > 0", r1 > 0, 1);
	expect("CreateRequest with title E's content parameter",
	       sceNpWebApi2CreateRequest(u, "g", "/p", "POST", &json, &r2), 0);
	expect("the second request: the next id", r2, r1 + 1);

	/* check order: null strings, then the content parameter, then the user context */
	expect("a null api group, an unknown user context and a bad content parameter: INVALID_ARGUMENT first",
	       sceNpWebApi2CreateRequest((int)unknown, NULL, "/p", "GET", &no_type, &r), INV);
	expect("a null path", sceNpWebApi2CreateRequest(u, "g", NULL, "GET", NULL, &r), INV);
	expect("a null method", sceNpWebApi2CreateRequest(u, "g", "/p", NULL, NULL, &r), INV);
	expect("a length with no content type, on an unknown user context: INVALID_CONTENT_PARAMETER first",
	       sceNpWebApi2CreateRequest((int)unknown, "g", "/p", "GET", &no_type, &r), ICP);
	expect("an unknown user context", sceNpWebApi2CreateRequest((int)unknown, "g", "/p", "GET", NULL, &r), UNF);
	expect("a library context id as the user context", sceNpWebApi2CreateRequest(lib, "g", "/p", "GET", NULL, &r),
	       UNF);
	expect("the refusals wrote no id", r, -5);
	expect("control: length 0 with no content type is accepted",
	       sceNpWebApi2CreateRequest(u, "g", "/p", "GET", &empty, &r3), 0);
	expect("... and the refusals used no id", r3, r2 + 1);
	expect("a null request id pointer stops", webapi_req_status(WR_CREATE_NULL_ID, u, 0), 7);
	/* the order: the pointer before the user context (the stop, not USER_CONTEXT_NOT_FOUND);
	 * control: the same unknown user context with a pointer answers, it does not stop */
	expect("a null request id pointer on an unknown user context stops (checked before the user context)",
	       webapi_req_status(WR_CREATE_NULL_ID, (int)unknown, 0), 7);
	expect("control: the unknown user context with a pointer does not stop",
	       webapi_req_status(WR_CREATE, (int)unknown, 0), 0);
	expect("control: the same call with a pointer does not stop", webapi_req_status(WR_CREATE, u, 0), 0);

	/* headers: null strings before the request is looked at */
	expect("a header with a null name on an unknown request", sceNpWebApi2AddHttpRequestHeader(unknown, NULL, "v"),
	       INV);
	expect("a header with a null value", sceNpWebApi2AddHttpRequestHeader(r1, "n", NULL), INV);
	expect("a header on an unknown request", sceNpWebApi2AddHttpRequestHeader(unknown, "n", "v"), RNF);
	expect("a header on request 0", sceNpWebApi2AddHttpRequestHeader(0, "n", "v"), RNF);
	expect("a header before the send", sceNpWebApi2AddHttpRequestHeader(r2, "Content-Type", "x"), 0);

	/* send: signed out, nothing reaches PSN */
	expect("send: NOT_SIGNED_IN", sceNpWebApi2SendRequest(r2, "{}", 2, NULL), NSI);
	expect("send of an unknown request", sceNpWebApi2SendRequest(unknown, NULL, 0, NULL), RNF);
	expect("a header after the send stops", webapi_req_status(WR_HEADER, u, r2), 7);
	expect("control: a header on an unsent request does not stop", webapi_req_status(WR_HEADER, u, r3), 0);

	/* the response calls: argument checks, then the id, then a known request stops */
	uint8_t b[16];
	uint64_t len = 0;
	expect("ReadData null buffer", sceNpWebApi2ReadData(unknown, NULL, sizeof b), INV);
	expect("ReadData size 0", sceNpWebApi2ReadData(r2, b, 0), INV);
	expect("ReadData of an unknown request", sceNpWebApi2ReadData(unknown, b, sizeof b), RNF);
	expect("ReadData of a sent request stops", webapi_req_status(WR_READ, u, r2), 7);
	expect("ReadData of an unsent request stops", webapi_req_status(WR_READ, u, r3), 7);
	expect("header length null name", sceNpWebApi2GetHttpResponseHeaderValueLength(unknown, NULL, &len), INV);
	expect("header length null length", sceNpWebApi2GetHttpResponseHeaderValueLength(r2, "n", NULL), INV);
	expect("header length of an unknown request", sceNpWebApi2GetHttpResponseHeaderValueLength(unknown, "n", &len),
	       RNF);
	expect("header length of a known request stops", webapi_req_status(WR_LENGTH, u, r2), 7);
	expect("header value null name", sceNpWebApi2GetHttpResponseHeaderValue(unknown, NULL, (char *)b, sizeof b), INV);
	expect("header value null buffer", sceNpWebApi2GetHttpResponseHeaderValue(r2, "n", NULL, sizeof b), INV);
	expect("header value size 0", sceNpWebApi2GetHttpResponseHeaderValue(r2, "n", (char *)b, 0), INV);
	expect("header value of an unknown request", sceNpWebApi2GetHttpResponseHeaderValue(unknown, "n", (char *)b,
											    sizeof b), RNF);
	expect("header value of a known request stops", webapi_req_status(WR_VALUE, u, r2), 7);
	expect("control: the response calls on an unknown request in a fork do not stop",
	       webapi_req_status(WR_READ, u, unknown) | webapi_req_status(WR_LENGTH, u, unknown) |
	       webapi_req_status(WR_VALUE, u, unknown), 0);

	/* abort and delete */
	expect("abort of an unknown request", sceNpWebApi2AbortRequest(unknown), RNF);
	expect("abort", sceNpWebApi2AbortRequest(r2), 0);
	expect("abort again: the request is kept until deleted", sceNpWebApi2AbortRequest(r2), 0);
	expect("delete of an unknown request", sceNpWebApi2DeleteRequest(unknown), RNF);
	expect("delete", sceNpWebApi2DeleteRequest(r2), 0);
	expect("delete it again", sceNpWebApi2DeleteRequest(r2), RNF);
	expect("send of a deleted request", sceNpWebApi2SendRequest(r2, NULL, 0, NULL), RNF);
	expect("abort of a deleted request", sceNpWebApi2AbortRequest(r2), RNF);
	expect("control: send of a live request still NOT_SIGNED_IN", sceNpWebApi2SendRequest(r1, NULL, 0, NULL), NSI);

	/* push contexts (title E's eboot.bin 0xb64b71f zeroes 37 bytes first) */
	uint8_t pc[40];
	memset(pc, 0xA5, sizeof pc);
	expect("push context: null id", sceNpWebApi2PushEventCreatePushContext(u, NULL), INV);
	expect("push context: null id on an unknown user context",
	       sceNpWebApi2PushEventCreatePushContext((int)unknown, NULL), INV);
	expect("push context: an unknown user context", sceNpWebApi2PushEventCreatePushContext((int)unknown, pc), UNF);
	expect("push context: a library context id", sceNpWebApi2PushEventCreatePushContext(lib, pc), UNF);
	expect("push context: NOT_SIGNED_IN", sceNpWebApi2PushEventCreatePushContext(u, pc), NSI);
	expect("push context: its 37 bytes (and the next 3) untouched", all_bytes_are(pc, sizeof pc, 0xA5), 1);
	expect("start push context: null id", sceNpWebApi2PushEventStartPushContextCallback(u, NULL), INV);
	expect("delete push context: null id", sceNpWebApi2PushEventDeletePushContext(u, NULL), INV);
	expect("start push context stops", webapi_req_status(WR_PUSH_START, u, 0), 7);
	expect("delete push context stops", webapi_req_status(WR_PUSH_DELETE, u, 0), 7);
	expect("control: start with a null id in a fork does not stop", webapi_req_status(WR_PUSH_START_NULL, u, 0), 0);

	/* a deleted user context and a terminated library context take their requests */
	int u2 = sceNpWebApi2CreateUserContext(lib, 0x1002);
	int64_t q2 = -1;
	expect("a request on a second user context", sceNpWebApi2CreateRequest(u2, "g", "/p", "GET", NULL, &q2), 0);
	expect("control: it is live before its user context goes", sceNpWebApi2AbortRequest(q2), 0);
	expect("delete the second user context", sceNpWebApi2DeleteUserContext(u2), 0);
	expect("its request went with it (send)", sceNpWebApi2SendRequest(q2, NULL, 0, NULL), RNF);
	expect("its request went with it (delete)", sceNpWebApi2DeleteRequest(q2), RNF);
	expect("control: the first user context's request is still live", sceNpWebApi2AbortRequest(r3), 0);
	int lib2 = sceNpWebApi2Initialize(1, 0x1000);
	int u3 = sceNpWebApi2CreateUserContext(lib2, 0x1001);
	int64_t q3 = -1;
	expect("a request on another library context", sceNpWebApi2CreateRequest(u3, "g", "/p", "GET", NULL, &q3), 0);
	expect("control: it is live before its library context goes", sceNpWebApi2AbortRequest(q3), 0);
	expect("terminate that library context", sceNpWebApi2Terminate(lib2), 0);
	expect("its user context's request went with it", sceNpWebApi2SendRequest(q3, NULL, 0, NULL), RNF);
	expect("control: library context 1's request outlived it", sceNpWebApi2SendRequest(r1, NULL, 0, NULL), NSI);

	/* Ariel's bound: 64 live requests; a deleted slot is taken again */
	expect("free the block's requests", sceNpWebApi2DeleteRequest(r1) | sceNpWebApi2DeleteRequest(r3), 0);
	expect("64 live requests do not stop", webapi_live_status(u, 64, 0), 0);
	expect("a 65th live request stops", webapi_live_status(u, 65, 0), 7);
	expect("a deleted slot is reused (64 live, one deleted, one more)", webapi_live_status(u, 64, 1), 0);

	/* the shared counter past WEBAPI2_MAX_IDS (1024): requests go on, the other kinds take the
	 * last in-range id and then stop naming Ariel's limit */
	expect("requests past id 1024 work and a user context takes 1024", webapi_past_1024_status(lib, u, 0), 0);
	expect("a user context after 1025 stops (Ariel's table)", webapi_past_1024_status(lib, u, 1), 7);
	printf("[webapi2] requests and push contexts: %d checks\n", g_checks - checks0);
}

/* sceNetGetMacAddress's refusals (research/clean-room/lot6-tests.md, 8.3; rank 6: one emulator alone). No
 * call here is valid: a valid one reads the host's adapter */
enum { MAC_NULL = 1, MAC_FLAGS = 2, MAC_WROTE = 4 };
static int mac_faults(int (*f)(void *, int))
{
	static const int flags[] = { 1, 0x40, 0x100, INT32_MIN, -1 };
	uint8_t mac[6 + 10];                    /* the address and a guard */
	int faults = f(NULL, 0) != (int)0x80410116 || f(NULL, 0x40) != (int)0x80410116 ? MAC_NULL : 0;
	memset(mac, 0xd7, sizeof mac);
	for (unsigned k = 0; k < sizeof flags / sizeof *flags; k++)
		faults |= f(mac, flags[k]) != (int)0x80410116 ? MAC_FLAGS : 0;
	return faults | (all_bytes(mac, sizeof mac, 0xd7) ? 0 : MAC_WROTE);
}
static int mac_writes_first(void *mac, int flags)
{
	if (mac)
		memset(mac, 0, 6);
	return (int)0x80410116;
}
static int mac_low_byte(void *mac, int flags) { return !mac || flags & 0xff ? (int)0x80410116 : 0; }

int main(int argc, char **argv)
{
	/* `test_net webapi2`: the WebApi2 request block alone (the WEBAPI2_MUTATION builds) */
	if (argc > 1 && strcmp(argv[1], "webapi2") == 0) {
		check_webapi2_requests();
		printf("[net] %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}
	/* `test_net text`: the address text alone (the NET_TEXT_MUTATION builds) */
	if (argc > 1 && strcmp(argv[1], "text") == 0) {
		check_net_text();
		printf("[net] %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}
	/* `test_net netctl`: libSceNetCtl with no link alone (the NET_CTL_MUTATION build) */
	if (argc > 1 && strcmp(argv[1], "netctl") == 0) {
		fake_inputs();
		check_net_ctl();
		printf("[net] %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}
	/* refusals first: they must not use up an id */
	ariel_thread()->errno_bsd = 0;
	expect("sceNetPoolCreate size 0", sceNetPoolCreate("x", 0, 0), (int)0x80410116);
	expect("... sets errno EINVAL", ariel_thread()->errno_bsd, 22);
	expect("sceNetPoolCreate size -1", sceNetPoolCreate("x", -1, 0), (int)0x80410116);
	expect("sceSslInit 0", sceSslInit(0), (int)0x80020016);
	expect("sceHttp2Init count 0 (measured)", sceHttp2Init(1, 1, 0x80000, 0), (int)0x817B11FE);
	expect("sceHttp2Init 64 KiB pool (measured)", sceHttp2Init(1, 1, 0x10000, 1), (int)0x817B121D);

	/* PSN.prx's sequence (PSN.prx+0x2ecfc..0x2ed4d) */
	int pool = sceNetPoolCreate("PSN", 0x4000, 0);
	expect("sceNetPoolCreate: first id 1", pool, 1);
	int ssl = sceSslInit(0x60000);
	expect("sceSslInit: first id 1", ssl, 1);
	int http2 = sceHttp2Init(pool, ssl, 0x80000, 1);
	expect("sceHttp2Init: first id 1", http2, 1);
	int webapi = sceNpWebApi2Initialize(http2, 0x80000);
	expect("sceNpWebApi2Initialize: first id 1", webapi, 1);

	expect("second pool id 2", sceNetPoolCreate("second", 0x1000, 0), 2);

	/* pool stats and destroy (title C imports both; codes and layout measured on a PS5 by
	 * AnyPS5's note): the pool is checked before the pointer */
	uint64_t ps[4] = { 7, 7, 7, 7 };
	ariel_thread()->errno_bsd = 0;
	expect("net pool stats of pool 2", sceNetGetMemoryPoolStats(2, ps), 0);
	expect("... size 0x1000, 4 bytes in use and at the peak, the 4th word untouched",
	       ps[0] == 0x1000 && ps[1] == 4 && ps[2] == 4 && ps[3] == 7, 1);
	expect("net pool stats null", sceNetGetMemoryPoolStats(2, NULL), (int)0x80410116);
	expect("net pool stats of no pool, null: the pool first (EBADF)", sceNetGetMemoryPoolStats(9, NULL),
	       (int)0x80410109);
	expect("... errno EBADF", ariel_thread()->errno_bsd, 9);
	expect("net pool stats of id 0", sceNetGetMemoryPoolStats(0, ps), (int)0x80410109);
	int pool3 = sceNetPoolCreate("third", 0x2000, 0);
	expect("third pool id 3", pool3, 3);
	expect("destroy pool 3", sceNetPoolDestroy(pool3), 0);
	expect("destroy it again", sceNetPoolDestroy(pool3), (int)0x80410109);
	expect("its stats are gone", sceNetGetMemoryPoolStats(pool3, ps), (int)0x80410109);
	expect("destroy id 65", sceNetPoolDestroy(65), (int)0x80410109);
	expect("ids are not reused: 4", sceNetPoolCreate("fourth", 0x100, 0), 4);
	expect("pool 1 untouched", sceNetGetMemoryPoolStats(pool, ps) == 0 && ps[0] == 0x4000, 1);
	/* a pool per request, as title H makes (board run 20261115-103536): ids past Ariel's table
	 * size, the destroyed ones not given out again, the live ones still found */
	int cycle_ok = 1;
	for (int i = 0; i < 100; i++) {
		int id = sceNetPoolCreate("cycle", 0x100, 0);
		cycle_ok &= id == 5 + i && sceNetPoolDestroy(id) == 0 && sceNetPoolDestroy(id) == (int)0x80410109;
	}
	expect("100 pools made and destroyed: ids 5..104, each destroyed once", cycle_ok, 1);
	expect("the next id is 105", sceNetPoolCreate("after", 0x300, 0), 105);
	expect("pool 105 found", sceNetGetMemoryPoolStats(105, ps) == 0 && ps[0] == 0x300, 1);
	expect("pool 1 still found", sceNetGetMemoryPoolStats(pool, ps) == 0 && ps[0] == 0x4000, 1);
	expect("pool 4 still found", sceNetGetMemoryPoolStats(4, ps) == 0 && ps[0] == 0x100, 1);

	expect("GetMacAddress: no refusal missed", mac_faults(sceNetGetMacAddress), 0);
	expect("control (written before the checks): seen", mac_faults(mac_writes_first), MAC_WROTE);
	expect("control (the flags' low byte alone): seen", mac_faults(mac_low_byte), MAC_FLAGS);
	/* the address itself, from fake sysfs trees: no check asks for the host's own adapter */
	check_host_mac();
	expect("second ssl context 2", sceSslInit(0x10000), 2);
	/* sceSslTerm (AnyPS5 Export.cpp:711-718 and its note, measured): 0, then INVALID_ID */
	expect("sceSslTerm of a live context", sceSslTerm(2), 0);
	expect("a second sceSslTerm: INVALID_ID", sceSslTerm(2), (int)0x8095F006);
	expect("sceSslTerm of an unknown id: INVALID_ID", sceSslTerm(99), (int)0x8095F006);
	expect("sceSslTerm of 0: INVALID_ID", sceSslTerm(0), (int)0x8095F006);
	expect("ids are not reused: next 3", sceSslInit(0x10000), 3);
	/* a context per request, as title H makes (board run 20261115-103536, the 17th stopped):
	 * ids count past Ariel's table size and are not reused (AnyPS5 Export.cpp:705-708) */
	int ssl_live = sceSslInit(0x1000);
	expect("a context kept live across the cycle: 4", ssl_live, 4);
	int ssl_ok = 1;
	for (int i = 0; i < 40; i++) {
		int id = sceSslInit(0x200000);
		ssl_ok &= id == 5 + i && sceSslTerm(id) == 0 && sceSslTerm(id) == (int)0x8095F006;
	}
	expect("40 contexts made and terminated: ids 5..44", ssl_ok, 1);
	expect("the next context is 45", sceSslInit(0x1000), 45);
	expect("a terminated id stays unknown", sceSslTerm(20), (int)0x8095F006);
	expect("context 4 still found", sceSslTerm(ssl_live), 0);
	expect("context 45 still found", sceSslTerm(45), 0);
	expect("second http2 context 2", sceHttp2Init(2, 2, 0x40000, 32), 2);
	expect("second webapi2 context 2", sceNpWebApi2Initialize(2, 0x10000), 2);
	expect("user context: the next id of the shared counter, 3", sceNpWebApi2CreateUserContext(webapi, 0x1001), 3);
	expect("library context after it: 4", sceNpWebApi2Initialize(1, 0x1000), 4);
	expect("user context on context 4: 5", sceNpWebApi2CreateUserContext(4, 0x1001), 5);
	expect("user context on an unknown library context stops", user_ctx_status(9), 7);
	expect("user context on a user context (3) stops", user_ctx_status(3), 7);
	expect("user context control: library context 2 does not stop", user_ctx_status(2), 0);
	/* the bound of 16 counts live library contexts (3 now: 1, 2, 4), not every id */
	expect("a library context after 20 more ids does not stop", many_ids_status(webapi, 20, 1), 0);
	expect("13 more library contexts (16 live) do not stop", many_ids_status(webapi, 0, 13), 0);
	expect("a 17th live library context stops", many_ids_status(webapi, 0, 14), 7);

	/* push events (title C's eboot.bin+0x67f9a5a..0x67f9a6c: CreateHandle on its library
	 * context; ids: library contexts 1, 2, 4, user contexts 3 (on 1) and 5 (on 4)) */
	enum { NF = (int)0x80553404, NH = (int)0x8055340D, INV = (int)0x80553402 };
	expect("push handle on an unknown library context", sceNpWebApi2PushEventCreateHandle(999), NF);
	expect("push handle on a user context", sceNpWebApi2PushEventCreateHandle(3), NF);
	int h = sceNpWebApi2PushEventCreateHandle(webapi);
	expect("push handle: the next id of the shared counter, 6", h, 6);
	int f = sceNpWebApi2PushEventCreateFilter(webapi, h, "svc", 0, g_filter_param, 1);
	expect("filter: 7", f, 7);
	expect("a null callback, before any id", sceNpWebApi2PushEventRegisterCallback(999, 999, NULL, NULL), INV);
	expect("a null push context callback", sceNpWebApi2PushEventRegisterPushContextCallback(3, f, NULL, NULL), INV);
	int cb = sceNpWebApi2PushEventRegisterCallback(3, f, (void *)expect, NULL);
	expect("callback: 8 (the refusals used no id)", cb, 8);
	int pcb = sceNpWebApi2PushEventRegisterPushContextCallback(3, f, (void *)expect, NULL);
	expect("push context callback: 9", pcb, 9);
	expect("callback on user context 5 with a filter of another library context stops", webapi_status(W_CB, 5, f), 7);
	expect("callback control: user context 3, filter 7 does not stop", webapi_status(W_CB, 3, f), 0);
	expect("unregister a push context callback as a push event callback stops", webapi_status(W_UNREG_CB, 3, pcb), 7);
	expect("unregister on another user context stops", webapi_status(W_UNREG_PCB, 5, pcb), 7);
	expect("unregister control: the right kind does not stop", webapi_status(W_UNREG_CB, 3, cb), 0);
	expect("unregister callback", sceNpWebApi2PushEventUnregisterCallback(3, cb), 0);
	expect("unregister it again stops", webapi_status(W_UNREG_CB, 3, cb), 7);
	expect("filter with no parameter stops", webapi_status(W_FILTER_NULL, webapi, h), 7);
	expect("filter with 0 parameters stops", webapi_status(W_FILTER_EMPTY, webapi, h), 7);
	expect("filter on a handle of another library context stops", webapi_status(W_FILTER, 4, h), 7);
	expect("filter control: its own handle does not stop", webapi_status(W_FILTER, webapi, h), 0);
	expect("delete handle on another library context", sceNpWebApi2PushEventDeleteHandle(4, h), NH);
	expect("delete handle on an unknown library context", sceNpWebApi2PushEventDeleteHandle(999, h), NF);
	expect("delete a filter id as a handle", sceNpWebApi2PushEventDeleteHandle(webapi, f), NH);
	expect("delete handle", sceNpWebApi2PushEventDeleteHandle(webapi, h), 0);
	expect("delete it again", sceNpWebApi2PushEventDeleteHandle(webapi, h), NH);
	expect("filter on a deleted handle stops", webapi_status(W_FILTER, webapi, h), 7);
	expect("delete filter on another library context stops", webapi_status(W_DEL_FILTER, 4, f), 7);
	expect("delete filter", sceNpWebApi2PushEventDeleteFilter(webapi, f), 0);
	expect("delete it again stops", webapi_status(W_DEL_FILTER, webapi, f), 7);
	/* Terminate takes every object its library context owns */
	int h4 = sceNpWebApi2PushEventCreateHandle(4);
	int f4 = sceNpWebApi2PushEventCreateFilter(4, h4, NULL, 0, g_filter_param, 1);
	expect("callback on context 4: 12", sceNpWebApi2PushEventRegisterCallback(5, f4, (void *)expect, NULL), 12);
	expect("terminate an unknown library context", sceNpWebApi2Terminate(999), NF);
	expect("terminate a user context id", sceNpWebApi2Terminate(5), NF);
	expect("terminate library context 4", sceNpWebApi2Terminate(4), 0);
	expect("terminate it again", sceNpWebApi2Terminate(4), NF);
	expect("its handle went with it", sceNpWebApi2PushEventDeleteHandle(4, h4), NF);
	expect("its user context went with it (delete stops)", webapi_status(W_DEL_USER, 5, 0), 7);
	expect("its callback went with it (unregister stops)", webapi_status(W_UNREG_CB, 5, 12), 7);
	expect("delete-user control: user context 3 does not stop", webapi_status(W_DEL_USER, 3, 0), 0);
	expect("context 1's push context callback outlived context 4",
	       webapi_status(W_UNREG_PCB, 3, pcb), 0);
	expect("delete user context 3", sceNpWebApi2DeleteUserContext(3), 0);
	expect("its push context callback went with it (unregister stops)", webapi_status(W_UNREG_PCB, 3, pcb), 7);
	check_webapi2_requests();

	/* libSceHttp2 templates and requests (title C's eboot.bin+0x13fbd60: context, user agent,
	 * version 2, proxy flag 1); handles share the context counter: contexts 1 and 2 exist */
	expect("template on an unknown context", sceHttp2CreateTemplate(9, "UA", 2, 1), (int)0x817B1100);
	expect("template on id 0", sceHttp2CreateTemplate(0, "UA", 2, 1), (int)0x817B1100);
	int tmpl = sceHttp2CreateTemplate(http2, "UA/1.0", 2, 1);
	expect("template: the next id of the shared counter, 3", tmpl, 3);
	expect("a template is not a context", sceHttp2CreateTemplate(tmpl, "UA", 2, 1), (int)0x817B1100);
	expect("template version 0 stops", stop_status(T_TEMPLATE_V0, http2), 7);
	expect("template proxy flag 2 stops", stop_status(T_TEMPLATE_PROXY2, http2), 7);
	expect("template control: version 3, flag 0 does not stop", stop_status(T_TEMPLATE_OK, http2), 0);
	expect("connect timeout", sceHttp2SetConnectTimeOut(tmpl, 5000000), 0);
	expect("send timeout", sceHttp2SetSendTimeOut(tmpl, 6000000), 0);
	expect("recv timeout", sceHttp2SetRecvTimeOut(tmpl, 7000000), 0);
	expect("resolve timeout", sceHttp2SetResolveTimeOut(tmpl, 8000000), 0);
	expect("resolve retry", sceHttp2SetResolveRetry(tmpl, 2), 0);
	expect("redirect callback", sceHttp2SetRedirectCallback(tmpl, (void *)expect, NULL), 0);
	expect("timeout on an unknown id", sceHttp2SetConnectTimeOut(99, 1), (int)0x817B1100);
	expect("a zero timeout stops", stop_status(T_TIMEOUT_ZERO, tmpl), 7);
	expect("a timeout on a context stops", stop_status(T_TIMEOUT_CTX, http2), 7);
	expect("a negative retry stops", stop_status(T_RETRY_NEG, tmpl), 7);
	expect("context default connect timeout 30 s", ariel_http2_timeout(http2, 0), 30000000);
	expect("header mode 2", sceHttp2AddRequestHeader(tmpl, "X-A", "1", 2), (int)0x817B11FE);
	expect("header Connection", sceHttp2AddRequestHeader(tmpl, "CONNECTION", "close", 0), (int)0x804311FE);
	expect("header on a context: invalid id", sceHttp2AddRequestHeader(http2, "X-A", "1", 0), (int)0x817B1100);
	expect("header X-A", sceHttp2AddRequestHeader(tmpl, "X-A", "1", 0), 0);
	expect("header x-a added (mode 1)", sceHttp2AddRequestHeader(tmpl, "x-a", "2", 1), 0);
	int n = 0;
	ariel_http2_header(tmpl, "x-a", &n);
	expect("two x-a headers, name in lower case", n, 2);
	expect("header X-A replaced (mode 0)", sceHttp2AddRequestHeader(tmpl, "X-a", "3", 0), 0);
	const char *hv = ariel_http2_header(tmpl, "x-a", &n);
	expect("one x-a after the replace, value 3", n == 1 && hv[0] == '3', 1);
	expect("header Upgrade stops", stop_status(T_HEADER_UPGRADE, tmpl), 7);
	expect("header value with CR LF stops", stop_status(T_HEADER_CRLF, tmpl), 7);
	expect("header control: TE trailers does not stop", stop_status(T_HEADER_TE, tmpl), 0);

	expect("request on a context", sceHttp2CreateRequestWithURL(http2, "GET", "http://a/", 0), (int)0x817B1100);
	int req = sceHttp2CreateRequestWithURL(tmpl, "GET", "https://example.com/", 0);
	expect("request: next id 4", req, 4);
	expect("the request copies the template's connect timeout", ariel_http2_timeout(req, 0), 5000000);
	expect("... and its resolve timeout", ariel_http2_timeout(req, 3), 8000000);
	hv = ariel_http2_header(req, "x-a", &n);
	expect("... and its header", n == 1 && hv[0] == '3', 1);
	expect("a request setting stays on the request", sceHttp2SetRecvTimeOut(req, 9), 0);
	expect("... the template keeps 7 s", ariel_http2_timeout(tmpl, 2), 7000000);
	expect("a request is not a template", sceHttp2CreateRequestWithURL(req, "GET", "http://a/", 0), (int)0x817B1100);
	expect("delete request", sceHttp2DeleteRequest(req), 0);
	expect("delete it again", sceHttp2DeleteRequest(req), (int)0x817B1100);
	expect("delete a template as a request", sceHttp2DeleteRequest(tmpl), (int)0x817B1100);
	int req2 = sceHttp2CreateRequestWithURL(tmpl, "POST", "http://a/b", 12);
	expect("ids are not reused: 5", req2, 5);
	expect("delete the template", sceHttp2DeleteTemplate(tmpl), 0);
	expect("its request went with it", sceHttp2DeleteRequest(req2), (int)0x817B1100);
	expect("delete the template again", sceHttp2DeleteTemplate(tmpl), (int)0x817B1100);

	uint64_t st[4] = { 7, 7, 7, 0x0000000700000007ull };
	expect("pool stats null", sceHttp2GetMemoryPoolStats(http2, NULL), (int)0x817B1225);
	expect("pool stats", sceHttp2GetMemoryPoolStats(http2, st), 0);
	expect("pool size, nothing in use, bytes 28-31 untouched", st[0] == 0x80000 && !st[1] && !st[2] &&
	       st[3] == 0x0000000700000000ull, 1);
	expect("pool stats of an unknown context", sceHttp2GetMemoryPoolStats(9, st), (int)0x817B1100);
	expect("... zeroed", st[0] | st[1] | st[2], 0);
	int t2 = sceHttp2CreateTemplate(2, "UA", 1, 0);
	int r2 = sceHttp2CreateRequestWithURL(t2, "GET", "http://a/", 0);
	expect("term context 2", sceHttp2Term(2), 0);
	expect("its template went with it", sceHttp2DeleteTemplate(t2), (int)0x817B1100);
	expect("and the template's request", sceHttp2DeleteRequest(r2), (int)0x817B1100);
	expect("term it again", sceHttp2Term(2), (int)0x817B1100);
	expect("term a request id", sceHttp2Term(r2), (int)0x817B1100);
	expect("context 1 untouched", sceHttp2GetMemoryPoolStats(http2, st), 0);


	/* libSceNetCtl offline, libSceRandom, libSceRemoteplay (net_ctl.c, random.c, remoteplay.c) */
	unsigned char info[256], rnd[65], rnd2[64];
	expect("netctl info null", sceNetCtlGetInfo(1, NULL), (int)0x80412107);
	expect("netctl code 0", sceNetCtlGetInfo(0, info), (int)0x80412106);
	expect("netctl code 22", sceNetCtlGetInfo(22, info), (int)0x80412106);
	fake_inputs();
	expect("netctl ip address: not connected", sceNetCtlGetInfo(14, info), (int)0x80412108);
	expect("netctl link: not connected", sceNetCtlGetInfo(4, info), (int)0x80412108);
	check_net_ctl();
	check_net_ctl_link();
	check_resolver();
	check_resolver_step3();
	char rm[96];
	snprintf(rm, sizeof rm, "rm -rf %s", g_fake_dir);
	if (system(rm))
		printf("[net] note: %s left behind\n", g_fake_dir);
	memset(rnd, 0, sizeof rnd);
	memset(rnd2, 0, sizeof rnd2);
	expect("random null", sceRandomGetRandomNumber(NULL, 4), (int)0x817C0016);
	expect("random 65 bytes refused", sceRandomGetRandomNumber(rnd, 65), (int)0x817C0016);
	expect("random 64 bytes", sceRandomGetRandomNumber(rnd, 64), 0);
	sceRandomGetRandomNumber(rnd2, 64);
	expect("two draws differ, byte 64 untouched", memcmp(rnd, rnd2, 64) != 0 && rnd[64] == 0, 1);
	int rps = 7;
	expect("remoteplay status before init", sceRemoteplayGetConnectionStatus(1, &rps), (int)0x80FC0004);
	expect("remoteplay init, small heap", sceRemoteplayInitialize(rnd, 0x100), (int)0x80FC0001);
	expect("remoteplay init", sceRemoteplayInitialize(NULL, 0), 0);
	expect("remoteplay init again", sceRemoteplayInitialize(NULL, 0), (int)0x80FC0003);
	expect("remoteplay status null", sceRemoteplayGetConnectionStatus(1, NULL), (int)0x80FC0001);
	expect("remoteplay status", sceRemoteplayGetConnectionStatus(1, &rps), 0);
	expect("remoteplay disconnected", rps, 0);
	check_net_sockets();
	check_net_b1();
	check_net_epoll();
	check_net_sockinfo();
	check_net_wait();
	check_net_abort();
	check_net_byteorder();
	check_net_title_e();
	/* control: a negative error code must not pass a check that wants an id */
	g_checks++;
	int r = sceNetPoolCreate("x", 0, 0);
	if (r > 0) {
		printf("[bad] control: a refused pool looked like an id\n");
		g_bad++;
	} else {
		printf("[net] control (must fail): a refused pool gives %#x, not an id: seen\n", (unsigned)r);
	}
	printf("[net] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
