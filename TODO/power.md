# TODO: the power track (the GPU clock the PS5's way)

Part of [TODO](../TODO.md). Track `power`, opened 2026-11-26 (`docs/WORKFLOW/parallel-tracks.md`, "Parallel
tracks"). The plan, its classes and each step's "done when": `research/bc250-ps5-power-model.md`,
section 6. The author's decisions: same file, section 1, and `docs/DECISIONS.md` (2026-11-26).

- [x] **S0: the track opened, the decisions and the plan documented** (2026-11-26).
- [x] **S1: what `s_memtime` / `s_memrealtime` count on gfx10** (2026-11-26, research section 8):
      both 64-bit on gfx1013; `s_memrealtime` constant-rate, frequency unstated; `s_memtime`'s
      clock stated by no source. C1 unproven; S3 decides.
- [x] **S2: gfx1013's performance counters** (2026-11-26, research section 9 and
      `research/bc250-perfcounters-gfx1013.md`): user IBs may program them; C2 = GRBM
      `GUI_ACTIVE` 0x2; SQ / GL2C events for the model; Mesa vs kernel ID disagreements open.
- [x] **S3: the clock-sensor test** at 1000 / 1250 / 1500 / 1750 / 2000 MHz against the
      calibration kernel, with its control (after S1). Offline part done and reviewed (PASS,
      2026-11-26; research section 10): `tests/perf/clk.s`, `clk_test`, `clk_judge.py` and its
      selftest, plan `perf-clksensor`, `gpu-clock-set` `ARIEL_GPU_CEIL`, `ariel test` ships the
      files a case names. gw runs done 2026-11-26 (six points, no kernel error): **VERDICT FAIL
      (b)** at 1500 / 1750 / 2000 (research section 10, "The results"). `s_memtime` follows the
      clock of the SALU loop (21 ticks per iteration at every point); the full-load ALU
      reference scales 0.45 % less at 2000. Data in `private/power/s3-20261126/`.
      Closed 2026-11-26 as resolved by S3b: the (b) disagreement is the clock dropping under the
      full load, which the sensor counts (VERDICT H1).
- [x] **S3b: the sensor under the calibration's load** (the clock in effect under the full ALU
      load against the SALU loop's). Offline part done and reviewed (PASS, 2026-11-26;
      `research/bc250-power-clock-under-load.md`): `alu.comp -DARIEL_CLOCK` (`alu_aco_clock`,
      loop byte-identical to `alu_aco`'s, `alu_clock_static.py` with its control),
      `alu_test --clock`, `clkload_judge.py` (H1 / H2 / MIXED / INCONCLUSIVE, pre-registered;
      selftest mutation-tested over eight review rounds), plan `perf-clkload`. gw runs done
      2026-11-26 (six points, no kernel error): **VERDICT H1** (discriminating 2000 / 1750, `x`
      1.02 / 1.00): the clock drops under the full load (0.15 % at 1000 to 0.59 % at 2000) and
      `s_memtime` counts it (research "The results"). Data in `private/power/s3b-20261126/`.
      Runs reviewed (PASS, 2026-11-26).
- [x] **S4: the clock change's latency**, and whether in-flight work stalls (after S3).
      Design and pre-registered verdict written 2026-11-26 (`research/bc250-power-clock-switch.md`):
      a sampler wave (`clksw.s`) records (m, r) every ~8 us across a CPU `c` write placed on
      `s_memrealtime`'s line by `AMDGPU_INFO_TIMESTAMP` brackets; controls C1-C5.
      Parts built 2026-11-26 (reviewed PASS after one FAIL, the mutants then
      unversioned): `clksw.s` + static check, `clksw_test` (its own 1000-2000 MHz / 1000 mV
      writer), `clksw_judge.py` + selftest, `clksw_mutate.py` (112 mutants since run 1, 10 listed
      survivors), plan `perf-clksw`. Design amended before any run: the noise-bound check
      (tolerances from ctl reps 0-2 must hold on reps 3-4).
      Run 1 (2026-11-26, board clean) refused by its data checks: the polls read stale data
      (marker filled inside the IB) and `OD_VDDC` is a measured voltage, not the request; both
      fixed (2026-11-26, reviewed PASS), run 1 void. Repeat (2026-11-26): data valid, C3 failed
      (dm level per repetition 8516/8517; excess 21 E - 5). Amendment 2 (offline): dm against
      its own wave's level, tol_dm from ctl and stall cases, C3 from E = 400 / 800 / 1200
      (same size, growth, linearity); judge, selftest, 140 mutants (130 killed), plan +4 cases.
      Runs 1-4 with it (2026-11-26): VERDICT NONE. Stall none; the change starts
      36-74 us before the write returns; down is one step, up is a ramp (1250: 4.9 ms, 2000:
      median 22.9 ms after the return). 1000 -> 2000's arrive upper bound is not an answer (late
      single intervals: the per-repetition level in q). Amendment 3 (2026-11-27, offline):
      q_i = (dm_i - lvl + R) / dr_i, R the median level of the ctl waves; premise data check
      (the levels' spread in time below the r step, 4 ticks on the board); selftest in the
      board's model (dm constant, r late 0-8 ticks in steps of 4). Runs 1-4 with it (2026-11-27;
      `research/bc250-power-clock-switch/runs-and-amendments.md`): **VERDICT FAIL (data
      check)**, the noise bound at 1250 `dm` and 2000 `q`, both set by a wave's interval 1 (every
      off-level `dm` of 180 ctl / stall waves is interval 1 or 2). Reported only: stall none,
      1000 -> 2000 `arrive` 21.86-22.93 ms after `t1`, no late interval. Data in
      `private/power/s4-20261127b/`. Amendment 4 (2026-11-27, offline): `HEAD` = 2 (intervals
      1-2 left out of the tolerances, noise bound, level A / C5 and C3's search), the head's
      premise (data check: interval 3 no farther off its level than the later ones), and one
      reader step in each tolerance (`tol_q` with `dr -+ s`, `tol_dm` + 1 cycle); selftest 102
      cases, 167 mutants (159 killed, 8 listed). Sampler fix (2026-11-27): every repetition polls
      at least once (the no-dispatch control's fence could signal before the first poll).
      Runs 1-4 with amendment 4 (2026-11-27, controls inside each run;
      `research/bc250-power-clock-switch/runs-amendment-4.md`): **VERDICT NONE**. No stall in
      any switch or B = A repetition (smallest pause seen 0.0005-0.0010 us); the change starts
      34-75 us before the `c` write returns; down (2000 / 1250 -> 1000) is one step, up ramps
      (`arrive` 4.91-4.94 ms after the return to 1250, 22.50-22.91 ms to 2000). Data in
      `private/power/s4-20261127c/`. Runs reviewed (PASS, 2026-11-27, after one fix).
- [x] **S5: proposal, the kernel patch for reading** (`GetGfxFrequency` / `QueryGfxclk`, the full
      metrics table). Proposed 2026-11-27: `sdk/PROPOSAL-power-telemetry.md` (1A `pm_metrics`, 2A a
      debugfs reader of 0x37 / 0x0F for S6, the Van Gogh and Raven forms only after its verdict);
      reviewed PASS after one fix (2026-11-27); approved 2026-11-27 ("Prossiga": 1A, 2A, To decide 3
      and 4 yes; `docs/DECISIONS.md`).
- [~] **S6: the reading patch in the image**, judged against S3's sensor. First part: patch 1
      (`get_pm_metrics`, 0x37 / 0x0F and the debugfs reader) and `tools/pm_metrics_read.py`, offline.
      Done 2026-11-27 (reviewed PASS after one doc fix): patches 0001 / 0002 in
      `os/br2-external/patches/linux/` (apply with Buildroot's flags, amdgpu compiles with
      `CONFIG_WERROR`, the 244-byte check fails with a field removed), the reader and its selftest
      in `make -C tests/perf check` (`os/README/kernel-image/kernel-patches.md`). The image build now cleans
      the kernel tree itself when the patch set changes (`os/kernel/patch-state.sh`, 2026-11-27).
      Patch 0002 split into one read-only debugfs file per message (R0-A, 2026-11-27); image
      `arielos-0.4-dev` built with both, QEMU test 0 failures. Design pre-registered 2026-11-27
      (`research/bc250-power-telemetry-reading.md`; the author's answers Q1-Q4 in its section 13;
      reviewed PASS after five FAILs). Part 2 (2026-11-28): the parts run 0 needs, built first
      so the safety sends come before the judged runs' programs (section 3's checks are complete
      on their own; the judged runs still need every part of section 9): `clksw_common.h` (S4's
      writer, `tsc()`, parsers, moved unchanged; S4's checks rerun; `bracket()` stays in
      `clksw_test.c`, it needs the sampler's state), `smuclk_test --once`,
      `pm_sample --once`, `smuread_dbg.sh`, plan `perf-smuread` (runs 0a / 0b / 0c),
      `smuclk_judge.py --run0` with its selftest; fake debugfs / sysfs trees in `make check`;
      the runner's chroot test runs a `mount` case. Reviewed PASS after one fix (2026-11-28: the
      run-0 checks judge the runner's SKIP rows as the stop rule's FAIL). Part 3 (2026-11-28):
      run 1's parts, `smuclk_test --idle` (256 + 64 reads at 20 ms, stops at the first failed
      read, SMC1 file), cases `rd-idle-1000` / `set-2000` / `rd-idle-2000` (one file per
      invocation, freq then query in one case), `smuclk_judge.py --run1`; reviewed PASS after
      one fix (2026-11-28, the plan header). Part 4 (2026-11-28): `pm_sample --pairs / --window
      [--mid-read]` (PMS1 file; the debugfs read shared in `smuclk_common.h`), `pm_judge.py`
      (section 8 and section 7's kernel log; selftest 83 worlds, `make mutate-pm` 123 mutants,
      5 listed equivalent survivors), run 10's cases; amendment 1 written before any run
      (`research/bc250-power-telemetry-reading/amendment-1.md`: the window's 113 reads,
      `rd-idle-P`, the mid-read windows, the build order, pm_judge's readings); reviewed PASS after one fix (2026-11-28: the plan's case lines in
      each stated run's order, the ArielOS runner runs them in file order; `plan_order.py`). Part 5
      (2026-11-28): run 11's parts, amendment 2 written before any run (the load window
      [min r1, max r0] on S3b's records, one-workgroup brackets placing CLOCK_MONOTONIC on
      `s_memrealtime`, PMS1 mode 5), `pm_sample --load P --reps N --gap-ms G`, `pm_judge.py` mode 5
      (R-a / R-b from pairs under load only; selftest 129, `make mutate-pm` 176 mutants, 6 listed
      survivors), run 11's cases; reviewed PASS (2026-11-28). Part 6 (2026-11-28): `smuclk_test --sampler`
      (reads of one file inside S4's sampler, one poll after every read; steady one window to the
      fence or 8192 reads, switch two windows of 4096, to `t_sub + F` and 100 ms after `t1`; the
      first failed read stops reads and the clock write; SMC1 mode 3: S4's CSW1 bytes, then the
      reads), `--gap-us`, `--no-reads`, `--no-dispatch`, `--check-only`; S4's parts moved unchanged
      to `clksw_sampler.h`; amendment 3 written before any run; reviewed PASS (2026-11-28, notes
      fixed in the 2026-11-28 commit). The loop itself runs only on the board. The image `arielos-0.4-dev` on the board
      (2026-11-28, `ariel sync`; run img `20261128-181518-perf-smuread`, commit of the same day: both debugfs files
      one real path, 0444, `pm_metrics` 0444, nothing read, kernel log empty). Run 0a (2026-11-28, `20261128-214912-perf-smuread`):
      checks 1-4 PASS, `GetGfxFrequency 0x000003e8 ret 0` (1000) at set 1000, 169.69 us, sensor
      moved -1.30e-04 (tolerance 3.34e-04), kernel log only set-1000's 9 lines. Run 0b failed check 3 on the sensor's
      wander (no send needed for it); amendment 4: ten no-send controls (E 6.72e-06), check 3
      amended, 0b again and 0c PASS (2026-11-29). Run 1 PASS (both files answer the set clock at
      idle; 14.7 / 20.6-23.2 us per read), run 10 classes given (I1, I2 HOLD, W CONFIRMED, H2
      GROWS), run 11 FAIL (data): `s_memrealtime` 1860 ppm slow against CLOCK_MONOTONIC, B3's
      brackets assume 100.000 MHz (`results-runs-1-10-11.md`). Amendment 5 (2026-11-29, after run
      11's data was seen, so run 11 is run again): the rate fitted from the opening brackets, the
      closing ones test it (`pm_judge.py` selftest 139, `make mutate-pm` 183, 6 listed survivors).
      Amendment 6, the third clock (board MONOTONIC against the PC, 900 s): GPU OFF, x -137 ppm;
      the GPU's 100 MHz is about 99.81 MHz real (BOARD-FACTS). Run 11 again (`20261129-155145`):
      every data check holds, R-a / R-b / R-c pass, rails SANE (`results-runs-1-10-11.md`).
      Amendment 7 (2026-11-29, before runs 2-9): two points (1000, 2000), run 9 deferred, the ramp's
      25 us gap, K1's s = 2 ms, GPU-tick times, the load's file (G8), the kernel-log counts (G9).
      Part 7 `smuclk_test --load` (SMC1 mode 4) and `smuclk_verdict.py` (sections 4-7, selftest
      105 checks; mutants not yet run). Runs 2, 3, 8 (2026-11-29, every case exit 0, kernel log as G9):
      **freq MIXED** (the request at every steady point, the clock through the ramp), **query FAIL
      (instruments)** (the sensor's window bound at `rd-ctl-1000-query`), `results-runs-2-3-8.md`.
      Review passed, landed (2026-11-29). Amendment 8 (after the first set, before attempt 2): the
      ramp's none reads are a 1 ms hold of the answer (report); freq stays MIXED, no new point;
      H-target (the ramped set point, held 1 ms) judged on attempt 2 only (`smuclk_target.py`);
      query: attempt 2 of runs 2, 3, 8 and the last. Attempt 2 (2026-11-29, every case exit 0, kernel
      log as G9): **query MIXED** (every data check holds), freq MIXED again, **H-target
      SUPPORTED** (`results-attempt-2.md`). Mutation run once (G7, `make mutate-smuclk`, 156
      mutants, 117 killed, 39 listed survivors; selftests 129 + 13). Next: S7+S8's proposal.
- Since 2026-11-29 the track runs faster (`docs/DECISIONS.md`): S6 cut by amendment 7, S7 and S8
  merged into one smaller matrix, the mutation run once per step, one review per part.
- [~] **S7: the characterization matrix** (microbenchmarks x clocks, counters and power).
      Since S3b (2026-11-26): also a temperature axis (each point cold and hot), with the C1
      sensor read inside each load, so that the load-dependent clock drop is judged as a
      function of activity only (the PS5's deterministic model) or also of temperature (a
      deviation to record).
      S7+S8 proposal written 2026-11-29 (`research/bc250-power-characterization.md`: five loads
      x 1000 / 1500 / 2000 x cold / hot, nine runs, the budget's number); approved 2026-11-29 with every recommended option (92 W on `Power[1]`
      provisional; runs 0a / 0b with the author present). Next: build section 5.1's parts.
      2026-11-30: the parts built (the LDS and memory kernels, `pm_sample`'s
      new modes and `--counters`, `pc_sample`, `char_fit.py`, `char_judge.py`, the generated plan
      `perf-char.tests`); amendment 1 (`research/bc250-power-characterization/amendment-1.md`,
      before any run): the 40 readings ruled, 7.5 replaced by a rank rule (P(any false FAIL) <=
      0.05 a branch), runs 0a-5 in the safe mode and run 6 gfx-ok beside the running launcher,
      refs around runs 5 / 6, the 1500 limit for D-pow / D-act (To decide 1: a training-fit rule).
      Selftests: `char_judge` 99, `char_fit` 46. 2026-11-30: amendment 1's To decide answered as
      recommended (T-FIT built in `char_fit.py`; 7.5 at 0.05); the mutation run once (`make
      mutate-char`: 333 mutants over `char_judge` 188, `char_fit` 119, the word tests 26; 12
      listed survivors; selftests then `char_judge` 177, `char_fit` 108). The review's fixes
      (2026-11-30: exit 7 in L4, exit 13 in the header, A11's c3, A15's M-D without an M-P fit):
      selftests then `char_judge` 180, `char_fit` 115. Deploy fix of 2026-11-30 13:23 (char_case.sh's
      helpers named, `char_deploy.py`). Run 0a PASSED (`20261130-162530`); amendment 2 (the kernel's
      stack-depth line a note), `char_judge` 183. Runs 0b (`20261130-163223`: branch B, K-a PASS,
      K-b FAIL, K-c FAIL), 0c (`20261130-163548`: `T_COLD` 63.31, `T_HOT` 70.94) and 1-B
      (`20261130-170008`) ran, every case exit 0, kernel logs clean. Amendment 3 (the author's
      D1-D4, `amendment-3.md`): K-b' on the in-IB slope with a control (`pm_sample
      --count-brackets`) on a new run 0b'; cold only, the die temperature a covariate, Q1 reported,
      one soaked point; `P1` the mean; L3's tail in its tolerance; run 1 re-run (1-B an
      observation, `--observe`). Its To decide answered as recommended the same day: K-c' in run
      0b' (`pm_sample --iters 32768`), 0b' with the author present, the budget's input the soaked
      point's `P1`, D3 for windows. Selftests `char_judge` 225, `char_fit` 129, `pm_words_test` with
      the bracket IB and iters 32768. Its mutation run (2026-11-30, `make mutate-char`): 432
      mutants (`char_judge` 262, `char_fit` 128, the word tests 42), 421 killed, 11 listed
      survivors, no rule against amendment 3; selftests then `char_judge` 240, `char_fit` 146.
      Review PASS after the 2026-11-30 17:54 commit; landed (2026-11-30). Run 0b' (20261130-215843, the author present):
      every case exit 0, kernel log clean; K-b' PASS (slope 5905739776 = 4096 V(65536); the
      --count-brackets control: load excess 0, every bracket window V(1) = 61; the mechanism
      122 in repetitions 1-19); K-c' PASS (+0 against 0; the doubling control 16492, fails as
      required): no counter rejected. Runs 1-4 (branch B, 2026-11-30) and 6 (the
      launcher, the author's window, 2026-12-01; amendment 4: the HDCP display-topology line a
      note) ran, every case exit 0, kernel logs clean but for amendments 2 / 4's notes:
      every point ok, H-cnt **COUNTER CLOCK**, Q1 reported (2000 resolves the 5 MHz offset, 1000 /
      1500 do not; the soaked point +4.25 C, `P1` +1 %, no clock effect within tolerance), the
      budget's input 92.702 W, so **93 W** on `Power[1]` (`docs/DECISIONS.md` 2026-12-01)
      (`research/bc250-power-characterization/results.md`). **Done except run 5** (title D's menu),
      postponed by the author: it waits for title D's graphics x compute hang fix, a fresh
      `ariel-run` build and a board-side path keeping the title's ID out of the repository.
- [~] **S8: the model's fit and validation** on held-out workloads (title D's menu, the launcher).
      Fitted on S7's data (2026-12-01, `results.md`): **M-P FITS MICRO** (V1 and V3 pass, V2 not
      judged), **M-D D-ACT** (D-pow fails T-FIT at L3-1000, L1-2000, L3-2000). Next: V2 with run 5,
      then the review; S9's proposal may start on these classes.
- [ ] **S9: proposal, the policy**, then its implementation and test.
      Added 2026-12-19 (the author, moved from S12): **the lowest clock that holds a frame-rate cap**,
      an Ariel-only rule beside the 93 W budget model, active only while a cap is on (under `fixed`
      nothing to lower); inputs: the frame records' GPU time against `(1 + cap)` periods and S12's
      B3 numbers; its deviation recorded when built (`sdk/PROPOSAL-frame-rate-cap.md`, "The link to
      the power model").
      Proposed 2026-12-01 (`sdk/PROPOSAL-power-policy.md`: a kernel delayed work, M-P on the
      counters every 10 ms, a 25 MHz grid, latching backstops, `policy` / `observe` / `fixed`);
      **approved 2026-12-09** (1A-6A; item 7 amended: every run unattended, the smart plug
      resetting the board). Step 1 (the counters from the CPU, `observe` only): design
      pre-registered 2026-12-09 (`research/bc250-power-policy/step1-design.md`, review PASS on the
      second pass). Patch 0004 written (2026-12-09: `cyan_skillfish_policy.c`, offline proof:
      0001-0004 apply clean, amdgpu 0 warnings with W=1, a BUILD_BUG_ON control; review PASS, its
      should-fixes applied), the plan `tests/plans/perf-policy.tests`, the wrapper
      `tests/perf/policy_case.sh`, the judge `tests/perf/policy_judge.py` (selftest 83 checks;
      review FAIL twice, fixed, its mutations killed). **Not on `main`** until the image boots and
      run P passes on the board: an image from `main` would carry a kernel patch never booted on
      the chip. **Run P 2026-12-09** (batch `board/2026-12-09`, unattended): the patched kernel
      booted, no hang or GPU error; verdict **CPU CANNOT SAMPLE** (SQ and GL2C read 0 from the CPU
      path; GRBM `COUNT` latches; bit 29 of `GRBM_GFX_INDEX` reads 0; a stale latch outlives the
      reset), run M not run (`research/bc250-power-policy/step1-results.md`). **Amendment 1**
      written 2026-12-09 (`research/bc250-power-policy/step1-amendment-1.md`): no source shows a
      CPU-only start / latch of SQ or GL2C, so option 1's form went back to the author (the
      proposal's "Amendment 1", item 8: 8A one kernel IB at mode entry then CPU samples,
      recommended; 8B a kernel IB every period; 8C option 1B; 8D option 2B); plus three design
      fixes (an entry sample for the stale latch, `idx` masked without bit 29, 0004's own flag
      lines no longer a stop). **8A approved 2026-12-10** (the author: "Prossiga"); 0004 gained the entry IB (review PASS), the judge `ib` / STALE / mask / kernel-log rules (2026-12-10, review FAIL then PASS). **Run P2 2026-12-10** (batch `board/2026-12-10`, unattended): the IB ran, no hang; verdict **CPU CANNOT SAMPLE** (SQ latched once by the first CPU sample, then frozen; GL2C 0; `idx` still 545/545). Item 8 back to the author; research (`counter-paths-research.md`); **8E approved 2026-12-10**: samples through the KIQ, run P3 (`step1-amendment-2.md`). 0004 KIQ sample (review FAIL B1 then PASS), judge (2026-12-10, PASS). **Run P3 2026-12-10** (batch `board/2026-12-10b`, fresh boot, unattended): no hang; the KIQ answers in 4-6.5 us under L3 (not held by the GFX load); verdict **CPU CANNOT SAMPLE** (MMIO still does not see SQ / GL2C; `GRBM_GFX_INDEX` reads 0 by MMIO, which explains `idx`). Back to the author: V2, step 1b (CP reads by `COPY_DATA` PERF on the KIQ), or RLC SPM. **Step 1b approved 2026-12-10** ("Prossiga com a recomendação"): sample and read by the CP in one KIQ submission, run P4 (`step1-amendment-3.md`). 0004 (2026-12-10: review FAIL on 64-bit alignment then PASS), judge (2026-12-10, PASS, selftest 249). **Run P4 2026-12-10** (batch `board/2026-12-10c`, fresh boot, unattended): no hang; one "sr" 33-39 us; verdict **CP CANNOT SAMPLE**: the CP's copies equal the CPU's words (SQ constant 0x2fffe8, GL2C 0), the CP's index writes take (0x2000000f). Back to the author: V2 (the SAMPLE event in the KIQ submission) or RLC SPM. **V2 approved 2026-12-10** ("Prossiga com a recomendação"): run P5 with the author at the board (`step1-amendment-4.md`). `os/build.sh test` boot3 watchdog test failed once, passed on rerun (intermittent, not 0004). **Run P5 2026-12-11** (batch `board/2026-12-10d`, the author's go-ahead): the KIQ took 559 `EVENT_WRITE PERFCOUNTER_SAMPLE` submissions, no hang, 33-40 us each; the counters exactly as in P4, verdict **CP CANNOT SAMPLE**, run M not run (`step1-results.md`, "Run P5"). Back to the author: the sample from the GFX ring's ME (8B), the `SET_UCONFIG_REG` + CAM write form, or RLC SPM. **(a), 8B, approved 2026-12-11** ("Prossiga com a recomendação (a)"): S7's exact sample in a kernel GFX-ring IB every period; amendment 5 (2026-12-11), 0004 (2026-12-11), judge (2026-12-11). **Run P6 2026-12-11** (batch `board/2026-12-11`, unattended, announced): no hang; verdict **CP SAMPLES, gate for run M PASSED**: SQ and GL2C latch under L3 and read 0 at idle, the S7, index and idle controls passed. An IB behind the load waits up to 359 ms (one GFX ring). Next: amendment 6 (run M's windows from P6's latencies), then remove pieces one at a time (`step1-results.md`, "Run P6").
      **For `power-clock` (2026-12-18, version 2, the author's decision):** the policy obeys the
      user's temperature limit (`gpu-clock-limit`, 65..100 C, default 85) as a stepped ceiling on
      its choice, replacing 5A's backstop (1) (85 C latch until the next boot) for the temperature
      only; how the limit reaches the kernel is `power-clock`'s to propose
      (`sdk/PROPOSAL-manual-gpu-clock.md` "Amendment 2", point 2).
- [ ] **S10 (after S9, an improvement): the voltage per clock** (decided 2026-12-01: S9's first
      version keeps 1000 mV fixed, as the envelope says; voltage comes after). Facts: the board
      accepts `OD_VDDC` 700-1129 mV beside SCLK 1000-2000 MHz in `pp_od_clk_voltage`
      (docs/BOARD-FACTS/machine-and-clock.md); `oberon-governor` keeps 1000 mV over the whole range;
      no fused voltage-frequency table of this chip is known (the PS5 has one per chip). Why: at a
      fixed 1000 mV only the clock moves, so power falls about linearly with the clock and the
      93 W budget barely binds (S7: L1 at 2000 is 92.7 W); a lower voltage at lower clocks is the
      PS5's efficiency. Needs: a proposal first (the voltage envelope to try, the stability checks
      that catch a wrong result before a hang, the author present: an undervolt can hang the board
      or corrupt silently), then a curve of the lowest stable voltage per clock with margin, then
      S7's model refitted with voltage as an input.
- [ ] **S11: the compute-unit count the PS5's way** (scope widened by the author 2026-12-11,
      `docs/DECISIONS.md`): research and `sdk/PROPOSAL-gpu-cu-count.md` first, no board use (the
      registers that enable the 16 disabled CUs, each value with a kernel / Mesa source; the
      community's `CC_GC_SHADER_ARRAY_CONFIG` / `SPI_PG_ENABLE_STATIC_WGP_MASK` values are leads
      only, `docs/BOARD-FACTS/community-and-milestones.md`; what amdgpu sizes from the CU count at
      init and whether raising it after boot leaves anything undersized; a kernel patch if
      needed; the "BC-250 Control Center" project as evidence, its licence checked first). Then a
      short board test outside play, then the per-title choice (advanced area, default 24 CUs)
      and the in-play switch at an idle point. The UI track draws the controls on this track's
      contract; title F measures. **Approved 2026-12-11** (recommendations, first test at 36 with
      the author at the board; `research/bc250-cu-count/proposal.md` is the proposal). Step 1 reads done
      2026-12-11 (CC 0xfff80000, SPI 0x07, `RLC_MAX_PG_WGP` 12 = 24 CUs). Next: patch 0005
      (`amdgpu.ariel_cu_count`), health test (2026-12-11). **Step 2 first boot 2026-12-12**:
      CC and `RLC_MAX_PG_WGP` stick, SPI written before `rlc_resume()` reads 0xffff, so restored to 24;
      live SPI writes after the RLC starts work. Health test PASS at 24 CUs (1000 / 2000 MHz).
      **0005 v2 2026-12-12: 36 CUs active** (`active_cu_number 36`), wgp_health PASS at
      1000 / 2000 MHz (18 WGPs, 0 wrong). HW_ID1 reports the new WGPs as ids 8 / 9, not 3 / 4.
      Next: the WGP-id map in hwid / wgp_health (with a control), sustained power and temperature at
      36 (L1), M-P refit, title F at 36, then 40. **Control design 2026-12-12** (the author): the user's
      board-wide WGP map + a per-title count; contract for the UI track in
      `research/bc250-cu-count-control.md`; 0005 v3 takes per-SA masks; how the map reaches the kernel
      at boot is open (1C run-time entry or EFI load options). **NGG late alloc part 1 2026-12-12**
      (`sdk/PROPOSAL-ngg-late-alloc.md` 1A, 2A, 3A): the loader fills `RSRC4_GS` / `GE_PC_ALLOC`
      from the device, blobs carry 0, the per-SA minimum from `cu_bitmap`; CPU checks with their
      controls in `tests/graphics`. Part 2 2026-12-12: RADV references at 36 (v4 map) and 40 CUs on the
      drm-shim (`tools/radv_draw_ref` `make ngg_cu`), the five NGG draws 0 unexpected at both, the
      24-CU loader as the control (RSRC4_GS seen). **Board batch 2026-12-12: B1 (36 CUs: launcher,
      32 NGG cases, title F) and B2 (WGP 1 off: NGG cases, 30 min of the 192-triangle grid) pass**
      (`sdk/PROPOSAL-ngg-late-alloc.md`, "Board results (2026-12-12)"). Open: how the user's map
      reaches the kernel (1C run-time entry or EFI load options) and the per-title count (1C), with
      who re-initialises loaded NGG objects after it (PROPOSAL-ngg-late-alloc To decide 6); 40 CUs
      on the board; the M-P refit at 36; tool gaps from B1: `ariel test` does not ship `tri_fs.asb`,
      the A/B cases use bash `<<<` (ArielOS sh rejects it).
      **1C approved 2026-12-12** (`sdk/PROPOSAL-cu-map-boot.md`: the map in an EFI variable read by
      patch 0005, kernel rollback, a title's count by a restart). Step 1 done: `system/libs/wgp_var.h`
      (layout, decision, user-space ops) with `check-wgp-var` (8 controls). Step 2 done: 0005 v5 (the
      variable read / written with read-back at the first init, cached, `fused`, `ariel_wgp_source`;
      `check-wgp-var-copy`; EFI runtime services pinned on), built, not on the board; **reverted
      2026-12-14 by amendment 1** (the map in a file, amdgpu a module, 0005 back to v4).
      **Amendment 1 implemented 2026-12-14**: `os/init/wgp-boot` (`wgp_boot.h`, `check-wgp-boot`,
      4 controls), bringup step 2w, `CONFIG_DRM_AMDGPU=m` (amdgpu.ko 22.1 MB), QEMU 206 PASS with
      judgement 20. **V1 PASS on the board 2026-12-14** (proposal, "Board results"). **V2, V3, V3b PASS 2026-12-14.**
      Next: step 3 (a tool to set a pending map, the health test before promote, the UI's
      Settings), the build's reproducibility (two EFI hashes for one commit), landing on main. Was: board batch V1-V4 (V1: boot times, HDMI audio, DMI id; V3b smart-plug
      cut). S9 / S10 moved to the sub-track `power-clock` (2026-12-14).
      **Early boot picture and V3b by sysrq (the author, 2026-12-14)**: simpledrm on the EFI GOP
      buffer, bring-up step 1p `os/init/boot-picture` (the launcher's `boot.h` lockup at rest, tty1
      in `KD_GRAPHICS`, back to `KD_TEXT` after step 2w), QEMU judgement 21; V3b is now
      `ARIEL/wgp-test-crash` (sysrq b right after the tried mark, `check-wgp-boot` control 5)
      (`os/README/boot-system.md`, "The boot picture", "The simulated crash"). Board: the picture
      on the BC-250's GOP (mode, `simpledrmdrmfb` 32 bpp), its removal by amdgpu, the text back.
      **Step 3 done 2026-12-15 (version 1; the per-title count, step 5 and V4 / V5 moved to version 2
      by the author)**: `system/libs/wgp_map.h` (the launcher's library: state, rules, apply / cancel /
      restore factory; `check-wgp-map`, 12 controls), `wgp-health`, the bring-up's `wgp-check`
      (step 3d: a pending map health-tested at 1000 / 2000 MHz, promoted or rejected with one restart;
      the counter cleared on a validated boot; the factory map recorded on a fused boot;
      `wgp-check-test.sh`, 6 controls), `amdgpu.ko` deleted once loaded (50.2 MiB resident; the
      squashfs queued in `TODO/part1-phase6-image.md`). **Board batch 2026-12-15 PASS** (proposal,
      "Board results of step 3"): the factory map recorded (0x07 x4) and the `.ko` dropped (52.0 MiB
      resident); a pending 36-CU map promoted at 1000 / 2000 MHz (+2.2 s), counter cleared next boot;
      a failing one rejected with one restart, only the judged WGP failed. Case 3 first found the
      switch's control option and `wgp-check-test.sh`'s vacuous controls (fixed on 2026-12-15). Still
      owed: the launcher at 36 CUs (the author); no launcher on a failed boot (safe mode hid it).
      Open from the review (PASS, 2026-12-15): a restart after a real GPU hang (the kernel's
      amdgpu PCI shutdown touches the hung GPU and may block; the watchdog then unknown; with the
      author only); a failed clock-back after two PASS leaves the launcher at up to 2000 MHz with
      a FAIL marker only (inside the envelope); `wgp-check-test.sh` lacks the step-3b-clock-failed
      and the test-or-blob-missing cases.
      - [x] **For the UI track: the WGP map screen, version 1** (handed over 2026-12-15; the
        contract: `research/bc250-cu-count-control.md`, "Version 1: what the UI track builds now"):
        in the board's advanced settings, the 4 x 5 grid with on / off, factory and health, the
        map's status, the CU totals per SE and the imbalance warning, "applies at the next start"
        when `next_differs`, the override notice; toggle, the confirmation for a failed WGP, apply,
        cancel, restore factory; the three sentences of the contract. The launcher reads and writes
        only through `system/libs/wgp_map.h`; a change to that header is agreed with the power
        track first. Testable without the board (`wgpm_cfg` on any folder).
        **Done 2026-12-15 by the UI track** (review FAIL: check 11 had no control; fixed
        the same day, review PASS): Settings > Advanced > WGP map, `shell/launcher/wgp_screen.h`,
        `wgp_draw.h`, `shell/wgp_screen_test` (now 15 checks, 22 controls); `wgp_map.h` unchanged.
        The board (2026-12-16): X on the row did not open the map; cause: the backdrop's probes
        (`ui_neighbours`, `ui_nav` on state copies) shared the map's view and closed it; fixed
        2026-12-17 by the UI track (check 15 + control `NEIGH_SHARED`), the map seen opening on
        the board through the launcher channel. The author's batch 2026-12-18 passed: all
        WGPs on, Apply, Restart now, a pending start with 40 CUs, `wgp-check` PASS at 1000 and
        2000 MHz, the map promoted and shown validated. Still unproven: Apply / Cancel write failures and `WGPM_E_NO_BOARD` read in the code only.
      - [x] **For the UI track: the GPU clock row** (S13, handed over 2026-12-16; the contract:
        `sdk/PROPOSAL-manual-gpu-clock.md`, "The contract for the UI track"): one row in the
        board's advanced settings beside the WGP map: the five values (`GCLK_POINTS`, stepped with
        `gclk_step`), read with `gclk_choice_load` and written with `gclk_choice_save` (both in
        `system/libs/gpu_clock.h`; the file is `<root>/system_data/priv/arielos/gpu-clock`); the
        row says the value applies at the next title start; no row in the Home menu over a running
        title. Shown state, read from the launcher's `g_gclk` under `g_gclk_mu`: `latched` (limited
        by temperature now: 1000 until the board cools 10 C below the limit for 5 s, then the choice returns
        by itself; since 2026-12-18) and `last_rc` / `last` (the
        last `gpu-clock-set` answer, a refusal shown as is). A second row (2026-12-18): the
        temperature limit, + and - one degree, `GCLK_LIMIT_MIN`..`MAX` 65..100 C, default 85, through `gclk_limit_load` /
        `gclk_limit_save` / `gclk_limit_step` (file `gpu-clock-limit`), takes effect within a second.
        **Risk feedback (the author, 2026-12-18: "esses valores são para usuários
        experientes", "cor de risco conforme aumenta o valor"):** the limit's value is shown with a
        risk colour that grows with it: neutral from 65 to 85 (85 = the tested cutoff, the default),
        then rising step by step from 86 to its strongest at 100 (86..100 is past every tested value;
        no source says the board is safe there). Below about 70 a neutral hint, not a risk: the
        clock may stay at 1000 MHz until the title ends. The colours and their steps are the UI's
        (DESIGN.md); the rule (neutral up to 85, rising to 100) is this track's. The note in the UI's words: higher clocks use more power and heat; above the limit the board
        runs at 1000 MHz until it cools 10 C below it. A change to the header is agreed with the power track first. Testable without
        the board (any folder as the root). The board's checks 3-4 (the launcher's title-start and
        reap writes) still wait for the author; the row does not depend on them.
        **Built by the UI track 2026-12-18** (`shell/launcher/gclk_row.h`, `shell/gclk_row_test`; DESIGN.md
        "Settings, Advanced (the GPU clock)"): the clock a list of the five points, the limit a slider,
        the risk colour amber to coral; review PASS. Not yet on the board.
      - [ ] **Later, profiles** (the author, 2026-12-18; `docs/DECISIONS.md`): clock + limit profiles set
        up in Advanced (defaults and the user's own); the Home menu over a title only switches
        profiles. Needs this track's contract for a switch during play first.
      - [ ] **For the UI track** (open, not this track's to change: `shell/launcher`, DESIGN.md):
        the screen now shows the launcher's boot lockup at rest (centred at 960, 520 of the
        1080-line grid, `boot.h`) from step 1p until amdgpu loads; on the board the text console
        then shows until the launcher's first frame. Today that first frame is the same lockup at
        rest (`boot.h` step g1, opaque, no fade-in), but DESIGN.md's orbit (the i starting upside
        down, step g2) and the first run's welcome (the lockup fading in at y 480 over the water)
        start from other pictures, so the hand-off may show a jump. To decide there: start the
        orbit from the at-rest pose, keep the boot picture through amdgpu's load (draw it again on
        amdgpu's fbdev and keep tty1 in graphics until the launcher), or accept the jump.
- [ ] **S12: the per-title frame-rate cap** (the author 2026-12-11, `docs/DECISIONS.md`):
      `sdk/PROPOSAL-frame-rate-cap.md` first (the system forcing `sceVideoOutSetFlipRate` rate 1
      / 2 for a title's port, `system/libs/videoout.c`'s flip worker; the deviation recorded in
      `docs/PS5-ALIGNMENT.md`). The lowest clock that holds the cap moved to S9 (the author, 2026-12-19):
      S12 ends at B3. Title F's
      headless test 2026-12-11: rate 1 at 2000 MHz 700 / 700 frames at 2 vblanks (GPU 19.8 ms a
      frame), at 1000 MHz 24 fps. Power and temperature with and without the cap not yet
      measured: instantaneous `amdgpu_pm_info` reads 80-157 W, so the track's averaged window is
      needed (against the 93 W `Power[1]` budget).
      **Approved 2026-12-11** (1A-5A, B1 / B2 unattended); implementation next, UI contract to the
      UI track.
      **In the first public release** (the author, 2026-12-19; `docs/ROADMAP.md`). Step 1 (the floor,
      `--flip-rate-cap`, checks 1-6, 9 and 10, the Safety line) built 2026-12-19 (proposal "Step 1 as
      built"); step 2, the backend (the `rate_cap` word, `launcher/title_options.h`, the `game =` option),
      built the same day ("Step 2 as built"; the function names sent to the UI track); then B1 / B2 on the
      board: **PASS 2026-12-19** (headless title F at 2000 MHz: control 41 fps with holds of 1; cap 1 every picture held 2, 30.0 fps; cap 2 every picture held 3, 20.0 fps; proposal "B1 / B2 on the board"); next B3 (power with and without cap 1), then the lowest clock that holds the cap; the launcher path waits for an image from the 2026-12-19 commit or later (the author's batch with the menu row). Step 2 waited for the UI track's HUD size /
      position step (2026-12-19) to land, as agreed. **Backend only on this track** (the author, 2026-12-19): the status-page
      word `rate_cap`, the stored setting's launcher header (load / get / set+save / publish) and the
      `--flip-rate-cap` in the `game =` command are this track's; the menu row and its rules
      (`home_menu.h`, after HUD position, before Close title) and the Options row are the UI track's
      (told the same day), replacing the proposal's "the power track edits `home_menu.h`".
      - [x] **For the UI track: the two rows** (handed over 2026-12-19, Amendment 1): **built by the UI
        track 2026-12-19** (the Home menu's Frame rate cap row, set and publish; the title's Options item,
        set only, with its foot note; `launcher/rate_cap_text.h`, `menu_test`, `ui_layout_test` 34b; the
        author's batch on the board still to see the change in play).
- [ ] **S13: a GPU clock chosen by the user** (the author chose the task 2026-12-15, after S11 step
      3): `sdk/PROPOSAL-manual-gpu-clock.md`, **proposed 2026-12-15, waiting for the author**
      (recommended: one value for the board in the advanced area, `fixed <MHz>` of the five
      measured points; set by the launcher through `gpu-clock-set` at a title's start, 1000 at its
      end and at the launcher's start; an 85 C latch in the launcher until the next boot; a
      one 30-minute soak at 2000 as a measurement (not a gate, the author 2026-12-15); "Automatic" left for S9).
      The BC250 Control Center read for facts (MIT, `8ef7fc8`): it drives `oberon-governor` /
      the Cyan governor, no thermal guard of its own, per-game presets applied at start and put
      back at stop. Open: S9's ownership rule (`fixed` = the launcher writes, `auto` = the policy)
      to agree with `power-clock` (the 2026-12-15 message was held by its permission mode).
      **Approved 2026-12-15** ("Prossiga"). Step 1 (the rules header `system/libs/gpu_clock.h`, the
      launcher's writes and watcher, `title.h`'s `on_reaped`; `check-gpu-clock`, 10 controls) built;
      next: step 2 on the board (checks 3-5: 1750 applied and back, the latch with the test
      threshold, the one-time 30-minute soak at 2000), then the contract to the UI track.
      **Step 2, unattended part done 2026-12-16** (batch board/2026-12-16-s13, main of 2026-12-15 +
      power; proposal "Step 2, part 1"): the launcher's start writes 1000 (exit 0), the clock
      reads 1015.5 MHz beside the launcher, the latch stays off at 1000 by design. **Left for
      the author** (the launcher starts a title only on a pad press): check 3 (1750 and its 1000
      control), check 4 (the latch with a title above 1000) and the soak; the plan is in the
      proposal. **Amendment 1, 2026-12-18** (the author): the latch became a throttle that returns
      to the chosen clock 10 C below the limit for 5 s (`check-gpu-clock` 16 controls); the limit set by the user (65..100 C by + and -, default 85; a second row for the UI: `gclk_limit_load` / `gclk_limit_save` / `gclk_limit_step`, takes effect within a second); the soak dropped;
      checks 3 and 4 to be driven through the launcher channel. **Checks 3 and 4 PASS on the board
      2026-12-18** (launcher channel, title B at 1750: applied, limited to 1000 by the test
      file within 3 s, back to 1750 within 8 s of its removal, 1000 at the close; proposal "Step 2
      on the board, as amended"). Found: the watcher's log lines waited in stdout's buffer until
      the title ended; `gclk_logf` now flushes (to see on the next image). Left: the UI's two rows
      (the clock, the limit with its risk colour).
      - [ ] **Version 2: the stepped thermal throttle** (Amendment 2, approved 2026-12-18 for V2;
        `sdk/PROPOSAL-manual-gpu-clock.md` "Amendment 2"): in `gclk_watch`, down one of
        `GCLK_POINTS` every 3 hot reads, up one every 10 reads at least 3 C below the limit (never
        past the choice), hold between, 1000 at once at limit + 3 C; an
        unreadable read steps down (a change from V1); the step kept in `gpu-clock-hot`; the
        clock in effect under the limit in the UI's state (agree the header change with the UI
        track); `check-gpu-clock` cases and controls as listed there; one board measurement
        (title F, fixed 2000, test limit near 70 C), not a gate.
