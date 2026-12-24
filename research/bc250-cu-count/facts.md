# The CU count on the BC-250: registers, SMU messages, amdgpu, Ariel's assumptions, community facts, risks

Index: [`research/bc250-cu-count.md`](../bc250-cu-count.md).

Sources. K = kernel 6.18.62, the ArielOS build tree (`/build/arielos/build/linux-6.18.62`, patches
0001-0004 applied; `pm/swsmu/smu11/cyan_skillfish_ppt.c` is patched by 0002 and 0004, so its line
numbers are the patched file's and its `MSG_MAP` includes Ariel's `QueryGfxclk` /
`GetGfxclkFrequency`; none touches `gfx_v10_0.c`, `nv.c`, `amdgpu_gfx.c`, `amdgpu_kms.c`,
`amdgpu_debugfs.c` or the `asic_reg` headers; `amdgpu_drv.c` is patched, so its line numbers are
the patched file's). Paths under `drivers/gpu/drm/amd/`. M = Mesa 26.2.6 (`/opt/src/mesa-26.2.6`
in `ariel-mesa:26.2.6-f44`), paths under `src/amd/`. CC = the BC250 Control Center
(`github.com/movacx/bc250-control-center`, MIT, commit `8ef7fc8`, read 2026-12-11). ED = the
community documentation `github.com/elektricM/amd-bc250-docs`, `docs/system/40cu-unlock.md`
(licence "Other": read for facts only). Each claim is marked **[S]** source-cited, **[I]**
inferred, **[O]** open (needs the board).

## 1. The registers that decide which WGPs are active

GFX10 harvests whole WGPs (2 CUs); the masks are per shader array (SA, the kernel's "SH"),
selected through `GRBM_GFX_INDEX` (`gfx_v10_0_select_se_sh()` before each read,
K `amdgpu/gfx_v10_0.c:10148-10155`). gfx1013 includes the `gc_10_1_0` headers
(K `amdgpu/gfx_v10_0.c:35-36`).

| Register | Offset (GC seg) | Field | Who writes it | Mark |
|---|---|---|---|---|
| `CC_GC_SHADER_ARRAY_CONFIG` | 0x100f, base 0 (`gc_10_1_0_offset.h:2341-2342`) | `INACTIVE_WGPS` [31:16] (`gc_10_1_0_sh_mask.h:7092-7094`) | The kernel only reads it and calls it `efuse_setting` (K `gfx_v10_0.c:10091-10093`); no write anywhere in amdgpu for GFX10. On GFX11 the IMU's golden RLC RAM list programs `regCC_GC_SHADER_ARRAY_CONFIG` (K `amdgpu/imu_v11_0.c:214`, `imu_v11_0_3.c:60-65`), so on that generation the CC value is loaded by firmware, not hard-wired | [S] read-only for the driver; [I] on gfx1013 also a firmware-loaded copy of the fuses; [O] that an MMIO write sticks on this board (CC and ED report it on other boards only) |
| `GC_USER_SHADER_ARRAY_CONFIG` | 0x1010, base 0 (`offset.h:2343-2344`) | `INACTIVE_WGPS` [31:16] (`sh_mask.h:7095-7097`) | The kernel names it `vbios_setting` (K `gfx_v10_0.c:10095-10097`) and writes it only from the `amdgpu.disable_cu` parameter, when the mask is non-zero (K `gfx_v10_0.c:10070-10082`, `10152-10154`) | [S] user (driver) writable; it can only add inactive WGPs (OR'd with CC, below) |
| `SPI_PG_ENABLE_STATIC_WGP_MASK` | 0x1277, base 0 (`offset.h:2673-2674`) | `WGP_MASK` [15:0] (`sh_mask.h:8678-8680`) | **No reference in amdgpu** (grep of the whole `amd/` tree: only the headers) | [S] the kernel never touches it; [O] who sets the stock 0x07 (the SMU firmware through its WGP messages, the RLC firmware or the VBIOS; section 1a) and what the field means exactly (the name says power-gating enable per WGP; the community says "where SPI dispatches waves", ED) |
| `RLC_PG_ALWAYS_ON_WGP_MASK` | 0x4c53, base 1 (`offset.h:9413-9414`) | `AON_WGP_MASK` [31:0] (`sh_mask.h:33647-33649`) | Not written by the GFX10 driver; **read by Van Gogh's SMU code** to count the always-on WGPs before it asks the SMU for a WGP count (K `pm/swsmu/smu11/vangogh_ppt.c:2209-2254`, section 1a) | [S] its meaning on a sibling APU: WGPs kept powered by the RLC whatever the SMU requests; [O] stock value on this board. The live tool writes it as the third register (CC `src/bc250cc/infrastructure/cu_repository.py:592-596`; ED "Option 4": "CC + SPI + RLC") |
| `RLC_MAX_PG_WGP` | 0x4c54, base 1 (`offset.h:9415-9416`) | `MAX_POWERED_UP_WGP` [7:0] (`sh_mask.h:33650-33654`) | No reference in amdgpu | [O] stock value; a cap on powered WGPs would be a hidden limit after an unlock |
| `CC_RB_BACKEND_DISABLE` / `GC_USER_RB_BACKEND_DISABLE` | 0x13dd / 0x147f, base 0 (`offset.h:2847`, `2983`) | `BACKEND_DISABLE` [23:16] (`sh_mask.h:9742-9744`, `10556-10558`) | Read and OR'd by `gfx_v10_0_get_rb_active_bitmap()` (K `gfx_v10_0.c:5083-5091`) | [S] not part of the CU count: the board already has every RB enabled (`enabled_rb_pipes_mask` 0xffff, `num_rb_pipes` 16 in the board's dump, `docker/mesa/gfx1013_device.inc`) |
| `GCRD_SA_TARGETS_DISABLE`, `UTCL1_UTCL0_INVREQ_DISABLE` | 0x158b, 0x158a (`offset.h:3161-3163`) | TCP / SQC / GL1C bits per WGP (comment K `gfx_v10_0.c:5262-5276`) | `gfx_v10_0_tcp_harvest()` sets the bits of inactive WGPs, **but only for IP 10.1.10, 10.1.1, 10.1.2**, not 10.1.3 (K `gfx_v10_0.c:7516-7524`) | [S] the kernel leaves them to firmware on gfx1013; [O] their stock value: if the harvested WGPs 3-4 are marked there, an unlock leaves their TCP / SQC out of cache invalidation and translation-invalidate requests (silent stale data, [I]). The first read of the board test ([proposal.md](proposal.md)) |

### 1a. The SMU's WGP messages (firmware below the driver)

- Cyan Skillfish's SMU (MP1 11.0.8, `cyan_skillfish_set_ppt_funcs()`, K `pm/swsmu/amdgpu_smu.c:750-751`)
  uses `smu_v11_8_ppsmc.h` (K `pm/swsmu/smu11/cyan_skillfish_ppt.c:35`), which defines
  `PPSMC_MSG_RequestActiveWgp` 0x18 and `PPSMC_MSG_QueryActiveWgp` 0x1E
  (K `pm/swsmu/inc/pmfw_if/smu_v11_8_ppsmc.h:53`, `:59`). **Neither is in Cyan Skillfish's
  `MSG_MAP`** (K `cyan_skillfish_ppt.c:74-86`, the patched file; upstream maps neither either):
  the driver never sends them [S]. The repository
  already lists both (`research/bc250-power-management.md:40`).
- On Van Gogh (another SMU 11 APU) `vangogh_post_smu_init()` asks for
  `cu_info.number / 2` active WGPs with `RequestActiveWgp`, unless every CU is already active or
  the always-on WGPs in `RLC_PG_ALWAYS_ON_WGP_MASK` (popcount x SAs) exceed the request
  (K `vangogh_ppt.c:2209-2254`) [S]. So on that chip the driver asks the SMU firmware to power fewer WGPs (a power save, a
  lowering only), and the RLC register is its floor [S]; that the firmware owns WGP power-up in
  general, and could raise the count above the fused set, is [I]: no source shows a raise; that Cyan Skillfish's PMFW behaves the same
  (honours 0x18, answers 0x1E with the active count, and is the writer of the stock SPI / RLC
  values) is [I], untested: [O].
- Reaching them needs a kernel change: Ariel's patch 0002 maps and sends its own gfxclk messages
  (unmapped upstream) through a debugfs file, but **does not carry 0x18 or 0x1E** (`os/br2-external/patches/linux/0002-drm-amd-pm-cyan_skillfish-debugfs-gfxclk-messages.patch`);
  `QueryActiveWgp` would be one more message on the same path (read only), in a new patch and
  image, `RequestActiveWgp`
  a write with unknown effect (a raise beyond the fused WGPs may be refused, ignored or obeyed) [O].
- This is the closest form to the PS5 if it works: the count owned by firmware below the driver,
  as the PS5's SoC firmware owns its clock ([I]: no source says how the PS5 sets its 36).

How the kernel combines them (K `gfx_v10_0.c:10084-10102`): the active WGP mask of an SA is
`~(efuse | vbios | ~mask(max_cu_per_sh / 2))`, i.e. both CC and GC_USER mark a WGP inactive, and
only `max_cu_per_sh / 2` WGPs can exist. Each active WGP w becomes CU bits 2w and 2w+1
(K `gfx_v10_0.c:10104-10120`). **[S]**

The board's values. `max_cu_per_sh` is 10 (`num_cu_per_sh` 10, `tests/compute/README.md:354-356`,
run `20261104-185938-tools-mesa`; the drm-shim device file `docker/mesa/gfx1013_device.inc:85`),
so 5 WGPs per SA; 2 SEs x 2 SAs. Ariel's runs read `cu_bitmap` 0x3f in every SA = WGPs 0-2 =
24 CUs (`docs/BOARD-FACTS/machine-and-clock.md:10`, run `20261104-190443-phase2-hwid`). **[S]**
The community's stock `CC_GC_SHADER_ARRAY_CONFIG` 0xfff80000 has `INACTIVE_WGPS` = 0xfff8
(WGPs 3-15 inactive), which gives exactly that bitmap through the formula above, and 0xffe00000
(0xffe0: WGPs 0-4 active) gives 5 WGPs x 4 SAs = 40 CUs; `SPI_PG_ENABLE_STATIC_WGP_MASK` 0x07 ->
0x1F is the same WGP set. **[I]**: the values are consistent with the kernel's decoding, but
neither register was read on this board by Ariel ([O]). The community's claim that neither register
alone scales compute (ED, "What It Does") is theirs, not verified.

## 2. What amdgpu reads at init and sizes from the count

Where `cu_info` is filled. `gfx_v10_0_hw_init()` (K `gfx_v10_0.c:7484`) calls
`gfx_v10_0_constants_init()` (`:7511`), which calls `gfx_v10_0_get_cu_info()` (`:5348`).
`gfx_v10_0_resume()` is `hw_init()` again (`:7584-7587`), so **the count is re-read from the
registers at every resume and every GPU reset that re-runs hw_init** [S]. `get_cu_info()`
(`:10122-10180`) fills, per SE / SA: `bitmap[0][se][sa]` (CU bits), `ao_cu_bitmap` (every active CU
is "always on": the `counter < max_cu_per_sh` test is always true), `ao_cu_mask`, and the total
`cu_info->number`, `simd_per_cu` [S]. `ao_cu_mask` packs each SA as `ao_bitmap << (se * 16 + sa * 8)`
(K `gfx_v10_0.c:10168`): a byte per SA, so a 10-bit SA bitmap (36 or 40 CUs: 0x3ff or 0xff)
cannot fit a byte: only 5-WGP SAs (0x3ff) spill into the next SA's byte (an 8-CU SA, 0xff, fits),
so **`cu_ao_mask` in `AMDGPU_INFO` decodes as 32 CUs at both 36 and 40, even after a boot-time
unlock**; `cu_ao_bitmap[se][sa]` stays right [S]. Ariel reads neither today [S: grep].
The init log prints "SE %d, SH per SE %d, CU per SH %d,
active_cu_number %d" (K `amdgpu/amdgpu_device.c:4859-4864`) [S].

What reads the count, and whether a later raise leaves it undersized:

| Consumer | Sized from | After a live raise 24 -> 40 | Mark |
|---|---|---|---|
| `AMDGPU_INFO_DEV_INFO`: `cu_active_number`, `cu_ao_mask`, `cu_bitmap`, `num_cu_per_sh` | `cu_info` copied at each query (K `amdgpu/amdgpu_kms.c:972-987`) | **Stays 24 / 0x3f** until the next hw_init: every user-space reader (Mesa, Ariel, the launcher's facts) sees 24 | [S] |
| GDS: `gds_compute_max_wave_id` | `max_cu_per_sh * max_sh_per_se * max_se * 32 - 1`, the **maximum** (40 CUs), not the active count (K `gfx_v10_0.c:10044-10054`) | Already sized for 40 | [S] |
| Kernel compute queues' MQD `compute_static_thread_mgmt_se0..3` | 0xffffffff (K `gfx_v10_0.c:6924-6927`) | All CUs, new ones included | [S] |
| KFD (topology, CRAT, MQD CU masks from `cu_info->number` / `bitmap`: K `amdkfd/kfd_mqd_manager.c:112-150`, `kfd_topology.c:2170`, `kfd_crat.c:2299-2307`) | `cu_info` | Would be stale, but **KFD is not built in ArielOS** (`CONFIG_HSA_AMD` is not set, the tree's `.config:3417`) | [S] |
| TCP / SQC harvest registers | `gfx_v10_0_tcp_harvest()`, not run on 10.1.3 (above) | Whatever firmware left | [O] |
| WGP power gating | `pg_flags = 0`, `cg_flags = 0` for IP 10.1.3 / 10.1.4 (K `amdgpu/nv.c:871-874`): the driver asks for no gating | No kernel gating state to update; the 16 extra CUs, once on, are never gated by the driver | [S] the flags; [I] the consequence |
| RLC clear state (CSB), golden registers | `gfx_v10_0_init_csb()` in `rlc_resume()` (K `gfx_v10_0.c:5567-5586`) | No CU count found in the GFX10 path read; not exhaustive | [I] |
| Scratch | No kernel scratch ring for user queues; user space sizes scratch (section 3) | — | [S] |

Lowering before init is already in the kernel: `amdgpu.disable_cu=se.sh.n,...`
(K `amdgpu/amdgpu_drv.c:571-575`, parsed by `amdgpu_gfx_parse_disable_cu()`,
K `amdgpu/amdgpu_gfx.c:109-139`). On GFX10 bit n of each mask is written into `INACTIVE_WGPS`
(K `gfx_v10_0.c:10078`), so **n is a WGP index, not a CU index** (n = 3 turns off CUs 6-7) [S]. It
writes only `GC_USER_SHADER_ARRAY_CONFIG`, not `SPI_PG_ENABLE_STATIC_WGP_MASK`, and `cu_info`
follows it, so the count user space sees is right [S]; that the dispatcher stops using the WGP is
[O] (its purpose, never measured here). ArielOS builds amdgpu in (`CONFIG_DRM_AMDGPU=y`), so this
would be a kernel command-line parameter [S].

Raising before init is the clean form [I]: a write of CC (and SPI / RLC, section 1) per SA in
`gfx_v10_0_constants_init()` before `get_cu_info()` (or in `get_wgp_active_bitmap_per_sh()`'s
caller) makes `cu_info`, `AMDGPU_INFO` and every user-space reader agree from the first open, and,
being in hw_init, survives resume and GPU reset. The community's patched amdgpu does exactly this
at init, gated by the BC-250's PCI ID 0x13FE and a module parameter `bc250_cc_write_mode` (3 =
clear every SA), and its log shows `active_cu_number 40` and RADV `num_cu = 40` (ED,
"Verification"; CC `src/bc250cc/infrastructure/cu_kernel_unlock.py:1-18`). That patch is GPL-2.0
(per its README; GitHub shows no licence file) and its repository was archived 2026-09-17: facts only, not read, not copied; Ariel's
patch is written from the kernel functions above (the kernel itself is GPL-2.0 and Ariel's kernel
patches are already GPL by nature, `os/br2-external/patches/linux/`).

Changing the count later, at run time (the per-title choice), needs `cu_info` recomputed under the
driver: re-running the per-SA loop of `get_cu_info()` while the GPU is idle, from a debugfs or
sysfs entry of Ariel's own patch [I]. The live user-space route (UMR over debugfs `amdgpu_regs`,
which supports SE / SH bank selection, K `amdgpu/amdgpu_debugfs.c:79-113`, `:1622`) changes the
hardware but not `cu_info` [S], which is why CC refuses a live write when the kernel already set the
count ("a live write would change the routing underneath a driver that already counts those CUs",
CC `cu_kernel_unlock.py:4-8`).

## 3. What Ariel and its Mesa paths assume about the count

| Place | What it does with the count | At 40 | Mark |
|---|---|---|---|
| `sdk/src/draw.c:40-70` | Since 2026-12-12 `min_good_cu_per_sa` = the smallest per-SA popcount of `cu_bitmap` (Mesa's `num_cu / (SE*SA*2) * 2`, M `common/ac_gpu_info.c:1280-1288`, where its max - min <= 2 assumption holds); an empty SA, an odd count or a sum other than `cu_active_number` refused | 6 -> 10 (40); **8 at 36** (SAs 10 / 8 / 10 / 8) | [S] |
| `sdk/src/draw.c:479-489` | Legacy VS late alloc = `min_good_cu_per_sa * 4`, CUs 2-3 masked | 24 -> 40 waves at 40; 32 at 36 (6-bit field, fits) | [S] |
| `tools/shaderc/ariel_shaderc.c:1265-1272`, `:2050-2054` | **Hard-coded `min_good_cu_per_sa = 6`** for gfx1013; the NGG GS late alloc and `GE_PC_ALLOC` are computed at compile time into the `.json` (RADV's values for the reference device) | Since 2026-12-12 the blob carries 0 and the loader fills them from the device (`sdk/PROPOSAL-ngg-late-alloc.md`): RADV's formula from the device; equal to RADV's value on maps within Mesa's assumption; compared with RADV at 24, 36 (v4 map) and 40 on the drm-shim, 0 unexpected (`tests/graphics/radv_ref/cu36`, `cu40`) | [S] |
| `sdk/src/compute.c:217-227` | `cu_per_se = cu_active_number / SE` for `FORCE_SIMD_DIST` (`cu_per_se % 4`); CU mask 0xffffffff | 12 -> 20 at 40, % 4 = 0: no change. **At 36: 18, 18 % 4 = 2, so `FORCE_SIMD_DIST` turns on** for one-wave groups (as RADV would on the same count) | [S] |
| `sdk/src/compute.c:270-279`, `sdk/src/draw.c:317-345` | `COMPUTE_TMPRING_SIZE` 0: Ariel's own shaders never use scratch; shaderc refuses scratch (`ariel_shaderc.c:1551-1553`) | No scratch sizing to change | [S] |
| `system/libs/agc_shader.c:1091-1092` | Reads a PS5 shader's `scratch_size_dw_per_thread`; no `TMPRING` sizing found in `system/libs` | A title's scratch ring is the title's | [O] whether a title sizes scratch from a CU count it gets from the system |
| `shell/launcher/launcher.c:2543` | The Settings facts show `cu_active_number` | Shows 40 only if `cu_info` says 40 | [S] |
| Fixtures: `tests/graphics/draw_ib_test.c:70` (`BOARD_CU 24`), `system/test_agc_submit.c:1065`, `:1231`, `docker/mesa/gfx1013_device.inc:52-58` (24, 0x3f) | Offline checks against RADV on the drm-shim | A 40-CU check needs a second device file | [S] |
| RADV (reference) | `num_cu` and `cu_mask` from `cu_bitmap` at device creation (M `common/ac_gpu_info.c:1222-1245`); `max_scratch_waves = max(32 * max_good_cu_per_sa * SA * SE, 32)` (`:1627`); `TMPRING_SIZE.WAVES` = that count, "WAVES means NUM_RECORDS" (M `common/ac_shader_util.c:1054-1079`) | Read once at device creation: a process opened before a change keeps the old count. `max_good_cu_per_sa` = `DIV_ROUND_UP(num_cu, 8) * 2` (`:1285-1286`): 6 at 24, **10 at 36** (differs from min 8) and at 40, so `max_scratch_waves` 768 -> 1280 at both 36 and 40 | [S]; that hardware with more CUs than `WAVES` slots waits for a slot instead of overflowing is [I] |

Nothing in ACO or LLVM's code generation depends on the CU count [I: no CU-count input found in
shaderc's compile path besides the late-alloc values above].

## 4. The BC250 Control Center and the other community projects

| Project | Licence | Used here |
|---|---|---|
| BC250 Control Center (`movacx/bc250-control-center`) | **MIT** (`LICENSE`; GitHub reports MIT) | Read (Python, facts below); nothing copied |
| `duggasco/bc250-40cu-unlock` (kernel patch, health test) | GPL-2.0 per its README only (GitHub reports no licence); archived 2026-09-17 | Not read; facts via ED only |
| `WinnieLV/bc250-cu-live-manager` (UMR, live) | No licence grant (GitHub: none; CC's notices: "no license grant recorded") | Not read |
| elektricM `amd-bc250-docs` | "Other" | Read for facts only |

Facts (other boards, unverified here; `docs/DECISIONS.md` 2026-12-11: every one validated on this
board before use):

- The live route writes three registers: `CC_GC_SHADER_ARRAY_CONFIG`,
  `SPI_PG_ENABLE_STATIC_WGP_MASK`, `RLC_PG_ALWAYS_ON_WGP_MASK` (CC `cu_repository.py:592-596`; ED).
- The kernel route sets the count at amdgpu load, and the driver then reports 40 (ED, dmesg sample:
  `CC=0xfff80000->0xffe00000 SPI=0x00000007->0x0000001f` per SE / SH, then
  `SE 2, SH per SE 2, CU per SH 10, active_cu_number 40`).
- CC models the table as four rows (SE0.SH0 .. SE1.SH1) of 5 WGPs, a row mask 0x00-0x1f; "factory"
  = 0x07 in every row (CC `frontends/desktop/core/cu_balance.py:20-22`,
  `src/bc250cc/infrastructure/cu_dashboard.py:158-169`).
- One community measurement: throughput follows the weaker shader engine (20 CUs on one SE and 18 on
  the other perform like 18 + 18) (CC `cu_balance.py:1-9`, "Old Lamer, June 2026, FurMark").
- Numbers (ED, duggasco's A/B on other boards): compute 1.61x at 1500 MHz (llama pp512), board
  power 95 W -> 125 W at 1500 MHz, ~181 W snapshot at 2 GHz; graphics +4.4 % (glmark2); 40 CUs at
  2 GHz on stock cooling 96-107 C and throttling.
- Not every board runs 40: "a defective CU passes enumeration and fails under compute load"; the
  harvest map (contiguous or scattered) does not predict it; n = 58 survey, contiguous common (ED,
  "Selective CU Masking", "Read Your Harvest Map First").
- The author reports this board passed the community's unlock tests at 40 CUs with 1000-1500 MHz
  under Bazzite and CC (`docs/BOARD-FACTS/community-and-milestones.md:13-16`); 2000 MHz not tried.

## 5. Risks

**Power.** S9's budget is 93 W on `Power[1]` (`docs/DECISIONS.md` 2026-12-01), the ceiling of
L1 at 2000 MHz on 24 CUs (92.702 W). M-P (`sdk/PROPOSAL-power-policy.md`, "Facts") is activity per
cycle summed over SEs, so the per-instruction terms carry over [I], but its constant and clock
terms (`4.02402 + 0.0213915 f`) were fitted with 12 WGPs powered; with `pg_flags = 0` (no driver
gating) the 8 extra WGPs add clock-proportional and leakage power even idle [I]. So: (a) M-P must be
refitted at the new count before the policy runs there [O]; (b) under the same 93 W a 40-CU load
will get a lower clock than 2000 MHz (the community's +30 W at 1500 MHz on board power is a pointer,
not our rail) [I]. More CUs at a lower clock is the PS5's own trade (36 CUs at up to 2.23 GHz under
a power model) [I].

**Thermal.** S9's backstop latches 1000 MHz at 85 C (`PROPOSAL-power-policy.md` 5A); the community
saw 96-107 C at 40 CUs / 2 GHz on stock cooling (ED). The backstop protects; it does not make 40
at 2000 usable [I].

**Why the 16 are off, and bad CUs.** Unknown for this board: binning for defects or product
segmentation [O]. The CC value is fuse-derived (K names it `efuse_setting`), so the 16 were
switched off at manufacture [S/I]; nothing says they passed test. A bad CU can be silent (wrong
results) rather than a hang (ED) [I for this board].

**Detection (a per-CU test).** Ariel already has the base: `tests/compute/hwid.s` /
`hwid_test.c` record each wave's `HW_ID1` (SE, SA, WGP, SIMD) and the kernel's `cu_bitmap`
coverage (`tests/compute/README.md:305-356`). A health test extends it [I]: each wave runs a fixed
workload with a known answer (VALU float and integer chains, LDS write-read, a global load / store,
an image sample) and writes its result next to its `HW_ID1`; the host checks every wave and groups
failures by (SE, SA, WGP); pass = every one of the 20 WGPs covered by at least N waves and no
wrong result; run at 1000 and 2000 MHz (marginal silicon fails at speed, [I]). Control: the
offline selftest feeds a result table with one wrong answer on one WGP and must name that WGP
(as `hwid_selftest.c` does for coverage), and a run with one WGP left out of the mask must fail
coverage. Because only whole WGPs can be masked, a bad CU costs its WGP pair [S].

**Stale state.** A count changed while a process holds the device leaves that process with the old
`cu_active_number` (draw.c, RADV) [S]; a GPU reset or resume re-reads the registers through
hw_init [S], so whatever the CC register holds then becomes the count [I]. The hardware state after
a reset (CC back to the fuse value or not) is [O].

**Hang risk.** Writing CC / SPI / RLC while waves run was not tried here; Ariel's rule after two
freezes (`docs/SESSION-CONTROL.md`; memory notes on the CONTEXT_CONTROL and cross-queue freezes):
GPU register writes from a new place run first with the author present [O].
