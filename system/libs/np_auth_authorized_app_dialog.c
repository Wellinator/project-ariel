// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNpAuthAuthorizedAppDialog, offline (the author, 2026-11-07; class C,
 * 2026-11-24): the user has no PSN account, so the dialog that would let an application use it
 * ends immediately, its result a user's cancel; no code or token is ever given. The title's text is
 * not shown (no UI yet; a drawn dialog is the UI track's, later). Specification:
 * research/clean-room/np-auth.md (3.4, rewritten clean-room 2026-12-21). Ranks as in
 * docs/PS5-ALIGNMENT.md: the layouts, the common-dialog codes, the base param's magic, the text
 * maximum 1024 and the mode maximum 1 are one emulator's (rank 6, kept: D2); its order, the
 * arguments checked before the status, is kept too (D1).
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "process.h"

/* the common dialog's statuses, result and codes: np-auth.md 2 (rank 6) */
#define AAD_STATUS_NONE        0
#define AAD_STATUS_INITIALIZED 1
#define AAD_STATUS_RUNNING     2
#define AAD_STATUS_FINISHED    3
#define COMMON_DIALOG_RESULT_USER_CANCELED 1
#define COMMON_DIALOG_ERROR_NOT_INITIALIZED     ((int)0x80B80003u)
#define COMMON_DIALOG_ERROR_ALREADY_INITIALIZED ((int)0x80B80004u)
#define COMMON_DIALOG_ERROR_NOT_FINISHED        ((int)0x80B80005u)
#define COMMON_DIALOG_ERROR_INVALID_ARGUMENT    ((int)0x80B8000Au)
#define COMMON_DIALOG_ERROR_NOT_RUNNING         ((int)0x80B8000Bu)
#define COMMON_DIALOG_ERROR_ARG_NULL            ((int)0x80B8000Du)
#define COMMON_DIALOG_ERROR_BUSY                ((int)0x80B80007u)

/* the base param's magic: the low 32 bits of the param's own address minus this
 * (np-auth.md 2) */
#define COMMON_DIALOG_MAGIC_BIAS 1060003575u
/* the text: a NUL within its first 1025 bytes, so at most 1024 characters, and at least one
 * (np-auth.md 3.4; this and the mode's maximum: D2, rank 6) */
#define AAD_TEXT_MAX 1024
#define AAD_MODE_MAX 1
#define AAD_USER_ID_INVALID (-1)

/* the common dialog base param, 48 bytes (np-auth.md 2) */
struct common_dialog_base_param {
	uint64_t size;
	uint8_t reserved[36];
	uint32_t magic;
};
_Static_assert(sizeof(struct common_dialog_base_param) == 48, "CommonDialogBaseParam is 48 bytes");

/* SceNpAuthAuthorizedAppDialogParam, 120 bytes (np-auth.md 3.4) */
struct np_auth_authorized_app_dialog_param {
	struct common_dialog_base_param base;
	uint64_t size;
	int32_t user_id;
	uint32_t padding60;
	const char *application;
	const char *text;
	uint32_t mode;
	uint32_t padding84;
	uint8_t reserved[32];
};
_Static_assert(sizeof(struct np_auth_authorized_app_dialog_param) == 120, "the param is 120 bytes");
_Static_assert(offsetof(struct np_auth_authorized_app_dialog_param, application) == 64, "application at 64");
_Static_assert(offsetof(struct np_auth_authorized_app_dialog_param, text) == 72, "text at 72");
_Static_assert(offsetof(struct np_auth_authorized_app_dialog_param, mode) == 80, "mode at 80");
_Static_assert(offsetof(struct np_auth_authorized_app_dialog_param, reserved) == 88, "reserved at 88");

/* the logged-in users' list user_service.c fills (np-auth.md 2) */
struct aad_login_list { int32_t user_id[4]; };
int sceUserServiceGetLoginUserIdList(struct aad_login_list *list);

static int g_status = AAD_STATUS_NONE;

static bool all_zero(const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; i++)
		if (p[i])
			return false;
	return true;
}

/* the user is one of the logged-in users the user service lists (-1 never is; a user service not
 * initialised lists nobody) */
static bool logged_in(int32_t user)
{
	struct aad_login_list list;
	if (user == AAD_USER_ID_INVALID || sceUserServiceGetLoginUserIdList(&list) != 0)
		return false;
	for (int i = 0; i < 4; i++)
		if (list.user_id[i] == user)
			return true;
	return false;
}

/* 1..1024 characters: a NUL at index 1..1024, at most 1025 bytes read */
static bool text_ok(const char *text)
{
	if (!text || !text[0])
		return false;
	for (size_t i = 1; i <= AAD_TEXT_MAX; i++)
		if (!text[i])
			return true;
	return false;
}

/* every argument rule of Open (research/clean-room/np-auth.md 3.4, step 2) */
static bool param_ok(const struct np_auth_authorized_app_dialog_param *p)
{
	const struct common_dialog_base_param *b = &p->base;
	uint32_t magic = (uint32_t)(uintptr_t)b - COMMON_DIALOG_MAGIC_BIAS;
	if (b->size != sizeof *b || !all_zero(b->reserved, sizeof b->reserved) || b->magic != magic)
		return false;
	if (p->size != sizeof *p || !logged_in(p->user_id))
		return false;
	if (!p->application || !p->application[0] || !text_ok(p->text))
		return false;
	return p->mode <= AAD_MODE_MAX && all_zero(p->reserved, sizeof p->reserved);
}

/* int sceNpAuthAuthorizedAppDialogInitialize(void): NONE -> INITIALIZED, else ALREADY_INITIALIZED
 * (kept code, np-auth.md 1; the codes: 2) */
int sceNpAuthAuthorizedAppDialogInitialize(void)
{
	ARIEL_CALL("");
	int expected = AAD_STATUS_NONE;
	if (!__atomic_compare_exchange_n(&g_status, &expected, AAD_STATUS_INITIALIZED, false,
					 __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
		return COMMON_DIALOG_ERROR_ALREADY_INITIALIZED;
	return 0;
}

/* int sceNpAuthAuthorizedAppDialogOpen(const SceNpAuthAuthorizedAppDialogParam *param): null ->
 * ARG_NULL; any argument rule broken -> INVALID_ARGUMENT (before the status: D1); NONE ->
 * NOT_INITIALIZED; RUNNING -> BUSY; else FINISHED at once (the user cancelled), 0 */
int sceNpAuthAuthorizedAppDialogOpen(const void *param)
{
	ARIEL_CALL("%p", param);
	if (!param)
		return COMMON_DIALOG_ERROR_ARG_NULL;
	if (!param_ok(param))
		return COMMON_DIALOG_ERROR_INVALID_ARGUMENT;
	int status = __atomic_load_n(&g_status, __ATOMIC_ACQUIRE);
	if (status == AAD_STATUS_NONE)
		return COMMON_DIALOG_ERROR_NOT_INITIALIZED;
	if (status == AAD_STATUS_RUNNING)
		return COMMON_DIALOG_ERROR_BUSY;
	__atomic_store_n(&g_status, AAD_STATUS_FINISHED, __ATOMIC_RELEASE);
	return 0;
}

/* int sceNpAuthAuthorizedAppDialogUpdateStatus(void): the status (kept code, np-auth.md 1) */
int sceNpAuthAuthorizedAppDialogUpdateStatus(void)
{
	ARIEL_CALL_HOT("");
	return __atomic_load_n(&g_status, __ATOMIC_ACQUIRE);
}

/* int sceNpAuthAuthorizedAppDialogGetStatus(void): the status (kept code, np-auth.md 1) */
int sceNpAuthAuthorizedAppDialogGetStatus(void)
{
	ARIEL_CALL_HOT("");
	return __atomic_load_n(&g_status, __ATOMIC_ACQUIRE);
}

/* int sceNpAuthAuthorizedAppDialogGetResult(int32_t *result) (kept code, np-auth.md 1): null: ARG_NULL;
 * NONE: NOT_INITIALIZED; not FINISHED: NOT_FINISHED; else writes the 4-byte word USER_CANCELED and
 * nothing past it, and returns USER_CANCELED (1) (rank 6) */
int sceNpAuthAuthorizedAppDialogGetResult(int32_t *result)
{
	ARIEL_CALL("%p", (void *)result);
	if (!result)
		return COMMON_DIALOG_ERROR_ARG_NULL;
	int status = __atomic_load_n(&g_status, __ATOMIC_ACQUIRE);
	if (status == AAD_STATUS_NONE)
		return COMMON_DIALOG_ERROR_NOT_INITIALIZED;
	if (status != AAD_STATUS_FINISHED)
		return COMMON_DIALOG_ERROR_NOT_FINISHED;
	*result = COMMON_DIALOG_RESULT_USER_CANCELED;
	return COMMON_DIALOG_RESULT_USER_CANCELED;
}

/* int sceNpAuthAuthorizedAppDialogClose(void) (kept code, np-auth.md 1): NONE: NOT_INITIALIZED; not
 * RUNNING: NOT_RUNNING; RUNNING -> FINISHED, 0 */
int sceNpAuthAuthorizedAppDialogClose(void)
{
	ARIEL_CALL("");
	int status = __atomic_load_n(&g_status, __ATOMIC_ACQUIRE);
	if (status == AAD_STATUS_NONE)
		return COMMON_DIALOG_ERROR_NOT_INITIALIZED;
	if (status != AAD_STATUS_RUNNING)
		return COMMON_DIALOG_ERROR_NOT_RUNNING;
	__atomic_store_n(&g_status, AAD_STATUS_FINISHED, __ATOMIC_RELEASE);
	return 0;
}

/* int sceNpAuthAuthorizedAppDialogTerminate(void) (kept code, np-auth.md 1): any state -> NONE; it was
 * NONE: NOT_INITIALIZED, else 0 (no BUSY here, unlike the web browser dialog) */
int sceNpAuthAuthorizedAppDialogTerminate(void)
{
	ARIEL_CALL("");
	if (__atomic_exchange_n(&g_status, AAD_STATUS_NONE, __ATOMIC_ACQ_REL) == AAD_STATUS_NONE)
		return COMMON_DIALOG_ERROR_NOT_INITIALIZED;
	return 0;
}
