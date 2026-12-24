// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/np_entitlement_access.c against
 * research/libSceNpEntitlementAccess-spec.md. Run by `make -C system check`. Exit 0 = every
 * expectation held and the control failed as it must.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceNpEntitlementAccessInitialize(const void *init_param, void *boot_param);
int sceNpEntitlementAccessGetSkuFlag(uint32_t *flag);
int sceNpEntitlementAccessGetAddcontEntitlementInfo(uint32_t service_label, const char *label, void *info);
int sceNpEntitlementAccessGetAddcontEntitlementInfoList(uint32_t service_label, void *list, uint32_t list_num, uint32_t *hit_num);
int sceNpEntitlementAccessGetEntitlementKey(uint32_t service_label, const void *label, void *key);
int sceNpEntitlementAccessGenerateTransactionId(void *id);
int sceNpEntitlementAccessAbortRequest(int64_t id);
int sceNpEntitlementAccessDeleteRequest(int64_t id);
int sceNpEntitlementAccessRequestUnifiedEntitlementInfo(void);
int sceNpEntitlementAccessPollConsumeEntitlement(void);

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

int main(void)
{
	uint8_t buf[256] = { 0 };
	char label[17] = "ABCDEFGHIJKLMNOP";
	uint32_t flag = 0, hits = 99;

	expect("Initialize", sceNpEntitlementAccessInitialize(buf, buf), 0);
	expect("GetSkuFlag null", sceNpEntitlementAccessGetSkuFlag(NULL), (int)0x80558003);
	expect("GetSkuFlag", sceNpEntitlementAccessGetSkuFlag(&flag), 0);
	expect("... full (3)", flag, 3);
	expect("add-on null info", sceNpEntitlementAccessGetAddcontEntitlementInfo(0, label, NULL), (int)0x80558003);
	memset(buf, 0x5a, sizeof(buf));
	expect("add-on not installed", sceNpEntitlementAccessGetAddcontEntitlementInfo(0, label, buf), (int)0x80558007);
	expect("... info untouched", buf[0], 0x5a);
	expect("list: null hit count", sceNpEntitlementAccessGetAddcontEntitlementInfoList(0, buf, 4, NULL), (int)0x80558003);
	expect("list: null list with a capacity", sceNpEntitlementAccessGetAddcontEntitlementInfoList(0, NULL, 4, &hits), (int)0x80558003);
	expect("list: null list, capacity 0", sceNpEntitlementAccessGetAddcontEntitlementInfoList(0, NULL, 0, &hits), 0);
	expect("... zero hits", hits, 0);
	expect("key null", sceNpEntitlementAccessGetEntitlementKey(0, NULL, buf), (int)0x817D0002);
	expect("key: no entitlement", sceNpEntitlementAccessGetEntitlementKey(0, label, buf), (int)0x817D0007);
	expect("transaction id null", sceNpEntitlementAccessGenerateTransactionId(NULL), (int)0x80558003);
	expect("transaction id: signed out", sceNpEntitlementAccessGenerateTransactionId(buf), (int)0x80550006);
	expect("a server request: signed out", sceNpEntitlementAccessRequestUnifiedEntitlementInfo(), (int)0x80550006);
	expect("a poll: signed out", sceNpEntitlementAccessPollConsumeEntitlement(), (int)0x80550006);
	expect("Abort", sceNpEntitlementAccessAbortRequest(1), 0);
	expect("Delete", sceNpEntitlementAccessDeleteRequest(1), 0);

	/* control: the zero-hits check must see a hit count the library did not write (a refused call
	 * leaves the title's 99) */
	hits = 99;
	sceNpEntitlementAccessGetAddcontEntitlementInfoList(0, NULL, 4, &hits);
	g_checks++;
	if (hits == 0) {
		printf("[bad] control: a refused call wrote the hit count\n");
		g_bad++;
	} else {
		printf("[entitlement] control (must fail): an unwritten hit count reads %u, not 0: seen\n", hits);
	}
	printf("[entitlement] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
