# S4: the clock change's latency, its design and pre-registered verdict (2026-11-26)

Part of [S4, the clock change's latency](../bc250-power-clock-switch.md). Step S4 of
`research/bc250-ps5-power-model.md` (section 6). Written before any S4 run: the rules below are
the pre-registered verdict, as amended in [runs and amendments](runs-and-amendments.md). The
sensor is S3's and S3b's (`s_memtime` / `s_memrealtime`, C1: it counts the clock in effect under
the work that reads it).

## The problem

A clock policy (S9) changes the clock while a title's work runs. Two numbers decide how often it
may do so: how long after the CPU's write the new clock is in effect (the latency), and whether
work already on the GPU pauses while the clock changes (a stall). Neither has been measured on
the BC-250. S4 measures both, at the light load (the sensor's own SALU loop), inside the
2026-11-26 envelope (1000-2000 MHz, 1000 mV).

Acceptance (S4's "done when"): the latency of each measured transition, with its uncertainty,
and the stall answer (none, or the number and length of the pauses), both with numbers, from
runs whose controls failed as required.

## Facts the design rests on (each with its source)

| Fact | Source |
|---|---|
| `vc 0 MHZ MV` only stores the pair; nothing reaches the SMU | Linux v6.18.62 `drivers/gpu/drm/amd/pm/swsmu/smu11/cyan_skillfish_ppt.c`, `cyan_skillfish_od_edit_dpm_table`, case `PP_OD_EDIT_VDDC_CURVE` (stores `cyan_skillfish_user_settings`) |
| `c` sends `RequestGfxclk(sclk)`, then `ForceGfxVid(vid)` (or `UnforceGfxVid` for the magic voltage), and returns after each message's response | same function, case `PP_OD_COMMIT_DPM_TABLE`; `smu_cmn.c` `smu_cmn_send_smc_msg_with_param` (sends, then `__smu_cmn_poll_stat`, under `message_lock`) |
| So the `write("c")` syscall returns after the SMU answered both messages; whether the clock has changed by then is not stated by any source | the two rows above; observed by S4 |
| `AMDGPU_INFO_TIMESTAMP` (0x05) returns `amdgpu_gfx_get_gpu_clock_counter()`; on GC 10.1.3 that reads SMUIO `GOLDEN_TSC_COUNT_UPPER/LOWER_Cyan_Skillfish` (0x0105 / 0x0106), "100MHz" by the kernel's comment | `include/uapi/drm/amdgpu_drm.h` (`AMDGPU_INFO_TIMESTAMP`); `amdgpu/amdgpu_kms.c` `amdgpu_info_ioctl`; `amdgpu/gfx_v10_0.c` `gfx_v10_0_get_gpu_clock_counter` and its `#define`s |
| Whether that TSC is the counter `s_memrealtime` reads: not stated. S3 found `s_memrealtime` within -56..+32 ticks of the CP's `RELEASE_MEM` GPU clock and at its rate (`a` = 0.999998) | `research/bc250-ps5-power-model.md` section 10, "The results". S4 measures the TSC's offset and rate against `s_memrealtime` itself (below) and does not assume they are one counter |
| A job's timeout is 10000 ms on every ring unless `lockup_timeout` says otherwise; Ariel submits on the GFX ring and the image sets no `lockup_timeout` | `amdgpu/amdgpu_drv.c` (`lockup_timeout` DOC), `amdgpu/amdgpu_device.c` (`gfx_timeout = msecs_to_jiffies(10000)`); `sdk/src/device.c` (`AMDGPU_HW_IP_GFX`) |
| GTT pages map with `MTYPE_NC` by default: GPU stores may sit in the GPU's L2 during a dispatch, so their visibility to the CPU before the end-of-dispatch flush is not assumed | `amdgpu/gmc_v10_0.c` `gmc_v10_0_get_vm_pte` |
| The clock change while the GPU works is not new state for the board: on Bazzite `oberon-governor` polled every 50 ms and wrote the same `vc` / `c` pair while work ran (the same work ran in two states 2x apart). That was Bazzite's kernel, not the image's v6.18.62; the image's path is the function cited above | `research/bc250-power-management.md` (oberon-governor, `7e13da6`; "reads `gpu_metrics` every 50 ms"); `docs/BOARD-FACTS/machine-and-clock.md` "GPU clock"; `gpu-clock-set`'s header (the same two writes) |

The safety class follows from the last row: **gw** (one run at a time, the author told, the
kernel log read after each run). The one new thing is a dispatch of about 1.1 s at 1000 MHz, the
longest Ariel has run, at 11 % of the 10 s timeout. If the author prefers to be present for the
first run, it is the author's run (`docs/SESSION-CONTROL.md` 2.6); the plan asks.

## How the PS5 does it, and what we lack

The PS5's clock is decided by the SoC's own power model and applied by its firmware, with no
software write per change (`research/bc250-ps5-power-model.md` section 2). The latency of such a
change is not published. What the BC-250 lacks is the in-firmware decision; it has the
software request path (`pp_od_clk_voltage`). S4 measures that path, the one an Ariel policy would
use; it does not claim the PS5's latency.

## The parts

| Part | What it does |
|---|---|
| `tests/perf/clksw.s` | hand-written GFX10 wave64, `clk.s`'s style and register conventions: per wave `HW_ID1`, then `N` samples; each sample `s_memtime` m, `s_memrealtime` r, `s_waitcnt lgkmcnt(0)`, lane 0 stores `{m lo, m hi, r lo, r hi}` (16 bytes) at `wave_base + 64 + 16 i`, then a SALU loop of `L` iterations (`clk.s`'s loop). The header (16 dwords: magic `0xC1C75A00`, `HW_ID1`, wg, N, L, S, E, then 9 zero dwords) is written first. One optional **stall sample** `S`: the loop that follows sample `S`'s store runs `L + E` iterations, so the extra cycles fall in interval `S + 1` (from sample `S` to `S + 1`), the board control for the stall detector; `S` = 0xFFFFFFFF: none |
| `tests/perf/clksw_test.c` | per repetition: (1) the start point A: `vc 0 A 1000`, `c`, then a settle time; (2) **the epoch brackets**: 8 short IBs, each `t_a = AMDGPU_INFO_TIMESTAMP`, one-wave dispatch of `clksw.s` with `N` = 1, `L` = 0, fence, `t_b`; (3) `vc 0 B 1000` (stores only); (4) the sampler dispatch, submitted at TSC `t_sub` (the sample area and its guard filled with the marker by the CPU before the submit: amendment of run 1, in runs-and-amendments.md); (5) the CPU spins until TSC `t_sub + F`, polling wave 0's sample area (below), then `t0`, `write("c")`, `t1`; (6) polls until the fence, then reads `OD_VDDC` back (after the fence, so the read is never inside the sampled window); (7) the epoch brackets again; (8) checks every record and writes the raw data. A fence timeout (exit 2) or a changed guard (exit 5) writes no file for that repetition and ends the case, as `clk_test`. Modes: `--no-write` (step 5's write skipped: the no-change control), B = A (the message without a clock change), `--stall-at S --stall-loops E` (the stall control), `--check-only` (blob interface, CPU), `--no-dispatch` (control: every record seen missing, and since run 1's amendment every repetition makes at least one poll and no poll sees a sample) |
| `tests/perf/clksw_judge.py` | the verdict, on the PC, from the raw files of every case (below); its selftest on synthetic runs, with controls, in `make -C tests/perf check` |
| plan `perf-clksw` | the cases below, `gfx-ok`, the clock written by `clksw_test` itself and by `gpu-clock-set` at the end |

The clock write. `clksw_test` writes `pp_od_clk_voltage` itself, because the CPU stamps must
bracket the `c` write alone. The file is found from the opened render node (`fstat` on its fd,
`/sys/dev/char/MAJ:MIN/device/pp_od_clk_voltage`). It refuses, before writing anything, any
clock that is not an integer in 1000-2000 and writes only the voltage 1000 (a constant, not an
argument): `gpu-clock-set`'s envelope, no other value. After each `c` it reads the file back, never while
the sampler runs (step 1's after the settle time, step 5's after the fence), and records
`OD_VDDC`. Any write that fails ends the run with exit 1 (no retry, no other value). The
plan's last case is `gpu-clock-set` with `clk_pairs/1000.pair`: the boot's state.

The parameters, chosen offline and fixed in the plan: 2 workgroups of one wave (two CUs, not
assumed to be on two SEs; `HW_ID1` reports where), `L` = 400, `N` = 131072, `F` = 100 ms, settle
500 ms, 5 repetitions per case; the stall control `S` = 65536 (the dispatch's middle) and
`E` = 400 (`21 E` = 8400 cycles, about an interval's own length: the stall doubles one
interval, far above any tolerance the detector can work with; C3 requires `tol_dm(P)` below
0.5). From S3's 21 cycles per loop iteration, an interval is about
8.4 kcycles: 8.4 us at 1000 MHz, 4.2 us at 2000; the dispatch is about 1.1 s at 1000 and 0.55 s
at 2000, so at least 450 ms of samples follow the write. These are estimates; every judged
number comes from the measured samples. The raw data: per repetition one binary file
(`<case>-r<k>.bin`, about 4 MB), little-endian, in this order:

| Part | Layout |
|---|---|
| file header | u32 words: magic `0x31575343` ("CSW1"), version 1, A, B, flags (bit 0 no-write, bit 1 stall control), N, L, waves, S, E, F (ms), settle (ms), brackets count, polls count, `OD_VDDC` read back after step 1's `c` (mV), `OD_VDDC` read back after step 5's `c` (mV, 0 when no write), the marker the sample area was filled with, 3 zero words (20 x u32 in all); then 4 x u64: `t_sub`, `t0`, `t1`, `t_fence` (TSC; `t0` = `t1` = 0 when no write). In a no-write case B = A |
| brackets | count x { u64 `t_a`, u64 `r_e`, u64 `m_e`, u64 `t_b` }, the first half before the sampler, the second after |
| polls | count x { u64 `t_p0`, i64 `k` (-1: none seen), u64 `t_p1` } |
| waves | waves x ( the 64-byte header as written by the shader, then N x { u64 m, u64 r } ) |

The polls. Before the sampler dispatch the sample area is filled with a marker, by the CPU
before the submit (amendment of run 1, runs-and-amendments.md: a CP DMA fill inside the IB runs after the first
polls); while it runs the CPU reads TSC `t_p0`, finds wave 0's newest written sample `k`
(the last slot no longer equal to the marker), reads TSC `t_p1`, and records `(t_p0, k, t_p1)`.
If the stores are not visible before the dispatch ends (the `MTYPE_NC` row above), every poll
sees `k` none: reported, and the epoch comes from the brackets alone.

## The clocks on one time line

- **The epoch.** Each bracket gives `r_e` (the one sample's `s_memrealtime`) between `t_a` and
  `t_b`, so the offset `d = r - t` lies in `[r_e - t_b, r_e - t_a]`. The polls add a lower
  bound each: a sample seen at `t_p1` was written before it, so `d >= r_k - t_p1` (every poll
  with `k` >= 0). Per repetition the offset interval `[d_lo, d_hi]` is the intersection of the
  16 brackets' intervals (8 before, 8 after) and the polls' bounds; it is judged, and `w = d_hi -
  d_lo` is the uncertainty of every CPU instant placed on `r`'s line. Its size is not estimated
  before the runs (it is the IBs' round trip); the judge prints it.
- **Data check, the same rate:** the 8 brackets before and the 8 after (without the polls)
  must have intersecting offset intervals (the TSC and `s_memrealtime` keep one rate over the repetition, about 2 s, to
  within `w`). An empty intersection is FAIL for that case.
- `t0`, `t1` are placed on `r`'s line as the intervals `[t0 + d_lo, t0 + d_hi]` and
  `[t1 + d_lo, t1 + d_hi]`. Write `T0 = t0 + d_lo` (the earliest the write can have started).

## What is judged (`tests/perf/clksw_judge.py`, on the PC)

Per wave and repetition, from consecutive samples `i - 1, i`: `dm_i`, `dr_i`, `q_i = dm_i / dr_i`
(the clock in effect over the interval, in `s_memtime` ticks per `s_memrealtime` tick), the
interval's span `[r_{i-1}, r_i]`.

**The tolerances, from the controls.** The `--no-write` cases at 1000, 1250 and 2000 (5
repetitions each, never used as switch data) give, per clock P:

- `q_P`: the median of all intervals' `q`;
- `tol_q(P)`: the largest `abs(q_i / q_P - 1)` over all its intervals, waves and repetitions;
- `dm_nom(P)`: the median of `dm_i` (cycles per interval), and `tol_dm(P)` the largest
  `abs(dm_i / dm_nom(P) - 1)`. Per clock, not pooled: the `s_memrealtime` read and the store
  take time that may not be clock-bound, so their cost in cycles may grow with the clock.

No factor is chosen by hand: each tolerance is the noise the same detector saw where nothing
happened. A detector that flags its own control data is impossible by construction, so the
controls below judge other runs.

**The noise-bound check (amendment, 2026-11-26, before any S4 run).** A maximum is a fair
tolerance only when the noise is bounded: with unbounded noise (a Gaussian tail, a rare slow
read) the judged cases, as many intervals as the controls, exceed the controls' maximum by
chance and read as a false stall or a false control failure (found by the judge's selftest).
So the bound is tested, not assumed: per clock P, the tolerances `tol_q(P)` and `tol_dm(P)`
computed from repetitions 0-2 of `ctl-P` alone MUST hold for every interval of repetitions 3-4
of `ctl-P` (held out, about 40 % of the control's intervals). A held-out interval beyond them is
a data check FAIL ("the noise is not bounded at this sample size"), never an answer: the design
then needs a margin derived from the measured noise, a new pre-registered rule. When the check
holds, the judged tolerances are those of all 5 repetitions, as above. No factor is chosen by
hand here either. The selftest proves the check sees the defect: control noise with a Gaussian
tail MUST give this FAIL, bounded noise MUST pass it. The check is a statistical test: against a Gaussian tail it catches one run with a probability of about 1 - 0.6^6 = 95 % (each of the 6 measures' held-out maximum beats the train maximum with probability 2/5); the selftest runs 10 fixed seeds and requires at least 8 FAILs (the judge's own count is printed).
**Amended by amendment 4** (runs-and-amendments.md): intervals 1-2 of every wave (the start
transient) are left out of every tolerance, of this check, of level A and of C3's search (the
leave, arrive and stall searches start after the write, past the head when level A passes), with
a data check that the transient ends there; each tolerance holds one step of its reader beyond
the largest deviation (`dr` one r step either way, `dm` one cycle); the Gaussian control's tails
are wide against that step, on 20 seeds with at least 16 FAILs.

**Per switch repetition A -> B** (A, B in {1000, 1250, 2000}; B = A included). An interval
is "before" when `r_i <= T0` and "after" when `r_i > T0`; only "after" intervals are searched
for `leave`, `arrive` and stalls.

| # | Measure | Definition |
|---|---|---|
| level A | the start clock | `q_A'` = median `q` of the "before" intervals; data check: `abs(q_A' / q_A - 1) <= tol_q(A)` (the board was at A) |
| window | room after the write | data check: sample `3N / 4` (the last quarter's first) has `r > t1 + d_hi` |
| arrived | the end clock | `q_B'` = median `q` of the last quarter's intervals; arrived when `abs(q_B' / q_B - 1) <= tol_q(B)`; else **NOT ARRIVED** (an answer, below, not a data check) |
| leave | the first sign of the change | the first "after" interval `i` with `abs(q_i / q_A - 1) > tol_q(A)`; the change began within `[r_{i-1}, r_i]` |
| arrive | the new clock in effect | the last "after" interval `j` with `abs(q_j / q_B - 1) > tol_q(B)` (every later interval is at B); the clock reached B within `[r_{j-1}, r_j]`. When B != A and no such `j` exists, `j` is the last "before" interval |
| latency | the answer | `lat_leave` in `[r_{i-1} - t0 - d_hi, r_i - t0 - d_lo]`, `lat_arrive` in `[r_{j-1} - t0 - d_hi, r_j - t0 - d_lo]`, each reported as that interval (its width is one sample interval plus `w`); the same against `t1` (the write's return); the transition's length from `r_{j-1} - r_i` to `r_j - r_{i-1}` |
| stall (q) | the clock stopped or below both levels | an interval with `q_i < min(q_A, q_B) (1 - max(tol_q(A), tol_q(B)))`; its excess time `dr_i - dm_i / min(q_A, q_B)` |
| stall (dm) | the wave held while the counter ran | an interval with `dm_i > max(dm_nom(A) (1 + tol_dm(A)), dm_nom(B) (1 + tol_dm(B)))`; its excess `dm_i - max(dm_nom(A), dm_nom(B))` cycles, in time at the interval's own `q`. **Superseded by amendment 2** (runs-and-amendments.md): against the wave's own level |

An interval straddling the change has a `q` between the two levels: it is the transition, not a
stall. A pause shorter than an interval is seen when it moves that interval's `q` or `dm` past
its tolerance: with S3's noise (`q` to about 1e-4 over long windows; per interval it is measured
by the controls) that is a pause of the order of `tol x 8 us`; the judge prints the smallest
pause each case could have seen (`min(tol_q, tol_dm)` times the median interval). The rules
use the no-write tolerances of A and B, so they cover the three control clocks only: every
transition of the plan is between them.

**The answers**, over all switch repetitions of a transition, both waves:

- **Latency**: `lat_leave` and `lat_arrive` (the smallest lower bound, the median of the
  intervals' middles, the largest upper bound) and the transition's length, in us; whether the
  change starts before the write returns (`r_i <= t1 + d_lo` in every repetition: "before";
  `r_{i-1} >= t1 + d_hi` in every one: "after"; else "unresolved").
- **Stall**: **NONE** when no interval of any switch or B = A repetition is a stall (q) or a
  stall (dm); else **SEEN**, with the count, each one's place against `t0` and its excess time.
  The B = A cases answer whether the message alone stalls the work.
- **NOT ARRIVED** (that transition only) when a repetition is not "arrived": the latency is then
  more than the window (printed); the run is repeated with a longer `N`, a new pre-registered
  case.

**The verdict is FAIL** (no answer is read) when any of these holds:

1. A data check fails: a record missing or wrong (magic, wg, `N`, every sample written, `m` and
   `r` increasing; a sample all four of whose dwords equal the header's marker is missing), a
   repetition file missing (the board tool writes none after a fence timeout or a changed
   guard: its exit 2 / 5), an empty epoch intersection, the level A or the window check, an
   `OD_VDDC` not read after step 1 (a 0 field). Amended after run 1 (runs-and-amendments.md): `OD_VDDC` is the
   firmware's measured `VDDGFX`, not the request, so its value is reported, not judged (the rule
   was "other than 993 mV", what the file showed for the 1000 mV request at every point of S3
   and S3b).
2. A control fails (each MUST fail as stated; each judges runs that did not make its own
   tolerance):
   - **C1, the detector sees a change** (switch runs): every A -> B repetition (A != B) MUST
     show `leave` (the detector would else miss a real change; `arrive` follows once the
     repetition is "arrived", so only `leave` tests the detector);
   - **C2, no change where none was asked**: every B = A repetition MUST show neither `leave`
     nor `arrive` (a message without a clock change, judged against the no-write tolerance);
   - **C3, the stall detector sees a pause** (**superseded by amendment 2**, runs-and-amendments.md; the
     text below was run 1's rule) (`--stall-at S --stall-loops E`, no write, at 1000
     and 2000): `tol_dm(P) < 0.5` and, in every repetition and wave, exactly one stall (dm)
     interval over the whole run (every interval searched: there is no write), its index
     `S + 1`, with `abs(dm_{S+1} - dm_nom(P) - 21 E) <= tol_dm(P) dm_nom(P)` (S3's 21 cycles
     per iteration: observed at every point, its meaning inferred; C3 also reports the
     measured excess per extra iteration), and no stall (q);
   - **C4, the epoch is not a constant-rate fake** (a check of the judge's same-rate rule more than of the run): the same-rate check with `s_memtime` in
     place of `s_memrealtime` (its rate is 10-20 times the TSC's) MUST give an empty
     intersection in every repetition;
   - **C5, the level check sees a wrong clock**: level A judged against the other clock of the
     transition (`q_B` for `q_A`) MUST fail in every switch repetition.

Reported, not judged: the polls (how many saw a sample, so whether
GPU stores to `MTYPE_NC` GTT are visible during a dispatch); `HW_ID1` of each wave; the `q` of
the intervals between `leave` and `arrive` (whether the change is one step or a ramp, through
intermediate clocks); the write's own length `t1 - t0`; the two waves' `leave` against each
other (one clock for the chip or per CU); the per-interval `q` noise of each control; the edge
temperature from the runner's snapshots (not timed against the load).

## The runs (gw, one run at a time, the kernel log read after each)

| Run | Cases |
|---|---|
| 1 | `sw-check-only`, `sw-no-dispatch`; `ctl-1000`, `ctl-1250`, `ctl-2000` (`--no-write`, each starting at its own clock); `stall-P`, `stall-P-e800`, `stall-P-e1200` for P = 1000 and 2000 (amendment 2); `set-1000` (the end) |
| 2 | `same-1000`, `same-2000` (B = A); `set-1000` |
| 3 | `sw-1000-2000`, `sw-2000-1000`; `set-1000` |
| 4 | `sw-1000-1250`, `sw-1250-1000`; `set-1000` |

Each case runs its 5 repetitions; each repetition sets its own A, so a case does not depend on
the one before. A ring timeout, a GPU reset or an SMU error in the kernel log (`Set sclk failed`,
`SMU is in hanged state`, `__smu_cmn_reg_print_error`'s lines) ends the sequence. The 9 known
`Unsupported clock type` lines per `gpu-clock-set` (S3, section 10) are expected after
`set-1000`. Each read of the file prints every OD type, so each of `clksw_test`'s reads adds
3 of those lines (S3's cause): expected, per repetition, 6 (two writes, two reads) or 3 in a
no-write case; 0 for `sw-check-only` and `sw-no-dispatch` (neither writes nor reads the file).
Any other kernel line, or another count, ends the sequence.

## Tests offline (`make -C tests/perf check`)

- `clksw.s` assembled; its static check (as `alu_clock_static.py`): the loop body equal to
  `clk.s`'s, the two reads before the store in each sample, the store's address from the sample
  index; control: a copy with the reads after the store must be refused.
- `clksw_test --check-only` on the blob, and `--expect-refusal` of `clk_w1.asb` (another
  interface); the writer's refusals (1999.5, 900, 2001, a voltage argument of any kind) on a fake
  `pp_od_clk_voltage` in a temporary tree, each leaving the file unchanged.
- `clksw_judge.py --selftest`: synthetic runs (the samples generated from a known clock curve,
  epoch and pause list) for: a step change with a known latency (recovered within its reported interval: one sample interval
  plus `w`); a ramp through an intermediate clock; a pause with the clock stopped (stall q)
  and one with the wave held (stall dm), each found at its place with its excess; NONE when
  there is none; NOT ARRIVED; each control (C1-C5) passing when it must fail gives FAIL, also
  at a single repetition; each data check with its corruption case; the epoch with a different
  rate (FAIL) and with a different but constant offset (still judged: one rate is all the design
  needs). The selftest recomputes the latency and the stall list on its own and compares;
  mutated copies of the judge (each rule and tolerance changed in turn) must fail it, the
  survivors listed with their reason.
