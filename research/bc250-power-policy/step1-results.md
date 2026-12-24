# S9 step 1: results of run P (2026-12-09)

The board results of `step1-design.md`'s run P. The judge's verdict is quoted as it printed it.
After it comes the reading of the raw data. That reading is not pre-registered, so it decides
nothing: it only feeds the amendment the verdict calls for (design section 5.4: each gate
failure goes to an amendment).

## The run

- Run `20261209-210750-perf-policy`, plan `perf-policy`, cases `p1-safe` .. `p1-fixed-last`, all 11
  exit 0, 28 s. Deployed commit of 2026-12-09 17:18 (batch `board/2026-12-09` = `main` of 2026-12-09 15:50 + `power`
  of 2026-12-09 17:08), image SHA-256 `e593abcc...`, kernel `#3 SMP PREEMPT_RT Wed Dec 9 21:03:43 UTC 2026`.
- Before the batch: `make -j8 -k -C system check` exit 0, `os/build.sh build` exit 0 (0004 applied),
  `os/build.sh test` exit 0 (`qemu-test: 0 failure(s)`).
- Unattended (the author away, the smart plug ready). **The patched kernel booted; no hang, no ring
  timeout, no GPU reset, no SMU error**: the only kernel line from amdgpu was 0004's own first-flag
  line, `clock policy: idx`.
- After the run the board was restored. `board-plan.sh safe-off` was run, then `ariel sync` of
  `main`'s own image with `--reboot`. The image's SHA-256 is `6be0bb2e...`, the same as before the
  batch, and the kernel is `#16`. The launcher was back on Home and no swap stamp was left.
- Captures, local and not versioned: the power folder's `captures/20261209-210750-perf-policy/`
  (copied there before the batch folder was removed).

## The judge's verdict (`policy_judge.py`, as printed)

```
5.1 p1-probe-idle: GRBM LATCHED
5.1 p1-probe-L3: GRBM UNCLASSIFIED, SQ NOT STARTED, GL2C NOT STARTED
5.1 read-backs: RB FIELD DIFF: idx se 0 inst 0 (bits 0x20000000)
reported: RB OUTSIDE (fails nothing): cntl se 0 inst 0 bits 0x00000400
5.3 GFXOFF: NOT JUDGED (the kernel log of p1-idle-obs: 'clock policy: idx')
gate for run M: FAILED: CPU CANNOT SAMPLE, PROBE UNCLASSIFIED, RB FIELD DIFF
step 1 verdict: CPU CANNOT SAMPLE; STOP: the kernel log of p1-idle-obs
```

Run M was not run (the gate).

## What the raw data shows (a reading, not a verdict)

| Observation | Data | Reading |
|---|---|---|
| **SQ and GL2C never count from the CPU path** | Every `sq2` and `gl2c1` `_LO`/`_HI` read is 0 in both probes, including under L3 (S7: 46.4 VALU and 46.4 REQ per CP tick). Every select reads back exactly what was written | H-start or H-latch is false for SQ and GL2C. Two causes are possible: the counters do not start without the `PERFCOUNTER_START` event, or the `CP_PERFMON_CNTL` write does not latch these blocks. Run P cannot tell which |
| **GRBM `COUNT` is latched by the CPU sample** | Idle probe: R1 = R2 = 0, then R3 = 0x229349 after a 0x401 write, R4 = R3, and R5 = 0x33daef after the next write. The step from R3 to R5 is 1,132,454 ticks (1,134,028 in the L3 probe) over one `usleep_range(1000, 1100)` plus the reads, about 1.0-1.1 G ticks a second, against 1000 MHz set | The CPU sample works for GRBM: the value holds between samples and moves only at a sample |
| **The L3 probe's GRBM UNCLASSIFIED is a stale latch** | L3 probe R1 = R2 = 0x33daef, exactly the idle probe's R5. Then R3 = 0x229ac7, which is lower, and R5 = 0x33e893 | The entry's DISABLE_AND_RESET clears the counter but not the latched `_LO`/`_HI`. R1 and R2 show the previous session's last sample, so "R3 < R1" is not a count going backwards. The design's classes do not cover a latch that outlives the reset. This is an amendment item; it does not say anything against the hardware |
| **`GRBM_GFX_INDEX` bit 29 reads 0** | Wrote 0x20000000 (`SA_BROADCAST_WRITES`, SE 0, instance 0), read 0x00000000, in both probes; `idx` was flagged in 545 of 545 observe periods | The bit reads as 0, so the `idx` flag fires every period whoever writes. As compared now, `idx` cannot detect a foreign writer. Field source: K `gc_10_1_0_sh_mask.h` (the review's lines 27820-27825) |
| `CP_PERFMON_CNTL` `PERFMON_SAMPLE_ENABLE` self-clears | Wrote 0x401, read 0x001 | As the design allowed: RB OUTSIDE |
| The reads' CPU cost | `t_seq` 53.0-61.5 us per period (545 periods), the whole work 57-98 us | About 0.6 % of one core at a 10 ms period. Reported only; the design set no limit |
| GFXOFF | Never judged: the `idx` line stops 5.3 | Open |

## What follows

Step 1 stops for an amendment to `step1-design.md` (section 5.4). Its open questions:

1. **SQ and GL2C from the CPU.** What starts and latches these blocks without a CP packet, with a
   source: Mesa, the kernel, or LLVM's register docs. If no CPU-only path exists, then **1A's CPU
   reads cannot give M-P's activity inputs**. The input could come from a kernel-submitted IB on a
   kernel ring (`EVENT_WRITE PERFCOUNTER_START / SAMPLE` + `COPY_DATA`, as S7's in-IB path did),
   or from proposal option 1B. That choice changes the approved design (`sdk/PROPOSAL-power-policy.md`
   option 1) and is **the author's**.
2. **The stale latch.** Classify a probe whose R1 and R2 equal the previous session's last sample,
   for example by sampling once at entry before R1.
3. **`idx`.** Compare `GRBM_GFX_INDEX` without bit 29, which reads 0; the whole-word rule loses one
   bit. Say what the read-back can still detect.
4. **The kernel-log rule.** 0004's own `clock policy: <flag>` lines are expected output, not a
   stop. The judge should tell them apart from amdgpu errors.

# Run P2 (2026-12-10, amendment 1 under 8A)

## The run

- Run `20261210-124356-perf-policy`, cases `p2-safe` .. `p2-fixed-last`, all 11 exit 0, 27 s.
  Batch `board/2026-12-10` = `power` of the same day (`main` of 2026-12-09 merged in). The image was built from
  the commit before it, which lacks only the judge's two files. Image SHA-256 `097652ef...`, kernel
  `#3 SMP PREEMPT_RT Thu Dec 10 12:39:53 UTC 2026`.
- Before the batch: `make -j8 -k -C system check` exit 0, `os/build.sh build` exit 0,
  `os/build.sh test` exit 0 (`qemu-test: 0 failure(s)`). Other tracks asked first (title F, title D),
  no hot stamp.
- Unattended. **The entry IB ran on the board: `ib 0` in every entry, no hang, no ring timeout, no
  GPU reset, no SMU line.** IB submit to signal: 42.1 us idle probe, 135.1 ms under L3 (queued
  behind the load's dispatch), 41.2 us idle observe.
- Restored after the run: `safe-off`, then `ariel sync` of `main`'s image with `--reboot`. SHA-256
  `6be0bb2e...` and kernel `#16`, as before; the launcher on Home and no stamp.
- Captures: the power folder's `captures/20261210-124356-perf-policy/`.

## The judge's verdict (as printed)

```
kernel log: p2-idle-obs: UNEXPECTED FLAG idx (1 line(s), 0 expected)
5.1 p2-probe-idle: GRBM LATCHED
5.1 p2-probe-L3: GRBM LATCHED, SQ STUCK, GL2C NOT STARTED
5.1 read-backs: no RB FIELD DIFF: RB OUTSIDE: cntl se 0 inst 0 bits 0x00000400; idx se 0 inst 0 bits 0x20000000
5.3 GFXOFF: NOT JUDGED: p2-idle-obs: the kernel log: UNEXPECTED FLAG idx (1 line(s), 0 expected)
gate for run M: FAILED: CPU CANNOT SAMPLE
step 1 verdict: CPU CANNOT SAMPLE
```

The pre-registered rule (amendment 1, section 2) applies: SQ STUCK and GL2C NOT STARTED, so
step 1 goes back to the author with 8B, 8C or 8D. Run M was not run.

## What the raw data shows (a reading, not a verdict)

| Observation | Data | Reading |
|---|---|---|
| **SQ is latched once, then never again** | L3 probe: `sq2` (SE 0 `INSTS_VALU`) = 0x2fffe8 (3,145,704) in R1 through R5, while GRBM `COUNT` moves at each sample (R1 0x19561, R3 0x24ceb6, R5 0x36226c). Idle probe: SQ 0 throughout | The START event in the IB makes SQ count. The entry sample (the first CPU write of 0x401) latched it, about 104 us after the start by R1's `COUNT` (0x19561 ticks). The later CPU samples did not change it. Two causes are possible: SQ stops counting after the first CPU sample, or SQ counts on and the CPU write latches it only once. P2 cannot tell which. Either way, the CPU cannot sample SQ each period |
| **GL2C reads 0 even with the START event** | `gl2c1` 0 in every R, L3 running (S7 read 46.4 `REQ` per CP tick under L3, summed over the 16 instances) | The event does not make a CPU sample or a CPU read of GL2C give a value. Only S7's path, with the SAMPLE event and `COPY_DATA` PERF, has read GL2C on this board |
| **`idx` still fires in every period** | `p2-idle-obs`: `idx` 545 of 545 periods, under the 0xC0FFFFFF mask. The probe's read-back of 0x20000000 is 0, which only bit 29 explains | The period compares the read word with the last word written, SE 0 / instance 15 (0x2000000F). That differs in a field other than bit 29, so a read-back loses more than bit 29. One possibility is the instance index; it is not determinable, because a period records no raw `GRBM_GFX_INDEX`. Any next CPU-read design must record the raw word |
| GRBM | LATCHED in both probes (entry sample, then a step at each 0x401) | As in run P |
| The CPU's cost | `t_seq` 53.4-60.5 us; the whole work 57-72 us | As in run P |

## What follows

**For the author (amendment 1, section 2): 8B, 8C or 8D.**
- **8B** is a kernel IB every period, carrying S7's sequence (both events plus `COPY_DATA` PERF).
  It is the only path this board has proven for SQ and GL2C, and it is the closest of the three to
  1A.
- **8C** is option 1B.
- **8D** is option 2B.

Also open, for any CPU read: the `idx` defect above.

# Run P3 (2026-12-10, amendment 2: samples through the KIQ, V1)

- Run `20261210-152208-perf-policy`, cases `p3-safe` .. `p3-fixed-last`, all 11 exit 0, 27 s. The
  batch `board/2026-12-10b` was `main` of 2026-12-10 10:04 plus `power` of 2026-12-10 10:50. Image SHA-256 `daf84b64...`
  (decompressed), kernel `#3 SMP PREEMPT_RT Thu Dec 10 15:18:29 UTC 2026`. The board was freshly
  booted: `p3-safe` ran at an uptime of 28.5 s.
- Before the batch: `make -j8 -k -C system check` exit 0, `os/build.sh build` and `test` exit 0.
  Title F and title D were asked first, and there was no stamp.
- Unattended. **No hang, no ring timeout, no GPU reset, no KIQ or TLB failure line.**
- Restored as before: SHA-256 `6be0bb2e...`, kernel `#16`, Home, no stamp. Both tracks were told.
- Captures: the power folder's `captures/20261210-152208-perf-policy/`.

## The judge's verdict (as printed, abridged to the judged lines)

```
5.1 p3-probe-idle: GRBM LATCHED: SQ NOT STARTED, GL2C NOT STARTED reported, not used
5.1 p3-probe-L3: GRBM LATCHED, SQ STUCK, GL2C UNCLASSIFIED
am2 idle control: PASS: p3-probe-idle: SQ and GL2C d23 = d45 = 0
am2 KIQ SAMPLES: NOT GIVEN: p3-probe-L3 SQ STUCK; p3-probe-L3 GL2C UNCLASSIFIED
gate for run M: FAILED: CPU CANNOT SAMPLE, PROBE UNCLASSIFIED
H-cp: not shown with MMIO reads
reported: p3-probe-L3: ib 0, 134856840 ns; kiq wreg: 3 sent, 0 failed, submit-to-fence 4797-6504 ns
reported: p3-idle-obs: kiq wreg: 546 sent, 0 failed, submit-to-fence 4346-6041 ns
reported: p3-idle-obs: raw GRBM_GFX_INDEX words: 0x00000000 x 545
step 1 verdict: CPU CANNOT SAMPLE
```

Run M was not run.

## What the raw data shows (a reading, not a verdict)

| Observation | Data | Reading |
|---|---|---|
| **The KIQ is not held by the GFX load** | Under L3, the KIQ samples took 4.8-6.5 us from submit to fence. The entry IB on the GFX ring took 134.9 ms in the same probe | A KIQ submission is not queued behind a long GFX dispatch. This is the property a per-period sample needs, and P3 shows it |
| **A KIQ write of 0x401 does not make MMIO see SQ or GL2C** | `sq2` = 0x2fffe8 from R1 to R5; `gl2c1` 0 until R5, which reads 0x0e | H-cp is not shown with MMIO reads |
| **P2's "SQ latched once" reading is withdrawn** | `sq2` = 0x2fffe8 in P2 and in P3: the same word in two boots, with different times between start and R1 (`COUNT` 0x19561 in P2, 0x1bc5f in P3) | A count would differ between the two runs, so the word is not a count. What it is cannot be told from these runs |
| **The `idx` flag is explained** | The period's raw `GRBM_GFX_INDEX` read is 0x00000000 in all 545 periods | Read by CPU MMIO, `GRBM_GFX_INDEX` gives 0, so the read-back compare can never match. Any CPU check of the index has to be dropped or done another way |
| The CPU's cost | `t_seq` as in P and P2 | |

## What follows

Step 1 goes back to the author (amendment 2, section 2). There are three ways on:
- **V2:** the SAMPLE event on the KIQ.
- **Step 1b:** reads by the CP instead of by MMIO.
- **The research note's A:** RLC SPM.

P3 adds two facts:
- the KIQ is fast under a GFX load;
- the CPU's MMIO view of SQ, GL2C and `GRBM_GFX_INDEX` is not what the CP sees.

This points at a KIQ submission that **both samples and reads**, the S7 sample on the KIQ:
`WRITE_DATA` 0x401 (or the SAMPLE event first), then `COPY_DATA` from PERF (source select 4,
M `sid.h:104`, `:111`) per SE and instance into memory. The CP would then also set the index.

# Run P4 (2026-12-10, amendment 3, step 1b: the KIQ samples and the CP reads)

- Run `20261210-193635-perf-policy`, cases `p4-safe` .. `p4-fixed-last`, all 11 exit 0, 28 s.
  - The batch `board/2026-12-10c` was `main` of 2026-12-10 11:43 plus `power` of 2026-12-10 15:13.
  - Image SHA-256 `26117e97...` (the EFI), kernel `#3 SMP PREEMPT_RT Thu Dec 10 19:32:46 UTC 2026`.
  - Freshly booted: `p4-safe` ran at an uptime of 32.2 s.
- Before the batch:
  - `make -j8 -k -C system check` and `make -C tests/perf check`: exit 0.
  - `os/build.sh build`: exit 0.
  - `os/build.sh test`: 1 failure on the first run, 0 on the rerun. The failure was boot3's watchdog test: no "watchdog test: feeding stopped" in 120 s. 0004 does nothing at boot, so the failure is intermittent and not 0004's.
  - Title F and title D were asked first; there was no stamp.
- Unattended. **No hang, no ring timeout, no GPU reset, no KIQ or TLB failure line.**
  - The only kernel line was a `pm_sample` stack-depth note.
- Restored as before: SHA-256 `6be0bb2e...`, kernel `#16`, launcher running, no stamp. Both tracks were told.
- Captures: the power folder's `captures/20261210-193635-perf-policy/`.

## The judge's verdict (as printed, abridged to the judged lines)

```
5.1 p4-probe-idle: GRBM LATCHED: SQ NOT STARTED, GL2C NOT STARTED reported, not used; the CP's words
5.1 p4-probe-L3: GRBM LATCHED, SQ STUCK, GL2C NOT STARTED: the CP's words
5.1 read-backs: no RB FIELD DIFF
am3 CP SAMPLES: NOT GIVEN: p4-probe-L3 SQ STUCK; p4-probe-L3 GL2C NOT STARTED
am3 idle control: PASS
am3 index control: INDEX CONTROL FAILED: all 16 equal; GL2C REQ, instance 0 to 15: 0 x 16
am3 p4-idle-obs flags: PASS: kiq 0, cp 0
5.3 GFXOFF: NO GFXOFF SEEN
gate for run M: FAILED: CP CANNOT SAMPLE, INDEX CONTROL FAILED
reported: kiq sr: 6 + 6 + 547 sent, 0 failed, submit-to-fence 32.8-38.6 us (idle and under L3 alike)
reported: p4-idle-obs: the CP's GRBM_GFX_INDEX copy 0x2000000f x 546
step 1 verdict: CP CANNOT SAMPLE
```

Run M was not run.

## What the raw data shows (a reading, not a verdict)

| Observation | Data | Reading |
|---|---|---|
| **The CP sees exactly what the CPU sees** | In both probes, all five R's six words are identical in the CP's copies and in the CPU's MMIO reads: GRBM latched; SQ `sq2` = 0x2fffe8 constant; GL2C 0 | The reading path was not the defect. P3's question ("a latch MMIO does not see") is answered: there is no latch to see |
| **SQ and GL2C do not count after the entry IB** | R5's full read set under L3: SE 0 counter 2 = 0x2fffe8; SE 0 counters 5 and 7, all of SE 1's, and all 16 GL2C `REQ` = 0. Every select reads back as written (SQ 0xf040 / 0xf03b / 0xf038, GL2C1 0x3 on all 16 instances), `SQ_PERFCOUNTER_CTRL` 0x7f, `RLC_PERFMON_CLK_CNTL` 1, `CP_PERFMON_CNTL` 1 | The selects and the state are as S7 had them, but neither a CPU nor a KIQ `WRITE_DATA` of 0x401 gives SQ or GL2C values. The 0x2fffe8 is the same word in P2, P3 and P4, so it is not a count |
| **The CP's index writes take** | The CP's copy of `GRBM_GFX_INDEX` after its writes is 0x2000000f (SE 0, instance 15, SA broadcast) in every period; the CPU's MMIO read of the same register is 0 | The CP sees the index the CP wrote. The CPU's read of 0 is a property of the CPU's MMIO view. The index control failed only because GL2C is 0 everywhere |
| **What still differs from S7** | S7's sample (R `pc_regs.h:295-319`): `EVENT_WRITE PERFCOUNTER_SAMPLE`, then 0x401 by `SET_UCONFIG_REG` with `RESET_FILTER_CAM`, on the GFX ring's ME, with timestamp copies | Every path tried since run P wrote 0x401 without the SAMPLE event, and P3/P4 sent it from an MEC queue by `WRITE_DATA`. SQ and GL2C may need the event (V2), or the sample from the ME, or the `SET_UCONFIG_REG` form. No source states which (amendment 4 lists them) |
| The KIQ's cost | One "sr" (21 writes, 48 copies) takes 32.8-38.6 us submit to fence, the same at idle and under L3 | 0.4 % of a 10 ms period |

## What follows

Step 1 goes back to the author (amendment 3, section 2). There are two ways on:
- **V2:** the SAMPLE event before the 0x401 in the same "sr" submission. The kernel sends no
  `EVENT_WRITE` on the KIQ, so whether the KIQ takes one is not known. A wedged KIQ holds until a
  power cycle.
- **The research note's A:** RLC SPM.

P4 narrows the question to the sample packets themselves: the event, the engine, or the write form (amendment 4).

## Run P5 (amendment 4, V2: the SAMPLE event in the KIQ submission)

Batch `board/2026-12-10d` (main of 2026-12-10 16:30 + power of 2026-12-10 17:02, merge of 2026-12-10 17:03), run on 2026-12-11.
The image was built from that commit: efi SHA-256 4912ef70… (the `ariel update` rebuild). The
board was in safe mode on a fresh boot, with the other tracks asked first. The author approved
the run in chat ("Prossiga sobre o teste para o S9"). Run `20261211-210613-perf-policy`: the 11
cases ran, every one exit 0, in 28 s. Judge output: `captures/20261211-210613-perf-policy/judge.txt`.

```
am3 CP SAMPLES: NOT GIVEN: p5-probe-L3 SQ STUCK; p5-probe-L3 GL2C NOT STARTED
am3 idle control: PASS
am3 index control: INDEX CONTROL FAILED: all 16 equal; GL2C REQ, instance 0 to 15: 0 x 16
am3 p5-idle-obs flags: PASS: kiq 0, cp 0
5.3 GFXOFF: NO GFXOFF SEEN
gate for run M: FAILED: CP CANNOT SAMPLE, INDEX CONTROL FAILED
reported: kiq sre: 6 + 6 + 547 sent, 0 failed, submit-to-fence 32.7-40.0 us
step 1 verdict: CP CANNOT SAMPLE
```

Run M was not run. The board was restored afterwards. The image it held before the batch
(6be0bb2e…) had no local copy, so main's current `os/out` build went on instead (SHA-256
49dcae9c…, built 2026-12-11 11:50). It booted, and the launcher ran with no hot stamp.

| Observation | Data | Reading |
|---|---|---|
| **The KIQ takes `EVENT_WRITE PERFCOUNTER_SAMPLE`** | 559 "sre" submissions, rc 0, none failed, 32.7-40.0 us submit to fence. No KIQ timeout, no kernel error | The first `EVENT_WRITE` on the KIQ neither wedged it nor slowed it. The event is accepted (or ignored) by the MEC |
| **The event changes nothing in the counters** | Exactly P4's words. Under L3 SQ `sq2` is 3145704 (0x2fffe8) in every R and in the CPU's reads; SQ counters 5 and 7, all of SE 1 and all 16 GL2C `REQ` read 0. At idle SQ and GL2C read 0. GRBM latches | Difference 1 (the event) is ruled out on the MEC. SQ and GL2C still do not count, or are not sampled, from a KIQ submission |
| The CP's index writes take | The CP's `GRBM_GFX_INDEX` copy is 0x2000000f in every period | As P4 |

## What follows

Step 1 goes back to the author (amendment 4, the gate-fail branch). These differences from S7's
proven sample remain:
- **2, the engine.** S7 sampled from the GFX ring's ME. A per-period sample on the GFX ring is
  option 8B of amendment 1: a kernel IB every period.
- **3, the write form.** 0x401 by `SET_UCONFIG_REG` with `RESET_FILTER_CAM`, not by `WRITE_DATA`.
  This is untested on any engine but S7's.
- **The research note's A:** RLC SPM.

## Run P6 (amendment 5, 8B: S7's exact sample in a kernel GFX-ring IB)

Batch `board/2026-12-11` (main of 2026-12-11 12:15 + power of 2026-12-11 19:30, merge of 2026-12-11 19:30; the judge fix of 2026-12-11 19:44
merged as the 2026-12-11 20:48 commit before the run). The checks (compute, graphics, `system check`, perf), `os/build.sh
build` and the QEMU test all exited 0. The efi installed: SHA-256 2b9e42f0… The board was idle
(the launcher only; a hot stamp from title F's 2026-12-11 commit, whose session and title D's were not
open), put in safe mode and rebooted fresh. The run was announced to the author in one line
(the 2026-12-11 board rule). Run `20261211-235453-perf-policy`: the 13 cases ran, every one
exit 0, in 60 s, no hang. Judge output: `captures/20261211-235453-perf-policy/judge.txt`.

```
am5 S7 CONTROL p6-s7-L3a: PASS   (SE 0 INSTS_VALU 0 -> 16106578260, GL2C 0 REQ 0 -> 2013287920, 960 samples)
am5 S7 CONTROL p6-s7-L3b: PASS   (the same)
am5 LOAD BETWEEN: MET: 40 dispatch windows; 2 between the entry and R3, 1 between R3 and R5
5.1 p6-probe-L3: GRBM LATCHED, SQ LATCHED, GL2C LATCHED: the CP's words
am5 CP SAMPLES: every IB of both probes rc 0, left 0, S7's span 3456-3624 CP ticks (<= 4000),
                the idle probe's slowest 124440 ns (<= 1000000)
am5 idle control: PASS: SQ d23 = d45 = 0
am5 index control: PASS: GL2C REQ instance 0 to 15 not all equal
am5 p6-idle-obs flags: PASS: gfx 0, cp 0, wait 0
5.3 GFXOFF: NO GFXOFF SEEN
gate for run M: PASSED
step 1 verdict: GATE PASSED (run M deferred to amendment 6; step 1 not finished)
```

The board was restored afterwards: safe mode off, main's efi 49dcae9c… synced with a reboot; it
booted, the launcher ran, no hot stamp.

| Observation | Data | Reading |
|---|---|---|
| **The kernel's GFX-ring IB samples SQ and GL2C** | Under L3, SQ `sq2` of SE 0 goes 3145704 -> 1613803530 -> 2419132443 over R1-R5 (SE 1 2415986739 at R5); GL2C `REQ` of instance 0 0 -> 201328792 -> 301993188; the 16 GL2C instances differ (301992960-301993188). At idle SQ and GL2C read 0 | The first sample that counts outside user space. Differences 2 (the engine) and 3 (the write form) together are what P2-P5 lacked; which of the two matters is not known yet (am5: remove pieces after a pass) |
| The CPU's MMIO words equal the CP's copies | Same five values per block | Once the GFX ring has sampled, MMIO sees the latched values too: the latch, not the read path, was missing in P2-P5 |
| **The IB waits behind the load on the GFX ring** | Submit to signal: idle 57-169 us (546 IBs of `p6-idle-obs`, mean 131 us); under L3 the "gr" IBs took 358-359 ms, the "gs" ones 78-82 us | One GFX ring: a sample queued behind a long dispatch runs when the dispatch ends. A 10 ms period cannot hold under a title's long IBs. Amendment 6's windows must bracket each repetition with the measured latency |
| S7's span costs more in the kernel IB | 3456-3624 CP ticks (median 3588 in `p6-idle-obs`) against S7's 2632 median, 2660 max | Within the pre-registered 4000; the cause is not studied |
| COUNT rate | 10.13 per CP tick at idle (S7's idle 10.158) | GRBM `COUNT` agrees with S7 |
| No GFXOFF | dCOUNT > 0 in every period, `amdgpu_gfxoff` 0 before and after | As P2-P5 |

## What follows

The gate for run M passed; step 1 is not finished. Next, amendment 6: run M's windows as the
samples bracketing each repetition, using P6's latencies (an IB behind a 359 ms dispatch). Then
remove pieces one at a time (the event, the CAM write form, the 82-counter list) to find what
the sample needs. RLC SPM is not needed for step 1.
