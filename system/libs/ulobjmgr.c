// SPDX-License-Identifier: MIT
/*
 * Project Ariel - ulobjmgr, the user-level object manager's two calls title A and C's
 * libSceJobManager imports (import-coverage class A, research/libSceAgcDriver-spec/batch-3-and-lot-4.md "Lot 4").
 * Sources, evidence level 3 (read, not copied): AnyPS5 6c1efc7 core/libs/prx/ulobjmgr/Export.cpp:
 * 12-33. Nothing here was run on a PS5. The NIDs are the names hashed (nid_table.c).
 *
 * The console registers user objects (a job manager's queues, for the debugger) with the kernel's
 * object manager. AnyPS5 keeps no registry: an object is accepted with id 0. The errors are plain
 * errno values, positive, as AnyPS5 returns them.
 * - _sceUlobjmgrRegisterObject(object, kind, id): object 0, kind 0 or a null id 22 (EINVAL); else
 *   *id = 0 and 0 (:20-28; a fault writing *id 14, EFAULT: Ariel's pointers are the title's own,
 *   so a bad one faults as on the console's user side).
 * - _sceUlobjmgrUnregisterObject(id): id 0x4000 or over 22 (EINVAL); else 0 (:30-33).
 */
#include <stdint.h>

#include "process.h"

#define ULOBJMGR_EINVAL    22
#define ULOBJMGR_ID_LIMIT  0x4000u

int _sceUlobjmgrRegisterObject(uint64_t object, int32_t kind, uint32_t *id)
{
	ARIEL_CALL("%#llx, %d, %p", (unsigned long long)object, kind, (void *)id);
	if (!object || !kind || !id)
		return ULOBJMGR_EINVAL;
	*id = 0;
	return 0;
}

int _sceUlobjmgrUnregisterObject(uint32_t id)
{
	ARIEL_CALL("%u", id);
	if (id >= ULOBJMGR_ID_LIMIT)
		return ULOBJMGR_EINVAL;
	return 0;
}
