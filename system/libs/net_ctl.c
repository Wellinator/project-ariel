// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNetCtl, the console's network state, as specified in
 * research/libSceNetCtl-spec.md. Class B of the coverage table.
 *
 * The state is the board's (sdk/PROPOSAL-net.md 2A, the switch, 2026-11-13; until then a console
 * with no link, the author's choice of 2026-11-11): IP obtained when the board has a default
 * route whose interface holds an IPv4 address, else disconnected, the console with its cable out.
 * net_ctl_connected() is the one place that answers it; the sockets (kernel_socket.c) reach the
 * board's network in the same step.
 *
 * Sources (evidence levels per docs/PS5-ALIGNMENT.md):
 *  - AnyPS5 6c1efc7 core/libs/prx/libSceNetCtl/Export.cpp and docs/dev/debt/libSceNetCtl.md: the
 *    error codes (0x80412103 CALLBACK_MAX, 0x80412104 ID_NOT_FOUND, 0x80412105 INVALID_ID,
 *    0x80412106 INVALID_CODE, 0x80412107 INVALID_ADDR, 0x80412108 NOT_CONNECTED, 0x80412111
 *    INVALID_SIZE), the eight callback slots with the slot as the id, the 16-byte NAT info
 *    checked by its size word, the library found initialized by titles that never import
 *    sceNetCtlInit (title C does not either) and sceNetCtlTerm a no-op in the module it read.
 *  - The event a callback receives (1 DISCONNECTED, 3 IPOBTAINED) once per change of state, the
 *    first time on the first check after it registers: AnyPS5 following KytyPS5's state model
 *    (level 5, two emulators; console timing unverified). Kyty 4733b7e answers state 0 too.
 *  - Title C (eboot.bin+0x50f5e2): registers one callback with its network object and keeps the
 *    id; ignores the result. Its worker thread calls sceNetCtlCheckCallback; the callback calls
 *    sceNetCtlGetState and queues the event; the worker then asks sceNetCtlGetInfo for the link
 *    (4) and the device (1). Its destructor unregisters (eboot.bin+0x517ce6); its network
 *    shutdown calls sceNetCtlTerm (eboot.bin+0x8dcf0d).
 *  - The info values (a 32-bit word at the start of the 256-byte SceNetCtlInfo): device 0 wired,
 *    1 wireless (title C's reading, it stores 7 for 0 and 4 for 1; AnyPS5 NET_CTL_DEVICE_WIRED 0),
 *    link 1 connected (AnyPS5 Export.cpp:104, NET_CTL_LINK_CONNECTED, level 3).
 *  - Codes 14 IP_ADDRESS and 15 NETMASK (2026-11-30): the dotted IPv4 text in a char[16] member at
 *    the start of the info (a union, every member at offset 0), its 16 bytes written whole,
 *    zero after the text, bytes 16..255 untouched: the member-size rule of codes 1 and 4's word
 *    (:847-849); AnyPS5's text answer fills the 16-byte member the same way (Export.cpp:851-856,
 *    level 3). The numbers and the member: the OpenOrbis PS4 toolchain 0a1aaf9
 *    include/orbis/NetCtl.h (IP_ADDRESS 14, NETMASK 15, union OrbisNetCtlInfo ip_address[16],
 *    netmask[16]) and onionHEN 2e8fe6a source/include/ps5/net_ctl.h, a PS5 payload header
 *    (SCE_NET_CTL_INFO_IP_ADDRESS 14, SCE_NET_CTL_IPV4_ADDR_STR_LEN 16), both read for facts only
 *    (GPL-3.0, no code copied; level 2). Title E's own call sites (rank 2) read both codes as text
 *    with inet_pton(AF_INET) (research/libSceNetCtl-spec.md).
 *  - Title E (2026-11-25): sceNetCtlGetResult, AnyPS5 5e58891 Export.cpp:1161-1169 (below).
 *  - The board's routes: Linux's /proc/net/route, one line per route after a header, "Iface
 *    Destination Gateway Flags RefCnt Use Metric Mask MTU Window IRTT", the addresses in hex as
 *    the kernel holds them (net/ipv4/fib_trie.c fib_route_seq_show); a default route has
 *    destination and mask 0 and the flag RTF_UP 0x1 (include/uapi/linux/route.h).
 *  - Title I (2026-12-24): sceNetCtlInit, Kyty and the title's call site (below).
 */
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "process.h"

#define NET_CTL_ERROR_CALLBACK_MAX   ((int)0x80412103u)
#define NET_CTL_ERROR_ID_NOT_FOUND   ((int)0x80412104u)
#define NET_CTL_ERROR_INVALID_ID     ((int)0x80412105u)
#define NET_CTL_ERROR_INVALID_CODE   ((int)0x80412106u)
#define NET_CTL_ERROR_INVALID_ADDR   ((int)0x80412107u)
#define NET_CTL_ERROR_NOT_CONNECTED  ((int)0x80412108u)
#define NET_CTL_ERROR_INVALID_SIZE   ((int)0x80412111u)
#define NET_CTL_INFO_FIRST           1
#define NET_CTL_INFO_LAST            21
#define NET_CTL_STATE_DISCONNECTED   0
#define NET_CTL_STATE_IPOBTAINED     3
#define NET_CTL_EVENT_DISCONNECTED   1
#define NET_CTL_EVENT_IPOBTAINED     3
#define NET_CTL_CALLBACKS            8
#define NET_CTL_INFO_DEVICE          1
#define NET_CTL_INFO_LINK            4
#define NET_CTL_INFO_IP_ADDRESS      14
#define NET_CTL_INFO_NETMASK         15
#define NET_CTL_IPV4_ADDR_STR_LEN    16
#define NET_CTL_DEVICE_WIRED         0
#define NET_CTL_DEVICE_WIRELESS      1
#define NET_CTL_LINK_CONNECTED       1

struct net_ctl_nat_info {            /* SceNetCtlNatInfo, 16 bytes (AnyPS5 SceTypes.hpp:1433) */
	uint32_t size;
	int32_t stun_status;
	int32_t nat_type;
	uint32_t mapped_addr;
};
_Static_assert(sizeof(struct net_ctl_nat_info) == 16, "SceNetCtlNatInfo is 16 bytes");

typedef void (*net_ctl_callback)(int event, void *arg);

struct net_ctl_slot {
	net_ctl_callback func;
	void *arg;
	int last_event;                 /* the last event this callback received, 0 = none yet */
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct net_ctl_slot g_slots[NET_CTL_CALLBACKS];
static int g_init_called;               /* sceNetCtlInit answered, no sceNetCtlTerm since */

/* NET_CTL_MUTATION (test builds only, system/Makefile): 0 in every real build. 1: a removed callback
 * is still called until its slot is used again; 2: a second sceNetCtlInit answers 0 instead of
 * stopping; so system/test_net.c can show that it sees them */
#ifndef NET_CTL_MUTATION
#define NET_CTL_MUTATION 0
#endif
#if NET_CTL_MUTATION == 1
static struct net_ctl_slot g_removed[NET_CTL_CALLBACKS];
#endif

/*
 * The board's link: the default route (lowest metric among those up) whose interface is up, not
 * loopback and holds an IPv4 address. 1 and *out filled, or 0. The inputs are parameters so the
 * test can give fake ones (as the MAC test does with /sys/class/net). Exported for test_net.
 */
struct ariel_net_link {
	char ifname[IF_NAMESIZE];
	uint32_t addr;                  /* network order */
	int wireless;
	uint32_t mask;                  /* network order, the interface's netmask */
	int has_mask;                   /* getifaddrs gave a netmask for that address */
};

static int is_wireless(const char *sysfs, const char *ifname)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s/wireless", sysfs, ifname);
	if (access(path, F_OK) == 0)
		return 1;
	snprintf(path, sizeof path, "%s/%s/phy80211", sysfs, ifname);
	return access(path, F_OK) == 0;
}

int ariel_net_ctl_link(const char *route, const struct ifaddrs *list, const char *sysfs,
		       struct ariel_net_link *out)
{
	FILE *f = fopen(route, "r");
	if (!f)
		return 0;
	char line[256], best[IF_NAMESIZE] = "";
	long best_metric = -1;
	if (!fgets(line, sizeof line, f)) {     /* the header */
		fclose(f);
		return 0;
	}
	while (fgets(line, sizeof line, f)) {
		char ifname[IF_NAMESIZE + 1];
		unsigned dest, gateway, flags, mask;
		int refcnt;
		unsigned use;
		long metric;
		if (sscanf(line, "%16s %x %x %x %d %u %ld %x", ifname, &dest, &gateway, &flags, &refcnt, &use,
			   &metric, &mask) != 8)
			continue;
		if (dest || mask || !(flags & 0x1) || strlen(ifname) >= IF_NAMESIZE)
			continue;
		const struct ifaddrs *i;
		for (i = list; i; i = i->ifa_next)
			if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && !strcmp(i->ifa_name, ifname) &&
			    (i->ifa_flags & IFF_UP) && !(i->ifa_flags & IFF_LOOPBACK))
				break;
		if (!i || (best_metric >= 0 && metric >= best_metric))
			continue;
		best_metric = metric;
		snprintf(best, sizeof best, "%s", ifname);
		snprintf(out->ifname, sizeof out->ifname, "%s", ifname);
		out->addr = ((const struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr;
		out->has_mask = i->ifa_netmask && i->ifa_netmask->sa_family == AF_INET;
		out->mask = out->has_mask ? ((const struct sockaddr_in *)i->ifa_netmask)->sin_addr.s_addr : 0;
	}
	fclose(f);
	if (best_metric < 0)
		return 0;
	out->wireless = is_wireless(sysfs, best);
	return 1;
}

/* the inputs; the test points them at fake ones (a list of its own replaces getifaddrs's) */
const char *ariel_net_ctl_route = "/proc/net/route";
const char *ariel_net_ctl_sysfs = "/sys/class/net";
const struct ifaddrs *ariel_net_ctl_ifaddrs;

/* whether the console has an IP address, read at each call (a cable pulled shows at once) */
static int net_ctl_link_now(struct ariel_net_link *link)
{
	if (ariel_net_ctl_ifaddrs)
		return ariel_net_ctl_link(ariel_net_ctl_route, ariel_net_ctl_ifaddrs, ariel_net_ctl_sysfs, link);
	struct ifaddrs *list;
	if (getifaddrs(&list))
		return 0;
	int r = ariel_net_ctl_link(ariel_net_ctl_route, list, ariel_net_ctl_sysfs, link);
	freeifaddrs(list);
	return r;
}

static int net_ctl_connected(void)
{
	struct ariel_net_link link;
	return net_ctl_link_now(&link);
}

int sceNetCtlGetInfo(int code, void *info)
{
	ARIEL_CALL_HOT("%d, %p", code, info);
	if (!info)
		return NET_CTL_ERROR_INVALID_ADDR;
	if (code < NET_CTL_INFO_FIRST || code > NET_CTL_INFO_LAST)
		return NET_CTL_ERROR_INVALID_CODE;
	struct ariel_net_link link;
	if (!net_ctl_link_now(&link))
		return NET_CTL_ERROR_NOT_CONNECTED;
	uint32_t word;
	switch (code) {
	case NET_CTL_INFO_DEVICE:
		word = link.wireless ? NET_CTL_DEVICE_WIRELESS : NET_CTL_DEVICE_WIRED;
		break;
	case NET_CTL_INFO_LINK:
		word = NET_CTL_LINK_CONNECTED;
		break;
	case NET_CTL_INFO_NETMASK:
		if (!link.has_mask) {
			ariel_stop("sceNetCtlGetInfo: info code 15 with no netmask on the route's interface "
				   "(research/libSceNetCtl-spec.md)\n");
			return NET_CTL_ERROR_INVALID_CODE;
		}
		/* fall through */
	case NET_CTL_INFO_IP_ADDRESS: {
		/* the whole 16-byte member: the dotted text, zero bytes after it; bytes 16..255 untouched */
		char member[NET_CTL_IPV4_ADDR_STR_LEN] = { 0 };
		struct in_addr a = { code == NET_CTL_INFO_IP_ADDRESS ? link.addr : link.mask };
		if (!inet_ntop(AF_INET, &a, member, sizeof member)) {
			ariel_stop("sceNetCtlGetInfo: an IPv4 address with no text form "
				   "(research/libSceNetCtl-spec.md)\n");
			return NET_CTL_ERROR_INVALID_CODE;
		}
		memcpy(info, member, sizeof member);
		return 0;
	}
	default: {
		char why[200];
		snprintf(why, sizeof why, "sceNetCtlGetInfo: info code %d on a connected console (not asked by "
			 "a title yet; research/libSceNetCtl-spec.md)\n", code);
		ariel_stop(why);
		return NET_CTL_ERROR_INVALID_CODE;
	}
	}
	memcpy(info, &word, sizeof word);
	return 0;
}

int sceNetCtlGetState(int *state)
{
	ARIEL_CALL_HOT("%p", (void *)state);
	if (!state)
		return NET_CTL_ERROR_INVALID_ADDR;
	*state = net_ctl_connected() ? NET_CTL_STATE_IPOBTAINED : NET_CTL_STATE_DISCONNECTED;
	return 0;
}

int sceNetCtlRegisterCallback(net_ctl_callback func, void *arg, int *cid)
{
	ARIEL_CALL("%p, %p, %p", (void *)func, arg, (void *)cid);
	if (!func || !cid)
		return NET_CTL_ERROR_INVALID_ADDR;
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < NET_CTL_CALLBACKS; i++) {
		if (!g_slots[i].func) {
			g_slots[i] = (struct net_ctl_slot){ func, arg, 0 };
#if NET_CTL_MUTATION == 1
			g_removed[i] = (struct net_ctl_slot){ 0 };
#endif
			pthread_mutex_unlock(&g_lock);
			*cid = i;
			return 0;
		}
	}
	pthread_mutex_unlock(&g_lock);
	return NET_CTL_ERROR_CALLBACK_MAX;
}

int sceNetCtlUnregisterCallback(int cid)
{
	ARIEL_CALL("%d", cid);
	if (cid < 0 || cid >= NET_CTL_CALLBACKS)
		return NET_CTL_ERROR_INVALID_ID;
	pthread_mutex_lock(&g_lock);
	int r = g_slots[cid].func ? 0 : NET_CTL_ERROR_ID_NOT_FOUND;
#if NET_CTL_MUTATION == 1
	if (g_slots[cid].func)
		g_removed[cid] = g_slots[cid];
#endif
	g_slots[cid] = (struct net_ctl_slot){ 0 };
	pthread_mutex_unlock(&g_lock);
	return r;
}

/*
 * The callbacks run on the caller's thread, in this call, outside the lock (a callback may call
 * GetState, as title C's does, or unregister itself).
 */
int sceNetCtlCheckCallback(void)
{
	ARIEL_CALL_HOT("");
	int event = net_ctl_connected() ? NET_CTL_EVENT_IPOBTAINED : NET_CTL_EVENT_DISCONNECTED;
	struct net_ctl_slot due[NET_CTL_CALLBACKS];
	int n = 0;
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < NET_CTL_CALLBACKS; i++) {
		if (g_slots[i].func && g_slots[i].last_event != event) {
			g_slots[i].last_event = event;
			due[n++] = g_slots[i];
		}
#if NET_CTL_MUTATION == 1
		if (g_removed[i].func && g_removed[i].last_event != event) {
			g_removed[i].last_event = event;
			due[n++] = g_removed[i];
		}
#endif
	}
	pthread_mutex_unlock(&g_lock);
	for (int i = 0; i < n; i++)
		due[i].func(event, due[i].arg);
	return 0;
}

int sceNetCtlGetNatInfo(void *info)
{
	ARIEL_CALL("%p", info);
	if (!info)
		return NET_CTL_ERROR_INVALID_ADDR;
	if (((struct net_ctl_nat_info *)info)->size != sizeof(struct net_ctl_nat_info))
		return NET_CTL_ERROR_INVALID_SIZE;
	if (!net_ctl_connected())
		return NET_CTL_ERROR_NOT_CONNECTED;
	ariel_stop("sceNetCtlGetNatInfo: a connected console's NAT type (no source for the console's STUN "
		   "probe; research/libSceNetCtl-spec.md)\n");
	return NET_CTL_ERROR_NOT_CONNECTED;
}

/*
 * int sceNetCtlGetResult(int eventType, int *errorCode): the error behind an event (title E). A null
 * errorCode answers INVALID_ADDR; the events Ariel delivers, 1 DISCONNECTED to 3 IPOBTAINED, carry
 * no error: 0 written, 0 answered (AnyPS5 5e58891 Export.cpp:1161-1169, 6c1efc7 :1114-1122 the same
 * code, and its note docs/dev/debt/libSceNetCtl.md:11; level 3, the console's error for a
 * disconnection unmeasured). Another event type: AnyPS5 throws, its error code on a console is
 * unknown, so the run stops. Title E calls it only from its NetCtl callback, with event type 0, when
 * the callback receives event 0 (eboot.bin+0x3db06ce), an event Ariel never delivers.
 */
int sceNetCtlGetResult(int event, int *result)
{
	ARIEL_CALL("%d, %p", event, (void *)result);
	if (!result)
		return NET_CTL_ERROR_INVALID_ADDR;
	if (event < NET_CTL_EVENT_DISCONNECTED || event > NET_CTL_EVENT_IPOBTAINED) {
		char why[200];
		snprintf(why, sizeof why, "sceNetCtlGetResult: event type %d (only 1 to 3 have a source; "
			 "research/libSceNetCtl-spec.md)\n", event);
		ariel_stop(why);
		return NET_CTL_ERROR_INVALID_ADDR;
	}
	*result = 0;
	return 0;
}

/*
 * int sceNetCtlInit(void): 0 (Kyty 4733b7e source/emulator/src/Network.cpp:1366-1371, one emulator,
 * rank 6; title I, the first to call it, passes no argument and ignores the answer,
 * eboot.bin+0x1894bc4). Nothing is left to start: the callback slots are static and every function
 * reads the board's link at its own call, with or without Init (title C never calls it), so what a
 * title registered before Init stays. A second Init with no Term between has no source for its
 * answer, so the run stops, named.
 */
int sceNetCtlInit(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int again = g_init_called;
	g_init_called = 1;
	pthread_mutex_unlock(&g_lock);
#if NET_CTL_MUTATION != 2
	if (again)
		ariel_stop("sceNetCtlInit: called again with no sceNetCtlTerm between (its answer has no "
			   "source; research/libSceNetCtl-spec.md)\n");
#else
	(void)again;
#endif
	return 0;
}

/* a no-op in the module AnyPS5 read: the callbacks stay, the library stays initialized (a title that
 * never called Init calls it too); only sceNetCtlInit's own mark is cleared */
void sceNetCtlTerm(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	g_init_called = 0;
	pthread_mutex_unlock(&g_lock);
}
