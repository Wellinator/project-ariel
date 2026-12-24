# ArielOS image: the kernel patches (power telemetry, VM unmap sync, clock policy, WGP mask, booted partition, PS5 apertures)

Part of [Kernel, image layout, offline boot test, firmware](../kernel-image.md), in [the ArielOS image document](../../README.md).

## The kernel patches (power telemetry, VM unmap sync)

`os/br2-external/patches/linux/` holds the image's only kernel patches: 0001 and 0002 for the
power track (`sdk/PROPOSAL-power-telemetry.md`, 1A and 2A's patch 1, approved 2026-11-27; the
proposal's "patch 1" ships as two files, 0001 for 1A and 0002 for 2A's first part), and 0003
for the title D track (`sdk/PROPOSAL-vm-unmap-sync/proposal.md`, 1A and 2A, approved
2026-12-01), and 0004 for the power track's clock policy, step 1 (`sdk/PROPOSAL-power-policy.md`,
approved 2026-12-09; `research/bc250-power-policy/step1-design.md`), and 0005 for the power
track's WGP mask, S11 (`research/bc250-cu-count/proposal.md`, option 1A, approved 2026-12-11), and 0006 for the
booted partition (`sdk/PROPOSAL-ssd-install.md`, step 1, approved 2026-12-16), and 0007 for the
title F track's flat apertures (`sdk/PROPOSAL-ps5-apertures.md`, option A, approved 2026-12-23).
Buildroot applies
every `*.patch` there (`BR2_GLOBAL_PATCH_DIR`, `arielos_defconfig` line 6) in name order, with
`patch -F0 -g0 -p1 --no-backup-if-mismatch -t -N` (`support/scripts/apply-patches.sh` line 119): no fuzz, so a context change in
a new kernel stops the build. Paths are in `drivers/gpu/drm/amd/pm/swsmu/` (0001, 0002, 0004) and
`drivers/gpu/drm/amd/amdgpu/` (0003, 0005, 0007) and `drivers/firmware/efi/libstub/` (0006) of v6.18.62.

- **`0001-drm-amd-pm-cyan_skillfish-add-get_pm_metrics.patch`**: `cyan_skillfish_get_pm_metrics()`
  in `smu11/cyan_skillfish_ppt.c`, hooked as `.get_pm_metrics`. It is
  `smu_v13_0_6_get_pm_metrics()` (`smu13/smu_v13_0_6_ppt.c` lines 784-817) for this chip: the
  table fetched bypassing the cache with `smu_cmn_get_metrics_table(smu, buf, true)`
  (`smu_cmn.c` lines 1027-1055, the call `cyan_skillfish_get_gpu_metrics()` makes, line 392),
  the raw 244 bytes after the 16-byte `amdgpu_pmmetrics_header`
  (`include/kgd_pp_interface.h` lines 1596-1608), `structure_size` 260, `pmfw_version` from
  `smu_cmn_get_smc_version()`, `pmmetrics_version` the table's `version` (0:
  `cyan_skillfish_tables_init()`, lines 87-114 before the patches, never sets it). The upstream sysfs file
  `pm_metrics` then appears (`amdgpu_pm.c` lines 1703-1730, 2538; read under `adev->pm.mutex`,
  `amdgpu_dpm.c` lines 1480-1495). `BUILD_BUG_ON(sizeof(SmuMetrics_t) != 244)` pins the layout
  `tools/pm_metrics_read.py` parses (`smu11_driver_if_cyan_skillfish.h` lines 39-77).
- **`0002-drm-amd-pm-cyan_skillfish-debugfs-gfxclk-messages.patch`**: a new
  `SMU_MSG_QueryGfxclk` at the end of `SMU_MESSAGE_TYPES` (`inc/smu_types.h`; no other value
  moves), and in `cyan_skillfish_message_map` `QueryGfxclk` -> `PPSMC_MSG_QueryGfxclk` (0xF) and
  the existing `GetGfxclkFrequency` -> `PPSMC_MSG_GetGfxFrequency` (0x37)
  (`inc/pmfw_if/smu_v11_8_ppsmc.h` lines 47, 68; Van Gogh's mapping form, `vangogh_ppt.c` line
  100). Two read-only debugfs files (mode 0444) in the DRM device's debugfs directory
  (`/sys/kernel/debug/dri/<PCI address>/`, also reached through the symlinks `dri/0` and `dri/128`, `drm_debugfs.c` lines 401-443), one message each: `amdgpu_smu_gfxclk_freq` sends
  `GetGfxclkFrequency` (0x37) and prints `GetGfxFrequency 0x%08x ret %d`;
  `amdgpu_smu_gfxclk_query` sends `QueryGfxclk` (0x0F) and prints `QueryGfxclk 0x%08x ret %d`.
  Each read sends exactly its one message, argument 0, and prints the raw answer and the send's
  status on one line (one shared helper, `cyan_skillfish_msg_show()`, takes the message). One
  file per message so that each first send is a run of its own (`sdk/PROPOSAL-power-telemetry.md`
  To decide 4; option R0-A of `research/bc250-power-telemetry-reading.md` section 3, approved
  2026-11-27); an earlier form, one file `amdgpu_smu_gfxclk` sending 0x0F then 0x37 on each
  read, could not do that. No existing reading changes. Both are created from `amdgpu_smu_stb_debug_fs_init()`
  (`amdgpu_smu.c` line 4084, swsmu's one debugfs entry, reached from `amdgpu_debugfs_pm_init()`
  only with DPM enabled, `amdgpu_pm.c` lines 5028-5046) when the MP1 version is 11.0.8, the test
  `smu_set_funcs()` uses to pick this chip (`amdgpu_smu.c` lines 750-751). The read takes the
  locks the pm readers take: the device-state test and runtime-PM reference of
  `amdgpu_pm_get_access()` (`amdgpu_pm.c` lines 110-140, 176-180; static there, so repeated),
  then `adev->pm.mutex` around the send as every `amdgpu_dpm_*` reader does;
  `smu_cmn_send_smc_msg_with_param()` takes `smu->message_lock` itself (`smu_cmn.c` lines
  421-490). The files are for S6's judgement only: a later patch either turns 0x37 into
  `pp_dpm_sclk`'s reading and removes the files, or the files go.
- **`0003-drm-amdgpu-vm-unmap-explicit-sync-param.patch`**: the module parameter
  `amdgpu.vm_unmap_explicit_sync` (int, 0444, default 0 = upstream) in `amdgpu_drv.c`, its
  `extern` in `amdgpu.h`. With 1, `amdgpu_vm_clear_freed()` (`amdgpu_vm.c` lines 1567-1577)
  syncs to the root page directory's reservation with `AMDGPU_SYNC_EXPLICIT` instead of
  `AMDGPU_SYNC_EQ_OWNER`: it still waits for moves (owner `AMDGPU_FENCE_OWNER_UNDEFINED`) and no
  longer for the VM's own submissions, nor for other amdgpu devices' fences
  (`amdgpu_sync_test_fence()`, `amdgpu_sync.c` lines 182-229). The parameter is global: a BO a
  running job uses without listing it keeps no fence of the clear, and a late access is a VM
  fault or a stale access (no TLB flush fence on a graphics VM); Ariel's BOs are always valid or
  listed, and its flexible ranges are quarantined (sdk/PROPOSAL-vm-unmap-sync/proposal.md). The default mode made a cycle on the board (2026-12-01, `system/vm_unmap_probe`,
  stock image: unmap + map HELD): a graphics job waits on a compute label, the compute job is
  held behind the next map's page-table update, that update waits behind the clear, the clear
  waits for the graphics job. The image sets it to 1 on the built-in command line
  (`os/kernel/arielos.fragment`, option 2A).
- **`0004-drm-amd-pm-cyan_skillfish-clock-policy-observe.patch`**: the clock policy's counter
  reader, observe only, **no clock write and no SMU message** (step 1 of the proposal; the design's
  section 3; since 2026-12-11 amendment 5, option 8B, `research/bc250-power-policy/step1-amendment-5.md`).
  A new `smu11/cyan_skillfish_policy.c` (in `smu11/Makefile`), called from 0002's
  `cyan_skillfish_debugfs_init()`, adds two debugfs files beside 0002's:
  `amdgpu_smu_clock_policy` (0600; read: the mode and the status block; write `fixed`, `observe`,
  `observe-control`, `probe-gfx`; `policy`, `probe`, `probe-kiq`, `probe-kiq-event`,
  `observe-event`, `probe-cp` and anything else -EINVAL; `observe*` and `probe-gfx` only from
  `fixed`, else -EBUSY) and `amdgpu_smu_clock_policy_samples` (0400; one line per record:
  `seq t0_ns t_seq_ns flags valu lds exp req count idx cp_s cp_e`, `-` for the five deltas when the
  record has none, `idx` the CP's copy of `GRBM_GFX_INDEX` as `0x%08x`, `cp_s cp_e` the CP
  timestamps in ticks, 0 when none; flags `0x%02x`, bit 0-9 = sel, cntl, idx, reset, stall, late,
  skip, gfx, cp, wait). The format of every status line is in the patch's commit message. At boot
  nothing runs: one static struct, no work queued, no register written, nothing printed.
  - **The entry.** One `drm_sched` entity on `gfx_ring[0]` per session (`NORMAL`; ended with
    `drm_sched_entity_fini()` at `fixed`, the probe's end, a refused entry, suspend, hardware fini
    and reboot: fini kills a queued job and never waits for a stopped scheduler). Through it the
    **entry IB**: S7's begin span `pc_emit_begin()` (`tests/perf/pc_regs.h`, all blocks, clock
    inhibit) packet for packet, 65 dwords padded to 72 with header-only NOPs, submitted as
    `amdgpu_gfx_run_cleaner_shader_job()` does (`amdgpu_gfx.c` 1472-1522:
    `amdgpu_job_alloc_with_ib()`, `amdgpu_job_submit()`; trace id
    `AMDGPU_KERNEL_JOB_ID_CLOCK_POLICY` in `amdgpu_job.h`) and waited for 1000 ms with no device
    lock. Then the read-side trylock of `reset_domain->sem` and `grbm_idx_mutex`, the select
    read-back (its compared mask; -EIO and the end span if a `PERF_SEL` differs), the locks
    released, the entry sample. A failure prints `clock policy: ib <errno>` (status `ib <rc> <ns>`).
  - **Every sample is one kernel IB on the GFX ring** (8B). `gs`: S7's sample span
    `pc_emit_sample()` (all blocks, 2 SEs, 16 GL2C) word for word, 106 packets, 569 dwords
    (timestamp, `EVENT_WRITE PERFCOUNTER_SAMPLE`, `CP_PERFMON_CNTL` = 0x401 with
    `RESET_FILTER_CAM`, 20 index writes, 82 counter copies, timestamp), then step 1b's 25 register
    reads (`COPY_DATA SRC_SEL` 0) under 20 index writes, 210 dwords: 779, padded to 784 with
    `ring->funcs->nop`; `gr` (the probe's reads) lacks the event and the 0x401: 774, 776. The copies
    land in a 194-dword slot (0-1 `cp_s`, 2-3 `cp_e`, 4 + 2v S7's value v, 168-192 the register
    words, 193 a pad; amendment 3's 71 words are a view of it) of a **two-page** GTT buffer
    (`amdgpu_bo_create_kernel()`, six slots, 4656 bytes; made at an entry before any lock, freed at
    `fixed` once no IB is outstanding). The CPU fills dwords 0-192 with 0xFFFFFFFF before each IB
    (a dword left gives `cp`). The period's `gs` is built once per entry and checked by a kernel
    port of `pc_ib_check()` whose one extension takes `SRC_SEL` 0 from the seven listed registers
    and whose second takes a `COPY_DATA` destination only inside the buffer, a qword for a 64-bit
    copy (a VMID-0 IB has no VM to bound it); three selftest controls (the first read moved to
    `GL2C_PERFCOUNTER0_SELECT`, GRBM COUNT's copy moved to an odd dword, then past the buffer's
    end) must be refused, else the entry is (`clock policy: gfx -22 (<reason>)`). The status prints
    it: `gfx ib <n> <words>`.
  - **The period** (10 ms, `system_freezable_wq`, no device lock, no MMIO): at most one IB
    outstanding, with a runtime-PM reference and GFXOFF held from submit to harvest; a signalled one
    is harvested (the first deltas start from the entry sample's counts; a late sample is used,
    `late` = over 100 ms between fence signals, no longer suppressing the delta); one not signalled
    gives `wait`, or at 1000 ms `gfx` -110 and nothing more submitted; otherwise one `gs`, waited
    for at most 2 ms (`msecs_to_jiffies(2)`), harvested or left for a later period. A fence error or
    a changed `adev->gpu_reset_counter` stops the session (`skip` until `fixed`). `t_seq` = submit
    to `dma_fence_timestamp()`. Status line `gfx gs <n> <errors> <ns_min> <ns_max> <last_rc>`; a
    failed IB prints `clock policy: gfx <errno>` once. `fixed` cancels the work, ends the entity and
    writes the end span by MMIO once no IB is outstanding (-EBUSY while one is; the next `fixed`
    writes it).
  - **`probe-gfx`**: the entry, the entry `gs`, 20 ms, R1 `gr`, 20 ms, R2 `gr`, R3 `gs`, 20 ms,
    R4 `gr`, R5 `gs`, the CPU read-backs, the exit; each IB waited for at most 1000 ms with no
    lock; after each R the CPU's six MMIO words under the locks, released before the next IB. Lines
    `probe cp <name> kind <gs|gr> rc ns cp_s cp_e left` + six words; R5's 71-word read set.
  - **Teardown:** `smu_suspend()` and `smu_hw_fini()` call `cyan_skillfish_policy_stop()` (work
    cancelled, entity ended, mode `fixed`, no register written); `smu_sw_fini()` calls
    `cyan_skillfish_policy_fini()` (an outstanding IB's references dropped, the ring and buffer
    freed, the files unbound). A reboot notifier, registered at the first entry, does the same before
    `device_shutdown()` (`amdgpu_pci_shutdown()` suspends GFX before the SMU without setting
    `in_suspend`, `amdgpu_drv.c` 2576-2597). Known limit: on a driver unbind, a period's work
    can still run between GFX's `hw_fini` and `smu_hw_fini()`, a small window (the reboot path is
    covered by the notifier). Never written: the clock, any SMU message, any packet
    but the entry IB's and the sample IBs', anything on the KIQ, a `PERFMON_STATE` STOP, a
    `PERFCOUNTER_STOP` event, `CONTEXT_CONTROL` in an IB (the kernel frames each job as usual),
    `COMPUTE_PERFCOUNT_ENABLE`, `SPI_CONFIG_CNTL`, `CP_GFX_INDEX_MUTEX`. Registers, fields and events
    from `gc_10_1_0_offset.h`, `gc_10_1_0_sh_mask.h`, `navi10_enum.h`, packets from `nvd.h`;
    `BUILD_BUG_ON` pins the offsets, words, sizes, slot layout, buffer and flag bits. The board
    plan is `tests/plans/perf-policy.tests`, its wrapper `tests/perf/policy_case.sh`.
- **`0005-drm-amdgpu-gfx10-cyan_skillfish-wgp-count.patch`**: the module parameter
  `amdgpu.ariel_wgp_mask` (charp, 0444, default empty = no register access) for the power track's
  S11 (`research/bc250-cu-count/proposal.md`, option 1A): four hex masks `m0,m1,m2,m3` for SE0.SA0,
  SE0.SA1, SE1.SA0, SE1.SA1, bit w = WGP w = CUs 2w and 2w + 1, any pattern in 0x01-0x1f
  (non-consecutive, factory WGPs off: the user chooses which WGPs, the author's decision
  2026-12-12; titles choose only a count). Refused with one warning and no write: a parse error,
  not four masks, a mask above 0x1f or of 0 (an empty SA is untested), masks with no WGP in common
  (the always-on mask would be 0), a layout other than 2 SE x 2 SA x 10 CU. GC 10.1.3 only, not under SR-IOV. `0x1f,0x0f,0x1f,0x0f` = 36 CUs (CC 0xffe00000 /
  0xfff00000, SPI 0x1f / 0x0f, AON 0x0f). Two steps in every `hw_init()` (boot, resume, full GPU
  reset), because an SPI write before `rlc_resume()` reads back 0xffff (board, 2026-12-12).
  **Step 1**, in `gfx_v10_0_constants_init()` just before `gfx_v10_0_get_cu_info()` (`gfx_v10_0.c`
  lines 5347-5348): per SA under `grbm_idx_mutex` `CC_GC_SHADER_ARRAY_CONFIG` `INACTIVE_WGPS` =
  `0xffff & ~mask`, then once at broadcast `RLC_PG_ALWAYS_ON_WGP_MASK` = the AND of the masks
  (banking unknown); SPI and `RLC_MAX_PG_WGP` only read. The first step 1 of a device keeps the
  registers read before any write as the fused values (never cleared, the only restore target; a
  later init that finds the written state logs so). A CC or AON read-back unequal to the value
  written: a warning, "did not stick", both back to the fused values. **Step 2**, at the end of
  `hw_init()` after `rlc_resume()` and `cp_resume()`, only when step 1 stuck:
  `SPI_PG_ENABLE_STATIC_WGP_MASK` `WGP_MASK` = mask per SA if the RLC left another value,
  everything read back; on any difference CC and AON go back to the fused values, SPI to the RLC's
  value, and `gfx_v10_0_get_cu_info()` runs again (safe: it takes the mutex itself, rewrites every
  field it fills, nothing between the calls reads `cu_info`). Every step logs one `dev_info` line
  per register, before -> after for the 4 SAs, the parsed masks and the `active_cu_number`. Not
  written: `GC_USER`, `RLC_MAX_PG_WGP`, `GCRD_SA_TARGETS_DISABLE`, `UTCL1_UTCL0_INVREQ_DISABLE`.
  Board, 2026-12-12: the count form (`RLC_MAX_PG_WGP` = 18) booted twice at 36, `active_cu_number
  36`, `wgp_health` 18 WGPs 0 wrong at 1000 and 2000 MHz; the mask form that wrote
  `RLC_MAX_PG_WGP` (16) reached 32 CUs with three 32-CU masks, then the first `RequestGfxclk` hung
  the SMU until a power cycle. This form writes the registers the community live tool writes
  (SPI and the AON mask, `RLC_MAX_PG_WGP` untouched; facts only), with two values of its own: the
  AON mask is the AND of the masks, not the tool's OR (proven only at 40 CUs, where they are equal),
  because the stock AON 0x3 sits inside every SA's active set and `vangogh_ppt.c` lines 2240-2250
  read it as one per-SA pattern counted once per SA; and CC = `0xffff & ~mask` where the tool
  writes 0, because `cu_info` is built from CC. Stock values and header lines are in the
  commit message. Enabled by `amdgpu.ariel_wgp_mask=0x1f,0x0f,0x1f,0x0f` on the command line
  (batch images), or since `sdk/PROPOSAL-cu-map-boot.md` amendment 1 by the bring-up's
  `modprobe amdgpu ariel_wgp_mask=...` from the user's map file (amdgpu a module,
  [boot-system.md](../boot-system.md), "amdgpu loaded by the bring-up"); main's command line does
  not carry it.
- **`0006-efi-x86-stub-ariel-bootpart.patch`**: the booted partition for the live and installed
  modes (`sdk/PROPOSAL-ssd-install.md`, "Which disk is the system", step 1; approved 2026-12-16).
  `ariel_add_bootpart()` in `drivers/firmware/efi/libstub/x86-stub.c`, called from
  `efi_allocate_bootparams()` (the PE entry: the firmware loading `BOOTX64.EFI` itself) right
  after `efi_convert_cmdline()`: it opens `EFI_DEVICE_PATH_PROTOCOL` on the loaded image's
  `DeviceHandle`, walks at most 64 nodes to the end node, keeps the last Hard Drive media node
  (type 4, sub-type 1; layout UEFI 2.10 section 10.3.5.1, length 42) with partition format 0x02
  (GPT) and signature type 0x02 (GUID), and appends ` ariel.bootpart=<GUID>`, printed as blkid
  prints PARTUUID (first three fields byte-swapped from the GPT's little-endian layout, lower
  case). The x86 setup code appends the boot loader's line to the built-in `CONFIG_CMDLINE`
  (`arch/x86/kernel/setup.c` lines 919-924, no `CMDLINE_OVERRIDE`), so `/proc/cmdline` carries it;
  a dotted parameter no module owns is not passed to init (`init/main.c` lines 532-534). No device
  path, no GPT node, a node shorter than its header, no pool memory, `CMDLINE_OVERRIDE`, or a
  line that with the built-in `CONFIG_CMDLINE` and its space would pass `COMMAND_LINE_SIZE`
  (2048, where `setup_arch()` cuts the joined line; the first form of 0006 counted only its own
  line, found by the step's review):
  the line is left as it was, with one `efi_warn`, and user space takes its fallback rule. The
  handover entry (a boot loader's `boot_params`) is not touched. Judged by the offline boot test,
  judgement 22 (`os/image/qemu-test.sh`): boot 1's value equals the ESP's PARTUUID in the guest
  and in the image's GPT (`os/image/part-guid.py`); control: a copy whose ESP GUID was rewritten
  boots with that GUID. Not judged: the board's AMI firmware (step 10, case B0), a USB disk with
  an MBR table (no GPT node: the fallback).
- **`0007-drm-amdgpu-gmc10-cyan_skillfish-ps5-apertures.patch`**: the PS5's flat LDS (shared)
  and private apertures (`sdk/PROPOSAL-ps5-apertures.md`, option A, approved 2026-12-23). The
  module parameter `amdgpu.ariel_ps5_apertures` (int, 0444, default 0). With 1, on GC 10.1.3 only
  and not under SR-IOV, `gmc_v10_0_early_init()` sets `shared_aperture_start` 0x8000000000000000
  and `private_aperture_start` 0x7000000000000000 (upstream: 0x2000... and 0x1000...), the ends
  start + 4 GiB - 1 as before, and logs one `dev_info` line, `ariel_ps5_apertures: shared aperture
  0x8000000000000000, private aperture 0x7000000000000000, 4 GiB each`. `gfx_v10_0_constants_init()`
  writes `SH_MEM_BASES` of every graphics VMID from these fields at each hardware init (boot,
  resume, full reset); nothing else reads them on GC 10. Not on the kernel command line: the
  bring-up passes it at amdgpu's load, an `options amdgpu ariel_ps5_apertures=1` line in
  `/etc/modprobe.d`, left out when the data partition holds
  `/system_data/priv/arielos/ps5-apertures-off` (the rollback, no new image;
  [boot-system.md](../boot-system.md), "amdgpu loaded by the bring-up"). Judged on
  the board 2026-12-24 (image 0.1.0-dev at the 2026-12-24 commit), by `tests/plans/compute-ldsaperture.tests`:
  the `dev_info` line in dmesg, the GPU reads the new bases, the flat store that hung before lands in
  LDS (64 of 64), and the run told to expect Linux's values is refused with exit 3
  (`20261224-131402-compute-ldsaperture`, `20261224-131426-compute-ldsaperture`). Still to be judged
  on the board: the rollback file, a store into the private aperture, the bases after a queue reset
  (the proposal's checks 2, 3 and 4).
  Proof, 2026-12-23, offline, on the title-f build volume: `os/build.sh kernel` saw the changed
  patch set (`kernel: clean`), extracted the tree, applied 0001-0007 with Buildroot's flags (no
  fuzz; `patch-state: 7 patch(es) applied`) and built it, 0 compiler warnings in the log, 284 s;
  `amdgpu.ko` carries `parm=ariel_ps5_apertures` (int) and the `dev_info` string. `os/build.sh
  build` and `os/build.sh test` then passed (QEMU has no AMD device: the parameter is judged, the
  register write is not; the board run above judges it).

Proof, 2026-11-27, offline: both patches applied with Buildroot's flags (dry run first) to a copy
of the image's built tree in a scratch volume, then `make drivers/gpu/drm/amd/amdgpu/` with
Buildroot's flags (the image's cross gcc 13.4.0, `KCFLAGS=-Wno-attribute-alias`, the tree's own
`.config`: `CONFIG_DRM_AMDGPU=y`, `CONFIG_DEBUG_FS=y`, `CONFIG_WERROR=y`): exit 0, no warning;
29 objects rebuilt (`smu_types.h` reaches every swsmu chip). Control: `uint32_t Accnt;` removed
from the copy's `SmuMetrics_t`, the same build fails, `cyan_skillfish_ppt.c:455: ...
BUILD_BUG_ON failed: sizeof(SmuMetrics_t) != 244`; restored, it builds again. `checkpatch.pl
--strict --no-tree`: per patch 1 error, `Missing Signed-off-by` (the patches carry none), 0
warnings, 4 and 5 checks, all the file's own style (`uint32_t`, CamelCase
message and type names, `extern` in the header). `vmlinux` was not linked in the copy (the scratch tree's
host tools did not relink there); the image build links it.

Proof of the split 0002, 2026-11-27, offline: a pristine tree (`linux-6.18.62.tar.xz` from the
`ariel-os-dl` volume, the built tree's `.config` copied, the build volume mounted read only) in a
scratch volume; a dry run of each patch on the pristine tree (0002's last hunk at offset -39
there, 0001 not yet in), then 0001 and 0002 applied in order with Buildroot's flags, no offset or
fuzz. `make -j8 ... drivers/gpu/drm/amd/amdgpu/` with the same flags (the image's
`host/bin` cross gcc, `KCFLAGS=-Wno-attribute-alias`, `CONFIG_WERROR=y`): exit 0, no warning, 798
objects compiled under `drivers/gpu/drm/amd/` (a fresh tree). `nm` of `cyan_skillfish_ppt.o`:
`T cyan_skillfish_debugfs_init`, `t cyan_skillfish_msg_show`, `t cyan_skillfish_gfxclk_freq_show`
/ `_open`, `t cyan_skillfish_gfxclk_query_show` / `_open`, `r` `..._freq_fops` / `..._query_fops`
(and 0001's `t cyan_skillfish_get_pm_metrics`); `amdgpu_smu.o` has `U
cyan_skillfish_debugfs_init`; the object's strings hold `amdgpu_smu_gfxclk_freq`,
`amdgpu_smu_gfxclk_query` and `%s 0x%08x ret %d`. `checkpatch.pl --strict --no-tree`: 0001
`total: 1 errors, 0 warnings, 4 checks, 51 lines checked`, 0002 `total: 1 errors, 0 warnings, 5
checks, 114 lines checked`; the error is `Missing Signed-off-by`, the checks the same kinds as
above (0002's five: CamelCase `GetSystemMetricsTable`, `QueryGfxclk` and `GetGfxclkFrequency`, `extern` in the header, `uint32_t`). 0002 changed, so the patch set's fingerprint changes and the next `build` cleans and
rebuilds the kernel (below); seen 2026-11-27: `kernel: clean: the kernel's patch set changed (tree
6dae19b433bb, patches a0d6c347cbfd)`, both patches applied, `arielos-0.4-dev` built. Not run on
the board yet.

Proof of 0004, offline, as 0002's: a fresh pristine tree from the `ariel-os-dl` tarball in a
scratch volume (the `ariel-os-builder` image, which has `patch`; the build volume mounted read
only, its `.config` copied: `CONFIG_DRM_AMDGPU=y`, `CONFIG_DEBUG_FS=y`, `CONFIG_WERROR=y`,
`CONFIG_PREEMPT_RT=y`, `CONFIG_HZ=1000`); each patch dry run then applied in order with
Buildroot's flags, no offset or fuzz (0004 alone needs 0002's `cyan_skillfish_debugfs_init()`);
`make -j8 ... drivers/gpu/drm/amd/amdgpu/` with the image's `host/bin` cross gcc 13.4.0,
`KCFLAGS=-Wno-attribute-alias` (`HOSTCC` given the build volume's `host/include` and `host/lib`
for objtool); then the four touched objects (`cyan_skillfish_policy.o`, `amdgpu_smu.o`,
`cyan_skillfish_ppt.o`, `amdgpu_job.o`, named through `drivers/gpu/drm/amd/amdgpu/../pm/...`)
again with `W=1`; controls change one pin or value, rebuild, restore. Revisions 2026-12-09 to
2026-12-10 (the first form, amendments 1-4) each passed it: rc 0, 799-826 `CC`, 0 warnings, `W=1`
0 warnings, every control rc 2, checkpatch `1 errors, 1 warnings, 7-17 checks`. **Amendment 5,
2026-12-11** (scratch volumes `ariel-power-0004s` and `-0004t`, removed): 0001-0004 dry run and
apply rc 0, no offset or fuzz; the amdgpu build rc 0, 826 `CC`, 0 warnings; `W=1` on the four
objects rc 0, 0 warnings. Controls, each rc 2 with its `BUILD_BUG_ON failed`: `gs` pinned at 780
dwords; the buffer one page (`CSP_NSLOT * CSP_SLOT_DW * sizeof(u32) > CSP_BUF_SIZE`); the values
at odd dwords (`CSP_SL_VAL(v)` 5 + 2v) and a 195-dword stride (the slot pins); `wait` before `cp`
(`FI_CP != 8`); 19 index writes in S7's span (`CSP_S7_N_IDX != 20`); the SAMPLE word expected
0x1c; restored, rc 0, 0 warnings. The words, in user space (the file's builders and check compiled
against the same kernel headers, the period's slot at `pc_sample`'s fake address): `gs`'s first 569
dwords equal `pc_sample --period-ms 10 --samples 1 --check-only --se 2 --gl2c 16 --dump`'s sample
IB word for word, addresses included; the 210 reads equal an independent rebuild from the
amendment's list; the pad is 5 header-only NOPs (S7 pads with one NOP packet, `ariel_pm4_pad()`);
`gr` equals `gs` without dwords 6-10; the entry IB's 65 dwords equal `pc_sample`'s begin IB; the
check takes `gs`, `gr` and the begin IB and refuses the selftest's off-list read (dword 569), a
`CONTEXT_CONTROL` header, an index not left at broadcast and a `SET_UCONFIG_REG` of a counter.
checkpatch `--strict --no-tree`: `total: 1 errors, 1 warnings, 31 checks, 2768 lines checked`,
the same kinds (Signed-off-by, MAINTAINERS, 28 CamelCase `mm*` names, the header's three
`extern`s). The review's fixes, 2026-12-11 (volumes `-0004u`, `-0004v`, removed): the check's
destination rule and the first deltas from the entry sample; the same proof, rc 0, 826 `CC`, 0
warnings, `W=1` 0, checkpatch `1 errors, 1 warnings, 31 checks`; a new control, the selftest's
destination word pinned at 18 moved to 17, rc 2; in user space the check refuses GRBM COUNT's copy
on an odd dword, past the buffer's end and below its start, and takes a 32-bit copy one dword on.
Not built into an image and not run on the board yet: the image needs `os/build.sh
build` (the patch set's fingerprint changes, so the kernel is cleaned and rebuilt) and
`os/build.sh test` before a board batch.

Proof of 0005, offline, as 0004's, last run 2026-12-12 on the AON-as-AND form (scratch volume
`ariel-power-0005i`, removed; earlier forms `-0005a` to `-0005h`): 0001-0005 applied in order to
a fresh tree with Buildroot's flags, rc 0, no offset or fuzz; `make -j8 ...
drivers/gpu/drm/amd/amdgpu/` rc 0, 826 `CC`, 0 warnings; `W=1` on `gfx_v10_0.o` and
`amdgpu_drv.o` 0 warnings; `amdgpu_drv.o` carries `amdgpu.parm=ariel_wgp_mask`. checkpatch
`--strict --no-tree`: `total: 1 errors, 0 warnings, 4 checks, 374 lines checked`
(Signed-off-by; CamelCase `mm*` names). The parser, extracted verbatim from the patched file
and compiled on the host with `kstrtou32` / `strchrnul` shims after `lib/kstrtox.c`, passes 27
cases (good strings with their CU count and AON: 36 / 0x0f, 40 / 0x1f, 24, 32 / 0x05, no `0x`,
upper case, a trailing newline; refused: no WGP in common (three cases), three or five masks,
empty tokens, a bad digit, a space, a `;`, `0x` alone, `-1`, an 11+ character token, a 33-bit
value, 0x20, 0xff, a zero mask); controls: the parser with its "more than four" test removed fails
the five-mask case, and the AON taken as the OR fails eight cases. An earlier form's `BUILD_BUG_ON` control (the 36 layout
macro changed) stopped the build, rc 2. Not built into an image and not run on the board yet in
the AON form.

Buildroot patches a package only when it extracts it (`package/pkg-generic.mk` lines 233-244,
`.stamp_patched`) and never notices a changed patch set: the shared build tree, extracted
2026-11-10, has an empty `.applied_patches_list` beside 0001/0002 (read 2026-11-27). So
`build.sh kernel` / `build` (and `build.ps1`, which runs them through Git Bash) compare, before
the kernel build, a fingerprint of the patch set with the one stored in the tree
(`os/kernel/patch-state.sh`): sha256 over the kernel version and, in `LC_ALL=C` name order, each
`*.patch` file's name and SHA256. That is Buildroot's selection: `apply-patches.sh $(@D) $(dir)
\*.patch` (`pkg-generic.mk` line 240) on `patches/linux`, or `patches/linux/<version>` when it
exists (`package/pkg-utils.mk` lines 163-170), listed by `ls -d` under `LC_COLLATE=C`
(`support/scripts/apply-patches.sh` lines 52, 144); `linux.hash` beside them is not a patch. A
`series` file (line 133) or a version folder is refused, the fingerprint would not see it. A
tree whose fingerprint differs, or that has none (the case of the tree above, once), prints
`kernel: clean: ...` and runs `make -C /build/arielos linux-dirclean`; the build then extracts,
patches and builds the kernel from the start. As soon as the tree is patched (`make linux-patch`,
before the kernel's compile and the rest of the build), the tree's
`.applied_patches_list` (one `${path}/${patch}` line per patch applied, `apply-patches.sh` line
118) must name exactly the patch dir's files, by name and in order, or the build fails; only then
is the fingerprint taken before the build written to `<linux dir>/.ariel-patches.sha256`
(refused, nothing written, if the patch dir changed during the build). The same check and record
run again after the whole build, before the copy to `os/out/`; a failed check leaves the
unverified kernel and raw image in the build volume, where `os/build.sh test` would read them.
Until 2026-12-17 the record ran only at the end, so a build failing after the kernel (rootfs,
genimage, post-image) left no fingerprint and the next build cleaned and rebuilt the kernel
(~600 s; five times on 2026-12-16). `selftest` check 23 (`os/kernel/early-record-test.sh`) runs
`build`'s own steps on a fake output tree whose full build fails after the kernel: the next
decision keeps the tree; control: the early record removed, the tree is cleaned. **Seen on the shared tree, 2026-11-27:**
the first `build` printed `kernel: clean: ... has no .ariel-patches.sha256` and ran
`linux-dirclean` (that try then stopped on an unreadable `system/test_videoout.log`, unrelated);
the next `build` extracted, applied 0001 and 0002, linked the kernel, passed the applied-list
check (`patch-state: 2 patch(es) applied`) and wrote the fingerprint (`arielos-0.4-dev`);
`os/build.sh test` then passed with 0 failures. `selftest` check 7c reads the
real tree's list; check 20 (`os/kernel/patch-state-test.sh`, fake trees) holds the decision and
its controls: an extra, changed, renamed or removed patch, no fingerprint and another kernel
version clean the tree; an applied list missing a name, with an extra one, in another order or
empty fails; a patch changed during the build makes `record` refuse and write nothing. The kernel headers of the toolchain (`linux-headers`) take the same patch dir
(`package/linux-headers/linux-headers.mk` lines 83-102) and are not cleaned: 0001-0004
touch no UAPI header. The QEMU test has no amdgpu, so none of the debugfs files exists there
(`sdk/PROPOSAL-power-telemetry.md` step 3).
