# TODO: Part III: title J, coverage and first steps

Part of the TODO index: [`TODO.md`](../TODO.md). Title J is a PS5 action game, the first title Ariel ran from an installed
package (a community package; which game it is: `private/` only). Its track: `docs/WORKFLOW/parallel-tracks.md`, "Parallel tracks".

## What is known (2026-12-29)

- **First run** (the author, from the launcher; the package track's test image `v0.1.1-87-g1f78760`, the package on the internal SSD): the
  package is mounted, the executable and its 5 modules load, every import slot is bound, libc starts, the title's entry runs, and it
  crashes after 2.8 s, before the first frame: AR-301, SIGSEGV at `eboot.bin+0x8b190`, address 0xe, in the thread "main".
- **The last calls before it**: `sceKernelReserveVirtualRange` of 0xc000000000 at 0x1000000000 (done);
  `sceKernelSetPrtAperture(0, 0x8fc0000000, 0x4000000000)`; `sceKernelGetDirectMemorySize`; a second
  `sceKernelReserveVirtualRange`, of 0x4000000 at the same 0x1000000000, flags 0, alignment 0x4000, which Ariel refused: "the range is in use".
  The crash is right after the refusal. **That one causes the other is not proven.**
- **Imports with nothing behind them**: 26 functions, 0 data: libScePlayGoDialog 5, libScePlayerInvitationDialog 4, libSceAgc 3, libSceSsl,
  libSceNpWebApi2, libSceGameLiveStreaming and libSceFont 2 each, libkernel, libSceNpManager, libSceWebBrowserDialog, libSceAjm, libSceAcm and
  libSceSaveDataDialog.native 1 each. None was reached.

## Steps

- [ ] **J1, the crash**: what the title does with the second reservation's result (its code around the fault, on the PC), what the PS5
      answers to an address already reserved with flags 0, with a source; then the fix and its test with a control
- [ ] **J2, the coverage**: `tools/coverage.py` on the title, the 26 names and their classes; a library is claimed before it is touched
- [ ] **J3, the next board run**: from the package it needs an image with FUSE, which `main` has not until the package track lands
- [ ] **J4, the stops after it**, one at a time
