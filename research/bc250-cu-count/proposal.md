# The CU count on the BC-250: the proposal (PS5 model, options, board test plan, decisions, open questions)

Index: [`research/bc250-cu-count.md`](../bc250-cu-count.md).

Status: **approved 2026-12-11** (the author: "Prossiga com as recomendações. Sobre as CUs estou
presente, sugiro que começemos com o mesmo numero do PS5, 36"): 1A, 2A, 3A, 4A, 5 yes (the author
at the board for the first write), 6 yes; the board test's step 2 starts at **36** (the PS5's count),
40 after it. The default stays 24 until 36 is validated (2A). This part stands as the proposal
(`TODO/power.md` S11, `docs/DECISIONS.md` 2026-12-11). Board results: [board-results.md](board-results.md).

Sources (K, M, CC, ED) and marks ([S] source-cited, [I] inferred, [O] open): [facts.md](facts.md).

## What is closest to the PS5

- The PS5 has **one fixed CU count per hardware model**: 36 active CUs on a 40-CU die, at a
  variable clock up to 2.23 GHz (M. Cerny, "The Road to PS5", 2020, press level 3; the same
  source as `research/bc250-ps5-power-model.md`, not yet in `docs/PS5-ALIGNMENT.md`'s table,
  `docs/MINI-SYSTEM.md:161`). The title never chooses it.
- The count is set **below the driver, before anything runs**; the GPU's own description of
  itself (here `cu_info`) agrees with the hardware from the first open.
- A **per-title count** (`docs/DECISIONS.md` 2026-12-11, item 3) is a deviation, to record in
  `docs/PS5-ALIGNMENT.md`; a **switch during play** (item 4) has no PS5 counterpart at all.
- 36 on this die: 18 WGPs over 4 SAs of 5 = two SAs at 5 and two at 4, one of each in every SE
  (9 WGPs = 18 CUs per SE, balanced, which matters if the weaker SE sets the pace, CC's measurement).
  Which WGP stays off in each 4-WGP SA is a board choice (a bad one, if the health test finds one).

## Options

### 1. Where the count is set

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **A kernel patch to `gfx_v10_0.c`** (the next free number in `os/br2-external/patches/linux/`): for IP 10.1.3 only, a per-SA WGP mask applied in `constants_init()` before `get_cu_info()` (CC, SPI, and RLC if the board test shows it matters), from a module parameter (default: the fused value, no write) | `cu_info`, `AMDGPU_INFO`, Mesa and Ariel agree from boot; survives resume and reset (hw_init); one owner; the PS5's form (below the driver, before anything runs) | A patch to carry; writes to a fuse-backed register no kernel source writes on GFX10 ([O] it sticks); needs a reboot to change unless 1C is added |
| B | User-space writes after boot (UMR / debugfs `amdgpu_regs`), the community's live route | No kernel change; reversible without reboot | `cu_info` stays 24: every reader is wrong ([S], [facts.md](facts.md) section 2); the next reset or resume reads a count user space never saw; not the PS5's form |
| D | **The SMU owns the count**: `RequestActiveWgp` (0x18) through Ariel's debugfs message path, the count checked with `QueryActiveWgp` (0x1E), `cu_info` set to match | Firmware below the driver, the closest form to the PS5 ([facts.md](facts.md) section 1a); no write of a fuse-backed register | Unknown whether this PMFW honours it ([O]); no source shows a raise above the fused set (Van Gogh only lowers); `cu_info` still needs the driver's side (1A or 1C); undocumented firmware behaviour |
| C | 1A plus a run-time entry of the same patch (debugfs) that applies a new mask and recomputes `cu_info` while the GPU is idle | Needed only for the per-title choice and the in-play switch | Processes opened before the change keep the old count (Ariel's runtime would reopen or re-query); idle must be proven, not assumed |

### 2. The count

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **24 stays the default** (the fused value, `docs/DECISIONS.md` 2026-12-11 item 3), 36 and 40 offered once validated | Nothing changes for any title until the board test passes; 36 is the PS5's count | Two non-default values to validate |
| B | 36 only (the PS5's) besides 24 | The PS5's number exactly; 4 spare CUs to mask a bad WGP | 40 not offered |
| C | Any count in WGP steps (24-40) | Flexible | Unbalanced SEs (CC's measurement) and many states to validate |

### 3. A bad WGP

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | The health test's result decides the board's usable set once; a bad WGP is never enabled (the patch's mask leaves it off) | Simple; matches "nothing persistent until validated" | One test session with the author per board |
| B | `amdgpu.disable_cu` (stock) for bad WGPs, 1A for the rest | Stock mechanism | Two mechanisms; `disable_cu` only writes GC_USER, not SPI ([O] enough) |

### 4. The switch during play (DECISIONS item 4)

| | Form | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **Not in the first version**: the count is chosen when a title opens (1C at launch, before the title's process opens the device) | No title ever sees its count change; no idle proof needed under a running title | Item 4 postponed |
| B | In play from the overlay at a proven idle point (Ariel's runtime re-queries `AMDGPU_INFO`, recomputes `draw.c`'s values) | What item 4 asks | A title's own CU masks and scratch sizing are the title's ([facts.md](facts.md) section 3, [O]); shaderc's compiled late-alloc stays the 24 value; hang risk of register writes near a title's GPU work |

## Board test (S11's second part, after approval; author present for the first write)

1. Reads only, 24 CUs, by the author as root (debugfs needs root): through debugfs `amdgpu_regs` with
   its SE / SH bank select in the offset bits (K `amdgpu/amdgpu_debugfs.c:79-113`; UMR does the same
   if present on the image, [O]); `QueryActiveWgp` (0x1E) is **not** in this read: patch 0002 does not
   carry it, so it needs a new patch and image (the author's batch): `CC_GC_SHADER_ARRAY_CONFIG`, `GC_USER_SHADER_ARRAY_CONFIG`,
   `SPI_PG_ENABLE_STATIC_WGP_MASK` per SA; `RLC_PG_ALWAYS_ON_WGP_MASK`, `RLC_MAX_PG_WGP`,
   `GCRD_SA_TARGETS_DISABLE`, `UTCL1_UTCL0_INVREQ_DISABLE` per SA; the dmesg line
   `active_cu_number`. Expect CC 0xfff80000, SPI 0x07 (the community's); anything else stops the
   plan.
2. The patch's boot with 40 (or 36). This needs a patched kernel, so a new image built from one
   commit in the author's batch (`docs/WORKFLOW/parallel-tracks.md`, "Board sessions"); `docs/DECISIONS.md`
   2026-12-11 item 2 says "40 CUs until the next boot": with 1A that holds as "until the next
   boot without the module parameter" (the parameter on the command line, nothing persistent);
   a live write without a new image (1B) is what the decision's wording describes, and is the
   deviation this draft argues against. To be confirmed by the author (To decide 6).
   Then: `cu_info` 40, `cu_bitmap` 0x3ff per SA, `hwid` covering 20 WGPs.
3. The health test at 1000 and 2000 MHz, then the project's GPU tests, power (`Power[1]`, the
   track's averaged window) and temperature at L1, then title F's measurement at 1500 / 2000.

## To decide

1. Where: **1A** (kernel patch before `get_cu_info()`), 1B (user space after boot), 1C (1A plus
   a run-time entry) or 1D (the SMU's `RequestActiveWgp`; recommended only if step 1's
   `QueryActiveWgp` read and a first request show the PMFW obeys it).
2. The count: **2A** (24 default; 36 and 40 once validated), 2B (24 and 36) or 2C (any).
3. A bad WGP: **3A** (the health test's set, never enabled) or 3B (`amdgpu.disable_cu`).
4. The in-play switch: **4A** (not in the first version; the count chosen at title launch) or 4B.
5. May the first register write (step 2 of the board test) run only with the author at the board?
   **Recommended: yes** (a new GPU register writer; `docs/SESSION-CONTROL.md` 2.6).
6. The board test's step 2 on a new image from one commit (the module parameter, gone at the
   next boot without it) instead of DECISIONS' live "40 until the next boot". **Recommended: yes.**

This draft supersedes `docs/MINI-SYSTEM.md:123`, which prefers the user-space live write at boot
(the `bc250-cu-live-manager` route): that route leaves `cu_info` at 24 ([facts.md](facts.md) section 2). MINI-SYSTEM is
updated with the proposal.

## Open questions (each needs the board)

- O1: the stock values of every register of [facts.md](facts.md) section 1, per SA (test step 1).
- O2: whether an MMIO write of `CC_GC_SHADER_ARRAY_CONFIG` sticks, and whether it survives a GPU
  reset or resume.
- O3: which of CC / SPI / RLC actually gate dispatch on gfx1013, alone and together (the
  community's "both are needed" unverified).
- O4: `GCRD_SA_TARGETS_DISABLE` / `UTCL1_UTCL0_INVREQ_DISABLE`: are WGPs 3-4 marked as disabled
  targets (cache and TLB invalidation would skip them after an unlock)?
- O5: `RLC_MAX_PG_WGP`: a cap on powered WGPs?
- O6: whether `amdgpu.disable_cu` (GC_USER only) stops dispatch to a WGP without the SPI mask.
- O7: this board's 16 CUs: healthy at 1000 and 2000 MHz (the health test).
- O8: M-P refitted at 36 / 40 CUs; the clock the 93 W budget allows at each count; temperature.
- O9: whether a PS5 title sizes scratch or CU masks from a CU count the system reports.
- O10: `QueryActiveWgp` (0x1E)'s answer at 24 CUs; whether `RequestActiveWgp` (0x18) is honoured,
  and whether the PMFW wrote the stock `SPI_PG_ENABLE_STATIC_WGP_MASK` / `RLC_PG_ALWAYS_ON_WGP_MASK`.
