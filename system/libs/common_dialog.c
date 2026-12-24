// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceCommonDialog: sceCommonDialogInitialize, the one function title A's
 * executable (and its PSN.prx) imports. Specified in research/libSceCommonDialog-spec.md.
 * Sources, evidence level 3 (read, not copied): AnyPS5 6c1efc7
 * core/libs/prx/libSceCommonDialog/Export.cpp:15-21, CommonDialog.hpp:251,
 * docs/dev/debt/libSceCommonDialog.md:43 (a third-party PS5 log, firmware 12.40: the first call
 * returns 0, the second 0x80B80002); Kyty 4733b7e source/emulator/src/Dialog.cpp:17-22 (always 0).
 *
 * The console model: the common dialogs (message, keyboard, error, ...) are system UI drawn over
 * the title; initialising the library readies that machinery once per process. Ariel has no
 * dialog renderer yet: initialising succeeds, and each dialog library is its own step when a
 * title opens one.
 */
#include <stdbool.h>

#include "process.h"

#define COMMON_DIALOG_ERROR_ALREADY_SYSTEM_INITIALIZED ((int)0x80B80002u)

static int g_initialized;

int sceCommonDialogInitialize(void)
{
	ARIEL_CALL("");
	if (__atomic_exchange_n(&g_initialized, 1, __ATOMIC_ACQ_REL))
		return COMMON_DIALOG_ERROR_ALREADY_SYSTEM_INITIALIZED;
	return 0;
}
