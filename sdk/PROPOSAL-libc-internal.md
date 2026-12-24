# Proposal: libSceLibcInternal for a title whose libc.prx is a stub (2026-11-09)

Status: **approved 2026-11-09** (the author: "siga com a recomendação mais próxima ao PS5", read
as the recommended options: 1 **A**, 2 the heap on the title's flexible memory, 3 the mspaces by
Ariel's own small allocator). Steps 1 to 3 done the same day (below, "Steps and checks"). Found by import-coverage batch 3b
(`research/libkernel-spec/batch3.md`, "Batch 3b"): title H (the homebrew store) stops at its first
allocation because the `libc.prx` it ships is a stub library. It blocks title H, and very likely
every community homebrew package built the same way (not checked: H is the only one at hand).

## What is needed

On the PS5, `libSceLibcInternal` is a system module (`/system/common/lib/`), not part of the
title. Ariel has none of the system's modules; since 2026-11-07 a second instance of the title's
own `libc.prx` stands in for it (`docs/DECISIONS.md`, the author's choice over a single
instance). For titles A, B and C that is a real libc. For H it is not: something else must answer
H's libSceLibcInternal imports.

## Facts from the sources

| Fact | Level, source |
|---|---|
| H's `sce_module/libc.prx`: 1,874 function exports, **1,872 of them at one address, `0x50`**, whose code is `66 0f ef c0 31 c0 c3` (`pxor xmm0, xmm0; xor eax, eax; ret`: every call returns 0 or NULL); the other two at `0x30` and `0x40` are `xor eax, eax; ret`. Its 688 data exports are real objects (`_Stdout` at `0x110e90`, 0x1c8 bytes). A retail game's `libc.prx` (one of titles A to C) has 1,806 distinct addresses for 1,881 functions | 1, the export tables (`ps5scan`), `objdump` of the bytes |
| H's process parameters (`eboot.bin`, vaddr `0x1ddb3d8`, 0x60 bytes): size, magic `ORBI`, the SDK version, and **every pointer null** (no `sceLibcParam`, no memory or file-system parameters) | 1, the bytes |
| H's executable imports 177 functions from libSceLibcInternal and none from `libc`. Ariel supplies 19 (batch 3b and before); the other 158 bind to the stub: the allocator (`malloc`, `calloc`, `realloc`, `free`, `posix_memalign`, `aligned_alloc`, `malloc_usable_size`) and seven `sceLibcMspace*`; stdio on FILE (`fopen`, `fread`, `fwrite`, `fprintf`, `fflush`, `setvbuf`, ..., about 30); strings and conversions (`strlen` ... `strtold`, `wcs*`, about 50); math (`sin` ... `powf`, about 40); `time`, `localtime`, `gmtime`, `mktime`, `strftime`; `setjmp` / `longjmp`; `exit`, `_Exit`, `atexit`, `__cxa_atexit`, `abort`, `_init_env`, `getprogname`, `__isthreaded` | 1, `ps5scan imports`, names hashed against `nid_names.tsv` and AnyPS5's `*_nid_postfix` names |
| Run-h on the board (`20261109-181256-system`): H's allocator maps 128 MiB (`mmap`), calls `sceLibcMspaceCreate` (the stub: NULL), unmaps, calls `malloc` (the stub: NULL) and executes `ud2` (`eboot.bin+0x1a9`) | 1, the run's log and `objdump` of `0x190` and `0xbc560` |
| H's payload ELFs (`lapy.elf`, `store-worker.elf`, `self-updater.elf`) name `libSceLibcInternal.sprx` in `DT_NEEDED` and import by plain names (`memcpy`, `opendir`, `__stdoutp`, ...); H sends them to "the loader on port 9021" (a string in `eboot.bin`): the jailbreak's ELF loader, not the PS5's own loader | 1, `readelf -d`, `strings` |
| AnyPS5 and Kyty answer every libc function with their own code (no `libc.prx` runs), so neither shows what the system module does without `sceLibcParam` | 3, `core/libs/prx/libc/`, `libSceLibcInternal/` |
| The system's `libSceLibcInternal.sprx` is Sony's file; the project has none and cannot ship one (`README.md`, "What Ariel is not") | 1 |

## Options

**A. Ariel supplies libSceLibcInternal when the title's `libc.prx` is a stub (recommended).**
The loader checks the `libc.prx` it loads: when almost all its function exports share one address
it is a stub, and Ariel's own library answers libSceLibcInternal (and `libc`, if a stub title
imports it) instead of a second instance. This is the PS5's division of work: the system supplies
the library, the title supplies nothing; libkernel is already Ariel's the same way. The author's
2026-11-07 objection to writing libc on glibc was two different libcs in one title; with a stub
there is one libc, Ariel's. The 158 functions, by how much each needs:
- **thin** (strings, ctype, conversions, math, `qsort`, `bsearch`, `rand`): the same ABI and
  types on FreeBSD and Linux x86-64 (`long double` x87 80-bit on both, `wchar_t` 4 bytes on
  both), so glibc's functions, with errno copied to the title's FreeBSD errno where they set it;
- **the heap**: `malloc` and the rest on the title's flexible memory (`kernel_direct.c`, the
  PS5's model: libc's heap is flexible memory), and `sceLibcMspace*` as an allocator over the
  region the title gives (a small first-fit allocator of Ariel's, or dlmalloc's mspaces, public
  domain);
- **stdio**: Ariel's FILE objects, the PS5's 0x1c8-byte size, over Ariel's descriptors
  (`kernel_file.c`, so the title sees its mounts); `__stdinp`, `__stdoutp`, `__stderrp` aimed at
  them; `printf` formats by glibc's `vsnprintf` (the same conversions);
- **the rest**: `setjmp` / `longjmp` on FreeBSD's amd64 `jmp_buf` (`_JBLEN` 12 words; the layout
  to be read from FreeBSD's `lib/libc/amd64/gen/setjmp.S` before the batch), `exit` / `atexit` / `__cxa_atexit`
  as a C library's, `time` and `struct tm` (the same member order on both, with `tm_gmtoff` and
  `tm_zone`), `_init_env` / `__isthreaded` / `getprogname`.
Cost: about 160 functions, most one line; stdio and the heap are the real work (two batches).
Each batch with its spec, a test with a control, the headless runs, a commit.

**B. A real `libc.prx` from another title of the library stands in.** Sony's own code, every
function, little work in Ariel (choose a donor, load it as libSceLibcInternal). But it is not
the PS5's model (one title's private libc serving another), H would run only on a board that also
holds a retail title, and whether that libc sets up its heap without `sceLibcParam` is unknown
(H's parameters are null; a board test would show it).

**C. Leave H for later** and keep it out of the runs until the network batches; the homebrew line
of `docs/ROADMAP.md` waits.

## Steps and checks (option A)

1. The loader recognises a stub `libc.prx` (a `[check]` line with the count of shared addresses),
   and Ariel's library answers libSceLibcInternal for it; a control: title A's real `libc.prx`
   must not be taken for a stub.
   **Done 2026-11-09** (`system/loader/module.c` `module_shared_funcs()` / `module_is_stub()`,
   `ariel_run.c` `stub_libc()`): a stub = more than half of at least 64 function exports at one
   address. `--coverage` of the four titles: H `1872 of 1874 ... a stub library`, the two retail
   `libc.prx` files `20 of 1881` and `20 of 2228` (`a real libc`; their unbound lists unchanged).
   A stub's function exports are offered to no import and no second instance is loaded; its data
   exports still are. H's unbound libSceLibcInternal functions are now listed: exactly the 158
   above. Until batch "libc 2", a stub title's `__stdinp` / `__stdoutp` / `__stderrp` stay null.
2. Batch "libc 1": the thin functions and the heap (with the mspaces), `test_libc_core` against
   glibc's answers, control included; run-h to its next stop.
   **Done 2026-11-09** (`research/libkernel-spec/libc1.md`): 106 functions, `test_libc_core` 96
   checks + 2 controls; board `20261109-190737-system`: run-h stops at `_init_env` (batch 2).
3. Batch "libc 2": stdio and the rest, `test_stdio`; run-h headless.
   **Done 2026-11-09** (`research/libkernel-spec/libc2.md`): 51 functions + `__isthreaded`,
   Ariel's FILE (the PS5's size, FreeBSD's `__sFILE` members at their offsets, a glibc cookie
   stream over Ariel's descriptors behind them); `test_stdio` 106 checks + 2 controls; board
   `20261109-192952-system`: no libSceLibcInternal import of H left to a trap; run-h runs its
   start-up and its own GL on AGC and stops at libSceAgc `kW3GLb7QfPg`.
4. The payloads' own imports are counted later, with the ELF loader on port 9021 (after the
   sockets, batch 2c): a separate proposal.

## To decide

1. A, B or C (recommended: **A**).
2. With A: the heap on the title's flexible memory (recommended) or on Ariel's own `malloc`
   (simpler, but the title's memory budget no longer sees it).
3. With A: the mspaces by Ariel's own small allocator (recommended: no external code) or by
   dlmalloc's mspaces (public domain, a vendored file).
