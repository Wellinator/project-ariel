# Part III.2: how AnyPS5 runs a PS5 executable (first pass, 2026-11-07)

Source: AnyPS5 `6c1efc7` (https://github.com/boykopovar/AnyPS5, GPL-2.0-only), read from its tree;
evidence level 3 (`docs/PS5-ALIGNMENT.md`). Paths below are in that tree. What is marked
*inference* is not read in the code yet.

## What it is

Not an emulator (`docs/dev/ARCHITECTURE.md`). A title is converted into a program of the host's
own format, and the host runs that program directly, with system libraries built for the host.

1. **The relinker** (`core/relinker`, `Conversion::Convert` in
   `core/relinker/relinker/src/pipeline/Conversion.cpp`) turns the title's ELF (unwrapped from its
   SELF by `tools/unwrap_self.py`) into a native Linux ELF (or PE / Mach-O): it reads the imports by
   NID, checks syscalls, drops unused NIDs and builds a SysV dynamic section; the bundled modules
   (`sce_module/`) are converted the same way (`GuestModuleBuilder`). `--to-intel` lowers AMD-only
   CPU instructions; optional (`docs/user/USAGE.md`). *Inference:* the BC-250's CPU is Zen 2, the
   PS5's family, so it should not be needed there.
2. **The system libraries** (`core/libs/prx/*`) are shared libraries of the host whose exports carry
   NIDs for names (`core/libs/nid`). The host's own loader can therefore bind a title's imports;
   there is no AnyPS5 loader at run time. 595 of title A's 663 imports are names found in AnyPS5's
   source (`research/A-report.md`); whether each is implemented or a stub is not counted yet.
3. **The GPU** (`core/libs/prx/libSceAgcDriver`): the title's command buffers go through
   `Submit` (DCB / ACB) to a PM4 interpreter (`Execution/Pm4`), which tracks state and turns each
   draw and dispatch into Vulkan work; every shader is recompiled from RDNA code to SPIR-V
   (`core/shader/recompiler`: decoder, control-flow structurizer, IR, SPIR-V backend), with a disk
   cache and a pipeline journal. Most of `ARCHITECTURE.md`'s graphics section is about what that
   translation costs: image tiling, DCC keys, MSAA targets, guest-memory write tracking, pipeline
   libraries.

## What it means for Ariel (III.3)

- The CPU half (relinker + system libraries) is independent of the GPU and is what makes "the
  game" run, not only its shaders. Ariel has nothing comparable and should not rebuild it.
- The GPU half is where the BC-250 differs from a PC: the title's PM4 and RDNA2 shader code are
  close to native on gfx1013 (Part II: the title's shaders run unchanged, its own register values
  draw right, `tests/agc/README.md`). A BC-250 backend replaces the interpreter and the recompiler
  with a submit of the title's command buffers through the SDK (`PROJECT.md` III.3: "native ISA
  + AGC -> PM4"). That is the PS5 model with no translation layer.
- The open question for that backend (*inference*, not checked): the addresses inside the
  title's packets and descriptors are the title's own (CPU) virtual addresses. Submitted as they
  are, they need the GPU VM to map the title's memory at the same addresses (amdgpu lets the
  client choose the VA of a mapping; whether every range the title uses fits, and how AnyPS5's
  libkernel allocates direct memory, are to be read).

## Next

- III.1 baseline: unmodified AnyPS5 (its Vulkan path on RADV) on the board with title A: does the
  CPU half run this title at all, how far does it get. Needs an AnyPS5 build for Fedora 44, the
  board's screen: the author's window.
- Read AnyPS5's libkernel memory calls (direct / flexible memory, the VA ranges it maps) and
  `libSceAgcDriver/Submit`: the two points a PM4 passthrough backend replaces.
