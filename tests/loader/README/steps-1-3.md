# Part III, steps 1 to 3: one address, the title's TLS, ariel-run loading

Part of [Part III](../README.md).

## Step 1: one address for the CPU and the GPU (2026-11-07)

A title writes its command buffers and descriptors with the addresses of its own memory, the
numbers its CPU code uses (the PS5's unified memory). Submitted as they are, the GPU must see that
memory at the same virtual addresses. `same_va` maps memory at one chosen address on both sides
and has the GPU use it by that address: the CPU writes a pattern through its pointer, one IB (every
address in it the pointer's value) CP-DMA-copies it and signals a fence there, the CPU reads both
back through its pointer. Three kinds: a VRAM BO, a GTT BO (both `VM_ALWAYS_VALID`, the CPU
mapping placed with `MAP_FIXED_NOREPLACE` at the BO's mmap offset), and userptr (anonymous memory
at the address, then `amdgpu_create_bo_from_user_mem`: the form for the title's own ELF segments).
The GPU VA is reserved in libdrm's VA manager at that address, so the SDK's heaps never land on it.

Kernel limits (linux `amdgpu_gem.c` `amdgpu_gem_va_ioctl()`, `amdgpu_vm.h`, master read
2026-11-07): the VA must be at least `AMDGPU_VA_RESERVED_BOTTOM` (64 KiB), outside the hole
[0x800000000000, 0xffff800000000000), and below the VM size less `AMDGPU_VA_RESERVED_TOP`. The
board reports the low range 0x10000..0x800000000000: the whole Linux user space.

**`20261107-131942-part3`, 12/12**: every kind at 1 TiB, GTT and userptr at 4 MiB, GTT at 2 GiB and
8 GiB, every kind at 0x7ff000000000 (the top of the 47-bit user space), a 64 MiB VRAM block; each
time the fence written by the GPU and every copied word right; the control (not submitted) seen.
All reserved through libdrm's general range, none needed the kernel-only fallback. No kernel
messages.

The first run (`20261107-131718-part3`) refused 4 MiB on the CPU side: the test program itself was
there (a non-PIE executable is linked at 0x400000). The loader must be position independent and
leave the title's ranges free: `part3` builds with `-fPIE -pie`, and the SDK library is compiled
with `-fPIE` so PIE programs can link it (the CPU code only changes to RIP-relative addressing;
`tests/plans/agc.tests` 18/18 after it, `20261107-132025-part2`).

Not judged yet: where the title's memory actually goes (the PS5's direct-memory calls and the
addresses they return, to be read from AnyPS5's and Kyty's libkernel), shader and descriptor
reads through these mappings (a CP DMA copy and a fence only), and a mapping larger than 64 MiB.

## Step 2: the title's TLS in the loader's own block (2026-11-07)

The claim of `sdk/PROPOSAL-title-loader.md` option 3A: in TLS variant II `%fs:0` holds the thread
pointer itself and the executable's TLS block ends at it, so if the loader's only TLS is one
aligned block, a title's main-module block (reached by its code at `tp - size`) is that block's top
bytes in every thread. `tls_layout` checks it in the main thread and in a new one: `%fs:0` = the
thread pointer, the block's end = the thread pointer, a byte written at `tp - 0xe8` (title A's TLS
size) read back at the block's top, separate blocks per thread.

**Holds on the PC (Docker, Fedora 44, glibc 2.43) and on the board (`20261107-134034-part3`).**
The control (`tls_layout_control`: the block followed by 4 KiB of other TLS in one object) is seen:
the block's end 4 KiB below the thread pointer, the byte different. Two earlier controls did not
work and were replaced: a separate TLS variable defined before or after the block did not move it,
because the toolchain does not keep definition order in the TLS segment. The consequence for the
loader: its executable must hold no other TLS (no `__thread` in the SDK or anything linked
statically into it), and it checks the layout at start, refusing to run a title otherwise.

## Step 3: ariel-run, loading only (2026-11-07)

`system/loader/` (`ariel-run`, `system/Makefile`; Ariel's library table in `system/libs/`):
reads the executable and every `sce_module/*.prx` of the title folder as they are (SELF, fake SELF
or ELF; plaintext entries only), maps each at a 16 KiB-aligned base the loader picks, copies the
segments (bss zero), relocates (`RELATIVE`, `64`, `GLOB_DAT`, `JUMP_SLOT`, `DTPMOD64`, `DTPOFF64`)
and binds every import by (library, NID): to a module of the title that exports it, else to
Ariel's libraries (empty for now), else to a trap (a stub per function that names it and exits 7;
a PROT_NONE guard address per data object, named by the SIGSEGV handler). Self-checks: every
`RELATIVE` slot holds base + addend inside the image, every `GLOB_DAT` / `JUMP_SLOT` slot points
into a module, Ariel or a trap, and the executable's process parameters carry size >= 0x40 and
the magic 0x4942524f (AnyPS5 `6c1efc7` `core/libs/prx/libc/src/ApplicationHeap.cpp:173`). Then the
final protections. Nothing of the title runs.

**`20261107-140524-system`, 4/4 on the board** (`tests/plans/system.tests`; the same on the PC in
Docker):

| | Title A | Title B |
|---|---|---|
| Files | SELF (PS5): the executable and 5 modules (`libc`, `libSceFontGsm`, `libSceJobManager`, `libSceNpCppWebApi`, `libScePfs`) | fake SELF (PS4 magic): the executable and `libc.prx` |
| Executable relocations | `RELATIVE` 56,200, `64` 1,229, `GLOB_DAT` 14, `JUMP_SLOT` 647; none unsupported | 259,852 / 9 / 5 / 304 |
| `RELATIVE` check | every slot, every module | every slot, every module |
| Process parameters | size 0x60, magic 0x4942524f | size 0x60, magic 0x4942524f |
| Executable import slots | 1,890: 1,414 bound to the title's own modules, 475 to function traps, 1 to a data trap | 318: 95 / 222 / 1 |
| Distinct trapped imports (all modules) | 734 functions + 5 data objects in 41 libraries; libkernel 176 + 2, libSceAgc 136, libScePosix 38, libSceLibcInternal 35 + 3 | 302 + 2 in 23 libraries; libkernel 113 + 2, libSceAgc 64, libScePosix 22 |

Control (`--control wrong-base`: the executable relocated one image span off): the `RELATIVE` check
sees 0 of 56,200 (A) and 0 of 259,852 (B) right.

Found: title A's executable imports 35 functions and 3 data objects from `libSceLibcInternal`,
which the bundled `libc.prx` does not export (it exports `libc` and `libc_setjmp` only): Ariel
supplies those too. libSceAgc's count above (136) is per module; title A's executable imports 68.
