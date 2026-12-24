// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libkernel: modules loaded while the title runs, as specified in
 * research/libkernel-spec/modules.md (sceKernelLoadStartModule, sceKernelDlsym; sources there, evidence level 3:
 * AnyPS5 6c1efc7 core/libs/prx/libkernel/Module/src/Module.cpp:157-179, 300-315, Kyty 4733b7e
 * source/emulator/src/Libs/LibKernel.cpp:136-170; read, not copied).
 *
 * A module under /app0 goes through the loader (system/loader/ariel_run.c ariel_load_runtime: the
 * same path the shipped modules take at start, then the earlier modules' slots it provides are
 * rebound and its DT_INIT runs with (args, argp, NULL)). A /system/common/lib/<name>.sprx whose
 * library has rows in Ariel's NID table gets a handle naming it, with no code mapped (its
 * functions are Ariel's, bound at load). Anything else is ENOENT. Errors are returned as the handle
 * value: 0x80020000 | the FreeBSD errno (EFAULT for a null path, ENOENT when it cannot load).
 * Only ariel-run links this file (it calls into the loader).
 */
#include <elf.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "process.h"

int ariel_load_runtime(const char *linux_path, size_t args, const void *argp, int *res);
int ariel_app0_path(const char *path, char *out, size_t outsz);
bool ariel_lib_has_library(const char *lib);
uint64_t ariel_lib_lookup(const char *lib, const char *nid);
uint64_t ariel_lib_lookup_nid(const char *nid);
uint64_t ariel_module_dlsym(int handle, const char *nid);

#define SCE_ENOENT ((int)0x80020002u)
#define SCE_ESRCH  ((int)0x80020003u)
#define SCE_EFAULT ((int)0x8002000Eu)
#define SYSTEM_LIB_HANDLE 0x10000       /* + a counter: Ariel's handles for system libraries */
#define SYSTEM_LIBS_MAX 64

static char g_syslib[SYSTEM_LIBS_MAX][128];      /* the library name behind each system handle */

int sceKernelLoadStartModule(const char *path, size_t args, const void *argp, uint32_t flags, const void *opt,
			     int *res)
{
	ARIEL_CALL("\"%s\", %zu, %p, %#x, %p, %p", path ? path : "(null)", args, argp, flags, opt, (void *)res);
	if (!path)
		return SCE_EFAULT;
	if (flags || opt)
		printf("[load] flags %#x / opt %p: not modelled, ignored (modules.md, open)\n", flags, opt);
	static const char syslib[] = "/system/common/lib/";
	if (!strncmp(path, syslib, sizeof syslib - 1)) {
		char lib[128];
		snprintf(lib, sizeof lib, "%s", path + sizeof syslib - 1);
		char *dot = strchr(lib, '.');
		if (dot)
			*dot = 0;
		if (!ariel_lib_has_library(lib)) {
			printf("[load] %s: Ariel has no %s; ENOENT\n", path, lib);
			return SCE_ENOENT;
		}
		static int next;
		int k = __atomic_fetch_add(&next, 1, __ATOMIC_RELAXED);
		int h = SYSTEM_LIB_HANDLE + k;
		if (k < SYSTEM_LIBS_MAX)
			snprintf(g_syslib[k], sizeof g_syslib[k], "%s", lib);
		printf("[load] %s: Ariel's own %s, handle %#x (no code mapped)\n", path, lib, h);
		if (res)
			*res = 0;
		return h;
	}
	char lp[2048];
	if (ariel_app0_path(path, lp, sizeof lp)) {
		printf("[load] %s: not found under a mount; ENOENT\n", path);
		return SCE_ENOENT;
	}
	int h = ariel_load_runtime(lp, args, argp, res);
	return h < 0 ? SCE_ENOENT : h;
}

/* sceKernelDlsym(handle, name, &addr) (research/libkernel-spec/modules.md; AnyPS5 6c1efc7
 * Module/src/Module.cpp:171-179 and DynamicLoader.cpp:508-547, level 3): the PS5 tables hold NIDs,
 * so the name is hashed (nid.c) and the NID looked up in the module's exports, in any of its
 * export libraries. Handle 0 is the default scope: the title's modules in load order, then
 * Ariel's own libraries (the system libraries a PS5 process has loaded). A handle Ariel gave for
 * a system library looks in that library's rows only. A null name or output is EFAULT; a symbol
 * nothing exports, or a handle Ariel did not give, is ESRCH, and *addr is left alone. */
int sceKernelDlsym(int handle, const char *name, void **addr)
{
	ARIEL_CALL("%#x, \"%s\", %p", handle, name ? name : "(null)", (void *)addr);
	if (!name || !addr)
		return SCE_EFAULT;
	char nid[ARIEL_NID_BYTES];
	ariel_nid(name, nid);
	uint64_t a = 0;
	if (handle >= SYSTEM_LIB_HANDLE && handle < SYSTEM_LIB_HANDLE + SYSTEM_LIBS_MAX) {
		const char *lib = g_syslib[handle - SYSTEM_LIB_HANDLE];
		a = *lib ? ariel_lib_lookup(lib, nid) : 0;
	} else {
		a = ariel_module_dlsym(handle, nid);
		if (!a && handle == 0)
			a = ariel_lib_lookup_nid(nid);
	}
	if (!a) {
		printf("[load] dlsym %#x \"%s\" (NID %s): not exported; ESRCH\n", handle, name, nid);
		return SCE_ESRCH;
	}
	printf("[load] dlsym %#x \"%s\" (NID %s) -> %#llx\n", handle, name, nid, (unsigned long long)a);
	*addr = (void *)(uintptr_t)a;
	return 0;
}

/* ---- batch 2 (research/import-coverage/status.md): module information by address ---- */

#define SCE_EINVAL ((int)0x80020016u)

/* ModuleInfoEx (AnyPS5 6c1efc7 core/libs/SceTypes.hpp:251, 0x1A8 bytes) */
struct module_info_ex {
	uint64_t st_size;
	char name[256];
	int32_t id;
	uint32_t tls_index;
	uint64_t tls_init_addr;
	uint32_t tls_init_size, tls_size, tls_offset, tls_align;
	uint64_t init_proc_addr, fini_proc_addr, reserved1, reserved2;
	uint64_t eh_frame_hdr_addr, eh_frame_addr;
	uint32_t eh_frame_hdr_size, eh_frame_size;
	struct { uint64_t address; uint32_t size; int32_t prot; } segments[4];
	uint32_t segment_count, ref_count;
};
_Static_assert(sizeof(struct module_info_ex) == 0x1A8, "AnyPS5 SceTypes.hpp ModuleInfoEx");

/* the title's module holding addr (module id 1 the executable, n + 1 the n-th loaded), or NULL */
static const struct ariel_module *module_at(uint64_t addr, unsigned *id)
{
	for (unsigned i = 1; i <= ariel_nmods(); i++) {
		const struct ariel_module *m = &g_ariel.mods[i];
		if (m->base && addr >= (uint64_t)(uintptr_t)m->base && addr - (uint64_t)(uintptr_t)m->base < m->span) {
			*id = i;
			return m;
		}
	}
	return NULL;
}

/* the size of the .eh_frame from its header, terminator included (kernel_unwind.c reads it the
 * same way); 0 if it cannot be read */
static void eh_frame_of(const struct ariel_module *m, struct module_info_ex *r)
{
	const uint8_t *h = m->base + m->eh_hdr_vaddr;
	if (h[0] != 1 || (h[1] & 0x0f) != 0x0b || (h[1] & 0x70) != 0x10)
		return;         /* version 1, pcrel sdata4: what the titles' modules carry */
	int32_t rel;
	memcpy(&rel, h + 4, 4);
	const uint8_t *f = h + 4 + rel;
	uint64_t lim = (uint64_t)(uintptr_t)(m->base + m->span), at = 0;
	if ((uint64_t)(uintptr_t)f < (uint64_t)(uintptr_t)m->base || (uint64_t)(uintptr_t)f >= lim)
		return;
	while ((uint64_t)(uintptr_t)(f + at) + 4 <= lim) {
		uint32_t len;
		memcpy(&len, f + at, 4);
		if (len == 0) {
			r->eh_frame_addr = (uint64_t)(uintptr_t)f;
			r->eh_frame_size = (uint32_t)(at + 4);
			return;
		}
		if (len == 0xffffffffu)
			return;         /* 64-bit lengths: not in the titles' modules */
		at += 4 + (uint64_t)len;
	}
}

/* sceKernelGetModuleInfoFromAddr(addr, flags, info) (AnyPS5 Module/src/ModuleInfo.cpp:281-313,
 * 557-593): flags other than 1 or 2 zero *info and answer EINVAL; a null info EFAULT; an address
 * in none of the title's modules zeroes *info and answers ESRCH (flags 2 also refuses system
 * images: Ariel's own code is never a module here). The name is the module's file name; segments
 * are the first four PT_LOADs with the PS5's prot bits (R 1, W 2, X 4); ref_count 1. st_size is
 * set to the structure's size: __elf_phdr_match_addr tells this structure from a dl_phdr_info by
 * it (AnyPS5 leaves the caller's value; the console's is not known) */
int sceKernelGetModuleInfoFromAddr(uint64_t addr, int flags, struct module_info_ex *info)
{
	ARIEL_CALL("%#llx, %d, %p", (unsigned long long)addr, flags, (void *)info);
	if (flags != 1 && flags != 2) {
		if (info)
			memset(info, 0, sizeof *info);
		return SCE_EINVAL;
	}
	if (!info)
		return SCE_EFAULT;
	unsigned id = 0;
	const struct ariel_module *m = module_at(addr, &id);
	memset(info, 0, sizeof *info);
	if (!m)
		return SCE_ESRCH;
	info->st_size = sizeof *info;
	snprintf(info->name, sizeof info->name, "%s", m->name ? m->name : "");
	info->id = (int32_t)id;
	info->tls_index = id;
	if (m->tls_memsz) {
		info->tls_init_addr = (uint64_t)(uintptr_t)m->tls_image;
		info->tls_init_size = (uint32_t)m->tls_filesz;
		info->tls_size = (uint32_t)m->tls_memsz;
		info->tls_align = (uint32_t)m->tls_align;
	}
	if (m->init)
		info->init_proc_addr = (uint64_t)(uintptr_t)m->base + m->init;
	if (m->fini)
		info->fini_proc_addr = (uint64_t)(uintptr_t)m->base + m->fini;
	if (m->eh_hdr_size) {
		info->eh_frame_hdr_addr = (uint64_t)(uintptr_t)m->base + m->eh_hdr_vaddr;
		info->eh_frame_hdr_size = (uint32_t)m->eh_hdr_size;
		eh_frame_of(m, info);
	}
	for (unsigned k = 0; k < m->nseg && k < 4; k++) {
		info->segments[k].address = (uint64_t)(uintptr_t)m->base + m->seg_vaddr[k];
		info->segments[k].size = (uint32_t)m->seg_size[k];
		int pf = m->seg_prot[k];
		info->segments[k].prot = (pf & 4 ? 1 : 0) | (pf & 2 ? 2 : 0) | (pf & 1 ? 4 : 0);
		info->segment_count = k + 1;
	}
	info->ref_count = 1;
	return 0;
}

/* FreeBSD's struct dl_phdr_info (include/link.h; the same as glibc's on x86-64): dlpi_addr,
 * dlpi_name, dlpi_phdr, dlpi_phnum */
struct ps5_dl_phdr_info {
	uint64_t dlpi_addr;
	const char *dlpi_name;
	const Elf64_Phdr *dlpi_phdr;
	uint16_t dlpi_phnum;
};

/* FreeBSD's test (lib/libc/gen/elf_utils.c __elf_phdr_match_addr): a pointer-sized object at
 * addr lies in [start, start + size) with its end strictly below the segment's end, so
 * addr + 8 == end does not match (research/clean-room/kernel_module.md 2.1, decision 3) */
static bool segment_holds_pointer(uint64_t start, uint64_t size, uint64_t addr)
{
	const uint64_t end = start + size;
	return addr >= start && addr < end && end - addr > sizeof(void *);
}

#define MODULE_PROT_X 4 /* ModuleInfoEx prot: R 1, W 2, X 4 (sceKernelGetModuleInfoFromAddr above) */

/* __elf_phdr_match_addr(info, addr) (research/clean-room/kernel_module.md 2.1): 1 when addr lies
 * in an executable segment of the module `info` describes, else 0. `info` is a ModuleInfoEx when
 * its st_size is that structure's size (Ariel's sceKernelGetModuleInfoFromAddr writes it), else a
 * dl_phdr_info. Which one the console's libc.prx passes is open (modules.md "Open") */
int ariel_elf_phdr_match_addr(void *info, void *addr)
{
	ARIEL_CALL("%p, %p", info, addr);
	if (!info)
		return 0;       /* Ariel's choice: no console answer is known */
	const uint64_t a = (uint64_t)(uintptr_t)addr;
	const struct module_info_ex *mi = info;
	if (mi->st_size == sizeof *mi) {
		const uint32_t n = mi->segment_count < 4 ? mi->segment_count : 4;
		for (uint32_t k = 0; k < n; k++)
			if ((mi->segments[k].prot & MODULE_PROT_X) &&
			    segment_holds_pointer(mi->segments[k].address, mi->segments[k].size, a))
				return 1;
		return 0;
	}
	const struct ps5_dl_phdr_info *dl = info;
	for (uint16_t k = 0; dl->dlpi_phdr && k < dl->dlpi_phnum; k++) {
		const Elf64_Phdr *ph = &dl->dlpi_phdr[k];
		if (ph->p_type == PT_LOAD && (ph->p_flags & PF_X) &&
		    segment_holds_pointer(dl->dlpi_addr + ph->p_vaddr, ph->p_memsz, a))
			return 1;
	}
	return 0;
}

/* sceKernelInternalMemoryGetModuleSegmentInfo(out): the executable's first segment (its text),
 * address and size (AnyPS5 ModuleInfo.cpp:615-640; SceTypes.hpp:288) */
struct internal_segment_info { uint64_t address, size; };

int sceKernelInternalMemoryGetModuleSegmentInfo(struct internal_segment_info *r)
{
	ARIEL_CALL("%p", (void *)r);
	if (!r)
		return SCE_EFAULT;
	const struct ariel_module *m = &g_ariel.mods[1];
	if (!m->base || !m->nseg)
		ariel_stop("sceKernelInternalMemoryGetModuleSegmentInfo: the executable is not loaded\n");
	r->address = (uint64_t)(uintptr_t)m->base + m->seg_vaddr[0];
	r->size = m->seg_size[0];
	return 0;
}

/* sceKernelStopUnloadModule(handle, args, argp, flags, opt, res) (AnyPS5 Module.cpp:317-326:
 * the arguments ignored, *res 0, the module closed; ESRCH for an unknown handle). Ariel keeps
 * the module mapped (an unload would leave the slots bound to it dangling) and answers 0 for a
 * handle it gave: a system library's or a loaded module's id */
int sceKernelStopUnloadModule(int handle, size_t args, const void *argp, uint32_t flags, const void *opt, int *res)
{
	ARIEL_CALL("%#x, %zu, %p, %#x, %p, %p", handle, args, argp, flags, opt, (void *)res);
	bool known = (handle >= SYSTEM_LIB_HANDLE && handle < SYSTEM_LIB_HANDLE + SYSTEM_LIBS_MAX &&
		      g_syslib[handle - SYSTEM_LIB_HANDLE][0]) ||
		     (handle > 1 && (unsigned)handle <= ariel_nmods() && g_ariel.mods[handle].base);
	if (!known)
		return SCE_ESRCH;
	if (res)
		*res = 0;
	printf("[load] stop/unload of handle %#x: answered 0, the module stays mapped\n", handle);
	return 0;
}

/* ---- batch 3 (research/libkernel-spec/batch3.md): the dl* names ---- */

/*
 * dlopen / dlsym / dlclose (research/clean-room/kernel_module.md 2.2 to 2.5). A module is opened
 * the way the PS5's loader opens it, through sceKernelLoadStartModule; a symbol is found through
 * sceKernelDlsym. The handle a title gets is the address of a slot in a process-wide table
 * (Ariel's choice): slot 0 is the default scope (sce handle 0, dlopen(NULL)); every other slot
 * holds one module by the path dlopen was given, its sce handle and how many opens are not yet
 * closed. As POSIX dlopen answers the same handle for the same object and counts its references,
 * a path already open reuses its slot without loading again (sceKernelLoadStartModule gives a new
 * handle on each load of a system library, so the sce handle cannot be the key), and dlclose ends
 * the slot only at its last close. A slot's address is never NULL, RTLD_NEXT, RTLD_DEFAULT or
 * RTLD_SELF.
 */
#define DL_RTLD_TRACE  0x200            /* FreeBSD release/11.0.0 include/dlfcn.h */
#define DL_RTLD_NOLOAD 0x2000
#define DL_RTLD_NEXT    ((void *)(intptr_t)-1)
#define DL_RTLD_DEFAULT ((void *)(intptr_t)-2)
#define DL_RTLD_SELF    ((void *)(intptr_t)-3)
#define DL_SLOTS 256                    /* the default scope and 255 modules open at once */

struct dl_slot {
	char *path;                     /* NULL: a free slot (slot 0: the default scope) */
	int sce;                        /* the sce handle */
	unsigned opens;                 /* dlopen calls not yet closed */
};

static struct dl_slot g_dl_slots[DL_SLOTS];
static pthread_mutex_t g_dl_lk = PTHREAD_MUTEX_INITIALIZER;

/* dlerror's next message, for the calling thread (2.5): a constant string */
static void dl_fail(const char *text)
{
	ariel_thread()->dlerror = text;
}

/* the open slot of `path` with one more open, or NULL; g_dl_lk held */
static struct dl_slot *dl_reopen_locked(const char *path)
{
	for (int i = 1; i < DL_SLOTS; i++)
		if (g_dl_slots[i].path && !strcmp(g_dl_slots[i].path, path)) {
			g_dl_slots[i].opens++;
			return &g_dl_slots[i];
		}
	return NULL;
}

/* a slot for `path`, loaded as `sce`: the one another thread made meanwhile, else a new one */
static void *dl_slot_add(const char *path, int sce)
{
	pthread_mutex_lock(&g_dl_lk);
	struct dl_slot *s = dl_reopen_locked(path);
	for (int i = 1; !s && i < DL_SLOTS; i++)
		if (!g_dl_slots[i].path) {
			char *copy = strdup(path);
			if (!copy)
				ariel_stop("dlopen: out of memory for the module's path\n");
			s = &g_dl_slots[i];
			*s = (struct dl_slot){ copy, sce, 1 };
		}
	pthread_mutex_unlock(&g_dl_lk);
	if (!s)
		ariel_stop("dlopen: 255 modules open at once (none closed to the last open): Ariel's dl handle "
			   "table is full (research/clean-room/kernel_module.md)\n");
	return s;
}

/* the open slot `handle` names, or NULL (not a slot address, or a slot closed or never used) */
static struct dl_slot *dl_slot_of_locked(const void *handle)
{
	const uintptr_t h = (uintptr_t)handle, first = (uintptr_t)&g_dl_slots[0];
	if (h < first || h >= first + sizeof g_dl_slots || (h - first) % sizeof g_dl_slots[0])
		return NULL;
	struct dl_slot *s = (struct dl_slot *)handle;
	return s == &g_dl_slots[0] || s->path ? s : NULL;
}

/* true with the sce handle when `handle` is an open slot dlopen gave */
static bool dl_sce_of(const void *handle, int *sce)
{
	pthread_mutex_lock(&g_dl_lk);
	const struct dl_slot *s = dl_slot_of_locked(handle);
	if (s)
		*sce = s->sce;
	pthread_mutex_unlock(&g_dl_lk);
	return s != NULL;
}

static void dl_mode_stop(const char *flag)
{
	char why[240];
	snprintf(why, sizeof why, "dlopen: %s is not modelled (FreeBSD: %s); no source gives the console's answer "
		 "(research/clean-room/kernel_module.md)\n", flag,
		 !strcmp(flag, "RTLD_TRACE") ? "list the loaded objects and exit"
					     : "load nothing, a handle only for an object already loaded");
	ariel_stop(why);
}

/* dlopen(path, mode) (2.2): no mode is refused, as FreeBSD 11.0's rtld refuses none; the binding
 * mode (RTLD_LAZY, RTLD_NOW) makes no difference here and RTLD_GLOBAL / RTLD_NODELETE already hold;
 * bits FreeBSD does not define are ignored. RTLD_TRACE and RTLD_NOLOAD stop by name */
void *ariel_dlopen(const char *path, int mode)
{
	ARIEL_CALL("\"%s\", %#x", path ? path : "(null)", mode);
	if (mode & DL_RTLD_TRACE)
		dl_mode_stop("RTLD_TRACE");
	if (mode & DL_RTLD_NOLOAD)
		dl_mode_stop("RTLD_NOLOAD");
	if (!path)
		return &g_dl_slots[0];  /* POSIX: a null file names the global symbol scope */
	if (!*path) {
		dl_fail("dlopen: empty path");
		return NULL;
	}
	pthread_mutex_lock(&g_dl_lk);
	struct dl_slot *open = dl_reopen_locked(path);
	pthread_mutex_unlock(&g_dl_lk);
	if (open)
		return open;
	/* loaded without the lock held: the module's initialiser may call dlopen itself */
	int sce = sceKernelLoadStartModule(path, 0, NULL, 0, NULL, NULL);
	if (sce < 0) {
		dl_fail("dlopen: cannot load the module");
		return NULL;
	}
	return dl_slot_add(path, sce);
}

/* dlsym(handle, name) (2.3) */
void *ariel_dlsym(void *handle, const char *name)
{
	ARIEL_CALL("%p, \"%s\"", handle, name ? name : "(null)");
	if (!name || !*name) {
		dl_fail("dlsym: no symbol name");
		return NULL;
	}
	if (handle == DL_RTLD_NEXT || handle == DL_RTLD_SELF) {
		char why[240];
		snprintf(why, sizeof why, "dlsym(%s, \"%s\"): the search relative to the caller is not modelled "
			 "(research/clean-room/kernel_module.md)\n", handle == DL_RTLD_NEXT ? "RTLD_NEXT" : "RTLD_SELF",
			 name);
		ariel_stop(why);
	}
	int sce = 0;
	if (handle && handle != DL_RTLD_DEFAULT && !dl_sce_of(handle, &sce)) {
		dl_fail("Invalid shared object handle");        /* FreeBSD rtld dlcheck, without the pointer */
		return NULL;
	}
	void *address = NULL;
	if (sceKernelDlsym(sce, name, &address)) {
		dl_fail("Undefined symbol");                    /* FreeBSD rtld find_symdef, without path and name */
		return NULL;
	}
	return address;
}

/* dlclose(handle) (2.4) */
int ariel_dlclose(void *handle)
{
	ARIEL_CALL("%p", handle);
	pthread_mutex_lock(&g_dl_lk);
	struct dl_slot *s = dl_slot_of_locked(handle);
	char *last = NULL;
	int sce = 0;
	if (s && s != &g_dl_slots[0] && --s->opens == 0) {
		/* the last close: the slot ends, so its handle is no longer one dlopen gave */
		last = s->path;
		sce = s->sce;
		*s = (struct dl_slot){ 0 };
	}
	pthread_mutex_unlock(&g_dl_lk);
	free(last);
	if (!s || (last && sceKernelStopUnloadModule(sce, 0, NULL, 0, NULL, NULL))) {
		dl_fail("Invalid shared object handle");
		return -1;
	}
	return 0;
}

/* dlerror(): the calling thread's last message once, then NULL until the next failure (POSIX).
 * The message is kept per thread: Ariel's choice (FreeBSD 11.4's rtld keeps one for the process,
 * the static buffer _rtld_error writes) */
char *ariel_dlerror(void)
{
	ARIEL_CALL("");
	const char *m = ariel_thread()->dlerror;
	ariel_thread()->dlerror = NULL;
	return (char *)m;
}
