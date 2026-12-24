# Proposal: the PS5's flat LDS and private apertures for a title's VM (2026-12-23)

Status: **Approved by the author 2026-12-23: option A, module parameter.** The goal was set the
same day: the fix ships in 0.1.0, because it enables ray tracing for title F. The decisions are
recorded under "To decide". The implementation is a kernel patch in `os/` and a test, written on
`title-f` after `main` of 2026-12-23 was merged; `main` builds and installs the image.
**On the board since 2026-12-24** (image 0.1.0-dev at the 2026-12-24 commit): check 2 passed but for its
rollback part, and title F ran with ray tracing on; titles A, B, D and E ran too ("Results of 2026-12-24",
below). Open: the
rollback on the board, check 3, check 4, and check 5 as planned.

This is not a change to a title-facing SDK call. It is a proposal because it changes the GPU's
address layout for every process on the board.

## What is needed

Title F's ray-tracing shader hard-codes the PS5's flat apertures. It pushes its BVH traversal
stack with `flat_store_dword` to an address whose high dword is `0x80000000` (LDS) and pops it
with `ds_read_b32`. The overflow goes to an address with high dword `0x70000000` (private memory).
Linux programs other apertures, so on our board the push is not an LDS access. The wave hangs,
and that is the title's GPU hang with ray tracing on.

## Facts (with sources)

K = the board's kernel source: Linux 6.18.62 with Ariel's patches 0001-0006. Read from the
`ariel-os-build` volume, `build/linux-6.18.62`, and `.applied_patches_list` lists
0001-0006. The line numbers are that tree's. They differ from upstream master's (for example
`gmc_v10_0.c`, which no Ariel patch touches): that is the drift between 6.18.62 and master, not
patch 0005. `lds_aperture_test.c` names the functions and cites no line numbers. M = Mesa 26.2.6 (`/opt/src/mesa-26.2.6`, image
`ariel-mesa:26.2.6-f44`). B = this board. C = Ariel's code at the 2026-12-18 commit (title-f).

### The kernel and where the bases are set

| Fact | Source |
|---|---|
| The image's kernel is 6.18.62 with patches 0001-0006 | `os/br2-external/configs/arielos_defconfig:18`; `os/br2-external/patches/linux/*.patch`; `os/kernel/patch-state.sh` |
| `amdgpu` is a module; KFD is not built (`# CONFIG_HSA_AMD is not set`) | `os/kernel/arielos.fragment:80`; K `.config:3418` |
| The image has libdrm, and no Mesa or LLVM runtime | `os/br2-external/configs/arielos_defconfig:73-74` (no `MESA3D` or `LLVM` line) |
| The aperture starts: shared `0x2000000000000000`, private `0x1000000000000000`, each 4 GiB | K `gmc_v10_0.c:638-643` (`gmc_v10_0_early_init`) |
| The only reader of these values is `gfx_v10_0_constants_init()`. Under `srbm_mutex`, for each gfxhub VMID `i` in `[0, num_ids)` it selects the VMID (`nv_grbm_select(adev,0,0,0,i)`), writes `SH_MEM_CONFIG = DEFAULT_SH_MEM_CONFIG`, and for `i != 0` writes `SH_MEM_BASES` with `PRIVATE_BASE = private_aperture_start >> 48` and `SHARED_BASE = shared_aperture_start >> 48` | K `gfx_v10_0.c:5678-5694`; for GC 10, grep of `shared_aperture`/`private_aperture` in `amdgpu/` and `amdkfd/` finds only `gmc_v10_0.c` and these lines (the other GC versions' `gmc_v*`/`gfx_v*` files and KFD's own code also read them; none of them runs on GC 10.1.3) |
| `num_ids` of the gfxhub is `first_kfd_vmid` = 8, so graphics VMIDs are 1-7 | K `amdgpu_ids.c:609-618`, `gmc_v10_0.c:895` |
| VMIDs 8-15 (KFD) get `SH_MEM_BASES = 0x6000 \| 0x6000 << 16` and the same `SH_MEM_CONFIG` | K `gfx_v10_0.c:5172`, `:5197-5217` |
| KFD's own per-process apertures on GFX9+ are LDS `1 << 48` and scratch `2 << 48`, sent per process. Not built here | K `kfd_flat_memory.c:295-306`, `:343-358`; `kfd_device_queue_manager_v10.c:51-57` |
| `SH_MEM_BASES` (0x10aa, `BASE_IDX` 0): `PRIVATE_BASE` [15:0], `SHARED_BASE` [31:16] | K `gc/gc_10_1_0_offset.h:2445-2446`; `gc/gc_10_1_0_sh_mask.h:7778-7781` (the headers `gfx_v10_0.c:35-36` includes) |
| Its byte address on GC 10.1.3: GC segment 0 base 0x1260, so (0x1260 + 0x10aa) * 4 = 0x8C28, inside the config range 0x8000-0xB000 | K `include/cyan_skillfish_ip_offset.h:315`; M `common/sid.h:15-16` (`SI_CONFIG_REG_OFFSET`, `_END`) |
| `SH_MEM_CONFIG` (0x10ad): `ADDRESS_MODE` [0], `ALIGNMENT_MODE` [3:2], `DEFAULT_MTYPE` [6:4], `RETRY_MODE` [13:12], `INITIAL_INST_PREFETCH` [15:14], `NO_PREFETCH_ACROSS_PAGE` [16], `ILLEGAL_INST_CHECK_DISABLE` [17], `ICACHE_USE_GL1` [18] | K `gc/gc_10_1_0_sh_mask.h:7807-7822` |
| Linux's `SH_MEM_CONFIG`: `ADDRESS_MODE_64` (0), `ALIGNMENT_MODE_UNALIGNED` (3), `RETRY_MODE_ALL` (0), `INITIAL_INST_PREFETCH` 3 | K `gfx_v10_0.c:3668-3672`; `include/navi10_enum.h:13679`, `:13688`, `:13701` |
| `constants_init()` runs from `gfx_v10_0_hw_init()`, at boot, on resume, and on every full GPU reset (hw_init again) | K `gfx_v10_0.c:7801`, `:7828`, `:7904-7906` |
| A per-job switch writes only the GDS, GWS and OA registers of the job's VMID (`WRITE_DATA` from the ring). `SH_MEM_*` is not written per job | K `gfx_v10_0.c:8090-8118` |
| A queue reset goes through the KIQ and does not write `SH_MEM_*`. The gfx queue's (`reset_kgq`) writes `CP_VMID_RESET` with the job's VMID; the compute queue's (`reset_kcq`) unmaps the queue with `kiq_unmap_queues(..., RESET_QUEUES)` and does not touch `CP_VMID_RESET`. Whether either clears `SH_MEM_BASES` is not documented | K `gfx_v10_0.c:9838`, `:9864-9876` (kgq); `:9905`, `:9925-9926` (kcq) |
| gfx10 has no `soft_recovery` ring function, so a timed-out job goes straight to the per-queue reset (enabled unless SR-IOV or `debug_disable_gpu_ring_reset`), then to a full GPU reset if that fails | K grep of `soft_recovery` in `gfx_v10_0.c`: none; `amdgpu_ring.c:465`; `gfx_v10_0.c:4955-4963`; `amdgpu_job.c:114-147` |
| The job timeout is 10 s (gfx and compute, default `lockup_timeout`). Its log lines: `ring <name> timeout`, `Starting <name> ring reset`, then `Ring <name> reset succeeded` or `Ring <name> reset failed`; a full reset logs `GPU reset succeeded, trying to resume` | K `amdgpu_device.c:4368-4370`; `amdgpu_job.c:121-147`; `amdgpu_device.c:6033` |
| VM faults do not retry on GC 10.1+ (`noretry` 1) | K `amdgpu_gmc.c:945-961` |
| `AMDGPU_VM_OP_RESERVE_VMID` gives one VM a fixed gfxhub VMID. There is one per hub (`-ENOENT` for a second), and a gang submit with it is refused unless `concurrent_flush` | K `amdgpu_vm.c:2929-2934`, `amdgpu_ids.c:418-432`, `:497-541`, `amdgpu_cs.c:1137-1145`; `amdgpu_drm.h:589-590` |
| The GPU VA hole is `[0x0000800000000000, 0xffff800000000000)`. `GEM_VA` refuses any address inside it | K `amdgpu_gmc.h:36-37`; `amdgpu_gem.c:856-862` |
| Flat accesses inside an aperture are redirected to LDS or scratch by the hardware (not translated). The bases must lie in the hole, "as long as the high 16 bits are not 0" | K `kfd_flat_memory.c:205-230`, `:295-303` (comments) |
| The kernel enables the CP's privileged-register interrupt on every gfx and compute pipe; a command stream that touches a register the CP protects raises it, and the handler logs "Illegal register access in command stream" and handles it as a fault | K `gfx_v10_0.c:9565-9590` (`PRIV_REG_INT_ENABLE`), `:9711-9715` |
| Which registers the CP protects is in its firmware. No source read lists `SH_MEM_BASES` among them, so "a user IB cannot write it" is **not verified** | none found (kernel, Mesa) |
| Debugfs `amdgpu_regs2` can write a GRBM/SRBM-banked register for a chosen VMID (root only) | K `amdgpu_debugfs.c:237-326` |

### What Ariel does today

| Fact | Source |
|---|---|
| A title opens the render node. One fd is one VM, with one context. It submits on the GFX and compute rings, both on the gfxhub, so it runs on graphics VMIDs 1-7. The VMID can change with every job (LRU) | C `sdk/src/device.c:105-150`; `system/libs/agc_submit_gpu.c`; K `amdgpu_ids.c:418-432` |
| Ariel never calls `DRM_AMDGPU_VM` (no reserved VMID) | grep of `AMDGPU_VM_OP` in `sdk/`, `system/`: none |
| Ariel's VA: canonical low addresses below 2^47 (for example `0x1_0040_0500`), and the va32 heap at `0xFFFF8000_xxxxxxxx` | B run below (`b-mutant`); `sdk/PROPOSAL-canonical-va.md` |
| The kernel's own VAs in every VM, at the top of the space and sign-extended (`0xFFFF...`): the CSA (2 MiB), SEQ64 (2 MiB) and the trap area (64 KiB) below it | K `amdgpu_vm.h:168-179`; `amdgpu_csa.c:33`; `amdgpu_seq64.c:50` |
| The cleaner shader (run between jobs of different processes on some GC versions) is disabled on GC 10.1.3 (the `default` case) | K `gfx_v10_0.c:4794-4864` |
| GC 10.1.3 runs with `cg_flags` = 0 and `pg_flags` = 0: no clock or power gating, so no GFXOFF | K `nv.c:871-874` |
| The SDK dispatches with `SCRATCH_EN` 0 and `COMPUTE_TMPRING_SIZE` 0. shaderc refuses scratch | C `sdk/src/compute.c:118`, `:270`; `tools/shaderc/ariel_shaderc.c:1551-1553` |
| A title writes its own `COMPUTE_TMPRING_SIZE` (title A: 0x500) and its own RSRC2. Ariel does not size or rewrite scratch | `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md:245-246`; `research/bc250-cu-count/facts.md:141` |
| On GFX10 the scratch base reaches a shader through user data written by the command buffer. The shader sets `FLAT_SCRATCH` itself (`s_setreg` HW_REG 20/21). The kernel takes no part | M `vulkan/radv_queue.c:506-514`; `compiler/aco_lower_to_hw_instr.cpp:2270-2282` |
| The title gets the whole GDS in its BO list | C `system/libs/agc_submit_gpu.c:52-58` |

### Measured on the board (`20261223-213915-compute-ldsaperture`, image 0.1.0-dev, kernel 6.18.62)

- `src_shared_base` = `0x2000000000000000`, `src_private_base` = `0x1000000000000000`, the
  limits = base + `0xffffffff`. These are the values the kernel writes.
- `b-control`: a flat store at {hi `0x20000000`, lane*4} reads back through `ds_read_b32`, 64 of
  64. `b-mutant`: a flat store with a mapped global address leaves LDS untouched, 64 of 64 in the
  buffer.
- `c`: a flat store with high dword `0x80000000` never finished: the test gave up at its 3 s
  fence wait, the gfx ring then timed out (10 s), its reset succeeded once, then failed, and the
  full GPU reset took the board offline (`docs/BOARD-FACTS/hardware-ngg-cp-shaders.md`, the entry
  of 2026-12-23). No shader-side VM fault was logged.
- The values were read after 3110 s of uptime, idle at 95 MHz. On GC 10.1.3 this says nothing
  about power gating, since the chip runs with none (`pg_flags` = 0, above).

### The PS5 values: what the evidence is

- **The evidence is the ray-tracing shaders of two titles, F and D** (the titles' own code: rank 2 of
  `docs/PS5-ALIGNMENT.md` "When the sources disagree"). Title F's builds the high dword `0x80000000`
  with `s_brev_b32 sN, 1` and the private high dword `0x70000000`, then uses these addresses with
  `flat_store_dword` and `ds_read_b32` (the title's code, read for the title F stop). Two of title D's
  programs build the same two values the same way (the scan of 2026-12-24, "Regression" below). This
  proves what these two titles assume. It does not prove that every PS5 process gets the same layout.
- These sources have no fact on apertures:
  - `research/` and `docs/`: grep for `aperture`, `shared_base`, `SH_MEM`, `0x80000000`,
    `0x70000000`;
  - Kyty `4733b7e`, prosper `3ea5cb9` and AnyPS5 `6c1efc7`: grep of their sources, facts only;
  - public PS5 material: no citation found.
- A PS5 shader that reads `src_shared_base` / `src_private_base` follows whatever the register
  says. Only a shader that hard-codes the value depends on it. The hard-coded value can only be
  the PS5's.

## What is closest to the PS5

On the PS5 a title's shader can hard-code the apertures, so they are a fixed part of the
platform, like the GDS a title owns. The closest form gives the title's VM the PS5's
`SH_MEM_BASES` (`SHARED_BASE` 0x8000, `PRIVATE_BASE` 0x7000) from the first job, through resets,
with no translation of the title's code. Patching the shader (rewriting `0x80000000` to
`0x20000000`) is the alternative this rejects: it adds a layer the PS5 does not have, and it
depends on finding every way a shader builds the constant.

## Options

### A. A kernel patch: the aperture starts for GC 10.1.3, behind a module parameter (recommended)

`0007-drm-amdgpu-gmc10-cyan_skillfish-ps5-apertures.patch`, in the shape of 0003 and 0005:

- It adds `amdgpu.ariel_ps5_apertures` (int, 0444, default 0).
- With the parameter at 1, on GC 10.1.3 only and not under SR-IOV, `gmc_v10_0_early_init()` sets
  `shared_aperture_start = 0x8000000000000000` and `private_aperture_start = 0x7000000000000000`.
  The ends stay start + 4 GiB - 1, as today. It logs one `dev_info` line with both values.
- Nothing else changes: `constants_init()` already writes every graphics VMID from these fields.
- The image turns it on at the module's load, with no rebuild needed to turn it off. The kernel's
  `CONFIG_CMDLINE` is built into the EFI-stub kernel (`os/kernel/arielos.fragment:16`, `:57`), so a
  change there needs a new image. The precedent that needs none is the WGP map: the bring-up loads
  `amdgpu` itself (`modprobe amdgpu ariel_wgp_mask=...`, `usr/lib/arielos/bringup` step 2w and
  `os/init/wgp_boot.h`), with the value read from a data-partition file (patch 0005). The new
  parameter is passed the same way: on by default (an `options amdgpu ariel_ps5_apertures=1` line
  in `/etc/modprobe.d`, which busybox 1.37.0's modprobe adds to every load of `amdgpu`,
  `modutils/modprobe.c:307-312`, `:468-473`, `:657-658`), left out when the
  data partition holds `/system_data/priv/arielos/ps5-apertures-off` (the rollback). The value
  amdgpu took is read back from `/sys/module/amdgpu/parameters` and written in the `wgp` marker.

- **Scope:** every graphics VMID (1-7), so every render-node process: titles, the launcher, the
  system's own VM. KFD VMIDs are not touched (and KFD is not built).
- **Risk to others:** none found. A process is affected only if it forms flat addresses inside
  the old or new apertures:
  - no Ariel shader does, except the test (see "Regression");
  - ACO emits `global_*` on GFX9+;
  - RADV reads no aperture;
  - there is no Mesa on the image.
  The new bases are inside the VA hole, so no BO can be mapped there (`amdgpu_gem.c:856-862`),
  and a global access with a valid VA can never fall into them. The kernel's own VAs in every VM
  (CSA, SEQ64, the trap area: sign-extended `0xFFFF...`, K `amdgpu_vm.h:168-179`) and Ariel's
  va32 heap (`0xFFFF8000_...`) have other high 16 bits, so they stay outside both apertures. No
  cleaner shader runs between processes on GC 10.1.3 (K `gfx_v10_0.c:4794-4864`).
- **GPU reset:** every hw_init (boot, resume, full reset) writes the registers again from the
  same fields. A queue reset (gfx: `CP_VMID_RESET`; compute: `RESET_QUEUES` unmap) does not write
  them, and whether it clears them is not documented: board check 4.
- **Cost:** none at run time (the registers are written once per hw_init, as today).

### B. Only the title's VM: a reserved VMID plus a kernel write for it

The title would call `AMDGPU_VM_OP_RESERVE_VMID` on its fd. A patch would write the PS5's bases
for that VMID at reserve time, write Linux's back at unreserve and VM teardown, and write the
PS5's again after every hw_init while the reservation holds.

- **Scope:** only the title's VM. This answers "can it be limited to a title's process": yes,
  only this way.
- **Cost and risk:** much more new kernel code, on the reset path too.
  - There is one reserved VMID per hub, so a second Ariel VM (the system's write-back VM, a
    second title process) cannot have one.
  - A gang submit with a reserved VMID is refused (`amdgpu_cs.c:1137-1145`).
  - The title loses VMID rotation, so the TLB-flush behaviour changes.
- **What it buys:** nothing measurable today, because nothing on the image depends on Linux's
  bases. It adds a per-process mechanism the PS5 shows no sign of having.

### C. From userspace, with no kernel change: ruled out

- A user IB writing `SH_MEM_BASES` is **not a verified impossibility**. The register's byte
  address on GC 10.1.3 is 0x8C28, inside the config range 0x8000-0xB000 (K
  `cyan_skillfish_ip_offset.h:315`, `gc_10_1_0_offset.h:2445`; M `sid.h:15-16`), so the range
  alone does not exclude it. What stops it, if anything, is the CP's privileged-register
  protection: the kernel enables its interrupt on every pipe and handles a hit as "Illegal
  register access in command stream" (K `gfx_v10_0.c:9565-9590`, `:9711-9715`). Which registers
  the CP firmware protects is not in any source read. Not tried on the board: a write that got
  through would also need the right VMID selected (the register is banked per VMID by
  `GRBM_GFX_CNTL`, `nv_grbm_select`), and a title cannot rely on either.
- Root can write it through debugfs `amdgpu_regs2` with an SRBM VMID (K
  `amdgpu_debugfs.c:237-326`). It would have to be done for VMIDs 1-7 after every boot and reset.
  It races with the kernel and needs root and debugfs in the product. A title F run
  stopped during debugfs wave reads, which then forced a GPU mode1 reset and a power cycle
  (`TODO/part3-title-f.md`, "RE_Z kept + PA_SC_MODE_CNTL_1").
- Rewriting the title's shader instead is rejected above (not the PS5's model).

## Regression: what uses flat, scratch or the apertures today

| Code | flat_* / src_*_base | scratch | Source |
|---|---|---|---|
| Ariel's hand-written shaders (`*.s`, `*.S` in `system/`, `sdk/`, `tests/`, `tools/`) | only `tests/compute/lds_aperture.s` (this test) | none | grep for `flat_`, `scratch_`, `src_shared`, `src_private` |
| shaderc (ACO) output | ACO selects `GLOBAL` for global memory on GFX9+; `FLAT` only on GFX7-8 | refused | M `compiler/instruction_selection/aco_select_nir_intrinsics.cpp:785-786`, `:798-799`; `ariel_shaderc.c:1551-1553` |
| LLVM-built OpenCL test kernels (`tests/compute/fill_cl.cl`, `tests/perf/alu_cl.cl`, `tests/perf/lds_cl.cl`) | `__global` pointers and one `__local` array (no generic pointer), so `ds_*` and `global_*` are expected. **Plausible**, check with step 0 | none in source | the `.cl` files |
| SDK dispatch, launcher, system VM | no shader of theirs uses flat into an aperture | `SCRATCH_EN` 0, `TMPRING_SIZE` 0 | `sdk/src/compute.c:118`, `:270` |
| Title F's ray-tracing shader | hard-codes `0x80000000` / `0x70000000` | its overflow goes through the private aperture | the title's code (above) |
| Title D's shaders | two programs hard-code the same two values, three flat stores each | the same overflow through the private aperture | the scan of 2026-12-24 |
| Other titles' shaders | titles A, B, C, E, G, I: no flat store into the apertures found; title H: unknown | title A sizes `TMPRING` itself | the scan of 2026-12-24 |

The scan (2026-12-24, offline, the titles' part of step 0). Programs read per title: A 1178, B 47,
C 548, D 870, E 881, F 366, G 377, I 2487; none for H. Programs with a flat store: D 2 (6 stores),
F 1 (3 stores). Limits: it read the executables and the programs saved by earlier runs (A, D and F
have some); packed assets were not opened, so a shader that is only there was not seen, and some
words did not decode.

Step 0 as planned (offline, local only; its part on the built test code objects is not recorded as
done): disassemble every dumped title shader under `private/` and the
built test code objects (`tools/shaderc/disasm.py`, llvm-objdump). Count `flat_*`, `scratch_*`,
`src_shared_*`, `src_private_*` and `s_setreg` of HW_REG 20/21 per title. Publish only the
counts.

## Checks (each with a control, rule 5)

Order as planned: 1 on the current image, then the new image is installed, then 2-6.

**Results of 2026-12-24** (image 0.1.0-dev at the 2026-12-24 commit, patch 0007 on by default: dmesg
`ariel_ps5_apertures: shared aperture 0x8000000000000000, private aperture 0x7000000000000000, 4 GiB
each`; the `wgp` marker `ps5 apertures on, amdgpu.ariel_ps5_apertures=1`, read over SSH from the board's
`/run/ariel/init.log` on 2026-12-24, boot 957c3195, not kept in a capture):

| Check | Result |
|---|---|
| 1 | not run on an image with Linux's values, and no longer needed for the gate: check 2's mutant shows that it refuses (exit 3, case c not run). The rollback would show it with Linux's values in the registers |
| 2 | **PASS**, no new kernel line: `20261224-131402-compute-ldsaperture` (the bases and limits; `b-control`; `b-mutant`; c in LDS, 64 of 64; `c-control` not landed, 64 of 64 in the buffer) and `20261224-131426-compute-ldsaperture` (`--expect-linux`, exit 3). **Its rollback part is not done** |
| 3 | not done (case d not written) |
| 4 | not done (not written) |
| 5 | not run as planned; the launcher booted and ran on this image |
| 6 | the author, by hand. Title F with ray tracing on: "worked perfectly", 222.6 s, 7183 graphics buffers. Title D: in game for the first time, 807 s. Titles A (252.65 s) and B (75.04 s): normal by the author, closed from Home. Title E's newer version: loaded a saved world and played; it stopped at its settings on a missing import (AR-201), not the apertures. **Title C judges nothing about the apertures**: the author reported it as normal too, but the log shows that Ariel stopped it after 9.25 s at a predicated jump (AR-203, a rule of 2026-11-13, older than patch 0007; `TODO/part1-phase7-shell.md`). No ring timeout, GPU reset or other GPU error in the kernel log during the runs. Titles G, H, I: not run |

Title D had stopped since 2026-12-10, and the two programs of the scan were in the buffer it stopped
in. That the apertures were the cause of that stop is strongly suggested by this run, not proven
apart: its image changed in other ways since then.

1. **Before (current image, gfx-ok).** `lds_aperture_test` with flipped expectations (written
   on `title-f`, `tests/plans/compute-ldsaperture.tests`; the run above, `20261223-213915`,
   was the older test, with no gate):
   - part (a) compares the bases with `0x8000…` / `0x7000…` and stops with exit 3 on a mismatch,
     before case (c);
   - expected on today's image: exit 3, the Linux values printed, and no hang;
   - `--expect-linux` (the expectation mutant) must pass (a) here (exit 0), and never runs (c).
   This proves that the check sees the old layout and that (c) is gated. In the plan the runner
   marks every non-zero exit FAIL, and the `lds-aperture-mutant` line is inverted (it PASSes on
   exit 3, for check 2): on this image `lds-aperture` exits 3 (FAIL, expected) and the inverted
   mutant FAILs too (it exits 0); on the new image both lines PASS.
2. **After: the fix (new image, gfx-ok).** The same binary:
   - (a) reads `0x8000000000000000` / `0x7000000000000000`, limits = base + `0xffffffff`;
   - `b-control` passes at {`0x80000000`, lane*4};
   - (c), the title's form (`v_bfrev_b32 1`), now lands in LDS: 64 of 64 C-patterns at
     dwords 64-127, sentinel elsewhere.
   Controls:
   - `b-mutant` (a global VA, LDS untouched);
   - `c-control`: (c)'s store sent to a global VA, and (c)'s own judgement (64 of 64 at LDS
     dwords 64-127) must report not-landed while the buffer holds the 64 C-patterns;
   - the expectation mutant (`--expect-linux`, Linux's values), which must exit 3 on the new image;
   - the rollback: with `/system_data/priv/arielos/ps5-apertures-off`, a reboot, then the default
     case exits 3 again (Linux's values) and the `wgp` marker says
     `amdgpu.ariel_ps5_apertures=0`.
3. **The private aperture (new case (d), gfx-ok; a follow-up, not written yet).** The SDK's
   dispatch cannot run it (`SCRATCH_EN` 0, `TMPRING_SIZE` 0), so the case writes raw PM4 that
   bypasses `ariel_cmd_dispatch`: a scratch buffer, `SCRATCH_EN` 1 and `COMPUTE_TMPRING_SIZE` in
   RADV's form, the base in user data. The shader sets `FLAT_SCRATCH` as ACO does
   (`aco_lower_to_hw_instr.cpp:2270-2282`), first writes a sentinel with `scratch_store_dword`
   and reads it back (scratch itself works), then does a flat store at {`0x70000000`, lane
   offset} and reads it back with `scratch_load_dword`. Control: the same store to a global VA
   leaves scratch at its sentinel. The `TMPRING_SIZE` / `SCRATCH_EN`
   field values are taken from M `registers/gfx10.json` (`COMPUTE_TMPRING_SIZE`, `SCRATCH_EN`)
   when the test is written.
4. **Resets (new image; announced, may hang).** The old hang case becomes the trigger: a flat
   store at {`0x20000000`, …} is now outside every aperture and must hang the wave like (c) did on
   the old image. The test's own 3 s wait gives up long before the kernel acts: the job timeout is
   10 s (K `amdgpu_device.c:4368-4370`; `amdgpu_job.c:114-139`), and gfx10 has no soft recovery.
   So the check waits past the timeout and captures the `dmesg` lines `ring <name> timeout`,
   `Starting <name> ring reset` and `Ring <name> reset succeeded` (or `... reset failed` and the
   full-reset lines, `GPU reset succeeded, trying to resume`) before it runs (a) again, which must
   still read the PS5's bases. It covers both resets: the hang on the gfx queue (`reset_kgq`,
   `CP_VMID_RESET`) and on a compute queue (`reset_kcq`, `RESET_QUEUES`). The 2026-12-23 run's
   gfx reset succeeded once, then failed and took the board offline: if the board freezes, the
   author power-cycles it at the plug. Not written yet (the trigger needs (c)'s high dword from
   user data).
5. **Regression, unattended (gfx-ok):** `core`, `compute`, `graphics` plans (they include
   `va32`, `desc`, the ACO and LLVM blobs); the launcher boot smoke (`shell`); title smoke runs
   `run-a`, `run-b`, `run-c` (`--until-trap`). Each is compared with its last pass on the current
   image.
6. **The author, by hand:** the launcher, each title's menu and in-game, and title F with ray
   tracing on. The visual checks are the author's.

Before landing: `make -j8 -k -C system check CHECK_FORCE=1` on `main`.

## Similar problems: a fixed PS5 layout that Linux sets differently

| # | Item | Status | Evidence |
|---|---|---|---|
| 1 | `SH_MEM_BASES` shared / private (this proposal) | **confirmed**, fixed on the board 2026-12-24 (the shared one exercised by the test; the private one only read back) | measured runs; the titles' shaders |
| 2 | The private aperture's backing: the title's own `TMPRING_SIZE`, `SCRATCH_EN`, scratch base and `FLAT_SCRATCH` reach the GPU unchanged | **plausible** (pass-through confirmed for `TMPRING`; that a flat store reaches scratch at `0x7000…` is check 3; title F's run of 2026-12-24 had no fault, which does not show that its overflow was used) | `hardware-ngg-cp-shaders.md:245-246`; `facts.md:141`; M `radv_queue.c:506-514` |
| 3 | `TMPRING_SIZE.WAVES` sized for the PS5's CU count, not the board's | **plausible**, not this class (a size, not a layout), not measured | `research/bc250-cu-count/facts.md:144` |
| 4 | `SH_MEM_CONFIG`: Linux 64-bit address mode, unaligned, retry all, prefetch 3 | **plausible, no PS5 source**. Unaligned is the most permissive mode, so a PS5 shader cannot fault for alignment. No change proposed | K `gfx_v10_0.c:3668-3672` |
| 5 | GDS | **ruled out** (handled: the title owns the whole GDS) | C `agc_submit_gpu.c:52-58` |
| 6 | GWS / OA | **plausible gap, no evidence** that a title uses them. Linux gives a VMID none unless the BO list holds them | K `gfx_v10_0.c:5235-5248`, `:8090-8118` |
| 7 | Trap handler (TBA/TMA) | **plausible, no evidence**. Graphics VMIDs get none (only KFD programs one, and it is not built). A PS5 title that executes `s_trap` has not been seen | K `amdgpu_amdkfd_gfx_v10.c:1054-1067`; `.config:3418` |
| 8 | LDS granularity, wave size | **ruled out**: hardware fields taken from the title's own `RSRC2` / dispatch registers (512-byte LDS granules on GFX10) | `sdk/include/ariel/compute.h` [M-LDS] |
| 9 | VA hole / canonical form for `0x7000` / `0x8000` | **ruled out** as a conflict: inside the hole, never mappable | K `amdgpu_gmc.h:36-37`, `amdgpu_gem.c:856-862` |
| 10 | KFD apertures (`0x6000`, and `1<<48` / `2<<48` per process) | **ruled out**: KFD not built; separate VMIDs | K `gfx_v10_0.c:5197-5217`, `kfd_flat_memory.c:305-306` |
| 11 | Other `0x80000000` / `0x70000000` uses in the repo's notes | **none found** | grep `research/`, `docs/` |

## The row for `docs/PS5-ALIGNMENT.md` (the draft; the row was written there on 2026-12-24)

"Flat apertures: a title's VM gets the PS5's `SH_MEM_BASES` (shared `0x8000`, private `0x7000`,
from title F's shader, level 1 on the board after check 2). It applies to every graphics VMID
on the board, the launcher's included: a matched fixed layout, not a deviation. The PS5 value's
evidence is the title's own code (rank 2); the board fact is level 1. The PS5's
`SH_MEM_CONFIG` is unknown and Linux's is kept."

## Steps

0. Offline: the step 0 scan (counts only); `lds_aperture_test` gets flipped expectations,
   gating and the expectation mutant (done 2026-12-23, title-f); case (d) and check 4's trigger
   are follow-ups.
1. The board on the current image: check 1 (not run there; the gated test first ran on the new
   image, with check 2, 2026-12-24).
2. Kernel patch 0007 and the bring-up's `options` line, written on `title-f` (2026-12-23), landed
   on `main` after review; `main` builds the image.
3. The board on the new image: checks 2-5 unattended (check 4 announced). Then the author's
   check 6. Land on `main` the same day. (2026-12-24: check 2 without the rollback, and check 6 for
   titles A, B, D, E and F; title C stopped on a rule of Ariel's own; the rest is open.)

## To decide

1. **The way:** A (a module parameter, every graphics VMID; recommended), B (only the title's VM,
   with a reserved VMID), or C (userspace; ruled out above). **Decided 2026-12-23: A.**
2. **For A, the gate:** the parameter defaults to 0 and the image passes 1 at the module's load
   from the bring-up, a data-partition file turning it off (recommended: a rollback or a control
   needs no new image), or the patch is unconditional on GC 10.1.3. **Decided 2026-12-23: the
   module parameter.**
3. **Check 4 (resets):** run it, announced, since it may freeze the board (recommended), or skip
   it and rely on the hw_init path alone.
4. **Who does what:** `main` writes patch 0007 and the cmdline change and builds the image. The
   title-f track writes the test changes and step 0 (recommended). **As done 2026-12-23:** the
   author's brief gave the title-f track patch 0007, the bring-up line and the test; `main`
   builds the image after the landing.
5. **Superseded:** the main session's option "not in 0.1.0, because it touches every title; the
   release notes say that ray tracing can hang the board" was superseded by the author's decision
   of 2026-12-23: the fix ships in 0.1.0.

Not verified (named, not assumed):

- the PS5's `SH_MEM_CONFIG`;
- whether the PS5 uses the same bases for every process (two titles assume the same ones);
- whether a queue reset (`CP_VMID_RESET` for gfx, `RESET_QUEUES` for compute) clears
  `SH_MEM_BASES` (check 4). GFXOFF does not apply: GC 10.1.3 runs with no power gating;
- whether the CP firmware protects `SH_MEM_BASES` from a user IB (option C);
- that a flat access with a high dword outside every aperture always hangs and never faults
  (one observation: ring timeouts and resets in `dmesg`, no shader-side VM fault);
- the LLVM test kernels' code (step 0).
