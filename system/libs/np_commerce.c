// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNpCommerce, offline (the author, 2026-11-07; class C, 2026-11-24): the
 * user has no PSN account, so the store dialog ends immediately, its result a user's cancel, and no
 * purchase is ever reported. Specification: research/clean-room/np-auth.md (3.2 Open and its
 * rules, rewritten clean-room 2026-12-21). Ranks as in docs/PS5-ALIGNMENT.md: the common-dialog
 * codes, statuses and the base param's magic are one emulator's (rank 6, the same values Ariel's
 * other dialogs use); the SDK gates 0x01700000 / 0x03500000, the option maximum 7 and the product
 * maximum 10 are one emulator's alone (rank 6, kept: research/clean-room/np-auth.md 7, C1). The SDK
 * version is the PS5 one at PT_SCE_PROCPARAM +0x14, as app_content.c reads it (Ariel's decision
 * of 2026-11-24, C2). The PS Store icon calls record what the title asked for, for the system UI
 * (np_commerce.h).
 *
 * NP_COMMERCE_MUTATION (0 in every real build) breaks one answer for the test's library controls
 * (system/Makefile builds 1..8): 1 GetResult's answer 0; 2 GetResult loses userData; 3 mode 3 and
 * 4 accept 11 products; 4 Show does not record the icon; 5 a second Initialize succeeds; 6 GetResult
 * leaves the reserved bytes; 7 the 0x01700000 gate ignored (every rule checked); 8 NOT_INITIALIZED
 * answered before a bad base.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "process.h"
#include "np_commerce.h"

#ifndef NP_COMMERCE_MUTATION
#define NP_COMMERCE_MUTATION 0
#endif

/* the common dialog's statuses, result and codes: np-auth.md 2 (rank 6) */
#define NPC_STATUS_NONE        0
#define NPC_STATUS_INITIALIZED 1
#define NPC_STATUS_RUNNING     2
#define NPC_STATUS_FINISHED    3
#define COMMON_DIALOG_RESULT_USER_CANCELED 1
#define COMMON_DIALOG_ERROR_NOT_INITIALIZED     ((int)0x80B80003u)
#define COMMON_DIALOG_ERROR_ALREADY_INITIALIZED ((int)0x80B80004u)
#define COMMON_DIALOG_ERROR_NOT_FINISHED        ((int)0x80B80005u)
#define COMMON_DIALOG_ERROR_INVALID_ARGUMENT    ((int)0x80B8000Au)
#define COMMON_DIALOG_ERROR_NOT_RUNNING         ((int)0x80B8000Bu)
#define COMMON_DIALOG_ERROR_ARG_NULL            ((int)0x80B8000Du)

/* the base param's magic: the low 32 bits of the param's own address minus this (np-auth.md 2) */
#define COMMON_DIALOG_MAGIC_BIAS 1060003575u
/* the SDK version gates and limits (np-auth.md 3.2 and 4, C1: rank 6) */
#define NPC_SDK_CHECKS_FROM 0x01700000u
#define NPC_SDK_MODE5_ONE   0x03500000u
#define NPC_OPTION_MAX      7
#define NPC_PRODUCTS_MAX    10
#define NPC_USER_ID_INVALID (-1)

/* the common dialog base param, 48 bytes (np-auth.md 2) */
struct common_dialog_base_param {
	uint64_t size;
	uint8_t reserved[36];
	uint32_t magic;
};
_Static_assert(sizeof(struct common_dialog_base_param) == 48, "CommonDialogBaseParam is 48 bytes");

/* SceNpCommerceDialogParam, 128 bytes (np-auth.md 3.2) */
struct np_commerce_dialog_param {
	struct common_dialog_base_param base;
	uint32_t size;
	int32_t user_id;
	uint32_t mode;
	uint32_t option;
	const char *const *products;
	uint32_t product_count;
	uint32_t padding;
	uint64_t argument;
	uint64_t user_data;
	uint8_t reserved[32];
};
_Static_assert(sizeof(struct np_commerce_dialog_param) == 128, "the param is 128 bytes");
_Static_assert(offsetof(struct np_commerce_dialog_param, products) == 64, "products at 64");
_Static_assert(offsetof(struct np_commerce_dialog_param, user_data) == 88, "userData at 88");
_Static_assert(offsetof(struct np_commerce_dialog_param, reserved) == 96, "reserved at 96");

/* SceNpCommerceDialogResult, 48 bytes (kept code, np-auth.md 1; rank 6) */
struct np_commerce_dialog_result {
	int32_t result;
	uint8_t authorized;
	uint8_t padding[3];
	uint64_t user_data;
	uint8_t reserved[32];
};
_Static_assert(sizeof(struct np_commerce_dialog_result) == 48, "the result is 48 bytes");
_Static_assert(offsetof(struct np_commerce_dialog_result, user_data) == 8, "userData at 8");

/* the logged-in users' list user_service.c fills (np-auth.md 2) */
struct npc_login_list { int32_t user_id[4]; };
int sceUserServiceGetLoginUserIdList(struct npc_login_list *list);

static int g_status = NPC_STATUS_NONE;
static uint64_t g_user_data;                    /* set by Open, returned by GetResult (np-auth.md 3.2) */
/* the PS Store icon: bit 32 shown, bits 0-31 the position of the last Show, one word so a reader
 * sees both from the same call */
static uint64_t g_icon;

/* the PS5 SDK version the executable was built with (the header: why +0x14) */
static uint32_t sdk_version(void)
{
	uint32_t v = 0;
	if (g_ariel.procparam)
		memcpy(&v, (const uint8_t *)g_ariel.procparam + 0x14, 4);
	return v;
}

static bool all_zero(const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (p[i])
			return false;
	return true;
}

/* the base param holds: size 48, reserved zero, magic = low 32 bits of its address - the bias */
static bool base_valid(const struct common_dialog_base_param *b)
{
	uint32_t want = (uint32_t)(uintptr_t)b - COMMON_DIALOG_MAGIC_BIAS;
	return b->size == sizeof *b && all_zero(b->reserved, sizeof b->reserved) && b->magic == want;
}

/* the user is one of the logged-in users the user service lists (-1 never is) */
static bool logged_in(int32_t user)
{
	struct npc_login_list list;
	if (user == NPC_USER_ID_INVALID || sceUserServiceGetLoginUserIdList(&list) != 0)
		return false;
	for (int i = 0; i < 4; i++)
		if (list.user_id[i] == user)
			return true;
	return false;
}

/* the mode's rule on the product list (research/clean-room/np-auth.md 3.2, the table; rank 6) */
static bool mode_accepts(const struct np_commerce_dialog_param *p, uint32_t v)
{
	uint32_t n = p->product_count;
	bool list = p->products != NULL, old_sdk = v < NPC_SDK_CHECKS_FROM;
	uint32_t most = NP_COMMERCE_MUTATION == 3 ? NPC_PRODUCTS_MAX + 1 : NPC_PRODUCTS_MAX;
	switch (p->mode) {
	case 0:
		return n <= 1 && list == (n == 1);
	case 1:
		return n == 1 && list;
	case 2:
		return n <= 1 && (n == 1 ? list : !list || old_sdk);
	case 3:
		return n >= 1 && n <= most && list;
	case 4:
		return n <= most && (n >= 1 ? list : !list || old_sdk);
	case 5:
		if (n != 0)
			return false;
		if (v >= NPC_SDK_MODE5_ONE)
			return p->argument == 1;
		return (p->argument & 3) && (old_sdk || p->argument < 4);
	default:
		return false;
	}
}

static bool param_accepted(const struct np_commerce_dialog_param *p)
{
	uint32_t v = NP_COMMERCE_MUTATION == 7 ? NPC_SDK_CHECKS_FROM : sdk_version();
	if (v >= NPC_SDK_CHECKS_FROM &&
	    (p->size != sizeof *p || !all_zero(p->reserved, sizeof p->reserved) || !logged_in(p->user_id) ||
	     p->option > NPC_OPTION_MAX))
		return false;
	return mode_accepts(p, v);
}

/* int sceNpCommerceDialogInitialize(void): NONE -> INITIALIZED, else ALREADY_INITIALIZED
 * (kept code, np-auth.md 1; the codes: 2) */
int sceNpCommerceDialogInitialize(void)
{
	ARIEL_CALL("");
	if (NP_COMMERCE_MUTATION == 5) {
		__atomic_store_n(&g_status, NPC_STATUS_INITIALIZED, __ATOMIC_RELEASE);
		return 0;
	}
	int expected = NPC_STATUS_NONE;
	if (!__atomic_compare_exchange_n(&g_status, &expected, NPC_STATUS_INITIALIZED, false,
					 __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
		return COMMON_DIALOG_ERROR_ALREADY_INITIALIZED;
	return 0;
}

/* int sceNpCommerceDialogOpen(const SceNpCommerceDialogParam *param): null -> ARG_NULL; a bad base
 * -> INVALID_ARGUMENT; NONE -> NOT_INITIALIZED; a rule broken -> INVALID_ARGUMENT; else userData
 * kept, FINISHED at once (offline: no store, the user cancelled), 0, also from FINISHED */
int sceNpCommerceDialogOpen(const void *param)
{
	ARIEL_CALL("%p", param);
	if (!param)
		return COMMON_DIALOG_ERROR_ARG_NULL;
	const struct np_commerce_dialog_param *p = param;
	bool base_ok = base_valid(&p->base);
	int status = __atomic_load_n(&g_status, __ATOMIC_ACQUIRE);
	if (NP_COMMERCE_MUTATION == 8 && status == NPC_STATUS_NONE)
		return COMMON_DIALOG_ERROR_NOT_INITIALIZED;
	if (!base_ok)
		return COMMON_DIALOG_ERROR_INVALID_ARGUMENT;
	if (status == NPC_STATUS_NONE)
		return COMMON_DIALOG_ERROR_NOT_INITIALIZED;
	if (!param_accepted(p))
		return COMMON_DIALOG_ERROR_INVALID_ARGUMENT;
	__atomic_store_n(&g_user_data, p->user_data, __ATOMIC_RELAXED);
	__atomic_store_n(&g_status, NPC_STATUS_FINISHED, __ATOMIC_RELEASE);
	return 0;
}

/* int sceNpCommerceDialogUpdateStatus(void): the status (kept code, np-auth.md 1) */
int sceNpCommerceDialogUpdateStatus(void)
{
	ARIEL_CALL_HOT("");
	return __atomic_load_n(&g_status, __ATOMIC_ACQUIRE);
}

/* int sceNpCommerceDialogGetStatus(void): the status (kept code, np-auth.md 1) */
int sceNpCommerceDialogGetStatus(void)
{
	ARIEL_CALL_HOT("");
	return __atomic_load_n(&g_status, __ATOMIC_ACQUIRE);
}

/* int sceNpCommerceDialogGetResult(SceNpCommerceDialogResult *result) (kept code, np-auth.md 1): null:
 * ARG_NULL; NONE: NOT_INITIALIZED; not FINISHED: NOT_FINISHED; else writes result USER_CANCELED,
 * authorized 0 and Open's userData, from SDK 0x01700000 also zeroes the 32 reserved bytes, leaves
 * the 3 padding bytes, and returns USER_CANCELED (1) (rank 6) */
int sceNpCommerceDialogGetResult(void *result)
{
	ARIEL_CALL("%p", result);
	if (!result)
		return COMMON_DIALOG_ERROR_ARG_NULL;
	int status = __atomic_load_n(&g_status, __ATOMIC_ACQUIRE);
	if (status == NPC_STATUS_NONE)
		return COMMON_DIALOG_ERROR_NOT_INITIALIZED;
	if (status != NPC_STATUS_FINISHED)
		return COMMON_DIALOG_ERROR_NOT_FINISHED;
	struct np_commerce_dialog_result *r = result;
	int answer = NP_COMMERCE_MUTATION == 1 ? 0 : COMMON_DIALOG_RESULT_USER_CANCELED;
	r->result = answer;
	r->authorized = 0;
	r->user_data = NP_COMMERCE_MUTATION == 2 ? 0 : __atomic_load_n(&g_user_data, __ATOMIC_RELAXED);
	if (sdk_version() >= NPC_SDK_CHECKS_FROM && NP_COMMERCE_MUTATION != 6)
		memset(r->reserved, 0, sizeof(r->reserved));
	return answer;
}

/* int sceNpCommerceDialogClose(void) (kept code, np-auth.md 1): NONE: NOT_INITIALIZED; not RUNNING:
 * NOT_RUNNING; RUNNING -> FINISHED, 0 */
int sceNpCommerceDialogClose(void)
{
	ARIEL_CALL("");
	int status = __atomic_load_n(&g_status, __ATOMIC_ACQUIRE);
	if (status == NPC_STATUS_NONE)
		return COMMON_DIALOG_ERROR_NOT_INITIALIZED;
	if (status != NPC_STATUS_RUNNING)
		return COMMON_DIALOG_ERROR_NOT_RUNNING;
	__atomic_store_n(&g_status, NPC_STATUS_FINISHED, __ATOMIC_RELEASE);
	return 0;
}

/* int sceNpCommerceDialogTerminate(void) (kept code, np-auth.md 1): any state -> NONE; it was NONE:
 * NOT_INITIALIZED, else 0 */
int sceNpCommerceDialogTerminate(void)
{
	ARIEL_CALL("");
	if (__atomic_exchange_n(&g_status, NPC_STATUS_NONE, __ATOMIC_ACQ_REL) == NPC_STATUS_NONE)
		return COMMON_DIALOG_ERROR_NOT_INITIALIZED;
	return 0;
}

/* int sceNpCommerceHidePsStoreIcon(void): 0, always (kept code, np-auth.md 1); the icon is recorded
 * hidden, Show's position kept */
int sceNpCommerceHidePsStoreIcon(void)
{
	ARIEL_CALL("");
	__atomic_and_fetch(&g_icon, 0xffffffffull, __ATOMIC_RELEASE);
	return 0;
}

/* int sceNpCommerceShowPsStoreIcon(SceNpCommercePsStoreIconPos pos): 0, always, pos not checked
 * (kept code, np-auth.md 1); the icon is recorded shown at pos */
int sceNpCommerceShowPsStoreIcon(int32_t pos)
{
	ARIEL_CALL("%d", pos);
	if (NP_COMMERCE_MUTATION != 4)
		__atomic_store_n(&g_icon, (1ull << 32) | (uint32_t)pos, __ATOMIC_RELEASE);
	return 0;
}

bool ariel_np_commerce_ps_store_icon(int32_t *pos)
{
	uint64_t v = __atomic_load_n(&g_icon, __ATOMIC_ACQUIRE);
	if (pos)
		*pos = (int32_t)(uint32_t)v;
	return (v >> 32) & 1;
}
