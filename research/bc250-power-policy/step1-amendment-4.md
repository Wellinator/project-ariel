# S9 step 1: amendment 4, V2, the SAMPLE event in the KIQ submission (pre-registered, 2026-12-10)

Run P4 failed amendment 3's gate (`step1-results.md`, "Run P4"):
- the CP's copies on the KIQ equal the CPU's MMIO words: SQ `sq2` holds the constant 0x2fffe8, and
  every other SQ counter and every GL2C `REQ` reads 0 under L3;
- the selects and the counter state read back as written, and the CP's own index writes take;
- one "sr" submission takes 32.8-38.6 us from submit to fence.

So the read path was never the defect: SQ and GL2C give no counts after any 0x401 write tried so
far. S7's board-proven sample (R `tests/perf/pc_regs.h:295-319`, `pc_emit_sample()`) differs from
P4's "sr" in four ways:
1. **the event:** S7 sends `EVENT_WRITE PERFCOUNTER_SAMPLE` before the 0x401; P4 sends none;
2. **the engine:** S7's sample runs on the GFX ring's ME; P4's on an MEC queue, the KIQ;
3. **the register-write packet:** S7 writes 0x401 by `SET_UCONFIG_REG` with `RESET_FILTER_CAM`
   (R `pc_regs.h:234`, `:266`); P4 by `WRITE_DATA` with write confirm, built by hand;
4. **the timestamp copies** S7 takes before and after (R `pc_regs.h:297`, `:317`); P4 takes none.
   These copy to memory and write no register, so they are not expected to matter.

The entry IB matches S7's begin span (`pc_emit_begin()`), and in both the begin span and the sample
are in separate submissions. V2 tests difference 1 alone. Differences 2 and 3 stay open: a V2
failure does not rule out that SQ and GL2C need the sample from the ME, or by `SET_UCONFIG_REG`.
The author approved V2 on 2026-12-10 ("Prossiga com a recomendação"). It is option 8E's next
form (the proposal's item 8).

**The hypothesis (H-event):** after `EVENT_WRITE PERFCOUNTER_SAMPLE` on the KIQ, the copies
give SQ's and GL2C's counts (difference 1 is the cause). No source states that SQ and GL2C need the event while GRBM does not. The
kernel sends no `EVENT_WRITE` on the KIQ (amendment 2 section 1), so whether the KIQ takes one is
**not known**.

Sources: kernel 6.18.62 (K), Mesa 26.2.6 (M), repository (R).

## 1. What patch 0004 changes (the rest as amendment 3 section 1)

- **The "sr" submission gains the event first.** Its packets become:
  1. `EVENT_WRITE` with `EVENT_TYPE` `PERFCOUNTER_SAMPLE` (0x1b, K `navi10_enum.h:14183`) and
     `EVENT_INDEX` 0. That is 2 dwords, as S7's `pc_event()` (R `pc_regs.h`) and amendment 2's
     removed V2 built it.
     - RADV's sample is the same event (M `radv_perfcounter.c:77-83`, `radv_perfcounter_emit_sample`).
  2. then the 0x401 `WRITE_DATA` and the read set, exactly as amendment 3.
- **Its kind becomes "sre"**, in the `kiq` line and in the `probe cp` lines. The "r" submission
  (no event, no 0x401) is unchanged.
- **The size:** 403 + 2 = 405 dwords. Rounded to the KIQ's `align_mask`, that is 512, under
  `max_dw` 1024. The build check is updated.
- **The modes are unchanged:** `probe-cp`, `observe`, `observe-control`. Every "sr" is now an
  "sre": the KIQ path without the event is not kept.
- **Unchanged:** the read set and its layout, the sentinel, the flags, nothing at boot, never a
  STOP event or `PERFMON_STATE` STOP.

## 2. Run P5

**With the author at the board.** This adds to item 7. A packet the KIQ does not take may wedge
it. The kernel has no KIQ hang detection: every TLB flush would then retry, and the board holds
until a power cycle (amendment 2 section 2). Before the batch, the author is asked "está na
placa?" and the run starts only on a yes. The tracks using the board are asked first, and the
stamp is read.

**The cases:** run P4's, renamed `p5-*`, freshly booted as P4, in the same order:
1. `p5-safe`, `p5-dbg-mount`, `p5-boot`, `p5-fixed-first`, `p5-set-1000`, `p5-gfxoff-pre`;
2. `p5-probe-idle`: the first `EVENT_WRITE` on the KIQ is its entry sample, with no load;
3. `p5-probe-L3`;
4. `p5-idle-obs`;
5. `p5-gfxoff-post`, `p5-fixed-last`.

**Judgement:** amendment 3 section 2, with every "sr" read as "sre":
- the verdicts CP SAMPLES, KIQ BLOCKED, CP CANNOT SAMPLE, SUBMISSION FAULT;
- the idle control and the index control;
- the gate for run M, with run M in the same batch if it passes;
- the reported items, the kernel-log rule, and a STOP outranking every verdict.

Added for V2:
- **KIQ WEDGED.** The board stops answering during or after a probe, or the kernel log shows
  amdgpu's KIQ or TLB failure lines. This is recorded by the operator from the run's output and
  the author's report: a hang cannot judge itself. It is a STOP.
  - The board is then power-cycled. It boots main's image only after an `ariel sync`, because the
    batch image is still on the pendrive.
- **The idle probe's first event is the risk point.** If `p5-probe-idle` refuses with -110 (the
  "sre" timed out), the plan's later cases still run, but they send nothing more to the KIQ
  until that fence signals. 0004's one-outstanding-fence rule (amendment 3 section 1; the patch's
  KIQ submission) refuses every later sample with
  -EBUSY while that fence has not signalled. The judge names SUBMISSION FAULT, and the kernel line
  `clock policy: kiq -110` outside `p5-probe-L3` is a STOP, as before.
- **After a wedge,** booting the batch image once to `ariel sync` main's image is safe, since 0004
  does nothing at boot.

**If the gate fails with no wedge,** step 1 goes back to the author with:
- differences 2 and 3, still open: the sample from the ME (a GFX-ring IB, 8B's path, blind during a
  long dispatch), or the 0x401 by `SET_UCONFIG_REG`, a packet the MEC may not take;
- the research note's A (RLC SPM).

**Envelope:** 1000-2000 MHz, 1000 mV, one run at a time.

## 3. Hazards

- **New on the KIQ:** `EVENT_WRITE` itself, which the kernel never sends there, with the
  PERFCOUNTER_SAMPLE event. The rest of the submission is amendment 3's, proven in P4 (no fault in
  559 submissions).
- **What the event acts on:** it is a pipeline event. S7 sent it from the GFX ring only. What it
  does from an MEC queue while the GFX ring runs L3 is not known; P5's L3 probe is that case.
- **No STOP:** neither the event `PERFCOUNTER_STOP` nor `PERFMON_STATE` STOP is ever sent (PAL's
  `waNeverStopSqCounters`, amendment 2).
