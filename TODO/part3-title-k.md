# TODO: Part III: title K, coverage and first steps

Part of the TODO index: [`TODO.md`](../TODO.md). Title K is a large open-world PS5 action game, installed from a package on
the internal SSD (which game it is: `private/` only). Its track: `docs/WORKFLOW/parallel-tracks.md`, "Parallel tracks".

## What is known (2026-12-31)

- **First run** (the author, from the launcher, image `v0.1.1-133-gf07427f`): the package is mounted, the executable and its 3
  modules load, libc starts, the title's entry runs, loads two more modules of its own and calls `sceAgcInit` (version 13). It
  stops after 1.7 s, before the first frame: AR-201, `libkernel_low_energy_mode` NID `NH6xARDOVv8` (name not known), called from
  `eboot.bin+0x49bd017` in the thread "main". No GPU timeout, reset or fault in the kernel log.
- **The last calls before it**: `sceAgcGetRegisterDefaults2(13)`, `sceAgcGetRegisterDefaults2Internal(13)`,
  `sceAgcGetIsTrinityMode`, `sceKernelIsTrinityMode`.
- **Imports with nothing behind them**: the loader listed 107 functions and 0 data. 57 of them are of a module the title loads
  itself, and were bound when it loaded; **50 are left**, in 18 libraries: libScePsml 8, libScePlayGoDialog 6, libSceAmpr 5,
  libSceAgc, libSceHttp and libScePngEnc 4 each, libkernel, libScePlayerInvitationDialog and libSceCoredump 3 each,
  libScePosix 2, libScePlayGo, libSceNpManager, libSceUserServicePlatformPrivacyWs1, libSceNpUniversalDataSystem,
  libSceVideoOutVrrStatus, libSceSaveDataDialog.native, libSceRtc and libkernel_low_energy_mode 1 each. Which of them the title
  calls is not known, but for the first stop.
- That module, loaded at run time, has 23 function slots and 2 data slots of its own on traps; the log does not name them.

## Steps

- [ ] **K1, the first stop**: `NH6xARDOVv8`: its name (checked by the NID's SHA-1), its arguments and what the title does with the
      result (its code around the call, on the PC), what the PS5 answers, with a source; then the function and its test with a control
- [ ] **K2, the coverage**: `tools/coverage.py` on the executable and all 5 modules, the ones loaded at run time included: names and
      classes; a library is claimed before it is touched
- [ ] **K3, the next board run**: headless, by `ariel hot`, from the installed package
- [ ] **K4, the stops after it**, one at a time
