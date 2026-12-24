// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: the data objects it exports (step 4, in the order the titles touch
 * them). A data import binds to the object's address (GLOB_DAT / R_X86_64_64).
 *
 * - __stack_chk_guard: the 64-bit stack-protector canary the title's code compares against.
 *   AnyPS5 6c1efc7 core/libs/prx/libc/src/specifics/gcc/StackGuard.cpp:5 and Kyty 4733b7e
 *   source/emulator/src/Libs/LibKernel.cpp:99, 639 (LIB_OBJECT "f7uOxY9mM1U") both export one
 *   uint64_t with a fixed value; Ariel draws it at start (getrandom), the canary's purpose. The C
 *   name is ariel_stack_chk_guard so it never meets a host symbol (system/check_nids.py accepts
 *   "ariel_" + the name without leading underscores).
 */
#include <stdint.h>
#include <sys/random.h>

uint64_t ariel_stack_chk_guard;

void ariel_kernel_data_init(void)
{
	if (getrandom(&ariel_stack_chk_guard, sizeof ariel_stack_chk_guard, 0) != sizeof ariel_stack_chk_guard ||
	    !ariel_stack_chk_guard)
		ariel_stack_chk_guard = 0x2f8c6d1e93a54b07ull;   /* any nonzero value: only the title compares it */
}
