# S9 step 1: amendment 2, the counters sampled through the KIQ (pre-registered, 2026-12-10)

Run P2 failed 8A (`step1-results.md`, "Run P2"):
- The entry IB's `PERFCOUNTER_START` makes SQ count.
- A CPU write of 0x401 latched SQ once, then never again.
- GL2C never gave a value.

The research note `counter-paths-research.md` ranks the KIQ first. The KIQ is the kernel's own
MEC queue, apart from the GFX ring. The kernel already writes and reads registers through it by
packet (K `amdgpu_gfx.c:1075-1213`, `amdgpu_kiq_rreg` / `amdgpu_kiq_wreg`; `gfx_v10_0.c:8993-9020`,
`emit_rreg` / `emit_wreg`). The author approved this path on 2026-12-10 ("Prossiga com a B (KIQ)").
It is the proposal's item 8, option 8E.

**The hypothesis (H-cp):** a 0x401 write that the CP processes latches SQ and GL2C; a CPU write
latches GRBM only. No source documents this; the research inferred it from the difference between
the paths that work and the one that does not. ROCm's aqlprofile samples gfx10 with a packet write
of 0x401 on a compute queue, then a register copy.

**What run P3 must also show:** the KIQ is not held behind a long GFX dispatch, which the GFX ring
was (135 ms under L3 in P2).

Sources: kernel 6.18.62 (K), Mesa 26.2.6 (M), repository (R).

## 1. What patch 0004 changes (the rest as `step1-design.md` section 3 and amendment 1 section 5)

- **The entry stays as P2's:** the entry IB on the GFX ring, then the select read-back and masks.
- **The sample is now a KIQ submission, never a CPU write of 0x401.** Each sample (the entry
  sample, each probe sample, each period's sample) is one submission on `adev->gfx.kiq[0].ring`.
  - **How it is built:** as `amdgpu_kiq_wreg` builds it (K `amdgpu_gfx.c:1149-1213`):
    `ring_lock`, `amdgpu_ring_alloc`, the packets, `amdgpu_fence_emit_polling`,
    `amdgpu_ring_commit`, `amdgpu_fence_wait_polling`.
  - **Its error comes back:** it returns its error instead of retrying with `msleep`.
    - The fence is polled for at most 5000 us (`MAX_KIQ_REG_WAIT`, K `amdgpu.h:364`), so a slow
      submission is measured. 1 ms is the verdict's threshold (section 2), not the wait's.
    - `amdgpu_fence_wait_polling` returns 0 at the limit (K `amdgpu_fence.c:345-355`). The
      submission then returns -ETIMEDOUT, with the elapsed time recorded.
  - **When it is never sent:**
    - in reset or in interrupt context (the checks of `amdgpu_kiq_wreg`, and the reset trylock
      is held);
    - when `kiq[0].ring.sched.ready` is false (the check `gmc_v10_0.c:273` makes before its
      KIQ TLB flush).
  - **The locks:** it runs outside `preempt_disable()`, since `ring_lock` is a `spinlock_t`
    (K `amdgpu_gfx.h:160`), a sleeping lock on PREEMPT_RT.
    - Held around it: `grbm_idx_mutex`, the reset read lock, and `ring_lock` itself. In a probe,
      `csp.mutex` is held too; the reset notifier waits on it.
    - Each wait is bounded by the 5000 us limit.
    - The lock order `grbm_idx_mutex` -> `ring_lock` has no reverse path in K.
  - **`GRBM_GFX_INDEX` at the time of the submission:** broadcast (0xE0000000), as S7's sample
    had. The CPU writes broadcast back before every KIQ sample, the probe's included: today the
    probe samples under SE 0 / instance 0, and that changes.
  - **A late latch.** The KIQ's `WRITE_DATA` has no write confirm, so the latch may land after the
    fence.
    - In the probe, the CPU waits `udelay(100)` after each KIQ sample's fence before it reads (R1,
      R3, R5). A latch that lands later than that still gives `d23 = 0`, `d34 > 0`: UNCLASSIFIED,
      so PROBE UNCLASSIFIED, never a false LATCHED.
    - In observe periods, a latch that lands after the reads makes the period's deltas one period
      late.
- **Two sample variants, chosen by the mode word:**
  - **V1, `kiq-wreg`:** `emit_wreg(CP_PERFMON_CNTL, 0x401)` only.
    - The KIQ's `emit_wreg` is `WRITE_DATA` with `ENGINE_SEL` 0 and `DST_SEL` 0 (register)
      (K `gfx_v10_0.c:9010-9030`).
    - `CP_PERFMON_CNTL` is 0x3808, base 1 (K `gc_10_1_0_offset.h:8771`).
    - V1 tests H-cp directly.
  - **V2, `kiq-event`:** `EVENT_WRITE` `PERFCOUNTER_SAMPLE` (event 27, K `navi10_enum.h:14183`),
    then `emit_wreg(CP_PERFMON_CNTL, 0x401)`. This is S7's board-proven sample
    (R `tests/perf/pc_regs.h:64-72`, radeonsi's without the wait for idle and without the STOP
    event).
    - The kernel emits no `EVENT_WRITE` on any gfx10 ring, so whether the KIQ takes one is **not
      known**.
    - **V2 is built and selftested, but not run in P3** (section 2).
- **The reads stay CPU MMIO**, as in run P and P2. The values are read under `GRBM_GFX_INDEX`
  written by the CPU.
  - If V1 latches SQ and GL2C so that MMIO sees them, the policy's period is one KIQ submission
    plus 71 MMIO reads.
  - If the latch happens but MMIO does not see it, P3 cannot tell this from "no latch". That
    question then belongs to step 1b (KIQ reads, `emit_rreg`), designed only if needed.
- **The modes written to `amdgpu_smu_clock_policy`:**
  - `probe-kiq` (V1) and `probe-kiq-event` (V2), with the probe sequence of amendment 1;
  - `observe` (V1) and `observe-event` (V2);
  - `probe` and `observe` with a CPU sample no longer exist.
- **The status block** gains the line `kiq <variant> <n> <errors> <ns_min> <ns_max> <last_rc>`:
  - the samples sent and the failed ones;
  - the fastest and slowest submit-to-fence times, a timed-out one counted at its elapsed time;
  - the last error.
- **The sample line** gains the raw `GRBM_GFX_INDEX` word that the period reads (the `idx` defect,
  amendment 1).
- **A failed KIQ submission:**
  - in a period, it gives the flag `kiq`: no delta, and one kernel line `clock policy: kiq <errno>`;
  - in a probe, it refuses the probe with that error, after the status is written.
- **Unchanged:**
  - nothing at boot;
  - nothing on the GFX ring per period;
  - the exit span by MMIO;
  - no `PERFMON_STATE` STOP is ever written. PAL's `waNeverStopSqCounters` covers every Gfx10
    chip: "SQ counters ... can get stuck off until we reboot".

## 2. Run P3 (V1 only)

**Freshly booted** means this, for every run: the image's own reboot at the batch's update is the
board's last boot. Between that boot and `p3-safe`, nothing uses the GPU and no perf query runs.
`p3-safe` records the uptime and `/proc/sys/kernel/random/boot_id`. Cases, in this order, all
gfx-ok, in safe mode:

1. `p3-safe`, `p3-dbg-mount`, `p3-boot`, `p3-fixed-first`, `p3-set-1000`, `p3-gfxoff-pre`;
2. `p3-probe-idle` (V1, no load);
3. `p3-probe-L3` (V1, under L3 as in P2);
4. `p3-idle-obs` (`observe`, V1, 5 s, no load);
5. `p3-gfxoff-post`, `p3-fixed-last`.

**V2 is not run in P3.** It may wedge the KIQ. The kernel has no KIQ hang detection, so a wedged
KIQ is not reset, and every TLB flush would then retry for about 10 s. It holds until a power
cycle. V2 runs only if V1 fails, in a later batch, after the author is asked.

**Judgement** (`step1-design.md` 5.1 and 5.4 and amendment 1):

- **The classes** are run P's, per block, in each probe. A STALE or UNCLASSIFIED block gives
  **PROBE UNCLASSIFIED**, as in 5.1.
- **KIQ SAMPLES**, all required:
  - in `p3-probe-L3`, SQ and GL2C are LIVE or LATCHED;
  - in both probes, GRBM is LIVE or LATCHED;
  - every KIQ submission of both probes succeeded, and the slowest submit-to-fence time is at or
    under 1 ms.
- **KIQ BLOCKED**, named with the slowest time and the errors: a submission in `p3-probe-L3` slower
  than 1 ms, or one that timed out (-ETIMEDOUT, at more than 5000 us). Its probe then has no
  classes (refused), or classes that are reported but not judged.
- **CPU CANNOT SAMPLE** (the name kept from 5.1: the KIQ sample does not reach the block): SQ, GL2C
  or GRBM NOT STARTED or STUCK in a probe whose submissions all succeeded.
- **The idle control:** in `p3-probe-idle`, SQ and GL2C must give 0 increments between samples
  (`d23 = d45 = 0`). An idle increment above 0 is named, and KIQ SAMPLES cannot be given.
- **The gate for run M:** KIQ SAMPLES, no RB FIELD DIFF, NO GFXOFF SEEN. Run M then follows in the
  same batch, its `observe` entries using V1.
  - If the gate fails, H-cp is **not shown with MMIO reads** (P3 cannot tell "no latch" from "a
    latch MMIO does not see").
  - Step 1 then goes back to the author with: V2, step 1b (KIQ reads), or the research note's A
    (RLC SPM).
- **Reported, never judged:** the raw `GRBM_GFX_INDEX` words of `p3-idle-obs`; the KIQ times; the
  entry IB's `ib` line; the uptime and boot id.
- **Kernel log:** amendment 1 section 3.3, plus the following.
  - `clock policy: kiq -110` in `p3-probe-L3` is KIQ BLOCKED, not a STOP. Any other
    `clock policy: kiq` line is a STOP, as `clock policy: ib` is.
  - amdgpu's own KIQ failure lines are a STOP: `failed to write reg`, `failed to read reg`, and a
    TLB flush failure.

**Envelope** as item 7: unattended, the smart plug ready, one run at a time, 1000-2000 MHz,
1000 mV. Before the batch: the tracks that use the board are asked, and the stamp is read.

## 3. Hazards

- **The KIQ is shared.** The kernel uses it for TLB invalidation and register access; the ring
  lock serialises them. Run P3 adds one submission per 10 ms in `p3-idle-obs`; its effect on
  other KIQ users is not judged.
- **V1's packet is the kernel's own `WRITE_DATA` to a register,** the same packet its KIQ register
  writes use. Only the register (`CP_PERFMON_CNTL`) is new on the KIQ. A wedged KIQ would hold
  until a power cycle (section 2), which the smart plug covers.
- **`GRBM_GFX_INDEX`:** the KIQ submissions write no index. V1 writes only `CP_PERFMON_CNTL`. The
  CPU's index handling is unchanged.
