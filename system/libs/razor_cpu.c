// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceRazorCpu, the three job-manager markers title A and C's libSceJobManager
 * imports (import-coverage class A, research/libSceAgcDriver-spec/batch-3-and-lot-4.md "Lot 4"). Sources, evidence
 * level 3 (read, not copied): AnyPS5 6c1efc7 core/libs/prx/libSceRazorCpu/Export.cpp:15-40.
 * Nothing here was run on a PS5. The NIDs are the names hashed (nid_table.c).
 *
 * Razor CPU is the console's CPU profiler. With no profiler attached the markers are recorded
 * nowhere and every call answers 0 (as in AnyPS5); their arguments are not read.
 * - sceRazorCpuJobManagerDispatch(label, first_id, second_id, first_count, second_count,
 *   first_value, second_value): 0 (:15-24).
 * - sceRazorCpuJobManagerJob(first_id, second_id, third_id, event): 0 (:26-32).
 * - sceRazorCpuJobManagerSequence(label, first_id, second_id, event): 0 (:34-40).
 */
#include <stdint.h>

#include "process.h"

int sceRazorCpuJobManagerDispatch(const char *label, uint16_t first_id, uint16_t second_id, uint16_t first_count,
				  uint16_t second_count, uint64_t first_value, uint64_t second_value)
{
	ARIEL_CALL_HOT("%p, %u, %u, %u, %u, %#llx, %#llx", (const void *)label, first_id, second_id, first_count,
		       second_count, (unsigned long long)first_value, (unsigned long long)second_value);
	return 0;
}

int sceRazorCpuJobManagerJob(uint16_t first_id, uint16_t second_id, uint16_t third_id, uint16_t event)
{
	ARIEL_CALL_HOT("%u, %u, %u, %u", first_id, second_id, third_id, event);
	return 0;
}

int sceRazorCpuJobManagerSequence(const char *label, uint16_t first_id, uint16_t second_id, uint16_t event)
{
	ARIEL_CALL_HOT("%p, %u, %u, %u", (const void *)label, first_id, second_id, event);
	return 0;
}
