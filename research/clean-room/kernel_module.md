# kernel_module.c (libkernel: __elf_phdr_match_addr and the dl* names): clean-room specification

Status: written 2026-12-20, step 1 of the clean-room rewrite (`research/clean-room/README.md`).
Scope: `__elf_phdr_match_addr` and `dlopen` / `dlsym` / `dlclose` in `system/libs/kernel_module.c`,
with the two helpers only they use. The audit of 2026-12-08 found the first copied from AnyPS5 and
the dl* calls closely paraphrased (a flags expression and six error strings word for word). The
rest of the file (`sceKernelLoadStartModule`, `sceKernelDlsym`, `sceKernelGetModuleInfoFromAddr`,
`sceKernelStopUnloadModule`, `dlerror`) is Ariel's own and stays. This file is the whole input of
the implementer of step 2 for the cut part.

## 0. Rules for the implementer

- Read this file, the rest of `system/libs/kernel_module.c`, `system/libs/process.h`,
  `system/test_kbatch2.c`, `system/test_kbatch3.c`, `system/Makefile`, `system/libs/nid_table.c`,
  FreeBSD 11's `lib/libc/gen/elf_utils.c`, `include/dlfcn.h`, `include/link.h` (`struct
  dl_phdr_info`), `libexec/rtld-elf/rtld.c` (its error texts and `dlerror`), the FreeBSD
  `dlopen(3)` manual page, and POSIX `dlopen` / `dlsym` / `dlclose` / `dlerror`.
- Do **not** read `private/references/` (AnyPS5, Kyty, shadPS4, prosper), the removed
  definitions, their git history (`git log -p`, `git show`, `git blame` of those lines), or
  `private/license-audit-20261208/`. Do not read `research/libkernel-spec/batch2.md`
  "`__elf_phdr_match_addr`" or `batch3.md` "Modules": they restate the old code.
- Run the cut (section 1) without opening the old bodies, then write from this file. Facts cited
  to AnyPS5 are restated as facts about the console's interface (rank 6, `docs/PS5-ALIGNMENT.md`);
  where this file says **implementer's choice**, choose your own way.
- **No hand deletion.** The command below is the whole cut; do not delete or open anything else
  of the old code by hand.

## 1. The cut list

```
python -I tools/clean_room_cut.py system/libs/kernel_module.c ariel_elf_phdr_match_addr ariel_dlopen ariel_dlsym ariel_dlclose dl_error dl_handle define:DL_TAG --spec research/clean-room/kernel_module.md
```

Run on a copy of `main` at the 2026-12-20 commit: exit 0, 7 cuts, 99 lines. `dl_error` and `dl_handle` are used
only by the three dl* functions; `define:DL_TAG` takes the handle tag with the comment block above
it, which describes the old dl* functions (used nowhere else). Kept on purpose:
`struct ps5_dl_phdr_info` (FreeBSD's layout) and `ariel_dlerror`. Looked at around each cut: the
neighbours are the kept `struct ps5_dl_phdr_info`, `sceKernelInternalMemoryGetModuleSegmentInfo`
and `ariel_dlerror`.

## 2. The functions

### 2.1 `__elf_phdr_match_addr` (`ariel_elf_phdr_match_addr`)

- **Role.** libkernel `__elf_phdr_match_addr`, NID `Fjc4-n1+y2g` (`nid_table.c`). Imported by
  the titles' `libc.prx` (all three titles of batch 2), not yet called on the board
  (`research/libkernel-spec/batch2.md` scope note). FreeBSD's libc uses this function to tell
  whether a function address (an `atexit` / `__cxa_atexit` handler) belongs to an object being
  unloaded (`lib/libc/gen/elf_utils.c`, `research/libkernel-spec/modules.md`
  "__elf_phdr_match_addr").
- **Signature.** `int ariel_elf_phdr_match_addr(void *info, void *addr)`; answers 1 or 0.
- **What the caller observes.** Two forms of `info`:
  1. **A `dl_phdr_info`** (FreeBSD `link.h`: `dlpi_addr` u64 @0, `dlpi_name` @8, `dlpi_phdr` @16,
     `dlpi_phnum` u16 @24; the same as glibc's on x86-64): 1 when some program header of type
     `PT_LOAD` with `PF_X` set has `dlpi_addr + p_vaddr <= addr` and
     `addr + 8 < dlpi_addr + p_vaddr + p_memsz` (8 = the size of a pointer), else 0.
     Source: FreeBSD 11.4 `lib/libc/gen/elf_utils.c` `__elf_phdr_match_addr`, BSD-2-Clause
     (rank 3, read 2026-12-20). Note the end is strict: an address whose 8 bytes end exactly at
     the segment's end does not match.
  2. **A `ModuleInfoEx`** (the 0x1A8-byte structure `sceKernelGetModuleInfoFromAddr` fills, kept in
     the file: `st_size` u64 @0, four segments of {u64 address, u32 size, i32 prot with R 1, W 2,
     X 4} @0x160, `segment_count` u32 @0x1A0; `batch2.md` "Modules" layout, rank 6): recognised by
     `st_size` equal to 0x1A8, which Ariel's `sceKernelGetModuleInfoFromAddr` writes (Ariel's
     choice, `batch2.md`). 1 when one of the first `segment_count` segments (at most 4) has
     execute in its prot and holds `addr` by the same rule as form 1: segment start <= `addr` and
     `addr + 8` < segment end (decided 2026-12-20: FreeBSD's strict end check for both forms;
     rank 6 for this form's layout).
  - A null `info`: 0 (Ariel's choice; both emulators stop there, so no console answer is known).
- Which of the two forms the console's `libc.prx` passes is **open** (`modules.md` "Open"); the
  settling source is that module read in disassembly (rank 2).

### 2.2 `dlopen` (`ariel_dlopen`)

- **Role.** libkernel `dlopen`, NID `UteVS6B1ZrU`. Title H calls it on
  `/system/common/lib/libSceAppInstUtil.sprx` and went on after a NULL (board run
  `20261109-181256-system`, `research/libkernel-spec/batch3.md` "Test"); since Ariel has its own
  libSceAppInstUtil (`app_inst_util.c`, commit of 2026-11-17) that `dlopen` gets a handle (noted by
  the review of 2026-12-21).
- **Signature.** `void *ariel_dlopen(const char *path, int mode)`.
- **Mode values** (FreeBSD release/11.0.0 `include/dlfcn.h`, rank 3, read verbatim 2026-12-20):
  `RTLD_LAZY` 1, `RTLD_NOW` 2, `RTLD_MODEMASK` 0x3, `RTLD_GLOBAL` 0x100, `RTLD_LOCAL` 0,
  `RTLD_TRACE` 0x200, `RTLD_NODELETE` 0x1000, `RTLD_NOLOAD` 0x2000.
- **No mode is refused** (decided 2026-12-20, per FreeBSD release/11.0.0
  `libexec/rtld-elf/rtld.c`, rank 3, read verbatim 2026-12-20). `dlopen` is
  `return (rtld_dlopen(name, -1, mode));`; `rtld_dlopen` only turns `RTLD_TRACE`
  (`ld_tracing = (mode & RTLD_TRACE) == 0 ? NULL : "1";`), `RTLD_NODELETE`
  (`if (mode & RTLD_NODELETE) lo_flags |= RTLD_LO_NODELETE;`) and `RTLD_NOLOAD`
  (`if (mode & RTLD_NOLOAD) lo_flags |= RTLD_LO_NOLOAD;`) into flags and passes
  `mode & (RTLD_MODEMASK | RTLD_GLOBAL)` to `dlopen_object`, which reads it only as
  `(mode & RTLD_MODEMASK) == RTLD_NOW` (bind now, else lazily: 0 and 3 are lazy) and
  `mode & RTLD_GLOBAL`. No `_rtld_error` mentions the mode; other bits are ignored. So in Ariel:
  - mode 0, 1, 2, 3, with or without `RTLD_GLOBAL`, and any bit FreeBSD does not define: accepted,
    the bits not defined ignored. Lazy or immediate binding makes no observable difference here
    (Ariel binds a module's imports when `sceKernelLoadStartModule` loads it);
  - `RTLD_NODELETE`: accepted (Ariel never unmaps a loaded module, so it already holds);
  - `RTLD_TRACE` (FreeBSD lists the loaded objects and exits) and `RTLD_NOLOAD` (FreeBSD loads
    nothing, answering a handle only for an object already loaded): their effect is not modelled,
    so the run **stops by name** (Ariel's rule against invented answers).
- **What the title observes.**
  - `path` NULL: a handle for the default scope (what `sceKernelDlsym` searches with handle 0);
    never fails (POSIX: a null file gives a handle to the global symbol scope).
  - `path` "": NULL and a dlerror message.
  - Otherwise the module is loaded as `sceKernelLoadStartModule(path, 0, NULL, 0, NULL, NULL)`
    loads it (its initialiser runs there): a negative answer gives NULL and a message; a handle
    gives the dl handle for it. The PS5's modules are what its loader opens, so Ariel goes
    through that call (`batch3.md`, Ariel's design; AnyPS5 opens host libraries instead).
  - The handle is opaque to the title. It must let `dlsym` and `dlclose` recognise a handle
    `dlopen` gave and recover the sce handle (0 for the default scope); it never equals NULL, -1,
    -2 or -3. Its form is the **implementer's choice** (the old tag is cut).

### 2.3 `dlsym` (`ariel_dlsym`)

- **Role.** libkernel `dlsym`, NID `biY+kcVB5D4`.
- **Signature.** `void *ariel_dlsym(void *handle, const char *name)`.
- **What the title observes.**
  - `name` NULL or "": NULL and a message.
  - `handle` NULL or `RTLD_DEFAULT` (`(void *)-2`, FreeBSD `dlfcn.h`): the default scope.
  - A handle `dlopen` gave: that handle's scope (the default scope for `dlopen(NULL)`'s).
  - `RTLD_NEXT` (-1) and `RTLD_SELF` (-3): the run **stops by name** (decided 2026-12-20: FreeBSD
    supports both, so a refusal would be an answer no console gives; Ariel does not model the
    caller-relative search).
  - Any other handle: NULL and a message.
  - The lookup is `sceKernelDlsym(<sce handle>, name, &address)`: success gives the address, a
    failure NULL and a message. `sceKernelDlsym` hashes the name to a NID and searches (kept).

### 2.4 `dlclose` (`ariel_dlclose`)

- **Role.** libkernel `dlclose`, NID `oiT0vgzmW0M`.
- **Signature.** `int ariel_dlclose(void *handle)`.
- **What the title observes.** 0 for a handle `dlopen` gave: the default scope's at once; any other
  when `sceKernelStopUnloadModule(<sce handle>, 0, NULL, 0, NULL, NULL)` answers 0 (the module
  stays mapped: that call's rule, kept). Anything else: -1 and a message.

### 2.5 The messages (`dlerror`, kept)

- Every failure above stores a message for `dlerror` in the calling thread's
  `ariel_thread()->dlerror` (a pointer to a constant string, `process.h`); success leaves it as
  it was. `dlerror` (kept) returns it once and then NULL until the next failure (POSIX `dlerror`:
  NULL when no error occurred since the last call).
- The six texts today are AnyPS5's word for word and must go. The console's texts are known from
  no source. A title can see the text (it may print it or compare it), so the new texts follow
  FreeBSD's rtld where its words are known (rank 3) and are Ariel's own otherwise. Decided
  2026-12-20 (constant strings, as `process.h` requires; with no mode refused, the first version's
  fourth Ariel text, for a refused mode, has no failure left to name, so three Ariel texts remain):

  | Failure | Text | Basis |
  |---|---|---|
  | `dlopen` of "" | `dlopen: empty path` | Ariel's |
  | `dlopen` load failed | `dlopen: cannot load the module` | Ariel's |
  | `dlsym` NULL or "" name | `dlsym: no symbol name` | Ariel's |
  | `dlsym` / `dlclose` handle not known | `Invalid shared object handle` | FreeBSD rtld `dlcheck` ("Invalid shared object handle %p"), without the pointer |
  | `dlsym` symbol not found | `Undefined symbol` | FreeBSD rtld `find_symdef` (`"%s: Undefined symbol \"%s...\""`), without the path and name |

  Adding the variable parts (path, name, pointer) would need a per-thread buffer instead of a
  constant string: a change of `process.h`'s contract, not proposed here.

## 3. Internal contract

- Exported: the four symbols above (NID table; `test_kbatch2.c` declares
  `ariel_elf_phdr_match_addr`, `test_kbatch3.c` the dl* names). Signatures as above.
- Used from the kept file: `sceKernelLoadStartModule`, `sceKernelDlsym`,
  `sceKernelStopUnloadModule`, `struct module_info_ex`, `struct ps5_dl_phdr_info`,
  `ariel_thread()->dlerror`, `ariel_stop`, `ARIEL_CALL` (first statement of each export, as in the file).
- `ariel_dlerror` reads and clears `ariel_thread()->dlerror`; the new code only sets it.
- No lock: the state is per thread; the sce calls take their own.
- Only `ariel-run` links this file (header comment); the tests link it with stubs
  (`ariel_module_dlsym` etc. in `test_kbatch2.c` / `test_kbatch3.c`).

## 4. Constants and choices

| Constant | Source |
|---|---|
| `RTLD_*` values, `RTLD_DEFAULT` -2, `RTLD_NEXT` -1, `RTLD_SELF` -3 | FreeBSD `dlfcn.h` (rank 3) |
| `PT_LOAD`, `PF_X`, `dl_phdr_info` layout | ELF and FreeBSD `link.h` (rank 3) |
| `ModuleInfoEx` 0x1A8 layout, prot X = 4 | `batch2.md` (rank 6, a layout) |
| `st_size` 0x1A8 written by Ariel | Ariel's choice (`batch2.md`) |

**Decided by the main session, 2026-12-20** (record each in `docs/DECISIONS.md` with the step's
commit):

1. **`dlopen` modes: per FreeBSD release/11.0.0 `rtld.c`** (section 2.2): no mode is refused;
   `RTLD_TRACE` and `RTLD_NOLOAD` stop by name. This changes `test_kbatch3`'s "dlopen bad flags
   NULL" (mode 0 is accepted now).
2. **`RTLD_NEXT` and `RTLD_SELF`: a named stop** (section 2.3).
3. **`__elf_phdr_match_addr`: FreeBSD's strict end check for both forms** (2.1): 1 only when
   `start <= addr` and `addr + 8 < end` of an executable segment. `test_kbatch2` "match: the text's
   last 8 bytes" changes from 1 to 0.
4. **dlerror texts:** FreeBSD's two, Ariel's own for the rest (2.5). **The per-thread message
   stays Ariel's choice** (FreeBSD 11.4's rtld keeps one for the process: `_rtld_error` writes a
   static buffer); the implementer corrects the comment of `ariel_dlerror` / `process.h` that
   calls per thread "FreeBSD's".
5. **`ModuleInfoEx` told by `st_size` 0x1A8:** kept as Ariel's choice (Ariel's
   `sceKernelGetModuleInfoFromAddr` writes it).

**Recorded as open:** which form the console's `libc.prx` passes to `__elf_phdr_match_addr`
(`ModuleInfoEx` or `dl_phdr_info`; `modules.md` "Open"); the settling source is that module read
in disassembly (rank 2).

## 5. Tests

- **Requirements (stand):** `test_kbatch2` "match: inside the text", "match: crossing the text's
  end" (0), "match: in the data (not executable)" (0), "match (dl_phdr_info): a function of this
  program" (1), "a stack address" (0); `test_kbatch3` "dlerror message" / "dlerror cleared",
  "dlopen(NULL) a handle", "dlsym default scope", "dlsym RTLD_DEFAULT", "dlsym unknown NULL" with a
  message, "dlsym bad handle NULL" with a message, "dlopen a system library" (mode
  `RTLD_LAZY | RTLD_GLOBAL`), "dlclose it", "dlopen a missing system library NULL", "dlclose bad
  handle -1", "dlclose(dlopen(NULL))".
- **Pinning AnyPS5-only behaviour (rewrite with the decision):** `test_kbatch2` "match: the text's
  last 8 bytes" (now 0, decision 3); `test_kbatch3` "dlopen bad flags NULL" (mode 0 is accepted
  now, decision 1; "dlerror message" / "dlerror cleared" right after it need another failure to
  produce a message, e.g. `dlopen("")`). No test checks the message texts.
- **New checks the implementer adds** (each with a control): the dl_phdr_info form with `addr`
  8 bytes before an executable segment's end (0) and 9 bytes before it (1), and the same for the
  `ModuleInfoEx` form; `dlerror`'s text for an unknown handle and an unknown symbol;
  `dlsym(NULL, ...)` equal to the default scope; `dlopen` with mode 0, 3 and an undefined bit
  accepted; `RTLD_TRACE`, `RTLD_NOLOAD`, `RTLD_NEXT` and `RTLD_SELF` stopping by name (each in a
  child process, as the other stop tests do).

**Confirmed 2026-12-20 (main session):** the points above as written, including the named stops for `RTLD_TRACE` and `RTLD_NOLOAD` (no source for their answer here) where they apply.
