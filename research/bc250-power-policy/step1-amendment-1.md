# S9 step 1: amendment 1 after run P (2026-12-09)

Run P ended with **CPU CANNOT SAMPLE** (`step1-results.md`). As pre-registered, that sends the
proposal's 1A back to the author (`step1-design.md` 5.1: "no fallback is invented here"). This
amendment does two things. It states what the sources say about starting and latching SQ and
GL2C. It also fixes the three design defects run P exposed. Nothing in it runs until the author
decides `sdk/PROPOSAL-power-policy.md` "Amendment 1" (item 8).

Sources: kernel 6.18.62 `drivers/gpu/drm/amd` (K), Mesa 26.2.6 (M), this repository (R).

## 1. SQ and GL2C from the CPU: what the sources say

| Question | Answer | Evidence |
|---|---|---|
| What starts and samples these counters in a driver | On the GFX ring, always an `EVENT_WRITE` paired with the register. radeonsi's start: `PERFCOUNTER_START`, then `CP_PERFMON_CNTL` = START; RADV's: the register, then the event (`radv_perfcounter.c:728-730` through `radv_emit_windowed_counters`, `:42-44`; this corrects `step1-design.md` section 1's row "RADV's start ... no event"). radeonsi's sample: `PERFCOUNTER_SAMPLE`, a wait for idle, then `CP_PERFMON_CNTL` = START \| `PERFMON_SAMPLE_ENABLE` | M `si_perfcounter.c:141-143`, `:158-175`; `radv_perfcounter.c:38-49`, `:728-730`. START rather than STOP because `never_stop_sq_perf_counters` is set for GFX10 (M `ac_gpu_info.c:1044-1045`) |
| How a driver reads them | Always `COPY_DATA` from source PERF (4), never a register read | M `sid.h:104`, `:111`; `si_perfcounter.c:193`; `radv_perfcounter.c:565` |
| Does the kernel ever start them | No. `PERFCOUNTER_START` and `PERFCOUNTER_SAMPLE` appear only in the enum | K `include/navi10_enum.h:14179`, `:14183` |
| Which blocks a CPU write of `CP_PERFMON_CNTL` reaches; whether a CPU read of SQ / GL2C `_LO` returns the latched value | **Not determinable from source** | None documents either |
| A per-stage enable missing (`COMPUTE_PERFCOUNT_ENABLE`) | **Refuted** as the cause on the GFX ring. gfx10 SQ is not a windowed block in M. RADV does write the register, on every queue the GFX one included (`radv_emit_windowed_counters`), so a driver's sequence carries it. But S7 counted the load's waves exactly, from a separate process, with the register never written | M `ac_perfcounter_gfx10.c:709`, `ac_perfcounter.h:36-37`, `radv_perfcounter.c:38-49`, `:627`, `:728-730`; R `research/bc250-power-characterization/results.md:48-50`, `tests/perf/pc_regs.h:90-95`, power-characterization `amendment-3.md:138` |
| Clock gating or GFXOFF | **Refuted**. Cyan Skillfish enables no clock or power gating. 0004 holds GFXOFF off. GRBM counted in the same windows. K-d: `PERFMON_CLOCK_STATE` 1 and 0 gave the same instruction and wave counts | K `nv.c:873-874`; R 0004 patch:487; R power-characterization `results.md:62-65` |
| The `GRBM_GFX_INDEX` selection of the reads | **Refuted**. 0004 reads SQ per SE at instance 0 and GL2C per instance on SE 0, as M and S7 do | M `radv_perfcounter.c:494-512`, `:574-589`; R 0004 patch:558-578 |
| A CPU-writable switch | Only `SQ_PERFCOUNTER_CTRL2.FORCE_EN`, offset 0x39e2, bit 0, default 0. Neither K nor M writes it, so its meaning is **undocumented**. Nothing comparable exists for GL2C | K `gc_10_1_0_offset.h:8935`, `gc_10_1_0_sh_mask.h:31756-31758`, `gc_10_1_0_default.h:4497` |

On the board, S7's in-IB path counted SQ and GL2C (R `tests/perf/pc_regs.h:270-310`). 0004's CPU
path did not. The two differ in four things only:

1. the START event;
2. the SAMPLE event;
3. CP-written versus MMIO-written registers;
4. `COPY_DATA` PERF reads versus MMIO reads.

Selects, indexing, the clock bit and the `CP_PERFMON_CNTL` values are the same.

**Conclusion.** No source shows a CPU-only path that starts and latches SQ or GL2C. The kernel
does submit its own IBs on a GFX ring through a scheduler entity: the cleaner-shader job (K
`amdgpu_gfx.c:1472-1522`: `drm_sched_entity_init`, `amdgpu_job_alloc_with_ib`, `amdgpu_job_submit`,
`dma_fence_wait`). That is the precedent for any kernel-submitted IB here.

## 2. The options this puts to the author

Each one changes the approved 1A ("no GPU work and no ring submission"). They are put to the
author in the proposal's "Amendment 1".

- **8A (recommended): one kernel IB at mode entry, then CPU samples.** At `observe` or `policy`
  entry the work submits one IB on the GFX ring and waits for its fence. The IB holds S7's begin span
  as it ran on the board, `EVENT_WRITE PERFCOUNTER_START` included (R `tests/perf/pc_regs.h:270-290`).
  It writes `GRBM_GFX_INDEX` on the title's ring and ends at broadcast; if `observe` is entered
  during play, it runs between the title's IBs. Its race with the CPU reads is section 4's open
  hazard, not judged in step 1 (P2 runs with no title). Each period then stays CPU-only, as in
  0004.
  - Whether the CPU sample then latches SQ and GL2C, and whether the MMIO read returns it, is the
    undetermined part. A new probe run (P2) decides it.
  - If it works, 1A keeps its form: nothing on the ring during play, and not blind inside a long
    dispatch.
  - Cost: one IB per mode change.
- **8B: a kernel IB every period.** It carries START once, then each period
  `PERFCOUNTER_SAMPLE` + `CP_PERFMON_CNTL` 0x401 + per-SE/instance `COPY_DATA` PERF to memory. This
  is the board-proven S7 sequence, moved into the kernel.
  - Cost: 100 IBs a second interleaved with the title's on the same ring.
  - Like 1B, it is **blind inside a long dispatch**: S7 branch B saw the sampler's IBs run only
    between dispatches (R power-characterization `results.md:40-42`).
- **8C: proposal option 1B** (the user-space service). Proven parts, with 8B's blindness and one
  layer more.
- **8D: proposal option 2B** (measured `Power[1]`, no counters). It works with what exists, but
  it is not the PS5's form (the proposal, option 2).
- **Not proposed: `FORCE_EN` by MMIO.** Its meaning is undocumented and its risk unknown. If ever
  tried, it is tried with the author at the board, never unattended.

**Order under 8A, pre-registered.**
- P2 passes (SQ and GL2C LIVE or LATCHED from CPU samples after the entry IB): 1A continues with
  the entry IB, and run M follows as designed.
- P2 shows SQ and GL2C still NOT STARTED or STUCK: the CPU sample does not reach them. Step 1 goes
  back to the author with 8B, 8C or 8D, and nothing is chosen here.
- PROBE UNCLASSIFIED or RB FIELD DIFF in P2: as `step1-design.md` 5.1 (an amendment first).

## 3. The three design defects (apply under any option)

1. **The stale latch** (`step1-design.md` 5.1). `DISABLE_AND_RESET` clears the counter but not
   the latched `_LO`/`_HI`: run P's L3 probe R1 = R2 = the idle probe's R5.
   - The probe gains one sample write (`CP_PERFMON_CNTL` 0x401) right after the START write and before
     the probe's first wait and R1,
     so R1 is a fresh sample of this session.
   - The classes stay as they are.
   - The judge also reports **STALE**: a block whose class is UNCLASSIFIED and whose R1 equals
     the previous probe's R5 of the same run, that R5 not 0 (the first probe of a run has no
     previous probe and is never STALE). NOT STARTED and STUCK take precedence, so an all-zero or
     a frozen block keeps its class and its verdict. A STALE block's probe is NOT JUDGED and is
     named.
   - Controls in the selftest: the entry sample missing and R1 = R2 = the old non-zero R5 gives
     UNCLASSIFIED plus STALE; all R = 0 with the old R5 = 0 gives NOT STARTED, not STALE; a
     constant non-zero R equal to the old R5 gives STUCK, not STALE.
2. **`idx` and bit 29** (`step1-design.md` section 3, 5.1). `GRBM_GFX_INDEX` bit 29
   (`SA_BROADCAST_WRITES`, K `gc_10_1_0_sh_mask.h`, run P's review lines 27820-27825) reads 0
   after a write of 1.
   - The `idx` flag compares the word under the mask `0xC0FFFFFF`: section 3's field union 0xE0FFFFFF minus bit 29.
   - What it still detects: a foreign writer that leaves any other field (SE, SA, instance, the
     other broadcast bits) different at the time of the read.
   - What it cannot detect: a writer that changes only bit 29, or that restores the word before
     the read. This stays an open hazard of section 4 (the race with a title's IB, not judged
     in step 1).
   - RB FIELD DIFF for `GRBM_GFX_INDEX` is then judged on the same mask; bit 29 becomes
     RB OUTSIDE.
3. **The kernel-log rule** (`step1-design.md` section 6).
   - A line `clock policy: <flag>` is 0004's own output. It is compared with section 6's expected
     count for the case. An unexpected flag line is named (**UNEXPECTED FLAG** `<flag>`) and makes
     that case's points NOT JUDGED. It does not stop the sequence.
   - STOP stays only for amdgpu's own failures: `Illegal register access`, a ring timeout, a GPU
     reset, or an SMU error line (`docs/DECISIONS.md` 2026-11-26).
   - Selftest controls: one world with a `clock policy: idx` line in an observe case, which must
     give UNEXPECTED FLAG and not STOP; one with a ring timeout, which must still give STOP.

## 4. What changes, once the author decides

- Under 8A:
  - patch 0004 gains the entry IB, the entry sample (3.1) and the `idx` mask (3.2);
  - `policy_judge.py` gains 3.1-3.3, its selftest gains their controls;
  - the plan gains run P2, which is run P with the entry IB;
  - each is pre-registered here before any board run.
- Under 8B, 8C or 8D: a new step 1 design, written after the decision.
- In every case 0004 stays off `main` until a probe run passes on the board.

## 5. Under 8A (approved 2026-12-10): what changes, pre-registered before run P2

**Patch 0004** (`step1-design.md` section 3 holds except as follows):

- **The entry IB.** At `observe*` and `probe` entry, the MMIO begin span is replaced by one IB
  holding `pc_emit_begin()` (R `tests/perf/pc_regs.h:270-291`, `c->all` and `c->clk_inhibit`
  set) packet for packet and word for word, `EVENT_WRITE PERFCOUNTER_START` included.
  - It is submitted on `gfx.gfx_ring[0]` through a scheduler entity of its own, as the
    cleaner-shader job (K `amdgpu_gfx.c:1472-1522`). The packets come from K's PM4 macros
    (`nvd.h`), each cited in the patch.
  - The fence is waited for with a 1000 ms limit **before** the reset-domain trylock and
    `grbm_idx_mutex` are taken: a hung IB must leave the reset path free. GFXOFF is held off
    from before the submit to the exit, as now.
  - A failure (submit error, a timeout, an error on the fence) refuses the entry with that
    error, leaves the mode `fixed`, and prints one kernel line, `clock policy: ib <errno>`.
  - The status block gains `ib <rc> <ns>`: the last entry IB's result (0 or a negative errno)
    and its submit-to-signal time.
- **Then, under the locks as now**: the read-back of every select word (the compared masks as
  section 3), then **the entry sample** (`CP_PERFMON_CNTL` 0x401, 3.1). In `probe`, that sample
  comes before the first `udelay(1000)` and R1.
- **`idx`** compared under 0xC0FFFFFF (3.2) in the period's read and in the probe's read-back.
- The exit span stays MMIO, as now. No other packet is submitted, ever: in particular nothing
  per period, no `COMPUTE_PERFCOUNT_ENABLE`, no `CONTEXT_CONTROL`. Nothing runs at boot.

**The judge** gains 3.1-3.3 with their controls, and reads `ib`. An entry whose `ib` is not 0
gives **ENTRY IB FAILED** (named, with the errno), and run M does not run.

**Run P2** is run P with the patched 0004, cases `p2-*` in run P's order. The gate and verdicts
are `step1-design.md` 5.1 and 5.4, with the amendments above. Kernel log: no line in any case
but the `set-*` cases' 9 lines; `clock policy: ib` is a STOP. If P2's gate passes, run M follows
**in the same batch**, as designed, each `observe` entry now carrying the IB.

**Envelope** as item 7: unattended, the smart plug ready, one run at a time, 1000-2000 MHz,
1000 mV. Before the batch, the board is checked free: no other track's stamp
(`/tmp/ariel-hot-commit`), and the tracks that use the board asked.

**As implemented (patch 0004, 2026-12-10; `os/README/kernel-image/kernel-patches.md` has the detail).** The IB
is 65 dwords (21 `SET_UCONFIG_REG`, 1 `EVENT_WRITE` 0x17), padded to 72 with the ring's NOP. Its
job carries a new kernel job ID, `AMDGPU_KERNEL_JOB_ID_CLOCK_POLICY`, used by scheduler traces
only. The entity is ended with `drm_sched_entity_fini()`, so a reset that stops the scheduler
cannot hold the write. An entry that fails after the job was pushed sets `exit_pending`:
`observe` is refused until a `fixed` has written the exit span. "No `CONTEXT_CONTROL`" means none
in 0004's IB: `amdgpu_ib_schedule()` frames every job, this one included, with the kernel's own
`CONTEXT_CONTROL`, as it does for every user submission.
