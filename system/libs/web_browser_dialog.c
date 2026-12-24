// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceWebBrowserDialog (title E), research/clean-room/misc.md 3.2.
 *
 * Class C (research/import-coverage/table.md, approved 2026-11-13): Ariel draws no browser. Every
 * dialog the title opens is finished at once, and its result reads "cancelled by the user"; no
 * call answers success with a page shown. The dialog's status is one library-wide value, moved
 * with compare-and-swap so concurrent callers see one order.
 *
 * Codes rank 5 (two emulators' common dialog codes agree) except BUSY, rank 6 (misc.md 7 W3: the
 * value Ariel's other dialogs answer). The behaviour and the records are rank 6.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "process.h"

#define WBD_STATUS_NONE         0
#define WBD_STATUS_INITIALIZED  1
#define WBD_STATUS_RUNNING      2
#define WBD_STATUS_FINISHED     3

#define WBD_RESULT_USER_CANCELED 1

#define WBD_ERROR_NOT_INITIALIZED       ((int)0x80B80003u)
#define WBD_ERROR_ALREADY_INITIALIZED   ((int)0x80B80004u)
#define WBD_ERROR_NOT_FINISHED          ((int)0x80B80005u)
#define WBD_ERROR_BUSY                  ((int)0x80B80007u)
#define WBD_ERROR_PARAMETER             ((int)0x80B8000Au)
#define WBD_ERROR_NOT_RUNNING           ((int)0x80B8000Bu)
#define WBD_ERROR_ARG_NULL              ((int)0x80B8000Du)

#define WBD_ADDRESSES           20
#define WBD_ADDRESS_LIMIT       256     /* an address must be shorter (rank 6) */

struct wbd_result {
	int32_t result;
	uint8_t pad[4];
	struct wbd_extended *extended;
	uint8_t reserved[240];
};
struct wbd_extended {
	uint64_t size;
	uint32_t type;
	char content[2048];
	uint8_t reserved0[4];
	char *extended_content;
	uint32_t extended_capacity;
	uint8_t reserved1[20];
};
struct wbd_allow_list {
	uint64_t size;
	const char *address[WBD_ADDRESSES];
	uint8_t reserved[256];
};
_Static_assert(sizeof(struct wbd_result) == 256, "SceWebBrowserDialogResult");
_Static_assert(offsetof(struct wbd_result, extended) == 8, "result.extended");
_Static_assert(sizeof(struct wbd_extended) == 2096, "ExtendedResult");
_Static_assert(offsetof(struct wbd_extended, reserved0) == 2060, "extended.reserved0");
_Static_assert(offsetof(struct wbd_extended, extended_content) == 2064, "extended.extended_content");
_Static_assert(offsetof(struct wbd_extended, reserved1) == 2076, "extended.reserved1");
_Static_assert(sizeof(struct wbd_allow_list) == 424, "AllowList");

static int g_status = WBD_STATUS_NONE;

static int status_now(void)
{
	return __atomic_load_n(&g_status, __ATOMIC_ACQUIRE);
}

/* moves the status from `from` to `to`; false when another value was there */
static bool status_move(int from, int to)
{
	return __atomic_compare_exchange_n(&g_status, &from, to, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

static bool zeros(const uint8_t *p, size_t n)
{
	while (n--)
		if (*p++)
			return false;
	return true;
}

/* the opened dialog finishes at once; FINISHED stays FINISHED */
static int finish_open(const void *param)
{
	(void)*(const volatile uint8_t *)param;         /* an unmapped parameter faults, as on the console */
	for (;;) {
		int s = status_now();
		if (s == WBD_STATUS_NONE)
			return WBD_ERROR_NOT_INITIALIZED;
		if (s == WBD_STATUS_RUNNING)
			return WBD_ERROR_BUSY;
		if (status_move(s, WBD_STATUS_FINISHED))
			return 0;
	}
}

int sceWebBrowserDialogInitialize(void)
{
	ARIEL_CALL("");
	return status_move(WBD_STATUS_NONE, WBD_STATUS_INITIALIZED) ? 0 : WBD_ERROR_ALREADY_INITIALIZED;
}

int sceWebBrowserDialogTerminate(void)
{
	ARIEL_CALL("");
	for (;;) {
		int s = status_now();
		if (s == WBD_STATUS_NONE)
			return WBD_ERROR_NOT_INITIALIZED;
		if (s == WBD_STATUS_RUNNING)
			return WBD_ERROR_BUSY;
		if (status_move(s, WBD_STATUS_NONE))
			return 0;
	}
}

int sceWebBrowserDialogClose(void)
{
	ARIEL_CALL("");
	int s = status_now();
	if (s == WBD_STATUS_NONE)
		return WBD_ERROR_NOT_INITIALIZED;
	if (s != WBD_STATUS_RUNNING || !status_move(WBD_STATUS_RUNNING, WBD_STATUS_FINISHED))
		return WBD_ERROR_NOT_RUNNING;
	return 0;
}

int sceWebBrowserDialogGetStatus(void)
{
	ARIEL_CALL_HOT("");
	return status_now();
}

int sceWebBrowserDialogUpdateStatus(void)
{
	ARIEL_CALL_HOT("");
	return status_now();
}

int sceWebBrowserDialogOpen(const void *param)
{
	ARIEL_CALL("%p", param);
	int s = status_now();
	if (s == WBD_STATUS_NONE)
		return WBD_ERROR_NOT_INITIALIZED;
	if (s == WBD_STATUS_RUNNING)
		return WBD_ERROR_BUSY;
	if (!param)
		return WBD_ERROR_ARG_NULL;
	return finish_open(param);
}

/* the allow list's rules: its size, each given address 1..255 characters, at least one address,
 * the reserved bytes 0; the addresses are checked only, never used */
static bool allow_list_ok(const struct wbd_allow_list *l)
{
	if (l->size != sizeof *l)
		return false;
	int given = 0;
	for (int i = 0; i < WBD_ADDRESSES; i++) {
		const char *a = l->address[i];
		if (!a)
			continue;
		size_t n = 0;
		while (n < WBD_ADDRESS_LIMIT && a[n])
			n++;
		if (n == 0 || n == WBD_ADDRESS_LIMIT)
			return false;
		given++;
	}
	return given > 0 && zeros(l->reserved, sizeof l->reserved);
}

/* BUSY is taken with the status, before the arguments (misc.md 7 W1) */
int sceWebBrowserDialogOpenForPredeterminedContent(const void *param, const struct wbd_allow_list *allow)
{
	ARIEL_CALL("%p, %p", param, (const void *)allow);
	int s = status_now();
	if (s == WBD_STATUS_NONE)
		return WBD_ERROR_NOT_INITIALIZED;
	if (s == WBD_STATUS_RUNNING)
		return WBD_ERROR_BUSY;
	if (!allow)
		return WBD_ERROR_ARG_NULL;
	if (!allow_list_ok(allow))
		return WBD_ERROR_PARAMETER;
	if (!param)
		return WBD_ERROR_ARG_NULL;
	return finish_open(param);
}

/* the argument before the status; only the result word is written */
int sceWebBrowserDialogGetResult(struct wbd_result *r)
{
	ARIEL_CALL("%p", (void *)r);
	if (!r)
		return WBD_ERROR_ARG_NULL;
	if (!zeros(r->reserved, sizeof r->reserved))
		return WBD_ERROR_PARAMETER;
	const struct wbd_extended *e = r->extended;
	if (e && (e->size != sizeof *e || !zeros(e->reserved0, sizeof e->reserved0) ||
		  !zeros(e->reserved1, sizeof e->reserved1)))
		return WBD_ERROR_PARAMETER;
	int s = status_now();
	if (s == WBD_STATUS_NONE)
		return WBD_ERROR_NOT_INITIALIZED;
	if (s != WBD_STATUS_FINISHED)
		return WBD_ERROR_NOT_FINISHED;
	r->result = WBD_RESULT_USER_CANCELED;
	return 0;
}
