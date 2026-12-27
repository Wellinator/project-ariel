// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNpEntitlementAccess, what the title owns: its SKU, its installed add-ons,
 * and the server-side entitlements (research/libSceNpEntitlementAccess-spec.md). The NP is offline
 * (the author's decision, 2026-11-07).
 *
 * Source: AnyPS5 6c1efc7 core/libs/prx/libSceNpEntitlementAccess/Export.cpp (level 3). Its model,
 * kept here: the local questions answer from the console's own state (the SKU flag is "full",
 * 3; the add-ons are those installed: none in Ariel); every request that needs the PSN server
 * answers 0x80550006, signed out. Request ids are never handed out, so Abort / Delete have
 * nothing to act on and answer 0 as AnyPS5 does.
 */
#include <stdint.h>
#include <stdio.h>

#include "process.h"

/* AnyPS5 Export.cpp:22-24 and the local constants of GetEntitlementKey (:150-151) */
#define EA_ERROR_PARAMETER       ((int)0x80558003)
#define EA_ERROR_NOT_FOUND       ((int)0x80558007)
#define NP_ERROR_SIGNED_OUT      ((int)0x80550006)
#define EA_KEY_ERROR_PARAMETER   ((int)0x817D0002)
#define EA_KEY_ERROR_NO_ENTITLEMENT ((int)0x817D0007)
#define EA_SKU_FLAG_FULL 3

/* int sceNpEntitlementAccessInitialize(const InitParam *, BootParam *): nothing is checked or
 * written (AnyPS5; the boot parameter's layout is not known) */
int sceNpEntitlementAccessInitialize(const void *init_param, void *boot_param)
{
	ARIEL_CALL("%p, %p", init_param, boot_param);
	return 0;
}

/* the trial flag: 0 (not a trial) in *flag; null parameter 0x817D0002 (AnyPS5 Export.cpp:212-217) */
int sceNpEntitlementAccessGetGameTrialsFlag(uint32_t *flag)
{
	ARIEL_CALL("%p", (void *)flag);
	if (!flag)
		return EA_KEY_ERROR_PARAMETER;
	*flag = 0;
	return 0;
}

int sceNpEntitlementAccessGetSkuFlag(uint32_t *flag)
{
	ARIEL_CALL("%p", (void *)flag);
	if (!flag)
		return EA_ERROR_PARAMETER;
	*flag = EA_SKU_FLAG_FULL;
	return 0;
}

/* an installed add-on, by its 16-character unified entitlement label: none is installed */
int sceNpEntitlementAccessGetAddcontEntitlementInfo(uint32_t service_label, const char *label, void *info)
{
	ARIEL_CALL("%u, \"%.16s\", %p", service_label, label ? label : "(null)", info);
	if (!label || !info)
		return EA_ERROR_PARAMETER;
	printf("[entitlement] the title asked for add-on \"%.16s\": not installed\n", label);
	return EA_ERROR_NOT_FOUND;
}

/* the list of installed add-ons: zero hits, nothing written to the list */
int sceNpEntitlementAccessGetAddcontEntitlementInfoList(uint32_t service_label, void *list, uint32_t list_num,
							 uint32_t *hit_num)
{
	ARIEL_CALL("%u, %p, %u, %p", service_label, list, list_num, (void *)hit_num);
	if (!hit_num || (!list && list_num))
		return EA_ERROR_PARAMETER;
	*hit_num = 0;
	return 0;
}

int sceNpEntitlementAccessGetEntitlementKey(uint32_t service_label, const void *label, void *key)
{
	ARIEL_CALL("%u, %p, %p", service_label, label, key);
	if (!label || !key)
		return EA_KEY_ERROR_PARAMETER;
	return EA_KEY_ERROR_NO_ENTITLEMENT;
}

int sceNpEntitlementAccessGenerateTransactionId(void *id)
{
	ARIEL_CALL("%p", id);
	return id ? NP_ERROR_SIGNED_OUT : EA_ERROR_PARAMETER;
}

int sceNpEntitlementAccessAbortRequest(int64_t id)
{
	ARIEL_CALL("%#lx", (long)id);
	return 0;
}

int sceNpEntitlementAccessDeleteRequest(int64_t id)
{
	ARIEL_CALL("%#lx", (long)id);
	return 0;
}

/* the server requests and their polls: signed out (arguments not checked, AnyPS5) */
#define EA_SIGNED_OUT(name)                                   \
	int name(void)                                        \
	{                                                     \
		ARIEL_CALL("(signed out: the NP is offline)"); \
		return NP_ERROR_SIGNED_OUT;                   \
	}
EA_SIGNED_OUT(sceNpEntitlementAccessRequestServiceEntitlementInfo)
EA_SIGNED_OUT(sceNpEntitlementAccessPollServiceEntitlementInfo)
EA_SIGNED_OUT(sceNpEntitlementAccessRequestServiceEntitlementInfoList)
EA_SIGNED_OUT(sceNpEntitlementAccessPollServiceEntitlementInfoList)
EA_SIGNED_OUT(sceNpEntitlementAccessRequestUnifiedEntitlementInfo)
EA_SIGNED_OUT(sceNpEntitlementAccessPollUnifiedEntitlementInfo)
EA_SIGNED_OUT(sceNpEntitlementAccessRequestUnifiedEntitlementInfoList)
EA_SIGNED_OUT(sceNpEntitlementAccessPollUnifiedEntitlementInfoList)
EA_SIGNED_OUT(sceNpEntitlementAccessRequestConsumeUnifiedEntitlement)
EA_SIGNED_OUT(sceNpEntitlementAccessRequestConsumeServiceEntitlement)
EA_SIGNED_OUT(sceNpEntitlementAccessPollConsumeEntitlement)
