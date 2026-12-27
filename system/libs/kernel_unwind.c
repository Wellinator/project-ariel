// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: what a module's unwinder needs (research/libkernel-spec/modules.md,
 * "sceKernelGetModuleInfoForUnwind"). The title's libc.prx (its C++ runtime) asks for the module
 * holding a return address when it unwinds an exception: IL2CPP throws managed exceptions as C++
 * ones.
 *
 * sceKernelGetModuleInfoForUnwind(u64 addr, int flags, ModuleInfoForUnwind *info) (AnyPS5 6c1efc7
 * core/libs/prx/libkernel/Module/src/Module.cpp:181-277, the struct SceTypes.hpp:278-286; level
 * 3; not in Kyty): { u64 st_size; char name[256]; u64 eh_frame_hdr_addr, eh_frame_addr,
 * eh_frame_size, seg0_addr, seg0_size } = 304 bytes. Measured on firmware 13.60 (AnyPS5's note):
 * an address in no loaded module answers 0x80020003 (ESRCH) with st_size cleared to 0; segment 0
 * is the module's first segment; eh_frame_size includes the zero terminator. A null info: EFAULT
 * (AnyPS5). The flags are ignored (AnyPS5). The name: the console gave an empty one for its
 * system modules; for a title's module it is not known, Ariel gives the file name.
 * eh_frame_addr is read from the PT_GNU_EH_FRAME header (the LSB's .eh_frame_hdr layout: version 1,
 * then the encodings of eh_frame_ptr, fde_count and the table, then eh_frame_ptr); the size walks
 * the CIE / FDE records to the zero-length terminator.
 */
#define _GNU_SOURCE
#include <link.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process.h"

#define SCE_ESRCH  ((int)0x80020003)
#define SCE_EFAULT ((int)0x8002000e)

struct module_info_for_unwind {
	uint64_t st_size;
	char name[256];
	uint64_t eh_frame_hdr_addr, eh_frame_addr, eh_frame_size, seg0_addr, seg0_size;
};
_Static_assert(sizeof(struct module_info_for_unwind) == 304, "AnyPS5 SceTypes.hpp ModuleInfoForUnwind");

/* DW_EH_PE encodings (the LSB, "DWARF Extensions"): low nibble the format, high the base */
static int read_encoded(const uint8_t *p, uint8_t enc, uint64_t *out)
{
	uint64_t v;
	switch (enc & 0x0f) {
	case 0x03: { uint32_t x; memcpy(&x, p, 4); v = x; break; }                     /* udata4 */
	case 0x0b: { int32_t x; memcpy(&x, p, 4); v = (uint64_t)(int64_t)x; break; }   /* sdata4 */
	case 0x04: case 0x0c: memcpy(&v, p, 8); break;                                 /* u/sdata8 */
	default: return -1;
	}
	switch (enc & 0x70) {
	case 0x00: break;                                       /* absolute */
	case 0x10: v += (uint64_t)(uintptr_t)p; break;          /* pcrel */
	default: return -1;
	}
	*out = v;
	return 0;
}

/* the bytes of the .eh_frame at 'f' up to and including its zero terminator, within 'limit' */
static uint64_t eh_frame_size(const uint8_t *f, uint64_t limit)
{
	uint64_t at = 0;
	while (at + 4 <= limit) {
		uint32_t len;
		memcpy(&len, f + at, 4);
		if (len == 0)
			return at + 4;
		if (len == 0xffffffffu) {
			uint64_t l64;
			if (at + 12 > limit)
				break;
			memcpy(&l64, f + at + 4, 8);
			at += 12 + l64;
		} else {
			at += 4 + (uint64_t)len;
		}
	}
	return 0;       /* no terminator inside the module */
}

/* The .eh_frame size of each title module, walked once (board 2026-11-24, title A: the walk on every
 * call cost 555 us, 54,708 calls and 30.5 s over one run's two lookups). A module stays mapped
 * once loaded (kernel_module.c: sceKernelStopUnloadModule and dlclose keep it), so its slot keeps
 * its .eh_frame; the size is kept with the eh_frame_ptr it was walked from, and a different pointer
 * walks again. The answer is the same as the walk on every call; when the console computes it is
 * not known. Index = module id; 0 unused. */
static struct { uint64_t frame, size; } g_eh_cache[ARIEL_MAX_MODULES + 1];
static pthread_mutex_t g_eh_lock = PTHREAD_MUTEX_INITIALIZER;

/* the eh_frame fields from a header at 'h' inside [lo, hi); 'slot' the module id whose size is
 * kept, 0 for a host image (not kept). BC-250: 0, or -1 with a note on malformed tables
 * (permissive: the caller reports ESRCH instead of stopping the run). */
static int fill_frames(struct module_info_for_unwind *r, const uint8_t *h, uint64_t lo, uint64_t hi, unsigned slot)
{
	static unsigned noted;
	r->eh_frame_hdr_addr = (uint64_t)(uintptr_t)h;
	uint64_t f = 0;
	if (h[0] != 1 || read_encoded(h + 4, h[1], &f)) {
		if (noted++ < 4)
			printf("[unwind] .eh_frame_hdr at %p cannot be read (version or encoding); ESRCH\n", (const void *)h);
		return -1;
	}
	if (f < lo || f >= hi) {
		if (noted++ < 4)
			printf("[unwind] eh_frame_ptr %#llx outside [%#llx, %#llx); ESRCH\n", (unsigned long long)f,
			       (unsigned long long)lo, (unsigned long long)hi);
		return -1;
	}
	r->eh_frame_addr = f;
	uint64_t size = 0;
	if (slot) {
		pthread_mutex_lock(&g_eh_lock);
		if (g_eh_cache[slot].frame == f)
			size = g_eh_cache[slot].size;
		pthread_mutex_unlock(&g_eh_lock);
	}
	if (!size) {
		size = eh_frame_size((const uint8_t *)(uintptr_t)f, hi - f);
		if (!size) {
			if (noted++ < 4)
				printf("[unwind] .eh_frame at %#llx has no terminator in its module; ESRCH\n",
				       (unsigned long long)f);
			return -1;
		}
		if (slot) {
			pthread_mutex_lock(&g_eh_lock);
			g_eh_cache[slot].frame = f, g_eh_cache[slot].size = size;
			pthread_mutex_unlock(&g_eh_lock);
		}
	}
	r->eh_frame_size = size;
	return 0;
}

/* An address in Ariel's own code (the loader and its libraries, or a host library): a title's
 * unwinder walking through Ariel's C frames. The host image holding it is reported with its own
 * PT_GNU_EH_FRAME (the same x86-64 DWARF call-frame information), found by dl_iterate_phdr. */
struct host_search {
	uint64_t addr;
	struct module_info_for_unwind *r;
	int found;
};

static int host_image(struct dl_phdr_info *image, size_t size, void *data)
{
	(void)size;
	struct host_search *s = data;
	const ElfW(Phdr) *first = NULL, *eh = NULL;
	int holds = 0;
	uint64_t lo = UINT64_MAX, hi = 0;
	for (unsigned k = 0; k < image->dlpi_phnum; k++) {
		const ElfW(Phdr) *p = &image->dlpi_phdr[k];
		uint64_t start = image->dlpi_addr + p->p_vaddr;
		if (p->p_type == PT_LOAD) {
			if (!first)
				first = p;
			if (s->addr >= start && s->addr - start < p->p_memsz)
				holds = 1;
			if (start < lo)
				lo = start;
			if (start + p->p_memsz > hi)
				hi = start + p->p_memsz;
		}
		if (p->p_type == PT_GNU_EH_FRAME)
			eh = p;
	}
	if (!holds)
		return 0;
	struct module_info_for_unwind *r = s->r;
	memset(r, 0, sizeof *r);
	r->st_size = sizeof *r;
	const char *n = image->dlpi_name && *image->dlpi_name ? image->dlpi_name : "ariel-run";
	const char *slash = strrchr(n, '/');
	snprintf(r->name, sizeof r->name, "%s", slash ? slash + 1 : n);
	r->seg0_addr = image->dlpi_addr + first->p_vaddr;
	r->seg0_size = first->p_memsz;
	if (eh)
		fill_frames(r, (const uint8_t *)(uintptr_t)(image->dlpi_addr + eh->p_vaddr), lo, hi, 0);
	/* a malformed host .eh_frame leaves its size 0: still found, the unwinder gets no table */
	s->found = 1;
	return 1;
}

/* the title's module holding addr (its id in *id), or NULL */
static const struct ariel_module *title_module(uint64_t addr, unsigned *id)
{
	for (unsigned i = 1; i <= ariel_nmods() && i <= ARIEL_MAX_MODULES; i++) {
		const struct ariel_module *c = &g_ariel.mods[i];
		if (c->base && addr >= (uint64_t)(uintptr_t)c->base && addr < (uint64_t)(uintptr_t)c->base + c->span) {
			*id = i;
			return c;
		}
	}
	return NULL;
}

/* The answer for addr: the title's module holding it, else the host image holding it (Ariel's own
 * code: the loader, its libraries, glibc), with an empty name as the console gives for its system
 * modules (libkernel, libSceLibcInternal; firmware 13.60, AnyPS5's note): Ariel's code plays their
 * part, and the title's unwinder walks its frames by their own call-frame information (a title
 * callback called from inside an Ariel function, an exception caught above it). 0, or ESRCH with
 * st_size 0 when nothing holds the address. */
static int lookup(uint64_t addr, struct module_info_for_unwind *info)
{
	struct module_info_for_unwind r;
	memset(&r, 0, sizeof r);
	unsigned id = 0;
	const struct ariel_module *m = title_module(addr, &id);
	if (m) {
		r.st_size = sizeof r;
		const char *slash = m->name ? strrchr(m->name, '/') : NULL;
		snprintf(r.name, sizeof r.name, "%s", slash ? slash + 1 : m->name ? m->name : "");
		r.seg0_addr = (uint64_t)(uintptr_t)m->base + m->seg0_vaddr;
		r.seg0_size = m->seg0_size;
		if (m->eh_hdr_size && fill_frames(&r, m->base + m->eh_hdr_vaddr, (uint64_t)(uintptr_t)m->base,
						  (uint64_t)(uintptr_t)m->base + m->span, id)) {
			r.eh_frame_addr = r.eh_frame_size = 0;
			memcpy(info, &r, sizeof r);
			return SCE_ESRCH;
		}
		memcpy(info, &r, sizeof r);
		return 0;
	}
	struct host_search hs = { addr, &r, 0 };
	dl_iterate_phdr(host_image, &hs);
	if (!hs.found) {
		printf("[unwind] %#llx: in no module and no host image; ESRCH\n", (unsigned long long)addr);
		info->st_size = 0;
		return SCE_ESRCH;
	}
	static unsigned logged;
	if (logged++ < 16)
		printf("[unwind] %#llx is in Ariel's %s at +%#llx (eh_frame %#llx +%#llx); reported with an empty name\n",
		       (unsigned long long)addr, r.name, (unsigned long long)(addr - r.seg0_addr),
		       (unsigned long long)r.eh_frame_addr, (unsigned long long)r.eh_frame_size);
	r.name[0] = 0;
	memcpy(info, &r, sizeof r);
	return 0;
}

/* sceSysmoduleGetModuleInfoForUnwind(u64 addr, int flags, ModuleInfoForUnwind *info) (AnyPS5
 * core/libs/prx/libSceSysmodule/Export.cpp:179-185: the host mapping holding the address, without
 * tables; it throws when there is none; level 3, the console's answers are not known). The title's
 * libc.prx calls it after the libkernel one while unwinding. Ariel: the same lookup; nothing holding
 * the address stops the run (not known). */
int sceSysmoduleGetModuleInfoForUnwind(uint64_t addr, int flags, struct module_info_for_unwind *info)
{
	ARIEL_CALL_HOT("%#llx, %#x, %p", (unsigned long long)addr, flags, (void *)info);
	if (!info)
		return SCE_EFAULT;
	/* permissive: an address in no module answers ESRCH (the same as the libkernel lookup) */
	return lookup(addr, info);
}

int sceKernelGetModuleInfoForUnwind(uint64_t addr, int flags, struct module_info_for_unwind *info)
{
	ARIEL_CALL_HOT("%#llx, %#x, %p", (unsigned long long)addr, flags, (void *)info);
	if (!info)
		return SCE_EFAULT;
	return lookup(addr, info);
}

/* _is_signal_return(u64 pc) (research/libkernel-spec/modules.md; AnyPS5
 * core/libs/prx/libkernel/System/src/Signals.cpp:865-868): whether pc is the kernel's
 * signal-return trampoline, so the unwinder can step over a signal frame. 0: Ariel delivers a
 * title's signals from a host handler, whose frames the host image's own call-frame information
 * describes (the Sysmodule lookup above reports it). */
int _is_signal_return(uint64_t pc)
{
	ARIEL_CALL_HOT("%#llx", (unsigned long long)pc);
	return 0;
}
