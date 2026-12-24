// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceSigninDialog (research/clean-room/lot4.md 3), class C: no dialog is drawn. An
 * Open is over at once and its result is "cancelled by the user".
 *
 * The whole library is one status word, changed by compare-and-swap, so calls from several threads
 * need no lock. RUNNING (2) never occurs. In every call the status is judged before the argument.
 */
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "process.h"

/* The library's own codes, as two emulators have them (rank 5; a third answers the common dialog's).
 * That "not finished yet" is INVALID_STATE is inferred from the name: no source says it. */
#define SIGNIN_ERROR_NOT_INITIALIZED      ((int)0x81350001)
#define SIGNIN_ERROR_ALREADY_INITIALIZED  ((int)0x81350002)
#define SIGNIN_ERROR_PARAM_INVALID        ((int)0x81350003)
#define SIGNIN_ERROR_INVALID_STATE        ((int)0x81350005)

/* SIGNIN_MUTATION (test builds only, system/Makefile): 0 in every real build; each value breaks one
 * rule, and system/test_signin_dialog.c must fail against it: 1 the result 0, 2 only the result's
 * first 4 bytes written, 3 the argument judged before the status, 4 Terminate leaving FINISHED, 5
 * Open leaving INITIALIZED, 6 Initialize reading and writing the status in two steps, 7 a result
 * given before the dialog is finished, 8 Open not reading its parameter. */
#ifndef SIGNIN_MUTATION
#define SIGNIN_MUTATION 0
#endif

enum { STATUS_NONE = 0, STATUS_INITIALIZED = 1, STATUS_FINISHED = 3 };
static atomic_int g_status = STATUS_NONE;

#define RESULT_USER_CANCELED 1
struct signin_result {
	int32_t result;
	uint8_t reserved[12];
};
_Static_assert(sizeof(struct signin_result) == 16, "the result record");

/* any status but NONE becomes `next`; NONE stays and is the error */
static int move_to(int next)
{
	int now = atomic_load(&g_status);
	do {
		if (now == STATUS_NONE)
			return SIGNIN_ERROR_NOT_INITIALIZED;
	} while (!atomic_compare_exchange_weak(&g_status, &now, next));
	return 0;
}

int sceSigninDialogInitialize(void)
{
	ARIEL_CALL("");
	int none = STATUS_NONE;
	if (SIGNIN_MUTATION == 6) {
		if (atomic_load(&g_status) != STATUS_NONE)
			return SIGNIN_ERROR_ALREADY_INITIALIZED;
		usleep(1000);
		atomic_store(&g_status, STATUS_INITIALIZED);
		return 0;
	}
	return atomic_compare_exchange_strong(&g_status, &none, STATUS_INITIALIZED) ? 0 : SIGNIN_ERROR_ALREADY_INITIALIZED;
}

/* the parameter's layout is not checked; its first byte is read, so a pointer to nothing faults in the
 * title's call (Ariel's convention for unmapped pointers) */
int sceSigninDialogOpen(const void *param)
{
	ARIEL_CALL("%p", param);
	if (SIGNIN_MUTATION == 3 && !param)
		return SIGNIN_ERROR_PARAM_INVALID;
	if (atomic_load(&g_status) == STATUS_NONE)
		return SIGNIN_ERROR_NOT_INITIALIZED;
	if (!param)
		return SIGNIN_ERROR_PARAM_INVALID;
	if (SIGNIN_MUTATION != 8)
		(void)*(const volatile uint8_t *)param;
	return move_to(SIGNIN_MUTATION == 5 ? STATUS_INITIALIZED : STATUS_FINISHED);
}

int sceSigninDialogGetStatus(void)
{
	ARIEL_CALL_HOT("");
	return atomic_load(&g_status);
}

int sceSigninDialogUpdateStatus(void)
{
	ARIEL_CALL_HOT("");
	return atomic_load(&g_status);
}

int sceSigninDialogGetResult(struct signin_result *result)
{
	ARIEL_CALL("%p", (void *)result);
	static const struct signin_result cancelled = { .result = SIGNIN_MUTATION == 1 ? 0 : RESULT_USER_CANCELED };
	if (SIGNIN_MUTATION == 3 && !result)
		return SIGNIN_ERROR_PARAM_INVALID;
	switch (atomic_load(&g_status)) {
	case STATUS_NONE:
		return SIGNIN_ERROR_NOT_INITIALIZED;
	case STATUS_FINISHED:
		break;
	default:
		if (SIGNIN_MUTATION != 7)
			return SIGNIN_ERROR_INVALID_STATE;
	}
	if (!result)
		return SIGNIN_ERROR_PARAM_INVALID;
	memcpy(result, &cancelled, SIGNIN_MUTATION == 2 ? sizeof(cancelled.result) : sizeof(cancelled));
	return 0;
}

/* also finishes a dialog never opened (rank 6, not measured) */
int sceSigninDialogClose(void)
{
	ARIEL_CALL("");
	return move_to(STATUS_FINISHED);
}

int sceSigninDialogTerminate(void)
{
	ARIEL_CALL("");
	return move_to(SIGNIN_MUTATION == 4 ? STATUS_FINISHED : STATUS_NONE);
}
