# Proposal: the NGG vertex shader's late alloc filled by the loader, not carried by the blob (2026-12-12)

Status: **approved 2026-12-12** (the author: "Prossiga, a referência RADV com 36 CUs entra no S11": 1A, 2A, 3A, 5 (B2 before such maps), 6 and 7 as recommended; 4: check 5, the 36-CU drm-shim RADV reference, is part of S11). Power track step S11 (`TODO/power.md`).
Patch 0005 (`research/bc250-cu-count.md`, `research/bc250-cu-count-control.md`) boots the board
with a CU count other than 24. At 36 CUs every prebuilt NGG vertex shader blob is refused, so the
launcher does not start and no title runs (Ariel's DCC decompress pass uses one). S11 cannot land
on `main` until the SDK handles a count chosen at boot. This proposal chooses how. No SDK call
changes; what changes is what the loader accepts from an `.asb` v6 blob and what it computes itself.
Line numbers are `power`'s at the 2026-12-12 commit.

## What is needed

A vertex shader blob built once must load and draw correctly on any CU count the user's WGP map
gives, with the device-dependent registers set for the running device, and a blob that is wrong in
anything the compiler decides must still be refused.

## Facts (with sources)

C = Ariel's code, M = Mesa 26.2.6 (`/opt/src/mesa-26.2.6/src/amd` in `ariel-mesa:26.2.6-f44`,
read 2026-12-12), K = the kernel, B = the board, L1 / L3 = the evidence levels of
`docs/PS5-ALIGNMENT.md`, H = a hypothesis.

### How the blob is built and what it carries

| Fact | Source |
|---|---|
| shaderc fixes the device inputs for gfx1013 at **compile time**: `min_good_cu_per_sa = 6`, `pc_lines = 1024`, `spi_cu_en = ~0` (the board's 24-CU values, as RADV prints them on the drm-shim) | C, `tools/shaderc/ariel_shaderc.c:1264-1272` |
| For an NGG VS it calls `ac_compute_late_alloc(&info, ngg true, no culling, no scratch)`, writes `RSRC4_GS = ac_apply_cu_en(CU_EN 0xffff \| LATE_ALLOC_GS(late))` and `GE_PC_ALLOC = OVERSUB_EN \| NUM_PC_LINES(pc_lines / 4 - 1)` (0 with no late alloc) into the JSON's `ngg` object, RADV's formulas | C, `ariel_shaderc.c:2050-2057`; M, `vulkan/radv_shader.c:1838-1858` |
| `tools/asb_pack.py` packs the JSON's ten `ngg` registers into `.asb` v6 in blob order, `ge_pc_alloc` and `spi_shader_pgm_rsrc4_gs` last | C, `tools/asb_pack.py:56-62`, `235-237`; `sdk/include/ariel/gfx.h:152-164` |
| 23 versioned NGG JSONs, every one with `spi_shader_pgm_rsrc4_gs` 0x0018ffff; the `.asb` files are made by `make` from them (the three committed `.asb` are compute blobs of `tools/radv-compare/`) | C, `git ls-files` (2026-12-12); `shell/Makefile:115` (the `%.asb` rule) |
| The DCC pass's `tri_vs.asb` is embedded by `system/Makefile:50-51` (`blob2c.py ../tests/graphics/tri_vs.asb`) with no rule there to make it: in a dev tree a stale blob can be embedded. The image builds make it first (`ariel-run.mk:30-35`, `ariel-launcher.mk:38-40`) | C |
| The other eight NGG registers are compile-time state (subgroup sizes, `GE_CNTL`, stages, index format), checked by field rules with no device input | C, `sdk/src/gfx.c:85-125` |
| `ngg_check()` range-checks the two device words only ("bits above"); `ariel_vs_init()` then requires both to equal the device's | C, `gfx.c:118-122`; `sdk/src/draw.c:471-482` |
| At draw time `GE_PC_ALLOC` is already the loader's own value (`vs->ge_pc_alloc`); `RSRC4_GS` is the blob's copy; `RSRC3_GS` (CU_EN with CUs 2-3 masked) is the loader's | C, `draw.c:623-625` |
| The legacy VS carries neither: `SPI_SHADER_LATE_ALLOC_VS`, `RSRC3_VS` and `GE_PC_ALLOC` are computed in `ariel_vs_init()` from the device | C, `draw.c:451-461`, `642-644` |
| Compute blobs carry no CU-dependent register: `FORCE_SIMD_DIST` is set at load from `cu_active_number / num_se` (Mesa's rule, a performance hint: "This has shown some good improvements if # of CUs per SE is not a multiple of 4"); the CU masks are all ones | C, `sdk/src/compute.c:217-226`; M, `common/ac_gpu_info.c:2451-2477` |
| PS `RSRC3` / `RSRC4` CU_EN are constants (0xffff) | C, `draw.c:125-137` |

### Why the refusal exists

| Fact | Source |
|---|---|
| Added with `.asb` v6 ("NGG step 2", 2026-11-05): "the loader checks them ... and compares the device-dependent ones with the device" | `git log -S "compiled for another device"` |
| Its proposal chose that shaderc writes the register values into the blob and "the loader checks each against its field rules and the device" (option 3A); the alternative 3B ("the blob carries the inputs, the SDK computes the registers") was rejected because "what the hardware sees is not in the blob" | `sdk/PROPOSAL-ngg.md:121-125` |
| The refusal's own comment: "The blob carries the values of the device it was compiled for: they must be this device's" | C, `draw.c:474-475` |
| Its test: the same blob on a device with `min_good_cu_per_sa` 5 must fail with "compiled for another device" | C, `tests/graphics/draw_ib_test.c:1280-1289`; `tests/graphics/README/canonical-va-ngg.md:75` |
| Nothing records a hazard the refusal guards beyond "the device the blob was made for": late alloc is not part of the shader code (ACO's output has no CU-count input) | `research/bc250-cu-count/facts.md`, section 3 (last line, [I]) |

### What the values depend on

| Fact | Source |
|---|---|
| `ac_compute_late_alloc` on GFX10: none if `min_good_cu_per_sa <= 2` ("CU masking can decrease performance and cause a hang with <= 2 CUs per SA") or with scratch; else `min_good_cu_per_sa * 4`, capped at 64 for NGG ("to prevent a hang (hw bug) on gfx10"); CUs 2-3 masked out of the VS / GS CU_EN ("to prevent a hw deadlock") | M, `common/ac_shader_util.c:786-831` |
| "These limits are estimated because they are all safe but they vary in performance" (the per-SA wave limit) | M, `ac_shader_util.c:810-811` |
| `min_good_cu_per_sa = num_cu / (num_se * max_sa_per_se * 2) * 2`, under the stated assumption "On GFX10, only whole WGPs (in units of 2 CUs) can be disabled, and max - min <= 2" | M, `common/ac_gpu_info.c:1281-1289` |
| Ariel uses the same formula from `cu_active_number` | C, `draw.c:40-42` |
| `GE_PC_ALLOC` depends on the CU count only through "late alloc or not": `pc_lines` is fixed (1024 for gfx1013) | C, `draw.c:44`, `460-461`; M, `radv_shader.c:1858` |
| `RSRC4_GS.CU_EN` is 0xffff unless `AMD_CU_MASK` sets `spi_cu_en` (`ac_apply_cu_en`); Ariel has no such setting | M, `ac_shader_util.c:1012-1021`, `ac_gpu_info.c:79`; C, `ariel_shaderc.c:1271` |
| Values: 24 CUs -> min 6, `RSRC4_GS` 0x0018ffff; **36 (v4 map 0x1f,0x0f,0x1f,0x0f) -> 8, 0x0020ffff**; 40 -> 10, 0x0028ffff; `GE_PC_ALLOC` 0x1ff in all three | C, the formulas above; B, the launcher's refusal at 36 (`research/bc250-cu-count/board-results.md`, "The launcher does not start at 36 CUs") |
| The per-SA CU bitmap is in `AMDGPU_INFO_DEV_INFO` (`cu_bitmap[se][sa]`), right at 36 / 40 (only `cu_ao_mask` packs wrongly); RADV reads it into `cu_mask` at device creation | K, `amdgpu_kms.c:972-987`; M, `ac_gpu_info.c:1222-1245`; `research/bc250-cu-count/facts.md` section 2 |

### Is the formula right for the user's maps?

The user's map allows any WGPs per SA, at least one (`research/bc250-cu-count-control.md`, "Rules
on the map"): Mesa's assumption (max - min <= 2 CUs per SA) no longer holds in general.

| Map (WGP masks SE0.SA0, SE0.SA1, SE1.SA0, SE1.SA1) | CUs per SA | Formula | True minimum | Result |
|---|---|---|---|---|
| 0x07 x 4 (factory) | 6 6 6 6 | 6 | 6 | same |
| 0x1f, 0x0f, 0x1f, 0x0f (v4, 36) | 10 8 10 8 | 8 | 8 | same: max - min = 2, Mesa's assumption holds |
| 0x1b, 0x0f, 0x1f, 0x0f (a gap at position 2) | 8 8 10 8 | 8 | 8 | same: the count per SA is what enters |
| 0x1f, 0x03, 0x1f, 0x1f (34) | 10 4 10 10 | 8 | 4 | **differs**: late alloc 32 where the weakest SA has 4 CUs |
| 0x1f, 0x01, 0x1f, 0x1f (32) | 10 2 10 10 | 8 | 2 | **differs**: Mesa's rule turns late alloc and the CU 2-3 mask off at <= 2 CUs per SA ("cause a hang"); the formula keeps both on |

So the formula is right only for maps within Mesa's assumption. The per-SA minimum from
`cu_bitmap` equals it there and follows Mesa's safety rule outside it. Whether a limit above the
weakest SA's size is actually unsafe is not known (no source covers such a map): H.
**The CU 2-3 deadlock mask on a map with WGP 1 off.** Whether `CU_EN` bits 2-3 name the physical
positions or the n-th present CU when a position is off is not stated in any source read; RADV
applies the same mask on every harvested chip. The v4 gap map 0x17,0x0f,0x1d,0x0f turns off WGP 1
of SE1.SA0, which is CUs 2-3 (`research/bc250-cu-count/board-results.md:157`). If the bits are physical, the mask
protects nothing in that SA and late alloc runs there on every present CU, the case Mesa's comment
calls a hw deadlock. Only compute ran on that map (`wgp_health`, `hwid`); no NGG draw with late alloc
did. Not known: a board case (Checks, B2) and To decide 5.

### When the count can change

| Fact | Source |
|---|---|
| Patch 0005's map is the module parameter `ariel_wgp_mask`, permission 0444 (read-only at run time); amdgpu is built in, so it is a boot argument | C, `os/br2-external/patches/linux/0005-drm-amdgpu-gfx10-cyan_skillfish-wgp-count.patch:214`; `research/bc250-cu-count-control.md`, "Open" |
| `cu_info` is refilled at every hw_init (resume, GPU reset) from the same parameter, so the same count | K, `gfx_v10_0.c:7484-7587`, `10122-10180` (`research/bc250-cu-count/facts.md` section 2) |
| Ariel reads `AMDGPU_INFO_DEV_INFO` once at device open; `ariel_gfx_device_init()` derives from that copy | C, `sdk/src/device.c:118`; `draw.c:33-46` |
| **So today a value computed once from the device info at open is enough.** The approved per-title count (4A, "the count chosen at title launch", through a run-time entry, option 1C) ends that: it changes `cu_info` while the launcher holds an open device and loaded `ariel_vs` objects (its UI shaders), whose `RSRC4_GS` / `GE_PC_ALLOC` / `RSRC3_GS` were filled at load. Who re-queries the device and re-initialises those objects then (the launcher on the title's exit, or the runtime before the title opens the device) is open: To decide 6 | `docs/DECISIONS.md` 2026-12-11 (CU count approved); `research/bc250-cu-count/proposal.md`, "To decide" 4 |

### The PS5 side

| Fact | Level / source |
|---|---|
| A PS5 title's geometry shader header carries, of SH registers, `PGM_LO/HI`, `PGM_RSRC1/2` and two `SPI_SHADER_PGM_CHKSUM_GS` entries: **no `RSRC4_GS`, no late alloc** (title A's 3 geometry shaders, logged by Ariel's `sceAgcCreateShader`) | B (Ariel's log of title A's binaries, `20261107-191530-system`); `research/libSceAgc-spec/command-buffer-and-shaders.md:133-140` |
| Late alloc and `GE_PC_ALLOC` come from a library call, `sceAgcGetGsOversubscription(regs[2], gs, budget, factor)`, which the title makes (titles A and C import it) and whose register pairs the title writes itself. Its inputs are the shader's context registers, a budget and a factor; **no CU count** in either reference's formula | L3 (OpenAGC `game_compat.c:1332`, AnyPS5 `GsOversubscription.cpp:62`); `research/libSceAgc-spec/lots-12c-12d.md:59-80`; C, `system/libs/agc_shader.c:553-660` |
| Ariel's internal default SH group holds `SPI_SHADER_PGM_RSRC4_GS` (SH 0x81) = 0, applied before a title's buffers (an unmeasured assumption). The value is Ariel's choice: no late allocation, which can deadlock (Mesa `ac_shader_util.c:795-829`); no source gives the console's | `research/clean-room/agc-defaults.md` section 5 (since 2026-12-22; the value did not change); `docs/PS5-ALIGNMENT.md`, the `ariel_cmd_gfx_system_preamble()` row |
| The PS5 has one CU count (36, the author's figure in `docs/DECISIONS.md` 2026-12-11); `docs/PS5-ALIGNMENT.md` has no row on it. A title binary compiled for one device can therefore never meet another: whether PS5 tools bake a CU-derived value anywhere is not observable and not known | `docs/DECISIONS.md` (CU count approved) |
| Who sets late alloc for a title that never calls `GetGsOversubscription`: the default above, as far as Ariel's sources go; the console's own behaviour is not known | — |

Reading, with the level of each part: title A's three geometry shader headers carry no `RSRC4_GS`
(B: Ariel's log of the title's binaries, `command-buffer-and-shaders.md:133-140`; three shaders of
one title, not a rule); late alloc is set through `sceAgcGetGsOversubscription` from the title's
budget and factor (L3, two references); a title that does not call it gets `RSRC4_GS` 0 from the
internal defaults Ariel applies (Ariel's choice, `research/clean-room/agc-defaults.tsv`, unmeasured
as the console's behaviour). **On the PS5 nothing is derived from the device automatically**: the
title asks, or gets
0. Ariel's blob carrying `RSRC4_GS` / `GE_PC_ALLOC` was RADV's shape (per-shader precomputed
registers), not a PS5 fact. Titles are not affected by any option here: their `RSRC4_GS` is their own.

## Options

### 1. Where the device-dependent NGG values come from

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The loader fills them from the device, RADV's values.** `ariel_vs_init()` computes `RSRC4_GS = CU_EN 0xffff \| LATE_ALLOC_GS(device)` and stores it into `vs->ngg[ARIEL_NGG_SPI_SHADER_PGM_RSRC4_GS]` (so readers of `vs->ngg[]`, `tests/agc/agc_draw.c:18-20` among them, get the device's value), and uses its own `GE_PC_ALLOC` (already so at draw), from the values `ariel_gfx_device_init()` computed once at device open, as it already does for the legacy VS and `RSRC3_GS`. The blob keeps only compile-time state; the check narrows to it | Outside the binary, as on the PS5 (title A's headers, level B); the value is RADV's (rule 5): at 24 CUs every register equals today's and RADV's; one rule for the legacy and NGG paths; any map, any count, one blob | Reverses half of `PROPOSAL-ngg.md` 3A for two words: "what the hardware sees" for those two is the loader's, not the blob's. The PS5 derives nothing from the device; Ariel does, as RADV |
| B | The diagnostic's form: accept a blob whose `RSRC4_GS` differs only in `LATE_ALLOC_GS`, write the device's value; any other difference still refused | The smallest diff (`diag-latealloc.patch`, measured with title F at 36) | The blob still claims a device value it does not get; a `GE_PC_ALLOC` difference stays refused, and it happens whenever late alloc turns off (a map with an SA of one WGP gives `GE_PC_ALLOC` 0 against the blob's 0x1ff): the same failure for those maps |
| C | Blobs per CU count, or built at the first boot after a map change | Each blob exact for its device, the check unchanged | shaderc needs Mesa (the `ariel-mesa` image on the dev PC); nothing in `os/` puts it on the board, so "at first boot" is not possible; per count, the value depends on the per-SA minimum of any user map, so the set is open-ended; the PS5's binary carries no such value |
| D | Keep refusing | Nothing changes | S11 cannot land; the launcher only starts at 24 |
| E | **The PS5's shape**: late alloc 0 and `GE_PC_ALLOC` 0 by default (Ariel's internal default, no console source), plus an explicit SDK call mirroring `sceAgcGetGsOversubscription(budget, factor)` that a program uses to ask for more | Closest to the PS5 model (the program asks or gets 0; nothing derived from the device); no device dependence at all | An SDK API addition (rule 4: its own proposal); breaks equality with RADV at 24 for every Ariel program that does not call it (late alloc 24 -> 0: RADV's state no longer the reference without a new expected difference), and a performance change for the launcher and the DCC pass, not measured. The budget-to-value formula is level 3 only |

### 2. What the blob's two words become under A

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Zero, "the loader's".** `asb_pack.py` writes 0 for `ge_pc_alloc` and `spi_shader_pgm_rsrc4_gs` (its JSON range checks, `tools/asb_pack.py:291-294`, stay: they check shaderc's record); the loader refuses any other value ("filled by the loader; rebuild the blob"), in `ngg_check()` (`sdk/src/gfx.c`, the blob's structural rules, before any device input). The JSON keeps shaderc's RADV values for `radv_cmp` (rule 5 at 24) | The blob carries no device value, as title A's binaries; a stale blob is named, not silently patched; layout and version unchanged | Every NGG `.asb` is rebuilt (all are `make` outputs; no NGG `.asb` is versioned). Whether any `.asb` outside the tree exists is not known; none is known |
| B | Kept as shaderc writes them (the 24-CU values); the loader ignores `LATE_ALLOC_GS` and `GE_PC_ALLOC`, requires `CU_EN` 0xffff and no other bit | No rebuild | A word in the blob that never reaches the hardware |

### 3. The per-SA minimum

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **From `cu_bitmap`**: `min_good_cu_per_sa` = the smallest `popcount(cu_bitmap[se][sa])` over the `num_se x sa_per_se` SAs. `ariel_gfx_device_init()` **refuses** (returns -1, named) a device where any SA's bitmap is empty, a popcount is odd (GFX10 switches whole WGPs: K `gfx_v10_0.c:10104-10120`; an odd count means a bitmap Ariel does not understand), or the popcounts do not sum to `cu_active_number` | Equal to Mesa's formula on every map within Mesa's assumption (the factory map, v4's 36, 40); on the others it follows Mesa's own safety rule (no late alloc, no CU 2-3 mask at <= 2 CUs per SA); an inconsistent report stops instead of guessing | A deviation from Mesa's formula, outside the maps Mesa covers; to record in `draw.h`. A fallback to Mesa's formula on an inconsistent report is the alternative to refusing (not recommended: it hides the inconsistency) |
| B | Keep Mesa's formula; the map rules (`bc250-cu-count-control.md`) refuse maps with max - min > 2 CUs per SA | Mesa's formula unchanged | Takes from the user the freedom to switch off one bad WGP in a full map (5, 4, 5, 5 WGPs is refused) |

3A's impact on fixtures: `tests/graphics/draw_ib_test.c:2686-2696` builds a fake device with only
`cu_active_number` set; it must fill `cu_bitmap[se][sa]` = 0x3f in the four SAs (the board's
factory report, `research/bc250-cu-count/facts.md:66`), or its `min_good_cu_per_sa == 6` check and the
RADV comparison fail (3A would refuse the device). The hand-built `struct ariel_gfx_device`s
(`system/test_agc_submit.c:1065`, `:1231`, `tests/core/ctxstate_probe.c:388`) set
`min_good_cu_per_sa` directly and do not call `ariel_gfx_device_init()`: unaffected.

## Recommendation

1A, 2A, 3A. The loader fills `SPI_SHADER_PGM_RSRC4_GS` and `GE_PC_ALLOC` of an NGG vertex shader
from the device with RADV's formula, as for the legacy VS; computed once in `ariel_gfx_device_init()`
(enough while the count changes only at boot); the per-SA minimum from `cu_bitmap`; the blob's two
words 0. The values stay outside the binary, as on the PS5, and are RADV's (rule 5), with no extra
layer (no per-count blob sets, no patching of a value the blob claims). It is not the PS5's model in
full: the PS5 derives nothing from the device (the title asks or gets 0); that is option 1E, a real
choice, not recommended because it breaks equality with RADV at 24 and needs an API proposal. The
cost of 1A: the two words are no longer "what the hardware sees is in the blob" (`PROPOSAL-ngg.md`
3A) and `ariel_vs_init` grows by a few lines; the `ngg` array keeps ten entries.

Also proposed, a build fix: `system/Makefile`'s `libs/sys_blobs.c` rule gets a rule (or a sub-make)
that makes `../tests/graphics/tri_vs.asb` / `tri_fs.asb` from their JSON and code, so a dev tree
cannot embed a stale (non-zero-word) blob in the DCC pass.

## Checks

CPU (offline, `make -C system check` and the graphics tests):
1. `draw_ib_test`, the device sweep: the same NGG blob through `ariel_vs_init()` on `min_good_cu_per_sa`
   6 / 8 / 10 / 2 gives `RSRC4_GS` 0x0018ffff / 0x0020ffff / 0x0028ffff / 0x0000ffff and
   `GE_PC_ALLOC` 0x1ff / 0x1ff / 0x1ff / 0, `RSRC3_GS` CUs 2-3 masked except at 2; `vs->ngg[RSRC4_GS]`
   holds the device's value. At 6 the whole state stays equal to RADV's reference (the existing
   five-draw comparison, 0 unexpected differences). **Controls** (mutations, each must fail a row):
   late alloc from a fixed 6 (fails 8 / 10 / 2); `GE_PC_ALLOC` not cleared with late alloc 0 (fails 2);
   the CU 2-3 mask kept at 2 (fails 2). Under 2A the blob's words are 0, so "copy the blob's value"
   is not a useful mutation (it gives 0 on every row, caught by any row). The 64 cap (`draw.c:476`)
   cannot be reached on this board (40 CUs: at most 10 x 4 = 40); it stays, untested by the sweep.
2. The refusal still sees a real mismatch: a blob with a compile-time NGG field changed (`GE_CNTL`
   `VERT_GRP_SIZE` off by one) or a non-zero `RSRC4_GS` / `GE_PC_ALLOC` word (2A) is refused, each
   with its message; replaces today's `min_good_cu_per_sa = 5` case (`draw_ib_test.c:1280-1289`),
   whose blob now loads. **Control**: the same blob with the field restored loads.
3. `ariel_gfx_device_init()` from `cu_bitmap`: the five maps of the table above give 6, 8, 8, 4, 2;
   an empty SA, an odd popcount and a sum other than `cu_active_number` are refused. **Controls**:
   Mesa's `num_cu` formula (the mutation) gives 8 for 0x1f,0x03,0x1f,0x1f and for 0x1f,0x01,0x1f,0x1f
   and fails; a loader that skips the sum check accepts the inconsistent device and fails.
4. `tests/graphics/gfx_blob_test.c:302` (comment) and `:331` (the packed `GE_PC_ALLOC` 0x1ff and
   `RSRC4_GS` 0x0018ffff become 0); the two words' refusals updated (non-zero = refused), the
   bit-flip sweep kept. `tools/asb_pack_test.py:114-115` (the JSON range refusals) stay if
   `asb_pack.py:291-294` stays; a case added: the packed words are 0 whatever the JSON holds.
5. Optional, rule 5 at the new count: a second drm-shim device file with the v4 map (36,
   `cu_bitmap` 0x3ff / 0xff) and RADV's NGG reference on it; Ariel's state at 36 equal register by
   register (`RSRC4_GS` 0x0020ffff). Needs `docker/mesa/` work; can follow S11's landing.

Board (the author's batch, one case per command):
- B1, the v4 image at 36 (0x1f,0x0f,0x1f,0x0f): the launcher starts and draws (no "compiled for
  another device"); the `phase3` NGG cases; title F smoke at 36 with the DCC pass. At 24 on main's
  image: the same cases, CRCs unchanged.
- B2, a map with WGP 1 off and late alloc on (0x17,0x0f,0x1d,0x0f: SE1.SA0's CUs 2-3 off, 8 CUs in every SA, min 8,
  late alloc 32): an NGG draw case under load (the 192-triangle mesh, many frames) and the launcher.
  Expect the same CRCs as at 24 and no hang. Failure: a hang or a wrong CRC, which would mean the
  CU 2-3 mask does not protect that SA (To decide 5). Risky (Mesa names a deadlock); the board is on
  the smart plug.

## Documents to update (same commit as the code)

`sdk/include/ariel/gfx.h` (the enum's two comments), `sdk/include/ariel/draw.h` ([M-INFO]: the
minimum from `cu_bitmap`; the stale comments at `:301-302` "checked against the device" and
`:344-347` "must be the ones this device gives ... else the blob is refused"), `sdk/src/gfx.c:82-84`
(the `ngg_check()` comment), `tests/agc/agc_draw.c:18-20` (the templates' device registers: now
the loader's), `tools/asb_pack.py` docstring (`:247-250`), `tools/shaderc/README.md` (the JSON keeps
RADV's values, the blob 0), `tests/graphics/README/canonical-va-ngg.md:75`, `sdk/PROPOSAL-ngg.md` (a
pointer to this amendment under 3A), `docs/PS5-ALIGNMENT.md` (the NGG table, row 103: late alloc
outside the binary on both sides, derived from the device on Ariel's only), `research/bc250-cu-count/board-results.md`
(the refusal paragraph), `research/bc250-cu-count/facts.md` (table section 3 row `ariel_shaderc.c`), `docs/DECISIONS.md`, `TODO/power.md`.

## To decide

1. Where the values come from: **1A** (the loader, RADV's values), 1B (the diagnostic's form), 1C
   (blobs per count), 1D (keep refusing) or 1E (the PS5's shape: 0 by default plus an explicit call
   mirroring `sceAgcGetGsOversubscription`, its own API proposal; RADV equality at 24 lost).
2. The blob's two words: **2A** (zero, refused in `ngg_check()` otherwise; NGG blobs rebuilt) or 2B
   (kept, ignored).
3. The per-SA minimum: **3A** (from `cu_bitmap`, an inconsistent report refused) or 3B (Mesa's
   formula; maps limited to max - min <= 2).
4. Is check 5 (a 36-CU drm-shim device and RADV reference) part of S11, or a follow-up after landing?
5. A map with WGP 1 off in some SA: **run B2 before such maps are offered** (recommended), or a map
   rule (WGP 1 on in every SA, or late alloc off on such maps) until it has run.
6. After the per-title count (4A via 1C) exists: who re-queries the device and re-initialises the
   launcher's loaded `ariel_vs` objects (the launcher on the title's exit, recommended for its own
   objects; the runtime opens the device after the change). Settled with 1C's step, not here.
7. The `system/Makefile` dependency for the embedded `tri_vs.asb` / `tri_fs.asb`: in the same step.

## Board results (2026-12-12)

Batch `board/2026-12-12` at the 2026-12-12 16:16 commit (main + power of the same day + title-f of 2026-12-12 14:50, the
last for title F's runtime fixes, batch only). Captures in the power folder's
`captures/20261212-s11-masks/` (`b1-*`, `b2-*`, local).

- **B1, 36 CUs (0x1f,0x0f,0x1f,0x0f): PASS.**
  - The launcher starts and runs: no "compiled for another device", no SMU error.
  - The 32 NGG cases of `tests/plans/graphics.tests` exit 0: legacy, radv and ps5v give the same
    colour and depth hashes, and the controls differ as they should. No kernel GPU error.
  - The plan was run by hand over ssh, for two tool gaps not caused by this change, both still
    open: `ariel test` does not ship `tests/graphics/tri_fs.asb`, which the commands use without
    naming it, and the A/B cases use bash `<<<`, which ArielOS's sh rejects.
  - Title F smoke with the image's own runtime and no diagnostic (title F track; record in
    `TODO/part3-title-f.md` on `title-f`): past the DCC decompress pass, no refusal, no stop in 3
    runs, the frame looks right.
    - 1000 MHz: 26.7 ms GPU a frame, 32.2 fps.
    - 2000 MHz: 16.1 ms, 48.4 fps.
    - Against 24 CUs, both with the launcher running: GPU time -23 % / -20 %, fps +24 % / +20 %.
- **B2, WGP 1 of SE1.SA0 off (0x17,0x0f,0x1d,0x0f; 32 CUs, 8 per SA, late alloc 32): PASS.**
  - The launcher starts, hwid is ok, and the 32 NGG cases exit 0 with A/B hashes equal to 36 CUs'.
  - Load: the 192-triangle grid (`cube_test --grid 4`, 2560x1440, radv VS) for five 100-frame runs
    and 88 frames of a sixth, about 30 minutes. Every run exits 0 and every logged frame has 0 wrong
    colour and depth pixels against the CPU reference. No hang; no GPU reset, ring timeout, page
    fault or SMU error in the kernel log.
  - This answers To decide 5 for this map: the CU 2-3 mask with WGP 1 off did not hang or corrupt
    the draw. Whether CU_EN bits are physical positions is still unknown; this is one map under one
    load, not a proof for every map.
