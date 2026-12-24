# S7+S8, amendment 1: the build's readings, the noise bound, the launcher's run (2026-11-30, before any S7 run)

**Status: approved 2026-11-30.** The author decided section 9 the same day, before any S7 run:
item 1 (T-FIT) approved and built in `char_fit.py`; item 2, B1's family level 0.05 over one
branch's matrix (m = 8 in A, m = 9 in B), approved as recommended.

Part of `research/bc250-power-characterization.md` (the design, approved 2026-11-29). It is written
after the parts were built (2026-11-30) and
before any S7 run: no data of this step has been seen. The builders found 40 places where the
design's text allows two readings, or none. Each is ruled here (A: `char_fit.py`, sections 8.2-9;
B: `char_judge.py` and the plan, sections 6-8). Three of them change what the verdict can say,
and each gets its own section with a derivation: B1 (the noise bound), B2 (run 6, the launcher)
and A20 (what tells D-pow from D-act). Every rule not named here stands. Tags: **as written** (one
reading of the text), **stricter**, **weaker** or **contradicts** (each with its reason).

## 1. The readings of `char_fit.py` (A)

- **A1.** Q1's T-check lives in `char_fit.t_check()`, and `char_judge` imports it. H-cnt's class
  comes in the table's header. `C_COUNT` is the median of the ok sensor rows' `C_COUNT` (8.3). As written.
- **A2.** Control (a): the offset's `dev(q_L)` takes the place of `dev(q_L hot)`, and both `W_q`
  terms stay. As written (the substitution 8.2 names).
- **A3.** Control (b), "`q_L(P)` kept": cold `q_L` at P in both slots, so the light ratio is 1, `R
  = q_H(P+k) / q_H(cold) - 1` and `tol = 2 dev(q_L cold) + W_q(cold) + W_q(hot) + dev(q_H cold) +
  dev(q_H off)`. As written. The doubled `dev(q_L cold)` makes the control harder to fail, so the
  check errs toward NOT DISCRIMINATING.
- **A4.** Q1's precedence: INCONCLUSIVE when no P is discriminating. Otherwise any T-H fail gives
  ACTIVITY + TEMPERATURE, else any T-L fail gives LIGHT MOVES, else ACTIVITY ONLY. Only points at
  a discriminating P count. A P is discriminating when both controls fail. As written: 8.2's
  classes overlap when T-L and T-H both fail, and T-H, the question Q1 asks, wins.
- **A5.** A data `FAIL` in a row a model uses makes that model FAIL (instruments). A "not judged"
  row is left out and named. Q1 skips points that are not ok. As written (9.2's "a data check").
- **A6.** f of a workload: under COUNTER CLOCK `f_rt c_COUNT / C_COUNT` per window; otherwise `f_rt
  q_L`, marked as an upper bound; with no `q_L`, V2 / V3 are not judged. As written (9.1).
- **A7.** V2 / V3: per window `P1_hat_w / P1_w`; judged `|median - 1| <= dev(P1 over windows) +
  W_P + r_max`. As written (`tol_val`). A menu's power varies between windows, so this tolerance
  is wide.
- **A8.** V2 or V3 not judged while V1 passes gives FITS MICRO, naming the V that was not judged.
  Stricter: FITS needs all three to pass.
- **A9.** c1 and c5: the 1000 prediction of the same load and state is set against the 1500
  point's measurement and `tol_val`. The control passes when every pair is within tolerance; a c1
  or c5 that cannot be judged counts as passing. Stricter.
- **A10.** c5 passing makes M-D FAIL (instruments), by analogy with c1. The design says only "must
  fail". Stricter (an addition). Its side effect with A20 is stated in section 4.
- **A11.** c3: L1 cold's `c_X` at the same P in every title D window. Only the model's counters are
  swapped, and the window's f is kept. c3 passes only if it passes at both clocks. As written.
- **A12.** c2 fails at a training point when its residual exceeds `tol_P` there. As written (9.2).
- **A13.** c4 swaps cyclically (L1 -> L2 -> L3 -> L1) at the same clock and state, on the 1500
  points only. It applies to the form judged last (D-pow if D-pow passed, else D-act). As written.
- **A14.** M-D's residual is the relative error of the ratio, `(1 - d_hat) / (1 - d) - 1`, and
  `r_max` uses the same measure. As written: `tol_d`'s terms are relative q deviations.
- **A15.** D-pow's `P1_hat` comes from M-P's V1 fit (1000 / 2000), not from the refit. Under M-P NO
  FIT or FAIL the measured `P1` is used, and the result is "description only". As written (9.3).
- **A16.** A term that is zero on every training point is dropped as not identified and taken as
  0 in predictions. A remaining rank deficit gives FAIL (instruments). **Weaker** than 4.6's form
  for `b_E`: L1-L3 never export, so D-act cannot see an export-driven drop in title D. That miss
  is part of title D's error. No compute load can export, so there is no fix within the matrix.
- **A17.** A workload's drop is `d_w = 1 - (c_COUNT_w / C_COUNT) / q_L`, with `tol = dev(q_H over
  windows) + dev(q_L) + W_q`. The design gives runs 5 and 6 no `ref` case, so `q_L` had no source.
  **Ruled:** runs 5 and 6 get a `ref` before and after each workload case (the same command as the
  matrix's ref, 4 cases a run, about the length of a matrix ref each). `q_L` and `dev_q_L` pool
  the two refs' 40 repetitions, and `W_q = |q_L(before) / q_L(after) - 1|`, which is the wander
  across the case. Run 6's refs run beside the launcher (B2).
- **A18.** "Refitted on everything" means every ok matrix point at all three clocks; workload
  windows are excluded. As written.
- **A19.** Under ACTIVITY + TEMPERATURE both forms are fitted without a T term, class REPORTED
  ONLY (To decide 8, approved "read it"). Under LIGHT MOVES or INCONCLUSIVE, M-D is judged normally
  with Q1 printed beside it. As written.
- **A20.** With `tol_val = tol + r_max`, a form that is linear in f per load passes at 1500 (the
  consequence is derived in section 4).

## 2. The readings of `char_judge.py` and the plan (B)

- **B1.** The noise bound 7.5 fails about half the time on exchangeable noise. **Replaced**:
  section 3.
- **B2.** Run 6 cannot run as written on ArielOS, and the launcher draws during every other run.
  **Ruled**: section 5.
- **B3.** Title D's path is the placeholder `"$HOME/ariel-lab/private/gameD/title"`, the form the
  other titles use. As written (the design names nothing).
- **B4.** Title D's window: `ariel-run --run-for 240`, with the pairs (`--pairs 1000 --gap-ms
  100`, 100 s) starting at 110 s and the sampler covering the whole case. The design says "120 s of
  the menu". **Weaker**: the judged span is 100 s. The 110 s start has a source: the main menu was
  on screen in the frames dumped at 95-120 s of run `f2` (`TODO/part3-title-d.md`).
- **B5.** Hot phase: a `set-2000` before the soak and before each top-up, and a `set-P` after each
  top-up (left out at P = 2000). As written (4.4: "soak at 2000, then set P"; section 6's list
  omits these cases).
- **B6.** `T_cold` / `T_hot` come from a committed `tests/perf/char_states.env`, written by
  `--states <0c>`. The wait, soak and top-up cases exit 1 without it. `T_idle` comes from
  `idle-120s` (its last 60 s); `cool-600s` is reported. As written (4.4).
- **B7.** Branch B: q_H, P1 and temperature pool both grid cases, and the offset L1 also runs at
  both grids. As written (the instrument of the point it is compared with).
- **B8.** Run 4's "`ref` twice" means one ref before each of L1 and L3. As written.
- **B9.** A sample is inside a repetition's window only if both `cp_s` and `cp_e` are inside.
  Stricter.
- **B10.** K-b's totals under the sampler run from the last sample to the first, both outside
  every dispatch: for `pm_sample` from the first bracket's `r0` to the last bracket's `r1`, for
  `alu_test` from `c0` to `c1`. As written (8.1's counted window).
- **B11.** K-c "per dispatch" under the sampler: each dispatch takes the samples that bracket it,
  and is kept only if neither sample reaches a neighbour; at least 3 per case. The FMA must-not-move
  check is judged on the 1000 MHz cases only. **Weaker** than "both clocks". Reason: the memory
  cases it controls run only at 1000, so the control is judged at its rule's clock.
- **B12.** Rejected counters: a K-a fail rejects `COUNT` and `GUI_ACTIVE`, a K-b fail rejects
  `INSTS_VALU` and `INSTS_LDS`, a K-c fail rejects `REQ`; "not judged" rejects nothing. Stricter
  for `COUNT`: K-a only reports it, but a clock check that fails leaves no reason to trust it.
- **B13.** H-cnt with both the rule and the control passing gives NOT A CLOCK ("not
  discriminating"). 8.3 has no class for that case. Stricter: `COUNT` is not used as a clock unless
  it is shown to see the drop.
- **B14.** 7.2 B growth: `N_8192 > N_4096` is required for every counter that is not 0 at both
  grids, and a counter at 0 at both gets slope 0. As written.
- **B15.** If the launch / tail premise fails, the point FAILs. **Contradiction** in the design:
  4.2.1 says "that load's slope is not used", while section 7 says a data check failing is FAIL for
  the point. Section 7 governs, because the premise is listed as data check 7.2 B.
- **B16.** 7.6: only the point whose case exited 8 or 9 is not judged. Earlier points of the run
  are still judged, and later ones are absent (the runner skips them). **Weaker** than one reading
  of "its points are not judged". Reason: each earlier point was taken in its own state, which
  7.3 checks; the exit only says a later state was not reached.
- **B17.** fdinfo: a missing `drm-engine-*` key reads as 0. This is an assumption: that amdgpu
  prints only engines with time is not confirmed (the design asks the first case to confirm the
  keys: `pc-once-grbm`'s snapshots show them). A key appearing between snapshots reads as moved,
  which is the conservative side. A client gone by the second snapshot is "not proven". **Limit:**
  a client that starts and ends inside one case is invisible. In the safe mode (B2) the board runs
  `init`, `mdev`, `udhcpc` and `dropbear` (S6 amendment 6's `ps`, without the launcher), and none
  of them is a GPU client.
- **B18.** L0 / L4: `dev_P1` is taken over the pairs, not over repetitions (L0 / L4 have no
  repetitions). L4 runs `overdraw --frames 600`, where the design says 300 (**contradicts**: 20
  pairs do not fit inside frames 10 .. F-10 at 300). Overdraw's frame ns become CP ticks with the
  PCS1 header's kHz.
- **B19.** Workload windows: `CLOCK_MONOTONIC` is fitted to the CP line through each sample's
  `(cp_s, (t0 + t1) / 2)`. Those stamps bracket the submit, not the execution. **Weaker** than 9.2
  ("`pc_sample`'s brackets, amendment 5's fit"). Only the placement of a pair in a 1 s window uses
  this line; the counts are differences of samples already on the CP line. **Added rule:** a
  workload whose fit misses a sample by more than 50 ms (half the 100 ms pair gap) FAILs, so a
  pair can be off by at most one window edge. Under branch B a sample may wait for a title's IB
  (section 6), which can take up to a frame (42.5 ms p50 at 1000, section 1).
- **B20.** K-b's n is the single n in {1, 2} that fits every judged case exactly. As written.

## 3. B1: the noise bound 7.5, replaced

**The flaw.** 7.5 asks every tolerance computed from repetitions 0-9 to hold on 10-19. The built
rule takes `dev` of the first half about its median, and the second half must stay within it. If
the 20 values are exchangeable (the same noise, in any order), the largest deviation lies in the
second half with chance 10/20, and the second half's deviations are measured from a centre the
first half was fitted to, so they are larger still. Measured on 4000 series of Gaussian noise
(`char_judge_selftest.py`), the literal rule fails **0.567** of them. With up to 219 (A) or 426
(B) series in the built judge, nearly every sensor point would fail on pure noise.

**S6.** S6's window bound has the same shape (a bound from a training part must cover a held-out
part). Its first set's query FAIL (instruments), a held-out window two lattice steps past the
training extreme (S6 amendment 8 H4), is consistent with this flaw. S6 is closed: that is reported
here, not re-judged.

**The rule (rank-based, distribution-free).** Let `n` be the series' length, `n2 = n - floor(n/2)`
the second half, and `a_i = |x_i - median(x)|` with the median of all `n`. The series **fails
only if every element whose `a_i` is at least the m-th largest lies in the second half**.

- *Its chance on noise.* The median is a symmetric function of the `x`, so a permutation of `x`
  permutes the `a_i`: under exchangeability the positions of the top `m` form a uniform m-subset.
  So `P(fail) = C(n2, m) / C(n, m)`. For n = 20, m = 4: `C(10, 4) / C(20, 4) = 210 / 4845 =
  0.04334` (the brief's arithmetic checks). With ties, the set has `k >= m` members, and `C(n2, k)
  / C(n, k)` falls with `k`, so the chance is at most the tie-free one. The selftest enumerates
  all 8! orders of 8 values and finds exactly `8! C(4, m) / C(8, m)` failures for m = 1-4. On the
  4000 Gaussian series the rule at m = 4 fails 0.039.
- *The family.* A data FAIL in any row a model uses makes the model FAIL (instruments) (A5), so
  the count must bound the chance of **any** false FAIL over the matrix. At m = 4 that is hopeless:
  124 series x 0.043 = 5.4 expected false FAILs. **Ruled:** `m` is the smallest with `C(n2, m) /
  C(n, m) <= 0.05 / N`, where `N = nb_series(branch)` is the most series 7.5 judges in that
  branch's matrix. By the union bound (which needs no independence), the chance of any false FAIL
  over the whole matrix is at most 0.05.
- *The series (the second half of the ruling).* 7.5 is about tolerances, so it applies only to
  the series whose `dev` is a tolerance of sections 8-9:
  - per sensor row: `q_L`, `q_H`, `P1` and the `COUNT` rate (A), or `q_L`, `q_H` and `P1` at each
    grid with `N_COUNT` at each grid, `Y_4096` and `Y_8192` (B);
  - L0 / L4: `q_L`, and `P1` over the pairs (its `dev` is `tol_P`; the built judge left it out);
  - each workload: its two refs' `q_L`.

  The other counters' rates enter no tolerance: the fits are unweighted, and their `tol_c` is used
  only by K-a .. K-c in run 0b. So
  `N(A) = 23 x 4 + 12 x 2 + 4 x 2 = 124` and `N(B) = 23 x 9 + 24 + 8 = 239` (23 sensor rows: 18
  matrix, 3 offsets, 2 repeats; 12 L0 / L4 rows; 4 workload rows). The selftest checks that the base
  world of each branch judges exactly `N` series.
- *The numbers.* For n = 20: branch A `m = 8`, chance `45 / 125970 = 3.57e-4` a series, at most
  0.044 over 124; branch B `m = 9`, `10 / 167960 = 5.95e-5`, at most 0.015 over 239. For L0's 50
  pairs: `m = 10` (A) or `11` (B). A series too short for any m (n <= 14 in B) is named "not
  judged by 7.5" and does not fail. Per sensor point: about 1.4e-3 (A), 5.4e-4 (B).
- *What it catches, said plainly.* A change confined to the late repetitions: a step in the last `s`
  repetitions with `m <= s <= 9` (A: from rep 11 or 12; B: from rep 11), or a drift there whose
  values all clear the noise (either leaves the median with the earlier values); and a spread
  that grows, when at least `m` late values lie beyond every early one. It does **not** catch a step at repetition 10 exactly (the median sits
  between the two levels), a linear drift across the whole series (its extremes lie at both
  ends), or fewer than `m` late excursions. Each of these shows up in `dev` itself, so it widens
  the tolerance instead of hiding a defect. With 20 repetitions and up to 239 series, a
  distribution-free rule held to 5 % over the whole matrix can see only gross late changes. That
  is the instrument's honest power.
- *Its worlds* (`char_judge_selftest.py`): on noise, the base worlds of both branches pass every
  series, and the 4000 Gaussian series give 3 failures at m = 8 (1.4 expected). Controls: `q_H`
  1 % higher in repetitions 11-19 fails in both branches (m = 8 and 9), and L0's `P1` a hundred
  times wider in the second half fails. One 1 % excursion at repetition 15 passes, by design.

## 4. A20: what tells D-pow from D-act (a limit of the design)

**Derivation.** For a load `l` whose activity per GPU cycle `a_l` does not change with the clock,
both forms predict a drop linear in f: D-pow `k (p0 + f (c0 + sum c a_l))`, D-act `b0 + f sum b
a_l`. Suppose the truth is also linear in f for that load. Then a form's error at 1500 is the mean
of its errors at 1000 and 2000 (exactly in `d`; in A14's ratio measure up to a factor `1 / (1 -
d)`, within 1e-2 relative for `d < 1e-2`), so `|e(1500)| <= r_max`. Since `tol_val = tol + r_max`
with `tol > 0`, **any such form passes V at 1500, the wrong one included**. The 1500 points test
linearity in f, not the activity form. D-pow is judged first (9.3), so on the matrix alone it
always wins. The forms are told apart only by a held-out workload whose mix differs from L1-L3:
title D's menu (V2), and only under COUNTER CLOCK (9.3 judges the workloads' drop only there).
The launcher no longer does it (B2: its drop is described). The builders saw this in every
synthetic linear world: D-pow failed only on a workload.

The argument needs `a_l` to be fixed per load. A memory-bound L3 may issue fewer `REQ` per GPU
cycle at 2000 than at 1000, and then 1500 can catch a form through that bend. That is incidental,
not a design feature.

**A side effect, through A10.** When D-pow is the wrong form, its `r_max` holds its misfit across
loads, and the same `r_max` widens c4 and c5. c5 (the 1000 prediction for 1500, a drop difference
of about a third of `d`) can then pass, which makes M-D FAIL (instruments) instead of D-ACT.
`char_fit`'s c2 world shows exactly this once the launcher's drop is only described (launcher rows
only, the truth D-act): D-pow is judged and passes at every 1500 point, c4 and c5 pass, and M-D is
FAIL (instruments). Under NOT A CLOCK, or with title D not judged, real data can end the same way.

**A cheap change exists, in the verdict, not in the matrix** (To decide 1). Before a form is
validated, each training point's residual must lie within that point's `tol_d`, the rule c2
already applies to M-P with `tol_P`. A form that fails this is NO FIT, and D-act is tried. The
three loads have different activity mixes at two clocks and two states, 12 training points
against 1 parameter, so D-pow cannot fit drops that are not proportional to their power. The check
resolves form differences above about `tol_d`, which 8.2's expectation puts near 1e-3 (S3b's
`tol_L` 6.7e-4-9.6e-4 plus the wander) against drops of 1.46e-3-5.85e-3 (section 1): only
differences of the drop's own order are seen. It costs no board time, removes the c5 side effect, and needs two
selftest worlds (D-pow true: passes; D-act true with non-proportional drops: D-pow NO FIT, D-ACT).
A matrix change (a mixed ALU + memory kernel as a held-out load) would also discriminate, but it
needs a new kernel and its checks, so it is not proposed. **Approved 2026-11-30 (section 9,
item 1) and built:** `char_fit.py`'s `judge_md()` checks T-FIT for each form before its validation
(the form's `tfit`, printed in the report); its selftest has the world that passes (D-pow true)
and the one that fails (the drop from activity, no judged workload: D-pow passes at every 1500
point but misses its training points, and M-D is D-ACT), and the c2 world now ends D-ACT with c4
and c5 failing (the A10 side effect is gone).

## 5. B2: run 6, and the launcher in every other run

**Facts.**

- On a normal boot, PID 1 starts the launcher after the bring-up, from `/system/ariel` as
  `./shell/ariel_launcher --seconds 0`, and restarts it 1 s after each end. Its pid is in
  `/run/ariel/launcher.pid`. `ARIEL/no-launcher` on the ESP (the safe mode) starts nothing, and
  the bring-up then writes `/run/ariel/no-launcher` (`os/init/init.c` lines 12-18, 60-68;
  `os/br2-external/board/arielos/rootfs-overlay/usr/lib/arielos/bringup` lines 97-101).
- The launcher redraws every frame on the GPU and flips at each vblank (`shell/launcher/launcher.c`
  lines 47-48; its UI through `ui_gpu`, line 2117). What is on screen after a normal boot is the
  launcher's home screen, drawn every frame.
- The ArielOS runner refuses `kms` cases and `sudo` before any case runs (exit 3;
  `tools/remote/ariel-run-os.sh` lines 17-18, 92-96).
- `os/README/board.md` (lines 172-176) already skips a GPU calibration on a normal boot because
  "the launcher's drawing would share the GPU with the calibration kernel". `bash os/board-plan.sh
  safe-on` / `safe-off` put or remove `ARIEL/no-launcher` over SSH (`os/board-plan.sh` lines
  18-19, 297-298).
- S6's runs had the launcher running (S6 amendment 6: `ps` lists `ariel_launcher`). S6 is closed
  and not re-judged. Section 14's open row, "whether anything else draws during an idle case", has
  this answer on a normal boot: the launcher does. S7 measures it in run 6.

**Consequence.** On a normal boot the launcher's engine time moves during every case, so
under 7.2 every counter of runs 0a-5 would be "another client" (not judged), and every `P1` would
hold its drawing. As written, run 6 (`kms`, `./shell/ariel_launcher --seconds 70`) would be
refused by the runner, and it would also start a second launcher beside the one PID 1 supervises.

**Ruled** (main's `tools/remote/` and `os/` unchanged):

- **Runs 0a-5 run in the safe mode** (`safe-on`, then a reboot). Each run's first case,
  `*-safe`, is `[ -f /run/ariel/no-launcher ] && ! grep -qsx ariel_launcher /proc/[0-9]*/comm`,
  and exits 1 (the run ends) otherwise.
- **Run 6 is `gfx-ok` and measures the launcher already running** on a normal boot (`safe-off`,
  then a reboot), on its home screen, untouched. Its first case, `r6-launcher-on`, is `[ ! -f
  /run/ariel/no-launcher ] && kill -0 "$(cat /run/ariel/launcher.pid)"`. Each workload case is
  `char_case.sh launcher-P 90 --pairs 500 100 5 -- sleep 70`, with the sampler and the pairs
  beside it. The visual question stays. Unasked, it leaves the case UNVERIFIED, which the judge
  accepts for a workload.
- **The launcher is the named workload client, not "another client".** In run 6's cases the judge
  requires one process with comm `ariel_launcher`, the same pid in both snapshots (no restart),
  and its engine time moving (it drew). **Any other client still disqualifies** the case (a title
  opened from the launcher is another process). In every other run, the launcher is another client
  like any other.
- **The refs of run 6 (A17) run beside the launcher**, which cannot be paused, so `q_L` holds part
  of the launcher's own drop. **The launcher's drop is described, not judged** (`char_fit` prints
  it beside D-pow / D-act). M-P's V3 is still judged. Under NOT A CLOCK its f is that `q_L`, which
  is not strictly an upper bound there (the ref kernel's light load sits beside the launcher).
- **A `kms` run 6** (the launcher started by the case) would need main's ArielOS runner to port
  the screen (its kms refusal) and the case to stop PID 1's launcher first. Neither is needed for
  the question 4.5 asks.

## 6. Facts found while building; text of the design now stale

- **`pc_sample` and branch B.** In `amdgpu_ib.c` (Linux master, lines 183-212), a context switch
  emits a pipeline sync that waits on the ring's last fence (`gfx_v10_0_ring_emit_pipeline_sync`,
  lines 8747-8755), so the sampler's IBs probably wait for another process's dispatch to end,
  which is branch B. This is not checked against 6.18.62. Run 0b's `pc-load-2000` decides, as
  written.
- **`COMPUTE_PERFCOUNT_ENABLE` is not written by anyone.** radeonsi never writes it on GFX10, and
  RADV only in `radv_emit_windowed_counters`, which does not run on GFX10. K-b shows whether SQ
  counts compute waves without it. **Stale:** section 14's row ("the sampler sets it from another
  context").
- **Durations at 1000 MHz (the builders' estimates, not measured):** LDS 0.27-0.68 s, memory
  0.41-0.80 s a dispatch, and memory at `--iters 131072` 0.82-1.6 s. The memory kernel cannot reach
  the 0.3 s of 5.1 at its bytes. `--iters 131072` is refused with `--groups 8192`. **Stale:** 5.1's
  "about 0.3 s at 1000" for the memory kernel; section 6's "3-6 s of load" per case.
- **The LDS load is not LDS-only.** 14 of its loop's 22 instructions are VALU (`lds.comp`'s hash),
  so L2 identifies `c_L` / `b_L` only jointly with L1 and L3. 5.1's static check (no VALU FMA in
  the loop) still holds.
- **The memory kernel's destination** is 128 MiB at 4096 groups and 256 MiB at 8192, VRAM only
  (6 GiB carve-out), with exit 10 on failure and no GTT fallback.
- **`pm_sample`'s new exits:** 8 (cap), 9 (85 C), 10 (dst alloc), 11 (end IB failed), 12 (IB check
  refused), 13 (signal). They are listed in the plan's header, with overdraw's 7 (its 85 C
  cutoff), which in an L4 case leaves the point not judged as 9 does (7.6); in a `pm_sample` case 7
  is a failed mid read, a FAIL.
- **V(i) from llvm-mc** (`tests/perf/char_vcount.json`): ALU `22 i + 39`, LDS `14 i + 17`, memory
  `6 i + 11`.
- **Stale in section 1** (line 38): "iters fixed at 65536, `LOAD_ITERS`, no flag". `pm_sample
  --load` now takes `--iters`, and run 0b's `pc-mem-1x` / `-2x` are `pm_sample --load --iters
  65536 | 131072` on `mem_aco_clock.asb`.
- **Stale in section 6:** L4's 300 frames (now 600, B18); run 6's `kms` and the launcher's 60 s
  (now gfx-ok and 70 s, B2); runs 5 and 6 without a ref (now two a clock, A17); every run's first
  case (the boot's mode, B2).
- **Stale in 4.5:** "The launcher draws through KMS, so its case is the author's, in the author's
  window". Run 6 is now gfx-ok, run in the author's window or released as run 5 is, on a normal
  boot.

## 7. The code (aligned with this amendment)

- `char_judge.py`: B1's rule (`noise_rule`, `nb_series`, `nb_m`) on the series of section 3; B2's
  mode cases, run 6 gfx-ok, the named client in `other_client`; A17's refs; B19's 50 ms rule. The
  plan (`--plan`, byte for byte in `tests/plans/perf-char.tests`) has 275 cases in 13 runs.
- `char_judge_selftest.py`: 180 checks, among them the exact enumeration, the literal rule's 0.567,
  the base worlds' `N`, the two step controls and the spread control, one passing excursion, the
  launcher as another client in a matrix case and as the named client in run 6 (with its three
  controls), the workloads' refs, and B19.
- `char_fit.py`: the launcher's drop described, not judged; the c2 world now shows A20 (section
  4); c3 not passing when judged at one clock only (A11); M-D on the measured P1 when M-P
  has no model (A15); 115 checks.
- Mutants run once, at the end of S7's parts (the 2026-11-29 rule): done 2026-11-30, `make mutate-char`
  (333 mutants, 12 listed survivors; `tests/perf/README/char-judge.md` and `char-fit.md`).

## 8. What the author does differently

- Before run 0a: `bash os/board-plan.sh safe-on`, then a reboot. Runs 0a-5 stay in the safe mode.
- Before run 6: `bash os/board-plan.sh safe-off`, then a reboot. The launcher is left on its home
  screen and not touched until the run ends.

## 9. To decide

1. **A20, the training-fit rule (T-FIT):** each M-D form passes only if every training point's
   residual lies within its `tol_d` (c2's rule); a form that fails it is NO FIT, and D-act is
   then tried. **Recommended**: it costs no board time, makes D-POW against D-ACT a judged
   distinction on the matrix's three loads, and removes the c5 side effect of section 4. It would
   be built and selftested before runs 1-3's data are seen. Or: keep the limit as derived (title D
   under COUNTER CLOCK is then the only discriminator). **Decided 2026-11-30: approved** (the
   recommended option), built before any S7 run (section 4).
2. **B1's family level:** 0.05 over one branch's matrix (**recommended**, m = 8 in A and 9 in B for
   20 repetitions). The alternative was m = 4 with a trip giving "not judged" rather than FAIL. It
   is not recommended: about 5 (A) or 10 (B) points would be dropped on noise alone. **Decided
   2026-11-30: approved** (the recommended level, as built in `char_judge.py`: `NB_FAMILY` 0.05).
