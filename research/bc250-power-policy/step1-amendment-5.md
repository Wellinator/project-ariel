# S9 step 1: amendment 5, option 8B, S7's sample by a kernel IB on the GFX ring (pre-registered, 2026-12-11)

Run P5 failed amendment 4's gate (`step1-results.md`, "Run P5"): the KIQ takes
`EVENT_WRITE PERFCOUNTER_SAMPLE`, but SQ and GL2C still give no counts. Two differences from S7's
board-proven sample stayed open: the engine (the GFX ring's ME, not an MEC queue) and the write
form (`SET_UCONFIG_REG` with `RESET_FILTER_CAM`, not `WRITE_DATA`). The author approved option (a)
on 2026-12-11 ("Prossiga com a recomendação (a)", `docs/DECISIONS.md`, last row), amendment 1's
8B. **Every period, patch 0004 submits one kernel IB on `gfx_ring[0]` that carries S7's sample
span packet for packet and copies into 0004's GTT buffer.** The CPU reads only memory. This closes
both open differences at once. The rule: reproduce S7 first, remove pieces only after a pass.

**The hypothesis (H-gfx):** after 0004's entry IB, a kernel GFX-ring IB carrying S7's span copies
SQ's and GL2C's counts, as S7's user IBs did (R `research/bc250-power-characterization/results.md`,
"Branch and counters"). No source covers a VMID-0 kernel IB doing the same.

Sources: kernel 6.18.62 (K), Mesa 26.2.6 (M), repository (R); "0004:N", a line of `os/br2-external/patches/linux/0004-*.patch`.

## 1. What changes in 0004

### 1.1 The period IB ("gs"), dword by dword, in S7's order

S7's span is `pc_emit_sample()` (R `tests/perf/pc_regs.h:295-319`; its emitters `pc_set_ucfg()`
:229-238, `pc_event()` :240-248, `pc_copy()` :250-262, `pc_cntl()` :264-267). The kernel builds
it with K `nvd.h` macros, as the entry IB already does (0004:867-913):

| # | Packet | Words | Source |
|---|---|---|---|
| 1 | `COPY_DATA` timestamp -> `cp_s` | `PACKET3(0x40, 4)`; `SRC_SEL` 9 \| `DST_SEL` 5 \| `COUNT_SEL` (bit 16) \| `WR_CONFIRM` (bit 20); 0; 0; addr lo; addr hi | R `pc_regs.h:297`; K `nvd.h:252-258`, `:289` (`SRC_SEL__GPU_CLOCK_COUNT` 9 = M `sid.h` `COPY_DATA_TIMESTAMP`) |
| 2 | `EVENT_WRITE` | `PACKET3(0x46, 0)`; `EVENT_TYPE(0x1b)` \| `EVENT_INDEX(0)` | R `:298`; K `nvd.h:326-328`, `navi10_enum.h:14183` |
| 3 | `CP_PERFMON_CNTL` = 0x401 | `PACKET3(0x79, 1)` \| bit 2 (`RESET_FILTER_CAM`); `reg - 0xc000`; 0x401 | R `:299`, `:234`, `:264-267`; K `nvd.h:535-536`; M `sid.h` `PKT3_RESET_FILTER_CAM_S`, `ac_cmdbuf.h:329-334` |
| 4 | `GRBM_GFX_INDEX` = SE 0 / inst 0 / SA bcast (0x20000000) | `SET_UCONFIG_REG`, no bit 2 | R `:300` |
| 5 | GRBM `COUNT`, `GUI_ACTIVE` (values 0, 1) | 2 `COPY_DATA` `SRC_SEL` 4, 64 bits | R `:301-302`; K `nvd.h:284` |
| 6 | per SE s = 0, 1: index (s, 0); SQ counters 0-7 (values 2 + 8s + n) | 1 `SET_UCONFIG_REG` + 8 `COPY_DATA` | R `:305-309` |
| 7 | per GL2C i = 0..15: index (0, i); GL2C counters 0-3 (values 18 + 4i + n) | 1 + 4 | R `:310-314` |
| 8 | `GRBM_GFX_INDEX` = broadcast (0xE0000000) | `SET_UCONFIG_REG`, no bit 2 | R `:316` |
| 9 | `COPY_DATA` timestamp -> `cp_e` | as row 1 | R `:317` |

Rows 1-9 are S7's span whole: all 82 values in `pc_values()` order (R `pc_regs.h`), nothing
interleaved. **Step 1b's register reads follow it, after `cp_e`**, as extra packets: `COPY_DATA`
`SRC_SEL` 0, 32 bits, `DST_SEL` 5, `WR_CONFIRM` (K `gfx_v10_0.c:8993-9008`, 0004:519-523):
`CP_PERFMON_CNTL`; index (0, 0), the GRBM select; per SE index (s, 0), SQ selects 2, 5, 7; per
instance index (0, i), GL2C `SELECT1`; `GRBM_GFX_INDEX` itself (SE 0 / instance 15); broadcast.

- **Size:** S7's span 6 + 2 + 3 + 20 x 3 + 82 x 6 + 6 = 569 dwords (S7's own `pc_sample_dw()`
  bound); the reads 6 + 20 x 3 + 24 x 6 = 210; **779**, padded to 784 with `ring->funcs->nop` as
  the entry IB is (0004:946-954), 3136 bytes from the 1 MiB IB pool (K `amdgpu_ring.h:69`). The
  read IB ("gr") lacks rows 2-3: 774, padded to 776. `BUILD_BUG_ON` pins both.
- **The slot**, 194 dwords, every 64-bit destination qword-aligned (K `nvd.h:270`):
  - 0-1 `cp_s`, 2-3 `cp_e` (S7's `ts`, `ts + 8`);
  - 4 + 2v: S7's value v (v = 0..81; S7's `dst + 8v`);
  - 168 `CP_PERFMON_CNTL`; 169 the GRBM select; 170 + 3s + k SE s's SQ selects 2, 5, 7; 176 + i
    GL2C instance i's `SELECT1`; 192 the CP's `GRBM_GFX_INDEX`; 193 pad, never written.
  - **Step 1b's 71 words are a view of it**: `COUNT` at 4-5, SE s's SQ counter n at 8 + 16s + 2n,
    GL2C instance i's `REQ` at 42 + 8i, the register words at 168-192. The flags and the probe's
    six words read those offsets. The sentinel covers dwords 0-192.
- **The page check:** six slots (R1-R5 and the period's) take 6 x 194 x 4 = 4656 bytes, 560 more
  than one 4096-byte page. The smallest deviation is **one buffer of two pages** (8192 bytes, the
  same `amdgpu_bo_create_kernel()` call with `2 * PAGE_SIZE`), pinned by
  `BUILD_BUG_ON(6 * 194 * 4 > 2 * PAGE_SIZE)`. Nothing is dropped.
- **The engine and the write confirm.** `COPY_DATA`'s control word is the same on the ME as on
  the MEC: bit 30, Mesa's `COPY_DATA_ENGINE_PFP` (M `sid.h:98-114`), is 0 in S7's `pc_copy()` and
  K's `emit_rreg` (the ME copies; K `nvd.h` names no engine field); `WR_CONFIRM` is S7's. K's
  `emit_wreg` on the GFX ring (`WRITE_DATA` `ENGINE_SEL(1)`, K `gfx_v10_0.c:9010-9025`) is **not**
  used for the index: S7 never sent it.
- **The template.** The period IB never changes (its slot is fixed): built and checked once at
  entry by a kernel port of `pc_ib_check()` (R `pc_regs.h:361`: only `SET_UCONFIG_REG` of the
  allowed registers, `EVENT_WRITE` 0x1b, `COPY_DATA` to memory, NOP, the index left at broadcast),
  then copied into each period's job. **The port's one extension:** `pc_ib_check()` takes
  `COPY_DATA` only with `SRC_SEL` 4 or 9; the port also takes `SRC_SEL` 0, from a list only
  (`CP_PERFMON_CNTL`, `GRBM_PERFCOUNTER0_SELECT`, SQ selects 2/5/7, `GL2C_PERFCOUNTER1_SELECT`,
  `GRBM_GFX_INDEX`). A selftest control (a read of a register off the list) must be refused.
- **The word check.** The status block prints the template once (`gfx ib <n> <hex words>`). The
  judge compares its first 569 words with `pc_sample --check-only --se 2 --gl2c 16 --dump`'s
  sample IB (R `pc_sample.c`), word for word, the 168 address dwords apart, and rebuilds the other
  210 itself (selftest control: bit 2 of row 3 cleared must fail on that word).

### 1.2 What stays and what goes

- **Stays:** the entry IB's packets (0004:882-913); the CPU's select read-back; step 1b's 71
  words (a view of the slot); the sentinel; the flags and their bits (0004:599-609: `sel` 0, `cntl`
  1, `idx` 2, `reset` 3, `stall` 4, `late` 5, `skip` 6, `cp` 8); the exit span by MMIO; no boot work.
- **Goes:** every KIQ submission ("sre", "r"), its `WRITE_DATA` builder and fence rule
  (0004:1102-1281); `probe-cp` gives -EINVAL. **No KIQ comparison mode is kept**: P4 and P5
  settled what the KIQ gives (its copies equal the CPU's MMIO words), and it would add an untested
  submission to the run that judges the GFX path. The CPU's MMIO words after each R stay, reported.
- **Renamed:** flag `kiq` (bit 7) -> `gfx` (bit 7, an IB failed); status line `gfx <gs|gr> <n> <errors> <ns_min>
  <ns_max> <last_rc>`; kernel line `clock policy: gfx <errno>`. **New:** flag `wait`, bit 9 (the
  previous IB not signalled, nothing submitted); `cp_s cp_e` in each sample line, CP ticks (100 MHz nominal,
  99.81 MHz real, R `research/bc250-power-characterization.md:39`).

### 1.3 Every difference left between S7's IB and this kernel IB

| Difference | Why it stays | Expected effect |
|---|---|---|
| **The addresses and the buffer.** S7's values went to user VA in an `ARIEL_HEAP_GTT_READBACK` heap (`pc_sample.c:509`); here to a two-page `amdgpu_bo_create_kernel()` GTT buffer (section 1.1) | The six slots need 4656 bytes | Address dwords; differing caching / snoop attributes may change each `WR_CONFIRM` copy's latency (an over-limit span) |
| **VMID 0, a kernel BO.** S7's IB ran in its process's VM; this one comes from `AMDGPU_IB_POOL_DELAYED` and copies to a GART address | A kernel job has no VM (K `amdgpu_job.c:208-229`: `vm` NULL, `vmid` 0) | The kernel's own IB test writes GTT memory this way (K `gfx_v10_0.c:4071-4125`). The entry IB, a VMID-0 job, ran in P2-P5 with `ib 0` |
| **The framing's VM part.** S7's job got its VMID's flush and PASID mapping as the kernel needed. This one gets no VM flush (`vm_pd_addr` invalid, K `amdgpu_vm.c:802-803`), only VMID 0's PASID mapping, once (`:796-798`, `:843-844`) | Kernel jobs | The rest of the framing is the same for both: pipeline sync on a context change, `CONTEXT_CONTROL`, `FRAME_CONTROL`, HDP flush and invalidate, the fence (K `amdgpu_ib.c:198-209`, `:239-276`, `:293`) |
| **The submission.** S7: one user context, a 64-slot ring, no wait between samples (R `tests/perf/pc_sample.c:12-27`, `:458-480`). Here: one drm_sched entity per session, at most one IB outstanding | The kernel side (section 2) | None on the packets. One entity for the whole session gives every IB of the session one fence context, as S7's context did (K `amdgpu_ib.c:151-152`, `:198`). **This changes the entry IB's code too**: today it makes an entity per call (0004:915-986) |
| **The register reads after `cp_e`** (210 dwords S7 never sent) | Step 1b's flags need them | They come after S7's whole span, read registers and write none but the index, left at broadcast |

No SDK preamble is missing: S7's sample IB was its span plus NOP padding, alone in its submission
(R `pc_sample.c:461-474`, `sdk/src/device.c:182-202`); Ariel's preamble is for titles only.

### 1.4 The probe, `probe-gfx`

Amendment 3's sequence, every R a GFX IB: entry IB; entry sample "gs"; sleep, R1 = "gr"; sleep,
R2 = "gr"; R3 = "gs"; sleep, R4 = "gr"; R5 = "gs"; the read-backs by CPU MMIO; the exit.
- **The wait:** each R at most 1000 ms (0004:320), else -ETIMEDOUT. **The sleep:** 20 ms, not
  1 ms (twice L3's `--gap-ms 10`), so a load dispatch likely starts between two probe IBs (§4).
- **The locks:** none is held while an IB is waited for (the entry's rule, amendment 1 section 5:
  a hung IB leaves the reset path free). The select read-backs and the CPU's MMIO words take the
  reset read lock and `grbm_idx_mutex` as today, released before the next submission. **Status:**
  each R line gains `kind <gs|gr> rc ns cp_s cp_e left`; R5's read set printed in full, as before.

## 2. Scheduling

- **Submission:** as the entry IB: `amdgpu_job_alloc_with_ib()`, `amdgpu_job_submit()` on the
  session's entity (`DRM_SCHED_PRIORITY_NORMAL`, job ID `AMDGPU_KERNEL_JOB_ID_CLOCK_POLICY`,
  0004:195), made at entry and ended with `drm_sched_entity_fini()` at `fixed`, suspend, hardware
  fini and reboot (fini does not wait for a stopped scheduler, 0004:903-914). `KERNEL` priority,
  which would pass queued title jobs, is a later step: it is not S7.
- **One outstanding.** Each period: (1) an outstanding IB whose fence signalled is **harvested**
  (its read set, `cp_s` / `cp_e`, `t_seq` = submit to `dma_fence_timestamp()`); (2) one not yet
  signalled gives `wait` and nothing is submitted, which is not a failure; (3) otherwise a new
  "gs" is submitted and waited for at most 2 ms (a fifth of the period; the idle entry IB took
  41-42 us in P2), then harvested or left for a later period.
- **A late sample is used** (P2's entry IB: 135 ms under L3; S7 never sampled inside a dispatch,
  R `results.md:41-42`): its deltas run from the last sample used over its CP interval; the periods
  between carry `wait`. `late` (0004:1441-1442, `:1457`) marks an interval over 100 ms and no
  longer suppresses the delta.
- **The bound:** an IB outstanding at 1000 ms gives `gfx` -110 and one kernel line; 0004 keeps
  waiting (a pushed job cannot be withdrawn) and submits nothing more. amdgpu's own GFX job
  timeout is 10 000 ms (K `amdgpu_device.c:4370`), so 0004 reports first.
- **-EBUSY** (`skip`, or `wait` with an IB outstanding): `csp_state_ok()` fails (0004:811-818),
  the ring's scheduler not ready, no page, an IB outstanding, the session stopped. **A GPU reset
  stops the session:** a fence error or a changed `adev->gpu_reset_counter` (K `amdgpu_vm.c:870-871`)
  makes every later period `skip` until `fixed` (the begin state is lost; no automatic re-entry).
- **The page** is freed at `fixed` only once the last fence signalled (as 0004:1066-1084). **GFXOFF
  and runtime PM** are held from each submit to its harvest (no gating on this chip, K
  `nv.c:873-874`; 5.3 stays). **`grbm_idx_mutex` is not held** while an IB is outstanding: it orders
  CPU MMIO only and would block kernel paths for the whole latency (hazard: section 3).

## 3. Risks

- **The framing of every job.** `amdgpu_ib_schedule()` frames this IB as every job, S7's
  included. The fence context changes between a title's job and 0004's, both ways (K
  `amdgpu_ib.c:198`); each change gives a **pipeline sync** (`WAIT_REG_MEM` until the ring's last
  fence, K `amdgpu_vm.c:832-833`, `gfx_v10_0.c:8755-8763`) and `CONTEXT_CONTROL` with its load
  bits (K `amdgpu_ib.c:241-248`, `gfx_v10_0.c:8820-8851`): two drains per period while a title
  renders. The fence's `RELEASE_MEM` writes GL2 back (K `gfx_v10_0.c:8722-8753`). **None of this is
  measured in P6, which has no title**; title F's frame time with `observe` on and off measures it.
- **The title's state.** The IB writes only `CP_PERFMON_CNTL` and `GRBM_GFX_INDEX` (left at
  broadcast). The kernel's `CONTEXT_CONTROL` carries no shadow addresses on GFX10:
  `cp_gfx_shadow` is set only by K `gfx_v11_0.c:709-715`, MCBP is off unless `amdgpu_mcbp=1` or
  SR-IOV (K `amdgpu_device.c:4459-4471`), so no CE / DE meta (K `gfx_v10_0.c:8650-8682`). What froze
  this board was a user IB's own `CONTEXT_CONTROL` with shadow enables (R
  `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md:204-212`); this IB has none (the template check
  refuses 0x28). Pushed state survived the kernel's packets between submissions (ibid. `:218-222`).
- **Preemption and queueing.** MCBP off: nothing preempts; the sample runs only between IBs,
  **blind inside a long dispatch** (8B's known cost, amendment 1). drm_sched's default policy is
  FIFO (K `scheduler/sched_main.c:87`): a `NORMAL` kernel job waits behind every job other entities
  queued earlier, up to `amdgpu_sched_jobs` = 32 per entity (K `amdgpu_drv.c:176`);
  `amdgpu_sched_hw_submission` = 2 (`:177`, `amdgpu_ring.c:238-261`) only limits jobs in flight.
  Under a title that queues ahead, a sample can wait several frames; `t_seq` records it.
- **`GRBM_GFX_INDEX` is written by the CP from the GFX ring.** A kernel CPU path writing it by
  MMIO at that moment is not excluded; S7's user IBs and every Mesa perf query had the same
  exposure. The CPU's MMIO read gives 0 while the CP sees its own word (P3, P4); whether they are
  one register is not known. No title, `pc_sample` or `pm_sample --counters` may use the counters
  alongside `observe` (amendment 3 section 3; step 2 designs it).
- **Can P6 hang the GPU? Possibly; it is not expected.** Proven: the packets (S7's span, 100 IBs
  a second in S7's 120 s L3 cases, R `tests/plans/perf-char.tests:104`), the path (the entry IB,
  `ib 0` in every entry of P2-P5), the framing (the kernel's own). New: `EVENT_WRITE` 0x1b and
  `COPY_DATA` PERF / timestamp from a VMID-0 job, 100 kernel jobs a second. A GFX hang on this
  board has not recovered (the `cc` case above). **The rule of 2026-12-11** (title-f commit
  of the same day, `docs/DECISIONS.md`, not yet on main): the run is announced to the author in one line
  and runs; on a freeze the author power-cycles the board by the smart plug; the board's tracks
  are asked first.

## 4. Run P6

**Before the batch:** `make -j8 -k -C system check`, `make -C tests/perf check`, `os/build.sh
build` and `test`; the board's tracks asked, the stamp read; a fresh boot in safe mode, as P5.
**Envelope:** 1000-2000 MHz (these cases at 1000), 1000 mV, one run at a time.

**The cases** (P5's, renamed `p6-*`, same order and commands, except where noted):
1. `p6-safe`, `p6-dbg-mount`, `p6-boot`, `p6-fixed-first`, `p6-set-1000`, `p6-gfxoff-pre`,
   **`p6-s7-L3a`** (new: perf-char's `pc-mem-1x` command, S7's own `pc_sample` with L3, 0004 `fixed`);
2. `p6-probe-idle` (`probe-gfx`, no load), then `p6-probe-L3` (`probe-gfx`, L3 at **`--reps
   40`**, not 20: with L3 the only client and at most one L3 job queued, 7 IBs, each up to 2
   dispatches behind, plus 3 sleeps of 20 ms, take at most about 1.95 s at about 135 ms a dispatch
   (an estimate from P2's and P3's entry IB); 20 reps,
   about 2.9 s from 1 s before the probe, are too short; 40 last about 5.8 s);
3. `p6-idle-obs` (`observe`, 5 s, no load), then **`p6-s7-L3b`** (`p6-s7-L3a` again);
4. `p6-gfxoff-post`, `p6-fixed-last`.

**Judgement** (P5's rules, each "sre" read as "gs" and each "r" as "gr", changed as follows):
- **LOAD BETWEEN** (precondition of `p6-probe-L3`): one L3 dispatch window `[c0, c1]` (the
  `.pms` records) lies between the entry sample's `cp_e` and R3's `cp_s`, and another between
  R3's `cp_e` and R5's `cp_s`. Both are on the CP's time line, as S7's B9 rule compared them (R
  `research/bc250-power-characterization/amendment-1.md:92`). If not met, `p6-probe-L3` is NOT
  JUDGED (LOAD NOT BETWEEN), never CP CANNOT SAMPLE.
- **S7 CONTROL**, in `p6-s7-L3a` and `-L3b` each: SE 0 `INSTS_VALU` and GL2C instance 0 `REQ`
  increase from its PCS1's first sample to its last. `-L3a` failing: the image or boot does not
  count; `-L3b` alone failing: 0004 left damage. Either: every CP verdict NOT JUDGED, a STOP.
- **CP SAMPLES**, all required: SQ and GL2C LIVE or LATCHED on the CP's words in `p6-probe-L3`
  only (LOAD BETWEEN is its precondition alone); GRBM LIVE or LATCHED in both probes; every IB of both probes signalled with status 0, no sentinel
  left (timestamps included), `cp_s < cp_e`; the cost limits below met.
- **CP CANNOT SAMPLE:** SQ or GL2C NOT STARTED or STUCK in `p6-probe-L3` with LOAD BETWEEN met,
  or GRBM NOT STARTED or STUCK in either probe; every IB of that probe succeeded within the cost
  limits, S7 CONTROL passed. **SUBMISSION FAULT:** any other failed,
  timed-out or over-limit IB, or a sentinel left; named with the case, the R and the error.
- **The cost limits, per IB:** S7's span (`cp_e - cp_s`; 106 packets: 84 `COPY_DATA`, 21
  `SET_UCONFIG_REG`, 1 `EVENT_WRITE`) at most **4000 CP ticks** (40 us nominal) in every IB of the
  0004 cases. S7 measured this span on this engine: 2616-2660 ticks, median 2632 (about 26.3 us),
  the same at idle and under L3 (R `captures/20261130-163223-perf-char/tests/pc-idle.pcs`, 200
  samples; `pc-mem-1x.pcs`, 960). The limit is 1.5 times S7's maximum: more would mean the kernel
  path runs the same packets differently. (Context only: P4's KIQ "sr", 69 packets, 32.8-38.6 us.)
  The whole IB (151 packets, the 25 reads and 20 index writes included) and its framing: submit to
  signal at most 1 ms at idle (amendment 3's bound; P2: 41-42 us). Under L3, reported (min,
  median, max, `wait` count), judged only against 1000 ms. The drains: section 3.
- **The idle control:** SQ `d23 = d45 = 0` in `p6-probe-idle` (no wave runs; the IB dispatches
  none). GL2C at idle is **reported, not judged**: the IB's own fetch, copies and fence may count
  as `REQ` (no source says); a non-zero value fails nothing.
- **The index control:** as amendment 3, on `p6-probe-L3`'s R5. **Kernel log:** the `set-*`
  cases' 9 lines, as before; `clock policy: gfx -110` in `p6-probe-L3` is a SUBMISSION FAULT; a
  STOP: `clock policy: ib`, any other `clock policy: gfx` line, amdgpu's ring timeout, GPU reset,
  `Illegal register access`, SMU, KIQ or TLB failure lines.
- **GPU WEDGED** (no answer): a STOP the operator records; power cycle, `ariel sync` (amendment 4).
- **The gate for run M:** CP SAMPLES; LOAD BETWEEN; the S7, index and idle controls passed; no RB
  FIELD DIFF; NO GFXOFF SEEN; no `gfx`, `cp` or `wait` flag in `p6-idle-obs`. **Changed: run M
  does not follow in the same batch.** Its J2 places windows inside a repetition (`step1-design.md`
  5.2), where a GFX-ring sample never lies (S7's branch B). Amendment 6 first rewrites J2's windows
  as the samples bracketing each repetition, with P6's measured latencies.
- **Reported, never judged:** the CPU's MMIO words; GL2C at idle; L3 latencies; uptime, boot id.

## 5. If P6 fails

- **CP CANNOT SAMPLE, with S7 CONTROL passed:** S7's user IBs count on the same boot and the
  exact kernel reproduction does not; what is left (section 1.3: VMID 0, the kernel submission)
  no kernel IB can remove. **Next: the research note's A, RLC SPM** (`counter-paths-research.md`,
  fact 3): the RLC itself writes per-interval SQ (per SE) and GL2C deltas to a memory ring every
  32-65535 sclk, with no CP queue. A **pass** would show the counts need no CP sampling packet,
  and the sample would not be blind inside a dispatch. A **fail** would show these counters need
  something only a user submission carries: back to the author with 8C (option 1B) or 8D. SPM's
  open points stay as the note lists them (`RLC_SPM_VMID` 0xf, no golden delay table, 0x411).
- **S7 CONTROL failed:** `-L3a`: the image or boot no longer counts what S7 counted; the image is
  examined first. `-L3b` alone: 0004 left damage; its exit span and `fixed` path, not the image. **LOAD NOT BETWEEN:** an
  amendment lengthens the load or the sleeps; no verdict. **SUBMISSION FAULT:** named, fixed in an
  amendment before any rerun. **GPU WEDGED:** back to the author; 8B is not rerun without a cause.
- **If P6 passes**, pieces are removed one at a time, each with its own pass (the unused counters,
  the register reads, the timestamps), then `KERNEL` priority and the note's C (a compute ring).
