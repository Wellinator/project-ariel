# Proposal: opening a PS5 title's executable on the board (2026-11-07)

Status: **approved 2026-11-07** ("prossiga": the recommended options 1A, 2A, 3A, 4A, 5A, the policy
table of option 6, and item 7: the code in `system/loader/` and `system/libs/`). The course behind it
was approved first (`docs/DECISIONS.md`, 2026-11-07: Ariel opens the executable itself).
Step 1 is already done (below), because it answers the riskiest question and depends on no option.
**Step 2 done 2026-11-07** (option 3A's claim; `tests/loader/README/steps-1-3.md`): it holds on the PC (glibc
2.43) and on the board (`20261107-134034-part3`), the control seen. Added to option 3A: the loader
holds no other TLS and checks the layout at start.
**Step 3 done 2026-11-07** (`tests/loader/README/steps-1-3.md`, `system/loader/`): both titles load, relocate and
bind on the board (`20261107-140524-system`, 4/4, the wrong-base control seen).
**Steps 4 and 5 done** (2026-11-07 to 2026-11-08; step 5 is `sdk/PROPOSAL-agc-runtime.md`:
title A's first frame on the real display, `20261108-115726-system-kms`). Since 2026-11-09 the
work goes by library across all titles (`research/import-coverage.md`). Step 4's start
(`tests/loader/README/step-4.md`): both titles' `libc.prx` runs its init on the board and
stops at the first function Ariel does not provide yet (`20261107-141340-system`, 8/8). Since then
(`20261107-144409-system`, 8/8): the libc start-up hooks, direct and flexible memory, the pthread
sync objects, errno and clocks are Ariel's; both titles' `libc.prx` init runs to its first thread
call, `scePthreadAttrInit` (the threads group next).

## What is needed

The author's titles run on the board from their dumps as they are: no relinking, no file written
next to the dump. The PS5 layers the board does not have are supplied by Ariel; the ones it does
have (the CPU's ISA, the GPU's ISA and PM4) are used as they are. Concretely:

1. A loader that maps the title's executable and the modules it ships, relocates them, binds every
   import by NID and jumps to the entry point, in one Linux process, natively.
2. The memory model of the PS5: one address for the CPU and the GPU.
3. The title's thread-local storage, where its code expects it.
4. Ariel's libraries under the title, with a clear policy for what does not exist on the board.

## Facts from the sources and the two titles

Counts only (`research/A-report.md`; titles A and B in `private/`):

- **Containers**: title A's `eboot.bin` is a PS5 SELF (magic `54 14 f5 ee`); title B's is a fake
  SELF with the PS4 magic `4f 15 3d 1d`, beside the plain ELF. `tools/ps5scan/ps5scan.py` reads
  all three forms (Kyty `4733b7e` `Elf.cpp`, level 3; observed).
- **Type and layout** (Kyty `Elf.h`: `ET_DYNEXEC` 0xfe10, `ET_DYNAMIC` 0xfe18): both executables
  are `ET_DYNEXEC` with their first segment at vaddr 0 and the entry at 0x70: position
  independent, the loader picks the base. Program headers: `PT_LOAD` (R-X, R, RW), `PT_TLS`,
  `PT_DYNAMIC`, `PT_GNU_RELRO`, `PT_GNU_EH_FRAME`, `PT_SCE_PROCPARAM` 0x61000001 (Kyty
  `PT_OS_PROCPARAM`), notes. The bundled `libc.prx` is `ET_DYNAMIC` with `PT_SCE_MODULE_PARAM`.
- **Relocations** (scratch survey, standard `DT_RELA` / `DT_JMPREL` tags): title A
  `R_X86_64_RELATIVE` 56,200, `R_X86_64_64` 1,229, `GLOB_DAT` 14, `JUMP_SLOT` 647; title B 259,852 /
  9 / 5 / 304; `libc.prx` adds `DTPMOD64` 3. Standard x86-64 types (System V psABI): an ordinary
  dynamic loader handles them. Symbols are named `<NID>#<library id>#<module id>`; the NID is
  checked by hash (`ps5scan.py names`, AnyPS5 `6c1efc7` `NidCompute.cpp`; 595 / 294 resolved).
- **Entry** (Kyty `RuntimeLinker.cpp`, level 3): the entry is called SysV-style with a pointer to
  `{int argc; u32 pad; const char *argv[3]}` and an exit handler; module init / fini as
  `int f(size_t args, const void *argp, func)`.
- **Direct system calls**: none of the FreeBSD stub form (`mov eax, imm32; mov r10, rcx; syscall`)
  in either executable or `libc.prx` (byte search over the executable segments). Not a proof; the
  loader traps a stray `syscall` (SIGSYS, `PR_SET_SYSCALL_USER_DISPATCH`) rather than patching.
- **libc is the title's own**: the `libc.prx` each title ships exports **every** libc NID its
  executable imports (A 186 of 186, B 86 of 86). What `libc.prx` itself imports: libkernel (A 109,
  B 100), `libSceLibcInternalExt` (6 / 3), `libSceSysmodule` (1). So the libkernel surface per
  title, executable and libc together: **A 170 functions, B 115**; plus libScePosix (38 / 22).
- **Unified memory on the board**: `20261107-131942-part3`, 12/12 (`tests/loader/README/steps-1-3.md`): VRAM, GTT
  and userptr memory mapped at the same number for the CPU and the GPU anywhere from 4 MiB to the
  top of the 47-bit user space; the GPU copies and signals through the CPU's pointer values. A
  non-PIE program occupies 0x400000, so the loader is PIE (the SDK compiles `-fPIE`).
- **TLS**: title A's `PT_TLS` 0xe8 bytes, `libc.prx`'s 0x468. FreeBSD amd64 and glibc both use TLS
  variant II with `%fs:0` holding the thread pointer itself (Drepper, "ELF Handling For
  Thread-Local Storage", the x86-64 ABI part; *inference* for the PS5 until a run shows it). Kyty patches `mov rax, fs:[0]` because it runs on Windows (`RuntimeLinker.cpp`
  `PatchProgram`).
- **AnyPS5 is GPL-2.0-only**; the SDK is MIT. Reading it as a reference is fine; copying code is
  not, without changing the project's license.

## Options

### 1. How the executable runs

- **A. Ariel's own loader, in memory (recommended).** `ariel-run <dump>/eboot.bin` does at every
  launch what the PS5's kernel and dynamic linker do. Closest to the PS5: the title is the dump's
  file, the system binds it.
- B. AnyPS5's relinker, a converted file per title. A conversion step and a GPL dependency.
- C. AnyPS5 unmodified, only as a comparison of how far a title gets (optional, any time).

### 2. libc

- **A. Load the title's own `libc.prx` like the executable (recommended).** Sony's code, built for
  this title, 100 % of the libc imports; Ariel supplies the libkernel under it.
- B. Implement libc on glibc: thousands of functions with FreeBSD's ABI (errno, `FILE`, locale).

### 3. The title's TLS

- **A. The loader's static TLS block (recommended, to verify first).** In variant II the
  executable's TLS block ends at the thread pointer (`tp - round(size, align)`). If `ariel-run`'s
  own TLS is one aligned block of B bytes, glibc places it there, and the title's main-module
  block (S <= B) is its top S bytes: the title's `fs`-relative offsets land in memory glibc keeps
  per thread. The loader copies the title's `.tdata` there in every thread it starts; modules
  loaded later (`libc.prx`) get dynamic TLS through a `__tls_get_addr` Ariel provides. No code
  patch, no `fs` switching.
- B. Swap `fs` between the title's and glibc's thread blocks at every call into Ariel
  (`wrfsbase`): a thunk per import, cost per call.
- C. Patch the title's `mov rax, fs:[0]` in memory as Kyty does: patching code is what this course
  avoids.

### 4. Memory

- **A. The title's memory is GPU-visible at its own addresses (recommended; step 1 shows it
  works).** Amended 2026-11-07 (`docs/DECISIONS.md`): a flexible mapping with GPU bits is
  GPU-visible too (a userptr BO), as both references make it; the direct-memory size is what the
  board can back. libkernel's direct-memory calls allocate BOs and map them at the address returned to
  the title, the same number on both sides; the executable's and modules' segments are mapped as
  userptr BOs at their load addresses (their data includes the shader code). Every BO the title can
  reach is in the VM, so its PM4 is submitted as it is.
- B. Translate the addresses in the title's packets: a layer that the PS5 does not have.

### 5. Ariel's libraries

- **A. Linked into `ariel-run`, each function registered in a NID table (recommended).** One
  process, no extra loader rules; the table is `nid -> (library, name, function)`. Every import
  that has no entry binds to a trap that prints the function's name (resolved by
  `ps5scan.py names`) and stops the title: the first missing function is the next task.
- B. One shared library per PS5 library, exports renamed to NIDs (AnyPS5's way): needs the OS
  loader's rules and a build step.

### 6. Layers the board does not have

| Layer | What Ariel does |
|---|---|
| CPU (Zen 2, the PS5's family) | Nothing: native. A stray `syscall` is trapped and reported |
| libkernel (memory, threads, files, time, events) | Implemented on Linux: direct memory as in option 4A, pthreads, `/app0` = the dump's folder |
| libSceAgc / libSceAgcDriver | The title's command buffers submitted through the SDK; shaders as they are (Part II) |
| VideoOut, Pad, AudioOut | Ariel's display (KMS flip), input (evdev), audio (ALSA) |
| Network services (NP, trophies, commerce, web, remote play) | Stubs that answer "offline / not signed in", the state a PS5 title must already handle |
| Save data | Files in a per-title folder |
| Media (AvPlayer, Ajm, Ngs2, JpegDec) | First "no video / silence"; decoders later |

## Steps and checks

1. **Done:** one address for the CPU and the GPU (`20261107-131942-part3`).
2. The TLS claim (option 3A), on the PC (Docker, no board): a test program with one aligned TLS
   block checks that `%fs:0` is the thread pointer and its block ends there, in the main thread and
   in a new one. Control: a second TLS variable in the program moves the block, and the check
   must see it.
3. `ariel-run`, loading only: maps the executable and `libc.prx`, relocates, binds, prints counts
   (relocations applied, imports bound, imports trapped by library) and the result of a relocation
   self-check (every `RELATIVE` slot = base + addend, read back). gfx-ok on the board. Control:
   a deliberately wrong base must fail the self-check.
4. `ariel-run` running: `libc.prx`'s init, then the entry, every call into Ariel logged; the
   first trapped function stops it with its name. From here each missing libkernel function is
   implemented in the order the title asks for it.
5. The GPU path: `sceAgcDriverSubmitDcb` -> the SDK's submit; `sceAgcDcbSetFlip` / VideoOut ->
   the display. The title's first frame on screen (the author's window).

## To decide

1. Option 1A (own loader, in memory)?
2. Option 2A (load the title's `libc.prx`)?
3. Option 3A for TLS, after step 2's check (3B as the fallback)?
4. Option 4A (the title's memory at its own addresses on both sides)?
5. Option 5A (Ariel's libraries linked into `ariel-run`, NID table, traps for the missing)?
6. The table in option 6 as the policy for missing layers?
7. Where the code lives: a new `system/loader/` (the loader) and `system/libs/` (the PS5 libraries
   Ariel supplies), apart from `sdk/`, since these are the console's system software, not the
   game SDK.
