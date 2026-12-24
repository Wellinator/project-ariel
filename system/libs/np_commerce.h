// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the PS Store icon state libSceNpCommerce keeps (np_commerce.c,
 * research/clean-room/np-auth.md, section 5). Internal to the system, for the system
 * UI track that will draw the icon: not an SDK or game API, and no PS5 library exports it.
 */
#ifndef ARIEL_NP_COMMERCE_H
#define ARIEL_NP_COMMERCE_H

#include <stdbool.h>
#include <stdint.h>

/* Whether the title asked for the PS Store icon to be shown: true from sceNpCommerceShowPsStoreIcon
 * until sceNpCommerceHidePsStoreIcon, false before any Show. When pos is not null it receives the
 * position the last Show was given (0 before any Show), unchanged by Hide and not range-checked
 * (the reference checks none). The two values are read together, as one atomic word: any thread,
 * any time, no lock, no wait. */
bool ariel_np_commerce_ps_store_icon(int32_t *pos);

#endif
