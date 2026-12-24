# Proposal: how the user's WGP map and a title's CU count reach the kernel (2026-12-12)

Status: **approved 2026-12-12** (the author: "Ok, prossiga": 1A, 2A, 3A, 4 yes, as recommended).
Amended in step 1 (its review, 2026-12-12), within 2A: a failed tried-write falls back to the fused
map, the drop of a tried entry counts the validated boot, and user space ends a finished one-shot.
**Amendment 1 approved 2026-12-14** (the author: "Prosiga"): 1C replaces 1A (the map in a file,
amdgpu a module), the hardware board id, the ESP switch `ARIEL/wgp-fused`; at the end.
Power track step S11 (`TODO/power.md`), the open item of
`research/bc250-cu-count-control.md` ("How the map reaches the kernel at boot") and option 1C of
`research/bc250-cu-count/proposal.md`. Settles `sdk/PROPOSAL-ngg-late-alloc.md` To decide 6.

Patch 0005 sets the WGP masks from the boot parameter `amdgpu.ariel_wgp_mask`. Main's image does not
carry it (`os/kernel/arielos.fragment:57`); batch images add it to `CONFIG_CMDLINE` (the 2026-12-12
batch's build has `0x17,0x0f,0x1d,0x0f`, K `.config:500`). The approved control design
(`docs/DECISIONS.md` 2026-12-12) wants a map the user edits on the board, applied at the next start
and rolled back if it fails, and a per-title count chosen at launch (approved 4A, 2026-12-11).
Neither can be a rebuilt image. This proposal chooses where the map is stored so the kernel reads it
before amdgpu starts, how a bad map is rolled back, and how a title's count is applied. No SDK call
changes; the kernel patch, the system's boot code and the launcher do.

## What is needed

1. The user's map reaches patch 0005 at the next boot without rebuilding the image.
2. A map that hangs the board at init (patch 0005 v3 hung the SMU before user space,
   `research/bc250-cu-count/board-results.md`, "Masks with a gap hang the SMU") does not hang it
   on every following boot: a known-good map comes back by itself.
3. A title's count (factory, 36, all of the map) applies before the title opens the GPU, and every
   process that holds the device sees one `cu_info` for its whole life.

## Facts (with sources)

K = kernel 6.18.62, the ArielOS build tree (`ariel-os-build` volume,
`/build/arielos/build/linux-6.18.62`, patch 0005 applied), read 2026-12-12. C = Ariel's code
(`power`). M = Mesa 26.2.6. B = the board. [I] inferred, [O] open (needs the board).

### Boot

| Fact | Source |
|---|---|
| No boot loader: the kernel's EFI stub is the ESP's `EFI/BOOT/BOOTX64.EFI`, the removable-media fallback path; user space is the kernel's built-in initramfs | C, `os/br2-external/board/arielos/genimage.cfg:8-14`, `os/kernel/arielos.fragment:6`, `arielos_defconfig:18-19` |
| `CONFIG_EFI_STUB=y`, `CMDLINE_BOOL=y`, `CMDLINE_OVERRIDE` not set: the EFI load options are **appended** after the built-in line, not instead of it | K, `.config:465-501`; `arch/x86/kernel/setup.c:916-923`; `drivers/firmware/efi/libstub/x86-stub.c:437-445`, `857-868` |
| amdgpu is built in (`CONFIG_DRM_AMDGPU=y`) and registers at `module_init` (device initcall level), before `/init` runs; a file on any partition is read too late for its first init | C, `os/kernel/arielos.fragment:70`; K, `amdgpu_drv.c:3275` |
| The EFI subsystem and its variable ops register at `subsys_initcall` (`efisubsys_init`), earlier than device initcalls | K, `drivers/firmware/efi/efi.c:431-506` |
| The kernel reads and writes EFI variables from a driver: `efivar_lock`, `efivar_get_variable`, `efivar_set_variable`, `efivar_unlock`, exported in the `EFIVAR` namespace (the patch's choice: declare `MODULE_IMPORT_NS("EFIVAR")`, under `IS_ENABLED(CONFIG_EFI)`) | K, `drivers/firmware/efi/vars.c:142-255` |
| `CONFIG_EFI=y`, `CONFIG_EFI_RUNTIME_WRAPPERS=y`; `efivarfs` is a module (`CONFIG_EFIVAR_FS=m`), present in the image with `modprobe`; nothing mounts it at boot. An efivarfs file starts with the variable's 4-byte attributes. **Amended in step 2**: `CONFIG_PREEMPT_RT=y` makes `EFI_DISABLE_RUNTIME` default to y (runtime services off, so no efivars and no efivarfs); the fragment now pins it off, and whether earlier images had them off is [O] (V1) | K, `.config:465, 1644, 4656`, `drivers/firmware/efi/Kconfig:236-249`; C, `os/kernel/arielos.fragment`, `os/init/init.c`, `rootfs-overlay/usr/lib/arielos/bringup` (no reference) |
| No `efibootmgr` and no `kexec` program in the image | C, the target's `sbin`, `usr/sbin` |
| The firmware is UEFI 2.6 (AMI) with **no Secure Boot support**; `efivars` was listed on this board (the kernel not recorded; V1 confirms it on ArielOS), so run-time `GetVariable` works | B, `docs/BOARD-FACTS/sound-titles-image.md:176`; `os/README/board.md:8` |
| Whether the BC-250's firmware supports run-time `SetVariable`, how much variable store is free (`QueryVariableInfo`), whether it keeps a variable Ariel writes, and whether it honours a written `Boot####` over the BIOS's "pendrive first" | [O] |
| `ready` at 13.88 s after the kernel started (init from 6.69 s); the firmware's own time before the kernel is not measured | B, `docs/BOARD-FACTS/sound-titles-image.md:231` |

### Run time

| Fact | Source |
|---|---|
| `ariel_wgp_mask` is permission 0444 | K, `amdgpu_drv.c:502` (patch 0005) |
| `gfx_v10_0` resume is `hw_init`, which re-reads the parameter and refills `cu_info`; resume and a full reset reach it | K, `gfx_v10_0.c:7899-7907`; patch 0005 (its description) |
| cyan_skillfish's reset method resolves to MODE1 (no BACO, MP1 11.0.8 in neither list); debugfs `amdgpu_gpu_recover` triggers a full reset | K, `nv.c:442-474`; `amdgpu_fence.c:1045-1109`; `research/teardown-freeze.md:226-231` |
| **The only MODE1 reset recorded on this board froze it about 10 s later (one sample)**; suspend / resume never tried on ArielOS | B, title-f `research/libSceAgcDriver-spec/submit-dcb.md:37-40` (the title F worktree); `research/teardown-freeze.md:231` |
| A writable 0644 `charp` read at `hw_init` without `kernel_param_lock` races the sysfs write that frees the old string | [I], K `kernel/params.c:262-290` |
| The launcher keeps its amdgpu device open while a title runs (it stays DRM master, leases the CRTC and planes, submits nothing); the title's runtime opens its own device on the lease fd | C, `shell/launcher/launcher.c:60-67, 1440-1471, 2418`; `sdk/src/device.c:51-69` |
| The SDK reads `AMDGPU_INFO_DEV_INFO` once at open; every loaded `ariel_vs` derives `RSRC3` CU 2-3, late alloc and `GE_PC_ALLOC` from it | C, `sdk/src/device.c:118`; `sdk/src/draw.c:33-46, 479-509` |
| The launcher pauses its background copy helper while a title runs (`copy_pause_at`); a restart ends the copy [I] | C, `shell/launcher/launcher.c:47, 595` |

### CU masks in user space (option 3C)

| Fact | Source |
|---|---|
| Graphics stages restrict CUs with `CU_EN` in `SPI_SHADER_PGM_RSRC3_*` / `RSRC4_*`: **one 16-bit mask applied to every SA**; compute with `COMPUTE_STATIC_THREAD_MGMT_SE0..3`, per SE, SA0 [15:0], SA1 [31:16] | M, `registers/gfx10.json:1767-2905, 14558-14587`, `common/ac_shader_util.c:1012-1035`; K, `gc_10_1_0_sh_mask.h:17208-17212` |
| A per-queue CU mask exists only in KFD (`AMDKFD_IOC_SET_CU_MASK`); KFD is not built in ArielOS; the DRM uAPI has none | K, `uapi/linux/kfd_ioctl.h` (`kfd_ioctl_set_cu_mask_args`, the define); `research/bc250-cu-count/facts.md:98` |
| A PS5 title writes `RSRC3_HS/GS/PS` itself from `sceAgcGetRegisterDefaults2`'s table and has its own SH-register writers; the system's preamble (`STATIC_THREAD_MGMT`) runs before the title's buffers, which can overwrite it | C, `research/clean-room/agc-defaults.tsv` (`ShGraphicsShaderControl`); `system/libs/agc_submit.c:1474-1520`; `research/libSceAgc-spec/sources-and-init.md:44-49` |
| Whether a masked-off CU stops drawing power: no source; on 10.1.3 the driver turns gating off (`pg_flags` 0) and powers WGPs through the RLC / PMFW, so a `CU_EN` mask likely only stops waves launching | [O]; K, `nv.c:871-874` |
| Mesa: "CU masking can decrease performance and cause a hang with <= 2 CUs per SA" | `sdk/PROPOSAL-ngg-late-alloc.md:53` |

## What is closest to the PS5

The PS5's CU count is fixed per hardware model, below the driver, before anything runs; a title
never chooses it (`research/bc250-cu-count/proposal.md`, "What is closest to the PS5", level 3:
M. Cerny's talk). `docs/PS5-ALIGNMENT.md` has no CU-count row yet; the row is written with the code
(Documents to update). So: the count is set before amdgpu's first init, by something below user
space, and every process that opens the GPU sees one count for its whole life. Strictly, 3D (no
per-title count) is the closest form; it is not recommended because the approved 4A asks for a
per-title count, already a recorded deviation (`docs/DECISIONS.md` 2026-12-11). Of the forms that
deliver it, a count set at a boot (3A) keeps the PS5's "fixed before anything runs".

## The map, decided once

Whatever the options below, the map is **decided once, at amdgpu's first init**, kept in memory,
and reused at every later `hw_init` (resume, reset). Later inits never read or write the variable.
Without this, a reset would re-read a variable already marked "tried" and apply another count under
open devices.

The patch **reports the decision** of the first init in a read-only parameter, `ariel_wgp_source`:
`cmdline`, `fused` (the token, or no variable), `validated`, `pending`, `oneshot`, or a fallback
(`fallback-validated`, `fallback-fused`) with the masks applied. User space acts on the variable
only from it: the counter is cleared only after `validated` or
`fallback-validated` (both counted runs of the validated map), a pending map promoted only after
`pending` and a passing health test, and a fallback shown as "restored after a failure".

## Options

### 1. Where the map is stored so the kernel reads it before amdgpu starts

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **An Ariel EFI variable read by patch 0005 at the first init.** A non-volatile variable (attributes NV, BS, RT) under a new Ariel vendor GUID holds the validated map, a pending map, a one-shot count and their state. Precedence: the command line's `ariel_wgp_mask` (masks, or the new token `fused`, which means no write and ignores the variable) wins; else the variable; else the fused map. Main's image carries no parameter, so it reads the variable; batch images keep theirs. The system writes the variable through `efivarfs` (`modprobe efivarfs`, mounted only to write) | Below user space, before amdgpu, as on the PS5; no boot entry, no firmware boot-order dependence; no rebuild; one owner (patch 0005 and the system's map code) | NVRAM writes (counted under 2A); the patch grows an EFI dependency (absent, short or unreadable = the fused map, no write); a firmware reset or BIOS reflash wipes the variable, so the board runs fused while the system's files still describe the old map (the system detects it: below); the map belongs to the board's NVRAM, not the pendrive; Secure Boot does not apply (the firmware does not support it) |
| B | A `Boot####` entry whose OptionalData carries `amdgpu.ariel_wgp_mask=...`, pointing at the ESP's `BOOTX64.EFI`, first in `BootOrder` | No kernel change beyond 0005 | Needs Ariel's own `EFI_LOAD_OPTION` writer (no `efibootmgr`); depends on the firmware honouring a written entry over "pendrive first" and passing OptionalData ([O]); a second boot path; no rollback without a kernel write anyway |
| C | amdgpu as a module (`=m`): `/init` reads the map from `system_data` and loads amdgpu with it | No EFI dependency; the map is a plain file that moves with the pendrive | Changes the image's boot (firmware and display before amdgpu, the module in the initramfs, boot time); amdgpu's init moves into user space, further from the PS5's form |

### 2. Rolling back a map that does not come up

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **One try, decided by the kernel**, with a boot counter for a non-fused validated map. At the first init: (1) a pending map already tried is dropped and the validated map used, counted like (3) in the same write; (2) a pending map not yet tried is marked tried, the write is read back, and only then is the map applied (a failed or unkept write = the fused map: with NVRAM writes failing, the validated map could otherwise hang every boot); (3) otherwise the validated map, and if it is not the fused one, a counter is raised and read back before applying it (a failed or unkept raise = the fused map) and cleared by user space at `ready`; at 3 unconfirmed boots the kernel **marks the validated map failed and replaces it with the fused map** in the variable, then applies the fused map, so the bad map never comes back by itself. The patch reports its decision (above), and user space clears the counter and promotes a pending map only when the decision says this boot ran that entry. A pending map and a one-shot count never coexist: the system refuses to write one while the other is set. User space promotes a pending map to validated after the health test passes at 1000 and 2000 MHz, run at `ready` of the boot that tried it | A hang at init (the v3 kind) costs one power cycle for a pending map and three for a validated one that went bad; the "tried" write lands before the masks, so a hang right after it is covered; a factory board (validated = fused) writes nothing at boot; a one-shot count's boot does not touch the counter (the one-shot entry has its own try) | NVRAM writes: 3 per map change (pending, tried, promote), 3 per one-shot count (set, tried, ended by user space at `ready` of the `oneshot` boot, so a finished one-shot is not reported as a fallback), and 2 per boot (raise, clear) only on boards whose validated map is not fused; every write only when the value changes. A pending map whose health test did not run in its boot is dropped at the next boot (the user re-applies). [O] how the firmware reclaims a full variable store |
| B | User space only: it restores the validated map if the health test fails | Simpler patch, fewer writes | A map that hangs before user space (v3 did) hangs every boot until the pendrive is rewritten on another PC |

### 3. A title's count

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **A start in the title's count.** When a title's count differs from the running one, the launcher says so and, on the user's confirmation, writes the one-shot count into the variable (tried and dropped like a pending map) and the title to open with the intended count into a file on `system_data` (`system_data/priv/arielos/launch-once`), then restarts. At the next start the launcher deletes that file (synced) **before** spawning the title; it opens the title only if the running `cu_info` has the intended count, else it shows that the count could not be applied and opens nothing. The count is the system's choice of WGPs within the validated map (the control design's rule). The board keeps that count until its next start, which returns to the map | The PS5's form (set before anything runs); every process sees one count for its life, so `sdk/PROPOSAL-ngg-late-alloc.md` To decide 6 disappears (nothing re-initialised); no reset of a GPU whose one recorded MODE1 froze it; a title that hangs the board does not loop (its record is gone) | A restart per count change: about 14 s to `ready` plus the firmware's POST ([O] measured); going back to a title at the map's count is a second restart; a restart ends the launcher's background copy |
| B | Run-time change: `ariel_wgp_mask` writable (0644, under `kernel_param_lock`) plus a MODE1 reset or a suspend / resume at an idle point; the launcher re-queries and re-initialises its objects | No restart | The one MODE1 seen froze the board; suspend / resume never tried; open devices (the launcher's) see `cu_info` change under them; breaks "decided once" |
| C | No kernel change: the system narrows `CU_EN` / `STATIC_THREAD_MGMT` to the title's count | No restart, no reset | The title overwrites those registers itself; graphics has one mask for all SAs (no per-SA map); masked CUs likely stay powered ([O]); late alloc and `cu_info` no longer match the CUs used; Mesa's hang warning at <= 2 CUs per SA |
| D | No per-title count in the first version: titles run on the board's map | Nothing to build; strictly the PS5's form | The approved 4A not delivered |

## The board, the pendrive and the system's files

The variable lives in the board's NVRAM; `system_data` lives on the pendrive. The system keeps the
per-WGP health results in `system_data/priv/arielos/wgp-map` (the control design's file) with a
random board id that is also stored in the variable. A missing variable (firmware reset, reflash)
or a different id (the pendrive on another board) marks the results untested and the map
"factory", shown to the user; nothing is applied from a file.

## The contract for the UI track (no layout)

What changes against `research/bc250-cu-count-control.md`: with 3A, a title whose count differs
from the running one shows "This title uses N compute units. The system restarts to apply it." with
confirm / cancel; cancel opens nothing. While a map is pending, a title's count other than the
running one is not offered (one or the other). The map editor's "applies at the next start" stays.
A start that fell back shows the map's status "restored after a failure" (already in the contract);
a start that found no variable or another board shows "factory map". The rules stay this track's,
in a header and its test on `main`.

## Safety

- The command line still wins: every board test and batch image works as today, and `fused` on an
  image's command line bypasses a bad variable.
- An absent, short or malformed variable means the fused map and no register write.
- The patch's AND / empty-SA refusals apply to a map from the variable as to one from the command
  line.
- The first variable writes (user space, then the kernel's early-boot write) run as board cases
  (below), not as a feature.

## Checks (each with a control that proves it sees the defect, rule 5)

CPU, before the board:
1. The variable's layout parser (shared by the patch's logic and the system writer, a host test):
   valid maps accepted; short, oversize, an empty SA, an AND of 0 refused. Control: a parser that
   skips the empty-SA check accepts 0x1f,0x00,0x1f,0x1f and fails.
2. The decision at the first init (a host test over the states): a tried pending map falls back; a
   failed tried-write falls back; a validated map at 3 unconfirmed boots goes fused; a later init
   (reset) returns the cached map and writes nothing; `fused` on the command line ignores the
   variable; a failed counter raise goes fused; at 3 boots the validated map is replaced by fused
   in the variable; the reported `ariel_wgp_source` matches each case. Control: a machine that
   never marks tried applies the bad map twice and fails; one that never demotes boots the bad
   validated map a fourth time and fails; user space that clears the counter on `cmdline` fails.

Board (the author's batch, one case per command; announced, the board on the smart plug):
- V1, user space: `efivarfs` mounts; an Ariel variable with the fused map reads back the same after
  a reboot. Failure (not kept) stops 1A and opens 1B / 1C.
- V2, the kernel's early-boot write: an image with 0005 v5 and no parameter marks a pending map
  tried; the mark reads back after the boot.
- V3, the variable holding the 36-CU map: `active_cu_number` 36, wgp_health PASS. Control: the same
  image with the variable deleted boots at 24.
- V4, rollback: a pending map marked tried (written by hand) boots at the validated map.
- V5, 3A's flow: the launcher restarts into a title's 36 and opens it; time from confirmation to the
  title's first frame measured.

## Steps

1. The variable layout, the parser and the decision, with host tests 1-2 (`os/` and a shared
   header).
2. Patch 0005 v5: the variable read, the tried and counter writes, the map cached at the first init,
   the `fused` token; a kernel-image README update.
3. The system writer (`efivarfs`), the counter's clear at `ready`, the board id and the health file.
4. Board V1-V4 in one batch.
5. The launcher's restart into a title's count (3A) and V5, with the UI track's dialog.

## Documents to update (with the code)

`docs/DECISIONS.md` (the choices here); `sdk/PROPOSAL-ngg-late-alloc.md` To decide 6 (closed by 3A);
`research/bc250-cu-count-control.md` "Open" (the map's route) and "Where the state lives";
`docs/PS5-ALIGNMENT.md` (a CU-count row: fixed per model on the PS5, the board's map and a per-title
count at boot on Ariel); `os/README/kernel-image/kernel-patches.md` (0005 v5, the token, the
variable);
`os/kernel/arielos.fragment` stays without the parameter; `TODO/power.md`.

## To decide

1. Where the map is stored: **1A** (an Ariel EFI variable read by patch 0005), 1B (a boot entry's
   OptionalData) or 1C (amdgpu as a module loaded by `/init`).
2. Rollback: **2A** (one try decided by the kernel, a 3-boot counter for a non-fused validated map)
   or 2B (user space only).
3. A title's count: **3A** (a start in the title's count), 3B (a run-time reset), 3C (user-space
   CU masks) or 3D (none in the first version).
4. V1 and V2 first and alone (the first NVRAM writes by Ariel): **recommended yes.**

## Amendment 1 (2026-12-14): the map in a file, amdgpu a module (1C replaces 1A)

Status: **approved 2026-12-14** (the author: "Prosiga": 1, 2 and 3 as
recommended). Also approved by the author on 2026-12-14: an early boot picture on the EFI
framebuffer before amdgpu, and board case V3b as a simulated crash (sysrq b) in place of the cut
at the plug. The author found 1A too invasive (an Ariel write to the
board's firmware NVRAM, EFI runtime services turned on for every image) and agreed to the file
form ("Concordo, prossiga com essa abordagem", 2026-12-14). This amendment writes it out for
approval. Step 1 (`system/libs/wgp_var.h`, 2026-12-12) and the rollback rules of 2A stay; where the
32 bytes live, who decides, the board id and the "fused" switch change. Step 2 (0005 v5, 2026-12-12,
never on `main` or the board) is reverted by a new commit. Where this amendment and the sections
above differ (1A, "The map, decided once" in the kernel, "The board, the pendrive and the system's
files", Safety's `fused` token, Checks, Steps, Documents to update), this amendment wins.

### How the community tool does it (facts only, MIT, nothing copied)

The BC250 Control Center (commit 8ef7fc8) never writes the firmware. Its live route keeps the map in
`/etc/bc250-cu-live-manager.conf` and a systemd unit re-applies it through UMR after boot
(`privileged/helpers/bc250-steamos-game-helper:34-35`; the driver keeps its count,
`cu_dashboard.py:100-101`). Its kernel route writes `amdgpu.bc250_cc_write_mode=3` into the boot
loader's configuration (GRUB, Limine, grubby; `privileged/lib/system_setup_kernel_args.py:19-147`).
Neither rolls back by itself (`cu_repository.py:838-855`, a manual "factory repair"). ArielOS has no
boot loader and a built-in amdgpu, which is why 1A went to the EFI; with amdgpu a module, a file
read before `modprobe` plays the boot loader configuration's role.

### Facts (with sources)

K, C, B as above; BR = Buildroot in the builder image (`/opt/buildroot`); BB = busybox 1.37.0 in
the build volume. Read 2026-12-14.

| Fact | Source |
|---|---|
| `CONFIG_DRM_AMDGPU=m` turns TTM, SCHED, EXEC, BUDDY, SUBALLOC, DISPLAY_HELPER, I2C_ALGOBIT, CEC_CORE into modules; DRM, KMS_HELPER, CLIENT and GEM_SHMEM stay built in for `DRM_VIRTIO_GPU=y` (the QEMU test) | K, `olddefconfig` on a copy of `.config`; `drivers/gpu/drm/amd/amdgpu/Kconfig`; `drivers/gpu/drm/virtio/Kconfig:2-9` |
| The kernel does not apply `module.param` from the command line to a loadable module; the image's modprobe (busybox) reads `/proc/cmdline` and passes `<module>.<param>` for every module of the chain, always, so `ttm.pages_limit` and `amdgpu.vm_unmap_explicit_sync` still apply; options given on modprobe's own command line come after them (`FEATURE_CMDLINE_MODULE_OPTIONS=y`) and `parse_args` keeps the last value of a repeated parameter | K, `init/main.c:532-533`, `kernel/module/main.c:3474, 3497`; BB, `.config:582, 589`, `modutils/modprobe.c:372-396, 470-472` |
| Patch 0005 v4: an empty `ariel_wgp_mask` returns before any register access ("empty = fused, no write"); any other unparseable value is refused with one `dev_warn` and no write | C, `0005-*.patch` v4 (2026-12-12, as at the 2026-12-12 commit): its `MODULE_PARM_DESC` and parser |
| Firmware: `CONFIG_EXTRA_FIRMWARE=""`, the blobs loaded from `/lib/firmware` in the initramfs (package `ariel-firmware`); unchanged with a module | K, `.config:1583-1585`; C, `os/br2-external/package/ariel-firmware/ariel-firmware.mk` |
| No framebuffer before amdgpu (`FB`, `SIMPLEDRM`, `EFIDRM` off): the screen keeps the firmware's last picture until amdgpu's fbdev (5.45 s on the board today). **Since 2026-12-14** (the author): `SYSFB_SIMPLEFB` + `DRM_SIMPLEDRM` on, and bringup's step 1p draws the launcher's boot lockup on the GOP buffer until amdgpu's probe removes simpledrm (`os/README/boot-system.md`, "The boot picture") | K, `.config:1636, 3385-3387, 3463`; B, `captures/2026-11-13-os-boot3/first-boot.log:241, 839` (main folder) |
| Nothing before bringup's step 3 report uses the GPU; the data partition (`/system_data`) is mounted just before it; nothing autoloads amdgpu (no MODALIAS rule in `mdev.conf`); bringup already reads switches from the ESP (`ARIEL/no-launcher`, `ARIEL/watchdog-test`) | C, `os/init/init.c:750-775`; `rootfs-overlay/usr/lib/arielos/bringup:95-101, 138-190` |
| amdgpu's built-in probe takes ~1.3 s (4.24 -> 5.55 s) before `/init` at 6.67 s; data is mounted at 8.15 s, `ready` at 13.88 s (the network wait dominates) | B, `first-boot.log:7, 663, 838, 842, 1007, 1022`; `docs/BOARD-FACTS/sound-titles-image.md:231` |
| amdgpu's `delayed_init_work` (the IB tests) runs 2 s after probe; built in, it ends before `/init`; as a module it overlaps bringup's `gpu-clock-set` and `sound-out` | K, `amdgpu_device.c:100, 4897-4898`; C, `bringup:212, 226` |
| Modules: `CONFIG_MODULES=y`, `MODULE_UNLOAD=y`, unsigned, uncompressed; `/lib/modules/6.18.62` already holds 9 modules, stripped, with `depmod` run by Buildroot; amdgpu's objects are about 9.2 MB (`size -t`), and the `.ko` stays in the RAM-resident initramfs besides the loaded copy. **Measured 2026-12-14** (the first module build): the `.ko` is 22,115,584 bytes, debug sections stripped, symbol table and relocations kept (text 10.1 MB, data 0.4, bss 0.2, `.rela.text` 3.8, `.symtab` 0.9), plus a new dependency `amdxcp.ko`; the 9.2 MB above was a `size -t` estimate of the objects, not the file (the module's own `size`: 10.76 MB text + data + bss) (`os/README/boot-system.md`, "amdgpu loaded by the bring-up") | K, `.config:919-929`; BR, `linux/linux.mk:588, 603-608`; B-build 2026-12-14 |
| PID 1 arms the watchdog before bringup: a hang that stops PID 1 feeding it resets the board by itself; a hang that leaves PID 1 running (a task blocked in the driver) needs a power cycle | C, `os/init/init.c:757` |
| The QEMU test's judgement 7 reads `/sys/module/amdgpu/parameters/ppfeaturemask`: it needs `modprobe amdgpu` to run in QEMU too (no matching device) | C, `os/image/qemu-test.sh:330` |
| `CONFIG_DMIID=y`: `/sys/class/dmi/id/product_uuid` and `board_serial` exist; whether the BC-250's are unique per board | K, `.config:1631`; [O] |
| HDMI audio binds to amdgpu through the audio component; with amdgpu loaded later, whether `snd_hda_intel` still binds | [O]; K, `sound/hda/codecs/hdmi/hdmi.c:2281`, `amdgpu_dm.c:1205-1218` |

### The form

1. **Two files** in `system_data/priv/arielos/`: `wgp-map`, the 32 bytes of `wgp_var.h`
   (validated, pending, one-shot, counter, flags, board id), and `wgp-health`, the per-WGP health
   results of the control design (its `wgp-map` file renamed; its format fixed with step 3).
2. **Writes** (`wgp-boot` and the system's map code alike): a temporary file in the same
   directory, `write`, `fsync` (its return checked), `rename`, `fsync` of the directory, then a
   read-back; any failure unlinks the temporary file and counts as a failed write. The read-back
   only sees the page cache; that the USB stick keeps what `fsync` returned is [O] (board case V3b
   checks it through a reset without sync since 2026-12-14, not through a power loss).
3. **The decision in bringup**, right after the data step, by a small program on `wgp_var.h`
   (`wgp-boot`), in this order:
   - the ESP switch `ARIEL/wgp-fused` (read with the other ESP switches): source `fused`, the file
     not read, `modprobe amdgpu ariel_wgp_mask=` (empty: it comes after any command-line mask
     busybox passes, the last value wins, and v4 takes empty as fused with no write). This replaces
     the `fused` command-line token (the user cannot edit a built-in command line; the ESP is
     writable from any PC);
   - an `amdgpu.ariel_wgp_mask` in `/proc/cmdline` (the **last** one, as `parse_args` keeps): source
     `cmdline`, the file not read, nothing added (busybox passes the command line's value itself);
   - else the file: `wgpv_decide()` unchanged; a needed write (tried mark, drop, counter, demotion)
     done by point 2 **before** `modprobe`; a failed write = the fused map, as in 2A; then
     `modprobe amdgpu ariel_wgp_mask=m0,m1,m2,m3` (no option for a fused source; **narrowed by the
     review of 2026-12-14**: every fused source, in any branch, gets the empty `ariel_wgp_mask=`,
     so no command-line value can reach the registers on a fused boot).
   The decision goes to `/run/ariel/wgp-source`.
4. **Applied or not.** After `modprobe`, `wgp-boot` checks its exit code and, for the sources that
   write masks (`wgpv_source_writes_masks()`), `cu_active_number` from `AMDGPU_INFO_DEV_INFO` (on
   the render node, never DRM master) against 2 x the popcount of the applied masks; a fused source
   is not checked (no gate acts on it). On a mismatch (v4
   refused or rolled back the masks, or `modprobe` failed) it writes `not-applied` to
   `/run/ariel/wgp-source`. `promote`, `clear_counter` and `end_oneshot` run only when the source
   is the one their gate needs **and** the map was applied. A boot whose map was not applied was
   still counted, so a map the kernel keeps refusing reaches the 3-boot demotion.
5. **No data partition** (the data step failed): `modprobe amdgpu ariel_wgp_mask=`, source `fused`
   (a command-line mask is then overridden too, as with the ESP switch).
6. **The board id** is the hardware's: the CRC-32 (`wgpv_crc32`) of DMI `product_uuid`, or of
   `board_serial`, whichever V1 shows is not a placeholder (all zero, "Default string"); failing
   both, of eth0's MAC (one per board). A file whose id is not this board's is not applied
   (`ariel_wgp_mask=` as above): source `fused`, the map shown "factory" and the health results
   "untested". `wgp_var.h`'s "random" comment changes with the code.
7. **amdgpu is never unloaded**: an `rmmod` and a new `modprobe` would run v4's first init again
   with fresh state, take the written registers as fused and break "decided once". Nothing in
   the system unloads it; `CONFIG_MODULE_UNLOAD` stays (other modules use it).
8. **Patch 0005 stays v4** (the boot parameter, already passed on the board at 36 and with gaps);
   the fragment's `CONFIG_DRM_AMDGPU=y` becomes `=m`; the `EFI_DISABLE_RUNTIME` pin and the
   kernel copy check go.
9. Rollback, one-shot, counter, the title's count by a restart (3A) and the UI contract:
   unchanged, with the gates of point 4.

### What changes against 1A

| | 1A (EFI variable) | 1C (file, module) |
|---|---|---|
| Firmware NVRAM writes | 3 per map change, 3 per one-shot count, 2 per boot on a non-fused board | none: the same writes go to the pendrive's file |
| EFI runtime services | turned on for every image | off (the `PREEMPT_RT` default), as on `main` |
| The map | in the board's NVRAM | on the pendrive, tied to the board's hardware id |
| Kernel patch | 0005 v5 (efivar code) | 0005 v4 (already on the board) |
| Decision runs in | the kernel, at amdgpu's first init | PID 1's bringup, before `modprobe` |
| Screen | firmware picture until 5.45 s | firmware picture until amdgpu loads, est. 9.5-10 s ([O], V1); since 2026-12-14 the boot lockup from bringup's first step on (simpledrm) |
| Memory | amdgpu in the kernel | amdgpu loaded, plus its `.ko` (~9 MB of code) in the initramfs (measured 2026-12-14: a 22.1 MB file, debug stripped, symbol table kept) |
| PS5 form | below user space | in user space, but before anything opens the GPU |

### Checks and board cases

CPU: `check-wgp-var` unchanged; a host test of `wgp-boot` on a temporary directory with a fake
`modprobe` and a fake device count: the file states, a failed rename or `fsync`, an unequal
read-back, the ESP switch, the command line's mask (the last of two), a missing data partition,
another board's id, the ESP switch with a command-line mask (empty option last), a `modprobe`
failure and a count mismatch (`not-applied`); since 2026-12-14 V3b's simulated crash (below)
with an injected crash call. Controls: a
`wgp-boot` that runs `modprobe` before the tried write fails; one that reads the file when the
command line has a mask fails; a promote after `not-applied` fails; a crash fired after any
needed write, not only a tried mark, fails. QEMU: judgement 7 with amdgpu
loaded by bringup; the boot reaches `ready`.

Board (one batch, one case per command):
- V1, the module image with no map file: 24 CUs, the launcher, HDMI audio, the screen, the
  `gpuclock` and `sound` markers, the boot times (amdgpu loaded, `ready`) against today's, and
  whether DMI `product_uuid` / `board_serial` are real values, not placeholders.
- V2, a map file with the 36-CU map: `active_cu_number` 36, wgp_health PASS; `wgp-source`
  `pending`, then `validated` after the promote. Control: the same image with the file deleted
  boots at 24.
- V3, rollback: a pending map marked tried by hand boots at the validated map. V3b (**changed by
  the author 2026-12-14**: a simulated crash in place of a cut at the smart plug): with
  `ARIEL/wgp-test-crash` on the ESP, `wgp-boot` writes `b` to `/proc/sysrq-trigger` right after the
  tried mark of a pending (or one-shot) map is durable (point 2's `fsync`, `rename`, the folder's
  `fsync`, the read-back), before `modprobe`: `emergency_restart()`, no sync, no unmount
  (`drivers/tty/sysrq.c:163-168, 583-608, 1206-1228`). The next boot must fall back
  (`fallback-validated`) with no second reset: the tried mark makes `wgp_var.h` drop the entry and
  write no new tried mark (`check-wgp-boot`'s crash cases and control 5). Not covered: a real power
  loss also takes the USB stick's power and whatever its own write cache held; after `sysrq b` the
  reset may leave the stick powered and its cache flushed, so whether the stick keeps what `fsync`
  returned through a real power loss stays [O], untested.
- V4, 3A's flow, as before.

### Board results (2026-12-14, batch board/2026-12-14-s11)

V1 PASS on every judged item. Captures: `captures/20261214-s11-v1/` (not versioned).

- Fused boot: `wgp ok fused fused, modprobe amdgpu ariel_wgp_mask= exit 0` at 8.90 s,
  `active_cu_number 24`; first-boot-check (board) 0 failures; `ready` 15.17 s against 14.84 s and
  15.86 s for main's image on the same day (within the noise; the network wait dominates).
- Boot picture at 5.63 s (2560x1080, simpledrmdrmfb 32 bpp); amdgpu takes the screen at about
  8.9 s; simpledrm detached (its device gone, `/proc/fb` holds only amdgpudrmfb); `KD_TEXT` given
  back. amdgpu is now `card1`; the SDK and the init pick nodes by driver, nothing broke.
- HDMI audio: `snd_hda_intel` bound at 7.70 s, `sound ok`. gpuclock ok (993 mV read back).
- DMI on this board: `product_uuid` is exactly the AMI default pattern already in the
  placeholder list, `board_serial` is empty: the board id comes from eth0's MAC.
- Not judged: the launcher on the batch image (the batch runs in safe mode). Found: two builds of
  one commit give different EFI hashes (the deployed EFI is not the one QEMU judged; a second
  QEMU run was stopped at 160 PASS, 0 FAIL); stale `ext0-*` files in the build volume's target/.

**V2, V3, V3b: PASS** (same batch and EFI a95ebaa6, which also passed QEMU 210/0 on its exact
bytes; deployed by `ariel sync`, since `ariel update` rebuilds). Map records written by hand over
ssh with the `wgp_var.h` layout (byte-identical to `wgpv_op_init` + `wgpv_op_set_pending`); no
image tool sets a pending map yet (step 3's work). Captures: `captures/20261214-s11-v2v3/`.

- V2: pending 1f,0f,1f,0f gave `pending`, 36 CUs expected and measured (dmesg
  `active_cu_number 36`), the tried mark durable before the load; `wgp-boot promote` made it
  validated; the validated boot gave 36, counter 1, `clear-counter` back to 0; wgp_health at
  36 CUs and 1000 MHz PASS (18 WGPs, 0 wrong). Control: `ARIEL/wgp-fused` with the file kept gave
  24 and left the file byte-unchanged (the no-file control is V1's boot).
- V3: a tried, unconfirmed pending entry gave `fallback-validated` (36 CUs), the entry dropped,
  the counter at 1.
- V3b: `ARIEL/wgp-test-crash` with an untried pending entry: one extra boot (ssh 30 s later than a
  normal reboot, no third boot), then `fallback-validated` at 36 CUs with the entry dropped, which
  only a durable tried mark from the crashed boot explains. The crashed boot's own log is lost in
  the reset (not observed directly). A real power loss stays untested (see V3b's row).
- Not exercised: the launcher at 36 CUs (the batch runs in safe mode).

### Documents to update (amendment 1)

The list above, with 0005 v5, the token and the variable replaced by: the fragment (`=m`), the
bringup step, `wgp_var.h`'s header comments (the EFI and kernel callers, the board id),
`research/bc250-cu-count-control.md` ("Where the state lives": `wgp-map` and `wgp-health`), and
`os/README/kernel-image/kernel-patches.md` (0005 back to v4).

### To decide (amendment 1)

1. **1C as written** (the file, amdgpu a module, the decision in bringup, 0005 back to v4), or keep
   1A.
2. The board id: **the hardware's** (DMI if V1 shows a real value, else eth0's MAC; recommended), or
   none (a moved pendrive applies its map to another board).
3. The "fused" switch: **the ESP file `ARIEL/wgp-fused`** (recommended), or none.

## Step 3 as built, and the per-title count moved to V2 (2026-12-15)

**The author, 2026-12-15:** "A contagem por titulo ficará para a V2. Por agora quero a feature na
main utilizável para que a UI possa implementar o front." So option 3A (a title's count by a
restart), step 5 and board case V4 / V5 of the amendment move to version 2; `wgp_var.h`'s one-shot
entry and `wgp-boot end-oneshot` stay, unused. Version 1 is the board's map: the user edits it in the
advanced settings, it applies at the next start, it is checked and kept or rolled back. Within the
approved 2A (no new option), step 3 is built as below; the decisions marked [D] are this track's.

1. **The library for the launcher**, `system/libs/wgp_map.h` (header plus its host test): it reads
   `wgp-map`, `wgp-health` and `/run/ariel/wgp-source` into one state for the UI (per WGP: on/off
   in the map shown, factory, health; the map's status; CU totals per SE and in all; the
   imbalance warning), holds the rules of `research/bc250-cu-count-control.md` ("Rules on the
   map"), and makes the two user actions: **apply** (`wgpv_op_set_pending`) and **restore factory**
   (the validated map set to the fused map, pending and counter cleared) [D]. The durable write
   (amendment 1, point 2) moves into it and `wgp-boot` uses the same code, so there is one writer.
2. **The health file** `system_data/priv/arielos/wgp-health` [D]: a versioned binary record with a
   CRC, as `wgp-map`: the board id, the factory masks (and whether they are known), each WGP's last
   result (untested / passed / failed), the masks and clocks of the last run, and the outcome of the
   last pending map (none / promoted / rejected).
3. **The factory map** [D]: patch 0005 v4 keeps the fused registers in the kernel only, so user
   space reads it from `AMDGPU_INFO` `cu_bitmap` on a boot whose source is fused (no write by the
   patch) and records it in `wgp-health`. A board's first ArielOS boot is fused, so it is known
   before the user can edit; until then the UI shows it unknown. Restoring the factory map does not
   need it (validated all zero = fused).
4. **The check at the end of the bring-up** (a step before `ready`, after the clock step 3b) [D]:
   - source `pending`: `wgp_health_test` at 1000 MHz, then at 2000 MHz (`gpu-clock-set`, the
     envelope's 1000 mV), then back to 1000; both PASS: `wgp-boot promote`; else the pending entry
     is rejected (dropped), the failing WGPs and "rejected" recorded, and the board **restarts once**
     so it does not run the session on a map that failed (the next boot is the validated map's);
   - source `validated` or `fallback-validated`: `wgp-boot clear-counter` (the boot came up);
   - a fused source: the factory masks recorded.
   The health test and its blob go into the image.
5. **Not in version 1:** a title's count (3A), the one-shot entry's use, V4 / V5.

### Board results of step 3 (2026-12-15, batch board/2026-12-15-s11)

Images built from the 2026-12-15 commit (EFI 4805ae42, QEMU 0 failures) and, after case 3's fix, from the later one of that day (EFI
1defc5ee, QEMU 0 failures); safe mode (no launcher); each case alone, unattended (the author: "A
placa está livre"). Captures: `captures/20261215-s11-batch/` (not versioned). The board was left as
found: main's EFI 49dcae9c (hash read back), the launcher running, no stamp, no switch, no map file.

- **Case 1, a fused first boot: PASS.** `wgpcheck ok fused: factory-record: 0x07,0x07,0x07,0x07
  (24 CUs)`; `amdgpu.ko removed (22115584 bytes, the module stays loaded)`, the file absent, the
  module live; `ready` 15.69 s. Resident after the bring-up: `Shmem` 53,200 kB (52.0 MiB), `du /`
  53,152 kB, against the 50.2 MiB of file bytes judged by `check-image.py` (page rounding), within
  64 MiB. `pp_od_clk_voltage`'s `OD_SCLK` reads the instantaneous clock (92 MHz idle), not the set
  one: the clock is judged by `gpu-clock-set`'s answer, as step 3b does.
- **Case 2, a passing pending map: PASS.** `wgp-boot set-pending 0x1f,0x0f,0x1f,0x0f`; the next boot:
  `active_cu_number 36`, the health test PASS at 1000 and 2000 MHz (18 WGPs passed, 0 failed),
  `promote`, the clock back (`vc 0 1000 1000 ok, c ok`); the check cost about 2.2 s (10.03 ->
  12.27 s). The boot after it: `validated`, `clear-counter`, the counter byte 0.
- **Case 3, a failing pending map: FAIL, then PASS.** First run (2026-12-15): the switch passed
  `--extra-wgp`, a control of `wgp_health_test` (exit 0 when its planted defect is seen), so the
  judged failure (`coverage below ... on SE0.SA0.WGP3`) read as PASS and the map 0x17,0x0f,0x1d,0x0f
  was promoted (32 CUs, a map that passed on 2026-12-12). Fixed in the 2026-12-15 commit (`--judge-wgp`, a real
  requirement; and `wgp-check-test.sh`'s controls, which had passed without running). Second run:
  pending 0x1f,0x0f,0x1f,0x0f with the switch judging SE0.SA1.WGP4: `outcome rejected`, runs 1000/0,
  only SE0.SA1.WGP4 marked failed, one restart (reboot to `ready` 61 s, two boots), the next boot
  the validated 0x17,0x0f,0x1d,0x0f (32 CUs) with status "restored after a failure". Not judged:
  that the launcher does not start on the failed boot (the batch runs in safe mode); `init.c`'s
  order is the evidence.
- **Answered (`research/bc250-cu-count-control.md`, "Open"):** with position 3 off (mask 0x17),
  position 4 still reports HW_ID1 id 9 and gets its waves; the off position 3 gets none.
- Not run: a restart after a real GPU hang (with the author only); the launcher at 36 CUs (the
  author's manual batch).
