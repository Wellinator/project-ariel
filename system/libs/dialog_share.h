/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the runtime's one dialog page, shared by libSceImeDialog (ime_dialog.c, which maps
 * it once: ariel_ime_dialog_page_setup, called by ariel-run before the title starts), libSceIme's
 * panel (ime.c), libSceMsgDialog (msg_dialog.c), libSceErrorDialog (error_dialog.c) and
 * libSceSaveDataDialog (savedata_dialog.c). Internal to
 * the runtime; the launcher's side is dialog_page.h alone.
 */
#ifndef ARIEL_DIALOG_SHARE_H
#define ARIEL_DIALOG_SHARE_H

#include <stdint.h>

#include "dialog_page.h"

/* the page, or NULL when there is none or it has no launcher's header (*why: the reason) */
struct ariel_dialog_page *ariel_dialog_page_shared(const char **why);

/* a request on p, or a named stop (fn the caller) when p still carries another request that is
 * neither answered nor aborted; the request's seq */
uint32_t ariel_dialog_page_take(struct ariel_dialog_page *p, const char *fn, uint32_t kind, uint32_t max,
				int32_t enter, const uint16_t *text, uint32_t len);

/* the same for a message or error request (kinds 3, 4: ariel_dialog_request_msg), under the same
 * lock and rule */
uint32_t ariel_dialog_page_take_msg(struct ariel_dialog_page *p, const char *fn, uint32_t kind, int32_t user,
				    uint32_t mode, uint32_t button_type, uint32_t code, const uint8_t *msg,
				    uint32_t len);

/* the same for a kind 3 request with the title's two button labels (type 9: amendment 3, 11A,
 * ariel_dialog_request_msg_labels); each label NUL-terminated, at most ARIEL_DIALOG_LABEL_MAX - 1
 * bytes copied */
uint32_t ariel_dialog_page_take_msg_labels(struct ariel_dialog_page *p, const char *fn, int32_t user, uint32_t mode,
					   uint32_t button_type, const uint8_t *msg, uint32_t len, const char *label0,
					   const char *label1);

/* the same for a system message request (kind 3, mode 3: amendment 6, ariel_dialog_request_msg_system) */
uint32_t ariel_dialog_page_take_msg_system(struct ariel_dialog_page *p, const char *fn, int32_t user,
					   uint32_t sys_type);

/* the same for a save data request (kind 5: ariel_dialog_request_save_fields, f the fields of
 * amendments 4 and 5); at most ARIEL_DIALOG_SAVES_MAX names copied, count written as given */
uint32_t ariel_dialog_page_take_save(struct ariel_dialog_page *p, const char *fn, int32_t user, uint32_t mode,
				     const char (*names)[ARIEL_DIALOG_SAVE_NAME], uint32_t count,
				     const struct ariel_dialog_save_fields *f);

#endif
