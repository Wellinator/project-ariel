/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the title loader: one loaded PS5 module (the executable or a .prx it ships).
 *
 * sdk/PROPOSAL-title-loader.md, step 3: map the PT_LOAD segments at a base the loader picks (the
 * files are position independent: first segment at vaddr 0), relocate, bind every import by NID.
 *
 * Dynamic tags (Kyty 4733b7e source/emulator/include/Emulator/Loader/Elf.h, level 3): the standard
 * DT_STRTAB / DT_STRSZ / DT_SYMTAB / DT_RELA / DT_RELASZ / DT_JMPREL / DT_PLTRELSZ / DT_INIT /
 * DT_FINI and the SCE ones DT_OS_SYMTABSZ 0x6100003f, DT_OS_NEEDED_MODULE_1 0x61000045,
 * DT_OS_EXPORT_LIB_1 0x61000047, DT_OS_IMPORT_LIB_1 0x61000049; a module or library value is a
 * name offset (bits 31:0) and an id (bits 63:48), Kyty RuntimeLinker.cpp get_dyn_modules /
 * get_dyn_libs. On both titles the table addresses are vaddrs inside a loaded segment (observed,
 * tools/ps5scan/ps5scan.py). A symbol name is "<NID>#<library id>#<module id>", the ids in Kyty's
 * encode_id_64 alphabet.
 * Relocation types: System V x86-64 psABI (R_X86_64_64 1, GLOB_DAT 6, JUMP_SLOT 7, RELATIVE 8,
 * DTPMOD64 16, DTPOFF64 17, TPOFF64 18).
 */
#ifndef ARIEL_LOADER_MODULE_H
#define ARIEL_LOADER_MODULE_H

#include <stdbool.h>
#include <stdint.h>

#include "image.h"

#define MOD_MAX_LIBS 64

struct mod_lib {
	uint16_t id;
	const char *name;       /* in the module's string table */
};

struct mod_counts {
	unsigned rel[19];       /* applied, by type (only the types above are counted) */
	unsigned rel_unsupported;
	unsigned imports;       /* import slots bound (GLOB_DAT, JUMP_SLOT, R_X86_64_64 to an import) */
	unsigned from_modules, from_ariel, trapped_func, trapped_data, weak_null;
};

#define MOD_MAX_SEGS 8

/* how far a module is: its bytes copied, relocated, its pages protected */
enum mod_stage { MOD_COPIED, MOD_LINKED, MOD_PROTECTED };

struct module {
	char name[128];
	struct ps5_image im;
	bool exec;              /* ET_DYNEXEC */
	enum mod_stage stage;
	uint8_t *base;          /* where vaddr 0 is */
	uint64_t span;          /* bytes from base covered by PT_LOAD, rounded to 16 KiB */
	uint64_t load_shift;    /* the --control wrong-base offset applied to RELATIVE */
	/* dynamic */
	const char *strtab;
	uint64_t strsz;
	const Elf64_Sym *sym;
	unsigned nsym;
	const Elf64_Rela *rela, *jmprel;
	unsigned nrela, njmprel;
	uint64_t init, fini;
	struct mod_lib imp[MOD_MAX_LIBS], exp[MOD_MAX_LIBS];
	unsigned nimp, nexp;
	/* TLS (PT_TLS) */
	uint64_t tls_vaddr, tls_filesz, tls_memsz, tls_align;
	unsigned tls_index;     /* the DTPMOD64 value: 1 = the executable */
	uint64_t procparam;     /* vaddr of PT_SCE_PROCPARAM, 0 if none */
	uint64_t eh_hdr_vaddr, eh_hdr_size;     /* PT_GNU_EH_FRAME (0x6474e550), size 0 if none */
	uint64_t seg0_vaddr, seg0_size;         /* the first PT_LOAD */
	uint64_t seg_vaddr[MOD_MAX_SEGS], seg_size[MOD_MAX_SEGS];       /* the PT_LOADs, in order */
	int seg_prot[MOD_MAX_SEGS];             /* their ELF p_flags */
	unsigned nseg;
	/* a second instance of a module standing in for a system library (docs/DECISIONS.md
	 * 2026-11-07, libSceLibcInternal): it answers imports of that library only, by NID, whatever
	 * library names its own export table uses; NULL for an ordinary module */
	const char *serves;
	/* the one import this instance gets its own answer for (libkernel, by NID): own_addr, before
	 * any module or Ariel's table; NULL for an ordinary module (module_load_internal) */
	const char *own_nid;
	uint64_t own_addr;
	/* a stub library (sdk/PROPOSAL-libc-internal.md, title H's libc.prx): its function exports
	 * are not offered to any import (Ariel's libraries answer them, else a trap); its data
	 * exports still are. Set before the first lookup. */
	bool stub_funcs;
	struct mod_counts c;
	/* the exports sorted by NID (made at the first lookup): module_find_export searches it */
	struct mod_export *ex;
	unsigned nex;
	bool ex_made;
};

struct mod_export {
	char nid[16];
	uint16_t lib;           /* the export library id */
	unsigned sym;           /* the symbol index: equal NIDs keep the table's order */
};

/* Opens and maps a module (segments copied, bss zeroed, everything RW until protect). */
int  module_load(struct module *m, const char *path, unsigned tls_index);
/* The title's libc.prx a second time, as libSceLibcInternal (docs/DECISIONS.md 2026-11-07): loaded,
 * named "libSceLibcInternal=<file>", serving that library only, its sceKernelGetProcParam bound to
 * ariel_libc_internal_proc_param (kernel_rtld.c), so that it makes a heap of its own instead of
 * running the title's malloc initialiser again. */
int  module_load_internal(struct module *m, const char *path, unsigned tls_index);
/* Relocates and binds against every module in 'all' (their exports) and the trap tables. */
int  module_link(struct module *m, struct module *all, unsigned nall);
/* Self-checks: every RELATIVE slot holds base + addend inside the image; every bound slot points
 * into a module, Ariel or a trap; the executable's process parameters carry their magic.
 * Prints [check] lines; returns the number of failures. */
unsigned module_check(const struct module *m, const struct module *all, unsigned nall);
/* Final protections from the program headers (PF_X/PF_W/PF_R; a segment with no flags readable). */
int  module_protect(struct module *m);
void module_print(const struct module *m);
/* A module loaded while the title runs: every import slot of m (GLOB_DAT, JUMP_SLOT, R_X86_64_64)
 * whose (library, NID) 'from' exports is rewritten to it (the protections are lifted for the write
 * and put back). Returns the number of slots rewritten, -1 on an error. */
int  module_rebind(struct module *m, const struct module *from);
/* The address a module exports for (library name, NID), or 0. A module with 'serves' set answers
 * only for that library name, matching the NID in any of its export libraries. A NULL library
 * matches the NID in any export library (sceKernelDlsym asks by name only). */
uint64_t module_find_export(const struct module *m, const char *lib, const char *nid);
/* The module's defined function exports (global / weak STT_FUNC with a NID name): their number
 * in *nfunc, the largest number of them sharing one address returned (its vaddr in *addr). */
unsigned module_shared_funcs(const struct module *m, unsigned *nfunc, uint64_t *addr);
/* A stub library: more than half of at least 64 function exports at one address. Title H's
 * libc.prx: 1,872 of 1,874 at 0x50; a retail title's: 1,806 distinct addresses for 1,881. */
bool module_is_stub(unsigned shared, unsigned nfunc);

/* ariel-run --coverage: called for every import slot that neither a module nor Ariel provides,
 * before it is bound to a trap (NULL: not called). */
extern void (*module_unbound_hook)(const struct module *m, const char *lib, const char *nid, bool data);
/* --coverage's control: the first import Ariel provides is treated from then on as provided by
 * nothing; its (library, NID) is kept here, so the run can check that the list shows it. */
extern bool module_hide_first_ariel;
extern char module_hidden_lib[64], module_hidden_nid[16];

#endif
