# S9 step 1: amendment 3, step 1b, the KIQ samples and reads (pre-registered, 2026-12-10)

Run P3 failed amendment 2's gate (`step1-results.md`, "Run P3"):
- the KIQ is fast under a GFX load: 4.8-6.5 us from submit to fence, against 134.9 ms for the
  entry IB on the GFX ring in the same probe;
- a KIQ write of 0x401 does not make CPU MMIO reads see SQ or GL2C;
- `GRBM_GFX_INDEX` read by CPU MMIO is 0 in every period.

The author approved step 1b on 2026-12-10 ("Prossiga com a recomendação"). It is option 8E's next
form (the proposal's item 8). **Every sample and every read is now done by the CP**, in one KIQ
submission. The CPU only reads memory. This is S7's board-proven sample (`tests/perf/pc_regs.h`,
"sample"), moved from a GFX-ring IB to the KIQ, without the SAMPLE event.

**The hypothesis (H-cpread):** the values a COPY_DATA from PERF gives, after a KIQ write of
0x401, are SQ's and GL2C's latched counts, as S7's in-IB copies were. No source documents this on
the KIQ. ROCm's aqlprofile does the same on an AQL compute queue on gfx10 (research note fact 1),
and the KIQ is a queue of the same MEC.

Sources: kernel 6.18.62 (K), Mesa 26.2.6 (M), repository (R).

## 1. What patch 0004 changes (the rest as amendment 2 section 1)

- **The entry stays as P3's:** the entry IB on the GFX ring, then the select read-back and masks
  (CPU MMIO, unchanged), then the entry sample.
- **A sample is one KIQ submission that both samples and reads** (its kind "sr"), built as
  amendment 2's (`ring_lock`, `amdgpu_ring_alloc`, the packets, `amdgpu_fence_emit_polling`,
  `amdgpu_ring_commit`, then the fence polled for at most 5000 us; the same refusals and the same
  rule of at most one 0004 fence outstanding). Its packets, in order:
  1. `CP_PERFMON_CNTL` = 0x401 by `WRITE_DATA`;
  2. **the read set**, in the order of today's `csp_read_period()`. Each index is a
     `WRITE_DATA` to `GRBM_GFX_INDEX` with the word `csp_idx_word()` gives today. Each value is one
     `COPY_DATA` into 0004's buffer, with write confirm:
     - `CP_PERFMON_CNTL`; under SE 0 / instance 0, `GRBM_PERFCOUNTER0_SELECT` and `COUNT`;
     - per SE (2): SQ selects 2, 5 and 7, then counters 2, 5 and 7;
     - per GL2C instance (16): `GL2C_PERFCOUNTER1_SELECT`, then `REQ`;
     - `GRBM_GFX_INDEX` itself, still at SE 0 / instance 15 (the CP's view of the index);
  3. `GRBM_GFX_INDEX` = broadcast (0xE0000000) by `WRITE_DATA`.
- **The packets.** Only the two packet types the kernel already sends on the KIQ:
  - `COPY_DATA` (K `gfx_v10_0.c:8993-9008`, `emit_rreg`: `SRC_SEL` 0 register, `DST_SEL` 5
    memory, `WR_CONFIRM` bit 20). Counters use `SRC_SEL` 4 (`PERFCOUNTERS`, K `nvd.h:284`) and
    `COUNT_SEL` 64 bits (bit 16, K `nvd.h:257`, `:306`), from the `_LO` register's dword offset,
    as RADV's read (M `radv_perfcounter.c:550-589`) and S7's (R `pc_regs.h`). Selects,
    `CP_PERFMON_CNTL` and `GRBM_GFX_INDEX` use `SRC_SEL` 0, 32 bits, as `emit_rreg`.
  - `WRITE_DATA` to a register (`DST_SEL` 0, `ENGINE_SEL` 0), the form the kernel's
    `emit_wreg` gives every non-GFX ring: **with write confirm** (`gfx_v10_0.c:9022-9023`,
    `cmd = WR_CONFIRM` for compute rings, the same MEC microcode). The KIQ's own branch
    (`:9019-9021`) sends none. Write confirm is used here so that the 0x401 latch and each index
    write land before the next copy. These packets are built by hand: `amdgpu_ring_emit_wreg()`
    on the KIQ would give the form without confirm. Whether the KIQ honours it is not known, and P4
    cannot verify it for the index writes:
    - a late 0x401 shows in the classes (section 2), never as a false LATCHED;
    - an index write that never takes fails the index control;
    - an index write that lands one copy late is **not** caught: each copy would read the
      previous instance, so the per-instance values could be mislabelled. The per-instance values
      are reported as the CP's copies under the index the patch wrote, relying on write confirm.

    **Precedence:** a kernel-log STOP (section 2) outranks every verdict of run P4.
- **The size:** 21 `WRITE_DATA` (5 dwords each: 0x401, 19 indices, broadcast) and 48 `COPY_DATA`
  (6 dwords each): 393 dwords, plus the fence's 10 at most: 403. `amdgpu_ring_alloc()` rounds it
  to the KIQ's `align_mask` 0xff, 512, and refuses more than `max_dw`, 1024 for the KIQ
  (K `amdgpu_ring.c:81-91`, `amdgpu_gfx.c:331`). The patch pins the count with a build check.
  The ring buffer itself is larger than one such slot (`amdgpu_ring_init()` sizes it from `max_dw`
  times the KIQ's submission count, K `amdgpu_ring.c:344-346`), and 0004 keeps at most one of its
  own submissions outstanding.
- **A read submission** ("r"): the same without the first packet. The probe needs it
  (section 2).
- **0004's buffer:** one page, GTT, kernel mapped, by `amdgpu_bo_create_kernel()` as the
  writeback buffer is made (K `amdgpu_device.c:1605-1608`).
  - It is made at the first entry from `fixed` and freed on the return to `fixed`: nothing at
    boot.
  - One read set is 71 dwords, in a 72-dword slot. The page holds the probe's five slots plus
    the period's.
  - **Every 64-bit copy lands on an 8-byte boundary.** The 64-bit form's destination address is a
    qword field (K `nvd.h:270`, `DST_64B_ADDR_LO`, `<< 3`), and every proven user aligns it
    (R `pc_regs.h`, S7's sample; the kernel's 8-dword writeback slots). So the slot's layout
    differs from the copy order, which is unchanged:
    - 0 `CP_PERFMON_CNTL`; 1 the GRBM select; 2-3 `COUNT`;
    - 4-9 the SQ selects (SE 0 then SE 1); 10-25 the GL2C selects (instances 0-15);
    - 26-37 the SQ counters (SE s at 26 + 6s); 38-69 GL2C `REQ` (instance i at 38 + 2i);
    - 70 the CP's `GRBM_GFX_INDEX`; 71 a pad, never written, outside the sentinel test.

    (Added after the patch review found odd-dword 64-bit destinations; no verdict rule changes.)
  - **The sentinel:** before each submission the CPU fills that read set's dwords with
    0xFFFFFFFF. A set with any dword still 0xFFFFFFFF after the fence gives the new flag `cp`
    (no delta, the period not used). The test is per dword. No select word and no
    `CP_PERFMON_CNTL` word can be all ones here. A count's `_LO` dword can, with odds of about
    2^-32 per copy; that gives a spurious `cp` (fails safe), never a false value.
  - It is allocated before `csp_hw_get()` takes its locks, so the allocation never sleeps under
    the reset read lock or `grbm_idx_mutex`.
- **The period:** one "sr" submission, then the CPU reads the buffer (no MMIO in the period).
  - The CPU writes no index in the period.
  - `grbm_idx_mutex` stays held around the submission, so no kernel CPU path changes the index
    while the CP does.
  - `t_seq` becomes the submission's submit-to-fence time. It includes the CPU's ring writes and
    the KIQ's wait, so it overestimates the skew bound (conservative) and is not comparable with
    the MMIO-era `t_seq`.
  - The flags are computed from the copied words exactly as today from the MMIO words:
    - `sel`, `cntl`, the deltas;
    - `idx` compares the CP's copy of `GRBM_GFX_INDEX` with the SE 0 / instance 15 word;
    - plus `kiq` (the submission failed) and `cp` (the sentinel).
- **The modes** written to `amdgpu_smu_clock_policy`:
  - `probe-cp` (new): the probe below;
  - `observe` and `observe-control`: their periods as above.
  - **Removed:** `probe-kiq` (run P3's), and V2's `probe-kiq-event` and `observe-event`. V2 was
    never run; bringing it back needs an amendment. They give -EINVAL, as `probe` does since
    amendment 2.
- **The status block:**
  - the `kiq` line keeps its fields, with the variant `sr`;
  - each probe read gains the CP's six words beside the CPU's six;
  - the probe gains the CP's read set of R5 in full (71 words).
- **The sample line:** the raw idx is the CP's copy.
- **Unchanged:**
  - nothing at boot;
  - nothing on the GFX ring per period;
  - the exit span by MMIO;
  - never `PERFMON_STATE` STOP;
  - the kernel line `clock policy: kiq <errno>`.

## 2. The probe and run P4

**`probe-cp`:** amendment 1's sequence, with every R a CP read and every sample an "sr":
- the entry (IB, read-backs, the entry sample as one "sr");
- `udelay(1000)`; R1 = "r";
- `udelay(1000)`; R2 = "r";
- R3 = "sr" (the 0x401 and the read in one submission);
- `udelay(1000)`; R4 = "r";
- R5 = "sr";
- the read-backs (CPU MMIO, as P3), then the exit.

Each R is judged on the CP's words for `COUNT`, SQ counter 2 of SE 0 and GL2C `REQ` of instance 0:
the same three blocks and classes as before (`step1-design.md` 5.1). After each R's fence the CPU
also reads those three by MMIO, as P3 did, with the index it writes. These CPU words are
**reported, never judged**: they show the CP's and the CPU's view side by side.

A copy that lands before the 0x401 latch gives `d23 = 0 < d34`, UNCLASSIFIED, so PROBE
UNCLASSIFIED, never a false LATCHED.

**Run P4**, freshly booted as P3, all gfx-ok, in safe mode, in this order:
1. `p4-safe`, `p4-dbg-mount`, `p4-boot`, `p4-fixed-first`, `p4-set-1000`, `p4-gfxoff-pre`;
2. `p4-probe-idle`, then `p4-probe-L3` (`probe-cp`; L3 as P2 and P3);
3. `p4-idle-obs` (`observe`, 5 s, no load);
4. `p4-gfxoff-post`, `p4-fixed-last`.

**Judgement** (P3's rules, the names changed where the meaning changed):
- **CP SAMPLES**, all required:
  - in `p4-probe-L3`, SQ and GL2C are LIVE or LATCHED on the CP's words;
  - in both probes, GRBM is LIVE or LATCHED;
  - every submission of both probes succeeded, with no `cp` sentinel left, and the slowest
    submit-to-fence time is at or under 1 ms (a tenth of the 10 ms period).
- **KIQ BLOCKED:** a submission slower than 1 ms, or timed out, in `p4-probe-L3`; named as in P3.
- **CP CANNOT SAMPLE:** SQ, GL2C or GRBM NOT STARTED or STUCK on the CP's words, in a probe whose
  submissions all succeeded.
- **SUBMISSION FAULT:** any other failed or slow submission, or a `cp` sentinel left, in either
  probe. Named with the case, the submission and the error.
- **The idle control** (as P3): in `p4-probe-idle`, SQ and GL2C `d23 = d45 = 0` on the CP's words.
  The KIQ's own memory traffic (ring fetch, copies, fence) might count as GL2C `REQ` at idle;
  that can fail the control falsely, never pass it falsely. A failure names the counts.
- **The index control (new):** in `p4-probe-L3`'s R5 read set, the 16 GL2C `REQ` counts (64 bits,
  in copy order, instance 0 to 15) are **not all equal and not non-decreasing in copy order**.
  - If the CP's index writes did not take, all 16 copies read one instance's counter: equal if it
    is latched, non-decreasing if it is live (each copy comes later than the one before). Both
    fail the control, whatever GL2C's class is.
  - With the index working, 16 independent per-instance counts fall in increasing copy order
    only by chance: about 1 in 16! if they are unrelated, so the control can then fail falsely
    but not pass falsely.
  - L3 streams memory through every channel (S7's `tall.json`: 46.4 `REQ` per CP tick summed).
  - The two SEs' SQ counts and the CP's `GRBM_GFX_INDEX` word are reported, not judged.
- **The gate for run M:** CP SAMPLES, the index control passed, the idle control passed, no RB
  FIELD DIFF, NO GFXOFF SEEN. In `p4-idle-obs`, no `cp` flag and no `kiq` flag.
  - Run M then follows in the same batch, its `observe` entries on the CP path.
  - If the gate fails, step 1 goes back to the author with the data: V2, or the research note's
    A (RLC SPM).
- **Reported, never judged:**
  - the CPU's words beside the CP's;
  - the KIQ times;
  - the entry IB's `ib` line;
  - `p4-idle-obs`'s raw CP index words and its `t_seq`;
  - the uptime and boot id.
- **Kernel log:** as amendment 2. `clock policy: kiq -110` in `p4-probe-L3` is KIQ BLOCKED;
  any other `clock policy: kiq` line, and amdgpu's own KIQ or TLB failure lines, are a STOP.

**Envelope** as item 7: unattended, the smart plug ready, one run at a time, 1000-2000 MHz,
1000 mV. The tracks using the board are asked first, and the stamp is read.

## 3. Hazards

- **The KIQ is shared** (amendment 2). One "sr" holds `ring_lock` while it writes 403 dwords,
  then the KIQ executes 69 packets. Other KIQ users (TLB flushes, `amdgpu_kiq_rreg` / `wreg`) wait
  that long at most. P4 measures the time; its effect on other users is not judged.
- **`GRBM_GFX_INDEX` is now written by the CP.**
  - The kernel's CPU paths are held off by `grbm_idx_mutex`.
  - A GFX-ring IB that writes the index at the same time is not held off: Mesa's perf queries,
    or S7's `pc_sample` / `pm_sample --counters`. Run P4 runs none of them. The policy's later
    steps must keep them from running alongside `observe`; step 2's design covers this.
  - Whether the CP's index is one register shared with the CPU's is not known (P3: the CPU reads
    0). The submission writes broadcast back at its end in any case.
- **New on the KIQ:**
  - `COPY_DATA` from `PERFCOUNTERS` (the kernel sends only `SRC_SEL` 0);
  - `WRITE_DATA` with write confirm;
  - writes to `CP_PERFMON_CNTL` and `GRBM_GFX_INDEX`.

  A wedged KIQ holds until a power cycle (amendment 2 section 2), which the smart plug covers.
  `SRC_SEL` 4 on an MEC queue is what aqlprofile sends on gfx10.
- **The SAMPLE event is not sent.** S7's sample sent it before the 0x401 write; whether the write
  alone latches SQ and GL2C for a CP copy is what P4 tests. If it does not, V2 is the next
  question.
