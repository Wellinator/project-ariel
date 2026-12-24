// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: process-wide helpers of research/libkernel-spec/time_process.md that
 * are neither time nor zone, in the order the titles call them.
 *
 * - getpid (libScePosix): the host's id (below).
 * - sceKernelUuidCreate (Xjoosiw+XPI): a random UUID in four 32-bit words. AnyPS5 6c1efc7
 *   core/libs/prx/libkernel/System/src/Process.cpp:964-972 draws 16 bytes from the host and sets
 *   the version-4 bits (word 1's top nibble 4) and the variant (word 2's low byte, top bits 10);
 *   Kyty 4733b7e src/Libs/LibKernel.cpp:365-379 writes four random words. A null pointer is
 *   EINVAL 0x80020016 in both. Ariel: getrandom, AnyPS5's bits. An unwritable pointer (AnyPS5:
 *   EFAULT) is not detected; the title would fault instead.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/random.h>
#include <unistd.h>

#include "process.h"

int sceKernelUuidCreate(uint32_t *uuid)
{
	ARIEL_CALL_HOT("%p", (void *)uuid);
	if (!uuid)
		return (int)0x80020016u;
	uint32_t v[4];
	size_t got = 0;
	while (got < sizeof v) {
		ssize_t r = getrandom((uint8_t *)v + got, sizeof v - got, 0);
		if (r > 0)
			got += (size_t)r;
		else if (errno != EINTR)
			ariel_stop("sceKernelUuidCreate: getrandom failed\n");
	}
	v[1] = (v[1] & 0x0fffffffu) | 0x40000000u;
	v[2] = (v[2] & 0xffffff3fu) | 0x80u;
	memcpy(uuid, v, sizeof v);
	return 0;
}

/* getpid (libScePosix HoLVWNanBBc; time_process.md): the host's process id, as AnyPS5
 * System/src/Process.cpp:596-605 returns it (the console's ids are its kernel's too) */
int ariel_getpid(void)
{
	ARIEL_CALL_HOT("");
	return (int)getpid();
}

/* ---- batch 2 (research/import-coverage/status.md): exit, the stack guard's failure, debug hooks ---- */

void ariel_status(const char *msg);     /* trap.c: a line the bench reads, flushed */

/* trap.c (fix A, research/teardown-freeze.md): the GPU buffers already handed over carried out
 * before the exit, at most 3 s; weak: this file's tests do not link trap.c */
void ariel_stop_settle(void) __attribute__((weak));

/* _exit(code): the process ends at once, no atexit handlers (AnyPS5 System/src/Process.cpp:726,
 * libc/src/Process.cpp:166); the run ends with the title's code */
void ariel_exit(int code)
{
	char msg[96];
	snprintf(msg, sizeof msg, "[exit] the title called _exit(%d); the run ends\n", code);
	ariel_status(msg);
	if (ariel_stop_settle)
		ariel_stop_settle();
	_exit(code);
}

/* the stack protector found its canary overwritten: the console aborts the process (AnyPS5
 * libc/src/Process.cpp:248, abort; Kyty LibKernel.cpp:118). Ariel stops the run naming it */
void ariel_stack_chk_fail(void)
{
	ariel_stop("__stack_chk_fail: the title's stack protector found its canary overwritten\n");
}

/* __progname: a pointer to the program's name; AnyPS5 gives the literal "eboot.bin"
 * (Process.cpp:580), Kyty the running file's name (LibKernel.cpp:100-108). The title's
 * executable is always eboot.bin */
const char *ariel_progname = "eboot.bin";

/* the debug exception hooks log their two codes and return: no exception is raised on a retail
 * console's path (AnyPS5 System/src/Exception.cpp:1472-1479; Kyty prints the name) */
void sceKernelDebugRaiseException(int c1, int c2)
{
	ARIEL_CALL("%#x, %#x", (unsigned)c1, (unsigned)c2);
	printf("[debug] sceKernelDebugRaiseException(%#x, %#x) from %p: logged, nothing raised\n", (unsigned)c1,
	       (unsigned)c2, __builtin_return_address(0));
}

void sceKernelDebugRaiseExceptionOnReleaseMode(int c1, int c2)
{
	ARIEL_CALL("%#x, %#x", (unsigned)c1, (unsigned)c2);
	printf("[debug] sceKernelDebugRaiseExceptionOnReleaseMode(%#x, %#x) from %p: logged, nothing raised\n",
	       (unsigned)c1, (unsigned)c2, __builtin_return_address(0));
}

/* the C++ runtime reports an uncaught exception's type and what() before terminating: printed, 0
 * (AnyPS5 System/src/Coredump.cpp:46-52) */
int sceKernelDebugWriteCppExceptionInfo(const void *exc, uint64_t unk, const char *type, const char *what)
{
	ARIEL_CALL("%p, %#llx, %p, %p", exc, (unsigned long long)unk, (const void *)type, (const void *)what);
	printf("[debug] C++ exception: type \"%s\", what \"%s\"\n", type ? type : "", what ? what : "");
	return 0;
}
