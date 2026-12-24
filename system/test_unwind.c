// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/kernel_unwind.c (research/libkernel-spec/modules.md,
 * "sceKernelGetModuleInfoForUnwind"), on a module built in memory: segment 0 at vaddr 0, an
 * .eh_frame_hdr at 0x1000 (version 1, eh_frame_ptr pcrel sdata4 as title A's modules have it), an
 * .eh_frame at 0x2000 with a CIE, an FDE and the zero terminator. Run by `make -C system check`.
 * Exit 0 = every expectation held and the control failed as it must.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

struct info { uint64_t st_size; char name[256]; uint64_t hdr, frame, frame_size, seg0, seg0_size; };
int sceKernelGetModuleInfoForUnwind(uint64_t addr, int flags, struct info *info);
int sceSysmoduleGetModuleInfoForUnwind(uint64_t addr, int flags, struct info *info);
int _is_signal_return(uint64_t pc);
int main(void);

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

static uint8_t g_mod[0x10000] __attribute__((aligned(0x4000)));

static void put32(uint32_t at, uint32_t v) { memcpy(g_mod + at, &v, 4); }

int main(void)
{
	/* .eh_frame_hdr at 0x1000: version 1, ptr pcrel|sdata4, count udata4, table datarel|sdata4 */
	g_mod[0x1000] = 1, g_mod[0x1001] = 0x1b, g_mod[0x1002] = 0x03, g_mod[0x1003] = 0x3b;
	put32(0x1004, 0x2000 - 0x1004);                 /* eh_frame_ptr, from its own address */
	/* .eh_frame at 0x2000: a CIE (length 0x14), an FDE (length 0x1c), the terminator */
	put32(0x2000, 0x14);
	put32(0x2018, 0x1c);
	put32(0x2038, 0);
	struct ariel_module *m = &g_ariel.mods[1];
	m->name = "/app0/eboot.bin";
	m->base = g_mod;
	m->span = sizeof g_mod;
	m->eh_hdr_vaddr = 0x1000, m->eh_hdr_size = 0x40;
	m->seg0_vaddr = 0, m->seg0_size = 0x1000;
	g_ariel.nmods = 1;
	uint64_t base = (uint64_t)(uintptr_t)g_mod;

	struct info i;
	memset(&i, 0x5a, sizeof i);
	expect("null info", sceKernelGetModuleInfoForUnwind(base, 0, NULL), (int)0x8002000e);
	uint8_t *anon = mmap(NULL, 0x4000, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	expect("an address in no module and no image", sceKernelGetModuleInfoForUnwind((uint64_t)(uintptr_t)anon, 0, &i),
	       (int)0x80020003);
	expect("st_size cleared", (long long)i.st_size, 0);
	expect("an address in the module", sceKernelGetModuleInfoForUnwind(base + 0x123, 0, &i), 0);
	expect("st_size", (long long)i.st_size, 304);
	expect("name: the file name", strcmp(i.name, "eboot.bin"), 0);
	expect("eh_frame_hdr_addr", (long long)i.hdr, (long long)(base + 0x1000));
	expect("eh_frame_addr", (long long)i.frame, (long long)(base + 0x2000));
	expect("eh_frame_size with the terminator", (long long)i.frame_size, 0x18 + 0x20 + 4);
	expect("seg0", (long long)i.seg0, (long long)base);
	expect("seg0_size", (long long)i.seg0_size, 0x1000);
	expect("the last byte of the module", sceKernelGetModuleInfoForUnwind(base + sizeof g_mod - 1, 1, &i), 0);

	/* the size is walked once per module: with the terminator moved (a walk would now give 0x1c
	 * more), the same eh_frame_ptr answers the kept size; the walk's answer was checked above */
	put32(0x2038, 0x18);
	put32(0x2054, 0);
	expect("kept size: the walk not repeated", sceKernelGetModuleInfoForUnwind(base + 0x123, 0, &i), 0);
	expect("kept size: the first walk's", (long long)i.frame_size, 0x18 + 0x20 + 4);
	expect("Sysmodule: the same kept size", sceSysmoduleGetModuleInfoForUnwind(base + 0x123, 0, &i), 0);
	expect("Sysmodule: the first walk's", (long long)i.frame_size, 0x18 + 0x20 + 4);
	put32(0x2038, 0);
	put32(0x2054, 0);

	/* libSceSysmodule's: a module address as libkernel answers; an address of Ariel's own code (here
	 * this test's main) is the host image with its PT_GNU_EH_FRAME */
	struct info s;
	expect("Sysmodule: a module address", sceSysmoduleGetModuleInfoForUnwind(base + 0x123, 0, &s), 0);
	expect("Sysmodule: same eh_frame as libkernel", (long long)s.frame, (long long)(base + 0x2000));
	memset(&s, 0, sizeof s);
	uint64_t here = (uint64_t)(uintptr_t)&main;
	expect("Sysmodule: Ariel's own code", sceSysmoduleGetModuleInfoForUnwind(here, 0, &s), 0);
	expect("Ariel's code: an empty name, as the console's system modules", s.name[0], 0);
	struct info k;
	expect("libkernel: Ariel's own code too", sceKernelGetModuleInfoForUnwind(here, 0, &k), 0);
	expect("libkernel: the same eh_frame", (long long)k.frame, (long long)s.frame);
	expect("Sysmodule: host image has eh_frame_hdr", s.hdr != 0, 1);
	expect("Sysmodule: eh_frame size > 4", s.frame_size > 4, 1);
	expect("Sysmodule: seg0 below the code", s.seg0 <= here, 1);
	printf("[unwind] host image \"%s\": eh_frame %#llx +%#llx\n", s.name, (unsigned long long)s.frame,
	       (unsigned long long)s.frame_size);

	expect("_is_signal_return", _is_signal_return(here), 0);

	/* control: eh_frame_ptr off by 4 must be seen by the same eh_frame_addr check */
	put32(0x1004, 0x2004 - 0x1004);
	sceKernelGetModuleInfoForUnwind(base + 0x123, 0, &i);
	/* a different eh_frame_ptr walks again (from 0x2004 the first word is 0: size 4), not the kept size */
	expect("another eh_frame_ptr: walked again", (long long)i.frame_size, 4);
	int bad0 = g_bad;
	printf("[unwind] control (must fail):\n");
	expect("control: eh_frame_addr", (long long)i.frame, (long long)(base + 0x2000));
	if (g_bad == bad0 + 1) {
		g_bad--;
		printf("[unwind] control failed as it must\n");
	} else {
		printf("[bad] control: a wrong eh_frame_ptr was not seen\n");
	}
	printf("[unwind] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
